#include "controllers/FriendsController.h"

#include "core/CoreClient.h"
#include "core/Format.h"
#include "models/RowModel.h"

#include "IpcProtocol.h"

#include <QCborArray>
#include <QCborMap>
#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QPointer>
#include <QSettings>

#include <algorithm>
#include <tuple>
#include <utility>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

/// presence looks change the list in bursts: one reload
constexpr int kDebounceMs = 400;
/// one message (chat.md §2)
constexpr qsizetype kMessageBytes = 4096;

} // namespace

FriendsController::FriendsController(CoreClient* client, QObject* parent)
    : PollingController(client, 0, parent)
    , m_chats(new RowModel(QStringLiteral("node"),
                           {QStringLiteral("node"), QStringLiteral("key"), QStringLiteral("title"),
                            QStringLiteral("isFriend"), QStringLiteral("mutual"), QStringLiteral("asking"),
                            QStringLiteral("lastSeen"), QStringLiteral("lastText"), QStringLiteral("lastMine"),
                            QStringLiteral("lastRetracted"), QStringLiteral("lastAt"), QStringLiteral("unread")},
                           this))
    , m_requests(new RowModel(QStringLiteral("key"),
                              {QStringLiteral("key"), QStringLiteral("node"), QStringLiteral("text"),
                               QStringLiteral("title")}, this))
    , m_messages(new RowModel(QStringLiteral("id"),
                              {QStringLiteral("id"), QStringLiteral("sent"), QStringLiteral("mine"),
                               QStringLiteral("text"), QStringLiteral("state"), QStringLiteral("edited"),
                               QStringLiteral("retracted"), QStringLiteral("changeable")}, this))
{
    m_reloadDebounce.setSingleShot(true);
    m_reloadDebounce.setInterval(kDebounceMs);
    connect(&m_reloadDebounce, &QTimer::timeout, this, &FriendsController::refresh);
    m_requests->setDecorator([](QVariantMap& row) {
        row.insert(QStringLiteral("title"), titleOf({}, row.value(QStringLiteral("node")).toString()));
    });
    m_messages->setDecorator([](QVariantMap& row) {
        // a row's key is `at`: a sender may use an id twice, and ids don't fit a JS number
        row.insert(QStringLiteral("message"), row.value(QStringLiteral("id")));
        // taken out: milliseconds here, seconds in a room's rows (PostMenu reads `at` of those)
        const qint64 atMs = row.take(QStringLiteral("at")).toLongLong();
        row.insert(QStringLiteral("id"), QString::number(atMs));
        row.insert(QStringLiteral("sent"), atMs / 1000);
        // the peer has it, in one message
        row.insert(QStringLiteral("changeable"), row.value(QStringLiteral("state")).toInt() == 1
                                                     && row.value(QStringLiteral("whole")).toBool());
    });
}

QVariantMap FriendsController::current() const
{
    QVariantMap row = m_chats->byKey(m_current);
    if (!m_current.isEmpty() && row.isEmpty())
        row.insert(QStringLiteral("title"), titleOf({}, m_current));
    row.insert(QStringLiteral("editSecs"), m_editSecs);
    row.insert(QStringLiteral("retractSecs"), m_retractSecs);
    return row;
}

int FriendsController::totalUnread() const
{
    int n = m_requests->count();
    for (auto it = m_logs.cbegin(); it != m_logs.cend(); ++it)
        n += unreadOf(it.key());
    return n;
}

void FriendsController::open(const QString& node)
{
    if (!m_current.isEmpty() && m_current != node && client()->isConnected()) {
        IpcMessage msg(IpcMsgType::EndEd3kChat);
        msg.append(m_current);
        client()->request(std::move(msg));
    }
    m_current = node;
    m_messages->clear();
    setProgress({});
    if (!node.isEmpty())
        markRead(node);
    rebuild();
    loadMessages();
}

void FriendsController::send(const QString& text)
{
    const QString t = text.trimmed();
    if (m_current.isEmpty() || t.isEmpty())
        return;
    IpcMessage msg(IpcMsgType::SendEd3kChat);
    msg.append(m_current);
    msg.append(t);
    // shown by PushEd3kChatLog
    const QString node = m_current;
    ask(std::move(msg), nullptr, [this, node, t] { emit sendRefused(node, t); });
}

void FriendsController::edit(const QString& message, const QString& text)
{
    const QString t = Format::cut(text.trimmed(), kMessageBytes);
    if (!t.isEmpty() && t != m_messages->byKey(message).value(QStringLiteral("text")).toString())
        change(message, t);
}

void FriendsController::retract(const QString& message)
{
    change(message, std::nullopt);
}

