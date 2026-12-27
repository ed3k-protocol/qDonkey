#include "controllers/WebUiController.h"

#include "core/CoreClient.h"
#include "core/CoreProfiles.h"
#include "core/Log.h"

#include "IpcProtocol.h"

#include <QCborArray>
#include <QCborMap>
#include <QHostAddress>
#include <QMessageAuthenticationCode>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QUrl>

#include <utility>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr int kTimeoutMs = 5000;

QByteArray randomHex()
{
    QByteArray raw(16, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(raw.data()), raw.size() / 4);
    return raw.toHex();
}

} // namespace

WebUiController::WebUiController(CoreClient* client, QObject* parent)
    : QObject(parent)
    , m_client(client)
{
    m_net.setProxy(QNetworkProxy::NoProxy);
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(kTimeoutMs);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        if (m_port == 0)
            fail(tr("The core does not answer."));
        else if (m_localOnly)
            fail(tr("The web interface answers on the core's computer only. In eMule Qt, open Options > Web Interface "
                    "and set the listen address to all addresses. Then open TCP port %1 in that computer's firewall; "
                    "from outside your home also forward TCP port %1 on the router.").arg(m_port));
        else
            fail(tr("The web interface cannot be reached from this network. Open TCP port %1 in the firewall of the "
                    "core's computer; from outside your home also forward TCP port %1 on the router (or in the "
                    "VPN), or use the core's Wi-Fi.").arg(m_port));
    });
}

void WebUiController::open()
{
    if (checking())
        return;
    const int run = ++m_run;
    m_port = 0;
    m_timeout.start();
    emit checkingChanged();
    m_client->request(IpcMessage(IpcMsgType::GetWebAccess), [this, run](const IpcMessage& r) {
        if (run != m_run || !checking())
            return;
        if (!CoreClient::ok(r)) {
            // an older core does not know the request
            fail(r.isValid() ? tr("This core cannot do that yet: update eMule Qt on its computer.") : CoreClient::errorText(r));
            return;
        }
        const QCborMap m = CoreClient::data(r).toMap();
        m_port = int(m.value(QStringLiteral("port")).toInteger());
        if (!m.value(QStringLiteral("enabled")).toBool()) {
            fail(tr("The web interface is off. Switch it on in eMule Qt: Options > Web Interface."));
            return;
        }
        m_https = m.value(QStringLiteral("https")).toBool();
        m_id = m.value(QStringLiteral("id")).toString().toLatin1();
        m_secret = m.value(QStringLiteral("secret")).toString().toLatin1();
        QStringList told;
        for (const QCborValue& h : m.value(QStringLiteral("hosts")).toArray())
            told.append(h.toString());
        m_localOnly = told.isEmpty();
        tryHosts(hosts(m_client->host(), told));
    });
}

void WebUiController::cancel()
{
    ++m_run;
    finish();
}

QStringList WebUiController::hosts(const QString& coreHost, const QStringList& told)
{
    QStringList all = told;
    if (!coreHost.isEmpty() && !CoreProfile::isNodeHost(coreHost))
        all.prepend(coreHost);
    QStringList out;
    for (const QString& h : std::as_const(all)) {
        const QString host = QHostAddress(h).protocol() == QAbstractSocket::IPv6Protocol ? u'[' + h + u']' : h;
        if (!host.isEmpty() && !out.contains(host))
            out.append(host);
    }
    return out;
}

QByteArray WebUiController::proof(const QByteArray& secret, const QByteArray& nonce)
{
    return QMessageAuthenticationCode::hash(QByteArray("emuleqt-web" + nonce), secret, QCryptographicHash::Sha256).toHex();
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void WebUiController::tryHosts(const QStringList& hosts)
{
    // all at once, the first that is this core wins. A home address may be somebody else's
    // computer in the network the phone is in now: the sign-in goes only to one that proves itself
    m_nonce = randomHex();
    for (const QString& host : hosts) {
        const QString base = (m_https ? QStringLiteral("https://") : QStringLiteral("http://")) + host + u':'
                           + QString::number(m_port);
        QNetworkRequest req(QUrl(base + QStringLiteral("/ui/hello?id=") + QString::fromLatin1(m_id) + QStringLiteral("&n=")
                                 + QString::fromLatin1(m_nonce)));
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        if (m_https) {   // often self-signed: the proof counts here, the browser asks on its own
            QSslConfiguration ssl = req.sslConfiguration();
            ssl.setPeerVerifyMode(QSslSocket::VerifyNone);
            req.setSslConfiguration(ssl);
        }
        QNetworkReply* reply = m_net.get(req);
        m_replies.append(reply);
        connect(reply, &QNetworkReply::finished, this, [this, reply, base] { onAnswer(reply, base); });
    }
}

void WebUiController::onAnswer(QNetworkReply* reply, const QString& base)
{
    m_replies.removeOne(reply);
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError || reply->read(128) != proof(m_secret, m_nonce))
        return;   // the timer tells when none is left: a slow address may still answer
    logInfo(QStringLiteral("Web interface reachable at %1").arg(base));
    const QUrl url(base + QStringLiteral("/?ticket=") + QString::fromLatin1(m_id + '.' + m_secret));
    finish();
    emit ready(url);
}

void WebUiController::finish()
{
    m_secret.clear();
    const auto replies = std::exchange(m_replies, {});
    for (QNetworkReply* r : replies) {
        r->disconnect(this);
        r->abort();
        r->deleteLater();
    }
    if (!checking())
        return;
    m_timeout.stop();
    emit checkingChanged();
}

void WebUiController::fail(const QString& text)
{
    const bool timedOut = !checking();   // the timer fired: it is off already
    finish();
    if (timedOut)
        emit checkingChanged();
    logInfo(QStringLiteral("Web interface not opened: %1").arg(text));
    emit failed(text);
}

} // namespace qdonkey
