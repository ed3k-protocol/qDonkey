#include "tunnel/LeafNode.h"

#include "platform/Platform.h"

#include "app/AppSettings.h"
#include "core/Base32.h"
#include "core/Log.h"

#include <QDateTime>
#include <QGuiApplication>
#include <QHostAddress>
#include <QUrlQuery>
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
    // iOS/Android kill the sockets of a suspended app: down then, up again on the next dial
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(app, &QGuiApplication::applicationStateChanged, this, &LeafNode::onAppStateChanged);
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
    if (m_engine && !m_engine->suspended())
        return true;
    auto* socket = openSocket();
    if (!socket)
        return false;
    const auto port = std::uint16_t(socket->localPort());
    if (m_engine) {
        // back from the background: same keys, Kad table and friends, a new socket
        if (auto ok = m_engine->resume(now(), ffi::Address::v4(0, 0, 0, 0, port), ffi::Address{{}, port}); !ok) {
            logWarning(QStringLiteral("ed3k leaf: resume failed (error %1), starting anew").arg(int(ok.error())));
            delete socket;
            stop();
            return start();
        }
        m_socket = socket;
        connect(m_socket, &QUdpSocket::readyRead, this, &LeafNode::onReadyRead);
        logInfo(QStringLiteral("ed3k leaf resumed on UDP %1").arg(port));
        pump();
        return true;
    }
    ffi::Config cfg;
    cfg.seed = seed();
    cfg.agent = "qDonkey";
    cfg.network = m_network.toStdString();
    cfg.noRouter = true;
    // power profile: relays at index nodes (PING every 60 s, not 20 s), suspend/resume
    cfg.mobile = true;
    // a leaf that dials: no optional extension (hops, live, ...) but packet flood protection,
    // friend (the core keeps a sealed record of its addresses for this phone) and rooms (chat-only
    // mode: thin client of a room gateway; it holds no room itself), node list files (the way
    // into Kad for the room search)
    // was: ~(FLOOD_PROTECTION | FRIEND)
    cfg.extOff = ~std::uint64_t{ED3K_EXT_FLOOD_PROTECTION | ED3K_EXT_FRIEND | ED3K_EXT_ROOM
                                   | ED3K_EXT_BOOTSTRAP};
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

void LeafNode::suspend()
{
    if (!m_engine || m_engine->suspended())
        return;
    const auto closed = m_engine->suspend(now());
    pump();   // the last datagrams (closes) go out before the socket
    m_timer.stop();
    if (m_socket) {
        m_socket->deleteLater();
        m_socket = nullptr;
    }
    logInfo(QStringLiteral("ed3k leaf suspended (%1 connections closed)").arg(closed ? int(*closed) : 0));
}

bool LeafNode::isRunning() const
{
    return m_engine && !m_engine->suspended();
}

quint16 LeafNode::localPort() const
{
    return m_socket ? m_socket->localPort() : 0;
}

