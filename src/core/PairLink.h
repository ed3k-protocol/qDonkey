#pragma once

/// @file PairLink.h
/// @brief qdonkey://pair?h=HOST&p=PORT&fp=SHA256HEX&t=TOKEN — what eMuleQt's
///        Options › General › Core › Create Connect Script › Pair Phone shows as QR code.

#include <QString>

#include <cstdint>
#include <optional>

namespace qdonkey {

struct PairLink {
    QString host;
    uint16_t port = 4712;
    QString fingerprint;   ///< 64 hex lower case, no colons; empty = pin on first connect
    QString token;         ///< empty = ask

    [[nodiscard]] static std::optional<PairLink> parse(const QString& text);
    /// "AB:CD:.." or "abcd.." to 64 hex lower case; empty when not a SHA-256
    [[nodiscard]] static QString normalizeFingerprint(const QString& fp);
};

} // namespace qdonkey