QString FriendsController::failureText(const QVariantMap& row) const
{
    // ED3K_ASK_*, wording as the desktop's Messages page
    const int retry = row.value(QStringLiteral("retryAfter")).toInt();
    switch (row.value(QStringLiteral("why")).toInt()) {
    case 1:  return tr("Not delivered: the peer does not chat");
    case 2:  return retry > 0 ? tr("Not delivered: refused, try again in %1 s").arg(retry) : tr("Not delivered: refused");
    case 3:  return tr("Not delivered: not reachable");
    default: return tr("Not delivered");
    }
}

void FriendsController::clearChat(const QString& node)
{
    IpcMessage msg(IpcMsgType::EndEd3kChat);
    msg.append(node);
    msg.append(true);
    ask(std::move(msg));
}

void FriendsController::add(const QString& link, const QString& text)
{
    IpcMessage msg(IpcMsgType::AddEd3kFriend);
    msg.append(link.trimmed());
    msg.append(text.trimmed());
    ask(std::move(msg), [this](const QCborValue&) { refresh(); }, nullptr, &FriendsController::addErrorText);
}

void FriendsController::remove(const QString& key)
{
    IpcMessage msg(IpcMsgType::RemoveEd3kFriend);
    msg.append(key);
    ask(std::move(msg), [this](const QCborValue&) { refresh(); });
}

void FriendsController::answer(const QString& key, bool accept)
{
    IpcMessage msg(IpcMsgType::AnswerEd3kFriendRequest);
    msg.append(key);
    msg.append(accept);
    ask(std::move(msg), [this](const QCborValue&) { refresh(); });
}

void FriendsController::copyMyLink()
{
    // the core's nick goes along as its name
    call(IpcMessage(IpcMsgType::GetPreferences), [this](const QCborValue& v) {
        IpcMessage msg(IpcMsgType::GetEd3kMyFriendLink);
        msg.append(true);   // with `r`: whoever gets it can ask to be added
        msg.append(v.toMap().value(QStringLiteral("nick")).toString());
        ask(std::move(msg), [this](const QCborValue& link) {
            if (QClipboard* clip = QGuiApplication::clipboard()) {
                clip->setText(link.toString());
                emit notice(tr("Friend link copied. Whoever has it can ask to be your friend."));
            }
        });
    });
}

// ---------------------------------------------------------------------------
// Protected
// ---------------------------------------------------------------------------

void FriendsController::reload()
{
    if (coreId() != m_core) {
        m_core = coreId();
        m_friends = {};
        m_logs.clear();
        m_changes.clear();
        m_requests->clear();
        loadRead();
        open({});
    }
    call(IpcMessage(IpcMsgType::GetEd3kFriends), [this](const QCborValue& v) {
        const QCborMap m = v.toMap();
        m_running = m.value(QStringLiteral("running")).toBool();
        m_friends = m.value(QStringLiteral("friends")).toArray();
        m_requests->setRows(m.value(QStringLiteral("requests")).toArray());
        rebuild();
    });
    IpcMessage log(IpcMsgType::GetEd3kChatLog);
    log.append(QString());
    // a core without ed3k has none: no error
    client()->request(std::move(log), [self = QPointer(this)](const IpcMessage& r) {
        if (!self || !CoreClient::ok(r))
            return;
        self->m_logs.clear();
        const QCborArray chats = r.fieldMap(1).value(QStringLiteral("chats")).toArray();
        for (const QCborValue& v : chats)
            self->m_logs.insert(v.toMap().value(QStringLiteral("node")).toString(), v.toMap());
        if (!self->m_current.isEmpty())
            self->markRead(self->m_current);
        self->rebuild();
    });
    if (std::exchange(m_stale, false))
        loadMessages();
}

void FriendsController::onPush(const IpcMessage& msg)
{
    switch (msg.type()) {
    case IpcMsgType::PushEd3kFriendsChanged:
        m_reloadDebounce.start();
        break;
    case IpcMsgType::PushEd3kFriendRequest:
        emit notice(tr("%1 asks to become your friend").arg(titleOf({}, msg.fieldString(1))));
        m_reloadDebounce.start();
        break;
    case IpcMsgType::PushEd3kChatLog:
        onLogPush(msg);
        break;
    case IpcMsgType::PushEd3kChatState:
        // ChatConnectProgress of a look: 2 searching, 3 found
        if (msg.fieldString(0) == m_current)
            setProgress(msg.fieldInt(1) == 2 ? tr("Looking for the friend...") : QString());
        break;
    case IpcMsgType::PushEd3kChatSent:
        m_changes.remove(msg.fieldInt(1));
        break;
    case IpcMsgType::PushEd3kChatFailed:
        // a message that failed shows it; a change has no row of its own
        if (m_changes.remove(msg.fieldInt(1)))
            emit notice(tr("The message was not changed: the peer did not get it"));
        break;
    default:
        break;
    }
}

