#pragma once

/// @file StreamProxy.h
/// @brief Loopback HTTP server that turns a player's Range requests into ReadStream (1231)
///        calls over the core link, so QtMultimedia, Image and the system player only see
///        http://127.0.0.1:<port>/<secret>/<id>/<name>. One port to the core, one token.

#include "core/QmlInstance.h"

#include <QHash>
#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QtQmlIntegration/qqmlintegration.h>

namespace qdonkey {

class CoreClient;

class StreamProxy : public QObject, public QmlInstance<StreamProxy> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Streams)
    QML_SINGLETON

public:
    explicit StreamProxy(CoreClient* client, QObject* parent = nullptr);

    /// @p id: 32 hex (eD2K hash, shared file) or 64 hex (ed3k download root)
    Q_INVOKABLE QString urlFor(const QString& id, const QString& name);

    /// Before a player seeks: connections held up at bytes not downloaded yet are closed. FFmpeg
    /// takes a seek only between two reads, one that waits would hold it up for good.
    /// True: closed one, the player has to stop and play again (it takes the end as an error)
    Q_INVOKABLE bool dropWaiting();

    /// iOS takes the listening socket of a suspended app; QTcpServer does not notice
    void onAppStateChanged(Qt::ApplicationState state);

    [[nodiscard]] CoreClient* client() const { return m_client; }
    [[nodiscard]] QString secret() const { return m_secret; }

signals:
    void dropAsked(bool* dropped);

private:
    bool ensureListening();
    void onNewConnection();

    CoreClient* m_client = nullptr;
    QTcpServer m_server;
    bool m_suspended = false;
    QString m_secret;   ///< other apps on the phone must not read the core's files
};

} // namespace qdonkey
