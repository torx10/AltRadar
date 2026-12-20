#pragma once

// Markers tab: the display rules (top-down, first match wins; the player's own first, the built-in
// ones shown in groups), the picker that seeds a rule from what is around the player, and the
// never-drawn list. Writes config/display_rules.json (debounced)
// and config/targets/ignore.json.

#include "data/RuleGroups.h"
#include "ui/RadarUiCommon.h"

namespace RadarUi {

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
// (100+ rules), wherever the settings change them (Markers, the Expedition marker on Leagues).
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

    std::string buffsCsv = JoinCsv(rule.buffs);
    char buffsBuf[512]{};
    strncpy_s(buffsBuf, buffsCsv.c_str(), sizeof(buffsBuf) - 1);
    ImGui::BeginDisabled(!editable);
    DrawRuleEditorTextLabel("Buffs", kMatchWidth);
    if (ImGui::InputTextWithHint((std::string(idPrefix) + "##buffs").c_str(),
                                 "buff names it has now, comma-separated (blank = any)", buffsBuf, sizeof(buffsBuf)))
        SplitCsv(buffsBuf, rule.buffs);
    ImGui::EndDisabled();

    ImGui::SameLine();
    char stackBuf[128]{};
    strncpy_s(stackBuf, rule.stackBuff.c_str(), sizeof(stackBuf) - 1);
    ImGui::BeginDisabled(!editable);
    DrawRuleEditorTextLabel("Count", kMatchWidth);
    if (ImGui::InputTextWithHint((std::string(idPrefix) + "##stackbuff").c_str(),
                                 "a buff name: its stacks shown after the label", stackBuf, sizeof(stackBuf)))
        rule.stackBuff = stackBuf;
    ImGui::EndDisabled();
    DrawRuleEditorRowGap();

    char statBuf[160]{};
    strncpy_s(statBuf, rule.stat.c_str(), sizeof(statBuf) - 1);
    ImGui::BeginDisabled(!editable);
    DrawRuleEditorTextLabel("Stat", kMatchWidth);
    if (ImGui::InputTextWithHint((std::string(idPrefix) + "##stat").c_str(),
                                 "a stat id: its value shown after the label", statBuf, sizeof(statBuf)))
        rule.stat = statBuf;
    ImGui::EndDisabled();
    if (!rule.stat.empty() && RadarData::StatKeyOf(rule.stat) == 0) {
        ImGui::SameLine();
        ImGui::TextDisabled("not a stat in patch %s", RadarStatData::kPatch);
    }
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
    DrawRuleEditorRowGap();
    DrawRuleEditorTextLabel("When done", kFilterWidth);
    DrawRuleSelect((std::string(idPrefix) + "##WhenDone").c_str(), rule.encounter, {"Dim", "Hide"}, kFilterWidth);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("For a league encounter (Ritual, Breach, Abyss, ...): once the game marks it finished (its\n"
                          "minimap icon turns inactive), Dim shows it greyed with no path and Hide stops drawing it.\n"
                          "any: as before. Finished ones stay finished after a trip to your hideout.");
    ImGui::SameLine();
    ImGui::Checkbox((std::string("Hide when underground") + idPrefix + "##HideUnderground").c_str(), &rule.hideUnderground);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Monsters that burrow are drawn before they come out. Tick this to leave them out while they\n"
                          "are hidden (alive but not targetable). For this rule's monsters only.");
    ImGui::EndGroup();
}

