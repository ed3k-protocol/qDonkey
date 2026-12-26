#pragma once

/// @file PictureProvider.h
/// @brief "image://picture/mem/<n>" (keepPicture) and "image://picture/file/<percent-encoded
///        path>" through decodePicture: formats Qt has no plugin for on a phone. Off the GUI
///        thread.

#include "stream/Picture.h"

#include <QFile>
#include <QQuickImageProvider>
#include <QUrl>

namespace qdonkey {

class PictureProvider : public QQuickImageProvider {
public:
    PictureProvider()
        : QQuickImageProvider(QQuickImageProvider::Image, QQmlImageProviderBase::ForceAsynchronousImageLoading)
    {
    }

    QImage requestImage(const QString& id, QSize* size, const QSize& requested) override
    {
        QByteArray bytes;
        if (id.startsWith(u"mem/")) {
            bytes = keptPicture(id.mid(4));
        } else if (id.startsWith(u"file/")) {
            QFile f(QUrl::fromPercentEncoding(id.mid(5).toLatin1()));
            if (f.open(QIODevice::ReadOnly))
                bytes = f.readAll();
        }
        const int want = std::max(requested.width(), requested.height());
        const QImage img = decodePicture(bytes, want > 0 ? std::min(want, kPictureSide) : kPictureSide);
        if (size)
            *size = img.size();
        return img;
    }
};

} // namespace qdonkey
