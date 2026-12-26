#include "controllers/SearchController.h"

#include "controllers/StatusController.h"
#include "core/CoreClient.h"
#include "core/FileTypes.h"
#include "models/RowModel.h"

#include "IpcProtocol.h"
#include "utils/SearchMerge.h"

#include <QCborArray>
#include <QSettings>

#include <algorithm>
#include <vector>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr int kPollMs = 1500;
// SearchType (core/search/SearchParams.h)
constexpr int kTypeEd3k = 9;
constexpr int kTypeEd3kLive = 10;
constexpr int kTypeAllNetworks = 12;
// metaKind of a row; 0 = eD2K / Kad
constexpr int kKindTorrentMax = 2;
constexpr int kKindUsenet = 3;
constexpr int kKindEd3k = 7;

const QString kNetwork = QStringLiteral("search/network");
const QString kMerge = QStringLiteral("search/mergeNetworks");
const QString kSort = QStringLiteral("search/sort");
const QString kDescending = QStringLiteral("search/sortDescending");

int kindOf(const QCborMap& row)
{
    return int(row.value(QStringLiteral("metaKind")).toInteger());
}

bool isTorrent(const QCborMap& row)
{
    const int kind = kindOf(row);
    return kind > 0 && kind <= kKindTorrentMax;
}

/// The fields the page and the merge use: rows also carry sources and seeds for the desktop
QCborMap slimRow(const QCborMap& full)
{
    QCborMap row;
    for (const auto* key : {"hash", "fileName", "fileSize", "sourceCount", "completeSourceCount", "fileType", "metaKind", "ed3kRoot",
                            "ed3kEd2k", "ed3kSetFiles", "ed3kSetSize", "knownType", "ed3kVerdict", "ed3kHidden", "isSpam", "isKad",
                            "magnet", "metaSeeders", "metaIndexerResult"})
        if (const QCborValue v = full.value(QLatin1StringView(key)); !v.isUndefined())
            row.insert(QLatin1StringView(key), v);
    // SearchResultRow::isIndexerOnly(): the core takes no candidate from it
    row.insert(QStringLiteral("indexerOnly"), !full.value(QStringLiteral("metaIndexerResult")).toString().isEmpty()
                                                  && full.value(QStringLiteral("metaServers")).toArray().isEmpty());
    QCborArray names;
    for (const QCborValue& c : full.value(QStringLiteral("children")).toArray())
        names.append(c.toMap().value(QStringLiteral("fileName")));
    if (!names.isEmpty())
        row.insert(QStringLiteral("otherNames"), names);
    return row;
}

/// NetworkIcons.qml key
QString networkKey(const QCborMap& row)
{
    if (isTorrent(row))
        return QStringLiteral("torrent");
    switch (kindOf(row)) {
    case 0:         return row.value(QStringLiteral("isKad")).toBool() ? QStringLiteral("kad") : QStringLiteral("ed2k");
    case kKindUsenet: return QStringLiteral("usenet");
    case kKindEd3k: return QStringLiteral("ed3k");
    default:        return QStringLiteral("web");
    }
}

qint64 sourcesOf(const QCborMap& row)
{
    return row.value(isTorrent(row) ? QStringLiteral("metaSeeders") : QStringLiteral("sourceCount")).toInteger();
}

eMule::SearchMergeRow mergeRow(const QCborMap& row)
{
    using Kind = eMule::SearchMergeRow::Kind;
    eMule::SearchMergeRow m;
    m.size = row.value(QStringLiteral("fileSize")).toInteger();
    m.name = row.value(QStringLiteral("fileName")).toString();
    for (const QCborValue& n : row.value(QStringLiteral("otherNames")).toArray())
        m.otherNames.append(n.toString());
    if (kindOf(row) == kKindEd3k) {
        m.kind = Kind::Ed3k;
        if (row.value(QStringLiteral("ed3kSetFiles")).toInteger() == 0)   // a folder has none
            m.md4 = row.value(QStringLiteral("ed3kEd2k")).toString();
    } else if (kindOf(row) == 0) {
        m.kind = Kind::Ed2k;
        m.md4 = row.value(QStringLiteral("hash")).toString();
    } else if (isTorrent(row) && !row.value(QStringLiteral("indexerOnly")).toBool()) {
        m.kind = Kind::Torrent;
    }
    return m;
}

} // namespace

