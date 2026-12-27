#pragma once

/// @file PhoneStyle.h
/// @brief Which phone's look this build has: fixed per OS at compile time. A desktop build has
///        both, picked with QDONKEY_LOOK=ios|android (development).

#include <QObject>
#include <QString>
#include <qqmlregistration.h>

namespace qdonkey {

/// Name for QQuickStyle: a style of ours (styles/<name>), and Qt's below it for the rest
struct PhoneStyle {
    QString style;
    QString fallback;
};

#if defined(Q_OS_IOS)
inline constexpr bool kBuiltForIos = true;
#else
inline constexpr bool kBuiltForIos = false;
#endif

[[nodiscard]] inline bool looksLikeIos()
{
#if defined(Q_OS_IOS) || defined(Q_OS_ANDROID)
    return kBuiltForIos;
#else
    static const bool ios = qgetenv("QDONKEY_LOOK") == "ios";
    return ios;
#endif
}

[[nodiscard]] inline PhoneStyle phoneStyle()
{
#if defined(Q_OS_IOS)
    return {QStringLiteral("Cupertino"), QStringLiteral("iOS")};
#elif defined(Q_OS_ANDROID)
    return {QStringLiteral("MaterialYou"), QStringLiteral("Material")};
#else
    // Qt has its iOS style on Apple systems only
    return looksLikeIos() ? PhoneStyle{QStringLiteral("Cupertino"), QStringLiteral("iOS")}
                          : PhoneStyle{QStringLiteral("MaterialYou"), QStringLiteral("Material")};
#endif
}

/// "Phone" in QML: Theme.qml builds on it
class Phone : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool ios READ ios CONSTANT)

public:
    using QObject::QObject;
    [[nodiscard]] bool ios() const { return looksLikeIos(); }
};

} // namespace qdonkey
