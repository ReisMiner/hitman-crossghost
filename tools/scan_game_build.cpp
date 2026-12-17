// Runs CrossGhost's offset scanner on HITMAN3.exe files, offline (nothing is
// executed; each file is mapped by hand).
//
//   CrossGhostScan [--quiet] [--loaded] HITMAN3.exe [more.exe ...]
//
// --loaded maps each file with the Windows loader instead (relocated, as in
// the game, but without resolving imports or running any of its code), so the
// scan reads it the way CrossGhost does in game.
//
// For each file it prints the storefront, version and SHA-256, every problem
// the scanner found, and a kKnownBuilds entry to paste into epic_offsets.h or
// steam_offsets.h. For a build already in the table it also compares every
// scanned field with the table. Exit code 0: every file scanned cleanly and
// matched its table entry, if it has one.

#include "game_build.h"
#include "common/sha256.h"
#include "scan/pe_image.h"
#include "scan/scan.h"

#include <Windows.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace ghost;

// The file laid out as the loader would map it, without relocations.
std::optional<std::vector<uint8_t>> MapImage(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::nullopt;
    const std::vector<uint8_t> raw((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (raw.size() < sizeof(IMAGE_DOS_HEADER)) return std::nullopt;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(raw.data());
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 ||
        size_t(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS64) > raw.size()) return std::nullopt;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(raw.data() + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
        return std::nullopt;
    std::vector<uint8_t> image(nt->OptionalHeader.SizeOfImage);
    const size_t headers = (std::min)(size_t(nt->OptionalHeader.SizeOfHeaders), (std::min)(raw.size(), image.size()));
    std::memcpy(image.data(), raw.data(), headers);
    const auto* sections = IMAGE_FIRST_SECTION(nt);
    for (size_t i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        const IMAGE_SECTION_HEADER& section = sections[i];
        const size_t size = (std::min)(section.SizeOfRawData, section.Misc.VirtualSize);
        if (size == 0) continue;
        if (size_t(section.PointerToRawData) + size > raw.size() || size_t(section.VirtualAddress) + size > image.size())
            return std::nullopt;
        std::memcpy(image.data() + section.VirtualAddress, raw.data() + section.PointerToRawData, size);
    }
    return image;
}

template <typename Offsets>
void PrintEntry(const std::string& version, const std::string& sha256, const Offsets& offsets) {
    std::printf("    {\"%s\", \"%s\", {\n", version.c_str(), sha256.c_str());
    std::string group;
    ForEachField(offsets, [&](const char* name, FieldKind kind, const auto& value) {
        std::string field = name;
        std::string member = field;
        if (const size_t dot = field.find('.'); dot != std::string::npos) {
            const std::string owner = field.substr(0, dot);
            member = field.substr(dot + 1);
            if (owner != group) {
                if (!group.empty()) std::printf("        },\n");
                std::printf("        .%s = {\n", owner.c_str());
                group = owner;
            }
            std::printf("            ");
        } else {
            std::printf("        ");
        }
        if (kind == FieldKind::Slot) std::printf(".%s = %zu,\n", member.c_str(), size_t(value));
        else std::printf(".%s = 0x%zx,\n", member.c_str(), size_t(value));
    });
    if (!group.empty()) std::printf("        },\n");
    std::printf("    }},\n");
}

// Number of fields where the scan disagrees with the table.
template <typename Offsets>
int Compare(const Offsets& scanned, const Offsets& known) {
    std::vector<size_t> table;
    ForEachField(known, [&](const char*, FieldKind, const auto& value) { table.push_back(size_t(value)); });
    int mismatches = 0;
    size_t index = 0;
    ForEachField(scanned, [&](const char* name, FieldKind, const auto& value) {
        if (size_t(value) != table[index]) {
            std::printf("  MISMATCH %s: scanned 0x%zx, table 0x%zx\n", name, size_t(value), table[index]);
            ++mismatches;
        }
        ++index;
    });
    return mismatches;
}

template <typename Offsets, size_t N>
bool Report(const scan::ScanResult<Offsets>& result, const KnownBuild<Offsets> (&builds)[N],
    const std::string& version, const std::string& sha256, bool quiet) {
    for (const std::string& error : result.errors) std::printf("  ERROR %s\n", error.c_str());
    if (!result.Ok()) {
        std::printf("  scan FAILED: %zu problem%s\n", result.errors.size(), result.errors.size() == 1 ? "" : "s");
        return false;
    }
    if (const auto* known = FindKnownBuild(builds, sha256)) {
        const int mismatches = Compare(result.offsets, known->offsets);
        std::printf("  known build %s: %s\n", std::string(known->version).c_str(),
            mismatches == 0 ? "every scanned field matches the table" : "the scan DISAGREES with the table");
        if (mismatches != 0) return false;
        if (quiet) return true;
    } else {
        std::printf("  not in kKnownBuilds; scan clean%s\n", quiet ? "" : ". Table entry:");
    }
    if (!quiet) PrintEntry(version, sha256, result.offsets);
    return true;
}

// Unloads a module mapped by LoadLibraryEx.
struct LoadedModule {
    HMODULE module = nullptr;
    ~LoadedModule() {
        if (module != nullptr) FreeLibrary(module);
    }
};

bool ScanFile(const std::filesystem::path& path, bool quiet, bool loaded) {
    std::printf("%s%s\n", path.string().c_str(), loaded ? " (loaded)" : "");
    std::string sha256;
    std::optional<std::vector<uint8_t>> mapped;
    LoadedModule module;
    std::optional<scan::PeImage> image;
    if (loaded) {
        module.module = LoadLibraryExW(path.wstring().c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
        if (module.module != nullptr) image = scan::PeImage::FromLoaded(module.module);
    } else {
        mapped = MapImage(path);
        if (mapped) image = scan::PeImage::FromMapped(mapped->data(), mapped->size());
    }
    if (!image || !Sha256File(path.wstring(), sha256)) {
        std::printf("  ERROR cannot read it as an x64 executable\n");
        return false;
    }
    const std::string version = ReadFileVersion(path.wstring().c_str());
    const Storefront store = DetectStorefront(*image);
    std::printf("  %s, version %s, sha256 %s\n",
        store == Storefront::Epic ? "Epic" : store == Storefront::Steam ? "Steam" : "unknown storefront",
        version.empty() ? "?" : version.c_str(), sha256.c_str());

    const ULONGLONG start = GetTickCount64();
    bool ok = false;
    if (store == Storefront::Epic) {
        const auto result = scan::ScanEpic(*image, std::rbegin(epic::kKnownBuilds)->offsets);
        std::printf("  scanned in %llu ms\n", GetTickCount64() - start);
        ok = Report(result, epic::kKnownBuilds, version, sha256, quiet);
    } else if (store == Storefront::Steam) {
        const auto result = scan::ScanSteam(*image);
        std::printf("  scanned in %llu ms\n", GetTickCount64() - start);
        ok = Report(result, steam::kKnownBuilds, version, sha256, quiet);
    }

    // What CrossGhost would do with this executable (game_build.cpp).
    const GameBuild build = IdentifyGameBuild(&*image, sha256, version);
    if (build.store == Storefront::Unsupported)
        std::printf("  in game: CrossGhost stays off: %s\n", build.problem.c_str());
    else
        std::printf("  in game: CrossGhost runs on %s\n",
            build.scanned ? "the scanned offsets" : "its kKnownBuilds entry");
    return ok;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    bool quiet = false, loaded = false;
    std::vector<std::filesystem::path> files;
    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"--quiet") == 0) quiet = true;
        else if (std::wcscmp(argv[i], L"--loaded") == 0) loaded = true;
        else files.emplace_back(argv[i]);
    }
    if (files.empty()) {
        std::fprintf(stderr, "usage: CrossGhostScan [--quiet] [--loaded] HITMAN3.exe [more.exe ...]\n");
        return 2;
    }
    bool ok = true;
    for (const auto& file : files) ok = ScanFile(file, quiet, loaded) && ok;
    return ok ? 0 : 1;
}
