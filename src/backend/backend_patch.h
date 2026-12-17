#pragma once

#include "backend/backend_layouts.h"

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace ghost {

// Points HITMAN's online backend at a CrossGhost server by patching the game's
// backend configuration in memory. Replaces the external LocalGhost patcher.
//
// Every patch site is signature-checked before anything is written, and all
// patches are reverted by Restore() and when this object is destroyed (SDK
// unload).
//
// The patch also makes the game skip its dynamic resources update while it
// uses a CrossGhost server. That update downloads a resource package from the
// backend and mounts it, and the game cannot swap a mounted package within a
// session ("Dynamic resources have changed within the same session"). The
// CrossGhost servers only send an empty placeholder package, so without the
// skip a CrossGhost login replaced IOI's package and IOI's item data no longer
// loaded after switching back (failed sync, frozen loadout screen).
//
// The game reads the patched configuration when it logs in, so a change only
// reaches a running session after the next login (see ServerSwitch).
class BackendPatch {
public:
    ~BackendPatch();
    BackendPatch() = default;
    BackendPatch(const BackendPatch&) = delete;
    BackendPatch& operator=(const BackendPatch&) = delete;

    // Points the backend at `origin`. Applying the origin already in place does
    // nothing; another origin replaces it. On failure nothing stays patched.
    bool Apply(const BackendLayout& layout, const std::string& origin);
    // Puts IOI's backend configuration back.
    void Restore();
    bool Applied() const;
    std::string Status() const;

private:
    struct Patch {
        void* address;
        std::vector<uint8_t> original;
        std::vector<uint8_t> installed;
    };

    void RestoreLocked();

    std::vector<Patch> m_patches;
    std::string m_origin;   // origin of m_patches
    mutable std::mutex m_mutex;
    std::string m_status = "Backend not configured";
};

} // namespace ghost
