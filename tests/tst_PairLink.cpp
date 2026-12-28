/// @file tst_PairLink.cpp
/// @brief qdonkey://pair links as eMuleQt's PhonePairDialog writes them.

#include "core/Base32.h"
#include "core/CoreClient.h"
#include "core/CoreProfiles.h"
#include "core/PairLink.h"
#include "utils/RoomIdentity.h"

#include <QSettings>
#include <QTest>
#include <QThread>
#include <QUrl>

#include <memory>

using namespace qdonkey;

class tst_PairLink : public QObject {
    Q_OBJECT

private slots:
    void fullLink();
    void tokenWithDelimiters();
    void ipv6Host();
    void minimal();
    void rejects();
    void fingerprintForms();
    void newerEndpointsKeepAFamily();
    void tunnelFields();
    void roomIdentities();
    void savedTokenStaysWithItsCore_data();
    void savedTokenStaysWithItsCore();
    void sameNodeKeepsFriendLinkAndSeeds();
    void asksOnlyForAnotherIdentity_data();
    void asksOnlyForAnotherIdentity();
    void declinedOrReplacedLinkChangesNothing();
    void withoutAddress();
    void withoutAddressFindsSavedNode();
    void renamedCoreKeepsItsName();
    void linkFromAnotherThread();
};

void tst_PairLink::fullLink()
{
    const auto p = PairLink::parse(QStringLiteral(
        "qdonkey://pair?h=example.org&p=4799&fp=5461d30657c9d976190c3bfa90ae45dffe2f1a3fd28e89f18f98833269bb6541&t=abc"));
    QVERIFY(p);
    QCOMPARE(p->host, QStringLiteral("example.org"));
    QCOMPARE(p->port, 4799);
    QCOMPARE(p->fingerprint, QStringLiteral("5461d30657c9d976190c3bfa90ae45dffe2f1a3fd28e89f18f98833269bb6541"));
    QCOMPARE(p->token, QStringLiteral("abc"));
}

void tst_PairLink::tokenWithDelimiters()
{
    // PhonePairDialog percent-encodes each value: & = + % survive
    const auto p = PairLink::parse(QStringLiteral("qdonkey://pair?h=192.0.2.7&p=4712&t=a%26b%3Dc%2Bd%25e%20f"));
    QVERIFY(p);
    QCOMPARE(p->token, QStringLiteral("a&b=c+d%e f"));
}

void tst_PairLink::ipv6Host()
{
    const auto p = PairLink::parse(QStringLiteral("qdonkey://pair?h=2001%3Adb8%3A%3A1&p=4712"));
    QVERIFY(p);
    QCOMPARE(p->host, QStringLiteral("2001:db8::1"));
}

void tst_PairLink::minimal()
{
    const auto p = PairLink::parse(QStringLiteral("qdonkey://pair?h=host"));
    QVERIFY(p);
    QCOMPARE(p->port, 4712);
    QVERIFY(p->token.isEmpty());
    QVERIFY(p->fingerprint.isEmpty());
}

void tst_PairLink::rejects()
{
    QVERIFY(!PairLink::parse(QStringLiteral("qdonkey://pair?p=4712")));
    QVERIFY(!PairLink::parse(QStringLiteral("https://pair?h=x")));
    QVERIFY(!PairLink::parse(QStringLiteral("qdonkey://other?h=x")));
    QVERIFY(!PairLink::parse(QString()));
}

void tst_PairLink::fingerprintForms()
{
    const QString hex(64, u'a');
    QString colons;
    for (int i = 0; i < 32; ++i)
        colons += (i ? QStringLiteral(":AA") : QStringLiteral("AA"));
    QCOMPARE(PairLink::normalizeFingerprint(colons), hex);
    QVERIFY(PairLink::normalizeFingerprint(QStringLiteral("abcd")).isEmpty());
}

