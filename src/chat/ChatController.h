#pragma once

/// @file ChatController.h
/// @brief Chat-only mode (docs/gateway-extension.md): ed3k rooms held at a public room
///        gateway (gateway.md) by the phone's leaf node, no own core. Member keys (one per room)
///        stay here, in the secret store with the room links; posts are signed and sealed here.
///        The rooms' state (generation keys, history: packmule ED3K_STATE_GW_ROOMS) is kept
///        in a file sealed with a key from the secret store. A new account's puzzle is solved
///        off-thread.

#include "chat/RoomFinder.h"
#include "core/QmlInstance.h"
#include "core/RoomReads.h"
#include "models/RowModel.h"

#include <QByteArray>
#include <QCborMap>
#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <atomic>
#include <memory>
#include <optional>

#ifdef QDONKEY_HAVE_PACKMULE
#pragma push_macro("emit")
#undef emit
#include "ed3k.hpp"
#pragma pop_macro("emit")
#endif

namespace qdonkey {

class ChatController : public QObject, public QmlInstance<ChatController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Chat)
    QML_SINGLETON
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QString gateway READ gateway NOTIFY settingsChanged)
    Q_PROPERTY(QString defaultGateway READ defaultGateway CONSTANT)
    Q_PROPERTY(QString nick READ nick WRITE setNick NOTIFY settingsChanged)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString stateText READ stateText NOTIFY stateChanged)
    Q_PROPERTY(double puzzleProgress READ puzzleProgress NOTIFY stateChanged)
    /// Tries so far, the usual number and the usual time at this phone's speed
    Q_PROPERTY(QString puzzleText READ puzzleText NOTIFY stateChanged)
    Q_PROPERTY(int roomsMax READ roomsMax NOTIFY stateChanged)
    Q_PROPERTY(qdonkey::RowModel* rooms READ rooms CONSTANT)
    Q_PROPERTY(qdonkey::RowModel* posts READ posts CONSTANT)
    Q_PROPERTY(qdonkey::RowModel* members READ members CONSTANT)
    Q_PROPERTY(QString currentRoom READ currentRoom NOTIFY currentChanged)
    Q_PROPERTY(QVariantMap current READ current NOTIFY currentChanged)
    /// the open room is on screen: its posts are read
    Q_PROPERTY(bool reading READ isReading WRITE setReading NOTIFY readingChanged)
    /// a post of the open room the gateway has not taken yet
    Q_PROPERTY(bool sending READ isSending NOTIFY sendingChanged)
    Q_PROPERTY(bool privateMessages READ privateMessages WRITE setPrivateMessages NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap invite READ invite NOTIFY inviteChanged)
    /// Rooms to join: the built-in ones and a Kad search by the phone's own node
    Q_PROPERTY(qdonkey::RoomFinder* finder READ finder CONSTANT)
    Q_PROPERTY(bool gatewayChat READ gatewayChat CONSTANT)

