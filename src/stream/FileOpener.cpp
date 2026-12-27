#include "stream/FileOpener.h"

#include "platform/Platform.h"
#include "stream/Picture.h"

#include "core/CoreClient.h"
#include "core/FileTypes.h"
#include "core/Format.h"
#include "core/Log.h"

#include "IpcProtocol.h"

#include <QCborArray>
#include <QCborMap>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPointer>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>

#include <memory>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr qint64 kTextMax = 2 * 1024 * 1024;
constexpr qint64 kPictureMax = 200 * 1024 * 1024;   ///< held in memory as a whole
constexpr qint64 kChunk = 1024 * 1024;
/// a part not downloaded yet: this many empty answers, then give up
constexpr int kMaxWaits = 8;
/// the other app has read its copy by then
constexpr qint64 kCopyKeptSecs = 24 * 3600;
/// stays free on the phone
constexpr qint64 kSpareBytes = 200 * 1024 * 1024;

QString copyDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/open");
}

/// a remote name as a local file name on any OS: no path, none of Windows' reserved characters
/// or device names, no trailing dot or space (Windows drops them)
QString localFileName(const QString& name)
{
    QString out = name;
    for (QChar& c : out)
        if (c.unicode() < 0x20 || QStringView(u"<>:\"/\\|?*").contains(c))
            c = u'_';
    while (out.endsWith(u'.') || out.endsWith(u' '))
        out.chop(1);
    static const QRegularExpression device(QStringLiteral("^(con|prn|aux|nul|com[0-9]|lpt[0-9])(\\.|$)"),
                                           QRegularExpression::CaseInsensitiveOption);
    if (device.match(out).hasMatch())
        out.prepend(u'_');
    return out;
}

} // namespace

FileOpener::FileOpener(CoreClient* client, QObject* parent)
    : QObject(parent)
    , m_client(client)
{
    clearOldCopies();
}

QString FileOpener::kind(const QString& fileName)
{
    return FileTypes::viewer(fileName);
}

void FileOpener::loadText(const QString& id, const QString& name)
{
    auto buffer = std::make_shared<QByteArray>();
    readAll(id, kTextMax,
            [buffer](const QByteArray& chunk) {
                buffer->append(chunk);
                return true;
            },
            [this, buffer, name](bool ok, qint64 size) {
                if (!ok)
                    return;
                emit textReady(name, FileTypes::decodeText(*buffer), size > buffer->size());
            });
}

void FileOpener::loadPicture(const QString& id)
{
    auto buffer = std::make_shared<QByteArray>();
    readAll(id, kPictureMax,
            [buffer](const QByteArray& chunk) {
                buffer->append(chunk);
                return true;
            },
            [this, buffer, id](bool ok, qint64 size) {
                if (!ok)
                    return;
                if (size > buffer->size()) {
                    emit failed(tr("This picture is too large to show here"));
                    return;
                }
                emit pictureReady(id, QUrl(QStringLiteral("image://picture/mem/") + keepPicture(*buffer)));
            });
}

QUrl FileOpener::pictureUrl(const QUrl& file)
{
    if (!file.isLocalFile())
        return file;
    return QUrl(QStringLiteral("image://picture/file/")
                + QString::fromLatin1(QUrl::toPercentEncoding(file.toLocalFile())));
}

void FileOpener::saveAndOpen(const QString& id, const QString& name)
{
    fetch(id, name, [this](const QString& path) { handOver(path); });
}

void FileOpener::saveAndShare(const QString& id, const QString& name)
{
    const auto share = [this, id](const QString& fileName) {
        fetch(id, fileName, [this](const QString& path) {
            if (!platform::shareFile(path))
                emit failed(tr("This file cannot be shared from here"));
        });
    };
    if (id.contains(u'|'))   // the job's name is not its file's
        stat(id, [share](const QString& fileName, qint64) { share(fileName); });
    else
        share(name);
}

