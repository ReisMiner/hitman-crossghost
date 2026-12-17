#pragma once

// Everything CrossGhost needs to know about the Epic build of HITMAN3.exe:
// code and data addresses (RVAs relative to HITMAN3.exe) and game object field
// offsets, per known build. A build that is not in kKnownBuilds gets its
// offsets from the signature scanner (src/scan/scan_epic.cpp). After a game
// update, add the new build here: tools/scan_game_build prints its entry, and
// scripts/verify-game-build.py checks it (README, "Game updates").

#include "backend/backend_layouts.h"
#include "common/known_build.h"

#include <cstddef>
#include <cstdint>

namespace ghost::epic {

// Vtable slots, the same in every known build (lobby and network states use
// kStateEnterSlot, kStateExitSlot and kStateUpdateSlot from known_build.h).
inline constexpr size_t kRakPeerStartupSlot = 1;          // slot 6 before 3.290.1
inline constexpr size_t kReplicaNewConnectionSlot = 8;

struct Offsets {
    // --- Native lobby state machine ---------------------------------------------
    uintptr_t lobbyIdleVtable;        // ZLobbyIdle
    uintptr_t lobbyIdleUpdate;
    uintptr_t localHostVtable;        // ZLobbyCreateLocalHost
    uintptr_t localHostEnter;
    uintptr_t localHostExit;
    // LocalHost's update, which leaves the lobby on request 1. Reused for the
    // guest's ZLobbyConnected, which has no LocalHost parent to do this.
    uintptr_t localHostUpdate;
    uintptr_t connectedVtable;        // ZLobbyConnected
    uintptr_t connectedEnter;
    uintptr_t connectedExit;
    uintptr_t connectedUpdate;        // generic no-op update
    uintptr_t connectedStateConstructor;   // transition target
    // ZMultiplayerIdle (top-level multiplayer flow). OnEnter runs when the player
    // leaves multiplayer, even if the forced guest lobby never ran its OnExit.
    uintptr_t multiplayerIdleVtable;
    uintptr_t multiplayerIdleEnter;
    // Lobby state fields (common/native_lobby.h).
    size_t lobbyContext;              // lobby state -> shared lobby context
    size_t lobbyRequest;              // context: pending request (int)
    size_t lobbyDataDelegates;        // context: delegate list called on lobby-data writes
    size_t lobbyDataProviders;        // context: lobby-data providers (queried by key)

    // --- Network state machine and RakNet ------------------------------------------
    uintptr_t networkStatePointer;    // ZNetworkManager + 0x40
    size_t networkState;              // network state value (int)
    size_t networkStateFlag;          // cleared with a disconnect request
    uintptr_t networkConnectingVtable;
    uintptr_t networkConnectingEnter;
    uintptr_t networkConnectedVtable;
    uintptr_t networkConnectedEnter;
    uintptr_t rakPeerVtable;
    uintptr_t rakPeerStartup;
    size_t rakPeerSockets;            // RakPeer: socket array
    uintptr_t rakNetSocketVtable;     // RNS2_Windows
    size_t socketOverride;            // RNS2_Windows: SocketLayerOverride*
    uintptr_t epicSocketOverrideVtable;   // primary vtable; the socket stores the object itself
    // ReplicaManager3 (ZReplicaManager). OnNewConnection only creates a replication
    // connection when the auto-create flag is set; natively the game creates them
    // when the FullyConnectedMesh2 join completes.
    uintptr_t replicaManagerVtable;
    uintptr_t replicaOnNewConnection;
    size_t replicaAutoCreate;
    size_t replicaWorld;              // world: +0x00 connection array
    size_t replicaWorldCount;         // world: connection count (uint32)
    size_t replicaConnectionGuid;     // connection: remote RakNet GUID
    // Network object pointer (ZNetworkManager + 0x30): its session-active flag is
    // set when the mesh join is accepted; until then the game drops replicas.
    uintptr_t networkObject;
    size_t networkSessionActive;

    // --- Engine helpers ----------------------------------------------------------
    uintptr_t delegateAdd;
    uintptr_t delegateRemove;

