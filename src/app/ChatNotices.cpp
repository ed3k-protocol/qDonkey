#include "app/ChatNotices.h"

#include "app/AppSettings.h"
#include "chat/ChatController.h"
#include "controllers/FriendsController.h"
#include "controllers/RoomsController.h"
#include "core/AppFront.h"
#include "core/Format.h"
#include "platform/Platform.h"

#include <QRegularExpression>

#include <utility>

namespace qdonkey {

namespace {

constexpr qsizetype kTextBytes = 600;   ///< more is cut by the system anyway

const QString kFriend = QStringLiteral("friend");
const QString kRoom = QStringLiteral("room");
const QString kGatewayRoom = QStringLiteral("gwroom");
const QString kRequests = QStringLiteral("requests");

/// "nick: text"
QString lineOf(const QString& nick, const QString& text)
{
    return nick.isEmpty() ? Format::smiled(text) : nick + QStringLiteral(": ") + Format::smiled(text);
}

} // namespace

ChatNotices::ChatNotices(FriendsController* friends, RoomsController* rooms, ChatController* chat, QObject* parent)
    : QObject(parent)
    , m_friends(friends)
    , m_rooms(rooms)
    , m_chat(chat)
    , m_post(&platform::notifyMessage)
    , m_clear(&platform::clearMessages)
{
    if (m_friends) {
        connect(m_friends, &FriendsController::arrived, this,
                [this](const QString& node, const QString& who, const QString& text) { arrived(kFriend, node, who, Format::smiled(text)); });
        connect(m_friends, &FriendsController::requested, this, [this](const QString& who) {
            arrived(kRequests, {}, tr("Friend request"), tr("%1 asks to become your friend").arg(who));
        });
        connect(m_friends, &FriendsController::currentChanged, this, &ChatNotices::clearShown);
    }
    if (m_rooms) {
        connect(m_rooms, &RoomsController::arrived, this,
                [this](const QString& room, const QString& title, const QString& nick, const QString& text) {
                    arrived(kRoom, room, title, lineOf(nick, text));
                });
        connect(m_rooms, &RoomsController::currentChanged, this, &ChatNotices::clearShown);
    }
    if (m_chat) {
        connect(m_chat, &ChatController::arrived, this,
                [this](const QString& room, const QString& title, const QString& nick, const QString& text) {
                    arrived(kGatewayRoom, room, title, lineOf(nick, text));
                });
        connect(m_chat, &ChatController::currentChanged, this, &ChatNotices::clearShown);
    }
    connect(&AppFront::instance(), &AppFront::changed, this, &ChatNotices::clearShown);
}

void ChatNotices::setSink(Post post, Clear clear)
{
    m_post = std::move(post);
    m_clear = std::move(clear);
}

QString ChatNotices::link(const QString& kind, const QString& id)
{
    return QStringLiteral("qdonkey://chat/") + kind + u'/' + id;
}

std::optional<ChatNotices::Target> ChatNotices::parse(const QUrl& url)
{
    if (url.scheme() != u"qdonkey" || url.host() != u"chat")
        return std::nullopt;
    const QStringList parts = url.path().split(u'/');   // "/kind/id"
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{32}$"));
    const QString kind = parts.value(1);
    const QString id = parts.value(2);
    if (kind == kRequests)
        return Target{kind, {}};
    if ((kind != kFriend && kind != kRoom && kind != kGatewayRoom) || !hex.match(id).hasMatch())
        return std::nullopt;
    return Target{kind, id};
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void ChatNotices::arrived(const QString& kind, const QString& id, const QString& title, const QString& text)
{
    const AppSettings& settings = AppSettings::instance();
    // in front the app shows a toast or the chat itself
    if (AppFront::instance().inFront() || !settings.notifyMessages())
        return;
    if (settings.notifyText())
        m_post(link(kind, id), title, Format::cut(text, kTextBytes));
    else
        m_post(link(kind, id), QStringLiteral("qDonkey"), kind == kRequests ? tr("Friend request") : tr("New message"));
}

void ChatNotices::clearShown()
{
    if (!AppFront::instance().inFront())
        return;
    if (m_friends) {
        m_clear(link(kRequests, {}));
        if (const QString id = m_friends->currentNode(); !id.isEmpty())
            m_clear(link(kFriend, id));
    }
    if (m_rooms && !m_rooms->currentRoom().isEmpty())
        m_clear(link(kRoom, m_rooms->currentRoom()));
    if (m_chat && !m_chat->currentRoom().isEmpty())
        m_clear(link(kGatewayRoom, m_chat->currentRoom()));
}

} // namespace qdonkey
