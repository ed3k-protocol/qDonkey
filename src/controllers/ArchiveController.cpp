#include "controllers/ArchiveController.h"

#include "core/CoreClient.h"

#include "IpcProtocol.h"

#include <QCborMap>
#include <QFileInfo>
#include <QPointer>

#include <algorithm>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr int kPollMs = 3000;
/// shown at most
constexpr qsizetype kMaxShown = 2000;

/// ArchiveListing::Status of the core
enum class Status { Unknown, Scanned, Incomplete, HeadersEncrypted, InsufficientData, NoContents };

} // namespace

ArchiveController::ArchiveController(CoreClient* client, QObject* parent)
    : PollingController(client, kPollMs, parent)
    , m_files(new RowModel(QStringLiteral("key"),
                           {QStringLiteral("key"), QStringLiteral("name"), QStringLiteral("directory"),
                            QStringLiteral("size"), QStringLiteral("here")},
                           this))
{
}

bool ArchiveController::isArchive(const QString& fileName)
{
    static const QStringList known{
        QStringLiteral("zip"), QStringLiteral("rar"), QStringLiteral("7z"), QStringLiteral("ace"),
        QStringLiteral("iso"), QStringLiteral("tar"), QStringLiteral("gz"), QStringLiteral("tgz"),
        QStringLiteral("bz2"), QStringLiteral("xz"), QStringLiteral("cbz"), QStringLiteral("cbr"),
        QStringLiteral("jar"), QStringLiteral("lzh"), QStringLiteral("cab"), QStringLiteral("img")};
    return known.contains(QFileInfo(fileName).suffix().toLower());
}

void ArchiveController::show(const QString& id, const QString& fileName)
{
    ++m_generation;
    m_id = id;
    m_name = fileName;
    m_status.clear();
    m_format.clear();
    m_fileCount = 0;
    m_busy = false;
    m_done = false;
    m_files->clear();
    m_files->setLoaded(false);
    emit changed();
    if (isActive())
        refresh();
}

void ArchiveController::apply(const QCborMap& reply)
{
    const QCborMap listing = reply.value(QStringLiteral("listing")).toMap();
    const auto status = static_cast<Status>(listing.value(QStringLiteral("status")).toInteger());
    const bool waiting = reply.value(QStringLiteral("waiting")).toBool();
    m_format = listing.value(QStringLiteral("typeName")).toString();
    m_fileCount = static_cast<int>(listing.value(QStringLiteral("fileCount")).toInteger());
    m_done = status == Status::Scanned || status == Status::HeadersEncrypted || !waiting;
    const QCborArray rows = listing.value(QStringLiteral("rows")).toArray();
    switch (status) {
    case Status::Unknown:          m_status.clear(); break;
    case Status::Scanned:          m_status = tr("Complete list"); break;
    case Status::Incomplete:       m_status = tr("The list may be incomplete"); break;
    case Status::HeadersEncrypted: m_status = tr("The file names are encrypted"); break;
    case Status::InsufficientData: m_status = tr("Not enough of the file is here yet"); break;
    case Status::NoContents:       m_status = tr("No table of contents found"); break;
    }
    if (!m_done && rows.isEmpty())
        m_status = tr("Fetching the table of contents...");
    QCborArray out;
    for (const QCborValue& v : rows) {
        if (out.size() >= kMaxShown)
            break;
        const QCborArray r = v.toArray();   // name, directory, size, crc, attributes, time, comment, complete
        out.append(QCborMap{{QStringLiteral("key"), QString::number(out.size())},
                            {QStringLiteral("name"), r.at(0)},
                            {QStringLiteral("directory"), r.at(1)},
                            {QStringLiteral("size"), r.at(2)},
                            {QStringLiteral("here"), r.at(7)}});
    }
    m_files->setRows(out);
    m_files->setLoaded(m_done || !out.isEmpty());
    emit changed();
}

// ---------------------------------------------------------------------------
// Protected
// ---------------------------------------------------------------------------

void ArchiveController::reload()
{
    if (m_id.isEmpty() || m_busy || m_done)
        return;
    m_busy = true;
    emit changed();
    IpcMessage msg(IpcMsgType::GetArchiveListing);
    msg.append(m_id.size() == 64 ? QStringLiteral("ed3k") : QStringLiteral("ed2k"));
    msg.append(m_id);
    msg.append(qint64(0));
    msg.append(true);
    msg.append(true);
    client()->request(std::move(msg), [self = QPointer(this), gen = m_generation](const IpcMessage& r) {
        if (!self || gen != self->m_generation)
            return;
        self->m_busy = false;
        if (CoreClient::ok(r)) {
            self->apply(CoreClient::data(r).toMap());
            return;
        }
        if (r.isValid()) {   // dropped link: asked again after the reconnect
            self->m_done = true;
            self->m_files->setLoaded(true);
            self->m_status = tr("The file is not available yet");
        }
        emit self->changed();
    });
}

} // namespace qdonkey
