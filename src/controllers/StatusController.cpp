#include "controllers/StatusController.h"

#include "core/CoreClient.h"
#include "core/Log.h"

#include "IpcProtocol.h"

#include <QCborArray>
#include <QHostAddress>
#include <QLocale>
#include <QPointer>

#include <algorithm>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr int kPollMs = 2000;
/// connection maps are asked every n-th poll (pushes cover the rest)
constexpr int kConnectionEvery = 5;
/// prefs every n-th poll: turtle or limits set by another GUI, the scheduler
constexpr int kPrefsEvery = 15;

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
bool StatusController::ed3kStarting() const { return m_ed3k.value(QStringLiteral("starting")).toBool(); }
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

double StatusController::freeSpace() const
{
    const QCborValue free = m_stats.value(QStringLiteral("saveFolderSpace")).toMap()
                                .value(QStringLiteral("incoming")).toMap().value(QStringLiteral("free"));
    return free.isInteger() ? double(free.toInteger()) : -1.0;
}

QString StatusController::freeSpacePath() const
{
    return m_stats.value(QStringLiteral("saveFolderSpace")).toMap().value(QStringLiteral("incoming")).toMap()
        .value(QStringLiteral("path")).toString();
}

bool StatusController::creditInUse() const
{
    return m_ed3k.value(QStringLiteral("credit")).toMap().value(QStringLiteral("configured")).toBool();
}

double StatusController::creditBalance() const
{
    return double(m_ed3k.value(QStringLiteral("credit")).toMap().value(QStringLiteral("balance")).toInteger(-1));
}

