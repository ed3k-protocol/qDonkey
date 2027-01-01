#pragma once

/// @file RoomsController.h
/// @brief ed3k rooms (room.md) through the core: list (1120), posts (1121), join / create /
///        leave / nick / post, live pushes 1160-1164; post media state (push 1166) and the
///        owner's limits (1250). Unread: what RoomReads does not know as read. Media bytes: RoomMediaController.

#include "core/QmlInstance.h"
#include "controllers/PollingController.h"
#include "chat/RoomFinder.h"
#include "core/RoomReads.h"
#include "controllers/RoomOutbox.h"
#include "models/RowModel.h"

#include <QCborArray>
#include <QHash>
#include <QSet>
#include <QTimer>

#include <optional>

namespace qdonkey {

class RoomsController : public PollingController, public QmlInstance<RoomsController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Rooms)
    QML_SINGLETON
    Q_PROPERTY(qdonkey::RowModel* rooms READ rooms CONSTANT)
    Q_PROPERTY(qdonkey::RowModel* posts READ posts CONSTANT)
    Q_PROPERTY(qdonkey::RowModel* members READ members CONSTANT)
    Q_PROPERTY(QString currentRoom READ currentRoom NOTIFY currentChanged)
    Q_PROPERTY(QVariantMap current READ current NOTIFY currentChanged)
    Q_PROPERTY(bool running READ isRunning NOTIFY roomsChanged)
    /// the core's node waits for the core to load
    Q_PROPERTY(bool starting READ isStarting NOTIFY roomsChanged)
    Q_PROPERTY(int totalUnread READ totalUnread NOTIFY roomsChanged)
    /// the open room is on screen: its posts are read (another tab shown: not)
    Q_PROPERTY(bool reading READ isReading WRITE setReading NOTIFY readingChanged)
    /// posts of the open room the core has not taken yet
    Q_PROPERTY(int sending READ sending NOTIFY sendingChanged)
    Q_PROPERTY(bool privateMessages READ privateMessages NOTIFY roomsChanged)
    Q_PROPERTY(QVariantMap invite READ invite NOTIFY inviteChanged)
    /// Rooms to join: the built-in ones, a Kad search, friends' rooms
    Q_PROPERTY(qdonkey::RoomFinder* finder READ finder CONSTANT)
    Q_PROPERTY(bool gatewayChat READ gatewayChat CONSTANT)

public:
    /// CreateEd3kRoom flags
    enum Flag { Private = 1, Closed = 2, Moderated = 4 };
    Q_ENUM(Flag)

    explicit RoomsController(CoreClient* client, QObject* parent = nullptr);

    [[nodiscard]] RowModel* rooms() const { return m_rooms; }
    [[nodiscard]] RoomFinder* finder() const { return m_finder; }
    [[nodiscard]] RowModel* posts() const { return m_posts; }
    [[nodiscard]] RowModel* members() const { return m_members; }
    [[nodiscard]] QString currentRoom() const { return m_current; }
    [[nodiscard]] QVariantMap current() const;
    [[nodiscard]] bool isRunning() const { return m_running; }
    [[nodiscard]] bool isStarting() const { return m_starting; }
    [[nodiscard]] int totalUnread() const;
    [[nodiscard]] bool isReading() const { return m_reading; }
    void setReading(bool on);
    [[nodiscard]] int sending() const { return m_outbox->count(m_current); }
    /// The core's option: room members may invite it to a private chat (room.md §2.7)
    [[nodiscard]] bool privateMessages() const { return m_privateMessages; }
    /// The invite to ask about: {id, room, title, nick, anon}, {} none
    [[nodiscard]] QVariantMap invite() const { return m_invite; }
    /// As ChatController: rooms here are the core's own
    [[nodiscard]] static bool gatewayChat() { return false; }

    /// Show @p room's posts ("" closes)
    Q_INVOKABLE void open(const QString& room);
    /// @p withoutInfo: the user's yes to askWithoutInfo
    Q_INVOKABLE void send(const QString& text, const QString& replyTo = {}, bool withoutInfo = false);
    /// Changes the text of an own post of the open room (room.md §2.8)
    Q_INVOKABLE void edit(const QString& post, const QString& text);
    /// Takes an own post back (final)
    Q_INVOKABLE void retract(const QString& post);
    /// ed3k:room?... link (a link with s= is a credential: never logged)
    Q_INVOKABLE void join(const QString& link, const QString& nick);
    Q_INVOKABLE void createRoom(const QString& title, const QString& about, int flags, const QString& nick);
    Q_INVOKABLE void leave(const QString& room);
    Q_INVOKABLE void setNick(const QString& room, const QString& nick);
    Q_INVOKABLE void mute(const QString& room, const QString& memberId, bool on);
    /// Owner: largest file (bytes, 0 none), history (hours, posts), small files allowed
    Q_INVOKABLE void setLimits(const QString& room, qint64 mediaMax, int keepHours, int keepPosts, bool files);
    Q_INVOKABLE void setPrivateMessages(bool on);
    /// A private chat with a member of the open room (its row says `invites`)
    Q_INVOKABLE void startPrivateChat(const QString& memberKey);
    Q_INVOKABLE void acceptInvite(const QString& id);
    Q_INVOKABLE void declineInvite(const QString& id);
    /// Not now: asked again at the next app start
    Q_INVOKABLE void laterInvite(const QString& id);
    /// Own member key of the open room to the clipboard (a closed room: send it to a moderator)
    Q_INVOKABLE void copyMemberKey() const;

