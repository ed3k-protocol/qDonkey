#include "chat/ChatController.h"

#include "core/AppFront.h"
#include "core/Base32.h"
#include "core/Format.h"
#include "core/Log.h"
#include "core/OwnKeys.h"
#include "core/RoomHistory.h"
#include "models/PostOrder.h"
#include "platform/Platform.h"
#include "utils/RoomIdentity.h"

#ifdef QDONKEY_HAVE_PACKMULE
#include "chat/LeafRoomFinder.h"
#include "tunnel/LeafNode.h"
#endif

#include <QCborArray>
#include <QCborValue>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QElapsedTimer>
#include <QHostInfo>
#include <QPointer>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>
#include <utility>
#include <variant>

namespace qdonkey {

namespace {

const QString kRoomsSecret = QStringLiteral("chat/rooms");
const QString kStateKeySecret = QStringLiteral("chat/stateKey");
const QString kAdmitPrefix = QStringLiteral("ed3k-admit:");
constexpr int kPostsKept = 1000;
constexpr qint64 kLateSecs = 600;   ///< older posts are history, no news
constexpr qsizetype kPostBytes = 4096;   // one post (room.md §2.5)
constexpr qint64 kInviteAge = 24 * 3600;   // room.md §2.7 (initial)
constexpr qsizetype kMaxInvites = 16;
constexpr qsizetype kMaxDeclined = 256;
constexpr int kSaveEveryMs = 5 * 60 * 1000;
constexpr int kBackoffFirstMs = 5'000;
constexpr int kBackoffMaxMs = 5 * 60 * 1000;
constexpr int kSlowSendMs = 4000;
/// a frozen app's socket is dead (as CoreClient)
constexpr qint64 kFrozenMs = 25'000;
constexpr int kSortInMs = 150;
/// edits come after their posts at a start: kept once both are in
constexpr int kKeepMs = 1500;
/// puzzle tries per call: progress and cancel between them (64 MiB Argon2id each)
constexpr std::uint64_t kPuzzleChunk = 4;

QString statePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/chat-rooms.dat");
}

struct GatewayAddress {
    QByteArray id;   ///< node ID, 16 bytes
    QString host;    ///< IP without brackets, or a DNS name
    quint16 port = 0;
};

/// "<node ID hex>@host:port"
std::optional<GatewayAddress> parseGateway(const QString& text)
{
    static const QRegularExpression idRe(QStringLiteral("^[0-9a-fA-F]{32}$"));
    // a last label of digits only is a mistyped IP
    static const QRegularExpression nameRe(QStringLiteral(
        "^(?=.{1,253}$)([a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?\\.)*(?![0-9]+$)[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?$"),
        QRegularExpression::CaseInsensitiveOption);
    const qsizetype at = text.indexOf(u'@');
    const qsizetype colon = text.lastIndexOf(u':');
    if (at < 0 || colon <= at || !idRe.match(text.left(at)).hasMatch())
        return std::nullopt;
    bool ok = false;
    const quint16 port = text.mid(colon + 1).toUShort(&ok);
    QString host = text.mid(at + 1, colon - at - 1);
    if (host.startsWith(u'[') && host.endsWith(u']'))
        host = host.mid(1, host.size() - 2);
    // Qt reads "1.2.3" as 1.2.0.3
    const bool ip = QHostAddress().setAddress(host) && (host.contains(u':') || host.count(u'.') == 3);
    if (!ok || port == 0 || !(ip || nameRe.match(host).hasMatch()))
        return std::nullopt;
    return GatewayAddress{QByteArray::fromHex(text.left(at).toLatin1()), host, port};
}

/// "ed3k-admit:<room b32>:<item b32>" as eMuleQt's Ed3kRooms::admitText writes it
std::optional<std::pair<QByteArray, QByteArray>> parseAdmit(const QString& text)
{
    QString t = text;
    t.remove(QRegularExpression(QStringLiteral("\\s")));   // blanks of a mail or chat
    if (!t.startsWith(kAdmitPrefix, Qt::CaseInsensitive))
        return std::nullopt;
    const QStringList parts = t.mid(kAdmitPrefix.size()).split(QLatin1Char(':'));
    if (parts.size() != 2)
        return std::nullopt;
    const auto room = fromBase32(parts.at(0));
    const auto item = fromBase32(parts.at(1));
    if (!room || room->size() != 16 || !item || item->isEmpty())
        return std::nullopt;
    return std::pair{*room, *item};
}

/// `key`/`id` of a room link, no secret: what a declined invite is remembered by
QString linkIdent(const QString& link)
{
    const QUrlQuery q(link.mid(link.indexOf(u'?') + 1));
    return q.queryItemValue(QStringLiteral("key")).toLower() + u'/' + q.queryItemValue(QStringLiteral("id")).toLower();
}

#ifdef QDONKEY_HAVE_PACKMULE

namespace ffi = ::ed3k;

template <std::size_t N>
QByteArray bytesOf(const std::array<std::uint8_t, N>& a)
{
    return QByteArray(reinterpret_cast<const char*>(a.data()), qsizetype(N));
}

template <std::size_t N>
QString hexOf(const std::array<std::uint8_t, N>& a)
{
    return QString::fromLatin1(bytesOf(a).toHex());
}

ffi::Key32 key32(const QByteArray& b)
{
    ffi::Key32 out{};
    std::copy_n(reinterpret_cast<const std::uint8_t*>(b.constData()), std::min<qsizetype>(b.size(), 32), out.begin());
    return out;
}

std::array<std::uint8_t, 16> bytes16(const QString& hex)
{
    std::array<std::uint8_t, 16> out{};
    const QByteArray b = QByteArray::fromHex(hex.toLatin1());
    std::copy_n(reinterpret_cast<const std::uint8_t*>(b.constData()), std::min<qsizetype>(b.size(), 16), out.begin());
    return out;
}

std::span<const std::byte> spanOf(const QByteArray& b)
{
    return std::as_bytes(std::span(b.constData(), std::size_t(b.size())));
}

std::string_view viewOf(const QByteArray& utf8)
{
    return {utf8.constData(), std::size_t(utf8.size())};
}

QString errorText(ffi::Error e)
{
    switch (e) {
    case ffi::Error::Malformed: return ChatController::tr("not a valid room link or admit code");
    case ffi::Error::State: return ChatController::tr("not connected to the gateway, or the room key is missing");
    case ffi::Error::Unsupported: return ChatController::tr("rooms are off on this phone's node");
    case ffi::Error::Busy: return ChatController::tr("too many rooms or posts");
    default: return ChatController::tr("error %1").arg(int(e));
    }
}

QString gwCodeText(std::uint32_t code)
{
    switch (code) {
    case ED3K_GW_BUSY: return ChatController::tr("the gateway is busy or the limit is reached");
    case ED3K_GW_DENIED: return ChatController::tr("not allowed (not admitted or banned)");
    case ED3K_GW_MALFORMED: return ChatController::tr("the gateway did not take the request");
    default: return ChatController::tr("refused (%1)").arg(code);
    }
}

#endif

} // namespace

ChatController::ChatController(QObject* parent)
    : QObject(parent)
    , m_roomRows(new RowModel(QStringLiteral("room"),
                              {QStringLiteral("room"), QStringLiteral("title"), QStringLiteral("about"),
                               QStringLiteral("nick"), QStringLiteral("closed"), QStringLiteral("sealed"), QStringLiteral("moderated"),
                               QStringLiteral("moderator"), QStringLiteral("joined"), QStringLiteral("unread"),
                               QStringLiteral("notAdmitted"), QStringLiteral("keyMissing"), QStringLiteral("banned"),
                               QStringLiteral("memberCount"), QStringLiteral("memberKey"),
                               QStringLiteral("privateChat"), QStringLiteral("notAlone"),
                               QStringLiteral("editSecs"), QStringLiteral("retractSecs"), QStringLiteral("link"),
                               QStringLiteral("loading")},
                              this))
    , m_postRows(new RowModel(QStringLiteral("id"),
                              {QStringLiteral("id"), QStringLiteral("author"), QStringLiteral("authorId"),
                               QStringLiteral("nick"), QStringLiteral("moderator"), QStringLiteral("sent"),
                               QStringLiteral("at"),
                               QStringLiteral("text"), QStringLiteral("replyTo"), QStringLiteral("mine"),
                               QStringLiteral("edited"), QStringLiteral("retracted")},
                              this))
    , m_memberRows(new RowModel(QStringLiteral("key"),
                                {QStringLiteral("key"), QStringLiteral("nick"), QStringLiteral("moderator"),
                                 QStringLiteral("invites")}, this))
{
    m_roomRows->setDecorator(&RoomFinder::fillRoom);
    QSettings s;
    m_gateway = s.value(QStringLiteral("chat/gateway")).toString();
    m_nick = s.value(QStringLiteral("chat/nick")).toString();
    m_privateMessages = s.value(QStringLiteral("chat/privateMessages"), false).toBool();
    m_reconnect.setSingleShot(true);
    connect(&m_reconnect, &QTimer::timeout, this, &ChatController::connectGateway);
    m_saveTimer.setInterval(kSaveEveryMs);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] {
        if (m_stateDirty)
            saveState();
    });
    m_slowSend.setSingleShot(true);
    m_slowSend.setInterval(kSlowSendMs);
    connect(&m_slowSend, &QTimer::timeout, this, &ChatController::onSlowSend);
    m_sortIn.setSingleShot(true);
    m_sortIn.setInterval(kSortInMs);
    connect(&m_sortIn, &QTimer::timeout, this, &ChatController::showPosts);
    m_keep.setSingleShot(true);
    m_keep.setInterval(kKeepMs);
    connect(&m_keep, &QTimer::timeout, this, &ChatController::keepPosts);
