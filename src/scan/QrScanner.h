#pragma once

/// @file QrScanner.h
/// @brief Reads QR codes from camera frames (a VideoOutput's videoSink) with ZXing-C++: pair
///        links and ed3k links. Frames are decoded on a pool thread, a few per second.

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <QVideoSink>
#include <QtQmlIntegration/qqmlintegration.h>

#include <atomic>
#include <memory>

namespace qdonkey {

class QrScanner : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVideoSink* videoSink READ videoSink WRITE setVideoSink NOTIFY videoSinkChanged)
    /// off: frames are ignored (dialog closed, a code already taken)
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY activeChanged)
    /// camera permission: Qt::PermissionStatus (0 undetermined, 1 granted, 2 denied)
    Q_PROPERTY(int permission READ permission NOTIFY permissionChanged)

public:
    explicit QrScanner(QObject* parent = nullptr);
    ~QrScanner() override;

    [[nodiscard]] QVideoSink* videoSink() const { return m_sink; }
    void setVideoSink(QVideoSink* sink);
    [[nodiscard]] bool isActive() const { return m_active; }
    void setActive(bool on);
    [[nodiscard]] int permission() const;
    /// Asks for the camera (system dialog the first time): permissionChanged
    Q_INVOKABLE void requestPermission();

    /// The text of the first QR code in @p image, "" none (tests, a picked screenshot)
    [[nodiscard]] static QString decode(const QImage& image);
    /// Same for a picture file (file:// or path): pick a screenshot of a pair code
    Q_INVOKABLE static QString decodeFile(const QUrl& file);
    /// Built with a decoder (QDONKEY_WITH_SCANNER)
    Q_INVOKABLE static bool available();

signals:
    void videoSinkChanged();
    void activeChanged();
    void permissionChanged();
    void found(const QString& text);

private:
    void onFrame(const QVideoFrame& frame);

    QPointer<QVideoSink> m_sink;
    bool m_active = true;
    QElapsedTimer m_last;
    /// a frame is being decoded; shared with the pool job (it may outlive this)
    std::shared_ptr<std::atomic_bool> m_busy = std::make_shared<std::atomic_bool>(false);
};

} // namespace qdonkey
