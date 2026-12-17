#pragma once

// Everything CrossGhost needs to know about the Steam build of HITMAN3.exe:
// code and data addresses (RVAs relative to HITMAN3.exe) and game object field
// offsets, per known build. A build that is not in kKnownBuilds gets its
// offsets from the signature scanner (src/scan/scan_steam.cpp). After a game
// update, add the new build here: tools/scan_game_build prints its entry, and
// scripts/verify-game-build.py checks it (README, "Game updates").

#include "backend/backend_layouts.h"
#include "common/known_build.h"

#include <cstddef>
#include <cstdint>

namespace ghost::steam {

// Vtable slots, the same in every known build (lobby states use
// kStateEnterSlot, kStateExitSlot and kStateUpdateSlot from known_build.h).
// ZGameLobbyManagerSteam: dispatches an accepted platform invite (lobby id
// string + details) to the UI, and opens the Steam overlay invite dialog.
inline constexpr size_t kInviteDispatcherSlot = 7;
inline constexpr size_t kOpenInviteDialogSlot = 12;

struct Offsets {
    // --- Native lobby state machine ---------------------------------------------
    uintptr_t lobbyIdleVtable;        // ZLobbyIdle
    uintptr_t lobbyIdleEnter;
    uintptr_t lobbyIdleUpdate;
    uintptr_t lobbyJoinVtable;        // ZLobbyJoin
    uintptr_t lobbyJoinEnter;
    uintptr_t lobbyJoinExit;
    // ZLobbyJoin's Steam LobbyEnter_t callback: (state, {lobby id, ..., +16 response}).
    uintptr_t lobbyJoinOnLobbyEnter;
    uintptr_t lobbyConnectedVtable;   // ZLobbyConnected
    uintptr_t lobbyConnectedEnter;
    uintptr_t localHostVtable;        // ZLobbyCreateLocalHost
    uintptr_t localHostEnter;
    uintptr_t localHostExit;
    uintptr_t steamLobbyManagerVtable;   // ZGameLobbyManagerSteam
    uintptr_t openInviteDialog;
    // Lobby state fields (common/native_lobby.h).
    size_t lobbyContext;              // lobby state -> shared lobby context
    size_t lobbyRequest;              // context: pending request (int)
    size_t lobbyDataDelegates;        // context: delegate list called on lobby-data writes

    // --- Invites -------------------------------------------------------------------
    uintptr_t inviteDispatcher;
    // Delegate list the dispatcher calls; the multiplayer UI registers
    // uiInviteHandler in it once the Ghost Mode menu has been opened.
    uintptr_t inviteDelegates;
    uintptr_t uiInviteHandler;

    // --- Host public key -------------------------------------------------------------
    uintptr_t networkContextPointer;  // ZNetworkManager + 0x40
    size_t networkKeyProvider;        // network context: RakNet key provider
    // Key provider vtable slots, as the game's own HostPublicKey code calls them
    // (3.300.1 added a slot in front: 3.300.0 used 2 and 3).
    size_t keyProviderHasKeySlot;     // bool HasKey()
    size_t keyProviderGetKeySlot;     // key* GetKey()
    uintptr_t keyToString;

    // --- Engine helpers ------------------------------------------------------------
    uintptr_t delegateAdd;
    uintptr_t steamApiRunCallbacksImport;   // IAT entry
    uintptr_t codeStart;              // .text
    uintptr_t codeEnd;                // .text virtual end

