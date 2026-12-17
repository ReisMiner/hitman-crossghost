// The offset scanner's building blocks (src/scan/) on a small synthetic PE
// image: signatures, RTTI vtables, function starts, imports and the Scanner
// rules. The scan-installed-games test runs the full scanner on real games.

#include "game_build.h"
#include "scan/pe_image.h"
#include "scan/scanner.h"

#include <Windows.h>

#include <cstring>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using ghost::scan::Pattern;
using ghost::scan::PeImage;
using ghost::scan::Scanner;

void Require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

constexpr uint64_t kImageBase = 0x140000000;
constexpr uint32_t kImageSize = 0x6000;
// Section layout: .text 0x1000, .rdata 0x2000, .data 0x3000, .pdata 0x4000;
// nothing at 0x5000.
constexpr uint32_t kText = 0x1000, kRdata = 0x2000, kData = 0x3000, kPdata = 0x4000;

class SyntheticImage {
public:
    SyntheticImage() : m_bytes(kImageSize) {
        auto& dos = At<IMAGE_DOS_HEADER>(0);
        dos.e_magic = IMAGE_DOS_SIGNATURE;
        dos.e_lfanew = 0x80;
        auto& nt = At<IMAGE_NT_HEADERS64>(0x80);
        nt.Signature = IMAGE_NT_SIGNATURE;
        nt.FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
        nt.FileHeader.NumberOfSections = 4;
        nt.FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER64);
        nt.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
        nt.OptionalHeader.ImageBase = kImageBase;
        nt.OptionalHeader.SizeOfImage = kImageSize;
        nt.OptionalHeader.SizeOfHeaders = 0x400;
        nt.OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
        nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT] = {kRdata + 0x400, 2 * sizeof(IMAGE_IMPORT_DESCRIPTOR)};
        nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION] = {kPdata, 3 * sizeof(RUNTIME_FUNCTION)};
        auto* sections = IMAGE_FIRST_SECTION(&nt);
        const struct { const char* name; uint32_t rva; DWORD flags; } layout[] = {
            {".text", kText, IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ | IMAGE_SCN_CNT_CODE},
            {".rdata", kRdata, IMAGE_SCN_MEM_READ | IMAGE_SCN_CNT_INITIALIZED_DATA},
            {".data", kData, IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE | IMAGE_SCN_CNT_INITIALIZED_DATA},
            {".pdata", kPdata, IMAGE_SCN_MEM_READ | IMAGE_SCN_CNT_INITIALIZED_DATA},
        };
        for (size_t i = 0; i < 4; ++i) {
            std::memcpy(sections[i].Name, layout[i].name, std::strlen(layout[i].name));
            sections[i].VirtualAddress = layout[i].rva;
            sections[i].Misc.VirtualSize = 0x1000;
            sections[i].SizeOfRawData = 0x1000;
            sections[i].Characteristics = layout[i].flags;
        }
    }

    template <typename T>
    T& At(uint32_t rva) { return *reinterpret_cast<T*>(m_bytes.data() + rva); }
    void Put(uint32_t rva, std::initializer_list<uint8_t> bytes) { std::memcpy(&m_bytes[rva], std::data(bytes), bytes.size()); }
    void Put(uint32_t rva, const char* text, size_t size) { std::memcpy(&m_bytes[rva], text, size); }
    void Rel32(uint32_t at, uint32_t end, uint32_t target) { At<int32_t>(at) = static_cast<int32_t>(target - end); }

    PeImage Image() const {
        auto image = PeImage::FromMapped(m_bytes.data(), m_bytes.size());
        Require(image.has_value(), "synthetic image rejected");
        return *image;
    }

private:
    std::vector<uint8_t> m_bytes;
};

// The class ".?AVZTest@@": primary vtable at 0x2208 (slots 0x1100, 0x1200),
// and a secondary one (locator offset 8) at 0x2308 that must be ignored.
void AddRtti(SyntheticImage& s) {
    s.Put(kData + 0x110, ".?AVZTest@@", 12);   // TypeDescriptor at 0x3100
    const uint32_t primary[6] = {1, 0, 0, kData + 0x100, 0, kRdata + 0x100};
    const uint32_t secondary[6] = {1, 8, 0, kData + 0x100, 0, kRdata + 0x140};
    std::memcpy(&s.At<uint8_t>(kRdata + 0x100), primary, sizeof(primary));
    std::memcpy(&s.At<uint8_t>(kRdata + 0x140), secondary, sizeof(secondary));
    s.At<uint64_t>(kRdata + 0x200) = kImageBase + kRdata + 0x100;
    s.At<uint64_t>(kRdata + 0x208) = kImageBase + kText + 0x100;
    s.At<uint64_t>(kRdata + 0x210) = kImageBase + kText + 0x200;
    s.At<uint64_t>(kRdata + 0x218) = kImageBase + kData;   // not code
    s.At<uint64_t>(kRdata + 0x300) = kImageBase + kRdata + 0x140;
    s.At<uint64_t>(kRdata + 0x308) = kImageBase + kText + 0x300;
}

