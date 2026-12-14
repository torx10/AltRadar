#pragma once

// What every settings tab shares: the per-window UI state and the layout helpers on top of
// POE2Fixer's kit (cards, flowing checkboxes, confirm buttons, segmented choices, edit windows).

#include "data/RadarConfig.h"
#include "data/AltRadarVersion.h"
#include "data/AreaCensus.h"
#include "data/DisplayRulesStore.h"
#include "data/IconTables.h"
#include "data/TargetDatabase.h"
#include "data/TextUtil.h"
#include "data/Debounce.h"
#include "data/MemoryDiff.h"
#include "data/IdentifyShortcut.h"
#include "data/Presets.h"
#include "data/RadarDefaults.h"
#include "render/EntityMarkers.h"
#include "render/RadarOverlay.h"

#include <imgui.h>
#include <IconsFontAwesome6.h>
#if defined(_WIN32)
#include <shellapi.h>  // ShellExecuteW: open the presets folder
#endif
#include "plugin_sdk/PluginInfoWindow.h"
#include "plugin_sdk/PluginUi.h"
#include "ui/UiBlockerDetector.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <unordered_set>

namespace RadarUi {

// One kind of entity near the player (Markers > In this area).
struct HereRow {
    std::string path;
    std::string name;
    RadarData::DisplayRule seed;  // the entity as a rule: category, rarity, chest state
    size_t ruleIndex = SIZE_MAX;  // the rule that decides it; SIZE_MAX: none
    bool drawn = false;
    int count = 0;
    int group = 0;                // RadarData::RuleGroups::Group
};

struct UiState {
    char        rulePickerSearch[128]{};
    int         rulePickerCategory = 0;
    bool        rulePickerOpen = false;

    bool        pickerPoiMode = false;
    bool        pickerEntityMode = false;
    bool        pickerRoomMode = false;
    bool        pickerForIgnore = false;  // entity picker adds to the Ignore list instead
    char        ignoreNewName[128]{};
    char        ignoreNewPattern[256]{};
    bool        requestResetSettings = false;
    bool        requestResetCustomLandmarks = false;
    bool        requestResetLandmarkOverrides = false;
    std::string presetName;         // what Save calls the new preset
    std::string requestLoadPreset;  // loaded in Radar.cpp's DrawSettings (it reloads everything)
    std::string presetNote;         // what the last save or load said
    bool        displayRulesDirty = false;  // edited since the last save (Radar.cpp saves it on disable)
    RadarData::Debounce rulesSave;          // when the edited rules are written
    std::string rulesFingerprint;           // the rules as last seen, to spot an edit
    std::chrono::steady_clock::time_point rulesCheckedAt{};
    char        landmarkSearch[128]{};
    char        ruleSearch[128]{};
    std::vector<HereRow> hereRows;  // re-counted twice a second while the Markers tab is open
    std::chrono::steady_clock::time_point hereAt{};
    int         landmarkView = 0;  // LandmarkView

    bool        editModalOpen = false;
    RadarData::TargetEntry editTarget;
    std::string editAreaKey;
    bool        editGlobal = false;  // user landmark under "*" (all areas)
    bool        editIsNew = false;
    size_t      editStorageIndex = SIZE_MAX;

    bool                  editRoomOpen = false;
    RadarData::RoomTarget editRoom;
    size_t                editRoomIndex = SIZE_MAX;  // SIZE_MAX: a new room target
    bool                  editRoomGlobal = false;

