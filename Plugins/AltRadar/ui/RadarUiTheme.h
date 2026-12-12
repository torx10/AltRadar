#pragma once

// AltRadar's own colours for its settings: warm charcoal cards, parchment text, copper headings
// and sage green for what is switched on. Pushed onto ImGui's style only while the settings draw,
// so the kit's Colors() reads them and POE2Fixer's other tabs keep the user's theme. Setup > Look
// turns them off.

#include <imgui.h>

namespace RadarUi {

class ThemeScope {
public:
    explicit ThemeScope(bool on) {
        if (!on) return;
        // Our light text needs our dark ground behind it, also on a light POE2Fixer theme.
        const ImVec2 p0 = ImGui::GetCursorScreenPos(), avail = ImGui::GetContentRegionAvail();
        const ImVec2 pad = ImGui::GetStyle().WindowPadding;
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p0.x - pad.x, p0.y - pad.y),
                                                  ImVec2(p0.x + avail.x + pad.x, p0.y + avail.y + pad.y),
                                                  IM_COL32(0x16, 0x14, 0x12, 0xFF));
        Set(ImGuiCol_Text, 0xECE6DA);
        Set(ImGuiCol_TextDisabled, 0x8A8275);
        Set(ImGuiCol_WindowBg, 0x181614);
        Set(ImGuiCol_ChildBg, 0x1F1C19);
        Set(ImGuiCol_PopupBg, 0x221F1B, 0.98f);
        Set(ImGuiCol_Border, 0x3A352E);
        Set(ImGuiCol_FrameBg, 0x2B2723);
        Set(ImGuiCol_FrameBgHovered, 0x36312B);
        Set(ImGuiCol_FrameBgActive, 0x423B33);
        Set(ImGuiCol_TitleBg, 0x1F1C19);
        Set(ImGuiCol_TitleBgActive, 0x2B2723);
        Set(ImGuiCol_ScrollbarBg, 0x181614);
        Set(ImGuiCol_ScrollbarGrab, 0x3A352E);
        Set(ImGuiCol_ScrollbarGrabHovered, 0x4A433A);
        Set(ImGuiCol_ScrollbarGrabActive, 0x5A5146);
        Set(ImGuiCol_CheckMark, 0x7CCBA2);
        Set(ImGuiCol_SliderGrab, 0x5FA886);
        Set(ImGuiCol_SliderGrabActive, 0x8AD9B1);
        Set(ImGuiCol_Button, 0x302B26);
        Set(ImGuiCol_ButtonHovered, 0x3E3730);
        Set(ImGuiCol_ButtonActive, 0x4B4239);
        Set(ImGuiCol_Header, 0x2A3830);
        Set(ImGuiCol_HeaderHovered, 0x34483D);
        Set(ImGuiCol_HeaderActive, 0x3D5749);
        Set(ImGuiCol_Separator, 0x3A352E);
        Set(ImGuiCol_SeparatorHovered, 0x5FA886);
        Set(ImGuiCol_SeparatorActive, 0x7CCBA2);
        Set(ImGuiCol_ResizeGrip, 0x5FA886, 0.25f);
        Set(ImGuiCol_ResizeGripHovered, 0x5FA886, 0.6f);
        Set(ImGuiCol_ResizeGripActive, 0x7CCBA2, 0.9f);
        Set(ImGuiCol_Tab, 0x24211D);
        Set(ImGuiCol_TabHovered, 0x34483D);
        Set(ImGuiCol_TabSelected, 0x2F4238);
        Set(ImGuiCol_TabSelectedOverline, 0x7CCBA2);
        Set(ImGuiCol_TabDimmed, 0x201D1A);
        Set(ImGuiCol_TabDimmedSelected, 0x2A3830);
        Set(ImGuiCol_TabDimmedSelectedOverline, 0x5FA886);
        Set(ImGuiCol_PlotHistogram, 0x7CCBA2);
        Set(ImGuiCol_TableHeaderBg, 0x27231F);
        Set(ImGuiCol_TableBorderStrong, 0x3A352E);
        Set(ImGuiCol_TableBorderLight, 0x312D27);
        Set(ImGuiCol_TableRowBg, 0x000000, 0.f);
        Set(ImGuiCol_TableRowBgAlt, 0xFFF2DC, 0.025f);
        Set(ImGuiCol_TextSelectedBg, 0x5FA886, 0.35f);
        Set(ImGuiCol_DragDropTarget, 0xE0A266);  // the kit's Accent: headings
    }
    ~ThemeScope() { ImGui::PopStyleColor(count_); }
    ThemeScope(const ThemeScope&) = delete;
    ThemeScope& operator=(const ThemeScope&) = delete;

private:
    void Set(ImGuiCol slot, unsigned rgb, float alpha = 1.f) {
        ImGui::PushStyleColor(slot, ImVec4(((rgb >> 16) & 0xFF) / 255.f, ((rgb >> 8) & 0xFF) / 255.f,
                                           (rgb & 0xFF) / 255.f, alpha));
        ++count_;
    }
    int count_ = 0;
};

} // namespace RadarUi
