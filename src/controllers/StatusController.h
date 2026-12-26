#pragma once

/// @file StatusController.h
/// @brief What the desktop tray offers: rates, connection state of eD2K / Kad / ed3k,
///        connect / disconnect, speed limits; plus turtle (alternative speed), free space,
///        ed3k credits, port test, seeking switch, core restart and log.

#include "core/QmlInstance.h"
#include "controllers/PollingController.h"

#include <QCborMap>
#include <QStringList>

namespace qdonkey {

class StatusController : public PollingController, public QmlInstance<StatusController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Status)
    QML_SINGLETON
    Q_PROPERTY(double downRate READ downRate NOTIFY statsChanged)
    Q_PROPERTY(double upRate READ upRate NOTIFY statsChanged)
    Q_PROPERTY(double sessionDown READ sessionDown NOTIFY statsChanged)
    Q_PROPERTY(double sessionUp READ sessionUp NOTIFY statsChanged)
    Q_PROPERTY(double uptime READ uptime NOTIFY statsChanged)
    Q_PROPERTY(int maxUpKb READ maxUpKb NOTIFY prefsChanged)
    Q_PROPERTY(int maxDownKb READ maxDownKb NOTIFY prefsChanged)
    Q_PROPERTY(int capUpKb READ capUpKb NOTIFY prefsChanged)
    Q_PROPERTY(int capDownKb READ capDownKb NOTIFY prefsChanged)
    Q_PROPERTY(bool downloadSeeking READ downloadSeeking NOTIFY prefsChanged)
    Q_PROPERTY(bool ed2kConnected READ ed2kConnected NOTIFY connectionChanged)
    Q_PROPERTY(bool ed2kConnecting READ ed2kConnecting NOTIFY connectionChanged)
    Q_PROPERTY(bool ed2kLowId READ ed2kLowId NOTIFY connectionChanged)
    Q_PROPERTY(QString serverName READ serverName NOTIFY connectionChanged)
    Q_PROPERTY(bool kadRunning READ kadRunning NOTIFY connectionChanged)
    Q_PROPERTY(bool kadFirewalled READ kadFirewalled NOTIFY connectionChanged)
    Q_PROPERTY(bool ed3kAvailable READ ed3kAvailable NOTIFY connectionChanged)
    Q_PROPERTY(bool ed3kRunning READ ed3kRunning NOTIFY connectionChanged)
    Q_PROPERTY(bool ed3kStarting READ ed3kStarting NOTIFY connectionChanged)
    Q_PROPERTY(int ed3kContacts READ ed3kContacts NOTIFY connectionChanged)
    Q_PROPERTY(double ed3kUsers READ ed3kUsers NOTIFY connectionChanged)
    Q_PROPERTY(QStringList appLog READ appLog NOTIFY appLogChanged)
    /// turtle: altUpKb / altDownKb replace the limits (core prefs altSpeed*)
    Q_PROPERTY(bool altSpeed READ altSpeed NOTIFY prefsChanged)
    Q_PROPERTY(int altUpKb READ altUpKb NOTIFY prefsChanged)
    Q_PROPERTY(int altDownKb READ altDownKb NOTIFY prefsChanged)
    /// the pair the core applies now (turtle, schedule, ratio rule), 0 = unlimited, -1 unknown
    Q_PROPERTY(int inForceUpKb READ inForceUpKb NOTIFY prefsChanged)
    Q_PROPERTY(int inForceDownKb READ inForceDownKb NOTIFY prefsChanged)
    /// torrents, Usenet or hosters are on and keep a window of their own on the desktop: "Show all
    /// downloads" has something to show
    Q_PROPERTY(bool otherNetworks READ otherNetworks NOTIFY prefsChanged)
    /// a download takes other networks' bytes: merged search rows mean something
    Q_PROPERTY(bool candidates READ candidates NOTIFY prefsChanged)
    /// the core maps its IPC port by UPnP (pref ipcUPnP); needs portMapping and ipcListensOut
    Q_PROPERTY(bool ipcUPnP READ ipcUPnP NOTIFY prefsChanged)
    Q_PROPERTY(bool portMapping READ portMapping NOTIFY prefsChanged)
    Q_PROPERTY(bool ipcListensOut READ ipcListensOut NOTIFY prefsChanged)
    /// free bytes at the incoming folder, -1 unknown
    Q_PROPERTY(double freeSpace READ freeSpace NOTIFY statsChanged)
    Q_PROPERTY(QString freeSpacePath READ freeSpacePath NOTIFY statsChanged)
    /// ed3k credits (credit.md) in use
    Q_PROPERTY(bool creditInUse READ creditInUse NOTIFY connectionChanged)
    /// µ credits, -1 not read yet
    Q_PROPERTY(double creditBalance READ creditBalance NOTIFY connectionChanged)
    Q_PROPERTY(QString creditText READ creditText NOTIFY connectionChanged)
    /// PortNetwork running a test now, 0 none
    Q_PROPERTY(int portTesting READ portTesting NOTIFY portTestingChanged)

