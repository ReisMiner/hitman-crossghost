#pragma once

#include "backend/backend_patch.h"
#include "backend/servers.h"

#include <atomic>
#include <cstddef>
#include <mutex>
#include <string>

class IPluginInterface;

namespace ghost {

// The backend patch plus the server chosen in the panel's Settings, saved in
// the plugin's SDK settings (mods/crossghost.ini) as [general] server = <id>.
// The saved server is read once at startup; a new choice applies after a
// game restart.
class BackendController {
public:
    BackendController(IPluginInterface& plugin, Storefront store) : m_plugin(plugin), m_store(store) {}

    // Game thread (Init, OnEngineInitialized). Points the game backend and the
    // room client at the server saved at startup. Idempotent.
    bool Apply();
    // Settings panel (Apply): saves `server`, an index into kServers, for the
    // next start.
    void Select(size_t server);

    // The saved choice; differs from the running server until a restart.
    size_t Selected() const { return m_selected.load(std::memory_order_acquire); }
    std::string Status() const { return m_patch.Status(); }

private:
    void Load();

    IPluginInterface& m_plugin;
    const Storefront m_store;
    BackendPatch m_patch;
    std::once_flag m_loaded;
    size_t m_running = kDefaultServer;   // set once by Load
    std::atomic<size_t> m_selected{kDefaultServer};
};

} // namespace ghost
