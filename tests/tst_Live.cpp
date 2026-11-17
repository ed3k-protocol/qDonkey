/// @file tst_Live.cpp
/// @brief The backend against a running core: connect, shared files, stream proxy with Range,
///        text loading, rooms post + push, ed3k downloads, stats. Skipped unless
///        QDONKEY_TEST_CORE=host:port:token is set; QDONKEY_TEST_SHARED=<dir> names the core's
///        shared folder holding clip.mp4 and readme.nfo (byte compare).

#include "controllers/RoomsController.h"
#include "controllers/SearchController.h"
#include "controllers/SharedController.h"
#include "controllers/StatusController.h"
#include "controllers/TransfersController.h"
#include "core/CoreClient.h"
#include "core/CoreProfiles.h"
#include "models/RowModel.h"
#include "stream/FileOpener.h"
#include "stream/StreamProxy.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

using namespace qdonkey;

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
    void ed3kDownloadsList();
    void statsArrive();
    void cleanupTestCase();

private:
    QString idOf(const QString& name) const;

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
    QStandardPaths::setTestModeEnabled(true);   // profiles into a test QSettings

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
}

void tst_Live::ed3kDownloadsList()
{
    TransfersController transfers(m_client);
    QSignalSpy changed(&transfers, &TransfersController::changed);
    transfers.setActive(true);
    QTRY_VERIFY_WITH_TIMEOUT(transfers.ed3kRunning(), 10000);
    QVERIFY(transfers.error().isEmpty());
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

void tst_Live::cleanupTestCase()
{
    if (m_client)
        m_client->disconnectFromCore();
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

QTEST_MAIN(tst_Live)
#include "tst_Live.moc"
