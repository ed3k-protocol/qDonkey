/// @file tst_ChatOnly.cpp
/// @brief Chat-only mode against an in-process room gateway on loopback (packmule
///        Engine::gwServe, no puzzle, a named network so loopback is dialled): the leaf
///        connects, holds a public room, posts; the state blob and the held rooms come back in a
///        second controller on a new engine.

#include "chat/ChatController.h"
#include "tunnel/LeafNode.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QNetworkDatagram>
#include <QRandomGenerator>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUdpSocket>
#include <QtTest>

#include <limits>

using namespace qdonkey;
namespace ffi = ::ed3k;

namespace {

/// a named network: loopback addresses are dialled
constexpr char kNetwork[] = "tst_ChatOnly";

ffi::Key32 randomKey()
{
    ffi::Key32 k{};
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(k.data()), 8);
    return k;
}

/// A gateway node on 127.0.0.1 with its own socket and pump
class Gateway : public QObject {
public:
    bool start()
    {
        m_clock.start();
        if (!m_socket.bind(QHostAddress::LocalHost, 0))
            return false;
        ffi::Config cfg;
        cfg.seed = randomKey();
        cfg.agent = "tst_ChatOnly";
        cfg.network = kNetwork;
        cfg.local4 = ffi::Address::v4(127, 0, 0, 1, std::uint16_t(m_socket.localPort()));
        auto e = ffi::Engine::create(cfg, now());
        if (!e)
            return false;
        m_engine = std::make_unique<ffi::Engine>(std::move(*e));
        ed3k_gw_config gw{};
        gw.puzzle_bits = ED3K_GW_NO_PUZZLE;
        if (qEnvironmentVariableIsSet("TST_LOG"))
            (void)m_engine->logLevel(ffi::LogLevel::Verbose);
        if (!m_engine->gwServe(now(), &gw))
            return false;
        connect(&m_socket, &QUdpSocket::readyRead, this, [this] {
            while (m_socket.hasPendingDatagrams()) {
                const QNetworkDatagram d = m_socket.receiveDatagram();
                const QByteArray b = d.data();
                bool v4 = false;
                const quint32 a = d.senderAddress().toIPv4Address(&v4);
                const auto from = ffi::Address::v4(std::uint8_t(a >> 24), std::uint8_t(a >> 16), std::uint8_t(a >> 8),
                                                   std::uint8_t(a), std::uint16_t(d.senderPort()));
                (void)m_engine->datagramIn(now(), from, std::as_bytes(std::span(b.constData(), std::size_t(b.size()))));
            }
            pump();
        });
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            (void)m_engine->timeout(now());
            pump();
        });
        pump();
        return true;
    }

    [[nodiscard]] QString address() const
    {
        const auto id = m_engine->nodeId();
        return QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(id->bytes.data()), 16).toHex())
             + QStringLiteral("@127.0.0.1:") + QString::number(m_socket.localPort());
    }

private:
    ffi::Now now() const
    {
        return ffi::Now{std::uint64_t(m_clock.nsecsElapsed() / 1000) + 1, std::uint64_t(QDateTime::currentSecsSinceEpoch())};
    }

    void pump()
    {
        std::array<std::byte, 1500> buf{};
        for (bool busy = true; busy;) {
            busy = false;
            for (;;) {
                auto d = m_engine->datagramOut(now(), buf);
                if (!d || !*d)
                    break;
                busy = true;
                const auto& dg = **d;
                const auto& ip = dg.to.ip;
                const QHostAddress to(quint32(ip[12]) << 24 | quint32(ip[13]) << 16 | quint32(ip[14]) << 8 | quint32(ip[15]));
                m_socket.writeDatagram(reinterpret_cast<const char*>(buf.data()), qint64(dg.len), to, dg.to.port);
            }
            for (;;) {
                auto ev = m_engine->pollEvent();
                if (!ev || !*ev)
                    break;
                busy = true;
                if (auto* l = std::get_if<ffi::event::Log>(&**ev); l && qEnvironmentVariableIsSet("TST_LOG"))
                    qInfo("gateway: %s", l->text.c_str());
            }
        }
        if (const auto at = m_engine->nextTimeout()) {
            const std::uint64_t mono = now().monoUs;
            const std::uint64_t wait = *at > mono ? *at - mono : 0;
            m_timer.start(int(std::min<std::uint64_t>((wait + 999) / 1000, std::numeric_limits<int>::max())));
        }
    }

    QElapsedTimer m_clock;
    QUdpSocket m_socket;
    QTimer m_timer;
    std::unique_ptr<ffi::Engine> m_engine;
};

