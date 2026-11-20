#pragma once

/// @file FinishCheck.h
/// @brief Finish notifications while the app is closed (docs/app-management.md): one look at
///        the last core's download lists (direct or ed3k tunnel), news through FinishWatch.
///        Android: a JobScheduler job binds a Qt service in its own process that runs main()
///        with "-check" (runCheckProcess); iOS: a background app refresh task runs it inside
///        the app (Platform_ios.mm).

#include <QObject>
#include <QTimer>

#include <functional>

namespace qdonkey {

class CoreClient;
class TransfersController;

class FinishCheck : public QObject {
    Q_OBJECT

public:
    FinishCheck(CoreClient* client, TransfersController* transfers, QObject* parent = nullptr);

    /// Link up if needed, both lists, then @p done (also after @p timeoutMs)
    void run(int timeoutMs, std::function<void()> done);

    /// "-check" on the command line: the Android check service's main()
    [[nodiscard]] static bool isCheckProcess(int argc, char* argv[]);
    /// main() of that process: no GUI, quits when the look is done
    static int runCheckProcess(int argc, char* argv[]);

    /// Most a look may take (Android binds the service for a bit longer)
    static constexpr int kTimeoutMs = 40'000;

private:
    void finish();

    CoreClient* m_client = nullptr;
    TransfersController* m_transfers = nullptr;
    std::function<void()> m_done;
    QTimer m_timeout;
    bool m_running = false;
};

} // namespace qdonkey
