#pragma once

/// @file FileOpener.h
/// @brief Decides how a file opens on the phone: in-app player (video/audio), image view, text
///        view, or download to the app cache and hand off to the system (other apps).

#include "core/QmlInstance.h"

#include <QObject>
#include <QString>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>

namespace qdonkey {

class CoreClient;

class FileOpener : public QObject, public QmlInstance<FileOpener> {
    Q_OBJECT
    QML_NAMED_ELEMENT(Opener)
    QML_SINGLETON
    Q_PROPERTY(bool busy READ isBusy NOTIFY busyChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)

public:
    explicit FileOpener(CoreClient* client, QObject* parent = nullptr);

    /// "video", "audio", "image", "text" or "other"
    Q_INVOKABLE static QString kind(const QString& fileName);
    /// Text of @p id (at most 2 MiB), UTF-8 or else Latin-1: textReady / failed
    Q_INVOKABLE void loadText(const QString& id, const QString& name);
    /// The bytes of picture @p id for the picture view: pictureReady / failed
    Q_INVOKABLE void loadPicture(const QString& id);
    /// The picture view's URL of a local file (file:// URL)
    Q_INVOKABLE static QUrl pictureUrl(const QUrl& file);
    /// Copies @p id into the cache, then QDesktopServices::openUrl: opened / failed
    Q_INVOKABLE void saveAndOpen(const QString& id, const QString& name);
    /// The same, for the phone's share sheet: another app, a person, the phone's files
    Q_INVOKABLE void saveAndShare(const QString& id, const QString& name);
    /// Asks the core for the name and size behind @p id (a finished job of another network, its
    /// row has the job's name): identified / failed
    Q_INVOKABLE void identify(const QString& id);
    /// The ed3k link of a file, else its ed2k link: linkReady / failed. @p id: 32 or 64 hex
    Q_INVOKABLE void fetchLink(const QString& id, const QString& name, double size);
    /// To the clipboard, tells so (notice)
    Q_INVOKABLE void copyLink(const QString& link);
    /// Text to the phone's share sheet
    Q_INVOKABLE void shareText(const QString& text);
    /// The same for a file on the phone (a room's file)
    Q_INVOKABLE void openLocal(const QUrl& file, const QString& name);
    Q_INVOKABLE void cancel();

    [[nodiscard]] bool isBusy() const { return m_busy; }
    [[nodiscard]] double progress() const { return m_progress; }

signals:
    void busyChanged();
    void progressChanged();
    void textReady(const QString& name, const QString& text, bool truncated);
    void pictureReady(const QString& id, const QUrl& url);
    void opened(const QString& path);
    void identified(const QString& id, const QString& name, double size);
    void linkReady(const QString& id, const QString& link);
    void failed(const QString& text);
    void notice(const QString& text);

private:
    /// Where a copy for another app goes
    [[nodiscard]] static QString copyPath(const QString& name);
    void handOver(const QString& path);
    /// StatStream; failed instead of @p done
    void stat(const QString& id, std::function<void(const QString& name, qint64 size)> done);
    /// @p id as a copy on the phone, then @p done
    void fetch(const QString& id, const QString& name, std::function<void(const QString& path)> done);
    /// Copies handed over long ago go
    static void clearOldCopies();
    /// Reads [offset, size) chunk by chunk into @p sink; done(ok) at the end
    void readAll(const QString& id, qint64 limit, std::function<bool(const QByteArray&)> sink,
                 std::function<void(bool ok, qint64 size)> done);
    void setBusy(bool on);
    void setProgress(double p);

    CoreClient* m_client = nullptr;
    bool m_busy = false;
    double m_progress = 0;
    int m_job = 0;
};

} // namespace qdonkey
