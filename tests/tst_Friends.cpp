/// @file tst_Friends.cpp
/// @brief FriendsController: the core's chat log (push 1058) as chats, unread counts and messages.

#include "app/AppSettings.h"
#include "app/ChatNotices.h"
#include "controllers/FriendsController.h"
#include "controllers/RoomsController.h"
#include "controllers/SearchController.h"
#include "controllers/UploadDetailsController.h"
#include "core/AppFront.h"
#include "core/CoreClient.h"
#include "core/CoreProfiles.h"

#include "IpcProtocol.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QScopeGuard>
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
        CoreProfiles profiles{nullptr};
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

    // away: a notification per message, for the open chat too; read once the user is back
    void notifiedWhileAway()
    {
        const auto front = qScopeGuard([] { AppFront::instance().force(true); });
        AppSettings::instance().setNotifyMessages(true);
        AppSettings::instance().setNotifyText(true);
        CoreProfiles profiles{nullptr};
        CoreClient client(&profiles);
        FriendsController c(&client);
        RoomsController rooms(&client);
        ChatNotices notices(&c, &rooms, nullptr);
        QStringList chats, titles, texts, cleared;
        notices.setSink([&](const QString& chat, const QString& title, const QString& text) { chats << chat; titles << title; texts << text; },
                        [&](const QString& chat) { cleared << chat; });
        AppFront::instance().force(true);
        c.open(kBob);
        pushLog(client, kBob, QStringLiteral("Bob"), entry(1000, false, QStringLiteral("seen")), true);
        QVERIFY(chats.isEmpty());
        AppFront::instance().force(false);
        pushLog(client, kBob, QStringLiteral("Bob"), entry(2000, false, QStringLiteral("hi")), true);
        pushLog(client, kBob, QStringLiteral("Bob"), entry(3000, true, QStringLiteral("own")), true);
        pushLog(client, kBob, QStringLiteral("Bob"), entry(2000, false, QStringLiteral("hi!")), false);   // edited
        QCOMPARE(titles, QStringList{QStringLiteral("Bob")});
        QCOMPARE(texts, QStringList{QStringLiteral("hi")});
        QCOMPARE(c.totalUnread(), 1);

        // a room's post; not a muted member's, an old one's, an own one's
        const auto post = [&](const char* id, const char* text, qint64 age) {
            IpcMessage m(IpcMsgType::PushEd3kRoomPost, 0);
            m.append(kEve);
            m.append(QCborMap{{QStringLiteral("id"), QString::fromLatin1(id)}, {QStringLiteral("nick"), QStringLiteral("Zed")},
                              {QStringLiteral("author"), QStringLiteral("k1")}, {QStringLiteral("text"), QString::fromLatin1(text)},
                              {QStringLiteral("sent"), QDateTime::currentSecsSinceEpoch() - age}});
            emit client.push(m);
        };
        post("01", "from a room", 0);
        post("02", "history", 3600);
        QCOMPARE(texts.last(), QStringLiteral("Zed: from a room"));
        QCOMPARE(chats.last(), ChatNotices::link(QStringLiteral("room"), kEve));
        QCOMPARE(chats.size(), 2);

        // without the text
        AppSettings::instance().setNotifyText(false);
        pushLog(client, kEve, QStringLiteral("Eve"), entry(4000, false, QStringLiteral("secret")), true);
        QCOMPARE(chats.size(), 3);
        QVERIFY(!titles.last().contains(QStringLiteral("Eve")) && !texts.last().contains(QStringLiteral("secret")));
        AppSettings::instance().setNotifyText(true);
        AppSettings::instance().setNotifyMessages(false);
        pushLog(client, kEve, QStringLiteral("Eve"), entry(5000, false, QStringLiteral("quiet")), true);
        QCOMPARE(chats.size(), 3);
        AppSettings::instance().setNotifyMessages(true);

        cleared.clear();
        AppFront::instance().force(true);
        QVERIFY(cleared.contains(ChatNotices::link(QStringLiteral("friend"), kBob)));
        QVERIFY(!cleared.contains(ChatNotices::link(QStringLiteral("friend"), kEve)));
        QCOMPARE(c.chats()->byKey(kBob).value(QStringLiteral("unread")).toInt(), 0);
    }

    // what a tap opens; anything else is no chat link
    void chatLinks()
    {
        const auto t = ChatNotices::parse(QUrl(ChatNotices::link(QStringLiteral("friend"), kBob)));
        QVERIFY(t && t->kind == u"friend" && t->id == kBob);
        QVERIFY(ChatNotices::parse(QUrl(ChatNotices::link(QStringLiteral("requests"), {}))));
        for (const char* bad : {"qdonkey://pair?x=1", "qdonkey://chat/friend/zz", "qdonkey://chat/other/0123456789abcdef0123456789abcdef",
                                "https://chat/friend/0123456789abcdef0123456789abcdef", "qdonkey://chat"})
            QVERIFY2(!ChatNotices::parse(QUrl(QString::fromLatin1(bad))), bad);
    }

    // the built-in rooms are there without a core
    void builtInRooms()
    {
        CoreProfiles profiles{nullptr};
        CoreClient client(&profiles);
        RoomsController rooms(&client);
        QVERIFY(rooms.finder()->rooms()->count() > 0);
        QVERIFY(rooms.finder()->rooms()->get(0).value(QStringLiteral("official")).toBool());
        QVERIFY(rooms.finder()->hasFriends());
    }

    // an own message: on its way, delivered (then changeable), changed in its place
    void ownMessage()
    {
        CoreProfiles profiles{nullptr};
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
        CoreProfiles profiles{nullptr};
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

    // a tapped upload: the list's fields, then the core's details
    // sources first, most on top; equal ones keep the order they came in
    void searchOrder()
    {
        using S = SearchController;
        const auto names = [](S::Sort sort, bool descending) {
            const auto row = [](const char* name, int sources, int size) {
                return QCborMap{{QStringLiteral("fileName"), QString::fromLatin1(name)}, {QStringLiteral("sources"), sources},
                                {QStringLiteral("fileSize"), size}};
            };
            QList<QCborMap> rows{row("b", 2, 30), row("C", 9, 10), row("a", 2, 20), row("d", 0, 40)};
            S::sortRows(rows, sort, descending);
            QString out;
            for (const QCborMap& r : std::as_const(rows))
                out += r.value(QStringLiteral("fileName")).toString();
            return out;
        };
        QCOMPARE(names(S::Sort::Sources, true), QStringLiteral("Cbad"));
        QCOMPARE(names(S::Sort::Sources, false), QStringLiteral("dbaC"));
        QCOMPARE(names(S::Sort::Size, true), QStringLiteral("dbaC"));
        QCOMPARE(names(S::Sort::Name, false), QStringLiteral("abCd"));
        QCOMPARE(names(S::Sort::Found, false), QStringLiteral("bCad"));

        QSettings().clear();
        CoreProfiles profiles{nullptr};
        CoreClient client(&profiles);
        S search(&client);
        QCOMPARE(search.sort(), S::Sort::Sources);
        QVERIFY(search.sortDescending());
        search.setSort(S::Sort::Name);
        QVERIFY(!search.sortDescending());
        QCOMPARE(S(&client).sort(), S::Sort::Name);   // kept
        QSettings().clear();
    }

    void uploadDetailRows()
    {
        using D = UploadDetailsController;
        const auto text = [](const QVariantMap& info) {
            QStringList out;
            for (const QVariant& r : D::rowsOf(info))
                out << r.toMap().value(QStringLiteral("label")).toString() + u'=' + r.toMap().value(QStringLiteral("value")).toString();
            return out.join(u';');
        };
        const QString hash(32, u'a');
        QVariantMap ed2k{{QStringLiteral("network"), QStringLiteral("ed2k")}, {QStringLiteral("userHash"), hash},
                         {QStringLiteral("software"), QStringLiteral("eMule v0.50a")}, {QStringLiteral("cc"), QStringLiteral("de")},
                         {QStringLiteral("waiting"), true}, {QStringLiteral("queueRank"), 7}, {QStringLiteral("waitStartTime"), 120000}};
        QCOMPARE(D::detailsKey(ed2k), hash);
        const QString listed = text(ed2k);
        QVERIFY2(listed.startsWith(QStringLiteral("Software=eMule v0.50a;Country=")), qPrintable(listed));
        QVERIFY2(listed.endsWith(QStringLiteral(" Germany;Status=Waiting, #7 in queue;Waiting for=2 min")), qPrintable(listed));
        ed2k.insert(QStringLiteral("creditsKnown"), true);
        ed2k.insert(QStringLiteral("uploadedTotal"), 2048);
        ed2k.insert(QStringLiteral("hasLowID"), false);
        const QString full = text(ed2k);
        QVERIFY2(full.contains(QStringLiteral("ID=High ID")) && full.contains(QStringLiteral("Sent in total=")), qPrintable(full));

        QVariantMap anon{{QStringLiteral("network"), QStringLiteral("ed3k")}, {QStringLiteral("userHash"), hash},
                         {QStringLiteral("anonymous"), true}, {QStringLiteral("cc"), QStringLiteral("de")}};
        QCOMPARE(D::detailsKey(anon), QStringLiteral("ed3k:anon:") + hash);
        QVERIFY(!text(anon).contains(QStringLiteral("Germany")));
        anon.insert(QStringLiteral("anonymous"), false);
        QCOMPARE(D::detailsKey(anon), QStringLiteral("ed3k:") + hash);
        // a BitTorrent peer: the list's fields only
        QCOMPARE(D::detailsKey({{QStringLiteral("network"), QStringLiteral("torrent")}, {QStringLiteral("userHash"), hash}}), QString());
    }
};

QTEST_MAIN(tst_Friends)
#include "tst_Friends.moc"
