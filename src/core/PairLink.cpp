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
    bool ok = false;
    const int port = value(QStringLiteral("p")).toInt(&ok);
    if (ok && port > 0 && port < 65536)
        link.port = static_cast<uint16_t>(port);
    link.fingerprint = normalizeFingerprint(value(QStringLiteral("fp")));
    link.token = value(QStringLiteral("t"));
    link.identities = value(QStringLiteral("i"));
    static const QRegularExpression hex32(QStringLiteral("^[0-9a-f]{32}$"));
    const QString node = value(QStringLiteral("n")).trimmed().toLower();
    if (hex32.match(node).hasMatch()) {
        link.nodeId = node;
        const QString ps = value(QStringLiteral("ps")).trimmed().toLower();
        if (hex32.match(ps).hasMatch())
            link.pairSecret = ps;
        const int u = value(QStringLiteral("u")).toInt(&ok);
        if (ok && u > 0 && u < 65536)
            link.udpPort = static_cast<uint16_t>(u);
        const auto list = [&value](const QString& key) {
            QStringList out = value(key).split(u',', Qt::SkipEmptyParts);
            for (QString& s : out)
                s = s.trimmed();
            return out;
        };
        link.endpoints = list(QStringLiteral("e"));
        link.relays = list(QStringLiteral("r"));
        link.seeds = list(QStringLiteral("s"));
        link.lan = list(QStringLiteral("l"));
        if (const QString f = value(QStringLiteral("f")).trimmed(); f.startsWith(u"ed3k:friend?", Qt::CaseInsensitive))
            link.friendLink = f;
    }
    // no address: only what finds it in Kad will do
    if (link.host.isEmpty() && (link.nodeId.isEmpty() || link.friendLink.isEmpty()))
        return std::nullopt;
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
