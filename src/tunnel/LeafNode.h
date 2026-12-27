#pragma once

/// @file LeafNode.h
/// @brief The phone's own ed3k node (packmule): a leaf, never ROUTER, optional extensions
///        off but friend (finding the core by key), flood protection and rooms (chat-only mode). It dials the core's
///        tunnel (docs/ed3k-tunnel.md), up while a tunnel is wanted, suspended (packmule power
///        profile) when the app is. Kad only when the core must be looked up (seeds from the core). The node
///        key's seed is kept in the secret store (iOS Keychain / Android Keystore,
///        platform::secret), so the core recognises the phone after pairing.

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#pragma push_macro("emit")
#undef emit
#include "ed3k.hpp"
#pragma pop_macro("emit")

class QUdpSocket;

namespace qdonkey {

/// An engine event as signal argument: the ~200-way ::ed3k::Event itself in a signal takes
/// 6 GiB and 40 s per file that connects to it (NDK clang). Converts both ways, so slots and
/// lambdas take const Event&. As eMuleQt's Ed3kSession.h.
struct PolledEvent {
    PolledEvent(const ::ed3k::Event& e) : ev(&e) {}   // NOLINT(google-explicit-constructor)
    operator const ::ed3k::Event&() const { return *ev; }   // NOLINT(google-explicit-constructor)
    const ::ed3k::Event* ev;
};

class LeafNode : public QObject {
    Q_OBJECT

public:
    /// The one node of the app
    static LeafNode& instance();
    ~LeafNode() override;

    /// Starts it if not running, or resumes it when suspended. False: no socket or no engine
    /// (logged).
    bool start();
    void stop();
    /// App in the background / idle: connections closed, socket closed, keys, Kad table and
    /// friends kept (packmule ed3k_node_suspend); start() resumes
    void suspend();
    /// Up and not suspended
    [[nodiscard]] bool isRunning() const;
    /// Its UDP port; 0 while down
    [[nodiscard]] quint16 localPort() const;
    /// How long its socket is open (ms), and since when nothing came in over it. iOS takes the
    /// socket of a frozen app without a word: silence is all there is to see. -1 while down.
    [[nodiscard]] qint64 socketMs() const { return m_socket ? m_socketSince.elapsed() : -1; }
    [[nodiscard]] qint64 quietMs() const { return m_socket ? m_lastIn.elapsed() : -1; }

    /// This phone's node ID (16 bytes); creates the key on first use, node running or not
    [[nodiscard]] QByteArray nodeId();
    /// This phone's node key (32 bytes, public); starts the node. Empty: not running.
    [[nodiscard]] QByteArray nodeKey();
    /// The key of an `ed3k:friend?key=<base32>` link; empty when malformed
    [[nodiscard]] static QByteArray keyOfFriendLink(const QString& link);
    /// Kad from these nodes ("<node hex>@ip:port") unless it is up; then lookups work
    void bootstrapKad(const QStringList& nodes);
    /// The routing table has contacts
    [[nodiscard]] bool isKadUp() const { return m_kadUp; }
    /// "<node hex>@ip:port" → node; nullopt when malformed
    [[nodiscard]] static std::optional<::ed3k::Node> parseNode(const QString& text);
    /// "ip:port" or "[v6]:port"
    [[nodiscard]] static std::optional<::ed3k::Address> parseEndpoint(const QString& text);

    /// Runs @p cmd on the engine now, or after the pump in progress
    void post(std::function<void(::ed3k::Engine&, ::ed3k::Now)> cmd);
    [[nodiscard]] ::ed3k::Now now() const;

    /// A named network (tests, a LAN): private and loopback addresses allowed (§8.2). Takes
    /// effect at the next start of a stopped node; empty = the public network.
    void setNetwork(const QByteArray& name) { m_network = name; }

    /// Chat-only mode wants the node up: no suspend for battery saving on a direct core link
    void setChatWanted(bool on) { m_chatWanted = on; }
    [[nodiscard]] bool chatWanted() const { return m_chatWanted; }

signals:
    /// Every engine event of this node, in order
    void event(qdonkey::PolledEvent ev);
    /// Room events of rooms held at a room gateway (KeyKind::Gateway)
    void gatewayEvent(qdonkey::PolledEvent ev);

private:
    explicit LeafNode(QObject* parent = nullptr);
    void onAppStateChanged(Qt::ApplicationState state);
    std::array<std::uint8_t, 32> seed();
    void onReadyRead();
    void pump();
    void armTimer();
    [[nodiscard]] QUdpSocket* openSocket();

    std::unique_ptr<::ed3k::Engine> m_engine;
    QUdpSocket* m_socket = nullptr;
    QTimer m_timer;
    QElapsedTimer m_clock;
    QElapsedTimer m_socketSince;
    QElapsedTimer m_lastIn;     ///< last datagram, or the socket's start
    std::vector<std::function<void(::ed3k::Engine&, ::ed3k::Now)>> m_posted;
    bool m_pumping = false;
    bool m_pumpAgain = false;
    QByteArray m_nodeId;
    QByteArray m_nodeKey;
    bool m_kadUp = false;   ///< this run
    bool m_chatWanted = false;
    QByteArray m_network;   ///< a secret of a named network: never logged
};

} // namespace qdonkey