#ifdef QDONKEY_HAVE_PACKMULE
    loadRooms();
    LeafNode& leaf = LeafNode::instance();
    m_finder = new LeafRoomFinder(m_roomRows, [this] { return m_gatewayNodes; }, this);
    connect(&leaf, &LeafNode::event, this, [this](const ffi::Event& ev) { onEvent(&ev); });
    connect(&leaf, &LeafNode::gatewayEvent, this, [this](const ffi::Event& ev) { onGatewayEvent(&ev); });
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(app, &QGuiApplication::applicationStateChanged, this, &ChatController::onAppStateChanged);
    // the open room is read when the user sees it again
    connect(&AppFront::instance(), &AppFront::changed, this, [this](bool front) {
        if (front) {
            readShown();
        } else {
            keepPosts();
            RoomHistory::instance().save();
        }
    });
    // read here, or in the same room at a core
    connect(&RoomReads::instance(), &RoomReads::changed, this, [this](const QString& room) {
        if (m_unread.dropRead(room))
            updateRoomRow(room);
    });
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this] {
        if (m_started)
            saveState();
        keepPosts();
        RoomHistory::instance().save();
    });
#endif
}

ChatController::~ChatController()
{
    if (m_puzzleCancel)
        m_puzzleCancel->store(true);
}

bool ChatController::available()
{
#ifdef QDONKEY_HAVE_PACKMULE
    return true;
#else
    return false;
#endif
}

void ChatController::setNick(const QString& nick)
{
    const QString n = nick.trimmed();
    if (n == m_nick)
        return;
    m_nick = n;
    QSettings().setValue(QStringLiteral("chat/nick"), n);
    emit settingsChanged();
}

QString ChatController::stateText() const
{
    switch (m_state) {
    case State::Off: return tr("Off");
    case State::Connecting: return m_step.isEmpty() ? tr("Connecting to the gateway...") : m_step;
    case State::Puzzle: return tr("Solving the account puzzle (once, about %1 %)").arg(int(m_puzzleProgress * 100));
    case State::Ready: return tr("Connected");
    case State::Down: return m_why.isEmpty() ? tr("Offline, trying again") : tr("Offline: %1").arg(m_why);
    }
    return {};
}

QString ChatController::puzzleText() const
{
    if (m_state != State::Puzzle || m_puzzleExpected <= 0)
        return {};
    if (m_puzzleTried <= 0 || m_puzzleMs <= 0)
        return tr("Measuring this phone's speed...");
    // each try is a new draw: the usual total, not a countdown
    const int usual = int(std::ceil(m_puzzleExpected * double(m_puzzleMs) / m_puzzleTried / 1000));
    const QString time = usual < 90 ? tr("%1 s").arg(std::max(usual, 1)) : tr("%1 min").arg((usual + 30) / 60);
    return tr("%1 tries in %2 s; usually about %3 tries, %4 on this phone")
        .arg(QString::number(qint64(m_puzzleTried)), QString::number(m_puzzleMs / 1000),
             QString::number(qint64(m_puzzleExpected)), time);
}

void ChatController::setReading(bool on)
{
    if (on == m_reading)
        return;
    m_reading = on;
    emit readingChanged();
    if (on)
        showPosts();   // what came through a core meanwhile
    if (on)
        readShown();
}

void ChatController::setPrivateMessages(bool on)
{
    if (on == m_privateMessages)
        return;
    m_privateMessages = on;
    QSettings().setValue(QStringLiteral("chat/privateMessages"), on);
#ifdef QDONKEY_HAVE_PACKMULE
    if (m_started)   // else with start()
        LeafNode::instance().post([on](ffi::Engine& e, ffi::Now now) { (void)e.gwSetInvites(now, on); });
#endif
    if (!on) {
        m_invites.clear();
        emit inviteChanged();
    }
    emit settingsChanged();
}

QVariantMap ChatController::invite() const
{
    for (const Invite& i : m_invites) {
        if (m_invitesLater.contains(i.id))
            continue;
        const auto it = m_rooms.constFind(i.room);
        return {{QStringLiteral("id"), i.id},
                {QStringLiteral("room"), i.room},
                {QStringLiteral("title"), it == m_rooms.cend() || it->title.isEmpty() ? tr("Unnamed room") : it->title},
                {QStringLiteral("nick"), i.nick},
                {QStringLiteral("sealed"), eMule::RoomIdentity::sealedFromGateway(i.link)}};
    }
    return {};
}

QVariantMap ChatController::current() const
{
    return m_roomRows->byKey(m_current);
}

QString ChatController::defaultGateway()
{
    return QStringLiteral("a8db0dbe8e001957f904256b27d7dadf@ed3k.emule-qt.org:5662");
}

bool ChatController::setGateway(const QString& text)
{
#ifdef QDONKEY_HAVE_PACKMULE
    const QString t = text.trimmed();
    if (!parseGateway(t))
        return false;
    if (t != m_gateway) {
        m_gateway = t;
        QSettings().setValue(QStringLiteral("chat/gateway"), t);
        emit settingsChanged();
        logInfo(QStringLiteral("chat: gateway %1").arg(t));
        m_reconnect.stop();
        if (m_started)
            connectGateway();   // the gateway used before is left; the holds go to the new one
    }
    start();
    return true;
#else
    Q_UNUSED(text)
    return false;
#endif
}

void ChatController::start()
{
#ifdef QDONKEY_HAVE_PACKMULE
    if (m_gateway.isEmpty())
        return;
    LeafNode& leaf = LeafNode::instance();
    leaf.setChatWanted(true);
    if (!leaf.start()) {
        setState(State::Down, tr("no ed3k node on this phone"));
        return;
    }
    QSettings().setValue(QStringLiteral("chat/on"), true);   // started again at the next app start
    if (m_started) {
        if (m_state != State::Ready && m_state != State::Puzzle)
            connectGateway();
        return;
    }
    m_started = true;
    // keys and history first: the rooms take their part at their hold
    loadState();
    leaf.post([on = m_privateMessages](ffi::Engine& e, ffi::Now now) { (void)e.gwSetInvites(now, on); });
    for (auto it = m_rooms.begin(); it != m_rooms.end(); ++it)
        hold(it.key(), it.value());
    m_saveTimer.start();
    connectGateway();
#endif
}

void ChatController::stop()
{
#ifdef QDONKEY_HAVE_PACKMULE
    if (!m_started || m_state == State::Off)
        return;
    m_reconnect.stop();
    QHostInfo::abortHostLookup(std::exchange(m_lookup, -1));
    if (m_puzzleCancel)
        m_puzzleCancel->store(true);
    saveState();
    LeafNode::instance().post([](ffi::Engine& e, ffi::Now now) { (void)e.gwClose(now); });
    LeafNode::instance().setChatWanted(false);
    QSettings().setValue(QStringLiteral("chat/on"), false);
    setState(State::Off);   // the holds stay in the engine: start() only connects again
#endif
}

void ChatController::join(const QString& link, const QString& nick, const QString& admit)
{
#ifdef QDONKEY_HAVE_PACKMULE
    const QString l = link.trimmed();
    const QString n = nick.trimmed().isEmpty() ? m_nick : nick.trimmed();
    QByteArray item;
    if (!admit.trimmed().isEmpty()) {
        const auto parsed = parseAdmit(admit);
        if (!parsed) {
            emit notice(tr("Not a valid admit code"));
            return;
        }
        item = parsed->second;
    }
    // the same link again: a nick or admit change of that room
    for (auto it = m_rooms.begin(); it != m_rooms.end(); ++it) {
        if (it->link == l) {
            it->nick = n;
            if (!item.isEmpty())
                it->admit = item;
            hold(it.key(), it.value());
            saveRooms();
            emit joined(it.key());
            return;
        }
    }
    if (!LeafNode::instance().start()) {
        emit notice(tr("No ed3k node on this phone"));
        return;
    }
    QByteArray seed(32, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(seed.data()), 8);
    LeafNode::instance().post([this, l, n, item, seed](ffi::Engine& e, ffi::Now now) mutable {
        const QByteArray linkUtf8 = l.toUtf8();
        const QByteArray nickUtf8 = n.toUtf8();
        auto room = e.gwHold(now, viewOf(linkUtf8), key32(seed), viewOf(nickUtf8), spanOf(item));
        if (!room) {
            emit notice(tr("Not joined: %1").arg(errorText(room.error())));
            return;
        }
        const QString hex = hexOf(room->bytes);
        if (auto it = m_rooms.find(hex); it != m_rooms.end()) {
            // held already under another link: keep its member key
            it->link = l;
            it->nick = n;
            if (!item.isEmpty())
                it->admit = item;
            hold(hex, *it);
        } else {
            Held h;
            h.link = l;
            h.seed = seed;
            if (auto key = ffi::roomMemberKey(key32(seed)))
                h.key = bytesOf(*key);
            h.nick = n;
            h.admit = item;
            m_rooms.insert(hex, std::move(h));
            logInfo(QStringLiteral("chat: room %1 held").arg(hex.left(8)));
        }
        seed.fill(0);
        saveRooms();
        updateRoomRow(hex);
        if (!m_started)
            start();
        emit joined(hex);
    });
#else
    Q_UNUSED(link)
    Q_UNUSED(nick)
    Q_UNUSED(admit)
#endif
}

