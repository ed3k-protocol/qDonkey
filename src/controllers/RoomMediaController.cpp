#include "controllers/RoomMediaController.h"

#include "core/CoreClient.h"
#include "core/Log.h"

#include "IpcProtocol.h"

#include <QCborMap>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QPointer>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QUuid>

#include <algorithm>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr qsizetype kPart = 4 << 20;           ///< PostEd3kRoomMedia / GetEd3kRoomMedia part
constexpr qint64 kMaxFile = 16 << 20;          ///< room.md §2.6 cap
constexpr qint64 kCacheCap = 200LL << 20;
constexpr qsizetype kMaxText = 2 << 20;

QString suffixFor(const QString& type)
{
    if (type.startsWith(u"image/"))
        return type.mid(6).replace(QStringLiteral("jpeg"), QStringLiteral("jpg"));
    if (type.startsWith(u"video/"))
        return type.mid(6);
    if (type.contains(u"bittorrent"))
        return QStringLiteral("torrent");
    if (type.contains(u"nzb"))
        return QStringLiteral("nzb");
    return QStringLiteral("bin");
}

} // namespace

RoomMediaController::RoomMediaController(CoreClient* client, QObject* parent)
    : QObject(parent)
    , m_client(client)
{
    // what an earlier run left in the cache
    QDirIterator it(cacheDir(), QDir::Files);
    while (it.hasNext()) {
        const QFileInfo fi(it.next());
        m_files.insert(fi.completeBaseName(), fi.absoluteFilePath());
    }
}

QString RoomMediaController::kind(const QString& type, const QString& name)
{
    const QString lower = name.toLower();
    if (type.startsWith(u"image/"))
        return QStringLiteral("image");
    if (type.startsWith(u"video/"))
        return QStringLiteral("video");
    if (lower.endsWith(u".nzb") || type.contains(u"nzb"))
        return QStringLiteral("nzb");
    if (lower.endsWith(u".torrent") || type.contains(u"bittorrent"))
        return QStringLiteral("torrent");
    if (lower.endsWith(u".dlc"))
        return QStringLiteral("dlc");
    if (lower.endsWith(u".txt") || type.startsWith(u"text/"))
        return QStringLiteral("text");
    return QStringLiteral("file");
}

QString RoomMediaController::url(const QString& root) const
{
    const QString path = m_files.value(root);
    return path.isEmpty() || !QFileInfo::exists(path) ? QString() : QUrl::fromLocalFile(path).toString();
}

void RoomMediaController::load(const QString& root, const QString& type)
{
    if (root.isEmpty() || m_loading.contains(root))
        return;
    if (!url(root).isEmpty()) {   // cached by an earlier run: views re-read url()
        QMetaObject::invokeMethod(this, [this, root] { emit loaded(root); }, Qt::QueuedConnection);
        return;
    }
    m_loading.insert(root);
    logInfo(QStringLiteral("Room file %1: loading from the core").arg(root.left(12)));
    loadPart(root, type, 0, {});
}

void RoomMediaController::fetch(const QString& room, const QString& root)
{
    IpcMessage msg(IpcMsgType::FetchEd3kRoomMedia);
    msg.append(room);
    msg.append(root);
    m_client->request(std::move(msg), [self = QPointer(this)](const IpcMessage& r) {
        if (self && !CoreClient::ok(r) && r.isValid())
            emit self->failed(CoreClient::errorText(r));
    });   // the state comes back as PushEd3kRoomMedia
}

QString RoomMediaController::text(const QString& root) const
{
    QFile f(m_files.value(root));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray bytes = f.read(kMaxText);
    QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    QString t = utf8.decode(bytes);
    if (utf8.hasError())
        t = QString::fromLatin1(bytes);
    return t;
}

void RoomMediaController::addToCore(const QString& root, const QString& name)
{
    QFile f(m_files.value(root));
    if (!f.open(QIODevice::ReadOnly)) {
        emit failed(tr("The file is not loaded yet"));
        return;
    }
    const QByteArray data = f.readAll();
    const QString k = kind(QString(), name);
    IpcMessage msg(IpcMsgType::Ping);
    if (k == u"nzb") {
        msg = IpcMessage(IpcMsgType::AddNzb);
        msg.append(QCborValue(data));
        msg.append(name);
        msg.append(false);
    } else if (k == u"torrent") {
        msg = IpcMessage(IpcMsgType::AddTorrentFile);
        msg.append(QCborValue(data));
        msg.append(QString());   // the core's BitTorrent folder
        msg.append(false);
    } else if (k == u"dlc") {
        msg = IpcMessage(IpcMsgType::OpenHosterContainer);
        msg.append(name);
        msg.append(QCborValue(data));
    } else {
        return;
    }
    m_client->request(std::move(msg), [self = QPointer(this), name, k](const IpcMessage& r) {
        if (!self)
            return;
        // AddTorrentFile answers {outcome, id, message}: 0 added, 1 duplicate
        const QCborMap m = CoreClient::data(r).toMap();
        if (!CoreClient::ok(r) || (k == u"torrent" && m.value(QStringLiteral("outcome")).toInteger() > 1)) {
            const QString why = m.value(QStringLiteral("message")).toString();
            emit self->failed(!why.isEmpty() ? why : r.isValid() ? CoreClient::errorText(r) : tr("The link to the core dropped"));
            return;
        }
        emit self->added(k == u"dlc" ? tr("%1: the links go to the core's hoster downloads").arg(name)
                                     : tr("%1 added to the core's downloads").arg(name));
    });
}

