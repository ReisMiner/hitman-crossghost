#pragma once

// Game addresses for the Steam build of HITMAN 3.300.0.0 (see game_build.h).
// All values are RVAs relative to HITMAN3.exe. "slot N" is a vtable index.

#include <cstdint>

namespace ghost::steam::rva {

// --- Native lobby state machine (slot 5 OnEnter, 6 OnExit, 10 Update) -------
constexpr uintptr_t kLobbyIdleVtable = 0x1f41518;
constexpr uintptr_t kLobbyIdleEnter = 0x1011780;
constexpr uintptr_t kLobbyIdleUpdate = 0x10116a0;

constexpr uintptr_t kLobbyJoinVtable = 0x1f42630;            // ZLobbyJoin
constexpr uintptr_t kLobbyJoinEnter = 0x1020260;
constexpr uintptr_t kLobbyJoinExit = 0x1020350;
// ZLobbyJoin's Steam LobbyEnter_t callback: (state, {lobby id, ..., +16 response}).
constexpr uintptr_t kLobbyJoinOnLobbyEnter = 0x1020410;

constexpr uintptr_t kLobbyConnectedVtable = 0x1f44610;
constexpr uintptr_t kLobbyConnectedEnter = 0x1027bc0;

constexpr uintptr_t kLocalHostVtable = 0x1f425a0;            // ZLobbyCreateLocalHost
constexpr uintptr_t kLocalHostEnter = 0x101f330;
constexpr uintptr_t kLocalHostExit = 0x101f410;

// ZGameLobbyManagerSteam slot 12 opens the Steam overlay invite dialog.
constexpr uintptr_t kSteamLobbyManagerVtable = 0x1f42978;
constexpr uintptr_t kOpenInviteDialog = 0x1013890;

// --- Invites -----------------------------------------------------------------
// Dispatches an accepted platform invite (lobby id string + details) to the UI.
constexpr uintptr_t kInviteDispatcher = 0x1012930;
// Delegate list the dispatcher calls; the multiplayer UI registers
// kUIInviteHandler in it once the Ghost Mode menu has been opened.
constexpr uintptr_t kInviteDelegates = 0x31a1640;
constexpr uintptr_t kUIInviteHandler = 0xb7f5c0;

// --- Host public key -----------------------------------------------------------
constexpr uintptr_t kNetworkContextPointer = 0x31a1380;     // ZNetworkManager +0x40
constexpr uintptr_t kKeyToString = 0x157cd90;

// --- Engine helpers ------------------------------------------------------------
constexpr uintptr_t kDelegateAdd = 0x6ad90;
constexpr uintptr_t kSteamApiRunCallbacksImport = 0x1b66910;  // IAT entry
constexpr uintptr_t kCodeStart = 0x1000;
constexpr uintptr_t kCodeEnd = 0x1b6308c;                    // .text virtual end

} // namespace ghost::steam::rva
