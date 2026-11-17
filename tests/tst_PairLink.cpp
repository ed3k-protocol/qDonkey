/// @file tst_PairLink.cpp
/// @brief qdonkey://pair links as eMuleQt's PhonePairDialog writes them.

#include "core/PairLink.h"

#include <QTest>

using namespace qdonkey;

class tst_PairLink : public QObject {
    Q_OBJECT

private slots:
    void fullLink();
    void tokenWithDelimiters();
    void ipv6Host();
    void minimal();
    void rejects();
    void fingerprintForms();
};

void tst_PairLink::fullLink()
{
    const auto p = PairLink::parse(QStringLiteral(
        "qdonkey://pair?h=example.org&p=4799&fp=5461d30657c9d976190c3bfa90ae45dffe2f1a3fd28e89f18f98833269bb6541&t=abc"));
    QVERIFY(p);
    QCOMPARE(p->host, QStringLiteral("example.org"));
    QCOMPARE(p->port, 4799);
    QCOMPARE(p->fingerprint, QStringLiteral("5461d30657c9d976190c3bfa90ae45dffe2f1a3fd28e89f18f98833269bb6541"));
    QCOMPARE(p->token, QStringLiteral("abc"));
}

void tst_PairLink::tokenWithDelimiters()
{
    // PhonePairDialog percent-encodes each value: & = + % survive
    const auto p = PairLink::parse(QStringLiteral("qdonkey://pair?h=192.0.2.7&p=4712&t=a%26b%3Dc%2Bd%25e%20f"));
    QVERIFY(p);
    QCOMPARE(p->token, QStringLiteral("a&b=c+d%e f"));
}

void tst_PairLink::ipv6Host()
{
    const auto p = PairLink::parse(QStringLiteral("qdonkey://pair?h=2001%3Adb8%3A%3A1&p=4712"));
    QVERIFY(p);
    QCOMPARE(p->host, QStringLiteral("2001:db8::1"));
}

void tst_PairLink::minimal()
{
    const auto p = PairLink::parse(QStringLiteral("qdonkey://pair?h=host"));
    QVERIFY(p);
    QCOMPARE(p->port, 4712);
    QVERIFY(p->token.isEmpty());
    QVERIFY(p->fingerprint.isEmpty());
}

void tst_PairLink::rejects()
{
    QVERIFY(!PairLink::parse(QStringLiteral("qdonkey://pair?p=4712")));
    QVERIFY(!PairLink::parse(QStringLiteral("https://pair?h=x")));
    QVERIFY(!PairLink::parse(QStringLiteral("qdonkey://other?h=x")));
    QVERIFY(!PairLink::parse(QString()));
}

void tst_PairLink::fingerprintForms()
{
    const QString hex(64, u'a');
    QString colons;
    for (int i = 0; i < 32; ++i)
        colons += (i ? QStringLiteral(":AA") : QStringLiteral("AA"));
    QCOMPARE(PairLink::normalizeFingerprint(colons), hex);
    QVERIFY(PairLink::normalizeFingerprint(QStringLiteral("abcd")).isEmpty());
}

QTEST_GUILESS_MAIN(tst_PairLink)
#include "tst_PairLink.moc"
