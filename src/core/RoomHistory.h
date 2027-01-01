#pragma once

/// @file RoomHistory.h
/// @brief Posts of ed3k rooms as last seen on this phone, by room: the same at every core and at the
///        chat-only gateway, and over app restarts. Shown at once, what is new comes on top. Kept
///        as long as the room's own history (room.md §4.3), sealed on disk. Also each core's list of rooms.

#include <QCborArray>
#include <QCborMap>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

namespace qdonkey {

class RoomHistory : public QObject {
    Q_OBJECT

public:
    static RoomHistory& instance();

    /// Post rows by postOrder(), oldest first, without `mine`: that depends on who asks
    [[nodiscard]] QCborArray posts(const QString& room);
    /// Adds @p posts; one known by its id is replaced. Nothing is taken out: this core may lack
    /// what another one had
    void merge(const QString& room, const QCborArray& posts);
    /// Posts dropped from the room (a ban)
    void remove(const QString& room, const QSet<QString>& ids);
    /// The room was left
    void forget(const QString& room);
    /// The room's history window; 0: the default
    void setKeepHours(const QString& room, qint64 hours);

    /// The rooms of @p core ("host:port") as listed last
    [[nodiscard]] QCborArray rooms(const QString& core);
    void setRooms(const QString& core, const QCborArray& rooms);

    /// Writes what changed; else a few seconds later, and when the app goes away
    void save();
    /// Tests: as after an app restart. @p wipe: also without its files
    void reload(bool wipe = false);

private:
    struct Room {
        QHash<QString, QCborMap> posts;   ///< by id
        qint64 keepHours = 0;
        bool dirty = false;
    };

    /// A core's rooms; presence changes them often: written with save()
    struct List {
        QCborArray rooms;
        bool dirty = false;
    };

    RoomHistory();
    Room& roomOf(const QString& room);
    /// Drops what is past the room's window
    static void prune(Room& r);
    [[nodiscard]] static QList<QCborMap> sorted(const Room& r);
    void touch(bool& dirty);
    /// Files nobody wrote for longer than any window
    static void dropOldFiles();
    [[nodiscard]] QByteArray master() const;
    [[nodiscard]] QCborMap read(const QString& name) const;
    bool write(const QString& name, const QCborMap& content) const;

    QHash<QString, Room> m_rooms;
    QHash<QString, List> m_lists;   ///< by core
    mutable QByteArray m_master;
    QTimer m_save;
};

} // namespace qdonkey
