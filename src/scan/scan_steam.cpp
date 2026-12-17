#include "scan/scan.h"
#include "scan/scan_shared.h"
#include "scan/scanner.h"

#include <string_view>

namespace ghost::scan {
namespace {

using namespace std::string_view_literals;

// ZLobbyConnected publishes the host's public key:
//   mov rbx, [rax+provider]; mov rax, [network object]; cmp byte [rax+13h], 0; je
//   cmp byte [rax+11h], 1; jne; mov rax, [rbx]; mov rcx, rbx; call [rax+HasKey]
//   test al, al; je; mov rax, [rbx]; mov rcx, rbx; call [rax+GetKey]; lea rcx, "HostPublicKey"
constexpr std::string_view kHostPublicKey =
    "48 8b 98 ?? ?? ?? ?? 48 8b 05 ?? ?? ?? ?? 80 78 13 00 0f 84 ?? ?? ?? ?? 80 78 11 01 0f 85 ?? ?? ?? ?? "
    "48 8b 03 48 8b cb ff 50 ?? 84 c0 0f 84 ?? ?? ?? ?? 48 8b 03 48 8b cb ff 50 ?? 48 8d 0d ?? ?? ?? ??";

constexpr std::string_view kKeyToString =
    "48 89 74 24 18 57 48 83 ec 40 48 8b 42 10 48 8b fa 48 8b d0 48 8b f1 48 c1 ea 3e";

void ScanLobbyJoin(Scanner& s, steam::Offsets& o) {
    const auto join = s.Vtable(".?AVZLobbyJoin@@");
    Set(o.lobbyJoinVtable, join);
    const auto enter = s.Slot(join, kStateEnterSlot, "ZLobbyJoin::OnEnter");
    Set(o.lobbyJoinEnter, enter);
    Set(o.lobbyJoinExit, s.Slot(join, kStateExitSlot, "ZLobbyJoin::OnExit"));
    // OnEnter registers its LobbyEnter_t callback (k_iCallback 504):
    //   lea rax, callback; mov [rbp+38h], rbp; mov edx, 1F8h
    if (const auto at = s.FirstIn("ZLobbyJoin LobbyEnter callback", "48 8d 05 ?? ?? ?? ?? 48 89 6d 38 ba f8 01 00 00",
            enter, 0x100))
        o.lobbyJoinOnLobbyEnter = s.Target(*at + 3, *at + 7);
}

void ScanInvites(Scanner& s, steam::Offsets& o) {
    const auto manager = s.Vtable(".?AVZGameLobbyManagerSteam@@");
    Set(o.steamLobbyManagerVtable, manager);
    Set(o.inviteDispatcher, s.Slot(manager, steam::kInviteDispatcherSlot, "ZGameLobbyManagerSteam invite dispatcher"));
    Set(o.openInviteDialog, s.Slot(manager, steam::kOpenInviteDialogSlot, "ZGameLobbyManagerSteam::OpenInviteDialog"));
}

void ScanHostKey(Scanner& s, steam::Offsets& o) {
    if (const auto at = s.Unique("host public key", kHostPublicKey)) {
        if (!s.IsString(s.Target(*at + 63, *at + 67), "HostPublicKey\0"sv)) {
            s.Fail("host public key: publishes another field");
        } else if (s.Byte(*at + 42) % 8 != 0 || s.Byte(*at + 59) % 8 != 0) {
            s.Fail("host public key: unaligned vtable call");
        } else {
            o.networkKeyProvider = s.U32(*at + 3);
            o.keyProviderHasKeySlot = s.Byte(*at + 42) / 8;
            o.keyProviderGetKeySlot = s.Byte(*at + 59) / 8;
        }
    }
    Set(o.keyToString, s.Unique("key to string", kKeyToString));
}

} // namespace

ScanResult<steam::Offsets> ScanSteam(const PeImage& image) {
    Scanner s(image);
    SharedOffsets shared;
    ScanShared(s, shared);

    steam::Offsets o{};
    o.lobbyIdleVtable = shared.lobbyIdleVtable;
    o.lobbyIdleEnter = shared.lobbyIdleEnter;
    o.lobbyIdleUpdate = shared.lobbyIdleUpdate;
    o.lobbyConnectedVtable = shared.connectedVtable;
    o.lobbyConnectedEnter = shared.connectedEnter;
    o.localHostVtable = shared.localHostVtable;
    o.localHostEnter = shared.localHostEnter;
    o.localHostExit = shared.localHostExit;
    o.lobbyContext = shared.lobbyContext;
    o.lobbyRequest = shared.lobbyRequest;
    o.lobbyDataDelegates = shared.lobbyDataDelegates;
    o.inviteDelegates = shared.inviteDelegates;
    o.uiInviteHandler = shared.inviteHandler;
    o.networkContextPointer = shared.networkStatePointer;
    o.delegateAdd = shared.delegateAdd;
    o.backend = shared.backend;
    o.online = shared.online;
    o.menuCache = shared.menuCache;

    ScanLobbyJoin(s, o);
    ScanInvites(s, o);
    ScanHostKey(s, o);
    if (const auto slot = image.ImportSlot("steam_api64.dll", "SteamAPI_RunCallbacks"))
        o.steamApiRunCallbacksImport = *slot;
    else
        s.Fail("SteamAPI_RunCallbacks: not imported");
    o.codeStart = image.Text().rva;
    o.codeEnd = image.Text().rva + image.Text().size;

    Validate(image, o, s);
    return {o, s.Errors()};
}

} // namespace ghost::scan
