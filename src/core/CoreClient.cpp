#include "core/CoreClient.h"

#include "app/ChatNotices.h"

#include "app/AppSettings.h"
#include "core/CoreProfiles.h"
#include "core/Log.h"
#include "core/PairLink.h"
#include "platform/Platform.h"
#include "tunnel/TunnelLink.h"

#ifdef QDONKEY_HAVE_PACKMULE
#include "tunnel/LeafNode.h"
#endif

#include "IpcConnection.h"
#include "IpcProtocol.h"
#include "IpcTls.h"

#include <QCborArray>
#include <QCborMap>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QHostAddress>
#include <QNetworkInformation>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QRegularExpression>
#include <QThread>
#include <QUrlQuery>
#include <QVersionNumber>

#include <algorithm>

namespace qdonkey {

using eMule::Ipc::IpcConnection;
using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr int kPingMs = 15000;
constexpr int kSilenceMs = 45000;      ///< nothing from the core this long: link is dead
constexpr int kSavingPingMs = 40000;   ///< battery saving: fewer radio wake-ups
constexpr int kSavingSilenceMs = 120000;
constexpr int kHandshakeMs = 20000;
constexpr int kMaxBackoffMs = 30000;
constexpr int kProbeMs = 2000;         ///< a held link answers a ping within this, or is dead
constexpr qint64 kFrozenMs = 25 * 1000;   ///< iOS froze the app by then
constexpr int kNetworkProbeMs = 5000;  ///< as kProbeMs on a network just joined, in use
constexpr int kNetworkSettleMs = 700;
constexpr int kQuietMs = 6000;         ///< a tunnel dial without one datagram this long: dead socket?
constexpr qint64 kProbeMaxMs = 5 * 60 * 1000;   ///< held longer (the phone froze the app): not worth asking
constexpr int kResumingMs = 15000;     ///< pages wait this long for the new login
constexpr int kDirectFirstMs = 300;    ///< head start of the direct link before the tunnel races it

/// @p pair has another certificate or node ID than the saved core. A first pin, or a node ID
/// next to the pinned certificate, only adds to it.
bool namesOtherIdentity(const PairLink& pair, const CoreProfile& known)
{
    if (!pair.fingerprint.isEmpty() && !known.fingerprint.isEmpty() && pair.fingerprint != known.fingerprint)
        return true;
    if (pair.nodeId.isEmpty() || pair.nodeId == known.nodeId)
        return false;
    return !known.nodeId.isEmpty() || (!known.fingerprint.isEmpty() && pair.fingerprint.isEmpty());
}

} // namespace

CoreClient::CoreClient(CoreProfiles* profiles, QObject* parent)
    : QObject(parent)
    , m_profiles(profiles)
{
    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &CoreClient::openSocket);
    // Wi-Fi or mobile data (lanOnMobileData); no backend on some desktops: dial as always
    if (!QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::TransportMedium))
        logInfo(QStringLiteral("No network information backend: the direct dial always runs"));
    m_networkTimer.setSingleShot(true);
    m_networkTimer.setInterval(kNetworkSettleMs);
    connect(&m_networkTimer, &QTimer::timeout, this, &CoreClient::onNetworkChanged);
    if (const auto* net = QNetworkInformation::instance()) {
        connect(net, &QNetworkInformation::transportMediumChanged, &m_networkTimer, qOverload<>(&QTimer::start));
        connect(net, &QNetworkInformation::reachabilityChanged, &m_networkTimer, qOverload<>(&QTimer::start));
    }
    m_quietTimer.setSingleShot(true);
    m_quietTimer.setInterval(kQuietMs);
    connect(&m_quietTimer, &QTimer::timeout, this, &CoreClient::renewQuietLeaf);

    connect(&m_pingTimer, &QTimer::timeout, this, [this] { request(IpcMessage(IpcMsgType::Ping)); });
    m_silenceTimer.setSingleShot(true);
    applyBatterySaving();
    connect(&AppSettings::instance(), &AppSettings::savingChanged, this, &CoreClient::applyBatterySaving);
    connect(&m_silenceTimer, &QTimer::timeout, this,
            [this] { onLinkLost(tr("The core does not answer")); });

    m_directTimer.setSingleShot(true);
    m_directTimer.setInterval(kDirectFirstMs);
    connect(&m_directTimer, &QTimer::timeout, this, [this] {
        if (m_socket && !m_conn)
            startTunnel(QStringLiteral("no direct answer yet"));
    });

    m_backgroundTimer.setSingleShot(true);
    connect(&m_backgroundTimer, &QTimer::timeout, this, &CoreClient::dropForBackground);

    m_probeTimer.setSingleShot(true);
    connect(&m_probeTimer, &QTimer::timeout, this, [this] {
        logInfo(QStringLiteral("The link is dead: connecting anew"));
        reconnectNow();
    });
    m_resumingTimer.setSingleShot(true);
    m_resumingTimer.setInterval(kResumingMs);
    connect(&m_resumingTimer, &QTimer::timeout, this, [this] { setResuming(false); });

    m_handshakeTimer.setSingleShot(true);
    connect(&m_handshakeTimer, &QTimer::timeout, this,
            [this] { onLinkLost(tr("No handshake answer")); });

    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(app, &QGuiApplication::applicationStateChanged, this, &CoreClient::onAppStateChanged);
}

CoreClient::~CoreClient()
{
    m_wanted = false;
    dropSocket();
}

QString CoreClient::displayHost() const
{
    return CoreProfile::displayHost(m_host);
}

