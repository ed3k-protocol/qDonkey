/// @file tst_Friends.cpp
/// @brief FriendsController: the core's chat log (push 1058) as chats, unread counts and messages.

#include "controllers/FriendsController.h"
#include "core/CoreClient.h"
#include "core/CoreProfiles.h"

#include "IpcProtocol.h"

#include <QCoreApplication>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

using namespace qdonkey;
using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

const QString kBob(32, u'b');
const QString kEve(32, u'e');

/// As the core writes it (src/daemon/Ed3kFriendsBridge.cpp)
QCborMap entry(qint64 at, bool mine, const QString& text, int state = 1)
{
    return QCborMap{{QStringLiteral("at"), at},          {QStringLiteral("id"), qint64(-5)},
                    {QStringLiteral("mine"), mine},      {QStringLiteral("text"), text},
                    {QStringLiteral("state"), state},    {QStringLiteral("why"), 0},
                    {QStringLiteral("retryAfter"), 0},   {QStringLiteral("whole"), true},
                    {QStringLiteral("edited"), false},   {QStringLiteral("retracted"), false}};
}

void pushLog(CoreClient& client, const QString& node, const QString& name, const QCborMap& e, bool isNew)
{
    IpcMessage m(IpcMsgType::PushEd3kChatLog, 0);
    m.append(node);
    m.append(name);
    m.append(e);
    m.append(isNew);
    emit client.push(m);
}

} // namespace

class tst_Friends : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_Friends"));
        QSettings().clear();
    }

    // unread and toast for a chat not shown, newest chat first, a stranger by its node
    void arrivals()
    {
        CoreProfiles profiles;
        CoreClient client(&profiles);
        FriendsController c(&client);
        QSignalSpy news(&c, &FriendsController::messageElsewhere);
        pushLog(client, kBob, QStringLiteral("Bob"), entry(1000, false, QStringLiteral("hi")), true);
        pushLog(client, kEve, {}, entry(2000, false, QStringLiteral("psst")), true);
        pushLog(client, kBob, QStringLiteral("Bob"), entry(3000, true, QStringLiteral("hello"), 0), true);
        QCOMPARE(news.count(), 2);   // not for our own
        QCOMPARE(news.at(1).at(0).toString(), FriendsController::tr("ed3k %1").arg(kEve.left(8)));
        QCOMPARE(c.chats()->count(), 2);
        QCOMPARE(c.chats()->get(0).value(QStringLiteral("title")).toString(), QStringLiteral("Bob"));
        QVERIFY(c.chats()->get(0).value(QStringLiteral("lastMine")).toBool());
        QCOMPARE(c.totalUnread(), 2);
        // an old message changed: not the last one, no news
        pushLog(client, kBob, QStringLiteral("Bob"), entry(1000, false, QStringLiteral("hi there")), false);
        QCOMPARE(c.chats()->byKey(kBob).value(QStringLiteral("lastText")).toString(), QStringLiteral("hello"));
        QCOMPARE(news.count(), 2);
        // read once shown
        c.open(kBob);
        QCOMPARE(c.totalUnread(), 1);
        QCOMPARE(c.chats()->byKey(kBob).value(QStringLiteral("unread")).toInt(), 0);
        pushLog(client, kBob, QStringLiteral("Bob"), entry(4000, false, QStringLiteral("more")), true);
        QCOMPARE(c.totalUnread(), 1);
        QCOMPARE(news.count(), 2);
    }

    // an own message: on its way, delivered (then changeable), changed in its place
    void ownMessage()
    {
        CoreProfiles profiles;
        CoreClient client(&profiles);
        FriendsController c(&client);
        c.open(kBob);
        pushLog(client, kBob, {}, entry(5000, true, QStringLiteral("one"), 0), true);
        pushLog(client, kBob, {}, entry(5001, false, QStringLiteral("same id")), true);
        QCOMPARE(c.messages()->count(), 2);   // a peer's message with our id is its own row
        QCOMPARE(c.messages()->get(0).value(QStringLiteral("changeable")).toBool(), false);
        pushLog(client, kBob, {}, entry(5000, true, QStringLiteral("one")), false);
        QVariantMap row = c.messages()->byKey(QStringLiteral("5000"));
        QVERIFY(row.value(QStringLiteral("changeable")).toBool());
        QCOMPARE(row.value(QStringLiteral("sent")).toLongLong(), 5);
        QVERIFY(!row.contains(QStringLiteral("at")));   // ms: PostMenu takes `at` as seconds
        QCOMPARE(row.value(QStringLiteral("message")).toLongLong(), -5);
        QCborMap changed = entry(5000, true, QStringLiteral("two"));
        changed.insert(QStringLiteral("edited"), true);
        pushLog(client, kBob, {}, changed, false);
        QCOMPARE(c.messages()->count(), 2);
        QCOMPARE(c.messages()->get(0).value(QStringLiteral("text")).toString(), QStringLiteral("two"));
        // a change of one no longer held adds no row
        pushLog(client, kBob, {}, entry(4, true, QStringLiteral("old")), false);
        QCOMPARE(c.messages()->count(), 2);
        // cleared by any client
        pushLog(client, kBob, {}, {}, false);
        QCOMPARE(c.messages()->count(), 0);
        QCOMPARE(c.chats()->count(), 0);
    }

    void failures()
    {
        CoreProfiles profiles;
        CoreClient client(&profiles);
        FriendsController c(&client);
        QCOMPARE(c.failureText({{QStringLiteral("why"), 3}}), FriendsController::tr("Not delivered: not reachable"));
        QCOMPARE(c.failureText({{QStringLiteral("why"), 2}, {QStringLiteral("retryAfter"), 9}}),
                 FriendsController::tr("Not delivered: refused, try again in %1 s").arg(9));
        // no link: the text comes back
        QSignalSpy back(&c, &FriendsController::sendRefused);
        c.open(kBob);
        c.send(QStringLiteral(" lost? "));
        QTRY_COMPARE(back.count(), 1);
        QCOMPARE(back.at(0).at(1).toString(), QStringLiteral("lost?"));
    }
};

QTEST_MAIN(tst_Friends)
#include "tst_Friends.moc"
