#include "core/PairLink.h"

#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

namespace qdonkey {

std::optional<PairLink> PairLink::parse(const QString& text)
{
    const QUrl url(text.trimmed());
    if (url.scheme() != u"qdonkey" || url.host() != u"pair")
        return std::nullopt;
    // values were percent-encoded one by one: decode each once
    const QUrlQuery q(url.query(QUrl::FullyEncoded));
    const auto value = [&q](const QString& key) {
        return QUrl::fromPercentEncoding(q.queryItemValue(key, QUrl::FullyEncoded).toLatin1());
    };
    PairLink link;
    link.host = value(QStringLiteral("h")).trimmed();
    if (link.host.startsWith(u'[') && link.host.endsWith(u']'))
        link.host = link.host.mid(1, link.host.size() - 2);
    if (link.host.isEmpty())
        return std::nullopt;
    bool ok = false;
    const int port = value(QStringLiteral("p")).toInt(&ok);
    if (ok && port > 0 && port < 65536)
        link.port = static_cast<uint16_t>(port);
    link.fingerprint = normalizeFingerprint(value(QStringLiteral("fp")));
    link.token = value(QStringLiteral("t"));
    return link;
}

QString PairLink::normalizeFingerprint(const QString& fp)
{
    QString hex = fp.trimmed().toLower();
    hex.remove(u':');
    static const QRegularExpression sha256(QStringLiteral("^[0-9a-f]{64}$"));
    return sha256.match(hex).hasMatch() ? hex : QString{};
}

} // namespace qdonkey
