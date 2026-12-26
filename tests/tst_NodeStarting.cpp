/// @file tst_NodeStarting.cpp
/// @brief Lists of a core whose ed3k node still starts: loading, not "empty" or "node off".

#include "controllers/FriendsController.h"
#include "controllers/RoomsController.h"
#include "controllers/StatusController.h"
#include "controllers/TransfersController.h"
#include "core/CoreClient.h"
#include "core/CoreProfiles.h"
#include "models/RowModel.h"

#include "IpcConnection.h"
#include "IpcProtocol.h"

#include <QCborArray>
#include <QCborMap>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

#include <memory>

using namespace qdonkey;
using eMule::Ipc::IpcConnection;
using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

/// answers the lists as a core does, all of them empty
class FakeCore : public QObject {
public:
    FakeCore()
    {
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            m_conn = new IpcConnection(m_server.nextPendingConnection(), this);
            connect(m_conn, &IpcConnection::messageReceived, this, &FakeCore::answer);
        });
        m_server.listen(QHostAddress::LocalHost);
    }

    [[nodiscard]] int port() const { return m_server.serverPort(); }
    void set(bool running, bool starting)
    {
        m_state = {{QStringLiteral("running"), running}, {QStringLiteral("starting"), starting}};
    }
    void setOld() { m_state = {{QStringLiteral("running"), false}}; }
    void pushStatus()
    {
        IpcMessage msg(IpcMsgType::PushEd3kStatus, 0);
        msg.append(m_state);
        m_conn->sendMessage(msg);
    }

private:
    void answer(const IpcMessage& msg)
    {
        if (msg.type() == IpcMsgType::Handshake) {
            IpcMessage ok(IpcMsgType::HandshakeOk, msg.seqId());
            ok.append(QString::fromLatin1(eMule::Ipc::ProtocolVersion));
            ok.append(QString());
            ok.append(QString());
            ok.append(false);
            m_conn->sendMessage(ok);
            return;
        }
        QCborValue data = m_state;   // the ed3k lists: no rows
        if (msg.type() == IpcMsgType::GetDownloads)
            data = QCborArray{};
        else if (msg.type() == IpcMsgType::GetPreferences || msg.type() == IpcMsgType::GetConnection)
            data = QCborMap{};
        m_conn->sendMessage(IpcMessage::makeResult(msg.seqId(), true, data));
    }

    QTcpServer m_server;
    QPointer<IpcConnection> m_conn;
    QCborMap m_state;
};

} // namespace

class tst_NodeStarting : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_NodeStarting"));
        QSettings().clear();
    }
    void cleanupTestCase() { QSettings().clear(); }

    void startsThenRuns()
    {
        FakeCore core;
        core.set(false, true);
        run(core);
        QTRY_VERIFY_WITH_TIMEOUT(m_rooms->isStarting() && m_friends->isStarting() && m_transfers->ed3kStarting()
                                     && m_status->ed3kStarting(), 5000);
        QTest::qWait(300);   // the eD2K and chat log answers are in too
        QCOMPARE(loaded(), 0);
        core.set(true, false);
        core.pushStatus();   // rooms and friends are not polled
        QTRY_COMPARE_WITH_TIMEOUT(loaded(), 3, 5000);
        QVERIFY(m_rooms->isRunning() && m_friends->isRunning() && m_transfers->ed3kRunning());
        QVERIFY(!m_status->ed3kStarting());
    }

    // the wait ended without a node
    void startsThenOff()
    {
        FakeCore core;
        core.set(false, true);
        run(core);
        QTRY_VERIFY_WITH_TIMEOUT(m_rooms->isStarting() && m_friends->isStarting(), 5000);
        core.set(false, false);
        core.pushStatus();
        QTRY_COMPARE_WITH_TIMEOUT(loaded(), 3, 5000);
        QVERIFY(!m_rooms->isRunning() && !m_rooms->isStarting());
    }

    // no `starting` key: off, as before
    void olderCore()
    {
        FakeCore core;
        core.setOld();
        run(core);
        QTRY_COMPARE_WITH_TIMEOUT(loaded(), 3, 5000);
        QVERIFY(!m_transfers->ed3kRunning() && !m_transfers->ed3kStarting());
    }

    void cleanup()
    {
        m_status.reset();
        m_friends.reset();
        m_rooms.reset();
        m_transfers.reset();
        m_client.reset();
    }

private:
    void run(const FakeCore& core)
    {
        m_client = std::make_unique<CoreClient>(&m_profiles);
        m_transfers = std::make_unique<TransfersController>(m_client.get());
        m_rooms = std::make_unique<RoomsController>(m_client.get());
        m_friends = std::make_unique<FriendsController>(m_client.get());
        m_status = std::make_unique<StatusController>(m_client.get());
        m_transfers->setActive(true);
        m_status->setActive(true);
        m_client->connectTo(QStringLiteral("127.0.0.1"), core.port(), QString());
    }
    [[nodiscard]] int loaded() const
    {
        return int(m_transfers->downloads()->isLoaded()) + int(m_rooms->rooms()->isLoaded())
            + int(m_friends->chats()->isLoaded());
    }

    CoreProfiles m_profiles;
    std::unique_ptr<CoreClient> m_client;
    std::unique_ptr<TransfersController> m_transfers;
    std::unique_ptr<RoomsController> m_rooms;
    std::unique_ptr<FriendsController> m_friends;
    std::unique_ptr<StatusController> m_status;
};

QTEST_MAIN(tst_NodeStarting)
#include "tst_NodeStarting.moc"
