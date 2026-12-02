#pragma once

#include "data/RadarConfig.h"
#include "data/AltRadarVersion.h"
#include "data/DisplayRulesStore.h"
#include "data/IconTables.h"
#include "data/TargetDatabase.h"
#include "data/TextUtil.h"
#include "data/Debounce.h"
#include "data/MemoryDiff.h"
#include "data/Presets.h"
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
#include <cstdio>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <unordered_set>

namespace RadarUi {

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

struct RulePickerRow {
    enum class Kind {
        Entity,
        Tile,
        Mod,
    };

    Kind        kind = Kind::Entity;
    std::string name;
    std::string category;
    std::string detail;
    std::string seedValue;
};

inline constexpr RadarData::MarkerShape kMarkerShapes[] = {
    RadarData::MarkerShape::Circle,      RadarData::MarkerShape::Square,
    RadarData::MarkerShape::Triangle,    RadarData::MarkerShape::Diamond,
    RadarData::MarkerShape::Plus,        RadarData::MarkerShape::Star,
    RadarData::MarkerShape::Hexagon,     RadarData::MarkerShape::Pentagon,
    RadarData::MarkerShape::TriangleDown,RadarData::MarkerShape::ArrowUp,
    RadarData::MarkerShape::Cross,       RadarData::MarkerShape::Heart,
    RadarData::MarkerShape::Droplet,     RadarData::MarkerShape::Gem,
    RadarData::MarkerShape::Ring,        RadarData::MarkerShape::Shield,
    RadarData::MarkerShape::Exclamation, RadarData::MarkerShape::Skull,
    RadarData::MarkerShape::Crown,       RadarData::MarkerShape::Person,
    RadarData::MarkerShape::Chat,        RadarData::MarkerShape::Chest,
    RadarData::MarkerShape::Stairs,      RadarData::MarkerShape::MapPin,
    RadarData::MarkerShape::Portal,      RadarData::MarkerShape::Flask,
    RadarData::MarkerShape::Flag,        RadarData::MarkerShape::Eye,
    RadarData::MarkerShape::Coin,        RadarData::MarkerShape::Sword,
    RadarData::MarkerShape::Fang,        RadarData::MarkerShape::Claw,
};

inline std::string BaseNameForPath(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

using RadarData::WideToUtf8;

inline RadarData::DisplayRule SeedRuleFromEntity(const PluginSDK::Entity& e) {
    const std::string path = WideToUtf8(e.Path);
    const std::string base = BaseNameForPath(path);
    RadarData::DisplayRule rule;
    rule.source = "User";
    rule.name = base.empty() ? "New rule" : base;
    rule.categories = {RadarRender::EntityCategoryName(e)};
    if (!base.empty()) rule.matchTerms = {base};
    const bool isWaypoint = path.find("Waypoint") != std::string::npos;
    const bool isCheckpoint = path.find("Checkpoint") != std::string::npos;
    if (rule.categories[0] == "Player") {
        rule.markerShape = RadarData::MarkerShape::Person;
        rule.markerColor = {77, 242, 255, 255};
        rule.size = 4.5f;
        rule.reaction = "Friendly";
    } else if (rule.categories[0] == "Npc") {
        rule.markerShape = RadarData::MarkerShape::Chat;
        rule.markerColor = {255, 217, 51, 242};
        rule.size = 5.0f;
        rule.reaction = "Friendly";
    } else if (rule.categories[0] == "Chest") {
        rule.markerShape = RadarData::MarkerShape::Chest;
        rule.markerColor = {255, 179, 0, 255};
        rule.size = 6.0f;
        rule.chest = "Unopened";
    } else if (rule.categories[0] == "Transition") {
        rule.markerShape = RadarData::MarkerShape::Stairs;
        rule.markerColor = {102, 255, 153, 255};
        rule.size = 5.5f;
    } else if (rule.categories[0] == "Object" && isWaypoint) {
        rule.markerShape = RadarData::MarkerShape::MapPin;
        rule.markerColor = {64, 235, 255, 255};
        rule.size = 5.5f;
        rule.poi = "Yes";
    } else if (rule.categories[0] == "Object" && isCheckpoint) {
        rule.markerShape = RadarData::MarkerShape::Flag;
        rule.markerColor = {255, 217, 51, 255};
        rule.size = 5.5f;
        rule.poi = "Yes";
    } else if (rule.categories[0] == "Monster") {
        rule.markerShape = RadarData::MarkerShape::Circle;
        rule.markerColor = {255, 217, 38, 255};
        rule.size = 6.0f;
        if (e.Rarity >= 3) rule.rarity = "Unique";
        else if (e.Rarity == 2) rule.rarity = "Rare";
        else if (e.Rarity == 1) rule.rarity = "Magic";
        else rule.rarity = "Normal";
    }
    return rule;
}

inline RadarData::DisplayRule SeedRuleFromTilePath(std::string_view path) {
    RadarData::DisplayRule rule;
    rule.source = "User";
    const std::string pathStr(path);
    const std::string base = BaseNameForPath(pathStr);
    rule.name = base.empty() ? "Tile rule" : base;
    rule.categories = {"Tile"};
    rule.matchTerms = {pathStr};
    rule.markerShape = RadarData::MarkerShape::Diamond;
    rule.markerColor = {115, 191, 255, 224};
    rule.size = 5.0f;
    return rule;
}

inline RadarData::DisplayRule SeedRuleFromMonsterMod(std::string_view modId) {
    RadarData::DisplayRule rule;
    rule.source = "User";
    rule.name = std::string(modId);
    rule.categories = {"Monster"};
    rule.mods = {std::string(modId)};
    rule.markerShape = RadarData::MarkerShape::Exclamation;
    rule.markerColor = {180, 80, 255, 255};
    rule.size = 6.0f;
    return rule;
}

inline void DrawDisplayRuleCategoryChips(RadarData::DisplayRule& rule, const char* idPrefix) {
    static constexpr const char* kCategories[] = {
        "Monster", "Chest", "Npc", "Object", "Other", "Transition", "Player", "Tile"};
    for (int i = 0; i < static_cast<int>(sizeof(kCategories) / sizeof(kCategories[0])); ++i) {
        if (i != 0) ImGui::SameLine();
        const char* cat = kCategories[i];
        bool checked = std::find(rule.categories.begin(), rule.categories.end(), cat) != rule.categories.end();
        ImGui::PushID((std::string(idPrefix) + cat).c_str());
        const PluginUi::Palette pal = PluginUi::Colors();
        ImVec4 on = pal.Accent;
        on.w = 0.45f;
        ImGui::PushStyleColor(ImGuiCol_Button, checked ? on : pal.SurfaceVariant);
        on.w = 0.6f;
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, checked ? on : pal.Hover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal.Pressed);
        if (ImGui::SmallButton(cat)) {
            if (!checked) {
                if (std::find(rule.categories.begin(), rule.categories.end(), cat)
                    == rule.categories.end())
                    rule.categories.push_back(cat);
            } else {
                rule.categories.erase(
                    std::remove(rule.categories.begin(), rule.categories.end(), cat),
                    rule.categories.end());
            }
        }
        ImGui::PopStyleColor(3);
        ImGui::PopID();
    }
}

inline std::string JoinCsv(const std::vector<std::string>& values) {
    std::string out;
    for (size_t i = 0; i < values.size(); ++i) {
        if (i) out += ", ";
        out += values[i];
    }
    return out;
}

inline bool ContainsCaseInsensitiveUi(std::string_view text, std::string_view term) {
    if (term.empty()) return true;
    if (term.size() > text.size()) return false;
    for (size_t i = 0; i + term.size() <= text.size(); ++i) {
        bool ok = true;
        for (size_t j = 0; j < term.size(); ++j) {
            const unsigned char a = static_cast<unsigned char>(text[i + j]);
            const unsigned char b = static_cast<unsigned char>(term[j]);
            if (std::tolower(a) != std::tolower(b)) {
                ok = false;
                break;
            }
        }
        if (ok) return true;
    }
    return false;
}

inline void SplitCsv(const char* text, std::vector<std::string>& out) {
    out.clear();
    std::string cur;
    while (*text) {
        if (*text == ',') {
            size_t start = cur.find_first_not_of(" \t");
            size_t end = cur.find_last_not_of(" \t");
            if (start != std::string::npos) out.push_back(cur.substr(start, end - start + 1));
            cur.clear();
        } else {
            cur.push_back(*text);
        }
        ++text;
    }
    size_t start = cur.find_first_not_of(" \t");
    size_t end = cur.find_last_not_of(" \t");
    if (start != std::string::npos) out.push_back(cur.substr(start, end - start + 1));
}

inline void DrawMarkerShapeCombo(const char* label, RadarData::MarkerShape& shape) {
    const std::string preview = std::string("   ") + RadarData::MarkerShapeName(shape);
    if (ImGui::BeginCombo(label, preview.c_str())) {
        for (const auto candidate : kMarkerShapes) {
            const bool selected = candidate == shape;
            const std::string rowId = std::string("##markeropt") + RadarData::MarkerShapeName(candidate);
            if (ImGui::Selectable(rowId.c_str(), selected, 0, ImVec2(0.f, ImGui::GetFrameHeight())))
                shape = candidate;

            const ImVec2 min = ImGui::GetItemRectMin();
            const ImVec2 max = ImGui::GetItemRectMax();
            const float cy = (min.y + max.y) * 0.5f;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            if (dl) {
                RadarRender::DrawEntityMarker(dl, candidate, min.x + ImGui::GetFontSize() * 0.6f, cy, ImGui::GetFontSize() * 0.32f,
                                              IM_COL32(232, 220, 184, 255));
                dl->AddText(ImVec2(min.x + ImGui::GetFontSize() * 1.4f, cy - ImGui::GetFontSize() * 0.5f),
                            ImGui::GetColorU32(ImGuiCol_Text),
                            RadarData::MarkerShapeName(candidate));
            }
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (dl) {
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        const float cy = (min.y + max.y) * 0.5f;
        RadarRender::DrawEntityMarker(dl, shape, min.x + ImGui::GetFontSize() * 0.6f, cy, ImGui::GetFontSize() * 0.32f,
                                      IM_COL32(232, 220, 184, 255));
    }
}

inline void DrawRuneShapeGlyphCombo(const char* label, RadarData::MarkerShape& shape) {
    constexpr RadarData::MarkerShape kRuneShapeGlyphs[] = {
        RadarData::MarkerShape::Square,
        RadarData::MarkerShape::Circle,
        RadarData::MarkerShape::Diamond,
        RadarData::MarkerShape::Star,
        RadarData::MarkerShape::Cross,
        RadarData::MarkerShape::Sword,
    };
    if (shape == RadarData::MarkerShape::None) shape = RadarData::MarkerShape::Square;
    const std::string preview = std::string("   ") + RadarData::MarkerShapeName(shape);
    if (ImGui::BeginCombo(label, preview.c_str())) {
        for (const auto candidate : kRuneShapeGlyphs) {
            const bool selected = candidate == shape;
            const std::string rowId = std::string("##runeshapeglyph") + RadarData::MarkerShapeName(candidate);
            if (ImGui::Selectable(rowId.c_str(), selected, 0, ImVec2(0.f, 22.f)))
                shape = candidate;
            const ImVec2 min = ImGui::GetItemRectMin();
            const ImVec2 max = ImGui::GetItemRectMax();
            const float cy = (min.y + max.y) * 0.5f;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            if (dl) {
                RadarRender::DrawEntityMarker(dl, candidate, min.x + 11.f, cy, 6.f,
                                              IM_COL32(232, 220, 184, 255));
                dl->AddText(ImVec2(min.x + 24.f, min.y + 2.f),
                            ImGui::GetColorU32(ImGuiCol_Text),
                            RadarData::MarkerShapeName(candidate));
            }
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (dl) {
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        const float cy = (min.y + max.y) * 0.5f;
        RadarRender::DrawEntityMarker(dl, shape, min.x + 11.f, cy, 6.f,
                                      IM_COL32(232, 220, 184, 255));
    }
}

inline void DrawRuleSelect(const char* label, std::string& value,
                           std::initializer_list<const char*> options, float width = 108.f) {
    ImGui::SetNextItemWidth(width);
    const char* preview = value.empty() ? "any" : value.c_str();
    if (ImGui::BeginCombo(label, preview)) {
        const bool anySelected = value.empty();
        if (ImGui::Selectable("any", anySelected)) value.clear();
        if (anySelected) ImGui::SetItemDefaultFocus();
        for (const char* option : options) {
            const bool selected = value == option;
            if (ImGui::Selectable(option, selected)) value = option;
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
}

inline std::string DisplayRuleSummary(const RadarData::DisplayRule& rule) {
    std::string summary;
    summary += rule.categories.empty() ? "any type" : JoinCsv(rule.categories);
    if (!rule.subtypes.empty()) {
        summary += " · ";
        summary += JoinCsv(rule.subtypes);
    }
    if (!rule.states.empty()) {
        summary += " · ";
        summary += JoinCsv(rule.states);
    }
    if (!rule.matchTerms.empty()) {
        summary += " · \"";
        summary += JoinCsv(rule.matchTerms);
        summary += "\"";
    }
    if (!rule.models.empty()) {
        summary += " · model \"";
        summary += JoinCsv(rule.models);
        summary += "\"";
    }
    if (!rule.rarity.empty()) {
        summary += " · ";
        summary += rule.rarity;
    }
    if (!rule.reaction.empty()) {
        summary += " · ";
        summary += rule.reaction;
    }
    if (rule.hide) summary += " · hidden";
    return summary;
}

enum class RuleSection {
    StateHides,
    User,
    Seeded,
};

inline RuleSection GetRuleSection(const RadarData::DisplayRule& rule) {
    if (RadarData::IconTables::IsStateHideRule(rule)) return RuleSection::StateHides;
    return RadarData::MarkerShapeNameEquals(rule.source, "Seeded") ? RuleSection::Seeded
                                                                   : RuleSection::User;
}

inline size_t UserRuleInsertIndex(const std::vector<RadarData::DisplayRule>& rules) {
    size_t index = 0;
    while (index < rules.size() && GetRuleSection(rules[index]) == RuleSection::StateHides) ++index;
    return index;
}

inline std::string DisplayRulesFingerprint(const std::vector<RadarData::DisplayRule>& rules) {
    nlohmann::json j = nlohmann::json::array();
    for (const auto& rule : rules) j.push_back(RadarData::IconTables::WriteDisplayRule(rule));
    return j.dump();
}

inline void MarkDisplayRulesDirty(UiState& ui) {
    ui.displayRulesDirty = true;
    ui.rulesSave.Changed(std::chrono::steady_clock::now());
}

// Edits are spotted by comparing the rules' JSON a few times a second rather than every frame
// (100+ rules), wherever the settings change them (Markers, the Expedition marker on Mechanics).
inline void SpotDisplayRuleEdits(UiState& ui, const RadarData::IconTables& icons) {
    const auto now = std::chrono::steady_clock::now();
    if (now - ui.rulesCheckedAt < std::chrono::milliseconds(250)) return;
    ui.rulesCheckedAt = now;
    std::string fingerprint = DisplayRulesFingerprint(icons.displayRules);
    if (ui.rulesFingerprint.empty()) {
        ui.rulesFingerprint = std::move(fingerprint);
    } else if (fingerprint != ui.rulesFingerprint) {
        ui.rulesFingerprint = std::move(fingerprint);
        MarkDisplayRulesDirty(ui);
    }
}

// Writes the rules once the editing has stopped for a second. Called from the settings window and
// from the game frame, so closing the menu straight after an edit still saves it.
inline void SaveDisplayRulesIfDirty(UiState& ui, RadarData::IconTables& icons,
                                    const std::filesystem::path& pluginDir) {
    if (!ui.displayRulesDirty || !ui.rulesSave.Due(std::chrono::steady_clock::now(), ImGui::IsAnyItemActive())) return;
    RadarData::DisplayRulesStore::EnsureStableIds(icons.displayRules);
    std::string note;
    if (RadarData::DisplayRulesStore::Save(pluginDir, icons.displayRules, note)) {
        ui.displayRulesDirty = false;
        ui.rulesSave.Done();
        ui.rulesFingerprint = DisplayRulesFingerprint(icons.displayRules);
    } else {
        RadarData::RadarLog::Instance().Warn(note);
        ui.rulesSave.Changed(std::chrono::steady_clock::now());  // try again in a second, not every frame
    }
}

inline std::optional<size_t> FindPrevRuleInSection(const std::vector<RadarData::DisplayRule>& rules,
                                                   size_t index, RuleSection section) {
    while (index > 0) {
        --index;
        if (GetRuleSection(rules[index]) == section) return index;
    }
    return std::nullopt;
}

inline std::optional<size_t> FindNextRuleInSection(const std::vector<RadarData::DisplayRule>& rules,
                                                   size_t index, RuleSection section) {
    for (size_t i = index + 1; i < rules.size(); ++i) {
        if (GetRuleSection(rules[i]) == section) return i;
    }
    return std::nullopt;
}

inline void PushRuleCardStyle() {
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.f, 4.f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5.f, 4.f));
}

inline void PopRuleCardStyle() {
    ImGui::PopStyleVar(3);
}

inline void CenterCursorForCell(float width, float height);

inline void DrawRuleMarkerPreview(RadarData::MarkerShape shape, const RadarData::Rgba8& color,
                                  float radius = 6.f) {
    CenterCursorForCell(18.f, radius * 2.f + 2.f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float width = 18.f;
    const float x = p.x + width * 0.5f;
    const float y = p.y + radius + 2.f;
    RadarRender::DrawEntityMarker(dl, shape, x, y, radius,
                                  color.ToImU32());
    ImGui::Dummy(ImVec2(width, radius * 2.f + 2.f));
}

inline void DrawRuleOpacitySlider(const char* label, RadarData::Rgba8& color, float width = 108.f) {
    int opacity = static_cast<int>(color.a * 100 / 255);
    ImGui::SetNextItemWidth(width);
    if (ImGui::SliderInt(label, &opacity, 0, 100, "%d%%"))
        color.a = static_cast<uint8_t>((opacity * 255 + 50) / 100);
}

inline void DrawRuleEditorRowGap(float height = 6.f) { ImGui::Dummy(ImVec2(0.f, height)); }

inline void DrawRuleEditorTextLabel(const char* label, float width) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(width);
}

inline void DrawDisplayRuleMatcherFields(RadarData::DisplayRule& rule, bool editable,
                                         bool labelEditable, const char* idPrefix) {
    constexpr float kIdentityWidth = 260.f;
    constexpr float kMatchWidth = 368.f;
    constexpr float kFilterWidth = 92.f;

    ImGui::BeginGroup();
    char nameBuf[256]{};
    strncpy_s(nameBuf, rule.name.c_str(), sizeof(nameBuf) - 1);
    ImGui::BeginDisabled(!editable);
    DrawRuleEditorTextLabel("Name", kIdentityWidth);
    if (ImGui::InputTextWithHint((std::string(idPrefix) + "##name").c_str(), "rule name",
                                 nameBuf, sizeof(nameBuf)))
        rule.name = nameBuf;
    ImGui::EndDisabled();

    ImGui::SameLine();
    char labelBuf[256]{};
    strncpy_s(labelBuf, rule.label.c_str(), sizeof(labelBuf) - 1);
    ImGui::BeginDisabled(!labelEditable);
    DrawRuleEditorTextLabel("Label", kIdentityWidth);
    if (ImGui::InputTextWithHint((std::string(idPrefix) + "##label").c_str(),
                                 "label (optional)", labelBuf, sizeof(labelBuf)))
        rule.label = labelBuf;
    ImGui::EndDisabled();
    DrawRuleEditorRowGap();

    std::string matchCsv = JoinCsv(rule.matchTerms);
    char matchBuf[512]{};
    strncpy_s(matchBuf, matchCsv.c_str(), sizeof(matchBuf) - 1);
    ImGui::BeginDisabled(!editable);
    DrawRuleEditorTextLabel("Match", kMatchWidth);
    if (ImGui::InputTextWithHint((std::string(idPrefix) + "##match").c_str(),
                                 "metadata terms, comma-separated (blank = any)", matchBuf,
                                 sizeof(matchBuf)))
        SplitCsv(matchBuf, rule.matchTerms);
    ImGui::EndDisabled();

    ImGui::SameLine();
    std::string modsCsv = JoinCsv(rule.mods);
    char modsBuf[512]{};
    strncpy_s(modsBuf, modsCsv.c_str(), sizeof(modsBuf) - 1);
    ImGui::BeginDisabled(!editable);
    DrawRuleEditorTextLabel("Mods", kMatchWidth);
    if (ImGui::InputTextWithHint((std::string(idPrefix) + "##mods").c_str(),
                                 "monster mods: aura/buff/mod ids, comma-separated (blank = any)",
                                 modsBuf, sizeof(modsBuf)))
        SplitCsv(modsBuf, rule.mods);
    ImGui::EndDisabled();
    DrawRuleEditorRowGap();

    std::string modelsCsv = JoinCsv(rule.models);
    char modelsBuf[512]{};
    strncpy_s(modelsBuf, modelsCsv.c_str(), sizeof(modelsBuf) - 1);
    ImGui::BeginDisabled(!editable);
    DrawRuleEditorTextLabel("Model", kMatchWidth);
    if (ImGui::InputTextWithHint((std::string(idPrefix) + "##models").c_str(),
                                 "model (.ao) path terms, comma-separated (blank = any)",
                                 modelsBuf, sizeof(modelsBuf)))
        SplitCsv(modelsBuf, rule.models);
    ImGui::EndDisabled();
    DrawRuleEditorRowGap();

    if (!rule.subtypes.empty()) {
        const std::string subtypeCsv = JoinCsv(rule.subtypes);
        char subtypeBuf[256]{};
        strncpy_s(subtypeBuf, subtypeCsv.c_str(), sizeof(subtypeBuf) - 1);
        ImGui::BeginDisabled(true);
        DrawRuleEditorTextLabel("Subtypes", 380.f);
        ImGui::InputTextWithHint((std::string(idPrefix) + "##subtypes").c_str(),
                                 "entity subtypes", subtypeBuf, sizeof(subtypeBuf));
        ImGui::EndDisabled();
        DrawRuleEditorRowGap();
    }
    if (!rule.states.empty()) {
        const std::string stateCsv = JoinCsv(rule.states);
        char stateBuf[256]{};
        strncpy_s(stateBuf, stateCsv.c_str(), sizeof(stateBuf) - 1);
        ImGui::BeginDisabled(true);
        DrawRuleEditorTextLabel("States", 380.f);
        ImGui::InputTextWithHint((std::string(idPrefix) + "##states").c_str(),
                                 "entity states", stateBuf, sizeof(stateBuf));
        ImGui::EndDisabled();
        DrawRuleEditorRowGap();
    }

    ImGui::BeginDisabled(!editable);
    DrawDisplayRuleCategoryChips(rule, idPrefix);
    if (!editable && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("System-rule type filters are fixed by Alt Radar's built-in classifier.");
    }
    ImGui::EndDisabled();
    DrawRuleEditorRowGap();

    ImGui::BeginDisabled(!editable);
    DrawRuleEditorTextLabel("Rarity", kFilterWidth);
    DrawRuleSelect((std::string(idPrefix) + "##Rarity").c_str(), rule.rarity,
                   {"Normal", "Magic", "Rare", "Unique"}, kFilterWidth);
    ImGui::SameLine();
    DrawRuleEditorTextLabel("Reaction", kFilterWidth);
    DrawRuleSelect((std::string(idPrefix) + "##Reaction").c_str(), rule.reaction,
                   {"Hostile", "Friendly"}, kFilterWidth);
    ImGui::SameLine();
    DrawRuleEditorTextLabel("Life", 84.f);
    DrawRuleSelect((std::string(idPrefix) + "##Life").c_str(), rule.life, {"Alive", "Dead"}, 84.f);
    ImGui::SameLine();
    DrawRuleEditorTextLabel("Chest", kFilterWidth);
    DrawRuleSelect((std::string(idPrefix) + "##Chest").c_str(), rule.chest,
                   {"Opened", "Unopened"}, kFilterWidth);
    ImGui::SameLine();
    DrawRuleEditorTextLabel("POI", 74.f);
    DrawRuleSelect((std::string(idPrefix) + "##POI").c_str(), rule.poi, {"Yes", "No"}, 74.f);
    if (!editable && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("System-rule match conditions are fixed by Alt Radar's built-in "
                          "classifier. The action style below is editable.");
    }
    ImGui::EndDisabled();
    ImGui::EndGroup();
}

inline bool BeginRuleHeaderTable(const char* id) {
    ImGuiTableFlags flags = ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings
                            | ImGuiTableFlags_BordersInnerV;
    if (!ImGui::BeginTable(id, 6, flags)) return false;
    ImGui::TableSetupColumn("Expand", ImGuiTableColumnFlags_WidthFixed, 14.f);
    ImGui::TableSetupColumn("Toggle", ImGuiTableColumnFlags_WidthFixed, 28.f);
    ImGui::TableSetupColumn("Marker", ImGuiTableColumnFlags_WidthFixed, 26.f);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.34f);
    ImGui::TableSetupColumn("Summary", ImGuiTableColumnFlags_WidthStretch, 0.66f);
    ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthFixed, 104.f);
    ImGui::TableNextRow();
    return true;
}

inline void EndRuleHeaderTable() { ImGui::EndTable(); }

inline void CenterCursorForWidth(float width) {
    const float avail = ImGui::GetContentRegionAvail().x;
    if (avail > width) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - width) * 0.5f);
}

inline void CenterCursorForCell(float width, float height) {
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (avail.x > width) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail.x - width) * 0.5f);
    (void)height;
}

