#include "controllers/RoomsController.h"

#include "core/CoreClient.h"
#include "models/RowModel.h"

#include "IpcProtocol.h"

#include <QCborArray>
#include <QCborMap>
#include <QClipboard>
#include <QGuiApplication>

#include <algorithm>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

/// presence and state pushes come in bursts: one reload
constexpr int kDebounceMs = 400;

} // namespace

RoomsController::RoomsController(CoreClient* client, QObject* parent)
    : PollingController(client, 0, parent)
    , m_rooms(new RowModel(QStringLiteral("room"),
                           {QStringLiteral("room"), QStringLiteral("title"), QStringLiteral("about"),
                            QStringLiteral("nick"), QStringLiteral("owner"), QStringLiteral("moderator"),
                            QStringLiteral("private"), QStringLiteral("closed"), QStringLiteral("moderated"),
                            QStringLiteral("joined"), QStringLiteral("neighbours"), QStringLiteral("memberCount"),
                            QStringLiteral("unread"), QStringLiteral("notAdmitted"), QStringLiteral("keyMissing"),
                            QStringLiteral("mediaMax"), QStringLiteral("keepHours"), QStringLiteral("keepPosts"),
                            QStringLiteral("files")},
                           this))
    , m_posts(new RowModel(QStringLiteral("id"),
                           {QStringLiteral("id"), QStringLiteral("author"), QStringLiteral("authorId"),
                            QStringLiteral("nick"), QStringLiteral("moderator"), QStringLiteral("sent"),
                            QStringLiteral("text"), QStringLiteral("replyTo"), QStringLiteral("mine"),
                            QStringLiteral("media")},
                           this))
    , m_members(new RowModel(QStringLiteral("key"),
                             {QStringLiteral("key"), QStringLiteral("nick"), QStringLiteral("moderator")}, this))
{
    m_reloadDebounce.setSingleShot(true);
    m_reloadDebounce.setInterval(kDebounceMs);
    connect(&m_reloadDebounce, &QTimer::timeout, this, &RoomsController::refresh);
    m_rooms->setDecorator([this](QVariantMap& row) {
        row.insert(QStringLiteral("memberCount"), row.value(QStringLiteral("members")).toList().size());
        row.insert(QStringLiteral("unread"), m_unread.value(row.value(QStringLiteral("room")).toString()));
        if (row.value(QStringLiteral("title")).toString().isEmpty())
            row.insert(QStringLiteral("title"), tr("Unnamed room"));
    });
    m_posts->setDecorator([this](QVariantMap& row) {
        row.insert(QStringLiteral("mine"), row.value(QStringLiteral("author")).toString() == myMemberKey());
    });
}

QVariantMap RoomsController::current() const
{
    return m_rooms->byKey(m_current);
}

int RoomsController::totalUnread() const
{
    int n = 0;
    for (const int u : m_unread)
        n += u;
    return n;
}

void RoomsController::open(const QString& room)
{
    m_current = room;
    m_posts->clear();
    if (!room.isEmpty() && m_unread.remove(room) > 0)
        refresh();   // unread column
    applyMembers();
    emit currentChanged();
    emit roomsChanged();
    loadPosts();
}

void RoomsController::send(const QString& text, const QString& replyTo)
{
    const QString t = text.trimmed();
    if (m_current.isEmpty() || t.isEmpty())
        return;
    IpcMessage msg(IpcMsgType::PostEd3kRoom);
    msg.append(m_current);
    msg.append(t);
    msg.append(replyTo);
    call(std::move(msg));   // the post comes back as PushEd3kRoomPost
}

void RoomsController::join(const QString& link, const QString& nick)
{
    IpcMessage msg(IpcMsgType::JoinEd3kRoom);
    msg.append(link.trimmed());
    msg.append(nick.trimmed());
    call(std::move(msg), [this](const QCborValue& v) {
        const QString room = v.toMap().value(QStringLiteral("room")).toString();
        refresh();
        emit joined(room);
    });
}

void RoomsController::createRoom(const QString& title, const QString& about, int flags, const QString& nick)
{
    IpcMessage msg(IpcMsgType::CreateEd3kRoom);
    msg.append(title.trimmed());
    msg.append(about.trimmed());
    msg.append(qint64(flags));
    msg.append(nick.trimmed());
    call(std::move(msg), [this](const QCborValue& v) {
        const QString room = v.toMap().value(QStringLiteral("room")).toString();
        refresh();
        emit joined(room);
    });
}

void RoomsController::leave(const QString& room)
{
    IpcMessage msg(IpcMsgType::LeaveEd3kRoom);
    msg.append(room);
    msg.append(false);   // an owner keeps the room key
    call(std::move(msg), [this, room](const QCborValue&) {
        if (room == m_current)
            open({});
        refresh();
    });
}

void RoomsController::setNick(const QString& room, const QString& nick)
{
    IpcMessage msg(IpcMsgType::SetEd3kRoomNick);
    msg.append(room);
    msg.append(nick.trimmed());
    call(std::move(msg), [this](const QCborValue&) { refresh(); });
}

void RoomsController::mute(const QString& room, const QString& memberId, bool on)
{
    IpcMessage msg(IpcMsgType::MuteEd3kRoomMember);
    msg.append(room);
    msg.append(memberId);
    msg.append(on);
    call(std::move(msg), [this](const QCborValue&) { refresh(); });
}

void RoomsController::setLimits(const QString& room, qint64 mediaMax, int keepHours, int keepPosts, bool files)
{
    IpcMessage msg(IpcMsgType::SetEd3kRoomLimits);
    msg.append(room);
    msg.append(std::max<qint64>(mediaMax, 0));
    msg.append(qint64(std::max(keepHours, 0)));
    msg.append(qint64(std::max(keepPosts, 0)));
    msg.append(files);
    call(std::move(msg), [this](const QCborValue&) { refresh(); });
}

