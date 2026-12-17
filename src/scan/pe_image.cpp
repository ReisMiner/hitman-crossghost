#include "scan/pe_image.h"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <functional>

namespace ghost::scan {
namespace {

int HexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool SameName(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}

constexpr uint8_t kChainInfoFlag = 4;   // UNW_FLAG_CHAININFO

// Whether all of [address, address + size) is committed, readable memory.
bool IsReadableMemory(const uint8_t* address, size_t size) {
    const uint8_t* end = address + size;
    while (address < end) {
        MEMORY_BASIC_INFORMATION info{};
        if (VirtualQuery(address, &info, sizeof(info)) != sizeof(info) || info.State != MEM_COMMIT) return false;
        constexpr DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
            PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if ((info.Protect & readable) == 0 || (info.Protect & PAGE_GUARD) != 0) return false;
        address = static_cast<const uint8_t*>(info.BaseAddress) + info.RegionSize;
    }
    return true;
}

} // namespace

// --- Pattern ---------------------------------------------------------------------

Pattern::Pattern(std::string_view text) {
    size_t i = 0;
    while (i < text.size()) {
        if (text[i] == ' ') {
            ++i;
            continue;
        }
        if (i + 1 >= text.size()) return;
        if (text[i] == '?' && text[i + 1] == '?') {
            m_bytes.push_back(0);
            m_fixed.push_back(0);
        } else {
            const int high = HexDigit(text[i]), low = HexDigit(text[i + 1]);
            if (high < 0 || low < 0) return;
            m_bytes.push_back(static_cast<uint8_t>(high * 16 + low));
            m_fixed.push_back(1);
        }
        i += 2;
        if (i < text.size() && text[i] != ' ') return;
    }
    for (size_t start = 0; start < m_fixed.size();) {
        if (!m_fixed[start]) {
            ++start;
            continue;
        }
        size_t end = start;
        while (end < m_fixed.size() && m_fixed[end]) ++end;
        if (end - start > m_anchorSize) {
            m_anchor = start;
            m_anchorSize = end - start;
        }
        start = end;
    }
    m_valid = m_anchorSize > 0;
}

bool Pattern::MatchesAt(const uint8_t* data) const {
    for (size_t i = 0; i < m_bytes.size(); ++i)
        if (m_fixed[i] && data[i] != m_bytes[i]) return false;
    return true;
}

std::vector<size_t> Pattern::FindAll(const uint8_t* data, size_t size) const {
    std::vector<size_t> result;
    if (!m_valid || size < m_bytes.size()) return result;
    const uint8_t* anchor = m_bytes.data() + m_anchor;
    const std::boyer_moore_horspool_searcher searcher(anchor, anchor + m_anchorSize);
    // Anchors outside [first, last) could not have the whole pattern around them.
    const uint8_t* first = data + m_anchor;
    const uint8_t* last = data + size - (m_bytes.size() - m_anchor - m_anchorSize);
    for (const uint8_t* at = first; at < last;) {
        const uint8_t* hit = std::search(at, last, searcher);
        if (hit == last) break;
        const uint8_t* start = hit - m_anchor;
        if (MatchesAt(start)) result.push_back(static_cast<size_t>(start - data));
        at = hit + 1;
    }
    return result;
}

// --- PeImage ---------------------------------------------------------------------

std::optional<PeImage> PeImage::FromLoaded(const void* base) {
    return Parse(static_cast<const uint8_t*>(base), 0, true);
}

std::optional<PeImage> PeImage::FromMapped(const uint8_t* mapped, size_t size) {
    return Parse(mapped, size, false);
}

std::optional<PeImage> PeImage::Parse(const uint8_t* base, size_t size, bool loaded) {
    if (base == nullptr) return std::nullopt;
    if (!loaded && size < sizeof(IMAGE_DOS_HEADER)) return std::nullopt;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0) return std::nullopt;
    if (!loaded && size < size_t(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS64)) return std::nullopt;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return std::nullopt;
    const size_t imageSize = nt->OptionalHeader.SizeOfImage;
    if (loaded) size = imageSize;
    if (size < imageSize) return std::nullopt;

    PeImage image;
    image.m_base = base;
    image.m_size = imageSize;
    image.m_pointerBase = loaded ? reinterpret_cast<uint64_t>(base) : nt->OptionalHeader.ImageBase;
    image.m_headerSize = (std::min)(nt->OptionalHeader.SizeOfHeaders, static_cast<DWORD>(imageSize));

