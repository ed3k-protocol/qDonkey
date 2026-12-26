#include "tunnel/TunnelLink.h"

#include "core/Log.h"

#include <QCryptographicHash>
#include <QHostAddress>
#include <QMessageAuthenticationCode>
#include <QNetworkInterface>
#include <QTcpServer>
#include <QTcpSocket>

#include <algorithm>
#include <utility>

#ifdef QDONKEY_HAVE_PACKMULE
#include "tunnel/LeafNode.h"
#endif

namespace qdonkey {

namespace {

constexpr int kKadWaitMs = 8000;   ///< Kad bootstrap of the leaf before the look starts anyway
/// The first look runs over a table only just filled, one address family maybe not up yet, and a
/// new pair code's record may still be on its way: one miss says little
constexpr int kLookAgainMs = 3000;
constexpr int kLookTotalMs = 120000;
constexpr int kLanWaitMs = 2000;   ///< a private address answers in ms or is another network's
/// the known addresses did not answer by then: the look by key runs next to the dials
// was: 4000, often before a slow mobile link had answered
constexpr int kLookSoonMs = 8000;

#ifdef QDONKEY_HAVE_PACKMULE
namespace ffi = ::ed3k;

QHostAddress ed3kToQHost(const ffi::Address& a)
{
    if (a.isV4())
        return QHostAddress(quint32(a.ip[12]) << 24 | quint32(a.ip[13]) << 16 | quint32(a.ip[14]) << 8 | quint32(a.ip[15]));
    Q_IPV6ADDR b;
    std::copy(a.ip.begin(), a.ip.end(), std::begin(b.c));
    return QHostAddress(b);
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
    case 100: return TunnelLink::tr("The core could not be found by its key");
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
    m_kadWait.setSingleShot(true);
    m_kadWait.setInterval(kKadWaitMs);
    connect(&m_kadWait, &QTimer::timeout, this, [this] { lookUp(); });
    m_lookAgain.setSingleShot(true);
    m_lookAgain.setInterval(kLookAgainMs);
    connect(&m_lookAgain, &QTimer::timeout, this, [this] { lookUp(); });
    m_lookSoon.setSingleShot(true);
    m_lookSoon.setInterval(kLookSoonMs);
    connect(&m_lookSoon, &QTimer::timeout, this, [this] {
        if (!m_open && m_look == Look::None)
            findCore();
    });
    m_lanWait.setSingleShot(true);
    m_lanWait.setInterval(kLanWaitMs);
    connect(&m_lanWait, &QTimer::timeout, this, [this] {
        if (m_open || m_done || m_attempt != -1)
            return;
#ifdef QDONKEY_HAVE_PACKMULE
        if (m_tunnel != 0)
            LeafNode::instance().post([id = std::exchange(m_tunnel, 0)](ffi::Engine& e, ffi::Now now) { (void)e.tunnelClose(now, id); });
#endif
        nextAttempt();
        dial();
    });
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
    m_lan = onThisNetwork(m_core.lan);
    if (!m_lan.isEmpty())
        m_attempt = -1;
    if (!m_core.friendLink.isEmpty()) {
        // nothing but Kad knows where it is: no reason to wait
        if (m_core.endpoints.isEmpty() && m_core.relays.isEmpty())
            m_lookSoon.setInterval(0);
        m_lookSoon.start();
    }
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
    if (m_attempt == -1) {
        if (auto a = LeafNode::parseEndpoint(m_lan.first()))
            eps.push_back(*a);
        m_lanWait.start();
        setStep(tr("Trying the core's address in this network..."));
    }
    if (m_attempt == 0) {
        for (const QString& e : m_core.endpoints)
            if (auto a = LeafNode::parseEndpoint(e))
                eps.push_back(*a);
        for (const QString& r : m_core.relays)
            if (auto n = LeafNode::parseNode(r))
                relays.push_back(*n);
        if (eps.empty() && relays.empty()) {
            m_attempt = 1;   // nothing public: the LAN address only
        } else if (m_look == Look::None) {
            setStep(tr("Trying the core's last known addresses..."));
        }
    }
    if (m_attempt == 1 && (m_core.udpPort == 0 || CoreProfile::isNodeHost(m_core.host)))
        m_attempt = 2;   // no LAN port known: the look
    if (m_attempt == 2) {
        // the dials failed: the look decides (it may run already)
        if (m_look == Look::None)
            findCore();
        else if (m_look == Look::Found)
            m_attempt = 3;
        else if (m_look == Look::Failed)
            fail(closeText(m_coreKey.isEmpty() ? 1 : 100));
        if (m_attempt != 3)
            return;
    }
    if (m_attempt == 3) {
        setStep(tr("Core found, connecting to it..."));
        if (m_found)
            eps.push_back(*m_found);
    } else if (m_attempt == 1) {
        QString host = m_core.host;
        if (host.contains(u':') && !host.startsWith(u'['))
            host = u'[' + host + u']';
        if (auto a = LeafNode::parseEndpoint(host + u':' + QString::number(m_core.udpPort)))
            eps.push_back(*a);
        else {
            fail(tr("The core's ed3k address is unknown"));
            return;
        }
    }
    logInfo(QStringLiteral("ed3k tunnel: dialling core %1 (%2 endpoints, %3 relays)")
                .arg(m_core.nodeId.left(12)).arg(eps.size()).arg(relays.size()));
    // post() may run it later, from a pump: this link can be gone by then
    LeafNode::instance().post([this, self = QPointer(this), n = *node, eps, relays](ffi::Engine& e, ffi::Now now) {
        if (!self)
            return;
        auto id = e.tunnelOpen(now, n, kAlpn, eps, relays);
        if (!id) {
            QMetaObject::invokeMethod(this, [this, err = int(id.error())] {
                if (m_attempt < 3) {
                    nextAttempt();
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

void TunnelLink::nextAttempt()
{
    m_lanWait.stop();
    if (m_attempt == -1) {
        m_lan.removeFirst();
        if (!m_lan.isEmpty())
            return;
    }
    ++m_attempt;
}

QStringList TunnelLink::onThisNetwork(const QStringList& endpoints)
{
    QList<std::pair<QHostAddress, int>> nets;
    for (const QNetworkInterface& nic : QNetworkInterface::allInterfaces()) {
        if (!nic.flags().testFlag(QNetworkInterface::IsUp) || nic.flags().testFlag(QNetworkInterface::IsLoopBack))
            continue;
        for (const QNetworkAddressEntry& e : nic.addressEntries())
            if (e.ip().protocol() == QAbstractSocket::IPv4Protocol)
                nets.append({e.ip(), e.prefixLength() > 0 ? e.prefixLength() : 24});   // Android may not tell it
    }
    QStringList out;
    for (const QString& ep : endpoints) {
        const QHostAddress ip(ep.left(ep.lastIndexOf(u':')));
        if (ip.protocol() == QAbstractSocket::IPv4Protocol
            && std::ranges::any_of(nets, [&](const auto& n) { return ip.isInSubnet(n.first, n.second); }))
            out.append(ep);
    }
    return out;
}

void TunnelLink::findCore()
{
#ifdef QDONKEY_HAVE_PACKMULE
    m_coreKey = LeafNode::keyOfFriendLink(m_core.friendLink);
    if (m_coreKey.isEmpty()) {
        m_look = Look::Failed;
        if (m_attempt >= 2)
            fail(closeText(1));
        return;
    }
    m_look = Look::Running;
    logInfo(QStringLiteral("ed3k tunnel: no answer at the stored addresses yet, looking the core up by its key"));
    const QByteArray link = m_core.friendLink.toUtf8();
    // a friend of the leaf: the look opens the core's sealed record for this phone
    LeafNode::instance().post([link](ffi::Engine& e, ffi::Now now) {
        (void)e.friendAdd(now, std::string_view(link.constData(), std::size_t(link.size())));
    });
    QStringList nodes = m_core.seeds;
    nodes += m_core.relays;
    m_lookAge.start();
    if (!LeafNode::instance().isKadUp())
        setStep(tr("Joining the ed3k network (Kad bootstrap)..."));
    LeafNode::instance().bootstrapKad(nodes);
    m_kadWait.start(LeafNode::instance().isKadUp() ? 0 : kKadWaitMs);
#endif
}

void TunnelLink::lookUp()
{
#ifdef QDONKEY_HAVE_PACKMULE
    if (m_look != Look::Running || m_coreKey.size() != 32)
        return;
    ++m_looks;
    setStep(m_looks == 1 ? tr("Looking the core up in Kad...") : tr("Looking the core up in Kad (try %1)...").arg(m_looks));
    ffi::Key32 key{};
    std::copy_n(reinterpret_cast<const std::uint8_t*>(m_coreKey.constData()), 32, key.begin());
    LeafNode::instance().post([this, self = QPointer(this), key](ffi::Engine& e, ffi::Now now) {
        if (!self)
            return;
        if (auto ok = e.friendFind(now, key); !ok)
            QMetaObject::invokeMethod(this, [this] { onLookFailed(); }, Qt::QueuedConnection);
    });
#endif
}

void TunnelLink::onLookFailed()
{
    // was: one look, then failed
    if (m_look != Look::Running || m_open || m_done)
        return;
    if (m_lookAge.elapsed() < kLookTotalMs) {
        logInfo(QStringLiteral("ed3k tunnel: look %1 by key did not reach the core, again in %2 s").arg(m_looks).arg(kLookAgainMs / 1000));
        setStep(tr("Core not found yet, looking again..."));
        m_lookAgain.start();
        return;
    }
    m_look = Look::Failed;
    logInfo(QStringLiteral("ed3k tunnel: %1 looks by key did not reach the core").arg(m_looks));
    // the dials still going decide; past them nothing is left
    if (!m_open && m_attempt >= 2 && m_tunnel == 0)
        fail(closeText(100));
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
    } else if (const auto* b = std::get_if<e::KadBootstrapped>(&ev)) {
        if (m_look == Look::Running && m_kadWait.isActive()) {
            logInfo(QStringLiteral("ed3k tunnel: Kad up (%1 contacts)").arg(b->contacts));
            m_kadWait.stop();
            lookUp();
        }
    } else if (const auto* fo = std::get_if<e::FriendFound>(&ev)) {
        if (m_look != Look::Running || QByteArray(reinterpret_cast<const char*>(fo->key.data()), 32) != m_coreKey)
            return;
        // connected: the handshake proved the key; the tunnel goes to that address
        const QHostAddress ip = ed3kToQHost(fo->addr);
        logInfo(QStringLiteral("ed3k tunnel: core found by its key at %1:%2").arg(ip.toString()).arg(fo->addr.port));
        m_look = Look::Found;
        m_found = fo->addr;
        emit found(ip.toString(), fo->addr.port);
        if (m_open)
            return;
        // a dial of a stale address still going: dropped for the found one
        if (m_tunnel != 0) {
            LeafNode::instance().post([id = std::exchange(m_tunnel, 0)](ffi::Engine& en, ffi::Now now) { (void)en.tunnelClose(now, id); });
        }
        m_lanWait.stop();
        m_attempt = 3;
        dial();
    } else if (const auto* nf = std::get_if<e::FriendNotFound>(&ev)) {
        if (m_look != Look::Running || QByteArray(reinterpret_cast<const char*>(nf->key.data()), 32) != m_coreKey)
            return;
        onLookFailed();
    } else if (const auto* c = std::get_if<e::TunnelClosed>(&ev)) {
        if (c->tunnel != m_tunnel)
            return;
        m_tunnel = 0;
        logInfo(QStringLiteral("ed3k tunnel: closed (%1, open %2)").arg(c->code).arg(c->opened));
        // never opened: the LAN address next, then the look by key
        if (!c->opened && m_attempt < 2) {
            nextAttempt();
            dial();
            return;
        }
        if (!c->opened && m_attempt == 2 && m_look == Look::Running)
            return;   // the look decides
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
    m_lanWait.stop();
    m_lookAgain.stop();
    setStep(tr("Core reached, logging in..."));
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
    logInfo(QStringLiteral("ed3k tunnel: preamble %1").arg(m_sentProof ? QStringLiteral("with pair proof") : QStringLiteral("as a paired phone")));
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
    LeafNode::instance().post([self = QPointer(this), id = m_tunnel, data](ffi::Engine& e, ffi::Now now) {
        auto ok = e.tunnelSend(now, id, std::as_bytes(std::span(data.constData(), std::size_t(data.size()))));
        if (self && !ok && ok.error() == ffi::Error::Busy)
            self->m_toTunnel.prepend(data);   // again on TunnelDrained
    });
#endif
}

void TunnelLink::setStep(const QString& step)
{
    if (step == m_step)
        return;
    m_step = step;
    emit stepChanged();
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