public:
    /// Off: no gateway set or stopped; Puzzle: a new account's puzzle is being solved
    enum class State { Off, Connecting, Puzzle, Ready, Down };
    Q_ENUM(State)

    explicit ChatController(QObject* parent);
    ~ChatController() override;

    [[nodiscard]] static bool available();
    [[nodiscard]] QString gateway() const { return m_gateway; }
    /// Filled in at first; the node ID pins it whatever the name resolves to
    [[nodiscard]] static QString defaultGateway();
    [[nodiscard]] QString nick() const { return m_nick; }
    void setNick(const QString& nick);
    [[nodiscard]] State state() const { return m_state; }
    [[nodiscard]] QString stateText() const;
    [[nodiscard]] double puzzleProgress() const { return m_puzzleProgress; }
    [[nodiscard]] QString puzzleText() const;
    [[nodiscard]] int roomsMax() const { return m_roomsMax; }
    [[nodiscard]] RowModel* rooms() const { return m_roomRows; }
    [[nodiscard]] RoomFinder* finder() const { return m_finder; }
    [[nodiscard]] RowModel* posts() const { return m_postRows; }
    [[nodiscard]] RowModel* members() const { return m_memberRows; }
    [[nodiscard]] QString currentRoom() const { return m_current; }
    [[nodiscard]] QVariantMap current() const;
    [[nodiscard]] bool isReading() const { return m_reading; }
    void setReading(bool on);
    [[nodiscard]] bool isSending() const { return m_unsent.value(m_current) > 0; }
    /// Room members may invite us to a private chat (room.md §2.7); default off
    [[nodiscard]] bool privateMessages() const { return m_privateMessages; }
    void setPrivateMessages(bool on);
    /// The invite to ask about: {id, room, title, nick, sealed}, {} none
    [[nodiscard]] QVariantMap invite() const;
    /// Chats go through a gateway: the dialogs say what it reads
    [[nodiscard]] static bool gatewayChat() { return true; }

    /// "<node ID hex>@host:port" of a room gateway, host an IP or a DNS name (looked up at every dial); false when malformed. Connects at once.
    Q_INVOKABLE bool setGateway(const QString& text);
    /// Connects to the gateway set and holds the rooms kept (once per run; again: reconnect)
    Q_INVOKABLE void start();
    /// Closes the exchange (the gateway keeps the holds) and lets the leaf sleep
    Q_INVOKABLE void stop();
    /// Holds the room of an ed3k:room link (a credential: never logged). @p admit: an
    /// "ed3k-admit:" code a moderator gave for this phone's member key, "" none.
    Q_INVOKABLE void join(const QString& link, const QString& nick, const QString& admit = {});
    /// Takes an "ed3k-admit:" code for a held room and holds it again with it
    Q_INVOKABLE void importAdmit(const QString& text);
    Q_INVOKABLE void leave(const QString& room);
    Q_INVOKABLE void setRoomNick(const QString& room, const QString& nick);
    /// Show @p room's posts ("" closes)
    Q_INVOKABLE void open(const QString& room);
    /// Not connected: it goes out once the gateway is there, also after an app restart (packmule keeps it).
    /// @p withoutInfo: the user's yes to askWithoutInfo
    Q_INVOKABLE void send(const QString& text, const QString& replyTo = {}, bool withoutInfo = false);
    /// Changes the text of an own post of the open room (room.md §2.8)
    Q_INVOKABLE void edit(const QString& post, const QString& text);
    /// Takes an own post back (final), a moderator a member's too
    Q_INVOKABLE void retract(const QString& post);
    /// A private room with a member of the open room (its row says `invites`)
    Q_INVOKABLE void startPrivateChat(const QString& memberKey);
    Q_INVOKABLE void acceptInvite(const QString& id);
    Q_INVOKABLE void declineInvite(const QString& id);
    /// Not now: asked again at the next app start
    Q_INVOKABLE void laterInvite(const QString& id);
    /// This phone's member key of @p room (base32, what a moderator admits) to the clipboard
    Q_INVOKABLE void copyMemberKey(const QString& room) const;
    /// This phone's identity in @p room as ed3k:member link (core/utils/RoomIdentity.h): a secret
    [[nodiscard]] Q_INVOKABLE QString identityLink(const QString& room) const;
    Q_INVOKABLE void copyIdentity(const QString& room) const;
    /// The identities of an ed3k:member link or of a pair code (codes with commas): [{code, title,
    /// nick, private, state: "new", "same" (held), "nick" (held, another nick), "other" (the room is held as another member)}]
    [[nodiscard]] Q_INVOKABLE QVariantList readIdentities(const QString& text) const;
    /// Holds the rooms of these codes under their member keys; an "other" is replaced
    Q_INVOKABLE void importIdentities(const QStringList& codes);

signals:
    void settingsChanged();
    void stateChanged();
    void currentChanged();
    void readingChanged();
    void sendingChanged();
    /// not sent, the reason comes as notice(): the text back to the input
    void sendRefused(const QString& room, const QString& text, const QString& replyTo);
    /// not sent: the room info of a room with a secret isn't here yet (room.md §2.1); post anyway?
    void askWithoutInfo(const QString& room, const QString& text, const QString& replyTo);
    void inviteChanged();
    /// what happened, for a toast
    void notice(const QString& text);
    void joined(const QString& room);
    void identitiesImported(int rooms);
    /// a new post of another member, whatever is on screen
    void arrived(const QString& room, const QString& title, const QString& nick, const QString& text);

private:
    struct Member {
        QString nick;
        QByteArray id;   ///< 16 bytes, what a room shows
        bool invites = false;   ///< takes private chat invites
    };
    /// An open private chat invite (room.md §2.7)
    struct Invite {
        QString id, room, nick;
        QByteArray author;   ///< member key
        QString link;        ///< a credential: never logged
        qint64 sent = 0;
    };
    struct Held {
        QString link;
        QByteArray seed;     ///< member key seed (32): leaves the phone only as identityLink()
        QByteArray key;      ///< public member key (32)
        QString nick;
        QByteArray admit;    ///< RoomItem bytes, empty none
        QString title, about;
        bool hasInfo = false;   ///< its room info came
        bool closed = false;
        bool moderated = false;
        bool joined = false;
        bool keyMissing = false;
        bool notAdmitted = false;
        bool banned = false;
        QSet<QByteArray> mods;
        QHash<QByteArray, Member> members;   ///< by member key
        QList<QCborMap> posts;               ///< by postOrder(), oldest first, capped; with the changes (§2.8) as they came
        QSet<QString> postIds;
        quint32 editSecs = 900, retractSecs = 3600;   ///< room.md §2.8; the suggested ones
        QByteArray chatPeer;   ///< a private chat: the other's member key in `chatFrom`
        QString chatFrom;
    };

    void onEvent(const void* ev);
    void onGatewayEvent(const void* ev);