QString StatusController::creditText() const
{
    const QCborMap c = m_ed3k.value(QStringLiteral("credit")).toMap();
    if (!c.value(QStringLiteral("configured")).toBool())
        return c.isEmpty() ? tr("off") : tr("not configured");
    const qint64 m = c.value(QStringLiteral("balance")).toInteger(-1);
    if (m < 0)
        return tr("not read yet");
    // µ credits, one decimal rounded down, as the desktop
    QString text = tr("%1 credits").arg(QLocale().toString(double(m / 100'000) / 10.0, 'f', 1));
    if (c.value(QStringLiteral("overdrawn")).toBool())
        text += u' ' + tr("(overdrawn)");
    return text;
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
        loadPrefs();   // the pair in force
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

void StatusController::setAltSpeed(bool on)
{
    IpcMessage msg(IpcMsgType::SetPreferences);
    msg.append(QStringLiteral("altSpeed"));
    msg.append(on);
    m_altSpeed = on;
    emit prefsChanged();
    call(std::move(msg), [this](const QCborValue&) { loadPrefs(); });
}

void StatusController::setAltLimits(int upKb, int downKb)
{
    IpcMessage msg(IpcMsgType::SetPreferences);
    msg.append(QStringLiteral("altSpeedUp"));
    msg.append(qint64(std::max(upKb, 0)));
    msg.append(QStringLiteral("altSpeedDown"));
    msg.append(qint64(std::max(downKb, 0)));
    m_altUpKb = std::max(upKb, 0);
    m_altDownKb = std::max(downKb, 0);
    emit prefsChanged();
    call(std::move(msg), [this](const QCborValue&) { loadPrefs(); });
}

void StatusController::setIpcUPnP(bool on)
{
    IpcMessage msg(IpcMsgType::SetPreferences);
    msg.append(QStringLiteral("ipcUPnP"));
    msg.append(on);
    m_ipcUPnP = on;
    emit prefsChanged();
    call(std::move(msg), [this](const QCborValue&) { loadPrefs(); });
}

void StatusController::testPorts(int network)
{
    if (m_portTesting != 0)
        return;
    m_portTesting = network;
    emit portTestingChanged();
    IpcMessage msg(IpcMsgType::TestPorts);
    msg.append(qint64(network));
    client()->request(std::move(msg), [this, self = QPointer(this), network](const IpcMessage& r) {
        if (!self)
            return;
        m_portTesting = 0;
        emit portTestingChanged();
        if (CoreClient::ok(r)) {
            emit portTestDone(network, true, portResultText(CoreClient::data(r).toMap()));
            return;
        }
        QString why;
        switch (r.isValid() && r.type() == IpcMsgType::Error ? r.fieldInt(0) : 0) {
        case 4001: why = tr("BitTorrent is not running."); break;
        case 4002: why = tr("The ed3k node is not running."); break;
        case 4008: why = tr("eD2K has no TCP listen port."); break;
        default: why = r.isValid() ? CoreClient::errorText(r) : tr("The link to the core dropped."); break;
        }
        emit portTestDone(network, false, why);
    });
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
    if (m_tick % kConnectionEvery == 0)
        loadConnection();
    if (m_tick > 0 && m_tick % kPrefsEvery == 0)
        loadPrefs();
    ++m_tick;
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
        m_altSpeed = p.value(QStringLiteral("altSpeed")).toBool();
        m_altUpKb = static_cast<int>(p.value(QStringLiteral("altSpeedUp")).toInteger(m_altUpKb));
        m_altDownKb = static_cast<int>(p.value(QStringLiteral("altSpeedDown")).toInteger(m_altDownKb));
        // older cores: what is set, turtle or not
        m_inForceUpKb = static_cast<int>(p.value(QStringLiteral("inForceUpload"))
                                             .toInteger(m_altSpeed ? m_altUpKb : m_maxUpKb));
        m_inForceDownKb = static_cast<int>(p.value(QStringLiteral("inForceDownload"))
                                               .toInteger(m_altSpeed ? m_altDownKb : m_maxDownKb));
        const auto on = [&p](const char* key) { return p.value(QLatin1StringView(key)).toBool(); };
        const bool ed3k = on("ed3kEnabled");
        // as the desktop's TransferPanel::hasOtherNetworks
        m_otherNetworks = (on("btEnabled") && !(ed3k && on("btSingleTransfer")))
            || (on("usenetEnabled") && !(ed3k && on("usenetSingleTransfer")))
            || (ed3k && on("ed3kHosterEnabled") && !on("ed3kHosterSingleTransfer"));
        m_candidates = ed3k && on("ed3kCandidates");
        m_torrentsOn = on("btEnabled");
        m_ed2kOn = !on("disableEd2k");
        m_hiding = ed3k && on("ed3kHide");
        m_ipcUPnP = p.value(QStringLiteral("ipcUPnP")).toBool();
        m_portMapping = p.value(QStringLiteral("enableUPnP")).toBool();
        // as CoreSession::buildPortMapRequests: "" or loopback = this computer only
        const QString listen = p.value(QStringLiteral("ipcListenAddress")).toString().trimmed();
        m_ipcListensOut = !listen.isEmpty() && !QHostAddress(listen).isLoopback();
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

QString StatusController::portResultText(const QCborMap& result)
{
    const qint64 tcpPort = result.value(QStringLiteral("tcpPort")).toInteger();
    const qint64 udpPort = result.value(QStringLiteral("udpPort")).toInteger();
    const auto one = [](const QString& proto, qint64 port, const QCborMap& r) {
        const bool open = r.value(QStringLiteral("open")).toBool();
        QString t = QStringLiteral("%1 %2: %3").arg(proto).arg(port).arg(open ? tr("open") : tr("closed"));
        if (const QString why = r.value(QStringLiteral("reason")).toString(); !open && !why.isEmpty())
            t += QStringLiteral(" (%1)").arg(why);
        return t;
    };
    QStringList lines;
    for (const QCborValue& v : result.value(QStringLiteral("targets")).toArray()) {
        const QCborMap t = v.toMap();
        QStringList parts;
        if (t.contains(QStringLiteral("tcp")))
            parts << one(QStringLiteral("TCP"), tcpPort, t.value(QStringLiteral("tcp")).toMap());
        if (t.contains(QStringLiteral("udp")))
            parts << one(QStringLiteral("UDP"), udpPort, t.value(QStringLiteral("udp")).toMap());
        lines << QStringLiteral("IPv%1 %2\n  %3").arg(t.value(QStringLiteral("family")).toInteger())
                     .arg(t.value(QStringLiteral("ip")).toString(), parts.join(QStringLiteral("\n  ")));
    }
    return lines.isEmpty() ? tr("No address was tested.") : lines.join(u'\n');
}

} // namespace qdonkey
