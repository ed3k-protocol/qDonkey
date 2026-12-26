#pragma once

/// @file RoomFinder.h
/// @brief Rooms to join without a link at hand: the built-in ones (eMuleQt OfficialRooms.h,
///        always shown) and what a Kad search for listed rooms (room.md §5.1) found. Base of
///        CoreRoomFinder (through the core) and LeafRoomFinder (the phone's own node).

#include "models/RowModel.h"

#include "Ed3kRoomList.h"

#include <QCborArray>
#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

#include <vector>

namespace qdonkey {

class RoomFinder : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("owned by a controller")
    /// {key, link, title, about, moderated, media, official, member, friends: [name]}
    Q_PROPERTY(qdonkey::RowModel* rooms READ rooms CONSTANT)
    Q_PROPERTY(bool searching READ isSearching NOTIFY changed)
    /// What it does or how it ended, for the user
    Q_PROPERTY(QString status READ status NOTIFY changed)
    /// Friends can be asked which rooms they recommend
    Q_PROPERTY(bool hasFriends READ hasFriends CONSTANT)

public:
    /// @p joined: the rooms held, their `link` tells which
    RoomFinder(RowModel* joined, QObject* parent = nullptr);

    [[nodiscard]] RowModel* rooms() const { return m_rooms; }
    [[nodiscard]] bool isSearching() const { return m_searching; }
    [[nodiscard]] QString status() const { return m_status; }
    [[nodiscard]] virtual bool hasFriends() const { return false; }

    /// Searches Kad for rooms by words of their title
    Q_INVOKABLE void search(const QString& words);
    Q_INVOKABLE virtual void askFriends() {}
    /// The list is shown: bring it up to date
    Q_INVOKABLE virtual void refresh() {}

    /// The room held here of a row's key, "" none
    Q_INVOKABLE QString heldRoom(const QString& key) const;

    /// `key=…&id=…` of a room link in lower case: the same room, no secret
    [[nodiscard]] static QString keyOf(const QString& link);
    /// A room's name while its info is not here: the link's, else a built-in room's
    [[nodiscard]] static QString nameOf(const QString& link);
    /// Completes a room row {title, link, hasInfo, ...}: `loading` while the room's data is to
    /// come, and a title in any case
    static void fillRoom(QVariantMap& row);

signals:
    void changed();

protected:
    /// @p words: at least one of 3 characters
    virtual void startSearch(const QString& words) = 0;

    void setState(bool searching, const QString& status);
    /// Rows found; the built-in rooms not among them are added
    void setFound(const QCborArray& rows);
    [[nodiscard]] static QCborMap rowOf(const eMule::ed3k::RoomListEntry& e);
    /// "3 rooms found", without the built-in ones not found
    [[nodiscard]] QString resultText() const;

private:
    void markJoined();

    RowModel* m_rooms = nullptr;
    RowModel* m_joined = nullptr;
    QCborArray m_found;
    bool m_searching = false;
    QString m_status;
};

} // namespace qdonkey
