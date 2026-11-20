#pragma once

/// @file LeafNode.h
/// @brief The phone's own ed3k node (packmule): a leaf, never ROUTER, optional extensions
///        off but friend (finding the core by key) and flood protection. It dials the core's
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

    /// This phone's node ID (16 bytes); creates the key on first use, node running or not
    [[nodiscard]] QByteArray nodeId();
    /// This phone's node key (32 bytes, public); starts the node. Empty: not running.
    [[nodiscard]] QByteArray nodeKey();
    /// The key of an `ed3k:friend?key=<base32>` link; empty when malformed
    [[nodiscard]] static QByteArray keyOfFriendLink(const QString& link);
    /// Kad from these nodes, once per run ("<node hex>@ip:port"); then lookups work
    void bootstrapKad(const QStringList& nodes);
    /// "<node hex>@ip:port" → node; nullopt when malformed
    [[nodiscard]] static std::optional<::ed3k::Node> parseNode(const QString& text);
    /// "ip:port" or "[v6]:port"
    [[nodiscard]] static std::optional<::ed3k::Address> parseEndpoint(const QString& text);

    /// Runs @p cmd on the engine now, or after the pump in progress
    void post(std::function<void(::ed3k::Engine&, ::ed3k::Now)> cmd);
    [[nodiscard]] ::ed3k::Now now() const;

signals:
    /// Every engine event, in order
    void event(const ::ed3k::Event& ev);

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
    std::vector<std::function<void(::ed3k::Engine&, ::ed3k::Now)>> m_posted;
    bool m_pumping = false;
    bool m_pumpAgain = false;
    QByteArray m_nodeId;
    QByteArray m_nodeKey;
    bool m_kadStarted = false;   ///< this run
};

} // namespace qdonkey
