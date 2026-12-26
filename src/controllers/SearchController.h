#pragma once

/// @file SearchController.h
/// @brief Keyword search (StartSearch 150) of all networks at once, ed3k alone or its live
///        channels: one search at a time, rows fetched as deltas (GetSearchResults 151).
///        "Merge networks" shows one file found on several networks as one row, by the desktop's
///        own rule (core/utils/SearchMerge.h). A row downloads by its network.

#include "core/QmlInstance.h"
#include "controllers/PollingController.h"
#include "models/RowModel.h"

#include <QCborMap>
#include <QHash>
#include <QPointer>
#include <QStringList>
#include <QTimer>

namespace qdonkey {

class StatusController;

class SearchController : public PollingController, public QmlInstance<SearchController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Search)
    QML_SINGLETON
    Q_PROPERTY(qdonkey::RowModel* results READ results CONSTANT)
    Q_PROPERTY(bool running READ isRunning NOTIFY stateChanged)
    Q_PROPERTY(QString stateText READ stateText NOTIFY stateChanged)
    Q_PROPERTY(QString lastQuery READ lastQuery NOTIFY stateChanged)
    Q_PROPERTY(Network network READ network WRITE setNetwork NOTIFY optionsChanged)
    /// FileTypes key, "" all: asked of the networks and applied to the rows shown
    Q_PROPERTY(QString typeFilter READ typeFilter WRITE setTypeFilter NOTIFY optionsChanged)
    /// Order of the results; kept. By sources, most first, unless chosen otherwise
    Q_PROPERTY(Sort sort READ sort WRITE setSort NOTIFY optionsChanged)
    Q_PROPERTY(bool sortDescending READ sortDescending WRITE setSortDescending NOTIFY optionsChanged)
    Q_PROPERTY(bool mergeNetworks READ mergeNetworks WRITE setMergeNetworks NOTIFY optionsChanged)

public:
    enum class Network { All = 0, Ed3k = 1, Live = 2 };
    Q_ENUM(Network)
    /// Found: as the core sent them
    enum class Sort { Sources = 0, Size = 1, Name = 2, Found = 3 };
    Q_ENUM(Sort)

    /// @p status: the core's network switches; null: all on
    explicit SearchController(CoreClient* client, StatusController* status = nullptr, QObject* parent = nullptr);

    [[nodiscard]] RowModel* results() const { return m_results; }
    [[nodiscard]] bool isRunning() const { return m_running; }
    [[nodiscard]] QString stateText() const { return m_stateText; }
    [[nodiscard]] QString lastQuery() const { return m_query; }
    /// Never chosen: all networks, but ed3k alone while the core hides (the words would go to
    /// servers and Kad in the open)
    [[nodiscard]] Network network() const;
    void setNetwork(Network n);
    [[nodiscard]] QString typeFilter() const { return m_typeFilter; }
    void setTypeFilter(const QString& key);
    [[nodiscard]] bool mergeNetworks() const { return m_merge; }
    void setMergeNetworks(bool on);
    [[nodiscard]] Sort sort() const { return m_sort; }
    /// With the order's usual direction: names from A, numbers from the largest
    void setSort(Sort s);
    [[nodiscard]] bool sortDescending() const { return m_descending; }
    void setSortDescending(bool on);
    /// @p rows (fields sources, fileSize, fileName) in that order; equal ones keep theirs
    static void sortRows(QList<QCborMap>& rows, Sort sort, bool descending);

    Q_INVOKABLE void start(const QString& query);
    Q_INVOKABLE void stop();
    /// The result @p hash (row field `hash`), on its own network
    Q_INVOKABLE void download(const QString& hash);

signals:
    void stateChanged();
    void optionsChanged();
    void downloadStarted(const QString& name);

protected:
    void reload() override;
    void onPush(const eMule::Ipc::IpcMessage& msg) override;

private:
    void fetch(bool full);
    void onFetched(const eMule::Ipc::IpcMessage& r, qint64 id, bool full);
    void setRunState(int state, const QString& reason, const QString& error);
    /// m_rows into the model: type filter, then merged
    void showRows();
    void downloadTorrent(const QString& hash, const QCborMap& row);

    QPointer<StatusController> m_status;
    RowModel* m_results = nullptr;
    QHash<QString, QCborMap> m_rows;   ///< hash -> row, the fields used only
    QStringList m_order;
    QString m_query;
    QString m_typeFilter;
    QString m_askedType;               ///< the type the search on screen was asked for
    int m_network = -1;                ///< -1: never chosen
    bool m_merge = true;
    Sort m_sort = Sort::Sources;
    bool m_descending = true;
    qint64 m_searchId = 0;
    qint64 m_stamp = 0;
    bool m_running = false;
    bool m_fetching = false;
    bool m_fetchAgain = false;         ///< news came during a fetch
    QString m_stateText;
};

} // namespace qdonkey
