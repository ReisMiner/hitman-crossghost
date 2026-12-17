#include "scan/scan_shared.h"

#include "common/known_build.h"

#include <algorithm>
#include <string_view>
#include <tuple>
#include <vector>

namespace ghost::scan {
namespace {

using namespace std::string_view_literals;

// The multiplayer UI's constructor registers its invite handler with the
// invite delegate list (both builds, two identical copies):
//   lea rax, handler; mov [rsp+20h], rax; lea rdx, [rsp+20h]; mov [rsp+28h], rbp
//   lea rcx, list; mov [rsp+30h], rbp; mov [rsp+38h], rdi; call DelegateAdd
constexpr std::string_view kInviteRegistration =
    "48 8d 05 ?? ?? ?? ?? 48 89 44 24 20 48 8d 54 24 20 48 89 6c 24 28 "
    "48 8d 0d ?? ?? ?? ?? 48 89 6c 24 30 48 89 7c 24 38 e8 ?? ?? ?? ??";

void ScanLobby(Scanner& s, SharedOffsets& o) {
    const auto idle = s.Vtable(".?AVZLobbyIdle@@");
    Set(o.lobbyIdleVtable, idle);
    Set(o.lobbyIdleEnter, s.Slot(idle, kStateEnterSlot, "ZLobbyIdle::OnEnter"));
    const auto update = s.Slot(idle, kStateUpdateSlot, "ZLobbyIdle::Update");
    Set(o.lobbyIdleUpdate, update);
    // ZLobbyIdle::Update switches on the request: mov r8, [rcx+context];
    // mov r9, rcx; mov ecx, [r8+request]; sub ecx, 2 (create).
    if (const auto at = s.UniqueIn("ZLobbyIdle request read", "4c 8b 41 ?? 4c 8b c9 41 8b 48 ?? 83 e9 02", update, 0x20)) {
        o.lobbyContext = s.Byte(*at + 3);
        o.lobbyRequest = s.Byte(*at + 10);
    }

    const auto localHost = s.Vtable(".?AVZLobbyCreateLocalHost@@");
    Set(o.localHostVtable, localHost);
    const auto enter = s.Slot(localHost, kStateEnterSlot, "ZLobbyCreateLocalHost::OnEnter");
    Set(o.localHostEnter, enter);
    Set(o.localHostExit, s.Slot(localHost, kStateExitSlot, "ZLobbyCreateLocalHost::OnExit"));
    Set(o.localHostUpdate, s.Slot(localHost, kStateUpdateSlot, "ZLobbyCreateLocalHost::Update"));

    const auto connected = s.Vtable(".?AVZLobbyConnected@@");
    Set(o.connectedVtable, connected);
    Set(o.connectedEnter, s.Slot(connected, kStateEnterSlot, "ZLobbyConnected::OnEnter"));
    Set(o.connectedExit, s.Slot(connected, kStateExitSlot, "ZLobbyConnected::OnExit"));
    Set(o.connectedUpdate, s.Slot(connected, kStateUpdateSlot, "ZLobbyConnected::Update"));

    // LocalHost's OnEnter registers on the lobby context what CrossGhost also
    // uses: first a lobby-data provider, then a lobby-data write delegate.
    //   lea rax, fn; add rcx, list; ... call DelegateAdd
    if (!enter || o.delegateAdd == 0) return;
    const PeImage& image = s.Image();
    std::vector<uint32_t> lists;
    for (uint32_t at : image.Find(Pattern("48 8d 05 ?? ?? ?? ?? 48 81 c1 ?? ?? 00 00"), *enter, *enter + 0x100)) {
        for (uint32_t call : image.Find(Pattern("e8 ?? ?? ?? ??"), at + 14, at + 0x30)) {
            if (s.Target(call + 1, call + 5) == o.delegateAdd) {
                lists.push_back(s.U32(at + 10));
                break;
            }
        }
    }
    // ZLobbyConnected reads the host's key from the providers:
    //   lea r8, "HostPublicKey"; add rcx, providers
    std::vector<uint32_t> keyNames;
    for (uint32_t at : s.Strings("\0HostPublicKey\0"sv)) keyNames.push_back(at + 1);
    std::vector<uint32_t> providerReads;
    for (uint32_t at : image.FindInCode(Pattern("4c 8d 05 ?? ?? ?? ?? 48 81 c1 ?? ?? 00 00")))
        if (std::find(keyNames.begin(), keyNames.end(), s.Target(at + 3, at + 7)) != keyNames.end())
            providerReads.push_back(s.U32(at + 10));
    if (lists.size() != 2 || providerReads.size() != 1 || providerReads.front() != lists.front()) {
        s.Fail("lobby data lists: " + std::to_string(lists.size()) + " registrations, " +
            std::to_string(providerReads.size()) + " provider reads");
        return;
    }
    o.lobbyDataProviders = lists[0];
    o.lobbyDataDelegates = lists[1];
}

void ScanNetwork(Scanner& s, SharedOffsets& o) {
    // The game's own network disconnect:
    //   mov rax, [object]; mov byte [rax+14h], 1; mov rax, [state pointer]
    //   cmp dword [rax+state], 7; mov byte [rax+flag], 1; je; mov dword [rax+state], 7
    //   mov rax, [object]; cmp [rax+session active], r14b
    const auto at = s.Unique("network disconnect",
        "48 8b 05 ?? ?? ?? ?? c6 40 14 01 48 8b 05 ?? ?? ?? ?? 83 78 ?? 07 c6 80 ?? ?? ?? ?? 01 74 ?? "
        "c7 40 ?? 07 00 00 00 48 8b 05 ?? ?? ?? ?? 44 38 70 ??");
    if (!at) return;
    const uint32_t h = *at;
    if (s.Target(h + 41, h + 45) != s.Target(h + 3, h + 7) || s.Byte(h + 20) != s.Byte(h + 33)) {
        s.Fail("network disconnect: inconsistent site");
        return;
    }
    o.networkObject = s.Target(h + 3, h + 7);
    o.networkStatePointer = s.Target(h + 14, h + 18);
    o.networkState = s.Byte(h + 20);
    o.networkStateFlag = s.U32(h + 24);
    o.networkSessionActive = s.Byte(h + 48);
}

void ScanOnline(Scanner& s, OnlineLayout& o) {
    // ZTriggerFlowState update: switch on the online request.
    const auto trigger = s.Unique("online trigger flow update",
        "8b 15 ?? ?? ?? ?? 39 51 18 74 ?? 85 d2 74 ?? 83 ea 01 74 ?? 83 ea 01 74 ?? 83 fa 01 75 ?? b8 02");
    // ZDisconnectedState condition: request == 2, state > 5.
    const auto disconnected = s.Unique("online disconnected check",
        "48 8b 05 ?? ?? ?? ?? 80 78 08 00 74 09 83 3d ?? ?? ?? ?? 02 75 15 83 3d ?? ?? ?? ?? 05 7e 0c "
        "80 3d ?? ?? ?? ?? 00 75 03 b0 01 c3");
    // Go online with default options: login reason = options.0x50, request = 1.
    const auto login = s.Agreeing("online login", "41 8b 47 50 89 05 ?? ?? ?? ?? c7 05 ?? ?? ?? ?? 01 00 00 00",
        [&](uint32_t h) { return std::pair(s.Target(h + 6, h + 10), s.Target(h + 12, h + 20)); });
    if (!trigger || !disconnected || !login) return;
    const uint32_t request = s.Target(*login + 12, *login + 20);
    if (s.Target(*trigger + 2, *trigger + 6) != request || s.Target(*disconnected + 15, *disconnected + 20) != request) {
        s.Fail("online request: sites disagree");
        return;
    }
    o.request = request;
    o.loginReason = s.Target(*login + 6, *login + 10);
    o.state = s.Target(*disconnected + 24, *disconnected + 29);
    o.triggerFlowUpdate = *trigger;
    o.disconnectedCheck = *disconnected;
    o.login = *login;
}

void ScanMenuCache(Scanner& s, CacheLayout& o) {
    // ZEntitySceneContext::ClearScene: mov byte [rcx+0A8h], 0; lea rcx, cache; call clear
    const auto at = s.Unique("ClearScene template cache", "c6 81 a8 00 00 00 00 48 8d 0d ?? ?? ?? ?? e8 ?? ?? ?? ??");
    if (!at) return;
    const uint32_t clear = s.Target(*at + 15, *at + 19);
    const Pattern prologue("40 57 48 83 ec 20 48 8b f9 48 89 5c 24 30 48 83 c1 48 e8");
    const uint8_t* code = s.Image().At(clear, static_cast<uint32_t>(prologue.Size()));
    if (code == nullptr || !prologue.MatchesAt(code)) {
        s.Fail("ZPageTemplateCache::Clear: unexpected prologue");
        return;
    }
    o.clearSceneSite = *at;
    o.cache = s.Target(*at + 10, *at + 14);
    o.clear = clear;
}

// The LocalGhost patcher's signatures, also accepting already-patched bytes.
void ScanBackend(Scanner& s, BackendLayout& o) {
    if (const auto at = s.Unique("backend certificate pin", "0f 84 ?? fd ff ff 45 84 f6 ?? ?? ?? fd ff ff"))
        o.pin = *at + 9;
    Set(o.auth1, s.UniqueOf("backend authentication jump 1",
        {"75 08 48 83 f9 06 75 ec eb 22", "90 90 48 83 f9 06 75 ec eb 22"}));
    Set(o.auth2, s.UniqueOf("backend authentication jump 2",
        {"0f 84 c2 00 00 00 45 84 ed 0f 85", "90 90 90 90 90 90 45 84 ed 0f 85"}));
    // The ZConfigString initializer of the backend host name.
    if (const auto at = s.Unique("backend domain",
            "48 89 05 ?? ?? ?? ?? 48 8d 0d ?? ?? ?? ?? 48 83 c4 20 5b 48 ff 25 ?? ?? ?? 01"))
        o.domain = s.Target(*at + 10, *at + 14);

    std::vector<uint32_t> formats = s.Strings("https://{0}\0"sv);
    for (uint32_t at : s.Strings("http://{0}\0\0"sv)) formats.push_back(at);
    if (formats.size() == 1) o.format = formats.front();
    else s.Fail("backend URL format: " + std::to_string(formats.size()) + " found");
    if (const auto at = s.Unique("backend URL format length", "48 89 45 d7 41 b8 ?? 00 00 80 44 89 45 b7")) {
        const uint8_t length = s.Byte(*at + 6);
        if (length == 11 || length == 10) o.length = *at + 6;
        else s.Fail("backend URL format length: unexpected value");
    }

    if (const auto config = s.ConfigInt("repository check setting", kRepositoryCheckHash))
        o.repositoryCheck = config->second;
    if (const auto config = s.ConfigInt("skip dynamic resources setting", kSkipDynamicResourcesHash)) {
        o.skipDynamicResourcesInit = config->first;
        o.skipDynamicResources = config->second;
    }
}

} // namespace

void ScanShared(Scanner& s, SharedOffsets& o) {
    const auto registration = s.Agreeing("invite handler registration", kInviteRegistration, [&](uint32_t h) {
        return std::tuple(s.Target(h + 3, h + 7), s.Target(h + 25, h + 29), s.Target(h + 40, h + 44));
    });
    if (registration) {
        o.inviteHandler = s.Target(*registration + 3, *registration + 7);
        o.inviteDelegates = s.Target(*registration + 25, *registration + 29);
        o.delegateAdd = s.Target(*registration + 40, *registration + 44);
    }
    ScanLobby(s, o);
    ScanNetwork(s, o);
    ScanOnline(s, o.online);
    ScanMenuCache(s, o.menuCache);
    ScanBackend(s, o.backend);
}

} // namespace ghost::scan