    BackendLayout backend;
    OnlineLayout online;
    CacheLayout menuCache;
};

// Calls visit(name, kind, value) for every field, in declaration order.
template <typename Self, typename Visit>
void ForEachField(Self& o, Visit&& visit) {
    visit("lobbyIdleVtable", FieldKind::Vtable, o.lobbyIdleVtable);
    visit("lobbyIdleEnter", FieldKind::Code, o.lobbyIdleEnter);
    visit("lobbyIdleUpdate", FieldKind::Code, o.lobbyIdleUpdate);
    visit("lobbyJoinVtable", FieldKind::Vtable, o.lobbyJoinVtable);
    visit("lobbyJoinEnter", FieldKind::Code, o.lobbyJoinEnter);
    visit("lobbyJoinExit", FieldKind::Code, o.lobbyJoinExit);
    visit("lobbyJoinOnLobbyEnter", FieldKind::Code, o.lobbyJoinOnLobbyEnter);
    visit("lobbyConnectedVtable", FieldKind::Vtable, o.lobbyConnectedVtable);
    visit("lobbyConnectedEnter", FieldKind::Code, o.lobbyConnectedEnter);
    visit("localHostVtable", FieldKind::Vtable, o.localHostVtable);
    visit("localHostEnter", FieldKind::Code, o.localHostEnter);
    visit("localHostExit", FieldKind::Code, o.localHostExit);
    visit("steamLobbyManagerVtable", FieldKind::Vtable, o.steamLobbyManagerVtable);
    visit("openInviteDialog", FieldKind::Code, o.openInviteDialog);
    visit("lobbyContext", FieldKind::Field, o.lobbyContext);
    visit("lobbyRequest", FieldKind::Field, o.lobbyRequest);
    visit("lobbyDataDelegates", FieldKind::Field, o.lobbyDataDelegates);
    visit("inviteDispatcher", FieldKind::Code, o.inviteDispatcher);
    visit("inviteDelegates", FieldKind::Data, o.inviteDelegates);
    visit("uiInviteHandler", FieldKind::Code, o.uiInviteHandler);
    visit("networkContextPointer", FieldKind::Data, o.networkContextPointer);
    visit("networkKeyProvider", FieldKind::Field, o.networkKeyProvider);
    visit("keyProviderHasKeySlot", FieldKind::Slot, o.keyProviderHasKeySlot);
    visit("keyProviderGetKeySlot", FieldKind::Slot, o.keyProviderGetKeySlot);
    visit("keyToString", FieldKind::Code, o.keyToString);
    visit("delegateAdd", FieldKind::Code, o.delegateAdd);
    visit("steamApiRunCallbacksImport", FieldKind::Data, o.steamApiRunCallbacksImport);
    visit("codeStart", FieldKind::Bound, o.codeStart);
    visit("codeEnd", FieldKind::Bound, o.codeEnd);
    visit("backend.domain", FieldKind::Data, o.backend.domain);
    visit("backend.auth1", FieldKind::Code, o.backend.auth1);
    visit("backend.auth2", FieldKind::Code, o.backend.auth2);
    visit("backend.pin", FieldKind::Code, o.backend.pin);
    visit("backend.format", FieldKind::Data, o.backend.format);
    visit("backend.length", FieldKind::Code, o.backend.length);
    visit("backend.repositoryCheck", FieldKind::Data, o.backend.repositoryCheck);
    visit("backend.skipDynamicResources", FieldKind::Data, o.backend.skipDynamicResources);
    visit("backend.skipDynamicResourcesInit", FieldKind::Code, o.backend.skipDynamicResourcesInit);
    visit("online.request", FieldKind::Data, o.online.request);
    visit("online.loginReason", FieldKind::Data, o.online.loginReason);
    visit("online.state", FieldKind::Data, o.online.state);
    visit("online.triggerFlowUpdate", FieldKind::Code, o.online.triggerFlowUpdate);
    visit("online.disconnectedCheck", FieldKind::Code, o.online.disconnectedCheck);
    visit("online.login", FieldKind::Code, o.online.login);
    visit("menuCache.clearSceneSite", FieldKind::Code, o.menuCache.clearSceneSite);
    visit("menuCache.cache", FieldKind::Data, o.menuCache.cache);
    visit("menuCache.clear", FieldKind::Code, o.menuCache.clear);
}

// Builds checked in game, newest last. The scanner finds every Steam field, so
// it copies nothing from these.
inline constexpr KnownBuild<Offsets> kKnownBuilds[] = {
    {"3.300.1.0", "2856380e426639af0f3326140cc8081cd08b943ffab002fed2f5aef0fdf24f8f", {
        .lobbyIdleVtable = 0x1f41498,
        .lobbyIdleEnter = 0x1011bb0,
        .lobbyIdleUpdate = 0x1011ad0,
        .lobbyJoinVtable = 0x1f425b0,
        .lobbyJoinEnter = 0x1020720,
        .lobbyJoinExit = 0x1020810,
        .lobbyJoinOnLobbyEnter = 0x10208d0,
        .lobbyConnectedVtable = 0x1f44590,
        .lobbyConnectedEnter = 0x10280d0,
        .localHostVtable = 0x1f42520,
        .localHostEnter = 0x101f7f0,
        .localHostExit = 0x101f8d0,
        .steamLobbyManagerVtable = 0x1f428f8,
        .openInviteDialog = 0x1013d50,
        .lobbyContext = 0x20,
        .lobbyRequest = 0x50,
        .lobbyDataDelegates = 0x150,
        .inviteDispatcher = 0x1012df0,
        .inviteDelegates = 0x31a16e0,
        .uiInviteHandler = 0xb7f9a0,
        .networkContextPointer = 0x31a1420,
        .networkKeyProvider = 0xb0,
        .keyProviderHasKeySlot = 3,
        .keyProviderGetKeySlot = 4,
        .keyToString = 0x157d470,
        .delegateAdd = 0x6ad90,
        .steamApiRunCallbacksImport = 0x1b66910,
        .codeStart = 0x1000,
        .codeEnd = 0x1b6376c,
        .backend = {
            .domain = 0x2378878,
            .auth1 = 0xcc731c,
            .auth2 = 0xcc7352,
            .pin = 0x100002d,
            .format = 0x1ee43f0,
            .length = 0xcee14d,
            .repositoryCheck = 0x3c27288,
            .skipDynamicResources = 0x3c272a8,
            .skipDynamicResourcesInit = 0x15c90,
        },
        .online = {
            .request = 0x3169e40,
            .loginReason = 0x3169e80,
            .state = 0x31698d8,
            .triggerFlowUpdate = 0xd29cd0,
            .disconnectedCheck = 0xd30210,
            .login = 0xa9bac0,
        },
        .menuCache = {
            .clearSceneSite = 0xb2205,
            .cache = 0x31674c0,
            .clear = 0xa852f0,
        },
    }},
};

} // namespace ghost::steam
