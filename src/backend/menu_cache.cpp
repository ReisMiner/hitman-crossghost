#include "backend/menu_cache.h"

#include "common/memory.h"
#include "epic/epic_offsets.h"
#include "steam/steam_offsets.h"

#include <cstdint>
#include <cstring>

namespace ghost {
namespace {

// The values are in the storefront offset headers.
struct CacheLayout {
    uintptr_t clearSceneSite;   // in ZEntitySceneContext::ClearScene: mov byte [rcx+0xa8], 0; lea rcx, cache; call clear
    uintptr_t cache;            // ZPageTemplateCache instance (static)
    uintptr_t clear;            // ZPageTemplateCache::Clear
};

constexpr CacheLayout kEpicCache{
    epic::rva::kClearScenePageCacheSite, epic::rva::kPageTemplateCache, epic::rva::kPageTemplateCacheClear};
constexpr CacheLayout kSteamCache{
    steam::rva::kClearScenePageCacheSite, steam::rva::kPageTemplateCache, steam::rva::kPageTemplateCacheClear};

constexpr uint8_t kSiteOpcodes[] = {0xc6, 0x81, 0xa8, 0x00, 0x00, 0x00, 0x00, 0x48, 0x8d, 0x0d};
// push rdi; sub rsp, 0x20; mov rdi, rcx; mov [rsp+0x30], rbx; add rcx, 0x48; call
constexpr uint8_t kClearPrologue[] = {0x40, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xf9, 0x48, 0x89, 0x5c,
    0x24, 0x30, 0x48, 0x83, 0xc1, 0x48, 0xe8};

int32_t Rel32(const uint8_t* at) {
    int32_t value = 0;
    std::memcpy(&value, at, sizeof(value));
    return value;
}

bool Verify(const CacheLayout& layout) {
    const auto* site = GameAddress<uint8_t>(layout.clearSceneSite);
    const auto* clear = GameAddress<uint8_t>(layout.clear);
    // site +0 mov (7 bytes), +7 lea rcx, [rip + rel32] (7 bytes), +14 call rel32 (5 bytes)
    if (!IsReadable(site, 19) || !IsReadable(clear, sizeof(kClearPrologue))) return false;
    if (std::memcmp(site, kSiteOpcodes, sizeof(kSiteOpcodes)) != 0 || site[14] != 0xe8) return false;
    if (std::memcmp(clear, kClearPrologue, sizeof(kClearPrologue)) != 0) return false;
    const uintptr_t site14 = layout.clearSceneSite + 14;
    return site14 + Rel32(site + 10) == layout.cache && site14 + 5 + Rel32(site + 15) == layout.clear;
}

} // namespace

bool MenuTemplateCache::Attach(Storefront store) {
    if (Attached()) return true;
    if (store == Storefront::Unsupported) return false;
    const CacheLayout& layout = store == Storefront::Epic ? kEpicCache : kSteamCache;
    if (!Verify(layout)) return false;
    m_cache = GameAddress(layout.cache);
    m_clear = GameFunction<ClearFn>(layout.clear);
    return true;
}

void MenuTemplateCache::Clear() {
    if (Attached()) m_clear(m_cache);
}

} // namespace ghost
