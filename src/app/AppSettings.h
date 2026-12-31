#pragma once

/// @file AppSettings.h
/// @brief The phone app's own settings (QSettings, QML singleton "Settings"): battery saving,
///        notifications, room media. Battery saving (docs/app-management.md) slows polling,
///        drops row pushes, stops the idle ed3k leaf and loads no room media by itself.

#include "core/QmlInstance.h"

#include <QObject>
#include <QTimer>
#include <QVariantMap>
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
    /// chat messages while the app is away (ChatNotices)
    Q_PROPERTY(bool notifyMessages READ notifyMessages WRITE setNotifyMessages NOTIFY changed)
    /// their notifications show who wrote and the text, else only that there is one
    Q_PROPERTY(bool notifyText READ notifyText WRITE setNotifyText NOTIFY changed)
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
    [[nodiscard]] bool notifyMessages() const { return m_notifyMessages; }
    void setNotifyMessages(bool on);
    [[nodiscard]] bool notifyText() const { return m_notifyText; }
    void setNotifyText(bool on);
    /// Closed-app check interval: 0 off (nothing to tell, switched off, battery saving On)
    [[nodiscard]] int checkMinutes() const;
    [[nodiscard]] bool roomMedia() const { return m_roomMedia; }
    void setRoomMedia(bool on);
    [[nodiscard]] bool roomMediaAuto() const { return m_roomMedia && !saving(); }

    /// Where the user was, for the next start: the system ends the app in the background.
    /// @p chat of saveView: {core, kind, id}, {} none
    Q_INVOKABLE int lastTab() const;
    Q_INVOKABLE QVariantMap lastChat() const;
    Q_INVOKABLE void saveView(int tab, const QVariantMap& chat);

    /// Polling interval for @p baseMs under the current mode
    [[nodiscard]] int pollMs(int baseMs) const;
    /// How long the core link (and a tunnel's leaf) stays up, quiet, after the app went to the
    /// background: a minute, so a short look elsewhere needs no new login; Android without
    /// battery saving longer, for finish notifications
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
    bool m_notifyMessages = true;
    bool m_notifyText = true;
    bool m_roomMedia = true;
    QTimer m_systemPoll;
};

} // namespace qdonkey
