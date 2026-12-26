#include "app/FinishCheck.h"

#include "app/AppSettings.h"
#include "app/ChatNotices.h"
#include "controllers/FriendsController.h"
#include "controllers/TransfersController.h"
#include "core/CoreClient.h"
#include "core/CoreProfiles.h"
#include "core/Log.h"
#include "platform/Platform.h"

#include "IpcProtocol.h"

#include <QCoreApplication>
#if defined(Q_OS_ANDROID)
#include <QtCore/private/qandroidextras_p.h>
#endif
#include <QHash>
#include <QLocale>
#include <QTranslator>

#include <cstring>
#include <memory>
#include <utility>

#ifndef QDONKEY_VERSION
#define QDONKEY_VERSION "0"   // tests build this without the app's definitions
#endif

namespace qdonkey {

FinishCheck::FinishCheck(CoreClient* client, TransfersController* transfers, FriendsController* friends, QObject* parent)
    : QObject(parent)
    , m_client(client)
    , m_transfers(transfers)
    , m_friends(friends)
{
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        logInfo(QStringLiteral("Finish check: no answer in time"));
        finish();
    });
}

void FinishCheck::run(int timeoutMs, std::function<void()> done)
{
    if (m_running) {   // one at a time; the later caller is done at once
        if (done)
            done();
        return;
    }
    m_running = true;
    m_done = std::move(done);
    m_timeout.start(timeoutMs);
    const auto look = [this] {
        auto left = std::make_shared<int>(2);
        const auto part = [this, left] {
            if (--*left == 0)
                finish();
        };
        m_transfers->checkOnce(part);
        m_friends->checkOnce(part);
    };
    // first: a link held since the app left is replaced
    m_client->holdForCheck(true);
    if (m_client->isConnected() && !m_client->coreLoading()) {
        look();
        return;
    }
    connect(m_client, &CoreClient::sessionStarted, this, look, Qt::SingleShotConnection);
    if (m_client->host().isEmpty()) {
        logInfo(QStringLiteral("Finish check: no core saved"));
        finish();
    }
}

bool FinishCheck::isCheckProcess(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "-check") == 0)
            return true;
    return false;
}

int FinishCheck::runCheckProcess(int argc, char* argv[])
{
#if defined(Q_OS_ANDROID)
    QAndroidService app(argc, argv);   // Qt's service onCreate waits for this one
#else
    QCoreApplication app(argc, argv);
#endif
    QCoreApplication::setOrganizationName(QStringLiteral("eMuleQt"));
    QCoreApplication::setOrganizationDomain(QStringLiteral("emule-qt.org"));
    QCoreApplication::setApplicationName(QStringLiteral("qDonkey"));
    QCoreApplication::setApplicationVersion(QStringLiteral(QDONKEY_VERSION));
    QTranslator translator;
    if (translator.load(QLocale(), QStringLiteral("qdonkey"), QStringLiteral("_"), QStringLiteral(":/i18n")))
        QCoreApplication::installTranslator(&translator);

    AppSettings& settings = AppSettings::instance();
    if (!settings.notifyClosed() || settings.saving()) {
        logInfo(QStringLiteral("Finish check: off (setting or battery saving)"));
        platform::checkDone();
        return QCoreApplication::exec();
    }
    auto* profiles = new CoreProfiles(&app);
    auto* client = new CoreClient(profiles, &app);
    client->setSubscription(0);   // one look, no row pushes
    auto* transfers = new TransfersController(client, &app);
    auto* friends = new FriendsController(client, &app);
    new ChatNotices(friends, nullptr, nullptr, &app);
    QObject::connect(transfers, &TransfersController::downloadFinished, &app, [&settings](const QString& name) {
        if (settings.notifyFinished())
            platform::notify(int(qHash(name) & 0x7fffffff), QCoreApplication::translate("main", "Download finished"), name);
    });
    auto* check = new FinishCheck(client, transfers, friends, &app);
    if (!client->connectLast()) {
        logInfo(QStringLiteral("Finish check: no core saved"));
        platform::checkDone();
        return QCoreApplication::exec();
    }
    logInfo(QStringLiteral("Finish check: looking at %1").arg(client->host()));
    check->run(kTimeoutMs, [client] {
        client->disconnectFromCore();
        // Android: the job unbinds the service, whose end quits this loop and the process
        platform::checkDone();
    });
    return QCoreApplication::exec();
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void FinishCheck::finish()
{
    if (!m_running)
        return;
    m_running = false;
    m_timeout.stop();
    disconnect(m_client, &CoreClient::sessionStarted, this, nullptr);
    m_client->holdForCheck(false);
    logInfo(QStringLiteral("Finish check done"));
    if (auto done = std::exchange(m_done, nullptr))
        done();
}

} // namespace qdonkey
