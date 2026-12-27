#include "core/RoomReads.h"

#include <QByteArray>
#include <QDateTime>
#include <QSettings>
#include <QVariantMap>

#include <algorithm>
#include <functional>

namespace qdonkey {

namespace {

/// ids are kept this far back: a post may come late, or only another core has it
constexpr qint64 kWindowSecs = 24 * 3600;
/// a member key's clock is rounded and shifted (room.md §1.1)
constexpr qint64 kClockSecs = 600;
constexpr int kMaxIds = 500;
constexpr int kMaxRooms = 300;
constexpr int kIdBytes = 16;

QString groupOf()
{
    return QStringLiteral("rooms/read");
}

QString keyOf(const QString& room)
{
    return groupOf() + u'/' + room;
}

qint64 now()
{
    return QDateTime::currentSecsSinceEpoch();
}

} // namespace

RoomReads& RoomReads::instance()
{
    static RoomReads self;
    return self;
}

bool RoomReads::knows(const QString& room) const
{
    return find(room) != nullptr;
}

void RoomReads::start(const QString& room, const QList<Post>& posts)
{
    if (room.isEmpty() || knows(room))
        return;
    prune();
    m_none.remove(room);
    Mark& mark = m_marks[room];
    mark.from = now() - kClockSecs;
    add(room, mark, posts);
    save(room, mark);
    emit changed(room);
}

bool RoomReads::isRead(const QString& room, const Post& post) const
{
    const Mark* m = find(room);
    return m && (post.sent < m->from || m->ids.contains(post.id));
}

void RoomReads::markRead(const QString& room, const QList<Post>& posts)
{
    if (!knows(room)) {
        start(room, posts);
        return;
    }
    if (std::ranges::all_of(posts, [&](const Post& p) { return isRead(room, p); }))
        return;
    Mark& mark = *find(room);
    add(room, mark, posts);
    save(room, mark);
    emit changed(room);
}

qint64 RoomReads::since(const QString& room) const
{
    const Mark* m = find(room);
    return m ? m->from : now() - kWindowSecs;
}

void RoomReads::reload()
{
    m_marks.clear();
    m_none.clear();
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

RoomReads::Mark* RoomReads::find(const QString& room) const
{
    if (const auto it = m_marks.find(room); it != m_marks.end())
        return &it.value();
    if (room.isEmpty() || m_none.contains(room))
        return nullptr;
    const QVariantMap kept = QSettings().value(keyOf(room)).toMap();
    if (kept.isEmpty()) {
        m_none.insert(room);
        return nullptr;
    }
    Mark m;
    m.from = kept.value(QStringLiteral("from")).toLongLong();
    const QByteArray ids = kept.value(QStringLiteral("ids")).toByteArray();
    const QVariantList sent = kept.value(QStringLiteral("sent")).toList();
    for (qsizetype i = 0; i < sent.size() && (i + 1) * kIdBytes <= ids.size(); ++i)
        m.ids.insert(QString::fromLatin1(ids.mid(i * kIdBytes, kIdBytes).toHex()), sent.at(i).toLongLong());
    return &m_marks.insert(room, m).value();
}

void RoomReads::add(const QString&, Mark& mark, const QList<Post>& posts)
{
    const qint64 limit = now();   // a clock ahead of ours must not hide what others send
    qint64 newest = 0;
    for (const Post& p : posts) {
        mark.ids.insert(p.id, p.sent);
        newest = std::max(newest, std::min(p.sent, limit));
    }
    mark.from = std::max(mark.from, newest - kWindowSecs);
    if (mark.ids.size() > kMaxIds) {
        QList<qint64> times = mark.ids.values();
        std::ranges::nth_element(times, times.begin() + kMaxIds, std::greater());
        mark.from = std::max(mark.from, std::min(times.at(kMaxIds), limit) + 1);
    }
    mark.ids.removeIf([&](const auto& it) { return it.value() < mark.from; });
}

void RoomReads::prune()
{
    QSettings s;
    s.beginGroup(groupOf());
    const QStringList rooms = s.childKeys();
    if (rooms.size() < kMaxRooms)
        return;
    QString oldest;
    qint64 from = 0;
    for (const QString& room : rooms) {
        const qint64 f = s.value(room).toMap().value(QStringLiteral("from")).toLongLong();
        if (oldest.isEmpty() || f < from) {
            oldest = room;
            from = f;
        }
    }
    s.remove(oldest);
    m_marks.remove(oldest);
}

void RoomReads::save(const QString& room, const Mark& mark)
{
    QByteArray ids;
    QVariantList sent;
    for (auto it = mark.ids.cbegin(); it != mark.ids.cend(); ++it) {
        const QByteArray raw = QByteArray::fromHex(it.key().toLatin1());
        if (raw.size() != kIdBytes)
            continue;
        ids += raw;
        sent += it.value();
    }
    QSettings().setValue(keyOf(room), QVariantMap{{QStringLiteral("from"), mark.from},
                                                  {QStringLiteral("ids"), ids},
                                                  {QStringLiteral("sent"), sent}});
}

// ---------------------------------------------------------------------------
// UnreadPosts
// ---------------------------------------------------------------------------

bool UnreadPosts::add(const QString& room, const RoomReads::Post& post)
{
    if (RoomReads::instance().isRead(room, post) || m_rooms.value(room).contains(post.id))
        return false;
    m_rooms[room].insert(post.id, post.sent);
    return true;
}

bool UnreadPosts::remove(const QString& room, const QString& id)
{
    const auto it = m_rooms.find(room);
    return it != m_rooms.end() && it->remove(id);
}

bool UnreadPosts::set(const QString& room, const QList<RoomReads::Post>& posts)
{
    const int before = count(room);
    m_rooms.remove(room);
    for (const RoomReads::Post& p : posts)
        add(room, p);
    return count(room) != before;
}

bool UnreadPosts::dropRead(const QString& room)
{
    const auto it = m_rooms.find(room);
    if (it == m_rooms.end())
        return false;
    return it->removeIf([&](const auto& p) { return RoomReads::instance().isRead(room, {p.key(), p.value()}); }) > 0;
}

} // namespace qdonkey
