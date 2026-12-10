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
// SHA-256 of the supported HITMAN3.exe (3.300.0.0, 2026-11-26 patch). Any other
// executable gets no backend patch and no hooks.
inline constexpr std::string_view kExecutableSha256 =
    "4e2dfc5c8894be15b49bb2f034d069f3359fa9dcd31cdbb3879c84fc07b5701a";

} // namespace ghost::epic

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

// Lobby state fields (common/native_lobby.h).
constexpr size_t kLobbyContext = 0x20;          // lobby state -> shared lobby context
constexpr size_t kLobbyRequest = 0x50;          // context: pending request (int)
constexpr size_t kLobbyDataDelegates = 0x150;   // context: delegate list called on lobby-data writes
constexpr size_t kLobbyDataProviders = 0x170;   // context: lobby-data providers (queried by key)

// --- Network state machine and RakNet ---------------------------------------
constexpr uintptr_t kNetworkStatePointer = 0x3192e80;
constexpr size_t kNetworkState = 0x20;          // network state value (int)
constexpr size_t kNetworkStateFlag = 0xa0;      // cleared with a disconnect request
constexpr uintptr_t kNetworkConnectingVtable = 0x1f37e78;
constexpr uintptr_t kNetworkConnectingEnter = 0x1018020;
constexpr uintptr_t kNetworkConnectedVtable = 0x1f37dd8;
constexpr uintptr_t kNetworkConnectedEnter = 0x1019a10;

constexpr uintptr_t kRakPeerVtable = 0x1f504d8;
constexpr uintptr_t kRakPeerStartup = 0x113a180;            // slot 1 (slot 6 is now IsInSecurityExceptionList)
constexpr size_t kRakPeerSockets = 0x5a8;                   // RakPeer: socket array
constexpr uintptr_t kRakNetSocketVtable = 0x1f50b80;         // RNS2_Windows
constexpr size_t kSocketOverride = 0x80;                    // RNS2_Windows: SocketLayerOverride*
constexpr uintptr_t kEpicSocketOverrideVtable = 0x1f3a160;  // primary vtable; the socket stores the object itself
// ReplicaManager3 (ZReplicaManager). OnNewConnection only creates a replication
// connection when +0x38 (auto-create) is set; natively the game creates them
// when the FullyConnectedMesh2 join completes.
constexpr uintptr_t kReplicaManagerVtable = 0x1f39c88;
constexpr uintptr_t kReplicaOnNewConnection = 0x1155980;    // slot 8
constexpr size_t kReplicaAutoCreate = 0x38;
constexpr size_t kReplicaWorld = 0x50;           // world: +0x00 connection array
constexpr size_t kReplicaWorldCount = 0x08;      // world: connection count (uint32)
constexpr size_t kReplicaConnectionGuid = 0x20;  // connection: remote RakNet GUID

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
constexpr size_t kUIContextSize = 0x3c0;        // through its invite delegate list at +0x3b8
constexpr uintptr_t kInviteHandler = 0xb7f780;

// --- NAT warnings ------------------------------------------------------------
constexpr uintptr_t kHostNatCheck = 0xc57500;               // patched to return true
constexpr uintptr_t kNatWarningPopup = 0xd4d120;            // patched to return

// --- Backend server patch (backend/backend_patch.cpp) ---------------------------
// Derived from LocalGhost's signatures; verify-game-build.py checks the bytes.
constexpr uintptr_t kBackendDomain = 0x236bce8;        // ZConfigString with the host name (256-byte buffer)
constexpr uintptr_t kBackendAuthSkip1 = 0xcc704c;      // jne skipping the custom-backend authentication path
constexpr uintptr_t kBackendAuthSkip2 = 0xcc7082;      // je  skipping the custom-backend authentication path
constexpr uintptr_t kBackendCertPin = 0xffd57d;        // jne enforcing IOI's certificate pin
constexpr uintptr_t kBackendUrlFormat = 0x1ed9cf8;     // "https://{0}" URL format string
constexpr uintptr_t kBackendUrlFormatLength = 0xceddbd;   // its length, an instruction operand
// ZConfigInt values. Nonzero repository check: online repository and dynamic
// resource failures end the login. Nonzero skip: the login reports the
// dynamic resources as loaded without downloading or mounting anything.
constexpr uintptr_t kRepositoryCheck = 0x3c18e88;
constexpr uintptr_t kSkipDynamicResources = 0x3c18ea8;
constexpr uintptr_t kSkipDynamicResourcesInit = 0x16100;  // that ZConfigInt's static initializer

// --- Online login and logout (backend/online_session.cpp) -----------------------
constexpr uintptr_t kOnlineRequest = 0x315bc00;        // 0 logout, 1 login
constexpr uintptr_t kOnlineLoginReason = 0x315bc40;
constexpr uintptr_t kOnlineState = 0x315b698;          // ZOnlineManager + 0x18
// Instructions that must encode those globals (RIP-relative), checked at load.
constexpr uintptr_t kTriggerFlowUpdateSite = 0xd29940; // mov edx, [request]
constexpr uintptr_t kDisconnectedCheckSite = 0xd2ff10; // cmp [request], 2 ... cmp [state], 5
constexpr uintptr_t kLoginSite = 0xa9b980;             // mov [loginReason], eax; mov [request], 1

// --- Main menu layouts (backend/menu_cache.cpp) ---------------------------------
// In ZEntitySceneContext::ClearScene: mov byte [rcx+0xa8], 0; lea rcx, cache; call clear
constexpr uintptr_t kClearScenePageCacheSite = 0xb1b35;
constexpr uintptr_t kPageTemplateCache = 0x3158cc0;    // ZPageTemplateCache (static)
constexpr uintptr_t kPageTemplateCacheClear = 0xa851b0; // ZPageTemplateCache::Clear

} // namespace ghost::epic::rva