SearchController::SearchController(CoreClient* client, StatusController* status, QObject* parent)
    : PollingController(client, kPollMs, parent)
    , m_status(status)
    , m_results(new RowModel(QStringLiteral("hash"), {QStringLiteral("hash"), QStringLiteral("fileName")}, this))
{
    const QSettings s;
    m_network = std::clamp(s.value(kNetwork, -1).toInt(), -1, int(Network::Live));
    m_merge = s.value(kMerge, true).toBool();
    m_sort = Sort(std::clamp(s.value(kSort, int(Sort::Sources)).toInt(), 0, int(Sort::Found)));
    m_descending = s.value(kDescending, true).toBool();
    if (status) {
        // the switches decide about merging and the network while none was chosen
        connect(status, &StatusController::prefsChanged, this, [this, last = QList<bool>()]() mutable {
            const QList<bool> now{m_status->candidates(), m_status->ed2kOn(), m_status->torrentsOn(), m_status->hiding()};
            if (std::exchange(last, now) == now)
                return;
            emit optionsChanged();
            showRows();
        });
    }
}

SearchController::Network SearchController::network() const
{
    if (m_network >= 0)
        return Network(m_network);
    return m_status && m_status->hiding() ? Network::Ed3k : Network::All;
}

void SearchController::setNetwork(Network n)
{
    if (int(n) == m_network)
        return;
    m_network = int(n);
    QSettings().setValue(kNetwork, m_network);
    emit optionsChanged();
}

void SearchController::setTypeFilter(const QString& key)
{
    if (key == m_typeFilter)
        return;
    m_typeFilter = key;
    emit optionsChanged();
    // asked for one type only: the others were never sent
    if (m_searchId != 0 && !m_askedType.isEmpty() && m_askedType != key)
        start(m_query);
    else
        showRows();
}

void SearchController::setMergeNetworks(bool on)
{
    if (on == m_merge)
        return;
    m_merge = on;
    QSettings().setValue(kMerge, on);
    emit optionsChanged();
    showRows();
}

void SearchController::setSort(Sort s)
{
    if (s == m_sort)
        return;
    m_sort = s;
    m_descending = s == Sort::Sources || s == Sort::Size;
    QSettings().setValue(kSort, int(s));
    QSettings().setValue(kDescending, m_descending);
    emit optionsChanged();
    showRows();
}

void SearchController::setSortDescending(bool on)
{
    if (on == m_descending)
        return;
    m_descending = on;
    QSettings().setValue(kDescending, on);
    emit optionsChanged();
    showRows();
}

void SearchController::sortRows(QList<QCborMap>& rows, Sort sort, bool descending)
{
    if (sort == Sort::Found) {
        if (descending)
            std::ranges::reverse(rows);
        return;
    }
    struct Key {
        qint64 number = 0;
        QString name;
        qsizetype at = 0;
    };
    std::vector<Key> keys;
    keys.reserve(size_t(rows.size()));
    for (qsizetype i = 0; i < rows.size(); ++i) {
        const QCborMap& r = std::as_const(rows)[i];
        keys.push_back({sort == Sort::Sources ? r.value(QStringLiteral("sources")).toInteger()
                        : sort == Sort::Size  ? r.value(QStringLiteral("fileSize")).toInteger() : 0,
                        sort == Sort::Name ? r.value(QStringLiteral("fileName")).toString() : QString(), i});
    }
    std::ranges::stable_sort(keys, [descending](const Key& a, const Key& b) {
        const Key& x = descending ? b : a;
        const Key& y = descending ? a : b;
        return x.number != y.number ? x.number < y.number : x.name.compare(y.name, Qt::CaseInsensitive) < 0;
    });
    QList<QCborMap> out;
    out.reserve(rows.size());
    for (const Key& k : keys)
        out.append(rows.at(k.at));
    rows = std::move(out);
}

