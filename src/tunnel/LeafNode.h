#pragma once

/// @file LeafNode.h
/// @brief The phone's own ed3k node (packmule): a leaf, never ROUTER, no Kad bootstrap, all
///        optional extensions off. It only dials the core's tunnel (docs/ed3k-tunnel.md), up
///        while a tunnel is wanted. The node key is kept in QSettings (ToDo: Keychain /
///        Keystore), so the core recognises the phone after pairing.

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <functional>
#include <memory>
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

    /// Starts it if not running. False: no socket or no engine (logged).
    bool start();
    void stop();
    [[nodiscard]] bool isRunning() const { return m_engine != nullptr; }

    /// This phone's node ID (16 bytes); creates the key on first use, node running or not
    [[nodiscard]] QByteArray nodeId();

    /// Runs @p cmd on the engine now, or after the pump in progress
    void post(std::function<void(::ed3k::Engine&, ::ed3k::Now)> cmd);
    [[nodiscard]] ::ed3k::Now now() const;

signals:
    /// Every engine event, in order
    void event(const ::ed3k::Event& ev);

private:
    explicit LeafNode(QObject* parent = nullptr);
    std::array<std::uint8_t, 32> seed();
    void onReadyRead();
    void pump();
    void armTimer();

    std::unique_ptr<::ed3k::Engine> m_engine;
    QUdpSocket* m_socket = nullptr;
    QTimer m_timer;
    QElapsedTimer m_clock;
    std::vector<std::function<void(::ed3k::Engine&, ::ed3k::Now)>> m_posted;
    bool m_pumping = false;
    bool m_pumpAgain = false;
    QByteArray m_nodeId;
};

} // namespace qdonkey
