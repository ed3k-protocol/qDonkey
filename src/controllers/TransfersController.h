#pragma once

/// @file TransfersController.h
/// @brief Minimal transfer window: one download list as the desktop's Transfers, ed3k
///        (GetEd3kDownloads 1140, push 1180) and eD2K (GetDownloads 110 slim, polled), with
///        "Show all downloads" also torrents, Usenet and hosters; uploads (GetUploads 120, all
///        networks; who gets one: UploadDetailsController). Filters: category (268, push 540) and file type.
///        Tells when a download finished (FinishWatch: ed3k state seen turning complete, also
///        while the app was away; eD2K: PushNotifierEvent, or the list in the closed-app check).

#include "core/QmlInstance.h"
#include "controllers/PollingController.h"
#include "models/RowModel.h"

#include <QElapsedTimer>
#include <QHash>
#include <QTimer>
#include <QUrl>

#include <functional>

namespace qdonkey {

class TransfersController : public PollingController, public QmlInstance<TransfersController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Transfers)
    QML_SINGLETON
    Q_PROPERTY(qdonkey::RowModel* downloads READ downloads CONSTANT)
    Q_PROPERTY(qdonkey::RowModel* uploads READ uploads CONSTANT)
    Q_PROPERTY(qdonkey::RowModel* categories READ categories CONSTANT)
    Q_PROPERTY(bool ed3kRunning READ ed3kRunning NOTIFY changed)
    /// the core still reads its downloads, or its node waits: rows may be missing
    Q_PROPERTY(bool ed3kStarting READ ed3kStarting NOTIFY changed)
    /// the list on screen: what is polled
    Q_PROPERTY(View view READ view WRITE setView NOTIFY viewChanged)
    /// category index shown, -1 all
    Q_PROPERTY(int categoryFilter READ categoryFilter WRITE setCategoryFilter NOTIFY categoryFilterChanged)
    /// FileTypes key, "" all; both lists
    Q_PROPERTY(QString typeFilter READ typeFilter WRITE setTypeFilter NOTIFY typeFilterChanged)
    /// "Show all downloads": also the jobs of BitTorrent, Usenet and hosters (kept in QSettings)
    Q_PROPERTY(bool allNetworks READ allNetworks WRITE setAllNetworks NOTIFY allNetworksChanged)
    /// a finished row that clearCompleted() takes
    Q_PROPERTY(bool hasCompleted READ hasCompleted NOTIFY hasCompletedChanged)

public:
    /// Ed3kDownloadControl actions (IpcProtocol.h 1143), other networks' jobs too; eD2K rows map
    /// them to 112-116, 248
    enum Action { Pause = 0, Resume = 1, Cancel = 2, Priority = 3, Category = 4, ClearCompleted = 5,
                  PreviewFirst = 6, Delete = 7 };
    Q_ENUM(Action)
    // was: Ed3k and Ed2k lists of their own; now one
    enum class View { Downloads = 0, Uploads = 1 };
    Q_ENUM(View)

    explicit TransfersController(CoreClient* client, QObject* parent = nullptr);

    [[nodiscard]] RowModel* downloads() const { return m_downloads; }
    [[nodiscard]] RowModel* uploads() const { return m_uploads; }
    [[nodiscard]] RowModel* categories() const { return m_categories; }
    [[nodiscard]] bool ed3kRunning() const { return m_running; }
    [[nodiscard]] bool ed3kStarting() const { return m_starting; }
    [[nodiscard]] View view() const { return m_view; }
    void setView(View v);
    [[nodiscard]] int categoryFilter() const { return m_categoryFilter; }
    void setCategoryFilter(int index);
    [[nodiscard]] QString typeFilter() const { return m_typeFilter; }
    void setTypeFilter(const QString& key);
    [[nodiscard]] bool allNetworks() const { return m_allNetworks; }
    void setAllNetworks(bool on);
    [[nodiscard]] bool hasCompleted() const { return m_hasCompleted; }

    /// A row's `id`: an ed3k root (64 hex), an eD2K hash (32 hex) or another network's
    /// "<network>|<job>": the network follows from it
    Q_INVOKABLE void control(const QString& id, int action, int value = 0);
    /// The downloads on screen, within the filters
    Q_INVOKABLE void pauseAll();
    Q_INVOKABLE void resumeAll();
    Q_INVOKABLE void clearCompleted();
    /// Download links (paste, QR, another app): ed3k:file, ed2k://, magnet, one or more. An ed3k
    /// room, friend or member link goes to otherLink()
    /// No core yet (the app was just started by the link): added once it is there
    Q_INVOKABLE void addLink(const QString& text);
    /// A .torrent, .dlc or .nzb file, picked or opened from another app; waits for the core too
    Q_INVOKABLE void addFile(const QUrl& file);
    /// Category title for a row; "" for none
    Q_INVOKABLE QString categoryTitle(int index) const;

    /// Closed-app check (FinishCheck): both lists once, eD2K finishes told from the list too
    /// (no pushes there); @p done after both answered or the link dropped
    void checkOnce(std::function<void()> done);

