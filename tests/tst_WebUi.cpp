/// @file tst_WebUi.cpp
/// @brief The Web UI button: the address that proves to be the core opens, all else says why not.
///        And a core too old for this app: refused at login.

#include "FakeCore.h"

#include "controllers/WebUiController.h"
#include "core/CoreClient.h"
#include "core/CoreProfiles.h"

#include <QElapsedTimer>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QUrl>
#include <QUrlQuery>

#include <memory>

using namespace qdonkey;

namespace {

constexpr char kSecret[] = "5ec7e7";

/// GET /ui/hello of a core with @p secret
class FakeWeb : public QTcpServer {
public:
    explicit FakeWeb(QByteArray secret)
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this, secret = std::move(secret)] {
            QTcpSocket* s = nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, this, [this, s, secret] {
                const QByteArray head = s->readAll();
                asked += head;
                const QUrl url(QString::fromLatin1(head.split(' ').value(1)));
                const QByteArray body = WebUiController::proof(secret, QUrlQuery(url).queryItemValue(QStringLiteral("n")).toLatin1());
                s->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                s->disconnectFromHost();
            });
        });
    }
    QByteArray asked;
};

} // namespace

class tst_WebUi : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_WebUi"));
        QSettings().clear();
    }
    void init()
    {
        m_core = std::make_unique<FakeCore>();
        m_client = std::make_unique<CoreClient>(&m_profiles);
        m_web = std::make_unique<WebUiController>(m_client.get());
        m_ready = std::make_unique<QSignalSpy>(m_web.get(), &WebUiController::ready);
        m_failed = std::make_unique<QSignalSpy>(m_web.get(), &WebUiController::failed);
        m_client->connectTo(QStringLiteral("127.0.0.1"), m_core->port(), QString());
        QTRY_VERIFY(m_client->isConnected());
    }
    void cleanup()
    {
        m_ready.reset();
        m_failed.reset();
        m_web.reset();
        m_client.reset();
        m_core.reset();
    }
    void cleanupTestCase() { QSettings().clear(); }

    void opensTheCore()
    {
        FakeWeb web(kSecret);
        tell(web.serverPort());
        m_web->open();
        QVERIFY(m_web->checking());
        QTRY_COMPARE(m_ready->size(), 1);
        QVERIFY(!m_web->checking());
        QCOMPARE(m_ready->at(0).at(0).toUrl(),
                 QUrl(QStringLiteral("http://127.0.0.1:%1/?ticket=abc.5ec7e7").arg(web.serverPort())));
        QVERIFY(!web.asked.contains(kSecret));   // only its proof
        QCOMPARE(m_failed->size(), 0);
    }

    // somebody else's server at that address: no sign-in for it, and the port in the advice
    void notTheCore()
    {
        FakeWeb other("0000");
        tell(other.serverPort());
        QElapsedTimer t;
        t.start();
        m_web->open();
        QTRY_COMPARE_WITH_TIMEOUT(m_failed->size(), 1, 7000);
        QVERIFY2(t.elapsed() > 4500 && t.elapsed() < 6000, qPrintable(QString::number(t.elapsed())));
        QVERIFY(!m_web->checking());
        QCOMPARE(m_ready->size(), 0);
        QVERIFY(!other.asked.contains(kSecret));
        QVERIFY(m_failed->at(0).at(0).toString().contains(QString::number(other.serverPort())));
    }

    void switchedOff()
    {
        m_core->setWeb({{QStringLiteral("enabled"), false}, {QStringLiteral("port"), 4711}});
        m_web->open();
        QTRY_COMPARE(m_failed->size(), 1);
        QVERIFY(!m_web->checking());
    }

    void coreTooOld_data()
    {
        QTest::addColumn<QString>("version");
        QTest::addColumn<bool>("ok");
        const QString min = QString::fromLatin1(CoreClient::kMinCoreVersion);
        QTest::newRow("minimum") << min << true;
        QTest::newRow("newer") << QStringLiteral("99.0") << true;
        QTest::newRow("newer by number, not by text") << min + QStringLiteral("0") << true;
        QTest::newRow("suffix") << min + QStringLiteral("-beta") << true;
        QTest::newRow("older") << QStringLiteral("0.8.3") << false;
        QTest::newRow("does not tell") << QString() << false;
    }
    void coreTooOld()
    {
        QFETCH(QString, version);
        QFETCH(bool, ok);
        FakeCore core;
        core.setVersion(version);
        CoreClient client(&m_profiles);
        client.connectTo(QStringLiteral("127.0.0.1"), core.port(), QString());
        QTRY_COMPARE(client.state(), ok ? CoreClient::State::Connected : CoreClient::State::CoreTooOld);
        if (ok)
            return;
        QVERIFY(!client.isConnected());
        QVERIFY(client.stateText().contains(QLatin1StringView(CoreClient::kMinCoreVersion)));
        QTest::qWait(1500);   // no reconnect
        QCOMPARE(client.state(), CoreClient::State::CoreTooOld);
        // updated, and connected again
        core.setVersion(QString::fromLatin1(CoreClient::kMinCoreVersion));
        client.connectTo(QStringLiteral("127.0.0.1"), core.port(), QString());
        QTRY_VERIFY(client.isConnected());
    }

    void hostList()
    {
        QCOMPARE(WebUiController::hosts(QStringLiteral("ed3k-") + QString(32, u'a'), {QStringLiteral("192.168.1.2"), QStringLiteral("2001:db8::1")}),
                 (QStringList{QStringLiteral("192.168.1.2"), QStringLiteral("[2001:db8::1]")}));
        QCOMPARE(WebUiController::hosts(QStringLiteral("192.168.1.2"), {QStringLiteral("192.168.1.2")}),
                 QStringList{QStringLiteral("192.168.1.2")});
    }

private:
    void tell(int port)
    {
        m_core->setWeb({{QStringLiteral("enabled"), true}, {QStringLiteral("port"), port}, {QStringLiteral("https"), false},
                        {QStringLiteral("hosts"), QCborArray{QStringLiteral("127.0.0.1")}},
                        {QStringLiteral("id"), QStringLiteral("abc")}, {QStringLiteral("secret"), QString::fromLatin1(kSecret)}});
    }

    CoreProfiles m_profiles{nullptr};
    std::unique_ptr<FakeCore> m_core;
    std::unique_ptr<CoreClient> m_client;
    std::unique_ptr<WebUiController> m_web;
    std::unique_ptr<QSignalSpy> m_ready;
    std::unique_ptr<QSignalSpy> m_failed;
};

QTEST_MAIN(tst_WebUi)
#include "tst_WebUi.moc"
