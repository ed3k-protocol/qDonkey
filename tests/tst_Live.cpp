/// @file tst_Live.cpp
/// @brief The backend against a running core: connect, shared files, stream proxy with Range,
///        text loading, rooms post + push, ed3k downloads, stats. Skipped unless
///        QDONKEY_TEST_CORE=host:port:token is set; QDONKEY_TEST_SHARED=<dir> names the core's
///        shared folder holding clip.mp4 and readme.nfo (byte compare). QDONKEY_TEST_TEMP=<dir>
///        (the core's temp dir) adds the in-progress ed3k download stream: bytes compared with
///        <root>.ed3k.part; QDONKEY_TEST_RESUME=1 resumes a paused one for it.
///        QDONKEY_TEST_TUNNEL=1: pair over the ed3k tunnel (a pair secret from GetIpcIdentity,
///        the core's ed3k node at host:udpPort), then connect again as a paired phone.
///        QDONKEY_TEST_DEVICE_LINK=host[:port]: prints a fresh pair link (secret included) for a
///        phone or emulator to open (adb shell am start -a android.intent.action.VIEW -d '<link>').
///        App management: turtle round trip (core prefs altSpeed*), categories + eD2K list, port
///        test refusal while BitTorrent is off, a picture posted to a new room and loaded back.

#include "app/FinishCheck.h"
#include "controllers/FriendsController.h"
#include "controllers/RoomMediaController.h"
#include "controllers/RoomsController.h"
#include "controllers/SearchController.h"
#include "controllers/SharedController.h"
#include "controllers/StatusController.h"
#include "controllers/TransfersController.h"
#include "core/CoreClient.h"
#include "core/CoreProfiles.h"
#include "core/Log.h"
#include "core/PairLink.h"
#include "models/RowModel.h"
#include "stream/FileOpener.h"
#include "stream/StreamProxy.h"

#ifdef QDONKEY_HAVE_PACKMULE
#include "tunnel/LeafNode.h"
#endif

#include "IpcProtocol.h"

#include <QClipboard>
#include <QCoreApplication>
#include <cstdio>
#include <QDir>
#include <QElapsedTimer>
#include <QScopeGuard>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QTemporaryDir>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QSettings>
#include <QTest>

using namespace qdonkey;
using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

class tst_Live : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void connects();
    void sharedFilesLoad();
    void streamProxyRange();
    void streamProxyWholeFile();
    void textLoads();
    void roomPostRoundTrip();
    void friendChat();
    void ed3kDownloadsList();
    void ed3kDownloadStreams();
    void statsArrive();
    void turtleRoundTrip();
    void categoriesAndEd2kList();
    void portTestRefused();
    void roomMediaRoundTrip();
    void ipcUPnPRoundTrip();
    void finishCheckRuns();
    void tunnelConnects();
    void pairsWithoutAddress();
    void deviceLink();
    void cleanupTestCase();

private:
    QString idOf(const QString& name) const;
    QByteArray fetchRange(const QString& url, qint64 from, qint64 to, int timeoutMs, int* status) const;

    CoreProfiles* m_profiles = nullptr;
    CoreClient* m_client = nullptr;
    SharedController* m_shared = nullptr;
    StreamProxy* m_proxy = nullptr;
    QString m_host;
    int m_port = 0;
    QString m_token;
    QString m_sharedDir;
};

void tst_Live::initTestCase()
{
    const QStringList parts = qEnvironmentVariable("QDONKEY_TEST_CORE").split(u':');
    if (parts.size() < 3)
        QSKIP("QDONKEY_TEST_CORE=host:port:token not set");
    m_host = parts.at(0);
    m_port = parts.at(1).toInt();
    m_token = parts.mid(2).join(u':');
    m_sharedDir = qEnvironmentVariable("QDONKEY_TEST_SHARED");
    QStandardPaths::setTestModeEnabled(true);
    // own QSettings: Windows' registry has no test mode and refuses all without an organization
    QCoreApplication::setOrganizationName(QStringLiteral("qDonkeyTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_Live"));
    QSettings().clear();

    m_profiles = new CoreProfiles(this);
    m_client = new CoreClient(m_profiles, this);
    m_shared = new SharedController(m_client, this);
    m_proxy = new StreamProxy(m_client, this);
}

void tst_Live::connects()
{
    m_client->connectTo(m_host, m_port, m_token);
    QTRY_VERIFY_WITH_TIMEOUT(m_client->isConnected(), 15000);
    QVERIFY(!m_client->coreVersion().isEmpty());
}

void tst_Live::sharedFilesLoad()
{
    m_shared->setActive(true);
    QTRY_VERIFY_WITH_TIMEOUT(m_shared->files()->count() > 0 && !m_shared->isLoading(), 15000);
    m_shared->setFilter(QStringLiteral("clip"));
    QCOMPARE(m_shared->files()->count(), 1);
    m_shared->setFilter({});
}