/// A public room's link, made on a node that never goes online
QString publicRoomLink()
{
    ffi::Config cfg;
    cfg.seed = randomKey();
    auto e = ffi::Engine::create(cfg, ffi::Now::system());
    if (!e)
        return {};
    const QByteArray id = QByteArrayLiteral("chat");
    auto made = e->roomCreate(ffi::Now::system(), randomKey(), randomKey(), "owner",
                              std::as_bytes(std::span(id.constData(), std::size_t(id.size()))), 0, "Test room");
    if (!made)
        return {};
    const auto t = made->link.text();
    return QString::fromUtf8(t.data(), qsizetype(t.size()));
}

} // namespace

class TstChatOnly : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        LeafNode::instance().setNetwork(kNetwork);
        QSettings().clear();
        QFile::remove(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/chat-rooms.dat"));
    }

    void malformedInputIsRefused()
    {
        ChatController chat;
        QVERIFY(!chat.setGateway(QStringLiteral("not a gateway")));
        QVERIFY(!chat.setGateway(QStringLiteral("abcd@127.0.0.1:1")));   // node ID not 16 bytes
        QSignalSpy notice(&chat, &ChatController::notice);
        chat.join(QStringLiteral("ed3k:room?x"), QStringLiteral("n"), QStringLiteral("ed3k-admit:zz"));
        QCOMPARE(notice.count(), 1);   // bad admit code: nothing held
        chat.importAdmit(QStringLiteral("ed3k-admit:") + QString(26, u'a') + QStringLiteral(":aaaa"));
        QCOMPARE(notice.count(), 2);   // a room not held here
        QCOMPARE(chat.rooms()->count(), 0);
    }

    void holdsARoomAndPostsThroughTheGateway()
    {
        Gateway gw;
        QVERIFY(gw.start());
        const QString link = publicRoomLink();
        QVERIFY(link.startsWith(QStringLiteral("ed3k:room")));

        QString room;
        {
            ChatController chat;
            if (qEnvironmentVariableIsSet("TST_LOG")) {
                QVERIFY(LeafNode::instance().start());
                LeafNode::instance().post([](ffi::Engine& e, ffi::Now) { (void)e.logLevel(ffi::LogLevel::Verbose); });
                connect(&LeafNode::instance(), &LeafNode::event, this, [](const ffi::Event& ev) {
                    if (auto* l = std::get_if<ffi::event::Log>(&ev))
                        qInfo("phone: %s", l->text.c_str());
                });
            }
            QVERIFY(chat.setGateway(gw.address()));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatController::State::Ready, 20000);
            QSignalSpy joined(&chat, &ChatController::joined);
            chat.join(link, QStringLiteral("phone"));
            QTRY_COMPARE_WITH_TIMEOUT(joined.count(), 1, 5000);
            room = joined.at(0).at(0).toString();
            QCOMPARE(room.size(), 32);
            // the room has no member online (its maker never connects): no neighbour, no room
            // info reaches the gateway, so "joined" and the title stay unset here

            chat.open(room);
            chat.send(QStringLiteral("hello from the phone"));
            QTRY_COMPARE_WITH_TIMEOUT(chat.posts()->count(), 1, 5000);
            const QVariantMap post = chat.posts()->get(0);
            QCOMPARE(post.value(QStringLiteral("text")).toString(), QStringLiteral("hello from the phone"));
            QVERIFY(post.value(QStringLiteral("mine")).toBool());
            chat.stop();   // saves the state blob
            QCOMPARE(chat.state(), ChatController::State::Off);
            QFile blob(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/chat-rooms.dat"));
            QVERIFY(blob.open(QIODevice::ReadOnly));
            QVERIFY(!blob.readAll().contains("hello from the phone"));   // sealed
        }
        // a new engine as after an app restart: the room, its member key and its posts come back
        LeafNode::instance().stop();
        ChatController again;
        QCOMPARE(again.rooms()->count(), 1);
        again.start();
        QTRY_COMPARE_WITH_TIMEOUT(again.state(), ChatController::State::Ready, 20000);
        again.open(room);
        QTRY_COMPARE_WITH_TIMEOUT(again.posts()->count(), 1, 10000);
        QVERIFY(again.posts()->get(0).value(QStringLiteral("mine")).toBool());
        again.leave(room);
        QCOMPARE(again.rooms()->count(), 0);
        again.stop();
    }

    void cleanupTestCase()
    {
        LeafNode::instance().stop();
        QSettings().clear();
    }
};

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("qDonkeyTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_ChatOnly"));
    TstChatOnly t;
    return QTest::qExec(&t, argc, argv);
}

#include "tst_ChatOnly.moc"
