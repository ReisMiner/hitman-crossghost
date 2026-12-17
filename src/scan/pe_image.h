#pragma once

// A read-only view of a mapped x64 PE image (HITMAN3.exe), used to find game
// addresses by signature when the running build is not in the known-builds
// table. Works on the image the Windows loader mapped (in the game) and on an
// image mapped by hand from the file (scan tool and tests), so both run the
// same code. All addresses are RVAs.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ghost::scan {

// "48 8b 05 ?? ?? ?? ??": hex bytes separated by spaces; ?? matches any byte.
class Pattern {
public:
    explicit Pattern(std::string_view text);

    bool Valid() const { return m_valid; }
    size_t Size() const { return m_bytes.size(); }
    bool MatchesAt(const uint8_t* data) const;
    // Offsets from `data` of every match that lies entirely in [data, data + size).
    std::vector<size_t> FindAll(const uint8_t* data, size_t size) const;

private:
    std::vector<uint8_t> m_bytes;
    std::vector<uint8_t> m_fixed;   // 1 where the byte must match
    size_t m_anchor = 0;            // longest run of fixed bytes, searched first
    size_t m_anchorSize = 0;
    bool m_valid = false;
};

struct Section {
    std::string name;
    uint32_t rva = 0;
    uint32_t size = 0;       // VirtualSize
    uint32_t dataSize = 0;   // initialized bytes (the rest is zero-filled)
    bool executable = false;
    bool writable = false;
    bool readable = true;    // false: the loaded section's memory cannot be read

    bool Contains(uint32_t at, uint32_t length = 1) const {
        return at >= rva && uint64_t(at - rva) + length <= size;
    }
};

class PeImage {
public:
    // The image the Windows loader mapped at `base` (relocated, imports bound).
    static std::optional<PeImage> FromLoaded(const void* base);
    // An image mapped by hand: `mapped` holds SizeOfImage bytes with the
    // headers and each section's raw data copied to its RVA. Absolute pointers
    // in it are unrelocated, i.e. relative to the header's ImageBase.
    static std::optional<PeImage> FromMapped(const uint8_t* mapped, size_t size);

    size_t Size() const { return m_size; }
    const std::vector<Section>& Sections() const { return m_sections; }
    // The readable section holding [rva, rva + length).
    const Section* SectionAt(uint32_t rva, uint32_t length = 1) const;
    // The code section (.text).
    const Section& Text() const { return m_sections[m_text]; }
    bool IsCode(uint32_t rva) const { return Text().Contains(rva); }
    bool IsData(uint32_t rva, uint32_t length = 1) const;   // in a non-executable section

    // [rva, rva + length) if it lies in the headers or one readable section.
    const uint8_t* At(uint32_t rva, uint32_t length = 1) const;
    template <typename T>
    std::optional<T> Read(uint32_t rva) const {
        const uint8_t* at = At(rva, sizeof(T));
        if (at == nullptr) return std::nullopt;
        T value;
        std::memcpy(&value, at, sizeof(T));
        return value;
    }
    uint8_t Byte(uint32_t rva) const { return Read<uint8_t>(rva).value_or(0); }
    uint32_t U32(uint32_t rva) const { return Read<uint32_t>(rva).value_or(0); }
    // Target of the rel32 at `at` for an instruction that ends at `end`.
    uint32_t RelTarget(uint32_t at, uint32_t end) const;
    // The RVA an absolute pointer stored in the image points at, if inside it.
    std::optional<uint32_t> PointerTarget(uint32_t at) const;

    // Matches of `pattern` in [begin, end), as RVAs; the range is cut off at
    // the end of the section `begin` is in.
    std::vector<uint32_t> Find(const Pattern& pattern, uint32_t begin, uint32_t end) const;
    std::vector<uint32_t> FindInCode(const Pattern& pattern) const;
    // Exact byte matches in the initialized part of the non-executable sections.
    std::vector<uint32_t> FindInData(std::string_view bytes) const;
    // 7-byte RIP-relative instructions that start with `prefix` (REX, opcode,
    // ModRM, such as "48 8d 0d" for lea rcx) and refer to `target`.
    std::vector<uint32_t> FindRipReferences(std::string_view prefix, uint32_t target) const;

    // Primary vtables (complete object locator offset 0) of the class with
    // the RTTI type name `typeName`, such as ".?AVZLobbyIdle@@".
    std::vector<uint32_t> Vtables(std::string_view typeName) const;
    // Function at `slot` of the vtable at `vtable`, if it is in the code section.
    std::optional<uint32_t> VtableEntry(uint32_t vtable, size_t slot) const;

    // Start of the function containing `rva`, from the exception directory
    // (.pdata), following chained unwind info to the primary entry.
    std::optional<uint32_t> FunctionStart(uint32_t rva) const;

    bool ImportsDll(std::string_view dll) const;
    // The import address table slot of `dll`!`function`.
    std::optional<uint32_t> ImportSlot(std::string_view dll, std::string_view function) const;

private:
    PeImage() = default;
    static std::optional<PeImage> Parse(const uint8_t* base, size_t size, bool loaded);

    const uint8_t* m_base = nullptr;
    size_t m_size = 0;
    uint32_t m_headerSize = 0;
    uint64_t m_pointerBase = 0;   // what absolute pointers in the image are relative to
    std::vector<Section> m_sections;
    size_t m_text = 0;
    uint32_t m_importRva = 0, m_importSize = 0;
    uint32_t m_exceptionRva = 0, m_exceptionSize = 0;
};

} // namespace ghost::scan
