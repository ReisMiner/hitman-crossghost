#include "IModSDK.h"
#include "IPluginInterface.h"
#include "Globals.h"
#include "Glacier/EUpdateMode.h"
#include "Glacier/SGameUpdateEvent.h"
#include "Glacier/ZGameLoopManager.h"

#include "backend/backend_controller.h"

#include "backend/departure.h"
#include "main_menu.h"
#include "net/room_client.h"

#include <Windows.h>

#include <string>
#include <string_view>

namespace ghost {
namespace {

// Lowercase on purpose: the SDK's ini writer lowercases names in
// mods/crossghost.ini while its in-memory lookup is case-sensitive, so
// mixed-case names never read back what was saved.
constexpr char kSection[] = "general";
constexpr char kKey[] = "server";

constexpr int kFramePriority = 1;
constexpr EUpdateMode kFrameMode = EUpdateMode::eUpdateAlways;

} // namespace

void BackendController::Load() {
    std::call_once(m_loaded, [this] {
        const ZString saved = m_plugin.GetSetting(kSection, kKey, "");
        size_t server = kDefaultServer;
        for (size_t i = 0; i < kServers.size(); ++i)
            if (std::string_view(saved) == kServers[i].id) server = i;
        {
            std::lock_guard lock(m_mutex);
            m_running = server;
        }
        m_selected.store(server, std::memory_order_release);
        rooms::SetServerOrigin(std::string(kServers[server].origin));
        m_session.Attach(m_onlineLayout);
        m_menuCache.Attach(m_cacheLayout);
    });
}

bool BackendController::ApplyNow() {
    std::string origin;
    {
        std::lock_guard lock(m_mutex);
        if (m_stopped) return false;
        origin = kServers[m_running].origin;
    }
    return m_patch.Apply(m_backendLayout, origin);
}

void BackendController::Init() {
    Load();
    // At game start the game has not logged in yet, so patching is enough.
    // Otherwise Start() switches on the main menu.
    if (online_state::LoggedOut(m_session.State())) ApplyNow();
}

void BackendController::Start(std::function<bool()> roomBusy) {
    Load();
    bool registerUpdate = false;
    {
        std::lock_guard lock(m_mutex);
        if (m_stopped) return;
        m_roomBusy = std::move(roomBusy);
        registerUpdate = !m_frameUpdate && m_session.Attached() && Globals::GameLoopManager != nullptr;
        m_frameUpdate = m_frameUpdate || registerUpdate;
    }
    if (registerUpdate) Globals::GameLoopManager->RegisterFrameUpdate(m_delegate, kFramePriority, kFrameMode);

    if (m_patch.Applied()) return;
    // Not logged in yet, or no way to log in again: patch for the next login.
    if (online_state::LoggedOut(m_session.State()) || !LiveSwitch()) {
        ApplyNow();
        return;
    }
    // Enabled from the SDK's mod list while logged in to another backend.
    std::lock_guard lock(m_mutex);
    m_switchStatus.clear();
    m_switch.Request();
}

void BackendController::Stop() {
    bool unregisterUpdate = false;
    {
        std::lock_guard lock(m_mutex);
        if (m_stopped) return;
        m_stopped = true;
        unregisterUpdate = m_frameUpdate;
        m_frameUpdate = false;
    }
    if (unregisterUpdate && Globals::GameLoopManager != nullptr)
        Globals::GameLoopManager->UnregisterFrameUpdate(m_delegate, kFramePriority, kFrameMode);
    // A frame update that is already running finishes first.
    for (int i = 0; i < 1000 && m_inFrameUpdate.load(std::memory_order_acquire) != 0; ++i) Sleep(5);

    const bool patched = m_patch.Applied();
    const int32_t state = m_session.State();
    m_patch.Restore();
    // Logged in to a CrossGhost server on the main menu: a departure logs in to
    // IOI after the plugin is gone. Elsewhere (a mission, offline) the session
    // continues, and the game's next login uses IOI's backend.
    const bool onMenu = OnMainMenuScene();
    const bool relogin = patched && onMenu && !online_state::LoggedOut(state) && state != online_state::kOffline;
    if (relogin) departure::Begin(m_session, m_menuCache);
}

void BackendController::Select(size_t server) {
    Load();
    if (server >= kServers.size()) return;
    m_plugin.SetSetting(kSection, kKey, std::string(kServers[server].id));
    m_selected.store(server, std::memory_order_release);
    std::lock_guard lock(m_mutex);
    // Without a live switch the choice applies after a restart.
    if (m_stopped || !m_frameUpdate) return;
    m_running = server;
    rooms::SetServerOrigin(std::string(kServers[server].origin));
    m_switchStatus.clear();
    m_switch.Request();
}

bool BackendController::LiveSwitch() const {
    std::lock_guard lock(m_mutex);
    return m_frameUpdate;
}

bool BackendController::Switching() const {
    std::lock_guard lock(m_mutex);
    return m_switch.Active();
}

std::string BackendController::Blocker() const {
    {
        std::lock_guard lock(m_mutex);
        if (m_switch.Active()) return "Switching to " + kServers[m_running].Label() + ". " + m_switch.Reason();
    }
    return m_patch.Applied() ? std::string() : m_patch.Status();
}

std::string BackendController::SwitchStatus() const {
    std::lock_guard lock(m_mutex);
    return m_switchStatus;
}

void BackendController::OnFrameUpdate(const SGameUpdateEvent&) {
    m_inFrameUpdate.fetch_add(1, std::memory_order_acq_rel);
    struct Leave {
        std::atomic<int>& count;
        ~Leave() { count.fetch_sub(1, std::memory_order_acq_rel); }
    } leave{m_inFrameUpdate};

    ServerSwitch::Action action = ServerSwitch::Action::None;
    std::string origin;
    {
        std::lock_guard lock(m_mutex);
        if (m_stopped) return;
        if (!m_switch.Active()) return;
        ServerSwitch::Frame frame;
        frame.onlineState = m_session.State();
        frame.onMainMenu = OnMainMenuScene();
        frame.roomBusy = m_roomBusy && m_roomBusy();
        frame.nowMs = GetTickCount64();
        action = m_switch.Tick(frame);
        origin = kServers[m_running].origin;
        const std::string label = kServers[m_running].Label();
        if (m_switch.phase() == ServerSwitch::Phase::Done) m_switchStatus = "Using " + label + ".";
        if (m_switch.phase() == ServerSwitch::Phase::Failed)
            m_switchStatus = "Could not switch to " + label + ". " + m_switch.Reason();
    }
    Perform(action, origin);
}

void BackendController::Perform(ServerSwitch::Action action, const std::string& origin) {
    switch (action) {
        case ServerSwitch::Action::ApplyBackend:
            if (!m_patch.Apply(m_backendLayout, origin)) {
                std::lock_guard lock(m_mutex);
                m_switch.Fail(m_patch.Status());
                m_switchStatus = "Could not switch to " + kServers[m_running].Label() + ". " + m_switch.Reason();
            }
            break;
        case ServerSwitch::Action::Logout:
            // Menu layouts come from the server's files; without this the menu
            // keeps the previous server's tiles until a scene is unloaded.
            m_menuCache.Clear();
            ResetLoginTracking();
            m_session.Logout();
            break;
        case ServerSwitch::Action::Login:
            m_session.Login();
            break;
        case ServerSwitch::Action::None:
            break;
    }
}

} // namespace ghost