void Patterns() {
    Require(Pattern("48 8b ?? 05").Valid(), "valid pattern rejected");
    Require(!Pattern("?? ??").Valid(), "pattern without fixed bytes accepted");
    Require(!Pattern("4").Valid() && !Pattern("zz").Valid() && !Pattern("488b").Valid(), "malformed pattern accepted");
    const uint8_t data[] = {0x48, 0x8b, 0x05, 0x48, 0x8b, 0x07, 0x05, 0x48, 0x8b, 0x00, 0x05};
    const auto hits = Pattern("48 8b ?? 05").FindAll(data, sizeof(data));
    Require(hits.size() == 2 && hits[0] == 3 && hits[1] == 7, "wildcard matches");
    // A match must fit entirely: the anchor at the end has no room for the rest.
    Require(Pattern("05 ?? ??").FindAll(data, sizeof(data)).size() == 2, "match past the end");
    Require(Pattern("8b ?? 05").FindAll(data + 1, 1).empty(), "match in too small a buffer");
}

void Rtti() {
    SyntheticImage s;
    AddRtti(s);
    const PeImage image = s.Image();
    const auto tables = image.Vtables(".?AVZTest@@");
    Require(tables.size() == 1 && tables[0] == kRdata + 0x208, "primary vtable not found alone");
    Require(image.Vtables(".?AVZOther@@").empty(), "vtable of a missing class");
    Require(image.VtableEntry(tables[0], 1) == kText + 0x200, "vtable slot");
    Require(!image.VtableEntry(tables[0], 2), "a data pointer taken as a function");

    Scanner scanner(image);
    Require(scanner.Vtable(".?AVZTest@@") == kRdata + 0x208 && !scanner.Failed(), "Scanner::Vtable");
    Require(!scanner.Slot(scanner.Vtable(".?AVZTest@@"), 2, "slot 2") && scanner.Failed(), "Scanner::Slot error");
}

void FunctionStarts() {
    SyntheticImage s;
    auto* functions = &s.At<RUNTIME_FUNCTION>(kPdata);
    functions[0] = {kText + 0x100, kText + 0x180, kPdata + 0x100};
    functions[1] = {kText + 0x180, kText + 0x1c0, kPdata + 0x110};   // chained to [0]
    functions[2] = {kText + 0x200, kText + 0x240, kPdata + 0x120};
    s.Put(kPdata + 0x100, {1, 0, 0, 0});
    s.Put(kPdata + 0x110, {1 | (UNW_FLAG_CHAININFO << 3), 0, 0, 0});
    s.At<RUNTIME_FUNCTION>(kPdata + 0x114) = functions[0];
    s.Put(kPdata + 0x120, {1, 0, 0, 0});
    const PeImage image = s.Image();
    Require(image.FunctionStart(kText + 0x120) == kText + 0x100, "function start");
    Require(image.FunctionStart(kText + 0x190) == kText + 0x100, "chained function start");
    Require(image.FunctionStart(kText + 0x23f) == kText + 0x200, "last byte of a function");
    Require(!image.FunctionStart(kText + 0x1f0) && !image.FunctionStart(kText + 0x40), "start outside every function");
}