    const size_t sectionTable = size_t(dos->e_lfanew) + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) +
        nt->FileHeader.SizeOfOptionalHeader;
    const size_t count = nt->FileHeader.NumberOfSections;
    if (sectionTable + count * sizeof(IMAGE_SECTION_HEADER) > imageSize) return std::nullopt;
    const auto* headers = reinterpret_cast<const IMAGE_SECTION_HEADER*>(base + sectionTable);
    std::optional<size_t> text;
    for (size_t i = 0; i < count; ++i) {
        Section section;
        section.name.assign(reinterpret_cast<const char*>(headers[i].Name),
            strnlen(reinterpret_cast<const char*>(headers[i].Name), IMAGE_SIZEOF_SHORT_NAME));
        section.rva = headers[i].VirtualAddress;
        section.size = headers[i].Misc.VirtualSize;
        section.dataSize = (std::min)(headers[i].Misc.VirtualSize, headers[i].SizeOfRawData);
        section.executable = (headers[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
        section.writable = (headers[i].Characteristics & IMAGE_SCN_MEM_WRITE) != 0;
        if (uint64_t(section.rva) + section.size > imageSize) return std::nullopt;
        if (loaded) section.readable = IsReadableMemory(base + section.rva, section.size);
        if (!text && section.executable && section.name == ".text") text = image.m_sections.size();
        image.m_sections.push_back(std::move(section));
    }
    if (!text || !image.m_sections[*text].readable) return std::nullopt;
    image.m_text = *text;

    const auto& directories = nt->OptionalHeader.DataDirectory;
    const uint32_t directoryCount = nt->OptionalHeader.NumberOfRvaAndSizes;
    if (directoryCount > IMAGE_DIRECTORY_ENTRY_IMPORT) {
        image.m_importRva = directories[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
        image.m_importSize = directories[IMAGE_DIRECTORY_ENTRY_IMPORT].Size;
    }
    if (directoryCount > IMAGE_DIRECTORY_ENTRY_EXCEPTION) {
        image.m_exceptionRva = directories[IMAGE_DIRECTORY_ENTRY_EXCEPTION].VirtualAddress;
        image.m_exceptionSize = directories[IMAGE_DIRECTORY_ENTRY_EXCEPTION].Size;
    }
    return image;
}

const Section* PeImage::SectionAt(uint32_t rva, uint32_t length) const {
    for (const Section& section : m_sections)
        if (section.readable && section.Contains(rva, length)) return &section;
    return nullptr;
}

bool PeImage::IsData(uint32_t rva, uint32_t length) const {
    const Section* section = SectionAt(rva, length);
    return section != nullptr && !section->executable;
}

const uint8_t* PeImage::At(uint32_t rva, uint32_t length) const {
    if (uint64_t(rva) + length > m_headerSize && SectionAt(rva, length) == nullptr) return nullptr;
    return m_base + rva;
}

uint32_t PeImage::RelTarget(uint32_t at, uint32_t end) const {
    return static_cast<uint32_t>(int64_t(end) + Read<int32_t>(at).value_or(0));
}

std::optional<uint32_t> PeImage::PointerTarget(uint32_t at) const {
    const auto pointer = Read<uint64_t>(at);
    if (!pointer || *pointer < m_pointerBase || *pointer - m_pointerBase >= m_size) return std::nullopt;
    return static_cast<uint32_t>(*pointer - m_pointerBase);
}

std::vector<uint32_t> PeImage::Find(const Pattern& pattern, uint32_t begin, uint32_t end) const {
    std::vector<uint32_t> result;
    const Section* section = SectionAt(begin);
    if (section == nullptr) return result;
    end = (std::min)(end, section->rva + section->size);
    if (begin >= end) return result;
    for (size_t offset : pattern.FindAll(m_base + begin, end - begin))
        result.push_back(begin + static_cast<uint32_t>(offset));
    return result;
}

std::vector<uint32_t> PeImage::FindInCode(const Pattern& pattern) const {
    return Find(pattern, Text().rva, Text().rva + Text().size);
}

std::vector<uint32_t> PeImage::FindInData(std::string_view bytes) const {
    std::vector<uint32_t> result;
    if (bytes.empty()) return result;
    const auto* needle = reinterpret_cast<const uint8_t*>(bytes.data());
    const std::boyer_moore_horspool_searcher searcher(needle, needle + bytes.size());
    for (const Section& section : m_sections) {
        if (section.executable || !section.readable) continue;
        const uint8_t* first = m_base + section.rva;
        const uint8_t* last = first + section.dataSize;
        for (const uint8_t* at = first; at < last;) {
            const uint8_t* hit = std::search(at, last, searcher);
            if (hit == last) break;
            result.push_back(static_cast<uint32_t>(hit - m_base));
            at = hit + 1;
        }
    }
    return result;
}

std::vector<uint32_t> PeImage::FindRipReferences(std::string_view prefix, uint32_t target) const {
    std::vector<uint32_t> result;
    const Pattern pattern(prefix);
    if (!pattern.Valid() || pattern.Size() != 3) return result;
    const Section& text = Text();
    for (uint32_t at : Find(pattern, text.rva, text.rva + text.size))
        if (RelTarget(at + 3, at + 7) == target) result.push_back(at);
    return result;
}

std::vector<uint32_t> PeImage::Vtables(std::string_view typeName) const {
    std::string needle(typeName);
    needle.push_back('\0');
    std::vector<uint32_t> descriptors;   // TypeDescriptor: vftable, spare, then the name
    for (uint32_t name : FindInData(needle))
        if (name >= 16) descriptors.push_back(name - 16);

    // x64 RTTICompleteObjectLocator: signature 1, offset, cdOffset, type
    // descriptor, class hierarchy, and its own RVA. Locators and vtables are
    // read-only data (.rdata).
    std::vector<uint32_t> locators;
    if (descriptors.empty()) return {};
    for (const Section& section : m_sections) {
        if (section.executable || section.writable || !section.readable) continue;
        for (uint32_t at = (section.rva + 3) & ~3u; at + 24 <= section.rva + section.dataSize; at += 4) {
            const uint8_t* p = m_base + at;
            uint32_t fields[6];
            std::memcpy(fields, p, sizeof(fields));
            if (fields[0] != 1 || fields[1] != 0 || fields[5] != at) continue;
            if (std::find(descriptors.begin(), descriptors.end(), fields[3]) != descriptors.end())
                locators.push_back(at);
        }
    }

    // The vtable follows a pointer to its locator.
    std::vector<uint32_t> result;
    if (locators.empty()) return result;
    for (const Section& section : m_sections) {
        if (section.executable || section.writable || !section.readable) continue;
        for (uint32_t at = (section.rva + 7) & ~7u; at + 16 <= section.rva + section.dataSize; at += 8) {
            uint64_t pointer = 0;
            std::memcpy(&pointer, m_base + at, sizeof(pointer));
            if (pointer < m_pointerBase || pointer - m_pointerBase >= m_size) continue;
            const auto rva = static_cast<uint32_t>(pointer - m_pointerBase);
            if (std::find(locators.begin(), locators.end(), rva) != locators.end()) result.push_back(at + 8);
        }
    }
    return result;
}

std::optional<uint32_t> PeImage::VtableEntry(uint32_t vtable, size_t slot) const {
    const auto target = PointerTarget(static_cast<uint32_t>(vtable + slot * sizeof(uint64_t)));
    if (!target || !IsCode(*target)) return std::nullopt;
    return target;
}

std::optional<uint32_t> PeImage::FunctionStart(uint32_t rva) const {
    const size_t count = m_exceptionSize / sizeof(RUNTIME_FUNCTION);
    const auto* entries = reinterpret_cast<const RUNTIME_FUNCTION*>(At(m_exceptionRva, m_exceptionSize));
    if (entries == nullptr || count == 0) return std::nullopt;
    const RUNTIME_FUNCTION* last = entries + count;
    const RUNTIME_FUNCTION* entry = std::upper_bound(entries, last, rva,
        [](uint32_t value, const RUNTIME_FUNCTION& function) { return value < function.BeginAddress; });
    if (entry == entries) return std::nullopt;
    --entry;
    if (rva >= entry->EndAddress) return std::nullopt;
    RUNTIME_FUNCTION function = *entry;
    // A chained entry continues an earlier one; the function starts at the first.
    for (int depth = 0; depth < 32; ++depth) {
        const uint8_t* info = At(function.UnwindData, 4);
        if (info == nullptr) return std::nullopt;
        if (((info[0] >> 3) & kChainInfoFlag) == 0) return function.BeginAddress;
        const uint32_t codes = (info[2] + 1u) & ~1u;
        const auto parent = Read<RUNTIME_FUNCTION>(function.UnwindData + 4 + codes * 2);
        if (!parent) return std::nullopt;
        function = *parent;
    }
    return std::nullopt;
}

bool PeImage::ImportsDll(std::string_view dll) const {
    for (uint32_t at = m_importRva; at + sizeof(IMAGE_IMPORT_DESCRIPTOR) <= m_importRva + m_importSize;
         at += sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
        const auto descriptor = Read<IMAGE_IMPORT_DESCRIPTOR>(at);
        if (!descriptor || descriptor->Name == 0) break;
        const auto* name = reinterpret_cast<const char*>(At(descriptor->Name, 1));
        if (name != nullptr && SameName(std::string_view(name, strnlen(name, 256)), dll)) return true;
    }
    return false;
}

std::optional<uint32_t> PeImage::ImportSlot(std::string_view dll, std::string_view function) const {
    for (uint32_t at = m_importRva; at + sizeof(IMAGE_IMPORT_DESCRIPTOR) <= m_importRva + m_importSize;
         at += sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
        const auto descriptor = Read<IMAGE_IMPORT_DESCRIPTOR>(at);
        if (!descriptor || descriptor->Name == 0) break;
        const auto* name = reinterpret_cast<const char*>(At(descriptor->Name, 1));
        if (name == nullptr || !SameName(std::string_view(name, strnlen(name, 256)), dll)) continue;
        // The lookup table keeps the names; the IAT holds the bound addresses.
        const uint32_t lookup = descriptor->OriginalFirstThunk;
        if (lookup == 0) return std::nullopt;
        for (uint32_t index = 0;; ++index) {
            const auto thunk = Read<uint64_t>(lookup + index * 8);
            if (!thunk || *thunk == 0) break;
            if (*thunk & IMAGE_ORDINAL_FLAG64) continue;
            const auto* symbol = reinterpret_cast<const char*>(At(static_cast<uint32_t>(*thunk) + 2, 1));
            if (symbol != nullptr && std::string_view(symbol, strnlen(symbol, 256)) == function)
                return descriptor->FirstThunk + index * 8;
        }
    }
    return std::nullopt;
}

} // namespace ghost::scan