void tst_PairLink::tunnelFields()
{
    const QString node = QStringLiteral("93a270cda90e30d1e544871964a56f1c");
    const QString ps = QStringLiteral("00112233445566778899aabbccddeeff");
    // concatenated: the %3A escapes would be QString::arg markers
    const auto l = PairLink::parse(QStringLiteral("qdonkey://pair?h=10.0.0.2&p=4712&t=x&n=") + node.toUpper()
                                   + QStringLiteral("&ps=") + ps + QStringLiteral("&u=5662")
                                   + QStringLiteral("&e=1.2.3.4%3A5662,%5B2001%3Adb8%3A%3A1%5D%3A5662")
                                   + QStringLiteral("&r=") + node + QStringLiteral("%401.2.3.5%3A4000"));
    QVERIFY(l);
    QCOMPARE(l->nodeId, node);
    QCOMPARE(l->pairSecret, ps);
    QCOMPARE(l->udpPort, 5662);
    QCOMPARE(l->endpoints, (QStringList{QStringLiteral("1.2.3.4:5662"), QStringLiteral("[2001:db8::1]:5662")}));
    QCOMPARE(l->relays, QStringList{node + QStringLiteral("@1.2.3.5:4000")});
    // a bad node ID: no tunnel at all
    const auto bad = PairLink::parse(QStringLiteral("qdonkey://pair?h=h&n=xyz&ps=%1").arg(ps));
    QVERIFY(bad && bad->nodeId.isEmpty() && bad->pairSecret.isEmpty());
}

void tst_PairLink::savedTokenStaysWithItsCore_data()
{
    const QString pin(64, u'a');
    const QString node(32, u'1');
    QTest::addColumn<QString>("extra");
    QTest::addColumn<QString>("token");
    QTest::addColumn<QString>("fingerprint");
    QTest::addColumn<QString>("nodeId");
    // no token: the saved identity and token stay together
    QTest::newRow("same") << QStringLiteral("&fp=") + pin + QStringLiteral("&n=") + node << QStringLiteral("saved") << pin << node;
    QTest::newRow("other pin") << QStringLiteral("&fp=") + QString(64, u'b') << QStringLiteral("saved") << pin << node;
    QTest::newRow("other node") << QStringLiteral("&n=") + QString(32, u'2') + QStringLiteral("&e=203.0.113.5%3A5662")
                                << QStringLiteral("saved") << pin << node;
    // the link brings its own token, but never logged in: all as saved
    // was: the new pin stayed, and the real token typed next went to it
    QTest::newRow("own token") << QStringLiteral("&t=new&fp=") + QString(64, u'b') << QStringLiteral("saved") << pin << node;
    QTest::newRow("made-up token, other node") << QStringLiteral("&t=x&n=") + QString(32, u'2') + QStringLiteral("&e=203.0.113.5%3A5662")
                                               << QStringLiteral("saved") << pin << node;
}

void tst_PairLink::savedTokenStaysWithItsCore()
{
    QFETCH(QString, extra);
    QFETCH(QString, token);
    QFETCH(QString, fingerprint);
    QFETCH(QString, nodeId);
    QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_PairLink"));
    QSettings().clear();
    CoreProfiles profiles{nullptr};
    profiles.upsert({.host = QStringLiteral("127.0.0.1"), .port = 1, .token = QStringLiteral("saved"),
                     .fingerprint = QString(64, u'a'), .nodeId = QString(32, u'1')});
    CoreClient client(&profiles);
    QVERIFY(client.connectPairLink(QStringLiteral("qdonkey://pair?h=127.0.0.1&p=1") + extra));
    client.confirmPairLink(true);   // nothing where nothing was asked
    // on disk never anything but the saved core
    const auto onDisk = CoreProfiles(nullptr).find(QStringLiteral("127.0.0.1"), 1);
    QVERIFY(onDisk);
    QCOMPARE(onDisk->token, token);
    QCOMPARE(onDisk->nodeId, nodeId);
    client.disconnectFromCore();
    const auto p = profiles.find(QStringLiteral("127.0.0.1"), 1);
    QVERIFY(p);
    QCOMPARE(p->token, token);
    QCOMPARE(p->fingerprint, fingerprint);
    QCOMPARE(p->nodeId, nodeId);
    QVERIFY(p->endpoints.isEmpty());
    QSettings().clear();
}

