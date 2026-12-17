#include "scan/scanner.h"

#include <cstdio>

namespace ghost::scan {
namespace {

std::string Hex(uint32_t value) {
    char text[16];
    std::snprintf(text, sizeof(text), "0x%x", value);
    return text;
}

} // namespace

std::vector<uint32_t> Scanner::Matches(std::string_view what, std::string_view pattern) {
    const Pattern compiled(pattern);
    if (!compiled.Valid()) {
        Fail(std::string(what) + ": invalid signature");
        return {};
    }
    std::vector<uint32_t> hits = m_image.FindInCode(compiled);
    if (hits.empty()) Fail(std::string(what) + ": not found");
    return hits;
}

std::optional<uint32_t> Scanner::Unique(std::string_view what, std::string_view pattern) {
    return UniqueOf(what, {pattern});
}

std::optional<uint32_t> Scanner::UniqueOf(std::string_view what, std::initializer_list<std::string_view> patterns) {
    std::vector<uint32_t> hits;
    for (std::string_view pattern : patterns) {
        const Pattern compiled(pattern);
        if (!compiled.Valid()) {
            Fail(std::string(what) + ": invalid signature");
            return std::nullopt;
        }
        for (uint32_t hit : m_image.FindInCode(compiled)) hits.push_back(hit);
    }
    if (hits.size() == 1) return hits.front();
    Fail(std::string(what) + (hits.empty() ? ": not found" : ": " + std::to_string(hits.size()) + " matches"));
    return std::nullopt;
}

std::optional<uint32_t> Scanner::UniqueIn(std::string_view what, std::string_view pattern,
    std::optional<uint32_t> begin, uint32_t size) {
    if (!begin) return std::nullopt;
    const Pattern compiled(pattern);
    const std::vector<uint32_t> hits = m_image.Find(compiled, *begin, *begin + size);
    if (hits.size() == 1) return hits.front();
    Fail(std::string(what) + (hits.empty() ? ": not found" : ": " + std::to_string(hits.size()) + " matches") +
        " near " + Hex(*begin));
    return std::nullopt;
}

std::optional<uint32_t> Scanner::FirstIn(std::string_view what, std::string_view pattern,
    std::optional<uint32_t> begin, uint32_t size) {
    if (!begin) return std::nullopt;
    const Pattern compiled(pattern);
    const std::vector<uint32_t> hits = m_image.Find(compiled, *begin, *begin + size);
    if (!hits.empty()) return hits.front();
    Fail(std::string(what) + ": not found near " + Hex(*begin));
    return std::nullopt;
}

std::optional<uint32_t> Scanner::Vtable(std::string_view typeName) {
    const std::vector<uint32_t> tables = m_image.Vtables(typeName);
    if (tables.size() == 1) return tables.front();
    Fail("vtable " + std::string(typeName) + ": " + std::to_string(tables.size()) + " found");
    return std::nullopt;
}

std::optional<uint32_t> Scanner::Slot(std::optional<uint32_t> vtable, size_t slot, std::string_view what) {
    if (!vtable) return std::nullopt;
    const auto entry = m_image.VtableEntry(*vtable, slot);
    if (!entry) Fail(std::string(what) + ": vtable slot " + std::to_string(slot) + " is not code");
    return entry;
}

std::optional<std::pair<uint32_t, uint32_t>> Scanner::ConfigInt(std::string_view what, uint32_t hash) {
    char pattern[32];
    std::snprintf(pattern, sizeof(pattern), "48 83 ec 28 ba %02x %02x %02x %02x", hash & 0xff, (hash >> 8) & 0xff,
        (hash >> 16) & 0xff, hash >> 24);
    const auto init = Unique(what, pattern);
    if (!init) return std::nullopt;
    if (Byte(*init + 0x1c) != 0xc7 || Byte(*init + 0x1d) != 0x05) {
        Fail(std::string(what) + ": initializer stores no default");
        return std::nullopt;
    }
    return std::pair(*init, Target(*init + 0x1e, *init + 0x26));
}

std::vector<uint32_t> Scanner::Strings(std::string_view text) const {
    return m_image.FindInData(text);
}

bool Scanner::IsString(uint32_t rva, std::string_view text) const {
    const uint8_t* at = m_image.At(rva, static_cast<uint32_t>(text.size()));
    return at != nullptr && std::memcmp(at, text.data(), text.size()) == 0;
}

} // namespace ghost::scan