QString CoreClient::stateText() const
{
    switch (m_state) {
    case State::Disconnected:
        return m_lastError.isEmpty() ? tr("Not connected") : m_lastError;
    case State::Connecting:
        if (m_tunnel && m_socket)
            return tr("Connecting to %1 (direct and via ed3k)...").arg(displayHost());
        return m_tunnel ? tr("Connecting to %1 via ed3k...").arg(displayHost()) : tr("Connecting to %1...").arg(displayHost());
    case State::Handshaking:  return tr("Logging in...");
    case State::Connected:
        return m_viaTunnel ? tr("Connected to %1 via ed3k").arg(displayHost()) : tr("Connected to %1").arg(displayHost());
    case State::CertMismatch: return tr("The core's certificate changed");
    case State::AuthFailed:   return tr("The core refused the token");
    case State::CoreTooOld:
        return tr("eMule Qt on the core's computer is too old (version %1). This app needs version %2 or newer. "
                  "Update eMule Qt there, then connect again.")
            .arg(m_coreVersion.isEmpty() ? tr("unknown") : m_coreVersion, QLatin1StringView(kMinCoreVersion));
    }
    return {};
}

QString CoreClient::stepText() const
{
    return m_tunnel && m_state == State::Connecting ? m_tunnel->step() : QString();
}

void CoreClient::connectTo(const QString& host, int port, const QString& token, const QString& fingerprint)
{
    m_profiles->dropTrial();   // a pair link that never logged in changed nothing
    dial(host, port, token, fingerprint);
}

void CoreClient::dial(const QString& host, int port, const QString& token, const QString& fingerprint)
{
    dropSocket();
    m_host = host.trimmed();
    m_port = port > 0 && port < 65536 ? port : eMule::Ipc::DefaultIpcPort;
    m_token = token.trimmed();
    m_expectedFingerprint = PairLink::normalizeFingerprint(fingerprint);
    m_lastError.clear();
    m_wanted = true;
    m_backoffMs = 1000;
    CoreProfile profile{.host = m_host, .port = static_cast<uint16_t>(m_port), .token = m_token,
                        .fingerprint = m_expectedFingerprint};
    m_profiles->upsert(profile);
    openSocket();
}

bool CoreClient::connectLast()
{
    m_profiles->dropTrial();
    const auto p = m_profiles->last();
    if (!p)
        return false;
    connectTo(p->host, p->port, p->token);
    return true;
}

void CoreClient::connectProfile(int index)
{
    m_profiles->dropTrial();
    const QList<CoreProfile> all = m_profiles->profiles();
    if (index < 0 || index >= all.size())
        return;
    const CoreProfile& p = all.at(index);
    connectTo(p.host, p.port, p.token);
}

bool CoreClient::connectPairLink(const QString& link)
{
    auto pair = PairLink::parse(link);
    if (!pair)
        return false;
    if (pair->host.isEmpty()) {
        // no address: the saved core of that node, else a new one found in Kad
        const auto saved = m_profiles->savedNode(pair->nodeId);
        pair->host = saved ? saved->host : CoreProfile::nodeHost(pair->nodeId);
        pair->port = saved ? saved->port : uint16_t(eMule::Ipc::DefaultIpcPort);
    }
    setPairQuestion({}, std::nullopt);   // a newer link replaces the one asked about
    // not a trial's identity: the core as saved
    const auto known = m_profiles->savedCore(pair->host, pair->port);
    // no token, but another certificate or node ID than the saved core's: any web page can make
    // such a link, and the saved token must not go there. The core as saved: a certificate that
    // really changed asks the user (CertMismatch), the login brings new tunnel data
    if (pair->token.isEmpty() && known && !known->token.isEmpty()
        && ((!pair->fingerprint.isEmpty() && pair->fingerprint != known->fingerprint)
            || (!pair->nodeId.isEmpty() && pair->nodeId != known->nodeId))) {
        logWarning(QStringLiteral("Pair link without a token names another identity for %1:%2: ignored, connecting as saved")
                       .arg(pair->host).arg(pair->port));
        connectTo(known->host, known->port, known->token);
        return true;
    }
    if (known && namesOtherIdentity(*pair, *known)) {
        setPairQuestion(known->name.isEmpty() ? CoreProfile::displayHost(known->host) : known->name, *pair);
        return true;
    }
    applyPairLink(*pair);
    return true;
}

void CoreClient::confirmPairLink(bool yes)
{
    const auto pair = m_askedPair;
    setPairQuestion({}, std::nullopt);
    if (yes && pair)
        applyPairLink(*pair);
}

void CoreClient::disconnectFromCore()
{
    m_wanted = false;
    m_reconnectTimer.stop();
    m_lastError.clear();
    dropSocket();
    m_profiles->dropTrial();
    setState(State::Disconnected);
}

void CoreClient::trustNewCertificate()
{
    if (m_pendingFingerprint.isEmpty())
        return;
    m_profiles->setPin(m_host, static_cast<uint16_t>(m_port), m_pendingFingerprint);
    m_expectedFingerprint = m_pendingFingerprint;
    m_pendingFingerprint.clear();
    m_wanted = true;
    openSocket();
}

