/// @file tst_Pictures.cpp
/// @brief decodePicture: by the bytes, not the name; large ones scaled, broken ones refused.
///        QDONKEY_TEST_PICTURES=<dir>: every file in it decodes (HEIC, AVIF, ... of the system).

#include "stream/Picture.h"

#include <QBuffer>
#include <QDir>
#include <QtTest>

using namespace qdonkey;

namespace {

QByteArray encoded(const QImage& img, const char* format)
{
    QBuffer b;
    b.open(QIODevice::WriteOnly);
    return img.save(&b, format) ? b.data() : QByteArray();
}

} // namespace

class tst_Pictures : public QObject {
    Q_OBJECT

private slots:
    void formats_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QImage img(120, 80, QImage::Format_RGB32);
        img.fill(Qt::red);
        for (const char* f : {"jpg", "png", "bmp"})
            QTest::newRow(f) << encoded(img, f);
    }
    void formats()
    {
        QFETCH(QByteArray, bytes);
        QVERIFY(!bytes.isEmpty());
        const QImage out = decodePicture(bytes);
        QCOMPARE(out.size(), QSize(120, 80));
        const QColor c = out.pixelColor(60, 40);
        QVERIFY2(c.red() > 200 && c.green() < 60 && c.blue() < 60, qPrintable(c.name()));
    }

    void largeIsScaled()
    {
        QImage img(3000, 1500, QImage::Format_RGB32);
        img.fill(Qt::blue);
        QCOMPARE(decodePicture(encoded(img, "jpg"), 1000).size(), QSize(1000, 500));
    }

    void notAPicture()
    {
        QVERIFY(decodePicture({}).isNull());
        QVERIFY(decodePicture(QByteArray(5000, 'x')).isNull());
        QVERIFY(decodePicture(QByteArrayLiteral("\xff\xd8\xff\xe0")).isNull());
    }

    void onlyTheLastIsKept()
    {
        const QString a = keepPicture("a");
        const QString b = keepPicture("b");
        QVERIFY(keptPicture(a).isEmpty());
        QCOMPARE(keptPicture(b), QByteArray("b"));
    }

    void folder()
    {
        const QString dir = qEnvironmentVariable("QDONKEY_TEST_PICTURES");
        if (dir.isEmpty())
            QSKIP("QDONKEY_TEST_PICTURES not set");
        for (const QFileInfo& fi : QDir(dir).entryInfoList(QDir::Files)) {
            QFile f(fi.filePath());
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QImage img = decodePicture(f.readAll());
            QVERIFY2(!img.isNull(), qPrintable(fi.fileName()));
            qInfo("%s: %d x %d", qPrintable(fi.fileName()), img.width(), img.height());
        }
    }
};

QTEST_GUILESS_MAIN(tst_Pictures)
#include "tst_Pictures.moc"
