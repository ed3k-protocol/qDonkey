#pragma once

/// @file RowModel.h
/// @brief One list model for every list in the app: rows are CBOR maps from the core, each
///        key a role. Rows are matched by a key field so a refresh updates in place (views keep
///        their scroll position and delegates).

#include <QAbstractListModel>
#include <QCborArray>
#include <QCborMap>
#include <QHash>
#include <QList>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>

namespace qdonkey {

class RowModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("owned by a controller")
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    /// Goes up with any change: what a binding on byKey() depends on
    Q_PROPERTY(int revision READ revision NOTIFY countChanged)
    /// The core has answered: no rows means none, not "still loading"
    Q_PROPERTY(bool loaded READ isLoaded NOTIFY loadedChanged)

public:
    /// Adds or derives fields of a row before it is stored (e.g. progress)
    using Decorator = std::function<void(QVariantMap&)>;

    /// @p keyField identifies a row; @p roles every field QML reads
    RowModel(QString keyField, const QStringList& roles, QObject* parent = nullptr);

    void setDecorator(Decorator d) { m_decorator = std::move(d); }

    [[nodiscard]] int count() const { return static_cast<int>(m_rows.size()); }
    [[nodiscard]] int revision() const { return m_revision; }
    [[nodiscard]] bool isLoaded() const { return m_loaded; }
    /// Set by the owner once every part of the list is in
    void setLoaded(bool on);
    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    /// Replaces the list: rows kept by key are updated, others inserted / removed. Order of
    /// @p rows wins.
    void setRows(const QCborArray& rows);
    /// Updates or appends rows without removing others (deltas)
    void mergeRows(const QCborArray& rows);
    void removeKey(const QString& key);
    void appendRow(const QCborMap& row);
    void clear();

    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE QVariantMap byKey(const QString& key) const;
    Q_INVOKABLE int indexOf(const QString& key) const;
    /// Chat messages: the keys of those with @p needle in what they show (text, a file's name,
    /// the sender's nick), any case, in the list's order. Deleted ones are out.
    Q_INVOKABLE QStringList keysWithText(const QString& needle) const;

signals:
    void countChanged();
    void loadedChanged();

private:
    [[nodiscard]] QVariantMap toRow(const QCborMap& m) const;
    [[nodiscard]] QString keyOf(const QVariantMap& row) const;
    /// Per row: may stay where it is while the others move to @p target (key -> new place)
    [[nodiscard]] QList<bool> risingRun(const QHash<QString, int>& target) const;
    void reindex();
    void touched();

    QString m_keyField;
    QHash<int, QByteArray> m_roleNames;
    QList<QVariantMap> m_rows;
    QHash<QString, int> m_index;
    Decorator m_decorator;
    int m_revision = 0;
    bool m_loaded = false;
};

} // namespace qdonkey