void FriendsController::onDisconnected()
{
    m_reloadDebounce.stop();
    m_changes.clear();
    m_stale = true;
    setProgress({});
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void FriendsController::ask(IpcMessage msg, std::function<void(const QCborValue&)> onOk, std::function<void()> onFail,
                            QString (*words)(int))
{
    client()->request(std::move(msg), [self = QPointer(this), onOk = std::move(onOk), onFail = std::move(onFail), words](const IpcMessage& r) {
        if (!self)
            return;
        if (CoreClient::ok(r)) {
            if (onOk)
                onOk(CoreClient::data(r));
            return;
        }
        if (onFail)
            onFail();
        emit self->notice(!r.isValid() || r.type() == IpcMsgType::Error
                              ? CoreClient::errorText(r)
                              : words(int(r.fieldMap(1).value(QStringLiteral("error")).toInteger())));
    });
}

void FriendsController::loadMessages()
{
    if (m_current.isEmpty())
        return;
    IpcMessage msg(IpcMsgType::GetEd3kChatLog);
    msg.append(m_current);
    const QString node = m_current;
    client()->request(std::move(msg), [self = QPointer(this), node](const IpcMessage& r) {
        if (!self || node != self->m_current || !CoreClient::ok(r))
            return;
        const QCborMap m = r.fieldMap(1);
        self->m_editSecs = int(m.value(QStringLiteral("editSecs")).toInteger());
        self->m_retractSecs = int(m.value(QStringLiteral("retractSecs")).toInteger());
        self->m_messages->setRows(m.value(QStringLiteral("messages")).toArray());
        emit self->currentChanged();
    });
}

void FriendsController::onLogPush(const IpcMessage& msg)
{
    const QString node = msg.fieldString(0);
    const QCborMap entry = msg.fieldMap(2);
    const bool isNew = msg.fieldBool(3);
    if (entry.isEmpty()) {   // cleared, here or by another client
        m_logs.remove(node);
        if (node == m_current)
            m_messages->clear();
        rebuild();
        return;
    }
    const QCborValue at = entry.value(QStringLiteral("at"));
    const bool arrived = isNew && !entry.value(QStringLiteral("mine")).toBool();
    QCborMap chat = m_logs.value(node);
    chat.insert(QStringLiteral("node"), node);
    chat.insert(QStringLiteral("name"), msg.fieldString(1));
    if (isNew || chat.value(QStringLiteral("last")).toMap().value(QStringLiteral("at")) == at)
        chat.insert(QStringLiteral("last"), entry);
    if (arrived) {
        QCborArray arrivals = chat.value(QStringLiteral("arrivals")).toArray();
        arrivals.append(at);
        chat.insert(QStringLiteral("arrivals"), arrivals);
    }
    m_logs.insert(node, chat);
    if (node == m_current) {
        if (isNew || m_messages->indexOf(QString::number(at.toInteger())) >= 0)
            m_messages->mergeRows(QCborArray{entry});
        if (entry.value(QStringLiteral("state")).toInteger() != 0)
            setProgress({});
        markRead(node);
    }
    rebuild();
    if (arrived && node != m_current)
        emit messageElsewhere(titleOf(msg.fieldString(1), node), entry.value(QStringLiteral("text")).toString());
}

void FriendsController::change(const QString& message, const std::optional<QString>& text)
{
    const QVariantMap row = m_messages->byKey(message);
    if (m_current.isEmpty() || row.isEmpty())
        return;
    IpcMessage msg(IpcMsgType::SendEd3kChat);
    msg.append(m_current);
    msg.append(text.value_or(QString()));
    msg.append(row.value(QStringLiteral("message")).toLongLong());
    msg.append(!text.has_value());
    // the message comes back changed as PushEd3kChatLog once the peer has it
    client()->request(std::move(msg), [self = QPointer(this)](const IpcMessage& r) {
        if (!self)
            return;
        if (CoreClient::ok(r)) {
            self->m_changes.insert(r.fieldArray(1).at(0).toInteger());
        } else if (r.isValid()) {
            emit self->notice(tr("Not changed: %1").arg(r.type() == IpcMsgType::Error
                                                            ? CoreClient::errorText(r)
                                                            : errorText(int(r.fieldMap(1).value(QStringLiteral("error")).toInteger()))));
        }
    });
}

void FriendsController::rebuild()
{
    QHash<QString, QCborMap> rows;
    for (const QCborValue& v : std::as_const(m_friends)) {
        QCborMap m = v.toMap();
        m.insert(QStringLiteral("isFriend"), true);
        rows.insert(m.value(QStringLiteral("node")).toString(), m);
    }
    for (auto it = m_logs.cbegin(); it != m_logs.cend(); ++it) {
        const QCborMap last = it->value(QStringLiteral("last")).toMap();
        QCborMap& m = rows[it.key()];   // a stranger who wrote has no friend row
        m.insert(QStringLiteral("node"), it.key());
        if (m.value(QStringLiteral("name")).toString().isEmpty())
            m.insert(QStringLiteral("name"), it->value(QStringLiteral("name")));
        m.insert(QStringLiteral("lastText"), last.value(QStringLiteral("text")));
        m.insert(QStringLiteral("lastMine"), last.value(QStringLiteral("mine")));
        m.insert(QStringLiteral("lastRetracted"), last.value(QStringLiteral("retracted")));
        m.insert(QStringLiteral("lastAt"), last.value(QStringLiteral("at")));
    }
    QList<QCborMap> sorted;
    sorted.reserve(rows.size());
    for (auto it = rows.begin(); it != rows.end(); ++it) {
        it->insert(QStringLiteral("title"), titleOf(it->value(QStringLiteral("name")).toString(), it.key()));
        it->insert(QStringLiteral("unread"), unreadOf(it.key()));
        sorted.append(*it);
    }
    std::ranges::sort(sorted, [](const QCborMap& a, const QCborMap& b) {
        const auto rank = [](const QCborMap& m) {
            return std::tuple(-m.value(QStringLiteral("lastAt")).toInteger(), m.value(QStringLiteral("title")).toString().toLower(),
                              m.value(QStringLiteral("node")).toString());
        };
        return rank(a) < rank(b);
    });
    QCborArray list;
    for (const QCborMap& m : std::as_const(sorted))
        list.append(m);
    m_chats->setRows(list);
    emit chatsChanged();
    emit currentChanged();
}

void FriendsController::markRead(const QString& node)
{
    const QCborArray arrivals = m_logs.value(node).value(QStringLiteral("arrivals")).toArray();
    const qint64 newest = arrivals.isEmpty() ? 0 : arrivals.last().toInteger();
    if (newest <= m_read.value(node))
        return;
    m_read.insert(node, newest);
    // only of chats the core still has
    QVariantMap keep;
    for (auto it = m_read.cbegin(); it != m_read.cend(); ++it)
        if (m_logs.contains(it.key()))
            keep.insert(it.key(), it.value());
    QSettings().setValue(QStringLiteral("friends/%1/read").arg(m_core), keep);
}

void FriendsController::setProgress(const QString& text)
{
    if (text == m_progress)
        return;
    m_progress = text;
    emit progressChanged();
}

void FriendsController::loadRead()
{
    m_read.clear();
    const QVariantMap kept = QSettings().value(QStringLiteral("friends/%1/read").arg(m_core)).toMap();
    for (auto it = kept.cbegin(); it != kept.cend(); ++it)
        m_read.insert(it.key(), it.value().toLongLong());
}

int FriendsController::unreadOf(const QString& node) const
{
    const qint64 read = m_read.value(node);
    const QCborArray arrivals = m_logs.value(node).value(QStringLiteral("arrivals")).toArray();
    return int(std::ranges::count_if(arrivals, [read](const QCborValue& at) { return at.toInteger() > read; }));
}

QString FriendsController::coreId() const
{
    QString id = client()->host() + u':' + QString::number(client()->port());
    return id.replace(u'/', u'_').replace(u':', u'_');
}

QString FriendsController::titleOf(const QString& name, const QString& node)
{
    return name.isEmpty() ? tr("ed3k %1").arg(node.left(8)) : name;
}

QString FriendsController::errorText(int error)
{
    // ed3k::Error (ED3K_ERR_*)
    switch (error) {
    case 0:   return tr("The ed3k node is not running.");
    case -11: return tr("The message is too long.");
    default:  return tr("ed3k error %1.").arg(error);
    }
}

QString FriendsController::addErrorText(int error)
{
    // wording as the desktop's Add Friend dialog
    switch (error) {
    case -10: return tr("The ed3k link is invalid.");
    case -11: return tr("The message is too long (at most 96 bytes).");
    case -13: return tr("ed3k friends are switched off.");
    case -15: return tr("This is your own ed3k link.");
    case -16: return tr("Too many ed3k friends (at most 64).");
    default:  return errorText(error);
    }
}

} // namespace qdonkey