void tst_Live::streamProxyRange()
{
    const QString id = idOf(QStringLiteral("clip.mp4"));
    if (id.isEmpty())
        QSKIP("no clip.mp4 shared");
    const QString url = m_proxy->urlFor(id, QStringLiteral("clip.mp4"));
    QVERIFY(url.startsWith(u"http://127.0.0.1:"));

    QNetworkAccessManager nam;
    QNetworkRequest req{QUrl(url)};
    req.setRawHeader("Range", "bytes=1000-5095");
    QNetworkReply* reply = nam.get(req);
    QTRY_VERIFY_WITH_TIMEOUT(reply->isFinished(), 15000);
    QCOMPARE(reply->error(), QNetworkReply::NoError);
    QCOMPARE(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 206);
    QCOMPARE(reply->header(QNetworkRequest::ContentTypeHeader).toString(), QStringLiteral("video/mp4"));
    const QByteArray got = reply->readAll();
    QCOMPARE(got.size(), 4096);
    if (!m_sharedDir.isEmpty()) {
        QFile f(QDir(m_sharedDir).filePath(QStringLiteral("clip.mp4")));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(got, f.readAll().mid(1000, 4096));
    }
    // a secret-less path is refused
    QNetworkReply* bad = nam.get(QNetworkRequest(QUrl(url.section(u'/', 0, 2) + u"/x/" + id + u"/a")));
    QTRY_VERIFY_WITH_TIMEOUT(bad->isFinished(), 5000);
    QCOMPARE(bad->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 404);
}

void tst_Live::streamProxyWholeFile()
{
    const QString id = idOf(QStringLiteral("clip.mp4"));
    if (id.isEmpty() || m_sharedDir.isEmpty())
        QSKIP("no clip.mp4 / QDONKEY_TEST_SHARED");
    QNetworkAccessManager nam;
    QNetworkReply* reply = nam.get(QNetworkRequest(QUrl(m_proxy->urlFor(id, QStringLiteral("clip.mp4")))));
    QTRY_VERIFY_WITH_TIMEOUT(reply->isFinished(), 30000);
    QCOMPARE(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
    QFile f(QDir(m_sharedDir).filePath(QStringLiteral("clip.mp4")));
    QVERIFY(f.open(QIODevice::ReadOnly));
    QCOMPARE(reply->readAll(), f.readAll());
}

void tst_Live::textLoads()
{
    const QString id = idOf(QStringLiteral("readme.nfo"));
    if (id.isEmpty())
        QSKIP("no readme.nfo shared");
    FileOpener opener(m_client);
    QCOMPARE(FileOpener::kind(QStringLiteral("readme.nfo")), QStringLiteral("text"));
    QCOMPARE(FileOpener::kind(QStringLiteral("clip.mp4")), QStringLiteral("video"));
    QCOMPARE(FileOpener::kind(QStringLiteral("still.jpg")), QStringLiteral("image"));
    QSignalSpy ready(&opener, &FileOpener::textReady);
    opener.loadText(id, QStringLiteral("readme.nfo"));
    QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 10000);
    QVERIFY(ready.at(0).at(1).toString().contains(QStringLiteral("äöü")));
    QVERIFY(!ready.at(0).at(2).toBool());
}

void tst_Live::roomPostRoundTrip()
{
    RoomsController rooms(m_client);
    rooms.setActive(true);
    QTRY_VERIFY_WITH_TIMEOUT(rooms.isRunning() || rooms.rooms()->count() > 0, 10000);
    if (rooms.rooms()->count() == 0) {
        QSignalSpy joined(&rooms, &RoomsController::joined);
        rooms.createRoom(QStringLiteral("tst_Live"), {}, 0, QStringLiteral("tester"));
        QTRY_COMPARE_WITH_TIMEOUT(joined.size(), 1, 10000);
        // a fresh core: the list refresh comes after `joined`
        QTRY_VERIFY_WITH_TIMEOUT(rooms.rooms()->count() > 0, 10000);
    }
    const QString room = rooms.rooms()->get(0).value(QStringLiteral("room")).toString();
    rooms.open(room);
    QTRY_VERIFY_WITH_TIMEOUT(!rooms.current().isEmpty(), 5000);
    const int before = rooms.posts()->count();
    const QString text = QStringLiteral("tst_Live %1").arg(QDateTime::currentMSecsSinceEpoch());
    rooms.send(text);
    // comes back as PushEd3kRoomPost, marked as our own
    QTRY_VERIFY_WITH_TIMEOUT(rooms.posts()->count() > before, 10000);
    const QVariantMap last = rooms.posts()->get(rooms.posts()->count() - 1);
    QCOMPARE(last.value(QStringLiteral("text")).toString(), text);
    QVERIFY(last.value(QStringLiteral("mine")).toBool());
    // edited and taken back in its place (room.md §2.8)
    const int count = rooms.posts()->count();
    const QString id = last.value(QStringLiteral("id")).toString();
    QCOMPARE(rooms.current().value(QStringLiteral("editSecs")).toInt(), 900);
    rooms.edit(id, text + QStringLiteral(" edited"));
    QTRY_COMPARE_WITH_TIMEOUT(rooms.posts()->byKey(id).value(QStringLiteral("text")).toString(), text + QStringLiteral(" edited"), 10000);
    QVERIFY(rooms.posts()->byKey(id).value(QStringLiteral("edited")).toBool());
    rooms.retract(id);
    QTRY_VERIFY_WITH_TIMEOUT(rooms.posts()->byKey(id).value(QStringLiteral("retracted")).toBool(), 10000);
    QCOMPARE(rooms.posts()->count(), count);
    QSignalSpy refused(&rooms, &RoomsController::notice);
    rooms.edit(id, QStringLiteral("back"));
    QTRY_VERIFY_WITH_TIMEOUT(refused.count() >= 1, 10000);
}

