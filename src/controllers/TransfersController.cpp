#include "controllers/TransfersController.h"
#include "app/FinishWatch.h"

#include "core/CoreClient.h"
#include "models/RowModel.h"

#include "IpcProtocol.h"

#include <QCborArray>
#include <QCborMap>
#include <QRegularExpression>

#include <memory>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;
using eMule::Ipc::NotifierEvent;

namespace {

constexpr int kPollMs = 2000;
/// off the Transfers page: the ed3k list this often (finish news; pushes may be off)
constexpr int kBackgroundMs = 60000;
constexpr int kStateComplete = 3;
constexpr int kStateFailed = 4;

bool isEd2kHash(const QString& id)
{
    static const QRegularExpression hex32(QStringLiteral("^[0-9a-fA-F]{32}$"));
    return hex32.match(id).hasMatch();
}

/// PartFileStatus (core/files/PartFile.h) to the ed3k row states the page knows
int ed2kState(const QCborMap& f)
{
    switch (f.value(QStringLiteral("status")).toInteger()) {
    case 9: return kStateComplete;                 // Complete
    case 2: case 3: case 8: return 2;              // waiting for hash, hashing, completing
    case 4: case 5: return kStateFailed;           // error, insufficient space
    case 7: return 1;                              // paused
    default:
        return f.value(QStringLiteral("isPaused")).toBool() || f.value(QStringLiteral("isStopped")).toBool() ? 1 : 0;
    }
}

/// a GetDownloads row in the shape of an ed3k row (no part maps: the phone shows none)
QCborMap ed2kRow(const QCborMap& f)
{
    const QString hash = f.value(QStringLiteral("hash")).toString();
    return QCborMap{
        {QStringLiteral("hash"), hash},
        {QStringLiteral("name"), f.value(QStringLiteral("fileName"))},
        {QStringLiteral("size"), f.value(QStringLiteral("fileSize"))},
        {QStringLiteral("done"), f.value(QStringLiteral("completedSize"))},
        {QStringLiteral("rate"), f.value(QStringLiteral("datarate"))},
        {QStringLiteral("sources"), f.value(QStringLiteral("sourceCount"))},
        {QStringLiteral("transferring"), f.value(QStringLiteral("transferringSrcCount"))},
        {QStringLiteral("state"), ed2kState(f)},
        {QStringLiteral("priority"), f.value(QStringLiteral("downPriority"))},
        {QStringLiteral("category"), f.value(QStringLiteral("category"))},
        {QStringLiteral("error"), f.value(QStringLiteral("completionError"))},
        {QStringLiteral("streamId"), hash},
    };
}

} // namespace

TransfersController::TransfersController(CoreClient* client, QObject* parent)
    : PollingController(client, kPollMs, parent)
    , m_downloads(new RowModel(QStringLiteral("root"),
                               {QStringLiteral("root"), QStringLiteral("name"), QStringLiteral("size"),
                                QStringLiteral("done"), QStringLiteral("rate"), QStringLiteral("sources"),
                                QStringLiteral("transferring"), QStringLiteral("state"), QStringLiteral("priority"),
                                QStringLiteral("progress"), QStringLiteral("error"), QStringLiteral("streamId"),
                                QStringLiteral("category")},
                               this))
    , m_ed2k(new RowModel(QStringLiteral("hash"),
                          {QStringLiteral("hash"), QStringLiteral("name"), QStringLiteral("size"),
                           QStringLiteral("done"), QStringLiteral("rate"), QStringLiteral("sources"),
                           QStringLiteral("transferring"), QStringLiteral("state"), QStringLiteral("priority"),
                           QStringLiteral("progress"), QStringLiteral("error"), QStringLiteral("streamId"),
                           QStringLiteral("category")},
                          this))
    , m_uploads(new RowModel(QStringLiteral("key"),
                             {QStringLiteral("key"), QStringLiteral("name"), QStringLiteral("peer"),
                              QStringLiteral("network"), QStringLiteral("rate"), QStringLiteral("sent"),
                              QStringLiteral("waiting"), QStringLiteral("queueRank"), QStringLiteral("cc")},
                             this))
    , m_categories(new RowModel(QStringLiteral("index"),
                                {QStringLiteral("index"), QStringLiteral("title"), QStringLiteral("color")}, this))
{
    m_clock.start();
    const auto progress = [](QVariantMap& row) {
        const double size = row.value(QStringLiteral("size")).toDouble();
        row.insert(QStringLiteral("progress"), size > 0 ? row.value(QStringLiteral("done")).toDouble() / size : 0.0);
    };
    m_downloads->setDecorator([progress](QVariantMap& row) {
        progress(row);
        // single transfer mode rows (torrent/usenet/hoster keys) are not ed3k roots: no stream
        const QString root = row.value(QStringLiteral("root")).toString();
        static const QRegularExpression hex64(QStringLiteral("^[0-9a-fA-F]{64}$"));
        row.insert(QStringLiteral("streamId"), hex64.match(root).hasMatch() ? root : QString());
    });
    m_ed2k->setDecorator(progress);
    m_categories->setDecorator([this](QVariantMap& row) {
        if (row.value(QStringLiteral("index")).toInt() == 0)
            row.insert(QStringLiteral("title"), tr("No category"));
    });

    m_background.setInterval(kBackgroundMs);
    connect(&m_background, &QTimer::timeout, this, &TransfersController::backgroundCheck);
    m_background.start();
    connect(client, &CoreClient::sessionStarted, this, &TransfersController::loadCategories);
    // pushes are off while saving the battery: the list comes from polls then
    connect(client, &CoreClient::sessionStarted, this, [this] {
        if (!isActive())
            backgroundCheck();
    });
}

