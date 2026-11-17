#pragma once

/// @file CoreProfiles.h
/// @brief Cores this phone knows: address, token and pinned certificate, the last one used.
///        QSettings for now. ToDo: tokens into iOS Keychain / Android Keystore.

#include "core/QmlInstance.h"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include <cstdint>
#include <optional>

namespace qdonkey {

struct CoreProfile {
    QString name;
    QString host;
    uint16_t port = 4712;
    QString token;
    QString fingerprint;   ///< pinned, 64 hex lower case; empty = not yet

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

    /// Adds or updates by host:port and makes it the last one used
    void upsert(const CoreProfile& profile);
    void setPin(const QString& host, uint16_t port, const QString& fingerprint);
    Q_INVOKABLE void remove(int index);
    Q_INVOKABLE void rename(int index, const QString& name);

signals:
    void changed();

private:
    void load();
    void save() const;

    QList<CoreProfile> m_profiles;
    int m_last = -1;
};

} // namespace qdonkey
