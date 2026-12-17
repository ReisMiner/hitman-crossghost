#include "ui/room_panel.h"

#include "IModSDK.h"

#include "backend/servers.h"

#include <algorithm>
#include <cstdint>
#include <cfloat>

namespace ghost::ui {
namespace {

constexpr char kRestartPopup[] = "Restart required";

// Collapsed by default. Opening it grows the window, whose height follows the
// content. Apply saves the chosen server and, where the game build allows it,
// switches to it at once (BackendController); otherwise after a restart.
RoomPanelAction DrawSettings(const RoomPanelState& state, float buttonWidth, size_t& server) {
    // The chooser starts at the saved server each time Settings is opened.
    static size_t choice = SIZE_MAX;
    if (!ImGui::CollapsingHeader("Settings")) {
        choice = SIZE_MAX;
        return RoomPanelAction::None;
    }
    if (choice >= kServers.size()) choice = (std::min)(state.savedServer, kServers.size() - 1);

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Server");
    ImGui::SameLine();
    // The chooser fills the row up to a fixed-width Apply button.
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - buttonWidth - ImGui::GetStyle().ItemSpacing.x);
    if (ImGui::BeginCombo("##Server", kServers[choice].Label().c_str())) {
        for (size_t i = 0; i < kServers.size(); ++i) {
            const bool selected = i == choice;
            if (ImGui::Selectable(kServers[i].Label().c_str(), selected)) choice = i;
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    RoomPanelAction action = RoomPanelAction::None;
    ImGui::BeginDisabled(choice == state.savedServer || !state.canChangeServer);
    if (ImGui::Button("Apply", ImVec2(buttonWidth, 0))) {
        server = choice;
        action = RoomPanelAction::SaveServer;
        if (!state.liveServerSwitch) ImGui::OpenPopup(kRestartPopup);
    }
    ImGui::EndDisabled();
    if (state.liveServerSwitch)
        ImGui::TextWrapped("Apply logs the game in again to the new server on the main menu. "
            "Both players must use the same server.");
    if (!state.serverStatus.empty()) ImGui::TextWrapped("%s", state.serverStatus.c_str());

    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(kRestartPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Server set to %s.", kServers[choice].Label().c_str());
        ImGui::TextUnformatted("Restart the game to connect to it.");
        ImGui::TextUnformatted("Both players must use the same server.");
        ImGui::Spacing();
        if (ImGui::Button("OK", ImVec2(buttonWidth, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    return action;
}

} // namespace

RoomPanelAction DrawRoomPanel(const RoomPanelState& state, std::string& joinCode, size_t& server) {
    // The width stays resizable; the height (0 = fit) follows the content every
    // frame, so the room code and Close button never end up below a scrollbar.
    static float width = 560.0f;
    ImGui::SetNextWindowPos(ImVec2(120, 120), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(width, 0.0f), ImGuiCond_Always);
    if (!ImGui::Begin("CrossGhost", nullptr, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return RoomPanelAction::None;
    }
    width = ImGui::GetWindowWidth();

    RoomPanelAction action = RoomPanelAction::None;
    ImGui::TextWrapped("Host: choose a map, press Host, then share the room code.");
    ImGui::TextWrapped("Join: open Ghost Mode, enter the room code, press Join.");
    ImGui::Spacing();

    // Code field fills the row up to a fixed-width Join button.
    static char codeInput[8] = {};
    const float joinWidth = ImGui::GetFontSize() * 6.0f;
    ImGui::BeginDisabled(!state.canJoin);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - joinWidth - ImGui::GetStyle().ItemSpacing.x);
    // Enter in the field acts like the Join button.
    const bool enterPressed = ImGui::InputTextWithHint("##RoomCode", "Room code", codeInput, 6,
        ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    const bool joinClicked = ImGui::Button("Join", ImVec2(joinWidth, 0));
    if (joinClicked || enterPressed) {
        joinCode = codeInput;
        action = RoomPanelAction::Join;
    }
    ImGui::EndDisabled();

    ImGui::BeginDisabled(!state.canHost);
    if (ImGui::Button("Host", ImVec2(-FLT_MIN, 0))) action = RoomPanelAction::Host;
    ImGui::EndDisabled();

    ImGui::Separator();
    ImGui::TextWrapped("%s", state.room.status.c_str());
    if (!state.room.code.empty()) {
        ImGui::Text("Room code: %s", state.room.code.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy")) ImGui::SetClipboardText(state.room.code.c_str());
        if (state.showClose) ImGui::SameLine();
    }
    if (state.showClose && ImGui::SmallButton("Close room")) action = RoomPanelAction::Close;
    if (!state.notice.empty()) ImGui::TextWrapped("%s", state.notice.c_str());
    if (!state.backendError.empty()) ImGui::TextWrapped("%s", state.backendError.c_str());
    if (!state.buildNote.empty()) {
        ImGui::BeginDisabled();
        ImGui::TextWrapped("%s", state.buildNote.c_str());
        ImGui::EndDisabled();
    }

    ImGui::Spacing();
    if (const RoomPanelAction saved = DrawSettings(state, joinWidth, server); saved != RoomPanelAction::None)
        action = saved;
    // The height fits the content exactly; leave one side padding of extra room
    // below the last line (the Dummy also adds one ItemSpacing above itself).
    const ImGuiStyle& style = ImGui::GetStyle();
    ImGui::Dummy(ImVec2(0.0f, (std::max)(0.0f, style.WindowPadding.x - style.ItemSpacing.y)));
    ImGui::End();
    return action;
}

} // namespace ghost::ui
