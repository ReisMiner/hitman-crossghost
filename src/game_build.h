#pragma once

// Identifies the running HITMAN3.exe and gets the offsets CrossGhost uses in
// it: a build listed in kKnownBuilds (epic_offsets.h, steam_offsets.h) uses
// its table entry; any other build is scanned for them (src/scan/). If the
// scan cannot find and check every offset, CrossGhost stays off.

#include "epic/epic_offsets.h"
#include "steam/steam_offsets.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace ghost {

namespace scan {
class PeImage;
}

enum class Storefront { Unsupported, Epic, Steam };

struct GameBuild {
    Storefront store = Storefront::Unsupported;
    std::string version;    // file version, e.g. "3.300.1.0"; empty if unreadable
    std::string sha256;     // of HITMAN3.exe, lowercase hex; empty if unreadable
    bool scanned = false;   // the offsets come from the scanner, not kKnownBuilds
    // store == Unsupported: why, for the panel, and the scanner's findings.
    std::string problem;
    std::vector<std::string> scanErrors;
    epic::Offsets epic{};     // valid when store == Epic
    steam::Offsets steam{};   // valid when store == Steam
};

// The running build, identified (and scanned if unknown) on first use, which
// takes a moment. Not from DllMain or static initializers.
const GameBuild& CurrentGameBuild();

// For the panel: empty for a known build, else a note that the offsets were
// found by scanning.
std::string ScannedBuildNote();

namespace epic {
inline const Offsets& GameOffsets() { return CurrentGameBuild().epic; }
}
namespace steam {
inline const Offsets& GameOffsets() { return CurrentGameBuild().steam; }
}

// --- Parts, also used by the scan tool and tests ----------------------------------

template <typename Offsets, size_t N>
const KnownBuild<Offsets>* FindKnownBuild(const KnownBuild<Offsets> (&builds)[N], std::string_view sha256) {
    for (const KnownBuild<Offsets>& build : builds)
        if (build.sha256 == sha256) return &build;
    return nullptr;
}

// The storefront an executable was built for, from the platform SDK it imports.
Storefront DetectStorefront(const scan::PeImage& image);

// kKnownBuilds by hash, else the scanner on `image` (none: unknown builds fail).
GameBuild IdentifyGameBuild(const scan::PeImage* image, std::string sha256, std::string version);

// File version of an executable as "a.b.c.d", or empty.
std::string ReadFileVersion(const wchar_t* path);

} // namespace ghost
