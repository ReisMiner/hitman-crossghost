#include "main_menu.h"


#include "Globals.h"
#include "Hooks.h"
#include "IPluginInterface.h"
#include "Glacier/ZModule.h"
#include "Glacier/ZScene.h"

#include <Windows.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cwctype>
#include <string_view>

namespace ghost {
namespace {

using LoadingStageHook = Hook<void(ZEntitySceneContext*, ESceneLoadingStage)>;
// The game's WinHTTP status handler: (request object, request handle, -, status, -, length).
using HttpCallbackHook = Hook<void(void*, void*, void*, int, void*, int)>;

constexpr std::string_view kMainMenuScene = "assembly:/_pro/scenes/frontend/mainmenu.entity";
constexpr std::wstring_view kHubPage = L"/profiles/page/hub";

std::atomic<bool> g_tracking{false};
std::atomic<bool> g_onMainMenu{false};  // main menu scene loaded and playing
std::atomic<bool> g_httpTracking{false};  // the HTTP hook is installed
std::atomic<bool> g_loggedIn{false};    // Hub page fetched; stays set for the session

bool IsMainMenuScene(const ZString& scene) {
    const std::string_view path(scene.c_str(), scene.size());
    return std::equal(path.begin(), path.end(), kMainMenuScene.begin(), kMainMenuScene.end(),
        [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; });
}

ZEntitySceneContext* PrimarySceneContext() {
    return Globals::Hitman5Module ? Globals::Hitman5Module->m_pEntitySceneContext : nullptr;
}

// Reads the scene from the context rather than LoadScene's parameters, which
// other mods (SkipIntro swaps Boot for MainMenu) may still rewrite after us.
void UpdateScene(ZEntitySceneContext* context, ESceneLoadingStage stage) {
    const bool onMenu = stage == ESceneLoadingStage::eLoading_ScenePlaying &&
        IsMainMenuScene(context->m_SceneInitParameters.m_SceneResource);
    g_onMainMenu.store(onMenu, std::memory_order_release);
}

HookResult<void> OnSetLoadingStage(void*, LoadingStageHook*, ZEntitySceneContext* context, ESceneLoadingStage stage) {
    if (context != nullptr && context == PrimarySceneContext()) {
        UpdateScene(context, stage);
    }
    return HookResult<void>(HookAction::Continue());
}

bool IsHubResponse(HINTERNET request) {
    DWORD code = 0, codeSize = sizeof(code);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &code, &codeSize, WINHTTP_NO_HEADER_INDEX) || code != 200)
        return false;
    wchar_t url[1024];
    DWORD urlSize = sizeof(url);
    if (!WinHttpQueryOption(request, WINHTTP_OPTION_URL, url, &urlSize)) return false;
    std::wstring_view path(url, urlSize / sizeof(wchar_t));
    path = path.substr(0, path.find(L'?'));
    return path.size() >= kHubPage.size() &&
        std::equal(path.end() - kHubPage.size(), path.end(), kHubPage.begin(),
            [](wchar_t a, wchar_t b) { return std::towlower(a) == b; });
}

HookResult<void> OnHttpCallback(void*, HttpCallbackHook*, void*, void* request, void*, int status, void*, int) {
    // One relaxed load per callback once logged in; one URL query per response before.
    if (status == WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE && !g_loggedIn.load(std::memory_order_relaxed)) {
        if (IsHubResponse(static_cast<HINTERNET>(request))) g_loggedIn.store(true, std::memory_order_release);
    }
    return HookResult<void>(HookAction::Continue());
}

} // namespace

void StartMainMenuTracking(IPluginInterface* plugin) {
    if (!Hooks::ZEntitySceneContext_SetLoadingStage || g_tracking.exchange(true)) return;
    Hooks::ZEntitySceneContext_SetLoadingStage->AddDetour(plugin, &OnSetLoadingStage);
    if (Hooks::Http_WinHttpCallback) {
        Hooks::Http_WinHttpCallback->AddDetour(plugin, &OnHttpCallback);
        g_httpTracking.store(true, std::memory_order_release);
    }
    SyncMainMenuState();
}

// Covers the plugin being loaded after the menu scene was already loaded.
void SyncMainMenuState() {
    if (ZEntitySceneContext* scene = PrimarySceneContext()) UpdateScene(scene, scene->m_LoadingStage);
}

void StopMainMenuTracking(IPluginInterface* plugin) {
    if (!g_tracking.exchange(false)) return;
    Hooks::ZEntitySceneContext_SetLoadingStage->RemoveDetoursWithContext(plugin);
    if (g_httpTracking.exchange(false)) Hooks::Http_WinHttpCallback->RemoveDetoursWithContext(plugin);
}

bool OnMainMenuScene() { return g_onMainMenu.load(std::memory_order_acquire); }

void ResetLoginTracking() { g_loggedIn.store(false, std::memory_order_release); }

const char* MainMenuBlocker() {
    if (!g_tracking.load(std::memory_order_acquire)) return nullptr;  // hooks unavailable: do not block
    if (!g_onMainMenu.load(std::memory_order_acquire)) return "Return to the main menu to host or join a room.";
    // Strict: on Epic the login screen shows before the game sends any HTTP
    // request (EOS signs in first), so "no traffic yet" must not count as ready.
    if (g_httpTracking.load(std::memory_order_acquire) && !g_loggedIn.load(std::memory_order_acquire))
        return "Waiting for the game to finish logging in.";
    return nullptr;
}

} // namespace ghost
