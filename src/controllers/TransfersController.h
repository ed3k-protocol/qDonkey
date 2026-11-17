#pragma once

/// @file TransfersController.h
/// @brief Minimal transfer window: ed3k downloads (GetEd3kDownloads 1140, push 1180) and
///        uploads (GetUploads 120, all networks). No client details.

#include "core/QmlInstance.h"
#include "controllers/PollingController.h"
#include "models/RowModel.h"

#include <QElapsedTimer>
#include <QHash>

namespace qdonkey {

class TransfersController : public PollingController, public QmlInstance<TransfersController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Transfers)
    QML_SINGLETON
    Q_PROPERTY(qdonkey::RowModel* downloads READ downloads CONSTANT)
    Q_PROPERTY(qdonkey::RowModel* uploads READ uploads CONSTANT)
    Q_PROPERTY(bool ed3kRunning READ ed3kRunning NOTIFY changed)

public:
    /// Ed3kDownloadControl actions (IpcProtocol.h 1143)
    enum Action { Pause = 0, Resume = 1, Cancel = 2, Priority = 3, ClearCompleted = 5, PreviewFirst = 6, Delete = 7 };
    Q_ENUM(Action)

    explicit TransfersController(CoreClient* client, QObject* parent = nullptr);

    [[nodiscard]] RowModel* downloads() const { return m_downloads; }
    [[nodiscard]] RowModel* uploads() const { return m_uploads; }
    [[nodiscard]] bool ed3kRunning() const { return m_running; }

    Q_INVOKABLE void control(const QString& root, int action, int value = 0);
    Q_INVOKABLE void pauseAll();
    Q_INVOKABLE void resumeAll();
    Q_INVOKABLE void clearCompleted();
    /// ed3k:file link (paste, QR, share sheet)
    Q_INVOKABLE void addLink(const QString& link);

signals:
    void changed();
    void linkAdded(const QString& root);

protected:
    void reload() override;
    void onPush(const eMule::Ipc::IpcMessage& msg) override;

private:
    void applyDownloads(const QCborValue& v);
    void applyUploads(const QCborValue& v);

    RowModel* m_downloads = nullptr;
    RowModel* m_uploads = nullptr;
    bool m_running = false;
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
