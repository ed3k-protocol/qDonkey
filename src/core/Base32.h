#pragma once

/// @file Base32.h
/// @brief RFC 4648 base32, lower case, no padding: ed3k keys and admit codes as eMuleQt
///        writes them (Ed3kPlumbing base32).

#include <QByteArray>
#include "utils/Base32.h"

#include <QString>

#include <optional>

namespace qdonkey {

[[nodiscard]] inline QString base32(const QByteArray& bytes)
{
    return eMule::toBase32(bytes);
}

/// nullopt on a character outside the alphabet (case ignored)
[[nodiscard]] inline std::optional<QByteArray> fromBase32(const QString& text)
{
    return eMule::decodeBase32(text);
}

} // namespace qdonkey
