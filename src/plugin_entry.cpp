// ZHMModSDK entry points. One DLL serves both storefronts: the running
// executable is identified (game_build.h: known builds by SHA-256, any other
// build by scanning it) and the matching implementation is returned directly,
// so the SDK owns its lifecycle, UI and settings.

#include "IModSDK.h"
#include "IPluginInterface.h"

#include "game_build.h"
#include "plugin_entry.h"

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

    void OnDrawMenu() override {
        if (ImGui::Begin("CrossGhost", nullptr, ImGuiWindowFlags_NoCollapse))
            ImGui::TextWrapped("%s", m_reason.c_str());
        ImGui::End();
    }

private:
    std::string m_reason;
};

IPluginInterface* CreatePlugin() {
    const GameBuild& build = CurrentGameBuild();
    switch (build.store) {
        case Storefront::Epic: return epic::CreatePlugin();
        case Storefront::Steam: return steam::CreatePlugin();
        default: break;
    }
    std::string reason = build.problem.empty() ? "Unsupported HITMAN version; no backend loaded." : build.problem;
    // The first few findings, for a bug report.
    constexpr size_t kShownErrors = 8;
    for (size_t i = 0; i < build.scanErrors.size() && i < kShownErrors; ++i) reason += "\n- " + build.scanErrors[i];
    if (build.scanErrors.size() > kShownErrors)
        reason += "\n- and " + std::to_string(build.scanErrors.size() - kShownErrors) + " more";
    return new UnsupportedPlugin(std::move(reason));
}

} // namespace

void PluginDeleted(IPluginInterface* plugin) {
    if (g_instance == plugin) g_instance = nullptr;
}

} // namespace ghost

extern "C" __declspec(dllexport) IPluginInterface* GetPluginInterface() {
    ghost::PinModule();
    if (ghost::g_instance == nullptr) ghost::g_instance = ghost::CreatePlugin();
    return ghost::g_instance;
}

extern "C" __declspec(dllexport) const char* CompiledSdkVersion() { return ZHMMODSDK_VER; }
extern "C" __declspec(dllexport) int CompiledSdkAbiVersion() { return ZHMMODSDK_ABI_VER; }