    // --- Multiplayer UI (guest join entry point) ---------------------------------
    // ZUIMultiplayerContext's invite handler queues a type-4 (join) request into
    // the UI start flow, exactly like accepting a platform invite.
    uintptr_t uiStateMachine;         // static pointer to the UI state machine
    size_t uiContextOffset;           // state machine: ZUIMultiplayerContext
    size_t uiContextSize;             // through its invite delegate list
    uintptr_t inviteHandler;

    // --- NAT warnings ---------------------------------------------------------------
    uintptr_t hostNatCheck;           // patched to return true
    uintptr_t natWarningPopup;        // patched to return

    BackendLayout backend;
    OnlineLayout online;
    CacheLayout menuCache;
};

// Calls visit(name, kind, value) for every field, in declaration order.
template <typename Self, typename Visit>
void ForEachField(Self& o, Visit&& visit) {
    visit("lobbyIdleVtable", FieldKind::Vtable, o.lobbyIdleVtable);
    visit("lobbyIdleUpdate", FieldKind::Code, o.lobbyIdleUpdate);
    visit("localHostVtable", FieldKind::Vtable, o.localHostVtable);
    visit("localHostEnter", FieldKind::Code, o.localHostEnter);
    visit("localHostExit", FieldKind::Code, o.localHostExit);
    visit("localHostUpdate", FieldKind::Code, o.localHostUpdate);
    visit("connectedVtable", FieldKind::Vtable, o.connectedVtable);
    visit("connectedEnter", FieldKind::Code, o.connectedEnter);
    visit("connectedExit", FieldKind::Code, o.connectedExit);
    visit("connectedUpdate", FieldKind::Code, o.connectedUpdate);
    visit("connectedStateConstructor", FieldKind::Code, o.connectedStateConstructor);
    visit("multiplayerIdleVtable", FieldKind::Vtable, o.multiplayerIdleVtable);
    visit("multiplayerIdleEnter", FieldKind::Code, o.multiplayerIdleEnter);
    visit("lobbyContext", FieldKind::Field, o.lobbyContext);
    visit("lobbyRequest", FieldKind::Field, o.lobbyRequest);
    visit("lobbyDataDelegates", FieldKind::Field, o.lobbyDataDelegates);
    visit("lobbyDataProviders", FieldKind::Field, o.lobbyDataProviders);
    visit("networkStatePointer", FieldKind::Data, o.networkStatePointer);
    visit("networkState", FieldKind::Field, o.networkState);
    visit("networkStateFlag", FieldKind::Field, o.networkStateFlag);
    visit("networkConnectingVtable", FieldKind::Vtable, o.networkConnectingVtable);
    visit("networkConnectingEnter", FieldKind::Code, o.networkConnectingEnter);
    visit("networkConnectedVtable", FieldKind::Vtable, o.networkConnectedVtable);
    visit("networkConnectedEnter", FieldKind::Code, o.networkConnectedEnter);
    visit("rakPeerVtable", FieldKind::Vtable, o.rakPeerVtable);
    visit("rakPeerStartup", FieldKind::Code, o.rakPeerStartup);
    visit("rakPeerSockets", FieldKind::Field, o.rakPeerSockets);
    visit("rakNetSocketVtable", FieldKind::Vtable, o.rakNetSocketVtable);
    visit("socketOverride", FieldKind::Field, o.socketOverride);
    visit("epicSocketOverrideVtable", FieldKind::Vtable, o.epicSocketOverrideVtable);
    visit("replicaManagerVtable", FieldKind::Vtable, o.replicaManagerVtable);
    visit("replicaOnNewConnection", FieldKind::Code, o.replicaOnNewConnection);
    visit("replicaAutoCreate", FieldKind::Field, o.replicaAutoCreate);
    visit("replicaWorld", FieldKind::Field, o.replicaWorld);
    visit("replicaWorldCount", FieldKind::Field, o.replicaWorldCount);
    visit("replicaConnectionGuid", FieldKind::Field, o.replicaConnectionGuid);
    visit("networkObject", FieldKind::Data, o.networkObject);
    visit("networkSessionActive", FieldKind::Field, o.networkSessionActive);
    visit("delegateAdd", FieldKind::Code, o.delegateAdd);
    visit("delegateRemove", FieldKind::Code, o.delegateRemove);
    visit("uiStateMachine", FieldKind::Data, o.uiStateMachine);
    visit("uiContextOffset", FieldKind::Field, o.uiContextOffset);
    visit("uiContextSize", FieldKind::Field, o.uiContextSize);
    visit("inviteHandler", FieldKind::Code, o.inviteHandler);
    visit("hostNatCheck", FieldKind::Code, o.hostNatCheck);
    visit("natWarningPopup", FieldKind::Code, o.natWarningPopup);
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

// Builds checked in game, newest last. The scanner copies the fields it cannot
// find (RakNet and replica internals, uiContextSize) from the newest entry.
inline constexpr KnownBuild<Offsets> kKnownBuilds[] = {
    {"3.300.1.0", "d5faf22ce8128d8cc9b849ec2598fd70172012c320b9bcf81aa784df4a093fe8", {
        .lobbyIdleVtable = 0x1f371b8,
        .lobbyIdleUpdate = 0x100e8a0,
        .localHostVtable = 0x1f38310,
        .localHostEnter = 0x101b2c0,
        .localHostExit = 0x101b3a0,
        .localHostUpdate = 0x101b220,
        .connectedVtable = 0x1f3a1b8,
        .connectedEnter = 0x1022a00,
        .connectedExit = 0x1022f60,
        .connectedUpdate = 0x113e10,
        .connectedStateConstructor = 0x101b4e0,
        .multiplayerIdleVtable = 0x1eba368,
        .multiplayerIdleEnter = 0xd4c170,
        .lobbyContext = 0x20,
        .lobbyRequest = 0x50,
        .lobbyDataDelegates = 0x150,
        .lobbyDataProviders = 0x170,
        .networkStatePointer = 0x3192fc0,
        .networkState = 0x20,
        .networkStateFlag = 0xa0,
        .networkConnectingVtable = 0x1f37d40,
        .networkConnectingEnter = 0x10184e0,
        .networkConnectedVtable = 0x1f37bc8,
        .networkConnectedEnter = 0x1019ed0,
        .rakPeerVtable = 0x1f502c8,
        .rakPeerStartup = 0x113a690,
        .rakPeerSockets = 0x5a8,
        .rakNetSocketVtable = 0x1f50a10,
        .socketOverride = 0x80,
        .epicSocketOverrideVtable = 0x1f3a000,
        .replicaManagerVtable = 0x1f39b30,
        .replicaOnNewConnection = 0x1155e90,
        .replicaAutoCreate = 0x38,
        .replicaWorld = 0x50,
        .replicaWorldCount = 0x8,
        .replicaConnectionGuid = 0x20,
        .networkObject = 0x3192fb0,
        .networkSessionActive = 0x13,
        .delegateAdd = 0x69ba0,
        .delegateRemove = 0x5ec30,
        .uiStateMachine = 0x31590d8,
        .uiContextOffset = 0x80,
        .uiContextSize = 0x3c0,
        .inviteHandler = 0xb7fb60,
        .hostNatCheck = 0xc57af0,
        .natWarningPopup = 0xd4d730,
        .backend = {
            .domain = 0x236bce8,
            .auth1 = 0xcc763c,
            .auth2 = 0xcc7672,
            .pin = 0xffda8d,
            .format = 0x1ed9b98,
            .length = 0xcee3ad,
            .repositoryCheck = 0x3c18fc8,
            .skipDynamicResources = 0x3c18fe8,
            .skipDynamicResourcesInit = 0x16100,
        },
        .online = {
            .request = 0x315bce0,
            .loginReason = 0x315bd20,
            .state = 0x315b778,
            .triggerFlowUpdate = 0xd29f30,
            .disconnectedCheck = 0xd30500,
            .login = 0xa9bec0,
        },
        .menuCache = {
            .clearSceneSite = 0xb1b25,
            .cache = 0x3159140,
            .clear = 0xa856f0,
        },
    }},
};

} // namespace ghost::epic
