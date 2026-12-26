/// @file NativeImage.cpp
/// @brief platform::decodeImage (stream/Picture.h): ImageIO on iOS and macOS, ImageDecoder on
///        Android (Pictures.java), nothing elsewhere.

#include "stream/Picture.h"

#if defined(Q_OS_APPLE)
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>

#include <memory>
#elif defined(Q_OS_ANDROID)
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace qdonkey::platform {

#if defined(Q_OS_APPLE)

namespace {

struct Release {
    void operator()(const void* ref) const { CFRelease(ref); }
};
template <class Ref>
using Owned = std::unique_ptr<std::remove_pointer_t<Ref>, Release>;

} // namespace

QImage decodeImage(const QByteArray& bytes, int maxSide)
{
    const Owned<CFDataRef> data(CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(bytes.constData()), bytes.size()));
    if (!data)
        return {};
    const Owned<CGImageSourceRef> source(CGImageSourceCreateWithData(data.get(), nullptr));
    if (!source || CGImageSourceGetCount(source.get()) == 0)
        return {};
    // a "thumbnail" made from the whole picture: upright and at most that large
    const Owned<CFNumberRef> side(CFNumberCreate(nullptr, kCFNumberIntType, &maxSide));
    const void* keys[] = {kCGImageSourceCreateThumbnailFromImageAlways, kCGImageSourceCreateThumbnailWithTransform,
                          kCGImageSourceThumbnailMaxPixelSize};
    const void* values[] = {kCFBooleanTrue, kCFBooleanTrue, side.get()};
    const Owned<CFDictionaryRef> options(CFDictionaryCreate(nullptr, keys, values, std::size(keys), &kCFTypeDictionaryKeyCallBacks,
                                                            &kCFTypeDictionaryValueCallBacks));
    const Owned<CGImageRef> image(
        CGImageSourceCreateThumbnailAtIndex(source.get(), CGImageSourceGetPrimaryImageIndex(source.get()), options.get()));
    if (!image)
        return {};
    QImage out(int(CGImageGetWidth(image.get())), int(CGImageGetHeight(image.get())), QImage::Format_ARGB32_Premultiplied);
    if (out.isNull())
        return {};
    out.fill(Qt::transparent);
    const Owned<CGColorSpaceRef> srgb(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
    const Owned<CGContextRef> context(
        CGBitmapContextCreate(out.bits(), std::size_t(out.width()), std::size_t(out.height()), 8, std::size_t(out.bytesPerLine()),
                              srgb.get(), std::uint32_t(kCGImageAlphaPremultipliedFirst) | std::uint32_t(kCGBitmapByteOrder32Host)));
    if (!context)
        return {};
    CGContextDrawImage(context.get(), CGRectMake(0, 0, out.width(), out.height()), image.get());
    return out;
}

#elif defined(Q_OS_ANDROID)

QImage decodeImage(const QByteArray& bytes, int maxSide)
{
    QJniEnvironment env;
    jbyteArray data = env->NewByteArray(jsize(bytes.size()));
    if (!data) {
        env.checkAndClearExceptions();
        return {};
    }
    env->SetByteArrayRegion(data, 0, jsize(bytes.size()), reinterpret_cast<const jbyte*>(bytes.constData()));
    // {width, height, ARGB...}
    const QJniObject pixels = QJniObject::callStaticObjectMethod("org/emuleqt/qdonkey/Pictures", "decode", "([BI)[I", data,
                                                                 jint(maxSide));
    env->DeleteLocalRef(data);
    env.checkAndClearExceptions();
    if (!pixels.isValid())
        return {};
    auto* array = pixels.object<jintArray>();
    jint size[2] = {};
    env->GetIntArrayRegion(array, 0, 2, size);
    QImage out(size[0], size[1], QImage::Format_ARGB32);
    if (out.isNull() || env->GetArrayLength(array) != 2 + size[0] * size[1])
        return {};
    for (int y = 0; y < out.height(); ++y)
        env->GetIntArrayRegion(array, 2 + y * size[0], size[0], reinterpret_cast<jint*>(out.scanLine(y)));
    return out;
}

#else

QImage decodeImage(const QByteArray&, int)
{
    return {};
}

#endif

} // namespace qdonkey::platform
