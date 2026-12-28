/// @file tst_StreamProxy.cpp
/// @brief The player's HTTP proxy at a missing part: the connection held up there is closed for
///        a seek, one that gets its bytes is left alone.

#include "FakeCore.h"

#include "core/CoreClient.h"
#include "core/CoreProfiles.h"
#include "stream/StreamProxy.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSettings>
#include <QStandardPaths>
#include <QTest>

#include <memory>

using namespace qdonkey;

class tst_StreamProxy : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_StreamProxy"));
        QSettings().clear();
    }

    void seekClosesWhatIsHeldUp()
    {
        FakeCore core;
        core.setFile(QByteArray(1000, 'x'), 300);
        CoreProfiles profiles{nullptr};
        CoreClient client(&profiles);
        StreamProxy proxy(&client);
        client.connectTo(QStringLiteral("127.0.0.1"), core.port(), QStringLiteral("t"));
        QTRY_VERIFY(client.isConnected());

        QNetworkAccessManager net;
        const auto get = [&](const QByteArray& range) {
            QNetworkRequest req(QUrl(proxy.urlFor(QString(32, u'a'), QStringLiteral("a.mkv"))));
            req.setRawHeader("Range", range);
            return std::unique_ptr<QNetworkReply>(net.get(req));
        };
        QVERIFY(!proxy.dropWaiting());
        const auto held = get("bytes=0-");
        QTRY_COMPARE(held->bytesAvailable(), 300);
        QVERIFY(!proxy.dropWaiting());   // bytes came just now
        QVERIFY(!held->isFinished());
        QTRY_VERIFY(proxy.dropWaiting());
        QTRY_VERIFY(held->isFinished());
        QVERIFY(held->error() != QNetworkReply::NoError);
        QVERIFY(!proxy.dropWaiting());

        // each connection is a player of its own to the core, the later one the higher
        const qint64 first = core.lastPlayer();
        QVERIFY(first > 0);
        const auto whole = get("bytes=100-199");
        QTRY_VERIFY(whole->isFinished());
        QCOMPARE(whole->readAll(), QByteArray(100, 'x'));
        QVERIFY(core.lastPlayer() > first);
    }
};

QTEST_MAIN(tst_StreamProxy)
#include "tst_StreamProxy.moc"
