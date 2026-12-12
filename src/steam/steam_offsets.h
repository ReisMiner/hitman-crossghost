#pragma once

// Everything CrossGhost needs to know about the Steam build of HITMAN3.exe:
// the executable's hash, every code and data address (RVAs relative to
// HITMAN3.exe) and every game object field offset. After a game update this
// file and epic/epic_offsets.h are the only ones to change; then check them
// with scripts/verify-game-build.py (README, "Source layout").
// "slot N" is a vtable index.

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ghost::steam {

// --- Executable -----------------------------------------------------------------
// SHA-256 of the supported HITMAN3.exe (3.300.1.0, 2026-12-11 patch). Any other
// executable gets no backend patch and no hooks.
inline constexpr std::string_view kExecutableSha256 =
    "2856380e426639af0f3326140cc8081cd08b943ffab002fed2f5aef0fdf24f8f";
// The game version a Steam host publishes as HostGameVersion.
inline constexpr char kGameVersion[] = "3.300.1.0";

} // namespace ghost::steam

namespace ghost::steam::rva {

// --- Native lobby state machine (slot 5 OnEnter, 6 OnExit, 10 Update) -------
constexpr uintptr_t kLobbyIdleVtable = 0x1f41498;
constexpr uintptr_t kLobbyIdleEnter = 0x1011bb0;
constexpr uintptr_t kLobbyIdleUpdate = 0x1011ad0;

constexpr uintptr_t kLobbyJoinVtable = 0x1f425b0;            // ZLobbyJoin
constexpr uintptr_t kLobbyJoinEnter = 0x1020720;
constexpr uintptr_t kLobbyJoinExit = 0x1020810;
// ZLobbyJoin's Steam LobbyEnter_t callback: (state, {lobby id, ..., +16 response}).
constexpr uintptr_t kLobbyJoinOnLobbyEnter = 0x10208d0;

constexpr uintptr_t kLobbyConnectedVtable = 0x1f44590;
constexpr uintptr_t kLobbyConnectedEnter = 0x10280d0;

constexpr uintptr_t kLocalHostVtable = 0x1f42520;            // ZLobbyCreateLocalHost
constexpr uintptr_t kLocalHostEnter = 0x101f7f0;
constexpr uintptr_t kLocalHostExit = 0x101f8d0;

// ZGameLobbyManagerSteam slot 12 opens the Steam overlay invite dialog.
constexpr uintptr_t kSteamLobbyManagerVtable = 0x1f428f8;
constexpr uintptr_t kOpenInviteDialog = 0x1013d50;

// Lobby state fields (common/native_lobby.h).
constexpr size_t kLobbyContext = 0x20;          // lobby state -> shared lobby context
constexpr size_t kLobbyRequest = 0x50;          // context: pending request (int)
constexpr size_t kLobbyDataDelegates = 0x150;   // context: delegate list called on lobby-data writes

// --- Invites -----------------------------------------------------------------
// Dispatches an accepted platform invite (lobby id string + details) to the UI.
constexpr uintptr_t kInviteDispatcher = 0x1012df0;
// Delegate list the dispatcher calls; the multiplayer UI registers
// kUIInviteHandler in it once the Ghost Mode menu has been opened.
constexpr uintptr_t kInviteDelegates = 0x31a16e0;
constexpr uintptr_t kUIInviteHandler = 0xb7f9a0;

// --- Host public key -----------------------------------------------------------
constexpr uintptr_t kNetworkContextPointer = 0x31a1420;     // ZNetworkManager +0x40
constexpr size_t kNetworkKeyProvider = 0xb0;                 // network context: RakNet key provider
// Key provider vtable slots, as the game's own HostPublicKey code calls them
// (3.300.1 added a slot in front: 3.300.0 used 2 and 3).
constexpr size_t kKeyProviderHasKeySlot = 3;                 // bool HasKey()
constexpr size_t kKeyProviderGetKeySlot = 4;                 // key* GetKey()
constexpr uintptr_t kKeyToString = 0x157d470;

// --- Engine helpers ------------------------------------------------------------
constexpr uintptr_t kDelegateAdd = 0x6ad90;
constexpr uintptr_t kSteamApiRunCallbacksImport = 0x1b66910;  // IAT entry
constexpr uintptr_t kCodeStart = 0x1000;
constexpr uintptr_t kCodeEnd = 0x1b6376c;                    // .text virtual end

// --- Backend server patch (backend/backend_patch.cpp) ---------------------------
// Derived from LocalGhost's signatures; verify-game-build.py checks the bytes.
constexpr uintptr_t kBackendDomain = 0x2378878;        // ZConfigString with the host name (256-byte buffer)
constexpr uintptr_t kBackendAuthSkip1 = 0xcc731c;      // jne skipping the custom-backend authentication path
constexpr uintptr_t kBackendAuthSkip2 = 0xcc7352;      // je  skipping the custom-backend authentication path
constexpr uintptr_t kBackendCertPin = 0x100002d;        // jne enforcing IOI's certificate pin
constexpr uintptr_t kBackendUrlFormat = 0x1ee43f0;     // "https://{0}" URL format string
constexpr uintptr_t kBackendUrlFormatLength = 0xcee14d;   // its length, an instruction operand
// ZConfigInt values. Nonzero repository check: online repository and dynamic
// resource failures end the login. Nonzero skip: the login reports the
// dynamic resources as loaded without downloading or mounting anything.
constexpr uintptr_t kRepositoryCheck = 0x3c27288;
constexpr uintptr_t kSkipDynamicResources = 0x3c272a8;
constexpr uintptr_t kSkipDynamicResourcesInit = 0x15c90;  // that ZConfigInt's static initializer

// --- Online login and logout (backend/online_session.cpp) -----------------------
constexpr uintptr_t kOnlineRequest = 0x3169e40;        // 0 logout, 1 login
constexpr uintptr_t kOnlineLoginReason = 0x3169e80;
constexpr uintptr_t kOnlineState = 0x31698d8;          // ZOnlineManager + 0x18
// Instructions that must encode those globals (RIP-relative), checked at load.
constexpr uintptr_t kTriggerFlowUpdateSite = 0xd29cd0; // mov edx, [request]
constexpr uintptr_t kDisconnectedCheckSite = 0xd30210; // cmp [request], 2 ... cmp [state], 5
constexpr uintptr_t kLoginSite = 0xa9bac0;             // mov [loginReason], eax; mov [request], 1

// --- Main menu layouts (backend/menu_cache.cpp) ---------------------------------
// In ZEntitySceneContext::ClearScene: mov byte [rcx+0xa8], 0; lea rcx, cache; call clear
constexpr uintptr_t kClearScenePageCacheSite = 0xb2205;
constexpr uintptr_t kPageTemplateCache = 0x31674c0;    // ZPageTemplateCache (static)
constexpr uintptr_t kPageTemplateCacheClear = 0xa852f0; // ZPageTemplateCache::Clear

} // namespace ghost::steam::rva
