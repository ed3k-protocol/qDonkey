#include "core/CoreClient.h"

#include "core/CoreProfiles.h"
#include "core/Log.h"
#include "core/PairLink.h"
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
#include <QSslConfiguration>
#include <QSslSocket>

#include <algorithm>

namespace qdonkey {

using eMule::Ipc::IpcConnection;
using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr int kPingMs = 15000;
constexpr int kSilenceMs = 45000;      ///< nothing from the core this long: link is dead
constexpr int kHandshakeMs = 20000;
constexpr int kMaxBackoffMs = 30000;
constexpr int kDirectFirstMs = 1500;   ///< direct TCP connect before the ed3k tunnel starts

} // namespace

CoreClient::CoreClient(CoreProfiles* profiles, QObject* parent)
    : QObject(parent)
    , m_profiles(profiles)
{
    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &CoreClient::openSocket);

    m_pingTimer.setInterval(kPingMs);
    connect(&m_pingTimer, &QTimer::timeout, this, [this] { request(IpcMessage(IpcMsgType::Ping)); });

    m_silenceTimer.setSingleShot(true);
    m_silenceTimer.setInterval(kSilenceMs);
    connect(&m_silenceTimer, &QTimer::timeout, this,
            [this] { onLinkLost(tr("The core does not answer")); });

    m_directTimer.setSingleShot(true);
    m_directTimer.setInterval(kDirectFirstMs);
    connect(&m_directTimer, &QTimer::timeout, this, [this] {
        if (m_socket && !m_viaTunnel && m_socket->state() != QAbstractSocket::ConnectedState)
            startTunnel(tr("No direct answer"));
    });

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

QString CoreClient::stateText() const
{
    switch (m_state) {
    case State::Disconnected:
        return m_lastError.isEmpty() ? tr("Not connected") : m_lastError;
    case State::Connecting:
        return m_viaTunnel ? tr("Connecting to %1 via ed3k...").arg(m_host) : tr("Connecting to %1...").arg(m_host);
    case State::Handshaking:  return tr("Logging in...");
    case State::Connected:
        return m_viaTunnel ? tr("Connected to %1 via ed3k").arg(m_host) : tr("Connected to %1").arg(m_host);
    case State::CertMismatch: return tr("The core's certificate changed");
    case State::AuthFailed:   return tr("The core refused the token");
    }
    return {};
}

void CoreClient::connectTo(const QString& host, int port, const QString& token, const QString& fingerprint)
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
    const auto p = m_profiles->last();
    if (!p)
        return false;
    connectTo(p->host, p->port, p->token);
    return true;
}

void CoreClient::connectProfile(int index)
{
    const QList<CoreProfile> all = m_profiles->profiles();
    if (index < 0 || index >= all.size())
        return;
    const CoreProfile& p = all.at(index);
    connectTo(p.host, p.port, p.token);
}

bool CoreClient::connectPairLink(const QString& link)
{
    const auto pair = PairLink::parse(link);
    if (!pair)
        return false;
    // a new pair link replaces the old pin on purpose: the user just scanned it
    if (!pair->fingerprint.isEmpty())
        m_profiles->setPin(pair->host, pair->port, pair->fingerprint);
    QString token = pair->token;
    if (token.isEmpty())
        if (const auto known = m_profiles->find(pair->host, pair->port))
            token = known->token;
    if (!pair->nodeId.isEmpty()) {
        // the profile first: connectTo upserts host, port, token and pin only
        CoreProfile t{.host = pair->host, .port = pair->port, .token = token, .fingerprint = pair->fingerprint};
        m_profiles->upsert(t);
        t.nodeId = pair->nodeId;
        t.pairSecret = pair->pairSecret;
        t.udpPort = pair->udpPort;
        t.endpoints = pair->endpoints;
        t.relays = pair->relays;
        const auto known = m_profiles->find(pair->host, pair->port);
        // the same core again with no new secret: still paired
        t.tunnelPaired = pair->pairSecret.isEmpty() && known && known->nodeId == pair->nodeId && known->tunnelPaired;
        m_profiles->setTunnel(t);
    }
    connectTo(pair->host, pair->port, token, pair->fingerprint);
    return true;
}

void CoreClient::disconnectFromCore()
{
    m_wanted = false;
    m_reconnectTimer.stop();
    m_lastError.clear();
    dropSocket();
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
    m_conn->sendMessage(msg.withSeqId(seq));
    return seq;
}

void CoreClient::setSubscription(int mask)
{
    if (mask == m_subscription)
        return;
    m_subscription = mask;
    IpcMessage msg(IpcMsgType::Subscribe);
    msg.append(qint64(mask));
    request(std::move(msg));
}