// was: a new link of the same core wiped what finds it when its addresses are stale
void tst_PairLink::sameNodeKeepsFriendLinkAndSeeds()
{
    QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_PairLink"));
    QSettings().clear();
    CoreProfiles profiles{nullptr};
    CoreProfile core{.host = QStringLiteral("127.0.0.1"), .port = 1, .token = QStringLiteral("saved"),
                     .fingerprint = QString(64, u'a')};
    profiles.upsert(core);
    core.nodeId = QString(32, u'1');
    core.friendLink = QStringLiteral("ed3k:friend?x");
    core.seeds = {QStringLiteral("seed")};
    profiles.setTunnel(core);
    CoreClient client(&profiles);
    const QString link = QStringLiteral("qdonkey://pair?h=127.0.0.1&p=1&n=");
    QVERIFY(client.connectPairLink(link + QString(32, u'1')));
    client.disconnectFromCore();
    auto p = profiles.find(QStringLiteral("127.0.0.1"), 1);
    QVERIFY(p);
    QCOMPARE(p->friendLink, core.friendLink);
    QCOMPARE(p->seeds, core.seeds);
    // another core at that address: they are not its own
    QVERIFY(client.connectPairLink(link + QString(32, u'2') + QStringLiteral("&t=new")));
    p = profiles.find(QStringLiteral("127.0.0.1"), 1);
    QVERIFY(p && p->nodeId == core.nodeId && p->token == core.token);   // asked first
    client.confirmPairLink(true);
    p = profiles.find(QStringLiteral("127.0.0.1"), 1);
    QVERIFY(p && p->friendLink.isEmpty() && p->seeds.isEmpty());
    // the login worked (CoreClient): now it is the saved one
    profiles.commitTrial();
    client.disconnectFromCore();
    p = CoreProfiles(nullptr).find(QStringLiteral("127.0.0.1"), 1);
    QVERIFY(p && p->token == QStringLiteral("new") && p->nodeId == QString(32, u'2') && p->seeds.isEmpty());
    QSettings().clear();
}

void tst_PairLink::asksOnlyForAnotherIdentity_data()
{
    const QString pin = QStringLiteral("&fp=") + QString(64, u'a');
    const QString node = QStringLiteral("&n=") + QString(32, u'1');
    QTest::addColumn<bool>("savedNode");
    QTest::addColumn<QString>("link");
    QTest::addColumn<bool>("asks");
    const QString here = QStringLiteral("h=127.0.0.1&p=1&t=new");
    QTest::newRow("unchanged") << true << here + pin + node << false;
    QTest::newRow("token only") << true << here << false;
    QTest::newRow("new core") << true << QStringLiteral("h=127.0.0.1&p=2&t=new&fp=") + QString(64, u'b') << false;
    QTest::newRow("other pin") << true << here + node + QStringLiteral("&fp=") + QString(64, u'b') << true;
    QTest::newRow("other node") << true << here + pin + QStringLiteral("&n=") + QString(32, u'2') << true;
    QTest::newRow("first node ID, same pin") << false << here + pin + node << false;
    QTest::newRow("first node ID, no pin") << false << here + node << true;
}

void tst_PairLink::asksOnlyForAnotherIdentity()
{
    QFETCH(bool, savedNode);
    QFETCH(QString, link);
    QFETCH(bool, asks);
    QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_PairLink"));
    QSettings().clear();
    CoreProfiles profiles{nullptr};
    CoreProfile core{.host = QStringLiteral("127.0.0.1"), .port = 1, .token = QStringLiteral("saved"),
                     .fingerprint = QString(64, u'a')};
    profiles.upsert(core);
    if (savedNode) {
        core.nodeId = QString(32, u'1');
        profiles.setTunnel(core);
    }
    CoreClient client(&profiles);
    QVERIFY(client.connectPairLink(QStringLiteral("qdonkey://pair?") + link));
    QCOMPARE(!client.pairQuestion().isEmpty(), asks);
    // no dial before the answer
    QCOMPARE(client.state() == CoreClient::State::Disconnected, asks);
    client.confirmPairLink(true);
    QVERIFY(client.pairQuestion().isEmpty());
    QVERIFY(client.state() != CoreClient::State::Disconnected);
    client.disconnectFromCore();
    QSettings().clear();
}

