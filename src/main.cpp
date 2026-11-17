/// @file main.cpp
/// @brief qDonkey: phone remote for an eMuleQt core, ed3k first.

#include "controllers/RoomsController.h"
#include "controllers/SearchController.h"
#include "controllers/SharedController.h"
#include "controllers/StatusController.h"
#include "controllers/TransfersController.h"
#include "core/CoreClient.h"
#include "core/CoreProfiles.h"
#include "core/Log.h"
#include "stream/FileOpener.h"
#include "stream/StreamProxy.h"

#include "IpcProtocol.h"

#include <QDesktopServices>
#include <QGuiApplication>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QTranslator>

using namespace qdonkey;

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(QStringLiteral("eMuleQt"));
    QGuiApplication::setOrganizationDomain(QStringLiteral("emule-qt.org"));
    QGuiApplication::setApplicationName(QStringLiteral("qDonkey"));
    QGuiApplication::setApplicationVersion(QStringLiteral(QDONKEY_VERSION));

#if defined(Q_OS_IOS)
    QQuickStyle::setStyle(QStringLiteral("iOS"));
#elif defined(Q_OS_ANDROID)
    QQuickStyle::setStyle(QStringLiteral("Material"));
#else
    // desktop = development: look like the phone unless a style is asked for
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE"))
        QQuickStyle::setStyle(QStringLiteral("Material"));
#endif

    QTranslator translator;
    if (translator.load(QLocale(), QStringLiteral("qdonkey"), QStringLiteral("_"), QStringLiteral(":/i18n")))
        QGuiApplication::installTranslator(&translator);

    auto* profiles = new CoreProfiles(&app);
    auto* client = new CoreClient(profiles, &app);
    // the phone shows transfers and shared files; Kad/torrent/usenet row pushes are not wanted
    client->setSubscription(eMule::Ipc::PushGroupTransfers | eMule::Ipc::PushGroupShared);
    auto* status = new StatusController(client, &app);
    auto* transfers = new TransfersController(client, &app);
    auto* search = new SearchController(client, &app);
    auto* rooms = new RoomsController(client, &app);
    auto* shared = new SharedController(client, &app);
    auto* streams = new StreamProxy(client, &app);
    auto* opener = new FileOpener(client, &app);

    // pair links (QR code / share) and ed3k links from other apps
    QDesktopServices::setUrlHandler(QStringLiteral("qdonkey"), client, "openUrl");
    QDesktopServices::setUrlHandler(QStringLiteral("ed3k"), client, "openUrl");

    // QML singletons (QML_SINGLETON + QmlInstance)
    CoreProfiles::s_instance = profiles;
    CoreClient::s_instance = client;
    StatusController::s_instance = status;
    TransfersController::s_instance = transfers;
    SearchController::s_instance = search;
    RoomsController::s_instance = rooms;
    SharedController::s_instance = shared;
    StreamProxy::s_instance = streams;
    FileOpener::s_instance = opener;

    // status bar data is wanted on every page
    status->setActive(true);

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("qDonkey", "Main");

    // a pair link as the first argument (desktop testing: qDonkey "qdonkey://pair?...")
    const QStringList args = QCoreApplication::arguments();
    if (args.size() > 1 && args.at(1).startsWith(u"qdonkey:"))
        client->connectPairLink(args.at(1));
    else
        client->connectLast();

    logInfo(QStringLiteral("qDonkey %1 started").arg(QGuiApplication::applicationVersion()));
    return QGuiApplication::exec();
}