// ---------------------------------------------------------------------------
// Protected
// ---------------------------------------------------------------------------

void RoomsController::reload()
{
    call(IpcMessage(IpcMsgType::GetEd3kRooms), [this](const QCborValue& v) { applyRooms(v); });
    if (!m_current.isEmpty() && m_posts->count() == 0)
        loadPosts();
}

void RoomsController::onPush(const IpcMessage& msg)
{
    switch (msg.type()) {
    case IpcMsgType::PushEd3kRoomsChanged:
    case IpcMsgType::PushEd3kRoomPresence:
        m_reloadDebounce.start();
        break;
    case IpcMsgType::PushEd3kRoomPost: {
        const QString room = msg.fieldString(0);
        const QCborMap post = msg.fieldMap(1);
        if (room == m_current) {
            m_posts->appendRow(post);
        } else {
            ++m_unread[room];
            const QVariantMap r = m_rooms->byKey(room);
            emit postElsewhere(r.value(QStringLiteral("title")).toString(),
                               post.value(QStringLiteral("nick")).toString(),
                               post.value(QStringLiteral("text")).toString());
            m_reloadDebounce.start();
        }
        break;
    }
    case IpcMsgType::PushEd3kRoomPostsRemoved:
        if (msg.fieldString(0) == m_current)
            for (const QCborValue& id : msg.fieldArray(1))
                m_posts->removeKey(id.toString());
        break;
    case IpcMsgType::PushEd3kRoomMedia: {
        // [room, root, state]: the post that carries the file shows it
        if (msg.fieldString(0) != m_current)
            break;
        const QString root = msg.fieldString(1);
        for (int i = 0; i < m_posts->count(); ++i) {
            QVariantMap row = m_posts->get(i);
            QVariantMap media = row.value(QStringLiteral("media")).toMap();
            if (media.value(QStringLiteral("root")).toString() != root)
                continue;
            media.insert(QStringLiteral("state"), int(msg.fieldInt(2)));
            row.insert(QStringLiteral("media"), media);
            m_posts->mergeRows(QCborArray{QCborMap::fromVariantMap(row)});
        }
        break;
    }
    case IpcMsgType::PushEd3kRoomNotice:
        // [room, kind, value, flag, who]
        if (msg.fieldString(0) == m_current) {
            const QString text = noticeText(int(msg.fieldInt(1)), msg.fieldInt(2), msg.fieldBool(3),
                                            msg.fieldString(4));
            if (!text.isEmpty())
                emit notice(text);
        }
        m_reloadDebounce.start();
        break;
    default:
        break;
    }
}

void RoomsController::copyMemberKey() const
{
    if (QClipboard* clip = QGuiApplication::clipboard(); clip && !myMemberKey().isEmpty())
        clip->setText(myMemberKey());
}

void RoomsController::onDisconnected()
{
    m_reloadDebounce.stop();
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void RoomsController::loadPosts()
{
    if (m_current.isEmpty())
        return;
    IpcMessage msg(IpcMsgType::GetEd3kRoomPosts);
    msg.append(m_current);
    const QString room = m_current;
    // [ok, posts: array] — the array straight in field 1
    call(std::move(msg), [this, room](const QCborValue& v) {
        if (room == m_current)
            m_posts->setRows(v.toArray());
    });
}

void RoomsController::applyRooms(const QCborValue& v)
{
    const QCborMap m = v.toMap();
    m_running = m.value(QStringLiteral("running")).toBool();
    m_rooms->setRows(m.value(QStringLiteral("rooms")).toArray());
    applyMembers();
    emit roomsChanged();
    emit currentChanged();
}

void RoomsController::applyMembers()
{
    const QVariantList members = current().value(QStringLiteral("members")).toList();
    m_members->setRows(QCborArray::fromVariantList(members));
}

QString RoomsController::myMemberKey() const
{
    return current().value(QStringLiteral("memberKey")).toString();
}

QString RoomsController::noticeText(int kind, qint64 value, bool flag, const QString& who) const
{
    // Ed3kRooms::Notice (eMuleQt src/ed3k/Ed3kRooms.h); wording as IrcPanel::onEd3kRoomNotice
    enum Notice { Joined, Left, Neighbour, Banned, Generation, KeyMissing, WrapBad, Refused, Fault };
    const QVariantMap room = current();
    switch (kind) {
    case Joined: {
        const QString nick = room.value(QStringLiteral("nick")).toString();
        const QString me = nick.isEmpty() ? myMemberKey().left(8) : nick;
        return flag ? tr("You re-joined the room as %1").arg(me) : tr("You joined the room as %1").arg(me);
    }
    case Banned:
        return tr("%1 was banned").arg(who.left(8));
    case Generation:
        return flag ? tr("Room key of generation %1 taken").arg(value) : QString();
    case KeyMissing:
        return tr("The room key of generation %1 is missing: posting waits for a moderator").arg(value);
    case WrapBad:
        return tr("A moderator's room key (generation %1) does not open").arg(value);
    case Refused:
        // ED3K_ROOM_FULL 1, _LEFT 2, _BLOCKED 3, _MEMBER 4
        if (value == 4)
            return tr("This room is closed and you are not admitted yet. Send your member key "
                      "(room menu › Copy My Member Key) to a moderator");
        if (value == 3)
            return tr("A member refused us: banned in this room");
        return {};
    case Fault:
        return tr("A member sent a bad item");
    case Left:
    case Neighbour:
    default:
        return {};   // the state is in the list
    }
}

} // namespace qdonkey
