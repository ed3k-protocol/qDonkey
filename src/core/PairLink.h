#pragma once

/// @file PairLink.h
/// @brief qdonkey://pair?n=NODE&ps=SECRET&f=FRIENDLINK&s=NODE@EP,..&l=LAN_EP,..&t=TOKEN — what
///        eMuleQt's Options › General › Core › Pair Phone shows as QR code. No address: the core is
///        looked up in Kad by f, from the seeds s (docs/ed3k-tunnel.md).
///        With an address (older desktops, by hand): h=HOST&p=PORT&fp=SHA256HEX&t=TOKEN, the tunnel
///        adds n=&ps=&u=UDPPORT&e=EP,..&r=NODE@EP,..
///        i=CODE,.. the user's identity in ed3k rooms (core/utils/RoomIdentity.h), offered to import

#include <QString>
#include <QStringList>

#include <cstdint>
#include <optional>

namespace qdonkey {

struct PairLink {
    QString host;          ///< empty = none, the core is found in Kad (nodeId and friendLink set)
    uint16_t port = 4712;
    QString fingerprint;   ///< 64 hex lower case, no colons; empty = pin on first connect
    QString token;         ///< empty = ask
    // ed3k tunnel; empty nodeId = none
    QString nodeId;        ///< core's ed3k node ID, 32 hex lower case
    QString pairSecret;    ///< 32 hex, one use within 10 min
    uint16_t udpPort = 0;  ///< core's ed3k port at host (LAN)
    QStringList endpoints; ///< "ip:port", "[v6]:port" public
    QStringList relays;    ///< "<node hex>@ip:port"
    QString friendLink;    ///< open ed3k:friend link of the core, a credential: never logged
    QStringList seeds;     ///< Kad contacts to start from, "<node hex>@ip:port"
    QString identities;    ///< codes with commas, secrets: never logged
    QStringList lan;       ///< the core's private "ip:port"s: a shortcut on the same network

    [[nodiscard]] static std::optional<PairLink> parse(const QString& text);
    /// "AB:CD:.." or "abcd.." to 64 hex lower case; empty when not a SHA-256
    [[nodiscard]] static QString normalizeFingerprint(const QString& fp);
};

} // namespace qdonkey
