#include "tunnel/LeafNode.h"

#include "core/Log.h"

#include <QDateTime>
#include <QHostAddress>
#include <QNetworkDatagram>
#include <QRandomGenerator>
#include <QSettings>
#include <QUdpSocket>

#include <algorithm>
#include <limits>

namespace qdonkey {

namespace ffi = ::ed3k;

namespace {

ffi::Address toAddress(const QHostAddress& ip, std::uint16_t port)
{
    bool v4 = false;
    const quint32 a = ip.toIPv4Address(&v4);
    if (v4)
        return ffi::Address::v4(std::uint8_t(a >> 24), std::uint8_t(a >> 16), std::uint8_t(a >> 8), std::uint8_t(a), port);
    ffi::Address out;
    const Q_IPV6ADDR b = ip.toIPv6Address();
    std::copy(std::begin(b.c), std::end(b.c), out.ip.begin());
    out.port = port;
    return out;
}

QHostAddress toQHostAddress(const ffi::Address& a)
{
    if (a.isV4())
        return QHostAddress(quint32(a.ip[12]) << 24 | quint32(a.ip[13]) << 16 | quint32(a.ip[14]) << 8 | quint32(a.ip[15]));
    Q_IPV6ADDR b;
    std::copy(a.ip.begin(), a.ip.end(), std::begin(b.c));
    return QHostAddress(b);
}

} // namespace

LeafNode& LeafNode::instance()
{
    static LeafNode* node = new LeafNode;   // lives as long as the app
    return *node;
}

LeafNode::LeafNode(QObject* parent)
    : QObject(parent)
{
    m_clock.start();
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        if (!m_engine)
            return;
        if (auto ok = m_engine->timeout(now()); !ok && ok.error() == ffi::Error::Dead) {
            logWarning(QStringLiteral("ed3k leaf died"));
            stop();
            return;
        }
        pump();
    });
}

LeafNode::~LeafNode()
{
    stop();
}

bool LeafNode::start()
{
    if (m_engine)
        return true;
    auto* socket = new QUdpSocket(this);
    if (!socket->bind(QHostAddress::Any, 0)) {
        logWarning(QStringLiteral("ed3k leaf: no UDP socket (%1)").arg(socket->errorString()));
        delete socket;
        return false;
    }
    const auto port = std::uint16_t(socket->localPort());
    ffi::Config cfg;
    cfg.seed = seed();
    cfg.agent = "qDonkey";
    cfg.noRouter = true;
    // a leaf that dials: no optional extension (hops, rooms, ...) but packet flood protection
    cfg.extOff = ~std::uint64_t{ED3K_EXT_FLOOD_PROTECTION};
    cfg.local4 = ffi::Address::v4(0, 0, 0, 0, port);
    cfg.local6 = ffi::Address{{}, port};
    auto engine = ffi::Engine::create(cfg, now());
    cfg.seed.fill(0);
    if (!engine) {
        logWarning(QStringLiteral("ed3k leaf: engine not created (error %1)").arg(int(engine.error())));
        delete socket;
        return false;
    }
    m_engine = std::make_unique<ffi::Engine>(std::move(*engine));
    m_socket = socket;
    connect(m_socket, &QUdpSocket::readyRead, this, &LeafNode::onReadyRead);
    logInfo(QStringLiteral("ed3k leaf up on UDP %1, node %2").arg(port).arg(QString::fromLatin1(nodeId().toHex().left(12))));
    pump();
    return true;
}

void LeafNode::stop()
{
    m_timer.stop();
    m_engine.reset();
    m_posted.clear();
    if (m_socket) {
        m_socket->deleteLater();
        m_socket = nullptr;
    }
}

QByteArray LeafNode::nodeId()
{
    if (m_nodeId.isEmpty()) {
        auto s = seed();
        const ffi::NodeId id = ffi::seedNodeId(s);
        s.fill(0);
        m_nodeId = QByteArray(reinterpret_cast<const char*>(id.bytes.data()), 16);
    }
    return m_nodeId;
}

void LeafNode::post(std::function<void(ffi::Engine&, ffi::Now)> cmd)
{
    if (!m_engine || !cmd)
        return;
    if (m_pumping) {
        m_posted.push_back(std::move(cmd));
        m_pumpAgain = true;
        return;
    }
    cmd(*m_engine, now());
    pump();
}

ffi::Now LeafNode::now() const
{
    return ffi::Now{std::uint64_t(m_clock.nsecsElapsed() / 1000) + 1, std::uint64_t(QDateTime::currentSecsSinceEpoch())};
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

std::array<std::uint8_t, 32> LeafNode::seed()
{
    QSettings s;
    QByteArray raw = QByteArray::fromHex(s.value(QStringLiteral("tunnel/seed")).toByteArray());
    if (raw.size() != 32) {
        raw.resize(32);
        QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(raw.data()), 8);
        s.setValue(QStringLiteral("tunnel/seed"), raw.toHex());
    }
    std::array<std::uint8_t, 32> out{};
    std::copy_n(reinterpret_cast<const std::uint8_t*>(raw.constData()), 32, out.begin());
    raw.fill(0);
    return out;
}

void LeafNode::onReadyRead()
{
    while (m_engine && m_socket && m_socket->hasPendingDatagrams()) {
        const QNetworkDatagram d = m_socket->receiveDatagram();
        if (!d.isValid())
            break;
        const QByteArray data = d.data();
        const auto ok = m_engine->datagramIn(now(), toAddress(d.senderAddress(), std::uint16_t(d.senderPort())),
                                             std::as_bytes(std::span(data.constData(), std::size_t(data.size()))));
        if (!ok && ok.error() == ffi::Error::Dead) {
            stop();
            return;
        }
    }
    pump();
}

void LeafNode::pump()
{
    if (!m_engine)
        return;
    if (m_pumping) {
        m_pumpAgain = true;
        return;
    }
    m_pumping = true;
    std::array<std::byte, 1500> buf{};
    do {
        m_pumpAgain = false;
        for (bool busy = true; busy && m_engine;) {
            busy = false;
            for (;;) {
                auto d = m_engine->datagramOut(now(), buf);
                if (!d || !*d)
                    break;
                busy = true;
                const auto& dg = **d;
                m_socket->writeDatagram(reinterpret_cast<const char*>(buf.data()), qint64(dg.len), toQHostAddress(dg.to), dg.to.port);
            }
            while (m_engine) {
                auto ev = m_engine->pollEvent();
                if (!ev || !*ev)
                    break;
                busy = true;
                emit event(**ev);
            }
            while (m_engine && !m_posted.empty()) {
                auto cmds = std::exchange(m_posted, {});
                for (auto& cmd : cmds)
                    if (m_engine)
                        cmd(*m_engine, now());
                busy = true;
            }
        }
    } while (m_pumpAgain && m_engine);
    m_pumping = false;
    armTimer();
}

void LeafNode::armTimer()
{
    if (!m_engine) {
        m_timer.stop();
        return;
    }
    const auto at = m_engine->nextTimeout();
    if (!at) {
        m_timer.stop();
        return;
    }
    const std::uint64_t mono = now().monoUs;
    const std::uint64_t waitUs = *at > mono ? *at - mono : 0;
    m_timer.start(int(std::min<std::uint64_t>((waitUs + 999) / 1000, std::numeric_limits<int>::max())));
}

} // namespace qdonkey
