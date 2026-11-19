#pragma once

/// @file RoomMediaController.h
/// @brief Files in ed3k room posts (room.md §2.6; core: Ed3kRoomMedia, IPC 1250-1253, push
///        1166). The core fetches them from room neighbours and keeps a cache; this loads a
///        ready one into the app's cache (GetEd3kRoomMedia, 4 MiB parts), asks the core to
///        fetch one (a tap), posts the phone's own (PostEd3kRoomMedia) and hands download
///        lists (.nzb, .torrent, .dlc) to the core. QML singleton "RoomMedia".

#include "core/QmlInstance.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

namespace qdonkey {

class CoreClient;

class RoomMediaController : public QObject, public QmlInstance<RoomMediaController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(RoomMedia)
    QML_SINGLETON
    Q_PROPERTY(bool sending READ sending NOTIFY sendingChanged)
    Q_PROPERTY(double sendProgress READ sendProgress NOTIFY sendingChanged)

public:
    /// Ed3kRoomMedia::State (core)
    enum State { None = 0, Fetching = 1, Ready = 2, Failed = 3, Click = 4, Ignored = 5 };
    Q_ENUM(State)

    explicit RoomMediaController(CoreClient* client, QObject* parent = nullptr);

    /// "image", "video", "text", "nzb", "torrent", "dlc" or "file", from the post's claimed
    /// type and name (the core checked the bytes before it marked the file ready)
    Q_INVOKABLE static QString kind(const QString& type, const QString& name);
    /// file:// URL of @p root in the app cache, "" while not loaded
    Q_INVOKABLE QString url(const QString& root) const;
    Q_INVOKABLE bool isLoading(const QString& root) const { return m_loading.contains(root); }
    /// Copies a ready file from the core into the app cache: loaded / failed
    Q_INVOKABLE void load(const QString& root, const QString& type);
    /// A tap on a file the core has not fetched: fetch now, whatever its hourly limit says
    Q_INVOKABLE void fetch(const QString& room, const QString& root);
    /// Text of a loaded file (UTF-8, else Latin-1), at most 2 MiB
    Q_INVOKABLE QString text(const QString& root) const;
    /// A loaded .nzb / .torrent / .dlc into the core's downloads: added / failed
    Q_INVOKABLE void addToCore(const QString& root, const QString& name);
    /// Posts @p file (a picked file or photo) with @p text: sent / failed
    Q_INVOKABLE void send(const QString& room, const QUrl& file, const QString& text, const QString& replyTo,
                          qint64 mediaMax, bool filesAllowed);

    [[nodiscard]] bool sending() const { return m_sending; }
    [[nodiscard]] double sendProgress() const { return m_sendProgress; }

signals:
    /// @p root is in the cache (or loading ended): views re-read url()
    void loaded(const QString& root);
    void failed(const QString& text);
    void added(const QString& text);
    void sent();
    void sendingChanged();

private:
    void loadPart(const QString& root, const QString& type, qint64 offset, QByteArray data);
    void sendPart(const QString& room, const QString& token, QByteArray file, qint64 offset, const QString& text,
                  const QString& replyTo, const QString& name, int width, int height);
    void setSending(bool on, double progress = 0);
    [[nodiscard]] QString cacheDir() const;
    [[nodiscard]] QString cachePath(const QString& root) const;
    /// Keeps the cache under its cap, oldest first
    void trimCache() const;

    CoreClient* m_client = nullptr;
    QSet<QString> m_loading;
    QHash<QString, QString> m_files;   ///< root -> path in the cache
    bool m_sending = false;
    double m_sendProgress = 0;
};

} // namespace qdonkey
