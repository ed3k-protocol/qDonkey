#pragma once

/// @file TransfersController.h
/// @brief Minimal transfer window: ed3k downloads (GetEd3kDownloads 1140, push 1180), eD2K
///        downloads (GetDownloads 110 slim, polled), uploads (GetUploads 120, all networks),
///        download categories (268, push 540) as a filter. No client details.
///        Tells when a download finished (FinishWatch: ed3k state seen turning complete, also
///        while the app was away; eD2K: PushNotifierEvent, or the list in the closed-app check).

#include "core/QmlInstance.h"
#include "controllers/PollingController.h"
#include "models/RowModel.h"

#include <QElapsedTimer>
#include <QHash>
#include <QTimer>

#include <functional>

namespace qdonkey {

class TransfersController : public PollingController, public QmlInstance<TransfersController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Transfers)
    QML_SINGLETON
    Q_PROPERTY(qdonkey::RowModel* downloads READ downloads CONSTANT)
    Q_PROPERTY(qdonkey::RowModel* ed2kDownloads READ ed2kDownloads CONSTANT)
    Q_PROPERTY(qdonkey::RowModel* uploads READ uploads CONSTANT)
    Q_PROPERTY(qdonkey::RowModel* categories READ categories CONSTANT)
    Q_PROPERTY(bool ed3kRunning READ ed3kRunning NOTIFY changed)
    /// the list on screen: what is polled
    Q_PROPERTY(View view READ view WRITE setView NOTIFY viewChanged)
    /// category index shown, -1 all
    Q_PROPERTY(int categoryFilter READ categoryFilter WRITE setCategoryFilter NOTIFY categoryFilterChanged)

public:
    /// Ed3kDownloadControl actions (IpcProtocol.h 1143); eD2K rows map them to 112-116, 248
    enum Action { Pause = 0, Resume = 1, Cancel = 2, Priority = 3, Category = 4, ClearCompleted = 5,
                  PreviewFirst = 6, Delete = 7 };
    Q_ENUM(Action)
    enum class View { Ed3k = 0, Ed2k = 1, Uploads = 2 };
    Q_ENUM(View)

    explicit TransfersController(CoreClient* client, QObject* parent = nullptr);

    [[nodiscard]] RowModel* downloads() const { return m_downloads; }
    [[nodiscard]] RowModel* ed2kDownloads() const { return m_ed2k; }
    [[nodiscard]] RowModel* uploads() const { return m_uploads; }
    [[nodiscard]] RowModel* categories() const { return m_categories; }
    [[nodiscard]] bool ed3kRunning() const { return m_running; }
    [[nodiscard]] View view() const { return m_view; }
    void setView(View v);
    [[nodiscard]] int categoryFilter() const { return m_categoryFilter; }
    void setCategoryFilter(int index);

    /// An ed3k root (64 hex) or an eD2K hash (32 hex): the network follows from it
    Q_INVOKABLE void control(const QString& id, int action, int value = 0);
    /// The list on screen (ed3k or eD2K), within the category filter
    Q_INVOKABLE void pauseAll();
    Q_INVOKABLE void resumeAll();
    Q_INVOKABLE void clearCompleted();
    /// ed3k:file link (paste, QR, share sheet)
    Q_INVOKABLE void addLink(const QString& link);
    /// Category title for a row; "" for none
    Q_INVOKABLE QString categoryTitle(int index) const;

    /// Closed-app check (FinishCheck): both lists once, eD2K finishes told from the list too
    /// (no pushes there); @p done after both answered or the link dropped
    void checkOnce(std::function<void()> done);

signals:
    void changed();
    void viewChanged();
    void categoryFilterChanged();
    void linkAdded(const QString& root);
    /// a download finished (any network); also one seen finished after the app was away
    void downloadFinished(const QString& name);
    /// the core paused a download for want of disk space
    void diskFull(const QString& name);

protected:
    void reload() override;
    void onPush(const eMule::Ipc::IpcMessage& msg) override;

private:
    void applyDownloads(const QCborValue& v);
    void applyEd2k(const QCborValue& v);
    void applyUploads(const QCborValue& v);
    void loadCategories();
    /// m_*All into the models, through the category filter
    void showFiltered();
    [[nodiscard]] QCborArray filtered(const QCborArray& rows) const;
    /// Finished since last seen (FinishWatch): downloadFinished when @p tell
    void noteFinished(const QCborArray& rows, const QString& list, const QString& keyField, bool tell);
    /// Off the Transfers page: both lists now and then, for finish news without pushes
    void backgroundCheck();
    void loadEd2k();
    [[nodiscard]] RowModel* currentList() const;

    RowModel* m_downloads = nullptr;
    RowModel* m_ed2k = nullptr;
    RowModel* m_uploads = nullptr;
    RowModel* m_categories = nullptr;
    QCborArray m_ed3kAll;
    QCborArray m_ed2kAll;
    bool m_running = false;
    View m_view = View::Ed3k;
    int m_categoryFilter = -1;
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
