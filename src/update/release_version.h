#pragma once

// Release tags and the release API's JSON, for the update check. No game or
// SDK dependency, so the tests can use it.

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace ghost::update {

using Version = std::array<unsigned, 3>;

// Release tags are vX.Y (the release workflow) or vX.Y.Z (by hand). "v1.3" is
// {1, 3, 0}; anything else, an empty string included, is nullopt.
inline std::optional<Version> ParseVersion(std::string_view text) {
    if (text.starts_with('v')) text.remove_prefix(1);
    Version version{};
    size_t parts = 0;
    for (;;) {
        if (parts == version.size() || text.empty() || text.front() < '0' || text.front() > '9') return std::nullopt;
        unsigned value = 0;
        for (size_t digits = 0; !text.empty() && text.front() >= '0' && text.front() <= '9'; text.remove_prefix(1)) {
            if (++digits > 6) return std::nullopt;
            value = value * 10 + static_cast<unsigned>(text.front() - '0');
        }
        version[parts++] = value;
        if (text.empty()) break;
        if (text.front() != '.') return std::nullopt;
        text.remove_prefix(1);
    }
    if (parts < 2) return std::nullopt;
    return version;
}

// True only when both are release tags and `latest` is the higher one.
inline bool IsNewer(std::string_view latest, std::string_view current) {
    const auto latestVersion = ParseVersion(latest);
    const auto currentVersion = ParseVersion(current);
    return latestVersion && currentVersion && *latestVersion > *currentVersion;
}

// The "tag_name" string of a release object from the Forgejo (or GitHub)
// releases API. The release body is JSON-escaped, so a quoted "tag_name" in its
// text cannot match. Tags never need escapes; one with a backslash is refused.
inline std::optional<std::string> TagName(std::string_view json) {
    constexpr std::string_view kKey = "\"tag_name\"";
    const size_t key = json.find(kKey);
    if (key == std::string_view::npos) return std::nullopt;
    json.remove_prefix(key + kKey.size());
    const auto skipSpace = [&json] {
        while (!json.empty() && (json.front() == ' ' || json.front() == '\t' || json.front() == '\r' || json.front() == '\n'))
            json.remove_prefix(1);
    };
    skipSpace();
    if (!json.starts_with(':')) return std::nullopt;
    json.remove_prefix(1);
    skipSpace();
    if (!json.starts_with('"')) return std::nullopt;
    json.remove_prefix(1);
    const size_t end = json.find_first_of("\"\\");
    if (end == std::string_view::npos || json[end] != '"' || end == 0 || end > 64) return std::nullopt;
    return std::string(json.substr(0, end));
}

} // namespace ghost::update
