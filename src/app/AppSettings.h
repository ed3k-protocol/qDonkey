#pragma once

/// @file AppSettings.h
/// @brief The phone app's own settings (QSettings, QML singleton "Settings"): battery saving,
///        notifications, room media. Battery saving (docs/app-management.md) slows polling,
///        drops row pushes, stops the idle ed3k leaf and loads no room media by itself.

#include "core/QmlInstance.h"

#include <QObject>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

namespace qdonkey {

class AppSettings : public QObject, public QmlInstance<AppSettings> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Settings)
    QML_SINGLETON
    Q_PROPERTY(BatteryMode batteryMode READ batteryMode WRITE setBatteryMode NOTIFY changed)
    /// battery saving in force now (On, or Auto while the phone saves power)
    Q_PROPERTY(bool saving READ saving NOTIFY savingChanged)
    /// the phone's own power saver is on
    Q_PROPERTY(bool systemSaving READ systemSaving NOTIFY savingChanged)
    Q_PROPERTY(bool notifyFinished READ notifyFinished WRITE setNotifyFinished NOTIFY changed)
    /// also while the app is closed: a look at the core now and then (FinishCheck)
    Q_PROPERTY(bool notifyClosed READ notifyClosed WRITE setNotifyClosed NOTIFY changed)
    /// room images (and videos when the core fetched them) load by themselves
    Q_PROPERTY(bool roomMedia READ roomMedia WRITE setRoomMedia NOTIFY changed)
    /// roomMedia and not saving
    Q_PROPERTY(bool roomMediaAuto READ roomMediaAuto NOTIFY savingChanged)

public:
    enum class BatteryMode { Off = 0, On = 1, Auto = 2 };
    Q_ENUM(BatteryMode)

    /// The one instance (also without QML: tests)
    static AppSettings& instance();

    [[nodiscard]] BatteryMode batteryMode() const { return m_mode; }
    void setBatteryMode(BatteryMode mode);
    [[nodiscard]] bool saving() const;
    [[nodiscard]] bool systemSaving() const { return m_systemSaving; }
    [[nodiscard]] bool notifyFinished() const { return m_notifyFinished; }
    void setNotifyFinished(bool on);
    [[nodiscard]] bool notifyClosed() const { return m_notifyClosed; }
    void setNotifyClosed(bool on);
    /// Closed-app check interval: 0 off (either switch off, battery saving On)
    [[nodiscard]] int checkMinutes() const;
    [[nodiscard]] bool roomMedia() const { return m_roomMedia; }
    void setRoomMedia(bool on);
    [[nodiscard]] bool roomMediaAuto() const { return m_roomMedia && !saving(); }

    /// Polling interval for @p baseMs under the current mode
    [[nodiscard]] int pollMs(int baseMs) const;
    /// How long the core link (and a tunnel's leaf) stays up after the app went to the
    /// background, for finish notifications: Android without battery saving; 0 = drop at once
    [[nodiscard]] int backgroundGraceMs() const;

signals:
    /// any setting (checkMinutes may differ)
    void changed();
    void savingChanged();

private:
    AppSettings();
    void checkSystem();
    void save();

    BatteryMode m_mode = BatteryMode::Auto;
    bool m_systemSaving = false;
    bool m_notifyFinished = true;
    bool m_notifyClosed = true;
    bool m_roomMedia = true;
    QTimer m_systemPoll;
};

} // namespace qdonkey