// Delete with a confirmation: true once the player said yes.
inline bool DrawTrashButton(const char* id, const ImVec2& /*size*/) {
    const float side = ImGui::GetFrameHeight();
    ImGui::PushID(id);
    if (PluginUi::SubtleButton(ICON_FA_TRASH, ImVec2(side, side))) ImGui::OpenPopup("##confirmDelete");
    PluginUi::Tip("Delete");
    const bool yes = PluginUi::ConfirmPopup("##confirmDelete", "Delete this? A built-in landmark is only switched off.",
                                            "Delete");
    ImGui::PopID();
    return yes;
}

inline bool DrawEditButton(const char* id, const ImVec2& /*size*/) {
    const float side = ImGui::GetFrameHeight();
    ImGui::PushID(id);
    const bool pressed = PluginUi::SubtleButton(ICON_FA_PEN, ImVec2(side, side));
    PluginUi::Tip("Edit");
    ImGui::PopID();
    return pressed;
}

inline void DrawRuleActionButtons(bool canMoveUp, bool canMoveDown, bool showDelete,
                                  bool& moveUp, bool& moveDown, bool& remove) {
    const ImVec2 buttonSize(ImGui::GetFrameHeight(), ImGui::GetFrameHeight());
    const float totalWidth = showDelete ? buttonSize.x * 3.f + 16.f : buttonSize.x * 2.f + 8.f;
    CenterCursorForWidth(totalWidth);
    ImGui::BeginDisabled(!canMoveUp);
    if (ImGui::ArrowButton("##up", ImGuiDir_Up)) moveUp = true;
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!canMoveDown);
    if (ImGui::ArrowButton("##down", ImGuiDir_Down)) moveDown = true;
    ImGui::EndDisabled();
    if (showDelete) {
        ImGui::SameLine();
        if (PluginUi::SubtleButton(ICON_FA_TRASH "##delete", buttonSize)) ImGui::OpenPopup("##confirmDelete");
        PluginUi::Tip("Delete this rule");
        if (PluginUi::ConfirmPopup("##confirmDelete", "Delete this rule? A built-in rule comes back with Restore defaults.",
                                   "Delete"))
            remove = true;
    }
}

inline void DrawRuleColorSourceCombo(const char* id, bool& useRuneshapeColor) {
    const char* preview = useRuneshapeColor ? "Runeshape if available" : "Static";
    if (!ImGui::BeginCombo(id, preview, ImGuiComboFlags_HeightLargest)) return;
    if (ImGui::Selectable("Static", !useRuneshapeColor)) useRuneshapeColor = false;
    if (ImGui::Selectable("Runeshape if available", useRuneshapeColor)) useRuneshapeColor = true;
    ImGui::EndCombo();
}

inline void DrawDisplayRuleStyleRow(bool hideEditable, bool& hideValue,
                                    RadarData::MarkerShape& shape, RadarData::Rgba8& color,
                                    float& size,
                                    bool* rememberUntilZone = nullptr,
                                    bool showRuneshapeColorSource = false,
                                    bool* useRuneshapeColor = nullptr) {
    ImGui::BeginGroup();
    DrawRuleEditorTextLabel("Marker", 132.f);
    DrawMarkerShapeCombo("##Marker", shape);
    ImGui::SameLine();
    if (showRuneshapeColorSource && useRuneshapeColor) {
        DrawRuleEditorTextLabel("Colour Source", 168.f);
        DrawRuleColorSourceCombo("##ColorSource", *useRuneshapeColor);
        ImGui::SameLine();
    }
    DrawRuleEditorTextLabel("Color", 72.f);
    ImVec4 colorEdit = color.ToImVec4();
    if (ImGui::ColorEdit4("##Color", &colorEdit.x,
                          ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar))
        color = RadarData::Rgba8::FromImVec4(colorEdit);
    ImGui::SameLine();
    DrawRuleEditorTextLabel("Opacity", 82.f);
    DrawRuleOpacitySlider("##Opacity", color, 82.f);
    ImGui::SameLine();
    DrawRuleEditorTextLabel("Size", 66.f);
    ImGui::DragFloat("##Size", &size, 0.1f, 0.5f, 80.f, "%.1f");

    DrawRuleEditorRowGap(3.f);

    ImGui::BeginDisabled(!hideEditable);
    ImGui::Checkbox("Hide", &hideValue);
    ImGui::EndDisabled();
    if (rememberUntilZone) {
        ImGui::SameLine();
        ImGui::Checkbox("Remember Discovered", rememberUntilZone);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("When this rule matches an entity, keep showing its last known marker location until you change zone.");
        }
    }

    ImGui::EndGroup();
}

inline void DrawDisplayRuleRow(size_t index, RadarData::IconTables& icons, RuleSection section) {
    auto& rule = icons.displayRules[index];
    ImGui::PushID(static_cast<int>(index));
    PushRuleCardStyle();
    bool open = false;
    bool moveUp = false;
    bool moveDown = false;
    bool remove = false;
    const bool canMoveUp = FindPrevRuleInSection(icons.displayRules, index, section).has_value();
    const bool canMoveDown = FindNextRuleInSection(icons.displayRules, index, section).has_value();
    if (BeginRuleHeaderTable("##customhdr")) {
        ImGui::TableSetColumnIndex(0);
        open = ImGui::TreeNodeEx("##customrule",
                                 ImGuiTreeNodeFlags_SpanFullWidth
                                     | ImGuiTreeNodeFlags_FramePadding,
                                 "");
        ImGui::TableSetColumnIndex(1);
        CenterCursorForCell(ImGui::GetFrameHeight(), ImGui::GetFrameHeight());
        ImGui::Checkbox("##enabled", &rule.enabled);
        ImGui::TableSetColumnIndex(2);
        DrawRuleMarkerPreview(rule.markerShape, rule.markerColor);
        ImGui::TableSetColumnIndex(3);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(rule.name.empty() ? "New rule" : rule.name.c_str());
        ImGui::TableSetColumnIndex(4);
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", DisplayRuleSummary(rule).c_str());
        ImGui::TableSetColumnIndex(5);
        ImGui::PushButtonRepeat(true);
        DrawRuleActionButtons(canMoveUp, canMoveDown, true, moveUp, moveDown, remove);
        ImGui::PopButtonRepeat();
        EndRuleHeaderTable();
    }
    if (moveUp) {
        if (const auto prev = FindPrevRuleInSection(icons.displayRules, index, section))
            std::swap(icons.displayRules[index], icons.displayRules[*prev]);
    }
    if (moveDown) {
        if (const auto next = FindNextRuleInSection(icons.displayRules, index, section))
            std::swap(icons.displayRules[index], icons.displayRules[*next]);
    }
    if (remove) {
        icons.displayRules.erase(icons.displayRules.begin() + static_cast<std::ptrdiff_t>(index));
        PopRuleCardStyle();
        ImGui::PopID();
        return;
    }
    if (open) {
        DrawRuleEditorRowGap(2.f);
        DrawDisplayRuleMatcherFields(rule, true, true, "##cat");
        DrawRuleEditorRowGap(2.f);
        const bool runeshapeEligible = RadarData::IsRuneshapeColourEligible(rule);
        DrawDisplayRuleStyleRow(true, rule.hide, rule.markerShape, rule.markerColor, rule.size,
                                &rule.rememberUntilZone,
                                runeshapeEligible, &rule.useRuneshapeColor);
        ImGui::TreePop();
    }
    PopRuleCardStyle();
    ImGui::PopID();
}

inline void DrawRulePicker(UiState& ui, PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap,
                           RadarData::IconTables& icons) {
    if (!ui.rulePickerOpen) return;
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSize(ImVec2(em * 48.f, em * 34.f), ImGuiCond_FirstUseEver);
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.45f),
                            ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("Add a marker rule###AltRadarRulePicker", &ui.rulePickerOpen, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    PluginUi::Hint("Everything the radar sees in this area. Click one to start a rule for it under My rules, "
                   "then open the rule to set how it is drawn.");
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##ruleSearch", ICON_FA_MAGNIFYING_GLASS "  Search by name, path or mod",
                             ui.rulePickerSearch, IM_ARRAYSIZE(ui.rulePickerSearch));

    const std::string query = ui.rulePickerSearch;
    std::vector<RulePickerRow> rows;
    rows.reserve(snap.Entities.size());

    std::unordered_set<std::string> seenEntities;
    std::unordered_set<std::string> seenTiles;
    std::unordered_map<std::string, RulePickerRow> modRows;

    auto queryMatches = [&](std::string_view a, std::string_view b = {},
                            std::string_view c = {}) {
        if (query.empty()) return true;
        return ContainsCaseInsensitiveUi(a, query) || ContainsCaseInsensitiveUi(b, query)
               || ContainsCaseInsensitiveUi(c, query);
    };

    for (const auto& e : snap.Entities) {
        if (!e.IsValid) continue;
        const std::string path = WideToUtf8(e.Path);
        if (path.empty()) continue;
        const std::string model =
            ctx && e.Components.Animated ? ctx->Components.ReadAnimated(e.Components.Animated).Path
                                         : std::string{};
        const std::string key =
            std::string(RadarRender::EntityCategoryName(e)) + "|" + path + "|" + model;
        if (!seenEntities.insert(key).second) continue;

        RulePickerRow row;
        row.kind = RulePickerRow::Kind::Entity;
        row.category = RadarRender::EntityCategoryName(e);
        row.name = BaseNameForPath(path);
        row.detail = model.empty() ? path : path + "  | model: " + model;
        row.seedValue = path;
        rows.push_back(std::move(row));

        if (ctx && e.Components.OMP != 0) {
            for (const auto& mod : ctx->Components.EnumerateMonsterMods(e.Components.OMP)) {
                if (mod.Id.empty()) continue;
                auto& rowRef = modRows[mod.Id];
                rowRef.kind = RulePickerRow::Kind::Mod;
                rowRef.category = "Mod";
                rowRef.name = mod.Id;
                rowRef.seedValue = mod.Id;
                if (!mod.Name.empty()) rowRef.detail = mod.Name;
                else if (!mod.Metadata.empty()) rowRef.detail = mod.Metadata;
            }
        }
    }

    if (ctx) {
        ctx->Terrain.EnumerateTgtLocations([&](const PluginSDK::TgtLocation& loc) {
            if (loc.Path.empty()) return true;
            if (!seenTiles.insert(loc.Path).second) return true;
            RulePickerRow row;
            row.kind = RulePickerRow::Kind::Tile;
            row.category = "Tile";
            row.name = BaseNameForPath(loc.Path);
            row.detail = loc.Path;
            row.seedValue = loc.Path;
            rows.push_back(std::move(row));
            return true;
        });
    }

    for (auto& [_, row] : modRows) rows.push_back(std::move(row));

    int counts[4] = {static_cast<int>(rows.size()), 0, 0, 0};
    for (const auto& row : rows) ++counts[row.kind == RulePickerRow::Kind::Entity ? 1 : row.kind == RulePickerRow::Kind::Tile ? 2 : 3];
    char kindLabels[4][48];
    std::snprintf(kindLabels[0], sizeof(kindLabels[0]), "All  %d###all", counts[0]);
    std::snprintf(kindLabels[1], sizeof(kindLabels[1]), "Entities  %d###ent", counts[1]);
    std::snprintf(kindLabels[2], sizeof(kindLabels[2]), "Tiles  %d###tile", counts[2]);
    std::snprintf(kindLabels[3], sizeof(kindLabels[3]), "Monster mods  %d###mod", counts[3]);
    const char* kinds[4] = {kindLabels[0], kindLabels[1], kindLabels[2], kindLabels[3]};
    Segmented("ruleKinds", kinds, 4, ui.rulePickerCategory);

    if (!ImGui::BeginTable("##rulePickList", 3,
                           ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp
                               | ImGuiTableFlags_BordersOuter,
                           ImVec2(0.f, 0.f))) {
        ImGui::End();
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, em * 5.f);
    ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 2.f);
    ImGui::TableHeadersRow();
    for (const auto& row : rows) {
        const bool kindFiltered =
            ui.rulePickerCategory == 0
            || (ui.rulePickerCategory == 1 && row.kind == RulePickerRow::Kind::Entity)
            || (ui.rulePickerCategory == 2 && row.kind == RulePickerRow::Kind::Tile)
            || (ui.rulePickerCategory == 3 && row.kind == RulePickerRow::Kind::Mod);
        if (!kindFiltered) continue;
        if (!queryMatches(row.name, row.detail, row.category)) continue;

        ImGui::PushID(row.seedValue.c_str());
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (ImGui::Selectable((row.name + "##pick").c_str(), false, ImGuiSelectableFlags_SpanAllColumns)) {
            if (row.kind == RulePickerRow::Kind::Entity) {
                for (const auto& e : snap.Entities) {
                    const std::string path = WideToUtf8(e.Path);
                    if (!e.IsValid || path != row.seedValue) continue;
                    icons.displayRules.insert(
                        icons.displayRules.begin()
                            + static_cast<std::ptrdiff_t>(UserRuleInsertIndex(icons.displayRules)),
                        SeedRuleFromEntity(e));
                    break;
                }
            } else if (row.kind == RulePickerRow::Kind::Tile) {
                icons.displayRules.insert(
                    icons.displayRules.begin()
                        + static_cast<std::ptrdiff_t>(UserRuleInsertIndex(icons.displayRules)),
                    SeedRuleFromTilePath(row.seedValue));
            } else {
                icons.displayRules.insert(
                    icons.displayRules.begin()
                        + static_cast<std::ptrdiff_t>(UserRuleInsertIndex(icons.displayRules)),
                    SeedRuleFromMonsterMod(row.seedValue));
            }
            RadarData::DisplayRulesStore::EnsureStableIds(icons.displayRules);
            MarkDisplayRulesDirty(ui);
            ui.rulePickerOpen = false;
            ImGui::PopID();
            break;
        }
        PluginUi::Tip(row.detail.c_str());
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", row.category.c_str());
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", row.detail.c_str());
        ImGui::PopID();
    }
    ImGui::EndTable();
    ImGui::End();
}

