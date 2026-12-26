#include "stream/FileOpener.h"

#include "platform/Platform.h"
#include "stream/Picture.h"

#include "core/CoreClient.h"
#include "core/FileTypes.h"
#include "core/Log.h"

#include "IpcProtocol.h"

#include <QCborMap>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QRegularExpression>
#include <QStandardPaths>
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
    const QString path = copyPath(name.isEmpty() ? id : name);
    auto file = std::make_shared<QFile>(path);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit failed(tr("Cannot write %1").arg(path));
        return;
    }
    readAll(id, -1,
            [file](const QByteArray& chunk) { return file->write(chunk) == chunk.size(); },
            [this, file, path](bool ok, qint64) {
                file->close();
                if (ok)
                    handOver(path);
                else
                    QFile::remove(path);
            });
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
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/open");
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
