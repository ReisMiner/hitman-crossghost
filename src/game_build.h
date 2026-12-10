#pragma once

// Identifies the running HITMAN executable by the hashes in the storefront
// offset headers; every offset there is only valid for that exact build.

#include "epic/epic_offsets.h"
#include "steam/steam_offsets.h"

#include <string>
#include <string_view>

namespace ghost {

enum class Storefront { Unsupported, Epic, Steam };

constexpr Storefront IdentifyStorefront(std::string_view executableSha256) {
    if (executableSha256 == epic::kExecutableSha256) return Storefront::Epic;
    if (executableSha256 == steam::kExecutableSha256) return Storefront::Steam;
    return Storefront::Unsupported;
}

// SHA-256 of HITMAN3.exe in lowercase hex, or empty if it cannot be read.
// Computed once; hashing the executable takes a moment.
const std::string& GameExecutableSha256();

inline Storefront DetectStorefront() { return IdentifyStorefront(GameExecutableSha256()); }

} // namespace ghost