inline bool BeginRuleHeaderTable(const char* id, bool actions) {
    ImGuiTableFlags flags = ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings
                            | ImGuiTableFlags_BordersInnerV;
    if (!ImGui::BeginTable(id, actions ? 6 : 5, flags)) return false;
    ImGui::TableSetupColumn("Expand", ImGuiTableColumnFlags_WidthFixed, 14.f);
    ImGui::TableSetupColumn("Toggle", ImGuiTableColumnFlags_WidthFixed, 28.f);
    ImGui::TableSetupColumn("Marker", ImGuiTableColumnFlags_WidthFixed, 26.f);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.34f);
    ImGui::TableSetupColumn("Summary", ImGuiTableColumnFlags_WidthStretch, 0.66f);
    if (actions) ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthFixed, 104.f);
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
        if (PluginUi::ConfirmPopup("##confirmDelete", "Delete this rule?",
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
                                    bool* useRuneshapeColor = nullptr,
                                    bool* navigable = nullptr) {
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
    if (navigable) {
        ImGui::SameLine();
        ImGui::BeginDisabled(hideValue);
        ImGui::Checkbox("Path to the nearest", navigable);
        ImGui::EndDisabled();
        PluginUi::Tip("The PathFinder leads you to the nearest thing this rule draws (Draw paths on the Paths tab).");
    }

    ImGui::EndGroup();
}

// One rule. The player's own can be moved and deleted; a built-in one keeps its place (the stock
// order is what makes the specific rules win over the general ones) and is switched off instead.
inline void DrawDisplayRuleRow(size_t index, RadarData::IconTables& icons, RuleSection section) {
    auto& rule = icons.displayRules[index];
    const bool own = section == RuleSection::User;
    ImGui::PushID(static_cast<int>(index));
    PushRuleCardStyle();
    bool open = false;
    bool moveUp = false;
    bool moveDown = false;
    bool remove = false;
    const bool canMoveUp = own && FindPrevRuleInSection(icons.displayRules, index, section).has_value();
    const bool canMoveDown = own && FindNextRuleInSection(icons.displayRules, index, section).has_value();
    if (BeginRuleHeaderTable("##customhdr", own)) {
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
        const std::string matches = "Matches: " + DisplayRuleSummary(rule);
        PluginUi::Tip(matches.c_str());
        ImGui::TableSetColumnIndex(4);
        ImGui::AlignTextToFramePadding();
        // Own rules show what they match (the player wrote it); built-in ones what the map says.
        if (own) ImGui::TextDisabled("%s", DisplayRuleSummary(rule).c_str());
        else if (!rule.label.empty() && rule.label != rule.name) ImGui::TextDisabled("\"%s\" on the map", rule.label.c_str());
        if (own) {
            ImGui::TableSetColumnIndex(5);
            ImGui::PushButtonRepeat(true);
            DrawRuleActionButtons(canMoveUp, canMoveDown, true, moveUp, moveDown, remove);
            ImGui::PopButtonRepeat();
        }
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
                                runeshapeEligible, &rule.useRuneshapeColor, &rule.navigable);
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

inline bool RuleMatchesFilter(const RadarData::DisplayRule& rule, std::string_view filter) {
    return filter.empty() || ContainsCaseInsensitiveUi(rule.name, filter) || ContainsCaseInsensitiveUi(rule.label, filter)
           || ContainsCaseInsensitiveUi(DisplayRuleSummary(rule), filter);
}

inline void DrawOwnRules(RadarData::IconTables& icons, std::string_view filter) {
    size_t count = 0;
    for (const auto& r : icons.displayRules)
        if (GetRuleSection(r) == RuleSection::User && !RadarData::IconTables::IsRuneShapeOwnedRule(r)) ++count;
    char header[64];
    std::snprintf(header, sizeof(header), "My rules   %zu###myRules", count);
    if (!ImGui::CollapsingHeader(header, ImGuiTreeNodeFlags_DefaultOpen)) return;
    if (count == 0) {
        PluginUi::Hint("None yet. Start one with Add from game data or Blank rule above. Your rules are checked "
                       "before the built-in ones, so they win.");
        return;
    }
    bool any = false;
    for (size_t i = 0; i < icons.displayRules.size();) {
        const auto& r = icons.displayRules[i];
        if (RadarData::IconTables::IsRuneShapeOwnedRule(r) || GetRuleSection(r) != RuleSection::User
            || !RuleMatchesFilter(r, filter)) {
            ++i;
            continue;
        }
        any = true;
        const size_t before = icons.displayRules.size();
        DrawDisplayRuleRow(i, icons, RuleSection::User);
        if (icons.displayRules.size() < before) continue;
        ++i;
    }
    if (!any) ImGui::TextDisabled("None match the search.");
}

// The built-in rules by what they mark (data/RuleGroups.h), closed until opened; a search opens
// every group with a match and leaves out the rest.
inline void DrawBuiltInRules(RadarData::IconTables& icons, std::string_view filter) {
    using RadarData::RuleGroups::Group;
    constexpr int kGroups = static_cast<int>(Group::Count);
    std::vector<size_t> members[kGroups];
    for (size_t i = 0; i < icons.displayRules.size(); ++i) {
        const auto& r = icons.displayRules[i];
        if (RadarData::IconTables::IsRuneShapeOwnedRule(r) || GetRuleSection(r) == RuleSection::User
            || !RuleMatchesFilter(r, filter))
            continue;
        members[static_cast<int>(RadarData::RuleGroups::Of(r))].push_back(i);
    }
    PluginUi::Heading("", "Built-in rules", "Untick one to stop it, or open it to change its marker. Restore "
                                            "defaults (above) puts them back as they shipped.");
    bool any = false;
    for (int g = 0; g < kGroups; ++g) {
        if (members[g].empty()) continue;
        any = true;
        size_t on = 0;
        for (const size_t i : members[g]) on += icons.displayRules[i].enabled ? 1 : 0;
        char header[96];
        // A separate id while searching, so the search opens groups without changing what stays open.
        std::snprintf(header, sizeof(header), "%s   %zu of %zu on###%s%d", RadarData::RuleGroups::kNames[g], on,
                      members[g].size(), filter.empty() ? "group" : "found", g);
        if (!ImGui::CollapsingHeader(header, filter.empty() ? 0 : ImGuiTreeNodeFlags_DefaultOpen)) continue;
        ImGui::PushID(g);
        if (static_cast<Group>(g) == Group::Hidden) PluginUi::Hint("Ticked ones are left off the map.");
        if (ImGui::SmallButton("All on"))
            for (const size_t i : members[g]) icons.displayRules[i].enabled = true;
        ImGui::SameLine();
        if (ImGui::SmallButton("All off"))
            for (const size_t i : members[g]) icons.displayRules[i].enabled = false;
        PluginUi::Tip("Off: the rule no longer decides, so the next rule that matches does. Switching every rule of\n"
                      "a group off leaves its things undrawn: to keep the markers and drop the text, use Names off.");
        if (static_cast<Group>(g) != Group::Hidden) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Names off"))
                for (const size_t i : members[g]) icons.displayRules[i].label.clear();
            PluginUi::Tip("Keeps the markers (shape, colour, size) and drops their text on the map.");
            ImGui::SameLine();
            if (ImGui::SmallButton("Names on")) {
                const auto defaults = RadarData::IconTables::DefaultDisplayRules();
                for (const size_t i : members[g]) {
                    auto& rule = icons.displayRules[i];
                    const auto it = std::find_if(defaults.begin(), defaults.end(),
                                                 [&](const RadarData::DisplayRule& d) { return d.id == rule.id; });
                    if (it != defaults.end()) rule.label = it->label;
                }
            }
            PluginUi::Tip("Puts the built-in names back on this group's markers.");
        }
        for (const size_t i : members[g]) DrawDisplayRuleRow(i, icons, GetRuleSection(icons.displayRules[i]));
        ImGui::PopID();
    }
    if (!any) ImGui::TextDisabled(filter.empty() ? "No built-in rules. Restore defaults puts them back."
                                                 : "None match the search.");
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

// Markers tab: ground items worth at least an amount, priced by POE2Fixer (render/DropMarkers.h).
inline void DrawValuableDropsCard(RadarData::RadarConfig& cfg, PluginSDK::Context* ctx,
                                  const RadarRender::RadarOverlay& overlay) {
    using namespace PluginUi;
    Card("##mkDrops", ICON_FA_GEM, "Valuable drops",
         "Items on the ground worth at least the amount below, from POE2Fixer's prices (poe2scout, for\n"
         "the league chosen in POE2Fixer's settings). Ten times the amount gets a star. Each item is\n"
         "priced once, by what it is, so any game language works.", [&] {
        const Palette pal = Colors();
        Check("Mark valuable drops", "drops", &cfg.ValuableDrops);
        if (ctx) {
            ImGui::SameLine();
            const PluginSDK::PriceStatus st = ctx->Prices.GetStatus();
            if (st.loaded) {
                char text[48];
                std::snprintf(text, sizeof(text), "Prices: %d items", st.totalItems);
                StatusPill(text, ToU32(pal.Success));
                char rates[96];
                std::snprintf(rates, sizeof(rates), "1 Divine = %.0f Exalted at the moment.",
                              st.exaltedInChaos > 0.f ? st.divineInChaos / st.exaltedInChaos : 0.f);
                Tip(rates);
            } else {
                StatusPill("Prices loading", ToU32(pal.Warning));
                Tip("POE2Fixer loads prices once per session. Until then only uniques are marked.");
            }
        }
        ImGui::BeginDisabled(!cfg.ValuableDrops);
        const LabelColumn col({"Worth at least", "Colours"});
        col.RowNoWidth("Worth at least");
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.f);
        if (ImGui::InputFloat("##dropMin", &cfg.DropMinValue, 0.f, 0.f, "%g")) cfg.DropMinValue = std::clamp(cfg.DropMinValue, 0.f, 100000.f);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.f);
        Combo("##dropUnit", cfg.DropUnit, RadarData::Drops::kUnitNames, 2);
        Check("Every unique, whatever its price", "dropUniques", &cfg.DropAllUniques);
        Check("Names and values on the large map", "dropLabels", &cfg.DropLabels,
              "On the minimap only the starred ones are named.");
        Check("Path to the most valuable", "dropPath", &cfg.DropPath, "Drawn by the PathFinder (Paths tab).");
        col.RowNoWidth("Colours");
        Swatch("##dropColour", cfg.DropColor);
        ImGui::SameLine();
        ImGui::TextUnformatted("Valuable");
        ImGui::SameLine(0.f, ImGui::GetStyle().ItemSpacing.x * 3.f);
        Swatch("##dropUniqueColour", cfg.DropUniqueColor);
        ImGui::SameLine();
        ImGui::TextUnformatted("Unique");
        const auto& marked = overlay.drops.markers;
        if (!marked.empty())
            ImGui::TextDisabled("Here now: %zu marked, best: %s", marked.size(), marked.back().label.c_str());
        ImGui::EndDisabled();
    });
}

