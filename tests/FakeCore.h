#pragma once

/// @file FakeCore.h
/// @brief An IPC server on loopback that takes any login and answers requests from set values.

#include "core/CoreClient.h"

#include "IpcConnection.h"
#include "IpcProtocol.h"

#include <QCborArray>
#include <QCborMap>
#include <QHash>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>

/// answers the lists as a core does, all of them empty
class FakeCore : public QObject {
public:
    FakeCore()
    {
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            m_conn = new eMule::Ipc::IpcConnection(m_server.nextPendingConnection(), this);
            connect(m_conn, &eMule::Ipc::IpcConnection::messageReceived, this, &FakeCore::answer);
        });
        m_server.listen(QHostAddress::LocalHost);
    }

    [[nodiscard]] int port() const { return m_server.serverPort(); }
    void set(bool running, bool starting)
    {
        m_state = {{QStringLiteral("running"), running}, {QStringLiteral("starting"), starting}};
    }
    void setOld() { m_state = {{QStringLiteral("running"), false}}; }
    /// eMule Qt version it says it is
    void setVersion(const QString& version) { m_version = version; }
    /// GetWebAccess
    void setWeb(const QCborMap& web) { m_web = web; }
    /// GetEd3kRooms rows; the node runs
    void setRooms(const QCborArray& rooms)
    {
        set(true, false);
        m_state.insert(QStringLiteral("rooms"), rooms);
    }
    /// GetEd3kRoomPosts; @p old: a core that knows no `since`
    void setPosts(const QString& room, const QCborArray& posts, bool old = false)
    {
        m_posts.insert(room, posts);
        m_oldPosts = old;
    }
    /// GetEd3kRoomPosts answered so far
    [[nodiscard]] int postsAsked() const { return m_postsAsked; }
    /// PostEd3kRoom requests; muted: taken without an answer
    [[nodiscard]] QStringList sent() const { return m_sent; }
    void muteSends(bool on) { m_muteSends = on; }
    /// PostEd3kRoom fails with this, "" not
    void refuseSends(const QString& why) { m_refuse = why; }
    /// @p type is answered with this
    void setAnswer(eMule::Ipc::IpcMsgType type, bool ok, const QCborValue& data) { m_answers.insert(int(type), {ok, data}); }
    /// requests of @p type so far
    [[nodiscard]] QList<eMule::Ipc::IpcMessage> requests(eMule::Ipc::IpcMsgType type) const { return m_requests.value(int(type)); }
    void dropLink() { m_conn->abort(); }
    /// StatStream / ReadStream: @p held bytes of it are there
    void setFile(const QByteArray& bytes, qint64 held)
    {
        m_file = bytes;
        m_held = held;
    }
    /// connection number of the last ReadStream
    [[nodiscard]] qint64 lastPlayer() const { return m_player; }
    void push(const eMule::Ipc::IpcMessage& msg) { m_conn->sendMessage(msg); }
    void pushStatus()
    {
        eMule::Ipc::IpcMessage msg(eMule::Ipc::IpcMsgType::PushEd3kStatus, 0);
        msg.append(m_state);
        m_conn->sendMessage(msg);
    }

private:
    void answer(const eMule::Ipc::IpcMessage& msg)
    {
        if (msg.type() == eMule::Ipc::IpcMsgType::Handshake) {
            eMule::Ipc::IpcMessage ok(eMule::Ipc::IpcMsgType::HandshakeOk, msg.seqId());
            ok.append(QString::fromLatin1(eMule::Ipc::ProtocolVersion));
            ok.append(QString());
            ok.append(QString());
            ok.append(false);
            ok.append(QString());
            ok.append(qint64(0));
            ok.append(false);
            ok.append(m_version);
            m_conn->sendMessage(ok);
            return;
        }
        if (msg.type() == eMule::Ipc::IpcMsgType::PostEd3kRoom) {
            m_sent.append(msg.fieldString(1));
            if (!m_muteSends)
                m_conn->sendMessage(eMule::Ipc::IpcMessage::makeResult(msg.seqId(), m_refuse.isEmpty(),
                    m_refuse.isEmpty() ? QCborValue(QCborArray{}) : QCborValue(m_refuse)));
            return;
        }
        m_requests[int(msg.type())].append(msg);
        if (const auto it = m_answers.constFind(int(msg.type())); it != m_answers.constEnd()) {
            m_conn->sendMessage(eMule::Ipc::IpcMessage::makeResult(msg.seqId(), it->first, it->second));
            return;
        }
        QCborValue data = m_state;   // the ed3k lists: no rows
        if (msg.type() == eMule::Ipc::IpcMsgType::GetDownloads)
            data = QCborArray{};
        else if (msg.type() == eMule::Ipc::IpcMsgType::GetPreferences || msg.type() == eMule::Ipc::IpcMsgType::GetConnection)
            data = QCborMap{};
        else if (msg.type() == eMule::Ipc::IpcMsgType::GetWebAccess)
            data = m_web;
        else if (msg.type() == eMule::Ipc::IpcMsgType::StatStream)
            data = QCborMap{{QStringLiteral("size"), m_file.size()}};
        else if (msg.type() == eMule::Ipc::IpcMsgType::ReadStream) {
            const qint64 at = msg.fieldInt(1);
            m_player = msg.fieldInt(3);
            data = QCborMap{{QStringLiteral("size"), m_file.size()},
                            {QStringLiteral("data"), m_file.first(m_held).mid(at, msg.fieldInt(2))}};
        }
        else if (msg.type() == eMule::Ipc::IpcMsgType::GetEd3kRoomPosts) {
            ++m_postsAsked;
            QCborArray posts;
            for (const QCborValue& p : m_posts.value(msg.fieldString(0)))
                if (m_oldPosts || p.toMap().value(QStringLiteral("sent")).toInteger() >= msg.fieldInt(1))
                    posts.append(p);
            data = posts;
        }
        m_conn->sendMessage(eMule::Ipc::IpcMessage::makeResult(msg.seqId(), true, data));
    }

    QTcpServer m_server;
    QPointer<eMule::Ipc::IpcConnection> m_conn;
    QCborMap m_state;
    QCborMap m_web;
    QHash<int, std::pair<bool, QCborValue>> m_answers;
    QHash<int, QList<eMule::Ipc::IpcMessage>> m_requests;
    QHash<QString, QCborArray> m_posts;
    bool m_oldPosts = false;
    int m_postsAsked = 0;
    QStringList m_sent;
    QString m_refuse;
    bool m_muteSends = false;
    QByteArray m_file;
    qint64 m_held = 0;
    qint64 m_player = 0;
    QString m_version = QString::fromLatin1(qdonkey::CoreClient::kMinCoreVersion);
};