void tst_PairLink::declinedOrReplacedLinkChangesNothing()
{
    QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_PairLink"));
    QSettings().clear();
    CoreProfiles profiles{nullptr};
    profiles.upsert({.host = QStringLiteral("127.0.0.1"), .port = 1, .token = QStringLiteral("saved"),
                     .fingerprint = QString(64, u'a')});
    CoreClient client(&profiles);
    const QString other = QStringLiteral("qdonkey://pair?h=127.0.0.1&p=1&t=x&fp=") + QString(64, u'b');
    QVERIFY(client.connectPairLink(other));
    client.confirmPairLink(false);
    client.confirmPairLink(true);   // a late second answer
    QCOMPARE(client.state(), CoreClient::State::Disconnected);
    auto p = profiles.find(QStringLiteral("127.0.0.1"), 1);
    QVERIFY(p && p->token == QStringLiteral("saved") && p->fingerprint == QString(64, u'a'));
    // a link that needs no question takes the open one away
    QVERIFY(client.connectPairLink(other));
    QVERIFY(client.connectPairLink(QStringLiteral("qdonkey://pair?h=127.0.0.1&p=1")));
    QVERIFY(client.pairQuestion().isEmpty());
    client.confirmPairLink(true);
    p = profiles.find(QStringLiteral("127.0.0.1"), 1);
    QVERIFY(p && p->token == QStringLiteral("saved") && p->fingerprint == QString(64, u'a'));
    client.disconnectFromCore();
    QSettings().clear();
}

namespace {
// as eMuleQt's PhonePairDialog::pairLink writes it
QString addressless(const QString& node, const QString& token)
{
    return QStringLiteral("qdonkey://pair?n=") + node + QStringLiteral("&ps=") + QString(32, u'c')
        + QStringLiteral("&f=ed3k:friend%3Fkey%3Daaaa%26s%3Dbbbb%26dn%3DqDonkey%2520pairing&s=") + node
        + QStringLiteral("@203.0.113.5:5662,") + node + QStringLiteral("@%5B2001:db8::1%5D:5662&l=192.0.2.9:5662&t=") + token;
}
} // namespace

void tst_PairLink::withoutAddress()
{
    const QString node(32, u'1');
    const auto l = PairLink::parse(addressless(node, QStringLiteral("a%26b")));
    QVERIFY(l);
    QVERIFY(l->host.isEmpty());
    QCOMPARE(l->nodeId, node);
    QCOMPARE(l->token, QStringLiteral("a&b"));
    QCOMPARE(l->friendLink, QStringLiteral("ed3k:friend?key=aaaa&s=bbbb&dn=qDonkey%20pairing"));
    QCOMPARE(l->seeds, (QStringList{node + QStringLiteral("@203.0.113.5:5662"), node + QStringLiteral("@[2001:db8::1]:5662")}));
    QCOMPARE(l->lan, QStringList{QStringLiteral("192.0.2.9:5662")});
    // nothing that finds the core
    QVERIFY(!PairLink::parse(QStringLiteral("qdonkey://pair?t=x&n=") + node));
    QVERIFY(!PairLink::parse(QStringLiteral("qdonkey://pair?t=x&f=ed3k:friend%3Fkey%3Da")));

    QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_PairLink"));
    QSettings().clear();
    CoreProfiles profiles{nullptr};
    CoreClient client(&profiles);
    QVERIFY(client.connectPairLink(addressless(node, QStringLiteral("new"))));
    QVERIFY(client.pairQuestion().isEmpty());
    client.disconnectFromCore();
    QCOMPARE(client.host(), CoreProfile::nodeHost(node));
    QCOMPARE(client.displayHost(), QStringLiteral("Core 11111111"));
    const auto p = CoreProfiles(nullptr).find(CoreProfile::nodeHost(node), 4712);   // as after a restart
    QVERIFY(p);
    QCOMPARE(p->token, QStringLiteral("new"));
    QCOMPARE(p->nodeId, node);
    QCOMPARE(p->friendLink, l->friendLink);
    QCOMPARE(p->seeds, l->seeds);
    QCOMPARE(p->lan, l->lan);
    QSettings().clear();
}

