#include "stream/StreamProxy.h"

#include "core/CoreClient.h"
#include "core/Log.h"

#include "IpcProtocol.h"

#include <QCborMap>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QMap>
#include <QMimeDatabase>
#include <QPointer>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <utility>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr qint64 kChunk = 512 * 1024;
constexpr int kInFlight = 2;
constexpr qint64 kMaxBuffered = 4 * 1024 * 1024;   ///< backlog (socket + out of order) before we stop asking
constexpr int kRetryMs = 500;                       ///< bytes not there yet: ask again
constexpr int kStuckMs = 1000;                      ///< no byte for so long: held up at a missing part
constexpr int kHeaderMax = 16 * 1024;

/// One HTTP request on one socket: parse, stat, then pump ReadStream chunks in order
class StreamSession : public QObject {
public:
    StreamSession(StreamProxy* proxy, QTcpSocket* socket)
        : QObject(socket)
        , m_proxy(proxy)
        , m_socket(socket)
    {
        connect(socket, &QTcpSocket::readyRead, this, [this] { onReadyRead(); });
        connect(socket, &QTcpSocket::bytesWritten, this, [this] { pump(); });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        connect(proxy, &StreamProxy::dropAsked, this, [this](bool* dropped) {
            if (m_end >= 0 && m_socket->bytesToWrite() == 0 && m_lastByte.hasExpired(kStuckMs)) {
                *dropped = true;
                m_socket->abort();
            }
        });
    }

private:
    void onReadyRead()
    {
        if (m_started)
            return;
        m_head += m_socket->readAll();
        if (m_head.size() > kHeaderMax) {
            fail(431, "Request Header Fields Too Large");
            return;
        }
        if (!m_head.contains("\r\n\r\n"))
            return;
        m_started = true;
        parse();
    }

    void parse()
    {
        const QList<QByteArray> lines = m_head.split('\n');
        const QList<QByteArray> request = lines.value(0).trimmed().split(' ');
        if (request.size() < 2) {
            fail(400, "Bad Request");
            return;
        }
        m_head_only = request.at(0) == "HEAD";
        if (request.at(0) != "GET" && !m_head_only) {
            fail(405, "Method Not Allowed");
            return;
        }
        // /<secret>/<id>/<name>
        const QStringList parts = QString::fromUtf8(request.at(1)).split(u'/', Qt::SkipEmptyParts);
        if (parts.size() < 2 || parts.at(0) != m_proxy->secret()) {
            fail(404, "Not Found");
            return;
        }
        m_id = QUrl::fromPercentEncoding(parts.at(1).toUtf8());
        m_name = parts.size() > 2 ? QUrl::fromPercentEncoding(parts.at(2).toUtf8()) : QString();
        for (const QByteArray& raw : lines) {
            const QByteArray line = raw.trimmed();
            if (line.toLower().startsWith("range:"))
                m_range = line.mid(6).trimmed();
        }
        stat();
    }

    void stat()
    {
        IpcMessage msg(IpcMsgType::StatStream);
        msg.append(m_id);
        m_proxy->client()->request(std::move(msg), [self = QPointer(this)](const IpcMessage& r) {
            if (!self)
                return;
            if (!CoreClient::ok(r)) {
                self->fail(404, "Not Found");
                return;
            }
            const QCborMap m = CoreClient::data(r).toMap();
            self->m_size = m.value(QStringLiteral("size")).toInteger();
            if (self->m_name.isEmpty())
                self->m_name = m.value(QStringLiteral("name")).toString();
            self->respond();
        });
    }

    void respond()
    {
        qint64 start = 0;
        qint64 end = m_size - 1;
        bool partial = false;
        static const QRegularExpression rx(QStringLiteral("^bytes=(\\d*)-(\\d*)"));
        if (const auto match = rx.match(QString::fromLatin1(m_range)); match.hasMatch()) {
            const QString a = match.captured(1);
            const QString b = match.captured(2);
            if (a.isEmpty() && !b.isEmpty()) {   // suffix: last n bytes
                start = std::max<qint64>(0, m_size - b.toLongLong());
            } else {
                start = a.toLongLong();
                if (!b.isEmpty())
                    end = std::min(end, b.toLongLong());
            }
            partial = true;
        }
        if (m_size <= 0 || start > end || start >= m_size) {
            QByteArray head = "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */"
                            + QByteArray::number(m_size) + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            m_socket->write(head);
            m_socket->disconnectFromHost();
            return;
        }
        m_lastByte.start();
        m_pos = m_next = start;
        m_end = end;
        const QString mime = QMimeDatabase().mimeTypeForFile(m_name, QMimeDatabase::MatchExtension).name();
        QByteArray head = partial ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
        head += "Content-Type: " + mime.toLatin1() + "\r\n";
        head += "Content-Length: " + QByteArray::number(end - start + 1) + "\r\n";
        if (partial)
            head += "Content-Range: bytes " + QByteArray::number(start) + '-' + QByteArray::number(end) + '/'
                  + QByteArray::number(m_size) + "\r\n";
        head += "Accept-Ranges: bytes\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
        m_socket->write(head);
        if (m_head_only) {
            m_socket->disconnectFromHost();
            return;
        }
        pump();
    }

