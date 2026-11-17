#pragma once

/// @file SharedController.h
/// @brief Shared files of the core (GetSharedFiles 160, paged; pushes 460/461), with a name
///        filter. Any row streams by its hash.

#include "core/QmlInstance.h"
#include "controllers/PollingController.h"
#include "models/RowModel.h"

#include <QCborArray>
#include <QHash>

namespace qdonkey {

class SharedController : public PollingController, public QmlInstance<SharedController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Shared)
    QML_SINGLETON
    Q_PROPERTY(qdonkey::RowModel* files READ files CONSTANT)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(bool loading READ isLoading NOTIFY loadingChanged)
    Q_PROPERTY(int total READ total NOTIFY loadingChanged)

public:
    explicit SharedController(CoreClient* client, QObject* parent = nullptr);

    [[nodiscard]] RowModel* files() const { return m_files; }
    [[nodiscard]] QString filter() const { return m_filter; }
    void setFilter(const QString& text);
    [[nodiscard]] bool isLoading() const { return m_loading; }
    [[nodiscard]] int total() const { return static_cast<int>(m_all.size()); }

signals:
    void filterChanged();
    void loadingChanged();

protected:
    void reload() override;
    void onPush(const eMule::Ipc::IpcMessage& msg) override;

private:
    void loadPage(const QString& afterHash);
    void applyFilter();

    RowModel* m_files = nullptr;
    QString m_filter;
    bool m_loading = false;
    int m_generation = 0;
    QHash<QString, QCborMap> m_all;     ///< hash -> row
    QList<QString> m_order;             ///< hash order of the pages
    QHash<QString, QCborMap> m_paging;  ///< rows of a load in progress
    QList<QString> m_pagingOrder;
};

} // namespace qdonkey