inline void DrawDisplayRuleSection(const char* label, RuleSection section,
                                   RadarData::IconTables& icons, std::string_view filter) {
    if (!ImGui::CollapsingHeader(label, ImGuiTreeNodeFlags_DefaultOpen)) return;
    bool any = false;
    for (size_t i = 0; i < icons.displayRules.size();) {
        if (RadarData::IconTables::IsRuneShapeOwnedRule(icons.displayRules[i])) {
            ++i;
            continue;
        }
        if (GetRuleSection(icons.displayRules[i]) != section
            || (!filter.empty() && !ContainsCaseInsensitiveUi(icons.displayRules[i].name, filter)
                && !ContainsCaseInsensitiveUi(DisplayRuleSummary(icons.displayRules[i]), filter))) {
            ++i;
            continue;
        }
        any = true;
        const size_t before = icons.displayRules.size();
        DrawDisplayRuleRow(i, icons, section);
        if (icons.displayRules.size() < before) continue;
        ++i;
    }
    if (!any) ImGui::TextDisabled(filter.empty() ? "No rules here." : "No rules here match the search.");
}

inline void DrawIgnoreSection(RadarData::TargetDatabase& db, UiState& ui, const std::filesystem::path& pluginDir,
                              RadarRender::RadarOverlay& overlay);

// Markers: the display rules (top-down, first match wins) and the entities never drawn.
inline void DrawDisplayRulesTab(RadarData::RadarConfig& cfg, RadarData::IconTables& icons,
                                UiState& ui, PluginSDK::Context* ctx,
                                const PluginSDK::Snapshot& snap,
                                const std::filesystem::path& pluginDir,
                                RadarData::TargetDatabase& db, RadarRender::RadarOverlay& overlay) {
    using namespace PluginUi;
    RadarData::DisplayRulesStore::EnsureStableIds(icons.displayRules);
    Card("##mkTop", ICON_FA_TAGS, "Markers",
         "How each monster, chest and object is drawn. Rules are checked top to bottom and the first\n"
         "that matches wins. A rule can match category, path, monster mods, rarity, reaction, life,\n"
         "chest state, subtype, state and minimap icon.", [&] {
        Flow flow;
        flow.Next(Flow::CheckWidth("Edge arrows on the minimap"));
        Check("Edge arrows on the minimap", "edgeMini", &cfg.EdgeIndicatorMinimap,
              "An arrow at the map's edge for a marked target outside the minimap.");
        flow.Next(Flow::CheckWidth("Edge arrows on the large map"));
        Check("Edge arrows on the large map", "edgeLarge", &cfg.EdgeIndicatorLargemap);
        ImGui::Spacing();
        Flow buttons;
        buttons.Next(ButtonWidth(ICON_FA_MAGNIFYING_GLASS "  Add from game data"));
        if (ImGui::Button(ICON_FA_MAGNIFYING_GLASS "  Add from game data")) {
            ui.rulePickerOpen = true;
            ui.rulePickerCategory = 0;
            ui.rulePickerSearch[0] = '\0';
        }
        Tip("Pick a monster, tile or monster mod seen in this area to start a rule from.");
        buttons.Next(ButtonWidth(ICON_FA_PLUS "  Blank rule"));
        if (SubtleButton(ICON_FA_PLUS "  Blank rule")) {
            RadarData::DisplayRule rule;
            rule.source = "User";
            icons.displayRules.insert(icons.displayRules.begin()
                                          + static_cast<std::ptrdiff_t>(UserRuleInsertIndex(icons.displayRules)),
                                      rule);
            RadarData::DisplayRulesStore::EnsureStableIds(icons.displayRules);
            MarkDisplayRulesDirty(ui);
        }
        buttons.Next(ButtonWidth(ICON_FA_ROTATE_LEFT "  Restore defaults"));
        if (ConfirmButton(ICON_FA_ROTATE_LEFT "  Restore defaults", "##restoreRules",
                          "Put the built-in rules back as they shipped? Your own rules stay.")) {
            std::string note;
            if (RadarData::DisplayRulesStore::RestoreDefaults(pluginDir, icons.displayRules, note))
                RadarData::RadarLog::Instance().Info(note);
            else
                RadarData::RadarLog::Instance().Warn(note);
            MarkDisplayRulesDirty(ui);
        }
    });

    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##ruleSearch", ICON_FA_MAGNIFYING_GLASS "  Find a rule by name or what it matches",
                             ui.ruleSearch, IM_ARRAYSIZE(ui.ruleSearch));
    const std::string_view filter = ui.ruleSearch;
    ImGui::BeginChild("##ruleScroll", ImVec2(0, 0), false, ImGuiWindowFlags_AlwaysVerticalScrollbar);
    DrawDisplayRuleSection("Hidden by state", RuleSection::StateHides, icons, filter);
    DrawDisplayRuleSection("My rules", RuleSection::User, icons, filter);
    DrawDisplayRuleSection("Built-in rules", RuleSection::Seeded, icons, filter);
    if (ImGui::CollapsingHeader("Never drawn")) DrawIgnoreSection(db, ui, pluginDir, overlay);
    ImGui::EndChild();
    RadarData::DisplayRulesStore::EnsureStableIds(icons.displayRules);
}

inline RadarData::DisplayRule BuildExpeditionRuleDefault() {
    RadarData::DisplayRule rule;
    rule.enabled = true;
    rule.id = "stock.expedition";
    rule.source = RadarData::IconTables::kRuneShapeOwnedSource;
    rule.name = "Expedition";
    rule.categories = {"Other"};
    rule.matchTerms = {"Expedition2/Expedition2Encounter"};
    rule.markerShape = RadarData::MarkerShape::Square;
    rule.markerColor = {38, 230, 217, 255};
    rule.size = 7.f;
    rule.label = "Expedition";
    rule.navigable = true;
    rule.useRuneshapeColor = true;
    return rule;
}

inline RadarData::DisplayRule& EnsureExpeditionRule(RadarData::IconTables& icons) {
    size_t keepIndex = SIZE_MAX;
    for (size_t i = 0; i < icons.displayRules.size(); ++i) {
        auto& rule = icons.displayRules[i];
        if (!RadarData::IconTables::IsRuneShapeOwnedRule(rule)) continue;
        RadarData::IconTables::NormalizeDisplayRule(rule);
        if (keepIndex == SIZE_MAX) {
            keepIndex = i;
            continue;
        }
    }
    if (keepIndex != SIZE_MAX) {
        for (size_t i = icons.displayRules.size(); i-- > 0;) {
            if (i == keepIndex || !RadarData::IconTables::IsRuneShapeOwnedRule(icons.displayRules[i])) continue;
            icons.displayRules.erase(icons.displayRules.begin() + static_cast<std::ptrdiff_t>(i));
            if (i < keepIndex) --keepIndex;
        }
        return icons.displayRules[keepIndex];
    }
    icons.displayRules.push_back(BuildExpeditionRuleDefault());
    return icons.displayRules.back();
}

// League mechanics: Expedition / Runeshape and the Azmeri wisps.
inline void DrawMechanicsTab(RadarData::RadarConfig& cfg, RadarData::IconTables& icons, PluginSDK::Context* ctx) {
    using namespace PluginUi;
    Card("##mRuneshape", ICON_FA_GEM, "Expedition and Runeshape",
         "Rune weights come from POE2Fixer (Radar > RuneShape); a plugin cannot change them.", [&] {
        Check("Show weights on the map", "runeWeights", &cfg.RuneShapeShowWeights);
        const LabelColumn col({"Minimum weight", "Marker", "Colour", "Size"});
        SliderIntRow(col, "Minimum weight", "##runeMinWeight", &cfg.RuneShapeMinimumWeight, -100, 100, "%d",
                     "Runeshapes below this weight get no weight label and no path.");

        ImGui::Spacing();
        auto& rule = EnsureExpeditionRule(icons);
        rule.categories = {"Other"};
        rule.matchTerms = {"Expedition2/Expedition2Encounter"};
        rule.label = "Expedition";
        ImGui::PushID("RuneShapeExpeditionRule");
        Check("Expedition marker", "expeditionRule", &rule.enabled, "The marker on Expedition encounters.");
        ImGui::BeginDisabled(!rule.enabled);
        col.Row("Marker");
        DrawRuneShapeGlyphCombo("##ExpeditionGlyph", rule.markerShape);
        col.RowNoWidth("Colour");
        ImGui::Checkbox("Runeshape colour", &rule.useRuneshapeColor);
        Tip("Use the Runeshape's own colour; the swatch is used when it has none.");
        ImGui::SameLine();
        ImVec4 colorEdit = rule.markerColor.ToImVec4();
        if (Swatch("##ExpeditionFallbackColor", colorEdit)) rule.markerColor = RadarData::Rgba8::FromImVec4(colorEdit);
        SliderFloatRow(col, "Size", "##ExpeditionMarkerSize", &rule.size, 1.5f, 22.f, "%.1f");
        ImGui::EndDisabled();
        ImGui::PopID();
    });

    Card("##mWeights", ICON_FA_SCALE_BALANCED, "Rune weights here",
         "The weights POE2Fixer gives each Runeshape in this area and each recipe it can make: a recipe's\n"
         "weight is the sum of your per-rune weights over its slots. Change the per-rune weights in\n"
         "POE2Fixer: Radar > RuneShape (a plugin can read the results but not the weights themselves).", [&] {
        std::vector<PluginSDK::Runeshape> runeshapes;
        if (ctx) {
            try {
                runeshapes = ctx->Runeshape.Runeshapes();
            } catch (...) {
                runeshapes.clear();
            }
        }
        if (runeshapes.empty()) {
            Hint("No Runeshapes in this area. Stand in an Expedition area to see their weights.");
            return;
        }
        std::stable_sort(runeshapes.begin(), runeshapes.end(),
                         [](const auto& a, const auto& b) { return a.comboWeight > b.comboWeight; });
        bool anyWeight = false;
        for (const auto& r : runeshapes) anyWeight |= r.comboWeight != 0;
        if (!anyWeight) Hint("Every weight is 0: no per-rune weights are set in POE2Fixer (Radar > RuneShape).");
        const Palette pal = Colors();
        for (const auto& r : runeshapes) {
            ImGui::PushID(static_cast<int>(r.entityId & 0x7FFFFFFF));
            char title[160];
            std::snprintf(title, sizeof(title), "%s  |  best weight %d%s", r.anchorName.empty() ? "Runeshape" : r.anchorName.c_str(),
                          r.comboWeight, r.completed ? "  (done)" : "");
            const bool belowMin = r.comboWeight < cfg.RuneShapeMinimumWeight;
            ImGui::PushStyleColor(ImGuiCol_Text, r.completed || belowMin ? pal.TextDisabled : pal.Text);
            const bool open = Disclosure(title, "runeshape");
            ImGui::PopStyleColor();
            if (belowMin && !r.completed) Tip("Below the minimum weight: no weight label and no path.");
            if (open) {
                auto rewards = ctx->Runeshape.Rewards(r.entityId);
                std::stable_sort(rewards.begin(), rewards.end(),
                                 [](const auto& a, const auto& b) { return a.comboWeight > b.comboWeight; });
                if (rewards.empty()) Hint("No recipes read yet.");
                else if (ImGui::BeginTable("recipes", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::TableSetupColumn("Reward", ImGuiTableColumnFlags_WidthStretch, 2.f);
                    ImGui::TableSetupColumn("Weight", ImGuiTableColumnFlags_WidthStretch, 0.6f);
                    ImGui::TableSetupColumn("Runes", ImGuiTableColumnFlags_WidthStretch, 0.6f);
                    ImGui::TableSetupColumn("Price", ImGuiTableColumnFlags_WidthStretch, 0.8f);
                    ImGui::TableHeadersRow();
                    for (const auto& w : rewards) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        if (w.count > 1) ImGui::Text("%dx %s", w.count, w.name.c_str());
                        else ImGui::TextUnformatted(w.name.c_str());
                        if (!w.propagatingRunes.empty())
                            Tip(("Carries over to the next remnant: " + w.propagatingRunes).c_str());
                        ImGui::TableNextColumn();
                        if (w.comboWeight == r.comboWeight && r.comboWeight != 0) ImGui::TextColored(pal.Accent, "%d", w.comboWeight);
                        else ImGui::Text("%d", w.comboWeight);
                        ImGui::TableNextColumn();
                        ImGui::Text("%d", w.recipeSize);
                        ImGui::TableNextColumn();
                        if (w.priced) ImGui::Text("%.0fc", w.totalChaos);
                        else ImGui::TextDisabled("-");
                    }
                    ImGui::EndTable();
                }
            }
            ImGui::PopID();
        }
    });

    Card("##mWisps", ICON_FA_WIND, "Azmeri wisps",
         "Wisp deposits in the Wildwood and Flotsam. The harvest route is on the PathFinder tab.", [&] {
        Check("Size the markers by deposit", "wispScale", &cfg.ScaleWispsBySize,
              "Large deposits 100%, medium 85%, small 70%.");
        Check("Wisp counter window", "wispCounter", &cfg.ShowWispCounter, "How many deposits of each kind the area has.");
        ImGui::SameLine();
        ImGui::BeginDisabled(!cfg.ShowWispCounter);
        Check("Locked", "wispCounterLocked", &cfg.WispCounterLocked,
              "Unlocked: drag the window by its title bar to where you want it.\n"
              "Locked: it stays put, has no title bar, and clicks go through it to the game.");
        ImGui::EndDisabled();
        Check("Find far deposits", "wispFar", &cfg.ScanFarWisps,
              "Also read sleeping entities so every deposit of the area shows. Costly: the game then\n"
              "reports every sleeping entity of the map, so leave it off if frames get slow.");
    });
}

// Wisp deposits by kind, in a window with the host's gear menu. Returns true when it was closed.
inline bool DrawWispCounter(PluginSDK::Context* ctx, RadarData::RadarConfig& cfg, const std::array<int, 5>& counts,
                            const PluginSDK::Snapshot& snap) {
    if (!ctx || !cfg.ShowWispCounter || std::all_of(counts.begin(), counts.end(), [](int c) { return c == 0; })) return false;
    const auto o = InfoWindowFor("wisps", "Wisps", cfg.WispCounterLocked, snap, 0.25f);
    ImGui::SetNextWindowBgAlpha(0.6f);
    {
        PluginSDK::InfoWindow window(ctx->Overlay, o, &cfg.ShowWispCounter);
        if (window)
            for (size_t i = 0; i < counts.size(); ++i)
                if (counts[i] > 0) ImGui::Text("%-8s %d", RadarData::kWispKindNames[i], counts[i]);
    }
    return !cfg.ShowWispCounter;
}

inline void PushPoiActionButtonStyle() {  // quiet buttons in the theme's colours
    const PluginUi::Palette pal = PluginUi::Colors();
    ImGui::PushStyleColor(ImGuiCol_Button, pal.SurfaceVariant);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.Hover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal.Pressed);
    ImGui::PushStyleColor(ImGuiCol_Text, pal.Text);
}

inline void PopPoiActionButtonStyle() { ImGui::PopStyleColor(4); }

inline bool DrawPoiCategoryHeader(const char* id, const char* label, bool defaultOpen) {
    ImGui::PushID(id);
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_Framed | ImGuiTreeNodeFlags_SpanAvailWidth
                               | ImGuiTreeNodeFlags_AllowOverlap;
    if (defaultOpen) flags |= ImGuiTreeNodeFlags_DefaultOpen;
    const bool open = ImGui::TreeNodeEx(label, flags);
    ImGui::PopID();
    return open;
}

inline bool TargetMatchesLandmarkSearch(const RadarData::TargetEntry& target,
                                        std::string_view areaLabel,
                                        std::string_view search) {
    if (search.empty()) return true;
    return ContainsCaseInsensitiveUi(target.name, search)
           || ContainsCaseInsensitiveUi(target.path, search)
           || ContainsCaseInsensitiveUi(target.category, search)
           || ContainsCaseInsensitiveUi(areaLabel, search);
}

inline bool ShouldIncludeLandmarkTarget(const RadarData::TargetDatabase& db,
                                        const RadarData::TargetEntry& target,
                                        const std::string& areaKey,
                                        bool userOnly) {
    if (userOnly) return target.category == "User";
    if (target.category != "User"
        && db.HasUserOverrideFor(RadarData::NormalizeAreaKey(areaKey), target))
        return false;
    return true;
}

inline void DrawTargetIconCell(const RadarData::TargetEntry& t, const RadarData::IconTables& icons) {
    if (!t.showIcon) return;
    const auto iconDef = RadarRender::PoiDrawCache::ResolvePoiIcon(t, icons);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const auto shape = iconDef.markerShape == RadarData::MarkerShape::None ? RadarData::MarkerShape::Circle
                                                                           : iconDef.markerShape;
    const float half = ImGui::GetFrameHeight() * 0.5f;
    RadarRender::DrawEntityMarker(ImGui::GetWindowDrawList(), shape, p.x + half * 0.9f, p.y + half, half * 0.45f,
                                  iconDef.markerColor.ToImU32());
}

// How a landmark or room target is drawn, on the window's label column. Every label used here is
// in kLookLabels so the column fits them.
inline constexpr const char* kLookLabels[] = {"Icon", "Marker", "Marker colour", "Icon size"};
inline void DrawTargetIconFields(RadarData::TargetEntry& t, const RadarData::IconTables& icons,
                                 const PluginUi::LabelColumn& col) {
    using namespace PluginUi;
    Check("Show an icon", "showIcon", &t.showIcon, "Off: only the name is drawn.");
    ImGui::BeginDisabled(!t.showIcon);
    col.Row("Icon");
    // PoiDrawCache::ResolvePoiIcon uses the named icon only when no marker shape is set.
    if (ImGui::BeginCombo("##icon", t.iconName.empty() ? "A marker shape" : t.iconName.c_str())) {
        if (ImGui::Selectable("A marker shape", t.iconName.empty())) {
            t.iconName.clear();
            if (t.markerShape == RadarData::MarkerShape::None) t.markerShape = RadarData::DefaultTargetMarkerShape();
        }
        for (const auto* table : {&icons.baseIcons, &icons.chestIcons, &icons.breachIcons,
                                  &icons.deliriumIcons, &icons.expeditionIcons}) {
            std::vector<std::string> names;
            for (const auto& [name, _] : *table) names.push_back(name);
            std::sort(names.begin(), names.end());
            for (const auto& name : names)
                if (ImGui::Selectable(name.c_str(), t.iconName == name)) {
                    t.iconName = name;
                    t.markerShape = RadarData::MarkerShape::None;
                }
        }
        ImGui::EndCombo();
    }
    Tip("A game icon, or a marker shape in a colour you choose.");
    ImGui::BeginDisabled(!t.iconName.empty());
    col.Row("Marker");
    DrawMarkerShapeCombo("##markerShape", t.markerShape);
    col.RowNoWidth("Marker colour");
    ImVec4 markerColor = t.markerColor.ToImVec4();
    if (Swatch("##markerColour", markerColor)) t.markerColor = RadarData::Rgba8::FromImVec4(markerColor);
    ImGui::EndDisabled();
    SliderFloatRow(col, "Icon size", "##iconSize", &t.iconSize, 5.f, 80.f, "%.0f");
    ImGui::EndDisabled();
}

