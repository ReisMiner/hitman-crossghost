#pragma once

// Everything CrossGhost needs to know about the Epic build of HITMAN3.exe:
// the executable's hash, every code and data address (RVAs relative to
// HITMAN3.exe) and every game object field offset. After a game update this
// file and steam/steam_offsets.h are the only ones to change; then check them
// with scripts/verify-game-build.py (README, "Source layout").
// "slot N" is a vtable index.

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ghost::epic {

// --- Executable -----------------------------------------------------------------
// SHA-256 of the supported HITMAN3.exe (3.300.1.0, 2026-12-11 patch). Any other
// executable gets no backend patch and no hooks.
inline constexpr std::string_view kExecutableSha256 =
    "d5faf22ce8128d8cc9b849ec2598fd70172012c320b9bcf81aa784df4a093fe8";

} // namespace ghost::epic

namespace ghost::epic::rva {

// --- Native lobby state machine --------------------------------------------
// Lobby state vtables share a layout: slot 5 OnEnter, slot 6 OnExit, slot 10 Update.
constexpr uintptr_t kLobbyIdleVtable = 0x1f371b8;
constexpr uintptr_t kLobbyIdleUpdate = 0x100e8a0;

constexpr uintptr_t kLocalHostVtable = 0x1f38310;           // ZLobbyCreateLocalHost
constexpr uintptr_t kLocalHostEnter = 0x101b2c0;
constexpr uintptr_t kLocalHostExit = 0x101b3a0;
// LocalHost's update, which leaves the lobby on request 1. Reused for the
// guest's ZLobbyConnected, which has no LocalHost parent to do this.
constexpr uintptr_t kLocalHostUpdate = 0x101b220;

constexpr uintptr_t kConnectedVtable = 0x1f3a1b8;           // ZLobbyConnected
constexpr uintptr_t kConnectedEnter = 0x1022a00;
constexpr uintptr_t kConnectedExit = 0x1022f60;
constexpr uintptr_t kConnectedUpdate = 0x113e10;            // generic no-op update
constexpr uintptr_t kConnectedStateConstructor = 0x101b4e0; // transition target

// ZMultiplayerIdle (top-level multiplayer flow). OnEnter runs when the player
// leaves multiplayer, even if the forced guest lobby never ran its OnExit.
constexpr uintptr_t kMultiplayerIdleVtable = 0x1eba368;
constexpr uintptr_t kMultiplayerIdleEnter = 0xd4c170;

// Lobby state fields (common/native_lobby.h).
constexpr size_t kLobbyContext = 0x20;          // lobby state -> shared lobby context
constexpr size_t kLobbyRequest = 0x50;          // context: pending request (int)
constexpr size_t kLobbyDataDelegates = 0x150;   // context: delegate list called on lobby-data writes
constexpr size_t kLobbyDataProviders = 0x170;   // context: lobby-data providers (queried by key)

// --- Network state machine and RakNet ---------------------------------------
constexpr uintptr_t kNetworkStatePointer = 0x3192fc0;
constexpr size_t kNetworkState = 0x20;          // network state value (int)
constexpr size_t kNetworkStateFlag = 0xa0;      // cleared with a disconnect request
constexpr uintptr_t kNetworkConnectingVtable = 0x1f37d40;
constexpr uintptr_t kNetworkConnectingEnter = 0x10184e0;
constexpr uintptr_t kNetworkConnectedVtable = 0x1f37bc8;
constexpr uintptr_t kNetworkConnectedEnter = 0x1019ed0;

constexpr uintptr_t kRakPeerVtable = 0x1f502c8;
constexpr uintptr_t kRakPeerStartup = 0x113a690;            // slot 1 (slot 6 is now IsInSecurityExceptionList)
constexpr size_t kRakPeerSockets = 0x5a8;                   // RakPeer: socket array
constexpr uintptr_t kRakNetSocketVtable = 0x1f50a10;         // RNS2_Windows
constexpr size_t kSocketOverride = 0x80;                    // RNS2_Windows: SocketLayerOverride*
constexpr uintptr_t kEpicSocketOverrideVtable = 0x1f3a000;  // primary vtable; the socket stores the object itself
// ReplicaManager3 (ZReplicaManager). OnNewConnection only creates a replication
// connection when +0x38 (auto-create) is set; natively the game creates them
// when the FullyConnectedMesh2 join completes.
constexpr uintptr_t kReplicaManagerVtable = 0x1f39b30;
constexpr uintptr_t kReplicaOnNewConnection = 0x1155e90;    // slot 8
constexpr size_t kReplicaAutoCreate = 0x38;
constexpr size_t kReplicaWorld = 0x50;           // world: +0x00 connection array
constexpr size_t kReplicaWorldCount = 0x08;      // world: connection count (uint32)
constexpr size_t kReplicaConnectionGuid = 0x20;  // connection: remote RakNet GUID

// Network object pointer: +0x13 session active (set when the mesh join is
// accepted; until then the game drops replicas it receives).
constexpr uintptr_t kNetworkObject = 0x3192fb0;
constexpr size_t kNetworkSessionActive = 0x13;

// --- Engine helpers ---------------------------------------------------------
constexpr uintptr_t kDelegateAdd = 0x69ba0;
constexpr uintptr_t kDelegateRemove = 0x5ec30;

// --- Multiplayer UI (guest join entry point) --------------------------------
// ZUIMultiplayerContext's invite handler queues a type-4 (join) request into
// the UI start flow, exactly like accepting a platform invite.
constexpr uintptr_t kUIStateMachineRoot = 0x3158ce0;
constexpr uintptr_t kUIStateMachineOffset = 0x3f8;
constexpr uintptr_t kUIContextOffset = 0x80;
constexpr size_t kUIContextSize = 0x3c0;        // through its invite delegate list at +0x3b8
constexpr uintptr_t kInviteHandler = 0xb7fb60;

// --- NAT warnings ------------------------------------------------------------
constexpr uintptr_t kHostNatCheck = 0xc57af0;               // patched to return true
constexpr uintptr_t kNatWarningPopup = 0xd4d730;            // patched to return

// --- Backend server patch (backend/backend_patch.cpp) ---------------------------
// Derived from LocalGhost's signatures; verify-game-build.py checks the bytes.
constexpr uintptr_t kBackendDomain = 0x236bce8;        // ZConfigString with the host name (256-byte buffer)
constexpr uintptr_t kBackendAuthSkip1 = 0xcc763c;      // jne skipping the custom-backend authentication path
constexpr uintptr_t kBackendAuthSkip2 = 0xcc7672;      // je  skipping the custom-backend authentication path
constexpr uintptr_t kBackendCertPin = 0xffda8d;        // jne enforcing IOI's certificate pin
constexpr uintptr_t kBackendUrlFormat = 0x1ed9b98;     // "https://{0}" URL format string
constexpr uintptr_t kBackendUrlFormatLength = 0xcee3ad;   // its length, an instruction operand
// ZConfigInt values. Nonzero repository check: online repository and dynamic
// resource failures end the login. Nonzero skip: the login reports the
// dynamic resources as loaded without downloading or mounting anything.
constexpr uintptr_t kRepositoryCheck = 0x3c18fc8;
constexpr uintptr_t kSkipDynamicResources = 0x3c18fe8;
constexpr uintptr_t kSkipDynamicResourcesInit = 0x16100;  // that ZConfigInt's static initializer

// --- Online login and logout (backend/online_session.cpp) -----------------------
constexpr uintptr_t kOnlineRequest = 0x315bce0;        // 0 logout, 1 login
constexpr uintptr_t kOnlineLoginReason = 0x315bd20;
constexpr uintptr_t kOnlineState = 0x315b778;          // ZOnlineManager + 0x18
// Instructions that must encode those globals (RIP-relative), checked at load.
constexpr uintptr_t kTriggerFlowUpdateSite = 0xd29f30; // mov edx, [request]
constexpr uintptr_t kDisconnectedCheckSite = 0xd30500; // cmp [request], 2 ... cmp [state], 5
constexpr uintptr_t kLoginSite = 0xa9bec0;             // mov [loginReason], eax; mov [request], 1

// --- Main menu layouts (backend/menu_cache.cpp) ---------------------------------
// In ZEntitySceneContext::ClearScene: mov byte [rcx+0xa8], 0; lea rcx, cache; call clear
constexpr uintptr_t kClearScenePageCacheSite = 0xb1b25;
constexpr uintptr_t kPageTemplateCache = 0x3159140;    // ZPageTemplateCache (static)
constexpr uintptr_t kPageTemplateCacheClear = 0xa856f0; // ZPageTemplateCache::Clear

} // namespace ghost::epic::rva
