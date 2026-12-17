#pragma once

// The game's ZPageTemplateCache: menu pages (hub, dashboard tiles, ...) parsed
// from the menu files each server sends at login. The game only empties it
// when a scene is cleared (ZEntitySceneContext::ClearScene) and when some page
// controllers navigate, so after logging in to another server the main menu
// keeps the previous server's layouts. ServerSwitch empties it before logging
// out, so the next pages are built from the new server's files.

#include "backend/backend_layouts.h"

namespace ghost {

class MenuTemplateCache {
public:
    // Checks that ClearScene still empties the cache where expected. Until it
    // succeeds Clear() does nothing.
    bool Attach(const CacheLayout& layout);
    bool Attached() const { return m_clear != nullptr; }

    // Game thread only, with no page loading (the switch runs on an idle main
    // menu). Same call as ClearScene makes.
    void Clear();

private:
    using ClearFn = void(__fastcall*)(void*);
    void* m_cache = nullptr;
    ClearFn m_clear = nullptr;
};

} // namespace ghost
