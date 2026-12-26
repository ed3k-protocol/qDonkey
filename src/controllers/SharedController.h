#pragma once

/// @file SharedController.h
/// @brief Shared files of the core: the core filters and sorts them (GetSharedFiles 160 with a
///        query), the phone holds the part scrolled to. Pushes 460/461 keep it current. Any row
///        streams by its hash.

#include "core/QmlInstance.h"
#include "controllers/PollingController.h"
#include "models/RowModel.h"

#include <QTimer>

namespace qdonkey {

class SharedController : public PollingController, public QmlInstance<SharedController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Shared)
    QML_SINGLETON
    Q_PROPERTY(qdonkey::RowModel* files READ files CONSTANT)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    /// FileTypes key, "" all
    Q_PROPERTY(QString typeFilter READ typeFilter WRITE setTypeFilter NOTIFY filterChanged)
    Q_PROPERTY(bool loading READ isLoading NOTIFY loadingChanged)
    /// All shared files, whatever the filter
    Q_PROPERTY(int total READ total NOTIFY loadingChanged)

public:
    explicit SharedController(CoreClient* client, QObject* parent = nullptr);

    [[nodiscard]] RowModel* files() const { return m_files; }
    [[nodiscard]] QString filter() const { return m_filter; }
    void setFilter(const QString& text);
    [[nodiscard]] QString typeFilter() const { return m_typeFilter; }
    void setTypeFilter(const QString& key);
    [[nodiscard]] bool isLoading() const { return m_loading; }
    [[nodiscard]] int total() const { return m_total; }

    /// The list's end is near: the next rows, if there are any
    Q_INVOKABLE void fetchMore();

signals:
    void filterChanged();
    void loadingChanged();

protected:
    void reload() override;
    void onPush(const eMule::Ipc::IpcMessage& msg) override;
    void onDisconnected() override;

private:
    /// Rows [offset, offset + count) of the filtered list
    void load(int offset, int count);
    void newFilter(int delayMs);
    void setLoading(bool on);

    RowModel* m_files = nullptr;
    QString m_filter;
    QString m_typeFilter;
    QTimer m_filterDelay;    ///< while words are typed
    QTimer m_pushDelay;      ///< files came: at most one reload in a while
    bool m_loading = false;
    bool m_newFilter = false;   ///< the rows shown are another filter's
    int m_generation = 0;
    int m_total = 0;
    int m_matched = 0;
};

} // namespace qdonkey
