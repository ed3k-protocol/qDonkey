#pragma once

/// @file Platform.h
/// @brief The few phone services Qt has no API for: the system power saver, local
///        notifications. Android: JNI (Platform.cpp), iOS: Objective-C++ (Platform_ios.mm),
///        desktop: no-ops.

#include <QString>

namespace qdonkey::platform {

/// The phone's own power saving is on (Android battery saver, iOS Low Power Mode)
[[nodiscard]] bool systemPowerSave();

/// Ask once for the right to post notifications (Android 13+, iOS); no-op where not needed
void requestNotifications();

/// A local notification; tapping it opens the app. @p id: same id replaces the last one.
void notify(int id, const QString& title, const QString& text);

} // namespace qdonkey::platform
