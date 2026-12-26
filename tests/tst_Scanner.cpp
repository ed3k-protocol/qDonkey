/// @file tst_Scanner.cpp
/// @brief QrScanner::decode reads what eMuleQt's Pair Phone dialog draws (same qrcodegen).

#include "scan/QrScanner.h"

#include "qrcodegen.hpp"

#include <QImage>
#include <QPainter>
#include <QTest>
#include <QTransform>

using qdonkey::QrScanner;

class tst_Scanner : public QObject {
    Q_OBJECT

private slots:
    void pairLink();
    void rotatedAndScaled();
    void fullPairCode();
    void noCode();

private:
    static QImage render(const QString& text, int scale);
};

void tst_Scanner::pairLink()
{
    const QString link = QStringLiteral("qdonkey://pair?h=192.0.2.10&p=4712&fp=%1&t=secret-token&n=%2&ps=%3&u=5663")
                             .arg(QString(64, u'a'), QString(32, u'b'), QString(32, u'c'));
    QCOMPARE(QrScanner::decode(render(link, 6)), link);
}

void tst_Scanner::rotatedAndScaled()
{
    // a phone held askew over a screen: rotated, small, grey background
    const QString link = QStringLiteral("ed3k:room?r=0123456789abcdef0123456789abcdef&t=Test");
    const QImage code = render(link, 4).transformed(QTransform().rotate(90));
    QImage photo(1280, 720, QImage::Format_RGB32);
    photo.fill(QColor(200, 200, 200));
    QPainter(&photo).drawImage(500, 150, code);
    QCOMPARE(QrScanner::decode(photo), link);
}

// Pair Phone with as many room identities as its code takes (QrLinkDialog::kMaxLink), photographed:
// smaller than drawn, a bit askew and soft
void tst_Scanner::fullPairCode()
{
    QString link = QStringLiteral("qdonkey://pair?i=");
    for (int i = 0; link.size() < 1200; ++i)
        link += QString::fromLatin1(QByteArray::number(i * 7919 + 104729, 36));
    link.truncate(1200);
    const QImage code = render(link, 4);
    const QImage seen = code.scaledToWidth(int(code.width() * 0.8), Qt::SmoothTransformation)
                            .transformed(QTransform().rotate(4), Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32);
    QImage photo(1920, 1080, QImage::Format_RGB32);
    photo.fill(Qt::white);
    QPainter(&photo).drawImage(500, 200, seen);
    QCOMPARE(QrScanner::decode(photo), link);
}

void tst_Scanner::noCode()
{
    QImage blank(640, 480, QImage::Format_RGB32);
    blank.fill(Qt::white);
    QVERIFY(QrScanner::decode(blank).isEmpty());
    QVERIFY(QrScanner::decode(QImage()).isEmpty());
}

QImage tst_Scanner::render(const QString& text, int scale)
{
    using qrcodegen::QrCode;
    const QrCode qr = QrCode::encodeText(text.toUtf8().constData(), text.size() > 700 ? QrCode::Ecc::LOW : QrCode::Ecc::MEDIUM);
    const int quiet = 4;
    const int n = qr.getSize();
    QImage img((n + 2 * quiet) * scale, (n + 2 * quiet) * scale, QImage::Format_RGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            if (qr.getModule(x, y))
                p.fillRect((x + quiet) * scale, (y + quiet) * scale, scale, scale, Qt::black);
    return img;
}

QTEST_MAIN(tst_Scanner)
#include "tst_Scanner.moc"
