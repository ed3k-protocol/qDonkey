#pragma once

/// @file ChatNotices.h
/// @brief System notifications for chat messages while the app is away: friends, rooms of the
///        core, rooms at a gateway (chat-only mode), friend requests. A chat's notifications go
///        when it is read. Only what the running app gets; a closed app needs a push service
///        (docs/push-notifications-plan.md).

#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>
#include <optional>

namespace qdonkey {

class ChatController;
class FriendsController;
class RoomsController;

class ChatNotices : public QObject {
    Q_OBJECT

public:
    /// What a notification's tap opens. Requests: the friends list
    struct Target {
        QString kind;   ///< "friend", "room", "gwroom" or "requests"
        QString id;     ///< node or room, hex
    };
    using Post = std::function<void(const QString& chat, const QString& title, const QString& text)>;
    using Clear = std::function<void(const QString& chat)>;

    /// Any of the three may be null
    ChatNotices(FriendsController* friends, RoomsController* rooms, ChatController* chat, QObject* parent = nullptr);

    /// Instead of the system's notifications (tests)
    void setSink(Post post, Clear clear);

    /// The link of a chat: names the notification and is what a tap opens
    [[nodiscard]] static QString link(const QString& kind, const QString& id);
    /// nullopt: not such a link
    [[nodiscard]] static std::optional<Target> parse(const QUrl& url);

private:
    void arrived(const QString& kind, const QString& id, const QString& title, const QString& text);
    /// The chats on screen are read
    void clearShown();

    FriendsController* m_friends = nullptr;
    RoomsController* m_rooms = nullptr;
    ChatController* m_chat = nullptr;
    Post m_post;
    Clear m_clear;
};

} // namespace qdonkey
