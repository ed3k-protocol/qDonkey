#pragma once

/// @file UploadDetailsController.h
/// @brief Who gets an upload: a short Client Details of the desktop (GetClientDetails 252). First
///        what the upload list knows, then the details, both kept fresh while shown. Peers of
///        other networks (BitTorrent) have the list's fields only.

#include "core/QmlInstance.h"
#include "controllers/PollingController.h"

#include <QVariantList>
#include <QVariantMap>

namespace qdonkey {

class RowModel;

class UploadDetailsController : public PollingController, public QmlInstance<UploadDetailsController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(UploadDetails)
    QML_SINGLETON
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString network READ network NOTIFY changed)
    Q_PROPERTY(QString fileName READ fileName NOTIFY changed)
    /// [{label, value}], only what is known
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    /// It left the upload list: the last state stays shown
    Q_PROPERTY(bool ended READ ended NOTIFY changed)

public:
    /// @p uploads: TransfersController's list; its rows' `info` and `key`
    UploadDetailsController(CoreClient* client, RowModel* uploads, QObject* parent = nullptr);

    [[nodiscard]] QString name() const;
    [[nodiscard]] QString network() const { return m_info.value(QStringLiteral("network")).toString(); }
    [[nodiscard]] QString fileName() const { return m_info.value(QStringLiteral("uploadFileName")).toString(); }
    [[nodiscard]] QVariantList rows() const { return rowsOf(m_info); }
    [[nodiscard]] bool ended() const { return m_ended; }

    /// The upload list's row @p key from now on
    Q_INVOKABLE void show(const QString& key);

    /// The rows for a GetUploads / GetClientDetails map
    [[nodiscard]] static QVariantList rowsOf(const QVariantMap& info);
    /// What GetClientDetails wants for a GetUploads row; empty: there are no details
    [[nodiscard]] static QString detailsKey(const QVariantMap& info);

signals:
    void changed();

protected:
    void reload() override;

private:
    void takeListRow();

    RowModel* m_uploads = nullptr;
    QString m_key;
    QVariantMap m_info;   ///< the list's fields, the details over them
    bool m_ended = false;
};

} // namespace qdonkey
