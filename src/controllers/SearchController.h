#pragma once

/// @file SearchController.h
/// @brief ed3k keyword search (StartSearch 150, SearchType::Ed3k = 9) through the core's node:
///        one search at a time, rows fetched as deltas (GetSearchResults 151), download by root.

#include "core/QmlInstance.h"
#include "controllers/PollingController.h"
#include "models/RowModel.h"

namespace qdonkey {

class SearchController : public PollingController, public QmlInstance<SearchController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Search)
    QML_SINGLETON
    Q_PROPERTY(qdonkey::RowModel* results READ results CONSTANT)
    Q_PROPERTY(bool running READ isRunning NOTIFY stateChanged)
    Q_PROPERTY(QString stateText READ stateText NOTIFY stateChanged)
    Q_PROPERTY(QString lastQuery READ lastQuery NOTIFY stateChanged)

public:
    explicit SearchController(CoreClient* client, QObject* parent = nullptr);

    [[nodiscard]] RowModel* results() const { return m_results; }
    [[nodiscard]] bool isRunning() const { return m_running; }
    [[nodiscard]] QString stateText() const { return m_stateText; }
    [[nodiscard]] QString lastQuery() const { return m_query; }

    /// @p live: ed3k live channels instead of files (SearchType 10)
    Q_INVOKABLE void start(const QString& query, bool live = false);
    Q_INVOKABLE void stop();
    /// Row @p index of results: AddEd3kDownload by its root
    Q_INVOKABLE void download(int index);

signals:
    void stateChanged();
    void downloadStarted(const QString& name);

protected:
    void reload() override;
    void onPush(const eMule::Ipc::IpcMessage& msg) override;

private:
    void fetch(bool full);
    void onFetched(const eMule::Ipc::IpcMessage& r, qint64 id, bool full);
    void setRunState(int state, const QString& reason, const QString& error);

    RowModel* m_results = nullptr;
    QString m_query;
    qint64 m_searchId = 0;
    qint64 m_stamp = 0;
    bool m_running = false;
    bool m_fetching = false;
    QString m_stateText;
};

} // namespace qdonkey
