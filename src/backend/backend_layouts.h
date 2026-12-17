#pragma once

// Game addresses the backend code uses, the same for both storefronts. Each
// storefront's Offsets (epic_offsets.h, steam_offsets.h) holds one of each.
// All values are RVAs in HITMAN3.exe.

#include <cstdint>

namespace ghost {

// ZConfigInt name hashes (the same in every build) of the two config values
// the backend patch writes.
inline constexpr uint32_t kRepositoryCheckHash = 0x175293a7;
inline constexpr uint32_t kSkipDynamicResourcesHash = 0xf1232e50;

// Backend server patch sites (backend_patch.cpp).
struct BackendLayout {
    uintptr_t domain;    // ZConfigString with the backend host name (256-byte buffer)
    uintptr_t auth1;     // jne skipping the custom-backend authentication path
    uintptr_t auth2;     // je  skipping the custom-backend authentication path
    uintptr_t pin;       // jne enforcing IOI's certificate pin
    uintptr_t format;    // "https://{0}" URL format string
    uintptr_t length;    // length of that format string, an instruction operand
    uintptr_t repositoryCheck;   // ZConfigInt value; nonzero: online repository / dynamic resource
                                 // load failures end the login (ZOnlineManager::FetchOperationFailed)
    uintptr_t skipDynamicResources;       // ZConfigInt value; nonzero: ZUpdateDynamicResourcesState
                                          // reports success without downloading or mounting anything
    uintptr_t skipDynamicResourcesInit;   // that ZConfigInt's static initializer
};

// Online login and logout globals (online_session.cpp).
struct OnlineLayout {
    uintptr_t request;        // 0 logout, 1 login
    uintptr_t loginReason;
    uintptr_t state;          // ZOnlineManager + 0x18

    // Instructions that must encode those globals (RIP-relative), checked at load.
    uintptr_t triggerFlowUpdate;   // mov edx, [request]
    uintptr_t disconnectedCheck;   // cmp [request], 2 ... cmp [state], 5
    uintptr_t login;               // mov [loginReason], eax; mov [request], 1
};

// Main menu layout cache (menu_cache.cpp).
struct CacheLayout {
    uintptr_t clearSceneSite;   // in ZEntitySceneContext::ClearScene: mov byte [rcx+0xa8], 0; lea rcx, cache; call clear
    uintptr_t cache;            // ZPageTemplateCache instance (static)
    uintptr_t clear;            // ZPageTemplateCache::Clear
};

} // namespace ghost
