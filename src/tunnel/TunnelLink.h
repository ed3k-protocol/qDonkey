#pragma once

/// @file TunnelLink.h
/// @brief One IPC link to a core over the ed3k tunnel (docs/ed3k-tunnel.md): dials the core's
///        node ID on ALPN emuleqt-ipc/1 (its public endpoints and relays first, then its LAN
///        address), sends the 48-byte preamble with the pair proof, and serves the bytes on a
///        loopback port that CoreClient connects to as to any core (plain: QUIC encrypts and
///        the node ID pins the core).

#include "core/CoreProfiles.h"

#include <QByteArray>
#include <QObject>
#include <QPointer>

#include <cstdint>
#include <optional>

class QTcpServer;
class QTcpSocket;

namespace qdonkey {

class TunnelLink : public QObject {
    Q_OBJECT

public:
    /// The ALPN and preamble the core's Ed3kTunnelBridge expects
    static constexpr char kAlpn[] = "emuleqt-ipc/1";
    static constexpr char kMagic[] = "qdonkey-tunnel/1";

    explicit TunnelLink(const CoreProfile& core, QObject* parent = nullptr);
    ~TunnelLink() override;

    /// Whether @p core can be reached this way at all (packmule built in, node ID known)
    [[nodiscard]] static bool possible(const CoreProfile& core);
    /// HMAC-SHA256(secret, "qdonkey-pair" || node ID)
    [[nodiscard]] static QByteArray pairProof(const QByteArray& secret, const QByteArray& node);

    /// Starts the dial: ready() or failed() follows.
    void start();
    /// The preamble carried a pair proof
    [[nodiscard]] bool sentProof() const { return m_sentProof; }

signals:
    /// Connect to 127.0.0.1:@p port now
    void ready(quint16 port);
    /// The tunnel could not be opened, or closed; nothing more follows
    void failed(const QString& why);

private:
    void dial();
    void onEvent(const void* ev);
    void onOpen();
    void onAccepted();
    void flush();
    void fail(const QString& why);

    CoreProfile m_core;
    std::uint64_t m_tunnel = 0;
    int m_attempt = 0;               ///< 0: public endpoints + relays, 1: LAN
    bool m_open = false;
    bool m_sentProof = false;
    bool m_done = false;
    QTcpServer* m_server = nullptr;
    QPointer<QTcpSocket> m_client;
    QByteArray m_toTunnel;           ///< not taken yet (tunnel queue full)
    QByteArray m_toClient;           ///< before the client connected
};

} // namespace qdonkey