inline void DrawTargetIndicesTable(RadarData::TargetDatabase& db,
                                   const std::vector<size_t>& indices,
                                   const std::string& areaKey, UiState& ui,
                                   RadarRender::RadarOverlay& overlay,
                                   const std::filesystem::path& pluginDir,
                                   bool userOnly = false,
                                   std::string_view search = {}) {
    if (indices.empty()) return;

    const std::string areaLabel = db.DisplayNameForArea(areaKey);

    size_t visibleCount = 0;
    for (size_t idx : indices) {
        if (idx >= db.storage.size()) continue;
        if (!ShouldIncludeLandmarkTarget(db, db.storage[idx], areaKey, userOnly)) continue;
        if (!TargetMatchesLandmarkSearch(db.storage[idx], areaLabel, search)) continue;
        ++visibleCount;
    }
    if (visibleCount == 0) return;

    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(6.f, 2.f));
    ImGui::PushID(areaKey.c_str());
    const ImGuiTableFlags tblFlags = ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg
                                     | ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable("poi", 9, tblFlags)) {
        ImGui::PopID();
        ImGui::PopStyleVar();
        return;
    }
    // Name and game path share what is left (a clipped path shows whole in its tooltip).
    const float em = ImGui::GetFontSize(), cell = ImGui::GetFrameHeight();
    ImGui::TableSetupColumn("##on", ImGuiTableColumnFlags_WidthFixed, cell);
    ImGui::TableSetupColumn("##icon", ImGuiTableColumnFlags_WidthFixed, em * 1.6f);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableSetupColumn("Game path", ImGuiTableColumnFlags_WidthStretch, 1.4f);
    ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, em * 2.2f);
    ImGui::TableSetupColumn("Count", ImGuiTableColumnFlags_WidthFixed, em * 2.8f);
    ImGui::TableSetupColumn("Draw path", ImGuiTableColumnFlags_WidthFixed, std::max(cell, ImGui::CalcTextSize("Draw path").x));
    ImGui::TableSetupColumn("##edit", ImGuiTableColumnFlags_WidthFixed, cell);
    ImGui::TableSetupColumn("##del", ImGuiTableColumnFlags_WidthFixed, cell);
    ImGui::TableHeadersRow();
    const auto save = [&](size_t idx, const RadarData::TargetEntry& t) {
        overlay.cache.InvalidatePoi();
        if (t.category == "User") db.SaveUser(pluginDir);
        else db.SaveBundledOverride(idx, pluginDir);
    };

    for (size_t idx : indices) {
        if (idx >= db.storage.size()) continue;
        auto& t = db.storage[idx];
        if (!ShouldIncludeLandmarkTarget(db, t, areaKey, userOnly)) continue;
        if (!TargetMatchesLandmarkSearch(t, areaLabel, search)) continue;
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        bool enabled = t.enabled;
        if (ImGui::Checkbox(("##en" + std::to_string(idx)).c_str(), &enabled)) {
            t.enabled = enabled;
            save(idx, t);
        }
        PluginUi::Tip("Show it on the map");
        ImGui::TableSetColumnIndex(1);
        DrawTargetIconCell(t, overlay.icons);
        ImGui::TableSetColumnIndex(2);
        ImGui::AlignTextToFramePadding();
        if (t.category == "User") {
            ImGui::TextColored(PluginUi::Colors().Accent, "%s", t.name.c_str());
        } else {
            ImGui::TextUnformatted(t.name.c_str());
        }
        if (t.category == "User") PluginUi::Tip("A landmark you added");
        ImGui::TableSetColumnIndex(3);
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", t.path.c_str());
        PluginUi::Tip(t.path.c_str());
        ImGui::TableSetColumnIndex(4);
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%.0f", t.iconSize);
        ImGui::TableSetColumnIndex(5);
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%d", t.expectedCount);
        PluginUi::Tip("How many of it an area has");
        ImGui::TableSetColumnIndex(6);
        ImGui::PushID(static_cast<int>(idx));
        {
            const PluginUi::Palette pal = PluginUi::Colors();
            CenterCursorForCell(cell, cell);
            ImGui::PushStyleColor(ImGuiCol_Text, t.drawPath ? pal.Accent : pal.TextDisabled);
            if (PluginUi::SubtleButton(ICON_FA_ROUTE "##path", ImVec2(cell, cell))) {
                t.drawPath = !t.drawPath;
                save(idx, t);
            }
            ImGui::PopStyleColor();
            PluginUi::Tip(t.drawPath ? "On: the PathFinder leads you here. Click to turn off."
                                     : "Off: click to have the PathFinder lead you here.");
        }
        ImGui::PopID();
        ImGui::TableSetColumnIndex(7);
        ImGui::PushID(static_cast<int>(idx * 2));
        PushPoiActionButtonStyle();
        CenterCursorForCell(ImGui::GetFrameHeight(), ImGui::GetFrameHeight());
        if (DrawEditButton("##edit", ImVec2(22.f, 20.f))) {
            ui.editTarget = t;
            ui.editAreaKey = areaKey;
            ui.editGlobal = areaKey == "*";
            ui.editIsNew = false;
            ui.editStorageIndex = idx;
            ui.editModalOpen = true;
        }
        PopPoiActionButtonStyle();
        ImGui::PopID();
        ImGui::TableSetColumnIndex(8);
        ImGui::PushID(static_cast<int>(idx * 2 + 1));
        PushPoiActionButtonStyle();
        CenterCursorForCell(ImGui::GetFrameHeight(), ImGui::GetFrameHeight());
        if (DrawTrashButton("##delete", ImVec2(22.f, 20.f))) {
            if (t.category == "User") {
                db.RemoveUserTargetFromArea(idx, areaKey);
                db.SaveUser(pluginDir);
            } else {
                t.enabled = false;
                db.SaveBundledOverride(idx, pluginDir);
            }
            overlay.cache.InvalidatePoi();
        }
        PopPoiActionButtonStyle();
        ImGui::PopID();
    }
    ImGui::EndTable();
    ImGui::PopID();
    ImGui::PopStyleVar();
}

inline void DrawAreaTargetTable(RadarData::TargetDatabase& db, const std::string& areaKey,
                                UiState& ui, RadarRender::RadarOverlay& overlay,
                                const std::filesystem::path& pluginDir,
                                bool userOnly = false,
                                std::string_view search = {},
                                std::string_view globalSource = {}) {
    const std::string key = RadarData::NormalizeAreaKey(areaKey);
    if (key == "*" || key == "GLOBAL") {
        const auto& globalIndices = RadarData::MarkerShapeNameEquals(globalSource, "Endgame")
                                        ? db.endgameGlobalTargets
                                        : db.actsGlobalTargets;
        DrawTargetIndicesTable(db, globalIndices, key, ui, overlay, pluginDir,
                               userOnly, search);
        return;
    }
    auto it = db.byArea.find(key);
    if (it == db.byArea.end()) return;
    DrawTargetIndicesTable(db, it->second, key, ui, overlay, pluginDir, userOnly,
                           search);
}

// How many landmarks of an area show (enabled or not), after the search.
inline int CountMatchingTargets(const RadarData::TargetDatabase& db, const std::string& areaKey,
                                bool userOnly, std::string_view search,
                                std::string_view globalSource = {}) {
    const std::string key = RadarData::NormalizeAreaKey(areaKey);
    const std::vector<size_t>* indices = nullptr;
    if (key == "*" || key == "GLOBAL") {
        indices = RadarData::MarkerShapeNameEquals(globalSource, "Endgame")
                      ? &db.endgameGlobalTargets
                      : &db.actsGlobalTargets;
    } else if (auto it = db.byArea.find(key); it != db.byArea.end()) {
        indices = &it->second;
    }
    if (!indices) return 0;
    const std::string areaLabel = db.DisplayNameForArea(areaKey);
    int count = 0;
    for (size_t idx : *indices) {
        if (idx >= db.storage.size()) continue;
        const auto& target = db.storage[idx];
        if (!ShouldIncludeLandmarkTarget(db, target, key, userOnly)) continue;
        if (TargetMatchesLandmarkSearch(target, areaLabel, search)) ++count;
    }
    return count;
}

inline bool AreaHasMatchingTargets(const RadarData::TargetDatabase& db, const std::string& areaKey,
                                   bool userOnly, std::string_view search,
                                   std::string_view globalSource = {}) {
    return CountMatchingTargets(db, areaKey, userOnly, search, globalSource) > 0;
}

inline bool DrawAreaSubNode(RadarData::TargetDatabase& db, const std::string& areaKey,
                            const std::string& label, bool isCurrent, bool defaultOpen,
                            UiState& ui, RadarRender::RadarOverlay& overlay,
                            const std::filesystem::path& pluginDir,
                            bool userOnly = false,
                            std::string_view search = {},
                            std::string_view globalSource = {}) {
    const int count = CountMatchingTargets(db, areaKey, userOnly, search, globalSource);
    if (count == 0) return false;
    ImGui::PushID(areaKey.c_str());
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth;
    if (defaultOpen) flags |= ImGuiTreeNodeFlags_DefaultOpen;
    if (isCurrent) ImGui::PushStyleColor(ImGuiCol_Text, PluginUi::Colors().Accent);
    const bool open = ImGui::TreeNodeEx("##area", flags, "%s", label.c_str());
    if (isCurrent) ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::TextDisabled("%d", count);
    if (open) {
        DrawAreaTargetTable(db, areaKey, ui, overlay, pluginDir, userOnly,
                            search, globalSource);
        ImGui::TreePop();
    }
    ImGui::PopID();
    return open;
}

inline std::string ResolveCurrentAreaKey(const PluginSDK::Snapshot& snap,
                                         const RadarData::TargetDatabase& db) {
    return db.ResolveAreaKey(snap.CurrentAreaHash, snap.CurrentAreaName);
}

// Campaign custom areas (User) appear under Acts; maps under Endgame.
inline std::string ResolveCurrentAreaSection(const RadarData::TargetDatabase& db,
                                             const std::string& currentArea) {
    return db.IsEndgameArea(currentArea) ? "Endgame" : "Acts";
}

inline std::vector<std::string> CollectAreasForSection(const RadarData::TargetDatabase& db,
                                                       const std::string& sourceKey) {
    std::vector<std::string> areas = db.ListAreas(sourceKey);
    if (sourceKey != "Acts") return areas;

    for (const std::string& ua : db.ListUserAreas()) {
        const bool already = std::any_of(areas.begin(), areas.end(),
                                         [&](const std::string& a) {
                                             return RadarData::AreaKeysEqual(a, ua);
                                         });
        if (!already) areas.push_back(ua);
    }
    std::sort(areas.begin(), areas.end());
    return areas;
}

inline void DrawAreaTreeSection(RadarData::TargetDatabase& db, const std::string& sourceLabel,
                                const std::string& sourceKey, const std::string& currentArea,
                                bool pinCurrentFirst, UiState& ui,
                                RadarRender::RadarOverlay& overlay,
                                const std::filesystem::path& pluginDir,
                                std::string_view search = {}) {
    auto areas = CollectAreasForSection(db, sourceKey);
    const bool hasGlobal = (sourceKey == "Acts" && !db.actsGlobalTargets.empty())
                           || (sourceKey == "Endgame" && !db.endgameGlobalTargets.empty());
    const bool hasCurrentBucket =
        !currentArea.empty() && pinCurrentFirst
        && (db.HasAreaBucket(currentArea)
            || db.byArea.find(RadarData::NormalizeAreaKey(currentArea)) != db.byArea.end());
    if (areas.empty() && !hasGlobal && !hasCurrentBucket) return;

    const bool sectionOpen =
        DrawPoiCategoryHeader(sourceKey.c_str(), sourceLabel.c_str(), sourceKey == "Acts" || !search.empty());
    if (!sectionOpen) return;

    if (hasGlobal) {
        DrawAreaSubNode(db, "*", "Global", false, true || !search.empty(), ui, overlay,
                        pluginDir, false, search, sourceKey);
    }

    auto drawAreaNode = [&](const std::string& area, bool isCurrent) {
        std::string label = db.DisplayNameForArea(area);
        if (const auto* known = RadarCampaign::FindArea(label)) label = std::string(known->name) + "  (" + label + ")";
        if (isCurrent) label = ICON_FA_LOCATION_DOT "  " + label + "  - you are here";
        DrawAreaSubNode(db, area, label, isCurrent, isCurrent || !search.empty(), ui, overlay,
                        pluginDir, false, search, sourceKey);
    };

    if (hasCurrentBucket) {
        const std::string key = RadarData::NormalizeAreaKey(currentArea);
        const bool inList = std::any_of(areas.begin(), areas.end(),
                                        [&](const std::string& a) {
                                            return RadarData::AreaKeysEqual(a, key);
                                        });
        if (!inList) areas.insert(areas.begin(), key);
        drawAreaNode(key, true);
    }

    for (const std::string& area : areas) {
        if (hasCurrentBucket && RadarData::AreaKeysEqual(area, currentArea)) continue;
        drawAreaNode(area, false);
    }

    ImGui::TreePop();
}

inline std::vector<std::string> CollectCustomAreas(const RadarData::TargetDatabase& db) {
    std::vector<std::string> areas;
    for (const auto& [area, indices] : db.byArea) {
        bool hasUser = false;
        for (size_t idx : indices) {
            if (idx < db.storage.size() && db.storage[idx].category == "User") {
                hasUser = true;
                break;
            }
        }
        if (hasUser) areas.push_back(area);
    }
    std::sort(areas.begin(), areas.end());
    areas.erase(std::unique(areas.begin(), areas.end()), areas.end());
    return areas;
}

