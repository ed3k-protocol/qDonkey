#include "models/RowModel.h"

#include <QSet>

#include <algorithm>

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

void RowModel::setLoaded(bool on)
{
    if (on == m_loaded)
        return;
    m_loaded = on;
    emit loadedChanged();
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

    // a mostly new list (first load, another filter): row by row would reindex per insert
    const auto kept = std::ranges::count_if(m_rows, [&](const QVariantMap& r) { return keys.contains(keyOf(r)); });
    if (kept * 2 < fresh.size() || kept * 2 < m_rows.size()) {
        beginResetModel();
        m_rows = std::move(fresh);
        reindex();
        endResetModel();
        touched();
        return;
    }

    // gone rows first, from the bottom
    for (int i = static_cast<int>(m_rows.size()) - 1; i >= 0; --i) {
        if (!keys.contains(keyOf(m_rows.at(i)))) {
            beginRemoveRows({}, i, i);
            m_rows.removeAt(i);
            endRemoveRows();
        }
    }

    // a new order: the fewest rows leave their place (all but a longest rising run), and come
    // back below as new ones. One row that climbed is one change, not one per row it passed
    QHash<QString, int> target;
    for (int i = 0; i < fresh.size(); ++i)
        target.insert(keyOf(fresh.at(i)), i);
    const QList<bool> stays = risingRun(target);
    for (int i = static_cast<int>(m_rows.size()) - 1; i >= 0; --i) {
        if (!stays.at(i)) {
            beginRemoveRows({}, i, i);
            m_rows.removeAt(i);
            endRemoveRows();
        }
    }
    for (int i = 0; i < fresh.size(); ++i) {
        if (i < m_rows.size() && keyOf(m_rows.at(i)) == keyOf(fresh.at(i))) {
            if (m_rows.at(i) != fresh.at(i)) {
                m_rows[i] = fresh.at(i);
                emit dataChanged(index(i), index(i));
            }
            continue;
        }
        beginInsertRows({}, i, i);
        m_rows.insert(i, fresh.at(i));
        endInsertRows();
    }
    reindex();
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

QStringList RowModel::keysWithText(const QString& needle) const
{
    QStringList keys;
    if (needle.isEmpty())
        return keys;
    const auto has = [&needle](const QVariant& v) { return v.toString().contains(needle, Qt::CaseInsensitive); };
    for (const QVariantMap& row : m_rows) {
        if (row.value(QStringLiteral("retracted")).toBool())
            continue;
        // an own message shows no nick
        if (has(row.value(QStringLiteral("text")))
            || has(row.value(QStringLiteral("media")).toMap().value(QStringLiteral("name")))
            || (!row.value(QStringLiteral("mine")).toBool() && has(row.value(QStringLiteral("nick")))))
            keys.append(keyOf(row));
    }
    return keys;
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

QList<bool> RowModel::risingRun(const QHash<QString, int>& target) const
{
    // patience sorting: tails[n] = the row a rising run of n + 1 ends at best
    QList<int> at, tails, before(m_rows.size(), -1);
    at.reserve(m_rows.size());
    for (const QVariantMap& r : m_rows)
        at.append(target.value(keyOf(r)));
    for (int i = 0; i < at.size(); ++i) {
        const auto it = std::ranges::lower_bound(tails, at.at(i), {}, [&at](int row) { return at.at(row); });
        if (it != tails.begin())
            before[i] = *std::prev(it);
        if (it == tails.end())
            tails.append(i);
        else
            *it = i;
    }
    QList<bool> stays(m_rows.size(), false);
    for (int i = tails.isEmpty() ? -1 : tails.constLast(); i >= 0; i = before.at(i))
        stays[i] = true;
    return stays;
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