void FileOpener::identify(const QString& id)
{
    stat(id, [this, id](const QString& name, qint64 size) { emit identified(id, name, double(size)); });
}

void FileOpener::fetchLink(const QString& id, const QString& name, double size)
{
    const auto fail = [self = QPointer(this)] {
        if (self)
            emit self->failed(tr("There is no link for this file yet"));
    };
    IpcMessage msg(IpcMsgType::GetEd3kFileLinks);
    msg.append(QCborArray{QCborMap{{QStringLiteral("h"), id}, {QStringLiteral("n"), name}, {QStringLiteral("s"), qint64(size)}}});
    m_client->request(std::move(msg), [self = QPointer(this), id, fail](const IpcMessage& r) {
        if (!self || !r.isValid())
            return;
        const QString link = CoreClient::ok(r) ? CoreClient::data(r).toMap().value(QStringLiteral("links")).toArray().at(0).toString() : QString();
        if (!link.isEmpty()) {
            emit self->linkReady(id, link);
            return;
        }
        if (id.size() != 32) {
            fail();
            return;
        }
        // not hashed for ed3k (yet)
        IpcMessage old(IpcMsgType::GetEd2kLink);
        old.append(QCborArray{id});
        old.append(false);
        old.append(false);
        old.append(false);
        self->m_client->request(std::move(old), [self, id, fail](const IpcMessage& r2) {
            if (!self || !r2.isValid())
                return;
            const QString ed2k = CoreClient::ok(r2) ? CoreClient::data(r2).toArray().at(0).toArray().at(0).toString() : QString();
            if (ed2k.isEmpty())
                fail();
            else
                emit self->linkReady(id, ed2k);
        });
    });
}

void FileOpener::copyLink(const QString& link)
{
    if (QClipboard* clip = QGuiApplication::clipboard()) {
        clip->setText(link);
        emit notice(tr("Link copied"));
    }
}

void FileOpener::shareText(const QString& text)
{
    if (!platform::shareText(text))
        emit failed(tr("This cannot be shared from here"));
}

void FileOpener::openLocal(const QUrl& file, const QString& name)
{
    // the cache names it by its hash: a copy with its own name
    const QString path = copyPath(name);
    QFile::remove(path);
    if (!QFile::copy(file.toLocalFile(), path)) {
        emit failed(tr("Cannot write %1").arg(path));
        return;
    }
    handOver(path);
}

void FileOpener::cancel()
{
    ++m_job;
    setBusy(false);
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

QString FileOpener::copyPath(const QString& name)
{
    const QString dir = copyDir();
    QDir().mkpath(dir);
    const QString safe = localFileName(name);
    return QDir(dir).filePath(safe.isEmpty() ? QStringLiteral("file") : safe);
}

void FileOpener::handOver(const QString& path)
{
    // iOS: share sheet (Open in, Save to Files); Android: openUrl via the FileProvider in the
    // manifest (qtprovider)
    if (!platform::openFile(path))
        emit failed(tr("No app on this device opens this file type"));
    else
        emit opened(path);
}

void FileOpener::stat(const QString& id, std::function<void(const QString& name, qint64 size)> done)
{
    IpcMessage msg(IpcMsgType::StatStream);
    msg.append(id);
    m_client->request(std::move(msg), [self = QPointer(this), done = std::move(done)](const IpcMessage& r) {
        if (!self || !r.isValid())
            return;
        if (!CoreClient::ok(r)) {
            emit self->failed(CoreClient::errorText(r));
            return;
        }
        const QCborMap m = CoreClient::data(r).toMap();
        done(m.value(QStringLiteral("name")).toString(), m.value(QStringLiteral("size")).toInteger());
    });
}

void FileOpener::fetch(const QString& id, const QString& name, std::function<void(const QString& path)> done)
{
    const QString path = copyPath(name.isEmpty() ? id : name);
    auto file = std::make_shared<QFile>(path);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit failed(tr("Cannot write %1").arg(path));
        return;
    }
    readAll(id, -1,
            [file](const QByteArray& chunk) { return file->write(chunk) == chunk.size(); },
            [file, path, done = std::move(done)](bool ok, qint64) {
                file->close();
                if (ok)
                    done(path);
                else
                    QFile::remove(path);
            });
}