bool CoreClient::ok(const IpcMessage& reply)
{
    return reply.isValid() && reply.type() == IpcMsgType::Result && reply.fieldBool(0);
}

QCborValue CoreClient::data(const IpcMessage& reply)
{
    return reply.field(1);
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

void CoreClient::openUrl(const QUrl& url)
{
    if (url.scheme() == u"qdonkey") {
        if (!connectPairLink(url.toString(QUrl::FullyEncoded)))
            logWarning(QStringLiteral("Not a pair link"));
        return;
    }
    if (url.scheme() == u"ed3k")
        emit externalLink(url.toString(QUrl::FullyEncoded));
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void CoreClient::openSocket()
{
    if (m_host.isEmpty() || m_suspended)
        return;
    dropSocket();
    setState(State::Connecting);
    m_socket = new QSslSocket(this);
    connect(m_socket, &QSslSocket::connected, this, &CoreClient::onSocketConnected);
    connect(m_socket, &QSslSocket::encrypted, this, &CoreClient::onSocketEncrypted);
    connect(m_socket, &QAbstractSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        if (!m_conn && m_socket && (m_viaTunnel || !startTunnel(m_socket->errorString())))
            onLinkLost(m_socket->errorString());
    });
    m_viaTunnel = false;
    const auto profile = m_profiles->find(m_host, static_cast<uint16_t>(m_port));
    if (m_tunnelOnly && profile && TunnelLink::possible(*profile)) {
        startTunnel(tr("tunnel only"));
        return;
    }
    logInfo(QStringLiteral("Connecting to %1:%2").arg(m_host).arg(m_port));
    m_socket->connectToHost(m_host, static_cast<quint16>(m_port));
    if (profile && TunnelLink::possible(*profile))
        m_directTimer.start();
}

void CoreClient::onSocketConnected()
{
    if (!m_socket)
        return;
    m_directTimer.stop();
    // Darwin 27: a refused connect is reported as connected(), with no peer port
    const int want = m_viaTunnel ? m_socket->property("tunnelPort").toInt() : m_port;
    if (m_socket->peerPort() != want) {
        if (!m_viaTunnel && startTunnel(tr("Connection refused")))
            return;
        onLinkLost(tr("Connection refused"));
        return;
    }
    // the tunnel: QUIC encrypts, the node ID of the pair link pins the core
    if (m_viaTunnel) {
        startSession();
        return;
    }
    // TLS for a remote core and whenever a token goes out (the core requires it remote)
    if (!m_socket->peerAddress().isLoopback() || !m_token.isEmpty()) {
        QSslConfiguration cfg = m_socket->sslConfiguration();
        cfg.setProtocol(QSsl::TlsV1_2OrLater);
        cfg.setPeerVerifyMode(QSslSocket::VerifyNone);   // self-signed: pinned in onSocketEncrypted
        m_socket->setSslConfiguration(cfg);
        m_socket->startClientEncryption();
        return;
    }
    startSession();
}

void CoreClient::onSocketEncrypted()
{
    if (!m_socket)
        return;
    const QString got = PairLink::normalizeFingerprint(eMule::Ipc::certFingerprint(m_socket->peerCertificate()));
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
    startSession();
}

void CoreClient::startSession()
{
    QSslSocket* socket = m_socket;
    disconnect(socket, nullptr, this, nullptr);
    m_socket = nullptr;
    m_conn = std::make_unique<IpcConnection>(socket, this);
    connect(m_conn.get(), &IpcConnection::messageReceived, this, &CoreClient::onMessage);
    connect(m_conn.get(), &IpcConnection::disconnected, this,
            [this] { onLinkLost(tr("Connection to the core lost")); });
    connect(m_conn.get(), &IpcConnection::activity, this, [this] {
        if (m_state == State::Connected)
            m_silenceTimer.start();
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
            logInfo(QStringLiteral("Connected to core %1 at %2:%3").arg(m_coreVersion, m_host).arg(m_port));
            setState(State::Connected);
            emit coreLoadingChanged();
            m_pingTimer.start();
            m_silenceTimer.start();
            IpcMessage sub(IpcMsgType::Subscribe);
            sub.append(qint64(m_subscription));
            request(std::move(sub));
            refreshTunnel();
            emit sessionStarted();
        } else if (msg.type() == IpcMsgType::Error && msg.seqId() == m_handshakeSeq) {
            m_handshakeTimer.stop();
            logWarning(QStringLiteral("Core refused login: %1").arg(msg.fieldString(1)));
            m_wanted = false;
            dropSocket();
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
    if (m_state == State::CertMismatch || m_state == State::AuthFailed)
        return;
    logInfo(QStringLiteral("Link to %1 down: %2").arg(m_host, why));
    m_lastError = why;
    dropSocket();
    setState(State::Disconnected);
    scheduleReconnect();
}

void CoreClient::setState(State s)
{
    if (s == m_state)
        return;
    m_state = s;
    emit stateChanged();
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
    m_tunnel.reset();
    m_pingTimer.stop();
    m_silenceTimer.stop();
    m_handshakeTimer.stop();
    if (m_conn) {
        disconnect(m_conn.get(), nullptr, this, nullptr);
        m_conn->abort();
        m_conn.release()->deleteLater();
    }
    if (m_socket) {
        disconnect(m_socket, nullptr, this, nullptr);
        m_socket->abort();
        m_socket->deleteLater();
        m_socket = nullptr;
    }
    failPending();
}

void CoreClient::onAppStateChanged(Qt::ApplicationState s)
{
    // iOS/Android kill sockets of a suspended app: drop cleanly, come back on resume
    if (s == Qt::ApplicationSuspended) {
        m_suspended = true;
        m_reconnectTimer.stop();
        if (m_state != State::CertMismatch && m_state != State::AuthFailed) {
            dropSocket();
            setState(State::Disconnected);
        }
    } else if (s == Qt::ApplicationActive && m_suspended) {
        m_suspended = false;
        if (m_wanted && m_state == State::Disconnected) {
            m_backoffMs = 1000;
            openSocket();
        }
    }
}

bool CoreClient::startTunnel(const QString& why)
{
    const auto profile = m_profiles->find(m_host, static_cast<uint16_t>(m_port));
    if (m_viaTunnel || !profile || !TunnelLink::possible(*profile))
        return false;
    logInfo(QStringLiteral("Direct link to %1 failed (%2): trying the ed3k tunnel").arg(m_host, why));
    if (m_socket) {
        disconnect(m_socket, nullptr, this, nullptr);
        m_socket->abort();
        m_socket->deleteLater();
        m_socket = nullptr;
    }
    m_directTimer.stop();
    m_viaTunnel = true;
    setState(State::Connecting);
    emit stateChanged();
    m_tunnel = std::make_unique<TunnelLink>(*profile);
    connect(m_tunnel.get(), &TunnelLink::failed, this, [this](const QString& reason) {
        // a later reconnect tries the direct way first again
        QMetaObject::invokeMethod(this, [this, reason] { onLinkLost(reason); }, Qt::QueuedConnection);
    });
    connect(m_tunnel.get(), &TunnelLink::ready, this, [this](quint16 port) {
        m_socket = new QSslSocket(this);
        m_socket->setProperty("tunnelPort", int(port));
        connect(m_socket, &QSslSocket::connected, this, &CoreClient::onSocketConnected);
        connect(m_socket, &QAbstractSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
            if (!m_conn && m_socket)
                onLinkLost(m_socket->errorString());
        });
        m_socket->connectToHost(QHostAddress::LocalHost, port);
    });
    m_tunnel->start();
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
            p->nodeId.clear();
            m_profiles->setTunnel(*p);
            return;
        }
        const QString node = m.value(QStringLiteral("nodeId")).toString().toLower();
        if (node != p->nodeId)
            p->tunnelPaired = false;
        p->nodeId = node;
        p->udpPort = static_cast<uint16_t>(m.value(QStringLiteral("udpPort")).toInteger());
        p->endpoints.clear();
        for (const QCborValue& v : m.value(QStringLiteral("endpoints")).toArray())
            p->endpoints.append(v.toString());
        p->relays.clear();
        for (const QCborValue& v : m.value(QStringLiteral("relays")).toArray())
            p->relays.append(v.toString());
        if (usedProof) {
            // the core took the proof: paired, the secret is used up
            p->tunnelPaired = true;
            p->pairSecret.clear();
        }
        m_profiles->setTunnel(*p);
#ifdef QDONKEY_HAVE_PACKMULE
        // a direct link and not paired yet: tell the core this phone's node ID (the token proves it may)
        if (!m_viaTunnel && !p->tunnelPaired) {
            IpcMessage reg(IpcMsgType::RegisterTunnelPeer);
            reg.append(QString::fromLatin1(LeafNode::instance().nodeId().toHex()));
            reg.append(QString());
            request(std::move(reg), [this, host, port](const IpcMessage& r) {
                if (!ok(r))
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

} // namespace qdonkey
