#pragma once

/// @file PairLink.h
/// @brief qdonkey://pair?h=HOST&p=PORT&fp=SHA256HEX&t=TOKEN — what eMuleQt's
///        Options › General › Core › Create Connect Script › Pair Phone shows as QR code.
///        The ed3k tunnel adds n=NODE&ps=SECRET&u=UDPPORT&e=EP,..&r=NODE@EP,..
///        (docs/ed3k-tunnel.md).

#include <QString>
#include <QStringList>

#include <cstdint>
#include <optional>

namespace qdonkey {

struct PairLink {
    QString host;
    uint16_t port = 4712;
    QString fingerprint;   ///< 64 hex lower case, no colons; empty = pin on first connect
    QString token;         ///< empty = ask
    // ed3k tunnel; empty nodeId = none
    QString nodeId;        ///< core's ed3k node ID, 32 hex lower case
    QString pairSecret;    ///< 32 hex, one use within 10 min
    uint16_t udpPort = 0;  ///< core's ed3k port at host (LAN)
    QStringList endpoints; ///< "ip:port", "[v6]:port" public
    QStringList relays;    ///< "<node hex>@ip:port"

    [[nodiscard]] static std::optional<PairLink> parse(const QString& text);
    /// "AB:CD:.." or "abcd.." to 64 hex lower case; empty when not a SHA-256
    [[nodiscard]] static QString normalizeFingerprint(const QString& fp);
};

} // namespace qdonkey
