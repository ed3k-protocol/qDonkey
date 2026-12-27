#pragma once

/// @file WebUiController.h
/// @brief The core's web interface in the phone's browser: port, addresses and a one-time sign-in
///        over IPC (GetWebAccess), then a check which address answers from this network.

#include "core/QmlInstance.h"

#include <QByteArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

class QNetworkReply;

namespace qdonkey {

class CoreClient;

class WebUiController : public QObject, public QmlInstance<WebUiController> {
    Q_OBJECT
    QML_NAMED_ELEMENT(WebUi)
    QML_SINGLETON
    /// open() runs: the page shows a spinner
    Q_PROPERTY(bool checking READ checking NOTIFY checkingChanged)

public:
    explicit WebUiController(CoreClient* client, QObject* parent = nullptr);

    [[nodiscard]] bool checking() const { return m_timeout.isActive(); }

    /// Asks the core, tries its addresses for up to 5 s: ready(), or failed() with what to do
    Q_INVOKABLE void open();
    void cancel();

    /// Hosts for a URL ("[v6]"), the address the app uses for the core first, no doubles
    [[nodiscard]] static QStringList hosts(const QString& coreHost, const QStringList& told);
    /// What the web interface of the core whose ticket has @p secret answers to @p nonce
    [[nodiscard]] static QByteArray proof(const QByteArray& secret, const QByteArray& nonce);

signals:
    void checkingChanged();
    /// Reachable: open this in the browser (signs in once)
    void ready(const QUrl& url);
    void failed(const QString& text);

private:
    void tryHosts(const QStringList& hosts);
    void onAnswer(QNetworkReply* reply, const QString& base);
    /// Ends the check: replies dropped, spinner off
    void finish();
    void fail(const QString& text);

    CoreClient* m_client = nullptr;
    QNetworkAccessManager m_net;
    QTimer m_timeout;
    QList<QNetworkReply*> m_replies;
    int m_run = 0;       ///< answers to an earlier open() are dropped
    int m_port = 0;      ///< 0: the core has not answered
    bool m_https = false;
    bool m_localOnly = false;   ///< the web interface listens on the core's computer only
    QByteArray m_id;
    QByteArray m_secret;
    QByteArray m_nonce;
};

} // namespace qdonkey
