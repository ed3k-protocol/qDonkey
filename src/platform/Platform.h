#pragma once

/// @file Platform.h
/// @brief The few phone services Qt has no API for: the system power saver, local
///        notifications, the closed-app finish check, secrets, handing a file to another app.
///        Android: JNI + platform/android/src (Platform.cpp), iOS: Objective-C++
///        (Platform_ios.mm), desktop: stand-ins.

#include <QByteArray>
#include <QString>

#include <functional>
#include <optional>

namespace qdonkey::platform {

/// The phone's own power saving is on (Android battery saver, iOS Low Power Mode)
[[nodiscard]] bool systemPowerSave();

/// Android: the link that started the app was read, a restart must not open it again
void startLinkTaken();

/// Ask once for the right to post notifications (Android 13+, iOS); no-op where not needed
void requestNotifications();

/// A local notification; tapping it opens the app. @p id: same id replaces the last one.
void notify(int id, const QString& title, const QString& text);

/// A message of the chat named by link @p chat (ChatNotices): several stay together, a tap opens
/// that chat. Android: a channel of its own.
void notifyMessage(const QString& chat, const QString& title, const QString& text);
/// That chat was read: its notifications go
void clearMessages(const QString& chat);
/// iOS: a tapped message's link; one tapped before this is set comes then. Android opens the
/// link itself (the app's qdonkey: scheme).
void setNotificationHandler(std::function<void(const QString& chat)> handler);

/// The screen stays on and unlocked (a video plays)
void keepScreenOn(bool on);

/// iOS: the keyboard goes, whatever Qt thinks of it, and a window left shifted for it comes back.
/// Elsewhere nothing.
void hideKeyboard();
/// iOS: closes the Paste/Select menu over a text field and opens the Cut/Copy one for the text selected
/// right after this call. Elsewhere nothing.
void reopenEditMenu();

/// Closed-app finish check (FinishCheck) about every @p minutes; 0 = off. Android: a
/// JobScheduler job (any network, kept over reboots), iOS: background app refresh (the system
/// picks the time), desktop: nothing
void scheduleCheck(int minutes);
/// The check process is done: Android ends the job and the service process; elsewhere quits
/// the event loop
void checkDone();
/// iOS: the app refresh task calls @p handler inside the app, which calls `finished` when
/// done (or the system cut it off). Elsewhere unused.
void setCheckHandler(std::function<void(std::function<void()> finished)> handler);

/// A secret (core token, pair secret, node key seed) by @p name: iOS Keychain (this device
/// only, after first unlock), Android sealed with an AndroidKeyStore AES key into QSettings,
/// desktop plain QSettings (development). nullopt: none.
[[nodiscard]] std::optional<QByteArray> secret(const QString& name);
bool setSecret(const QString& name, const QByteArray& value);
void removeSecret(const QString& name);
/// The secrets are in a hardware-backed store (iOS Keychain, Android Keystore)
[[nodiscard]] bool secretsProtected();

/// App in the background: @p on asks the system for run time to keep the core link (iOS about
/// 30 s, else it freezes the app within seconds and a locked phone's sockets go); off gives it
/// back. Elsewhere the app runs on: nothing to do.
void keepRunning(bool on);

/// Hands a local file to another app: iOS share sheet (Open in, Save to Files), elsewhere
/// QDesktopServices::openUrl (Android through the FileProvider). False: nothing took it.
bool openFile(const QString& path);
/// The phone's share sheet for a local file, or for text: another app, a person. False: none
bool shareFile(const QString& path);
bool shareText(const QString& text);

} // namespace qdonkey::platform
