#pragma once

// The part of the scan that is the same for both storefronts: the lobby states
// and their fields, the multiplayer UI's invite registration, the network
// manager globals and everything the backend code patches.

#include "backend/backend_layouts.h"
#include "scan/scanner.h"

#include <cstdint>

namespace ghost::scan {

struct SharedOffsets {
    uint32_t lobbyIdleVtable = 0, lobbyIdleEnter = 0, lobbyIdleUpdate = 0;
    uint32_t localHostVtable = 0, localHostEnter = 0, localHostExit = 0, localHostUpdate = 0;
    uint32_t connectedVtable = 0, connectedEnter = 0, connectedExit = 0, connectedUpdate = 0;
    uint32_t lobbyContext = 0, lobbyRequest = 0, lobbyDataDelegates = 0, lobbyDataProviders = 0;
    uint32_t inviteHandler = 0, inviteDelegates = 0, delegateAdd = 0;
    uint32_t networkObject = 0, networkStatePointer = 0;
    uint32_t networkState = 0, networkStateFlag = 0, networkSessionActive = 0;
    BackendLayout backend{};
    OnlineLayout online{};
    CacheLayout menuCache{};
};

void ScanShared(Scanner& scanner, SharedOffsets& out);

} // namespace ghost::scan
