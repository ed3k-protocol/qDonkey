#pragma once

/// @file OwnKeys.h
/// @brief The user's own member keys in ed3k rooms: of every core used and of chat-only mode, also
///        replaced ones. A post by any of them is no news. Public keys only, kept in QSettings.

#include <QSet>
#include <QString>

namespace qdonkey {

class OwnKeys {
public:
    static OwnKeys& instance();

    /// @p key: base32, as posts carry it ("author")
    void add(const QString& key);
    [[nodiscard]] bool contains(const QString& key) const { return m_keys.contains(key); }
    /// Tests: as after an app restart
    void reload();

private:
    OwnKeys() { reload(); }

    QSet<QString> m_keys;
};

} // namespace qdonkey
