#pragma once

/// @file DownloadAdder.h
/// @brief Links and download list files to the core: which request a link or file needs, and what
///        to tell of the answer. For the Transfers page's + and files in room posts.
///        ed3k:file (AddEd3kDownloadLink 1142), ed2k:// (DownloadSearchFile 155), magnets
///        (AddMagnet 802), .torrent (801), .nzb (724), .dlc (OpenHosterContainer 1109 with `add`).

#include "IpcMessage.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

namespace qdonkey {

class CoreClient;

class DownloadAdder {
    Q_DECLARE_TR_FUNCTIONS(qdonkey::DownloadAdder)

public:
    /// @p text: what to show; @p otherNetwork: a BitTorrent, Usenet or hoster job
    struct Result {
        bool ok = false;
        QString text;
        bool otherNetwork = false;
        bool lost = false;   ///< no answer: not connected, or the link dropped
    };
    using Done = std::function<void(const Result&)>;

    /// Links of a pasted text, blanks or lines between them (eD2K names may hold blanks)
    [[nodiscard]] static QStringList splitLinks(const QString& text);
    /// The request for @p link, nullopt: no download link
    [[nodiscard]] static std::optional<eMule::Ipc::IpcMessage> linkRequest(const QString& link, int category);
    /// "torrent", "nzb", "dlc" by name, else by content; "" none of them
    [[nodiscard]] static QString fileKind(const QString& name, const QByteArray& data);

    /// @p done is not called once @p context is gone
    static void addLink(CoreClient* client, QObject* context, const QString& link, int category, Done done);
    static void addFile(CoreClient* client, QObject* context, const QString& name, const QByteArray& data, int category, Done done);

private:
    /// OpenHosterContainer's "code: text" in words
    [[nodiscard]] static QString containerError(const QString& error);
};

} // namespace qdonkey
