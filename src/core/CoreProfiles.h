#pragma once

/// @file CoreProfiles.h
/// @brief Cores this phone knows: address, token and pinned certificate, the last one used.
///        QSettings; tokens and pair secrets in the platform secret store (iOS Keychain,
///        Android Keystore; platform::secret), moved there from QSettings on first load.

#include "core/QmlInstance.h"

#include <QObject>
#include <QHash>
#include <QString>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include <cstdint>
#include <optional>

namespace qdonkey {

struct CoreProfile {
    QString name;
    QString host;          ///< nodeHost() = no address, the core is found in Kad
    uint16_t port = 4712;
    QString token;
    QString fingerprint;   ///< pinned, 64 hex lower case; empty = not yet
    // ed3k tunnel (docs/ed3k-tunnel.md); empty nodeId = none
    QString nodeId;        ///< core's node ID, 32 hex
    QString pairSecret;    ///< from the pair link until the tunnel used it
    uint16_t udpPort = 0;  ///< core's ed3k port at host
    QStringList endpoints; ///< public "ip:port", refreshed on every connect
    QStringList relays;    ///< "<node hex>@ip:port", refreshed on every connect
    QString friendLink;    ///< ed3k:friend of the core: its key, to look it up when all above is stale
    QStringList seeds;     ///< Kad contacts of the core, "<node hex>@ip:port": the leaf's start
    QStringList lan;       ///< the core's private "ip:port"s (ed3k), refreshed on every connect
    bool tunnelPaired = false;   ///< the core knows this phone's node ID

    /// Stands in for the host of a core without an address: "ed3k-<node ID>"
    [[nodiscard]] static QString nodeHost(const QString& nodeId) { return QStringLiteral("ed3k-") + nodeId; }
    [[nodiscard]] static bool isNodeHost(const QString& host);
    /// @p host for the user: "Core 93a270cd" for a nodeHost()
    [[nodiscard]] static QString displayHost(const QString& host);

    /// @p now, the core's public addresses as it tells them; a family (IPv4, IPv6) it does not
    /// know yet keeps the one of @p known
    [[nodiscard]] static QStringList newerEndpoints(const QStringList& known, const QStringList& now);

    [[nodiscard]] QString key() const;   ///< "host:port"
    [[nodiscard]] QVariantMap toVariant() const;
};

class CoreProfiles : public QObject, public QmlInstance<CoreProfiles> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Profiles)
    QML_SINGLETON
    Q_PROPERTY(QVariantList profiles READ profilesVariant NOTIFY changed)
    Q_PROPERTY(int lastIndex READ lastIndex NOTIFY changed)

public:
    explicit CoreProfiles(QObject* parent = nullptr);

    [[nodiscard]] QList<CoreProfile> profiles() const { return m_profiles; }
    [[nodiscard]] QVariantList profilesVariant() const;
    [[nodiscard]] int lastIndex() const { return m_last; }
    [[nodiscard]] std::optional<CoreProfile> last() const;
    [[nodiscard]] std::optional<CoreProfile> find(const QString& host, uint16_t port) const;

    /// find(), but the core as saved while a pair link tries another identity
    [[nodiscard]] std::optional<CoreProfile> savedCore(const QString& host, uint16_t port) const;

    /// The saved core of this node ID (never a pair link's trial)
    [[nodiscard]] std::optional<CoreProfile> savedNode(const QString& nodeId) const;

    /// Adds or updates by host:port and makes it the last one used
    void upsert(const CoreProfile& profile);
    void setPin(const QString& host, uint16_t port, const QString& fingerprint);
    /// The tunnel fields of host:port (all but name, token and pin)
    void setTunnel(const CoreProfile& profile);
    /// A pair link changes the saved core @p saved: until commitTrial() only in memory, the disk
    /// keeps @p saved. A login not reached or refused: dropTrial() puts it back.
    void beginTrial(const CoreProfile& saved);
    void commitTrial();
    void dropTrial();
    Q_INVOKABLE void remove(int index);
    Q_INVOKABLE void rename(int index, const QString& name);

signals:
    void changed();

private:
    void load();
    void save() const;
    /// What the disk gets: m_profiles, but the saved core for the one on trial
    [[nodiscard]] QList<CoreProfile> stored() const;
    /// tokens and pair secrets into the secret store: only what changed, gone ones removed
    void syncSecrets() const;

    QList<CoreProfile> m_profiles;
    int m_last = -1;
    std::optional<CoreProfile> m_trial;   ///< the core as saved while a pair link tries another identity
    int m_trialLast = -1;                 ///< m_last then
    /// secret name -> value as in the store (saves only write what changed)
    mutable QHash<QString, QByteArray> m_storedSecrets;
};

} // namespace qdonkey
