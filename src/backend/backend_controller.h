#pragma once

#include "backend/backend_patch.h"
#include "backend/menu_cache.h"
#include "backend/online_session.h"
#include "backend/server_switch.h"
#include "backend/servers.h"

#include "Glacier/ZDelegate.h"

#include <atomic>
#include <cstddef>
#include <functional>
#include <mutex>
#include <string>

class IPluginInterface;
struct SGameUpdateEvent;

namespace ghost {

// The backend patch plus the server chosen in the panel's Settings, saved in
// the plugin's SDK settings (mods/crossghost.ini) as [general] server = <id>.
//
// The game reads its backend when it logs in. Patching before the first login
// (game start, title screen) is therefore enough. When the game is already
// logged in (CrossGhost enabled from the SDK's mod list, or another server
// chosen in Settings), a per-frame ServerSwitch logs the game out and in again
// on the main menu. When CrossGhost is disabled on the main menu, Stop()
// restores IOI's backend and a departure (departure.h) logs the game in to IOI
// the same way after the plugin is gone.
class BackendController {
public:
    BackendController(IPluginInterface& plugin, const BackendLayout& backend, const OnlineLayout& online,
        const CacheLayout& menuCache)
        : m_plugin(plugin), m_backendLayout(backend), m_onlineLayout(online), m_cacheLayout(menuCache) {}
    ~BackendController() { Stop(); }
    BackendController(const BackendController&) = delete;
    BackendController& operator=(const BackendController&) = delete;

    // Init: patches the backend if the game has not logged in yet.
    void Init();
    // OnEngineInitialized (game thread at startup, SDK UI thread when the mod
    // is enabled later): starts the per-frame switch. `roomBusy` reports an
    // open CrossGhost room; switching waits for it to close.
    void Start(std::function<bool()> roomBusy);
    // Plugin destructor: restores IOI's backend and, on the main menu, hands
    // the session to a departure that logs in to IOI. Idempotent.
    void Stop();

    // Settings panel (Apply): saves `server`, an index into kServers, and
    // switches to it.
    void Select(size_t server);

    size_t Selected() const { return m_selected.load(std::memory_order_acquire); }
    // A server choice takes effect without a restart.
    bool LiveSwitch() const;
    // Empty when Host and Join can use the backend; otherwise why not,
    // including a server switch in progress.
    std::string Blocker() const;
    // Settings: the result of the last server switch, else empty.
    std::string SwitchStatus() const;
    bool Switching() const;

private:
    void Load();
    bool ApplyNow();
    void OnFrameUpdate(const SGameUpdateEvent& event);
    void Perform(ServerSwitch::Action action, const std::string& origin);

    IPluginInterface& m_plugin;
    const BackendLayout m_backendLayout;
    const OnlineLayout m_onlineLayout;
    const CacheLayout m_cacheLayout;
    BackendPatch m_patch;
    OnlineSession m_session;
    MenuTemplateCache m_menuCache;
    std::once_flag m_loaded;
    std::atomic<size_t> m_selected{kDefaultServer};

    mutable std::mutex m_mutex;              // guards everything below
    size_t m_running = kDefaultServer;       // target of the backend patch
    ServerSwitch m_switch;
    std::string m_switchStatus;
    std::function<bool()> m_roomBusy;
    bool m_frameUpdate = false;
    bool m_stopped = false;
    std::atomic<int> m_inFrameUpdate{0};

    ZMemberDelegate<BackendController, void(const SGameUpdateEvent&)> m_delegate{this, &BackendController::OnFrameUpdate};
};

} // namespace ghost