// the core is saved with an address already: no second entry, and what is known of it stays
void tst_PairLink::withoutAddressFindsSavedNode()
{
    QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_PairLink"));
    QSettings().clear();
    const QString node(32, u'1');
    CoreProfiles profiles{nullptr};
    CoreProfile core{.host = QStringLiteral("127.0.0.1"), .port = 1, .token = QStringLiteral("saved"),
                     .fingerprint = QString(64, u'a')};
    profiles.upsert(core);
    core.nodeId = node;
    core.endpoints = {QStringLiteral("203.0.113.7:5662")};
    profiles.setTunnel(core);
    CoreClient client(&profiles);
    QVERIFY(client.connectPairLink(addressless(node, QStringLiteral("new"))));
    QVERIFY(client.pairQuestion().isEmpty());
    QCOMPARE(profiles.profiles().size(), 1);
    auto p = profiles.find(QStringLiteral("127.0.0.1"), 1);
    QVERIFY(p && p->token == QStringLiteral("new") && p->endpoints == core.endpoints);
    QCOMPARE(p->fingerprint, core.fingerprint);
    // never logged in: as saved
    client.disconnectFromCore();
    p = profiles.find(QStringLiteral("127.0.0.1"), 1);
    QVERIFY(p && p->token == core.token && p->friendLink.isEmpty());
    QSettings().clear();
}

// the name survives a connect, a new pair link and a restart; empty = default again
void tst_PairLink::renamedCoreKeepsItsName()
{
    QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_PairLink"));
    QSettings().clear();
    CoreProfiles profiles{nullptr};
    profiles.upsert({.host = QStringLiteral("127.0.0.1"), .port = 1, .token = QStringLiteral("saved")});
    const auto shown = [](const CoreProfiles& p) { return p.profilesVariant().at(0).toMap().value(QStringLiteral("name")).toString(); };
    profiles.rename(0, QStringLiteral("  Living room "));
    QCOMPARE(shown(profiles), QStringLiteral("Living room"));
    CoreClient client(&profiles);
    client.connectProfile(0);
    client.disconnectFromCore();
    QVERIFY(client.connectPairLink(QStringLiteral("qdonkey://pair?h=127.0.0.1&p=1&t=saved&n=") + QString(32, u'1')));
    client.confirmPairLink(true);   // nothing where nothing was asked
    client.disconnectFromCore();
    QCOMPARE(shown(profiles), QStringLiteral("Living room"));
    QCOMPARE(shown(CoreProfiles(nullptr)), QStringLiteral("Living room"));   // as after a restart
    profiles.rename(0, QStringLiteral(" "));
    QCOMPARE(shown(profiles), QStringLiteral("127.0.0.1"));
    QSettings().clear();
}

// a core just started may not know its public addresses yet: the phone keeps the last ones
void tst_PairLink::newerEndpointsKeepAFamily()
{
    const QString v4 = QStringLiteral("198.51.100.7:4662"), v6 = QStringLiteral("[2001:db8::7]:4662");
    const QString new4 = QStringLiteral("203.0.113.9:4662");
    QCOMPARE(CoreProfile::newerEndpoints({v4, v6}, {}), QStringList({v4, v6}));
    QCOMPARE(CoreProfile::newerEndpoints({v4, v6}, {new4}), QStringList({new4, v6}));
    QCOMPARE(CoreProfile::newerEndpoints({v4}, {new4, v6}), QStringList({new4, v6}));
    QCOMPARE(CoreProfile::newerEndpoints({}, {}), QStringList());
}

