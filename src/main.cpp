/// @file main.cpp
/// @brief qDonkey: phone remote for an eMuleQt core, ed3k first.

#include "app/AppSettings.h"
#include "app/ChatNotices.h"
#include "app/FinishCheck.h"
#include "app/IconProvider.h"
#include "app/PictureProvider.h"
#include "chat/ChatController.h"
#include "controllers/FriendsController.h"
#include "controllers/RoomMediaController.h"
#include "controllers/RoomsController.h"
#include "controllers/SearchController.h"
#include "controllers/SharedController.h"
#include "controllers/ArchiveController.h"
#include "controllers/StatusController.h"
#include "controllers/TransfersController.h"
#include "controllers/UploadDetailsController.h"
#include "controllers/WebUiController.h"
#include "core/CoreClient.h"
#include "core/CoreProfiles.h"
#include "core/Log.h"
#include "platform/PhoneStyle.h"
#include "platform/Platform.h"
#include "stream/FileOpener.h"
#include "stream/StreamProxy.h"

#include "IpcProtocol.h"

#include <QDesktopServices>
#include <QFileOpenEvent>
#include <QGuiApplication>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QSettings>
#include <QTranslator>
#include <QtQml/qqmlextensionplugin.h>

// the styles are named at run time only: nothing else pulls their plugins in
#if defined(Q_OS_IOS)
Q_IMPORT_QML_PLUGIN(CupertinoPlugin)
#elif defined(Q_OS_ANDROID)
Q_IMPORT_QML_PLUGIN(MaterialYouPlugin)
#else
Q_IMPORT_QML_PLUGIN(CupertinoPlugin)
Q_IMPORT_QML_PLUGIN(MaterialYouPlugin)
#endif

using namespace qdonkey;

#ifndef Q_OS_ANDROID
/// Files opened with the app: iOS (and macOS) send an event, no URL handler
class FileOpenFilter : public QObject {
public:
    FileOpenFilter(CoreClient* client, QObject* parent) : QObject(parent), m_client(client) {}
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() != QEvent::FileOpen)
            return QObject::eventFilter(watched, event);
        m_client->openUrl(static_cast<QFileOpenEvent*>(event)->url());
        return true;
    }

private:
    CoreClient* m_client;
};
#endif

