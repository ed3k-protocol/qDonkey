#include "controllers/SharedController.h"

#include "core/CoreClient.h"
#include "models/RowModel.h"

#include "IpcProtocol.h"

#include <QCborArray>
#include <QCborMap>
#include <QPointer>

#include <algorithm>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr int kPageSize = 100;
/// held at most (the core's own limit too): a longer phone list helps nobody, the filter does
constexpr int kMaxShown = 5000;
constexpr int kTypingMs = 250;
constexpr int kPushMs = 3000;

} // namespace

SharedController::SharedController(CoreClient* client, QObject* parent)
    : PollingController(client, 0, parent)
    , m_files(new RowModel(QStringLiteral("hash"),
                           {QStringLiteral("hash"), QStringLiteral("fileName"), QStringLiteral("fileSize"),
                            QStringLiteral("ed3kOnly"), QStringLiteral("isPartFile"),
                            QStringLiteral("uploadDataRate"), QStringLiteral("uploadingClients")},
                           this))
{
    unloadOnDisconnect({m_files});
    for (QTimer* t : {&m_filterDelay, &m_pushDelay}) {
        t->setSingleShot(true);
        connect(t, &QTimer::timeout, this, &SharedController::refresh);
    }
    m_pushDelay.setInterval(kPushMs);
}

void SharedController::setFilter(const QString& text)
{
    if (text == m_filter)
        return;
    m_filter = text;
    newFilter(kTypingMs);
}

void SharedController::setTypeFilter(const QString& key)
{
    if (key == m_typeFilter)
        return;
    m_typeFilter = key;
    newFilter(0);
}

void SharedController::fetchMore()
{
    const int have = m_files->count();
    if (!m_loading && !m_newFilter && have > 0 && have < std::min(m_matched, kMaxShown) && client()->isConnected())
        load(have, kPageSize);
}

// ---------------------------------------------------------------------------
// Protected
// ---------------------------------------------------------------------------

void SharedController::reload()
{
    // the rows scrolled to stay
    load(0, m_newFilter ? kPageSize : std::clamp(m_files->count(), kPageSize, kMaxShown));
}

void SharedController::onPush(const IpcMessage& msg)
{
    if (!isActive())
        return;   // loaded anew when the page shows
    if (msg.type() == IpcMsgType::PushSharedFileUpdate) {
        QCborArray known;
        bool others = false;
        for (const QCborValue& v : msg.fieldArray(0)) {
            if (m_files->indexOf(v.toMap().value(QStringLiteral("hash")).toString()) >= 0)
                known.append(v);
            else
                others = true;
        }
        if (!known.isEmpty())
            m_files->mergeRows(known);
        if (others && !m_pushDelay.isActive())   // new, or not scrolled to: the core knows
            m_pushDelay.start();
    } else if (msg.type() == IpcMsgType::PushSharedFileRemoved) {
        const QString hash = msg.fieldString(0);
        if (m_files->indexOf(hash) >= 0) {
            m_files->removeKey(hash);
            m_matched = std::max(m_matched - 1, 0);
        }
        m_total = std::max(m_total - 1, 0);
        emit loadingChanged();
    }
}

void SharedController::onDisconnected()
{
    ++m_generation;
    m_pushDelay.stop();
    setLoading(false);
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void SharedController::load(int offset, int count)
{
    IpcMessage msg(IpcMsgType::GetSharedFiles);
    msg.append(QString());
    msg.append(qint64(count));
    msg.append(QCborMap{{QStringLiteral("text"), m_filter},
                        {QStringLiteral("type"), m_typeFilter},
                        {QStringLiteral("offset"), offset}});
    const int gen = ++m_generation;
    setLoading(true);
    client()->request(std::move(msg), [self = QPointer(this), gen, offset](const IpcMessage& r) {
        if (!self || gen != self->m_generation)
            return;
        const QCborMap m = CoreClient::ok(r) ? CoreClient::data(r).toMap() : QCborMap();
        const QCborArray rows = m.value(QStringLiteral("files")).toArray();
        if (!CoreClient::ok(r)) {
            if (r.isValid())
                self->setError(CoreClient::errorText(r));
        } else if (!m.contains(QStringLiteral("matched"))) {
            self->setError(tr("This list needs a newer eMule Qt on the computer"));
        } else {
            self->setError({});
            self->m_total = int(m.value(QStringLiteral("total")).toInteger());
            self->m_matched = int(m.value(QStringLiteral("matched")).toInteger());
            self->m_newFilter = false;
            if (offset == 0)
                self->m_files->setRows(rows);
            else
                self->m_files->mergeRows(rows);
        }
        if (r.isValid())
            self->m_files->setLoaded(true);
        self->setLoading(false);
    });
}

void SharedController::newFilter(int delayMs)
{
    m_newFilter = true;
    m_files->setLoaded(false);
    emit filterChanged();
    if (isActive())
        m_filterDelay.start(delayMs);
}

void SharedController::setLoading(bool on)
{
    m_loading = on;
    emit loadingChanged();   // total too
}

} // namespace qdonkey
