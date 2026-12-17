// Update check: release tags, version order and the release API's tag_name.

#include "update/release_version.h"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace ghost::update;

void Require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void Versions() {
    Require(ParseVersion("v1.3") == Version{1, 3, 0}, "v1.3");
    Require(ParseVersion("v1.3.1") == Version{1, 3, 1}, "v1.3.1");
    Require(ParseVersion("1.10") == Version{1, 10, 0}, "1.10 without v");
    for (const char* bad : {"", "v", "v1", "v1.", "v1.3.", "v1..3", "v1.3.1.0", "v1.3-rc1", "V1.3", " v1.3",
             "v1.3 ", "va.b", "v1234567.0"})
        Require(!ParseVersion(bad), std::string("accepted '") + bad + "'");
}

void Order() {
    // The release workflow bumps the minor number; hand releases add a patch.
    Require(IsNewer("v1.4", "v1.3.1"), "v1.4 > v1.3.1");
    Require(IsNewer("v1.3.1", "v1.3"), "v1.3.1 > v1.3");
    Require(IsNewer("v0.10", "v0.9"), "numeric, not text order");
    Require(IsNewer("v2.0", "v1.99"), "major");
    Require(!IsNewer("v1.3", "v1.3"), "same version");
    Require(!IsNewer("v1.3", "v1.3.0"), "v1.3 == v1.3.0");
    Require(!IsNewer("v1.3", "v1.3.1"), "older release");
    // A local build (no version) or a malformed tag never shows the popup.
    Require(!IsNewer("v9.9", ""), "local build");
    Require(!IsNewer("nightly", "v1.3"), "malformed latest");
}

void Tags() {
    // Shape of GET /api/v1/repos/<owner>/<repo>/releases/latest on Forgejo.
    const std::string release = R"({"id":22,"tag_name":"v1.3.1","target_commitish":"main",)"
        R"("name":"CrossGhost v1.3.1","body":"Mentions \"tag_name\": \"v9.0\" in text.","draft":false})";
    Require(TagName(release) == "v1.3.1", "Forgejo release");
    Require(TagName("{ \"tag_name\" :\n \"v1.4\" }") == "v1.4", "whitespace");
    Require(TagName(R"({"body":"\"tag_name\": \"v9.0\"","tag_name":"v1.4"})") == "v1.4", "escaped key in body");
    for (const char* bad : {"", "{}", "<html>502 Bad Gateway</html>", R"({"tag_name":1.4})",
             R"({"tag_name":""})", R"({"tag_name":"v1.\"4"})", R"({"tag_name":"v1.4)"})
        Require(!TagName(bad), std::string("accepted ") + bad);
}

} // namespace

int main() {
    try {
        Versions();
        Order();
        Tags();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "update check tests passed\n";
    return 0;
}