void ChatController::importAdmit(const QString& text)
{
    const auto parsed = parseAdmit(text);
    if (!parsed) {
        emit notice(tr("Not a valid admit code"));
        return;
    }
    const QString hex = QString::fromLatin1(parsed->first.toHex());
    auto it = m_rooms.find(hex);
    if (it == m_rooms.end()) {
        emit notice(tr("This admit code is for a room not joined here: join it with its link and the code"));
        return;
    }
    it->admit = parsed->second;
    it->notAdmitted = false;
    saveRooms();
    hold(hex, *it);
    updateRoomRow(hex);
    emit notice(tr("Admit code taken"));
}

void ChatController::leave(const QString& room)
{
    if (!m_rooms.contains(room))
        return;
#ifdef QDONKEY_HAVE_PACKMULE
    std::array<std::uint8_t, 16> r{};
    const QByteArray raw = QByteArray::fromHex(room.toLatin1());
    std::copy_n(reinterpret_cast<const std::uint8_t*>(raw.constData()), std::min<qsizetype>(raw.size(), 16), r.begin());
    LeafNode::instance().post([r](ffi::Engine& e, ffi::Now now) { (void)e.gwRelease(now, ffi::Room{r}); });
#endif
    m_rooms.remove(room);
    m_toKeep.remove(room);
    RoomHistory::instance().forget(room);
    m_unsent.remove(room);   // the engine drops them with the room
    if (m_invites.removeIf([&](const Invite& i) { return i.room == room; }) > 0)
        emit inviteChanged();
    m_roomRows->removeKey(room);
    saveRooms();
    m_stateDirty = true;
    if (room == m_current)
        open({});
}

void ChatController::setRoomNick(const QString& room, const QString& nick)
{
    auto it = m_rooms.find(room);
    if (it == m_rooms.end() || nick.trimmed().isEmpty())
        return;
    it->nick = nick.trimmed();
    hold(room, *it);   // holding again changes the nick
    saveRooms();
    updateRoomRow(room);
}

void ChatController::open(const QString& room)
{
    m_current = m_rooms.contains(room) ? room : QString();
    m_sortIn.stop();
    showPosts();
    readShown();
    applyMembers();
    emit currentChanged();
    emit sendingChanged();
    if (!m_current.isEmpty())
        readUnsent(m_current);
}

void ChatController::send(const QString& text, const QString& replyTo, bool withoutInfo)
{
#ifdef QDONKEY_HAVE_PACKMULE
    const QString t = text.trimmed();
    auto it = m_rooms.find(m_current);
    if (t.isEmpty() || it == m_rooms.end())
        return;
    if (!LeafNode::instance().isRunning() && !LeafNode::instance().start()) {
        emit sendRefused(m_current, t, replyTo);
        emit notice(tr("Not sent: %1").arg(tr("no ed3k node on this phone")));
        return;
    }
    std::optional<ffi::PostId> reply;
    if (const QByteArray raw = QByteArray::fromHex(replyTo.toLatin1()); raw.size() == 16) {
        ffi::PostId id{};
        std::copy_n(reinterpret_cast<const std::uint8_t*>(raw.constData()), 16, id.begin());
        reply = id;
    }
    std::array<std::uint8_t, 16> r{};
    const QByteArray raw = QByteArray::fromHex(m_current.toLatin1());
    std::copy_n(reinterpret_cast<const std::uint8_t*>(raw.constData()), std::min<qsizetype>(raw.size(), 16), r.begin());
    // the post comes back as RoomPost (gateway key) at once, GwPosted when the gateway took it
    LeafNode::instance().post([this, r, hex = m_current, t, utf8 = t.toUtf8(), reply, replyTo, withoutInfo](ffi::Engine& e, ffi::Now now) {
        if (withoutInfo && e.gwPostWithoutInfo(now, ffi::Room{r}))
            m_stateDirty = true;
        if (auto ok = e.gwPost(now, ffi::Room{r}, viewOf(utf8), reply); ok) {
            m_stateDirty = true;
            readUnsent(hex);
        } else if (e.gwWaitsInfo(now, ffi::Room{r}).value_or(false)) {
            emit askWithoutInfo(hex, t, replyTo);
        } else {
            // was: the text was gone
            emit sendRefused(hex, t, replyTo);
            emit notice(tr("Not sent: %1").arg(errorText(ok.error())));
        }
    });
#else
    Q_UNUSED(text)
    Q_UNUSED(replyTo)
    Q_UNUSED(withoutInfo)
#endif
}

void ChatController::edit(const QString& post, const QString& text)
{
    const QString t = Format::cut(text.trimmed(), kPostBytes);
    if (!t.isEmpty() && t != m_postRows->byKey(post).value(QStringLiteral("text")).toString())
        changePost(post, t);
}

void ChatController::retract(const QString& post)
{
    changePost(post, std::nullopt);
}

void ChatController::startPrivateChat(const QString& memberKey)
{
#ifdef QDONKEY_HAVE_PACKMULE
    const auto raw = fromBase32(memberKey);
    const auto shared = m_rooms.constFind(m_current);
    if (!raw || raw->size() != 32 || shared == m_rooms.cend() || *raw == shared->key)
        return;
    const QString from = m_current;
    const QByteArray peer = *raw;
    const QString nick = shared->nick;
    const QString other = shared->members.value(peer).nick;
    // a chat with this member exists: no second room, unless the gateway could read the old one
    QString chat;
    for (auto it = m_rooms.cbegin(); it != m_rooms.cend() && chat.isEmpty(); ++it)
        if (it->chatPeer == peer && it->chatFrom == from && eMule::RoomIdentity::sealedFromGateway(it->link))
            chat = it.key();
    LeafNode::instance().post([this, from, peer, nick, other, chat](ffi::Engine& e, ffi::Now now) {
        const auto invite = [&](const QString& room) {
            const QByteArray link = m_rooms.value(room).link.toUtf8();
            ffi::Room shared;
            const QByteArray id = QByteArray::fromHex(from.toLatin1());
            std::copy_n(reinterpret_cast<const std::uint8_t*>(id.constData()), std::min<qsizetype>(id.size(), 16), shared.bytes.begin());
            return e.gwInvite(now, shared, key32(peer), viewOf(link));
        };
        if (!chat.isEmpty()) {
            (void)invite(chat);   // again when it never came; refused when asked just now
            emit joined(chat);
            return;
        }
        // room key, id, secret of a new private room; it needs no room info (room.md §2.1)
        QByteArray rnd(32 + 8 + 32, Qt::Uninitialized);
        QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(rnd.data()), rnd.size() / 4);
        const auto key = ffi::roomMemberKey(key32(rnd.first(32)));
        if (!key)
            return;
        // was: s = the 32 bytes alone; with 0x02 in front the gateway can't read the posts
        const QString link = QStringLiteral("ed3k:room?key=%1&id=%2&s=%3")
                                 .arg(base32(bytesOf(*key)), base32(rnd.mid(32, 8)), base32('\x02' + rnd.last(32)));
        rnd.fill(0);
        QString why;
        const QString room = holdNew(e, now, link, nick, &why);
        if (room.isEmpty()) {
            emit notice(tr("Not started: %1").arg(why));
            return;
        }
        (void)e.gwPostWithoutInfo(now, ffi::Room{bytes16(room)});   // made here
        if (auto sent = invite(room); !sent) {
            leave(room);
            emit notice(sent.error() == ffi::Error::Denied ? tr("This member takes no private messages")
                                                           : tr("Not started: %1").arg(errorText(sent.error())));
            return;
        }
        if (auto it = m_rooms.find(room); it != m_rooms.end()) {
            it->chatPeer = peer;
            it->chatFrom = from;
            it->title = other.isEmpty() ? tr("Private chat") : tr("%1 (private)").arg(other);
        }
        m_stateDirty = true;   // the room is posted in without a room info (packmule's state)
        saveRooms();
        updateRoomRow(room);
        emit joined(room);
    });
#else
    Q_UNUSED(memberKey)
#endif
}

