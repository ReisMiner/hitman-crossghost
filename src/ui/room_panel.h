#pragma once

#include "net/room_client.h"

#include <string>

namespace ghost::ui {

struct RoomPanelState {
    std::string notice;           // optional plugin status, shown under the room status
    std::string backendError;     // shown only when the backend patch failed
    rooms::Snapshot room;
    bool canHost = false;
    bool canJoin = false;
    bool showClose = false;
};

enum class RoomPanelAction { None, Host, Join, Close };

// Draws the "CrossGhost" SDK window. For Join, `joinCode` holds the
// entered five-digit code.
RoomPanelAction DrawRoomPanel(const RoomPanelState& state, std::string& joinCode);

} // namespace ghost::ui
