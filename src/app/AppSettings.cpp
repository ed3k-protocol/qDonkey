#include "app/AppSettings.h"

#include "core/Log.h"
#include "platform/Platform.h"

#include <QGuiApplication>
#include <QSettings>

#include <algorithm>

namespace qdonkey {

namespace {

constexpr int kSystemPollMs = 60000;   ///< no change signal for the power saver: ask now and then
constexpr int kSavingFactor = 3;       ///< polls this much slower while saving
constexpr int kBackgroundGraceMs = 10 * 60 * 1000;   ///< Android: finish notifications
constexpr int kShortGraceMs = 60 * 1000;             ///< app switched, phone locked for a moment

const QString kMode = QStringLiteral("app/batteryMode");
const QString kNotify = QStringLiteral("app/notifyFinished");
const QString kRoomMedia = QStringLiteral("app/roomMedia");
const QString kNotifyClosed = QStringLiteral("app/notifyClosed");
const QString kNotifyMessages = QStringLiteral("app/notifyMessages");
const QString kNotifyText = QStringLiteral("app/notifyText");
const QString kLastTab = QStringLiteral("view/tab");
const QString kLastChat = QStringLiteral("view/chat");
constexpr int kCheckMinutes = 30;      ///< closed-app look; Android runs a job at most every 15

} // namespace

AppSettings& AppSettings::instance()
{
    static AppSettings* s = [] {
        auto* a = new AppSettings;
        s_instance = a;
        return a;
    }();
    return *s;
}

void AppSettings::setBatteryMode(BatteryMode mode)
{
    if (mode == m_mode)
        return;
    const bool was = saving();
    m_mode = mode;
    save();
    emit changed();
    if (saving() != was) {
        logInfo(QStringLiteral("Battery saving %1").arg(saving() ? QStringLiteral("on") : QStringLiteral("off")));
        emit savingChanged();
    }
}

bool AppSettings::saving() const
{
    return m_mode == BatteryMode::On || (m_mode == BatteryMode::Auto && m_systemSaving);
}

void AppSettings::setNotifyFinished(bool on)
{
    if (on == m_notifyFinished)
        return;
    m_notifyFinished = on;
    save();
    emit changed();
    if (on)
        platform::requestNotifications();
}

void AppSettings::setNotifyClosed(bool on)
{
    if (on == m_notifyClosed)
        return;
    m_notifyClosed = on;
    save();
    emit changed();
}

void AppSettings::setNotifyMessages(bool on)
{
    if (on == m_notifyMessages)
        return;
    m_notifyMessages = on;
    save();
    emit changed();
    if (on)
        platform::requestNotifications();
}

void AppSettings::setNotifyText(bool on)
{
    if (on == m_notifyText)
        return;
    m_notifyText = on;
    save();
    emit changed();
}

int AppSettings::checkMinutes() const
{
    // Auto: the check itself skips while the phone saves power
    return (m_notifyFinished || m_notifyMessages) && m_notifyClosed && m_mode != BatteryMode::On ? kCheckMinutes : 0;
}

void AppSettings::setRoomMedia(bool on)
{
    if (on == m_roomMedia)
        return;
    m_roomMedia = on;
    save();
    emit changed();
    emit savingChanged();   // roomMediaAuto
}

int AppSettings::lastTab() const
{
    return QSettings().value(kLastTab, 0).toInt();
}

QVariantMap AppSettings::lastChat() const
{
    return QSettings().value(kLastChat).toMap();
}

void AppSettings::saveView(int tab, const QVariantMap& chat)
{
    QSettings s;
    s.setValue(kLastTab, tab);
    s.setValue(kLastChat, chat);
}

int AppSettings::pollMs(int baseMs) const
{
    return saving() ? baseMs * kSavingFactor : baseMs;
}

int AppSettings::backgroundGraceMs() const
{
#if defined(Q_OS_ANDROID)
    // Qt's thread runs on in the background there; iOS suspends the process within seconds
    // was: 0 while saving; a quiet link for a minute costs less than a new login
    return saving() ? kShortGraceMs : kBackgroundGraceMs;
#else
    return kShortGraceMs;
#endif
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

AppSettings::AppSettings()
{
    QSettings s;
    m_mode = static_cast<BatteryMode>(std::clamp(s.value(kMode, int(BatteryMode::Auto)).toInt(), 0, 2));
    m_notifyFinished = s.value(kNotify, true).toBool();
    m_roomMedia = s.value(kRoomMedia, true).toBool();
    m_notifyClosed = s.value(kNotifyClosed, true).toBool();
    m_notifyMessages = s.value(kNotifyMessages, true).toBool();
    m_notifyText = s.value(kNotifyText, true).toBool();
    m_systemSaving = platform::systemPowerSave();

    m_systemPoll.setInterval(kSystemPollMs);
    connect(&m_systemPoll, &QTimer::timeout, this, &AppSettings::checkSystem);
    m_systemPoll.start();
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState st) {
            if (st == Qt::ApplicationActive)
                checkSystem();
        });
}

void AppSettings::checkSystem()
{
    const bool now = platform::systemPowerSave();
    if (now == m_systemSaving)
        return;
    const bool was = saving();
    m_systemSaving = now;
    emit savingChanged();
    if (saving() != was)
        logInfo(QStringLiteral("Battery saving %1 (phone power saver)").arg(saving() ? QStringLiteral("on") : QStringLiteral("off")));
}

void AppSettings::save()
{
    QSettings s;
    s.setValue(kMode, int(m_mode));
    s.setValue(kNotify, m_notifyFinished);
    s.setValue(kRoomMedia, m_roomMedia);
    s.setValue(kNotifyClosed, m_notifyClosed);
    s.setValue(kNotifyMessages, m_notifyMessages);
    s.setValue(kNotifyText, m_notifyText);
}

} // namespace qdonkey
