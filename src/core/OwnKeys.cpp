#include "core/OwnKeys.h"

#include <QSettings>
#include <QStringList>

namespace qdonkey {

namespace {

const QString kKeys = QStringLiteral("rooms/ownKeys");
constexpr qsizetype kMaxKeys = 1000;   ///< the oldest go first

} // namespace

OwnKeys& OwnKeys::instance()
{
    static OwnKeys self;
    return self;
}

void OwnKeys::add(const QString& key)
{
    if (key.isEmpty() || m_keys.contains(key))
        return;
    QSettings s;
    QStringList list = s.value(kKeys).toStringList();
    list.append(key);
    while (list.size() > kMaxKeys)
        m_keys.remove(list.takeFirst());
    m_keys.insert(key);
    s.setValue(kKeys, list);
}

void OwnKeys::reload()
{
    const QStringList list = QSettings().value(kKeys).toStringList();
    m_keys = QSet<QString>(list.cbegin(), list.cend());
}

} // namespace qdonkey
