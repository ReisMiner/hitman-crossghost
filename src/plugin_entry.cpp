// ZHMModSDK entry points. One DLL serves both storefronts: the running
// executable is identified by SHA-256 and the matching implementation is
// returned directly, so the SDK owns its lifecycle, UI and settings.

#include "IModSDK.h"
#include "IPluginInterface.h"

#include "game_build.h"
#include "plugin_entry.h"
#include "update/update_check.h"

#include <Windows.h>

#include <string>
#include <utility>

namespace ghost {
namespace {

IPluginInterface* g_instance = nullptr;   // SDK UI thread only

// The DLL stays loaded until the game exits, also once it is disabled in the
// SDK's mod list: in testing, the game froze and closed itself seconds after
// CrossGhost unloaded mid-session, and never while it stayed loaded. Disabling
// still removes every hook and patch (the plugins' destructors), and enabling
// it again gets this DLL with its globals as that shutdown left them.
void PinModule() {
    static bool pinned = false;   // SDK UI thread only
    if (pinned) return;
    HMODULE module = nullptr;
    pinned = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                 reinterpret_cast<LPCWSTR>(&PinModule), &module) != FALSE;
}

class UnsupportedPlugin final : public IPluginInterface {
public:
    explicit UnsupportedPlugin(std::string reason) : m_reason(std::move(reason)) {}
    ~UnsupportedPlugin() override { PluginDeleted(this); }

    // An unsupported game build is when a newer CrossGhost matters most.
    void OnDrawUI(bool hasFocus) override { update::DrawNotice(hasFocus); }

    void OnDrawMenu() override {
        if (ImGui::Begin("CrossGhost", nullptr, ImGuiWindowFlags_NoCollapse))
            ImGui::TextWrapped("%s", m_reason.c_str());
        ImGui::End();
    }

private:
    std::string m_reason;
};

IPluginInterface* CreatePlugin() {
    if (GameExecutableSha256().empty())
        return new UnsupportedPlugin("Could not identify HITMAN executable; no backend loaded.");
    switch (DetectStorefront()) {
        case Storefront::Epic: return epic::CreatePlugin();
        case Storefront::Steam: return steam::CreatePlugin();
        default: return new UnsupportedPlugin("Unsupported HITMAN version; no backend loaded.");
    }
}

} // namespace

void PluginDeleted(IPluginInterface* plugin) {
    if (g_instance == plugin) g_instance = nullptr;
}

} // namespace ghost

extern "C" __declspec(dllexport) IPluginInterface* GetPluginInterface() {
    ghost::PinModule();
    ghost::update::StartCheck();
    if (ghost::g_instance == nullptr) ghost::g_instance = ghost::CreatePlugin();
    return ghost::g_instance;
}

extern "C" __declspec(dllexport) const char* CompiledSdkVersion() { return ZHMMODSDK_VER; }
extern "C" __declspec(dllexport) int CompiledSdkAbiVersion() { return ZHMMODSDK_ABI_VER; }
