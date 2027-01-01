/// @file tst_ChatOnly.cpp
/// @brief Chat-only mode against an in-process room gateway on loopback (packmule
///        Engine::gwServe, no puzzle, a named network so loopback is dialled): the leaf
///        connects, holds a public room, posts; the state blob and the held rooms come back in a
///        second controller on a new engine.

#include "utils/OfficialRooms.h"
#include "utils/RoomIdentity.h"
#include "app/ChatNotices.h"
#include "chat/ChatController.h"
#include "core/RoomHistory.h"
#include "core/AppFront.h"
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

#include <algorithm>
#include <cstring>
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
    /// @p rate posts a minute; 0: the default
    bool start(std::uint32_t puzzleBits = ED3K_GW_NO_PUZZLE, std::uint32_t rate = 0)
    {
        m_clock.start();
        if (!m_socket.bind(QHostAddress::LocalHost, 0))
            return false;
        ffi::Config cfg;
        cfg.seed = randomKey();
        cfg.agent = "tst_ChatOnly";
        cfg.network = kNetwork;
        cfg.local4 = ffi::Address::v4(127, 0, 0, 1, std::uint16_t(m_socket.localPort()));
        cfg.forceOpen4 = true;   // a Kad ROUTER at once: nobody here probes it
        cfg.smallNetS = 1;
        cfg.storeMinContacts = 1;
        auto e = ffi::Engine::create(cfg, now());
        if (!e)
            return false;
        m_engine = std::make_unique<ffi::Engine>(std::move(*e));
        ed3k_gw_config gw{};
        gw.puzzle_bits = puzzleBits;
        gw.rate = rate;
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

    /// Knows @p other
    void meet(const Gateway& other)
    {
        const auto n = LeafNode::parseNode(other.address());
        (void)m_engine->bootstrap(now(), std::span<const ffi::Node>(&*n, 1));
        pump();
    }

    /// Lists the own room and shares its .ed3kroom file as a core does (room.md §5.1)
    bool list(const std::string& title)
    {
        (void)m_engine->queueAuto(now(), true, 3);
        if (!m_engine->roomSetInfo(now(), room, 0, title, "about it")
            || !m_engine->roomSetListed(now(), room, std::uint64_t(QDateTime::currentSecsSinceEpoch()) + 7 * 24 * 3600))
            return false;
        const auto f = m_engine->roomListFile(now(), room);
        if (!f)
            return false;
        const auto b = f->file.bytes();
        m_listFile.assign(b.begin(), b.end());
        ffi::Hasher h;
        if (!h.update(m_listFile))
            return false;
        const auto hashed = h.finish();
        const std::string name = title + ".ed3kroom";
        const bool ok = hashed
            && m_engine->fileOpen(now(), ffi::SharedFile{hashed->root, m_listFile.size(), name, {}, {}, ffi::Have::complete(),
                                                         hashed->hashes.bytes()})
            && m_engine->publish(now(), ffi::FileInfo{hashed->root, m_listFile.size(), name, std::nullopt, 1});
        pump();
        return ok;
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
    QStringList texts;   ///< posts of others the own room took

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
                if (auto* w = std::get_if<ffi::event::WantBlock>(&**ev); w && w->offset + w->len <= m_listFile.size()) {
                    if (auto block = ffi::Buffer::alloc(w->len)) {
                        std::memcpy(block->bytes().data(), m_listFile.data() + w->offset, w->len);
                        (void)m_engine->blockProvide(now(), w->id, std::move(*block));
                    }
                }
                if (auto* i = std::get_if<ffi::event::RoomInvite>(&**ev))
                    invites.push_back(*i);
                if (auto* p = std::get_if<ffi::event::RoomPost>(&**ev); p && p->author != member)
                    texts << QString::fromStdString(p->text);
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
    std::vector<std::byte> m_listFile;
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
        ChatController chat{nullptr};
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
        ChatController chat{nullptr};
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
        ChatController chat{nullptr};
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
            ChatController chat{nullptr};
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
        ChatController chat{nullptr};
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

    // the identity of one phone on another: the same member, posting; it replaces the one there
    void identityMovesToAnotherPhone()
    {
        const auto restore = qScopeGuard([] {
            LeafNode::instance().stop();
            QSettings().clear();
        });
        const auto fresh = [] {
            LeafNode::instance().stop();
            QSettings().clear();
            QFile::remove(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/chat-rooms.dat"));
        };
        fresh();
        Gateway gw;
        QVERIFY(gw.start());
        const QString link = publicRoomLink();
        QString identity, memberKey, room;
        {
            ChatController first{nullptr};
            QVERIFY(first.setGateway(gw.address()));
            QTRY_COMPARE_WITH_TIMEOUT(first.state(), ChatController::State::Ready, 20000);
            QSignalSpy joined(&first, &ChatController::joined);
            first.join(link, QStringLiteral("wanderer"));
            QTRY_COMPARE_WITH_TIMEOUT(joined.count(), 1, 5000);
            room = joined.at(0).at(0).toString();
            memberKey = first.rooms()->byKey(room).value(QStringLiteral("memberKey")).toString();
            identity = first.identityLink(room);
            QVERIFY(!memberKey.isEmpty() && !identity.isEmpty());
            first.setNick(QStringLiteral("wanderer"));
            const QVariantList same = first.readIdentities(identity);
            QCOMPARE(same.size(), 1);
            QCOMPARE(same.at(0).toMap().value(QStringLiteral("state")).toString(), QStringLiteral("same"));
            first.stop();
        }
        fresh();   // another phone: its own node and, first, its own member key
        ChatController second{nullptr};
        second.setNick(QStringLiteral("other"));
        const QVariantList found = second.readIdentities(identity);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.at(0).toMap().value(QStringLiteral("state")).toString(), QStringLiteral("new"));
        QCOMPARE(found.at(0).toMap().value(QStringLiteral("nick")).toString(), QStringLiteral("wanderer"));
        QVERIFY(second.readIdentities(QStringLiteral("ed3k:member?c=zz")).isEmpty());
        QVERIFY(second.setGateway(gw.address()));
        QTRY_COMPARE_WITH_TIMEOUT(second.state(), ChatController::State::Ready, 20000);
        QSignalSpy joined(&second, &ChatController::joined);
        second.join(link, QStringLiteral("other"));
        QTRY_COMPARE_WITH_TIMEOUT(joined.count(), 1, 5000);
        QVERIFY(second.rooms()->byKey(room).value(QStringLiteral("memberKey")).toString() != memberKey);
        QCOMPARE(second.readIdentities(identity).at(0).toMap().value(QStringLiteral("state")).toString(), QStringLiteral("other"));

        QSignalSpy imported(&second, &ChatController::identitiesImported);
        second.importIdentities({found.at(0).toMap().value(QStringLiteral("code")).toString()});
        QTRY_COMPARE_WITH_TIMEOUT(imported.count(), 1, 5000);
        QCOMPARE(second.rooms()->count(), 1);
        QCOMPARE(second.rooms()->byKey(room).value(QStringLiteral("memberKey")).toString(), memberKey);
        QCOMPARE(second.rooms()->byKey(room).value(QStringLiteral("nick")).toString(), QStringLiteral("wanderer"));
        QCOMPARE(second.nick(), QStringLiteral("wanderer"));   // the chosen nick too
        // again: the identity is here, only the nick comes back
        const auto state = [&] { return second.readIdentities(identity).at(0).toMap().value(QStringLiteral("state")).toString(); };
        QCOMPARE(state(), QStringLiteral("same"));
        second.setRoomNick(room, QStringLiteral("changed"));
        second.setNick(QStringLiteral("changed"));
        QCOMPARE(state(), QStringLiteral("nick"));
        second.importIdentities({found.at(0).toMap().value(QStringLiteral("code")).toString()});
        QTRY_COMPARE_WITH_TIMEOUT(imported.count(), 2, 5000);
        QCOMPARE(second.nick(), QStringLiteral("wanderer"));
        QCOMPARE(second.rooms()->byKey(room).value(QStringLiteral("nick")).toString(), QStringLiteral("wanderer"));
        // the gateway takes a post under it
        second.open(room);
        const auto posted = [&second, &memberKey] {
            for (int i = 0; i < second.posts()->count(); ++i)
                if (const QVariantMap p = second.posts()->get(i); p.value(QStringLiteral("text")) == QStringLiteral("here again"))
                    return p.value(QStringLiteral("author")).toString() == memberKey && p.value(QStringLiteral("mine")).toBool();
            return false;
        };
        QTest::qWait(1500);   // the hold reaches the gateway
        second.send(QStringLiteral("here again"));
        QTRY_VERIFY_WITH_TIMEOUT(posted(), 15000);
        second.stop();
    }

    void holdsARoomAndPostsThroughTheGateway()
    {
        Gateway gw;
        QVERIFY(gw.start());
        const QString link = publicRoomLink();
        QVERIFY(link.startsWith(QStringLiteral("ed3k:room")));

        QString room;
        {
            ChatController chat{nullptr};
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
            QVERIFY(chat.current().value(QStringLiteral("loading")).toBool());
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
        ChatController again{nullptr};
        QCOMPARE(again.rooms()->count(), 1);
        again.start();
        QTRY_COMPARE_WITH_TIMEOUT(again.state(), ChatController::State::Ready, 20000);
        again.open(room);
        QTRY_COMPARE_WITH_TIMEOUT(again.posts()->count(), 1, 10000);
        QVERIFY(again.posts()->get(0).value(QStringLiteral("mine")).toBool());
        QTRY_COMPARE_WITH_TIMEOUT(again.posts()->get(0).value(QStringLiteral("text")).toString(), QStringLiteral("hello again"), 5000);
        QCOMPARE(again.posts()->count(), 1);
        // one seen at a core meanwhile shows here too, in its place
        again.setReading(false);
        RoomHistory::instance().merge(room, {QCborMap{{QStringLiteral("id"), QString(32, u'c')},
                                                      {QStringLiteral("author"), QStringLiteral("other")},
                                                      {QStringLiteral("text"), QStringLiteral("at home")},
                                                      {QStringLiteral("sent"), QDateTime::currentSecsSinceEpoch() - 3600}}});
        again.setReading(true);
        QCOMPARE(again.posts()->count(), 2);
        QCOMPARE(again.posts()->get(0).value(QStringLiteral("text")).toString(), QStringLiteral("at home"));
        RoomHistory::instance().remove(room, {QString(32, u'c')});
        again.open(room);
        // the gateway's posts are kept for a core
        QTRY_COMPARE_WITH_TIMEOUT(RoomHistory::instance().posts(room).size(), 1, 5000);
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

    // written while the gateway is away: it goes out with the next connect, also after an app restart
    void sendsSurviveADrop()
    {
        LeafNode::instance().stop();
        QSettings().clear();
        QFile::remove(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/chat-rooms.dat"));
        Gateway gw;
        QVERIFY(gw.start());
        const QString link = gw.ownRoom();
        QString room;
        const auto texts = [](const ChatController& chat) {
            QStringList out;
            for (int i = 0; i < chat.posts()->count(); ++i)
                out << chat.posts()->get(i).value(QStringLiteral("text")).toString();
            return out;
        };
        {
            ChatController chat{nullptr};
            QVERIFY(chat.setGateway(gw.address()));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatController::State::Ready, 20000);
            QSignalSpy joined(&chat, &ChatController::joined);
            chat.join(link, QStringLiteral("phone"));
            QTRY_COMPARE_WITH_TIMEOUT(joined.count(), 1, 5000);
            room = joined.at(0).at(0).toString();
            chat.open(room);
            QTRY_VERIFY_WITH_TIMEOUT(chat.current().value(QStringLiteral("joined")).toBool(), 10000);
            chat.send(QStringLiteral("one"));
            QTRY_COMPARE_WITH_TIMEOUT(gw.texts, QStringList{QStringLiteral("one")}, 5000);
            QTRY_VERIFY_WITH_TIMEOUT(!chat.isSending(), 5000);
            // the link is gone, the room still open
            LeafNode::instance().post([](ffi::Engine& e, ffi::Now now) { (void)e.gwClose(now); });
            chat.send(QStringLiteral("two"));
            QVERIFY(chat.isSending());
            QTest::qWait(500);
            QCOMPARE(gw.texts.size(), 1);
            chat.stop();   // saves the state
        }
        LeafNode::instance().stop();
        ChatController again{nullptr};
        again.open(room);
        // no gateway needed to see them
        QVERIFY(again.setGateway(QString(32, u'a') + QStringLiteral("@127.0.0.1:9")));
        QTRY_COMPARE_WITH_TIMEOUT(texts(again), (QStringList{QStringLiteral("one"), QStringLiteral("two")}), 5000);
        QVERIFY(again.isSending());
        QVERIFY(again.setGateway(gw.address()));
        QTRY_VERIFY_WITH_TIMEOUT(!again.isSending(), 20000);
        QTRY_COMPARE_WITH_TIMEOUT(gw.texts, (QStringList{QStringLiteral("one"), QStringLiteral("two")}), 5000);
        QTest::qWait(1000);
        QCOMPARE(gw.texts.size(), 2);   // once each
        QCOMPARE(again.posts()->count(), 2);
        again.leave(room);
        again.stop();
    }

    // over the gateway's rate: named, out of the room, its text back
    void refusedSendComesBack()
    {
        LeafNode::instance().stop();
        Gateway gw;
        QVERIFY(gw.start(ED3K_GW_NO_PUZZLE, 1));
        ChatController chat{nullptr};
        QVERIFY(chat.setGateway(gw.address()));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatController::State::Ready, 20000);
        QSignalSpy joined(&chat, &ChatController::joined);
        chat.join(gw.ownRoom(), QStringLiteral("phone"));
        QTRY_COMPARE_WITH_TIMEOUT(joined.count(), 1, 5000);
        const QString room = joined.at(0).at(0).toString();
        chat.open(room);
        QTRY_VERIFY_WITH_TIMEOUT(chat.current().value(QStringLiteral("joined")).toBool(), 10000);
        QSignalSpy refused(&chat, &ChatController::sendRefused);
        chat.send(QStringLiteral("taken"));
        chat.send(QStringLiteral("too many"));
        QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, 10000);
        QCOMPARE(refused.at(0).at(0).toString(), room);
        QCOMPARE(refused.at(0).at(1).toString(), QStringLiteral("too many"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.posts()->count(), 1, 5000);
        QCOMPARE(chat.posts()->get(0).value(QStringLiteral("text")).toString(), QStringLiteral("taken"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.isSending(), 5000);
        chat.leave(room);
        chat.stop();
    }

    // room.md §2.8: another member's post changes, no news
    void othersEditsShowInTheirPost()
    {
        LeafNode::instance().stop();
        Gateway gw;
        QVERIFY(gw.start());
        const QString link = gw.ownRoom();
        ChatController chat{nullptr};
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
            ChatController chat{nullptr};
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
        ChatController again{nullptr};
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
        ChatController chat{nullptr};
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
        // sealed at the gateway; the shared public room isn't
        QCOMPARE(chat.rooms()->byKey(pm).value(QStringLiteral("sealed")).toBool(), true);
        QCOMPARE(chat.rooms()->byKey(room).value(QStringLiteral("sealed")).toBool(), false);
        QVERIFY(eMule::RoomIdentity::sealedFromGateway(QString::fromStdString(gw.invites.front().link)));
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
        QCOMPARE(chat.invite().value(QStringLiteral("sealed")), QVariant(false));   // an older app's secret
        const int before = chat.rooms()->count();   // never joined by itself
        chat.acceptInvite(id);
        QTRY_COMPARE_WITH_TIMEOUT(chat.rooms()->count(), before + 1, 5000);
        QVERIFY(chat.invite().isEmpty());
        chat.setPrivateMessages(false);
        for (const QString& r : {room, pm, joined.last().at(0).toString()})
            chat.leave(r);
        chat.stop();
    }

    // the built-in rooms at once; others by a Kad search of the phone's own node
    void roomsAreFound()
    {
        const auto restore = qScopeGuard([] {
            LeafNode::instance().stop();
            QSettings().clear();
        });
        LeafNode::instance().stop();
        // three nodes must report the phone's address before it is in Kad (REPORTS_FOR_LEAD)
        Gateway gw, owner, more, evenMore;
        QVERIFY(gw.start() && owner.start() && more.start() && evenMore.start());
        const QString link = owner.ownRoom();
        QVERIFY(!link.isEmpty());
        for (Gateway* g : {&owner, &more, &evenMore})
            g->meet(gw);

        ChatController chat{nullptr};
        RoomFinder* finder = chat.finder();
        QVERIFY(finder && !finder->hasFriends());
        const int builtIn = finder->rooms()->count();
        QVERIFY(builtIn > 0);
        QVERIFY(finder->rooms()->get(0).value(QStringLiteral("official")).toBool());
        QVERIFY(finder->rooms()->get(0).value(QStringLiteral("link")).toString().startsWith(QStringLiteral("ed3k:room?key=")));
        QVERIFY(chat.setGateway(gw.address()));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatController::State::Ready, 20000);
        QObject logs;
        if (qEnvironmentVariableIsSet("TST_LOG")) {
            LeafNode::instance().post([](ffi::Engine& e, ffi::Now) { (void)e.logLevel(ffi::LogLevel::Verbose); });
            connect(&LeafNode::instance(), &LeafNode::event, &logs, [](const ffi::Event& ev) {
                if (auto* l = std::get_if<ffi::event::Log>(&ev))
                    qInfo("leaf: %s", l->text.c_str());
            });
        }
        LeafNode::instance().bootstrapKad({gw.address(), owner.address(), more.address(), evenMore.address()});
        finder->search(QStringLiteral("ab"));   // too short
        QVERIFY(!finder->isSearching() && !finder->status().isEmpty());

        // each listing is a new file: published once, then searched until Kad holds it
        QVERIFY(owner.list("Marmalade fans"));
        QElapsedTimer age;
        age.start();
        while (finder->rooms()->count() == builtIn && age.elapsed() < 90000) {
            QTest::qWait(1500);
            finder->search(QStringLiteral("marmalade"));
            QVERIFY(finder->isSearching());
            QTRY_VERIFY_WITH_TIMEOUT(!finder->isSearching(), 60000);
            logInfo(QStringLiteral("finder: %1").arg(finder->status()));
        }
        QCOMPARE(finder->rooms()->count(), builtIn + 1);
        const QVariantMap row = finder->rooms()->get(builtIn);
        QCOMPARE(row.value(QStringLiteral("title")).toString(), QStringLiteral("Marmalade fans"));
        QCOMPARE(row.value(QStringLiteral("key")).toString(), RoomFinder::keyOf(link));
        QVERIFY(!row.value(QStringLiteral("member")).toBool());

        // joined by the link found: marked, and known by its row
        QSignalSpy joined(&chat, &ChatController::joined);
        chat.join(row.value(QStringLiteral("link")).toString(), QStringLiteral("phone"));
        QTRY_COMPARE_WITH_TIMEOUT(joined.count(), 1, 10000);
        QVERIFY(finder->rooms()->get(builtIn).value(QStringLiteral("member")).toBool());
        const QString room = finder->heldRoom(row.value(QStringLiteral("key")).toString());
        QCOMPARE(room, joined.at(0).at(0).toString());

        chat.leave(room);
        QVERIFY(!finder->rooms()->get(builtIn).value(QStringLiteral("member")).toBool());
        chat.stop();
    }

    // a room row before its info came: a name if there is one, and `loading`
    void roomLoads()
    {
        const QString official = QStringLiteral("ed3k:room?") + QString::fromLatin1(eMule::kOfficialRooms.front().key);
        QVariantMap row{{QStringLiteral("link"), official}, {QStringLiteral("hasInfo"), false}};
        RoomFinder::fillRoom(row);
        QCOMPARE(row.value(QStringLiteral("title")).toString(), QString::fromUtf8(eMule::kOfficialRooms.front().title));
        QVERIFY(row.value(QStringLiteral("loading")).toBool());

        row = {{QStringLiteral("link"), QStringLiteral("ed3k:room?key=a&id=b&dn=My%20room")}, {QStringLiteral("hasInfo"), false}};
        RoomFinder::fillRoom(row);
        QCOMPARE(row.value(QStringLiteral("title")).toString(), QStringLiteral("My room"));

        // waits for an admit, not for data
        row.insert(QStringLiteral("notAdmitted"), true);
        RoomFinder::fillRoom(row);
        QVERIFY(!row.value(QStringLiteral("loading")).toBool());

        // a core without `hasInfo`
        row = {{QStringLiteral("title"), QStringLiteral("Named")}};
        RoomFinder::fillRoom(row);
        QVERIFY(!row.value(QStringLiteral("loading")).toBool());
    }

    // a post while the app is away: a notification for the open room too, unread until back
    void notifiedWhileAway()
    {
        const auto restore = qScopeGuard([] {
            AppFront::instance().force(true);
            LeafNode::instance().stop();
            QSettings().clear();
        });
        LeafNode::instance().stop();
        Gateway gw;
        QVERIFY(gw.start());
        const QString link = gw.ownRoom();
        ChatController chat{nullptr};
        QStringList posted, cleared;
        ChatNotices notices(nullptr, nullptr, &chat);
        notices.setSink([&](const QString& to, const QString&, const QString& text) { posted << to << text; },
                        [&](const QString& to) { cleared << to; });
        AppFront::instance().force(true);
        QVERIFY(chat.setGateway(gw.address()));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatController::State::Ready, 20000);
        QSignalSpy joined(&chat, &ChatController::joined);
        chat.join(link, QStringLiteral("phone"));
        QTRY_COMPARE_WITH_TIMEOUT(joined.count(), 1, 10000);
        const QString room = joined.at(0).at(0).toString();
        chat.open(room);
        gw.post("seen");
        QTRY_COMPARE_WITH_TIMEOUT(chat.posts()->count(), 1, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(!chat.current().value(QStringLiteral("loading")).toBool(), 5000);
        QVERIFY(posted.isEmpty());   // in front: the page shows it
        AppFront::instance().force(false);
        gw.post("are you there?");
        QTRY_COMPARE_WITH_TIMEOUT(posted.size(), 2, 20000);
        QCOMPARE(posted.at(0), ChatNotices::link(QStringLiteral("gwroom"), room));
        QCOMPARE(posted.at(1), QStringLiteral("owner: are you there?"));
        QCOMPARE(chat.current().value(QStringLiteral("unread")).toInt(), 1);
        AppFront::instance().force(true);
        QVERIFY(cleared.contains(posted.at(0)));
        QCOMPARE(chat.current().value(QStringLiteral("unread")).toInt(), 0);
        chat.leave(room);
        chat.stop();
    }

    // QDONKEY_TEST_KAD=<word> QDONKEY_TEST_NODES=<nodes.ed3knod>: a room search in the public Kad
    void publicSearch()
    {
        const QString word = qEnvironmentVariable("QDONKEY_TEST_KAD");
        if (word.isEmpty())
            QSKIP("QDONKEY_TEST_KAD not set");
        LeafNode::instance().stop();
        LeafNode::instance().setNetwork({});
        ChatController chat{nullptr};
        QFile f(qEnvironmentVariable("QDONKEY_TEST_NODES"));   // a resource in the app
        QVERIFY(f.open(QIODevice::ReadOnly) && LeafNode::instance().start());
        LeafNode::instance().post([list = f.readAll()](ffi::Engine& e, ffi::Now now) {
            const auto n = e.bootstrapOpenFile(now, std::as_bytes(std::span(list.constData(), std::size_t(list.size()))));
            qInfo("node list: %d (error %d)", n ? int(*n) : 0, n ? 0 : int(n.error()));
            if (qEnvironmentVariableIsSet("TST_LOG"))
                (void)e.logLevel(ffi::LogLevel::Verbose);
        });
        connect(&LeafNode::instance(), &LeafNode::event, &chat, [](const ffi::Event& ev) {
            if (auto* l = std::get_if<ffi::event::Log>(&ev))
                qInfo("leaf: %s", l->text.c_str());
        });
        chat.finder()->search(word);
        QTRY_VERIFY_WITH_TIMEOUT(!chat.finder()->isSearching(), 120000);
        qInfo("%s", qPrintable(chat.finder()->status()));
        for (int i = 0; i < chat.finder()->rooms()->count(); ++i)
            qInfo("%s", qPrintable(chat.finder()->rooms()->get(i).value(QStringLiteral("title")).toString()));
        LeafNode::instance().stop();
        LeafNode::instance().setNetwork(kNetwork);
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
