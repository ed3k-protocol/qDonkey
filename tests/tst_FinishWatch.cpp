/// @file tst_FinishWatch.cpp
/// @brief FinishWatch (a finish is told once, across processes) and the desktop secret store.

#include "app/FinishWatch.h"
#include "platform/Platform.h"

#include <QCborMap>
#include <QCoreApplication>
#include <QSettings>
#include <QStandardPaths>
#include <QTest>

using namespace qdonkey;

namespace {

QCborMap row(const QString& id, const QString& name, int state)
{
    return QCborMap{{QStringLiteral("root"), id}, {QStringLiteral("name"), name}, {QStringLiteral("state"), state}};
}

} // namespace

class tst_FinishWatch : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("eMuleQtTest"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_FinishWatch"));
    }
    void init() { QSettings().clear(); }
    void cleanupTestCase() { QSettings().clear(); }

    // the first look of a core knows nothing yet: no news, even for complete rows
    void firstLookTellsNothing()
    {
        FinishWatch w(QStringLiteral("10.0.0.2:4712"), QStringLiteral("ed3k"));
        QVERIFY(w.update(QCborArray{row(QStringLiteral("a"), QStringLiteral("A"), 3)}, QStringLiteral("root")).isEmpty());
    }

    // open, then complete: told once; a second look tells nothing more
    void finishToldOnce()
    {
        FinishWatch w(QStringLiteral("10.0.0.2:4712"), QStringLiteral("ed3k"));
        w.update(QCborArray{row(QStringLiteral("a"), QStringLiteral("A"), 0), row(QStringLiteral("b"), QStringLiteral("B"), 1)},
                 QStringLiteral("root"));
        const QCborArray done{row(QStringLiteral("a"), QStringLiteral("A"), 3), row(QStringLiteral("b"), QStringLiteral("B"), 1)};
        QCOMPARE(w.update(done, QStringLiteral("root")), QStringList{QStringLiteral("A")});
        QVERIFY(w.update(done, QStringLiteral("root")).isEmpty());
    }

    // another instance (the check process) sees what the app stored, and the other way round
    void sharedAcrossInstances()
    {
        FinishWatch app(QStringLiteral("10.0.0.2:4712"), QStringLiteral("ed2k"));
        app.update(QCborArray{row(QStringLiteral("h1"), QStringLiteral("One"), 0)}, QStringLiteral("root"));
        FinishWatch check(QStringLiteral("10.0.0.2:4712"), QStringLiteral("ed2k"));
        const QCborArray done{row(QStringLiteral("h1"), QStringLiteral("One"), 3)};
        QCOMPARE(check.update(done, QStringLiteral("root")), QStringList{QStringLiteral("One")});
        QVERIFY(app.update(done, QStringLiteral("root")).isEmpty());   // not twice
    }

    // cores and lists do not mix; a removed download is simply forgotten
    void keyedByCoreAndList()
    {
        FinishWatch a(QStringLiteral("10.0.0.2:4712"), QStringLiteral("ed3k"));
        FinishWatch b(QStringLiteral("10.0.0.3:4712"), QStringLiteral("ed3k"));
        a.update(QCborArray{row(QStringLiteral("x"), QStringLiteral("X"), 0)}, QStringLiteral("root"));
        b.update(QCborArray{}, QStringLiteral("root"));
        QVERIFY(b.update(QCborArray{row(QStringLiteral("x"), QStringLiteral("X"), 3)}, QStringLiteral("root")).isEmpty());
        a.update(QCborArray{}, QStringLiteral("root"));   // cancelled
        QVERIFY(a.update(QCborArray{row(QStringLiteral("x"), QStringLiteral("X"), 3)}, QStringLiteral("root")).isEmpty());
    }

    // desktop stand-in of the secret store: set, read, replace, remove
    void secretRoundTrip()
    {
        const QString name = QStringLiteral("core/10.0.0.2:4712/token");
        QVERIFY(!platform::secret(name));
        QVERIFY(platform::setSecret(name, QByteArrayLiteral("t0k\x00en")));
        QCOMPARE(platform::secret(name).value_or(QByteArray()), QByteArrayLiteral("t0k\x00en"));
        QVERIFY(platform::setSecret(name, QByteArrayLiteral("new")));
        QCOMPARE(platform::secret(name).value_or(QByteArray()), QByteArrayLiteral("new"));
        platform::removeSecret(name);
        QVERIFY(!platform::secret(name));
    }
};

QTEST_GUILESS_MAIN(tst_FinishWatch)
#include "tst_FinishWatch.moc"
