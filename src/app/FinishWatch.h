#pragma once

/// @file FinishWatch.h
/// @brief Downloads not finished at the last look, per core and list, kept in QSettings: a
///        finish is told once, by the app (list or push) or by the background check while the
///        app is closed (FinishCheck), whichever sees it first.

#include <QCborArray>
#include <QString>
#include <QStringList>

namespace qdonkey {

class FinishWatch {
public:
    /// @p core "host:port"; @p list "ed3k" or "ed2k"
    FinishWatch(QString core, QString list);

    /// @p rows: download rows with @p keyField, "name" and "state" (3 = complete; eD2K rows as
    /// the app maps them). Returns the names finished since the last look (none on the first
    /// look of this core and list) and stores the rows still open.
    QStringList update(const QCborArray& rows, const QString& keyField);

    /// Forget every core's state (tests)
    static void clearAll();

    static constexpr int kStateComplete = 3;

private:
    [[nodiscard]] QString settingsKey() const;

    QString m_core;
    QString m_list;
};

} // namespace qdonkey
