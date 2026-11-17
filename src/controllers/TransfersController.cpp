#include "controllers/TransfersController.h"

#include "core/CoreClient.h"
#include "models/RowModel.h"

#include "IpcProtocol.h"

#include <QCborArray>
#include <QCborMap>
#include <QRegularExpression>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr int kPollMs = 2000;

} // namespace

TransfersController::TransfersController(CoreClient* client, QObject* parent)
    : PollingController(client, kPollMs, parent)
    , m_downloads(new RowModel(QStringLiteral("root"),
                               {QStringLiteral("root"), QStringLiteral("name"), QStringLiteral("size"),
                                QStringLiteral("done"), QStringLiteral("rate"), QStringLiteral("sources"),
                                QStringLiteral("transferring"), QStringLiteral("state"), QStringLiteral("priority"),
                                QStringLiteral("progress"), QStringLiteral("error"), QStringLiteral("streamId")},
                               this))
    , m_uploads(new RowModel(QStringLiteral("key"),
                             {QStringLiteral("key"), QStringLiteral("name"), QStringLiteral("peer"),
                              QStringLiteral("network"), QStringLiteral("rate"), QStringLiteral("sent"),
                              QStringLiteral("waiting"), QStringLiteral("queueRank"), QStringLiteral("cc")},
                             this))
{
    m_clock.start();
    m_downloads->setDecorator([](QVariantMap& row) {
        const double size = row.value(QStringLiteral("size")).toDouble();
        row.insert(QStringLiteral("progress"), size > 0 ? row.value(QStringLiteral("done")).toDouble() / size : 0.0);
        // single transfer mode rows (torrent/usenet/hoster keys) are not ed3k roots: no stream
        const QString root = row.value(QStringLiteral("root")).toString();
        static const QRegularExpression hex64(QStringLiteral("^[0-9a-fA-F]{64}$"));
        row.insert(QStringLiteral("streamId"), hex64.match(root).hasMatch() ? root : QString());
    });
}

void TransfersController::control(const QString& root, int action, int value)
{
    IpcMessage msg(IpcMsgType::Ed3kDownloadControl);
    msg.append(root);
    msg.append(qint64(action));
    msg.append(qint64(value));
    call(std::move(msg), [this](const QCborValue&) { refresh(); });
}

void TransfersController::pauseAll()
{
    for (int i = 0; i < m_downloads->count(); ++i) {
        const QVariantMap row = m_downloads->get(i);
        if (row.value(QStringLiteral("state")).toInt() == 0)
            control(row.value(QStringLiteral("root")).toString(), Pause);
    }
}

void TransfersController::resumeAll()
{
    for (int i = 0; i < m_downloads->count(); ++i) {
        const QVariantMap row = m_downloads->get(i);
        if (row.value(QStringLiteral("state")).toInt() == 1)
            control(row.value(QStringLiteral("root")).toString(), Resume);
    }
}

void TransfersController::clearCompleted()
{
    control(QString(64, u'0'), ClearCompleted);
}

void TransfersController::addLink(const QString& link)
{
    IpcMessage msg(IpcMsgType::AddEd3kDownloadLink);
    msg.append(link.trimmed());
    msg.append(qint64(0));
    msg.append(false);
    call(std::move(msg), [this](const QCborValue& v) {
        emit linkAdded(v.toMap().value(QStringLiteral("root")).toString());
        refresh();
    });
}

// ---------------------------------------------------------------------------
// Protected
// ---------------------------------------------------------------------------

void TransfersController::reload()
{
    call(IpcMessage(IpcMsgType::GetEd3kDownloads), [this](const QCborValue& v) { applyDownloads(v); });
    // uploads have no push the phone wants (Transfers group is per client row): poll while shown
    if (isActive())
        call(IpcMessage(IpcMsgType::GetUploads), [this](const QCborValue& v) { applyUploads(v); });
}

void TransfersController::onPush(const IpcMessage& msg)
{
    if (msg.type() == IpcMsgType::PushEd3kDownloads)
        applyDownloads(msg.field(0));
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void TransfersController::applyDownloads(const QCborValue& v)
{
    const QCborMap m = v.toMap();
    const bool running = m.value(QStringLiteral("running")).toBool();
    if (running != m_running) {
        m_running = running;
        emit changed();
    }
    m_downloads->setRows(m.value(QStringLiteral("downloads")).toArray());
}

void TransfersController::applyUploads(const QCborValue& v)
{
    const QCborMap m = v.toMap();
    const qint64 now = m_clock.elapsed();
    QCborArray rows;
    QHash<QString, Sample> seen;
    const auto add = [&](const QCborArray& list, bool waiting) {
        for (const QCborValue& item : list) {
            const QCborMap c = item.toMap();
            const QString network = c.value(QStringLiteral("network")).toString();
            QString name = c.value(QStringLiteral("uploadFileName")).toString();
            if (name.isEmpty())
                name = c.value(QStringLiteral("reqFileName")).toString();
            if (name.isEmpty())
                name = c.value(QStringLiteral("fileName")).toString();
            const QString key = c.value(QStringLiteral("userHash")).toString() + u'/' + name;
            const qint64 sent = c.value(QStringLiteral("sessionUp")).toInteger();
            double rate = c.value(QStringLiteral("upDatarate")).toDouble();
            if (network == u"ed3k") {
                // no rate in ed3k rows: bytes since the last poll
                Sample s = m_upSamples.value(key);
                if (s.atMs > 0 && now > s.atMs && sent >= s.bytes)
                    s.rate = double(sent - s.bytes) * 1000.0 / double(now - s.atMs);
                s.bytes = sent;
                s.atMs = now;
                seen.insert(key, s);
                rate = waiting ? 0 : s.rate;
            }
            rows.append(QCborMap{
                {QStringLiteral("key"), key},
                {QStringLiteral("name"), name},
                {QStringLiteral("peer"), c.value(QStringLiteral("userName"))},
                {QStringLiteral("network"), network.isEmpty() ? QStringLiteral("ed2k") : network},
                {QStringLiteral("rate"), rate},
                {QStringLiteral("sent"), sent},
                {QStringLiteral("waiting"), waiting},
                {QStringLiteral("queueRank"), c.value(QStringLiteral("queueRank"))},
                {QStringLiteral("cc"), c.value(QStringLiteral("cc"))},
            });
        }
    };
    add(m.value(QStringLiteral("uploading")).toArray(), false);
    add(m.value(QStringLiteral("waiting")).toArray(), true);
    m_upSamples = std::move(seen);
    m_uploads->setRows(rows);
}

} // namespace qdonkey
