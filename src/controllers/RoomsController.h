#pragma once

/// @file RoomsController.h
/// @brief ed3k rooms (room.md) through the core: list (1120), posts (1121), join / create /
///        leave / nick / post, live pushes 1160-1164; post media state (push 1166) and the
///        owner's limits (1250). Unread counts kept here. Media bytes: RoomMediaController.

#include "core/QmlInstance.h"
#include "controllers/PollingController.h"
#include "models/RowModel.h"

#include <QHash>
#include <QTimer>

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
    Q_PROPERTY(int totalUnread READ totalUnread NOTIFY roomsChanged)

public:
    /// CreateEd3kRoom flags
    enum Flag { Private = 1, Closed = 2, Moderated = 4 };
    Q_ENUM(Flag)

    explicit RoomsController(CoreClient* client, QObject* parent = nullptr);

    [[nodiscard]] RowModel* rooms() const { return m_rooms; }
    [[nodiscard]] RowModel* posts() const { return m_posts; }
    [[nodiscard]] RowModel* members() const { return m_members; }
    [[nodiscard]] QString currentRoom() const { return m_current; }
    [[nodiscard]] QVariantMap current() const;
    [[nodiscard]] bool isRunning() const { return m_running; }
    [[nodiscard]] int totalUnread() const;

    /// Show @p room's posts ("" closes)
    Q_INVOKABLE void open(const QString& room);
    Q_INVOKABLE void send(const QString& text, const QString& replyTo = {});
    /// ed3k:room?... link (a link with s= is a credential: never logged)
    Q_INVOKABLE void join(const QString& link, const QString& nick);
    Q_INVOKABLE void createRoom(const QString& title, const QString& about, int flags, const QString& nick);
    Q_INVOKABLE void leave(const QString& room);
    Q_INVOKABLE void setNick(const QString& room, const QString& nick);
    Q_INVOKABLE void mute(const QString& room, const QString& memberId, bool on);
    /// Owner: largest file (bytes, 0 none), history (hours, posts), small files allowed
    Q_INVOKABLE void setLimits(const QString& room, qint64 mediaMax, int keepHours, int keepPosts, bool files);
    /// Own member key of the open room to the clipboard (a closed room: send it to a moderator)
    Q_INVOKABLE void copyMemberKey() const;

signals:
    void roomsChanged();
    void currentChanged();
    /// a post arrived in a room not on screen (for a banner)
    void postElsewhere(const QString& roomTitle, const QString& nick, const QString& text);
    /// what happened in the open room (Ed3kRooms::Notice, worded as on the desktop)
    void notice(const QString& text);
    void joined(const QString& room);

protected:
    void reload() override;
    void onPush(const eMule::Ipc::IpcMessage& msg) override;
    void onDisconnected() override;

private:
    void loadPosts();
    void applyRooms(const QCborValue& v);
    void applyMembers();
    [[nodiscard]] QString myMemberKey() const;
    /// Ed3kRooms::Notice kind as text, "" for one the lists show already
    [[nodiscard]] QString noticeText(int kind, qint64 value, bool flag, const QString& who) const;

    RowModel* m_rooms = nullptr;
    RowModel* m_posts = nullptr;
    RowModel* m_members = nullptr;
    QString m_current;
    bool m_running = false;
    QHash<QString, int> m_unread;
    QTimer m_reloadDebounce;
};

} // namespace qdonkey
