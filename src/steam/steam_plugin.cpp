// Steam build: hosting and joining cross-store lobbies, and the plugin object.
//
// Hosting: "create lobby" (Steam) is rewritten to "local host" (plain RakNet).
// Lobby-data writes and the host's public key are published to the host proxy,
// and the room relay carries the guest's RakNet traffic to it.
//
// Joining: after fetching the host's metadata through the room tunnel, the
// Steam lobby shim (steam_lobby_shim.h) fakes Steam lobby 0 and the plugin
// dispatches a native "accept invite" for it. The game then runs its normal
// Steam join flow against the fake lobby.

#include "IModSDK.h"
#include "IPluginInterface.h"
#include "Glacier/ZString.h"

#include "backend/backend_controller.h"
#include "common/memory.h"
#include "common/native_lobby.h"
#include "game_maps.h"
#include "main_menu.h"
#include "net/deferred_room_close.h"
#include "net/host_proxy.h"
#include "net/metadata_fetcher.h"
#include "net/room_client.h"
#include "plugin_entry.h"
#include "steam/steam_lobby_shim.h"
#include "game_build.h"
#include "ui/room_panel.h"

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace ghost::steam {
namespace {

// Lobby state fields of this build (common/native_lobby.h).
lobby::Fields Lobby() {
    const Offsets& o = GameOffsets();
    return {o.lobbyContext, o.lobbyRequest, o.lobbyDataDelegates};
}

using VoidMethod = void(__fastcall*)(void*);
using UpdateMethod = void*(__fastcall*)(void*, void*);
using RunCallbacks = void(__cdecl*)();

constexpr uint16_t kHostProxyPort = 30001;

rooms::Client g_room;
DeferredRoomClose g_roomClose;
net::MetadataFetcher g_metadata;
std::atomic<bool> g_hooksInstalled{false};

// The panel's notice: only what the player must act on, such as a refused or
// failed join. The room status line shows progress, as in the Epic build.
std::mutex g_statusMutex;
std::string g_status;

void SetStatus(const std::string& message) {
    std::lock_guard lock(g_statusMutex);
    g_status = message;
}

std::string GetStatus() {
    std::lock_guard lock(g_statusMutex);
    return g_status;
}

// Host state.
std::atomic<bool> g_hostActive{false};      // a LocalHost lobby is running
std::atomic<bool> g_hostLobbyReady{false};  // the lobby reached Connected
std::string g_hostKey;                      // published once captured

// Guest state. g_joinRequested/g_requestedCode come from the UI thread; the
// rest is only touched on the game thread (SteamAPI_RunCallbacks).
std::atomic<bool> g_joinBusy{false};
std::atomic<bool> g_joinRequested{false};
std::mutex g_codeMutex;
std::string g_requestedCode;
bool g_waitingForRoom = false;
std::string g_tunnelEndpoint;
void* g_pendingLobbyEnter = nullptr;        // ZLobbyJoin waiting for LobbyEnter_t

struct Hooks {
    PointerHook lobbyIdleEnter;
    PointerHook lobbyIdleUpdate;
    PointerHook lobbyJoinEnter;
    PointerHook lobbyJoinExit;
    PointerHook lobbyConnectedEnter;
    PointerHook localHostEnter;
    PointerHook localHostExit;
    PointerHook openInviteDialog;
    PointerHook runCallbacks;

    std::vector<PointerHook*> All() {
        return {&lobbyIdleEnter, &lobbyIdleUpdate, &lobbyJoinEnter, &lobbyJoinExit, &lobbyConnectedEnter,
            &localHostEnter, &localHostExit, &openInviteDialog, &runCallbacks};
    }
} g_hooks;

// --- Shared ---------------------------------------------------------------------

// Returns to the idle state: closes the room, the fake lobby and any fetch.
void ResetSession() {
    g_roomClose.Clear();
    g_room.Cancel();
    g_waitingForRoom = false;
    g_pendingLobbyEnter = nullptr;
    shim::Deactivate();
    g_hostActive.store(false, std::memory_order_release);
    g_hostLobbyReady.store(false, std::memory_order_release);
    g_hostKey.clear();
    g_metadata.Stop();
    g_joinBusy.store(false, std::memory_order_release);
}

// --- Hosting ----------------------------------------------------------------------

bool IsGameCode(const void* pointer) {
    const auto address = reinterpret_cast<uintptr_t>(pointer);
    return address >= GameBase() + GameOffsets().codeStart && address < GameBase() + GameOffsets().codeEnd;
}

// Reads the host's RakNet public key from the network context's key provider
// (+0xb0) and publishes it as HostPublicKey.
bool PublishKeyFromProvider(void* networkContext) {
    void* provider = networkContext != nullptr ? ReadPointer(FieldPointer<void>(networkContext, GameOffsets().networkKeyProvider)) : nullptr;
    void** vtable = provider != nullptr ? static_cast<void**>(ReadPointer(provider)) : nullptr;
    const size_t hasKeySlot = GameOffsets().keyProviderHasKeySlot;
    const size_t getKeySlot = GameOffsets().keyProviderGetKeySlot;
    const size_t slotCount = (hasKeySlot > getKeySlot ? hasKeySlot : getKeySlot) + 1;
    if (vtable == nullptr || !IsReadable(vtable, slotCount * sizeof(void*))) return false;
    if (!IsGameCode(vtable[hasKeySlot]) || !IsGameCode(vtable[getKeySlot])) return false;

    using HasKey = bool(__fastcall*)(void*);
    using GetKey = void*(__fastcall*)(void*);
    using KeyToString = void(__fastcall*)(void*, void*);
    if (!reinterpret_cast<HasKey>(vtable[hasKeySlot])(provider)) return false;
    void* key = reinterpret_cast<GetKey>(vtable[getKeySlot])(provider);
    if (key == nullptr || !IsReadable(key, 24)) return false;

    alignas(16) GameString text = {};
    GameFunction<KeyToString>(GameOffsets().keyToString)(&text, key);
    const uint32_t length = text.length & 0x3fffffffu;
    if (text.chars == nullptr || length == 0 || length > 4096 || !IsReadable(text.chars, length)) return false;
    g_hostKey.assign(text.chars, length);
    if (g_hostKey.size() > metadata::kMaxValue) {
        g_hostKey.clear();
        return false;
    }
    PublishHostLobbyField("HostPublicKey", g_hostKey);
    return true;
}

// Retries every 500 ms until the key is available.
void TryPublishHostKey() {
    if (!g_hostActive.load(std::memory_order_acquire) || !g_hostKey.empty()) return;
    static uint64_t lastAttempt = 0;
    const uint64_t now = GetTickCount64();
    if (lastAttempt != 0 && now - lastAttempt < 500) return;
    lastAttempt = now;
    // Only the network manager owns the connected key provider; don't probe
    // the lobby state's +0xb0 before the network state exists.
    PublishKeyFromProvider(ReadPointer(GameAddress(GameOffsets().networkContextPointer)));
}

void __fastcall ObserveHostLobbyWrite(void*, void* key, void* value) {
    if (!g_hostActive.load(std::memory_order_acquire)) return;
    std::string keyText, valueText;
    if (ReadGameString(key, keyText) && ReadGameString(value, valueText)) PublishHostLobbyField(keyText, valueText);
}

void ObserveHostLobby(void* state) {
    void* context = lobby::Context(Lobby(), state);
    void* delegates = context != nullptr ? FieldPointer<void>(context, Lobby().dataDelegates) : nullptr;
    if (delegates == nullptr || !IsReadable(delegates, 24)) return;
    lobby::Delegate observer{reinterpret_cast<uintptr_t>(&ObserveHostLobbyWrite), 0, 0, reinterpret_cast<uintptr_t>(state)};
    GameFunction<lobby::DelegateListFn>(GameOffsets().delegateAdd)(delegates, &observer);
}

void __fastcall LocalHostEnterDetour(void* self) {
    g_roomClose.Clear();
    g_room.Cancel();
    g_hostKey.clear();
    BeginHostLobby();
    ResetHostProxyPeer();
    PublishHostLobbyField("HostGameVersion", CurrentGameBuild().version);
    g_hooks.localHostEnter.Original<VoidMethod>()(self);
    g_hostActive.store(true, std::memory_order_release);
    ObserveHostLobby(self);
}

void __fastcall LocalHostExitDetour(void* self) {
    g_hostActive.store(false, std::memory_order_release);
    EndHostLobby();
    g_roomClose.Schedule();
    g_hooks.localHostExit.Original<VoidMethod>()(self);
}

// Room codes replace Steam invites, and a local-host lobby has no Steam lobby
// to invite to, so never open the overlay invite dialog.
void __fastcall OpenInviteDialogDetour(void*) {}

// --- Joining ----------------------------------------------------------------------

// The UI's invite handler is registered once the Ghost Mode menu has been opened.
bool InviteHandlerReady() {
    const uintptr_t list = GameBase() + GameOffsets().inviteDelegates;
    if (!IsReadable(reinterpret_cast<void*>(list), 32)) return false;
    const uint64_t flags = *reinterpret_cast<uint64_t*>(list + 16);
    const uintptr_t begin = *reinterpret_cast<uintptr_t*>(list);
    const uintptr_t end = *reinterpret_cast<uintptr_t*>(list + 8);
    // Small delegate lists are stored inline (flag bit 62, count in the low byte).
    const bool inlined = (flags & (uint64_t(1) << 62)) != 0;
    if (!inlined && (end < begin || end - begin > 32 * 64)) return false;
    const size_t count = inlined ? flags & 0xff : (end - begin) / 32;
    if (count == 0 || count > 64 || (inlined && count > 1)) return false;
    const uintptr_t entries = inlined ? list : begin;
    if (!IsReadable(reinterpret_cast<void*>(entries), count * 32)) return false;
    for (size_t i = 0; i < count; ++i) {
        const uintptr_t entry = entries + i * 32;
        if (*reinterpret_cast<uintptr_t*>(entry) == GameBase() + GameOffsets().uiInviteHandler &&
            *reinterpret_cast<uintptr_t*>(entry + 24) != 0) return true;
    }
    return false;
}

// Accepts a native invite to the shim's lobby 0. The dispatcher ignores its
// first argument and forwards the lobby id and (empty) details to the UI.
void DispatchInvite() {
    ZString lobbyId(std::string_view("0"));
    ZString details[2] = {ZString(std::string_view("")), ZString(std::string_view(""))};
    using Dispatch = void(__fastcall*)(void*, ZString*, ZString*);
    GameFunction<Dispatch>(GameOffsets().inviteDispatcher)(nullptr, &lobbyId, details);
}

void StartMetadataFetch() {
    if (!InviteHandlerReady()) {
        SetStatus("Open the Ghost Mode menu before joining.");
        ResetSession();
        return;
    }
    std::string error;
    if (!g_metadata.Start(g_tunnelEndpoint, error)) {
        SetStatus("Could not join. Try again.");
        ResetSession();
        return;
    }
}

void PollMetadata() {
    metadata::Fields fields;
    switch (g_metadata.Poll(fields)) {
        case net::MetadataFetcher::Progress::Pending:
        case net::MetadataFetcher::Progress::WaitingChanged:
            return;
        case net::MetadataFetcher::Progress::TimedOut:
            SetStatus("The host's lobby did not respond. Try again.");
            ResetSession();
            return;
        case net::MetadataFetcher::Progress::Ready:
            break;
    }
    // The game greys out maps this account does not own, but a room's map is
    // the host's choice. The server cannot check Steam guests: unlike the Epic
    // build, the Steam build never reports its DLC (SetClientEntitlements).
    if (const SteamDlc dlc = SteamDlcForMap(fields); dlc.app != 0 && !shim::OwnsApp(dlc.app)) {
        SetStatus("Join refused: this room's map needs " + std::string(dlc.name) +
            ", which this Steam account does not own.");
        ResetSession();
        return;
    }
    // The host's own address is not reachable; the game must use the tunnel.
    fields["HostAddress"] = g_tunnelEndpoint;
    if (!shim::Install() || !shim::OpenRelay(g_metadata.Endpoint())) {
        SetStatus("Could not join. Restart the game and try again.");
        ResetSession();
        return;
    }
    shim::Activate(std::move(fields));
    DispatchInvite();
}

// Delivers Steam's LobbyEnter_t (success) for lobby 0 to ZLobbyJoin. Steam
// itself never sends it because the lobby does not exist.
void DeliverPendingLobbyEnter() {
    void* state = g_pendingLobbyEnter;
    if (state == nullptr) return;
    g_pendingLobbyEnter = nullptr;
    // ZLobbyJoin::OnExit clears the pointer if the state left before this tick.
    if (!shim::Active() || !IsReadable(state, 8) || *static_cast<uintptr_t*>(state) != GameBase() + GameOffsets().lobbyJoinVtable)
        return;
    alignas(8) uint8_t lobbyEnter[24] = {};
    *reinterpret_cast<uint64_t*>(lobbyEnter) = shim::kLobbyId;
    *reinterpret_cast<uint32_t*>(lobbyEnter + 16) = 1;   // k_EChatRoomEnterResponseSuccess
    GameFunction<void(__fastcall*)(void*, void*)>(GameOffsets().lobbyJoinOnLobbyEnter)(state, lobbyEnter);
}

void TickJoin() {
    if (g_joinRequested.exchange(false, std::memory_order_acq_rel)) {
        std::string code;
        { std::lock_guard lock(g_codeMutex); code = g_requestedCode; }
        if (!InviteHandlerReady()) {
            SetStatus("Open the Ghost Mode menu before joining.");
            ResetSession();
        } else if (!g_room.Start(false, code, kHostProxyPort, {}, "steam")) {
            SetStatus("Previous room is closing. Try again shortly.");
            ResetSession();
        } else {
            g_waitingForRoom = true;
        }
    }
    if (g_waitingForRoom) {
        const auto room = g_room.Get();
        if (room.state == rooms::State::Ready) {
            g_waitingForRoom = false;
            g_tunnelEndpoint = room.localEndpoint;
            StartMetadataFetch();
        } else if (room.state == rooms::State::Failed || room.state == rooms::State::Idle) {
            ResetSession();
        }
    }
    PollMetadata();
    DeliverPendingLobbyEnter();
}

// --- Game hooks ---------------------------------------------------------------------

void __cdecl RunCallbacksDetour() {
    g_hooks.runCallbacks.Original<RunCallbacks>()();
    g_roomClose.Tick(g_room);
    TryPublishHostKey();
    TickJoin();
}

void __fastcall LobbyIdleEnterDetour(void* self) {
    const bool joined = shim::Active();
    const bool hosted = g_hostActive.load();
    if (joined || hosted) ResetSession();
    g_hooks.lobbyIdleEnter.Original<VoidMethod>()(self);
}

void* __fastcall LobbyIdleUpdateDetour(void* self, void* transition) {
    if (!g_hostActive.load() && !shim::Active()) {
        if (int* request = lobby::RequestField(Lobby(), self); request != nullptr && *request == lobby::kCreate)
            *request = lobby::kLocalHost;
    }
    return g_hooks.lobbyIdleUpdate.Original<UpdateMethod>()(self, transition);
}

void __fastcall LobbyJoinEnterDetour(void* self) {
    g_hooks.lobbyJoinEnter.Original<VoidMethod>()(self);
    if (shim::Active()) g_pendingLobbyEnter = self;
}

void __fastcall LobbyJoinExitDetour(void* self) {
    if (g_pendingLobbyEnter == self) g_pendingLobbyEnter = nullptr;
    g_hooks.lobbyJoinExit.Original<VoidMethod>()(self);
}

void __fastcall LobbyConnectedEnterDetour(void* self) {
    g_hooks.lobbyConnectedEnter.Original<VoidMethod>()(self);
    if (g_hostActive.load()) {
        TryPublishHostKey();
        SetHostLobbyTransportReady();
        g_hostLobbyReady.store(true, std::memory_order_release);
    }
}

bool InstallHooks() {
    struct Spec { PointerHook& hook; uintptr_t vtable; size_t slot; uintptr_t expected; void* detour; };
    const Offsets& o = GameOffsets();
    const Spec specs[] = {
        {g_hooks.lobbyIdleEnter, o.lobbyIdleVtable, kStateEnterSlot, o.lobbyIdleEnter, &LobbyIdleEnterDetour},
        {g_hooks.lobbyIdleUpdate, o.lobbyIdleVtable, kStateUpdateSlot, o.lobbyIdleUpdate, &LobbyIdleUpdateDetour},
        {g_hooks.lobbyJoinEnter, o.lobbyJoinVtable, kStateEnterSlot, o.lobbyJoinEnter, &LobbyJoinEnterDetour},
        {g_hooks.lobbyJoinExit, o.lobbyJoinVtable, kStateExitSlot, o.lobbyJoinExit, &LobbyJoinExitDetour},
        {g_hooks.lobbyConnectedEnter, o.lobbyConnectedVtable, kStateEnterSlot, o.lobbyConnectedEnter, &LobbyConnectedEnterDetour},
        {g_hooks.localHostEnter, o.localHostVtable, kStateEnterSlot, o.localHostEnter, &LocalHostEnterDetour},
        {g_hooks.localHostExit, o.localHostVtable, kStateExitSlot, o.localHostExit, &LocalHostExitDetour},
        {g_hooks.openInviteDialog, o.steamLobbyManagerVtable, kOpenInviteDialogSlot, o.openInviteDialog, &OpenInviteDialogDetour},
    };
    bool ok = true;
    for (const Spec& spec : specs) ok = ok && HookVtableSlot(spec.hook, spec.vtable, spec.slot, spec.expected, spec.detour);

    // The game thread calls SteamAPI_RunCallbacks every frame; it drives our tick.
    HMODULE steamApi = GetModuleHandleW(L"steam_api64.dll");
    void* runCallbacks = steamApi ? reinterpret_cast<void*>(GetProcAddress(steamApi, "SteamAPI_RunCallbacks")) : nullptr;
    ok = ok && runCallbacks != nullptr &&
        g_hooks.runCallbacks.Install(GameAddress<void*>(GameOffsets().steamApiRunCallbacksImport),
            reinterpret_cast<void*>(&RunCallbacksDetour), runCallbacks);

    if (!ok) for (PointerHook* hook : g_hooks.All()) hook->Restore();
    g_hooksInstalled.store(ok, std::memory_order_release);
    return ok;
}

class SteamPlugin final : public IPluginInterface {
public:
    ~SteamPlugin() override {
        m_backend.Stop();
        StopMainMenuTracking(this);
        for (PointerHook* hook : g_hooks.All()) hook->Restore();
        g_hooksInstalled.store(false);   // enabling CrossGhost again installs them again
        shim::Uninstall();
        ResetSession();
        g_room.Stop();
        // Its thread runs this DLL's code, and a running std::thread destroyed at
        // unload ends the process.
        StopHostProxy();
        PluginDeleted(this);
    }

    void Init() override {
        m_backend.Init();
        StartMainMenuTracking(this);
        // Steam's local-host lobby uses RakNet on UDP 30000, which the room
        // client reaches through this loopback proxy when hosting.
        StartHostProxy(kHostProxyPort);
    }

    void OnEngineInitialized() override {
        SyncMainMenuState();
        m_backend.Start([] {
            return g_joinBusy.load(std::memory_order_acquire) || rooms::IsBusy(g_room.Get().state);
        });
        if (!g_hooksInstalled.load()) InstallHooks();
    }

    void OnDrawMenu() override {
        const bool hooks = g_hooksInstalled.load();
        ui::RoomPanelState panel;
        panel.backendError = m_backend.Blocker();
        panel.buildNote = ScannedBuildNote();
        const bool backendReady = panel.backendError.empty();
        panel.room = g_room.Get();
        const bool busy = g_joinBusy.load(std::memory_order_acquire) || rooms::IsBusy(panel.room.state);
        const char* menuBlocker = MainMenuBlocker();
        panel.canHost = !menuBlocker && !busy && backendReady && hooks && g_hostLobbyReady.load() && IsHostLobbyReady();
        panel.canJoin = !menuBlocker && !busy && backendReady && hooks;
        panel.notice = hooks ? GetStatus() : "Unsupported game version; crossplay is disabled.";
        if (hooks && !busy && menuBlocker) panel.notice = menuBlocker;
        else if (hooks && !busy && !panel.canHost && panel.notice.empty()) panel.notice = HostLobbyBlocker();
        panel.showClose = busy;

        panel.savedServer = m_backend.Selected();
        panel.liveServerSwitch = m_backend.LiveSwitch();
        panel.canChangeServer = !busy && !m_backend.Switching();
        panel.serverStatus = m_backend.SwitchStatus();

        std::string code;
        size_t server = 0;
        switch (ui::DrawRoomPanel(panel, code, server)) {
            case ui::RoomPanelAction::Host:
                SetStatus(g_room.Start(true, {}, kHostProxyPort, {}, "steam")
                    ? "" : "Previous room is closing. Try again shortly.");
                break;
            case ui::RoomPanelAction::Join:
                { std::lock_guard lock(g_codeMutex); g_requestedCode = code; }
                SetStatus("");
                g_joinBusy.store(true, std::memory_order_release);
                g_joinRequested.store(true, std::memory_order_release);
                break;
            case ui::RoomPanelAction::Close:
                g_room.Cancel();
                g_joinBusy.store(false);
                break;
            case ui::RoomPanelAction::SaveServer:
                m_backend.Select(server);
                break;
            case ui::RoomPanelAction::None:
                break;
        }
    }

private:
    BackendController m_backend{*this, GameOffsets().backend, GameOffsets().online, GameOffsets().menuCache};
};

} // namespace

IPluginInterface* CreatePlugin() { return new SteamPlugin(); }

} // namespace ghost::steam