inline void DrawCustomTreeSection(RadarData::TargetDatabase& db, const std::string& currentArea,
                                  UiState& ui, RadarRender::RadarOverlay& overlay,
                                  const std::filesystem::path& pluginDir,
                                  std::string_view search = {}) {
    const auto areas = CollectCustomAreas(db);
    if (areas.empty()) return;
    const bool sectionOpen = DrawPoiCategoryHeader("Custom", "Custom", !search.empty());
    if (!sectionOpen) return;
    for (const std::string& area : areas) {
        std::string label = db.DisplayNameForArea(area);
        if (RadarData::AreaKeysEqual(area, currentArea)) label += " [Current]";
        DrawAreaSubNode(db, area, label, RadarData::AreaKeysEqual(area, currentArea),
                        RadarData::AreaKeysEqual(area, currentArea) || !search.empty(), ui,
                        overlay, pluginDir, true, search);
    }
    ImGui::TreePop();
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

inline void DrawEditTargetModal(UiState& ui, RadarData::TargetDatabase& db,
                                const std::filesystem::path& pluginDir,
                                RadarRender::RadarOverlay& overlay, const std::string& currentArea) {
    using namespace PluginUi;
    if (!ui.editModalOpen) return;
    auto& t = ui.editTarget;
    if (!BeginEditWindow(ui.editIsNew ? "New landmark" : "Edit landmark", "AltRadarEditTarget", &ui.editModalOpen, 30.f)) {
        ImGui::End();
        return;
    }
    const bool isUser = !(ui.editStorageIndex < db.storage.size()
                          && db.storage[ui.editStorageIndex].category != "User");
    std::vector<const char*> labels = {"Name", "Game path", "How many", "Name colour", "Background"};
    labels.insert(labels.end(), std::begin(kLookLabels), std::end(kLookLabels));
    const LabelColumn col(labels);

    Heading(ICON_FA_MAP_PIN, "Landmark");
    col.Row("Name");
    InputString("##name", "what the map shows", t.name);
    col.Row("Game path");
    InputString("##path", "Metadata/...", t.path);
    Tip("The game path of the entity or tile it marks. * matches anything.");
    col.Row("How many");
    ImGui::SliderInt("##count", &t.expectedCount, 1, 99, "%d", ImGuiSliderFlags_AlwaysClamp);
    Tip("How many of it an area has: the radar stops looking once it found that many.");
    Check("Show it on the map", "enabled", &t.enabled);
    Check("Draw a path to it", "drawPath", &t.drawPath, "The PathFinder leads you here.");
    if (isUser) {
        Check("In every area", "global", &ui.editGlobal,
              "Off: only in the area it was picked in. On: in every area of its kind.");
    } else {
        Hint("A built-in landmark: your changes are kept separately (Reset > Changes to built-in landmarks undoes them).");
    }

    ImGui::Spacing();
    Heading(ICON_FA_PALETTE, "Look");
    col.RowNoWidth("Name colour");
    DrawRgbEdit("##nameColour", t.nameColor);
    col.RowNoWidth("Background");
    DrawRgbEdit("##bgColour", t.bgColor);
    Tip("Behind the name, when Background behind names is on.");
    DrawTargetIconFields(t, overlay.icons, col);

    std::string saveKey = ui.editAreaKey;
    if (isUser) saveKey = ui.editGlobal ? std::string("*") : (ui.editAreaKey == "*" ? currentArea : ui.editAreaKey);
    const bool needsArea = isUser && saveKey.empty();
    if (needsArea) Hint("Go into an area (or tick In every area) to save it.");

    // An entity landmark (not a tile) can also be hidden everywhere instead.
    if (!t.hasAnchor && !t.path.empty()) {
        ImGui::Spacing();
        if (SubtleButton(ICON_FA_BAN "  Never draw this entity")) {
            db.AddIgnore(t.name, t.path);
            db.SaveIgnore(pluginDir);
            overlay.cache.InvalidatePoi();
            ui.editModalOpen = false;
        }
        Tip("Adds its path to Markers > Never drawn.");
    }

    const int answer = SaveCancelFooter(!needsArea);
    if (answer == 1) {
        if (!isUser) {
            db.storage[ui.editStorageIndex] = t;
            db.SaveBundledOverride(ui.editStorageIndex, pluginDir);
        } else {
            // Switching between one area and all areas moves the landmark to the other bucket.
            if (ui.editStorageIndex < db.storage.size() && saveKey != ui.editAreaKey) {
                db.RemoveUserTargetFromArea(ui.editStorageIndex, ui.editAreaKey);
                ui.editStorageIndex = SIZE_MAX;
            }
            db.UpsertUserTarget(saveKey, t, ui.editStorageIndex);
            db.SaveUser(pluginDir);
        }
        overlay.cache.InvalidatePoi();
        ui.editModalOpen = false;
        ui.editStorageIndex = SIZE_MAX;
    } else if (answer == -1) {
        ui.editModalOpen = false;
    }
    ImGui::End();
}

// Deposits of the area by kind, shown while there are any (like the Wisps plugin's HUD).
inline void SaveRoomTargets(RadarRender::RadarOverlay& overlay, const std::filesystem::path& pluginDir) {
    overlay.roomTargets.Save(pluginDir);
    overlay.cache.InvalidatePoi();
}

inline void DrawRoomTargetRows(UiState& ui, RadarRender::RadarOverlay& overlay,
                               const std::filesystem::path& pluginDir, const std::string& category,
                               const std::string& area) {
    if (!ImGui::BeginTable("rooms", 7, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
        return;
    const float em = ImGui::GetFontSize(), cell = ImGui::GetFrameHeight();
    ImGui::TableSetupColumn("##on", ImGuiTableColumnFlags_WidthFixed, cell);
    ImGui::TableSetupColumn("##icon", ImGuiTableColumnFlags_WidthFixed, em * 1.6f);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableSetupColumn("Room pattern", ImGuiTableColumnFlags_WidthStretch, 1.4f);
    ImGui::TableSetupColumn("Count", ImGuiTableColumnFlags_WidthFixed, em * 2.8f);
    ImGui::TableSetupColumn("##edit", ImGuiTableColumnFlags_WidthFixed, cell);
    ImGui::TableSetupColumn("##del", ImGuiTableColumnFlags_WidthFixed, cell);
    ImGui::TableHeadersRow();
    auto& targets = overlay.roomTargets.targets;
    for (size_t i = 0; i < targets.size(); ++i) {
        auto& r = targets[i];
        if (r.category != category || r.area != area) continue;
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        if (ImGui::Checkbox("##en", &r.look.enabled)) SaveRoomTargets(overlay, pluginDir);
        ImGui::TableSetColumnIndex(1);
        DrawTargetIconCell(r.look, overlay.icons);
        ImGui::TableSetColumnIndex(2);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(r.look.name.c_str());
        ImGui::TableSetColumnIndex(3);
        ImGui::TextDisabled("%s", r.pattern.c_str());
        PluginUi::Tip(r.pattern.c_str());
        ImGui::TableSetColumnIndex(4);
        if (r.look.expectedCount > 0) ImGui::Text("%d", r.look.expectedCount);
        else ImGui::TextUnformatted("all");
        PushPoiActionButtonStyle();
        ImGui::TableSetColumnIndex(5);
        CenterCursorForCell(ImGui::GetFrameHeight(), ImGui::GetFrameHeight());
        if (DrawEditButton("##edit", ImVec2(22.f, 20.f))) {
            ui.editRoom = r;
            ui.editRoomIndex = i;
            ui.editRoomGlobal = r.area == "*";
            ui.editRoomOpen = true;
        }
        ImGui::TableSetColumnIndex(6);
        CenterCursorForCell(ImGui::GetFrameHeight(), ImGui::GetFrameHeight());
        const bool remove = DrawTrashButton("##delete", ImVec2(22.f, 20.f));
        PopPoiActionButtonStyle();
        ImGui::PopID();
        if (remove) {
            targets.erase(targets.begin() + static_cast<std::ptrdiff_t>(i));
            if (ui.editRoomOpen && ui.editRoomIndex != SIZE_MAX && ui.editRoomIndex >= i) ui.editRoomOpen = false;
            SaveRoomTargets(overlay, pluginDir);
            break;
        }
    }
    ImGui::EndTable();
}

// Global first, then the area you are in, then the rest, as in the FixerWiki Radar.
inline void DrawRoomTargetSection(const char* label, const std::string& category, UiState& ui,
                                  RadarRender::RadarOverlay& overlay,
                                  const std::filesystem::path& pluginDir, const std::string& currentArea) {
    if (!DrawPoiCategoryHeader(("rooms" + category).c_str(), label, false)) return;
    std::vector<std::string> areas;
    for (const auto& r : overlay.roomTargets.targets)
        if (r.category == category && std::find(areas.begin(), areas.end(), r.area) == areas.end())
            areas.push_back(r.area);
    if (areas.empty()) ImGui::TextDisabled("No targets configured");
    std::sort(areas.begin(), areas.end(), [&](const std::string& a, const std::string& b) {
        auto rank = [&](const std::string& k) {
            return k == "*" ? 0 : RadarData::AreaKeysEqual(k, currentArea) ? 1 : 2;
        };
        return rank(a) != rank(b) ? rank(a) < rank(b) : a < b;
    });
    for (const auto& area : areas) {
        const bool current = RadarData::AreaKeysEqual(area, currentArea);
        std::string title = area == "*" ? "Global" : overlay.targets.DisplayNameForArea(area);
        if (current) title += " [Current Location]";
        ImGui::SetNextItemOpen(area == "*" || current, ImGuiCond_Once);
        if (!ImGui::TreeNode((title + "##" + area).c_str())) continue;
        DrawRoomTargetRows(ui, overlay, pluginDir, category, area);
        ImGui::TreePop();
    }
    ImGui::TreePop();
}

inline void DrawEditRoomModal(UiState& ui, RadarRender::RadarOverlay& overlay,
                              const std::filesystem::path& pluginDir, const std::string& currentArea) {
    using namespace PluginUi;
    if (!ui.editRoomOpen) return;
    auto& r = ui.editRoom;
    if (!BeginEditWindow(ui.editRoomIndex == SIZE_MAX ? "New room target" : "Edit room target", "AltRadarEditRoom",
                         &ui.editRoomOpen, 30.f)) {
        ImGui::End();
        return;
    }
    std::vector<const char*> labels = {"Name", "Room pattern", "How many"};
    labels.insert(labels.end(), std::begin(kLookLabels), std::end(kLookLabels));
    const LabelColumn col(labels);

    Heading(ICON_FA_LAYER_GROUP, "Room target", "A marker at the centre of every room whose name matches the pattern.");
    col.Row("Name");
    InputString("##name", "what the map shows", r.look.name);
    col.Row("Room pattern");
    InputString("##pattern", "e.g. *breach*", r.pattern);
    Tip("The whole room name must match; * matches anything. Empty matches nothing.");
    col.Row("How many");
    ImGui::SliderInt("##count", &r.look.expectedCount, 0, 99, r.look.expectedCount == 0 ? "every room" : "the %d nearest",
                     ImGuiSliderFlags_AlwaysClamp);
    Check("Show it on the map", "enabled", &r.look.enabled);
    Check("Draw a path to it", "drawPath", &r.look.drawPath, "The PathFinder leads you to it.");
    Check("In every area", "global", &ui.editRoomGlobal);
    ImGui::SameLine();
    ImGui::TextDisabled("(%s)", r.category == "Endgame" ? "every endgame area" : "every campaign area");

    ImGui::Spacing();
    Heading(ICON_FA_PALETTE, "Look");
    DrawTargetIconFields(r.look, overlay.icons, col);

    const std::string area = ui.editRoomGlobal ? std::string("*") : (r.area == "*" ? currentArea : r.area);
    const char* blocked = r.pattern.empty() ? "Enter a room pattern."
                          : area.empty()    ? "Go into an area (or tick In every area) to save it."
                                            : nullptr;
    if (blocked) Hint(blocked);
    const int answer = SaveCancelFooter(blocked == nullptr);
    if (answer == 1) {
        r.area = area;
        auto& targets = overlay.roomTargets.targets;
        if (ui.editRoomIndex < targets.size()) targets[ui.editRoomIndex] = r;
        else targets.push_back(r);
        SaveRoomTargets(overlay, pluginDir);
        ui.editRoomOpen = false;
    } else if (answer == -1) {
        ui.editRoomOpen = false;
    }
    ImGui::End();
}

// Entities matching an enabled pattern are not drawn (EntityDrawCache) or used as landmarks (PoiDrawCache).
// Which large game panels are open, by control name: to learn the name of a panel (the waypoint
// map) that ground paths should hide under. Captured in DrawUI a few seconds after the button, so
// the panel can be opened meanwhile.
struct PanelCapture {
    std::chrono::steady_clock::time_point due{};
    bool pending = false;
    bool baselinePending = false;     // the frame after the button: what is open before the panel
    std::vector<std::string> before;  // control names visible then
    std::vector<std::string> lines;
};
inline PanelCapture& UiPanelCapture() {
    static PanelCapture capture;
    return capture;
}

struct PanelSeen {
    std::string name;
    int depth;
    float share;  // of the screen
};

// The visible named UI elements covering 25%+ of the screen, in tree order.
inline std::vector<PanelSeen> LargeVisiblePanels(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap) {
    std::vector<PanelSeen> out;
    const float screen = static_cast<float>(snap.ScreenWidth) * static_cast<float>(snap.ScreenHeight);
    if (screen <= 0.f) return out;
    struct Node {
        uintptr_t addr;
        int depth;
    };
    std::vector<Node> stack{{ctx->Ui.GetGameUiRoot(), 0}};
    int budget = 4000;  // elements read at most
    while (!stack.empty() && budget-- > 0 && out.size() < 60) {
        const Node n = stack.back();
        stack.pop_back();
        if (!n.addr || !ctx->Ui.IsVisible(n.addr)) continue;
        float x = 0, y = 0, w = 0, h = 0;
        std::string name = ctx->Ui.GetControlName(n.addr);
        if (!name.empty() && ctx->Ui.ComputeScreenRect(n.addr, x, y, w, h) && w * h >= 0.25f * screen)
            out.push_back({std::move(name), n.depth, w * h / screen});
        if (n.depth < 10)
            for (const uintptr_t child : ctx->Ui.GetChildren(n.addr)) stack.push_back({child, n.depth + 1});
    }
    return out;
}

inline void RunPanelCapture(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap) {
    auto& cap = UiPanelCapture();
    if (!ctx) return;
    if (cap.baselinePending) {
        cap.baselinePending = false;
        cap.before.clear();
        for (const auto& p : LargeVisiblePanels(ctx, snap)) cap.before.push_back(p.name);
    }
    if (!cap.pending || std::chrono::steady_clock::now() < cap.due) return;
    cap.pending = false;
    cap.lines.clear();
    for (const auto& p : LargeVisiblePanels(ctx, snap)) {
        const bool fresh = std::find(cap.before.begin(), cap.before.end(), p.name) == cap.before.end();
        char line[200];
        std::snprintf(line, sizeof(line), "%*s%s  (%.0f%% of the screen, depth %d)%s", p.depth * 2, "", p.name.c_str(),
                      100.f * p.share, p.depth, fresh ? "  NEW" : "");
        cap.lines.emplace_back(line);
    }
    if (cap.lines.empty()) cap.lines.emplace_back("(no large named panel visible)");
}

// Every global PathFinder setting in one place, and what it is doing right now.
inline void DrawPathFinderTab(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay,
                              const PluginSDK::Snapshot& snap) {
    using namespace PluginUi;
    Card("##pfMain", ICON_FA_ROUTE, "PathFinder",
         "Walking paths to landmarks and room targets with Draw Path ticked (Landmarks tab), to the best\n"
         "Runeshape, to the campaign step and through wisp deposits. Worked out in the background.", [&] {
        Check("Draw paths", "pathFinder", &cfg.EnablePathFinder);
    });
    ImGui::BeginDisabled(!cfg.EnablePathFinder);

    Card("##pfPaths", ICON_FA_LOCATION_DOT, "Paths", nullptr, [&] {
        Check("A colour per path", "pathMulticolor", &cfg.PathMulticolor,
              "Give each path its own colour instead of its target's.");
        const LabelColumn col({"Hide within"});
        SliderIntRow(col, "Hide within", "##pathHideWithin", &cfg.PathHideWithin, 0, 100,
                     cfg.PathHideWithin == 0 ? "never" : "%d cells", "Stop drawing a path once you are this close to its target.");
        Check("Paths to every exit", "pathExits", &cfg.PathToExits,
              "A path to each exit of the area the radar can see, labelled with where it leads\n"
              "(\"To: The Grelwood\"; \"Exit\" when that is not a campaign area).");
        ImGui::SameLine();
        ImGui::BeginDisabled(!cfg.PathToExits);
        Swatch("##exitPathColour", cfg.ExitPathColor);
        ImGui::EndDisabled();
        Check("Path to the best Runeshape", "pathRuneshape", &cfg.RuneShapePathToBest,
              "The route to the Runeshape(s) with the highest weight (at least the minimum weight on the\n"
              "Mechanics tab); equal weights each get a path.");
    });

    Card("##pfLook", ICON_FA_PALETTE, "Look", nullptr, [&] {
        const LabelColumn col({"Line width", "Arrow spacing", "Arrow speed"});
        SliderFloatRow(col, "Line width", "##pathWidth", &cfg.PathLineWidth, 0.5f, 3.f, "x%.1f");
        Check("Moving arrows along the path", "pathArrows", &cfg.PathArrows);
        ImGui::BeginDisabled(!cfg.PathArrows);
        SliderIntRow(col, "Arrow spacing", "##arrowSpacing", &cfg.PathArrowSpacing, 12, 80, "%d px");
        SliderIntRow(col, "Arrow speed", "##arrowSpeed", &cfg.PathArrowSpeed, 0, 120,
                     cfg.PathArrowSpeed == 0 ? "still" : "%d px/s");
        ImGui::EndDisabled();
    });

    Card("##pfGround", ICON_FA_SHOE_PRINTS, "On the ground",
         "Also draws the paths on the ground around you while the large map is closed. They hide\n"
         "under the waypoint map (General > Diagnostics > Game panels).", [&] {
        Check("Paths on the ground", "pathGround", &cfg.PathInWorld);
        ImGui::BeginDisabled(!cfg.PathInWorld);
        const LabelColumn col({"Range"});
        SliderIntRow(col, "Range", "##groundRange", &cfg.PathGroundRange, 60, 500, "%d cells",
                     "How much of each path, from you, is drawn on the ground.");
        Check("Light pillars on targets", "pathBeacons", &cfg.PathBeacons);
        ImGui::EndDisabled();
    });

    Card("##pfWisps", ICON_FA_WIND, "Wisp harvest route",
         "A numbered walking route through the area's wisp deposits, picking the deposit worth the most\n"
         "per step (kind weight x size, more in dense clusters). Re-planned at most every 2 seconds.", [&] {
        Check("Plan a route through the deposits", "wispRoute", &cfg.WispRoute);
        ImGui::BeginDisabled(!cfg.WispRoute);
        static constexpr const char* kWeights[] = {"Vivid", "Primal", "Wild", "Sacred"};
        const LabelColumn col({"Colour", "Stops", "Vivid", "Primal", "Wild", "Sacred"});
        col.RowNoWidth("Colour");
        Swatch("##wispRouteColour", cfg.WispRouteColor);
        SliderIntRow(col, "Stops", "##wispStops", &cfg.WispRouteStops, 2, 48);
        ImGui::TextDisabled("Weight of each kind (0 leaves it out)");
        for (size_t i = 0; i < 4; ++i) {
            char id[32];
            std::snprintf(id, sizeof(id), "##wispWeight%zu", i);
            SliderFloatRow(col, kWeights[i], id, &cfg.WispRouteWeights[i], 0.f, 5.f, "%.1f");
        }
        ImGui::EndDisabled();
    });
    ImGui::EndDisabled();  // Draw paths

    PluginUi::BeginCard("##pfStatus");
    Heading(ICON_FA_CIRCLE_INFO, "Now", "What the PathFinder is doing in this area.");
    const auto st = overlay.paths.GetStatus(snap, cfg);
    const Palette pal = Colors();
    if (!cfg.EnablePathFinder) StatusPill("Off", ToU32(pal.TextDisabled));
    else if (!st.running) StatusPill("Waiting", ToU32(pal.TextSecondary));
    else StatusPill(st.busy ? "Working" : "Ready", ToU32(st.busy ? pal.Warning : pal.Success));
    if (cfg.EnablePathFinder && st.running) {
        ImGui::SameLine();
        ImGui::TextDisabled("Area %d x %d cells", st.gridWidth, st.gridHeight);
        if (st.routeWanted) {
            ImGui::SameLine();
            ImGui::TextDisabled("| wisp route: %zu stops", st.routeStops);
        }
    }
    if (cfg.EnablePathFinder && !st.running) Hint("Waiting for an area with something to path to.");
    if (cfg.EnablePathFinder && st.running && st.targets.empty())
        Hint("No targets here. Tick Draw Path on a landmark or room target (Landmarks tab).");
    if (cfg.EnablePathFinder && !st.targets.empty()
        && ImGui::BeginTable("PathTargets", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Target");
        ImGui::TableSetupColumn("Distance");
        ImGui::TableSetupColumn("Path");
        ImGui::TableHeadersRow();
        for (const auto& t : st.targets) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::ColorButton("##c", ImGui::ColorConvertU32ToFloat4(t.color),
                               ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker,
                               ImVec2(ImGui::GetFontSize() * 0.8f, ImGui::GetFontSize() * 0.8f));
            ImGui::SameLine();
            ImGui::TextUnformatted(t.name.empty() ? "(unnamed)" : t.name.c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%.0f cells", t.distance);
            ImGui::TableNextColumn();
            if (t.hidden) ImGui::TextDisabled("reached");
            else if (t.found) ImGui::TextColored(pal.Success, "shown");
            else if (st.busy) ImGui::TextDisabled("working...");
            else ImGui::TextColored(pal.Warning, "no path (walled off?)");
        }
        ImGui::EndTable();
    }
    PluginUi::EndCard();
}

// ---------------------------------------------------------------------------
// Diagnostics (General tab, last card): frame times, the quest log reader, game panels.
// ---------------------------------------------------------------------------
inline void DrawPerfDiagnostics(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay,
                                const PluginSDK::Snapshot& snap) {
    using namespace PluginUi;
    using Section = RadarPerf::OverlayPerfTiming::Section;
    Check("Record frame times", "perfCapture", &cfg.EnablePerfTimingCapture,
          "Times each part of the radar while on (not kept after a restart).\n"
          "POE2Fixer turns a plugin off when its frame stays over 50 ms.");
    if (!cfg.EnablePerfTimingCapture) return;
    auto& perf = overlay.perf;
    const auto& total = perf.Stats(Section::DrawUiTotal);
    const Palette pal = Colors();
    const ImVec4 tone = total.avgMs > 25.0 ? pal.Error : total.avgMs > 10.0 ? pal.Warning : pal.Success;
    ImGui::TextColored(tone, "Radar frame: %.2f ms now, %.2f ms average, %.2f ms worst", total.lastMs, total.avgMs,
                       total.maxMs);
    Tip("The limit is 50 ms. Under 10 ms is comfortable.");
    if (SubtleButton(ICON_FA_COPY "  Copy report")) ImGui::SetClipboardText(perf.BuildFullReport(snap).c_str());
    Tip("Copies every timing and what the radar drew, to paste when reporting slow frames.");
    ImGui::SameLine();
    if (SubtleButton(ICON_FA_ROTATE_LEFT "  Start over")) perf.Reset();
    ImGui::SameLine();
    ImGui::Checkbox("Freeze", &perf.freezeDisplay);
    if (Disclosure("Every part", "perfParts")) {
        if (ImGui::BeginTable("PerfParts", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Part");
            ImGui::TableSetupColumn("Now");
            ImGui::TableSetupColumn("Average");
            ImGui::TableSetupColumn("Worst");
            ImGui::TableHeadersRow();
            for (size_t i = 1; i < RadarPerf::OverlayPerfTiming::kSectionCount; ++i) {
                const auto section = static_cast<Section>(i);
                const auto& s = perf.Stats(section);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (s.ranThisFrame) ImGui::TextUnformatted(RadarPerf::OverlayPerfTiming::Name(section));
                else ImGui::TextDisabled("%s", RadarPerf::OverlayPerfTiming::Name(section));
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", s.lastMs);
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", s.avgMs);
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", s.maxMs);
            }
            ImGui::EndTable();
        }
    }
}

inline void DrawPanelDiagnostics(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay) {
    using namespace PluginUi;
    const auto& blocker = overlay.uiBlocker;
    ImGui::TextUnformatted("Radar hidden by a game panel:");
    ImGui::SameLine();
    if (!cfg.EnableUiBlockerDetection) StatusPill("Off", ToU32(Colors().TextDisabled));
    else if (blocker.active) StatusPill(blocker.match.ruleName.empty() ? "Yes" : blocker.match.ruleName.c_str(), ToU32(Colors().Warning));
    else StatusPill("No", ToU32(Colors().Success));
    Tip("Off: General > Hide the radar > Behind large game panels.");

    if (Disclosure("Built-in panels", "blockerRules")) {
        Hint("How each built-in panel was found. After a game patch, \"moved\" means AltRadar found it a few "
             "places away; \"by name\" means it was found by the name learned before the patch.");
        if (ImGui::BeginTable("BlockerRules", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Panel");
            ImGui::TableSetupColumn("Found");
            ImGui::TableSetupColumn("Now");
            ImGui::TableHeadersRow();
            for (const auto& r : blocker.builtInRuleStates) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(r.label.c_str());
                const std::string learnedName = blocker.learned.NameFor(r.ruleName);
                if (!learnedName.empty()) Tip(("Learned name: " + learnedName).c_str());
                ImGui::TableNextColumn();
                if (r.how.rfind("moved", 0) == 0 || r.how == "not found") ImGui::TextColored(Colors().Warning, "%s", r.how.c_str());
                else ImGui::TextDisabled("%s", r.how.c_str());
                ImGui::TableNextColumn();
                if (r.matched) ImGui::TextColored(Colors().Warning, "open");
                else ImGui::TextDisabled("%s", r.rejectedReason.c_str());
            }
            ImGui::EndTable();
        }
    }

    ImGui::Spacing();
    const LabelColumn col({"Hide the radar under", "Hide ground paths under"});
    col.Row("Hide the radar under");
    InputString("##radarHidePanels", "panel names, comma-separated", cfg.RadarHidePanels);
    Tip("More panels the radar hides under, by UI control name (as the capture below lists them), for a\n"
        "panel a game patch added. It counts when it covers 40% or more of the screen over the map.");
    col.Row("Hide ground paths under");
    InputString("##hidePanels", "panel names, comma-separated", cfg.PathHidePanels);
    Tip("Ground paths hide while one of these covers 40% or more of the screen.\n"
        "visual_pin_layout is the waypoint map.");

    auto& cap = UiPanelCapture();
    if (SubtleButton(cap.pending ? "Capturing..." : ICON_FA_CROSSHAIRS "  Capture panel names in 5 s")) {
        cap.pending = true;
        cap.baselinePending = true;
        cap.due = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    }
    Tip("Press with the panel closed, then open it (e.g. a waypoint) within 5 seconds.\n"
        "Lists the large visible UI elements by control name; NEW marks those that opened.");
    if (cap.lines.empty()) return;
    ImGui::SameLine();
    if (SubtleButton(ICON_FA_COPY "  Copy")) {
        std::string all;
        for (const auto& l : cap.lines) all += l + "\n";
        ImGui::SetClipboardText(all.c_str());
    }
    for (const auto& l : cap.lines) ImGui::TextDisabled("%s", l.c_str());
}

inline void DrawQuestLogDiagnostics(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay,
                                    PluginSDK::Context* ctx);

// Everything a "the radar broke after the patch" report needs, as one text to paste: the game's
// state, what the radar sees and draws, and how each reader that depends on the game's memory
// layout is doing. No character name in it.
// The settings window's snapshot leaves the entities out (to stay cheap), so the report takes a
// full one of its own.
inline std::string BuildDiagnosticReport(RadarRender::RadarOverlay& overlay, PluginSDK::Context* ctx,
                                         const PluginSDK::Snapshot& lightSnap) {
    const PluginSDK::Snapshot fullSnap = ctx ? ctx->Game.GetSnapshot() : PluginSDK::Snapshot{};
    const PluginSDK::Snapshot& snap = ctx ? fullSnap : lightSnap;
    const auto& cfg = overlay.cfg;
    std::string out;
    char line[512];
    const auto add = [&](const char* fmt, auto... args) {
        std::snprintf(line, sizeof(line), fmt, args...);
        out += line;
        out += '\n';
    };
    const auto yes = [](bool b) { return b ? "yes" : "no"; };
    add("%s - diagnostic report", AltRadar::kVersionLabel);

    out += "\n[game]\n";
    add("in game %s, attached %s, window in front %s, paused %s", yes(snap.State == PluginSDK::GameState::InGame),
        yes(snap.IsAttached), yes(snap.GameWindowForeground), yes(snap.IsPaused));
    const std::string areaId = ctx ? ctx->Game.GetAreaId() : std::string{};
    add("area %s \"%s\" level %d, town %s, hideout %s, area change #%llu", areaId.empty() ? "?" : areaId.c_str(),
        snap.CurrentAreaName.c_str(), snap.CurrentAreaLevel, yes(snap.IsTown), yes(snap.IsHideout),
        static_cast<unsigned long long>(snap.AreaChangeCounter));
    add("screen %dx%d, minimap %s (%.0fx%.0f), large map %s", snap.ScreenWidth, snap.ScreenHeight, yes(snap.MiniMap.IsVisible),
        snap.MiniMap.SizeX, snap.MiniMap.SizeY, yes(snap.LargeMap.IsVisible));
    add("player valid %s at cell %.0f,%.0f", yes(snap.Player.IsValid), snap.Player.GridPositionX, snap.Player.GridPositionY);

    out += "\n[entities]\n";
    std::map<std::string, int> byKind;
    for (const auto& e : snap.Entities)
        if (e.IsValid) ++byKind[RadarRender::EntityCategoryName(e)];
    std::string kinds;
    for (const auto& [k, n] : byKind) kinds += (kinds.empty() ? "" : ", ") + k + " " + std::to_string(n);
    add("%zu in the snapshot: %s", snap.Entities.size(), kinds.empty() ? "none" : kinds.c_str());

    out += "\n[terrain]\n";
    const auto& wb = overlay.cache.walkable;
    add("walkable grid %s %dx%d, %d walkable cells, %zu boundary segments", yes(wb.valid), wb.width, wb.height,
        wb.walkableCellCount, wb.boundarySegments.size());

    out += "\n[pathfinder]\n";
    const auto st = overlay.paths.GetStatus(snap, cfg);
    add("on %s, running %s, busy %s, grid %dx%d, exits %s", yes(cfg.EnablePathFinder), yes(st.running), yes(st.busy),
        st.gridWidth, st.gridHeight, yes(cfg.PathToExits));
    for (const auto& t : st.targets)
        add("  %-40s %6.0f cells  %s", t.name.c_str(), t.distance, t.hidden ? "reached" : t.found ? "path" : "NO PATH");

    out += "\n[exits]\n";
    int exits = 0;
    for (const auto& e : snap.Entities) {
        if (!e.IsValid || e.EntityType != PluginSDK::EntityType::AreaTransition) continue;
        ++exits;
        const std::string& to = overlay.ExitLeadsTo(ctx, snap, e);
        add("  %s at cell %.0f,%.0f -> %s", RadarData::NarrowPath(e.Path).c_str(), e.GridPositionX, e.GridPositionY,
            to.empty() ? "(unknown)" : to.c_str());
    }
    if (exits == 0) add("  none in the snapshot");

    out += "\n[campaign]\n";
    const auto& cs = overlay.campaign;
    add("on %s, area %s, step %s, follows the quest log %s", yes(cfg.CampaignEnabled), cs.area.empty() ? "?" : cs.area.c_str(),
        cs.step >= 0 ? RadarCampaign::kSteps[cs.step].id : "-", yes(cs.usedQuestLog));

    out += "\n[quest log reader]\n";
    const auto& q = overlay.questLog.Get();
    add("status %s%s%s, records %zu, flags %zu, offsets corrected %s", RadarQuest::StatusName(q.last.status),
        q.last.why.empty() ? "" : " - ", q.last.why.c_str(), q.last.records, q.rows.size(), yes(q.corrected));

    out += "\n[game panels]\n";
    const auto& ub = overlay.uiBlocker;
    add("hiding behind panels %s, radar hidden now %s%s%s", yes(cfg.EnableUiBlockerDetection), yes(ub.active),
        ub.match.ruleName.empty() ? "" : " by ", ub.match.ruleName.c_str());
    for (const auto& r : ub.builtInRuleStates) {
        const std::string name = ub.learned.NameFor(r.ruleName);
        add("  %-26s %-28s %s%s%s", r.label.c_str(), r.how.c_str(), r.matched ? "open" : r.rejectedReason.c_str(),
            name.empty() ? "" : ", learned ", name.c_str());
    }
    add("  extra panels \"%s\", ground paths hide under \"%s\"", cfg.RadarHidePanels.c_str(), cfg.PathHidePanels.c_str());

    out += "\n[frame times]\n";
    if (cfg.EnablePerfTimingCapture) {
        const auto& total = overlay.perf.Stats(RadarPerf::OverlayPerfTiming::Section::DrawUiTotal);
        add("radar frame %.2f ms now, %.2f average, %.2f worst over %zu samples", total.lastMs, total.avgMs, total.maxMs,
            total.sampleCount);
    } else {
        add("not recorded (Diagnostics > Frame times > Record frame times)");
    }

    out += "\n[settings]\n";
    add("radar %s, terrain %s (style %d), minimap enemies %s, landmarks %s, most markers %d, refresh %d ms",
        yes(cfg.OverlayEnabled), yes(cfg.DrawWalkableMap), static_cast<int>(cfg.TerrainStyle), yes(cfg.DrawMiniMapEntities),
        yes(cfg.ShowImportantPOI), cfg.MaxEntitiesDrawn, cfg.EntityUpdateIntervalMs);
    add("hide in town %s, on pause %s, alt-tabbed %s; ground paths %s, wisp route %s", yes(cfg.DrawWhenNotInHideoutOrTown),
        yes(cfg.DrawWhenNotPaused), yes(cfg.HideWhenNotForeground), yes(cfg.PathInWorld), yes(cfg.WispRoute));
    return out;
}

inline void DrawDiagnostics(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay, PluginSDK::Context* ctx,
                            const PluginSDK::Snapshot& snap) {
    using namespace PluginUi;
    if (!BeginDiagnostics("Tools for checking AltRadar against the game: frame times, the quest log reader and the\n"
                          "names of game panels. Nothing here is needed for normal play."))
        return;
    // One text with everything below and what the radar sees, to paste when something broke.
    if (ImGui::Button(ICON_FA_COPY "  Copy full report")) ImGui::SetClipboardText(BuildDiagnosticReport(overlay, ctx, snap).c_str());
    Tip("Copies the game's state, what the radar sees and draws, and how each part that reads the\n"
        "game is doing, in one text to paste. Has no character name in it.");
    const float indent = ImGui::GetFontSize();
    if (Disclosure("Report preview", "diagReport")) {
        ImGui::Indent(indent);
        static std::string text;  // rebuilt once a second while open: a full snapshot is not free
        static std::chrono::steady_clock::time_point builtAt{};
        if (const auto now = std::chrono::steady_clock::now(); text.empty() || now - builtAt >= std::chrono::seconds(1)) {
            text = BuildDiagnosticReport(overlay, ctx, snap);
            builtAt = now;
        }
        size_t start = 0;
        while (start < text.size()) {
            const size_t end = text.find('\n', start);
            const std::string row = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
            ImGui::TextDisabled("%s", row.empty() ? " " : row.c_str());
            if (end == std::string::npos) break;
            start = end + 1;
        }
        ImGui::Unindent(indent);
    }
    if (Disclosure("Frame times", "diagPerf")) {
        ImGui::Indent(indent);
        DrawPerfDiagnostics(cfg, overlay, snap);
        ImGui::Unindent(indent);
    }
    if (Disclosure("Quest log reader (experimental)", "diagQuest")) {
        ImGui::Indent(indent);
        DrawQuestLogDiagnostics(cfg, overlay, ctx);
        ImGui::Unindent(indent);
    }
    if (Disclosure("Game panels", "diagPanels")) {
        ImGui::Indent(indent);
        DrawPanelDiagnostics(cfg, overlay);
        ImGui::Unindent(indent);
    }
    EndDiagnostics();
}

// ---------------------------------------------------------------------------
// General tab
// ---------------------------------------------------------------------------
inline void DrawGeneralTab(RadarData::RadarConfig& cfg, UiState& ui, RadarRender::RadarOverlay& overlay,
                           PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap) {
    using namespace PluginUi;
    const Palette pal = Colors();

    Card("##gRadar", ICON_FA_SATELLITE_DISH, "Radar", nullptr, [&] {
        Check("Show the radar", "overlayEnabled", &cfg.OverlayEnabled,
              "AltRadar's markers, terrain and paths on the minimap and the large map.");
        ImGui::SameLine();
        StatusPill(AltRadar::kVersionLabel, ToU32(pal.TextSecondary));
        ImGui::BeginDisabled(!cfg.OverlayEnabled);
        Check("Enemies on the minimap", "miniEnemies", &cfg.DrawMiniMapEntities,
              "Off: monsters show on the large map only.");
        ImGui::EndDisabled();
    });

    Card("##gHide", ICON_FA_EYE_SLASH, "Hide the radar", "When the radar steps out of the way.", [&] {
        Check("In towns and hideouts", "hideTown", &cfg.DrawWhenNotInHideoutOrTown);
        Check("While the game is paused", "hidePause", &cfg.DrawWhenNotPaused);
        Check("While the game is in the background", "hideAltTab", &cfg.HideWhenNotForeground,
              "Alt-tabbed or minimised.");
        Check("Behind large game panels", "hidePanels", &cfg.EnableUiBlockerDetection,
              "The atlas and other full-screen panels that cover the map.");
    });

    Card("##gTerrain", ICON_FA_MOUNTAIN, "Terrain", "The walkable ground of the area, drawn under the markers.", [&] {
        Check("Draw the terrain", "terrain", &cfg.DrawWalkableMap);
        ImGui::BeginDisabled(!cfg.DrawWalkableMap);
        const bool solid = cfg.TerrainStyle != RadarData::TerrainRenderStyle::DotMatrix;
        const bool dots = cfg.TerrainStyle != RadarData::TerrainRenderStyle::Texture;
        const LabelColumn col({"Style", "Fill colour", "Dot colour", "Dot spacing", "Dot size", "Edge thickness"});
        col.Row("Style");
        int style = static_cast<int>(cfg.TerrainStyle);
        if (Combo("##terrainStyle", style, {"Solid", "Dots", "Solid and dots"}))
            cfg.TerrainStyle = static_cast<RadarData::TerrainRenderStyle>(style);
        ImGui::BeginDisabled(!solid);
        col.RowNoWidth("Fill colour");
        Swatch("##fillColour", cfg.TextureInteriorColor);
        ImGui::EndDisabled();
        ImGui::BeginDisabled(!dots);
        col.RowNoWidth("Dot colour");
        Swatch("##dotColour", cfg.DotMatrixFillColor);
        SliderIntRow(col, "Dot spacing", "##dotStep", &cfg.DotCellStep, 1, 16, "%d cells", "Grid cells between dots.");
        SliderFloatRow(col, "Dot size", "##dotSize", &cfg.DotSize, 0.5f, 6.f, "%.1f");
        ImGui::EndDisabled();
        Check("Wall edges", "wallEdges", &cfg.ShowBoundaryEdges, "A line where the walkable ground ends.");
        ImGui::SameLine();
        ImGui::BeginDisabled(!cfg.ShowBoundaryEdges);
        Swatch("##edgeColour", cfg.TextureWallEdgeColor);
        cfg.WalkableMapBorderThickness = RadarData::SanitizeBoundaryEdgeThickness(cfg.WalkableMapBorderThickness);
        SliderIntRow(col, "Edge thickness", "##edgeThickness", &cfg.WalkableMapBorderThickness, 1, 3, "%d px");
        ImGui::EndDisabled();
        ImGui::EndDisabled();
    });

    Card("##gPlayers", ICON_FA_USERS, "Player names", nullptr, [&] {
        Check("Show player names", "playerNames", &cfg.ShowPlayerNames, "Names over the other players on the maps.");
        ImGui::BeginDisabled(!cfg.ShowPlayerNames);
        const LabelColumn col({"Show", "Text size"});
        col.Row("Show");
        Combo("##playerNameStyle", cfg.PlayerNameStyle, {"Character name", "The word \"Player\""});
        SliderFloatRow(col, "Text size", "##playerNameScale", &cfg.PlayerNameTextScale, 0.5f, 3.f, "%.1fx");
        Check("Include yourself", "playerNameSelf", &cfg.PlayerNameIncludeSelf);
        ImGui::EndDisabled();
    });

    Card("##gPerf", ICON_FA_GAUGE_HIGH, "Performance",
         "Lower these if frames get slow: POE2Fixer turns a plugin off when its frame stays over 50 ms.\n"
         "General > Diagnostics > Frame times shows how long the radar takes.", [&] {
        Check("Only entities near you", "networkBubble", &cfg.HideOutsideNetworkBubble,
              "Skip entities outside the game's network bubble (the ones the server is not updating).");
        const LabelColumn col({"Most markers", "Refresh every"});
        SliderIntRow(col, "Most markers", "##maxEntities", &cfg.MaxEntitiesDrawn, 64, 2048, "%d",
                     "The most monster and chest markers drawn at once.");
        SliderIntRow(col, "Refresh every", "##entityInterval", &cfg.EntityUpdateIntervalMs, 0, 250, "%d ms",
                     "How often markers are updated. Higher is cheaper; 33 ms is 30 times a second.");
    });

    Card("##gPresets", ICON_FA_FLOPPY_DISK, "Presets",
         "Your whole set-up in one file: settings, marker rules and icons, your landmarks and changes\n"
         "to the built-in ones, room targets and the never-drawn list (not campaign progress).\n"
         "Keep one per play style, or share the file from the presets folder.", [&] {
        const auto dir = overlay.pluginDir;
        const float avail = ImGui::GetContentRegionAvail().x;
        const char* saveLabel = ICON_FA_FLOPPY_DISK "  Save";
        ImGui::SetNextItemWidth(avail - ButtonWidth(saveLabel) - ImGui::GetStyle().ItemSpacing.x);
        InputString("##presetName", "name, e.g. Mapping", ui.presetName);
        ImGui::SameLine();
        const bool exists = !RadarData::Presets::SafeName(ui.presetName).empty()
                            && std::filesystem::exists(RadarData::Presets::PathFor(dir, ui.presetName));
        ImGui::BeginDisabled(RadarData::Presets::SafeName(ui.presetName).empty());
        if (exists ? ConfirmButton(saveLabel, "##presetOverwrite", "A preset of that name exists. Replace it?")
                   : ImGui::Button(saveLabel)) {
            std::string note;
            RadarData::Presets::Save(dir, ui.presetName, AltRadar::kVersionLabel, note);
            ui.presetNote = note;
        }
        ImGui::EndDisabled();
        if (!ui.presetNote.empty()) Hint(ui.presetNote.c_str());

        const auto names = RadarData::Presets::List(dir);
        if (names.empty()) {
            Hint("No presets yet.");
        } else if (ImGui::BeginTable("presets", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("##name", ImGuiTableColumnFlags_WidthStretch, 1.f);
            ImGui::TableSetupColumn("##load", ImGuiTableColumnFlags_WidthFixed, ButtonWidth(ICON_FA_UPLOAD "  Load"));
            ImGui::TableSetupColumn("##del", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight());
            for (const auto& name : names) {
                ImGui::PushID(name.c_str());
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                if (name == RadarData::Presets::kBackupName) ImGui::TextDisabled("%s", name.c_str());
                else ImGui::TextUnformatted(name.c_str());
                if (name == RadarData::Presets::kBackupName) Tip("Your set-up as it was before the last load. Load it to undo that load.");
                ImGui::TableNextColumn();
                const std::string question = "Load \"" + name + "\"? It replaces your settings, marker rules and landmarks; "
                                             "the current ones are kept as \"" + RadarData::Presets::kBackupName + "\".";
                if (ConfirmButton(ICON_FA_UPLOAD "  Load", "##load", question.c_str())) ui.requestLoadPreset = name;
                ImGui::TableNextColumn();
                if (DrawTrashButton("##delete", ImVec2())) {
                    RadarData::Presets::Remove(dir, name);
                    ui.presetNote = "Deleted \"" + name + "\".";
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
#if defined(_WIN32)
        if (SubtleButton(ICON_FA_FOLDER_OPEN "  Open the presets folder")) {
            std::error_code ec;
            std::filesystem::create_directories(RadarData::Presets::Dir(dir), ec);
            ShellExecuteW(nullptr, L"open", RadarData::Presets::Dir(dir).wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        Tip("To share a preset, send its file; to use one you were sent, put it in this folder.");
#endif
    });

    Card("##gReset", ICON_FA_ROTATE_LEFT, "Reset", "Each asks before it resets.", [&] {
        Flow flow;
        flow.Next(ButtonWidth("All settings"));
        if (ConfirmButton("All settings", "##resetSettings",
                          "Put every setting back to its default? Marker rules, landmarks and campaign progress stay.",
                          "Every option on every tab, but not the marker rules, landmarks or campaign progress."))
            ui.requestResetSettings = true;
        flow.Next(ButtonWidth("My landmarks"));
        if (ConfirmButton("My landmarks", "##resetLandmarks",
                          "Delete every landmark you picked from the map? The built-in landmarks stay.",
                          "Deletes the landmarks you added (config/targets/user.json)."))
            ui.requestResetCustomLandmarks = true;
        flow.Next(ButtonWidth("Changes to built-in landmarks"));
        if (ConfirmButton("Changes to built-in landmarks", "##resetOverrides",
                          "Undo your changes to the built-in landmarks? Landmarks you added stay.",
                          "Deletes config/targets/overrides.json."))
            ui.requestResetLandmarkOverrides = true;
    });

    DrawDiagnostics(cfg, overlay, ctx, snap);
}

// DEBUG: the quest flags read from game memory (data/QuestLog.h), to check the reader against
// the game before anything relies on it.
// DEBUG (data/MemoryDiff.h): snapshot before, a quiet snapshot 2 s later (taken in DrawUI, so
// closing the menu does not delay it), then compare after doing something in game.
struct MemDiffTool {
    RadarQuest::MemSnapshot before, idle;
    bool idlePending = false;
    std::chrono::steady_clock::time_point idleDue{};
    std::vector<std::string> lines;
    bool compared = false;
};
inline MemDiffTool& UiMemDiff() {
    static MemDiffTool tool;
    return tool;
}
inline void RunMemDiffIdle(PluginSDK::Context* ctx, const RadarRender::RadarOverlay& overlay) {
    auto& tool = UiMemDiff();
    if (!tool.idlePending || !ctx || std::chrono::steady_clock::now() < tool.idleDue) return;
    tool.idlePending = false;
    tool.idle = RadarQuest::TakeSnapshot([ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); },
                                         overlay.questLog.Get().last);
}

inline const char* QuestActName(int act, char (&buf)[16]) {
    if (act == 0) return "Other";
    if (act == 10) return "Endgame";
    std::snprintf(buf, sizeof(buf), "Act %d", act);
    return buf;
}

inline std::vector<RadarQuest::ListCandidate>& QuestListScan() {
    static std::vector<RadarQuest::ListCandidate> scan;  // the last scan, debug only
    return scan;
}

inline std::string QuestLogReport(const RadarQuest::QuestLogReader::State& st) {
    using namespace RadarQuest;
    std::string out = "AltRadar quest log (debug)\n";
    char line[256];
    std::snprintf(line, sizeof(line), "status: %s%s%s\n", StatusName(st.last.status), st.last.why.empty() ? "" : " - ",
                  st.last.why.c_str());
    out += line;
    const auto& o = st.offsets;
    std::snprintf(line, sizeof(line),
                  "offsets%s: derefs %d, InGameState +0x%X, AreaInstance +0x%X, ServerData +0x%X, owner +0x%X, set +0x%X, "
                  "records +0x%X\n",
                  st.corrected ? " (corrected)" : "", o.rootDerefs, o.inGameState, o.areaInstance, o.serverData,
                  o.flagOwner, o.flagSet, o.records);
    out += line;
    for (size_t i = 0; i < st.last.hops.size() && i < std::size(kHopNames); ++i) {
        std::snprintf(line, sizeof(line), "  %-14s 0x%llX\n", kHopNames[i], static_cast<unsigned long long>(st.last.hops[i]));
        out += line;
    }
    std::snprintf(line, sizeof(line), "records %zu, flags set %zu, unknown %zu, lost since last read %zu\n", st.last.records,
                  st.rows.size(), st.last.unknownRows, st.cleared);
    out += line;
    for (const char* id : {"CompletedSkillGemTutorial", "CompletedLifeFlaskTutorial", "EnteredHideout"}) {
        const uint32_t row = FlagRow(id);
        std::snprintf(line, sizeof(line), "  %s (row %u): %s\n", id, row, HasRow(st.rows, row) ? "set" : "not set");
        out += line;
    }
    for (const auto& q : QuestProgress(st.rows)) {
        if (q.current < 0 || q.complete) continue;
        const auto& quest = RadarQuestData::kQuests[q.quest];
        const auto& state = RadarQuestData::kStates[q.current];
        std::snprintf(line, sizeof(line), "  [act %d] %s: %s (order %d, %d holding)%s\n", quest.act, quest.name,
                      *state.message ? state.message : state.text, state.order, q.holding, q.uncertain ? " (?)" : "");
        out += line;
    }
    out += "flags:";
    for (uint32_t row : st.rows) out += " " + std::to_string(row);
    out += "\n";
    for (const auto& c : QuestListScan()) {
        std::snprintf(line, sizeof(line), "list %s+0x%X x%d: %zu values, %zu known%s:", c.where, c.offset, c.elementSize,
                      c.count, c.known, c.has4026 ? ", has 4026" : "");
        out += line;
        for (uint32_t v : c.sample) out += " " + std::to_string(v);
        out += "\n";
    }
    return out;
}

inline void DrawQuestLogDiagnostics(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay,
                                    PluginSDK::Context* ctx) {
    using namespace RadarQuest;
    PluginUi::Hint("Reads your character's quest flags from game memory: read-only, once a second, through "
                   "POE2Fixer's guarded reads. The memory layout is borrowed from community projects (immo-poe, "
                   "GameHelper2) and can stop matching after a game patch; this shows when it does. The campaign "
                   "guide's \"Follow the quest log\" uses the same reader.");
    PluginUi::Check("Show what the reader sees", "questLogDebug", &cfg.QuestLogDebug,
                    "Also reads the flags when the campaign guide does not, and shows the quests below.");
    if (!cfg.QuestLogDebug) return;
    const auto& st = overlay.questLog.Get();
    const bool ok = st.last.status == ReadStatus::Ok;

    const PluginUi::Palette pal = PluginUi::Colors();
    const ImVec4 good = pal.Success, bad = pal.Error;
    ImGui::TextUnformatted("Status:");
    ImGui::SameLine();
    PluginUi::StatusPill(StatusName(st.last.status), ToU32(ok ? good : bad));
    if (!st.last.why.empty()) ImGui::TextWrapped("%s", st.last.why.c_str());
    if (!ok && st.any) ImGui::TextDisabled("Showing the last good read.");
    if (st.corrected) ImGui::TextColored(pal.Warning, "Offsets corrected from the expected ones (see below).");
    if (st.cleared > 0)
        ImGui::TextColored(bad, "%zu flag(s) disappeared since the read before: checking the offsets again.", st.cleared);
    ImGui::Text("Character: %s | records %zu | flags set %zu", st.character.empty() ? "?" : st.character.c_str(),
                st.last.records, st.rows.size());
    if (st.last.unknownRows > 0)
        ImGui::TextDisabled("%zu flag(s) past AltRadar's quest table (the game is newer than its data).", st.last.unknownRows);
    if (PluginUi::SubtleButton(ICON_FA_COPY "  Copy report")) ImGui::SetClipboardText(QuestLogReport(st).c_str());
    PluginUi::Tip("Copies the status, offsets, check flags and quests in progress, to paste.");

    if (ImGui::TreeNode("Offsets and pointer chain")) {
        const auto& o = st.offsets;
        ImGui::Text("Root dereferences %d | InGameState +0x%X | AreaInstance +0x%X | ServerData +0x%X", o.rootDerefs,
                    o.inGameState, o.areaInstance, o.serverData);
        ImGui::Text("QuestFlagOwner +0x%X | QuestFlagSet +0x%X | records +0x%X", o.flagOwner, o.flagSet, o.records);
        for (size_t i = 0; i < std::size(kHopNames); ++i) {
            if (i < st.last.hops.size())
                ImGui::Text("  %-14s 0x%llX", kHopNames[i], static_cast<unsigned long long>(st.last.hops[i]));
            else
                ImGui::TextDisabled("  %-14s -", kHopNames[i]);
        }
        ImGui::TreePop();
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Check flags");
    PluginUi::Tip("The two tutorial flags are set on any character past its first skill gem and flask; EnteredHideout\n"
                  "once you have visited a hideout. Set means the read lines up with the game's flag table.");
    for (const char* id : {"CompletedSkillGemTutorial", "CompletedLifeFlaskTutorial", "EnteredHideout"}) {
        const bool set = overlay.questLog.Has(FlagRow(id));
        ImGui::TextColored(set ? good : pal.TextDisabled, "%s %s", set ? ICON_FA_CHECK : "-", id);
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Quests");
    static int show = 0;  // 0 in progress, 1 completed, 2 all
    ImGui::RadioButton("In progress", &show, 0);
    ImGui::SameLine();
    ImGui::RadioButton("Completed", &show, 1);
    ImGui::SameLine();
    ImGui::RadioButton("All", &show, 2);
    if (st.rows.empty()) {
        ImGui::TextDisabled("No flags read yet.");
    } else if (ImGui::BeginTable("QuestLogQuests", 3,
                                 ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY,
                                 ImVec2(0.f, ImGui::GetTextLineHeightWithSpacing() * 16.f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Act", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 4.5f);
        ImGui::TableSetupColumn("Quest");
        ImGui::TableSetupColumn("Current step");
        ImGui::TableHeadersRow();
        for (const auto& q : QuestProgress(st.rows)) {
            const auto& quest = RadarQuestData::kQuests[q.quest];
            if (std::strncmp(quest.name, "[DNT", 4) == 0) continue;  // unused in the game
            const bool inProgress = q.current >= 0 && !q.complete;
            if ((show == 0 && !inProgress) || (show == 1 && !q.complete)) continue;
            char act[16];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(QuestActName(quest.act, act));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(*quest.name ? quest.name : quest.id);
            ImGui::TableNextColumn();
            if (q.current < 0) {
                ImGui::TextDisabled("not started");
                continue;
            }
            const auto& state = RadarQuestData::kStates[q.current];
            ImGui::TextUnformatted(q.complete ? "Complete" : (*state.message ? state.message : state.text));
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s\n\nOrder %d, %d step(s) holding", state.text, state.order, q.holding);
            if (q.uncertain) {
                ImGui::SameLine();
                ImGui::TextDisabled("(?)");
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("This quest has steps with conditions outside the quest flags, which AltRadar\n"
                                      "cannot read yet: it may be further along than shown, or complete.");
            }
        }
        ImGui::EndTable();
    }

    if (ImGui::TreeNode("Find where the game keeps something")) {
        auto& tool = UiMemDiff();
        PluginUi::Hint("For lists nobody has decoded yet. Unlocked waypoints: stand next to a waypoint you have not "
                       "used, press Before, wait 2 seconds, touch the waypoint, then press Compare. Completed quests: "
                       "press Before just before handing a quest in. Then Copy report and send it.");
        const auto read = [ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); };
        ImGui::BeginDisabled(!ok || !ctx);
        if (ImGui::Button("1. Before")) {
            tool.before = RadarQuest::TakeSnapshot(read, st.last);
            tool.idle = {};
            tool.idlePending = true;
            tool.idleDue = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            tool.lines.clear();
            tool.compared = false;
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(tool.before.Empty() || tool.idle.Empty());
        if (ImGui::Button("2. Compare")) {
            tool.lines = RadarQuest::DiffSnapshots(tool.before, tool.idle, RadarQuest::TakeSnapshot(read, st.last));
            tool.compared = true;
        }
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        const char* status = tool.idlePending                              ? "Hold still 2 s..."
                             : !tool.before.Empty() && !tool.compared ? "Ready: do it in game, then Compare."
                                                                      : nullptr;
        if (status) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", status);
        }
        if (tool.compared) {
            if (tool.lines.empty()) PluginUi::Hint("Nothing changed near the quest flags.");
            else {
                if (PluginUi::SubtleButton(ICON_FA_COPY "  Copy report")) {
                    std::string all = "AltRadar memory compare\n";
                    for (const auto& l : tool.lines) all += l + "\n";
                    ImGui::SetClipboardText(all.c_str());
                }
                for (const auto& l : tool.lines) ImGui::TextDisabled("%s", l.c_str());
            }
        }
        ImGui::TreePop();
    }

    if (ImGui::TreeNode("Hidden quest list (scan)")) {
        ImGui::TextWrapped("8 quests (Finding the Forge in Act 1) finish through a second list the quest tables point "
                           "into, which nobody has decoded yet. This looks for it near the quest flags: press Scan, then "
                           "Copy report and send it. A character that has finished Finding the Forge should show 4026.");
        ImGui::BeginDisabled(!ok || !ctx);
        if (ImGui::Button("Scan")) {
            QuestListScan() = ScanForStateLists(
                [ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); }, st.last);
        }
        ImGui::EndDisabled();
        const auto& scan = QuestListScan();
        if (scan.empty()) ImGui::TextDisabled("No scan yet, or no candidate found.");
        for (const auto& c : scan) {
            ImGui::Text("%s+0x%X  %d-byte x%zu  known %zu%s", c.where, c.offset, c.elementSize, c.count, c.known,
                        c.has4026 ? "  [4026]" : "");
        }
        ImGui::TreePop();
    }

    if (ImGui::TreeNode("Flags set")) {
        static char filter[64] = "";
        ImGui::SetNextItemWidth(220.f);
        ImGui::InputTextWithHint("##QuestFlagFilter", "filter", filter, sizeof(filter));
        int shown = 0;
        for (uint32_t row : st.rows) {
            const char* id = row < static_cast<uint32_t>(RadarQuestData::kFlagCount) ? RadarQuestData::kFlagIds[row] : "?";
            if (*filter && !RadarData::ContainsCaseInsensitiveRuleText(id, filter)) continue;
            if (++shown > 400) {
                ImGui::TextDisabled("... (filter to see more)");
                break;
            }
            ImGui::Text("%5u  %s", row, id);
        }
        ImGui::TreePop();
    }
}

// The current campaign step in its own window while the guide is on. The host's gear menu
// (PluginInfoWindow.h) locks it, takes it out of the game or resets its place; Close turns
// "Step window" off. Returns true when it was closed (the caller saves the settings).
inline bool DrawCampaignPanel(RadarRender::RadarOverlay& overlay, PluginSDK::Context* ctx,
                              const PluginSDK::Snapshot& snap) {
    auto& cfg = overlay.cfg;
    if (!ctx || !cfg.CampaignEnabled || !cfg.CampaignPanel) return false;
    const auto& st = overlay.campaign;
    const auto o = InfoWindowFor("campaign", "Campaign", cfg.CampaignPanelLocked, snap, 0.42f);
    ImGui::SetNextWindowBgAlpha(0.7f);
    {
        PluginSDK::InfoWindow window(ctx->Overlay, o, &cfg.CampaignPanel);
        if (window) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.f);
            if (st.step < 0) {
                ImGui::TextDisabled("Nothing left in the chapters switched on.");
            } else {
                const auto& step = RadarCampaign::kSteps[st.step];
                const auto* area = RadarCampaign::FindArea(step.area);
                ImGui::TextDisabled("%s  |  %s", RadarCampaign::kChapterNames[step.chapter], area ? area->name : step.area);
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(RadarRender::RadarOverlay::CampaignColor(step.priority)),
                                   "%s", step.text);
                if (*step.rewards) ImGui::Text(ICON_FA_GEM "  %s", step.rewards);
                if (*step.guidance) ImGui::TextDisabled("%s", step.guidance);
                if (!st.hint.empty()) {
                    ImGui::TextDisabled(ICON_FA_COMPASS "  %s", st.hint.c_str());
                } else if (step.area != st.area && !st.area.empty()) {
                    const auto* next = RadarCampaign::FindArea(RadarCampaign::NextArea(st.area, step.area));
                    if (next) ImGui::TextDisabled(ICON_FA_COMPASS "  Head to %s", next->name);
                }
            }
            ImGui::PopTextWrapPos();
        }
    }
    return !cfg.CampaignPanel;
}

inline void DrawCampaignTab(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay,
                            const std::filesystem::path& pluginDir) {
    using namespace PluginUi;
    const Palette pal = Colors();
    Card("##cMain", ICON_FA_FLAG, "Campaign guide",
         "Acts 1-4 and the Interludes, from domistae's 0.5.5 levelling route: the next step, its rewards\n"
         "and a path to it. Progress is kept per character and only moves forward.", [&] {
        Check("Guide me through the campaign", "campaign", &cfg.CampaignEnabled);
        Hint("Red: main story. Yellow: worth a reward. Grey: skippable.");
    });
    ImGui::BeginDisabled(!cfg.CampaignEnabled);

    Card("##cShow", ICON_FA_SLIDERS, "Show", nullptr, [&] {
        Flow flow;
        for (int c = 0; c < RadarCampaign::kChapterCount; ++c) {
            bool on = (cfg.CampaignChapters >> c & 1) != 0;
            flow.Next(Flow::CheckWidth(RadarCampaign::kChapterNames[c]));
            char id[16];
            std::snprintf(id, sizeof(id), "chapter%d", c);
            if (Check(RadarCampaign::kChapterNames[c], id, &on))
                cfg.CampaignChapters = on ? (cfg.CampaignChapters | 1 << c) : (cfg.CampaignChapters & ~(1 << c));
        }
        ImGui::Spacing();
        Check("Step window", "campaignPanel", &cfg.CampaignPanel, "The current step in a small window over the game.");
        ImGui::SameLine();
        ImGui::BeginDisabled(!cfg.CampaignPanel);
        Check("Locked", "campaignPanelLocked", &cfg.CampaignPanelLocked,
              "Unlocked: drag the window by its title bar to where you want it.\n"
              "Locked: it stays put, has no title bar, and clicks go through it to the game.");
        ImGui::EndDisabled();
        Check("Path to the step", "campaignPath", &cfg.CampaignPath, "Drawn by the PathFinder, on the maps and the ground.");
        Check("Skippable steps", "campaignSkippable", &cfg.CampaignShowSkippable,
              "Also guide through optional steps with no reward.");
    });

    Card("##cFollow", ICON_FA_BOOK, "Follow the quest log",
         "Reads which areas this character has entered, and which bosses and rewards are done, from the\n"
         "game's quest flags (game memory, read-only). The guide then knows how far you are, even on a\n"
         "new install. Off: only the area you are in and the steps you tick move it on.", [&] {
        Check("Follow the quest log (experimental)", "campaignQuestLog", &cfg.CampaignUseQuestLog);
        ImGui::SameLine();
        const auto& st = overlay.campaign;
        if (!cfg.CampaignEnabled || !cfg.CampaignUseQuestLog) StatusPill("Off", ToU32(pal.TextDisabled));
        else if (st.usedQuestLog) StatusPill("Reading", ToU32(pal.Success));
        else StatusPill("Not readable", ToU32(pal.Warning));
        Tip("Not readable: the game changed where it keeps the flags. The guide then uses the area you are in.\n"
            "Details: General > Diagnostics > Quest log reader.");
    });
    ImGui::EndDisabled();
    if (!cfg.CampaignEnabled) return;

    const auto& st = overlay.campaign;
    auto progressIt = overlay.campaign.progress.find(st.character);
    if (progressIt == overlay.campaign.progress.end()) {
        Hint("Waiting for the game.");
        return;
    }
    auto& p = progressIt->second;
    bool changed = false;
    PluginUi::BeginCard("##cProgress");
    {
        char title[160];
        std::snprintf(title, sizeof(title), "Progress%s%s", st.character.empty() ? "" : "  |  ", st.character.c_str());
        Heading(ICON_FA_LIST_CHECK, title, "Done: tick the current step. Back: undo the last tick.\n"
                                           "Steps behind an area you have entered, or behind a step the game marks done, stay done.");
    }
    if (st.step >= 0) {
        const auto& step = RadarCampaign::kSteps[st.step];
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(RadarRender::RadarOverlay::CampaignColor(step.priority)), "%s",
                           step.text);
        ImGui::PopTextWrapPos();
        if (ImGui::Button(ICON_FA_CHECK "  Done")) changed |= RadarCampaign::Tick(p, step.id);
        ImGui::SameLine();
    } else {
        Hint("Nothing left in the chapters switched on.");
    }
    ImGui::BeginDisabled(p.ticked.empty());
    if (SubtleButton(ICON_FA_ARROW_LEFT "  Back")) changed |= RadarCampaign::Back(p);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ConfirmButton("Start over", "##resetCampaign",
                      "Forget this character's progress? Areas already entered move it on again.")) {
        p = {};
        changed = true;
    }

    // The steps of the current step's chapter (or the first chapter).
    const int chapter = st.step >= 0 ? RadarCampaign::kSteps[st.step].chapter : 0;
    ImGui::Spacing();
    ImGui::TextDisabled("%s", RadarCampaign::kChapterNames[chapter]);
    if (ImGui::BeginTable("CampaignSteps", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY,
                          ImVec2(0.f, ImGui::GetTextLineHeightWithSpacing() * 18.f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("##done", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight());
        ImGui::TableSetupColumn("Step", ImGuiTableColumnFlags_WidthStretch, 3.f);
        ImGui::TableSetupColumn("Area", ImGuiTableColumnFlags_WidthStretch, 1.f);
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < std::size(RadarCampaign::kSteps); ++i) {
            const auto& step = RadarCampaign::kSteps[i];
            if (step.chapter != chapter || !RadarCampaign::Shown(i, 0x1F, cfg.CampaignShowSkippable)) continue;
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const bool passed = RadarCampaign::PassedByArea(p, i);
            bool done = RadarCampaign::Done(p, i);
            ImGui::BeginDisabled(passed);
            if (ImGui::Checkbox("##done", &done)) {
                if (done) changed |= RadarCampaign::Tick(p, step.id);
                else {
                    p.ticked.erase(std::remove(p.ticked.begin(), p.ticked.end(), step.id), p.ticked.end());
                    changed = true;
                }
            }
            ImGui::EndDisabled();
            if (passed) Tip("Done: you have entered an area further along the route, or the game marks a later step done.");
            ImGui::TableNextColumn();
            ImGui::PushTextWrapPos(0.f);
            const ImVec4 color = ImGui::ColorConvertU32ToFloat4(RadarRender::RadarOverlay::CampaignColor(step.priority));
            if (static_cast<int>(i) == st.step) {
                ImGui::TextColored(color, ICON_FA_ARROW_POINTER " %s", step.text);
                static int scrolledTo = -1;  // bring the current step into view once each time it changes
                if (scrolledTo != st.step) {
                    ImGui::SetScrollHereY(0.3f);
                    scrolledTo = st.step;
                }
            }
            else if (done) ImGui::TextDisabled("%s", step.text);
            else ImGui::TextColored(color, "%s", step.text);
            ImGui::PopTextWrapPos();
            if (*step.rewards || *step.guidance) {
                char tip[512];
                std::snprintf(tip, sizeof(tip), "%s%s%s%s", *step.rewards ? "Rewards: " : "", step.rewards,
                              *step.rewards && *step.guidance ? "\n" : "", step.guidance);
                Tip(tip);
            }
            ImGui::TableNextColumn();
            const auto* area = RadarCampaign::FindArea(step.area);
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextDisabled("%s", area ? area->name : step.area);
            ImGui::PopTextWrapPos();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    PluginUi::EndCard();
    if (changed) {
        RadarCampaign::Save(pluginDir, overlay.campaign.progress);
        overlay.campaign.step =
            RadarCampaign::Current(p, static_cast<unsigned>(cfg.CampaignChapters), cfg.CampaignShowSkippable);
    }
}

// Entities whose path matches an enabled pattern are never drawn (Markers tab, "Never drawn").
inline void DrawIgnoreSection(RadarData::TargetDatabase& db, UiState& ui, const std::filesystem::path& pluginDir,
                              RadarRender::RadarOverlay& overlay) {
    using namespace PluginUi;
    auto changed = [&] {
        db.RebuildIgnorePatterns();
        db.SaveIgnore(pluginDir);
        overlay.cache.InvalidatePoi();
    };
    Hint("Entities whose path matches an enabled pattern are not drawn at all. * matches anything, "
         "e.g. Metadata/Chests/Barrels*.");
    if (ImGui::Button(ICON_FA_ARROW_POINTER "  Pick on the map")) {
        ui.pickerEntityMode = true;
        ui.pickerForIgnore = true;
        ui.pickerPoiMode = false;
        ui.pickerRoomMode = false;
    }
    Tip("Click an entity on the map to stop drawing everything with its path.");
    const float avail = ImGui::GetContentRegionAvail().x;
    const float addW = ButtonWidth("Add");
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetNextItemWidth((avail - addW - spacing * 2.f) * 0.3f);
    ImGui::InputTextWithHint("##ignoreName", "name", ui.ignoreNewName, IM_ARRAYSIZE(ui.ignoreNewName));
    ImGui::SameLine();
    ImGui::SetNextItemWidth((avail - addW - spacing * 2.f) * 0.7f);
    ImGui::InputTextWithHint("##ignorePattern", "path pattern", ui.ignoreNewPattern, IM_ARRAYSIZE(ui.ignoreNewPattern));
    ImGui::SameLine();
    ImGui::BeginDisabled(ui.ignoreNewPattern[0] == '\0');
    if (ImGui::Button("Add")) {
        db.AddIgnore(ui.ignoreNewName, ui.ignoreNewPattern);
        ui.ignoreNewName[0] = ui.ignoreNewPattern[0] = '\0';
        changed();
    }
    ImGui::EndDisabled();

    if (db.ignoreEntries.empty()) {
        Hint("Nothing is hidden this way.");
        return;
    }
    if (!ImGui::BeginTable("ignore", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) return;
    const float cell = ImGui::GetFrameHeight();
    ImGui::TableSetupColumn("##on", ImGuiTableColumnFlags_WidthFixed, cell);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.f);
    ImGui::TableSetupColumn("Pattern", ImGuiTableColumnFlags_WidthStretch, 2.5f);
    ImGui::TableSetupColumn("##del", ImGuiTableColumnFlags_WidthFixed, cell);
    ImGui::TableHeadersRow();
    for (size_t i = 0; i < db.ignoreEntries.size(); ++i) {
        auto& e = db.ignoreEntries[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (ImGui::Checkbox("##en", &e.enabled)) changed();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(e.name.c_str());
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-1.f);
        InputString("##pattern", nullptr, e.path);
        if (ImGui::IsItemDeactivatedAfterEdit()) changed();
        ImGui::TableNextColumn();
        const bool remove = SubtleButton(ICON_FA_TRASH, ImVec2(cell, cell));
        Tip("Remove");
        ImGui::PopID();
        if (remove) {
            db.ignoreEntries.erase(db.ignoreEntries.begin() + static_cast<std::ptrdiff_t>(i));
            changed();
            break;
        }
    }
    ImGui::EndTable();
}

// ---------------------------------------------------------------------------
// Landmarks: one view at a time instead of one long tree.
//   Here     - the area you are in: its landmarks, the ones for every area, its room targets
//   Acts     - by act (Act 1-4, Interludes), areas in the order the campaign visits them
//   Endgame  - maps by name
//   Mine     - the landmarks you picked
//   Rooms    - room targets
// Typing in the search looks through every area.
// ---------------------------------------------------------------------------
enum LandmarkView : int { kViewHere, kViewActs, kViewEndgame, kViewMine, kViewRooms };

// "The Grelwood (G1_4)" for a campaign area, else the area key as stored.
inline std::string LandmarkAreaLabel(const RadarData::TargetDatabase& db, const std::string& area) {
    std::string label = db.DisplayNameForArea(area);
    if (const auto* known = RadarCampaign::FindArea(label)) label = std::string(known->name) + "  (" + label + ")";
    return label;
}

// Where the campaign first goes to an area: its chapter (0-3 Acts, 4 Interludes; -1 not on the
// route) and the step's place in the route, to list areas in the order they are played.
struct RouteSpot {
    int chapter = -1;
    int order = std::numeric_limits<int>::max();
};
inline RouteSpot RouteSpotOf(const std::string& areaKey) {
    static const std::unordered_map<std::string, RouteSpot> spots = [] {
        std::unordered_map<std::string, RouteSpot> m;
        for (size_t i = 0; i < std::size(RadarCampaign::kSteps); ++i) {
            const auto& step = RadarCampaign::kSteps[i];
            for (const char* code : {step.area, step.destination})
                if (*code) m.try_emplace(code, RouteSpot{step.chapter, static_cast<int>(i)});
        }
        return m;
    }();
    const auto it = spots.find(areaKey);
    return it == spots.end() ? RouteSpot{} : it->second;
}


inline void DrawAreaNodeLabelled(RadarData::TargetDatabase& db, const std::string& area, const std::string& currentArea,
                                 std::string_view section, UiState& ui, RadarRender::RadarOverlay& overlay,
                                 const std::filesystem::path& pluginDir) {
    const bool current = !currentArea.empty() && RadarData::AreaKeysEqual(area, currentArea);
    std::string label = LandmarkAreaLabel(db, area);
    if (current) label = ICON_FA_LOCATION_DOT "  " + label;
    DrawAreaSubNode(db, area, label, current, current, ui, overlay, pluginDir, false, {}, section);
}

inline void DrawLandmarksHere(RadarData::TargetDatabase& db, const std::string& currentArea, UiState& ui,
                              RadarRender::RadarOverlay& overlay, const std::filesystem::path& pluginDir) {
    using namespace PluginUi;
    if (currentArea.empty()) {
        Hint("Not in an area yet. Acts and Endgame list every area.");
        return;
    }
    const std::string section = ResolveCurrentAreaSection(db, currentArea);
    ImGui::TextColored(Colors().Accent, ICON_FA_LOCATION_DOT "  %s", LandmarkAreaLabel(db, currentArea).c_str());
    const std::string key = RadarData::NormalizeAreaKey(currentArea);
    const int here = CountMatchingTargets(db, key, false, {});
    if (here > 0) DrawAreaTargetTable(db, key, ui, overlay, pluginDir);
    else Hint("No landmarks for this area yet. Pick a spot or an entity above to add one.");

    ImGui::Spacing();
    ImGui::TextDisabled("In every %s area", section == "Endgame" ? "endgame" : "campaign");
    if (CountMatchingTargets(db, "*", false, {}, section) > 0) DrawAreaTargetTable(db, "*", ui, overlay, pluginDir, false, {}, section);
    else Hint("None.");

    // Room targets of this area and of every area of its kind.
    bool anyRooms = false;
    for (const auto& r : overlay.roomTargets.targets)
        if (r.category == section && (r.area == "*" || RadarData::AreaKeysEqual(r.area, currentArea))) anyRooms = true;
    if (!anyRooms) return;
    ImGui::Spacing();
    ImGui::TextDisabled("Room targets");
    std::vector<std::string> roomAreas;
    for (const auto& r : overlay.roomTargets.targets)
        if (r.category == section && (r.area == "*" || RadarData::AreaKeysEqual(r.area, currentArea))
            && std::find(roomAreas.begin(), roomAreas.end(), r.area) == roomAreas.end())
            roomAreas.push_back(r.area);
    for (const auto& area : roomAreas) {
        ImGui::PushID(area.c_str());
        DrawRoomTargetRows(ui, overlay, pluginDir, section, area);
        ImGui::PopID();
    }
}

inline void DrawLandmarksActs(RadarData::TargetDatabase& db, const std::string& currentArea, UiState& ui,
                              RadarRender::RadarOverlay& overlay, const std::filesystem::path& pluginDir) {
    auto areas = CollectAreasForSection(db, "Acts");
    std::stable_sort(areas.begin(), areas.end(), [](const std::string& a, const std::string& b) {
        return RouteSpotOf(a).order < RouteSpotOf(b).order;
    });
    if (!db.actsGlobalTargets.empty()) {
        ImGui::SetNextItemOpen(false, ImGuiCond_Once);
        DrawAreaSubNode(db, "*", "Every campaign area", false, false, ui, overlay, pluginDir, false, {}, "Acts");
    }
    const int currentChapter = RouteSpotOf(RadarData::NormalizeAreaKey(currentArea)).chapter;
    static constexpr const char* kGroups[] = {"Act 1", "Act 2", "Act 3", "Act 4", "Interludes", "Other areas"};
    for (int g = 0; g < 6; ++g) {
        const int chapter = g < 5 ? g : -1;
        std::vector<const std::string*> inGroup;
        int total = 0;
        for (const auto& a : areas)
            if (RouteSpotOf(a).chapter == chapter) {
                const int n = CountMatchingTargets(db, a, false, {}, "Acts");
                if (n == 0) continue;
                inGroup.push_back(&a);
                total += n;
            }
        if (inGroup.empty()) continue;
        ImGui::PushID(g);
        const bool open = DrawPoiCategoryHeader("group", kGroups[g], chapter == currentChapter);
        if (open) {
            for (const auto* a : inGroup) DrawAreaNodeLabelled(db, *a, currentArea, "Acts", ui, overlay, pluginDir);
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
}

inline void DrawLandmarksEndgame(RadarData::TargetDatabase& db, const std::string& currentArea, UiState& ui,
                                 RadarRender::RadarOverlay& overlay, const std::filesystem::path& pluginDir) {
    auto areas = CollectAreasForSection(db, "Endgame");
    std::sort(areas.begin(), areas.end(), [&](const std::string& a, const std::string& b) {
        return LandmarkAreaLabel(db, a) < LandmarkAreaLabel(db, b);
    });
    if (!db.endgameGlobalTargets.empty())
        DrawAreaSubNode(db, "*", "Every map", false, false, ui, overlay, pluginDir, false, {}, "Endgame");
    for (const auto& a : areas) DrawAreaNodeLabelled(db, a, currentArea, "Endgame", ui, overlay, pluginDir);
    if (areas.empty() && db.endgameGlobalTargets.empty()) PluginUi::Hint("No endgame landmarks.");
}

inline void DrawLandmarksTab(RadarData::RadarConfig& cfg, RadarData::TargetDatabase& db,
                             UiState& ui, const PluginSDK::Snapshot& snap,
                             const std::filesystem::path& pluginDir,
                             RadarRender::RadarOverlay& overlay) {
    using namespace PluginUi;
    Card("##lmTop", ICON_FA_MAP_PIN, "Landmarks",
         "Named places on the map: bosses, exits, quest objects and your own picks. Tick Draw Path\n"
         "on one to have the PathFinder lead you there.", [&] {
        Flow flow;
        flow.Next(Flow::CheckWidth("Show landmarks"));
        if (Check("Show landmarks", "showLandmarks", &cfg.ShowImportantPOI,
                  "The built-in landmarks and the ones you picked, on the maps.")) {
            overlay.cache.InvalidatePoi();
            if (!cfg.ShowImportantPOI) overlay.cache.pois.Clear();
        }
        flow.Next(Flow::CheckWidth("Background behind names"));
        Check("Background behind names", "poiBackground", &cfg.EnablePOIBackground,
              "A dark box behind each landmark name, easier to read on busy maps.");
        ImGui::Spacing();
        Flow buttons;
        const auto pick = [&](const char* label, bool poi, bool entity, bool room, const char* tip) {
            buttons.Next(ButtonWidth(label));
            if (ImGui::Button(label)) {
                ui.pickerPoiMode = poi;
                ui.pickerEntityMode = entity;
                ui.pickerRoomMode = room;
                ui.pickerForIgnore = false;
            }
            Tip(tip);
        };
        pick(ICON_FA_LOCATION_DOT "  Pick a spot", true, false, false, "Click a place on the map to name it.");
        pick(ICON_FA_ARROW_POINTER "  Pick an entity", false, true, false,
             "Click an object or monster on the map to mark everything with its path.");
        pick(ICON_FA_LAYER_GROUP "  Pick a room", false, false, true,
             "Open the large map, then click a room to mark the centre of every room like it.");
        ImGui::SetNextItemWidth(-1.f);
        ImGui::InputTextWithHint("##landmarkSearch", ICON_FA_MAGNIFYING_GLASS "  Search landmarks", ui.landmarkSearch,
                                 IM_ARRAYSIZE(ui.landmarkSearch));
    });

    const std::string currentArea = ResolveCurrentAreaKey(snap, db);
    const std::string currentSection = ResolveCurrentAreaSection(db, currentArea);
    const std::string landmarkSearch = ui.landmarkSearch;

    static constexpr const char* kViews[] = {ICON_FA_LOCATION_DOT "  Here", "Acts", "Endgame", "Mine", "Room targets"};
    ImGui::BeginDisabled(!landmarkSearch.empty());
    Segmented("landmarkViews", kViews, 5, ui.landmarkView);
    ImGui::EndDisabled();
    if (!landmarkSearch.empty()) Hint("Searching every area.");

    ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, ImGui::GetFontSize() * 0.9f);
    ImGui::BeginChild("##poiTree", ImVec2(0, 0), false, ImGuiWindowFlags_AlwaysVerticalScrollbar);
    if (!landmarkSearch.empty()) {
        DrawCustomTreeSection(db, currentArea, ui, overlay, pluginDir, landmarkSearch);
        DrawAreaTreeSection(db, "Endgame", "Endgame", currentArea, currentSection == "Endgame",
                            ui, overlay, pluginDir, landmarkSearch);
        DrawAreaTreeSection(db, "Acts", "Acts", currentArea, currentSection != "Endgame",
                            ui, overlay, pluginDir, landmarkSearch);
    } else {
        switch (ui.landmarkView) {
            case kViewActs: DrawLandmarksActs(db, currentArea, ui, overlay, pluginDir); break;
            case kViewEndgame: DrawLandmarksEndgame(db, currentArea, ui, overlay, pluginDir); break;
            case kViewMine:
                if (CollectCustomAreas(db).empty()) Hint("You have not picked any landmarks yet. Use Pick a spot or Pick an entity above.");
                else DrawCustomTreeSection(db, currentArea, ui, overlay, pluginDir, {});
                break;
            case kViewRooms: {
                Hint("A marker at the centre of every room whose name matches a pattern. Add one with Pick a room.");
                DrawRoomTargetSection("Campaign", "Acts", ui, overlay, pluginDir, currentArea);
                DrawRoomTargetSection("Endgame", "Endgame", ui, overlay, pluginDir, currentArea);
                if (const auto missing = overlay.roomTargets.Missing(RadarData::RoomTargetStore::WildwoodTargets());
                    !missing.empty()
                    && ImGui::Button(("Add the Wildwood room targets (" + std::to_string(missing.size()) + ")").c_str())) {
                    overlay.roomTargets.targets.insert(overlay.roomTargets.targets.end(), missing.begin(), missing.end());
                    SaveRoomTargets(overlay, pluginDir);
                }
                break;
            }
            default: DrawLandmarksHere(db, currentArea, ui, overlay, pluginDir); break;
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    DrawEditTargetModal(ui, db, pluginDir, overlay, currentArea);
    DrawEditRoomModal(ui, overlay, pluginDir, currentArea);
}

inline void DrawSettings(RadarRender::RadarOverlay& overlay, UiState& ui,
                         PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap,
                         const std::filesystem::path& pluginDir) {
    if (ImGui::BeginTabBar("AltRadarTabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
        const auto tab = [](const char* label, auto&& body) {
            if (!ImGui::BeginTabItem(label)) return;
            ImGui::Spacing();
            body();
            ImGui::EndTabItem();
        };
        tab("General", [&] { DrawGeneralTab(overlay.cfg, ui, overlay, ctx, snap); });
        tab("Markers", [&] { DrawDisplayRulesTab(overlay.cfg, overlay.icons, ui, ctx, snap, pluginDir, overlay.targets, overlay); });
        tab("Landmarks", [&] { DrawLandmarksTab(overlay.cfg, overlay.targets, ui, snap, pluginDir, overlay); });
        tab("PathFinder", [&] { DrawPathFinderTab(overlay.cfg, overlay, snap); });
        tab("Mechanics", [&] { DrawMechanicsTab(overlay.cfg, overlay.icons, ctx); });
        tab("Campaign", [&] { DrawCampaignTab(overlay.cfg, overlay, pluginDir); });
        ImGui::EndTabBar();
    }
    DrawRulePicker(ui, ctx, snap, overlay.icons);
    SpotDisplayRuleEdits(ui, overlay.icons);
    SaveDisplayRulesIfDirty(ui, overlay.icons, pluginDir);
}

} // namespace RadarUi
