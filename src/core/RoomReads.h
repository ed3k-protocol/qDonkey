#pragma once

/// @file RoomReads.h
/// @brief Which posts of an ed3k room the user has read, kept on the phone (QSettings). By room
///        and post id, the same at every core and at a chat-only gateway: a room read at one is
///        read at the other, and what came meanwhile is counted when the phone gets back to it.

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

namespace qdonkey {

class RoomReads : public QObject {
    Q_OBJECT

public:
    struct Post {
        QString id;        ///< 32 hex
        qint64 sent = 0;   ///< Unix seconds, the author's clock
    };

    static RoomReads& instance();

    /// False: a room not seen before, start() it
    [[nodiscard]] bool knows(const QString& room) const;
    /// All of @p room so far counts as read: @p posts, and history still to come
    void start(const QString& room, const QList<Post>& posts = {});
    [[nodiscard]] bool isRead(const QString& room, const Post& post) const;
    void markRead(const QString& room, const QList<Post>& posts);
    /// No post sent before this is unread
    [[nodiscard]] qint64 since(const QString& room) const;
    /// Tests: as after an app restart
    void reload();

signals:
    void changed(const QString& room);

private:
    /// Read: sent before `from`, or in `ids`
    struct Mark {
        qint64 from = 0;
        QHash<QString, qint64> ids;   ///< with their `sent`
    };

    RoomReads() = default;
    /// nullptr: none
    [[nodiscard]] Mark* find(const QString& room) const;
    void add(const QString& room, Mark& mark, const QList<Post>& posts);
    void prune();
    static void save(const QString& room, const Mark& mark);

    mutable QHash<QString, Mark> m_marks;   ///< read from the settings when first asked for
    mutable QSet<QString> m_none;
};

/// The unread posts of a list of rooms
class UnreadPosts {
public:
    [[nodiscard]] int count(const QString& room) const { return int(m_rooms.value(room).size()); }
    /// Adds @p post unless it is read; true: added
    bool add(const QString& room, const RoomReads::Post& post);
    /// True: it was there
    bool remove(const QString& room, const QString& id);
    /// In place of what was counted; true: another number
    bool set(const QString& room, const QList<RoomReads::Post>& posts);
    /// Without those read meanwhile; true: some were
    bool dropRead(const QString& room);
    void clear() { m_rooms.clear(); }

private:
    QHash<QString, QHash<QString, qint64>> m_rooms;
};

} // namespace qdonkey
