#include "controllers/SharedController.h"

#include "core/CoreClient.h"
#include "models/RowModel.h"

#include "IpcProtocol.h"

#include <QCborMap>
#include <QPointer>

#include <algorithm>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

namespace {

constexpr qint64 kPageSize = 500;
/// shown at most: a phone list of 50k files helps nobody, the filter does
constexpr int kMaxShown = 2000;

} // namespace

SharedController::SharedController(CoreClient* client, QObject* parent)
    : PollingController(client, 0, parent)
    , m_files(new RowModel(QStringLiteral("hash"),
                           {QStringLiteral("hash"), QStringLiteral("fileName"), QStringLiteral("fileSize"),
                            QStringLiteral("fileType"), QStringLiteral("ed3kOnly"), QStringLiteral("ed3kRoot"),
                            QStringLiteral("isPartFile"), QStringLiteral("completedSize"),
                            QStringLiteral("uploadDataRate"), QStringLiteral("uploadingClients"),
                            QStringLiteral("requests"), QStringLiteral("allTimeTransferred"), QStringLiteral("path")},
                           this))
{
}

void SharedController::setFilter(const QString& text)
{
    if (text == m_filter)
        return;
    m_filter = text;
    emit filterChanged();
    applyFilter();
}

// ---------------------------------------------------------------------------
// Protected
// ---------------------------------------------------------------------------

void SharedController::reload()
{
    if (m_loading)
        return;
    m_loading = true;
    ++m_generation;
    m_paging.clear();
    m_pagingOrder.clear();
    emit loadingChanged();
    loadPage({});
}

void SharedController::onPush(const IpcMessage& msg)
{
    if (msg.type() == IpcMsgType::PushSharedFileUpdate) {
        bool added = false;
        for (const QCborValue& v : msg.fieldArray(0)) {
            const QCborMap row = v.toMap();
            const QString hash = row.value(QStringLiteral("hash")).toString();
            if (!m_all.contains(hash)) {
                m_order.append(hash);
                added = true;
            }
            m_all.insert(hash, row);
        }
        if (added)
            emit loadingChanged();
        applyFilter();
    } else if (msg.type() == IpcMsgType::PushSharedFileRemoved) {
        const QString hash = msg.fieldString(0);
        m_all.remove(hash);
        m_order.removeAll(hash);
        m_files->removeKey(hash);
        emit loadingChanged();
    }
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void SharedController::loadPage(const QString& afterHash)
{
    IpcMessage msg(IpcMsgType::GetSharedFiles);
    msg.append(afterHash);
    msg.append(kPageSize);
    const int gen = m_generation;
    client()->request(std::move(msg), [self = QPointer(this), gen](const IpcMessage& r) {
        if (!self || gen != self->m_generation)
            return;
        if (!CoreClient::ok(r)) {
            self->m_loading = false;
            emit self->loadingChanged();
            if (r.isValid())
                self->setError(CoreClient::errorText(r));
            return;
        }
        const QCborMap m = CoreClient::data(r).toMap();
        QString last;
        for (const QCborValue& v : m.value(QStringLiteral("files")).toArray()) {
            const QCborMap row = v.toMap();
            last = row.value(QStringLiteral("hash")).toString();
            self->m_paging.insert(last, row);
            self->m_pagingOrder.append(last);
        }
        if (m.value(QStringLiteral("more")).toBool() && !last.isEmpty()) {
            self->loadPage(last);
            return;
        }
        self->m_all = std::exchange(self->m_paging, {});
        self->m_order = std::exchange(self->m_pagingOrder, {});
        self->m_loading = false;
        emit self->loadingChanged();
        self->applyFilter();
    });
}

void SharedController::applyFilter()
{
    const QStringList words = m_filter.split(u' ', Qt::SkipEmptyParts);
    QList<const QCborMap*> hits;
    for (const QString& hash : std::as_const(m_order)) {
        const auto it = m_all.constFind(hash);
        if (it == m_all.cend())
            continue;
        const QString name = it->value(QStringLiteral("fileName")).toString();
        const bool match = std::ranges::all_of(words, [&name](const QString& w) {
            return name.contains(w, Qt::CaseInsensitive);
        });
        if (match)
            hits.append(&*it);
        if (hits.size() >= kMaxShown)
            break;
    }
    // by name: what a person scans for
    std::ranges::sort(hits, [](const QCborMap* a, const QCborMap* b) {
        return a->value(QStringLiteral("fileName")).toString().compare(
                   b->value(QStringLiteral("fileName")).toString(), Qt::CaseInsensitive) < 0;
    });
    QCborArray rows;
    for (const QCborMap* m : hits)
        rows.append(*m);
    m_files->setRows(rows);
}

} // namespace qdonkey
