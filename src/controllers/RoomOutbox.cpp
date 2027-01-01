#include "controllers/RoomOutbox.h"

#include "core/CoreClient.h"
#include "core/Log.h"
#include "core/OwnKeys.h"
#include "models/PostOrder.h"

#include "IpcProtocol.h"

#include <QCborArray>
#include <QCborMap>
#include <QDateTime>
#include <QPointer>

#include <algorithm>
#include <utility>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr int kSlowMs = 4000;
/// the core's clock may be behind the phone's, and `sent` lies behind the core's
// was: 120, a post the core had taken went out twice
constexpr qint64 kClockSlackSecs = 120 + kSentLagSecs;
/// one post (room.md §2.5): a longer text becomes several
constexpr qsizetype kPostBytes = 4096;

/// @p shown is @p text as the room has it, or the first part of a long one
bool isTextOf(const QString& shown, const QString& text)
{
    return shown == text || (!shown.isEmpty() && text.toUtf8().size() > kPostBytes && text.startsWith(shown));
}

} // namespace

RoomOutbox::RoomOutbox(CoreClient* client, QObject* parent)
    : QObject(parent)
    , m_client(client)
{
    m_slow.setSingleShot(true);
    m_slow.setInterval(kSlowMs);
    connect(&m_slow, &QTimer::timeout, this, [this] {
        if (std::ranges::none_of(m_entries, &Entry::asked))
            return;
        m_client->checkLink();
        m_slow.start();
    });
}

void RoomOutbox::add(const QString& room, const QString& text, const QString& replyTo, bool withoutInfo,
                     const QSet<QString>& shown)
{
    m_entries.append({.id = m_nextId++, .room = room, .text = text, .replyTo = replyTo, .withoutInfo = withoutInfo,
                      .shown = shown, .at = QDateTime::currentSecsSinceEpoch()});
    // behind an unsure one it waits for flush(): in the order written
    if (m_client->isConnected() && !m_checking.contains(room)
        && std::ranges::none_of(m_entries, [&](const Entry& e) { return e.room == room && e.unsure && !e.asked; }))
        ship(room);
    emit changed();
}

void RoomOutbox::flush(const QSet<QString>& rooms)
{
    QList<Entry> gone;
    QStringList waiting;
    for (const Entry& e : std::as_const(m_entries)) {
        if (!rooms.contains(e.room))
            gone.append(e);
        else if (!e.asked && !waiting.contains(e.room))
            waiting.append(e.room);
    }
    if (!gone.isEmpty()) {
        m_entries.removeIf([&](const Entry& e) { return !rooms.contains(e.room); });
        emit changed();
        for (const Entry& e : std::as_const(gone))
            emit refused(e.room, e.text, e.replyTo, {});
    }
    for (const QString& room : std::as_const(waiting)) {
        if (m_checking.contains(room))
            continue;
        if (std::ranges::any_of(m_entries, [&](const Entry& e) { return e.room == room && e.unsure && !e.asked; }))
            check(room);
        else
            ship(room);
    }
}

void RoomOutbox::drop(const QString& room)
{
    if (m_entries.removeIf([&](const Entry& e) { return e.room == room; }) > 0)
        emit changed();
}

int RoomOutbox::count(const QString& room) const
{
    return int(std::ranges::count(m_entries, room, &Entry::room));
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void RoomOutbox::check(const QString& room)
{
    qint64 since = QDateTime::currentSecsSinceEpoch();
    for (const Entry& e : std::as_const(m_entries))
        if (e.room == room && e.unsure)
            since = std::min(since, e.at);
    m_checking.insert(room);
    IpcMessage msg(IpcMsgType::GetEd3kRoomPosts);
    msg.append(room);
    msg.append(since - kClockSlackSecs);
    m_client->request(std::move(msg), [self = QPointer(this), room](const IpcMessage& r) {
        if (!self)
            return;
        self->m_checking.remove(room);
        if (!CoreClient::ok(r))
            return;   // the next flush() looks again
        QSet<QString> taken;
        const QCborArray posts = r.fieldArray(1);
        const auto isTaken = [&](const Entry& e) {
            for (const QCborValue& v : posts) {
                const QCborMap m = v.toMap();
                const QString id = m.value(QStringLiteral("id")).toString();
                if (taken.contains(id) || e.shown.contains(id)
                    || m.value(QStringLiteral("sent")).toInteger() < e.at - kClockSlackSecs
                    || !OwnKeys::instance().contains(m.value(QStringLiteral("author")).toString())
                    || !isTextOf(m.value(QStringLiteral("text")).toString(), e.text))
                    continue;
                taken.insert(id);
                return true;
            }
            return false;
        };
        for (auto it = self->m_entries.begin(); it != self->m_entries.end();) {
            const bool ask = it->room == room && it->unsure && !it->asked;
            if (ask && isTaken(*it)) {
                it = self->m_entries.erase(it);
                continue;
            }
            if (ask)
                it->unsure = false;
            ++it;
        }
        logInfo(QStringLiteral("Room %1: %2 posts of before the link dropped were taken").arg(room.left(8)).arg(taken.size()));
        self->ship(room);
        emit self->changed();
    });
}

void RoomOutbox::ship(const QString& room)
{
    for (Entry& e : m_entries) {
        if (e.room != room || e.asked)
            continue;
        IpcMessage msg(IpcMsgType::PostEd3kRoom);
        msg.append(e.room);
        msg.append(e.text);
        msg.append(e.replyTo);
        msg.append(e.withoutInfo);
        e.asked = true;
        // the post comes back as PushEd3kRoomPost. The callback never runs within request()
        e.unsure = m_client->request(std::move(msg), [self = QPointer(this), id = e.id](const IpcMessage& r) {
            if (self)
                self->onAnswer(id, r);
        }) != 0;
        if (!m_slow.isActive())
            m_slow.start();
    }
}

void RoomOutbox::onAnswer(int id, const IpcMessage& reply)
{
    const auto it = find(id);
    if (it == m_entries.end())
        return;
    if (!reply.isValid()) {   // the link dropped
        it->asked = false;
        return;
    }
    const Entry e = *it;
    m_entries.erase(it);
    emit changed();
    if (CoreClient::ok(reply))
        return;
    if (reply.fieldMap(1).value(QStringLiteral("waitsInfo")).toBool())
        emit waitsInfo(e.room, e.text, e.replyTo);
    else
        emit refused(e.room, e.text, e.replyTo, CoreClient::errorText(reply));
}

QList<RoomOutbox::Entry>::iterator RoomOutbox::find(int id)
{
    return std::ranges::find(m_entries, id, &Entry::id);
}

} // namespace qdonkey
