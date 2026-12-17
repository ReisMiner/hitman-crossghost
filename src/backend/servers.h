#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

// Origin of the default (EU) server; GHOST_PUBLIC_ORIGIN in CMake.
#ifndef GHOST_DEFAULT_ORIGIN
#define GHOST_DEFAULT_ORIGIN "https://hitmanghost.ramon.cc"
#endif

namespace ghost {

// CrossGhost servers offered in the panel's Settings. Each one serves the game
// backend, the room API and the UDP relay from a single origin, so both
// players must choose the same server.
struct ServerOption {
    std::string_view id;       // value saved in mods/crossghost.ini
    std::string_view region;
    std::string_view origin;

    // "EU - hitmanghost.ramon.cc"
    std::string Label() const {
        const size_t scheme = origin.find("://");
        const std::string_view host = scheme == std::string_view::npos ? origin : origin.substr(scheme + 3);
        return std::string(region) + " - " + std::string(host);
    }
};

inline constexpr std::array kServers{
    ServerOption{"eu", "EU", GHOST_DEFAULT_ORIGIN},
    ServerOption{"us", "US", "https://gm.hitmaps.com"},
};
inline constexpr size_t kDefaultServer = 0;

} // namespace ghost
