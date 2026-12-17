#pragma once

// Building blocks of the offset scanner: signature lookups that record why
// they failed, so a scan reports every missing address at once.
//
// Rules every lookup follows, so a scan either finds the right address or
// fails: a signature must match exactly once (or all its matches must agree
// on the addresses they encode), vtables are found by RTTI class name, and
// values read from one site are cross-checked against another where the game
// has one.

#include "common/known_build.h"
#include "scan/pe_image.h"

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ghost::scan {

class Scanner {
public:
    explicit Scanner(const PeImage& image) : m_image(image) {}

    const PeImage& Image() const { return m_image; }
    const std::vector<std::string>& Errors() const { return m_errors; }
    bool Failed() const { return !m_errors.empty(); }
    void Fail(std::string message) { m_errors.push_back(std::move(message)); }

    // The only match of `pattern` in the code section.
    std::optional<uint32_t> Unique(std::string_view what, std::string_view pattern);
    // The only match of any of `patterns` (alternative encodings, such as
    // original and already-patched bytes).
    std::optional<uint32_t> UniqueOf(std::string_view what, std::initializer_list<std::string_view> patterns);
    // The only match of `pattern` in [begin, begin + size); nothing (and no
    // second error) when `begin` was not found.
    std::optional<uint32_t> UniqueIn(std::string_view what, std::string_view pattern,
        std::optional<uint32_t> begin, uint32_t size);
    // The first match of `pattern` in [begin, begin + size).
    std::optional<uint32_t> FirstIn(std::string_view what, std::string_view pattern,
        std::optional<uint32_t> begin, uint32_t size);
    // Every match of `pattern` in code; `key(match)` must be the same for all
    // of them (identical copies of one site). Returns the first.
    template <typename Key>
    std::optional<uint32_t> Agreeing(std::string_view what, std::string_view pattern, Key key) {
        const std::vector<uint32_t> hits = Matches(what, pattern);
        if (hits.empty()) return std::nullopt;
        for (uint32_t hit : hits) {
            if (!(key(hit) == key(hits.front()))) {
                Fail(std::string(what) + ": " + std::to_string(hits.size()) + " matches disagree");
                return std::nullopt;
            }
        }
        return hits.front();
    }

    // The only primary vtable of RTTI class `typeName`.
    std::optional<uint32_t> Vtable(std::string_view typeName);
    // The function in `slot` of `vtable`.
    std::optional<uint32_t> Slot(std::optional<uint32_t> vtable, size_t slot, std::string_view what);
    // The ZConfigInt registered under name hash `hash`: its static initializer
    // (sub rsp, 0x28; mov edx, hash; ... mov dword [value], default) and value.
    std::optional<std::pair<uint32_t, uint32_t>> ConfigInt(std::string_view what, uint32_t hash);
    // RVAs of `text` (including its terminating NUL) in data.
    std::vector<uint32_t> Strings(std::string_view text) const;
    bool IsString(uint32_t rva, std::string_view text) const;

    uint32_t Target(uint32_t at, uint32_t end) const { return m_image.RelTarget(at, end); }
    uint8_t Byte(uint32_t rva) const { return m_image.Byte(rva); }
    uint32_t U32(uint32_t rva) const { return m_image.U32(rva); }

private:
    std::vector<uint32_t> Matches(std::string_view what, std::string_view pattern);

    const PeImage& m_image;
    std::vector<std::string> m_errors;
};

template <typename T>
void Set(T& field, std::optional<uint32_t> value) {
    if (value) field = *value;
}

// Checks every field of a scanned Offsets against its kind (code in the code
// section, globals in data, small field offsets and slots). A field still 0
// after an otherwise clean scan means the scanner does not set it.
template <typename Offsets>
void Validate(const PeImage& image, const Offsets& offsets, Scanner& scanner) {
    const bool clean = !scanner.Failed();
    ForEachField(offsets, [&](const char* name, FieldKind kind, const auto& value) {
        if (value == 0) {
            if (clean) scanner.Fail(std::string(name) + ": not set by the scanner");
            return;
        }
        bool ok = true;
        const auto rva = static_cast<uint32_t>(value);
        switch (kind) {
            case FieldKind::Code: ok = image.IsCode(rva); break;
            case FieldKind::Vtable:
            case FieldKind::Data: ok = image.IsData(rva); break;
            case FieldKind::Bound: ok = value <= image.Size(); break;
            case FieldKind::Field: ok = value < 0x4000; break;
            case FieldKind::Slot: ok = value < 64; break;
        }
        if (!ok) scanner.Fail(std::string(name) + ": implausible value");
    });
}

} // namespace ghost::scan