void SearchController::start(const QString& query)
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
    m_rows.clear();
    m_order.clear();
    m_results->clear();
    const Network net = network();
    // channel files have a type of their own: none asked
    m_askedType = net == Network::Live ? QString() : m_typeFilter;
    // [expression, fileType, type, minSize, maxSize, avail, ext, completeSrc, codec,
    //  minBitrate, minLength, title, album, artist, blendMeta]
    IpcMessage msg(IpcMsgType::StartSearch);
    msg.append(q);
    msg.append(m_askedType);
    msg.append(qint64(net == Network::Live ? kTypeEd3kLive : net == Network::Ed3k ? kTypeEd3k : kTypeAllNetworks));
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
    // was: call(): a refused search kept "Searching..." for ever
    client()->request(std::move(msg), [self = QPointer(this)](const IpcMessage& r) {
        if (!self)
            return;
        if (!CoreClient::ok(r)) {
            self->setRunState(3, {}, CoreClient::errorText(r));
            return;
        }
        const QCborMap m = CoreClient::data(r).toMap();
        self->m_searchId = m.value(QStringLiteral("searchID")).toInteger();
        self->setRunState(int(m.value(QStringLiteral("state")).toInteger()), m.value(QStringLiteral("reason")).toString(), {});
        self->fetch(true);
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

void SearchController::download(const QString& hash)
{
    const QCborMap row = m_rows.value(hash);
    if (row.isEmpty())
        return;
    const QString name = row.value(QStringLiteral("fileName")).toString();
    const qint64 size = row.value(QStringLiteral("fileSize")).toInteger();
    IpcMessage msg(IpcMsgType::Ping);
    if (isTorrent(row)) {
        downloadTorrent(hash, row);
        return;
    }
    switch (kindOf(row)) {
    case kKindEd3k:
        msg = IpcMessage(IpcMsgType::AddEd3kDownload);
        msg.append(row.value(QStringLiteral("ed3kRoot")).toString());
        msg.append(size);
        msg.append(name);
        msg.append(qint64(0));
        msg.append(false);
        msg.append(row.value(QStringLiteral("ed3kEd2k")).toString());   // known: eD2K feeds it too
        break;
    case 0:
        msg = IpcMessage(IpcMsgType::DownloadSearchFile);
        msg.append(hash);
        msg.append(name);
        msg.append(size);
        msg.append(QString());
        msg.append(qint64(0));
        msg.append(m_searchId);   // sources and AICH of the result
        msg.append(false);
        break;
    case kKindUsenet:
        msg = IpcMessage(IpcMsgType::DownloadMetaResult);
        msg.append(m_searchId);
        msg.append(hash);
        msg.append(false);
        msg.append(qint64(0));
        msg.append(qint64(0));
        msg.append(false);
        break;
    default:
        setError(tr("Web results are downloaded on the computer"));
        return;
    }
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
    else if (msg.type() == IpcMsgType::PushSearchResult && m_searchId != 0)
        fetch(false);
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void SearchController::fetch(bool full)
{
    if (m_searchId == 0)
        return;
    if (m_fetching && !full) {
        m_fetchAgain = true;
        return;
    }
    IpcMessage msg(IpcMsgType::GetSearchResults);
    msg.append(m_searchId);
    msg.append(full ? qint64(0) : m_stamp);
    m_fetching = true;
    m_fetchAgain = false;
    const qint64 id = m_searchId;
    client()->request(std::move(msg), [self = QPointer(this), id, full](const IpcMessage& r) {
        if (!self)
            return;
        self->onFetched(r, id, full);
    });
}

void SearchController::onFetched(const IpcMessage& r, qint64 id, bool full)
{
    m_fetching = false;
    if (id != m_searchId || !CoreClient::ok(r))
        return;
    // [ok, rows, stamp, total, more]
    m_stamp = r.fieldInt(2);
    if (full) {
        m_rows.clear();
        m_order.clear();
    }
    for (const QCborValue& v : r.field(1).toArray()) {
        const QCborMap row = slimRow(v.toMap());
        const QString hash = row.value(QStringLiteral("hash")).toString();
        if (!m_rows.contains(hash))
            m_order.append(hash);
        m_rows.insert(hash, row);
    }
    // was: only the first part of a long list came
    if (r.fieldBool(4)) {
        fetch(false);
        return;
    }
    showRows();
    // a row left: a delta cannot say which
    if (!full && r.fieldInt(3) < m_rows.size())
        fetch(true);
    else if (m_fetchAgain)
        fetch(false);
}

void SearchController::setRunState(int state, const QString& reason, const QString& error)
{
    // SearchRunState: 0 queued, 1 running, 2 finished, 3 failed
    m_running = state == 0 || state == 1;
    switch (state) {
    case 0:
        m_stateText = reason.startsWith(u"waiting") && !reason.endsWith(u"previous-search") ? tr("Waiting for the network to connect...")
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

void SearchController::showRows()
{
    // the core judged the type it was asked for, by more than the name
    const QString type = m_typeFilter == m_askedType ? QString() : m_typeFilter;
    QList<QCborMap> shown;
    for (const QString& hash : std::as_const(m_order)) {
        const QCborMap& row = std::as_const(m_rows)[hash];
        if (FileTypes::matches(type, row.value(QStringLiteral("fileName")).toString(), row.value(QStringLiteral("fileType")).toString()))
            shown.append(row);
    }
    std::vector<int> into(size_t(shown.size()), -1);
    if (m_merge && (!m_status || m_status->candidates())) {
        std::vector<eMule::SearchMergeRow> in;
        in.reserve(size_t(shown.size()));
        for (const QCborMap& row : std::as_const(shown))
            in.push_back(mergeRow(row));
        into = eMule::mergeSearchRows(in, !m_status || m_status->ed2kOn(), !m_status || m_status->torrentsOn());
    }
    struct Sum {
        QStringList networks;
        qint64 sources = 0;
        qint64 known = 0;
    };
    std::vector<Sum> sums(size_t(shown.size()));
    // each row's own numbers first, so its network leads the list
    for (const bool own : {true, false})
        for (qsizetype i = 0; i < shown.size(); ++i) {
            const int target = into[size_t(i)];
            if ((target < 0) != own)
                continue;
            const QCborMap& row = std::as_const(shown)[i];
            Sum& s = sums[size_t(own ? i : target)];
            if (const QString n = networkKey(row); !s.networks.contains(n))
                s.networks.append(n);
            s.sources += sourcesOf(row);
            if (s.known == 0)
                s.known = row.value(QStringLiteral("knownType")).toInteger();
        }
    QList<QCborMap> files;
    for (qsizetype i = 0; i < shown.size(); ++i) {
        if (into[size_t(i)] >= 0)
            continue;
        const Sum& s = sums[size_t(i)];
        QCborMap row = shown.at(i);
        row.insert(QStringLiteral("networks"), QCborArray::fromStringList(s.networks));
        row.insert(QStringLiteral("sources"), s.sources);
        row.insert(QStringLiteral("knownType"), s.known);
        files.append(row);
    }
    sortRows(files, m_sort, m_descending);
    QCborArray rows;
    for (const QCborMap& row : std::as_const(files))
        rows.append(row);
    m_results->setRows(rows);
}

void SearchController::downloadTorrent(const QString& hash, const QCborMap& row)
{
    const QString name = row.value(QStringLiteral("fileName")).toString();
    const auto added = [this, name](const QCborValue& v) {
        // BtAddOutcome: 0 added, 1 already there, else the message says why
        const QCborMap m = v.toMap();
        if (m.value(QStringLiteral("outcome")).toInteger() <= 1)
            emit downloadStarted(name);
        else
            setError(m.value(QStringLiteral("message")).toString());
    };
    if (const QString magnet = row.value(QStringLiteral("magnet")).toString(); !magnet.isEmpty()) {
        IpcMessage msg(IpcMsgType::AddMagnet);
        msg.append(magnet);
        msg.append(QString());   // the core's BitTorrent folder
        msg.append(false);
        call(std::move(msg), added);
        return;
    }
    IpcMessage fetchFile(IpcMsgType::FetchMetaFile);
    fetchFile.append(m_searchId);
    fetchFile.append(hash);
    call(std::move(fetchFile), [this, added](const QCborValue& v) {
        IpcMessage msg(IpcMsgType::AddTorrentFile);
        msg.append(v.toMap().value(QStringLiteral("content")));
        msg.append(QString());
        msg.append(false);
        call(std::move(msg), added);
    });
}

} // namespace qdonkey
