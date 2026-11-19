#include "platform/Platform.h"

#include "core/Log.h"

#if defined(Q_OS_ANDROID)
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace qdonkey::platform {

#if defined(Q_OS_ANDROID)

namespace {

constexpr jint kImportanceDefault = 3;          // NotificationManager.IMPORTANCE_DEFAULT
constexpr jint kPendingImmutable = 0x04000000;  // PendingIntent.FLAG_IMMUTABLE
constexpr jint kPendingUpdate = 0x08000000;     // PendingIntent.FLAG_UPDATE_CURRENT
constexpr jint kTiramisu = 33;                  // POST_NOTIFICATIONS is a runtime permission
const char* const kChannel = "downloads";
const char* const kPostPermission = "android.permission.POST_NOTIFICATIONS";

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
    if (!notificationsAllowed()) {
        logInfo(QStringLiteral("Notification not allowed: %1").arg(title));
        return;
    }
    const QJniObject ctx = context();
    const QJniObject nm = systemService("NOTIFICATION_SERVICE");
    if (!nm.isValid())
        return;
    const QJniObject channelId = QJniObject::fromString(QString::fromLatin1(kChannel));
    const QJniObject channelName = QJniObject::fromString(QCoreApplication::translate("Platform", "Downloads"));
    const QJniObject channel("android/app/NotificationChannel", "(Ljava/lang/String;Ljava/lang/CharSequence;I)V",
                             channelId.object<jstring>(), channelName.object<jstring>(), kImportanceDefault);
    nm.callMethod<void>("createNotificationChannel", "(Landroid/app/NotificationChannel;)V", channel.object());

    // a tap opens the app
    const QJniObject pkgName = ctx.callObjectMethod("getPackageName", "()Ljava/lang/String;");
    const QJniObject pm = ctx.callObjectMethod("getPackageManager", "()Landroid/content/pm/PackageManager;");
    const QJniObject launch = pm.callObjectMethod("getLaunchIntentForPackage",
                                                  "(Ljava/lang/String;)Landroid/content/Intent;",
                                                  pkgName.object<jstring>());
    const QJniObject tap = QJniObject::callStaticObjectMethod(
        "android/app/PendingIntent", "getActivity",
        "(Landroid/content/Context;ILandroid/content/Intent;I)Landroid/app/PendingIntent;", ctx.object(), jint(0),
        launch.object(), kPendingImmutable | kPendingUpdate);

    const jint icon = QJniObject::getStaticField<jint>("android/R$drawable", "stat_sys_download_done");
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

#endif

} // namespace qdonkey::platform
