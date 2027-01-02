#pragma once

/// @file CoreClient.h
/// @brief The link to one eMuleQt core over its IPC (src/ipc): TLS with a pinned self-signed
///        certificate, token handshake, request/reply by seqId, pushes, keepalive, reconnect.
///        A slim cousin of the desktop GUI's IpcClient (no prefs, no core launching).

#include "core/PairLink.h"
#include "core/QmlInstance.h"
#include "IpcMessage.h"

#include <QCborValue>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>
#include <memory>
#include <optional>

class QSslSocket;

namespace eMule::Ipc {
class IpcConnection;
}

namespace qdonkey {

class CoreProfiles;
class TunnelLink;

class CoreClient : public QObject, public QmlInstance<CoreClient> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Core)
    QML_SINGLETON
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool connected READ isConnected NOTIFY stateChanged)
    /// back in front and logging in again: the pages stay up for it
    Q_PROPERTY(bool resuming READ isResuming NOTIFY stateChanged)
    Q_PROPERTY(QString stateText READ stateText NOTIFY stateChanged)
    /// What the ed3k way does right now while connecting (Kad bootstrap, look, dial); empty else
    Q_PROPERTY(QString stepText READ stepText NOTIFY stateChanged)
    /// for the user: a core without an address has a made-up host
    Q_PROPERTY(QString host READ displayHost NOTIFY stateChanged)
    Q_PROPERTY(int port READ port NOTIFY stateChanged)
    Q_PROPERTY(QString coreVersion READ coreVersion NOTIFY stateChanged)
    Q_PROPERTY(bool coreLoading READ coreLoading NOTIFY coreLoadingChanged)
    Q_PROPERTY(QString pendingFingerprint READ pendingFingerprint NOTIFY stateChanged)
    /// the link goes over the ed3k tunnel (docs/ed3k-tunnel.md): may be slower
    Q_PROPERTY(bool viaTunnel READ viaTunnel NOTIFY stateChanged)
    /// a pair link waits for confirmPairLink(): the saved core it would replace; empty = none
    Q_PROPERTY(QString pairQuestion READ pairQuestion NOTIFY pairQuestionChanged)

