#include "core/RoomHistory.h"

#include "core/AppFront.h"
#include "core/Log.h"
#include "models/PostOrder.h"
#include "platform/Platform.h"

#ifdef QDONKEY_HAVE_PACKMULE
#include "ed3k.h"
#endif

#include <QCborValue>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <utility>

namespace qdonkey {

namespace {

const QString kKeySecret = QStringLiteral("rooms/historyKey");
constexpr int kSaveMs = 3000;
constexpr qsizetype kMaxPosts = 10'000;     ///< of a room, as an owner can set at most
constexpr qsizetype kMaxOnDisk = 1000;      ///< the newest
constexpr qint64 kMinHours = 24, kMaxHours = 720;   // room.md §2.1
constexpr qsizetype kKeyBytes = 32, kSaltBytes = 16, kMacBytes = 32;

QString folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/rooms");
}

QString pathOf(const QString& name)
{
    return folder() + u'/' + name + QStringLiteral(".dat");
}

/// A room is 32 hex digits: nothing else becomes a file name
bool isRoom(const QString& room)
{
    return room.size() == 32
        && std::ranges::all_of(room, [](QChar c) { return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f'); });
}

QString listName(const QString& core)
{
    return QStringLiteral("list-")
        + QString::fromLatin1(QCryptographicHash::hash(core.toUtf8(), QCryptographicHash::Sha256).first(16).toHex());
}

QString idOf(const QCborMap& post)
{
    return post.value(QStringLiteral("id")).toString();
}

QByteArray macOf(const QByteArray& master, const QByteArray& text)
{
    return QMessageAuthenticationCode::hash(text, master, QCryptographicHash::Sha256);
}

/// ChaCha20 in place; its nonce is zero, so each file write has a key of its own (@p salt)
bool crypt(const QByteArray& master, const QByteArray& salt, QByteArray& data)
{
#ifdef QDONKEY_HAVE_PACKMULE
    const QByteArray key = macOf(master, QByteArrayLiteral("file key") + salt);
    return ed3k_room_media_crypt(reinterpret_cast<const uint8_t*>(key.constData()), 0,
                                 reinterpret_cast<uint8_t*>(data.data()), size_t(data.size())) == 0;
#else
    // no cipher in this build: memory only
    Q_UNUSED(master)
    Q_UNUSED(salt)
    Q_UNUSED(data)
    return false;
#endif
}

} // namespace

RoomHistory& RoomHistory::instance()
{
    static auto* self = new RoomHistory;   // lives as long as the app
    return *self;
}

QCborArray RoomHistory::posts(const QString& room)
{
    QCborArray out;
    if (room.isEmpty())
        return out;
    Room& r = roomOf(room);
    prune(r);
    for (const QCborMap& p : sorted(r))
        out.append(p);
    return out;
}

void RoomHistory::merge(const QString& room, const QCborArray& posts)
{
    if (room.isEmpty() || posts.isEmpty())
        return;
    Room& r = roomOf(room);
    bool changed = false;
    for (const QCborValue& v : posts) {
        QCborMap p = v.toMap();
        p.remove(QStringLiteral("mine"));
        const QString id = idOf(p);
        if (id.isEmpty())
            continue;
        QCborMap& known = r.posts[id];
        // a gateway's posts come without their file
        if (const QString media = QStringLiteral("media");
            !p.contains(media) && known.contains(media) && !p.value(QStringLiteral("retracted")).toBool())
            p.insert(media, known.value(media));
        if (known == p)
            continue;
        known = p;
        changed = true;
    }
    if (!changed)
        return;
    prune(r);
    touch(r.dirty);
}

void RoomHistory::remove(const QString& room, const QSet<QString>& ids)
{
    if (room.isEmpty())
        return;
    Room& r = roomOf(room);
    if (r.posts.removeIf([&](const auto& it) { return ids.contains(it.key()); }) > 0)
        touch(r.dirty);
}

void RoomHistory::forget(const QString& room)
{
    m_rooms.remove(room);
    if (isRoom(room))
        QFile::remove(pathOf(room));
}

void RoomHistory::setKeepHours(const QString& room, qint64 hours)
{
    if (room.isEmpty() || hours <= 0)
        return;
    Room& r = roomOf(room);
    if (r.keepHours == hours)
        return;
    r.keepHours = hours;
    if (!r.posts.isEmpty())
        touch(r.dirty);
}

QCborArray RoomHistory::rooms(const QString& core)
{
    auto it = m_lists.find(core);
    if (it == m_lists.end())
        it = m_lists.insert(core, List{.rooms = read(listName(core)).value(QStringLiteral("rooms")).toArray()});
    return it->rooms;
}

void RoomHistory::setRooms(const QString& core, const QCborArray& rooms)
{
    QCborArray kept;
    for (const QCborValue& v : rooms) {
        QCborMap m = v.toMap();
        m.remove(QStringLiteral("link"));   // may carry the room's secret
        kept.append(m);
    }
    if (this->rooms(core) == kept)
        return;
    List& list = m_lists[core];
    list.rooms = kept;
    touch(list.dirty);
}

void RoomHistory::save()
{
    m_save.stop();
    for (auto it = m_lists.begin(); it != m_lists.end(); ++it)
        if (std::exchange(it->dirty, false))
            write(listName(it.key()), QCborMap{{QStringLiteral("rooms"), it->rooms}});
    for (auto it = m_rooms.begin(); it != m_rooms.end(); ++it) {
        if (!it->dirty || !isRoom(it.key()))
            continue;
        it->dirty = false;
        prune(*it);
        QList<QCborMap> rows = sorted(*it);
        if (rows.size() > kMaxOnDisk)
            rows = rows.last(kMaxOnDisk);
        QCborArray posts;
        for (const QCborMap& p : std::as_const(rows))
            posts.append(p);
        write(it.key(), QCborMap{{QStringLiteral("keepHours"), it->keepHours}, {QStringLiteral("posts"), posts}});
    }
}

void RoomHistory::reload(bool wipe)
{
    if (wipe)
        QDir(folder()).removeRecursively();
    else
        save();
    m_save.stop();
    m_rooms.clear();
    m_lists.clear();
    m_master.clear();
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

RoomHistory::RoomHistory()
{
    m_save.setSingleShot(true);
    m_save.setInterval(kSaveMs);
    connect(&m_save, &QTimer::timeout, this, &RoomHistory::save);
    // the system may end an app that went away
    connect(&AppFront::instance(), &AppFront::changed, this, [this](bool front) {
        if (!front)
            save();
    });
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, &RoomHistory::save);
    dropOldFiles();
}

RoomHistory::Room& RoomHistory::roomOf(const QString& room)
{
    if (const auto it = m_rooms.find(room); it != m_rooms.end())
        return *it;
    Room r;
    if (isRoom(room)) {
        const QCborMap kept = read(room);
        r.keepHours = kept.value(QStringLiteral("keepHours")).toInteger();
        for (const QCborValue& v : kept.value(QStringLiteral("posts")).toArray())
            if (const QCborMap p = v.toMap(); !idOf(p).isEmpty())
                r.posts.insert(idOf(p), p);
    }
    return *m_rooms.insert(room, r);
}

void RoomHistory::prune(Room& r)
{
    const qint64 oldest = QDateTime::currentSecsSinceEpoch() - std::clamp(r.keepHours, kMinHours, kMaxHours) * 3600;
    const auto sentOf = [](const QCborMap& p) { return p.value(QStringLiteral("sent")).toInteger(); };
    r.posts.removeIf([&](const auto& it) { return sentOf(it.value()) < oldest; });
    if (r.posts.size() <= kMaxPosts)
        return;
    const QList<QCborMap> rows = sorted(r);
    for (const QCborMap& p : rows.first(rows.size() - kMaxPosts))
        r.posts.remove(idOf(p));
}

QList<QCborMap> RoomHistory::sorted(const Room& r)
{
    QList<QCborMap> rows = r.posts.values();
    // the hash has no order: equal times by id, the same at each call
    std::ranges::sort(rows, {}, [](const QCborMap& p) { return std::pair(postOrder(p), idOf(p)); });
    return rows;
}

void RoomHistory::touch(bool& dirty)
{
    dirty = true;
    if (!m_save.isActive())
        m_save.start();
}

void RoomHistory::dropOldFiles()
{
    const QDateTime oldest = QDateTime::currentDateTimeUtc().addSecs(-kMaxHours * 3600);
    const QFileInfoList files = QDir(folder()).entryInfoList({QStringLiteral("*.dat")}, QDir::Files);
    for (const QFileInfo& f : files)
        if (f.lastModified() < oldest)
            QFile::remove(f.absoluteFilePath());
}

QByteArray RoomHistory::master() const
{
    if (m_master.size() == kKeyBytes)
        return m_master;
    m_master = platform::secret(kKeySecret).value_or(QByteArray());
    if (m_master.size() == kKeyBytes)
        return m_master;
    QByteArray key(kKeyBytes, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(key.data()), kKeyBytes / 4);
    m_master = platform::setSecret(kKeySecret, key) ? key : QByteArray();
    return m_master;
}

QCborMap RoomHistory::read(const QString& name) const
{
    QFile f(pathOf(name));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    // salt, MAC of all else, sealed CBOR
    const QByteArray all = f.readAll();
    const QByteArray key = master();
    if (key.isEmpty() || all.size() <= kSaltBytes + kMacBytes)
        return {};
    const QByteArray salt = all.first(kSaltBytes);
    QByteArray data = all.sliced(kSaltBytes + kMacBytes);
    if (macOf(key, name.toUtf8() + salt + data) != all.sliced(kSaltBytes, kMacBytes) || !crypt(key, salt, data))
        return {};   // of another install, or damaged
    return QCborValue::fromCbor(data).toMap();
}

bool RoomHistory::write(const QString& name, const QCborMap& content) const
{
    const QByteArray key = master();
    if (key.isEmpty())
        return false;
    QByteArray salt(kSaltBytes, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(salt.data()), kSaltBytes / 4);
    QByteArray data = content.toCborValue().toCbor();
    if (!crypt(key, salt, data))
        return false;
    QDir().mkpath(folder());
    QSaveFile f(pathOf(name));
    const QByteArray all = salt + macOf(key, name.toUtf8() + salt + data) + data;
    if (!f.open(QIODevice::WriteOnly) || f.write(all) != all.size() || !f.commit()) {
        logWarning(QStringLiteral("rooms: history not written"));
        return false;
    }
    return true;
}

} // namespace qdonkey