void ImportsAndData() {
    SyntheticImage s;
    auto& import = s.At<IMAGE_IMPORT_DESCRIPTOR>(kRdata + 0x400);
    import.OriginalFirstThunk = kRdata + 0x500;
    import.Name = kRdata + 0x600;
    import.FirstThunk = kData + 0x200;
    s.At<uint64_t>(kRdata + 0x500) = IMAGE_ORDINAL_FLAG64 | 7;   // by ordinal: skipped
    s.At<uint64_t>(kRdata + 0x508) = kRdata + 0x700;
    s.Put(kRdata + 0x600, "steam_api64.dll", 16);
    s.Put(kRdata + 0x702, "SteamAPI_RunCallbacks", 22);
    s.Put(kRdata + 0x800, "https://{0}", 12);
    s.Put(kData + 0x800, "https://{0}", 12);   // a copy in .data counts too
    const PeImage image = s.Image();
    Require(image.ImportsDll("STEAM_API64.DLL") && !image.ImportsDll("EOSSDK-Win64-Shipping.dll"), "import DLLs");
    Require(image.ImportSlot("steam_api64.dll", "SteamAPI_RunCallbacks") == kData + 0x208, "import slot");
    Require(!image.ImportSlot("steam_api64.dll", "SteamAPI_Init"), "missing import found");
    Require(ghost::DetectStorefront(image) == ghost::Storefront::Steam, "storefront from imports");
    Require(image.FindInData(std::string_view("https://{0}", 12)).size() == 2, "data strings");
    Require(image.At(0x5000) == nullptr && image.At(kRdata + 0xff0, 0x20) == nullptr, "read outside the sections");
    Require(image.At(0x80, 4) != nullptr, "headers readable");
}

void ScannerRules() {
    SyntheticImage s;
    AddRtti(s);
    // Two identical copies of a site that loads ZTest's vtable, one other load.
    s.Put(kText + 0x500, {0x48, 0x8d, 0x0d, 0, 0, 0, 0, 0xc3});
    s.Rel32(kText + 0x503, kText + 0x507, kRdata + 0x208);
    s.Put(kText + 0x600, {0x48, 0x8d, 0x0d, 0, 0, 0, 0, 0xc3});
    s.Rel32(kText + 0x603, kText + 0x607, kRdata + 0x208);
    s.Put(kText + 0x700, {0x48, 0x8d, 0x0d, 0, 0, 0, 0, 0xc3});
    s.Rel32(kText + 0x703, kText + 0x707, kRdata + 0x308);
    // A ZConfigInt initializer: sub rsp, 28h; mov edx, hash; ...; mov dword [value], 0
    s.Put(kText + 0x800, {0x48, 0x83, 0xec, 0x28, 0xba, 0xa7, 0x93, 0x52, 0x17});
    s.Put(kText + 0x81c, {0xc7, 0x05, 0, 0, 0, 0, 0, 0, 0, 0});
    s.Rel32(kText + 0x81e, kText + 0x826, kData + 0x300);
    const PeImage image = s.Image();

    Require(image.FindRipReferences("48 8d 0d", kRdata + 0x208).size() == 2, "RIP references");

    Scanner scanner(image);
    const auto key = [&](uint32_t at) { return image.RelTarget(at + 3, at + 7); };
    Require(scanner.Agreeing("vtable load", "48 8d 0d ?? ?? ?? ?? c3", key) == std::nullopt && scanner.Failed(),
        "disagreeing matches accepted");
    Scanner second(image);
    Require(!second.Unique("vtable load", "48 8d 0d ?? ?? ?? ?? c3") && second.Errors().size() == 1, "3 matches unique");
    Require(!second.Unique("missing", "0f 0b 0f 0b") && second.Errors().size() == 2, "missing match");
    Require(second.UniqueIn("near", "48 8d 0d", kText + 0x600, 0x10) == kText + 0x600, "bounded search");
    Require(!second.UniqueIn("skipped", "48 8d 0d", std::nullopt, 0x10) && second.Errors().size() == 2,
        "search after a failed lookup adds an error");

    Scanner config(image);
    const auto value = config.ConfigInt("repository check", ghost::kRepositoryCheckHash);
    Require(value && value->first == kText + 0x800 && value->second == kData + 0x300 && !config.Failed(), "config int");
}

// A field left out of a table entry is silently 0. (ForEachField by ADL.)
template <typename Offsets, size_t N>
void RequireComplete(const ghost::KnownBuild<Offsets> (&builds)[N], const char* store) {
    for (const auto& build : builds) {
        Require(build.sha256.size() == 64, std::string(store) + " " + std::string(build.version) + ": SHA-256");
        ForEachField(build.offsets, [&](const char* name, ghost::FieldKind, const auto& value) {
            Require(value != 0, std::string(store) + " " + std::string(build.version) + ": " + name + " is not set");
        });
    }
}

void KnownBuildsComplete() {
    RequireComplete(ghost::epic::kKnownBuilds, "epic");
    RequireComplete(ghost::steam::kKnownBuilds, "steam");
}

} // namespace

int main() {
    try {
        Patterns();
        Rtti();
        FunctionStarts();
        ImportsAndData();
        ScannerRules();
        KnownBuildsComplete();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << "\n";
        return 1;
    }
    std::cout << "scanner tests passed\n";
    return 0;
}