// to a node nobody is: logged as on its way, then as failed, also for a client that comes later
void tst_Live::friendChat()
{
    FriendsController friends(m_client);
    QSignalSpy notices(&friends, &FriendsController::notice);
    friends.setActive(true);
    QTRY_VERIFY_WITH_TIMEOUT(friends.isRunning(), 10000);
    friends.copyMyLink();
    QTRY_VERIFY_WITH_TIMEOUT(notices.count() >= 1, 10000);
    const QString link = QGuiApplication::clipboard()->text();
    QVERIFY(link.startsWith(QLatin1String("ed3k:friend?")));
    notices.clear();
    friends.add(link, {});   // its own
    QTRY_COMPARE_WITH_TIMEOUT(notices.count(), 1, 10000);
    QCOMPARE(notices.first().first().toString(), FriendsController::tr("This is your own ed3k link."));

    const QString node(32, u'7');
    friends.open(node);
    friends.send(QStringLiteral("anybody there?"));
    QTRY_COMPARE_WITH_TIMEOUT(friends.messages()->count(), 1, 10000);
    QTRY_COMPARE_WITH_TIMEOUT(friends.messages()->get(0).value(QStringLiteral("state")).toInt(), 2, 60000);
    QCOMPARE(friends.current().value(QStringLiteral("editSecs")).toInt(), 900);
    QCOMPARE(friends.messages()->get(0).value(QStringLiteral("changeable")).toBool(), false);

    FriendsController later(m_client);
    later.refresh();
    QTRY_COMPARE_WITH_TIMEOUT(later.chats()->byKey(node).value(QStringLiteral("lastText")).toString(), QStringLiteral("anybody there?"), 10000);
    later.open(node);
    QTRY_COMPARE_WITH_TIMEOUT(later.messages()->count(), 1, 10000);
    friends.clearChat(node);
    QTRY_COMPARE_WITH_TIMEOUT(later.messages()->count(), 0, 10000);
    QVERIFY(later.chats()->byKey(node).isEmpty());
}

void tst_Live::ed3kDownloadsList()
{
    TransfersController transfers(m_client);
    QSignalSpy changed(&transfers, &TransfersController::changed);
    transfers.setActive(true);
    QTRY_VERIFY_WITH_TIMEOUT(transfers.ed3kRunning(), 10000);
    QVERIFY(transfers.error().isEmpty());
}

