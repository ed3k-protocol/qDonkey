#pragma once

/// @file Picture.h
/// @brief Decodes a picture by its bytes, whatever its name says: the system's decoder first
///        (iOS/macOS ImageIO, Android ImageDecoder: HEIC, WebP, AVIF, TIFF, JPEG 2000, PSD, raw
///        photos as the system knows them), then Qt's (JPEG, PNG, GIF, BMP, ICO, SVG).

#include <QByteArray>
#include <QImage>
#include <QString>

namespace qdonkey {

/// Longest side shown: enough to zoom, and the memory of one such picture is bearable (64 MiB)
inline constexpr int kPictureSide = 4096;

/// Upright (EXIF), at most @p maxSide long. Null: not a picture these decoders know. Any thread.
[[nodiscard]] QImage decodePicture(const QByteArray& bytes, int maxSide = kPictureSide);

/// The bytes of the picture on screen for the image provider ("image://picture/mem/<n>"); the
/// one before is let go. Any thread.
[[nodiscard]] QString keepPicture(const QByteArray& bytes);
[[nodiscard]] QByteArray keptPicture(const QString& id);

namespace platform {
/// The system's decoder; null: none, or it does not know the format
[[nodiscard]] QImage decodeImage(const QByteArray& bytes, int maxSide);
} // namespace platform

} // namespace qdonkey
