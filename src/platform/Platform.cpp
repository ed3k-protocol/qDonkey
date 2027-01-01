#include "platform/Platform.h"

#include "core/Log.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QMimeDatabase>
#include <QSettings>
#include <QUrl>

#if defined(Q_OS_ANDROID)
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>

#include <cstring>
#endif

namespace qdonkey::platform {

#if defined(Q_OS_ANDROID)

namespace {

constexpr jint kImportanceDefault = 3;          // NotificationManager.IMPORTANCE_DEFAULT
constexpr jint kPendingImmutable = 0x04000000;  // PendingIntent.FLAG_IMMUTABLE
constexpr jint kPendingUpdate = 0x08000000;     // PendingIntent.FLAG_UPDATE_CURRENT
constexpr jint kTiramisu = 33;                  // POST_NOTIFICATIONS is a runtime permission
constexpr jint kImportanceHigh = 4;             // IMPORTANCE_HIGH: shown over other apps
constexpr jint kKeepScreenOn = 0x80;            // WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
const char* const kChannel = "downloads";
const char* const kMessageChannel = "messages";
const char* const kPostPermission = "android.permission.POST_NOTIFICATIONS";
const char* const kSealedPrefix = "ks1:";       // SecretBox text in QSettings

QJniObject context()
{
    return QNativeInterface::QAndroidApplication::context();
}

QJniObject systemService(const char* name)
{
    const QJniObject key = QJniObject::getStaticObjectField("android/content/Context", name, "Ljava/lang/String;");
    return context().callObjectMethod("getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;",
                                      key.object<jstring>());
}

bool notificationsAllowed()
{
    if (QNativeInterface::QAndroidApplication::sdkVersion() < kTiramisu)
        return true;
    const QJniObject perm = QJniObject::fromString(QString::fromLatin1(kPostPermission));
    return context().callMethod<jint>("checkSelfPermission", "(Ljava/lang/String;)I", perm.object<jstring>()) == 0;
}

/// Share.java: the chooser; @p mime empty: @p what is text, else a file's path
bool share(const QString& what, const QString& mime)
{
    return QJniObject::callStaticMethod<jboolean>("org/emuleqt/qdonkey/Share", "send",
                                                  "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)Z",
                                                  context().object(), QJniObject::fromString(what).object<jstring>(),
                                                  QJniObject::fromString(mime).object<jstring>());
}

/// One notification per chat: the next message replaces it
jint messageId(const QString& chat)
{
    return jint(qHash(chat) & 0x7fffffff);
}

/// @p open: a link of the app's own scheme a tap opens, empty: just the app
void post(const char* channelKey, const QString& channelTitle, int id, const QString& title, const QString& text,
          const QString& open)
{
    if (!notificationsAllowed()) {
        logInfo(QStringLiteral("Notification not allowed (%1)").arg(channelTitle));
        return;
    }
    const QJniObject ctx = context();
    const QJniObject nm = systemService("NOTIFICATION_SERVICE");
    if (!nm.isValid())
        return;
    const QJniObject channelId = QJniObject::fromString(QString::fromLatin1(channelKey));
    const QJniObject channelName = QJniObject::fromString(channelTitle);
    const QJniObject channel("android/app/NotificationChannel", "(Ljava/lang/String;Ljava/lang/CharSequence;I)V",
                             channelId.object<jstring>(), channelName.object<jstring>(),
                             open.isEmpty() ? kImportanceDefault : kImportanceHigh);
    nm.callMethod<void>("createNotificationChannel", "(Landroid/app/NotificationChannel;)V", channel.object());

    // a tap opens the app, or the chat in it
    const QJniObject pkgName = ctx.callObjectMethod("getPackageName", "()Ljava/lang/String;");
    const QJniObject pm = ctx.callObjectMethod("getPackageManager", "()Landroid/content/pm/PackageManager;");
    const QJniObject launch = pm.callObjectMethod("getLaunchIntentForPackage",
                                                  "(Ljava/lang/String;)Landroid/content/Intent;",
                                                  pkgName.object<jstring>());
    if (!open.isEmpty() && launch.isValid()) {
        const QJniObject action = QJniObject::fromString(QStringLiteral("android.intent.action.VIEW"));
        const QJniObject link = QJniObject::fromString(open);
        const QJniObject uri = QJniObject::callStaticObjectMethod("android/net/Uri", "parse",
                                                                  "(Ljava/lang/String;)Landroid/net/Uri;", link.object<jstring>());
        launch.callObjectMethod("setAction", "(Ljava/lang/String;)Landroid/content/Intent;", action.object<jstring>());
        launch.callObjectMethod("setData", "(Landroid/net/Uri;)Landroid/content/Intent;", uri.object());
    }
    const QJniObject tap = QJniObject::callStaticObjectMethod(
        "android/app/PendingIntent", "getActivity",
        "(Landroid/content/Context;ILandroid/content/Intent;I)Landroid/app/PendingIntent;", ctx.object(), jint(0),
        launch.object(), kPendingImmutable | kPendingUpdate);

    const jint icon = QJniObject::getStaticField<jint>("android/R$drawable",
                                                       open.isEmpty() ? "stat_sys_download_done" : "stat_notify_chat");
    const QJniObject jTitle = QJniObject::fromString(title);
    const QJniObject jText = QJniObject::fromString(text);
    QJniObject b("android/app/Notification$Builder", "(Landroid/content/Context;Ljava/lang/String;)V", ctx.object(),
                 channelId.object<jstring>());
    const char* const ret = "Landroid/app/Notification$Builder;";
    b.callObjectMethod("setSmallIcon", QByteArray("(I)").append(ret).constData(), icon);
    b.callObjectMethod("setContentTitle", QByteArray("(Ljava/lang/CharSequence;)").append(ret).constData(),
                       jTitle.object<jstring>());
    b.callObjectMethod("setContentText", QByteArray("(Ljava/lang/CharSequence;)").append(ret).constData(),
                       jText.object<jstring>());
    b.callObjectMethod("setAutoCancel", QByteArray("(Z)").append(ret).constData(), jboolean(true));
    if (tap.isValid())
        b.callObjectMethod("setContentIntent", QByteArray("(Landroid/app/PendingIntent;)").append(ret).constData(),
                           tap.object());
    const QJniObject n = b.callObjectMethod("build", "()Landroid/app/Notification;");
    nm.callMethod<void>("notify", "(ILandroid/app/Notification;)V", jint(id), n.object());
    QJniEnvironment env;
    env.checkAndClearExceptions();
}

} // namespace

bool systemPowerSave()
{
    const QJniObject pm = systemService("POWER_SERVICE");
    return pm.isValid() && pm.callMethod<jboolean>("isPowerSaveMode", "()Z");
}

void requestNotifications()
{
    if (notificationsAllowed())
        return;
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([] {
        QJniEnvironment env;
        const QJniObject perm = QJniObject::fromString(QString::fromLatin1(kPostPermission));
        jobjectArray list = env->NewObjectArray(1, env->FindClass("java/lang/String"), perm.object<jstring>());
        context().callMethod<void>("requestPermissions", "([Ljava/lang/String;I)V", list, jint(1));
        env->DeleteLocalRef(list);
    });
}

void notify(int id, const QString& title, const QString& text)
{
    post(kChannel, QCoreApplication::translate("Platform", "Downloads"), id, title, text, {});
}

void notifyMessage(const QString& chat, const QString& title, const QString& text)
{
    post(kMessageChannel, QCoreApplication::translate("Platform", "Messages"), messageId(chat), title, text, chat);
}

void clearMessages(const QString& chat)
{
    const QJniObject nm = systemService("NOTIFICATION_SERVICE");
    if (nm.isValid())
        nm.callMethod<void>("cancel", "(I)V", messageId(chat));
}

void hideKeyboard()
{
}

void reopenEditMenu()
{
}

void startLinkTaken()
{
    QJniObject::callStaticMethod<void>("org/emuleqt/qdonkey/App", "startLinkTaken", "()V");
    QJniEnvironment env;
    env.checkAndClearExceptions();
}

void setNotificationHandler(std::function<void(const QString&)>)
{
}

void keepScreenOn(bool on)
{
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([on] {
        const QJniObject activity = context();
        if (!QNativeInterface::QAndroidApplication::isActivityContext())
            return;
        const QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
        if (window.isValid())
            window.callMethod<void>(on ? "addFlags" : "clearFlags", "(I)V", kKeepScreenOn);
        QJniEnvironment env;
        env.checkAndClearExceptions();
    });
}

void scheduleCheck(int minutes)
{
    QJniObject::callStaticMethod<void>("org/emuleqt/qdonkey/CheckJob", "schedule", "(Landroid/content/Context;I)V",
                                       context().object(), jint(minutes));
    QJniEnvironment env;
    if (env.checkAndClearExceptions())
        logWarning(QStringLiteral("Finish check: job not scheduled"));
}

void checkDone()
{
    QJniObject::callStaticMethod<void>("org/emuleqt/qdonkey/CheckJob", "done", "()V");
    QJniEnvironment env;
    if (env.checkAndClearExceptions())
        logWarning(QStringLiteral("Finish check: CheckJob.done failed"));
}

void setCheckHandler(std::function<void(std::function<void()>)>)
{
}

std::optional<QByteArray> secret(const QString& name)
{
    const QString stored = QSettings().value(QStringLiteral("secrets/") + name).toString();
    if (stored.isEmpty())
        return std::nullopt;
    if (!stored.startsWith(QLatin1StringView(kSealedPrefix)))
        return QByteArray::fromBase64(stored.toLatin1());   // written before the Keystore
    const QJniObject text = QJniObject::fromString(stored.mid(int(std::strlen(kSealedPrefix))));
    const QJniObject plain = QJniObject::callStaticObjectMethod("org/emuleqt/qdonkey/SecretBox", "open",
                                                                "(Ljava/lang/String;)[B", text.object<jstring>());
    QJniEnvironment env;
    env.checkAndClearExceptions();
    if (!plain.isValid()) {
        logWarning(QStringLiteral("Secret %1 does not open (Keystore key gone?)").arg(name));
        return std::nullopt;
    }
    auto* bytes = plain.object<jbyteArray>();
    QByteArray out(env->GetArrayLength(bytes), Qt::Uninitialized);
    env->GetByteArrayRegion(bytes, 0, jsize(out.size()), reinterpret_cast<jbyte*>(out.data()));
    return out;
}

bool setSecret(const QString& name, const QByteArray& value)
{
    QJniEnvironment env;
    jbyteArray bytes = env->NewByteArray(jsize(value.size()));
    env->SetByteArrayRegion(bytes, 0, jsize(value.size()), reinterpret_cast<const jbyte*>(value.constData()));
    const QJniObject sealed = QJniObject::callStaticObjectMethod("org/emuleqt/qdonkey/SecretBox", "seal",
                                                                 "([B)Ljava/lang/String;", bytes);
    env->DeleteLocalRef(bytes);
    env.checkAndClearExceptions();
    if (!sealed.isValid()) {
        logWarning(QStringLiteral("Secret %1 not sealed: not stored").arg(name));
        return false;
    }
    QSettings().setValue(QStringLiteral("secrets/") + name, QLatin1StringView(kSealedPrefix) + sealed.toString());
    return true;
}

void removeSecret(const QString& name)
{
    QSettings().remove(QStringLiteral("secrets/") + name);
}

bool secretsProtected()
{
    return true;
}

bool openFile(const QString& path)
{
    return QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

bool shareFile(const QString& path)
{
    const QString mime = QMimeDatabase().mimeTypeForFile(path, QMimeDatabase::MatchExtension).name();
    return share(path, mime);
}

bool shareText(const QString& text)
{
    return share(text, {});
}

#elif !defined(Q_OS_IOS)

// desktop (development): no system services; the app shows its in-app toast
bool systemPowerSave()
{
    return qEnvironmentVariableIntValue("QDONKEY_FAKE_POWER_SAVE") != 0;
}

void requestNotifications()
{
}

void notify(int, const QString& title, const QString& text)
{
    logInfo(QStringLiteral("Notification: %1: %2").arg(title, text));
}

void notifyMessage(const QString&, const QString&, const QString&)
{
    logInfo(QStringLiteral("Notification: a chat message"));   // never its text in the log
}

void clearMessages(const QString&)
{
}

void hideKeyboard()
{
}

void reopenEditMenu()
{
}

void startLinkTaken()
{
}

void setNotificationHandler(std::function<void(const QString&)>)
{
}

void keepScreenOn(bool)
{
}

void scheduleCheck(int minutes)
{
    logInfo(QStringLiteral("Finish check every %1 min (desktop: run qDonkey -check by hand)").arg(minutes));
}

void checkDone()
{
    QMetaObject::invokeMethod(QCoreApplication::instance(), &QCoreApplication::quit, Qt::QueuedConnection);
}

void setCheckHandler(std::function<void(std::function<void()>)>)
{
}

// plain QSettings: development only
std::optional<QByteArray> secret(const QString& name)
{
    const QVariant v = QSettings().value(QStringLiteral("secrets/") + name);
    if (!v.isValid())
        return std::nullopt;
    return QByteArray::fromBase64(v.toString().toLatin1());
}

bool setSecret(const QString& name, const QByteArray& value)
{
    QSettings().setValue(QStringLiteral("secrets/") + name, QString::fromLatin1(value.toBase64()));
    return true;
}

void removeSecret(const QString& name)
{
    QSettings().remove(QStringLiteral("secrets/") + name);
}

bool secretsProtected()
{
    return false;
}

bool openFile(const QString& path)
{
    return QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

bool shareFile(const QString& path)
{
    logInfo(QStringLiteral("Share a file"));
    return openFile(path);
}

bool shareText(const QString&)
{
    logInfo(QStringLiteral("Share text"));   // may be a credential: not in the log
    return true;
}

#endif

void keepRunning(bool)
{
}

} // namespace qdonkey::platform
