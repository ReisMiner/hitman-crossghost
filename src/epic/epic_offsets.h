#pragma once

// Game addresses for the Epic build of HITMAN 3.300.0.0 (see game_build.h).
// All values are RVAs relative to HITMAN3.exe. "slot N" is a vtable index.

#include <cstdint>

namespace ghost::epic::rva {

// --- Native lobby state machine --------------------------------------------
// Lobby state vtables share a layout: slot 5 OnEnter, slot 6 OnExit, slot 10 Update.
constexpr uintptr_t kLobbyIdleVtable = 0x1f37300;
constexpr uintptr_t kLobbyIdleUpdate = 0x100e470;

constexpr uintptr_t kLocalHostVtable = 0x1f383c8;           // ZLobbyCreateLocalHost
constexpr uintptr_t kLocalHostEnter = 0x101ae00;
constexpr uintptr_t kLocalHostExit = 0x101aee0;
// LocalHost's update, which leaves the lobby on request 1. Reused for the
// guest's ZLobbyConnected, which has no LocalHost parent to do this.
constexpr uintptr_t kLocalHostUpdate = 0x101ad60;

constexpr uintptr_t kConnectedVtable = 0x1f3a318;           // ZLobbyConnected
constexpr uintptr_t kConnectedEnter = 0x10224f0;
constexpr uintptr_t kConnectedExit = 0x1022a50;
constexpr uintptr_t kConnectedUpdate = 0x113bd0;            // generic no-op update
constexpr uintptr_t kConnectedStateConstructor = 0x101b020; // transition target

// ZMultiplayerIdle (top-level multiplayer flow). OnEnter runs when the player
// leaves multiplayer, even if the forced guest lobby never ran its OnExit.
constexpr uintptr_t kMultiplayerIdleVtable = 0x1eba458;
constexpr uintptr_t kMultiplayerIdleEnter = 0xd4bb70;

// --- Network state machine and RakNet ---------------------------------------
constexpr uintptr_t kNetworkStatePointer = 0x3192e80;       // +0x20 state, +0xa0 flag
constexpr uintptr_t kNetworkConnectingVtable = 0x1f37e78;
constexpr uintptr_t kNetworkConnectingEnter = 0x1018020;
constexpr uintptr_t kNetworkConnectedVtable = 0x1f37dd8;
constexpr uintptr_t kNetworkConnectedEnter = 0x1019a10;

constexpr uintptr_t kRakPeerVtable = 0x1f504d8;
constexpr uintptr_t kRakPeerStartup = 0x113a180;            // slot 1 (slot 6 is now IsInSecurityExceptionList)
constexpr uintptr_t kRakNetSocketVtable = 0x1f50b80;         // RNS2_Windows
constexpr uintptr_t kEpicSocketOverrideVtable = 0x1f3a160;  // primary vtable; the socket stores the object itself
// ReplicaManager3 (ZReplicaManager). OnNewConnection only creates a replication
// connection when +0x38 (auto-create) is set; natively the game creates them
// when the FullyConnectedMesh2 join completes. +0x50 world: +0x00 connection
// array, +0x08 count; connection +0x20 remote RakNet GUID.
constexpr uintptr_t kReplicaManagerVtable = 0x1f39c88;
constexpr uintptr_t kReplicaOnNewConnection = 0x1155980;    // slot 8
constexpr size_t kReplicaAutoCreate = 0x38;
constexpr size_t kReplicaWorld = 0x50;
constexpr size_t kReplicaConnectionGuid = 0x20;

// Network object pointer: +0x13 session active (set when the mesh join is
// accepted; until then the game drops replicas it receives).
constexpr uintptr_t kNetworkObject = 0x3192e70;
constexpr size_t kNetworkSessionActive = 0x13;

// --- Engine helpers ---------------------------------------------------------
constexpr uintptr_t kDelegateAdd = 0x69ba0;
constexpr uintptr_t kDelegateRemove = 0x5ec30;

// --- Multiplayer UI (guest join entry point) --------------------------------
// ZUIMultiplayerContext's invite handler queues a type-4 (join) request into
// the UI start flow, exactly like accepting a platform invite.
constexpr uintptr_t kUIStateMachineRoot = 0x3158ea0;
constexpr uintptr_t kUIStateMachineOffset = 0x3f8;
constexpr uintptr_t kUIContextOffset = 0x80;
constexpr uintptr_t kInviteHandler = 0xb7f780;

// --- NAT warnings ------------------------------------------------------------
constexpr uintptr_t kHostNatCheck = 0xc57500;               // patched to return true
constexpr uintptr_t kNatWarningPopup = 0xd4d120;            // patched to return

} // namespace ghost::epic::rva
