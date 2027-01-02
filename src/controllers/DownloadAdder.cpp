#include "controllers/DownloadAdder.h"

#include "core/CoreClient.h"

#include "IpcProtocol.h"

#include <QCborMap>
#include <QPointer>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr qsizetype kMaxContainer = 4 << 20;   ///< OpenHosterContainer

bool startsWith(const QString& s, QLatin1StringView prefix)
{
    return s.startsWith(prefix, Qt::CaseInsensitive);
}

/// ed3k:file link of a torrent set: the BitTorrent engine takes it
bool isTorrentSet(const QString& link)
{
    static const QRegularExpression bt(QStringLiteral("[?&]bt=([0-9a-fA-F]{64}|[0-9a-fA-F]{40})(&|$)"));
    return bt.match(link).hasMatch();
}

/// DownloadSearchFile: an ed2k:// link as it is, or hash, name and size
IpcMessage ed2kRequest(const QString& link, const QString& hash, const QString& name, qint64 size, int category)
{
    IpcMessage msg(IpcMsgType::DownloadSearchFile);
    msg.append(hash);
    msg.append(name);
    msg.append(size);
    msg.append(link);
    msg.append(qint64(category));
    return msg;
}

IpcMessage magnetRequest(const QString& uri, int category)
{
    IpcMessage msg(IpcMsgType::AddMagnet);
    msg.append(uri);
    msg.append(QString());   // the core's BitTorrent folder
    msg.append(false);
    for (int i = 0; i < 3; ++i)
        msg.append(QCborValue());   // the core's defaults
    msg.append(qint64(category));
    return msg;
}

} // namespace

