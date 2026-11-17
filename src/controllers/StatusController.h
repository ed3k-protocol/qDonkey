#pragma once

/// @file StatusController.h
/// @brief What the desktop tray offers: rates, connection state of eD2K / Kad / ed3k,
///        connect / disconnect, speed limits; plus seeking switch, core restart and log.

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
    Q_PROPERTY(int ed3kContacts READ ed3kContacts NOTIFY connectionChanged)
    Q_PROPERTY(double ed3kUsers READ ed3kUsers NOTIFY connectionChanged)
    Q_PROPERTY(QStringList appLog READ appLog NOTIFY appLogChanged)

public:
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
    [[nodiscard]] int ed3kContacts() const;
    [[nodiscard]] double ed3kUsers() const;
    [[nodiscard]] QStringList appLog() const;

    /// KiB/s, 0 = unlimited (the core may hold them to its ratio rule)
    Q_INVOKABLE void setLimits(int upKb, int downKb);
    Q_INVOKABLE void setDownloadSeeking(bool on);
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

protected:
    void reload() override;
    void onPush(const eMule::Ipc::IpcMessage& msg) override;
    void onDisconnected() override;

private:
    void loadPrefs();
    void loadConnection();
    void applyStats(const QCborMap& stats);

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
};

} // namespace qdonkey