void RoomMediaController::send(const QString& room, const QUrl& file, const QString& text, const QString& replyTo,
                               qint64 mediaMax, bool filesAllowed)
{
    if (m_sending)
        return;
    // Android: content:// URLs open as they are; elsewhere a local path
    QFile f(file.isLocalFile() ? file.toLocalFile() : file.toString());
    if (!f.open(QIODevice::ReadOnly)) {
        emit failed(tr("Cannot read this file"));
        return;
    }
    const qint64 limit = std::min(mediaMax > 0 ? mediaMax : 0, kMaxFile);
    if (limit <= 0) {
        emit failed(tr("This room takes no files"));
        return;
    }
    if (f.size() > limit) {
        emit failed(tr("Too large for this room: at most %1 MiB").arg(double(limit) / (1 << 20), 0, 'f', 1));
        return;
    }
    QByteArray data = f.readAll();
    // Android content:// URLs: Qt's content file engine gives the display name
    QString name = QFileInfo(file.isLocalFile() ? file.toLocalFile() : file.toString()).fileName();
    if (name.isEmpty())
        name = QStringLiteral("file");
    // a picture's size goes with the post (the bubble keeps its place while loading)
    int w = 0;
    int h = 0;
    f.seek(0);
    if (const QSize sz = QImageReader(&f).size(); sz.isValid()) {
        w = sz.width();
        h = sz.height();
    }
    // the core sniffs the bytes; anything but a picture or a video needs the room's `files`
    static const QStringList videoExt = {QStringLiteral(".mp4"), QStringLiteral(".webm"), QStringLiteral(".mov"),
                                         QStringLiteral(".m4v")};
    const bool video = std::ranges::any_of(videoExt, [&](const QString& e) { return name.endsWith(e, Qt::CaseInsensitive); });
    if (w == 0 && !video && !filesAllowed) {
        emit failed(tr("This room takes pictures and videos only"));
        return;
    }
    setSending(true, 0);
    sendPart(room, QUuid::createUuid().toString(QUuid::WithoutBraces), std::move(data), 0, text, replyTo, name, w, h);
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void RoomMediaController::loadPart(const QString& root, const QString& type, qint64 offset, QByteArray data)
{
    IpcMessage msg(IpcMsgType::GetEd3kRoomMedia);
    msg.append(root);
    msg.append(offset);
    m_client->request(std::move(msg), [self = QPointer(this), root, type, data = std::move(data)](const IpcMessage& r) mutable {
        if (!self)
            return;
        if (!CoreClient::ok(r)) {
            logWarning(QStringLiteral("Room file %1: %2").arg(root.left(12), r.isValid() ? CoreClient::errorText(r) : QStringLiteral("link dropped")));
            self->m_loading.remove(root);
            emit self->failed(r.isValid() ? CoreClient::errorText(r) : tr("The link to the core dropped"));
            emit self->loaded(root);
            return;
        }
        const QCborMap m = CoreClient::data(r).toMap();
        data += m.value(QStringLiteral("data")).toByteArray();
        const qint64 size = m.value(QStringLiteral("size")).toInteger();
        const QString sniffed = m.value(QStringLiteral("type")).toString();
        if (data.size() < size && m.value(QStringLiteral("data")).toByteArray().size() > 0) {
            self->loadPart(root, type, data.size(), std::move(data));
            return;
        }
        self->m_loading.remove(root);
        QDir().mkpath(self->cacheDir());
        const QString path = self->cachePath(root) + u'.' + suffixFor(sniffed.isEmpty() ? type : sniffed);
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) {
            emit self->failed(tr("Cannot write the app cache"));
            emit self->loaded(root);
            return;
        }
        f.close();
        self->m_files.insert(root, path);
        self->trimCache();
        emit self->loaded(root);
    });
}

void RoomMediaController::sendPart(const QString& room, const QString& token, QByteArray file, qint64 offset,
                                   const QString& text, const QString& replyTo, const QString& name, int width, int height)
{
    const qint64 total = file.size();
    IpcMessage msg(IpcMsgType::PostEd3kRoomMedia);
    msg.append(room);
    msg.append(token);
    msg.append(offset);
    msg.append(total);
    msg.append(QCborValue(file.mid(offset, kPart)));
    msg.append(text.trimmed());
    msg.append(replyTo);
    msg.append(name);
    msg.append(qint64(width));
    msg.append(qint64(height));
    const qint64 next = std::min<qint64>(offset + kPart, total);
    m_client->request(std::move(msg), [=, this, self = QPointer(this), file = std::move(file)](const IpcMessage& r) mutable {
        if (!self)
            return;
        if (!CoreClient::ok(r)) {
            setSending(false);
            emit failed(r.isValid() ? CoreClient::errorText(r) : tr("The link to the core dropped"));
            return;
        }
        if (next < total) {
            setSending(true, double(next) / double(total));
            sendPart(room, token, std::move(file), next, text, replyTo, name, width, height);
            return;
        }
        setSending(false);
        emit sent();   // the post comes back as PushEd3kRoomPost
    });
}

void RoomMediaController::setSending(bool on, double progress)
{
    m_sending = on;
    m_sendProgress = progress;
    emit sendingChanged();
}

QString RoomMediaController::cacheDir() const
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/roommedia");
}

QString RoomMediaController::cachePath(const QString& root) const
{
    return cacheDir() + u'/' + root;
}

void RoomMediaController::trimCache() const
{
    QFileInfoList files = QDir(cacheDir()).entryInfoList(QDir::Files, QDir::Time);   // newest first
    qint64 total = 0;
    for (const QFileInfo& fi : files) {
        total += fi.size();
        if (total > kCacheCap)
            QFile::remove(fi.absoluteFilePath());
    }
}

} // namespace qdonkey
