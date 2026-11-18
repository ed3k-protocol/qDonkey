#include "tunnel/TunnelLink.h"

#include "core/Log.h"

#include <QCryptographicHash>
#include <QHostAddress>
#include <QMessageAuthenticationCode>
#include <QTcpServer>
#include <QTcpSocket>

#ifdef QDONKEY_HAVE_PACKMULE
#include "tunnel/LeafNode.h"
#endif

namespace qdonkey {

namespace {

#ifdef QDONKEY_HAVE_PACKMULE
namespace ffi = ::ed3k;

/// "ip:port" or "[v6]:port"
std::optional<ffi::Address> parseEndpoint(const QString& text)
{
    const qsizetype colon = text.lastIndexOf(u':');
    if (colon <= 0)
        return std::nullopt;
    QString host = text.left(colon);
    if (host.startsWith(u'[') && host.endsWith(u']'))
        host = host.mid(1, host.size() - 2);
    bool ok = false;
    const int port = text.mid(colon + 1).toInt(&ok);
    QHostAddress ip;
    if (!ok || port <= 0 || port > 65535 || !ip.setAddress(host))
        return std::nullopt;
    bool v4 = false;
    const quint32 a = ip.toIPv4Address(&v4);
    if (v4)
        return ffi::Address::v4(std::uint8_t(a >> 24), std::uint8_t(a >> 16), std::uint8_t(a >> 8), std::uint8_t(a),
                                std::uint16_t(port));
    ffi::Address out;
    const Q_IPV6ADDR b = ip.toIPv6Address();
    std::copy(std::begin(b.c), std::end(b.c), out.ip.begin());
    out.port = std::uint16_t(port);
    return out;
}

std::optional<ffi::NodeId> parseNode(const QString& hex)
{
    const QByteArray raw = QByteArray::fromHex(hex.toLatin1());
    if (raw.size() != 16)
        return std::nullopt;
    ffi::NodeId id;
    std::copy_n(reinterpret_cast<const std::uint8_t*>(raw.constData()), 16, id.bytes.begin());
    return id;
}
#endif

QString closeText(std::uint32_t code)
{
    switch (code) {
    case 1: return TunnelLink::tr("The core's ed3k node could not be reached");
    case 2: return TunnelLink::tr("The core refused the tunnel (not paired?)");
    case 3: return TunnelLink::tr("The tunnel was reset");
    case 4: return TunnelLink::tr("The tunnel was lost");
    default: return TunnelLink::tr("The tunnel closed");
    }
}

} // namespace

TunnelLink::TunnelLink(const CoreProfile& core, QObject* parent)
    : QObject(parent)
    , m_core(core)
{
}

TunnelLink::~TunnelLink()
{
#ifdef QDONKEY_HAVE_PACKMULE
    if (m_tunnel != 0)
        LeafNode::instance().post([id = m_tunnel](ffi::Engine& e, ffi::Now now) { (void)e.tunnelClose(now, id); });
#endif
    if (m_client)
        m_client->abort();
}

bool TunnelLink::possible(const CoreProfile& core)
{
#ifdef QDONKEY_HAVE_PACKMULE
    return core.nodeId.size() == 32;
#else
    Q_UNUSED(core);
    return false;
#endif
}

QByteArray TunnelLink::pairProof(const QByteArray& secret, const QByteArray& node)
{
    const QByteArray message = QByteArrayLiteral("qdonkey-pair") + node;
    return QMessageAuthenticationCode::hash(message, secret, QCryptographicHash::Sha256);
}

void TunnelLink::start()
{
#ifdef QDONKEY_HAVE_PACKMULE
    if (!LeafNode::instance().start()) {
        fail(tr("No ed3k node on this phone"));
        return;
    }
    connect(&LeafNode::instance(), &LeafNode::event, this, [this](const ffi::Event& ev) { onEvent(&ev); });
    dial();
#else
    fail(tr("This build has no ed3k tunnel"));
#endif
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void TunnelLink::dial()
{
#ifdef QDONKEY_HAVE_PACKMULE
    const auto node = parseNode(m_core.nodeId);
    if (!node) {
        fail(tr("Bad node ID of the core"));
        return;
    }
    std::vector<ffi::Address> eps;
    std::vector<ffi::Node> relays;
    if (m_attempt == 0) {
        for (const QString& e : m_core.endpoints)
            if (auto a = parseEndpoint(e))
                eps.push_back(*a);
        for (const QString& r : m_core.relays) {
            const qsizetype at = r.indexOf(u'@');
            const auto id = parseNode(r.left(at));
            const auto a = parseEndpoint(r.mid(at + 1));
            if (at > 0 && id && a)
                relays.push_back(ffi::Node{*id, *a});
        }
        if (eps.empty() && relays.empty()) {
            m_attempt = 1;   // nothing public: the LAN address only
        }
    }
    if (m_attempt == 1) {
        if (m_core.udpPort == 0) {
            fail(tr("The core's ed3k address is unknown"));
            return;
        }
        QString host = m_core.host;
        if (host.contains(u':') && !host.startsWith(u'['))
            host = u'[' + host + u']';
        if (auto a = parseEndpoint(host + u':' + QString::number(m_core.udpPort)))
            eps.push_back(*a);
        else {
            fail(tr("The core's ed3k address is unknown"));
            return;
        }
    }
    logInfo(QStringLiteral("ed3k tunnel: dialling core %1 (%2 endpoints, %3 relays)")
                .arg(m_core.nodeId.left(12)).arg(eps.size()).arg(relays.size()));
    LeafNode::instance().post([this, n = *node, eps, relays](ffi::Engine& e, ffi::Now now) {
        auto id = e.tunnelOpen(now, n, kAlpn, eps, relays);
        if (!id) {
            QMetaObject::invokeMethod(this, [this, err = int(id.error())] {
                if (m_attempt == 0 && m_core.udpPort != 0) {
                    m_attempt = 1;
                    dial();
                } else {
                    fail(tr("Tunnel not opened (error %1)").arg(err));
                }
            }, Qt::QueuedConnection);
            return;
        }
        m_tunnel = *id;
    });
#endif
}

void TunnelLink::onEvent(const void* raw)
{
#ifdef QDONKEY_HAVE_PACKMULE
    namespace e = ffi::event;
    const auto& ev = *static_cast<const ffi::Event*>(raw);
    if (const auto* o = std::get_if<e::TunnelOpen>(&ev)) {
        if (o->tunnel == m_tunnel && !o->accepted)
            onOpen();
    } else if (const auto* d = std::get_if<e::TunnelData>(&ev)) {
        if (d->tunnel != m_tunnel)
            return;
        const QByteArray data(reinterpret_cast<const char*>(d->data.data()), qsizetype(d->data.size()));
        if (m_client && m_client->state() == QAbstractSocket::ConnectedState)
            m_client->write(data);
        else
            m_toClient += data;
        LeafNode::instance().post([id = m_tunnel, n = d->data.size()](ffi::Engine& en, ffi::Now now) {
            (void)en.tunnelReadDone(now, id, n);
        });
    } else if (const auto* dr = std::get_if<e::TunnelDrained>(&ev)) {
        if (dr->tunnel == m_tunnel)
            flush();
    } else if (const auto* f = std::get_if<e::TunnelFinished>(&ev)) {
        if (f->tunnel == m_tunnel && m_client)
            m_client->disconnectFromHost();
    } else if (const auto* c = std::get_if<e::TunnelClosed>(&ev)) {
        if (c->tunnel != m_tunnel)
            return;
        m_tunnel = 0;
        logInfo(QStringLiteral("ed3k tunnel: closed (%1, open %2)").arg(c->code).arg(c->opened));
        // never opened, public way: the LAN address next
        if (!c->opened && m_attempt == 0 && m_core.udpPort != 0) {
            m_attempt = 1;
            dial();
            return;
        }
        if (m_client)
            m_client->disconnectFromHost();
        fail(closeText(c->code));
    }
#else
    Q_UNUSED(raw);
#endif
}

void TunnelLink::onOpen()
{
#ifdef QDONKEY_HAVE_PACKMULE
    m_open = true;
    logInfo(QStringLiteral("ed3k tunnel: open to core %1").arg(m_core.nodeId.left(12)));
    // preamble: magic and the pair proof (zeros once paired)
    QByteArray pre(kMagic, 16);
    const QByteArray secret = QByteArray::fromHex(m_core.pairSecret.toLatin1());
    if (!m_core.tunnelPaired && secret.size() == 16) {
        pre += pairProof(secret, LeafNode::instance().nodeId());
        m_sentProof = true;
    } else {
        pre += QByteArray(32, '\0');
    }
    m_toTunnel = pre + m_toTunnel;
    flush();
    m_server = new QTcpServer(this);
    m_server->setMaxPendingConnections(1);
    connect(m_server, &QTcpServer::newConnection, this, &TunnelLink::onAccepted);
    if (!m_server->listen(QHostAddress::LocalHost, 0)) {
        fail(tr("No loopback port for the tunnel"));
        return;
    }
    emit ready(m_server->serverPort());
#endif
}

void TunnelLink::onAccepted()
{
    QTcpSocket* s = m_server->nextPendingConnection();
    if (!s)
        return;
    if (m_client) {   // one client per tunnel
        s->abort();
        s->deleteLater();
        return;
    }
    m_server->close();
    m_client = s;
    if (!m_toClient.isEmpty())
        m_client->write(std::exchange(m_toClient, {}));
    connect(s, &QTcpSocket::readyRead, this, [this] {
        if (!m_client)
            return;
        m_toTunnel += m_client->readAll();
        flush();
    });
    connect(s, &QTcpSocket::disconnected, this, [this] {
#ifdef QDONKEY_HAVE_PACKMULE
        if (m_tunnel != 0)
            LeafNode::instance().post([id = std::exchange(m_tunnel, 0)](ffi::Engine& e, ffi::Now now) { (void)e.tunnelClose(now, id); });
#endif
    });
}

void TunnelLink::flush()
{
#ifdef QDONKEY_HAVE_PACKMULE
    if (!m_open || m_tunnel == 0 || m_toTunnel.isEmpty())
        return;
    QByteArray data = std::exchange(m_toTunnel, {});
    LeafNode::instance().post([this, id = m_tunnel, data](ffi::Engine& e, ffi::Now now) {
        auto ok = e.tunnelSend(now, id, std::as_bytes(std::span(data.constData(), std::size_t(data.size()))));
        if (!ok && ok.error() == ffi::Error::Busy)
            m_toTunnel.prepend(data);   // again on TunnelDrained
    });
#endif
}

void TunnelLink::fail(const QString& why)
{
    if (m_done)
        return;
    m_done = true;
    logWarning(QStringLiteral("ed3k tunnel: %1").arg(why));
    emit failed(why);
}

} // namespace qdonkey