void tst_Live::ed3kDownloadStreams()
{
    const QString tempDir = qEnvironmentVariable("QDONKEY_TEST_TEMP");
    if (tempDir.isEmpty())
        QSKIP("QDONKEY_TEST_TEMP not set");
    TransfersController transfers(m_client);
    transfers.setActive(true);
    QTRY_VERIFY_WITH_TIMEOUT(transfers.ed3kRunning(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(transfers.downloads()->count() > 0, 10000);

    // unfinished, streamable, with bytes held; running ones first, then most held
    QVariantMap pick;
    for (int i = 0; i < transfers.downloads()->count(); ++i) {
        const QVariantMap row = transfers.downloads()->get(i);
        const double progress = row.value(QStringLiteral("progress")).toDouble();
        logInfo(QStringLiteral("download %1 state %2 %3/%4 rate %5")
                    .arg(row.value(QStringLiteral("name")).toString())
                    .arg(row.value(QStringLiteral("state")).toInt())
                    .arg(row.value(QStringLiteral("done")).toLongLong())
                    .arg(row.value(QStringLiteral("size")).toLongLong())
                    .arg(row.value(QStringLiteral("rate")).toDouble()));
        if (row.value(QStringLiteral("streamId")).toString().isEmpty() || progress <= 0 || progress >= 1)
            continue;
        const auto rank = [](const QVariantMap& r) {
            return std::pair(r.value(QStringLiteral("state")).toInt() == 0,
                             r.value(QStringLiteral("done")).toLongLong());
        };
        if (pick.isEmpty() || rank(row) > rank(pick))
            pick = row;
    }
    if (pick.isEmpty())
        QSKIP("no unfinished ed3k download with bytes held");
    const QString root = pick.value(QStringLiteral("root")).toString();
    const QString name = pick.value(QStringLiteral("name")).toString();
    // a paused one is resumed for the test and paused again after it
    bool running = pick.value(QStringLiteral("state")).toInt() == 0;
    const bool resumed = !running && qEnvironmentVariableIntValue("QDONKEY_TEST_RESUME");
    const auto repause = qScopeGuard([&] {
        if (!resumed)
            return;
        transfers.control(root, TransfersController::Pause);
        QTest::qWait(1000);   // the request out before the controller goes
    });
    if (resumed) {
        transfers.control(root, TransfersController::Resume);
        running = true;
    }

    // StatStream: seekable while unfinished (core pref downloadSeeking)
    QVariantMap stat;
    IpcMessage msg(IpcMsgType::StatStream);
    msg.append(root);
    m_client->request(std::move(msg), [&stat](const IpcMessage& r) {
        stat = CoreClient::data(r).toMap().toVariantMap();
        stat.insert(QStringLiteral("ok"), CoreClient::ok(r));
    });
    QTRY_VERIFY_WITH_TIMEOUT(!stat.isEmpty(), 10000);
    QVERIFY(stat.value(QStringLiteral("ok")).toBool());
    QVERIFY(!stat.value(QStringLiteral("complete")).toBool());
    const qint64 size = stat.value(QStringLiteral("size")).toLongLong();
    QCOMPARE(size, pick.value(QStringLiteral("size")).toLongLong());
    const bool seekable = stat.value(QStringLiteral("seekable")).toBool();
    logInfo(QStringLiteral("streaming %1 (%2 bytes, seekable %3)").arg(name, QString::number(size), seekable ? QStringLiteral("true") : QStringLiteral("false")));

    QFile part(QDir(tempDir).filePath(root.toLower() + QStringLiteral(".ed3k.part")));
    if (!part.exists())
        part.setFileName(QDir(tempDir).filePath(root.toUpper() + QStringLiteral(".ed3k.part")));
    QVERIFY2(part.open(QIODevice::ReadOnly), qPrintable(part.fileName()));

    const QString url = m_proxy->urlFor(root, name);
    // the head: a player's first request
    const qint64 headLen = std::min<qint64>(256 * 1024, size);
    int status = 0;
    QElapsedTimer clock;
    clock.start();
    const QByteArray head = fetchRange(url, 0, headLen - 1, 120000, &status);
    QCOMPARE(status, 206);
    QCOMPARE(head.size(), headLen);
    QVERIFY(part.seek(0));
    QCOMPARE(head, part.read(headLen));
    logInfo(QStringLiteral("head %1 bytes in %2 ms").arg(headLen).arg(clock.elapsed()));

    // a seek into the middle: the core fetches those bytes first (playFrom)
    if (!seekable || !running) {
        logInfo(QStringLiteral("middle seek skipped: not seekable or not running"));
        return;
    }
    const qint64 mid = (size / 2) & ~qint64(0xFFFF);
    const qint64 midLen = std::min<qint64>(64 * 1024, size - mid);
    clock.restart();
    const QByteArray middle = fetchRange(url, mid, mid + midLen - 1, 180000, &status);
    QCOMPARE(status, 206);
    QCOMPARE(middle.size(), midLen);
    QVERIFY(part.seek(mid));
    QCOMPARE(middle, part.read(midLen));
    logInfo(QStringLiteral("middle seek at %1: %2 bytes in %3 ms").arg(mid).arg(midLen).arg(clock.elapsed()));
}

void tst_Live::statsArrive()
{
    StatusController status(m_client);
    QSignalSpy stats(&status, &StatusController::statsChanged);
    QSignalSpy prefs(&status, &StatusController::prefsChanged);
    status.setActive(true);
    QTRY_VERIFY_WITH_TIMEOUT(stats.size() > 0, 10000);
    // prefs load on session start only: trigger like a reconnect would
    emit m_client->sessionStarted();
    QTRY_VERIFY_WITH_TIMEOUT(prefs.size() > 0, 10000);
    QVERIFY(status.capUpKb() > 0);
    QTRY_VERIFY_WITH_TIMEOUT(status.ed3kAvailable(), 10000);
}

void tst_Live::turtleRoundTrip()
{
    StatusController status(m_client);
    QSignalSpy prefs(&status, &StatusController::prefsChanged);
    emit m_client->sessionStarted();
    QTRY_VERIFY_WITH_TIMEOUT(prefs.size() > 0, 10000);
    const bool was = status.altSpeed();
    const auto restore = qScopeGuard([&] { status.setAltSpeed(was); QTest::qWait(300); });
    status.setAltLimits(12, 34);
    // setAltSpeed reloads the prefs: the core's answer, not the local guess
    status.setAltSpeed(true);
    prefs.clear();
    QTRY_VERIFY_WITH_TIMEOUT(prefs.size() >= 1, 10000);
    QVERIFY(status.altSpeed());
    QCOMPARE(status.altUpKb(), 12);
    QCOMPARE(status.altDownKb(), 34);
    // a second client sees it: the state is the core's
    bool on = false;
    bool done = false;
    m_client->request(IpcMessage(IpcMsgType::GetPreferences), [&](const IpcMessage& r) {
        on = CoreClient::data(r).toMap().value(QStringLiteral("altSpeed")).toBool();
        done = true;
    });
    QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
    QVERIFY(on);
    // the pair in force is the turtle pair (down held to the ratio rule at most)
    QCOMPARE(status.inForceUpKb(), 12);
    QVERIFY(status.inForceDownKb() > 0 && status.inForceDownKb() <= 34);
    status.setAltSpeed(false);
    QTRY_VERIFY_WITH_TIMEOUT(!status.altSpeed(), 10000);
    QTRY_COMPARE_WITH_TIMEOUT(status.inForceUpKb(), status.maxUpKb(), 10000);
}

void tst_Live::categoriesAndEd2kList()
{
    TransfersController transfers(m_client);
    emit m_client->sessionStarted();   // categories load per session
    QTRY_VERIFY_WITH_TIMEOUT(transfers.categories()->count() >= 1, 10000);
    QCOMPARE(transfers.categories()->get(0).value(QStringLiteral("index")).toInt(), 0);
    transfers.setView(TransfersController::View::Ed2k);
    transfers.setActive(true);
    QTest::qWait(1500);
    QVERIFY2(transfers.error().isEmpty(), qPrintable(transfers.error()));
    // every eD2K row carries what the page shows
    for (int i = 0; i < transfers.ed2kDownloads()->count(); ++i) {
        const QVariantMap row = transfers.ed2kDownloads()->get(i);
        QCOMPARE(row.value(QStringLiteral("hash")).toString().size(), 32);
        QVERIFY(row.contains(QStringLiteral("progress")));
    }
    // slim rows: what a list shows, no part maps or sources
    {
        bool done = false;
        QCborArray rows;
        IpcMessage slim(IpcMsgType::GetDownloads);
        slim.append(true);
        m_client->request(std::move(slim), [&](const IpcMessage& r) {
            rows = CoreClient::data(r).toArray();
            done = true;
        });
        QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
        for (const QCborValue& v : rows) {
            const QCborMap f = v.toMap();
            QVERIFY(f.contains(QStringLiteral("hash")) && f.contains(QStringLiteral("status")));
            QVERIFY(!f.contains(QStringLiteral("partMap")) && !f.contains(QStringLiteral("gaps")));
        }
        QCOMPARE(rows.size(), transfers.ed2kDownloads()->count());
    }
    // a filter on a category nobody uses empties both lists
    transfers.setCategoryFilter(99);
    QCOMPARE(transfers.downloads()->count(), 0);
    QCOMPARE(transfers.ed2kDownloads()->count(), 0);
    transfers.setCategoryFilter(-1);
}

void tst_Live::portTestRefused()
{
    // the scratch core runs no BitTorrent: refused at once, no website asked
    StatusController status(m_client);
    QSignalSpy done(&status, &StatusController::portTestDone);
    status.testPorts(StatusController::PortBitTorrent);
    QCOMPARE(status.portTesting(), int(StatusController::PortBitTorrent));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 30000);
    QCOMPARE(status.portTesting(), 0);
    if (done.at(0).at(1).toBool())
        QSKIP("BitTorrent runs on this core: the website answered");
    QVERIFY(!done.at(0).at(2).toString().isEmpty());
}

void tst_Live::ipcUPnPRoundTrip()
{
    StatusController status(m_client);
    QSignalSpy prefs(&status, &StatusController::prefsChanged);
    emit m_client->sessionStarted();
    QTRY_VERIFY_WITH_TIMEOUT(prefs.size() > 0, 10000);
    const bool was = status.ipcUPnP();
    // the scratch core listens on loopback: nothing would be mapped
    QVERIFY(!status.ipcListensOut());
    prefs.clear();
    status.setIpcUPnP(!was);
    QTRY_VERIFY_WITH_TIMEOUT(prefs.size() >= 2, 10000);   // local guess, then the core's answer
    QCOMPARE(status.ipcUPnP(), !was);
    status.setIpcUPnP(was);
    QTRY_COMPARE_WITH_TIMEOUT(status.ipcUPnP(), was, 10000);
    QTest::qWait(300);
}

void tst_Live::finishCheckRuns()
{
    // the closed-app look over a live link: both lists, then done, FinishWatch filled
    TransfersController transfers(m_client);
    FinishCheck check(m_client, &transfers);
    bool done = false;
    QElapsedTimer t;
    t.start();
    check.run(20000, [&] { done = true; });
    QTRY_VERIFY_WITH_TIMEOUT(done, 25000);
    QVERIFY2(t.elapsed() < 15000, "the look waited for its timeout");
    QSettings s;
    QString core = m_host + u':' + QString::number(m_port);
    core.replace(u':', u'_');
    QVERIFY(s.contains(QStringLiteral("finish/%1/ed2k").arg(core)));
    QVERIFY(m_client->isConnected());   // in front: the link stays
}

void tst_Live::roomMediaRoundTrip()
{
    {
        bool done = false;
        IpcMessage on(IpcMsgType::SetEd3kConnected);
        on.append(true);
        m_client->request(std::move(on), [&](const IpcMessage&) { done = true; });
        QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
    }
    RoomsController rooms(m_client);
    RoomMediaController media(m_client);
    rooms.setActive(true);
    QSignalSpy joined(&rooms, &RoomsController::joined);
    rooms.createRoom(QStringLiteral("tst_Live media"), {}, 0, QStringLiteral("tester"));
    QTRY_COMPARE_WITH_TIMEOUT(joined.size(), 1, 15000);
    const QString room = joined.at(0).at(0).toString();
    // QDONKEY_TEST_KEEP_ROOM=1: the room stays, to look at it on a phone
    const auto leave = qScopeGuard([&] {
        if (qEnvironmentVariableIntValue("QDONKEY_TEST_KEEP_ROOM") == 0) {
            rooms.leave(room);
            QTest::qWait(300);
        }
    });
    rooms.open(room);
    QTRY_VERIFY_WITH_TIMEOUT(!rooms.current().isEmpty(), 5000);

    constexpr qint64 kMax = 1 << 20;
    rooms.setLimits(room, kMax, 48, 2000, false);
    QTRY_COMPARE_WITH_TIMEOUT(rooms.current().value(QStringLiteral("mediaMax")).toLongLong(), kMax, 10000);
    QCOMPARE(rooms.current().value(QStringLiteral("keepHours")).toInt(), 48);

    QTemporaryDir dir;
    QImage img(64, 48, QImage::Format_RGB32);
    img.fill(QColor(30, 140, 60 + int(QDateTime::currentMSecsSinceEpoch() % 190)));   // new bytes each run
    const QString png = dir.filePath(QStringLiteral("blue.png"));
    QVERIFY(img.save(png));
    QFile f(png);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QByteArray bytes = f.readAll();

    // without `files` a text file is refused before anything is sent
    const QString txt = dir.filePath(QStringLiteral("note.txt"));
    QFile t(txt);
    QVERIFY(t.open(QIODevice::WriteOnly));
    t.write("hello");
    t.close();
    QSignalSpy failed(&media, &RoomMediaController::failed);
    media.send(room, QUrl::fromLocalFile(txt), {}, {}, kMax, false);
    QCOMPARE(failed.size(), 1);

    QSignalSpy sent(&media, &RoomMediaController::sent);
    const int before = rooms.posts()->count();
    media.send(room, QUrl::fromLocalFile(png), QStringLiteral("a blue one"), {}, kMax, false);
    QTRY_COMPARE_WITH_TIMEOUT(sent.size(), 1, 15000);
    QCOMPARE(failed.size(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(rooms.posts()->count() > before, 10000);
    const QVariantMap post = rooms.posts()->get(rooms.posts()->count() - 1);
    QCOMPARE(post.value(QStringLiteral("text")).toString(), QStringLiteral("a blue one"));
    const QVariantMap m = post.value(QStringLiteral("media")).toMap();
    const QString root = m.value(QStringLiteral("root")).toString();
    QCOMPARE(root.size(), 64);
    QCOMPARE(m.value(QStringLiteral("width")).toInt(), 64);
    QCOMPARE(m.value(QStringLiteral("height")).toInt(), 48);
    QCOMPARE(RoomMediaController::kind(m.value(QStringLiteral("type")).toString(), m.value(QStringLiteral("name")).toString()),
             QStringLiteral("image"));

    // the own file is in the core's cache: into the app's, byte for byte
    QSignalSpy loaded(&media, &RoomMediaController::loaded);
    media.load(root, m.value(QStringLiteral("type")).toString());
    QTRY_COMPARE_WITH_TIMEOUT(loaded.size(), 1, 10000);
    QVERIFY2(!media.url(root).isEmpty(), "not loaded");
    QFile cached(QUrl(media.url(root)).toLocalFile());
    QVERIFY(cached.open(QIODevice::ReadOnly));
    QCOMPARE(cached.readAll(), bytes);
}

void tst_Live::tunnelConnects()
{
#ifndef QDONKEY_HAVE_PACKMULE
    QSKIP("built without packmule");
#else
    if (qEnvironmentVariableIntValue("QDONKEY_TEST_TUNNEL") != 1)
        QSKIP("QDONKEY_TEST_TUNNEL=1 not set");
    QVERIFY(m_client->isConnected());
    // the ed3k node runs once ed3k is "connected" (a scratch core has no auto-connect)
    IpcMessage on(IpcMsgType::SetEd3kConnected);
    on.append(true);
    m_client->request(std::move(on));
    // what PhonePairDialog asks for: the tunnel data and a pair secret
    QCborMap id;
    bool done = false;
    QElapsedTimer wait;
    wait.start();
    while (wait.elapsed() < 20000) {
        IpcMessage ask(IpcMsgType::GetIpcIdentity);
        ask.append(false);
        done = false;
        m_client->request(std::move(ask), [&](const IpcMessage& r) {
            id = CoreClient::data(r).toMap();
            done = true;
        });
        QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
        if (id.value(QStringLiteral("tunnel")).toBool())
            break;
        QTest::qWait(500);
    }
    if (!id.value(QStringLiteral("tunnel")).toBool())
        QSKIP("the core has no ed3k tunnel (ed3k off or ipc.tunnel off)");
    IpcMessage ask(IpcMsgType::GetIpcIdentity);
    ask.append(true);
    done = false;
    m_client->request(std::move(ask), [&](const IpcMessage& r) {
        QVERIFY(CoreClient::ok(r));
        id = CoreClient::data(r).toMap();
        done = true;
    });
    QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
    const QString node = id.value(QStringLiteral("nodeId")).toString();
    const QString secret = id.value(QStringLiteral("pairSecret")).toString();
    const qint64 udp = id.value(QStringLiteral("udpPort")).toInteger();
    QCOMPARE(node.size(), 32);
    QCOMPARE(secret.size(), 32);
    QVERIFY(udp > 0);
    // no public endpoints in the link: the LAN way (host:udpPort) only
    const QString host = qEnvironmentVariable("QDONKEY_TEST_TUNNEL_HOST", m_host);
    const QString link = QStringLiteral("qdonkey://pair?h=%1&p=%2&t=%3&n=%4&ps=%5&u=%6")
                             .arg(host).arg(m_port).arg(QString::fromLatin1(QUrl::toPercentEncoding(m_token)), node, secret)
                             .arg(udp);
    const auto pair = PairLink::parse(link);
    QVERIFY(pair && pair->nodeId == node && pair->pairSecret == secret && pair->udpPort == udp);

    // connects() paired this phone on the LAN already (RegisterTunnelPeer): undo that, so the
    // proof is what pairs it now
    const QString mine = QString::fromLatin1(LeafNode::instance().nodeId().toHex());
    done = false;
    m_client->request([&] {
        IpcMessage rm(IpcMsgType::RemoveTunnelPeer);
        rm.append(mine);
        return rm;
    }(), [&](const IpcMessage&) { done = true; });
    QTRY_VERIFY_WITH_TIMEOUT(done, 10000);

    // a second client, tunnel only: pairs with the proof
    auto* phone = new CoreClient(m_profiles, this);
    phone->setTunnelOnly(true);
    QElapsedTimer t;
    t.start();
    QVERIFY(phone->connectPairLink(link));
    QTRY_VERIFY_WITH_TIMEOUT(phone->isConnected(), 60000);
    QVERIFY(phone->viaTunnel());
    logInfo(QStringLiteral("tunnel: connected and paired in %1 ms").arg(t.elapsed()));
    // the core lists this phone now; the profile says paired
    QStringList peers;
    done = false;
    phone->request(IpcMessage(IpcMsgType::GetTunnelPeers), [&](const IpcMessage& r) {
        for (const QCborValue& v : CoreClient::data(r).toArray())
            peers << v.toMap().value(QStringLiteral("nodeId")).toString();
        done = true;
    });
    QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
    QVERIFY2(peers.contains(mine), qPrintable(peers.join(u',')));
    QTRY_VERIFY_WITH_TIMEOUT(m_profiles->find(host, uint16_t(m_port))->tunnelPaired, 10000);
    QVERIFY(m_profiles->find(host, uint16_t(m_port))->pairSecret.isEmpty());

    // a stats request through the tunnel
    done = false;
    phone->request(IpcMessage(IpcMsgType::GetStats), [&](const IpcMessage& r) {
        QVERIFY(CoreClient::ok(r));
        done = true;
    });
    QTRY_VERIFY_WITH_TIMEOUT(done, 10000);

    // again as a paired phone: no proof, no secret
    phone->disconnectFromCore();
    t.restart();
    phone->connectProfile(m_profiles->lastIndex());
    QTRY_VERIFY_WITH_TIMEOUT(phone->isConnected(), 60000);
    QVERIFY(phone->viaTunnel());
    logInfo(QStringLiteral("tunnel: connected again as a paired phone in %1 ms").arg(t.elapsed()));

    // home IP and relays changed while away: stale endpoints, no relays, no LAN port. Only the
    // look by key (friend.md: the core keeps a sealed record for this phone) finds it.
    QTRY_VERIFY_WITH_TIMEOUT(!m_profiles->find(host, uint16_t(m_port))->friendLink.isEmpty(), 10000);
    const CoreProfile good = *m_profiles->find(host, uint16_t(m_port));
    if (good.seeds.isEmpty() && good.relays.isEmpty()) {
        logWarning(QStringLiteral("tunnel: the core has no Kad contacts, look by key not tested"));
    } else {
        CoreProfile stale = good;
        stale.endpoints = {QStringLiteral("192.0.2.1:4662")};   // TEST-NET: never answers
        stale.relays.clear();
        stale.udpPort = 0;
        m_profiles->setTunnel(stale);
        phone->disconnectFromCore();
        // as after an app restart: no ed3k connection to the core held
        LeafNode::instance().stop();
        t.restart();
        phone->connectProfile(m_profiles->lastIndex());
        QTRY_VERIFY_WITH_TIMEOUT(phone->isConnected(), 180000);
        QVERIFY(phone->viaTunnel());
        logInfo(QStringLiteral("tunnel: core found by its key and connected in %1 ms").arg(t.elapsed()));
        // the address found went into the profile; the login refreshed the rest
        QTRY_VERIFY_WITH_TIMEOUT(m_profiles->find(host, uint16_t(m_port))->udpPort == good.udpPort, 10000);
    }

    // unpaired by the core: the tunnel closes and stays refused
    done = false;
    m_client->request([&] {
        IpcMessage rm(IpcMsgType::RemoveTunnelPeer);
        rm.append(mine);
        return rm;
    }(), [&](const IpcMessage& r) {
        QVERIFY(CoreClient::ok(r));
        done = true;
    });
    QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!phone->isConnected(), 30000);
    phone->disconnectFromCore();
    delete phone;
#endif
}

// The pair code of the desktop names no address: the phone finds the core in Kad by the open friend
// link. The core needs the public ed3k network. QDONKEY_TEST_LAN=1: its private addresses too.
void tst_Live::pairsWithoutAddress()
{
#ifndef QDONKEY_HAVE_PACKMULE
    QSKIP("built without packmule");
#else
    if (qEnvironmentVariableIntValue("QDONKEY_TEST_TUNNEL") != 1)
        QSKIP("QDONKEY_TEST_TUNNEL=1 not set");
    QVERIFY(m_client->isConnected());
    IpcMessage on(IpcMsgType::SetEd3kConnected);
    on.append(true);
    m_client->request(std::move(on));
    const auto call = [this](IpcMessage msg) {
        QCborMap out;
        bool done = false;
        m_client->request(std::move(msg), [&](const IpcMessage& r) {
            out = CoreClient::data(r).toMap();
            done = true;
        });
        (void)QTest::qWaitFor([&] { return done; }, 10000);
        return out;
    };
    const QString mine = QString::fromLatin1(LeafNode::instance().nodeId().toHex());
    IpcMessage rm(IpcMsgType::RemoveTunnelPeer);
    rm.append(mine);
    call(std::move(rm));
    QCborMap id;
    QElapsedTimer t;
    t.start();
    // seeds and an address or relay to tell: only then the core can be found
    while (t.elapsed() < 180000) {
        id = call(IpcMessage(IpcMsgType::GetIpcIdentity));
        if (!id.value(QStringLiteral("seeds")).toArray().isEmpty()
            && (!id.value(QStringLiteral("endpoints")).toArray().isEmpty() || !id.value(QStringLiteral("relays")).toArray().isEmpty()))
            break;
        QTest::qWait(1000);
    }
    logInfo(QStringLiteral("no address: core on ed3k after %1 ms").arg(t.elapsed()));
    IpcMessage ask(IpcMsgType::GetIpcIdentity);
    ask.append(true);
    id = call(std::move(ask));
    const QString node = id.value(QStringLiteral("nodeId")).toString();
    const QString open = id.value(QStringLiteral("pairLink")).toString();
    QVERIFY(!open.isEmpty());
    const auto list = [&id](const QString& key) {
        QStringList out;
        for (const QCborValue& v : id.value(key).toArray())
            out << v.toString();
        return QString::fromLatin1(QUrl::toPercentEncoding(out.join(u',')));
    };
    QString link = QStringLiteral("qdonkey://pair?n=") + node + QStringLiteral("&ps=")
        + id.value(QStringLiteral("pairSecret")).toString() + QStringLiteral("&f=")
        + QString::fromLatin1(QUrl::toPercentEncoding(open)) + QStringLiteral("&s=") + list(QStringLiteral("seeds"))
        + QStringLiteral("&t=") + QString::fromLatin1(QUrl::toPercentEncoding(m_token));
    if (qEnvironmentVariableIntValue("QDONKEY_TEST_LAN") == 1)
        link += QStringLiteral("&l=") + list(QStringLiteral("lan"));

    LeafNode::instance().stop();   // a phone that knows nothing yet
    QSettings().clear();
    CoreProfiles profiles;
    CoreClient phone(&profiles);
    t.restart();
    QVERIFY(phone.connectPairLink(link));
    QTRY_VERIFY_WITH_TIMEOUT(phone.isConnected(), 240000);
    QVERIFY(phone.viaTunnel());
    logInfo(QStringLiteral("no address: paired and connected in %1 ms").arg(t.elapsed()));
    QTRY_VERIFY_WITH_TIMEOUT(profiles.savedNode(node) && profiles.savedNode(node)->tunnelPaired, 10000);
    // the open link is taken back with the last pair secret; the phone holds the plain one now
    QTRY_VERIFY_WITH_TIMEOUT(profiles.savedNode(node)->friendLink != open, 10000);
    phone.disconnectFromCore();
    IpcMessage gone(IpcMsgType::RemoveTunnelPeer);
    gone.append(QString::fromLatin1(LeafNode::instance().nodeId().toHex()));   // new since the clear above
    call(std::move(gone));
#endif
}

void tst_Live::deviceLink()
{
    const QString where = qEnvironmentVariable("QDONKEY_TEST_DEVICE_LINK");
    if (where.isEmpty())
        QSKIP("QDONKEY_TEST_DEVICE_LINK=host[:port] not set");
    QVERIFY(m_client->isConnected());
    IpcMessage on(IpcMsgType::SetEd3kConnected);
    on.append(true);
    m_client->request(std::move(on));
    QCborMap id;
    QElapsedTimer wait;
    wait.start();
    while (wait.elapsed() < 20000 && id.value(QStringLiteral("pairSecret")).toString().isEmpty()) {
        bool done = false;
        IpcMessage ask(IpcMsgType::GetIpcIdentity);
        ask.append(true);
        m_client->request(std::move(ask), [&](const IpcMessage& r) {
            id = CoreClient::data(r).toMap();
            done = true;
        });
        QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
        if (id.value(QStringLiteral("pairSecret")).toString().isEmpty())
            QTest::qWait(500);
    }
    if (id.value(QStringLiteral("pairSecret")).toString().isEmpty())
        QSKIP("the core has no ed3k tunnel");
    const QStringList hp = where.split(u':');
    const QString port = hp.size() > 1 ? hp.at(1) : QString::number(m_port);
    QStringList eps;
    for (const QCborValue& v : id.value(QStringLiteral("endpoints")).toArray())
        eps << v.toString();
    QString link = QStringLiteral("qdonkey://pair?h=%1&p=%2&t=%3&n=%4&ps=%5&u=%6")
                       .arg(hp.first(), port, QString::fromLatin1(QUrl::toPercentEncoding(m_token)),
                            id.value(QStringLiteral("nodeId")).toString(), id.value(QStringLiteral("pairSecret")).toString())
                       .arg(id.value(QStringLiteral("udpPort")).toInteger());
    if (!eps.isEmpty())
        link += QStringLiteral("&e=") + QString::fromLatin1(QUrl::toPercentEncoding(eps.join(u',')));
    // a test aid: the link is a credential of a scratch core only
    std::fprintf(stdout, "PAIR LINK: %s\n", qPrintable(link));
    std::fflush(stdout);
}

void tst_Live::cleanupTestCase()
{
    if (m_client)
        m_client->disconnectFromCore();
    QSettings().clear();   // the core's token is in there
}

QString tst_Live::idOf(const QString& name) const
{
    for (int i = 0; i < m_shared->files()->count(); ++i) {
        const QVariantMap row = m_shared->files()->get(i);
        if (row.value(QStringLiteral("fileName")).toString() == name)
            return row.value(QStringLiteral("hash")).toString();
    }
    return {};
}

QByteArray tst_Live::fetchRange(const QString& url, qint64 from, qint64 to, int timeoutMs, int* status) const
{
    QNetworkAccessManager nam;
    QNetworkRequest req{QUrl(url)};
    req.setRawHeader("Range", "bytes=" + QByteArray::number(from) + '-' + QByteArray::number(to));
    req.setTransferTimeout(timeoutMs);
    QNetworkReply* reply = nam.get(req);
    QElapsedTimer clock;
    clock.start();
    while (!reply->isFinished() && clock.elapsed() < timeoutMs)
        QTest::qWait(50);
    *status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray data = reply->readAll();
    reply->deleteLater();
    return data;
}

QTEST_MAIN(tst_Live)
#include "tst_Live.moc"
