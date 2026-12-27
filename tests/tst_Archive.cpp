/// @file tst_Archive.cpp
/// @brief ArchiveController: the core's archive list (GetArchiveListing 1236) as rows and words.

#include "controllers/ArchiveController.h"
#include "core/CoreClient.h"
#include "core/CoreProfiles.h"

#include <QCborArray>
#include <QCborMap>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

using namespace qdonkey;

namespace {

/// As the core writes it (src/core/archive/ArchiveListing.cpp)
QCborMap reply(int status, bool waiting, const QCborArray& rows)
{
    return QCborMap{{QStringLiteral("name"), QStringLiteral("a.rar")},
                    {QStringLiteral("waiting"), waiting},
                    {QStringLiteral("listing"),
                     QCborMap{{QStringLiteral("rows"), rows},
                              {QStringLiteral("typeName"), QStringLiteral("RAR")},
                              {QStringLiteral("status"), status},
                              {QStringLiteral("fileCount"), rows.size()}}}};
}

QCborArray row(const QString& name, qint64 size, bool here)
{
    return QCborArray{name, false, size, QStringLiteral("CAFEBABE"), QString(), nullptr, QString(), here};
}

} // namespace

class tst_Archive : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_Archive"));
    }

    void names()
    {
        QVERIFY(ArchiveController::isArchive(QStringLiteral("a.ZIP")));
        QVERIFY(ArchiveController::isArchive(QStringLiteral("a.part1.rar")));
        QVERIFY(!ArchiveController::isArchive(QStringLiteral("a.mkv")));
        QVERIFY(!ArchiveController::isArchive(QStringLiteral("zip")));
    }

    // headers still on their way: asked again; a whole list is not
    void listGrowsThenIsDone()
    {
        CoreProfiles profiles{nullptr};
        CoreClient client(&profiles);
        ArchiveController c(&client);
        c.show(QString(32, u'a'), QStringLiteral("a.rar"));
        QSignalSpy changed(&c, &ArchiveController::changed);
        c.apply(reply(4, true, {}));
        QVERIFY(!c.isDone());
        QCOMPARE(c.status(), ArchiveController::tr("Fetching the table of contents..."));
        c.apply(reply(2, true, QCborArray{QCborValue(row(QStringLiteral("one"), 5, true))}));
        QVERIFY(!c.isDone());
        QCOMPARE(c.files()->count(), 1);
        c.apply(reply(1, true, {row(QStringLiteral("one"), 5, true), row(QStringLiteral("one"), qint64(6) << 32, false)}));
        QVERIFY(c.isDone());
        QCOMPARE(c.files()->count(), 2);   // the same name twice: two rows
        QCOMPARE(c.files()->get(1).value(QStringLiteral("size")).toLongLong(), qint64(6) << 32);
        QCOMPARE(c.files()->get(1).value(QStringLiteral("here")).toBool(), false);
        QCOMPARE(c.format(), QStringLiteral("RAR"));
        QCOMPARE(c.fileCount(), 2);
        QCOMPARE(changed.count(), 3);
        // another file: nothing of the last one
        c.show(QString(64, u'b'), QStringLiteral("b.zip"));
        QCOMPARE(c.files()->count(), 0);
        QVERIFY(!c.isDone());
        QVERIFY(c.status().isEmpty());
    }

    // nothing fetches its headers (seeking off): what is here, once
    void nothingOnItsWay()
    {
        CoreProfiles profiles{nullptr};
        CoreClient client(&profiles);
        ArchiveController c(&client);
        c.show(QString(32, u'a'), QStringLiteral("a.rar"));
        c.apply(reply(5, false, {}));
        QVERIFY(c.isDone());
        QCOMPARE(c.status(), ArchiveController::tr("No table of contents found"));
    }

    void aLongListEnds()
    {
        CoreProfiles profiles{nullptr};
        CoreClient client(&profiles);
        ArchiveController c(&client);
        QCborArray rows;
        for (int i = 0; i < 5000; ++i)
            rows.append(row(QString::number(i), i, true));
        c.apply(reply(1, false, rows));
        QCOMPARE(c.files()->count(), 2000);
        QCOMPARE(c.fileCount(), 5000);
    }
};

QTEST_GUILESS_MAIN(tst_Archive)
#include "tst_Archive.moc"