void ChatController::acceptInvite(const QString& id)
{
#ifdef QDONKEY_HAVE_PACKMULE
    const auto found = std::ranges::find_if(m_invites, [&](const Invite& i) { return i.id == id; });
    if (found == m_invites.end())
        return;
    const Invite inv = *found;
    dropInvite(id);
    LeafNode::instance().post([this, inv](ffi::Engine& e, ffi::Now now) {
        QString why;
        const QString room = holdNew(e, now, inv.link, m_rooms.value(inv.room).nick, &why);
        if (room.isEmpty()) {
            emit notice(tr("Not joined: %1").arg(why));
            return;
        }
        (void)e.gwPostWithoutInfo(now, ffi::Room{bytes16(room)});   // by an invite, accepted
        answeredInvite(inv, false);
        if (auto it = m_rooms.find(room); it != m_rooms.end()) {
            it->chatPeer = inv.author;
            it->chatFrom = inv.room;
            if (it->title.isEmpty())
                it->title = tr("%1 (private)").arg(inv.nick);
        }
        m_stateDirty = true;   // the room is posted in without a room info (packmule's state)
        saveRooms();
        updateRoomRow(room);
        emit joined(room);
    });
#else
    Q_UNUSED(id)
#endif
}

void ChatController::declineInvite(const QString& id)
{
    const auto found = std::ranges::find_if(m_invites, [&](const Invite& i) { return i.id == id; });
    if (found == m_invites.end())
        return;
    answeredInvite(*found, true);
    dropInvite(id);
}

void ChatController::laterInvite(const QString& id)
{
    m_invitesLater.insert(id);
    emit inviteChanged();
}

void ChatController::copyMemberKey(const QString& room) const
{
    const auto it = m_rooms.constFind(room);
    if (QClipboard* clip = QGuiApplication::clipboard(); clip && it != m_rooms.cend() && !it->key.isEmpty())
        clip->setText(base32(it->key));
}

QString ChatController::identityLink(const QString& room) const
{
    const auto it = m_rooms.constFind(room);
    if (it == m_rooms.cend())
        return {};
    return eMule::RoomIdentity{.link = it->link, .seed = it->seed, .nick = it->nick,
                               .title = it->title.isEmpty() ? RoomFinder::nameOf(it->link) : it->title, .admit = it->admit}
        .toLink();
}

void ChatController::copyIdentity(const QString& room) const
{
    const QString link = identityLink(room);
    if (QClipboard* clip = QGuiApplication::clipboard(); clip && !link.isEmpty())
        clip->setText(link);
}

QVariantList ChatController::readIdentities(const QString& text) const
{
    QStringList codes;
    if (eMule::RoomIdentity::isLink(text)) {
        if (const auto id = eMule::RoomIdentity::fromLink(text))
            codes.append(id->toCode());
    } else {
        codes = text.split(u',', Qt::SkipEmptyParts);
    }
    QVariantList out;
    for (const QString& code : std::as_const(codes)) {
        const auto id = eMule::RoomIdentity::fromCode(code);
        if (!id)
            continue;
        const auto it = m_rooms.constFind(heldRoom(id->link));
        // held already, but by another name here; one scanned alone also sets the chosen nick
        const bool renames = !id->nick.isEmpty() && it != m_rooms.cend()
            && (it->nick != id->nick || (codes.size() == 1 && m_nick != id->nick));
        out.append(QVariantMap{
            {QStringLiteral("code"), code},
            {QStringLiteral("title"), id->title.isEmpty() ? tr("Room") : id->title},
            {QStringLiteral("nick"), id->nick},
            {QStringLiteral("private"), id->isPrivate()},
            {QStringLiteral("state"), it == m_rooms.cend() ? QStringLiteral("new")
                                      : it->seed != id->seed ? QStringLiteral("other")
                                      : renames ? QStringLiteral("nick") : QStringLiteral("same")},
        });
    }
    return out;
}

