#include "stream/Picture.h"

#include <QBuffer>
#include <QImageReader>
#include <QMutex>

namespace qdonkey {

namespace {

QImage decodeByQt(const QByteArray& bytes, int maxSide)
{
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    // a vector picture has no pixels of its own: drawn large enough to zoom
    const bool vector = reader.format().startsWith("svg");
    if (size.isValid() && (vector || std::max(size.width(), size.height()) > maxSide))
        reader.setScaledSize(size.scaled(QSize(maxSide, maxSide) / (vector ? 2 : 1), Qt::KeepAspectRatio));
    return reader.read();
}

struct Kept {
    QMutex mutex;
    int number = 0;
    QByteArray bytes;
};

Kept& kept()
{
    static Kept k;
    return k;
}

} // namespace

QImage decodePicture(const QByteArray& bytes, int maxSide)
{
    if (bytes.isEmpty())
        return {};
    QBuffer probe;
    probe.setData(bytes);
    probe.open(QIODevice::ReadOnly);
    if (!QImageReader::imageFormat(&probe).startsWith("svg"))
        if (QImage img = platform::decodeImage(bytes, maxSide); !img.isNull())
            return img;
    return decodeByQt(bytes, maxSide);
}

QString keepPicture(const QByteArray& bytes)
{
    Kept& k = kept();
    const QMutexLocker lock(&k.mutex);
    k.bytes = bytes;
    return QString::number(++k.number);
}

QByteArray keptPicture(const QString& id)
{
    Kept& k = kept();
    const QMutexLocker lock(&k.mutex);
    return id == QString::number(k.number) ? k.bytes : QByteArray();
}

} // namespace qdonkey
