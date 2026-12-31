#pragma once

/// @file Format.h
/// @brief Sizes, speeds and times for QML (singleton "Fmt").

#include <QObject>
#include <QString>
#include <QtQmlIntegration/qqmlintegration.h>

namespace qdonkey {

class Format : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Fmt)
    QML_SINGLETON

public:
    using QObject::QObject;

    /// 1.2 MiB, 512 B
    Q_INVOKABLE static QString size(double bytes);
    /// 1.2 MiB/s; 0 = "" so idle rows stay quiet
    Q_INVOKABLE static QString speed(double bytesPerSec);
    /// 3 h 12 min, 45 s; negative = ""
    Q_INVOKABLE static QString duration(double seconds);
    /// Remaining time at @p rate; "" when unknown
    Q_INVOKABLE static QString eta(double remainingBytes, double rate);
    /// Unix seconds or ms to a short local time ("14:03" today, else date)
    Q_INVOKABLE static QString time(double unixTime);
    /// @p text cut at a character to @p maxBytes of UTF-8
    [[nodiscard]] static QString cut(QString text, qsizetype maxBytes);
    /// @p text with the desktop's smiley codes (":-D") as emoji; plain text stays plain text
    Q_INVOKABLE static QString smiled(const QString& text);
    /// @p text as rich text with every @p needle marked, for Text.RichText: the text itself is
    /// escaped, so a peer's words are never markup. "" when it is not in there.
    /// Smileys as in smiled(), unless @p needle is only in the text as typed.
    Q_INVOKABLE static QString marked(const QString& text, const QString& needle, bool current);
    /// The system's fixed-width font family (logs, .nfo)
    Q_INVOKABLE static QString monoFont();
};

} // namespace qdonkey
