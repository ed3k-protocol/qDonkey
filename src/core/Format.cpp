#include "core/Format.h"

#include "utils/SmileyCodes.h"

#include <QDateTime>
#include <QFontDatabase>
#include <QLocale>

#include <array>
#include <cmath>

namespace qdonkey {

QString Format::size(double bytes)
{
    static constexpr std::array units{"B", "KiB", "MiB", "GiB", "TiB"};
    if (bytes < 0)
        return {};
    std::size_t u = 0;
    while (bytes >= 1024.0 && u + 1 < units.size()) {
        bytes /= 1024.0;
        ++u;
    }
    const int decimals = u == 0 ? 0 : (bytes < 10 ? 2 : (bytes < 100 ? 1 : 0));
    return QLocale().toString(bytes, 'f', decimals) + u' ' + QLatin1StringView(units[u]);
}

QString Format::speed(double bytesPerSec)
{
    if (bytesPerSec <= 0.5)
        return {};
    return size(bytesPerSec) + QStringLiteral("/s");
}

QString Format::duration(double seconds)
{
    if (seconds < 0 || !std::isfinite(seconds))
        return {};
    const auto s = static_cast<qint64>(seconds);
    if (s < 60)
        return tr("%1 s").arg(s);
    if (s < 3600)
        return tr("%1 min").arg(s / 60);
    if (s < 86400)
        return tr("%1 h %2 min").arg(s / 3600).arg((s % 3600) / 60);
    return tr("%1 d %2 h").arg(s / 86400).arg((s % 86400) / 3600);
}

QString Format::eta(double remainingBytes, double rate)
{
    if (rate <= 1 || remainingBytes <= 0)
        return {};
    return duration(remainingBytes / rate);
}

QString Format::time(double unixTime)
{
    if (unixTime <= 0)
        return {};
    // ms or s: anything past year 33658 in seconds is ms
    const qint64 ms = unixTime > 1e12 ? static_cast<qint64>(unixTime) : static_cast<qint64>(unixTime * 1000);
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(ms);
    if (t.date() == QDate::currentDate())
        return QLocale().toString(t.time(), QLocale::ShortFormat);
    return QLocale().toString(t, QLocale::ShortFormat);
}

QString Format::cut(QString text, qsizetype maxBytes)
{
    while (text.toUtf8().size() > maxBytes)
        text.chop(text.size() > 1 && text.back().isLowSurrogate() ? 2 : 1);
    return text;
}

QString Format::smiled(const QString& text)
{
    return eMule::SmileyCodes::toEmoji(text);
}

QString Format::marked(const QString& typed, const QString& needle, bool current)
{
    const QString shown = smiled(typed);
    const QString& text = shown.contains(needle, Qt::CaseInsensitive) ? shown : typed;
    if (needle.isEmpty() || !text.contains(needle, Qt::CaseInsensitive))
        return {};
    // black on both reads in light and dark, own bubbles too
    const QString open = QStringLiteral("<span style=\"color:#000000; background-color:%1\">")
                             .arg(current ? QStringLiteral("#ff9632") : QStringLiteral("#ffe97f"));
    QString out = QStringLiteral("<div style=\"white-space:pre-wrap\">");
    qsizetype from = 0;
    for (qsizetype at = 0; (at = text.indexOf(needle, from, Qt::CaseInsensitive)) >= 0; from = at + needle.size())
        out += text.sliced(from, at - from).toHtmlEscaped() + open
             + text.sliced(at, needle.size()).toHtmlEscaped() + QStringLiteral("</span>");
    return out + text.sliced(from).toHtmlEscaped() + QStringLiteral("</div>");
}

QString Format::monoFont()
{
    return QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
}

} // namespace qdonkey
