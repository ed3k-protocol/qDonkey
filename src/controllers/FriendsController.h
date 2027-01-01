#pragma once

/// @file FriendsController.h
/// @brief ed3k friends (friend.md) and one-to-one chat (chat.md) of the core: list and requests
///        (1001-1005), sends and changes (1006), the core's chat log (1009, push 1058). The log is
///        what was said in the core's run, also while the phone was away; what was read is kept here.

#include "core/QmlInstance.h"
#include "controllers/PollingController.h"
#include "models/RowModel.h"

#include <QCborArray>
#include <QHash>
#include <QSet>
#include <QTimer>

#include <functional>
#include <optional>

namespace qdonkey {

class FriendsController : public PollingController, public QmlInstance<FriendsController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Friends)
    QML_SINGLETON
    /// Friends, and strangers who wrote: newest chat first
    Q_PROPERTY(qdonkey::RowModel* chats READ chats CONSTANT)
    /// Who asks to become a friend: {key, node, text, title}
    Q_PROPERTY(qdonkey::RowModel* requests READ requests CONSTANT)
    Q_PROPERTY(qdonkey::RowModel* messages READ messages CONSTANT)
    Q_PROPERTY(QString currentNode READ currentNode NOTIFY currentChanged)
    Q_PROPERTY(QVariantMap current READ current NOTIFY currentChanged)
    /// What a send waits for, "" nothing
    Q_PROPERTY(QString progress READ progress NOTIFY progressChanged)
    /// an own message of the open chat is on its way
    Q_PROPERTY(bool sending READ isSending NOTIFY sendingChanged)
    Q_PROPERTY(bool running READ isRunning NOTIFY chatsChanged)
    /// the core's node waits for the core to load
    Q_PROPERTY(bool starting READ isStarting NOTIFY chatsChanged)
    Q_PROPERTY(int totalUnread READ totalUnread NOTIFY chatsChanged)

public:
    explicit FriendsController(CoreClient* client, QObject* parent = nullptr);

    [[nodiscard]] RowModel* chats() const { return m_chats; }
    [[nodiscard]] RowModel* requests() const { return m_requests; }
    [[nodiscard]] RowModel* messages() const { return m_messages; }
    [[nodiscard]] QString currentNode() const { return m_current; }
    [[nodiscard]] QVariantMap current() const;
    [[nodiscard]] QString progress() const { return m_progress; }
    [[nodiscard]] bool isSending() const;
    [[nodiscard]] bool isRunning() const { return m_running; }
    [[nodiscard]] bool isStarting() const { return m_starting; }
    [[nodiscard]] int totalUnread() const;

    /// Show the chat with @p node ("" closes)
    Q_INVOKABLE void open(const QString& node);
    Q_INVOKABLE void send(const QString& text);
    /// Changes the text of an own message of the open chat (chat.md §2)
    Q_INVOKABLE void edit(const QString& message, const QString& text);
    /// Takes an own message back (final)
    Q_INVOKABLE void retract(const QString& message);
    /// Why a failed own message failed
    Q_INVOKABLE QString failureText(const QVariantMap& row) const;
    /// The core's log of that chat goes
    Q_INVOKABLE void clearChat(const QString& node);
    /// ed3k:friend?... link (may be a credential: never logged); @p text goes with its request
    Q_INVOKABLE void add(const QString& link, const QString& text);
    Q_INVOKABLE void remove(const QString& key);
    Q_INVOKABLE void answer(const QString& key, bool accept);
    /// The core's friend link to the clipboard; who has it can ask to be a friend
    Q_INVOKABLE void copyMyLink();

    /// One look at the chat log (closed-app check): news come as arrived(), then @p done
    void checkOnce(std::function<void()> done);

signals:
    void chatsChanged();
    void currentChanged();
    void progressChanged();
    void sendingChanged();
    /// a message in a chat not on screen
    void messageElsewhere(const QString& who, const QString& text);
    /// a new message of a peer, whatever is on screen; once per message
    void arrived(const QString& node, const QString& who, const QString& text);
    /// @p who asks to become a friend
    void requested(const QString& who);
    /// something to tell the user
    void notice(const QString& text);
    /// not sent: the text back to the input
    void sendRefused(const QString& node, const QString& text);

protected:
    void reload() override;
    void onPush(const eMule::Ipc::IpcMessage& msg) override;
    void onDisconnected() override;

private:
    /// As call(), a failure (ed3k::Error) worded as a notice
    void ask(eMule::Ipc::IpcMessage msg, std::function<void(const QCborValue&)> onOk = nullptr,
             std::function<void()> onFail = nullptr, QString (*words)(int) = &FriendsController::errorText);
    /// Another core than before: its own state
    void useCore();
    void loadLogs(std::function<void()> done = nullptr);
    /// Messages that came without a push (the link was down) while nobody looks
    void tellMissed();
    void setTold(const QString& node, qint64 at);
    void loadMessages();
    /// The chats are loaded once friends and logs are in
    void noteAnswered(bool& part);
    void onLogPush(const eMule::Ipc::IpcMessage& msg);
    /// @p text nullopt: taken back
    void change(const QString& message, const std::optional<QString>& text);
    void rebuild();
    void markRead(const QString& node);
    void setProgress(const QString& text);
    void loadRead();
    [[nodiscard]] int unreadOf(const QString& node) const;
    [[nodiscard]] QString coreId() const;
    /// Its name, else the start of its node ID
    [[nodiscard]] static QString titleOf(const QString& name, const QString& node);
    [[nodiscard]] static QString errorText(int error);
    [[nodiscard]] static QString addErrorText(int error);

    RowModel* m_chats = nullptr;
    RowModel* m_requests = nullptr;
    RowModel* m_messages = nullptr;
    QString m_current;
    QHash<QString, int> m_asked;   ///< messages the core has not answered yet, by node
    bool m_friendsIn = false;
    bool m_logsIn = false;
    QString m_progress;
    bool m_running = false;
    bool m_starting = false;
    int m_editSecs = 0;
    int m_retractSecs = 0;
    QCborArray m_friends;                   ///< as the core sent them
    QHash<QString, QCborMap> m_logs;        ///< by node: GetEd3kChatLog's chats
    QString m_core;                         ///< whose data this is
    QHash<QString, qint64> m_read;          ///< by node: `at` of the newest read
    QHash<QString, qint64> m_told;          ///< by node: `at` of the newest told by arrived()
    QSet<qint64> m_changes;                 ///< own changes on their way
    bool m_stale = true;                    ///< the open chat may have missed pushes
    QTimer m_reloadDebounce;
};

} // namespace qdonkey
