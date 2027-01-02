#include "controllers/TransfersController.h"
#include "app/FinishWatch.h"

#include "controllers/DownloadAdder.h"
#include "core/CoreClient.h"
#include "core/FileTypes.h"
#include "models/RowModel.h"

#include "IpcProtocol.h"

#include <QCborArray>
#include <QCborMap>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;
using eMule::Ipc::NotifierEvent;

namespace {

constexpr int kPollMs = 2000;
/// off the Transfers page: the ed3k list this often (finish news; pushes may be off)
constexpr int kBackgroundMs = 60000;
/// .torrent, .nzb, .dlc: nothing of that kind is larger
constexpr qint64 kMaxListFile = 32 << 20;
constexpr int kStateComplete = 3;
constexpr int kStateFailed = 4;

const QString kAllNetworks = QStringLiteral("transfers/allNetworks");

/// a torrent, Usenet or hoster job: "<network>|<job>" (SingleTransfer::keyOf in the core)
bool isOtherNetwork(const QString& id)
{
    return id.contains(u'|');
}

bool isEd2kHash(const QString& id)
{
    static const QRegularExpression hex32(QStringLiteral("^[0-9a-fA-F]{32}$"));
    return hex32.match(id).hasMatch();
}

/// What "Clear Completed Downloads" takes, as the desktop's Transfers and Usenet windows. Not a
/// torrent: it still seeds; hoster packages have no such action there
bool isClearable(const QVariantMap& row)
{
    return row.value(QStringLiteral("state")).toInt() == kStateComplete
        && (!isOtherNetwork(row.value(QStringLiteral("id")).toString())
            || row.value(QStringLiteral("network")).toString() == u"usenet");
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

/// NetworkIcons.qml keys of a row: its own network first, then the others with the same file
QCborArray networksOf(const QString& own, const QCborMap& f)
{
    QStringList nets{own};
    const auto add = [&nets](const QString& n) {
        if (!n.isEmpty() && !nets.contains(n))
            nets.append(n);
    };
    // a job of another network says whether ed3k has it, an ed3k root names its jobs
    if (f.value(QStringLiteral("joined")).toBool() || f.value(QStringLiteral("ed3kJoined")).toBool())
        add(QStringLiteral("ed3k"));
    for (const QCborValue& n : f.value(QStringLiteral("ed3kNets")).toArray())
        add(n.toString());
    for (const QCborValue& a : f.value(QStringLiteral("aliases")).toArray())
        add(a.toMap().value(QStringLiteral("network")).toString());
    return QCborArray::fromStringList(nets);
}

/// a GetDownloads row in the shape of an ed3k row (no part maps: the phone shows none)
QCborMap ed2kRow(const QCborMap& f)
{
    const QString hash = f.value(QStringLiteral("hash")).toString();
    return QCborMap{
        {QStringLiteral("id"), hash},
        {QStringLiteral("network"), QStringLiteral("ed2k")},
        {QStringLiteral("networks"), networksOf(QStringLiteral("ed2k"), f)},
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
        {QStringLiteral("fileType"), f.value(QStringLiteral("fileType"))},
    };
}

/// a GetEd3kDownloads row (ed3k, or a job of another network) as the page shows it
QCborMap ed3kRow(const QCborMap& f)
{
    static const QRegularExpression hex64(QStringLiteral("^[0-9a-fA-F]{64}$"));
    const QString root = f.value(QStringLiteral("root")).toString();
    const QString network = f.value(QStringLiteral("network")).toString();
    QCborMap row{
        {QStringLiteral("id"), root},
        {QStringLiteral("network"), network.isEmpty() ? QStringLiteral("ed3k") : network},
        {QStringLiteral("networks"), networksOf(network.isEmpty() ? QStringLiteral("ed3k") : network, f)},
        // another network's job is no ed3k root: a finished one can be read, if the core says so
        {QStringLiteral("streamId"), hex64.match(root).hasMatch() || f.value(QStringLiteral("readable")).toBool() ? root : QString()},
    };
    for (const auto* key : {"name", "size", "done", "rate", "sources", "transferring", "state", "priority", "category", "error"})
        row.insert(QLatin1StringView(key), f.value(QLatin1StringView(key)));
    return row;
}

} // namespace

TransfersController::TransfersController(CoreClient* client, QObject* parent)
    : PollingController(client, kPollMs, parent)
    , m_downloads(new RowModel(QStringLiteral("id"),
                               {QStringLiteral("id"), QStringLiteral("network"), QStringLiteral("networks"), QStringLiteral("name"), QStringLiteral("size"),
                                QStringLiteral("done"), QStringLiteral("rate"), QStringLiteral("sources"),
                                QStringLiteral("transferring"), QStringLiteral("state"), QStringLiteral("priority"),
                                QStringLiteral("progress"), QStringLiteral("error"), QStringLiteral("streamId"),
                                QStringLiteral("category")},
                               this))
    , m_uploads(new RowModel(QStringLiteral("key"),
                             {QStringLiteral("key"), QStringLiteral("name"), QStringLiteral("peer"),
                              QStringLiteral("network"), QStringLiteral("rate"), QStringLiteral("sent"),
                              QStringLiteral("waiting"), QStringLiteral("queueRank"), QStringLiteral("cc"),
                              QStringLiteral("info"), QStringLiteral("fileId"), QStringLiteral("size"),
                              QStringLiteral("complete")},
                             this))
    , m_categories(new RowModel(QStringLiteral("index"),
                                {QStringLiteral("index"), QStringLiteral("title"), QStringLiteral("color")}, this))
{
    m_clock.start();
    m_allNetworks = QSettings().value(kAllNetworks, false).toBool();
    m_downloads->setDecorator([](QVariantMap& row) {
        const double size = row.value(QStringLiteral("size")).toDouble();
        row.insert(QStringLiteral("progress"), size > 0 ? row.value(QStringLiteral("done")).toDouble() / size : 0.0);
    });
    m_categories->setDecorator([this](QVariantMap& row) {
        if (row.value(QStringLiteral("index")).toInt() == 0)
            row.insert(QStringLiteral("title"), tr("No category"));
    });

    unloadOnDisconnect({m_downloads, m_uploads});
    connect(m_downloads, &RowModel::countChanged, this, &TransfersController::updateHasCompleted);

    m_background.setInterval(kBackgroundMs);
    connect(&m_background, &QTimer::timeout, this, &TransfersController::backgroundCheck);
    m_background.start();
    connect(client, &CoreClient::sessionStarted, this, &TransfersController::loadCategories);
    // pushes are off while saving the battery: the list comes from polls then
    connect(client, &CoreClient::sessionStarted, this, [this] {
        if (!isActive())
            backgroundCheck();
        addWaiting();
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

void TransfersController::setTypeFilter(const QString& key)
{
    if (key == m_typeFilter)
        return;
    m_typeFilter = key;
    emit typeFilterChanged();
    showFiltered();
}

void TransfersController::setAllNetworks(bool on)
{
    if (on == m_allNetworks)
        return;
    m_allNetworks = on;
    QSettings().setValue(kAllNetworks, on);
    emit allNetworksChanged();
    m_ed3kIn = false;   // other rows now
    m_downloads->setLoaded(false);
    refresh();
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
        if (m_downloads->byKey(id).value(QStringLiteral("state")).toInt() == kStateComplete) {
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
    controlAll(0, Pause);
}

void TransfersController::resumeAll()
{
    controlAll(1, Resume);
}

void TransfersController::clearCompleted()
{
    // was: all complete ed3k rows at once, the filter ignored
    QCborArray ed2k;
    QStringList ed3k, others;
    for (int i = 0; i < m_downloads->count(); ++i) {
        const QVariantMap row = m_downloads->get(i);
        const QString id = row.value(QStringLiteral("id")).toString();
        if (!isClearable(row))
            continue;
        if (isOtherNetwork(id)) {
            others.append(id);
            continue;
        }
        if (isEd2kHash(id))
            ed2k.append(id);
        else
            ed3k.append(id);
    }
    if (m_categoryFilter < 0 && m_typeFilter.isEmpty() && !ed3k.isEmpty())
        control(QString(64, u'0'), ClearCompleted);
    else
        for (const QString& root : std::as_const(ed3k))
            control(root, Cancel);   // complete: leaves the list, the file stays
    for (const QString& job : std::as_const(others))
        control(job, Cancel);
    if (ed2k.isEmpty())
        return;
    IpcMessage msg(IpcMsgType::ClearCompleted);
    msg.append(ed2k);
    call(std::move(msg), [this](const QCborValue&) { refresh(); });
}

void TransfersController::addLink(const QString& text)
{
    QStringList links;
    for (const QString& link : DownloadAdder::splitLinks(text)) {
        static const QRegularExpression other(QStringLiteral("^ed3k:(room|friend|member)\\b"), QRegularExpression::CaseInsensitiveOption);
        if (other.match(link).hasMatch())
            emit otherLink(link);
        else
            links.append(link);
    }
    // a wrong link is told at once, not when the core is back
    const auto valid = [](const QString& l) { return DownloadAdder::linkRequest(l, 0).has_value(); };
    if (!coreReady() && std::ranges::any_of(links, valid)) {
        for (const QString& link : std::as_const(links))
            if (valid(link) && !m_waitingLinks.contains(link))
                m_waitingLinks.append(link);
        emit notice(waitingText());
        return;
    }
    struct Sum {
        bool lost = false;
        qsizetype left = 0;
        int added = 0;
        bool otherNetwork = false;
        QString error;
    };
    auto sum = std::make_shared<Sum>(Sum{.left = links.size()});
    for (const QString& link : std::as_const(links))
        DownloadAdder::addLink(client(), this, link, std::max(m_categoryFilter, 0),
                               [this, sum, link, count = links.size()](const DownloadAdder::Result& r) {
            if (r.lost) {
                sum->lost = true;
                if (!m_waitingLinks.contains(link))
                    m_waitingLinks.append(link);
            } else if (r.ok) {
                ++sum->added;
                sum->otherNetwork |= r.otherNetwork;
            } else {
                sum->error = r.text;
            }
            if (--sum->left > 0)
                return;
            if (sum->lost)
                emit notice(waitingText());
            else if (count == 1)
                emit notice(r.text);
            else if (sum->error.isEmpty())
                emit notice(tr("%n link(s) added to the core's downloads", nullptr, sum->added));
            else
                emit notice(tr("%1 of %2 links added. %3").arg(QString::number(sum->added), QString::number(count), sum->error));
            if (sum->added > 0)
                showAdded(sum->otherNetwork);
        });
}

void TransfersController::addFile(const QUrl& file)
{
    // Android: content:// URLs open as they are, and their QFileInfo gives the display name
    const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
    const QString name = QFileInfo(path).fileName();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        emit notice(tr("Cannot read this file"));
        return;
    }
    const QByteArray data = f.read(kMaxListFile + 1);
    f.close();
#ifdef Q_OS_IOS
    // "Open in": a copy of ours that nobody else deletes
    if (path.contains(QLatin1StringView("/Documents/Inbox/")))
        QFile::remove(path);
#endif
    if (data.size() > kMaxListFile) {
        emit notice(tr("%1 is too large").arg(name));
        return;
    }
    if (!coreReady() && !DownloadAdder::fileKind(name, data).isEmpty()) {
        m_waitingFiles.append({name, data});
        emit notice(waitingText());
        return;
    }
    sendFile(name, data);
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
    client()->request(ed3kRequest(), [this, finish](const IpcMessage& r) {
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
    loadEd3k();
    if (!isActive())
        return;
    // slim rows (no part maps): cheap enough for the tab count too
    loadEd2k();
    // uploads have no push the phone wants (Transfers group is per client row): poll while shown
    if (m_view == View::Uploads)
        call(IpcMessage(IpcMsgType::GetUploads), [this](const QCborValue& v) { applyUploads(v); },
             [this] { m_uploads->setLoaded(true); });
}

void TransfersController::onPush(const IpcMessage& msg)
{
    switch (msg.type()) {
    case IpcMsgType::PushEd3kDownloads:
        applyDownloads(msg.field(0), true);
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

void TransfersController::onDisconnected()
{
    m_ed3kIn = m_ed2kIn = m_starting = false;
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

IpcMessage TransfersController::ed3kRequest() const
{
    IpcMessage msg(IpcMsgType::GetEd3kDownloads);
    if (m_allNetworks) {
        msg.append(qint64(0));   // since: the whole list
        msg.append(true);
    }
    return msg;
}

void TransfersController::applyDownloads(const QCborValue& v, bool push)
{
    const QCborMap m = v.toMap();
    const bool running = m.value(QStringLiteral("running")).toBool();
    const bool starting = m.value(QStringLiteral("starting")).toBool();   // older cores: never
    if (running != m_running || starting != m_starting) {
        m_running = running;
        m_starting = starting;
        emit changed();
    }
    // [] answers `downloads`, [since, all] the delta's `rows`
    QCborArray rows = m.value(m.contains(QStringLiteral("rows")) ? QStringLiteral("rows") : QStringLiteral("downloads")).toArray();
    const QString root = QStringLiteral("root");
    if (push && m_allNetworks) {
        QSet<QString> ids;
        for (const QCborValue& r : std::as_const(rows))
            ids.insert(r.toMap().value(root).toString());
        for (const QCborValue& r : std::as_const(m_ed3kAll))
            if (const QString id = r.toMap().value(root).toString(); isOtherNetwork(id) && !ids.contains(id))
                rows.append(r);
    }
    m_ed3kAll = rows;
    if (running)   // a node still starting lists nothing: that is no news
        noteFinished(m_ed3kAll, QStringLiteral("ed3k"), root, true);
    showFiltered();
}

void TransfersController::applyEd2k(const QCborValue& v)
{
    QCborArray rows;
    for (const QCborValue& f : v.toArray())
        rows.append(ed2kRow(f.toMap()));
    m_ed2kAll = rows;
    // eD2K finish news comes as PushNotifierEvent: in the app the list only keeps the watch
    noteFinished(rows, QStringLiteral("ed2k"), QStringLiteral("id"), m_ed2kFromList);
    showFiltered();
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
            // for UploadDetailsController, under the names of GetClientDetails
            QCborMap info{{QStringLiteral("network"), network.isEmpty() ? QStringLiteral("ed2k") : network},
                          {QStringLiteral("uploadFileName"), name},
                          {QStringLiteral("upDatarate"), rate},
                          {QStringLiteral("waiting"), waiting},
                          {QStringLiteral("anonymous"), c.value(QStringLiteral("key")).toString() == u"Anonymous"}};
            for (const auto* field : {"userHash", "userName", "software", "cc", "uploadFileSize", "sessionUp", "queueRank",
                                      "waitStartTime", "uploadStartDelay"})
                if (const QCborValue v = c.value(QLatin1StringView(field)); !v.isUndefined())
                    info.insert(QLatin1StringView(field), v);
            rows.append(QCborMap{
                {QStringLiteral("key"), key},
                {QStringLiteral("info"), info},
                {QStringLiteral("name"), name},
                {QStringLiteral("peer"), c.value(QStringLiteral("userName"))},
                {QStringLiteral("network"), network.isEmpty() ? QStringLiteral("ed2k") : network},
                {QStringLiteral("rate"), rate},
                {QStringLiteral("sent"), sent},
                {QStringLiteral("waiting"), waiting},
                {QStringLiteral("queueRank"), c.value(QStringLiteral("queueRank"))},
                {QStringLiteral("cc"), c.value(QStringLiteral("cc"))},
                // for FileMenu; none: a torrent's peer, a hoster's stream
                {QStringLiteral("fileId"), c.value(QStringLiteral("uploadFileHash")).toString()},
                {QStringLiteral("size"), c.value(QStringLiteral("uploadFileSize")).toInteger()},
                {QStringLiteral("complete"), c.value(QStringLiteral("uploadFilePartial")).isBool()
                                                 && !c.value(QStringLiteral("uploadFilePartial")).toBool()},
            });
        }
    };
    add(m.value(QStringLiteral("uploading")).toArray(), false);
    add(m.value(QStringLiteral("waiting")).toArray(), true);
    m_upSamples = std::move(seen);
    m_uploadsAll = rows;
    showFiltered();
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
    const auto typeFits = [this](const QCborMap& r) {
        return FileTypes::matches(m_typeFilter, r.value(QStringLiteral("name")).toString(), r.value(QStringLiteral("fileType")).toString());
    };
    // one list by name, as the desktop's
    std::vector<std::pair<QString, QCborMap>> shown;
    const auto add = [&](const QCborMap& r) {
        if ((m_categoryFilter < 0 || r.value(QStringLiteral("category")).toInteger() == m_categoryFilter) && typeFits(r))
            shown.emplace_back(r.value(QStringLiteral("name")).toString().toCaseFolded(), r);
    };
    for (const QCborValue& r : std::as_const(m_ed2kAll))
        add(r.toMap());
    for (const QCborValue& r : std::as_const(m_ed3kAll))
        add(ed3kRow(r.toMap()));
    std::ranges::stable_sort(shown, {}, [](const auto& s) -> const QString& { return s.first; });
    QCborArray rows;
    for (const auto& [name, row] : shown)
        rows.append(row);
    m_downloads->setRows(rows);

    QCborArray uploads;
    for (const QCborValue& r : std::as_const(m_uploadsAll))
        if (typeFits(r.toMap()))
            uploads.append(r);
    m_uploads->setRows(uploads);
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
    if (!client()->isConnected() || client()->coreLoading())
        return;
    // held in the background: quiet for the first minute, then the rows no longer pushed tell of
    // finishes (Android); the page itself does not poll there
    const qint64 held = client()->heldMs();
    if (held >= 0 ? held < kBackgroundMs : isActive())
        return;
    loadEd3k();
    loadEd2k();
}

void TransfersController::loadEd3k()
{
    call(ed3kRequest(), [this](const QCborValue& v) { applyDownloads(v); }, [this, all = m_allNetworks] {
        if (all == m_allNetworks && !m_starting)   // else asked before the switch
            noteAnswered(m_ed3kIn);
    });
}

void TransfersController::loadEd2k()
{
    IpcMessage msg(IpcMsgType::GetDownloads);
    msg.append(true);   // slim
    call(std::move(msg), [this](const QCborValue& v) { applyEd2k(v); }, [this] { noteAnswered(m_ed2kIn); });
}

void TransfersController::noteAnswered(bool& part)
{
    part = true;
    m_downloads->setLoaded(m_ed3kIn && m_ed2kIn);
}

void TransfersController::updateHasCompleted()
{
    bool any = false;
    for (int i = 0; i < m_downloads->count() && !any; ++i)
        any = isClearable(m_downloads->get(i));
    if (any == m_hasCompleted)
        return;
    m_hasCompleted = any;
    emit hasCompletedChanged();
}

void TransfersController::sendFile(const QString& name, const QByteArray& data)
{
    if (DownloadAdder::fileKind(name, data) == u"dlc")   // asks a key service first
        emit notice(tr("The core reads %1...").arg(name));
    DownloadAdder::addFile(client(), this, name, data, std::max(m_categoryFilter, 0), [this, name, data](const DownloadAdder::Result& r) {
        if (r.lost)
            m_waitingFiles.append({name, data});
        emit notice(r.lost ? waitingText() : r.text);
        if (r.ok)
            showAdded(r.otherNetwork);
    });
}

void TransfersController::addWaiting()
{
    if (!coreReady())
        return;
    if (const QStringList links = std::exchange(m_waitingLinks, {}); !links.isEmpty())
        addLink(links.join(u'\n'));
    for (const WaitingFile& f : std::exchange(m_waitingFiles, {}))
        sendFile(f.name, f.data);
}

bool TransfersController::coreReady() const
{
    return client()->isConnected() && !client()->coreLoading();
}

QString TransfersController::waitingText()
{
    return tr("Will be added as soon as the core is connected");
}

void TransfersController::showAdded(bool otherNetwork)
{
    if (otherNetwork && !m_allNetworks)
        setAllNetworks(true);   // refreshes
    else
        refresh();
}

void TransfersController::controlAll(int state, Action action)
{
    // the ids first: an answer changes the list
    QStringList ids;
    for (int i = 0; i < m_downloads->count(); ++i)
        if (const QVariantMap row = m_downloads->get(i); row.value(QStringLiteral("state")).toInt() == state)
            ids.append(row.value(QStringLiteral("id")).toString());
    for (const QString& id : std::as_const(ids))
        control(id, action);
}

} // namespace qdonkey
