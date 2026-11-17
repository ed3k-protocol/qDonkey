#include "core/Log.h"

#include <QDateTime>
#include <QMutex>
#include <QMutexLocker>

#include <deque>

namespace qdonkey {

Q_LOGGING_CATEGORY(lcApp, "qdonkey")

namespace {

QMutex s_mutex;
std::deque<QString> s_ring;

void remember(QChar level, const QString& msg)
{
    const QMutexLocker lock(&s_mutex);
    s_ring.push_back(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss ")) + level + u' ' + msg);
    while (s_ring.size() > kLogRing)
        s_ring.pop_front();
}

} // namespace

void logDebug(const QString& msg)
{
    qCDebug(lcApp).noquote() << msg;
}

void logInfo(const QString& msg)
{
    remember(u'I', msg);
    qCInfo(lcApp).noquote() << msg;
}

void logWarning(const QString& msg)
{
    remember(u'W', msg);
    qCWarning(lcApp).noquote() << msg;
}

void logError(const QString& msg)
{
    remember(u'E', msg);
    qCCritical(lcApp).noquote() << msg;
}

QStringList recentLog()
{
    const QMutexLocker lock(&s_mutex);
    return {s_ring.begin(), s_ring.end()};
}

} // namespace qdonkey
