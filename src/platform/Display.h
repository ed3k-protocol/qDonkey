#pragma once

/// @file Display.h
/// @brief QML singleton "Display": keeps the screen on while something plays, puts the keyboard away.

#include "platform/Platform.h"

#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

namespace qdonkey {

class Display : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool keepOn READ keepOn WRITE setKeepOn NOTIFY keepOnChanged)

public:
    using QObject::QObject;

    [[nodiscard]] bool keepOn() const { return m_keepOn; }
    void setKeepOn(bool on)
    {
        if (on == m_keepOn)
            return;
        m_keepOn = on;
        platform::keepScreenOn(on);
        emit keepOnChanged();
    }

    Q_INVOKABLE void hideKeyboard() const { platform::hideKeyboard(); }
    Q_INVOKABLE void reopenEditMenu() const { platform::reopenEditMenu(); }

signals:
    void keepOnChanged();

private:
    bool m_keepOn = false;
};

} // namespace qdonkey
