#include "core/AppFront.h"

#include <QGuiApplication>

namespace qdonkey {

namespace {

/// Inactive still shows it: another window on the desktop, the control centre on iOS
bool isFront(Qt::ApplicationState s)
{
    return s == Qt::ApplicationActive || s == Qt::ApplicationInactive;
}

} // namespace

AppFront& AppFront::instance()
{
    static AppFront* f = new AppFront;   // lives as long as the app
    return *f;
}

void AppFront::force(bool front)
{
    set(front);
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

AppFront::AppFront()
{
    // without a GUI (the closed-app check process) nobody looks
    auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
    if (!app)
        return;
    m_front = isFront(QGuiApplication::applicationState());
    connect(app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState s) { set(isFront(s)); });
}

void AppFront::set(bool front)
{
    if (front == m_front)
        return;
    m_front = front;
    emit changed(front);
}

} // namespace qdonkey
