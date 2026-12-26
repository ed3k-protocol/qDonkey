#include "core/CoreProfiles.h"

#include "core/Log.h"
#include "platform/Platform.h"

#include <QRegularExpression>
#include <QSettings>

#include <algorithm>
#include <utility>

namespace qdonkey {

QString CoreProfile::key() const
{
    return host.toLower() + u':' + QString::number(port);
}

bool CoreProfile::isNodeHost(const QString& host)
{
    static const QRegularExpression re(QStringLiteral("^ed3k-[0-9a-f]{32}$"));
    return re.match(host).hasMatch();
}

QString CoreProfile::displayHost(const QString& host)
{
    return isNodeHost(host) ? CoreProfiles::tr("Core %1").arg(host.mid(5, 8)) : host;
}

QStringList CoreProfile::newerEndpoints(const QStringList& known, const QStringList& now)
{
    const auto isV6 = [](const QString& ep) { return ep.startsWith(u'['); };
    QStringList out = now;
    for (const bool v6 : {false, true})
        if (std::ranges::none_of(now, [&](const QString& ep) { return isV6(ep) == v6; }))
            for (const QString& ep : known)
                if (isV6(ep) == v6 && !out.contains(ep))
                    out.append(ep);
    return out;
}

QVariantMap CoreProfile::toVariant() const
{
    return {
        {QStringLiteral("name"), name.isEmpty() ? displayHost(host) : name},
        {QStringLiteral("host"), host},
        {QStringLiteral("port"), port},
        {QStringLiteral("address"), isNodeHost(host) ? CoreProfiles::tr("via ed3k") : host + u':' + QString::number(port)},
        {QStringLiteral("hasToken"), !token.isEmpty()},
        {QStringLiteral("pinned"), !fingerprint.isEmpty()},
        {QStringLiteral("tunnel"), !nodeId.isEmpty()},
    };
}

CoreProfiles::CoreProfiles(QObject* parent)
    : QObject(parent)
{
    load();
}

QVariantList CoreProfiles::profilesVariant() const
{
    QVariantList out;
    for (const CoreProfile& p : m_profiles)
        out.append(p.toVariant());
    return out;
}

std::optional<CoreProfile> CoreProfiles::last() const
{
    if (m_last < 0 || m_last >= m_profiles.size())
        return std::nullopt;
    return m_profiles.at(m_last);
}

std::optional<CoreProfile> CoreProfiles::find(const QString& host, uint16_t port) const
{
    const QString key = CoreProfile{.host = host, .port = port}.key();
    for (const CoreProfile& p : m_profiles)
        if (p.key() == key)
            return p;
    return std::nullopt;
}

std::optional<CoreProfile> CoreProfiles::savedCore(const QString& host, uint16_t port) const
{
    if (m_trial && m_trial->key() == CoreProfile{.host = host, .port = port}.key())
        return m_trial;
    return find(host, port);
}

std::optional<CoreProfile> CoreProfiles::savedNode(const QString& nodeId) const
{
    const QList<CoreProfile> saved = stored();
    const auto it = std::ranges::find_if(saved, [&](const CoreProfile& p) { return !nodeId.isEmpty() && p.nodeId == nodeId; });
    return it == saved.end() ? std::nullopt : std::optional(*it);
}

void CoreProfiles::upsert(const CoreProfile& profile)
{
    const QString key = profile.key();
    qsizetype at = -1;
    for (qsizetype i = 0; i < m_profiles.size(); ++i)
        if (m_profiles.at(i).key() == key)
            at = i;
    if (at < 0) {
        m_profiles.append(profile);
        at = m_profiles.size() - 1;
    } else {
        CoreProfile& p = m_profiles[at];
        if (!profile.name.isEmpty())
            p.name = profile.name;
        p.token = profile.token;
        if (!profile.fingerprint.isEmpty())
            p.fingerprint = profile.fingerprint;
        if (!profile.nodeId.isEmpty()) {
            if (p.nodeId != profile.nodeId)
                p.tunnelPaired = false;
            p.nodeId = profile.nodeId;
            p.pairSecret = profile.pairSecret;
            p.udpPort = profile.udpPort;
            p.endpoints = profile.endpoints;
            p.relays = profile.relays;
        }
    }
    m_last = static_cast<int>(at);
    save();
    emit changed();
}

void CoreProfiles::setPin(const QString& host, uint16_t port, const QString& fingerprint)
{
    const QString key = CoreProfile{.host = host, .port = port}.key();
    for (CoreProfile& p : m_profiles) {
        if (p.key() == key) {
            p.fingerprint = fingerprint;
            save();
            emit changed();
            return;
        }
    }
}

void CoreProfiles::setTunnel(const CoreProfile& profile)
{
    const QString key = profile.key();
    for (CoreProfile& p : m_profiles) {
        if (p.key() == key) {
            p.nodeId = profile.nodeId;
            p.pairSecret = profile.pairSecret;
            p.udpPort = profile.udpPort;
            p.endpoints = profile.endpoints;
            p.relays = profile.relays;
            p.friendLink = profile.friendLink;
            p.seeds = profile.seeds;
            p.lan = profile.lan;
            p.tunnelPaired = profile.tunnelPaired;
            save();
            emit changed();
            return;
        }
    }
}

void CoreProfiles::beginTrial(const CoreProfile& saved)
{
    dropTrial();
    m_trial = saved;
    m_trialLast = m_last;
}

void CoreProfiles::commitTrial()
{
    if (!m_trial)
        return;
    m_trial.reset();
    save();
}

void CoreProfiles::dropTrial()
{
    if (!m_trial)
        return;
    const CoreProfile saved = *std::exchange(m_trial, std::nullopt);
    for (CoreProfile& p : m_profiles)
        if (p.key() == saved.key())
            p = saved;
    if (m_trialLast < m_profiles.size())
        m_last = m_trialLast;
    save();
    emit changed();
}

void CoreProfiles::remove(int index)
{
    if (index < 0 || index >= m_profiles.size())
        return;
    if (m_trial && m_profiles.at(index).key() == m_trial->key())
        m_trial.reset();
    // the index the trial goes back to moves along
    if (m_trialLast == index)
        m_trialLast = -1;
    else if (m_trialLast > index)
        --m_trialLast;
    m_profiles.removeAt(index);
    if (m_last == index)
        m_last = -1;
    else if (m_last > index)
        --m_last;
    save();
    emit changed();
}

void CoreProfiles::rename(int index, const QString& name)
{
    if (index < 0 || index >= m_profiles.size())
        return;
    m_profiles[index].name = name.trimmed();
    if (m_trial && m_profiles.at(index).key() == m_trial->key())
        m_trial->name = name.trimmed();
    save();
    emit changed();
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void CoreProfiles::load()
{
    QSettings s;
    bool plainLeft = false;
    const int n = s.beginReadArray(QStringLiteral("cores"));
    for (int i = 0; i < n; ++i) {
        s.setArrayIndex(i);
        CoreProfile p;
        p.name = s.value(QStringLiteral("name")).toString();
        p.host = s.value(QStringLiteral("host")).toString();
        p.port = static_cast<uint16_t>(s.value(QStringLiteral("port"), 4712).toUInt());
        p.token = s.value(QStringLiteral("token")).toString();
        p.fingerprint = s.value(QStringLiteral("fingerprint")).toString();
        p.nodeId = s.value(QStringLiteral("nodeId")).toString();
        p.pairSecret = s.value(QStringLiteral("pairSecret")).toString();
        p.udpPort = static_cast<uint16_t>(s.value(QStringLiteral("udpPort"), 0).toUInt());
        p.endpoints = s.value(QStringLiteral("endpoints")).toStringList();
        p.relays = s.value(QStringLiteral("relays")).toStringList();
        p.friendLink = s.value(QStringLiteral("friendLink")).toString();
        p.seeds = s.value(QStringLiteral("seeds")).toStringList();
        p.lan = s.value(QStringLiteral("lan")).toStringList();
        p.tunnelPaired = s.value(QStringLiteral("tunnelPaired"), false).toBool();
        // plain ones (older versions, or the store refused) move to the store with a save
        if (!p.token.isEmpty() || !p.pairSecret.isEmpty())
            plainLeft = true;
        if (p.token.isEmpty() || p.pairSecret.isEmpty()) {
            const QString base = QStringLiteral("core/") + p.key();
            const auto token = platform::secret(base + QStringLiteral("/token"));
            const auto pairSecret = platform::secret(base + QStringLiteral("/pairSecret"));
            if (token && p.token.isEmpty()) {
                p.token = QString::fromUtf8(*token);
                m_storedSecrets.insert(base + QStringLiteral("/token"), *token);
            }
            if (pairSecret && p.pairSecret.isEmpty()) {
                p.pairSecret = QString::fromUtf8(*pairSecret);
                m_storedSecrets.insert(base + QStringLiteral("/pairSecret"), *pairSecret);
            }
        }
        if (!p.host.isEmpty())
            m_profiles.append(p);
    }
    s.endArray();
    m_last = s.value(QStringLiteral("lastCore"), -1).toInt();
    if (plainLeft) {
        logInfo(QStringLiteral("Core tokens move to the %1").arg(platform::secretsProtected() ? QStringLiteral("secret store")
                                                                                              : QStringLiteral("settings (desktop)")));
        save();
    }
}

void CoreProfiles::save() const
{
    syncSecrets();
    const QList<CoreProfile> profiles = stored();
    QSettings s;
    s.beginWriteArray(QStringLiteral("cores"), static_cast<int>(profiles.size()));
    for (int i = 0; i < profiles.size(); ++i) {
        s.setArrayIndex(i);
        const CoreProfile& p = profiles.at(i);
        s.setValue(QStringLiteral("name"), p.name);
        s.setValue(QStringLiteral("host"), p.host);
        s.setValue(QStringLiteral("port"), p.port);
        // in the secret store (syncSecrets); plain only when the store refused
        const QString base = QStringLiteral("core/") + p.key();
        const auto plain = [&](const QString& field, const QString& value) {
            if (value.isEmpty() || m_storedSecrets.contains(base + u'/' + field))
                s.remove(field);
            else
                s.setValue(field, value);
        };
        plain(QStringLiteral("token"), p.token);
        s.setValue(QStringLiteral("fingerprint"), p.fingerprint);
        s.setValue(QStringLiteral("nodeId"), p.nodeId);
        plain(QStringLiteral("pairSecret"), p.pairSecret);
        s.setValue(QStringLiteral("udpPort"), p.udpPort);
        s.setValue(QStringLiteral("endpoints"), p.endpoints);
        s.setValue(QStringLiteral("relays"), p.relays);
        s.setValue(QStringLiteral("friendLink"), p.friendLink);
        s.setValue(QStringLiteral("seeds"), p.seeds);
        s.setValue(QStringLiteral("lan"), p.lan);
        s.setValue(QStringLiteral("tunnelPaired"), p.tunnelPaired);
    }
    s.endArray();
    s.setValue(QStringLiteral("lastCore"), m_trial ? m_trialLast : m_last);
}

void CoreProfiles::syncSecrets() const
{
    QHash<QString, QByteArray> want;
    for (const CoreProfile& p : stored()) {
        const QString base = QStringLiteral("core/") + p.key();
        if (!p.token.isEmpty())
            want.insert(base + QStringLiteral("/token"), p.token.toUtf8());
        if (!p.pairSecret.isEmpty())
            want.insert(base + QStringLiteral("/pairSecret"), p.pairSecret.toUtf8());
    }
    for (auto it = want.cbegin(); it != want.cend(); ++it)
        if (m_storedSecrets.value(it.key()) != it.value() && platform::setSecret(it.key(), it.value()))
            m_storedSecrets.insert(it.key(), it.value());
    for (auto it = m_storedSecrets.begin(); it != m_storedSecrets.end();) {
        if (want.contains(it.key())) {
            ++it;
            continue;
        }
        platform::removeSecret(it.key());
        it = m_storedSecrets.erase(it);
    }
}

QList<CoreProfile> CoreProfiles::stored() const
{
    QList<CoreProfile> out = m_profiles;
    if (m_trial)
        for (CoreProfile& p : out)
            if (p.key() == m_trial->key())
                p = *m_trial;
    return out;
}

} // namespace qdonkey
