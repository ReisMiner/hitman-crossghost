#pragma once

// The known-builds tables in epic/epic_offsets.h and steam/steam_offsets.h:
// HITMAN3.exe builds whose offsets were checked by hand and in game. Any
// other build gets its offsets from the signature scanner (src/scan/).

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ghost {

// Vtable slots of the lobby and network states, the same in both storefronts
// and every build so far.
inline constexpr size_t kStateEnterSlot = 5;
inline constexpr size_t kStateExitSlot = 6;
inline constexpr size_t kStateUpdateSlot = 10;

template <typename Offsets>
struct KnownBuild {
    std::string_view version;   // file version, e.g. "3.300.1.0"
    std::string_view sha256;    // of HITMAN3.exe, lowercase hex
    Offsets offsets;
};

// What an Offsets field holds; the scanner checks each value against it.
enum class FieldKind {
    Code,     // RVA in the code section
    Vtable,   // RVA of a vtable (read-only data)
    Data,     // RVA in a data section (globals, strings, import slots)
    Bound,    // a code section bound
    Field,    // byte offset inside a game object
    Slot,     // vtable index
};

} // namespace ghost