QStringList DownloadAdder::splitLinks(const QString& text)
{
    // a magnet may hold an ed2k:// link: only one after a blank starts a new link
    static const QRegularExpression gap(QStringLiteral("\\s+(?=ed2k://|ed3k:|magnet:\\?)"),
                                        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    QStringList links;
    for (const QString& part : text.split(gap, Qt::SkipEmptyParts))
        if (const QString link = part.trimmed(); !link.isEmpty() && !links.contains(link))
            links.append(link);
    return links;
}

std::optional<IpcMessage> DownloadAdder::linkRequest(const QString& link, int category)
{
    if (startsWith(link, QLatin1StringView("ed3k:"))) {
        if (isTorrentSet(link))
            return magnetRequest(link, category);
        IpcMessage msg(IpcMsgType::AddEd3kDownloadLink);
        msg.append(link);
        msg.append(qint64(category));
        msg.append(false);
        return msg;
    }
    if (startsWith(link, QLatin1StringView("ed2k://")))
        return ed2kRequest(link, {}, {}, 0, category);
    if (!startsWith(link, QLatin1StringView("magnet:?")))
        return std::nullopt;
    const QUrlQuery query(link.mid(8));
    bool torrent = false;
    for (const auto& [key, value] : query.queryItems(QUrl::FullyDecoded)) {
        // as the desktop: an eD2K hash or link in a magnet wins
        const QString k = key.toLower();
        if (k == u"xt" || k.startsWith(u"xt.")) {
            static const QRegularExpression ed2k(QStringLiteral("^urn:ed2k(?:hash)?:([0-9a-f]{32})$"), QRegularExpression::CaseInsensitiveOption);
            if (const auto m = ed2k.match(value); m.hasMatch()) {
                const qint64 size = query.queryItemValue(QStringLiteral("xl")).toLongLong();
                if (size <= 0)
                    return std::nullopt;
                const QString name = query.queryItemValue(QStringLiteral("dn"), QUrl::FullyDecoded).replace(u'+', u' ');
                return ed2kRequest({}, m.captured(1), name.isEmpty() ? m.captured(1) : name, size, category);
            }
            torrent |= startsWith(value, QLatin1StringView("urn:btih:")) || startsWith(value, QLatin1StringView("urn:btmh:"));
        } else if ((k == u"xs" || k == u"as") && startsWith(value, QLatin1StringView("ed2k://"))) {
            return ed2kRequest(value, {}, {}, 0, category);
        }
    }
    return torrent ? std::optional(magnetRequest(link, category)) : std::nullopt;
}

QString DownloadAdder::fileKind(const QString& name, const QByteArray& data)
{
    for (const auto* kind : {"torrent", "nzb", "dlc"})
        if (name.endsWith(u'.' + QLatin1StringView(kind), Qt::CaseInsensitive))
            return QLatin1StringView(kind);
    // a download the phone saved under another name
    if (data.startsWith('d') && data.contains("4:info"))
        return QStringLiteral("torrent");
    if (data.first(qMin<qsizetype>(data.size(), 4096)).contains("<nzb"))
        return QStringLiteral("nzb");
    return {};
}

void DownloadAdder::addLink(CoreClient* client, QObject* context, const QString& link, int category, Done done)
{
    auto msg = linkRequest(link, category);
    if (!msg) {
        done({.text = tr("This is no magnet, eD2K or ed3k download link")});
        return;
    }
    const IpcMsgType type = msg->type();
    client->request(std::move(*msg), [context = QPointer(context), done = std::move(done), type](const IpcMessage& r) {
        if (!context)
            return;
        const QCborMap m = CoreClient::data(r).toMap();
        // AddMagnet answers {outcome, id, message}: 0 added, 1 duplicate
        const qint64 outcome = type == IpcMsgType::AddMagnet ? m.value(QStringLiteral("outcome")).toInteger() : 0;
        Result res{.ok = CoreClient::ok(r) && outcome <= 1, .text = {}, .otherNetwork = type == IpcMsgType::AddMagnet, .lost = !r.isValid()};
        if (res.ok)
            res.text = outcome == 1 ? tr("Already in the core's downloads") : tr("Added to the core's downloads");
        else if (outcome > 1)
            res.text = m.value(QStringLiteral("message")).toString();
        else
            res.text = CoreClient::errorText(r);
        if (res.text.isEmpty())   // eD2K: a plain no
            res.text = type == IpcMsgType::DownloadSearchFile ? tr("Not added: the core has this file already, or the link is not valid")
                                                              : tr("The core did not do that");
        done(res);
    });
}

void DownloadAdder::addFile(CoreClient* client, QObject* context, const QString& name, const QByteArray& data, int category, Done done)
{
    const QString kind = fileKind(name, data);
    IpcMessage msg(IpcMsgType::Ping);
    if (kind == u"nzb") {
        msg = IpcMessage(IpcMsgType::AddNzb);
        msg.append(QCborValue(data));
        msg.append(name);
        msg.append(false);       // automatic
        msg.append(false);       // force
        msg.append(QString());   // password
        msg.append(qint64(category));
    } else if (kind == u"torrent") {
        msg = IpcMessage(IpcMsgType::AddTorrentFile);
        msg.append(QCborValue(data));
        msg.append(QString());   // the core's BitTorrent folder
        msg.append(false);
        for (int i = 0; i < 3; ++i)
            msg.append(QCborValue());   // the core's defaults
        msg.append(qint64(category));
    } else if (kind == u"dlc") {
        if (data.size() > kMaxContainer) {
            done({.text = tr("%1 is too large").arg(name)});
            return;
        }
        msg = IpcMessage(IpcMsgType::OpenHosterContainer);
        msg.append(name);
        msg.append(QCborValue(data));
        msg.append(false);   // not the Link Grabber
        msg.append(true);    // add: the core adds the links
    } else {
        done({.text = tr("%1 is no .torrent, .dlc or .nzb file").arg(name)});
        return;
    }
    client->request(std::move(msg), [context = QPointer(context), done = std::move(done), name, kind](const IpcMessage& r) {
        if (!context)
            return;
        const QCborMap m = CoreClient::data(r).toMap();
        Result res{.ok = CoreClient::ok(r), .text = {}, .otherNetwork = true, .lost = !r.isValid()};
        if (!res.ok) {
            res.text = CoreClient::errorText(r);
            if (kind == u"dlc" && r.isValid())
                res.text = containerError(res.text);
        } else if (kind == u"torrent" && m.value(QStringLiteral("outcome")).toInteger() > 1) {
            res.ok = false;
            res.text = m.value(QStringLiteral("message")).toString();
        } else if (kind == u"dlc" && !m.contains(QStringLiteral("added"))) {
            res.ok = false;   // a core before `add`: it read the file and asks on the desktop
            res.text = tr("This core cannot add the links of a DLC file for the phone yet, please update eMule Qt");
        } else if (kind == u"dlc") {
            //: %1 file name, %n links
            res.text = tr("%1: %n link(s) added to the core's hoster downloads", nullptr, int(m.value(QStringLiteral("added")).toInteger())).arg(name);
        } else {
            res.text = tr("%1 added to the core's downloads").arg(name);
        }
        if (res.text.isEmpty())
            res.text = tr("The core did not do that");
        done(res);
    });
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

QString DownloadAdder::containerError(const QString& error)
{
    const QString code = error.section(u':', 0, 0);
    if (code == u"limit")
        return tr("The DLC key service refuses for now, try again in a few minutes");
    if (code == u"invalid")
        return tr("This is no valid DLC file, or it holds no links");
    if (code == u"password")
        return tr("The DLC file is protected by a password");
    if (code == u"unavailable")
        return tr("The core's hoster resolver is not ready");
    if (code == u"hoster downloads are off")
        return tr("Hoster downloads are off in the core");
    return tr("The DLC file could not be read");
}

} // namespace qdonkey
