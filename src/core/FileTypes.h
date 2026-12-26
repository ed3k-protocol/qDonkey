#pragma once

/// @file FileTypes.h
/// @brief The type filter of Transfers, Search and Shared (QML singleton "FileTypes"): the
///        desktop search's types, video and audio first. Keys are the core's type strings.

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace qdonkey {

class FileTypes : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    /// [{key, text}] in the order shown; key "" = all
    Q_PROPERTY(QVariantList choices READ choices CONSTANT)

public:
    using QObject::QObject;

    [[nodiscard]] static QVariantList choices();
    /// Is a file of @p name one of type @p key? @p coreType: the core's own word on it ("Video",
    /// "Pro", ...; "Pro" holds archives and CD images too), empty: the name decides.
    [[nodiscard]] static bool matches(const QString& key, const QString& name, const QString& coreType = {});

    /// How the app shows a file: "video", "audio", "image", "text" or "other" (not at all)
    [[nodiscard]] static QString viewer(const QString& fileName);
    /// Text in the encoding its byte order mark names, UTF-8 or else Latin-1 (.nfo, old .txt)
    [[nodiscard]] static QString decodeText(const QByteArray& bytes);
};

} // namespace qdonkey
