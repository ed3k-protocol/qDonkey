/// @file tst_ChatOnly.cpp
/// @brief Chat-only mode against an in-process room gateway on loopback (packmule
///        Engine::gwServe, no puzzle, a named network so loopback is dialled): the leaf
///        connects, holds a public room, posts; the state blob and the held rooms come back in a
///        second controller on a new engine.

#include "chat/ChatController.h"
#include "core/Base32.h"
#include "core/Log.h"
#include "tunnel/LeafNode.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QHostInfo>
#include <QScopeGuard>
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
    /// @p puzzleBits of a new account; ED3K_GW_NO_PUZZLE: none
    bool start(std::uint32_t puzzleBits = ED3K_GW_NO_PUZZLE)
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
        gw.puzzle_bits = puzzleBits;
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

    /// A public room this node is in itself, taking invites; its link
    QString ownRoom()
    {
        const QByteArray id = QByteArrayLiteral("own");
        (void)m_engine->roomSetInvites(ffi::KeyKind::Node, now(), true);
        const ffi::Key32 seed = randomKey();
        if (const auto key = ffi::roomMemberKey(seed))
            member = *key;
        auto made = m_engine->roomCreate(now(), randomKey(), seed, "owner",
                                         std::as_bytes(std::span(id.constData(), std::size_t(id.size()))), 0, "Lobby");
        pump();
        if (!made)
            return {};
        room = made->room;
        const auto t = made->link.text();
        return QString::fromUtf8(t.data(), qsizetype(t.size()));
    }

    ffi::Result<ffi::PostId> invite(const ffi::Key32& member, const QString& link)
    {
        const QByteArray l = link.toUtf8();
        auto r = m_engine->roomInvite(ffi::KeyKind::Node, now(), room, member, std::string_view(l.constData(), std::size_t(l.size())));
        pump();
        if (!r && qEnvironmentVariableIsSet("TST_LOG"))
            qInfo("invite: error %d", int(r.error()));
        return r;
    }

    ffi::PostId post(std::string_view text)
    {
        auto r = m_engine->roomPost(ffi::KeyKind::Node, now(), room, text);
        pump();
        return r && !r->empty() ? r->front() : ffi::PostId{};
    }

    /// An own post changed, or taken back (nullopt)
    bool change(const ffi::PostId& target, std::optional<std::string_view> text)
    {
        const auto r = m_engine->roomChange(ffi::KeyKind::Node, now(), room, target, text);
        pump();
        return r.has_value();
    }

    /// The own room's moderators
    bool setMods(std::span<const ffi::Key32> mods)
    {
        const auto r = m_engine->roomSetInfo(now(), room, 0, "Lobby", {}, mods);
        pump();
        return r.has_value();
    }

    ffi::Room room;
    ffi::Key32 member{};   ///< the owner's member key
    std::vector<ffi::event::RoomInvite> invites;
    std::vector<ffi::event::RoomPresence> presences;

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
                if (auto* i = std::get_if<ffi::event::RoomInvite>(&**ev))
                    invites.push_back(*i);
                if (auto* p = std::get_if<ffi::event::RoomPresence>(&**ev))
                    presences.push_back(*p);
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
        const QString id = QString(32, u'a') + u'@';
        for (const char* bad : {"", ":5662", "gw.example.org", "gw.example.org:0", "gw.example.org:70000", "1.2.3:5662",
                                "1.2.3.456:5662", "-gw.example.org:5662", "gw..org:5662", "a b.org:5662"})
            QVERIFY2(!chat.setGateway(id + QLatin1String(bad)), bad);
        QVERIFY(chat.gateway().isEmpty());
        QSignalSpy notice(&chat, &ChatController::notice);
        chat.join(QStringLiteral("ed3k:room?x"), QStringLiteral("n"), QStringLiteral("ed3k-admit:zz"));
        QCOMPARE(notice.count(), 1);   // bad admit code: nothing held
        chat.importAdmit(QStringLiteral("ed3k-admit:") + QString(26, u'a') + QStringLiteral(":aaaa"));
        QCOMPARE(notice.count(), 2);   // a room not held here
        QCOMPARE(chat.rooms()->count(), 0);
    }

    // a DNS name works as an IP does ("localhost": ::1 too, where nobody listens)
    void gatewayByName()
    {
        Gateway gw;
        QVERIFY(gw.start());
        ChatController chat;
        QVERIFY(chat.setGateway(gw.address().replace(QStringLiteral("127.0.0.1"), QStringLiteral("localhost"))));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatController::State::Ready, 20000);
        chat.stop();
        // stopped while it looks: stays off
        chat.start();
        chat.stop();
        QTest::qWait(500);
        QCOMPARE(chat.state(), ChatController::State::Off);
        QVERIFY(chat.setGateway(QString(32, u'a') + QStringLiteral("@no-such-host.invalid:5662")));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatController::State::Down, 20000);
        chat.stop();
        LeafNode::instance().stop();   // before its key goes with the settings
        QSettings().clear();
    }

    // a new account: the puzzle is solved for real, with its estimate, then the account is ready
    void puzzleShowsItsProgress()
    {
        const auto restore = qScopeGuard([] {
            LeafNode::instance().stop();
            QSettings().clear();
        });
        LeafNode::instance().stop();
        QSettings().clear();
        Gateway gw;
        QVERIFY(gw.start(5));   // 32 tries on average
        ChatController chat;
        QStringList texts;
        double last = 0;
        connect(&chat, &ChatController::stateChanged, this, [&] {
            if (chat.state() != ChatController::State::Puzzle)
                return;
            QVERIFY(chat.puzzleProgress() >= last && chat.puzzleProgress() < 1);
            last = chat.puzzleProgress();
            texts << chat.puzzleText();
        });
        QVERIFY(chat.setGateway(gw.address()));
        QTRY_VERIFY_WITH_TIMEOUT(chat.state() == ChatController::State::Ready, 60000);
        QVERIFY(!texts.isEmpty());
        QVERIFY(!texts.contains(QString()));
        QVERIFY(chat.puzzleText().isEmpty());
        logInfo(QStringLiteral("puzzle: %1").arg(texts.last()));
        chat.stop();
    }

    // QDONKEY_TEST_GATEWAY=1: the shipped default serves rooms, by name and by IP
    void defaultGatewayServes()
    {
        if (qEnvironmentVariableIntValue("QDONKEY_TEST_GATEWAY") != 1)
            QSKIP("QDONKEY_TEST_GATEWAY=1 not set");
        const auto restore = qScopeGuard([] {
            LeafNode::instance().stop();
            LeafNode::instance().setNetwork(kNetwork);
            QSettings().clear();
        });
        const QString byName = ChatController::defaultGateway();
        const QHostInfo info = QHostInfo::fromName(byName.section(u'@', 1).section(u':', 0, 0));
        QVERIFY(!info.addresses().isEmpty());
        for (const QString& at : {byName, byName.section(u'@', 0, 0) + u'@' + info.addresses().first().toString() + QStringLiteral(":5662")}) {
            LeafNode::instance().stop();
            LeafNode::instance().setNetwork({});
            QSettings().clear();
            ChatController chat;
            QVERIFY(chat.setGateway(at));
            QTRY_VERIFY2_WITH_TIMEOUT(chat.state() == ChatController::State::Ready || chat.state() == ChatController::State::Puzzle,
                                      qPrintable(at), 30000);
            chat.stop();
        }
    }

    // QDONKEY_TEST_GATEWAY_AT=<node ID>@<ip>:<port>: a running emulecored with ed3k.roomGateway
    // on (EMULE_ED3K_NETWORK = kNetwork) takes the phone, puzzle and all, and holds its room
    void runningCoreServes()
    {
        const QString at = qEnvironmentVariable("QDONKEY_TEST_GATEWAY_AT");
        if (at.isEmpty())
            QSKIP("QDONKEY_TEST_GATEWAY_AT not set");
        const auto restore = qScopeGuard([] {
            LeafNode::instance().stop();
            QSettings().clear();
        });
        LeafNode::instance().stop();
        QSettings().clear();
        ChatController chat;
        QElapsedTimer t;
        t.start();
        QVERIFY(chat.setGateway(at));
        QTRY_VERIFY_WITH_TIMEOUT(chat.state() == ChatController::State::Ready || chat.state() == ChatController::State::Puzzle, 30000);
        qInfo("answered after %lld ms", static_cast<long long>(t.elapsed()));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatController::State::Ready, 30 * 60 * 1000);
        qInfo("ready after %lld ms", static_cast<long long>(t.elapsed()));
        QSignalSpy joined(&chat, &ChatController::joined);
        chat.join(publicRoomLink(), QStringLiteral("phone"));
        QTRY_COMPARE_WITH_TIMEOUT(joined.count(), 1, 20000);
        QTest::qWait(3000);   // the hold reaches the core
        chat.stop();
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
            // room.md §2.8: an own post edited, in its place
            QCOMPARE(chat.current().value(QStringLiteral("editSecs")).toInt(), 900);
            QCOMPARE(chat.current().value(QStringLiteral("retractSecs")).toInt(), 3600);
            const QString id = post.value(QStringLiteral("id")).toString();
            chat.edit(id, QStringLiteral("hello again"));
            QTRY_COMPARE_WITH_TIMEOUT(chat.posts()->get(0).value(QStringLiteral("text")).toString(), QStringLiteral("hello again"), 5000);
            QVERIFY(chat.posts()->get(0).value(QStringLiteral("edited")).toBool());
            QCOMPARE(chat.posts()->count(), 1);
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
        QTRY_COMPARE_WITH_TIMEOUT(again.posts()->get(0).value(QStringLiteral("text")).toString(), QStringLiteral("hello again"), 5000);
        QCOMPARE(again.posts()->count(), 1);
        // taken back: for good
        const QString id = again.posts()->get(0).value(QStringLiteral("id")).toString();
        again.retract(id);
        QTRY_VERIFY_WITH_TIMEOUT(again.posts()->get(0).value(QStringLiteral("retracted")).toBool(), 5000);
        QVERIFY(again.posts()->get(0).value(QStringLiteral("text")).toString().isEmpty());
        QSignalSpy refused(&again, &ChatController::notice);
        again.edit(id, QStringLiteral("back"));
        QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, 5000);
        QCOMPARE(again.posts()->count(), 1);
        again.leave(room);
        QCOMPARE(again.rooms()->count(), 0);
        again.stop();
    }

    // room.md §2.8: another member's post changes, no news
    void othersEditsShowInTheirPost()
    {
        LeafNode::instance().stop();
        Gateway gw;
        QVERIFY(gw.start());
        const QString link = gw.ownRoom();
        ChatController chat;
        QVERIFY(chat.setGateway(gw.address()));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatController::State::Ready, 20000);
        QSignalSpy joined(&chat, &ChatController::joined);
        chat.join(link, QStringLiteral("phone"));
        QTRY_COMPARE_WITH_TIMEOUT(joined.count(), 1, 5000);
        const QString room = joined.at(0).at(0).toString();
        const auto unread = [&] { return chat.rooms()->byKey(room).value(QStringLiteral("unread")).toInt(); };
        const auto post = gw.post("typo");
        QTRY_COMPARE_WITH_TIMEOUT(unread(), 1, 10000);
        QVERIFY(gw.change(post, "fixed"));
        (void)gw.post("second");   // comes after the change
        QTRY_COMPARE_WITH_TIMEOUT(unread(), 2, 10000);
        chat.open(room);
        QCOMPARE(chat.posts()->count(), 2);
        QCOMPARE(chat.posts()->get(0).value(QStringLiteral("text")).toString(), QStringLiteral("fixed"));
        QVERIFY(chat.posts()->get(0).value(QStringLiteral("edited")).toBool());
        // not ours to change
        QSignalSpy refused(&chat, &ChatController::notice);
        chat.retract(chat.posts()->get(0).value(QStringLiteral("id")).toString());
        QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, 5000);
        QVERIFY(gw.change(post, std::nullopt));
        QTRY_VERIFY_WITH_TIMEOUT(chat.posts()->get(0).value(QStringLiteral("retracted")).toBool(), 10000);
        QCOMPARE(chat.posts()->count(), 2);
        chat.leave(room);
        chat.stop();
    }

    // room.md §2.8: a moderator deletes a member's post; kept across an app restart, over once it
    // is no moderator any more. The other way round too
    void moderatorDeletesAMembersPost()
    {
        LeafNode::instance().stop();
        Gateway gw;
        QVERIFY(gw.start());
        const QString link = gw.ownRoom();
        const auto textOf = [](ChatController& c, const QString& id) { return c.posts()->byKey(id).value(QStringLiteral("text")).toString(); };
        const auto gone = [](ChatController& c, const QString& id) { return c.posts()->byKey(id).value(QStringLiteral("retracted")).toBool(); };
        const auto mods = [](ChatController& c) { return c.current().value(QStringLiteral("mods")).toList(); };
        QString room, linkId;   // by id: posts of one second sort by it
        {
            ChatController chat;
            QVERIFY(chat.setGateway(gw.address()));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatController::State::Ready, 20000);
            QSignalSpy joined(&chat, &ChatController::joined);
            chat.join(link, QStringLiteral("phone"));
            QTRY_COMPARE_WITH_TIMEOUT(joined.count(), 1, 5000);
            room = joined.at(0).at(0).toString();
            chat.open(room);
            (void)gw.post("a link");
            QTRY_COMPARE_WITH_TIMEOUT(chat.posts()->count(), 1, 10000);
            const QVariant key = chat.current().value(QStringLiteral("memberKey"));
            const auto raw = fromBase32(key.toString());
            QVERIFY(raw && raw->size() == 32);
            ffi::Key32 phone{};
            std::copy_n(reinterpret_cast<const std::uint8_t*>(raw->constData()), 32, phone.begin());
            QVERIFY(gw.setMods({&phone, 1}));
            QTRY_VERIFY_WITH_TIMEOUT(mods(chat).contains(key), 10000);
            linkId = chat.posts()->get(0).value(QStringLiteral("id")).toString();
            QSignalSpy refused(&chat, &ChatController::notice);
            chat.edit(linkId, QStringLiteral("not mine"));
            QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, 5000);
            chat.retract(linkId);
            QTRY_VERIFY_WITH_TIMEOUT(gone(chat, linkId), 10000);
            QVERIFY(textOf(chat, linkId).isEmpty());
            QCOMPARE(chat.posts()->count(), 1);
            chat.stop();
        }
        LeafNode::instance().stop();
        ChatController again;
        again.start();
        QTRY_COMPARE_WITH_TIMEOUT(again.state(), ChatController::State::Ready, 20000);
        again.open(room);
        QTRY_COMPARE_WITH_TIMEOUT(again.posts()->count(), 1, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(gone(again, linkId), 10000);
        QCOMPARE(mods(again).size(), 1);
        // the owner instead of the phone
        QVERIFY(gw.setMods({&gw.member, 1}));
        QTRY_COMPARE_WITH_TIMEOUT(textOf(again, linkId), QStringLiteral("a link"), 10000);
        QVERIFY(!gone(again, linkId));
        QCOMPARE(again.posts()->count(), 2);   // the retraction shows as a post now
        again.send(QStringLiteral("spam"));
        QTRY_COMPARE_WITH_TIMEOUT(again.posts()->count(), 3, 10000);
        ffi::PostId spam{};
        const QString spamId = again.posts()->get(2).value(QStringLiteral("id")).toString();
        QCOMPARE(textOf(again, spamId), QStringLiteral("spam"));
        const QByteArray id = QByteArray::fromHex(spamId.toLatin1());
        QCOMPARE(id.size(), 16);
        std::copy_n(reinterpret_cast<const std::uint8_t*>(id.constData()), 16, spam.begin());
        bool taken = false;   // once it arrived there; QTRY asks again after a yes
        QTRY_VERIFY_WITH_TIMEOUT(taken || (taken = gw.change(spam, std::nullopt)), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(gone(again, spamId), 10000);
        QCOMPARE(again.posts()->count(), 3);
        again.leave(room);
        again.stop();
    }

    // room.md §2.7 through a gateway that is a member itself
    void privateChatInvites()
    {
        LeafNode::instance().stop();
        Gateway gw;
        QVERIFY(gw.start());
        const QString link = gw.ownRoom();
        QVERIFY(!link.isEmpty());
        ChatController chat;
        QVERIFY(!chat.privateMessages());   // default off
        QVERIFY(chat.setGateway(gw.address()));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatController::State::Ready, 20000);
        QSignalSpy joined(&chat, &ChatController::joined);
        chat.join(link, QStringLiteral("phone"));
        QTRY_COMPARE_WITH_TIMEOUT(joined.count(), 1, 5000);
        const QString room = joined.at(0).at(0).toString();
        chat.open(room);
        const auto phoneKey = fromBase32(chat.current().value(QStringLiteral("memberKey")).toString());
        QVERIFY(phoneKey && phoneKey->size() == 32);
        ffi::Key32 phone{};
        std::copy_n(reinterpret_cast<const std::uint8_t*>(phoneKey->constData()), 32, phone.begin());

        // the owner takes invites: its row says so, our own never
        const auto ownerRow = [&]() -> QVariantMap {
            for (int i = 0; i < chat.members()->count(); ++i)
                if (const QVariantMap m = chat.members()->get(i); m.value(QStringLiteral("nick")).toString() == QStringLiteral("owner"))
                    return m;
            return {};
        };
        QTRY_VERIFY_WITH_TIMEOUT(ownerRow().value(QStringLiteral("invites")).toBool(), 10000);
        QVERIFY(!gw.invite(phone, QStringLiteral("ed3k:room?key=%1&id=mfrgg&s=%2")
                               .arg(base32(QByteArray(32, 9)), base32(QByteArray(32, 8)))));   // the phone is off

        // phone -> owner
        chat.startPrivateChat(ownerRow().value(QStringLiteral("key")).toString());
        QTRY_COMPARE_WITH_TIMEOUT(joined.count(), 2, 5000);
        const QString pm = joined.at(1).at(0).toString();
        QVERIFY(pm != room);
        QTRY_COMPARE_WITH_TIMEOUT(gw.invites.size(), std::size_t(1), 10000);
        QVERIFY(gw.invites.front().link.starts_with("ed3k:room?key="));
        QCOMPARE(chat.rooms()->byKey(pm).value(QStringLiteral("privateChat")).toBool(), true);
        QCOMPARE(chat.rooms()->byKey(pm).value(QStringLiteral("title")).toString(), QStringLiteral("owner (private)"));
        chat.open(pm);
        chat.send(QStringLiteral("psst"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.posts()->count(), 1, 5000);
        // a private room joined by its link: its room info is missing, the user decides (room.md §2.1)
        QSignalSpy asked(&chat, &ChatController::askWithoutInfo);
        chat.join(QStringLiteral("ed3k:room?key=%1&id=mfrgg&s=%2").arg(base32(QByteArray(32, 9)), base32(QByteArray(32, 7))),
                  QStringLiteral("phone"));
        QTRY_COMPARE_WITH_TIMEOUT(joined.count(), 3, 5000);
        chat.open(joined.at(2).at(0).toString());
        chat.send(QStringLiteral("anyone?"));
        QTRY_COMPARE_WITH_TIMEOUT(asked.count(), 1, 5000);
        QCOMPARE(chat.posts()->count(), 0);
        QCOMPARE(asked.at(0).at(1).toString(), QStringLiteral("anyone?"));
        chat.send(QStringLiteral("anyone?"), {}, true);
        QTRY_COMPARE_WITH_TIMEOUT(chat.posts()->count(), 1, 5000);
        chat.send(QStringLiteral("again"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.posts()->count(), 2, 5000);
        QCOMPARE(asked.count(), 1);
        chat.leave(chat.currentRoom());
        joined.removeAt(2);
        // the same member again: the same room
        chat.open(room);
        QCOMPARE(chat.posts()->count(), 0);   // the invite is no post
        chat.startPrivateChat(ownerRow().value(QStringLiteral("key")).toString());
        QTRY_COMPARE_WITH_TIMEOUT(joined.count(), 3, 5000);
        QCOMPARE(joined.at(2).at(0).toString(), pm);

        // owner -> phone, once the phone's delegated presence says so (60 s apart)
        chat.setPrivateMessages(true);
        // was: QTRY_VERIFY on invite() itself: it is evaluated again after success (Busy)
        bool sent = false;
        const QString pairLink = QStringLiteral("ed3k:room?key=%1&id=mfrgg&s=%2").arg(base32(QByteArray(32, 9)), base32(QByteArray(32, 8)));
        QTRY_VERIFY_WITH_TIMEOUT((sent = sent || gw.invite(phone, pairLink).has_value()), 90000);
        QTRY_VERIFY_WITH_TIMEOUT(!chat.invite().isEmpty(), 10000);
        const QString id = chat.invite().value(QStringLiteral("id")).toString();
        QCOMPARE(chat.invite().value(QStringLiteral("room")).toString(), room);
        QVERIFY(chat.invite().value(QStringLiteral("nick")).toString().startsWith(QStringLiteral("owner#")));
        QVERIFY(!chat.invite().contains(QStringLiteral("link")));
        const int before = chat.rooms()->count();   // never joined by itself
        chat.acceptInvite(id);
        QTRY_COMPARE_WITH_TIMEOUT(chat.rooms()->count(), before + 1, 5000);
        QVERIFY(chat.invite().isEmpty());
        chat.setPrivateMessages(false);
        for (const QString& r : {room, pm, joined.last().at(0).toString()})
            chat.leave(r);
        chat.stop();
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