    /// Keeps kInFlight reads going while the socket drains
    void pump()
    {
        if (!m_started || m_end < 0 || m_socket->state() != QAbstractSocket::ConnectedState)
            return;
        // m_next - m_pos: asked for or held in m_ready behind a piece not downloaded yet
        while (m_asked < kInFlight && m_next <= m_end && (m_next - m_pos) + m_socket->bytesToWrite() < kMaxBuffered)
            ask(m_next, std::min(kChunk, m_end - m_next + 1));
    }

    void ask(qint64 offset, qint64 len)
    {
        m_next = offset + len;
        send(offset, len);
    }

    /// One ReadStream for [offset, offset+len)
    void send(qint64 offset, qint64 len)
    {
        ++m_asked;
        IpcMessage msg(IpcMsgType::ReadStream);
        msg.append(m_id);
        msg.append(offset);
        msg.append(len);
        msg.append(m_player);
        m_proxy->client()->request(std::move(msg), [self = QPointer(this), offset, len](const IpcMessage& r) {
            if (self)
                self->onChunk(r, offset, len);
        });
    }

    void onChunk(const IpcMessage& r, qint64 offset, qint64 len)
    {
        --m_asked;
        if (!CoreClient::ok(r)) {
            logWarning(QStringLiteral("Stream %1 read failed: %2").arg(m_name, CoreClient::errorText(r)));
            m_socket->abort();
            return;
        }
        const QCborMap m = CoreClient::data(r).toMap();
        const QByteArray data = m.value(QStringLiteral("data")).toByteArray();
        if (data.isEmpty()) {
            if (offset >= m_size) {
                m_socket->disconnectFromHost();
                return;
            }
            // not downloaded yet (or the core waited and gave up): ask again soon
            QTimer::singleShot(kRetryMs, this, [this, offset, len] {
                if (m_socket->state() == QAbstractSocket::ConnectedState)
                    send(offset, len);
            });
            return;
        }
        m_ready.insert(offset, data);
        // short read (only part held): the rest is a request of its own
        if (data.size() < len)
            send(offset + data.size(), len - data.size());
        // write what is contiguous from m_pos
        while (m_ready.contains(m_pos)) {
            const QByteArray chunk = m_ready.take(m_pos);
            m_socket->write(chunk);
            m_lastByte.start();
            m_pos += chunk.size();
        }
        if (m_pos > m_end) {
            m_socket->disconnectFromHost();
            return;
        }
        pump();
    }

    void fail(int code, const char* text)
    {
        m_socket->write("HTTP/1.1 " + QByteArray::number(code) + ' ' + text
                        + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        m_socket->disconnectFromHost();
    }

    StreamProxy* m_proxy;
    QTcpSocket* m_socket;
    QByteArray m_head;
    QByteArray m_range;
    QString m_id;
    QString m_name;
    bool m_started = false;
    bool m_head_only = false;
    qint64 m_size = 0;
    qint64 m_pos = 0;    ///< next byte to write to the socket
    qint64 m_next = 0;   ///< next byte to ask the core for
    qint64 m_end = -1;   ///< last byte of the range
    int m_asked = 0;
    QElapsedTimer m_lastByte;
    const qint64 m_player = ++s_players;   ///< the core: newest first, may pass missing parts
    static inline qint64 s_players = 0;
    QMap<qint64, QByteArray> m_ready;
};

} // namespace

StreamProxy::StreamProxy(CoreClient* client, QObject* parent)
    : QObject(parent)
    , m_client(client)
{
    const quint64 a = QRandomGenerator::system()->generate64();
    const quint64 b = QRandomGenerator::system()->generate64();
    m_secret = QString::number(a, 36) + QString::number(b, 36);
    connect(&m_server, &QTcpServer::newConnection, this, &StreamProxy::onNewConnection);
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(app, &QGuiApplication::applicationStateChanged, this, &StreamProxy::onAppStateChanged);
}

QString StreamProxy::urlFor(const QString& id, const QString& name)
{
    if (id.isEmpty() || !ensureListening())
        return {};
    return QStringLiteral("http://127.0.0.1:%1/%2/%3/%4")
        .arg(m_server.serverPort())
        .arg(m_secret, QString::fromLatin1(QUrl::toPercentEncoding(id)), QString::fromLatin1(QUrl::toPercentEncoding(name)));
}

bool StreamProxy::dropWaiting()
{
    bool dropped = false;
    emit dropAsked(&dropped);
    return dropped;
}

void StreamProxy::onAppStateChanged(Qt::ApplicationState state)
{
    if (state == Qt::ApplicationSuspended) {
        m_suspended = true;
        return;
    }
    if (state != Qt::ApplicationActive || !std::exchange(m_suspended, false) || !m_server.isListening())
        return;
    // was: the dead socket kept for good, nothing played after the first lock of the phone.
    // The same port: a player still open keeps its URL
    const quint16 port = m_server.serverPort();
    m_server.close();
    if (!m_server.listen(QHostAddress::LocalHost, port))
        ensureListening();
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

bool StreamProxy::ensureListening()
{
    if (m_server.isListening())
        return true;
    if (!m_server.listen(QHostAddress::LocalHost, 0)) {
        logError(QStringLiteral("Stream proxy cannot listen: %1").arg(m_server.errorString()));
        return false;
    }
    logInfo(QStringLiteral("Stream proxy on 127.0.0.1:%1").arg(m_server.serverPort()));
    return true;
}

void StreamProxy::onNewConnection()
{
    while (QTcpSocket* socket = m_server.nextPendingConnection())
        new StreamSession(this, socket);
}

} // namespace qdonkey
