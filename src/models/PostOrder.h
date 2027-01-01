#pragma once

/// @file PostOrder.h
/// @brief Where a room post stands in the chat (room.md §6): one taken live by its arrival, one that came
///        late by `sent`. `sent` of a member key lies 30 to 299 s behind (room.md §1.1): by it
///        alone an own new post stood above older ones of others.

#include <QCborMap>
#include <QString>

#include <cstdlib>

namespace qdonkey {

/// `sent` of a post taken live is at most this far from its arrival
inline constexpr qint64 kSentLagSecs = 330;

/// The time a post row is sorted by. Equal ones stay as they came: not by `sent`, it lags
[[nodiscard]] inline qint64 postOrder(const QCborMap& post)
{
    const qint64 sent = post.value(QStringLiteral("sent")).toInteger();
    const qint64 at = post.value(QStringLiteral("at")).toInteger();
    return at > 0 && std::abs(at - sent) <= kSentLagSecs ? at : sent;
}

} // namespace qdonkey
