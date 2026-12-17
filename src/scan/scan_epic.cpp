#include "scan/scan.h"
#include "scan/scan_shared.h"
#include "scan/scanner.h"

#include <string_view>

namespace ghost::scan {
namespace {

using namespace std::string_view_literals;

// EOS host NAT check (whole function): returns whether the NAT type is at
// least the required one. Patched to return true.
constexpr std::string_view kHostNatCheck =
    "48 8b 0d ?? ?? ?? ?? 4c 8b 05 ?? ?? ?? ?? 48 8b c1 48 c1 e8 3e a8 01 74 1d 0f b6 c1 48 8d 15 ?? ?? ?? ?? "
    "48 8d 0c c2 48 2b ca 48 c1 f9 03 41 3b 48 60 0f 93 c0 c3 48 8b 0d ?? ?? ?? ?? 48 8b 15 ?? ?? ?? ?? "
    "48 2b ca 48 c1 f9 03 41 3b 48 60 0f 93 c0 c3";

// The popup that shows NETWORK_WARNING_NAT_CHECK; patched to return.
constexpr std::string_view kNatWarningPopup =
    "48 89 5c 24 18 57 48 83 ec 20 33 ff 48 8b d9 66 89 7c 24 30 e8 ?? ?? ?? ?? 45 33 c9 4c 8d 44 24 30 8d 57 30 "
    "48 8b 48 10 48 8b 01 ff 50 38 48 85 c0 74 34 c7 40 08 19 00 00 80 48 8d 0d ?? ?? ?? ??";

// The engine's delegate list removal (whole prologue up to its loop).
constexpr std::string_view kDelegateRemove =
    "48 89 5c 24 08 57 48 83 ec 20 4c 8b 41 10 33 ff 49 c1 e8 3e 48 8b d9 41 80 e0 01 0f 1f 44 00 00 45 84 c0 "
    "74 06 0f b6 43 10 eb 0b 48 8b 43 08 48 2b 03 48 c1 f8 05 3b f8 0f 83 ?? ?? ?? ?? 48 8b c3";

void ScanNetworkStates(Scanner& s, epic::Offsets& o) {
    const auto idle = s.Vtable(".?AVZMultiplayerIdle@@");
    Set(o.multiplayerIdleVtable, idle);
    Set(o.multiplayerIdleEnter, s.Slot(idle, kStateEnterSlot, "ZMultiplayerIdle::OnEnter"));
    const auto connecting = s.Vtable(".?AVZNetworkState_Connecting@@");
    Set(o.networkConnectingVtable, connecting);
    Set(o.networkConnectingEnter, s.Slot(connecting, kStateEnterSlot, "ZNetworkState_Connecting::OnEnter"));
    const auto connected = s.Vtable(".?AVZNetworkState_Connected@@");
    Set(o.networkConnectedVtable, connected);
    Set(o.networkConnectedEnter, s.Slot(connected, kStateEnterSlot, "ZNetworkState_Connected::OnEnter"));
}

void ScanRakNet(Scanner& s, epic::Offsets& o) {
    const auto peer = s.Vtable(".?AVRakPeer@RakNet@@");
    Set(o.rakPeerVtable, peer);
    const auto startup = s.Slot(peer, epic::kRakPeerStartupSlot, "RakPeer::Startup");
    // Startup begins by asking the socket layer to initialize:
    //   call [rax+78h]; test al, al; je; mov eax, 1
    if (s.UniqueIn("RakPeer::Startup", "ff 50 78 84 c0 74 ?? b8 01 00 00 00", startup, 0x40))
        o.rakPeerStartup = *startup;
    Set(o.rakNetSocketVtable, s.Vtable(".?AVRNS2_Windows@RakNet@@"));
    Set(o.epicSocketOverrideVtable, s.Vtable(".?AVEpicSocketOverride@@"));

    const auto replica = s.Vtable(".?AVZReplicaManager@@");
    Set(o.replicaManagerVtable, replica);
    const auto connection = s.Slot(replica, epic::kReplicaNewConnectionSlot, "ZReplicaManager::OnNewConnection");
    // push rbx; sub rsp, 30h; cmp byte [rcx+autoCreate], 0; mov rbx, rcx; je
    if (const auto at = s.UniqueIn("ZReplicaManager::OnNewConnection",
            "40 53 48 83 ec 30 80 79 ?? 00 48 8b d9 74", connection, 14)) {
        o.replicaOnNewConnection = *at;
        o.replicaAutoCreate = s.Byte(*at + 8);
    }
}

void ScanConnectedConstructor(Scanner& s, epic::Offsets& o) {
    // The state's factory is the only code that loads ZLobbyConnected's vtable
    // into rcx; it allocates the 0x28-byte state first.
    if (o.connectedVtable == 0) return;
    const auto refs = s.Image().FindRipReferences("48 8d 0d", static_cast<uint32_t>(o.connectedVtable));
    if (refs.size() != 1) {
        s.Fail("ZLobbyConnected constructor: " + std::to_string(refs.size()) + " vtable loads");
        return;
    }
    const auto start = s.Image().FunctionStart(refs.front());
    if (!start) {
        s.Fail("ZLobbyConnected constructor: no function entry");
        return;
    }
    if (s.UniqueIn("ZLobbyConnected constructor allocation", "ba 28 00 00 00", start, refs.front() - *start))
        o.connectedStateConstructor = *start;
}

void ScanNat(Scanner& s, epic::Offsets& o) {
    Set(o.hostNatCheck, s.Unique("host NAT check", kHostNatCheck));
    if (const auto at = s.Unique("NAT warning popup", kNatWarningPopup)) {
        if (s.IsString(s.Target(*at + 61, *at + 65), "NETWORK_WARNING_NAT_CHECK\0"sv)) o.natWarningPopup = *at;
        else s.Fail("NAT warning popup: shows another warning");
    }
}

void ScanUi(Scanner& s, epic::Offsets& o) {
    // The UI invite handler forwards to the multiplayer context:
    //   mov rcx, [state machine]; mov rbx, rdx; sub rcx, -context; call
    if (const auto at = s.Unique("UI state machine", "48 8b 0d ?? ?? ?? ?? 48 8b da 48 83 e9 ?? e8")) {
        o.uiStateMachine = s.Target(*at + 3, *at + 7);
        o.uiContextOffset = static_cast<uint8_t>(-static_cast<int8_t>(s.Byte(*at + 13)));
    }
}

} // namespace

ScanResult<epic::Offsets> ScanEpic(const PeImage& image, const epic::Offsets& carried) {
    Scanner s(image);
    SharedOffsets shared;
    ScanShared(s, shared);

    epic::Offsets o{};
    o.lobbyIdleVtable = shared.lobbyIdleVtable;
    o.lobbyIdleUpdate = shared.lobbyIdleUpdate;
    o.localHostVtable = shared.localHostVtable;
    o.localHostEnter = shared.localHostEnter;
    o.localHostExit = shared.localHostExit;
    o.localHostUpdate = shared.localHostUpdate;
    o.connectedVtable = shared.connectedVtable;
    o.connectedEnter = shared.connectedEnter;
    o.connectedExit = shared.connectedExit;
    o.connectedUpdate = shared.connectedUpdate;
    o.lobbyContext = shared.lobbyContext;
    o.lobbyRequest = shared.lobbyRequest;
    o.lobbyDataDelegates = shared.lobbyDataDelegates;
    o.lobbyDataProviders = shared.lobbyDataProviders;
    o.networkStatePointer = shared.networkStatePointer;
    o.networkState = shared.networkState;
    o.networkStateFlag = shared.networkStateFlag;
    o.networkObject = shared.networkObject;
    o.networkSessionActive = shared.networkSessionActive;
    o.delegateAdd = shared.delegateAdd;
    o.inviteHandler = shared.inviteHandler;
    o.backend = shared.backend;
    o.online = shared.online;
    o.menuCache = shared.menuCache;

    ScanNetworkStates(s, o);
    ScanRakNet(s, o);
    ScanConnectedConstructor(s, o);
    Set(o.delegateRemove, s.Unique("DelegateRemove", kDelegateRemove));
    ScanNat(s, o);
    ScanUi(s, o);

    // No signature finds these; they have not changed in any build so far, and
    // CrossGhost checks the socket ones at run time before using them.
    o.rakPeerSockets = carried.rakPeerSockets;
    o.socketOverride = carried.socketOverride;
    o.replicaWorld = carried.replicaWorld;
    o.replicaWorldCount = carried.replicaWorldCount;
    o.replicaConnectionGuid = carried.replicaConnectionGuid;
    o.uiContextSize = carried.uiContextSize;

    Validate(image, o, s);
    return {o, s.Errors()};
}

} // namespace ghost::scan
