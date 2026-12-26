#include "controllers/UploadDetailsController.h"

#include "core/CoreClient.h"
#include "core/Format.h"
#include "models/RowModel.h"

#include "IpcProtocol.h"

#include <QCborMap>
#include <QLocale>

#include <array>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr int kPollMs = 2000;

/// "🇩🇪 Germany"; empty without a code
QString countryText(const QString& cc)
{
    if (cc.size() != 2)
        return {};
    QString flag;
    for (const QChar c : cc.toUpper()) {
        if (c < u'A' || c > u'Z')
            return cc;
        flag += QString::fromUcs4(std::array{char32_t(0x1F1E6 + (c.unicode() - u'A'))}.data(), 1);
    }
    const QLocale::Territory t = QLocale::codeToTerritory(cc);
    return flag + u' ' + (t == QLocale::AnyTerritory ? cc.toUpper() : QLocale::territoryToString(t));
}

} // namespace

UploadDetailsController::UploadDetailsController(CoreClient* client, RowModel* uploads, QObject* parent)
    : PollingController(client, kPollMs, parent)
    , m_uploads(uploads)
{
    connect(m_uploads, &RowModel::countChanged, this, [this] {
        if (isActive())
            takeListRow();
    });
}

QString UploadDetailsController::name() const
{
    if (m_info.value(QStringLiteral("anonymous")).toBool())
        return tr("Anonymous");
    const QString user = m_info.value(QStringLiteral("userName")).toString();
    return user.isEmpty() ? tr("Unknown") : user;
}

void UploadDetailsController::show(const QString& key)
{
    m_key = key;
    m_info.clear();
    m_ended = false;
    takeListRow();
    refresh();
}

QString UploadDetailsController::detailsKey(const QVariantMap& info)
{
    const QString network = info.value(QStringLiteral("network")).toString();
    const QString hash = info.value(QStringLiteral("userHash")).toString();
    if (hash.isEmpty() || (network != u"ed2k" && network != u"ed3k"))
        return {};
    // a node ID is 32 hex like a user hash: the prefix tells them apart
    if (network == u"ed3k" && !hash.startsWith(QStringLiteral("ed3k:")))
        return (info.value(QStringLiteral("anonymous")).toBool() ? QStringLiteral("ed3k:anon:") : QStringLiteral("ed3k:")) + hash;
    return hash;
}

QVariantList UploadDetailsController::rowsOf(const QVariantMap& info)
{
    QVariantList out;
    const auto add = [&out](const QString& label, const QString& value) {
        if (!value.isEmpty())
            out.append(QVariantMap{{QStringLiteral("label"), label}, {QStringLiteral("value"), value}});
    };
    const auto num = [&info](const char* key) { return info.value(QLatin1StringView(key)).toDouble(); };
    const auto has = [&info](const char* key) { return info.contains(QLatin1StringView(key)); };
    const bool ed3k = info.value(QStringLiteral("network")).toString() == u"ed3k";
    const bool anonymous = info.value(QStringLiteral("anonymous")).toBool();
    const bool waiting = info.value(QStringLiteral("waiting")).toBool();

    add(tr("Software"), info.value(QStringLiteral("software")).toString());
    add(tr("Country"), anonymous ? tr("hidden") : countryText(info.value(QStringLiteral("cc")).toString()));
    if (has("hasLowID"))
        add(tr("ID"), info.value(QStringLiteral("hasLowID")).toBool() ? tr("Low ID (firewalled)") : tr("High ID"));
    if (const double size = num("uploadFileSize"); size > 0)
        add(tr("File size"), Format::size(size));

    const int place = info.value(QStringLiteral("queueRank")).toInt();
    add(tr("Status"), !waiting ? tr("Uploading") : place > 0 ? tr("Waiting, #%1 in queue").arg(place) : tr("Waiting"));
    if (!waiting)
        add(tr("Speed"), Format::speed(num("upDatarate")));
    if (const double ms = num(waiting ? "waitStartTime" : "uploadStartDelay"); ms > 0)
        add(waiting ? tr("Waiting for") : tr("Uploading for"), Format::duration(ms / 1000));
    if (!waiting)
        add(tr("Sent now"), Format::size(num("sessionUp")));

    // ed3k: since the core started; eD2K: ever, from its credits
    if (ed3k && has("sentTotal")) {
        add(tr("Sent since start"), Format::size(num("sentTotal")));
        add(tr("Received since start"), Format::size(num("receivedTotal")));
    } else if (info.value(QStringLiteral("creditsKnown")).toBool()) {
        add(tr("Sent in total"), Format::size(num("uploadedTotal")));
        add(tr("Received in total"), Format::size(num("downloadedTotal")));
        add(tr("Credit modifier"), QLocale().toString(num("scoreRatio"), 'f', 1));
    }
    return out;
}

// ---------------------------------------------------------------------------
// Protected
// ---------------------------------------------------------------------------

void UploadDetailsController::reload()
{
    const QString hash = detailsKey(m_info);
    if (m_key.isEmpty() || hash.isEmpty() || m_ended)
        return;
    IpcMessage msg(IpcMsgType::GetClientDetails);
    msg.append(hash);
    // no call(): a client without details (gone, no user hash) is no error, the list's fields stay
    client()->request(std::move(msg), [this, key = m_key](const IpcMessage& r) {
        if (!CoreClient::ok(r) || key != m_key || m_ended)
            return;
        // the list names the file and how its turn stands
        QVariantMap merged = CoreClient::data(r).toMap().toVariantMap();
        for (const auto* field : {"uploadFileName", "upDatarate", "queueRank", "waiting", "anonymous", "network"})
            if (const auto it = m_info.constFind(QLatin1StringView(field)); it != m_info.cend())
                merged.insert(it.key(), it.value());
        for (const auto* map : {"ed2kClient", "ed3kClient", "upStatus", "callback"})
            merged.remove(QLatin1StringView(map));
        m_info = merged;
        emit changed();
    });
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void UploadDetailsController::takeListRow()
{
    if (m_key.isEmpty())
        return;
    const QVariantMap info = m_uploads->byKey(m_key).value(QStringLiteral("info")).toMap();
    m_ended = info.isEmpty();
    m_info.insert(info);
    emit changed();
}

} // namespace qdonkey
