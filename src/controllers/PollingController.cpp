#include "controllers/PollingController.h"

#include "core/CoreClient.h"

#include <QPointer>

namespace qdonkey {

using eMule::Ipc::IpcMessage;

PollingController::PollingController(CoreClient* client, int pollMs, QObject* parent)
    : QObject(parent)
    , m_client(client)
{
    m_timer.setInterval(pollMs);
    connect(&m_timer, &QTimer::timeout, this, &PollingController::refresh);
    connect(client, &CoreClient::sessionStarted, this, &PollingController::refresh);
    connect(client, &CoreClient::stateChanged, this, &PollingController::onStateChanged);
    connect(client, &CoreClient::push, this, &PollingController::onPush);
}

void PollingController::setActive(bool on)
{
    if (on == m_active)
        return;
    m_active = on;
    emit activeChanged();
    onStateChanged();
    if (on)
        refresh();
}

void PollingController::refresh()
{
    if (m_client->isConnected() && !m_client->coreLoading())
        reload();
}

void PollingController::onPush(const IpcMessage&)
{
}

void PollingController::call(IpcMessage msg, std::function<void(const QCborValue&)> onOk)
{
    m_client->request(std::move(msg), [self = QPointer(this), onOk = std::move(onOk)](const IpcMessage& r) {
        if (!self)
            return;
        if (!CoreClient::ok(r)) {
            // a dropped link is shown by the connection banner, not as a page error
            if (r.isValid())
                self->setError(CoreClient::errorText(r));
            return;
        }
        self->setError({});
        if (onOk)
            onOk(CoreClient::data(r));
    });
}

void PollingController::setError(const QString& text)
{
    if (text == m_error)
        return;
    m_error = text;
    emit errorChanged();
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void PollingController::onStateChanged()
{
    const bool poll = m_active && m_client->isConnected() && m_timer.interval() > 0;
    if (poll && !m_timer.isActive())
        m_timer.start();
    else if (!poll)
        m_timer.stop();
    if (!m_client->isConnected())
        onDisconnected();
}

} // namespace qdonkey