#ifdef QDONKEY_HAVE_PACKMULE
    /// Holds @p link as a room with a new member key; its hex, empty: refused (@p why)
    QString holdNew(::ed3k::Engine& e, ::ed3k::Now now, const QString& link, const QString& nick, QString* why);
#endif
    /// The room hex held for the room of @p link, whatever its name; empty: none
    [[nodiscard]] QString heldRoom(const QString& link) const;
    void dropInvite(const QString& id);
    void answeredInvite(const Invite& inv, bool declined);
    void onAppStateChanged(Qt::ApplicationState state);
    void setState(State s, const QString& why = {});
    bool hold(const QString& room, Held& h);
    void connectGateway();
    /// Dials it at the addresses found
    void dialGateway(const QByteArray& id, quint16 port, const QList<QHostAddress>& ips);
    void scheduleReconnect();
    /// Nothing heard over the leaf's socket: a new one, then the gateway again
    void renewLink();
    /// Asks how many posts of @p room the gateway has not taken yet
    void readUnsent(const QString& room);
    /// Posts wait too long for their answer: is the link dead?
    void onSlowSend();
    void solvePuzzle(const QByteArray& gateway, quint32 epoch, quint32 bits);
    void loadRooms();
    void saveRooms() const;
    void loadState();
    void saveState();
    /// @p text nullopt: taken back
    void changePost(const QString& post, const std::optional<QString>& text);
    /// Reads the room's windows (§2.8) and shows its posts by them
    void readEditLimits(const QString& room);
    /// §2.8: whether @p change counts for @p target
    [[nodiscard]] static bool changeCounts(const Held& h, const QCborMap& change, const QCborMap& target);
    /// §2.8: @p member (base32) as a moderator may take back a post of @p author
    [[nodiscard]] static bool mayRetract(const Held& h, const QString& member, const QString& author);
    /// The post a change changes, empty: none held, or it doesn't count
    [[nodiscard]] static QCborMap targetOf(const Held& h, const QCborMap& change);
    /// A change not shown itself (room.md §2.8): it counts, or its target isn't held.
    [[nodiscard]] static bool hiddenChange(const Held& h, const QCborMap& post);
    /// @p post with its changes
    [[nodiscard]] static QCborMap shownPost(const Held& h, const QCborMap& post);
    [[nodiscard]] static QCborArray shownPosts(const Held& h);
    /// The open room's list: its posts, and those a core or an earlier run had (RoomHistory)
    void showPosts();
    /// Posts of m_toKeep into RoomHistory
    void keepPosts();
    void updateRoomRow(const QString& room);
    /// The open room is on screen, the user sees it
    [[nodiscard]] bool isSeen(const QString& room) const;
    void readShown();
    void applyMembers();
    [[nodiscard]] QCborMap roomRow(const QString& room, const Held& h) const;

    RowModel* m_roomRows = nullptr;
    RowModel* m_postRows = nullptr;
    RowModel* m_memberRows = nullptr;
    RoomFinder* m_finder = nullptr;
    QStringList m_gatewayNodes;    ///< "<node hex>@ip:port" as dialled last: also the way into Kad
    QMap<QString, Held> m_rooms;   ///< by room hex
    UnreadPosts m_unread;
    bool m_reading = true;
    QString m_current;
    QString m_gateway;
    QString m_nick;
    bool m_privateMessages = false;
    QList<Invite> m_invites;
    QSet<QString> m_invitesLater;
    State m_state = State::Off;
    QString m_why;
    double m_puzzleProgress = 0;
    double m_puzzleTried = 0;
    double m_puzzleExpected = 0;   ///< 2^bits: tries on average
    qint64 m_puzzleMs = 0;         ///< for m_puzzleTried
    QString m_step;                ///< of State::Connecting; empty: the gateway is dialled
    int m_roomsMax = 0;
    bool m_started = false;
    bool m_stateDirty = false;
    int m_backoffMs = 0;
    QTimer m_reconnect;
    QHash<QString, int> m_unsent;   ///< by room: posts not taken yet, none 0
    QTimer m_slowSend;
    bool m_wasAway = false;         ///< the app was suspended since it was last active
    bool m_slowTwice = false;       ///< no answer, but the socket is alive
    QSet<QString> m_toKeep;         ///< rooms with posts RoomHistory lacks
    QTimer m_keep;
    QTimer m_sortIn;                ///< late posts of the open room, shown in one go
    int m_lookup = -1;   ///< running QHostInfo lookup of the gateway's name
    QTimer m_saveTimer;
    std::shared_ptr<std::atomic<bool>> m_puzzleCancel;
};

} // namespace qdonkey
