/// @file tst_RoomReads.cpp
/// @brief Unread posts of a room: remembered over cores and app starts, by post id (RoomReads).

#include "FakeCore.h"

#include "controllers/RoomsController.h"
#include "core/AppFront.h"
#include "core/CoreClient.h"
#include "core/CoreProfiles.h"
#include "core/OwnKeys.h"
#include "core/RoomHistory.h"
#include "core/RoomReads.h"
#include "models/RowModel.h"

#include <QDateTime>
#include <QFile>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

#include <algorithm>
#include <memory>

using namespace qdonkey;
using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

const QString kTalk(32, u'a');
const QString kClub(32, u'b');

QString idOf(int n)
{
    return QStringLiteral("%1").arg(n, 32, 16, QLatin1Char('0'));
}

/// Post @p n, @p ago seconds old
QCborMap post(int n, qint64 ago, const QString& author = QStringLiteral("other"), bool retracted = false)
{
    QCborMap m{{QStringLiteral("id"), idOf(n)},     {QStringLiteral("author"), author},
               {QStringLiteral("authorId"), author}, {QStringLiteral("nick"), author},
               {QStringLiteral("text"), QStringLiteral("text %1").arg(n)},
               {QStringLiteral("sent"), QDateTime::currentSecsSinceEpoch() - ago}};
    if (retracted)
        m.insert(QStringLiteral("retracted"), true);
    return m;
}

QCborMap room(const QString& id, const QString& me)
{
    return QCborMap{{QStringLiteral("room"), id}, {QStringLiteral("title"), id.left(4)}, {QStringLiteral("memberKey"), me},
                    {QStringLiteral("hasInfo"), true}, {QStringLiteral("joined"), true},
                    {QStringLiteral("muted"), QCborArray{QStringLiteral("noise")}}};
}

IpcMessage pushOf(const QString& room, const QCborMap& p)
{
    IpcMessage m(IpcMsgType::PushEd3kRoomPost, 0);
    m.append(room);
    m.append(p);
    return m;
}

} // namespace