void FileOpener::clearOldCopies()
{
    const QDateTime old = QDateTime::currentDateTime().addSecs(-kCopyKeptSecs);
    for (const QFileInfo& fi : QDir(copyDir()).entryInfoList(QDir::Files))
        if (fi.lastModified() < old)
            QFile::remove(fi.filePath());
}

void FileOpener::readAll(const QString& id, qint64 limit, std::function<bool(const QByteArray&)> sink,
                         std::function<void(bool ok, qint64 size)> done)
{
    const int job = ++m_job;
    setBusy(true);
    setProgress(0);

    struct State {
        QString id;
        qint64 limit = -1;
        qint64 offset = 0;
        qint64 size = -1;
        int waits = 0;
        std::function<bool(const QByteArray&)> sink;
        std::function<void(bool, qint64)> done;
    };
    auto st = std::make_shared<State>(State{id, limit, 0, -1, 0, std::move(sink), std::move(done)});
    auto step = std::make_shared<std::function<void()>>();
    *step = [self = QPointer(this), st, job, weak = std::weak_ptr(step)] {
        if (!self || job != self->m_job)
            return;
        qint64 want = kChunk;
        if (st->limit >= 0)
            want = std::min(want, st->limit - st->offset);
        IpcMessage msg(IpcMsgType::ReadStream);
        msg.append(st->id);
        msg.append(st->offset);
        msg.append(want);
        self->m_client->request(std::move(msg), [self, st, job, step = weak.lock()](const IpcMessage& r) {
            if (!self || job != self->m_job || !step)
                return;
            if (!CoreClient::ok(r)) {
                self->setBusy(false);
                emit self->failed(CoreClient::errorText(r));
                st->done(false, st->size);
                return;
            }
            const QCborMap m = CoreClient::data(r).toMap();
            st->size = m.value(QStringLiteral("size")).toInteger();
            // a whole copy: not one the phone has no room for
            if (st->offset == 0 && st->limit < 0
                && QStorageInfo(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).bytesAvailable() < st->size + kSpareBytes) {
                self->setBusy(false);
                emit self->failed(tr("Not enough free space on this phone (%1 needed)").arg(Format::size(double(st->size))));
                st->done(false, st->size);
                return;
            }
            const QByteArray data = m.value(QStringLiteral("data")).toByteArray();
            if (data.isEmpty() && st->offset < st->size) {
                if (++st->waits > kMaxWaits) {
                    self->setBusy(false);
                    emit self->failed(tr("That part of the file is not downloaded yet"));
                    st->done(false, st->size);
                    return;
                }
                (*step)();
                return;
            }
            st->waits = 0;
            if (!data.isEmpty() && !st->sink(data)) {
                self->setBusy(false);
                emit self->failed(tr("Cannot store the file"));
                st->done(false, st->size);
                return;
            }
            st->offset += data.size();
            if (st->size > 0)
                self->setProgress(double(st->offset) / double(st->size));
            const bool atLimit = st->limit >= 0 && st->offset >= st->limit;
            if (data.isEmpty() || st->offset >= st->size || atLimit) {
                self->setBusy(false);
                st->done(true, st->size);
                return;
            }
            (*step)();
        });
    };
    // each request callback holds the step: the chain lives exactly as long as it runs
    (*step)();
}

void FileOpener::setBusy(bool on)
{
    if (on == m_busy)
        return;
    m_busy = on;
    emit busyChanged();
}

void FileOpener::setProgress(double p)
{
    m_progress = p;
    emit progressChanged();
}

} // namespace qdonkey
