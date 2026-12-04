#include "ui/room_panel.h"

#include "IModSDK.h"

#include <algorithm>
#include <cfloat>

namespace ghost::ui {

RoomPanelAction DrawRoomPanel(const RoomPanelState& state, std::string& joinCode) {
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
    // The height fits the content exactly; leave one side padding of extra room
    // below the last line (the Dummy also adds one ItemSpacing above itself).
    const ImGuiStyle& style = ImGui::GetStyle();
    ImGui::Dummy(ImVec2(0.0f, (std::max)(0.0f, style.WindowPadding.x - style.ItemSpacing.y)));
    ImGui::End();
    return action;
}

} // namespace ghost::ui
