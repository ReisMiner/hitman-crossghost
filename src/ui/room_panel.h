#pragma once

#include "net/room_client.h"

#include <cstddef>
#include <string>

namespace ghost::ui {

struct RoomPanelState {
    std::string notice;           // optional plugin status, shown under the room status
    std::string backendError;     // shown only when the backend patch failed
    std::string buildNote;        // the game is not a known build (offsets found by scanning)
    rooms::Snapshot room;
    bool canHost = false;
    bool canJoin = false;
    bool showClose = false;
    size_t savedServer = 0;       // Settings: index into kServers saved in the ini
    bool liveServerSwitch = false; // Apply switches now instead of after a restart
    bool canChangeServer = true;  // false while a room is open or a switch runs
    std::string serverStatus;     // Settings: result of the last switch
};

enum class RoomPanelAction { None, Host, Join, Close, SaveServer };

// Draws the "CrossGhost" SDK window. For Join, `joinCode` holds the
// entered five-digit code; for SaveServer, `server` holds the chosen index
// into kServers.
RoomPanelAction DrawRoomPanel(const RoomPanelState& state, std::string& joinCode, size_t& server);

} // namespace ghost::ui