void TransfersController::setView(View v)
{
    if (v == m_view)
        return;
    m_view = v;
    emit viewChanged();
    refresh();
}

void TransfersController::setCategoryFilter(int index)
{
    if (index == m_categoryFilter)
        return;
    m_categoryFilter = index;
    emit categoryFilterChanged();
    showFiltered();
}

void TransfersController::control(const QString& id, int action, int value)
{
    if (!isEd2kHash(id)) {
        IpcMessage msg(IpcMsgType::Ed3kDownloadControl);
        msg.append(id);
        msg.append(qint64(action));
        msg.append(qint64(value));
        call(std::move(msg), [this](const QCborValue&) { refresh(); });
        return;
    }
    IpcMessage msg(IpcMsgType::Ping);
    switch (action) {
    case Pause: msg = IpcMessage(IpcMsgType::PauseDownload); msg.append(id); break;
    case Resume: msg = IpcMessage(IpcMsgType::ResumeDownload); msg.append(id); break;
    case Cancel:
    case Delete:
        // a complete eD2K file is shared: the list entry goes, the file stays
        if (m_ed2k->byKey(id).value(QStringLiteral("state")).toInt() == kStateComplete) {
            msg = IpcMessage(IpcMsgType::ClearCompleted);
            msg.append(QCborArray{id});
        } else {
            msg = IpcMessage(IpcMsgType::CancelDownload);
            msg.append(id);
        }
        break;
    case Priority:
        msg = IpcMessage(IpcMsgType::SetDownloadPriority);
        msg.append(id);
        msg.append(qint64(value));
        msg.append(false);
        break;
    case Category:
        msg = IpcMessage(IpcMsgType::SetDownloadCategory);
        msg.append(id);
        msg.append(qint64(value));
        break;
    default:
        return;
    }
    call(std::move(msg), [this](const QCborValue&) { refresh(); });
}

void TransfersController::pauseAll()
{
    const RowModel* list = currentList();
    for (int i = 0; list && i < list->count(); ++i) {
        const QVariantMap row = list->get(i);
        if (row.value(QStringLiteral("state")).toInt() == 0)
            control(row.value(list == m_ed2k ? QStringLiteral("hash") : QStringLiteral("root")).toString(), Pause);
    }
}

void TransfersController::resumeAll()
{
    const RowModel* list = currentList();
    for (int i = 0; list && i < list->count(); ++i) {
        const QVariantMap row = list->get(i);
        if (row.value(QStringLiteral("state")).toInt() == 1)
            control(row.value(list == m_ed2k ? QStringLiteral("hash") : QStringLiteral("root")).toString(), Resume);
    }
}

void TransfersController::clearCompleted()
{
    if (m_view != View::Ed2k) {
        control(QString(64, u'0'), ClearCompleted);
        return;
    }
    QCborArray done;
    for (int i = 0; i < m_ed2k->count(); ++i) {
        const QVariantMap row = m_ed2k->get(i);
        if (row.value(QStringLiteral("state")).toInt() == kStateComplete)
            done.append(row.value(QStringLiteral("hash")).toString());
    }
    if (done.isEmpty())
        return;
    IpcMessage msg(IpcMsgType::ClearCompleted);
    msg.append(done);
    call(std::move(msg), [this](const QCborValue&) { refresh(); });
}

void TransfersController::addLink(const QString& link)
{
    IpcMessage msg(IpcMsgType::AddEd3kDownloadLink);
    msg.append(link.trimmed());
    msg.append(qint64(m_categoryFilter > 0 ? m_categoryFilter : 0));
    msg.append(false);
    call(std::move(msg), [this](const QCborValue& v) {
        emit linkAdded(v.toMap().value(QStringLiteral("root")).toString());
        refresh();
    });
}

QString TransfersController::categoryTitle(int index) const
{
    if (index <= 0)
        return {};
    return m_categories->byKey(QString::number(index)).value(QStringLiteral("title")).toString();
}

void TransfersController::checkOnce(std::function<void()> done)
{
    m_ed2kFromList = true;
    auto left = std::make_shared<int>(2);
    auto finish = [this, left, done = std::move(done)](const IpcMessage&) {
        if (--*left != 0)
            return;
        m_ed2kFromList = false;   // in the app the pushes tell again
        if (done)
            done();
    };
    client()->request(IpcMessage(IpcMsgType::GetEd3kDownloads), [this, finish](const IpcMessage& r) {
        if (CoreClient::ok(r))
            applyDownloads(CoreClient::data(r));
        finish(r);
    });
    IpcMessage msg(IpcMsgType::GetDownloads);
    msg.append(true);   // slim
    client()->request(std::move(msg), [this, finish](const IpcMessage& r) {
        if (CoreClient::ok(r))
            applyEd2k(CoreClient::data(r));
        finish(r);
    });
}