void LeafNode::stop()
{
    m_kadUp = false;
    m_nodeId.clear();   // read again with the seed: a pair proof names it
    m_nodeKey.clear();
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

QByteArray LeafNode::nodeKey()
{
    if (!m_nodeKey.isEmpty() || !start())
        return m_nodeKey;
    if (auto link = m_engine->friendMyLink(now(), false); link) {
        const auto t = link->text();
        m_nodeKey = keyOfFriendLink(QString::fromUtf8(t.data(), qsizetype(t.size())));
    }
    pump();
    return m_nodeKey;
}

QByteArray LeafNode::keyOfFriendLink(const QString& link)
{
    const qsizetype q = link.indexOf(u'?');
    if (!link.startsWith(QStringLiteral("ed3k:friend"), Qt::CaseInsensitive) || q < 0)
        return {};
    const QString b32 = QUrlQuery(link.mid(q + 1)).queryItemValue(QStringLiteral("key"));
    const QByteArray out = fromBase32(b32).value_or(QByteArray());
    return out.size() == 32 ? out : QByteArray();
}

void LeafNode::bootstrapKad(const QStringList& nodes)
{
    // was: once per run, so dead seeds were never replaced by newer ones
    if (!start() || m_kadUp)
        return;
    std::vector<ffi::Node> list;
    for (const QString& n : nodes)
        if (auto node = parseNode(n))
            list.push_back(*node);
    if (list.empty())
        return;
    logInfo(QStringLiteral("ed3k leaf: Kad from %1 nodes of the core").arg(list.size()));
    post([list](ffi::Engine& e, ffi::Now t) {
        (void)e.contactsLoaded(t);
        if (auto ok = e.bootstrap(t, list); !ok)
            logWarning(QStringLiteral("ed3k leaf: Kad bootstrap failed (%1)").arg(int(ok.error())));
    });
}

std::optional<ffi::Node> LeafNode::parseNode(const QString& text)
{
    const qsizetype at = text.indexOf(u'@');
    if (at <= 0)
        return std::nullopt;
    const QByteArray raw = QByteArray::fromHex(text.left(at).toLatin1());
    const auto addr = parseEndpoint(text.mid(at + 1));
    if (raw.size() != 16 || !addr)
        return std::nullopt;
    ffi::NodeId id;
    std::copy_n(reinterpret_cast<const std::uint8_t*>(raw.constData()), 16, id.bytes.begin());
    return ffi::Node{id, *addr};
}

std::optional<ffi::Address> LeafNode::parseEndpoint(const QString& text)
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
    return toAddress(ip, std::uint16_t(port));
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
    // secret store (Keychain / Keystore); older versions kept it plain in QSettings
    const QString name = QStringLiteral("tunnel/seed");
    QSettings s;
    QByteArray raw = platform::secret(name).value_or(QByteArray());
    if (raw.size() != 32 && s.contains(name)) {
        raw = QByteArray::fromHex(s.value(name).toByteArray());
        if (raw.size() == 32 && platform::setSecret(name, raw)) {
            s.remove(name);
            logInfo(QStringLiteral("ed3k leaf: node key moved to the secret store"));
        }
    }
    if (raw.size() != 32) {
        raw.resize(32);
        QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(raw.data()), 8);
        if (!platform::setSecret(name, raw))
            s.setValue(name, raw.toHex());   // the store refused: as before
    }
    std::array<std::uint8_t, 32> out{};
    std::copy_n(reinterpret_cast<const std::uint8_t*>(raw.constData()), 32, out.begin());
    raw.fill(0);
    return out;
}

void LeafNode::onAppStateChanged(Qt::ApplicationState state)
{
    // CoreClient keeps its link a while and suspends the leaf when it drops it
    // (dropForBackground); without a CoreClient link to keep it does so at once
    if (state == Qt::ApplicationSuspended && isRunning() && AppSettings::instance().backgroundGraceMs() == 0) {
        logInfo(QStringLiteral("ed3k leaf: app suspended"));
        suspend();
    }
}

void LeafNode::onReadyRead()
{
    while (m_engine && m_socket && m_socket->hasPendingDatagrams()) {
        const QNetworkDatagram d = m_socket->receiveDatagram();
        if (!d.isValid())
            break;
        m_lastIn.start();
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
                auto ev = m_engine->pollKeyedEvent();
                if (!ev || !*ev)
                    break;
                busy = true;
                if (const auto* up = std::get_if<ffi::event::KadBootstrapped>(&(*ev)->event); up && up->contacts > 0)
                    m_kadUp = true;
                if ((*ev)->key == ffi::KeyKind::Gateway)
                    emit gatewayEvent((*ev)->event);
                else
                    emit event((*ev)->event);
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

QUdpSocket* LeafNode::openSocket()
{
    auto* socket = new QUdpSocket(this);
    if (!socket->bind(QHostAddress::Any, 0)) {
        logWarning(QStringLiteral("ed3k leaf: no UDP socket (%1)").arg(socket->errorString()));
        delete socket;
        return nullptr;
    }
    m_socketSince.start();
    m_lastIn.start();
    return socket;
}

void LeafNode::armTimer()
{
    if (!m_engine || m_engine->suspended()) {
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