int CoreClient::request(IpcMessage msg, Callback cb)
{
    if (!m_conn || (m_state != State::Connected && msg.type() != IpcMsgType::Handshake)) {
        if (cb)
            QMetaObject::invokeMethod(this, [cb] { cb(IpcMessage()); }, Qt::QueuedConnection);
        return 0;
    }
    const int seq = m_nextSeq++;
    if (m_nextSeq >= 0x3FFFFFFF)
        m_nextSeq = 1;
    if (cb)
        m_pending.insert(seq, std::move(cb));
    // not sent (too big, the link just ended): no reply ever comes
    // was: ignored, the callback waited for the link to drop
    if (m_conn->sendMessage(msg.withSeqId(seq)) != eMule::Ipc::IpcConnection::SendResult::Sent) {
        if (auto failed = m_pending.take(seq))
            QMetaObject::invokeMethod(this, [failed] { failed(IpcMessage()); }, Qt::QueuedConnection);
        return 0;
    }
    return seq;
}

void CoreClient::setSubscription(int mask)
{
    if (mask == m_subscription)
        return;
    m_subscription = mask;
    if (!m_suspended)
        sendSubscription(mask);
}

bool CoreClient::ok(const IpcMessage& reply)
{
    return reply.isValid() && reply.type() == IpcMsgType::Result && reply.fieldBool(0);
}

QCborValue CoreClient::data(const IpcMessage& reply)
{
    return reply.field(1);
}

bool CoreClient::isSupportedCore(const QString& version)
{
    return QVersionNumber::fromString(version) >= QVersionNumber::fromString(QLatin1StringView(kMinCoreVersion));
}

QString CoreClient::errorText(const IpcMessage& reply)
{
    if (!reply.isValid())
        return tr("Not connected to the core");
    if (reply.type() == IpcMsgType::Error)
        return reply.fieldString(1);
    const QCborValue d = reply.field(1);
    if (d.isMap())
        return d.toMap().value(QStringLiteral("error")).toString();
    return d.toString();
}

void CoreClient::checkLink()
{
    if (m_state == State::Connected && !m_suspended && !m_heldSince.isValid() && !m_probeTimer.isActive())
        probe(kNetworkProbeMs, {});
}

void CoreClient::holdForCheck(bool on)
{
    if (!m_suspended)
        return;   // in front, or never suspended (check process): the link is managed as usual
    if (on) {
        m_backgroundTimer.stop();
        // a held link may be long dead, and a frozen app would not know
        if (m_heldSince.isValid() && m_state == State::Connected) {
            dropSocket();
            setState(State::Disconnected);
        }
        if (m_state == State::Disconnected && (m_wanted || connectLast())) {
            m_backoffMs = 1000;
            m_suspended = false;
            openSocket();
            m_suspended = true;   // no reconnects after a drop
        }
    } else {
        dropForBackground();
    }
}

void CoreClient::openUrl(const QUrl& url)
{
    // Android hands a link to a running app on its UI thread: sockets made there hang or crash
    if (!thread()->isCurrentThread()) {
        QMetaObject::invokeMethod(this, [this, url] { openUrl(url); }, Qt::QueuedConnection);
        return;
    }
    if (const auto chat = ChatNotices::parse(url)) {
        emit chatRequested(chat->kind, chat->id);
        return;
    }
    // .torrent, .dlc, .nzb: iOS hands a copy, Android a content: URL
    if (url.isLocalFile() || url.scheme() == u"content") {
        emit externalFile(url);
        return;
    }
    // a link QUrl cannot hold (ed2k://|file|...), wrapped by LinkActivity.java / Platform_ios.mm
    if (url.scheme() == u"qdonkey" && url.host() == u"add") {
        const QString link = QUrlQuery(url).queryItemValue(QStringLiteral("link"), QUrl::FullyDecoded);
        static const QRegularExpression known(QStringLiteral("^(ed2k://|ed3k:|magnet:\\?)"), QRegularExpression::CaseInsensitiveOption);
        if (known.match(link).hasMatch())
            emit externalLink(link);
        return;
    }
    if (url.scheme() == u"qdonkey") {
        if (!connectPairLink(url.toString(QUrl::FullyEncoded)))
            logWarning(QStringLiteral("Not a pair link"));
        return;
    }
    if (url.scheme() == u"ed3k" || url.scheme() == u"magnet")
        emit externalLink(url.toString(QUrl::FullyEncoded));
}