// ---------------------------------------------------------------------------
// Protected
// ---------------------------------------------------------------------------

void TransfersController::reload()
{
    call(IpcMessage(IpcMsgType::GetEd3kDownloads), [this](const QCborValue& v) { applyDownloads(v); });
    if (!isActive())
        return;
    // slim rows (no part maps): cheap enough for the tab count too
    loadEd2k();
    // uploads have no push the phone wants (Transfers group is per client row): poll while shown
    if (m_view == View::Uploads)
        call(IpcMessage(IpcMsgType::GetUploads), [this](const QCborValue& v) { applyUploads(v); });
}

void TransfersController::onPush(const IpcMessage& msg)
{
    switch (msg.type()) {
    case IpcMsgType::PushEd3kDownloads:
        applyDownloads(msg.field(0));
        break;
    case IpcMsgType::PushCategoriesChanged:
        loadCategories();
        break;
    case IpcMsgType::PushNotifierEvent:
        // eD2K only: ed3k completions are seen in the list (noteFinished)
        if (msg.fieldInt(0) == int(NotifierEvent::DownloadFinished)) {
            emit downloadFinished(msg.fieldString(1));
            loadEd2k();   // FinishWatch: not again from the closed-app check
        } else if (msg.fieldInt(0) == int(NotifierEvent::OutOfDiskSpace)) {
            emit diskFull(msg.fieldString(1));
        }
        break;
    default:
        break;
    }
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
    m_ed3kAll = m.value(QStringLiteral("downloads")).toArray();
    if (running)   // a node still starting lists nothing: that is no news
        noteFinished(m_ed3kAll, QStringLiteral("ed3k"), QStringLiteral("root"), true);
    m_downloads->setRows(filtered(m_ed3kAll));
}

void TransfersController::applyEd2k(const QCborValue& v)
{
    QCborArray rows;
    for (const QCborValue& f : v.toArray())
        rows.append(ed2kRow(f.toMap()));
    m_ed2kAll = rows;
    // eD2K finish news comes as PushNotifierEvent: in the app the list only keeps the watch
    noteFinished(rows, QStringLiteral("ed2k"), QStringLiteral("hash"), m_ed2kFromList);
    m_ed2k->setRows(filtered(m_ed2kAll));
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

void TransfersController::loadCategories()
{
    // [ok, [categories]]: the list straight in field 1
    call(IpcMessage(IpcMsgType::GetCategories), [this](const QCborValue& v) {
        QCborArray rows;
        for (const QCborValue& c : v.toArray()) {
            const QCborMap m = c.toMap();
            rows.append(QCborMap{{QStringLiteral("index"), m.value(QStringLiteral("index"))},
                                 {QStringLiteral("title"), m.value(QStringLiteral("title"))},
                                 {QStringLiteral("color"), m.value(QStringLiteral("color"))}});
        }
        m_categories->setRows(rows);
        if (m_categoryFilter >= m_categories->count()) {
            m_categoryFilter = -1;
            emit categoryFilterChanged();
            showFiltered();
        }
    });
}

void TransfersController::showFiltered()
{
    m_downloads->setRows(filtered(m_ed3kAll));
    m_ed2k->setRows(filtered(m_ed2kAll));
}

QCborArray TransfersController::filtered(const QCborArray& rows) const
{
    if (m_categoryFilter < 0)
        return rows;
    QCborArray out;
    for (const QCborValue& r : rows)
        if (r.toMap().value(QStringLiteral("category")).toInteger() == m_categoryFilter)
            out.append(r);
    return out;
}

void TransfersController::noteFinished(const QCborArray& rows, const QString& list, const QString& keyField,
                                       bool tell)
{
    if (client()->host().isEmpty() || client()->coreLoading())   // a loading core lists nothing yet
        return;
    FinishWatch watch(client()->host() + u':' + QString::number(client()->port()), list);
    const QStringList names = watch.update(rows, keyField);
    if (tell)
        for (const QString& name : names)
            emit downloadFinished(name);
}

void TransfersController::backgroundCheck()
{
    if (isActive() || !client()->isConnected() || client()->coreLoading())
        return;
    call(IpcMessage(IpcMsgType::GetEd3kDownloads), [this](const QCborValue& v) { applyDownloads(v); });
    loadEd2k();
}

void TransfersController::loadEd2k()
{
    IpcMessage msg(IpcMsgType::GetDownloads);
    msg.append(true);   // slim
    call(std::move(msg), [this](const QCborValue& v) { applyEd2k(v); });
}

RowModel* TransfersController::currentList() const
{
    switch (m_view) {
    case View::Ed3k: return m_downloads;
    case View::Ed2k: return m_ed2k;
    case View::Uploads: return nullptr;
    }
    return nullptr;
}

} // namespace qdonkey