class tst_RoomReads : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_RoomReads"));
    }
    void init()
    {
        QSettings().clear();
        RoomReads::instance().reload();
        OwnKeys::instance().reload();
        RoomHistory::instance().reload(true);
        AppFront::instance().force(true);
        m_client = std::make_unique<CoreClient>(&m_profiles);
        m_rooms = std::make_unique<RoomsController>(m_client.get());
    }
    void cleanup()
    {
        m_rooms.reset();
        m_client.reset();
    }
    void cleanupTestCase() { QSettings().clear(); }

    // read at one core, there again after the other: what came meanwhile, not what was read
    void switchingCores_data()
    {
        QTest::addColumn<bool>("old");
        QTest::newRow("core") << false;
        QTest::newRow("core without since") << true;
    }
    void switchingCores()
    {
        QFETCH(bool, old);
        FakeCore home, away;
        home.setRooms({room(kTalk, QStringLiteral("me")), room(kClub, QStringLiteral("me"))});
        away.setRooms({room(kTalk, QStringLiteral("me2"))});
        home.setPosts(kTalk, {post(1, 9000), post(2, 5000)}, old);
        home.setPosts(kClub, {post(50, 4000)}, old);
        away.setPosts(kTalk, {post(1, 9000), post(2, 5000)}, old);

        // rooms new to the phone: their history is no news
        go(home);
        QTRY_VERIFY(RoomReads::instance().knows(kTalk) && RoomReads::instance().knows(kClub));
        QCOMPARE(m_rooms->totalUnread(), 0);
        // live
        home.push(pushOf(kTalk, post(3, 5)));
        home.push(pushOf(kTalk, post(4, 4)));
        home.push(pushOf(kClub, post(51, 4)));
        QTRY_COMPARE(m_rooms->totalUnread(), 3);
        QCOMPARE(unread(kTalk), 2);

        // the other core has them too, and one more; the club is not there
        away.setPosts(kTalk, {post(1, 9000), post(2, 5000), post(3, 5), post(4, 4), post(5, 3)}, old);
        go(away);
        QTRY_COMPARE(unread(kTalk), 3);
        QCOMPARE(m_rooms->totalUnread(), 3);
        m_rooms->open(kTalk);
        QTRY_COMPARE(m_rooms->totalUnread(), 0);
        m_rooms->open({});

        // back: read there is read here; new ones, an own one and a muted member's came meanwhile
        home.setPosts(kTalk, {post(1, 9000), post(2, 5000), post(3, 5), post(4, 4), post(5, 3), post(6, 2), post(7, 1),
                              post(8, 1, QStringLiteral("me")), post(9, 1, QStringLiteral("noise")),
                              post(10, 1, QStringLiteral("other"), true)}, old);
        home.setPosts(kClub, {post(50, 4000), post(51, 4)}, old);
        go(home);
        QTRY_COMPARE(unread(kTalk), 2);
        QTRY_COMPARE(unread(kClub), 1);
        QCOMPARE(m_rooms->totalUnread(), 3);
    }

    // own posts written elsewhere under another own identity: no news, also after an app start
    void otherOwnIdentity()
    {
        FakeCore home, away;
        home.setRooms({room(kTalk, QStringLiteral("me"))});
        away.setRooms({room(kTalk, QStringLiteral("me2"))});
        go(home);
        QTRY_VERIFY(RoomReads::instance().knows(kTalk));
        go(away);
        QTRY_VERIFY(OwnKeys::instance().contains(QStringLiteral("me2")));
        // a push before this answer: the fake's history lacks the post, a core's has it
        QTRY_COMPARE(away.postsAsked(), 1);
        OwnKeys::instance().reload();
        QSignalSpy arrived(m_rooms.get(), &RoomsController::arrived);
        QSignalSpy elsewhere(m_rooms.get(), &RoomsController::postElsewhere);
        AppFront::instance().force(false);
        away.push(pushOf(kTalk, post(1, 5, QStringLiteral("me"))));
        away.push(pushOf(kTalk, post(2, 4, QStringLiteral("me2"))));
        away.push(pushOf(kTalk, post(3, 3)));
        QTRY_COMPARE(arrived.count(), 1);
        QCOMPARE(arrived.at(0).at(3).toString(), QStringLiteral("text 3"));
        QCOMPARE(elsewhere.count(), 1);
        QCOMPARE(unread(kTalk), 1);
        // back: the history counts the same
        away.setPosts(kTalk, {post(1, 5, QStringLiteral("me")), post(2, 4, QStringLiteral("me2")), post(3, 3)});
        go(home);
        go(away);
        QTRY_COMPARE(unread(kTalk), 1);
    }

    // an app start in between
    void afterRestart()
    {
        FakeCore core;
        core.setRooms({room(kTalk, QStringLiteral("me"))});
        core.setPosts(kTalk, {post(1, 100)});
        go(core);
        QTRY_VERIFY(RoomReads::instance().knows(kTalk));
        core.push(pushOf(kTalk, post(2, 5)));
        QTRY_COMPARE(unread(kTalk), 1);
        core.setPosts(kTalk, {post(1, 100), post(2, 5), post(3, 4)});
        cleanup();
        RoomReads::instance().reload();
        m_client = std::make_unique<CoreClient>(&m_profiles);
        m_rooms = std::make_unique<RoomsController>(m_client.get());
        go(core);
        QTRY_COMPARE(unread(kTalk), 2);
    }

    // open but not on screen: counted, read once shown; taken back: no longer
    void readOnlyWhenSeen()
    {
        FakeCore core;
        core.setRooms({room(kTalk, QStringLiteral("me"))});
        core.setPosts(kTalk, {post(1, 100)});
        go(core);
        QTRY_VERIFY(RoomReads::instance().knows(kTalk));
        m_rooms->open(kTalk);
        QTRY_COMPARE(m_rooms->posts()->count(), 1);
        core.push(pushOf(kTalk, post(2, 5)));
        QTRY_COMPARE(m_rooms->posts()->count(), 2);
        QCOMPARE(m_rooms->totalUnread(), 0);
        QSignalSpy elsewhere(m_rooms.get(), &RoomsController::postElsewhere);
        m_rooms->setReading(false);
        core.push(pushOf(kTalk, post(3, 4)));
        core.push(pushOf(kTalk, post(4, 4)));
        QTRY_COMPARE(m_rooms->totalUnread(), 2);
        QCOMPARE(elsewhere.count(), 2);
        core.push(pushOf(kTalk, post(4, 4, QStringLiteral("other"), true)));
        QTRY_COMPARE(m_rooms->totalUnread(), 1);
        m_rooms->setReading(true);
        QCOMPARE(m_rooms->totalUnread(), 0);
        AppFront::instance().force(false);
        core.push(pushOf(kTalk, post(5, 3)));
        QTRY_COMPARE(m_rooms->totalUnread(), 1);
        AppFront::instance().force(true);
        QCOMPARE(m_rooms->totalUnread(), 0);
    }

    // the posts of the last look are there at once, and again after a reconnect
    void reopenedRoomShowsItsPosts()
    {
        FakeCore core;
        core.setRooms({room(kTalk, QStringLiteral("me")), room(kClub, QStringLiteral("me"))});
        core.setPosts(kTalk, {post(1, 50), post(2, 40)});
        go(core);
        QTRY_COMPARE(m_rooms->rooms()->count(), 2);
        m_rooms->open(kTalk);
        QTRY_VERIFY(m_rooms->posts()->isLoaded());
        QCOMPARE(m_rooms->posts()->count(), 2);
        m_rooms->open({});
        QCOMPARE(m_rooms->posts()->count(), 0);
        core.setPosts(kTalk, {post(1, 50), post(2, 40), post(3, 30)});
        m_rooms->open(kTalk);
        QCOMPARE(m_rooms->posts()->count(), 2);
        QVERIFY(!m_rooms->posts()->isLoaded());
        QTRY_COMPARE(m_rooms->posts()->count(), 3);
        QVERIFY(m_rooms->posts()->isLoaded());

        core.setPosts(kTalk, {post(1, 50), post(2, 40), post(3, 30), post(4, 20)});
        m_client->connectTo(QStringLiteral("127.0.0.1"), core.port(), QString());
        QCOMPARE(m_rooms->posts()->count(), 3);
        QTRY_COMPARE_WITH_TIMEOUT(m_rooms->posts()->count(), 4, 5000);
        m_rooms->open(kClub);
        QCOMPARE(m_rooms->posts()->count(), 0);
        m_rooms->leave(kTalk);
        QTest::qWait(200);
        m_rooms->open(kTalk);
        QCOMPARE(m_rooms->posts()->count(), 0);
    }

    // another core that lacks them, an app restart: the posts stay, what is new comes on top
    void postsStayOverCoresAndRestarts()
    {
        FakeCore home, away;
        QCborMap file = post(1, 60);
        file.insert(QStringLiteral("media"), QCborMap{{QStringLiteral("name"), QStringLiteral("a.png")}});
        home.setRooms({room(kTalk, QStringLiteral("me"))});
        home.setPosts(kTalk, {file, post(2, 50, QStringLiteral("me"))});
        away.setRooms({room(kTalk, QStringLiteral("me"))});
        away.setPosts(kTalk, {post(3, 40)});
        go(away);
        m_rooms->open(kTalk);
        QTRY_COMPARE(order(), QStringLiteral("3"));
        // the room stays open, never empty in between
        int fewest = 1;
        const auto watch = connect(m_rooms->posts(), &RowModel::countChanged, this,
                                   [&] { fewest = std::min(fewest, m_rooms->posts()->count()); });
        m_client->connectTo(QStringLiteral("127.0.0.1"), home.port(), QString());
        QCOMPARE(order(), QStringLiteral("3"));
        QTRY_COMPARE_WITH_TIMEOUT(order(), QStringLiteral("1 2 3"), 5000);
        QCOMPARE(fewest, 1);
        disconnect(watch);
        // a gateway has the post without its file
        RoomHistory::instance().merge(kTalk, {post(1, 60), post(4, 30)});
        // gone at home: older than the room's history here
        RoomHistory::instance().merge(kTalk, {post(5, 25 * 3600)});

        cleanup();
        RoomHistory::instance().reload();
        m_client = std::make_unique<CoreClient>(&m_profiles);
        m_rooms = std::make_unique<RoomsController>(m_client.get());
        m_rooms->open(kTalk);
        QCOMPARE(order(), QStringLiteral("1 2 3 4"));   // no core yet
        QVERIFY(!m_rooms->posts()->isLoaded());
        QCOMPARE(m_rooms->posts()->get(0).value(QStringLiteral("media")).toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("a.png"));
        // its node waits: the rooms of last time
        home.set(false, true);
        go(home);
        QTRY_VERIFY(m_rooms->isStarting());
        QCOMPARE(m_rooms->rooms()->count(), 1);
        QCOMPARE(m_rooms->current().value(QStringLiteral("memberKey")).toString(), QStringLiteral("me"));
        QVERIFY(!m_rooms->rooms()->isLoaded());
        QCOMPARE(order(), QStringLiteral("1 2 3 4"));
        // banned: gone for good
        IpcMessage gone(IpcMsgType::PushEd3kRoomPostsRemoved, 0);
        gone.append(kTalk);
        gone.append(QCborArray{idOf(3)});
        home.push(gone);
        QTRY_COMPARE(order(), QStringLiteral("1 2 4"));
        m_rooms->open({});
        RoomHistory::instance().reload();
        m_rooms->open(kTalk);
        QCOMPARE(order(), QStringLiteral("1 2 4"));
    }

    // on disk: no plain text, and a damaged file is none
    void historyIsSealed()
    {
        RoomHistory& history = RoomHistory::instance();
        history.merge(kTalk, {post(1, 60)});
        history.reload();
        QFile f(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/rooms/") + kTalk
                + QStringLiteral(".dat"));
        QVERIFY(f.open(QIODevice::ReadWrite));
        QByteArray all = f.readAll();
        QVERIFY(!all.contains("text 1"));
        QCOMPARE(history.posts(kTalk).size(), 1);
        all.back() = char(all.back() ^ 1);
        f.seek(0);
        f.write(all);
        f.close();
        history.reload();
        QCOMPARE(history.posts(kTalk).size(), 0);
    }

    // the core lists posts as they came: shown in the order of sent, also one that comes late
    void postsInOrder()
    {
        FakeCore core;
        core.setRooms({room(kTalk, QStringLiteral("me"))});
        core.setPosts(kTalk, {post(3, 30), post(1, 50), post(4, 20), post(2, 40)});
        go(core);
        m_rooms->open(kTalk);
        QTRY_VERIFY(m_rooms->posts()->isLoaded());
        QCOMPARE(order(), QStringLiteral("1 2 3 4"));
        core.push(pushOf(kTalk, post(6, 5)));
        core.push(pushOf(kTalk, post(5, 10)));
        QTRY_COMPARE(order(), QStringLiteral("1 2 3 4 5 6"));
        // `sent` lies up to 299 s behind: one taken now is the newest
        QCborMap own = post(7, 290);
        own.insert(QStringLiteral("at"), QDateTime::currentSecsSinceEpoch());
        core.push(pushOf(kTalk, own));
        QTRY_COMPARE(order(), QStringLiteral("1 2 3 4 5 6 7"));
    }

    // one whole list per login, however many ask
    void postsAskedOnce()
    {
        FakeCore core;
        core.setRooms({room(kTalk, QStringLiteral("me"))});
        core.setPosts(kTalk, {post(1, 50)});
        go(core);
        QTRY_VERIFY(RoomReads::instance().knows(kTalk));
        const int before = core.postsAsked();
        m_rooms->open(kTalk);
        m_rooms->refresh();
        m_rooms->refresh();
        QTRY_VERIFY(m_rooms->posts()->isLoaded());
        QTest::qWait(100);
        QCOMPARE(core.postsAsked() - before, 2);   // the recent ones, then all
    }

    // the link drops before the answer: sent again, but not what the core has
    void sendsSurviveADrop()
    {
        FakeCore core;
        core.setRooms({room(kTalk, QStringLiteral("me"))});
        const QCborMap old{{QStringLiteral("id"), idOf(1)}, {QStringLiteral("author"), QStringLiteral("me")},
                           {QStringLiteral("text"), QStringLiteral("taken")},
                           {QStringLiteral("sent"), QDateTime::currentSecsSinceEpoch() - 5}};
        core.setPosts(kTalk, {old});
        go(core);
        m_rooms->open(kTalk);
        QTRY_VERIFY(m_rooms->posts()->isLoaded());
        core.muteSends(true);
        m_rooms->send(QStringLiteral("taken"));   // same words as an older post: not that one
        m_rooms->send(QStringLiteral("lost"));
        QCOMPARE(m_rooms->sending(), 2);
        QTRY_COMPARE(core.sent().size(), 2);
        QCborMap taken = old;
        taken.insert(QStringLiteral("id"), idOf(2));
        taken.insert(QStringLiteral("sent"), QDateTime::currentSecsSinceEpoch() - 299);   // as a member key signs
        core.setPosts(kTalk, {old, taken});
        core.muteSends(false);
        core.dropLink();
        QTRY_VERIFY(!m_client->isConnected());
        m_rooms->send(QStringLiteral("written offline"));
        QCOMPARE(m_rooms->sending(), 3);
        QTRY_COMPARE_WITH_TIMEOUT(m_rooms->sending(), 0, 8000);
        QCOMPARE(core.sent().mid(2), (QStringList{QStringLiteral("lost"), QStringLiteral("written offline")}));
    }

    // the older of two posts with the same words does not stand for a lost one
    void sameWordsAreNotTaken()
    {
        FakeCore core;
        core.setRooms({room(kTalk, QStringLiteral("me"))});
        core.setPosts(kTalk, {QCborMap{{QStringLiteral("id"), idOf(1)}, {QStringLiteral("author"), QStringLiteral("me")},
                                       {QStringLiteral("text"), QStringLiteral("ok")},
                                       {QStringLiteral("sent"), QDateTime::currentSecsSinceEpoch() - 5}}});
        go(core);
        m_rooms->open(kTalk);
        QTRY_VERIFY(m_rooms->posts()->isLoaded());
        core.muteSends(true);
        m_rooms->send(QStringLiteral("ok"));
        QTRY_COMPARE(core.sent().size(), 1);
        core.muteSends(false);
        core.dropLink();
        QTRY_COMPARE_WITH_TIMEOUT(core.sent().size(), 2, 8000);
        QTRY_COMPARE(m_rooms->sending(), 0);
    }

    void refusedSendComesBack()
    {
        FakeCore core;
        core.setRooms({room(kTalk, QStringLiteral("me"))});
        go(core);
        m_rooms->open(kTalk);
        core.refuseSends(QStringLiteral("no"));
        QSignalSpy refused(m_rooms.get(), &RoomsController::sendRefused);
        QSignalSpy notice(m_rooms.get(), &RoomsController::notice);
        m_rooms->send(QStringLiteral("hello"));
        QTRY_COMPARE(refused.count(), 1);
        QCOMPARE(refused.first().at(1).toString(), QStringLiteral("hello"));
        QCOMPARE(notice.count(), 1);
        QCOMPARE(m_rooms->sending(), 0);
    }

    // many posts, a wrong clock: bounded, and the clock hides nothing
    void marksStaySmall()
    {
        RoomReads& reads = RoomReads::instance();
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        reads.start(kTalk);
        QList<RoomReads::Post> posts;
        for (int i = 0; i < 2000; ++i)
            posts.append({idOf(i), now - 500 + i / 5});
        posts.append({idOf(9000), now + 30 * 24 * 3600});
        reads.markRead(kTalk, posts);
        reads.reload();
        for (const RoomReads::Post& p : std::as_const(posts))
            QVERIFY(reads.isRead(kTalk, p));
        QVERIFY(!reads.isRead(kTalk, {idOf(9001), now}));
        QVERIFY(QSettings().value(QStringLiteral("rooms/read/") + kTalk).toMap().value(QStringLiteral("ids")).toByteArray().size() <= 500 * 16);
    }

private:
    void go(const FakeCore& core)
    {
        m_client->connectTo(QStringLiteral("127.0.0.1"), core.port(), QString());
        QTRY_VERIFY_WITH_TIMEOUT(m_client->isConnected() && m_client->port() == core.port(), 5000);
    }
    [[nodiscard]] QString order() const
    {
        QStringList ids;
        for (int i = 0; i < m_rooms->posts()->count(); ++i)
            ids.append(QString::number(m_rooms->posts()->get(i).value(QStringLiteral("id")).toString().toInt(nullptr, 16)));
        return ids.join(u' ');
    }
    [[nodiscard]] int unread(const QString& room) const
    {
        return m_rooms->rooms()->byKey(room).value(QStringLiteral("unread")).toInt();
    }

    CoreProfiles m_profiles{nullptr};
    std::unique_ptr<CoreClient> m_client;
    std::unique_ptr<RoomsController> m_rooms;
};

QTEST_MAIN(tst_RoomReads)
#include "tst_RoomReads.moc"
