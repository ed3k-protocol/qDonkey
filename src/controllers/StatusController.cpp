#include "controllers/StatusController.h"

#include "core/CoreClient.h"
#include "core/Log.h"

#include "IpcProtocol.h"

#include <algorithm>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr int kPollMs = 2000;
/// connection maps are asked every n-th poll (pushes cover the rest)
constexpr int kConnectionEvery = 5;

} // namespace

StatusController::StatusController(CoreClient* client, QObject* parent)
    : PollingController(client, kPollMs, parent)
{
    connect(client, &CoreClient::sessionStarted, this, &StatusController::loadPrefs);
}

bool StatusController::ed2kConnected() const { return m_conn.value(QStringLiteral("connected")).toBool(); }
bool StatusController::ed2kConnecting() const { return m_conn.value(QStringLiteral("connecting")).toBool(); }
bool StatusController::ed2kLowId() const { return m_conn.value(QStringLiteral("lowID")).toBool(); }
bool StatusController::kadRunning() const { return m_kad.value(QStringLiteral("running")).toBool(); }
bool StatusController::kadFirewalled() const { return m_kad.value(QStringLiteral("firewalled")).toBool(); }
bool StatusController::ed3kAvailable() const { return m_ed3k.value(QStringLiteral("available")).toBool(); }
bool StatusController::ed3kRunning() const { return m_ed3k.value(QStringLiteral("running")).toBool(); }
int StatusController::ed3kContacts() const { return static_cast<int>(m_ed3k.value(QStringLiteral("contacts")).toInteger()); }
double StatusController::ed3kUsers() const { return m_ed3k.value(QStringLiteral("users")).toDouble(); }

QString StatusController::serverName() const
{
    return m_conn.value(QStringLiteral("server")).toMap().value(QStringLiteral("name")).toString();
}

QStringList StatusController::appLog() const
{
    return recentLog();
}

void StatusController::setLimits(int upKb, int downKb)
{
    IpcMessage msg(IpcMsgType::SetPreferences);
    msg.append(QStringLiteral("maxUpload"));
    msg.append(qint64(std::max(upKb, 0)));
    msg.append(QStringLiteral("maxDownload"));
    msg.append(qint64(std::max(downKb, 0)));
    m_maxUpKb = std::max(upKb, 0);
    m_maxDownKb = std::max(downKb, 0);
    emit prefsChanged();
    call(std::move(msg), [this](const QCborValue& held) {
        // the core held the pair to its ratio: show what is in force
        const QCborMap m = held.toMap();
        if (m.contains(QStringLiteral("maxUpload"))) {
            m_maxUpKb = static_cast<int>(m.value(QStringLiteral("maxUpload")).toInteger());
            m_maxDownKb = static_cast<int>(m.value(QStringLiteral("maxDownload")).toInteger());
            emit prefsChanged();
        }
    });
}

void StatusController::setDownloadSeeking(bool on)
{
    IpcMessage msg(IpcMsgType::SetPreferences);
    msg.append(QStringLiteral("downloadSeeking"));
    msg.append(on);
    m_seeking = on;
    emit prefsChanged();
    call(std::move(msg));
}

void StatusController::connectEd2k(bool on)
{
    call(IpcMessage(on ? IpcMsgType::ConnectToServer : IpcMsgType::DisconnectFromServer),
         [this](const QCborValue&) { loadConnection(); });
}

void StatusController::connectKad(bool on)
{
    // empty bootstrap = from nodes.dat, as the desktop toolbar does
    call(IpcMessage(on ? IpcMsgType::BootstrapKad : IpcMsgType::DisconnectKad),
         [this](const QCborValue&) { loadConnection(); });
}

void StatusController::connectEd3k(bool on)
{
    IpcMessage msg(IpcMsgType::SetEd3kConnected);
    msg.append(on);
    call(std::move(msg), [this](const QCborValue&) { loadConnection(); });
}

void StatusController::connectAll(bool on)
{
    connectEd2k(on);
    connectKad(on);
    if (ed3kAvailable())
        connectEd3k(on);
}

void StatusController::restartCore()
{
    IpcMessage msg(IpcMsgType::Shutdown);
    msg.append(true);
    logInfo(QStringLiteral("Asking the core to restart"));
    call(std::move(msg));
}

void StatusController::refreshLog()
{
    emit appLogChanged();
}

// ---------------------------------------------------------------------------
// Protected
// ---------------------------------------------------------------------------

void StatusController::reload()
{
    call(IpcMessage(IpcMsgType::GetStats), [this](const QCborValue& v) { applyStats(v.toMap()); });
    if (m_tick++ % kConnectionEvery == 0)
        loadConnection();
}

void StatusController::onPush(const IpcMessage& msg)
{
    switch (msg.type()) {
    case IpcMsgType::PushServerState:
    case IpcMsgType::PushKadUpdate:
        loadConnection();
        break;
    case IpcMsgType::PushEd3kStatus:
        m_ed3k = msg.fieldMap(0);
        emit connectionChanged();
        break;
    default:
        break;
    }
}

void StatusController::onDisconnected()
{
    m_downRate = m_upRate = 0;
    emit statsChanged();
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void StatusController::loadPrefs()
{
    call(IpcMessage(IpcMsgType::GetPreferences), [this](const QCborValue& v) {
        const QCborMap p = v.toMap();
        m_maxUpKb = static_cast<int>(p.value(QStringLiteral("maxUpload")).toInteger());
        m_maxDownKb = static_cast<int>(p.value(QStringLiteral("maxDownload")).toInteger());
        m_capUpKb = std::max<int>(1, static_cast<int>(p.value(QStringLiteral("maxGraphUploadRate")).toInteger()));
        m_capDownKb = std::max<int>(1, static_cast<int>(p.value(QStringLiteral("maxGraphDownloadRate")).toInteger()));
        m_seeking = p.value(QStringLiteral("downloadSeeking")).toBool();
        emit prefsChanged();
    });
}

void StatusController::loadConnection()
{
    call(IpcMessage(IpcMsgType::GetConnection), [this](const QCborValue& v) {
        m_conn = v.toMap();
        emit connectionChanged();
    });
    call(IpcMessage(IpcMsgType::GetKadStatus), [this](const QCborValue& v) {
        m_kad = v.toMap();
        emit connectionChanged();
    });
    call(IpcMessage(IpcMsgType::GetEd3kStatus), [this](const QCborValue& v) {
        m_ed3k = v.toMap();
        emit connectionChanged();
    });
}

void StatusController::applyStats(const QCborMap& stats)
{
    m_stats = stats;
    // GetStats rates are KiB/s
    m_downRate = stats.value(QStringLiteral("rateDown")).toDouble() * 1024.0;
    m_upRate = stats.value(QStringLiteral("rateUp")).toDouble() * 1024.0;
    emit statsChanged();
}

} // namespace qdonkey