public:
    /// TestPorts 224 networks (PortTestApi::Network)
    enum PortNetwork { PortBitTorrent = 1, PortEd3k = 2, PortEd2k = 3 };
    Q_ENUM(PortNetwork)

    explicit StatusController(CoreClient* client, QObject* parent = nullptr);

    [[nodiscard]] double downRate() const { return m_downRate; }
    [[nodiscard]] double upRate() const { return m_upRate; }
    [[nodiscard]] double sessionDown() const { return m_stats.value(QStringLiteral("sessionReceivedBytes")).toDouble(); }
    [[nodiscard]] double sessionUp() const { return m_stats.value(QStringLiteral("sessionSentBytes")).toDouble(); }
    [[nodiscard]] double uptime() const { return m_stats.value(QStringLiteral("uptime")).toDouble(); }
    [[nodiscard]] int maxUpKb() const { return m_maxUpKb; }
    [[nodiscard]] int maxDownKb() const { return m_maxDownKb; }
    [[nodiscard]] int capUpKb() const { return m_capUpKb; }
    [[nodiscard]] int capDownKb() const { return m_capDownKb; }
    [[nodiscard]] bool downloadSeeking() const { return m_seeking; }
    [[nodiscard]] bool ed2kConnected() const;
    [[nodiscard]] bool ed2kConnecting() const;
    [[nodiscard]] bool ed2kLowId() const;
    [[nodiscard]] QString serverName() const;
    [[nodiscard]] bool kadRunning() const;
    [[nodiscard]] bool kadFirewalled() const;
    [[nodiscard]] bool ed3kAvailable() const;
    [[nodiscard]] bool ed3kRunning() const;
    [[nodiscard]] bool ed3kStarting() const;
    [[nodiscard]] int ed3kContacts() const;
    [[nodiscard]] double ed3kUsers() const;
    [[nodiscard]] QStringList appLog() const;
    [[nodiscard]] bool altSpeed() const { return m_altSpeed; }
    [[nodiscard]] int altUpKb() const { return m_altUpKb; }
    [[nodiscard]] int altDownKb() const { return m_altDownKb; }
    [[nodiscard]] int inForceUpKb() const { return m_inForceUpKb; }
    [[nodiscard]] int inForceDownKb() const { return m_inForceDownKb; }
    [[nodiscard]] bool otherNetworks() const { return m_otherNetworks; }
    [[nodiscard]] bool candidates() const { return m_candidates; }
    [[nodiscard]] bool torrentsOn() const { return m_torrentsOn; }
    [[nodiscard]] bool ed2kOn() const { return m_ed2kOn; }
    /// the core's ed3k node hides its address (pref ed3kHide)
    [[nodiscard]] bool hiding() const { return m_hiding; }
    [[nodiscard]] bool ipcUPnP() const { return m_ipcUPnP; }
    [[nodiscard]] bool portMapping() const { return m_portMapping; }
    [[nodiscard]] bool ipcListensOut() const { return m_ipcListensOut; }
    [[nodiscard]] double freeSpace() const;
    [[nodiscard]] QString freeSpacePath() const;
    [[nodiscard]] bool creditInUse() const;
    [[nodiscard]] double creditBalance() const;
    [[nodiscard]] QString creditText() const;
    [[nodiscard]] int portTesting() const { return m_portTesting; }

    /// KiB/s, 0 = unlimited (the core may hold them to its ratio rule)
    Q_INVOKABLE void setLimits(int upKb, int downKb);
    Q_INVOKABLE void setDownloadSeeking(bool on);
    /// Turtle on / off; the limits in force follow at once
    Q_INVOKABLE void setAltSpeed(bool on);
    /// KiB/s, 0 = unlimited
    Q_INVOKABLE void setAltLimits(int upKb, int downKb);
    /// Map the core's IPC port on the router (ipcUPnP; TLS and the token guard it)
    Q_INVOKABLE void setIpcUPnP(bool on);
    /// Website port test from the core (~20 s): portTestDone
    Q_INVOKABLE void testPorts(int network);
    Q_INVOKABLE void connectEd2k(bool on);
    Q_INVOKABLE void connectKad(bool on);
    Q_INVOKABLE void connectEd3k(bool on);
    /// All networks, like the toolbar's Connect / Disconnect
    Q_INVOKABLE void connectAll(bool on);
    Q_INVOKABLE void restartCore();
    Q_INVOKABLE void refreshLog();

signals:
    void statsChanged();
    void prefsChanged();
    void connectionChanged();
    void appLogChanged();
    void portTestingChanged();
    /// @p text: one line per address and port, or why it failed
    void portTestDone(int network, bool ok, const QString& text);

protected:
    void reload() override;
    void onPush(const eMule::Ipc::IpcMessage& msg) override;
    void onDisconnected() override;

private:
    void loadPrefs();
    void loadConnection();
    void applyStats(const QCborMap& stats);
    [[nodiscard]] static QString portResultText(const QCborMap& result);

    QCborMap m_stats;
    QCborMap m_conn;
    QCborMap m_kad;
    QCborMap m_ed3k;
    double m_downRate = 0;
    double m_upRate = 0;
    int m_maxUpKb = 0;
    int m_maxDownKb = 0;
    int m_capUpKb = 100;
    int m_capDownKb = 1000;
    bool m_seeking = false;
    int m_tick = 0;
    bool m_altSpeed = false;
    int m_altUpKb = 10;
    int m_altDownKb = 50;
    int m_inForceUpKb = -1;
    int m_inForceDownKb = -1;
    bool m_otherNetworks = false;
    bool m_candidates = true;
    bool m_torrentsOn = true;
    bool m_ed2kOn = true;
    bool m_hiding = false;
    bool m_ipcUPnP = false;
    bool m_portMapping = false;
    bool m_ipcListensOut = false;
    int m_portTesting = 0;
};

} // namespace qdonkey
