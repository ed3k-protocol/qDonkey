#pragma once

/// @file ArchiveController.h
/// @brief What an archive of the core's downloads or shared files holds (GetArchiveListing 1236):
///        the core reads it and has its table of contents fetched first while the page is shown.

#include "core/QmlInstance.h"
#include "controllers/PollingController.h"
#include "models/RowModel.h"

namespace qdonkey {

class ArchiveController : public PollingController, public QmlInstance<ArchiveController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Archive)
    QML_SINGLETON
    Q_PROPERTY(qdonkey::RowModel* files READ files CONSTANT)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString format READ format NOTIFY changed)
    /// files in it, without folders (the list may end earlier)
    Q_PROPERTY(int fileCount READ fileCount NOTIFY changed)
    Q_PROPERTY(bool busy READ isBusy NOTIFY changed)

public:
    explicit ArchiveController(CoreClient* client, QObject* parent = nullptr);

    /// Does the core list what is in a file of this name?
    Q_INVOKABLE static bool isArchive(const QString& fileName);
    /// eD2K hash (32 hex) or ed3k root (64 hex); asked once the page is active
    Q_INVOKABLE void show(const QString& id, const QString& fileName);

    [[nodiscard]] RowModel* files() const { return m_files; }
    [[nodiscard]] QString name() const { return m_name; }
    [[nodiscard]] QString status() const { return m_status; }
    [[nodiscard]] QString format() const { return m_format; }
    [[nodiscard]] int fileCount() const { return m_fileCount; }
    [[nodiscard]] bool isBusy() const { return m_busy; }
    /// The list is whole, or nothing more is on its way: not asked again by itself
    [[nodiscard]] bool isDone() const { return m_done; }

    /// One reply (ArchiveListing::toCbor of the core). Public for tests.
    void apply(const QCborMap& reply);

signals:
    void changed();

protected:
    void reload() override;

private:
    RowModel* m_files = nullptr;
    QString m_id;
    QString m_name;
    QString m_status;
    QString m_format;
    int m_fileCount = 0;
    bool m_busy = false;
    bool m_done = false;
    int m_generation = 0;
};

} // namespace qdonkey
