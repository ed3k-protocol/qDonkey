#include "chat/LeafRoomFinder.h"

#include "core/Log.h"

#include <QDateTime>
#include <QFile>

#include <algorithm>
#include <ranges>

namespace qdonkey {

namespace ffi = ::ed3k;

namespace {

constexpr int kLookupMs = 90'000;    ///< packmule holds a search up to 60 s until its Kad is connected
constexpr int kFetchMs = 25'000;     ///< all files
constexpr std::size_t kFilesMax = 32;
constexpr std::size_t kSourcesMax = 3;   ///< asked at once per file

} // namespace

LeafRoomFinder::LeafRoomFinder(RowModel* joined, std::function<QStringList()> entry, QObject* parent)
    : RoomFinder(joined, parent)
    , m_entry(std::move(entry))
{
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        finish(m_lookup ? tr("No ed3k node answers. Try again later") : resultText());
    });
    connect(&LeafNode::instance(), &LeafNode::event, this, &LeafRoomFinder::onEvent);
}

// ---------------------------------------------------------------------------
// Protected
// ---------------------------------------------------------------------------

void LeafRoomFinder::startSearch(const QString& words)
{
    finish({});
    LeafNode& leaf = LeafNode::instance();
    if (!leaf.start()) {
        setState(false, tr("No ed3k node on this phone"));
        return;
    }
    m_words = words;
    m_byKey.clear();
    setFound({});
    // way into Kad; the search itself is held until connected
    // was: waited for KadBootstrapped, which comes only after three nodes reported the address
    leaf.bootstrapKad(m_entry());
    // the node list the core ships with
    if (QFile f(QStringLiteral(":/nodes.ed3knod")); f.open(QIODevice::ReadOnly))
        leaf.post([list = f.readAll()](ffi::Engine& e, ffi::Now now) {
            if (auto n = e.bootstrapOpenFile(now, std::as_bytes(std::span(list.constData(), std::size_t(list.size())))); !n)
                logInfo(QStringLiteral("ed3k leaf: node list not taken (%1)").arg(int(n.error())));
        });
    lookup();
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void LeafRoomFinder::onEvent(const ffi::Event& ev)
{
    if (!isSearching())
        return;
    const auto fileOf = [this](std::uint64_t stream) {
        return std::ranges::find_if(m_files, [stream](const auto& f) { return f.second.streams.contains(stream); });
    };
    std::visit(ffi::Overloaded{
        [&](const ffi::event::KadFound& k) {
            if (m_lookup == k.lookup) {
                m_lookup.reset();
                onFiles(k);
            } else if (const auto it = m_sourceLookups.find(k.lookup); it != m_sourceLookups.end()) {
                const ffi::Root root = it->second;
                m_sourceLookups.erase(it);
                ask(root, k.sources);
            }
        },
        [&](const ffi::event::Sources& s) { ask(s.root, s.sources); },
        [&](const ffi::event::QueueRank& q) {
            if (const auto it = fileOf(q.stream); it != m_files.end()) {
                it->second.streams[q.stream] = q.rank == 0;
                readIfReady(it->first);
            }
        },
        [&](const ffi::event::Hashes& h) { readIfReady(h.root); },
        [&](const ffi::event::Block& b) {
            if (b.offset == 0)
                onFile(b.root, b.data);
        },
        [&](const ffi::event::StreamClosed& c) {
            const auto it = m_files.find(c.root);
            if (it == m_files.end())
                return;
            it->second.streams.erase(c.stream);
            if (it->second.requested == c.stream) {
                it->second.requested = 0;
                readIfReady(c.root);   // another one with a slot
            }
        },
        [](const auto&) {},
    }, ev);
}

void LeafRoomFinder::lookup()
{
    setState(true, tr("Searching Kad..."));
    m_timeout.start(kLookupMs);
    LeafNode::instance().post([this, run = m_run, q = m_words.toUtf8()](ffi::Engine& e, ffi::Now now) {
        if (run != m_run)
            return;
        ffi::Filter filter;
        filter.ext = std::string(eMule::ed3k::kRoomFileSuffix + 1);   // without the dot
        filter.maxSize = eMule::ed3k::kRoomFileMax;
        const auto id = e.search(now, {q.constData(), std::size_t(q.size())}, filter);
        if (id)
            m_lookup = *id;
        else
            finish(tr("The search was refused (error %1)").arg(int(id.error())));
    });
}

void LeafRoomFinder::onFiles(const ffi::event::KadFound& found)
{
    std::map<ffi::Root, const ffi::FoundFile*> byRoot;
    for (const ffi::FoundFile& f : found.files)
        if (f.size > 0 && f.size <= eMule::ed3k::kRoomFileMax
            && QString::fromStdString(f.name).endsWith(QLatin1StringView(eMule::ed3k::kRoomFileSuffix), Qt::CaseInsensitive))
            byRoot.try_emplace(f.root, &f);
    std::vector<const ffi::FoundFile*> list;
    for (const auto& [root, f] : byRoot)
        list.push_back(f);
    std::ranges::stable_sort(list, std::greater{}, [](const ffi::FoundFile* f) { return f->sources; });
    if (list.size() > kFilesMax)
        list.resize(kFilesMax);
    logInfo(QStringLiteral("room search: %1 room files from %2 nodes").arg(list.size()).arg(found.nodes));
    if (list.empty()) {
        finish(found.nodes == 0 ? tr("No ed3k node answers. Try again later") : resultText());
        return;
    }
    setState(true, tr("Reading the rooms found..."));
    m_timeout.start(kFetchMs);
    for (const ffi::FoundFile* f : list) {
        m_files[f->root].size = f->size;
        LeafNode::instance().post([this, run = m_run, root = f->root, size = f->size](ffi::Engine& e, ffi::Now now) {
            if (run != m_run)
                return;
            (void)e.downloadOpen(now, root, size);
            if (const auto id = e.searchSources(now, root))
                m_sourceLookups[*id] = root;
        });
    }
}

void LeafRoomFinder::ask(const ffi::Root& root, const std::vector<ffi::Source>& sources)
{
    const auto it = m_files.find(root);
    if (it == m_files.end())
        return;
    for (const ffi::Source& s : sources) {
        if (it->second.asked.size() >= kSourcesMax || !it->second.asked.insert(s.id).second)
            continue;
        LeafNode::instance().post([this, run = m_run, root, s](ffi::Engine& e, ffi::Now now) {
            const auto file = m_files.find(root);
            if (run != m_run || file == m_files.end())
                return;
            if (const auto stream = e.fileRequest(now, s, ffi::Request{root, file->second.size, {}, 0, false}))
                file->second.streams[*stream] = false;
        });
    }
}

void LeafRoomFinder::readIfReady(const ffi::Root& root)
{
    LeafNode::instance().post([this, run = m_run, root](ffi::Engine& e, ffi::Now now) {
        const auto it = m_files.find(root);
        if (run != m_run || it == m_files.end() || it->second.requested != 0 || !e.canVerify(root, 0))
            return;
        const auto slot = std::ranges::find_if(it->second.streams, [](const auto& s) { return s.second; });
        if (slot == it->second.streams.end())
            return;
        // at most one block (256 KiB)
        const std::array ranges{ffi::Range{0, std::uint32_t(it->second.size)}};
        if (e.blockRequest(now, slot->first, ranges))
            it->second.requested = slot->first;
    });
}

void LeafRoomFinder::onFile(const ffi::Root& root, const ffi::Bytes& data)
{
    const auto it = m_files.find(root);
    if (it == m_files.end() || data.size() != it->second.size)
        return;
    drop(root);
    // signature and `listed` are checked here
    if (const auto list = ffi::roomListRead(data, std::uint64_t(QDateTime::currentSecsSinceEpoch()))) {
        const auto b = list->bytes();
        for (auto& e : eMule::ed3k::readRoomList({reinterpret_cast<const char*>(b.data()), qsizetype(b.size())})) {
            const auto known = m_byKey.find(e.key);
            if (known == m_byKey.end() || known->second.seq < e.seq)
                m_byKey[e.key] = std::move(e);
        }
        const auto official = eMule::ed3k::officialRooms();
        QCborArray rows;
        for (auto& [key, e] : m_byKey) {
            e.official = std::ranges::any_of(official, [&](const auto& o) { return o.key == key; });
            rows.append(rowOf(e));
        }
        setFound(rows);
    }
    if (m_files.empty())
        finish(resultText());
}

void LeafRoomFinder::drop(const ffi::Root& root)
{
    const auto it = m_files.find(root);
    if (it == m_files.end())
        return;
    LeafNode::instance().post([root, streams = std::move(it->second.streams)](ffi::Engine& e, ffi::Now now) {
        for (const auto& [id, slot] : streams)
            (void)e.streamClose(now, id);
        (void)e.downloadClose(now, root);
    });
    m_files.erase(it);
}

void LeafRoomFinder::finish(const QString& text)
{
    ++m_run;
    m_timeout.stop();
    m_lookup.reset();
    m_sourceLookups.clear();
    while (!m_files.empty())
        drop(ffi::Root(m_files.begin()->first));
    setState(false, text);
}

} // namespace qdonkey