signals:
    void roomsChanged();
    void inviteChanged();
    void readingChanged();
    void sendingChanged();
    /// not sent: the text back to the input
    void sendRefused(const QString& room, const QString& text, const QString& replyTo);
    void currentChanged();
    /// not sent: the room info of a room with a secret isn't here yet (room.md §2.1); post anyway?
    void askWithoutInfo(const QString& room, const QString& text, const QString& replyTo);
    /// a post arrived in a room not on screen (for a banner)
    void postElsewhere(const QString& roomTitle, const QString& nick, const QString& text);
    /// a new post of another member who isn't muted, whatever is on screen
    void arrived(const QString& room, const QString& title, const QString& nick, const QString& text);
    /// what happened in the open room (Ed3kRooms::Notice, worded as on the desktop)
    void notice(const QString& text);
    void joined(const QString& room);

protected:
    void reload() override;
    void onPush(const eMule::Ipc::IpcMessage& msg) override;
    void onDisconnected() override;

private:
    /// The open room's posts: the newest first, so they show at once, then all
    void loadPosts();
    /// Those after the newest shown one
    void loadRecent();
    /// @p posts into the open room's list, in the order of sent (room.md §6)
    void showPosts(const QCborArray& posts, bool all);
    /// Remembers the open room's posts: shown at once when it is opened again
    void keepPosts();
    /// Asks for the posts of rooms not counted yet in this session: what came while the phone was away
    void countUnread();
    /// The open room's posts are read, if the user sees them
    void readShown();
    /// Unread column and total
    void showUnread(const QString& room);
    [[nodiscard]] bool isSeen(const QString& room) const;
    /// @p text nullopt: taken back
    void changePost(const QString& post, const std::optional<QString>& text);
    void applyRooms(const QCborValue& v);
    void applyMembers();
    void applyInvites(const QCborArray& invites);
    [[nodiscard]] QString myMemberKey() const;
    /// Ed3kRooms::Notice kind as text, "" for one the lists show already
    [[nodiscard]] QString noticeText(int kind, qint64 value, bool flag, const QString& who) const;

    RowModel* m_rooms = nullptr;
    RowModel* m_posts = nullptr;
    RowModel* m_members = nullptr;
    RoomFinder* m_finder = nullptr;
    RoomOutbox* m_outbox = nullptr;
    QString m_current;
    bool m_running = false;
    bool m_starting = false;
    bool m_privateMessages = false;
    QVariantMap m_invite;
    QSet<QString> m_invitesLater;   ///< answered or put off in this run
    UnreadPosts m_unread;
    QSet<QString> m_counted;   ///< rooms countUnread() has asked for
    QString m_countedAt;       ///< the core m_unread is of
    QHash<QString, QCborArray> m_kept;   ///< keepPosts(), by room; memory only
    bool m_reading = true;
    QTimer m_reloadDebounce;
    QTimer m_sortIn;           ///< m_latePosts come in bursts (history of other members)
    QCborArray m_latePosts;    ///< of the open room, older than its newest
    QSet<QString> m_loading;   ///< rooms whose whole list is on its way
    QString m_removedIn;    ///< room of the last posts removed, until its next post
};

} // namespace qdonkey
