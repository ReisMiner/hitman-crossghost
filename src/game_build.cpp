#include "game_build.h"

#include "common/sha256.h"
#include "scan/pe_image.h"
#include "scan/scan.h"

#include <Windows.h>

#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace ghost {
namespace {

constexpr DWORD kFixedFileInfoSignature = 0xfeef04bd;

GameBuild ResolveRunningBuild() {
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::string sha256;
    if (length == 0 || length >= MAX_PATH || !Sha256File(path, sha256) || sha256.empty()) {
        GameBuild build;
        build.problem = "Could not identify HITMAN executable; no backend loaded.";
        return build;
    }
    const auto image = scan::PeImage::FromLoaded(GetModuleHandleW(nullptr));
    return IdentifyGameBuild(image ? &*image : nullptr, std::move(sha256), ReadFileVersion(path));
}

} // namespace

const GameBuild& CurrentGameBuild() {
    static const GameBuild build = ResolveRunningBuild();
    return build;
}

std::string ScannedBuildNote() {
    const GameBuild& build = CurrentGameBuild();
    if (!build.scanned) return {};
    return "HITMAN " + (build.version.empty() ? std::string("(unknown version)") : build.version) +
        " is newer than this CrossGhost. It found the game's addresses by scanning, which has not been "
        "tested on this version; if something does not work, look for a CrossGhost update.";
}

Storefront DetectStorefront(const scan::PeImage& image) {
    const bool steam = image.ImportsDll("steam_api64.dll");
    const bool epic = image.ImportsDll("EOSSDK-Win64-Shipping.dll");
    if (steam == epic) return Storefront::Unsupported;
    return steam ? Storefront::Steam : Storefront::Epic;
}

GameBuild IdentifyGameBuild(const scan::PeImage* image, std::string sha256, std::string version) {
    GameBuild build;
    build.sha256 = std::move(sha256);
    build.version = std::move(version);
    if (const auto* known = FindKnownBuild(epic::kKnownBuilds, build.sha256)) {
        build.store = Storefront::Epic;
        build.epic = known->offsets;
        return build;
    }
    if (const auto* known = FindKnownBuild(steam::kKnownBuilds, build.sha256)) {
        build.store = Storefront::Steam;
        build.steam = known->offsets;
        return build;
    }

    const std::string name = build.version.empty() ? "This HITMAN version" : "HITMAN " + build.version;
    if (image == nullptr) {
        build.problem = name + " is not a known build, and its code could not be read; no backend loaded.";
        return build;
    }
    const Storefront store = DetectStorefront(*image);
    if (store == Storefront::Unsupported) {
        build.problem = name + " is neither the Epic nor the Steam build; no backend loaded.";
        return build;
    }
    build.scanned = true;
    if (store == Storefront::Epic) {
        auto result = scan::ScanEpic(*image, std::rbegin(epic::kKnownBuilds)->offsets);
        if (result.Ok()) {
            build.store = store;
            build.epic = result.offsets;
            return build;
        }
        build.scanErrors = std::move(result.errors);
    } else {
        auto result = scan::ScanSteam(*image);
        if (result.Ok()) {
            build.store = store;
            build.steam = result.offsets;
            return build;
        }
        build.scanErrors = std::move(result.errors);
    }
    const size_t count = build.scanErrors.size();
    build.problem = name + " is not a known build, and CrossGhost could not find everything it needs in it (" +
        std::to_string(count) + (count == 1 ? " problem" : " problems") + "). It needs an update; no backend loaded.";
    return build;
}

std::string ReadFileVersion(const wchar_t* path) {
    const DWORD size = GetFileVersionInfoSizeW(path, nullptr);
    if (size == 0) return {};
    std::vector<uint8_t> bytes(size);
    VS_FIXEDFILEINFO* version = nullptr;
    UINT fixedSize = 0;
    if (!GetFileVersionInfoW(path, 0, size, bytes.data()) ||
        !VerQueryValueW(bytes.data(), L"\\", reinterpret_cast<void**>(&version), &fixedSize) ||
        fixedSize < sizeof(*version) || version->dwSignature != kFixedFileInfoSignature) return {};
    return std::to_string(HIWORD(version->dwFileVersionMS)) + "." + std::to_string(LOWORD(version->dwFileVersionMS)) +
        "." + std::to_string(HIWORD(version->dwFileVersionLS)) + "." + std::to_string(LOWORD(version->dwFileVersionLS));
}

} // namespace ghost