void ChatController::importIdentities(const QStringList& codes)
{
#ifdef QDONKEY_HAVE_PACKMULE
    if (!LeafNode::instance().start()) {
        emit notice(tr("No ed3k node on this phone"));
        return;
    }
    LeafNode::instance().post([this, codes](ffi::Engine& e, ffi::Now now) {
        int taken = 0;
        QString chosen;   // the first identity's nick becomes the chosen one
        for (const QString& code : codes) {
            const auto id = eMule::RoomIdentity::fromCode(code);
            if (!id)
                continue;
            const QString old = heldRoom(id->link);
            const QString nick = !id->nick.isEmpty() ? id->nick : m_nick;
            // a room is held under one member key: the old one's hold ends first
            if (!old.isEmpty()) {
                if (Held& held = m_rooms[old]; held.seed == id->seed) {
                    if (chosen.isEmpty())
                        chosen = id->nick;
                    if (held.nick != nick) {
                        held.nick = nick;
                        hold(old, held);   // holding again changes the nick
                        updateRoomRow(old);
                    }
                    ++taken;
                    continue;
                }
                std::array<std::uint8_t, 16> r{};
                const QByteArray raw = QByteArray::fromHex(old.toLatin1());
                std::copy_n(reinterpret_cast<const std::uint8_t*>(raw.constData()), std::min<qsizetype>(raw.size(), 16), r.begin());
                (void)e.gwRelease(now, ffi::Room{r});
            }
            const QByteArray link = id->link.toUtf8(), nickUtf8 = nick.toUtf8();
            auto room = e.gwHold(now, viewOf(link), key32(id->seed), viewOf(nickUtf8), spanOf(id->admit));
            // the admit may have run out: the room without it, "not admitted yet" says the rest
            QByteArray admit = id->admit;
            if (!room && !admit.isEmpty()) {
                admit.clear();
                room = e.gwHold(now, viewOf(link), key32(id->seed), viewOf(nickUtf8), {});
            }
            if (!room) {
                emit notice(tr("%1 was not imported: %2").arg(id->title, errorText(room.error())));
                if (!old.isEmpty())
                    hold(old, m_rooms[old]);   // as before
                continue;
            }
            const QString hex = hexOf(room->bytes);
            Held h;
            h.link = id->link;
            h.seed = id->seed;
            if (auto key = ffi::roomMemberKey(key32(id->seed)))
                h.key = bytesOf(*key);
            h.nick = nick;
            h.admit = admit;
            h.title = id->title;
            m_rooms.insert(hex, std::move(h));
            if (hex == m_current)
                open(hex);
            updateRoomRow(hex);
            logInfo(QStringLiteral("chat: room %1: identity imported").arg(hex.left(8)));
            if (chosen.isEmpty())
                chosen = id->nick;
            ++taken;
        }
        if (taken == 0)
            return;
        if (!chosen.isEmpty())
            setNick(chosen);
        saveRooms();
        m_stateDirty = true;
        emit notice(tr("%n room identity(s) imported: see Chat Only", nullptr, taken));
        emit identitiesImported(taken);
    });
#else
    Q_UNUSED(codes)
#endif
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void ChatController::onEvent(const void* raw)
{
#ifdef QDONKEY_HAVE_PACKMULE
    const auto& ev = *static_cast<const ffi::Event*>(raw);
    std::visit(ffi::Overloaded{
        [this](const ffi::event::GwReady& r) {
            m_reconnect.stop();
            m_backoffMs = 0;
            m_roomsMax = int(r.roomsMax);
            logInfo(QStringLiteral("chat: gateway ready, %1 rooms, %2 posts/min").arg(r.roomsMax).arg(r.rate));
            setState(State::Ready);
            // what waited goes out now
            for (auto it = m_rooms.cbegin(); it != m_rooms.cend(); ++it)
                readUnsent(it.key());
        },
        [this](const ffi::event::GwPosted& p) {
            m_stateDirty = true;
            m_slowTwice = false;
            readUnsent(hexOf(p.room.bytes));
        },
        [this](const ffi::event::GwPuzzle& p) { solvePuzzle(bytesOf(p.gateway.bytes), p.epoch, p.bits); },
        [this](const ffi::event::GwRefused& r) {
            QString room;
            if (r.room) {
                room = hexOf(r.room->bytes);
                if (auto it = m_rooms.find(room); it != m_rooms.end()) {
                    if (r.code == ED3K_GW_DENIED)
                        it->notAdmitted = true;
                    if (r.post) {
                        // the engine takes it out of the room; its text back
                        const auto p = std::ranges::find(it->posts, hexOf(*r.post), [](const QCborMap& m) {
                            return m.value(QStringLiteral("id")).toString();
                        });
                        if (p != it->posts.end() && !p->contains(QStringLiteral("edits")))
                            emit sendRefused(room, p->value(QStringLiteral("text")).toString(),
                                             p->value(QStringLiteral("replyTo")).toString());
                        readUnsent(room);
                    }
                    updateRoomRow(room);
                    emit notice(tr("%1: %2").arg(it->title.isEmpty() ? tr("Room") : it->title, gwCodeText(r.code)));
                    return;
                }
            }
            emit notice(tr("Gateway: %1").arg(gwCodeText(r.code)));
        },
        [this](const ffi::event::GwBye& b) {
            const QString why = QString::fromStdString(b.reason);
            logWarning(QStringLiteral("chat: gateway dropped the account: %1").arg(why));
            setState(State::Down, why.isEmpty() ? tr("the gateway dropped the account") : why);
            scheduleReconnect();
        },
        [this](const ffi::event::GwDown&) {
            if (m_state == State::Off)
                return;
            setState(State::Down);
            scheduleReconnect();
        },
        [](const auto&) {},
    }, ev);
#else
    Q_UNUSED(raw)
#endif
}

void ChatController::onGatewayEvent(const void* raw)
{
#ifdef QDONKEY_HAVE_PACKMULE
    const auto& ev = *static_cast<const ffi::Event*>(raw);
    const auto held = [this](const ffi::Room& r) -> std::pair<QString, Held*> {
        const QString hex = hexOf(r.bytes);
        auto it = m_rooms.find(hex);
        return {hex, it == m_rooms.end() ? nullptr : &*it};
    };
    std::visit(ffi::Overloaded{
        [&](const ffi::event::RoomJoined& j) {
            if (auto [hex, h] = held(j.room); h) {
                h->joined = true;
                h->notAdmitted = false;
                updateRoomRow(hex);
                readEditLimits(hex);
            }
        },
        [&](const ffi::event::RoomLeft& l) {
            if (auto [hex, h] = held(l.room); h) {
                h->joined = false;
                updateRoomRow(hex);
            }
        },
        [&](const ffi::event::RoomPost& p) {
            auto [hex, h] = held(p.room);
            const QString id = hexOf(p.id);
            if (!h || h->postIds.contains(id))
                return;
            QCborMap row;
            row.insert(QStringLiteral("id"), id);
            row.insert(QStringLiteral("author"), base32(bytesOf(p.author)));
            row.insert(QStringLiteral("authorId"), hexOf(p.authorId));
            row.insert(QStringLiteral("nick"), QString::fromStdString(p.nick));
            row.insert(QStringLiteral("moderator"), p.moderator);
            row.insert(QStringLiteral("sent"), qint64(p.sent));
            // when the core took it: the time shown (`sent` of a member key is rounded, room.md §1.1)
            row.insert(QStringLiteral("at"), qint64(p.at != 0 ? p.at : p.sent));
            row.insert(QStringLiteral("text"), QString::fromStdString(p.text));
            row.insert(QStringLiteral("replyTo"), p.replyTo ? hexOf(*p.replyTo) : QString());
            row.insert(QStringLiteral("mine"), bytesOf(p.author) == h->key);
            if (p.edits) {
                row.insert(QStringLiteral("edits"), hexOf(*p.edits));
                row.insert(QStringLiteral("retract"), p.retract);
            }
            // was: appended as it came; one that came late stood below newer ones
            auto at = h->posts.end();
            while (at != h->posts.begin()
                   && postOrder(*std::prev(at)) > postOrder(row))
                --at;
            const bool late = at != h->posts.end();
            h->posts.insert(at, row);
            h->postIds.insert(id);
            while (h->posts.size() > kPostsKept) {
                const QCborMap gone = h->posts.takeFirst();
                h->postIds.remove(gone.value(QStringLiteral("id")).toString());
                // its changes go with it, they would show as posts
                h->posts.removeIf([&](const QCborMap& c) { return changeCounts(*h, c, gone); });
            }
            if (!h->postIds.contains(id))
                return;   // older than all that is kept
            m_stateDirty = true;
            m_toKeep.insert(hex);
            m_keep.start();
            const RoomReads::Post read{id, qint64(p.sent)};
            if (isSeen(hex))
                RoomReads::instance().markRead(hex, {read});
            if (const QCborMap target = targetOf(*h, row); !target.isEmpty()) {
                if (p.retract && m_unread.remove(hex, target.value(QStringLiteral("id")).toString()))
                    updateRoomRow(hex);
                if (hex == m_current)
                    m_postRows->mergeRows(QCborArray{shownPost(*h, target)});
                return;   // §2.8: shows in its post, no news
            }
            if (hiddenChange(*h, row))
                return;   // its target isn't held
            // also older than one a core had
            const int shown = hex == m_current ? m_postRows->count() : 0;
            const bool known = shown > 0 && m_postRows->indexOf(id) >= 0;
            if (hex == m_current && !known
                && (late || (shown > 0 && postOrder(QCborMap::fromVariantMap(m_postRows->get(shown - 1))) > postOrder(row)))) {
                m_sortIn.start();
            } else if (hex == m_current) {
                m_postRows->appendRow(shownPost(*h, row));
                // changes that came before it: those that don't count show now
                for (const QCborMap& c : std::as_const(h->posts))
                    if (c.value(QStringLiteral("edits")).toString() == id && !changeCounts(*h, c, row))
                        m_postRows->appendRow(c);
            }
            // also as another own identity: a core's, or one replaced by an import
            if (row.value(QStringLiteral("mine")).toBool()
                || OwnKeys::instance().contains(row.value(QStringLiteral("author")).toString()))
                return;
            if (!isSeen(hex) && m_unread.add(hex, read))   // not what the gateway sends again
                updateRoomRow(hex);
            if (qint64(p.sent) >= QDateTime::currentSecsSinceEpoch() - kLateSecs)
                emit arrived(hex, h->title.isEmpty() ? tr("Room") : h->title, row.value(QStringLiteral("nick")).toString(),
                             row.value(QStringLiteral("text")).toString());
        },
        [&](const ffi::event::RoomPostsRemoved& r) {
            auto [hex, h] = held(r.room);
            if (!h)
                return;
            QSet<QString> gone;
            for (const auto& pid : r.ids) {
                const QString id = hexOf(pid);
                gone.insert(id);
                h->postIds.remove(id);
                if (m_unread.remove(hex, id))
                    updateRoomRow(hex);
                h->posts.removeIf([&id](const QCborMap& m) { return m.value(QStringLiteral("id")).toString() == id; });
            }
            RoomHistory::instance().remove(hex, gone);
            if (hex == m_current)
                showPosts();
            m_stateDirty = true;
        },
        [&](const ffi::event::RoomPresence& p) {
            auto [hex, h] = held(p.room);
            if (!h)
                return;
            const QByteArray key = bytesOf(p.member);
            if (p.left)
                h->members.remove(key);
            else
                h->members.insert(key, Member{QString::fromStdString(p.nick), bytesOf(p.memberId), p.invites});
            updateRoomRow(hex);
            if (hex == m_current)
                applyMembers();
        },
        [&](const ffi::event::RoomInvite& i) {
            auto [hex, h] = held(i.room);
            const QString link = QString::fromStdString(i.link);
            const QString id = hexOf(i.id);
            QSettings s;
            if (!h || !m_privateMessages || qint64(i.sent) + kInviteAge < QDateTime::currentSecsSinceEpoch()
                || s.value(QStringLiteral("chat/invitesSeen")).toMap().contains(id)
                || s.value(QStringLiteral("chat/invitesDeclined")).toStringList().contains(linkIdent(link)))
                return;
            const bool member = std::ranges::any_of(m_rooms, [&](const Held& r) { return linkIdent(r.link) == linkIdent(link); });
            const QByteArray author = bytesOf(i.author);
            const bool older = std::ranges::any_of(m_invites, [&](const Invite& x) {
                return x.id == id || (x.author == author && x.room == hex && x.sent > qint64(i.sent));
            });
            if (member || older)
                return;
            // one per author, the newer one
            m_invites.removeIf([&](const Invite& x) { return x.author == author && x.room == hex; });
            if (m_invites.size() >= kMaxInvites)
                return;
            m_invites.append(Invite{id, hex, QString::fromStdString(i.nick) + u'#' + hexOf(i.authorId).left(4), author, link,
                                    qint64(i.sent)});
            emit inviteChanged();
        },
        [&](const ffi::event::RoomInfo& i) {
            auto [hex, h] = held(i.room);
            if (!h)
                return;
            h->hasInfo = true;
            h->title = QString::fromStdString(i.title);
            h->about = QString::fromStdString(i.about);
            h->closed = i.closed;
            h->moderated = i.moderated;
            h->mods.clear();
            for (const auto& m : i.mods)
                h->mods.insert(bytesOf(m));
            m_stateDirty = true;
            updateRoomRow(hex);
            readEditLimits(hex);
            if (hex == m_current) {
                applyMembers();
                showPosts();   // a moderator's retractions count by `mods` (§2.8)
            }
        },
        [&](const ffi::event::RoomGeneration& g) {
            if (auto [hex, h] = held(g.room); h && g.held) {
                h->keyMissing = false;
                m_stateDirty = true;
                updateRoomRow(hex);
            }
        },
        [&](const ffi::event::RoomKeyMissing& k) {
            if (auto [hex, h] = held(k.room); h) {
                h->keyMissing = true;
                updateRoomRow(hex);
            }
        },
        [&](const ffi::event::RoomRefused& r) {
            auto [hex, h] = held(r.room);
            if (!h)
                return;
            if (r.refusal == ED3K_ROOM_MEMBER)
                h->notAdmitted = true;
            else if (r.refusal == ED3K_ROOM_BLOCKED)
                h->banned = true;
            updateRoomRow(hex);
        },
        [&](const ffi::event::RoomBanned& b) {
            auto [hex, h] = held(b.room);
            if (!h)
                return;
            if (m_invites.removeIf([&](const Invite& x) { return x.room == hex && x.author == bytesOf(b.member); }) > 0)
                emit inviteChanged();
            if (bytesOf(b.member) != h->key)
                return;
            h->banned = true;
            updateRoomRow(hex);
            emit notice(tr("%1: you were banned").arg(h->title.isEmpty() ? tr("Room") : h->title));
        },
        [](const auto&) {},
    }, ev);
#else
    Q_UNUSED(raw)
#endif
}

#ifdef QDONKEY_HAVE_PACKMULE
QString ChatController::holdNew(ffi::Engine& e, ffi::Now now, const QString& link, const QString& nick, QString* why)
{
    QByteArray seed(32, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(seed.data()), 8);
    const QByteArray linkUtf8 = link.toUtf8();
    const QByteArray nickUtf8 = nick.toUtf8();
    auto room = e.gwHold(now, viewOf(linkUtf8), key32(seed), viewOf(nickUtf8), {});
    if (!room) {
        *why = errorText(room.error());
        return {};
    }
    const QString hex = hexOf(room->bytes);
    if (!m_rooms.contains(hex)) {
        Held h;
        h.link = link;
        h.seed = seed;
        if (auto key = ffi::roomMemberKey(key32(seed)))
            h.key = bytesOf(*key);
        h.nick = nick;
        m_rooms.insert(hex, std::move(h));
        logInfo(QStringLiteral("chat: room %1 held").arg(hex.left(8)));
    }
    seed.fill(0);
    return hex;
}
#endif

QString ChatController::heldRoom(const QString& link) const
{
    const QString ident = linkIdent(link);
    for (auto it = m_rooms.cbegin(); it != m_rooms.cend(); ++it)
        if (linkIdent(it->link) == ident)
            return it.key();
    return {};
}

void ChatController::dropInvite(const QString& id)
{
    if (m_invites.removeIf([&](const Invite& i) { return i.id == id; }) > 0)
        emit inviteChanged();
}

void ChatController::answeredInvite(const Invite& inv, bool declined)
{
    // no secrets: post ids, and key/id of declined rooms
    QSettings s;
    QVariantMap seen = s.value(QStringLiteral("chat/invitesSeen")).toMap();
    const qint64 oldest = QDateTime::currentSecsSinceEpoch() - kInviteAge - 3600;
    seen.removeIf([oldest](const std::pair<const QString&, QVariant&>& e) { return e.second.toLongLong() < oldest; });
    seen.insert(inv.id, inv.sent);
    s.setValue(QStringLiteral("chat/invitesSeen"), seen);
    if (!declined)
        return;
    QStringList list = s.value(QStringLiteral("chat/invitesDeclined")).toStringList();
    list.append(linkIdent(inv.link));
    while (list.size() > kMaxDeclined)
        list.removeFirst();
    s.setValue(QStringLiteral("chat/invitesDeclined"), list);
}

void ChatController::onAppStateChanged(Qt::ApplicationState state)
{
    if (state == Qt::ApplicationSuspended)
        m_wasAway = true;
    if (!m_started || m_state == State::Off)
        return;
    if (state == Qt::ApplicationActive) {
        const bool away = std::exchange(m_wasAway, false);
        // the link died while the app was frozen, its socket with it
        // was: "connected" and silent until QUIC gave up
#ifdef QDONKEY_HAVE_PACKMULE
        if (away && m_state == State::Ready && LeafNode::instance().quietMs() > kFrozenMs) {
            renewLink();
            return;
        }
#endif
        // the leaf slept with the app: up again, then the gateway (holds renewed, since follows)
        Q_UNUSED(away)
        start();
    } else if (m_stateDirty) {
        saveState();   // before the system may end the app
    }
}

void ChatController::setState(State s, const QString& why)
{
    if (s == m_state && why == m_why)
        return;
    m_state = s;
    m_why = why;
    emit stateChanged();
}

bool ChatController::hold(const QString& room, Held& h)
{
#ifdef QDONKEY_HAVE_PACKMULE
    if (h.seed.size() != 32)
        return false;
    RoomReads::instance().start(room);   // new to this phone: its history is no news
    LeafNode::instance().post([this, room, link = h.link.toUtf8(), seed = h.seed, nick = h.nick.toUtf8(),
                               admit = h.admit](ffi::Engine& e, ffi::Now now) {
        auto r = e.gwHold(now, viewOf(link), key32(seed), viewOf(nick), spanOf(admit));
        if (!r) {
            logWarning(QStringLiteral("chat: room %1 not held (error %2)").arg(room.left(8)).arg(int(r.error())));
            emit notice(tr("A room was not held: %1").arg(errorText(r.error())));
        }
        readUnsent(room);   // of before an app restart
    });
    return true;
#else
    Q_UNUSED(room)
    Q_UNUSED(h)
    return false;
#endif
}

void ChatController::connectGateway()
{
#ifdef QDONKEY_HAVE_PACKMULE
    QHostInfo::abortHostLookup(std::exchange(m_lookup, -1));
    const auto gw = parseGateway(m_gateway);
    if (!gw || !LeafNode::instance().start()) {
        setState(State::Down, tr("no gateway"));
        return;
    }
    m_step.clear();
    setState(State::Connecting);
    if (QHostAddress ip; ip.setAddress(gw->host)) {
        dialGateway(gw->id, gw->port, {ip});
        return;
    }
    // a name: again at every dial, the address may have changed
    m_step = tr("Looking up the gateway's address...");
    emit stateChanged();
    m_lookup = QHostInfo::lookupHost(gw->host, this, [this, gw = *gw](const QHostInfo& info) {
        if (info.lookupId() != m_lookup)
            return;   // stopped or another gateway since
        m_lookup = -1;
        if (info.addresses().isEmpty()) {
            logWarning(QStringLiteral("chat: gateway %1 not found: %2").arg(gw.host, info.errorString()));
            setState(State::Down, tr("the gateway's name was not found"));
            scheduleReconnect();
            return;
        }
        m_step.clear();
        emit stateChanged();
        dialGateway(gw.id, gw.port, info.addresses());
    });
#endif
}

void ChatController::dialGateway(const QByteArray& id, quint16 port, const QList<QHostAddress>& ips)
{
#ifdef QDONKEY_HAVE_PACKMULE
    ffi::Source s;
    std::copy_n(reinterpret_cast<const std::uint8_t*>(id.constData()), 16, s.id.bytes.begin());
    m_gatewayNodes.clear();
    for (const QHostAddress& ip : ips) {   // the first of each family
        const bool v4 = ip.protocol() == QAbstractSocket::IPv4Protocol;
        auto& ep = v4 ? s.ep4 : s.ep6;
        const QString at = (v4 ? ip.toString() : u'[' + ip.toString() + u']') + u':' + QString::number(port);
        m_gatewayNodes << QString::fromLatin1(id.toHex()) + u'@' + at;
        if (!ep)
            ep = LeafNode::parseEndpoint(at);
    }
    // ToDo: UnifiedPush endpoint (gwSetPush, gateway.md §5) once the app has a push distributor
    LeafNode::instance().post([this, s](ffi::Engine& e, ffi::Now now) {
        if (auto ok = e.gwConnect(now, s); !ok) {
            logWarning(QStringLiteral("chat: gateway dial failed (error %1)").arg(int(ok.error())));
            setState(State::Down, errorText(ok.error()));
            scheduleReconnect();
        }
    });
#else
    Q_UNUSED(id)
    Q_UNUSED(port)
    Q_UNUSED(ips)
#endif
}

void ChatController::scheduleReconnect()
{
    if (m_state == State::Off || m_reconnect.isActive()
        || QGuiApplication::applicationState() != Qt::ApplicationActive)
        return;   // the next foreground connects
    m_backoffMs = std::clamp(m_backoffMs * 2, kBackoffFirstMs, kBackoffMaxMs);
    m_reconnect.start(m_backoffMs);
}

void ChatController::renewLink()
{
#ifdef QDONKEY_HAVE_PACKMULE
    logInfo(QStringLiteral("chat: nothing heard from the gateway, connecting anew"));
    LeafNode::instance().suspend();
    m_reconnect.stop();
    connectGateway();   // starts the leaf
#endif
}

void ChatController::readUnsent(const QString& room)
{
#ifdef QDONKEY_HAVE_PACKMULE
    LeafNode::instance().post([this, room](ffi::Engine& e, ffi::Now now) {
        const int n = int(e.gwUnsent(now, ffi::Room{bytes16(room)}).value_or(0));
        if (n > 0 && !m_slowSend.isActive())
            m_slowSend.start();
        if (n == m_unsent.value(room))
            return;
        if (n > 0)
            m_unsent.insert(room, n);
        else
            m_unsent.remove(room);
        if (room == m_current)
            emit sendingChanged();
    });
#else
    Q_UNUSED(room)
#endif
}

void ChatController::onSlowSend()
{
#ifdef QDONKEY_HAVE_PACKMULE
    if (m_unsent.isEmpty() || m_state != State::Ready) {   // else the next GwReady sends them
        m_slowTwice = false;
        return;
    }
    if (LeafNode::instance().quietMs() >= kSlowSendMs - 500) {
        m_slowTwice = false;
        renewLink();
    } else if (std::exchange(m_slowTwice, !m_slowTwice)) {
        connectGateway();   // the socket is alive, the exchange isn't
    }
    m_slowSend.start();
#endif
}

void ChatController::solvePuzzle(const QByteArray& gateway, quint32 epoch, quint32 bits)
{
#ifdef QDONKEY_HAVE_PACKMULE
    if (m_puzzleCancel)
        m_puzzleCancel->store(true);
    const QByteArray account = LeafNode::instance().nodeKey();
    if (account.size() != 32 || gateway.size() != 16) {
        setState(State::Down, tr("no node key"));
        return;
    }
    logInfo(QStringLiteral("chat: new account, puzzle of %1 bits").arg(bits));
    m_puzzleProgress = 0;
    m_puzzleTried = 0;
    m_puzzleMs = 0;
    m_puzzleExpected = std::ldexp(1.0, int(std::min<quint32>(bits, 60)));
    setState(State::Puzzle);
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    m_puzzleCancel = cancel;
    ffi::NodeId gw;
    std::copy_n(reinterpret_cast<const std::uint8_t*>(gateway.constData()), 16, gw.bytes.begin());
    const ffi::Key32 acc = key32(account);
    QPointer<ChatController> self(this);
    QThread* t = QThread::create([self, cancel, acc, gw, epoch, bits] {
        const double expected = std::ldexp(1.0, int(std::min<quint32>(bits, 60)));
        QElapsedTimer age;
        age.start();
        for (std::uint64_t start = 1; !cancel->load(); start += kPuzzleChunk) {
            const auto r = ffi::gwPuzzleSolve(acc, gw, epoch, bits, start, kPuzzleChunk);
            if (cancel->load())
                return;
            if (!r || *r) {
                const bool ok = r.has_value();
                const std::uint64_t nonce = ok ? **r : 0;
                QMetaObject::invokeMethod(self, [self, ok, nonce, epoch] {
                    if (!self)
                        return;
                    if (!ok) {
                        self->setState(State::Down, tr("the account puzzle failed"));
                        return;
                    }
                    logInfo(QStringLiteral("chat: puzzle solved"));
                    self->m_step = tr("Puzzle solved, creating the account at the gateway...");
                    self->setState(State::Connecting);
                    LeafNode::instance().post([nonce, epoch](ffi::Engine& e, ffi::Now now) { (void)e.gwSetPuzzle(now, nonce, epoch); });
                });
                return;
            }
            const double tried = double(start - 1 + kPuzzleChunk);
            const double progress = std::min(0.99, 1.0 - std::exp(-tried / expected));
            QMetaObject::invokeMethod(self, [self, cancel, progress, tried, ms = age.elapsed()] {
                if (self && !cancel->load() && self->m_state == State::Puzzle) {
                    self->m_puzzleProgress = progress;
                    self->m_puzzleTried = tried;
                    self->m_puzzleMs = ms;
                    emit self->stateChanged();
                }
            });
        }
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start(QThread::LowPriority);
#else
    Q_UNUSED(gateway)
    Q_UNUSED(epoch)
    Q_UNUSED(bits)
#endif
}

void ChatController::loadRooms()
{
    const QByteArray raw = platform::secret(kRoomsSecret).value_or(QByteArray());
    const QCborArray list = QCborValue::fromCbor(raw).toArray();
    for (const QCborValue& v : list) {
        const QCborMap m = v.toMap();
        Held h;
        const QString room = m.value(QStringLiteral("room")).toString();
        h.link = m.value(QStringLiteral("link")).toString();
        h.seed = m.value(QStringLiteral("seed")).toByteArray();
        h.nick = m.value(QStringLiteral("nick")).toString();
        h.admit = m.value(QStringLiteral("admit")).toByteArray();
        h.title = m.value(QStringLiteral("title")).toString();
        h.chatPeer = m.value(QStringLiteral("chatPeer")).toByteArray();
        h.chatFrom = m.value(QStringLiteral("chatFrom")).toString();
        if (room.size() != 32 || h.link.isEmpty() || h.seed.size() != 32)
            continue;
#ifdef QDONKEY_HAVE_PACKMULE
        if (auto key = ffi::roomMemberKey(key32(h.seed)))
            h.key = bytesOf(*key);
#endif
        m_rooms.insert(room, std::move(h));
        updateRoomRow(room);
    }
}

void ChatController::saveRooms() const
{
    // links (s = a credential) and member key seeds: the secret store only
    QCborArray list;
    for (auto it = m_rooms.cbegin(); it != m_rooms.cend(); ++it) {
        QCborMap m;
        m.insert(QStringLiteral("room"), it.key());
        m.insert(QStringLiteral("link"), it->link);
        m.insert(QStringLiteral("seed"), it->seed);
        m.insert(QStringLiteral("nick"), it->nick);
        m.insert(QStringLiteral("admit"), it->admit);
        m.insert(QStringLiteral("title"), it->title);
        if (!it->chatPeer.isEmpty()) {
            m.insert(QStringLiteral("chatPeer"), it->chatPeer);
            m.insert(QStringLiteral("chatFrom"), it->chatFrom);
        }
        list.append(m);
    }
    if (!platform::setSecret(kRoomsSecret, list.toCborValue().toCbor()))
        logWarning(QStringLiteral("chat: rooms not saved (secret store)"));
}

void ChatController::loadState()
{
#ifdef QDONKEY_HAVE_PACKMULE
    QFile f(statePath());
    QByteArray key = platform::secret(kStateKeySecret).value_or(QByteArray());
    if (key.size() != 32 || !f.open(QIODevice::ReadOnly))
        return;
    QByteArray blob = f.readAll();
    auto data = std::span(reinterpret_cast<std::uint8_t*>(blob.data()), std::size_t(blob.size()));
    const bool opened = ffi::roomMediaCrypt(key32(key), 0, data).has_value();
    key.fill(0);
    if (!opened)
        return;
    LeafNode::instance().post([blob](ffi::Engine& e, ffi::Now now) mutable {
        // an error drops the blob: the rooms wait for a wrap as new
        if (auto ok = e.statePut(now, ffi::State::GwRooms, spanOf(blob)); !ok)
            logWarning(QStringLiteral("chat: room state not taken (error %1)").arg(int(ok.error())));
        blob.fill(0);
    });
#endif
}

void ChatController::saveState()
{
#ifdef QDONKEY_HAVE_PACKMULE
    if (!m_started)
        return;
    LeafNode::instance().post([this](ffi::Engine& e, ffi::Now now) {
        auto blob = e.stateGet(now, ffi::State::GwRooms);
        if (!blob)
            return;
        // a fresh key each save: ChaCha20 with the zero nonce of roomMediaCrypt
        QByteArray key(32, Qt::Uninitialized);
        QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(key.data()), 8);
        QByteArray sealed(reinterpret_cast<const char*>(blob->bytes().data()), qsizetype(blob->size()));
        auto data = std::span(reinterpret_cast<std::uint8_t*>(sealed.data()), std::size_t(sealed.size()));
        if (!ffi::roomMediaCrypt(key32(key), 0, data))
            return;
        QDir().mkpath(QFileInfo(statePath()).absolutePath());
        QSaveFile f(statePath());
        if (!f.open(QIODevice::WriteOnly) || f.write(sealed) != sealed.size()) {
            logWarning(QStringLiteral("chat: room state not written"));
            return;
        }
        if (!platform::setSecret(kStateKeySecret, key)) {
            f.cancelWriting();
            logWarning(QStringLiteral("chat: room state not saved (secret store)"));
            return;
        }
        key.fill(0);
        if (f.commit())
            m_stateDirty = false;
    });
#endif
}

void ChatController::changePost(const QString& post, const std::optional<QString>& text)
{
#ifdef QDONKEY_HAVE_PACKMULE
    if (!m_rooms.contains(m_current) || QByteArray::fromHex(post.toLatin1()).size() != 16)
        return;
    // a post of an earlier run, that the core may not hold: an own one, or a moderator takes it back
    quint64 sent = 0;
    const Held& h = m_rooms[m_current];
    for (const QCborMap& p : h.posts)
        if (p.value(QStringLiteral("id")).toString() == post && !p.contains(QStringLiteral("edits"))
            && (p.value(QStringLiteral("mine")).toBool()
                || (!text && mayRetract(h, base32(h.key), p.value(QStringLiteral("author")).toString()))))
            sent = quint64(p.value(QStringLiteral("sent")).toInteger());
    // one shown from RoomHistory
    if (const QVariantMap row = m_postRows->byKey(post); sent == 0 && !h.postIds.contains(post)
        && (row.value(QStringLiteral("mine")).toBool()
            || (!text && mayRetract(h, base32(h.key), row.value(QStringLiteral("author")).toString()))))
        sent = row.value(QStringLiteral("sent")).toULongLong();
    // the change comes back as RoomPost (gateway key)
    LeafNode::instance().post([this, r = bytes16(m_current), target = bytes16(post), text, sent](ffi::Engine& e, ffi::Now now) {
        const QByteArray utf8 = text.value_or(QString()).toUtf8();
        const auto ok = e.gwChange(now, ffi::Room{r}, target, text ? std::optional(viewOf(utf8)) : std::nullopt, sent);
        if (!ok)
            emit notice(ok.error() == ffi::Error::Denied ? tr("Too late to change this message")
                                                         : tr("Not changed: %1").arg(errorText(ok.error())));
    });
#else
    Q_UNUSED(post)
    Q_UNUSED(text)
#endif
}

void ChatController::readEditLimits(const QString& room)
{
#ifdef QDONKEY_HAVE_PACKMULE
    LeafNode::instance().post([this, room](ffi::Engine& e, ffi::Now now) {
        const auto l = e.gwEditLimits(now, ffi::Room{bytes16(room)});
        const auto it = m_rooms.find(room);
        if (!l || it == m_rooms.end() || (it->editSecs == l->editSecs && it->retractSecs == l->retractSecs))
            return;
        it->editSecs = l->editSecs;
        it->retractSecs = l->retractSecs;
        updateRoomRow(room);
        if (room == m_current)
            showPosts();
    });
#else
    Q_UNUSED(room)
#endif
}

bool ChatController::changeCounts(const Held& h, const QCborMap& change, const QCborMap& target)
{
    const auto field = [](const QCborMap& m, const char* k) { return m.value(QLatin1StringView(k)); };
    if (!change.contains(QStringLiteral("edits")) || target.contains(QStringLiteral("edits"))
        || field(change, "edits") != field(target, "id"))
        return false;
    const qint64 after = field(change, "sent").toInteger() - field(target, "sent").toInteger();
    // a moderator's retraction: any time
    if (after >= 0 && field(change, "retract").toBool()
        && mayRetract(h, field(change, "author").toString(), field(target, "author").toString()))
        return true;
    if (field(change, "author") != field(target, "author"))
        return false;
    const qint64 window = field(change, "retract").toBool() ? h.retractSecs : h.editSecs;
    return window > 0 && after >= 0 && after <= window;
}

bool ChatController::mayRetract(const Held& h, const QString& member, const QString& author)
{
    const auto isMod = [&h](const QString& key) {
        const auto raw = fromBase32(key);
        return raw && h.mods.contains(*raw);
    };
    return isMod(member) && (member == author || !isMod(author));
}

QCborMap ChatController::targetOf(const Held& h, const QCborMap& change)
{
    if (!change.contains(QStringLiteral("edits")))
        return {};
    const auto it = std::ranges::find_if(h.posts, [&](const QCborMap& p) { return changeCounts(h, change, p); });
    return it == h.posts.end() ? QCborMap() : *it;
}

bool ChatController::hiddenChange(const Held& h, const QCborMap& post)
{
    return post.contains(QStringLiteral("edits"))
        && (!h.postIds.contains(post.value(QStringLiteral("edits")).toString()) || !targetOf(h, post).isEmpty());
}

QCborMap ChatController::shownPost(const Held& h, const QCborMap& post)
{
    QCborMap last;
    const auto key = [](const QCborMap& m) {
        return std::pair(m.value(QStringLiteral("sent")).toInteger(), m.value(QStringLiteral("id")).toString());
    };
    QCborMap out = post;
    for (const QCborMap& c : h.posts) {
        if (!changeCounts(h, c, post))
            continue;
        if (c.value(QStringLiteral("retract")).toBool()) {   // final
            out.insert(QStringLiteral("text"), QString());
            out.insert(QStringLiteral("retracted"), true);
            return out;
        }
        // the latest `sent`, of equal ones the higher id
        const auto [sent, id] = key(c);
        const auto [lastSent, lastId] = key(last);
        if (last.isEmpty() || sent > lastSent || (sent == lastSent && id > lastId))
            last = c;
    }
    if (!last.isEmpty()) {
        out.insert(QStringLiteral("text"), last.value(QStringLiteral("text")));
        out.insert(QStringLiteral("edited"), true);
    }
    return out;
}

QCborArray ChatController::shownPosts(const Held& h)
{
    QCborArray rows;
    // only rooms with changes pay for them
    QSet<QString> changed;
    for (const QCborMap& p : h.posts)
        if (p.contains(QStringLiteral("edits")))
            changed.insert(p.value(QStringLiteral("edits")).toString());
    for (const QCborMap& p : h.posts) {
        if (p.contains(QStringLiteral("edits"))) {
            if (!hiddenChange(h, p))
                rows.append(p);
        } else {
            rows.append(changed.contains(p.value(QStringLiteral("id")).toString()) ? shownPost(h, p) : p);
        }
    }
    return rows;
}

void ChatController::showPosts()
{
    const auto it = m_rooms.constFind(m_current);
    if (it == m_rooms.cend()) {
        m_postRows->setRows({});
        return;
    }
    QList<QCborMap> rows;
    const QString me = base32(it->key);
    for (const QCborValue& v : RoomHistory::instance().posts(m_current)) {
        QCborMap p = v.toMap();
        if (it->postIds.contains(p.value(QStringLiteral("id")).toString()))
            continue;
        p.insert(QStringLiteral("mine"), p.value(QStringLiteral("author")).toString() == me);
        rows.append(p);
    }
    for (const QCborValue& v : shownPosts(*it))
        rows.append(v.toMap());
    std::ranges::stable_sort(rows, {}, postOrder);
    QCborArray sorted;
    for (const QCborMap& p : std::as_const(rows))
        sorted.append(p);
    m_postRows->setRows(sorted);
}

void ChatController::keepPosts()
{
    m_keep.stop();
    for (const QString& room : std::exchange(m_toKeep, {})) {
        const auto it = m_rooms.constFind(room);
        if (it == m_rooms.cend())
            continue;
        QCborArray posts;
        for (const QCborValue& v : shownPosts(*it))
            if (!v.toMap().contains(QStringLiteral("edits")))   // one that doesn't count may yet
                posts.append(v);
        RoomHistory::instance().merge(room, posts);
    }
}

void ChatController::updateRoomRow(const QString& room)
{
    const auto it = m_rooms.constFind(room);
    if (it == m_rooms.cend())
        return;
    if (!it->key.isEmpty())
        OwnKeys::instance().add(base32(it->key));
    m_roomRows->mergeRows(QCborArray{roomRow(room, *it)});
    if (room == m_current)
        emit currentChanged();
}

bool ChatController::isSeen(const QString& room) const
{
    return !room.isEmpty() && room == m_current && m_reading && AppFront::instance().inFront();
}

void ChatController::readShown()
{
    const auto it = m_rooms.constFind(m_current);
    if (it == m_rooms.cend() || !isSeen(m_current))
        return;
    QList<RoomReads::Post> posts;
    for (const QCborMap& p : it->posts)
        posts.append({p.value(QStringLiteral("id")).toString(), p.value(QStringLiteral("sent")).toInteger()});
    RoomReads::instance().markRead(m_current, posts);
}

void ChatController::applyMembers()
{
    QCborArray rows;
    if (const auto it = m_rooms.constFind(m_current); it != m_rooms.cend()) {
        for (auto m = it->members.cbegin(); m != it->members.cend(); ++m) {
            QCborMap row;
            row.insert(QStringLiteral("key"), base32(m.key()));
            row.insert(QStringLiteral("nick"), m->nick.isEmpty() ? QString::fromLatin1(m->id.toHex().left(8)) : m->nick);
            row.insert(QStringLiteral("moderator"), it->mods.contains(m.key()));
            row.insert(QStringLiteral("invites"), m->invites && m.key() != it->key);
            rows.append(row);
        }
    }
    m_memberRows->setRows(rows);
}

QCborMap ChatController::roomRow(const QString& room, const Held& h) const
{
    QCborMap row;
    row.insert(QStringLiteral("room"), room);
    row.insert(QStringLiteral("title"), h.title.isEmpty() ? RoomFinder::nameOf(h.link) : h.title);
    row.insert(QStringLiteral("hasInfo"), h.hasInfo || !h.title.isEmpty());
    row.insert(QStringLiteral("about"), h.about);
    // which room it is, without a secret
    row.insert(QStringLiteral("link"), QString(QStringLiteral("ed3k:room?") + RoomFinder::keyOf(h.link)));
    row.insert(QStringLiteral("nick"), h.nick);
    row.insert(QStringLiteral("closed"), h.closed);
    row.insert(QStringLiteral("sealed"), h.closed || eMule::RoomIdentity::sealedFromGateway(h.link));   // at the gateway
    row.insert(QStringLiteral("moderated"), h.moderated);
    row.insert(QStringLiteral("moderator"), h.mods.contains(h.key));
    QCborArray mods;
    for (const QByteArray& m : h.mods)
        mods.append(base32(m));
    row.insert(QStringLiteral("mods"), mods);   // as a core's room row
    row.insert(QStringLiteral("joined"), h.joined);
    row.insert(QStringLiteral("unread"), m_unread.count(room));
    row.insert(QStringLiteral("notAdmitted"), h.notAdmitted);
    row.insert(QStringLiteral("keyMissing"), h.keyMissing);
    row.insert(QStringLiteral("banned"), h.banned);
    row.insert(QStringLiteral("memberCount"), h.members.size());
    row.insert(QStringLiteral("memberKey"), base32(h.key));
    row.insert(QStringLiteral("editSecs"), qint64(h.editSecs));
    row.insert(QStringLiteral("retractSecs"), qint64(h.retractSecs));
    row.insert(QStringLiteral("privateChat"), !h.chatPeer.isEmpty());
    row.insert(QStringLiteral("notAlone"), !h.chatPeer.isEmpty() && h.members.size() - (h.members.contains(h.key) ? 1 : 0) > 1);
    return row;
}

} // namespace qdonkey
