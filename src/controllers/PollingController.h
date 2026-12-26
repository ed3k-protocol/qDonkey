#pragma once

/// @file PollingController.h
/// @brief Base of the page controllers: reloads on (re)connect, polls while its page is shown
///        (`active`), hands pushes to onPush(), reports failures as `error`.

#include "IpcMessage.h"

#include <QList>
#include <QObject>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>

namespace qdonkey {

class CoreClient;
class RowModel;

class PollingController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("base class")
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    /// @p pollMs 0 = no polling, pushes only
    PollingController(CoreClient* client, int pollMs, QObject* parent = nullptr);

    [[nodiscard]] bool isActive() const { return m_active; }
    void setActive(bool on);
    [[nodiscard]] QString error() const { return m_error; }

    /// Load now (pull to refresh)
    Q_INVOKABLE void refresh();

signals:
    void activeChanged();
    void errorChanged();

protected:
    /// Ask the core for this page's data
    virtual void reload() = 0;
    /// A push the base did not consume
    virtual void onPush(const eMule::Ipc::IpcMessage& msg);
    /// Disconnected: drop what is shown, or keep it greyed (default: keep)
    virtual void onDisconnected() {}

    /// Sends @p msg; on failure sets `error` and skips @p onOk. @p onAnswered: after either,
    /// not when the link dropped
    void call(eMule::Ipc::IpcMessage msg, std::function<void(const QCborValue&)> onOk = nullptr,
              std::function<void()> onAnswered = nullptr);
    /// Lists that count as not loaded again once the link is down
    void unloadOnDisconnect(const QList<RowModel*>& lists) { m_lists = lists; }
    void setError(const QString& text);
    [[nodiscard]] CoreClient* client() const { return m_client; }

private:
    void onStateChanged();

    CoreClient* m_client = nullptr;
    QTimer m_timer;
    QList<RowModel*> m_lists;
    bool m_active = false;
    QString m_error;
};

} // namespace qdonkey
