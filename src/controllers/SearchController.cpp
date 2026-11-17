#include "controllers/SearchController.h"

#include "core/CoreClient.h"
#include "models/RowModel.h"

#include "IpcProtocol.h"

#include <QCborArray>
#include <QCborMap>
#include <QPointer>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr int kPollMs = 1500;
constexpr int kTypeEd3k = 9;       ///< SearchType::Ed3k (core/search/SearchParams.h)
constexpr int kTypeEd3kLive = 10;  ///< SearchType::Ed3kLive

} // namespace

SearchController::SearchController(CoreClient* client, QObject* parent)
    : PollingController(client, kPollMs, parent)
    , m_results(new RowModel(QStringLiteral("hash"),
                             {QStringLiteral("hash"), QStringLiteral("fileName"), QStringLiteral("fileSize"),
                              QStringLiteral("sourceCount"), QStringLiteral("completeSourceCount"),
                              QStringLiteral("fileType"), QStringLiteral("ed3kRoot"), QStringLiteral("knownType"),
                              QStringLiteral("ed3kVerdict"), QStringLiteral("ed3kHidden"), QStringLiteral("isSpam")},
                             this))
{
}

void SearchController::start(const QString& query, bool live)
{
    const QString q = query.trimmed();
    if (q.isEmpty())
        return;
    if (m_searchId != 0) {
        IpcMessage rm(IpcMsgType::RemoveSearch);
        rm.append(m_searchId);
        call(std::move(rm));
    }
    m_query = q;
    m_searchId = 0;
    m_stamp = 0;
    m_results->clear();
    // [expression, fileType, type, minSize, maxSize, avail, ext, completeSrc, codec,
    //  minBitrate, minLength, title, album, artist, blendMeta]
    IpcMessage msg(IpcMsgType::StartSearch);
    msg.append(q);
    msg.append(QString());
    msg.append(qint64(live ? kTypeEd3kLive : kTypeEd3k));
    for (int i = 0; i < 3; ++i)
        msg.append(qint64(0));
    msg.append(QString());
    msg.append(qint64(0));
    msg.append(QString());
    msg.append(qint64(0));
    msg.append(qint64(0));
    msg.append(QString());
    msg.append(QString());
    msg.append(QString());
    msg.append(qint64(0));
    setRunState(1, {}, {});
    call(std::move(msg), [this](const QCborValue& v) {
        const QCborMap m = v.toMap();
        m_searchId = m.value(QStringLiteral("searchID")).toInteger();
        setRunState(int(m.value(QStringLiteral("state")).toInteger()), m.value(QStringLiteral("reason")).toString(), {});
        fetch(true);
    });
}

void SearchController::stop()
{
    if (m_searchId == 0)
        return;
    IpcMessage msg(IpcMsgType::StopSearch);
    msg.append(m_searchId);
    call(std::move(msg));
    setRunState(2, {}, {});
}

void SearchController::download(int index)
{
    const QVariantMap row = m_results->get(index);
    const QString root = row.value(QStringLiteral("ed3kRoot")).toString();
    if (root.isEmpty())
        return;
    const QString name = row.value(QStringLiteral("fileName")).toString();
    IpcMessage msg(IpcMsgType::AddEd3kDownload);
    msg.append(root);
    msg.append(row.value(QStringLiteral("fileSize")).toLongLong());
    msg.append(name);
    msg.append(qint64(0));
    msg.append(false);
    call(std::move(msg), [this, name](const QCborValue&) { emit downloadStarted(name); });
}

// ---------------------------------------------------------------------------
// Protected
// ---------------------------------------------------------------------------

void SearchController::reload()
{
    if (m_searchId != 0 && m_running)
        fetch(false);
}

void SearchController::onPush(const IpcMessage& msg)
{
    if (msg.type() == IpcMsgType::PushSearchState && msg.fieldInt(0) == m_searchId)
        setRunState(int(msg.fieldInt(1)), msg.fieldString(2), msg.fieldString(3));
    else if (msg.type() == IpcMsgType::PushSearchResult && m_searchId != 0 && !m_fetching)
        fetch(false);
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void SearchController::fetch(bool full)
{
    if (m_searchId == 0)
        return;
    IpcMessage msg(IpcMsgType::GetSearchResults);
    msg.append(m_searchId);
    msg.append(full ? qint64(0) : m_stamp);
    m_fetching = true;
    const qint64 id = m_searchId;
    client()->request(std::move(msg), [self = QPointer(this), id, full](const IpcMessage& r) {
        if (!self)
            return;
        self->onFetched(r, id, full);
    });
}

void SearchController::onFetched(const IpcMessage& r, qint64 id, bool full)
{
    {
        m_fetching = false;
        if (id != m_searchId || !CoreClient::ok(r))
            return;
        // [ok, rows, stamp, total]
        const QCborArray rows = r.field(1).toArray();
        m_stamp = r.fieldInt(2);
        const qint64 total = r.fieldInt(3);
        if (full) {
            m_results->setRows(rows);
        } else {
            m_results->mergeRows(rows);
            // a row left: a delta cannot say which
            if (total < m_results->count())
                fetch(true);
        }
    }
}

void SearchController::setRunState(int state, const QString& reason, const QString& error)
{
    // SearchRunState: 0 queued, 1 running, 2 finished, 3 failed
    m_running = state == 0 || state == 1;
    switch (state) {
    case 0:
        m_stateText = reason == u"waiting-for-connection" ? tr("Waiting for the ed3k node to connect...")
                                                           : tr("Queued...");
        break;
    case 1: m_stateText = tr("Searching..."); break;
    case 2: m_stateText = tr("Done"); break;
    default: m_stateText = error.isEmpty() ? tr("Search failed") : error; break;
    }
    emit stateChanged();
    if (!m_running && m_searchId != 0)
        fetch(true);
}

} // namespace qdonkey
