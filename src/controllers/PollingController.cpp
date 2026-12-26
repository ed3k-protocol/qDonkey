#include "controllers/PollingController.h"

#include "app/AppSettings.h"
#include "core/CoreClient.h"
#include "models/RowModel.h"

#include <QGuiApplication>
#include <QPointer>

namespace qdonkey {

using eMule::Ipc::IpcMessage;

PollingController::PollingController(CoreClient* client, int pollMs, QObject* parent)
    : QObject(parent)
    , m_client(client)
{
    // battery saving polls slower
    const AppSettings& settings = AppSettings::instance();
    m_timer.setInterval(settings.pollMs(pollMs));
    connect(&settings, &AppSettings::savingChanged, this,
            [this, pollMs] { m_timer.setInterval(AppSettings::instance().pollMs(pollMs)); });
    // in the background (link kept for notifications) pages are not polled: pushes only
    connect(&m_timer, &QTimer::timeout, this, [this] {
        if (QGuiApplication::applicationState() != Qt::ApplicationSuspended && m_client->heldMs() < 0)
            refresh();
    });
    connect(client, &CoreClient::resumed, this, [this] {
        if (m_active)
            refresh();
    });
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

void PollingController::call(IpcMessage msg, std::function<void(const QCborValue&)> onOk,
                             std::function<void()> onAnswered)
{
    m_client->request(std::move(msg), [self = QPointer(this), onOk = std::move(onOk),
                                        onAnswered = std::move(onAnswered)](const IpcMessage& r) {
        if (!self)
            return;
        if (!CoreClient::ok(r)) {
            // a dropped link is shown by the connection banner, not as a page error
            if (r.isValid()) {
                const QString why = CoreClient::errorText(r);
                self->setError(why.isEmpty() ? tr("The core did not do that") : why);
                if (onAnswered)
                    onAnswered();
            }
            return;
        }
        self->setError({});
        if (onOk)
            onOk(CoreClient::data(r));
        if (onAnswered)
            onAnswered();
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
    if (!m_client->isConnected()) {
        for (RowModel* list : std::as_const(m_lists))
            list->setLoaded(false);
        onDisconnected();
    }
}

} // namespace qdonkey