void CoreClient::onAppStateChanged(Qt::ApplicationState s)
{
    // was: dropped at once (iOS, battery saving): every short look elsewhere meant a new login
    if (s == Qt::ApplicationSuspended) {
        if (m_suspended)
            return;
        m_suspended = true;
        m_reconnectTimer.stop();
        m_probeTimer.stop();
        const bool resuming = m_resuming;   // away again before the login was done
        setResuming(false);
        const int grace = AppSettings::instance().backgroundGraceMs();
        m_wasUp = m_state == State::Connected || resuming;
        if (grace > 0 && m_state == State::Connected)
            hold(grace);
        else if (grace > 0 && chatting())
            holdChat(grace);
        else
            dropForBackground();
    } else if (s == Qt::ApplicationActive && m_suspended) {
        m_suspended = false;
        m_backgroundTimer.stop();
        platform::keepRunning(false);
        resumeChat();
        if (m_state == State::CoreTooOld) {   // updated meanwhile?
            m_wanted = true;
            setState(State::Disconnected);
        }
        if (m_state == State::Connected && m_heldSince.isValid()) {
            resumeHeld();
        } else if (m_wanted && m_state == State::Disconnected) {
            setResuming(m_wasUp);
            m_backoffMs = 1000;
#ifdef QDONKEY_HAVE_PACKMULE
            // the link died while the app was frozen, its node's socket with it
            // was: dialled over that one until the app was started again
            if (LeafNode::instance().quietMs() > kFrozenMs)
                renewLeaf();
#endif
            openSocket();
        }
    }
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void CoreClient::setPairQuestion(const QString& core, std::optional<PairLink> pair)
{
    m_askedPair = std::move(pair);
    if (core.isEmpty() && m_pairQuestion.isEmpty())
        return;
    m_pairQuestion = core;
    emit pairQuestionChanged();
}

void CoreClient::applyPairLink(const PairLink& pair)
{
    if (!pair.identities.isEmpty())
        emit identitiesOffered(pair.identities);
    m_profiles->dropTrial();
    const auto known = m_profiles->find(pair.host, pair.port);
    // the saved core keeps its identity until this login worked: a made-up token would else leave
    // the link's pin and node ID there, and the user's real token would go to them next
    if (known)
        m_profiles->beginTrial(*known);
    // a new pair link replaces the old pin on purpose: the user just scanned it
    if (!pair.fingerprint.isEmpty())
        m_profiles->setPin(pair.host, pair.port, pair.fingerprint);
    QString token = pair.token;
    if (token.isEmpty() && known)
        token = known->token;
    if (!pair.nodeId.isEmpty()) {
        // the profile first: connectTo upserts host, port, token and pin only
        CoreProfile t{.host = pair.host, .port = pair.port, .token = token, .fingerprint = pair.fingerprint};
        m_profiles->upsert(t);
        t.nodeId = pair.nodeId;
        t.pairSecret = pair.pairSecret;
        t.udpPort = pair.udpPort;
        t.endpoints = pair.endpoints;
        t.relays = pair.relays;
        t.friendLink = pair.friendLink;
        t.seeds = pair.seeds;
        t.lan = pair.lan;
        // the same core again with no new secret: still paired
        const bool same = known && known->nodeId == pair.nodeId;
        t.tunnelPaired = pair.pairSecret.isEmpty() && same && known->tunnelPaired;
        // was: wiped; they find the core when its addresses are stale
        if (same) {
            if (t.friendLink.isEmpty())
                t.friendLink = known->friendLink;
            t.seeds += known->seeds;
            t.seeds.removeDuplicates();
            // a link without addresses says nothing against the known ones
            if (t.endpoints.isEmpty() && t.relays.isEmpty()) {
                t.endpoints = known->endpoints;
                t.relays = known->relays;
            }
            if (t.udpPort == 0)
                t.udpPort = known->udpPort;
            if (t.lan.isEmpty())
                t.lan = known->lan;
            if (t.pairSecret.isEmpty())
                t.pairSecret = known->pairSecret;
        }
        m_profiles->setTunnel(t);
    }
    dial(pair.host, pair.port, token, pair.fingerprint);
}

void CoreClient::openSocket()
{
    if (m_host.isEmpty() || m_suspended)
        return;
    dropSocket();
    setState(State::Connecting);
    m_viaTunnel = false;
    const auto profile = m_profiles->find(m_host, static_cast<uint16_t>(m_port));
    const bool tunnel = profile && TunnelLink::possible(*profile);
    if (CoreProfile::isNodeHost(m_host)) {
        // no address to dial: Kad and the tunnel only
        if (!tunnel || !startTunnel(QStringLiteral("no address, found in Kad"))) {
            m_wanted = false;
            m_lastError = tr("This core is only reachable through ed3k, which this build does not support");
            setState(State::Disconnected);
        }
        return;
    }
    if (m_tunnelOnly && tunnel) {
        startTunnel(tr("tunnel only"));
        return;
    }
    if (tunnel && lanOnMobileData()) {
        // a home LAN address is out of reach on mobile data: no dial, no 300 ms wait
        startTunnel(QStringLiteral("mobile data, %1 is a LAN address").arg(m_host));
        return;
    }
    logInfo(QStringLiteral("Connecting to %1:%2").arg(m_host).arg(m_port));
    m_socket = newSocket();
    m_socket->connectToHost(m_host, static_cast<quint16>(m_port));
    // happy eyeballs: the direct link gets a head start, then the tunnel races it
    if (tunnel)
        m_directTimer.start();
}

QSslSocket* CoreClient::newSocket()
{
    auto* s = new QSslSocket(this);
    connect(s, &QSslSocket::connected, this, [this, s] { onSocketConnected(s); });
    connect(s, &QSslSocket::encrypted, this, [this, s] { onSocketEncrypted(s); });
    connect(s, &QAbstractSocket::errorOccurred, this,
            [this, s](QAbstractSocket::SocketError) { onDialFailed(s, s->errorString()); });
    return s;
}

void CoreClient::onSocketConnected(QSslSocket* socket)
{
    const bool tunnel = socket == m_tunnelSocket;
    if (!tunnel && socket != m_socket)
        return;
    // Darwin 27: a refused connect is reported as connected(), with no peer port
    const int want = tunnel ? socket->property("tunnelPort").toInt() : m_port;
    if (socket->peerPort() != want) {
        onDialFailed(socket, tr("Connection refused"));
        return;
    }
    // the tunnel: QUIC encrypts, the node ID of the pair link pins the core
    if (tunnel) {
        win(socket, true);
        return;
    }
    // TLS for a remote core and whenever a token goes out (the core requires it remote)
    if (!socket->peerAddress().isLoopback() || !m_token.isEmpty()) {
        QSslConfiguration cfg = socket->sslConfiguration();
        cfg.setProtocol(QSsl::TlsV1_2OrLater);
        cfg.setPeerVerifyMode(QSslSocket::VerifyNone);   // self-signed: pinned in onSocketEncrypted
        socket->setSslConfiguration(cfg);
        socket->startClientEncryption();
        return;
    }
    win(socket, false);
}

void CoreClient::onSocketEncrypted(QSslSocket* socket)
{
    if (socket != m_socket)
        return;
    const QString got = PairLink::normalizeFingerprint(eMule::Ipc::certFingerprint(socket->peerCertificate()));
    QString pinned = m_expectedFingerprint;
    if (pinned.isEmpty())
        if (const auto p = m_profiles->find(m_host, static_cast<uint16_t>(m_port)))
            pinned = p->fingerprint;
    if (pinned.isEmpty()) {
        m_profiles->setPin(m_host, static_cast<uint16_t>(m_port), got);
        logInfo(QStringLiteral("Pinned certificate of %1:%2").arg(m_host).arg(m_port));
    } else if (pinned != got) {
        // nothing sent yet, the token included: wait for the user
        logWarning(QStringLiteral("Certificate of %1:%2 changed, not connecting").arg(m_host).arg(m_port));
        m_pendingFingerprint = got;
        m_wanted = false;
        dropSocket();
        setState(State::CertMismatch);
        return;
    }
    win(socket, false);
}

void CoreClient::onDialFailed(QSslSocket* socket, const QString& why)
{
    if (m_conn || !socket)
        return;
    if (socket == m_socket) {
        logInfo(QStringLiteral("Direct link to %1 failed: %2").arg(m_host, why));
        disconnect(socket, nullptr, this, nullptr);
        socket->abort();
        socket->deleteLater();
        m_socket = nullptr;
        m_directTimer.stop();
        // the tunnel goes on alone, or starts now
        if (m_tunnel || startTunnel(why)) {
            emit stateChanged();
            return;
        }
    } else if (socket == m_tunnelSocket) {
        disconnect(socket, nullptr, this, nullptr);
        socket->abort();
        socket->deleteLater();
        m_tunnelSocket = nullptr;
        m_tunnel.reset();
        if (m_socket) {
            emit stateChanged();
            return;
        }
    } else {
        return;
    }
    onLinkLost(why);
}

void CoreClient::win(QSslSocket* socket, bool viaTunnel)
{
    m_directTimer.stop();
    m_quietTimer.stop();
    m_viaTunnel = viaTunnel;
    // the other way loses: its socket (and tunnel) closed
    QPointer<QSslSocket>& loser = viaTunnel ? m_socket : m_tunnelSocket;
    if (loser) {
        disconnect(loser, nullptr, this, nullptr);
        loser->abort();
        loser->deleteLater();
        loser = nullptr;
    }
    if (viaTunnel)
        m_socket = nullptr;
    else {
        m_tunnelSocket = nullptr;
        m_tunnel.reset();
    }
    logInfo(QStringLiteral("Link to %1: %2").arg(m_host, viaTunnel ? QStringLiteral("ed3k tunnel") : QStringLiteral("direct")));
    startSession(socket);
    stopIdleLeaf();
}

void CoreClient::startSession(QSslSocket* socket)
{
    disconnect(socket, nullptr, this, nullptr);
    if (m_socket == socket)
        m_socket = nullptr;
    if (m_tunnelSocket == socket)
        m_tunnelSocket = nullptr;
    m_conn = std::make_unique<IpcConnection>(socket, this);
    connect(m_conn.get(), &IpcConnection::messageReceived, this, &CoreClient::onMessage);
    connect(m_conn.get(), &IpcConnection::disconnected, this,
            [this] { onLinkLost(tr("Connection to the core lost")); });
    connect(m_conn.get(), &IpcConnection::activity, this, [this] {
        if (m_state == State::Connected && !m_heldSince.isValid())
            m_silenceTimer.start();
        // the ping's answer waits behind a long list still coming in
        // was: taken for dead, and the new login asked for the same list again
        if (m_probeTimer.isActive())
            m_probeTimer.start();
    });
    m_conn->setCoalesceIncoming(true);

    setState(State::Handshaking);
    IpcMessage hello(IpcMsgType::Handshake);
    hello.append(QString::fromLatin1(eMule::Ipc::ProtocolVersion));
    hello.append(m_token);
    hello.append(QStringLiteral("qdonkey"));
    hello.append(qint64(QCoreApplication::applicationPid()));
    hello.append(QCborArray{});
    m_handshakeSeq = m_nextSeq++;
    m_conn->sendMessage(hello.withSeqId(m_handshakeSeq));
    m_handshakeTimer.start(kHandshakeMs);
}

void CoreClient::onMessage(const IpcMessage& msg)
{
    if (m_state == State::Handshaking) {
        if (msg.type() == IpcMsgType::HandshakeOk) {
            m_handshakeTimer.stop();
            m_coreVersion = msg.fieldString(7);
            m_coreLoading = msg.fieldBool(3);
            m_backoffMs = 1000;
            m_profiles->commitTrial();
            if (!isSupportedCore(m_coreVersion)) {
                logWarning(QStringLiteral("Core %1 at %2 is too old, %3 needed")
                               .arg(m_coreVersion, m_host, QLatin1StringView(kMinCoreVersion)));
                m_wanted = false;   // the profile stays: right again after the update
                dropSocket();
                setState(State::CoreTooOld);
                return;
            }
            logInfo(QStringLiteral("Connected to core %1 at %2:%3").arg(m_coreVersion, m_host).arg(m_port));
            m_resuming = false;   // before the signal: one change for the pages
            m_resumingTimer.stop();
            setState(State::Connected);
            emit coreLoadingChanged();
            m_pingTimer.start();
            m_silenceTimer.start();
            sendSubscription(m_suspended ? 0 : m_subscription);
            refreshTunnel();
            emit sessionStarted();
        } else if (msg.type() == IpcMsgType::Error && msg.seqId() == m_handshakeSeq) {
            m_handshakeTimer.stop();
            logWarning(QStringLiteral("Core refused login: %1").arg(msg.fieldString(1)));
            m_wanted = false;
            dropSocket();
            m_profiles->dropTrial();
            setState(State::AuthFailed);
        }
        return;
    }

    if (msg.seqId() != 0 && (msg.type() == IpcMsgType::Result || msg.type() == IpcMsgType::Error)) {
        if (auto cb = m_pending.take(msg.seqId()))
            cb(msg);
        return;
    }
    switch (msg.type()) {
    case IpcMsgType::PushCoreLoading:
        m_coreLoading = msg.fieldBool(0);
        emit coreLoadingChanged();
        if (!m_coreLoading)
            emit sessionStarted();   // lists were held: load them now
        break;
    case IpcMsgType::PushCoreRestarting:
    case IpcMsgType::PushCoreUpdating:
        logInfo(QStringLiteral("Core restarts, reconnecting"));
        break;
    default:
        emit push(msg);
        break;
    }
}

void CoreClient::onLinkLost(const QString& why)
{
    if (isRefused())
        return;
    logInfo(QStringLiteral("Link to %1 down: %2").arg(m_host, why));
    m_lastError = why;
    if (m_probeTimer.isActive()) {   // the held link was dead: no backoff
        reconnectNow();
        return;
    }
    dropSocket();
    setState(State::Disconnected);
    scheduleReconnect();
}

void CoreClient::setState(State s)
{
    if (s == m_state)
        return;
    m_state = s;
    if (isRefused()) {
        m_resuming = false;
        m_resumingTimer.stop();
    }
    emit stateChanged();
}

bool CoreClient::isRefused() const
{
    return m_state == State::CertMismatch || m_state == State::AuthFailed || m_state == State::CoreTooOld;
}

void CoreClient::scheduleReconnect()
{
    if (!m_wanted || m_suspended)
        return;
    m_reconnectTimer.start(m_backoffMs);
    m_backoffMs = std::min(m_backoffMs * 2, kMaxBackoffMs);
}

void CoreClient::failPending()
{
    const auto pending = std::exchange(m_pending, {});
    for (const Callback& cb : pending)
        if (cb)
            cb(IpcMessage());
}

void CoreClient::dropSocket()
{
    m_directTimer.stop();
    m_quietTimer.stop();
    m_tunnel.reset();
    m_heldSince.invalidate();
    m_probeTimer.stop();
    m_pingTimer.stop();
    m_silenceTimer.stop();
    m_handshakeTimer.stop();
    if (m_conn) {
        disconnect(m_conn.get(), nullptr, this, nullptr);
        m_conn->abort();
        m_conn.release()->deleteLater();
    }
    for (QPointer<QSslSocket>* s : {&m_socket, &m_tunnelSocket}) {
        if (*s) {
            disconnect(*s, nullptr, this, nullptr);
            (*s)->abort();
            (*s)->deleteLater();
            *s = nullptr;
        }
    }
    failPending();
}

bool CoreClient::startTunnel(const QString& why)
{
    const auto profile = m_profiles->find(m_host, static_cast<uint16_t>(m_port));
    if (m_tunnel || m_conn || !profile || !TunnelLink::possible(*profile))
        return false;
    logInfo(QStringLiteral("ed3k tunnel to %1 starts (%2)%3")
                .arg(m_host, why, m_socket ? QStringLiteral(", racing the direct link") : QString()));
    m_directTimer.stop();
    m_tunnel = std::make_unique<TunnelLink>(*profile);
    connect(m_tunnel.get(), &TunnelLink::failed, this, [this](const QString& reason) {
        // out of the signal first: m_tunnel is the sender
        QMetaObject::invokeMethod(this, [this, reason] {
            if (m_conn) {
                if (m_viaTunnel)
                    onLinkLost(reason);
                return;
            }
            dropTunnel();
            // was: never while chatting, so with chat on a dead socket stayed for good; the
            // chat's datagrams show whether it is alive
#ifdef QDONKEY_HAVE_PACKMULE
            if (!chatting() || LeafNode::instance().quietMs() > kQuietMs)
                renewLeaf();
#endif
            if (m_socket) {
                logInfo(QStringLiteral("ed3k tunnel to %1 failed (%2): the direct link goes on").arg(m_host, reason));
                emit stateChanged();
                return;
            }
            // a later reconnect races both again
            onLinkLost(reason);
        }, Qt::QueuedConnection);
    });
    connect(m_tunnel.get(), &TunnelLink::found, this, [this](const QString& ip, quint16 udp) {
        // the stored addresses were stale: the found one first (login refreshes all)
        if (auto p = m_profiles->find(m_host, static_cast<uint16_t>(m_port))) {
            const QHostAddress a(ip);
            const QString ep = a.protocol() == QAbstractSocket::IPv6Protocol ? u'[' + ip + QStringLiteral("]:") + QString::number(udp)
                                                                            : ip + u':' + QString::number(udp);
            p->endpoints.removeAll(ep);
            p->endpoints.prepend(ep);
            m_profiles->setTunnel(*p);
        }
    });
    connect(m_tunnel.get(), &TunnelLink::stepChanged, this, &CoreClient::stateChanged);
    connect(m_tunnel.get(), &TunnelLink::ready, this, [this](quint16 port) {
        if (m_conn)
            return;
        m_tunnelSocket = newSocket();
        m_tunnelSocket->setProperty("tunnelPort", int(port));
        m_tunnelSocket->connectToHost(QHostAddress::LocalHost, port);
    });
    m_tunnel->start();
    m_quietTimer.start();
    emit stateChanged();
    return true;
}

void CoreClient::refreshTunnel()
{
    const bool usedProof = m_viaTunnel && m_tunnel && m_tunnel->sentProof();
    IpcMessage req(IpcMsgType::GetIpcIdentity);
    request(std::move(req), [this, usedProof, host = m_host, port = m_port](const IpcMessage& reply) {
        if (!ok(reply) || host != m_host || port != m_port)
            return;
        const QCborMap m = data(reply).toMap();
        auto p = m_profiles->find(host, static_cast<uint16_t>(port));
        if (!p)
            return;
        if (!m.value(QStringLiteral("tunnel")).toBool()) {
            if (CoreProfile::isNodeHost(host))
                return;   // its node ID is all we have
            p->nodeId.clear();
            m_profiles->setTunnel(*p);
            return;
        }
        const QString node = m.value(QStringLiteral("nodeId")).toString().toLower();
        if (node != p->nodeId)
            p->tunnelPaired = false;
        p->nodeId = node;
        p->udpPort = static_cast<uint16_t>(m.value(QStringLiteral("udpPort")).toInteger());
        // was: replaced always; a core just started knows no address yet, and the phone forgot the
        // one that had worked
        const auto listed = [&m](const QString& key) {
            QStringList out;
            for (const QCborValue& v : m.value(key).toArray())
                out.append(v.toString());
            return out;
        };
        p->endpoints = CoreProfile::newerEndpoints(p->endpoints, listed(QStringLiteral("endpoints")));
        if (const QStringList relays = listed(QStringLiteral("relays")); !relays.isEmpty())
            p->relays = relays;
        if (const QStringList lan = listed(QStringLiteral("lan")); !lan.isEmpty())
            p->lan = lan;
        // kept when the core sends none (ed3k friends off, empty table): older ones may still help
        if (const QString link = m.value(QStringLiteral("friendLink")).toString(); !link.isEmpty())
            p->friendLink = link;
        QStringList seeds;
        for (const QCborValue& v : m.value(QStringLiteral("seeds")).toArray())
            seeds.append(v.toString());
        if (!seeds.isEmpty())
            p->seeds = seeds;
        if (usedProof) {
            // the core took the proof: paired, the secret is used up
            p->tunnelPaired = true;
            p->pairSecret.clear();
        }
        m_profiles->setTunnel(*p);
#ifdef QDONKEY_HAVE_PACKMULE
        // a direct link: tell the core this phone's node ID and key (the token proves it may);
        // again when paired, so a core that lacks the key (ed3k friend) gets it
        if (!m_viaTunnel) {
            IpcMessage reg(IpcMsgType::RegisterTunnelPeer);
            reg.append(QString::fromLatin1(LeafNode::instance().nodeId().toHex()));
            reg.append(QString());
            reg.append(QString::fromLatin1(LeafNode::instance().nodeKey().toHex()));
            stopIdleLeaf();   // the key is known now
            const bool wasPaired = p->tunnelPaired;
            request(std::move(reg), [this, host, port, wasPaired](const IpcMessage& r) {
                if (!ok(r) || wasPaired)
                    return;
                if (auto q = m_profiles->find(host, static_cast<uint16_t>(port))) {
                    q->tunnelPaired = true;
                    q->pairSecret.clear();
                    m_profiles->setTunnel(*q);
                    logInfo(QStringLiteral("Paired with %1 for the ed3k tunnel").arg(host));
                }
            });
        }
#endif
    });
}

void CoreClient::applyBatterySaving()
{
    const bool saving = AppSettings::instance().saving();
    m_pingTimer.setInterval(saving ? kSavingPingMs : kPingMs);
    m_silenceTimer.setInterval(saving ? kSavingSilenceMs : kSilenceMs);
    if (m_silenceTimer.isActive())
        m_silenceTimer.start();
    stopIdleLeaf();
}

void CoreClient::stopIdleLeaf()
{
#ifdef QDONKEY_HAVE_PACKMULE
    // the leaf only carries the tunnel: on a direct link it waits for the next one. Battery
    // saving suspends it; the next tunnel resumes it.
    if (!AppSettings::instance().saving() || m_viaTunnel || m_tunnel || !m_conn || !LeafNode::instance().isRunning()
        || LeafNode::instance().chatWanted())
        return;
    LeafNode::instance().suspend();
    logInfo(QStringLiteral("ed3k leaf suspended: direct link, battery saving"));
#endif
}

bool CoreClient::lanOnMobileData() const
{
    // Tailscale & co. (100.64/10) stay: a VPN reaches them on any network
    const QHostAddress a(m_host);
    if (a.isNull() || !(a.isPrivateUse() || a.isLinkLocal()))
        return false;
    const QNetworkInformation* info = QNetworkInformation::instance();
    return info && info->supports(QNetworkInformation::Feature::TransportMedium)
        && info->transportMedium() == QNetworkInformation::TransportMedium::Cellular;
}

qint64 CoreClient::heldMs() const
{
    return m_heldSince.isValid() ? m_heldSince.elapsed() : -1;
}

void CoreClient::hold(int graceMs)
{
    logInfo(QStringLiteral("App in the background: link kept for %1 s").arg(graceMs / 1000));
    sendSubscription(0);
    m_pingTimer.stop();
    m_silenceTimer.stop();
    m_heldSince.start();
    platform::keepRunning(true);
#if !defined(Q_OS_IOS)
    m_backgroundTimer.start(graceMs);
#else
    // the system freezes the app before that, the link open: resumeHeld() finds out if it lives
    Q_UNUSED(graceMs)
#endif
}

bool CoreClient::chatting() const
{
#ifdef QDONKEY_HAVE_PACKMULE
    return LeafNode::instance().chatWanted() && LeafNode::instance().isRunning();
#else
    return false;
#endif
}

void CoreClient::holdChat(int graceMs)
{
    logInfo(QStringLiteral("App in the background: the chat's node kept for %1 s").arg(graceMs / 1000));
    m_chatHeld.start();
    platform::keepRunning(true);
#if !defined(Q_OS_IOS)
    m_backgroundTimer.start(graceMs);
#else
    Q_UNUSED(graceMs)   // frozen before that
#endif
}

void CoreClient::resumeChat()
{
    if (!m_chatHeld.isValid())
        return;
    const qint64 away = m_chatHeld.elapsed();
    m_chatHeld.invalidate();
#if defined(Q_OS_IOS) && defined(QDONKEY_HAVE_PACKMULE)
    // frozen and locked: its socket is gone, ChatController starts it with a new one
    if (away > kFrozenMs)
        LeafNode::instance().suspend();
#else
    Q_UNUSED(away)
#endif
}

void CoreClient::resumeHeld()
{
    const qint64 away = m_heldSince.elapsed();
    if (away > kProbeMaxMs) {
        reconnectNow();
        return;
    }
    probe(kProbeMs, [this, away] {
        m_heldSince.invalidate();
        logInfo(QStringLiteral("Link still up after %1 s in the background").arg(away / 1000));
        sendSubscription(m_subscription);
        m_pingTimer.start();
        m_silenceTimer.start();
        emit resumed();
    });
}

void CoreClient::probe(int waitMs, std::function<void()> alive)
{
    m_probeTimer.start(waitMs);
    request(IpcMessage(IpcMsgType::Ping), [this, alive = std::move(alive)](const IpcMessage& r) {
        // dropped: whoever dropped it goes on
        if (!r.isValid() || !m_probeTimer.isActive())
            return;
        m_probeTimer.stop();
        if (alive)
            alive();
    });
}

void CoreClient::onNetworkChanged()
{
    const auto* net = QNetworkInformation::instance();
    if (m_suspended || !m_wanted || (net && net->reachability() == QNetworkInformation::Reachability::Disconnected))
        return;
    // was: a dead link noticed after 45 s of silence, a dial after up to 30 s of backoff
    if (m_state == State::Connected && !m_heldSince.isValid() && !m_probeTimer.isActive()) {
        logInfo(QStringLiteral("The network changed: checking the link"));
        probe(kNetworkProbeMs, {});
    } else if (m_state == State::Disconnected && m_reconnectTimer.isActive()) {
        logInfo(QStringLiteral("The network changed: connecting now"));
        m_reconnectTimer.stop();
        m_backoffMs = 1000;
        openSocket();
    }
}

void CoreClient::renewQuietLeaf()
{
#ifdef QDONKEY_HAVE_PACKMULE
    // a socket opened for this dial is no older than it: offline then, a new one helps nothing
    const LeafNode& leaf = LeafNode::instance();
    if (!m_tunnel || m_conn || leaf.quietMs() < kQuietMs || leaf.socketMs() < kQuietMs + 1000)
        return;
    dropTunnel();
    renewLeaf();
    startTunnel(QStringLiteral("nothing heard over the old socket"));
#endif
}

void CoreClient::dropTunnel()
{
    m_tunnel.reset();
    if (!m_tunnelSocket)
        return;
    disconnect(m_tunnelSocket, nullptr, this, nullptr);
    m_tunnelSocket->abort();
    m_tunnelSocket->deleteLater();
    m_tunnelSocket = nullptr;
}

void CoreClient::reconnectNow()
{
    setResuming(true);
    dropSocket();
    renewLeaf();
    setState(State::Disconnected);
    m_backoffMs = 1000;
    openSocket();
}

void CoreClient::renewLeaf()
{
#ifdef QDONKEY_HAVE_PACKMULE
    // iOS takes the UDP socket of a frozen app without a word: over it neither the core's known
    // address nor Kad answers, however often we try. The next dial resumes on a new socket
    if (LeafNode::instance().isRunning()) {
        logInfo(QStringLiteral("ed3k leaf: a new socket for the next dial"));
        LeafNode::instance().suspend();
    }
#endif
}

void CoreClient::setResuming(bool on)
{
    if (on)
        m_resumingTimer.start();
    else
        m_resumingTimer.stop();
    if (on == m_resuming)
        return;
    m_resuming = on;
    emit stateChanged();
}

void CoreClient::sendSubscription(int mask)
{
    IpcMessage msg(IpcMsgType::Subscribe);
    msg.append(qint64(mask));
    request(std::move(msg));
}

void CoreClient::dropForBackground()
{
    platform::keepRunning(false);
    if (!isRefused()) {
        dropSocket();
        setState(State::Disconnected);
    }
#ifdef QDONKEY_HAVE_PACKMULE
    if (LeafNode::instance().isRunning()) {
        logInfo(QStringLiteral("ed3k leaf: app in the background, node down"));
        LeafNode::instance().suspend();
    }
#endif
}

} // namespace qdonkey