    // Hotkeys (ui/RadarUiHotkeys.h). The radar hidden by its hotkey stays hidden until pressed
    // again or the plugin restarts; the setting itself is not touched, so DrawUI keeps running.
    RadarData::Hotkeys::GameKeys gameKeys;
    std::array<RadarData::Hotkeys::Trigger, RadarData::Hotkeys::kActionCount> hotkeyTriggers{};
    RadarData::Hotkeys::ChatGuard chat;
    RadarData::IdentifyShortcut::Trigger identify;
    bool        radarHidden = false;
    std::string toast;
    std::chrono::steady_clock::time_point toastAt{};
};

// ---------------------------------------------------------------------------
// Layout helpers on top of POE2Fixer's plugin UI kit (PluginUi.h): one card per section,
// labels in one measured column, a tip on every non-obvious control, dependents dimmed.
// ---------------------------------------------------------------------------
inline ImU32 ToU32(const ImVec4& c) { return ImGui::ColorConvertFloat4ToU32(c); }

// Lays items left to right, starting a new line when the next one would not fit.
struct Flow {
    float right;
    bool first = true;
    Flow() : right(ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x) {}
    void Next(float width) {
        if (!first && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right) ImGui::SameLine();
        first = false;
    }
    static float CheckWidth(const char* label) {
        return ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(label, nullptr, true).x;
    }
};

// A quiet button that asks before it acts. True on the frame the answer is yes.
inline bool ConfirmButton(const char* label, const char* popupId, const char* question, const char* tip = nullptr) {
    if (PluginUi::SubtleButton(label)) ImGui::OpenPopup(popupId);
    PluginUi::Tip(tip);
    return PluginUi::ConfirmPopup(popupId, question);
}

// A setting card: heading, then the body, then a gap before the next card.
template <class Body>
inline void Card(const char* id, const char* icon, const char* title, const char* help, Body&& body) {
    PluginUi::BeginCard(id);
    PluginUi::Heading(icon, title, help);
    body();
    PluginUi::EndCard();
    ImGui::Spacing();
}

// Two stacks of cards side by side when the tab is wide enough, else one under the other.
template <class Left, class Right>
inline void TwoColumns(const char* id, Left&& left, Right&& right) {
    if (!PluginUi::WideEnoughForTwoColumns()
        || !ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings)) {
        left();
        right();
        return;
    }
    ImGui::TableNextColumn();
    left();
    ImGui::TableNextColumn();
    right();
    ImGui::EndTable();
}


// An AltRadar info window (PluginInfoWindow.h). Unlocked: a title bar with POE2Fixer's gear menu
// (lock, out of game, reset place, close) and it can be dragged where you want it. Locked: fixed,
// no title bar, and clicks go through to the game. The first place is a share of the screen so it
// lands left of centre on any resolution; after that POE2Fixer remembers where it was put.
inline PluginSDK::InfoWindowOptions InfoWindowFor(const char* id, const char* title, bool locked,
                                                  const PluginSDK::Snapshot& snap, float yShare) {
    PluginSDK::InfoWindowOptions o;
    o.id = id;
    o.title = locked ? nullptr : title;
    o.flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    if (locked)
        o.flags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoMouseInputs
                   | ImGuiWindowFlags_NoBringToFrontOnFocus;
    const float h = snap.ScreenHeight > 0 ? static_cast<float>(snap.ScreenHeight) : 1080.f;
    o.defaultPos = ImVec2(h * 0.015f, h * yShare);
    return o;
}

// A row of buttons, the chosen one filled. True when the choice changed.
inline bool Segmented(const char* id, const char* const* labels, int count, int& value) {
    bool changed = false;
    ImGui::PushID(id);
    Flow flow;
    for (int i = 0; i < count; ++i) {
        flow.Next(PluginUi::ButtonWidth(labels[i]));
        const bool chosen = value == i;
        if (chosen ? ImGui::Button(labels[i]) : PluginUi::SubtleButton(labels[i])) {
            changed = value != i;
            value = i;
        }
    }
    ImGui::PopID();
    return changed;
}

inline bool DrawRgbEdit(const char* label, RadarData::Rgba8& c) {
    float rgb[3] = {c.r / 255.f, c.g / 255.f, c.b / 255.f};
    if (!ImGui::ColorEdit3(label, rgb, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel)) return false;
    c.r = static_cast<uint8_t>(rgb[0] * 255.f + 0.5f);
    c.g = static_cast<uint8_t>(rgb[1] * 255.f + 0.5f);
    c.b = static_cast<uint8_t>(rgb[2] * 255.f + 0.5f);
    return true;
}

// The window title, a stable id, and the kit's window padding.
inline bool BeginEditWindow(const char* title, const char* id, bool* open, float widthEm) {
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * widthEm, 0.f), ImGuiCond_Appearing);
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.4f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    const std::string name = std::string(title) + "###" + id;
    return ImGui::Begin(name.c_str(), open, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse);
}

// Save (filled) and Cancel (quiet), right-aligned. Returns 1 for Save, -1 for Cancel, 0 otherwise.
inline int SaveCancelFooter(bool canSave) {
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    const char* save = ICON_FA_CHECK "  Save";
    const char* cancel = "Cancel";
    PluginUi::AlignRight(PluginUi::ButtonWidth(save) + PluginUi::ButtonWidth(cancel) + ImGui::GetStyle().ItemSpacing.x);
    int result = 0;
    ImGui::BeginDisabled(!canSave);
    if (ImGui::Button(save)) result = 1;
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (PluginUi::SubtleButton(cancel)) result = -1;
    return result;
}

} // namespace RadarUi
