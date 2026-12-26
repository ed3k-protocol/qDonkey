#pragma once

/// @file AppFront.h
/// @brief Whether the user can see the app: not in the background, not behind the lock screen.
///        A chat shown while the app is away is not read, and its messages are notified.

#include <QObject>


namespace qdonkey {

class AppFront : public QObject {
    Q_OBJECT

public:
    static AppFront& instance();

    [[nodiscard]] bool inFront() const { return m_front; }
    /// Tests: in front or away whatever the system says
    void force(bool front);

signals:
    void changed(bool inFront);

private:
    AppFront();
    void set(bool front);

    bool m_front = false;
};

} // namespace qdonkey
