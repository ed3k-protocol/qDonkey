#include "scan/QrScanner.h"

#include "core/Log.h"

#include <QCoreApplication>
#include <QPermissions>
#include <QThreadPool>
#include <QUrl>
#include <QVideoFrame>

#ifdef QDONKEY_HAVE_SCANNER
#include <ReadBarcode.h>
#endif

namespace qdonkey {

namespace {

constexpr int kFrameEveryMs = 250;   ///< a few tries per second are plenty for a still code
constexpr int kMaxSide = 1080;       ///< larger frames are scaled down first (speed)

} // namespace

QrScanner::QrScanner(QObject* parent)
    : QObject(parent)
{
    m_last.start();
}

QrScanner::~QrScanner() = default;

void QrScanner::setVideoSink(QVideoSink* sink)
{
    if (sink == m_sink)
        return;
    if (m_sink)
        disconnect(m_sink, nullptr, this, nullptr);
    m_sink = sink;
    if (m_sink)
        connect(m_sink, &QVideoSink::videoFrameChanged, this, &QrScanner::onFrame);
    emit videoSinkChanged();
}

void QrScanner::setActive(bool on)
{
    if (on == m_active)
        return;
    m_active = on;
    emit activeChanged();
}

int QrScanner::permission() const
{
    return int(qApp->checkPermission(QCameraPermission{}));
}

void QrScanner::requestPermission()
{
    qApp->requestPermission(QCameraPermission{}, this, [this](const QPermission& p) {
        if (p.status() != Qt::PermissionStatus::Granted)
            logInfo(QStringLiteral("Camera permission not granted"));
        emit permissionChanged();
    });
}

QString QrScanner::decode(const QImage& image)
{
#ifndef QDONKEY_HAVE_SCANNER
    // built without ZXing (QDONKEY_WITH_SCANNER OFF): the page says it cannot scan
    Q_UNUSED(image)
    return {};
#else
    if (image.isNull())
        return {};
    QImage gray = image.convertToFormat(QImage::Format_Grayscale8);
    if (std::max(gray.width(), gray.height()) > kMaxSide)
        gray = gray.scaled(kMaxSide, kMaxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const ZXing::ImageView view(gray.constBits(), gray.width(), gray.height(), ZXing::ImageFormat::Lum,
                                int(gray.bytesPerLine()));
    const auto options = ZXing::ReaderOptions().formats(ZXing::BarcodeFormat::QRCode).tryHarder(true).tryRotate(true);
    const ZXing::Barcode code = ZXing::ReadBarcode(view, options);
    return code.isValid() ? QString::fromStdString(code.text()) : QString();
#endif
}

bool QrScanner::available()
{
#ifdef QDONKEY_HAVE_SCANNER
    return true;
#else
    return false;
#endif
}

QString QrScanner::decodeFile(const QUrl& file)
{
    return decode(QImage(file.isLocalFile() ? file.toLocalFile() : file.toString()));
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void QrScanner::onFrame(const QVideoFrame& frame)
{
    if (!m_active || !frame.isValid() || *m_busy || m_last.elapsed() < kFrameEveryMs)
        return;
    m_last.restart();
    *m_busy = true;
    // toImage() maps the frame: here, on the frame's thread; the decoding goes to the pool
    QImage image = frame.toImage();
    QThreadPool::globalInstance()->start([self = QPointer(this), busy = m_busy, image = std::move(image)] {
        const QString text = decode(image);
        *busy = false;
        if (text.isEmpty())
            return;
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, text] {
            if (self && self->m_active) {
                logInfo(QStringLiteral("QR code read (%1 chars)").arg(text.size()));
                emit self->found(text);
            }
        }, Qt::QueuedConnection);
    });
}

} // namespace qdonkey
