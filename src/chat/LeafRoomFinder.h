#pragma once

/// @file LeafRoomFinder.h
/// @brief RoomFinder of chat-only mode: the phone's own node (LeafNode) goes into Kad by the
///        gateway and the shipped node list, searches the keyword records of `.ed3kroom` files
///        and reads each file from a source. The files are signed by their room's key, the
///        core library checks that (room.md §5.1).

#include "chat/RoomFinder.h"
#include "tunnel/LeafNode.h"

#include <QSet>
#include <QTimer>

#include <functional>
#include <map>
#include <optional>
#include <set>

namespace qdonkey {

class LeafRoomFinder : public RoomFinder {
    Q_OBJECT

public:
    /// @p entry: nodes known to be up, "<node hex>@ip:port"
    LeafRoomFinder(RowModel* joined, std::function<QStringList()> entry, QObject* parent = nullptr);

protected:
    void startSearch(const QString& words) override;

private:
    /// One `.ed3kroom` file on its way
    struct File {
        std::uint64_t size = 0;
        std::set<::ed3k::NodeId> asked;
        std::map<std::uint64_t, bool> streams;   ///< handle -> slot granted
        std::uint64_t requested = 0;             ///< the stream asked for the bytes
    };

    void onEvent(const ::ed3k::Event& ev);
    void lookup();
    void onFiles(const ::ed3k::event::KadFound& found);
    void ask(const ::ed3k::Root& root, const std::vector<::ed3k::Source>& sources);
    void readIfReady(const ::ed3k::Root& root);
    void onFile(const ::ed3k::Root& root, const ::ed3k::Bytes& data);
    void drop(const ::ed3k::Root& root);
    void finish(const QString& text);

    std::function<QStringList()> m_entry;
    QString m_words;
    std::optional<std::uint64_t> m_lookup;
    std::map<std::uint64_t, ::ed3k::Root> m_sourceLookups;
    std::map<::ed3k::Root, File> m_files;
    std::map<QString, eMule::ed3k::RoomListEntry> m_byKey;
    QTimer m_timeout;
    int m_run = 0;   ///< a posted command of an earlier search does nothing
};

} // namespace qdonkey
