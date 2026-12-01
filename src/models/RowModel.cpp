#include "models/RowModel.h"

#include <QSet>

namespace qdonkey {

RowModel::RowModel(QString keyField, const QStringList& roles, QObject* parent)
    : QAbstractListModel(parent)
    , m_keyField(std::move(keyField))
{
    int role = Qt::UserRole + 1;
    for (const QString& name : roles)
        m_roleNames.insert(role++, name.toUtf8());
    // the whole row too, for a details sheet
    m_roleNames.insert(role, QByteArrayLiteral("row"));
}

int RowModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant RowModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const auto name = m_roleNames.value(role);
    if (name == "row")
        return m_rows.at(index.row());
    return m_rows.at(index.row()).value(QString::fromUtf8(name));
}

QHash<int, QByteArray> RowModel::roleNames() const
{
    return m_roleNames;
}

void RowModel::setRows(const QCborArray& rows)
{
    QList<QVariantMap> fresh;
    fresh.reserve(rows.size());
    QSet<QString> keys;
    for (const QCborValue& v : rows) {
        QVariantMap row = toRow(v.toMap());
        if (const QString k = keyOf(row); !keys.contains(k)) {
            keys.insert(k);
            fresh.append(std::move(row));
        }
    }

    // gone rows first, from the bottom
    for (int i = static_cast<int>(m_rows.size()) - 1; i >= 0; --i) {
        if (!keys.contains(keyOf(m_rows.at(i)))) {
            beginRemoveRows({}, i, i);
            m_rows.removeAt(i);
            endRemoveRows();
        }
    }
    reindex();

    // walk the new order: update, move or insert
    for (int i = 0; i < fresh.size(); ++i) {
        const QString k = keyOf(fresh.at(i));
        const int at = m_index.value(k, -1);
        if (at == i) {
            if (m_rows.at(i) != fresh.at(i)) {
                m_rows[i] = fresh.at(i);
                emit dataChanged(index(i), index(i));
            }
            continue;
        }
        if (at > i) {
            beginMoveRows({}, at, at, {}, i);
            m_rows.move(at, i);
            endMoveRows();
            m_rows[i] = fresh.at(i);
            emit dataChanged(index(i), index(i));
        } else {
            beginInsertRows({}, i, i);
            m_rows.insert(i, fresh.at(i));
            endInsertRows();
        }
        reindex();
    }
    touched();
}

void RowModel::mergeRows(const QCborArray& rows)
{
    for (const QCborValue& v : rows) {
        QVariantMap row = toRow(v.toMap());
        const QString k = keyOf(row);
        if (const int at = m_index.value(k, -1); at >= 0) {
            if (m_rows.at(at) != row) {
                m_rows[at] = std::move(row);
                emit dataChanged(index(at), index(at));
            }
        } else {
            const int n = count();
            beginInsertRows({}, n, n);
            m_rows.append(std::move(row));
            m_index.insert(k, n);
            endInsertRows();
        }
    }
    touched();
}

void RowModel::removeKey(const QString& key)
{
    const int at = m_index.value(key, -1);
    if (at < 0)
        return;
    beginRemoveRows({}, at, at);
    m_rows.removeAt(at);
    endRemoveRows();
    reindex();
    touched();
}

void RowModel::appendRow(const QCborMap& row)
{
    mergeRows(QCborArray{row});
}

void RowModel::clear()
{
    if (m_rows.isEmpty())
        return;
    beginResetModel();
    m_rows.clear();
    m_index.clear();
    endResetModel();
    touched();
}

QVariantMap RowModel::get(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row) : QVariantMap{};
}

QVariantMap RowModel::byKey(const QString& key) const
{
    return get(m_index.value(key, -1));
}

int RowModel::indexOf(const QString& key) const
{
    return m_index.value(key, -1);
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

QVariantMap RowModel::toRow(const QCborMap& m) const
{
    QVariantMap row = m.toVariantMap();
    if (m_decorator)
        m_decorator(row);
    return row;
}

QString RowModel::keyOf(const QVariantMap& row) const
{
    return row.value(m_keyField).toString();
}

void RowModel::reindex()
{
    m_index.clear();
    for (int i = 0; i < m_rows.size(); ++i)
        m_index.insert(keyOf(m_rows.at(i)), i);
}

void RowModel::touched()
{
    ++m_revision;
    emit countChanged();
}

} // namespace qdonkey