// Markers: the display rules (top-down, first match wins) and the entities never drawn.
// Markers > In this area: every kind of thing near you, with whether it is drawn and a path to it.
inline bool InterestingWhenUndrawn(PluginSDK::EntityType type) {
    using ET = PluginSDK::EntityType;
    switch (type) {
    case ET::Monster: case ET::Chest: case ET::NPC: case ET::Shrine: case ET::AreaTransition:
    case ET::OtherImportant: case ET::ExpeditionMarker: case ET::ExpeditionRemnant: case ET::AzmeriWisp:
    case ET::DeliriumSpawner: case ET::Player:
        return true;
    default:
        return false;
    }
}

// Counts with the same filters and rules as the map, so a row says what the map shows. The
// settings get a snapshot without entities, so this takes its own, at most twice a second.
inline void CountHere(UiState& ui, PluginSDK::Context* ctx, const PluginSDK::Snapshot& light,
                      RadarRender::RadarOverlay& overlay) {
    const auto now = std::chrono::steady_clock::now();
    if (ui.hereAt != std::chrono::steady_clock::time_point{} && now - ui.hereAt < std::chrono::milliseconds(500)) return;
    ui.hereAt = now;
    ui.hereRows.clear();
    if (!ctx || !light.IsAttached || light.State != PluginSDK::GameState::InGame) return;
    const PluginSDK::Snapshot snap = ctx->Game.GetSnapshot();
    const auto& cfg = overlay.cfg;
    auto& modCache = overlay.cache.entities.modCache;
    const RadarRender::MonsterModsLookup mods = [&](const PluginSDK::Entity& e) -> const std::vector<PluginSDK::MonsterMod>& {
        auto& cached = modCache[e.Address];
        if (cached.readAt == std::chrono::steady_clock::time_point{} || now - cached.readAt >= std::chrono::seconds(1)) {
            cached.mods = ctx->Components.EnumerateMonsterMods(e.Components.OMP);
            cached.readAt = now;
        }
        return cached.mods;
    };
    std::unordered_map<std::string, size_t> rowOf;
    for (const auto& e : snap.Entities) {
        if (!e.IsValid || RadarRender::EntityDrawCache::IsSelfEntity(e, snap)) continue;
        if (!RadarRender::EntityDrawCache::ShouldListEntity(e, cfg)) continue;
        const std::string path = RadarData::NarrowPath(e.Path);
        if (path.empty() || overlay.targets.ignorePatterns.MatchesAny(path)) continue;
        const auto marker = RadarRender::ClassifyEntity(ctx, e, path, overlay.icons, cfg, &mods);
        const bool drawn = marker.matched && !marker.hidden && marker.style.size > 0.f
                           && marker.style.shape != RadarData::MarkerShape::None;
        if (!drawn && !InterestingWhenUndrawn(e.EntityType)) continue;
        RadarData::DisplayRule seed = SeedRuleFromEntity(e);
        const size_t ruleIndex = marker.matched ? marker.matchedRuleIndex : SIZE_MAX;
        const std::string key = path + '|' + seed.rarity + '|' + std::to_string(ruleIndex);
        auto [it, fresh] = rowOf.try_emplace(key, ui.hereRows.size());
        if (fresh) {
            HereRow row;
            row.path = path;
            row.name = RadarData::AreaCensus::PrettyEntityName(path);
            if (!seed.rarity.empty() && seed.rarity != "Normal" && seed.categories == std::vector<std::string>{"Monster"})
                row.name += " (" + seed.rarity + ")";
            row.ruleIndex = ruleIndex < overlay.icons.displayRules.size() ? ruleIndex : SIZE_MAX;
            row.drawn = drawn;
            row.group = static_cast<int>(RadarData::RuleGroups::Of(
                row.ruleIndex != SIZE_MAX ? overlay.icons.displayRules[row.ruleIndex] : seed));
            row.seed = std::move(seed);
            ui.hereRows.push_back(std::move(row));
        }
        ++ui.hereRows[it->second].count;
    }
    std::stable_sort(ui.hereRows.begin(), ui.hereRows.end(), [](const HereRow& a, const HereRow& b) {
        if (a.group != b.group) return a.group < b.group;
        if (a.drawn != b.drawn) return a.drawn;
        if (a.count != b.count) return a.count > b.count;
        return a.name < b.name;
    });
}