public:
    enum class State { Disconnected, Connecting, Handshaking, Connected, CertMismatch, AuthFailed, CoreTooOld };
    Q_ENUM(State)

    /// Oldest eMule Qt this app works with; an older one is refused at login (CoreTooOld).
    /// BUMP IT to the eMule Qt release a new feature here needs (new IPC request, field or push).
    static constexpr char kMinCoreVersion[] = "0.8.28";
    /// @p version from HandshakeOk; empty (a core that does not tell) is too old
    [[nodiscard]] static bool isSupportedCore(const QString& version);

    using Callback = std::function<void(const eMule::Ipc::IpcMessage&)>;

    explicit CoreClient(CoreProfiles* profiles, QObject* parent = nullptr);
    ~CoreClient() override;

    [[nodiscard]] State state() const { return m_state; }
    [[nodiscard]] bool isConnected() const { return m_state == State::Connected; }
    [[nodiscard]] bool isResuming() const { return m_resuming; }
    /// App in the background, the link kept up quiet: no pings, no row pushes. For how long
    /// already (ms); -1: not held.
    [[nodiscard]] qint64 heldMs() const;
    [[nodiscard]] QString stateText() const;
    [[nodiscard]] QString stepText() const;
    [[nodiscard]] QString host() const { return m_host; }
    [[nodiscard]] QString displayHost() const;
    [[nodiscard]] int port() const { return m_port; }
    [[nodiscard]] QString coreVersion() const { return m_coreVersion; }
    [[nodiscard]] bool coreLoading() const { return m_coreLoading; }
    [[nodiscard]] QString pendingFingerprint() const { return m_pendingFingerprint; }
    [[nodiscard]] bool viaTunnel() const { return m_viaTunnel; }
    [[nodiscard]] QString pairQuestion() const { return m_pairQuestion; }
    /// Tests: skip the direct dial, use the ed3k tunnel at once
    void setTunnelOnly(bool on) { m_tunnelOnly = on; }

    /// @p fingerprint: expected pin from a pair link (overrides the stored one); empty =
    /// the stored pin, or trust on first use
    Q_INVOKABLE void connectTo(const QString& host, int port, const QString& token,
                               const QString& fingerprint = {});
    /// Last core used, if any. False: none saved.
    Q_INVOKABLE bool connectLast();
    /// Saved core @p index with its stored token (tokens never go to QML)
    Q_INVOKABLE void connectProfile(int index);
    /// qdonkey://pair?... link (QR code, share sheet). False: not a pair link. The saved token
    /// goes only to the saved identity: a link without one cannot change pin or node ID. One with a
    /// token changes a saved core only once its login worked, and asks first (pairQuestion) when
    /// it names another certificate or node ID than the saved ones. New cores and unchanged ones
    /// connect without asking.
    Q_INVOKABLE bool connectPairLink(const QString& link);
    /// The answer to pairQuestion; false: nothing changes, a link that is up stays
    Q_INVOKABLE void confirmPairLink(bool yes);
    Q_INVOKABLE void disconnectFromCore();
    /// CertMismatch: pin the new certificate and connect again
    Q_INVOKABLE void trustNewCertificate();

    /// Sends @p msg with a fresh seqId; @p cb gets the Result/Error, or an invalid message when
    /// the link drops first. Returns the seqId, 0 when not connected (cb is called, queued).
    int request(eMule::Ipc::IpcMessage msg, Callback cb = nullptr);
    /// PushGroup bits (IpcProtocol.h); sent now and after every reconnect
    void setSubscription(int mask);
    /// An answer is late: is the link alive? If not, a new one at once
    void checkLink();
    /// Background check (iOS app refresh) while suspended: link up for it; off drops it again
    /// unless the app came to the front meanwhile
    void holdForCheck(bool on);

    /// Result true? (Error and Result false: no)
    [[nodiscard]] static bool ok(const eMule::Ipc::IpcMessage& reply);
    /// Result data (field 1)
    [[nodiscard]] static QCborValue data(const eMule::Ipc::IpcMessage& reply);
    /// Human text of a failed reply
    [[nodiscard]] static QString errorText(const eMule::Ipc::IpcMessage& reply);

public slots:
    /// QGuiApplication::applicationStateChanged (tests call it)
    void onAppStateChanged(Qt::ApplicationState s);
    /// From other apps: qdonkey://pair connects, ed3k:, magnet: and qdonkey://add?link= (eD2K) go to
    /// externalLink, files to externalFile
    void openUrl(const QUrl& url);
    Q_INVOKABLE void openLink(const QString& link) { openUrl(QUrl(link)); }

signals:
    /// an ed3k, eD2K or magnet link opened from another app
    void externalLink(const QString& link);
    /// a file opened with this app
    void externalFile(const QUrl& file);
    /// a chat notification was tapped (ChatNotices::Target)
    void chatRequested(const QString& kind, const QString& id);
    void stateChanged();
    void pairQuestionChanged();
    /// A pair link the user took brought room identities (codes with commas): ask to import them
    void identitiesOffered(const QString& codes);
    void coreLoadingChanged();
    /// Handshake done: (re)load lists now
    void sessionStarted();
    /// Back in front with the link still up: rows may have changed meanwhile
    void resumed();
    void push(const eMule::Ipc::IpcMessage& msg);
    /// A request failed with this text (for a toast)
    void requestFailed(const QString& text);

