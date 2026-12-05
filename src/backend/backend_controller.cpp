#include "IModSDK.h"
#include "IPluginInterface.h"

#include "backend/backend_controller.h"
#include "net/room_client.h"

#include <string>
#include <string_view>

namespace ghost {
namespace {

// Lowercase on purpose: the SDK's ini writer lowercases names in
// mods/crossghost.ini while its in-memory lookup is case-sensitive, so
// mixed-case names never read back what was saved.
constexpr char kSection[] = "general";
constexpr char kKey[] = "server";

} // namespace

void BackendController::Load() {
    std::call_once(m_loaded, [this] {
        const ZString saved = m_plugin.GetSetting(kSection, kKey, "");
        for (size_t i = 0; i < kServers.size(); ++i)
            if (std::string_view(saved) == kServers[i].id) m_running = i;
        m_selected.store(m_running, std::memory_order_release);
        rooms::SetServerOrigin(std::string(kServers[m_running].origin));
    });
}

bool BackendController::Apply() {
    Load();
    return m_patch.Apply(m_store, std::string(kServers[m_running].origin));
}

void BackendController::Select(size_t server) {
    Load();
    if (server >= kServers.size()) return;
    m_plugin.SetSetting(kSection, kKey, std::string(kServers[server].id));
    m_selected.store(server, std::memory_order_release);
}

} // namespace ghost
