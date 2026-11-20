#include "app/FinishWatch.h"

#include <QCborMap>
#include <QSettings>

#include <utility>

namespace qdonkey {

FinishWatch::FinishWatch(QString core, QString list)
    : m_core(std::move(core))
    , m_list(std::move(list))
{
}

QStringList FinishWatch::update(const QCborArray& rows, const QString& keyField)
{
    // a fresh QSettings: the check process may have written since
    QSettings s;
    const QString key = settingsKey();
    const bool known = s.contains(key);
    const QStringList before = s.value(key).toStringList();
    QStringList open;
    QStringList finished;
    for (const QCborValue& v : rows) {
        const QCborMap r = v.toMap();
        const QString id = r.value(keyField).toString();
        if (id.isEmpty())
            continue;
        if (r.value(QStringLiteral("state")).toInteger() == kStateComplete) {
            if (known && before.contains(id))
                finished.append(r.value(QStringLiteral("name")).toString());
        } else {
            open.append(id);
        }
    }
    open.sort();
    if (!known || open != before)
        s.setValue(key, open);
    return finished;
}

void FinishWatch::clearAll()
{
    QSettings().remove(QStringLiteral("finish"));
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

QString FinishWatch::settingsKey() const
{
    // "/" and ":" are group separators or awkward in some backends
    QString core = m_core;
    core.replace(u'/', u'_').replace(u':', u'_');
    return QStringLiteral("finish/%1/%2").arg(core, m_list);
}

} // namespace qdonkey