// a room's member key as link, as code and in a pair link
void tst_PairLink::roomIdentities()
{
    using eMule::RoomIdentity;
    const QString key(52, u'a');   // 32 zero bytes
    RoomIdentity id{.link = QStringLiteral("ed3k:room?key=%1&id=h2id42fprwhvs&s=%1&dn=x").arg(key), .seed = QByteArray(32, 7),
                    .nick = QStringLiteral("me & \u00fc"), .title = QStringLiteral("My room"), .admit = QByteArray("\1\0\2", 3)};
    QVERIFY(id.isPrivate());
    QString mail = id.toLink();
    QVERIFY(mail.startsWith(QStringLiteral("ed3k:member?c=")));
    mail.insert(40, QStringLiteral("\n "));
    const auto back = RoomIdentity::fromLink(mail);
    QVERIFY(back);
    QCOMPARE(back->link, QStringLiteral("ed3k:room?key=%1&id=h2id42fprwhvs&s=%1&dn=My%20room").arg(key));
    QCOMPARE(back->seed, id.seed);
    QCOMPARE(back->nick, id.nick);
    QCOMPARE(back->title, id.title);
    QCOMPARE(back->admit, id.admit);
    // a secret of the second form (0x02 + 32 bytes): the gateway can't read the room; another first byte: none
    QVERIFY(!RoomIdentity::sealedFromGateway(id.link));
    const QString second = base32('\x02' + QByteArray(32, 5));
    const QString third = base32('\x03' + QByteArray(32, 5));
    const QString room = QStringLiteral("ed3k:room?key=%1&id=h2id42fprwhvs&s=%2");
    const RoomIdentity sealed{.link = room.arg(key, second), .seed = id.seed};
    const auto sealedBack = RoomIdentity::fromCode(sealed.toCode());
    QVERIFY(sealedBack && sealedBack->link == sealed.link && RoomIdentity::sealedFromGateway(sealedBack->link));
    const RoomIdentity unknown{.link = room.arg(key, third), .seed = id.seed};
    QVERIFY(!unknown.isValid());
    id.link = QStringLiteral("ed3k:room?key=%1&id=h2id42fprwhvs").arg(key);
    QVERIFY(!id.isPrivate());
    // refused: another version, cut off, no room, a short key
    QVERIFY(!RoomIdentity::fromCode(id.toCode().chopped(20)));
    QVERIFY(!RoomIdentity::fromCode(QStringLiteral("AAAA")));
    QVERIFY(!RoomIdentity::fromLink(QStringLiteral("ed3k:room?key=a")));
    RoomIdentity bad = id;
    bad.seed.chop(1);
    QVERIFY(bad.toCode().isEmpty() && bad.toLink().isEmpty());

    const QString codes = id.toCode() + u',' + id.toCode();
    const auto pair = PairLink::parse(QStringLiteral("qdonkey://pair?h=192.0.2.1&t=x&i=%1").arg(codes));
    QVERIFY(pair);
    QCOMPARE(pair->identities, codes);
    QVERIFY(PairLink::parse(QStringLiteral("qdonkey://pair?h=192.0.2.1&t=x"))->identities.isEmpty());
}

void tst_PairLink::linkFromAnotherThread()
{
    // Android's onNewIntent: the handler runs on the UI thread, not on Qt's
    QSettings().clear();
    CoreProfiles profiles{nullptr};
    CoreClient client(&profiles);
    QThread* handledOn = nullptr;
    connect(&client, &CoreClient::stateChanged, &client, [&] { handledOn = QThread::currentThread(); }, Qt::DirectConnection);
    const std::unique_ptr<QThread> ui(QThread::create([&client] {
        client.openUrl(QUrl(QStringLiteral("qdonkey://pair?h=127.0.0.1&p=1&t=x")));
    }));
    ui->start();
    QVERIFY(ui->wait());
    QVERIFY(!handledOn);   // nothing done over there
    QTRY_COMPARE(handledOn, QThread::currentThread());
    QVERIFY(profiles.find(QStringLiteral("127.0.0.1"), 1));
}

QTEST_GUILESS_MAIN(tst_PairLink)
#include "tst_PairLink.moc"
