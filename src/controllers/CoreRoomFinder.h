#pragma once

/// @file CoreRoomFinder.h
/// @brief RoomFinder through the core's directory (GetEd3kRoomDirectory 1254-1256, push 1168).

#include "chat/RoomFinder.h"

namespace qdonkey {

class CoreClient;

class CoreRoomFinder : public RoomFinder {
    Q_OBJECT

public:
    CoreRoomFinder(CoreClient* client, RowModel* joined, QObject* parent = nullptr);

    [[nodiscard]] bool hasFriends() const override { return true; }
    void askFriends() override;
    void refresh() override;

protected:
    void startSearch(const QString& words) override;

private:
    CoreClient* m_client = nullptr;
    bool m_asked = false;   ///< a search or a round this session: its result is told
};

} // namespace qdonkey
