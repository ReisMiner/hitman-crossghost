#pragma once

// Identifies the running HITMAN executable. Every offset in this project is
// only valid for these exact HITMAN 3.300.0.0 builds (2026-11-26 patch).

#include <string>
#include <string_view>

namespace ghost {

inline constexpr std::string_view kEpicSha256 =
    "4e2dfc5c8894be15b49bb2f034d069f3359fa9dcd31cdbb3879c84fc07b5701a";
inline constexpr std::string_view kSteamSha256 =
    "cdf33ee65c0cd511632428c768fe83916a6f943de7a290096ae7f999afc1d74e";

inline constexpr char kGameVersion[] = "3.300.0.0";

enum class Storefront { Unsupported, Epic, Steam };

constexpr Storefront IdentifyStorefront(std::string_view executableSha256) {
    if (executableSha256 == kEpicSha256) return Storefront::Epic;
    if (executableSha256 == kSteamSha256) return Storefront::Steam;
    return Storefront::Unsupported;
}

// SHA-256 of HITMAN3.exe in lowercase hex, or empty if it cannot be read.
// Computed once; hashing the executable takes a moment.
const std::string& GameExecutableSha256();

inline Storefront DetectStorefront() { return IdentifyStorefront(GameExecutableSha256()); }

} // namespace ghost
