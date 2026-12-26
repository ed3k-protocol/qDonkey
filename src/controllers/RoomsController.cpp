#include "controllers/RoomsController.h"

#include "controllers/CoreRoomFinder.h"
#include "core/AppFront.h"
#include "core/CoreClient.h"
#include "core/Format.h"
#include "models/RowModel.h"

#include "IpcProtocol.h"

#include <QCborArray>
#include <QCborMap>
#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QPointer>

#include <algorithm>
#include <utility>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

/// presence and state pushes come in bursts: one reload
constexpr int kDebounceMs = 400;
/// one post (room.md §2.5)
constexpr qsizetype kPostBytes = 4096;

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
                            QStringLiteral("files"), QStringLiteral("privateChat"), QStringLiteral("notAlone"),
                            QStringLiteral("editSecs"), QStringLiteral("retractSecs"), QStringLiteral("loading")},
                           this))
    , m_posts(new RowModel(QStringLiteral("id"),
                           {QStringLiteral("id"), QStringLiteral("author"), QStringLiteral("authorId"),
                            QStringLiteral("nick"), QStringLiteral("moderator"), QStringLiteral("sent"),
                            QStringLiteral("text"), QStringLiteral("replyTo"), QStringLiteral("mine"),
                            QStringLiteral("media"), QStringLiteral("edited"), QStringLiteral("retracted")},
                           this))
    , m_members(new RowModel(QStringLiteral("key"),
                             {QStringLiteral("key"), QStringLiteral("nick"), QStringLiteral("moderator"),
                              QStringLiteral("invites")}, this))
    , m_finder(new CoreRoomFinder(client, m_rooms, this))
{
    unloadOnDisconnect({m_rooms, m_posts});
    m_reloadDebounce.setSingleShot(true);
    m_reloadDebounce.setInterval(kDebounceMs);
    connect(&m_reloadDebounce, &QTimer::timeout, this, &RoomsController::refresh);
    m_reloadPosts.setSingleShot(true);
    m_reloadPosts.setInterval(kDebounceMs);
    connect(&m_reloadPosts, &QTimer::timeout, this, &RoomsController::loadPosts);
    // the open room is read when the user sees it again
    connect(&AppFront::instance(), &AppFront::changed, this, [this](bool front) {
        if (front && !m_current.isEmpty() && m_unread.remove(m_current)) {
            refresh();
            emit roomsChanged();
        }
    });
    m_rooms->setDecorator([this](QVariantMap& row) {
        const QVariantList members = row.value(QStringLiteral("members")).toList();
        row.insert(QStringLiteral("memberCount"), members.size());
        // a private chat someone passed the link of (room.md §2.7)
        const auto others = std::ranges::count_if(members, [&](const QVariant& m) {
            return m.toMap().value(QStringLiteral("key")) != row.value(QStringLiteral("memberKey"));
        });
        row.insert(QStringLiteral("notAlone"), row.value(QStringLiteral("privateChat")).toBool() && others > 1);
        row.insert(QStringLiteral("unread"), m_unread.value(row.value(QStringLiteral("room")).toString()));
        RoomFinder::fillRoom(row);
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
    m_posts->setLoaded(false);
    if (!room.isEmpty() && m_unread.remove(room))
        refresh();   // unread column
    applyMembers();
    emit currentChanged();
    emit roomsChanged();
    loadPosts();
}

void RoomsController::send(const QString& text, const QString& replyTo, bool withoutInfo)
{
    const QString t = text.trimmed();
    if (m_current.isEmpty() || t.isEmpty())
        return;
    IpcMessage msg(IpcMsgType::PostEd3kRoom);
    msg.append(m_current);
    msg.append(t);
    msg.append(replyTo);
    msg.append(withoutInfo);
    // the post comes back as PushEd3kRoomPost
    const QString room = m_current;
    client()->request(std::move(msg), [self = QPointer(this), room, t, replyTo](const IpcMessage& r) {
        if (!self || CoreClient::ok(r)) {
            if (self)
                self->setError({});
        } else if (r.isValid() && r.fieldMap(1).value(QStringLiteral("waitsInfo")).toBool()) {
            emit self->askWithoutInfo(room, t, replyTo);
        } else if (r.isValid()) {
            self->setError(CoreClient::errorText(r));
        }
    });
}

void RoomsController::edit(const QString& post, const QString& text)
{
    const QString t = Format::cut(text.trimmed(), kPostBytes);
    if (!t.isEmpty() && t != m_posts->byKey(post).value(QStringLiteral("text")).toString())
        changePost(post, t);
}

void RoomsController::retract(const QString& post)
{
    changePost(post, std::nullopt);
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

void RoomsController::setPrivateMessages(bool on)
{
    IpcMessage msg(IpcMsgType::SetPreferences);
    msg.append(QStringLiteral("chatRoomPrivateMessages"));
    msg.append(on);
    m_privateMessages = on;
    emit roomsChanged();
    call(std::move(msg), [this](const QCborValue&) { refresh(); });
}

void RoomsController::startPrivateChat(const QString& memberKey)
{
    if (m_current.isEmpty())
        return;
    IpcMessage msg(IpcMsgType::Ed3kRoomPrivateChat);
    msg.append(qint64(0));
    msg.append(m_current);
    msg.append(memberKey);
    call(std::move(msg), [this](const QCborValue& v) {
        refresh();
        emit joined(v.toMap().value(QStringLiteral("room")).toString());
    });
}

void RoomsController::acceptInvite(const QString& id)
{
    IpcMessage msg(IpcMsgType::Ed3kRoomPrivateChat);
    msg.append(qint64(1));
    msg.append(id);
    msg.append(QString());   // the shared room's nick
    laterInvite(id);
    call(std::move(msg), [this](const QCborValue& v) {
        refresh();
        emit joined(v.toMap().value(QStringLiteral("room")).toString());
    });
}

void RoomsController::declineInvite(const QString& id)
{
    IpcMessage msg(IpcMsgType::Ed3kRoomPrivateChat);
    msg.append(qint64(2));
    msg.append(id);
    laterInvite(id);
    call(std::move(msg), [this](const QCborValue&) { refresh(); });
}

void RoomsController::laterInvite(const QString& id)
{
    m_invitesLater.insert(id);
    if (m_invite.value(QStringLiteral("id")).toString() == id) {
        m_invite.clear();
        emit inviteChanged();
        refresh();   // the next one
    }
}

// ---------------------------------------------------------------------------
// Protected
// ---------------------------------------------------------------------------

void RoomsController::reload()
{
    call(IpcMessage(IpcMsgType::GetEd3kRooms), [this](const QCborValue& v) { applyRooms(v); },
         [this] { m_rooms->setLoaded(!m_starting); });
    if (!m_current.isEmpty() && m_posts->count() == 0)
        loadPosts();
}

void RoomsController::onPush(const IpcMessage& msg)
{
    switch (msg.type()) {
    case IpcMsgType::PushEd3kStatus:   // the node started, stopped or waits
        if (const QCborMap st = msg.fieldMap(0); st.value(QStringLiteral("running")).toBool() != m_running
            || st.value(QStringLiteral("starting")).toBool() != m_starting)
            m_reloadDebounce.start();
        break;
    case IpcMsgType::PushEd3kRoomsChanged:
    case IpcMsgType::PushEd3kRoomPresence:
        m_reloadDebounce.start();
        break;
    case IpcMsgType::PushEd3kRoomPost: {
        const QString room = msg.fieldString(0);
        const QCborMap post = msg.fieldMap(1);
        const bool late = post.value(QStringLiteral("sent")).toInteger() < QDateTime::currentSecsSinceEpoch() - 600;
        // §2.8: an own or another's post, edited or taken back: in its place, no news
        const bool changed = post.value(QStringLiteral("edited")).toBool() || post.value(QStringLiteral("retracted")).toBool();
        const QVariantMap r = m_rooms->byKey(room);
        const bool mine = post.value(QStringLiteral("author")).toString() == r.value(QStringLiteral("memberKey")).toString();
        const auto tell = [&] {
            if (late || mine || r.value(QStringLiteral("muted")).toList().contains(post.value(QStringLiteral("authorId")).toString()))
                return;
            QString text = post.value(QStringLiteral("text")).toString();
            if (text.isEmpty())
                text = post.value(QStringLiteral("media")).toMap().value(QStringLiteral("name")).toString();
            emit arrived(room, r.value(QStringLiteral("title")).toString(), post.value(QStringLiteral("nick")).toString(), text);
        };
        // shown already: also a post back as its moderator was dropped
        if (room == m_current && m_posts->indexOf(post.value(QStringLiteral("id")).toString()) >= 0) {
            m_posts->mergeRows(QCborArray{post});
        } else if (room != m_current && changed) {
            m_removedIn.clear();   // the change itself may have been folded
        } else if (room == m_current) {
            const int n = m_posts->count();
            if (n > 0 && m_posts->get(n - 1).value(QStringLiteral("sent")).toLongLong() > post.value(QStringLiteral("sent")).toInteger())
                m_reloadPosts.start();   // in the order of sent (room.md §6)
            else
                m_posts->appendRow(post);
            if (!changed) {
                if (!mine && !AppFront::instance().inFront())
                    ++m_unread[room];   // until the user is back
                tell();
            }
        } else if (const bool again = std::exchange(m_removedIn, QString()) == room; late && again) {
            // ToDo: remove once all clients use the new post id formula (a stored post under its new id)
            m_reloadDebounce.start();
        } else {
            if (!mine)
                ++m_unread[room];
            tell();
            if (!late && !mine)
                emit postElsewhere(r.value(QStringLiteral("title")).toString(),
                               post.value(QStringLiteral("nick")).toString(),
                               post.value(QStringLiteral("text")).toString());
            m_reloadDebounce.start();
        }
        break;
    }
    case IpcMsgType::PushEd3kRoomPostsRemoved:
        m_removedIn = msg.fieldString(0);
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
    m_reloadPosts.stop();
    applyInvites({});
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
    }, [this, room] {
        if (room == m_current)
            m_posts->setLoaded(true);
    });
}

void RoomsController::changePost(const QString& post, const std::optional<QString>& text)
{
    if (m_current.isEmpty() || post.isEmpty())
        return;
    IpcMessage msg(IpcMsgType::PostEd3kRoom);
    msg.append(m_current);
    msg.append(text.value_or(QString()));
    msg.append(QString());   // an edit keeps its post's replyTo
    msg.append(false);
    msg.append(post);
    msg.append(!text.has_value());
    // the post comes back changed as PushEd3kRoomPost
    client()->request(std::move(msg), [self = QPointer(this)](const IpcMessage& r) {
        if (self && r.isValid() && !CoreClient::ok(r))
            emit self->notice(tr("Not changed: %1").arg(CoreClient::errorText(r)));
    });
}

void RoomsController::applyRooms(const QCborValue& v)
{
    const QCborMap m = v.toMap();
    m_running = m.value(QStringLiteral("running")).toBool();
    m_starting = m.value(QStringLiteral("starting")).toBool();
    m_rooms->setRows(m.value(QStringLiteral("rooms")).toArray());
    m_privateMessages = m.value(QStringLiteral("privateMessages")).toBool();
    applyMembers();
    applyInvites(m.value(QStringLiteral("invites")).toArray());
    emit roomsChanged();
    emit currentChanged();
}

void RoomsController::applyInvites(const QCborArray& invites)
{
    QVariantMap next;
    for (const QCborValue& v : invites) {
        const QCborMap m = v.toMap();
        const QString id = m.value(QStringLiteral("id")).toString();
        if (m_invitesLater.contains(id))
            continue;
        const QString nick = m.value(QStringLiteral("nick")).toString();
        next = {{QStringLiteral("id"), id},
                {QStringLiteral("room"), m.value(QStringLiteral("room")).toString()},
                {QStringLiteral("title"), m.value(QStringLiteral("title")).toString()},
                {QStringLiteral("nick"), nick + u'#' + m.value(QStringLiteral("authorId")).toString().left(4)},
                {QStringLiteral("anon"), m.value(QStringLiteral("key")).toString() == QLatin1String("Anonymous")}};
        break;
    }
    if (next == m_invite)
        return;
    m_invite = next;
    emit inviteChanged();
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