int main(int argc, char* argv[])
{
    // Android's closed-app check service (CheckService, process ":check"): no GUI
    if (FinishCheck::isCheckProcess(argc, argv))
        return FinishCheck::runCheckProcess(argc, argv);

    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(QStringLiteral("eMuleQt"));
    QGuiApplication::setOrganizationDomain(QStringLiteral("emule-qt.org"));
    QGuiApplication::setApplicationName(QStringLiteral("qDonkey"));
    QGuiApplication::setApplicationVersion(QStringLiteral(QDONKEY_VERSION));

    // desktop = development: look like a phone unless a style is asked for
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        const PhoneStyle look = phoneStyle();
        QQuickStyle::setStyle(look.style);
        QQuickStyle::setFallbackStyle(look.fallback);
    }

    QTranslator translator;
    if (translator.load(QLocale(), QStringLiteral("qdonkey"), QStringLiteral("_"), QStringLiteral(":/i18n")))
        QGuiApplication::installTranslator(&translator);

    AppSettings& settings = AppSettings::instance();
    auto* profiles = new CoreProfiles(&app);
    auto* client = new CoreClient(profiles, &app);
    // the phone shows transfers and shared files; Kad/torrent/usenet row pushes are not wanted.
    // Battery saving: no row pushes at all, the pages poll (slower) instead.
    const auto subscribe = [client, &settings] {
        client->setSubscription(settings.saving() ? 0 : eMule::Ipc::PushGroupTransfers | eMule::Ipc::PushGroupShared);
    };
    subscribe();
    QObject::connect(&settings, &AppSettings::savingChanged, client, subscribe);
    auto* status = new StatusController(client, &app);
    auto* transfers = new TransfersController(client, &app);
    auto* uploadDetails = new UploadDetailsController(client, transfers->uploads(), &app);
    auto* search = new SearchController(client, status, &app);
    auto* friends = new FriendsController(client, &app);
    auto* rooms = new RoomsController(client, &app);
    auto* roomMedia = new RoomMediaController(client, &app);
    auto* shared = new SharedController(client, &app);
    auto* archive = new ArchiveController(client, &app);
    auto* webUi = new WebUiController(client, &app);
    auto* streams = new StreamProxy(client, &app);
    auto* opener = new FileOpener(client, &app);
    auto* chat = new ChatController(&app);

    // finished downloads: a system notification while the app is not in front (the page shows
    // a toast otherwise); the right to notify is asked for on the first login
    // same id per name as the check process: a finish told twice replaces itself
    const auto notify = [&settings](const QString& title, const QString& text) {
        if (settings.notifyFinished() && QGuiApplication::applicationState() != Qt::ApplicationActive)
            platform::notify(int(qHash(text) & 0x7fffffff), title, text);
    };
    QObject::connect(transfers, &TransfersController::downloadFinished, &app, [notify](const QString& name) {
        notify(QCoreApplication::translate("main", "Download finished"), name);
    });
    QObject::connect(transfers, &TransfersController::diskFull, &app, [notify](const QString& name) {
        notify(QCoreApplication::translate("main", "Out of disk space"), name);
    });
    const auto askRight = [&settings] {
        static bool asked = false;
        if (!asked && (settings.notifyFinished() || settings.notifyMessages()))
            platform::requestNotifications();
        asked = true;
    };
    QObject::connect(client, &CoreClient::sessionStarted, &app, askRight);
    QObject::connect(chat, &ChatController::stateChanged, &app, [chat, askRight] {
        if (chat->state() == ChatController::State::Ready)
            askRight();
    });

    // chat messages while the app is away; a tap opens the chat
    new ChatNotices(friends, rooms, chat, &app);

    // while closed: Android job + check process, iOS app refresh inside the app
    platform::scheduleCheck(settings.checkMinutes());
    QObject::connect(&settings, &AppSettings::changed, &app,
                     [&settings] { platform::scheduleCheck(settings.checkMinutes()); });
    auto* check = new FinishCheck(client, transfers, friends, &app);
    platform::setCheckHandler([check](std::function<void()> finished) {
        check->run(25'000, std::move(finished));   // iOS gives about 30 s
    });

    // pair links (QR code / share), ed3k and magnet links from other apps; eD2K ones come as qdonkey:
    // a pair link asks only when it would change a saved core's identity (2026-12-22)
    QDesktopServices::setUrlHandler(QStringLiteral("qdonkey"), client, "openUrl");
    QDesktopServices::setUrlHandler(QStringLiteral("ed3k"), client, "openUrl");
    QDesktopServices::setUrlHandler(QStringLiteral("magnet"), client, "openUrl");
#ifdef Q_OS_ANDROID
    QDesktopServices::setUrlHandler(QStringLiteral("content"), client, "openUrl");   // .torrent, .dlc, .nzb
#else
    app.installEventFilter(new FileOpenFilter(client, &app));
#endif

    // QML singletons (QML_SINGLETON + QmlInstance)
    CoreProfiles::s_instance = profiles;
    CoreClient::s_instance = client;
    StatusController::s_instance = status;
    TransfersController::s_instance = transfers;
    UploadDetailsController::s_instance = uploadDetails;
    SearchController::s_instance = search;
    FriendsController::s_instance = friends;
    RoomsController::s_instance = rooms;
    RoomMediaController::s_instance = roomMedia;
    SharedController::s_instance = shared;
    ArchiveController::s_instance = archive;
    WebUiController::s_instance = webUi;
    StreamProxy::s_instance = streams;
    FileOpener::s_instance = opener;
    ChatController::s_instance = chat;
    AppSettings::s_instance = &settings;

    // status bar data is wanted on every page
    status->setActive(true);

    // chat-only mode used last: the rooms come back
    if (QSettings().value(QStringLiteral("chat/on")).toBool())
        chat->start();

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("icons"), new IconProvider);
    engine.addImageProvider(QStringLiteral("picture"), new PictureProvider);   // the engine owns it
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("qDonkey", "Main");

    platform::setNotificationHandler([client](const QString& link) { client->openUrl(QUrl(link)); });

    // a pair link as the first argument (desktop testing: qDonkey "qdonkey://pair?...")
    const QStringList args = QCoreApplication::arguments();
    if (args.size() > 1 && args.at(1).startsWith(u"qdonkey:"))
        client->connectPairLink(args.at(1));
    else
        client->connectLast();

    // runs after Qt's own queued look at the start intent
    QMetaObject::invokeMethod(&app, [] { platform::startLinkTaken(); }, Qt::QueuedConnection);

    logInfo(QStringLiteral("qDonkey %1 started").arg(QGuiApplication::applicationVersion()));
    return QGuiApplication::exec();
}