private:
    /// connectPairLink() after the checks and questions
    void applyPairLink(const PairLink& pair);
    void setPairQuestion(const QString& core, std::optional<PairLink> pair);
    /// connectTo() without giving up a pair link's trial
    void dial(const QString& host, int port, const QString& token, const QString& fingerprint);
    void openSocket();
    /// A socket to the core or the tunnel's loopback port, wired to the handlers below
    QSslSocket* newSocket();
    void onSocketConnected(QSslSocket* socket);
    void onSocketEncrypted(QSslSocket* socket);
    /// One way failed: the other goes on, else the link is lost
    void onDialFailed(QSslSocket* socket, const QString& why);
    /// @p socket got through first (direct: TLS pinned): the other way is dropped
    void win(QSslSocket* socket, bool viaTunnel);
    void startSession(QSslSocket* socket);
    void onMessage(const eMule::Ipc::IpcMessage& msg);
    void onLinkLost(const QString& why);
    void setState(State s);
    /// The link ended for a reason that trying again does not change
    [[nodiscard]] bool isRefused() const;
    void scheduleReconnect();
    void failPending();
    void dropSocket();
    /// Background: the link stays, but nothing is sent and no rows come
    void hold(int graceMs);
    /// Chat-only mode is on: its node is up without a core link
    [[nodiscard]] bool chatting() const;
    /// As hold() for that node alone: messages still come for a while
    void holdChat(int graceMs);
    void resumeChat();
    /// In front again: is the held link alive? Then it goes on, else a new login at once
    void resumeHeld();
    /// Pings the core: no answer in @p waitMs = dead link, a new one at once; @p alive else
    void probe(int waitMs, std::function<void()> alive);
    /// Other network (Wi-Fi, mobile data) or back online: is the link alive, else dial now
    void onNetworkChanged();
    void reconnectNow();
    /// The ed3k node's socket may be dead: suspended, the next dial starts it on a new one
    void renewLeaf();
    /// The tunnel dial hears nothing over a socket older than itself: again over a new one
    void renewQuietLeaf();
    void dropTunnel();
    void setResuming(bool on);
    void sendSubscription(int mask);
    /// Background: the link goes (sockets would die anyway), reconnect on resume
    void dropForBackground();
    /// The ed3k tunnel, when the core has one: next to a direct dial still going (happy
    /// eyeballs) or alone. False: no tunnel possible or one runs.
    bool startTunnel(const QString& why);
    /// on mobile data with a LAN host: the direct dial cannot answer (only the tunnel races)
    [[nodiscard]] bool lanOnMobileData() const;
    /// After the handshake: the core's tunnel data into the profile; LAN pairing
    void refreshTunnel();
    /// Keepalive pace and the idle leaf for AppSettings::saving()
    void applyBatterySaving();
    /// Battery saving on a direct link: the ed3k leaf is not needed until the next tunnel
    void stopIdleLeaf();

    CoreProfiles* m_profiles = nullptr;
    QString m_host;
    int m_port = 0;
    QString m_token;
    QString m_expectedFingerprint;
    QString m_pendingFingerprint;
    QString m_pairQuestion;
    std::optional<PairLink> m_askedPair;   ///< the link pairQuestion is about
    QString m_coreVersion;
    QString m_lastError;
    bool m_coreLoading = false;
    bool m_wanted = false;     ///< user wants the link: reconnect after a drop
    bool m_suspended = false;  ///< app in background: no reconnects
    State m_state = State::Disconnected;
    int m_subscription = 0xFFFF;
    int m_nextSeq = 1;
    int m_handshakeSeq = 0;
    int m_backoffMs = 1000;

    bool m_viaTunnel = false;  ///< the link won over the tunnel
    bool m_tunnelOnly = false;
    std::unique_ptr<TunnelLink> m_tunnel;
    QTimer m_directTimer;      ///< head start of the direct link before the tunnel races it
    QPointer<QSslSocket> m_socket;         ///< the direct dial
    QPointer<QSslSocket> m_tunnelSocket;   ///< to the tunnel's loopback port
    std::unique_ptr<eMule::Ipc::IpcConnection> m_conn;
    QHash<int, Callback> m_pending;
    QTimer m_reconnectTimer;
    QTimer m_pingTimer;
    QTimer m_silenceTimer;
    QTimer m_handshakeTimer;
    QTimer m_backgroundTimer;   ///< app in the background: the link ends when this fires
    QTimer m_probeTimer;        ///< in front again: the held link must answer by then
    QTimer m_resumingTimer;
    QTimer m_quietTimer;        ///< a tunnel dial heard nothing by then: renewQuietLeaf()
    QTimer m_networkTimer;      ///< a network change comes as several signals
    QElapsedTimer m_chatHeld;   ///< valid: only the chat's node is held
    QElapsedTimer m_heldSince;  ///< valid: held
    bool m_resuming = false;
    bool m_wasUp = false;       ///< connected when the app went to the background
};

} // namespace qdonkey
