#include "controllers/FriendsController.h"

#include "core/AppFront.h"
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
                            QStringLiteral("lastRetracted"), QStringLiteral("lastAt"), QStringLiteral("unread"),
                            QStringLiteral("paired")},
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
    // the open chat is read when the user sees it again
    connect(&AppFront::instance(), &AppFront::changed, this, [this](bool front) {
        if (!front || m_current.isEmpty())
            return;
        markRead(m_current);
        rebuild();
    });
    unloadOnDisconnect({m_chats, m_messages});
    connect(m_messages, &RowModel::countChanged, this, &FriendsController::sendingChanged);
    connect(this, &FriendsController::currentChanged, this, &FriendsController::sendingChanged);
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

bool FriendsController::isSending() const
{
    if (m_asked.value(m_current) > 0)
        return true;
    for (int i = 0; i < m_messages->count(); ++i)
        if (const QVariantMap row = m_messages->get(i); row.value(QStringLiteral("mine")).toBool()
            && !row.value(QStringLiteral("retracted")).toBool() && row.value(QStringLiteral("state")).toInt() == 0)
            return true;
    return false;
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
    m_messages->setLoaded(false);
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
    const auto answered = [this, node] {
        if (--m_asked[node] <= 0)
            m_asked.remove(node);
        emit sendingChanged();
    };
    ++m_asked[node];
    emit sendingChanged();
    ask(std::move(msg), [answered](const QCborValue&) { answered(); }, [this, node, t, answered] {
        answered();
        emit sendRefused(node, t);
    });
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

void FriendsController::checkOnce(std::function<void()> done)
{
    useCore();
    loadLogs(std::move(done));
}

// ---------------------------------------------------------------------------
// Protected
// ---------------------------------------------------------------------------

void FriendsController::reload()
{
    useCore();
    call(IpcMessage(IpcMsgType::GetEd3kFriends), [this](const QCborValue& v) {
        const QCborMap m = v.toMap();
        m_running = m.value(QStringLiteral("running")).toBool();
        m_starting = m.value(QStringLiteral("starting")).toBool();
        m_friends = m.value(QStringLiteral("friends")).toArray();
        m_requests->setRows(m.value(QStringLiteral("requests")).toArray());
        rebuild();
    }, [this] { noteAnswered(m_friendsIn); });
    loadLogs();
    if (std::exchange(m_stale, false))
        loadMessages();
}

void FriendsController::onPush(const IpcMessage& msg)
{
    switch (msg.type()) {
    case IpcMsgType::PushEd3kStatus:   // the node started, stopped or waits
        if (const QCborMap st = msg.fieldMap(0); st.value(QStringLiteral("running")).toBool() != m_running
            || st.value(QStringLiteral("starting")).toBool() != m_starting)
            m_reloadDebounce.start();
        break;
    case IpcMsgType::PushEd3kFriendsChanged:
        m_reloadDebounce.start();
        break;
    case IpcMsgType::PushEd3kFriendRequest:
        emit notice(tr("%1 asks to become your friend").arg(titleOf({}, msg.fieldString(1))));
        emit requested(titleOf({}, msg.fieldString(1)));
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
    m_friendsIn = m_logsIn = false;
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

void FriendsController::useCore()
{
    if (coreId() == m_core)
        return;
    m_core = coreId();
    m_friends = {};
    m_logs.clear();
    m_changes.clear();
    m_requests->clear();
    loadRead();
    open({});
}

void FriendsController::loadLogs(std::function<void()> done)
{
    IpcMessage log(IpcMsgType::GetEd3kChatLog);
    log.append(QString());
    // a core without ed3k has none: no error
    client()->request(std::move(log), [self = QPointer(this), done = std::move(done)](const IpcMessage& r) {
        if (self && CoreClient::ok(r)) {
            self->m_logs.clear();
            const QCborArray chats = r.fieldMap(1).value(QStringLiteral("chats")).toArray();
            for (const QCborValue& v : chats)
                self->m_logs.insert(v.toMap().value(QStringLiteral("node")).toString(), v.toMap());
            if (!self->m_current.isEmpty() && AppFront::instance().inFront())
                self->markRead(self->m_current);
            self->tellMissed();
            self->rebuild();
        }
        if (self && r.isValid())
            self->noteAnswered(self->m_logsIn);
        if (done)
            done();
    });
}

void FriendsController::tellMissed()
{
    for (auto it = m_logs.cbegin(); it != m_logs.cend(); ++it) {
        const QCborArray arrivals = it->value(QStringLiteral("arrivals")).toArray();
        const qint64 newest = arrivals.isEmpty() ? 0 : arrivals.last().toInteger();
        if (newest <= std::max(m_told.value(it.key()), m_read.value(it.key())))
            continue;
        setTold(it.key(), newest);
        const QCborMap last = it->value(QStringLiteral("last")).toMap();
        // seen in the list when the app is in front; answered from elsewhere: known
        if (!AppFront::instance().inFront() && !last.value(QStringLiteral("mine")).toBool())
            emit arrived(it.key(), titleOf(it->value(QStringLiteral("name")).toString(), it.key()),
                         last.value(QStringLiteral("text")).toString());
    }
}

void FriendsController::setTold(const QString& node, qint64 at)
{
    m_told.insert(node, at);
    QVariantMap keep;
    for (auto it = m_told.cbegin(); it != m_told.cend(); ++it)
        if (m_logs.contains(it.key()))
            keep.insert(it.key(), it.value());
    QSettings().setValue(QStringLiteral("friends/%1/told").arg(m_core), keep);
}

void FriendsController::loadMessages()
{
    if (m_current.isEmpty())
        return;
    IpcMessage msg(IpcMsgType::GetEd3kChatLog);
    msg.append(m_current);
    const QString node = m_current;
    client()->request(std::move(msg), [self = QPointer(this), node](const IpcMessage& r) {
        if (!self || node != self->m_current || !r.isValid())
            return;
        if (!CoreClient::ok(r)) {
            self->m_messages->setLoaded(true);
            return;
        }
        const QCborMap m = r.fieldMap(1);
        self->m_editSecs = int(m.value(QStringLiteral("editSecs")).toInteger());
        self->m_retractSecs = int(m.value(QStringLiteral("retractSecs")).toInteger());
        self->m_messages->setRows(m.value(QStringLiteral("messages")).toArray());
        self->m_messages->setLoaded(true);
        emit self->currentChanged();
    });
}

void FriendsController::noteAnswered(bool& part)
{
    part = true;
    m_chats->setLoaded(m_friendsIn && m_logsIn && !m_starting);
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
    const bool news = isNew && !entry.value(QStringLiteral("mine")).toBool();
    QCborMap chat = m_logs.value(node);
    chat.insert(QStringLiteral("node"), node);
    chat.insert(QStringLiteral("name"), msg.fieldString(1));
    if (isNew || chat.value(QStringLiteral("last")).toMap().value(QStringLiteral("at")) == at)
        chat.insert(QStringLiteral("last"), entry);
    if (news) {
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
        if (AppFront::instance().inFront())
            markRead(node);
    }
    rebuild();
    if (!news)
        return;
    const QString who = titleOf(msg.fieldString(1), node);
    const QString text = entry.value(QStringLiteral("text")).toString();
    setTold(node, at.toInteger());
    emit arrived(node, who, text);
    if (node != m_current)
        emit messageElsewhere(who, text);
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
    const auto load = [this](const char* what) {
        QHash<QString, qint64> out;
        const QVariantMap kept = QSettings().value(QStringLiteral("friends/%1/%2").arg(m_core, QLatin1StringView(what))).toMap();
        for (auto it = kept.cbegin(); it != kept.cend(); ++it)
            out.insert(it.key(), it.value().toLongLong());
        return out;
    };
    m_read = load("read");
    m_told = load("told");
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