inline void DrawHereCard(UiState& ui, RadarData::IconTables& icons, PluginSDK::Context* ctx,
                         const PluginSDK::Snapshot& snap, RadarRender::RadarOverlay& overlay) {
    using namespace PluginUi;
    Card("##mkHere", ICON_FA_LOCATION_CROSSHAIRS, "In this area",
         "Every kind of monster, chest and object near you, as the map treats it now.\n"
         "Show and Path write a rule for that kind under My rules, so they apply in every area;\n"
         "the reset button takes that rule away again. Path needs Draw paths (Paths tab).", [&] {
        CountHere(ui, ctx, snap, overlay);
        if (ui.hereRows.empty()) {
            Hint("Nothing near you yet. Stand in an area with the game running.");
            return;
        }
        auto& rules = icons.displayRules;
        const float rowH = ImGui::GetFrameHeightWithSpacing();
        int groups = 0;
        for (size_t i = 0; i < ui.hereRows.size(); ++i)
            groups += i == 0 || ui.hereRows[i].group != ui.hereRows[i - 1].group;
        const float wanted = rowH * static_cast<float>(ui.hereRows.size() + groups * 2);
        const bool scroll = wanted > rowH * 16.f;
        if (scroll) ImGui::BeginChild("##hereList", ImVec2(0.f, rowH * 16.f));
        bool changed = false;
        const Palette pal = Colors();
        for (size_t start = 0; start < ui.hereRows.size();) {
            const int group = ui.hereRows[start].group;
            size_t end = start;
            int things = 0;
            while (end < ui.hereRows.size() && ui.hereRows[end].group == group) things += ui.hereRows[end++].count;
            char header[96];
            std::snprintf(header, sizeof(header), "%s   %d here###hereGroup%d",
                          RadarData::RuleGroups::kNames[group], things, group);
            const bool open = ImGui::CollapsingHeader(header, group == static_cast<int>(RadarData::RuleGroups::Group::Hidden)
                                                                  ? 0 : ImGuiTreeNodeFlags_DefaultOpen);
            if (open && ImGui::BeginTable("##here", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
                const float cell = ImGui::GetFrameHeight();
                ImGui::TableSetupColumn("##look", ImGuiTableColumnFlags_WidthFixed, 18.f);
                ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.f);
                ImGui::TableSetupColumn("Count", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("Count").x);
                ImGui::TableSetupColumn("Show", ImGuiTableColumnFlags_WidthFixed, std::max(cell, ImGui::CalcTextSize("Show").x));
                ImGui::TableSetupColumn("Path", ImGuiTableColumnFlags_WidthFixed, std::max(cell, ImGui::CalcTextSize("Path").x));
                ImGui::TableSetupColumn("Decided by", ImGuiTableColumnFlags_WidthStretch, 0.8f);
                ImGui::TableHeadersRow();
                for (size_t i = start; i < end; ++i) {
                    const HereRow& row = ui.hereRows[i];
                    const RadarData::DisplayRule* rule = row.ruleIndex < rules.size() && !changed ? &rules[row.ruleIndex] : nullptr;
                    const bool own = rule && RadarData::AreaCensus::FindOwnRule(rules, row.path, row.seed) == row.ruleIndex;
                    ImGui::PushID(static_cast<int>(i));
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    if (row.drawn && rule) DrawRuleMarkerPreview(rule->markerShape, rule->markerColor, 5.f);
                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    if (row.drawn) ImGui::TextUnformatted(row.name.c_str());
                    else ImGui::TextDisabled("%s", row.name.c_str());
                    Tip(row.path.c_str());
                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    ImGui::Text("%d", row.count);
                    ImGui::TableNextColumn();
                    bool show = row.drawn;
                    ImGui::BeginDisabled(changed);
                    if (ImGui::Checkbox("##show", &show))
                        changed = RadarData::AreaCensus::SetShown(rules, row.path, row.seed, rule, show, UserRuleInsertIndex(rules));
                    Tip(show ? "Drawn. Untick to leave this kind off the map everywhere."
                             : "Not drawn. Tick to draw this kind everywhere.");
                    ImGui::TableNextColumn();
                    bool path = row.drawn && rule && rule->navigable;
                    if (ImGui::Checkbox("##path", &path))
                        changed = RadarData::AreaCensus::SetPath(rules, row.path, row.seed, rule, path, UserRuleInsertIndex(rules));
                    Tip("A path to the nearest one of this kind.");
                    ImGui::EndDisabled();
                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    if (own) {
                        ImGui::TextColored(pal.Accent, "Your rule");
                        ImGui::SameLine();
                        if (SubtleButton(ICON_FA_ROTATE_LEFT "##reset") && !changed)
                            changed = RadarData::AreaCensus::Reset(rules, row.path, row.seed);
                        Tip("Take your rule for this kind away; the other rules decide again.");
                    } else if (rule) {
                        ImGui::TextDisabled("%s", rule->name.empty() ? "a rule" : rule->name.c_str());
                    } else {
                        ImGui::TextDisabled("no rule");
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            start = end;
        }
        if (scroll) ImGui::EndChild();
        if (changed) {
            RadarData::DisplayRulesStore::EnsureStableIds(rules);
            MarkDisplayRulesDirty(ui);
            ui.hereAt = {};
        }
    });
}

inline void DrawDisplayRulesTab(RadarData::RadarConfig& cfg, RadarData::IconTables& icons,
                                UiState& ui, PluginSDK::Context* ctx,
                                const PluginSDK::Snapshot& snap,
                                const std::filesystem::path& pluginDir,
                                RadarData::TargetDatabase& db, RadarRender::RadarOverlay& overlay) {
    using namespace PluginUi;
    RadarData::DisplayRulesStore::EnsureStableIds(icons.displayRules);
    Card("##mkTop", ICON_FA_TAGS, "Markers",
         "How each monster, chest and object is drawn. Your rules are checked first, then the built-in\n"
         "ones; the first rule that matches decides. A rule can match category, path, monster mods, buffs,\n"
         "rarity, reaction, life, chest state, subtype, state and minimap icon.", [&] {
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

    DrawHereCard(ui, icons, ctx, snap, overlay);
    DrawValuableDropsCard(cfg, ctx, overlay);

    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##ruleSearch", ICON_FA_MAGNIFYING_GLASS "  Find a rule: strongbox, wisp, rare, a game path...",
                             ui.ruleSearch, IM_ARRAYSIZE(ui.ruleSearch));
    const std::string_view filter = ui.ruleSearch;
    // At least most of a screen tall: with the cards above filling the window, "the rest of it" was a
    // sliver with nothing below it to scroll to. Taller than what is left, the page scrolls to it.
    const float listHeight = std::max(ImGui::GetContentRegionAvail().y, std::max(320.f, ImGui::GetIO().DisplaySize.y * 0.6f));
    ImGui::BeginChild("##ruleScroll", ImVec2(0, listHeight), false, ImGuiWindowFlags_AlwaysVerticalScrollbar);
    DrawOwnRules(icons, filter);
    DrawBuiltInRules(icons, filter);
    ImGui::Spacing();
    if (ImGui::CollapsingHeader("Never drawn")) DrawIgnoreSection(db, ui, pluginDir, overlay);
    ImGui::EndChild();
    RadarData::DisplayRulesStore::EnsureStableIds(icons.displayRules);
}

} // namespace RadarUi
