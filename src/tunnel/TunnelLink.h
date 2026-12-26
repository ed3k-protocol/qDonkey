#pragma once

/// @file TunnelLink.h
/// @brief One IPC link to a core over the ed3k tunnel (docs/ed3k-tunnel.md): dials the core's
///        node ID on ALPN emuleqt-ipc/1 (its private addresses on this network first, its public
///        endpoints and relays, its host, then where a Kad look by its key finds it: friend.md;
///        the look alone when no address is known), sends the 48-byte preamble with the pair proof, and serves the bytes on a
///        loopback port that CoreClient connects to as to any core (plain: QUIC encrypts and
///        the node ID pins the core).

#include "core/CoreProfiles.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <cstdint>
#include <optional>

#ifdef QDONKEY_HAVE_PACKMULE
#pragma push_macro("emit")
#undef emit
#include "ed3k.hpp"
#pragma pop_macro("emit")
#endif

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
    /// What it does right now, for the user ("Looking the core up in Kad...")
    [[nodiscard]] QString step() const { return m_step; }

signals:
    /// Connect to 127.0.0.1:@p port now
    void ready(quint16 port);
    /// The tunnel could not be opened, or closed; nothing more follows
    void failed(const QString& why);
    /// The look by key found the core at this address (the stored ones were stale)
    void found(const QString& ip, quint16 port);
    /// step() changed
    void stepChanged();

private:
    void dial();
    /// The dial did not open: the next way
    void nextAttempt();
    /// Those of the core's private addresses this phone has a network interface for
    [[nodiscard]] static QStringList onThisNetwork(const QStringList& endpoints);
    /// Stored addresses failed: Kad from the core's seeds, then friendFind by its key
    void findCore();
    void lookUp();
    /// No record or no connection: again after kLookAgainMs until kLookTotalMs are over
    void onLookFailed();
    void setStep(const QString& step);
    void onEvent(const void* ev);
    void onOpen();
    void onAccepted();
    void flush();
    void fail(const QString& why);

    CoreProfile m_core;
    std::uint64_t m_tunnel = 0;
    QStringList m_lan;               ///< private addresses to dial, one by one
    QTimer m_lanWait;
    int m_attempt = 0;               ///< -1: m_lan, 0: public endpoints + relays, 1: LAN, 2: look by key, 3: found address
    enum class Look { None, Running, Found, Failed };
    Look m_look = Look::None;        ///< the look by key, next to the dials after kLookSoonMs
    QTimer m_lookSoon;
    QByteArray m_coreKey;            ///< 32 bytes, from friendLink
#ifdef QDONKEY_HAVE_PACKMULE
    std::optional<::ed3k::Address> m_found;
#endif
    QTimer m_kadWait;
    QTimer m_lookAgain;
    QElapsedTimer m_lookAge;         ///< since the first look started
    int m_looks = 0;
    QString m_step;
    bool m_open = false;
    bool m_sentProof = false;
    bool m_done = false;
    QTcpServer* m_server = nullptr;
    QPointer<QTcpSocket> m_client;
    QByteArray m_toTunnel;           ///< not taken yet (tunnel queue full)
    QByteArray m_toClient;           ///< before the client connected
};

} // namespace qdonkey
