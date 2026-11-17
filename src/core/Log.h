#pragma once

/// @file Log.h
/// @brief App log: one category ("qdonkey"), use instead of qDebug. Lines also go to a small
///        in-memory ring the Core page shows.

#include <QLoggingCategory>
#include <QString>
#include <QStringList>

namespace qdonkey {

Q_DECLARE_LOGGING_CATEGORY(lcApp)

void logDebug(const QString& msg);
void logInfo(const QString& msg);
void logWarning(const QString& msg);
void logError(const QString& msg);

/// Newest last, at most kLogRing lines
[[nodiscard]] QStringList recentLog();
inline constexpr int kLogRing = 500;

} // namespace qdonkey
