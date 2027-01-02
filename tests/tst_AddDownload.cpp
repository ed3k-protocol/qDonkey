/// @file tst_AddDownload.cpp
/// @brief The + of the Transfers page: links and files reach the core as the right request.

#include "FakeCore.h"

#include "controllers/DownloadAdder.h"
#include "controllers/TransfersController.h"
#include "core/CoreClient.h"
#include "core/CoreProfiles.h"

#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace qdonkey;
using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {
const QString kHash = QStringLiteral("0123456789abcdef0123456789abcdef");
const QString kBt = QStringLiteral("0123456789abcdef0123456789abcdef01234567");
}

class tst_AddDownload : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_AddDownload"));
    }
    void init()
    {
        QSettings().clear();
        m_core = std::make_unique<FakeCore>();
        m_client = std::make_unique<CoreClient>(&m_profiles);
        m_transfers = std::make_unique<TransfersController>(m_client.get());
        m_notice = std::make_unique<QSignalSpy>(m_transfers.get(), &TransfersController::notice);
        m_client->connectTo(QStringLiteral("127.0.0.1"), m_core->port(), QString());
        QTRY_VERIFY(m_client->isConnected());
    }
    void cleanup()
    {
        m_notice.reset();
        m_transfers.reset();
        m_client.reset();
        m_core.reset();
    }

    void linksAreSplit()
    {
        const QString ed2k = QStringLiteral("ed2k://|file|My File.bin|5|%1|/").arg(kHash);
        const QString magnet = QStringLiteral("magnet:?xt=urn:btih:%1&xs=ed2k://|file|a|1|%2|/").arg(kBt, kHash);
        QCOMPARE(DownloadAdder::splitLinks(u' ' + ed2k + u'\n' + magnet + QChar(QChar::LineSeparator) + QStringLiteral("ed3k:file?b3=x ") + ed2k),
                 (QStringList{ed2k, magnet, QStringLiteral("ed3k:file?b3=x")}));
        QVERIFY(DownloadAdder::splitLinks(QStringLiteral(" \n ")).isEmpty());
    }

    void linkRequests_data()
    {
        QTest::addColumn<QString>("link");
        QTest::addColumn<int>("type");     // 0: refused
        QTest::addColumn<int>("field");
        QTest::addColumn<QString>("value");
        const QString ed3k = QStringLiteral("ed3k:file?b3=x&xl=5");
        const QString set = QStringLiteral("ed3k:file?b3=x&bt=") + kBt;
        const QString ed2k = QStringLiteral("ed2k://|file|a b.bin|5|%1|/").arg(kHash);
        const QString magnet = QStringLiteral("magnet:?xt=urn:btih:%1&dn=a").arg(kBt);
        const QString v2 = QStringLiteral("MAGNET:?xt.1=urn%3Abtmh%3A1220") + kBt;
        const QString ed2kMagnet = QStringLiteral("magnet:?xt=urn:ed2k:%1&xl=5&dn=a%20b.bin").arg(kHash);
        QTest::newRow("ed3k") << ed3k << int(IpcMsgType::AddEd3kDownloadLink) << 0 << ed3k;
        QTest::newRow("torrent set") << set << int(IpcMsgType::AddMagnet) << 0 << set;
        QTest::newRow("ed2k") << ed2k << int(IpcMsgType::DownloadSearchFile) << 3 << ed2k;
        QTest::newRow("magnet") << magnet << int(IpcMsgType::AddMagnet) << 0 << magnet;
        QTest::newRow("magnet v2") << v2 << int(IpcMsgType::AddMagnet) << 0 << v2;
        QTest::newRow("ed2k magnet hash") << ed2kMagnet << int(IpcMsgType::DownloadSearchFile) << 0 << kHash;
        QTest::newRow("ed2k magnet name") << ed2kMagnet << int(IpcMsgType::DownloadSearchFile) << 1 << QStringLiteral("a b.bin");
        QTest::newRow("ed2k magnet, no size") << QStringLiteral("magnet:?xt=urn:ed2k:") + kHash << 0 << 0 << QString();
        QTest::newRow("magnet without hash") << QStringLiteral("magnet:?dn=a") << 0 << 0 << QString();
        QTest::newRow("web") << QStringLiteral("https://example.org/") << 0 << 0 << QString();
    }
    void linkRequests()
    {
        QFETCH(QString, link);
        QFETCH(int, type);
        QFETCH(int, field);
        QFETCH(QString, value);
        const auto msg = DownloadAdder::linkRequest(link, 3);
        QCOMPARE(msg ? int(msg->type()) : 0, type);
        if (!msg)
            return;
        QCOMPARE(msg->fieldString(field), value);
        const int category = msg->type() == IpcMsgType::AddMagnet ? 6 : msg->type() == IpcMsgType::DownloadSearchFile ? 4 : 1;
        QCOMPARE(msg->fieldInt(category), 3);
    }

    void fileKinds()
    {
        QCOMPARE(DownloadAdder::fileKind(QStringLiteral("a.TORRENT"), {}), QStringLiteral("torrent"));
        QCOMPARE(DownloadAdder::fileKind(QStringLiteral("a.dlc"), {}), QStringLiteral("dlc"));
        QCOMPARE(DownloadAdder::fileKind(QStringLiteral("document"), "d4:infod4:name1:aee"), QStringLiteral("torrent"));
        QCOMPARE(DownloadAdder::fileKind(QStringLiteral("document"), "<?xml?><nzb>"), QStringLiteral("nzb"));
        QCOMPARE(DownloadAdder::fileKind(QStringLiteral("a.txt"), "hello"), QString());
    }

    void addedLinksAreTold()
    {
        m_core->setAnswer(IpcMsgType::AddMagnet, true, QCborMap{{QStringLiteral("outcome"), 0}});
        QVERIFY(!m_transfers->allNetworks());
        m_transfers->addLink(QStringLiteral("magnet:?xt=urn:btih:") + kBt);
        QTRY_COMPARE(m_notice->size(), 1);
        QVERIFY(m_transfers->allNetworks());   // else the torrent would not show

        // BitTorrent off: the core's words
        m_core->setAnswer(IpcMsgType::AddMagnet, true, QCborMap{{QStringLiteral("outcome"), 3}, {QStringLiteral("message"), QStringLiteral("off")}});
        m_transfers->addLink(QStringLiteral("magnet:?xt=urn:btih:") + kBt);
        QTRY_COMPARE(m_notice->size(), 2);
        QCOMPARE(m_notice->at(1).at(0).toString(), QStringLiteral("off"));

        // several: one message; eD2K refuses with a plain no
        m_core->setAnswer(IpcMsgType::DownloadSearchFile, false, {});
        m_transfers->addLink(QStringLiteral("ed3k:file?b3=x ed2k://|file|a|1|%1|/").arg(kHash));
        QTRY_COMPARE(m_notice->size(), 3);
        QVERIFY(m_notice->at(2).at(0).toString().startsWith(QStringLiteral("1 of 2")));
    }

    void roomLinksGoElsewhere()
    {
        QSignalSpy other(m_transfers.get(), &TransfersController::otherLink);
        m_transfers->addLink(QStringLiteral("ed3k:room?key=x"));
        QCOMPARE(other.size(), 1);
        QVERIFY(m_core->requests(IpcMsgType::AddEd3kDownloadLink).isEmpty());
    }

    void files()
    {
        QTemporaryDir dir;
        const auto write = [&dir](const QString& name, const QByteArray& data) {
            QFile f(dir.filePath(name));
            return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() ? QUrl::fromLocalFile(f.fileName()) : QUrl();
        };
        m_core->setAnswer(IpcMsgType::AddTorrentFile, true, QCborMap{{QStringLiteral("outcome"), 0}});
        m_transfers->addFile(write(QStringLiteral("a.torrent"), "d4:infodee"));
        QTRY_COMPARE(m_notice->size(), 1);
        const auto torrents = m_core->requests(IpcMsgType::AddTorrentFile);
        QCOMPARE(torrents.size(), 1);
        QCOMPARE(torrents.first().field(0).toByteArray(), QByteArray("d4:infodee"));

        // a DLC: the core adds the links
        m_core->setAnswer(IpcMsgType::OpenHosterContainer, true, QCborMap{{QStringLiteral("added"), 2}});
        m_transfers->addFile(write(QStringLiteral("a.dlc"), "abc"));
        QTRY_COMPARE(m_notice->size(), 3);   // reading, then added
        const auto containers = m_core->requests(IpcMsgType::OpenHosterContainer);
        QCOMPARE(containers.size(), 1);
        QCOMPARE(containers.first().fieldString(0), QStringLiteral("a.dlc"));
        QVERIFY(containers.first().fieldBool(3));
        QVERIFY(m_notice->last().at(0).toString().contains(u'2'));

        // a core before `add` answers a token: not told as added
        m_core->setAnswer(IpcMsgType::OpenHosterContainer, true, QCborMap{{QStringLiteral("token"), 1}});
        m_transfers->addFile(write(QStringLiteral("a.dlc"), "abc"));
        QTRY_COMPARE(m_notice->size(), 5);
        QVERIFY(m_notice->last().at(0).toString().contains(QStringLiteral("update")));

        m_transfers->addFile(write(QStringLiteral("a.txt"), "hello"));
        QCOMPARE(m_notice->size(), 6);
    }

    void otherAppsLinks()
    {
        QSignalSpy links(m_client.get(), &CoreClient::externalLink), files(m_client.get(), &CoreClient::externalFile);
        const QString ed2k = QStringLiteral("ed2k://|file|a & b.bin|5|%1|/").arg(kHash);
        m_client->openUrl(QUrl(QStringLiteral("qdonkey://add?link=") + QString::fromLatin1(QUrl::toPercentEncoding(ed2k))));
        QCOMPARE(links.size(), 1);
        QCOMPARE(links.at(0).at(0).toString(), ed2k);
        // as browsers send it: encoded once already, kept so
        const QString encoded = QStringLiteral("ed2k://%7Cfile%7Ca%20b.bin%7C5%7C") + kHash + QStringLiteral("%7C/");
        m_client->openUrl(QUrl(QStringLiteral("qdonkey://add?link=") + QString::fromLatin1(QUrl::toPercentEncoding(encoded))));
        QCOMPARE(links.at(1).at(0).toString(), encoded);
        const QString magnet = QStringLiteral("magnet:?xt=urn:btih:%1&dn=a%20b&tr=udp%3A%2F%2Fx%3A1").arg(kBt);
        m_client->openUrl(QUrl(magnet));
        QCOMPARE(links.at(2).at(0).toString(), magnet);
        m_client->openUrl(QUrl(QStringLiteral("qdonkey://add?link=https%3A%2F%2Fexample.org")));
        QCOMPARE(links.size(), 3);

        m_client->openUrl(QUrl(QStringLiteral("content://downloads/1")));
        m_client->openUrl(QUrl::fromLocalFile(QStringLiteral("/x/a.torrent")));
        QCOMPARE(files.size(), 2);
        QVERIFY(m_client->isConnected());   // none of them is a pair link
    }

    void waitForTheCore()
    {
        QTemporaryDir dir;
        QFile f(dir.filePath(QStringLiteral("a.torrent")));
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write("d4:infodee") > 0);
        f.close();
        m_core->setAnswer(IpcMsgType::AddMagnet, true, QCborMap{{QStringLiteral("outcome"), 0}});
        m_core->setAnswer(IpcMsgType::AddTorrentFile, true, QCborMap{{QStringLiteral("outcome"), 0}});
        m_client->disconnectFromCore();
        QVERIFY(!m_client->isConnected());
        m_transfers->addLink(QStringLiteral("magnet:?xt=urn:btih:") + kBt);
        m_transfers->addFile(QUrl::fromLocalFile(f.fileName()));
        QCOMPARE(m_notice->size(), 2);
        m_transfers->addLink(QStringLiteral("magnet:?dn=a"));   // wrong: told now
        QCOMPARE(m_notice->size(), 3);
        QVERIFY(m_notice->at(2).at(0) != m_notice->at(0).at(0));

        m_client->connectTo(QStringLiteral("127.0.0.1"), m_core->port(), QString());
        QTRY_COMPARE(m_core->requests(IpcMsgType::AddMagnet).size(), 1);
        QTRY_COMPARE(m_core->requests(IpcMsgType::AddTorrentFile).size(), 1);
        QTRY_COMPARE(m_notice->size(), 5);
    }

private:
    CoreProfiles m_profiles{nullptr};
    std::unique_ptr<FakeCore> m_core;
    std::unique_ptr<CoreClient> m_client;
    std::unique_ptr<TransfersController> m_transfers;
    std::unique_ptr<QSignalSpy> m_notice;
};

QTEST_GUILESS_MAIN(tst_AddDownload)
#include "tst_AddDownload.moc"