signals:
    void changed();
    void viewChanged();
    void categoryFilterChanged();
    void typeFilterChanged();
    void allNetworksChanged();
    void hasCompletedChanged();
    /// how adding went
    void notice(const QString& text);
    /// ed3k:room, :friend or :member, no download
    void otherLink(const QString& link);
    /// a download finished (any network); also one seen finished after the app was away
    void downloadFinished(const QString& name);
    /// the core paused a download for want of disk space
    void diskFull(const QString& name);

protected:
    void reload() override;
    void onPush(const eMule::Ipc::IpcMessage& msg) override;
    void onDisconnected() override;

private:
    void loadEd3k();
    /// The downloads are loaded once both parts are in
    void noteAnswered(bool& part);
    /// GetEd3kDownloads, with the other networks' jobs as allNetworks() says
    [[nodiscard]] eMule::Ipc::IpcMessage ed3kRequest() const;
    /// @p push: the core's list without the other networks' jobs, those last seen stay
    void applyDownloads(const QCborValue& v, bool push = false);
    void applyEd2k(const QCborValue& v);
    void applyUploads(const QCborValue& v);
    void loadCategories();
    /// m_*All into the models, through the filters
    void showFiltered();
    /// Finished since last seen (FinishWatch): downloadFinished when @p tell
    void noteFinished(const QCborArray& rows, const QString& list, const QString& keyField, bool tell);
    /// Off the Transfers page: both lists now and then, for finish news without pushes
    void backgroundCheck();
    void loadEd2k();
    /// @p action on every download shown in @p state
    void controlAll(int state, Action action);
    void updateHasCompleted();
    void sendFile(const QString& name, const QByteArray& data);
    /// What waited for the core
    void addWaiting();
    /// The core takes requests: connected and done loading
    [[nodiscard]] bool coreReady() const;
    [[nodiscard]] static QString waitingText();
    /// The list shows what was added: another network's job needs "Show all downloads"
    void showAdded(bool otherNetwork);

    RowModel* m_downloads = nullptr;
    RowModel* m_uploads = nullptr;
    RowModel* m_categories = nullptr;
    QCborArray m_ed3kAll;
    QCborArray m_ed2kAll;
    QCborArray m_uploadsAll;
    bool m_running = false;
    bool m_starting = false;
    bool m_ed3kIn = false;
    bool m_ed2kIn = false;
    View m_view = View::Downloads;
    int m_categoryFilter = -1;
    QString m_typeFilter;
    bool m_allNetworks = false;
    bool m_hasCompleted = false;
    /// links and files given while no core was there (memory only)
    struct WaitingFile {
        QString name;
        QByteArray data;
    };
    QStringList m_waitingLinks;
    QList<WaitingFile> m_waitingFiles;
    /// eD2K finishes from the list (closed-app check); the app has PushNotifierEvent
    bool m_ed2kFromList = false;
    QTimer m_background;
    /// upload key -> last session bytes and when (ed3k rows carry no rate)
    struct Sample {
        qint64 bytes = 0;
        qint64 atMs = 0;
        double rate = 0;
    };
    QHash<QString, Sample> m_upSamples;
    QElapsedTimer m_clock;
};

} // namespace qdonkey
