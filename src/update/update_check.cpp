#include "update/update_check.h"

#include "IModSDK.h"

#include "update/release_version.h"

#include <Windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <winhttp.h>

#include <atomic>
#include <string>
#include <thread>

namespace ghost::update {
namespace {

// The release tag this DLL was built as (CMake GHOST_VERSION); empty for local builds.
constexpr char kCurrentVersion[] = GHOST_VERSION;

// Releases are published on the project's Forgejo by .forgejo/workflows/release.yml.
constexpr wchar_t kReleaseHost[] = L"git.ramon.cc";
constexpr wchar_t kLatestReleasePath[] = L"/api/v1/repos/ramon/crossghost/releases/latest";
constexpr wchar_t kDownloadPage[] = L"https://www.nexusmods.com/hitman3/mods/1521";
constexpr size_t kMaxResponseBytes = 256 * 1024;

constexpr char kWindow[] = "CrossGhost update available";

std::atomic<bool> g_started{false};
std::atomic<bool> g_available{false};  // a newer release exists; g_latest is set
std::string g_latest;                  // written once, before g_available is released

bool g_dismissed = false;   // render thread only

struct InternetHandle {
    HINTERNET value;
    ~InternetHandle() { if (value) WinHttpCloseHandle(value); }
};

// The latest release object, or empty on any failure (offline, server down):
// the check simply finds nothing.
std::string FetchLatestRelease() {
    const InternetHandle session{WinHttpOpen(L"CrossGhost update check", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.value) return {};
    WinHttpSetTimeouts(session.value, 5000, 5000, 5000, 5000);
    const InternetHandle connection{WinHttpConnect(session.value, kReleaseHost, INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!connection.value) return {};
    const InternetHandle request{WinHttpOpenRequest(connection.value, L"GET", kLatestReleasePath, nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    if (!request.value ||
        !WinHttpSendRequest(request.value, L"Accept: application/json\r\n", DWORD(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.value, nullptr))
        return {};

    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) || status != 200)
        return {};
    std::string body;
    for (;;) {
        char buffer[8192];
        DWORD count = 0;
        if (!WinHttpReadData(request.value, buffer, sizeof(buffer), &count)) return {};
        if (!count) return body;
        if (body.size() + count > kMaxResponseBytes) return {};
        body.append(buffer, count);
    }
}

void Check() {
    const auto latest = TagName(FetchLatestRelease());
    if (!latest || !IsNewer(*latest, kCurrentVersion)) return;
    g_latest = *latest;
    g_available.store(true, std::memory_order_release);
}

// ShellExecute may block on shell extensions and needs COM, so it runs off the
// render thread.
void OpenDownloadPage() {
    std::thread([] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        ShellExecuteW(nullptr, L"open", kDownloadPage, nullptr, nullptr, SW_SHOWNORMAL);
        if (SUCCEEDED(com)) CoUninitialize();
    }).detach();
}

} // namespace

void StartCheck() {
    if (!ParseVersion(kCurrentVersion) || g_started.exchange(true)) return;
    // Detached: the module is pinned, and the request gives up after its timeouts.
    std::thread(Check).detach();
}

void DrawNotice(bool hasFocus) {
    // Only with the SDK menu open: the player chose to look at the overlay, and
    // the buttons can be clicked. Until dismissed it is back each time it opens.
    if (!hasFocus || g_dismissed || !g_available.load(std::memory_order_acquire)) return;

    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    bool open = true;
    if (ImGui::Begin(kWindow, &open,
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::Text("CrossGhost %s is available. You have %s.", g_latest.c_str(), kCurrentVersion);
        ImGui::TextUnformatted("Download it from Nexus Mods. Close the game before");
        ImGui::TextUnformatted("replacing CrossGhost.dll in Retail\\mods.");
        ImGui::Spacing();
        const float buttonWidth = ImGui::GetFontSize() * 9.0f;
        if (ImGui::Button("Open Nexus Mods", ImVec2(buttonWidth, 0))) {
            OpenDownloadPage();
            open = false;
        }
        ImGui::SameLine();
        if (ImGui::Button("Later", ImVec2(buttonWidth, 0))) open = false;
    }
    ImGui::End();
    if (!open) g_dismissed = true;
}

} // namespace ghost::update
