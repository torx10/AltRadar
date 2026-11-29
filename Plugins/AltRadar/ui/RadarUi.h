#pragma once

#include "data/RadarConfig.h"
#include "data/AltRadarVersion.h"
#include "data/DisplayRulesStore.h"
#include "data/IconTables.h"
#include "data/TargetDatabase.h"
#include "data/TextUtil.h"
#include "GameUiDiscovery.h"
#include "render/EntityMarkers.h"
#include "render/RadarOverlay.h"

#include <imgui.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <unordered_set>

namespace RadarUi {

enum class DebugTab : int {
    Performance = 0,
    UiDiscovery,
    UiBlocker,
    DrawDebug,
};

struct UiState {
    bool        shapePickerOpen = false;
    std::string shapePickerTarget;
    std::unordered_map<std::string, RadarData::IconDef>* shapePickerMap = nullptr;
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
    bool        displayRulesDirty = false;
    char        landmarkSearch[128]{};
    DebugTab    selectedDebugTab = DebugTab::Performance;
    UiDiscoveryState uiDiscovery;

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

inline void DrawShapePicker(UiState& ui) {
    if (!ui.shapePickerOpen || !ui.shapePickerMap) return;
    auto it = ui.shapePickerMap->find(ui.shapePickerTarget);
    if (it == ui.shapePickerMap->end()) {
        ui.shapePickerOpen = false;
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(560, 360), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Marker Picker", &ui.shapePickerOpen)) {
        ImGui::End();
        return;
    }

    ImGui::TextUnformatted(ui.shapePickerTarget.c_str());
    ImGui::Separator();

    const int cols = 6;
    constexpr int kShapeCount = static_cast<int>(sizeof(kMarkerShapes) / sizeof(kMarkerShapes[0]));
    for (int i = 0; i < kShapeCount; ++i) {
        const auto shape = kMarkerShapes[i];
        ImGui::PushID(i);
        if (i % cols != 0) ImGui::SameLine();

        const bool selected = it->second.markerShape == shape;
        if (ImGui::InvisibleButton("##shapeCell", ImVec2(84.f, 58.f))) {
            it->second.markerShape = shape;
            ui.shapePickerOpen = false;
        }
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(min, max, IM_COL32(22, 26, 34, 255), 4.f);
        dl->AddRect(min, max,
                    selected ? IM_COL32(90, 155, 235, 255)
                             : (ImGui::IsItemHovered() ? IM_COL32(72, 120, 196, 255)
                                                       : IM_COL32(64, 70, 82, 255)),
                    4.f, 0, selected ? 2.f : 1.f);
        const ImVec2 center((min.x + max.x) * 0.5f, min.y + 18.f);
        RadarRender::DrawEntityMarker(dl, shape, center.x, center.y, 7.f,
                                      IM_COL32(115, 220, 255, 255));
        const char* label = RadarData::MarkerShapeName(shape);
        const ImVec2 textSize = ImGui::CalcTextSize(label);
        dl->AddText(ImVec2(center.x - textSize.x * 0.5f, min.y + 36.f),
                    IM_COL32(232, 236, 242, 255), label);
        ImGui::PopID();
    }

    ImGui::End();
}

inline const char* BoolText(bool value) {
    return value ? "yes" : "no";
}

inline void DrawUiBlockerRectCell(bool hasRect, float x, float y, float w, float h) {
    if (!hasRect) {
        ImGui::TextUnformatted("(none)");
        return;
    }
    ImGui::Text("[%.0f, %.0f] %.0fx%.0f", x, y, w, h);
}

inline void DrawUiBlockerRuleTable(const char* id,
                                   const std::vector<RadarUi::UiBlockerDetector::RuleDebugState>& rows,
                                   float height = 240.f) {
    if (!ImGui::BeginTable(id, 18,
                           ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg
                               | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY
                               | ImGuiTableFlags_SizingFixedFit,
                           ImVec2(0.f, height)))
        return;

    ImGui::TableSetupColumn("Rule");
    ImGui::TableSetupColumn("Enabled");
    ImGui::TableSetupColumn("Root");
    ImGui::TableSetupColumn("Path");
    ImGui::TableSetupColumn("Type");
    ImGui::TableSetupColumn("Shape Gate");
    ImGui::TableSetupColumn("Matched");
    ImGui::TableSetupColumn("Rejected Reason", ImGuiTableColumnFlags_WidthStretch, 1.2f);
    ImGui::TableSetupColumn("Node Exists");
    ImGui::TableSetupColumn("Valid");
    ImGui::TableSetupColumn("LocalVisible");
    ImGui::TableSetupColumn("UiIsVisible");
    ImGui::TableSetupColumn("HasRect");
    ImGui::TableSetupColumn("Rect");
    ImGui::TableSetupColumn("Overlap");
    ImGui::TableSetupColumn("Area");
    ImGui::TableSetupColumn("ChildCount");
    ImGui::TableSetupColumn("ElementType");
    ImGui::TableHeadersRow();

    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        ImGui::TableNextRow();
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableNextColumn(); ImGui::TextUnformatted(row.ruleName.c_str());
        ImGui::TableNextColumn(); ImGui::TextUnformatted(BoolText(row.enabled));
        ImGui::TableNextColumn(); ImGui::TextUnformatted(row.rootName.c_str());
        ImGui::TableNextColumn(); ImGui::TextUnformatted(row.path.c_str());
        ImGui::TableNextColumn(); ImGui::TextUnformatted(row.blockerType.c_str());
        ImGui::TableNextColumn(); ImGui::TextUnformatted(row.expectedShapeGate.c_str());
        ImGui::TableNextColumn(); ImGui::TextUnformatted(BoolText(row.matched));
        ImGui::TableNextColumn(); ImGui::TextUnformatted(row.rejectedReason.c_str());
        ImGui::TableNextColumn(); ImGui::TextUnformatted(BoolText(row.node.exists));
        ImGui::TableNextColumn(); ImGui::TextUnformatted(BoolText(row.node.valid));
        ImGui::TableNextColumn(); ImGui::TextUnformatted(BoolText(row.node.localVisible));
        ImGui::TableNextColumn(); ImGui::TextUnformatted(BoolText(row.node.uiVisible));
        ImGui::TableNextColumn(); ImGui::TextUnformatted(BoolText(row.node.hasRect));
        ImGui::TableNextColumn(); DrawUiBlockerRectCell(row.node.hasRect, row.node.rectX, row.node.rectY,
                                                        row.node.rectW, row.node.rectH);
        ImGui::TableNextColumn(); DrawUiBlockerRectCell(row.hasOverlap, row.overlapX, row.overlapY,
                                                        row.overlapW, row.overlapH);
        ImGui::TableNextColumn(); ImGui::Text("%.0f", row.overlapArea);
        ImGui::TableNextColumn(); ImGui::Text("%d", row.node.childCount);
        ImGui::TableNextColumn(); ImGui::Text("0x%04X", row.node.elementType);
        ImGui::PopID();
    }

    ImGui::EndTable();
}

inline void DrawUiBlockerContextTable(const char* id,
                                      const std::vector<RadarUi::UiBlockerDetector::RuleDebugState>& rows,
                                      float height = 140.f) {
    if (!ImGui::BeginTable(id, 11,
                           ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg
                               | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY
                               | ImGuiTableFlags_SizingFixedFit,
                           ImVec2(0.f, height)))
        return;

    ImGui::TableSetupColumn("Root");
    ImGui::TableSetupColumn("Path");
    ImGui::TableSetupColumn("Reason", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("Exists");
    ImGui::TableSetupColumn("Valid");
    ImGui::TableSetupColumn("LocalVisible");
    ImGui::TableSetupColumn("UiIsVisible");
    ImGui::TableSetupColumn("HasRect");
    ImGui::TableSetupColumn("Rect");
    ImGui::TableSetupColumn("Overlap");
    ImGui::TableSetupColumn("Area");
    ImGui::TableHeadersRow();

    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        ImGui::TableNextRow();
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableNextColumn(); ImGui::TextUnformatted(row.rootName.c_str());
        ImGui::TableNextColumn(); ImGui::TextUnformatted(row.path.c_str());
        ImGui::TableNextColumn(); ImGui::TextUnformatted(row.rejectedReason.c_str());
        ImGui::TableNextColumn(); ImGui::TextUnformatted(BoolText(row.node.exists));
        ImGui::TableNextColumn(); ImGui::TextUnformatted(BoolText(row.node.valid));
        ImGui::TableNextColumn(); ImGui::TextUnformatted(BoolText(row.node.localVisible));
        ImGui::TableNextColumn(); ImGui::TextUnformatted(BoolText(row.node.uiVisible));
        ImGui::TableNextColumn(); ImGui::TextUnformatted(BoolText(row.node.hasRect));
        ImGui::TableNextColumn(); DrawUiBlockerRectCell(row.node.hasRect, row.node.rectX, row.node.rectY,
                                                        row.node.rectW, row.node.rectH);
        ImGui::TableNextColumn(); DrawUiBlockerRectCell(row.hasOverlap, row.overlapX, row.overlapY,
                                                        row.overlapW, row.overlapH);
        ImGui::TableNextColumn(); ImGui::Text("%.0f", row.overlapArea);
        ImGui::PopID();
    }

    ImGui::EndTable();
}

inline void DrawGeneralTab(RadarData::RadarConfig& cfg, UiState& ui,
                           const RadarRender::RadarOverlay& overlay,
                           PluginSDK::Context* ctx,
                           const PluginSDK::Snapshot& snap) {
    auto drawTerrainRenderStyleCombo = [&](const char* label) {
        const char* preview = RadarData::TerrainRenderStyleName(cfg.TerrainStyle);
        ImGui::SetNextItemWidth(240.f);
        if (!ImGui::BeginCombo(label, preview, ImGuiComboFlags_HeightLargest)) return;

        const auto drawOption = [&](RadarData::TerrainRenderStyle style) {
            const bool selected = cfg.TerrainStyle == style;
            if (ImGui::Selectable(RadarData::TerrainRenderStyleName(style), selected))
                cfg.TerrainStyle = style;
            if (selected) ImGui::SetItemDefaultFocus();
        };

        drawOption(RadarData::TerrainRenderStyle::Texture);
        drawOption(RadarData::TerrainRenderStyle::DotMatrix);
        drawOption(RadarData::TerrainRenderStyle::TextureAndDotMatrix);
        ImGui::EndCombo();
    };
    auto drawBoundaryQualityCombo = [&](const char* label) {
        const char* preview = RadarData::TerrainBoundaryQualityModeName(cfg.BoundaryQuality);
        ImGui::SetNextItemWidth(240.f);
        if (!ImGui::BeginCombo(label, preview, ImGuiComboFlags_HeightLargest)) return;
        for (int i = 0; i <= static_cast<int>(RadarData::TerrainBoundaryQualityMode::Unlimited); ++i) {
            const auto mode = static_cast<RadarData::TerrainBoundaryQualityMode>(i);
            const bool selected = cfg.BoundaryQuality == mode;
            if (ImGui::Selectable(RadarData::TerrainBoundaryQualityModeName(mode), selected))
                cfg.BoundaryQuality = mode;
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    };
    auto drawBoundaryRenderModeCombo = [&](const char* label) {
        const char* preview = RadarData::TerrainBoundaryRenderModeName(cfg.BoundaryRenderMode);
        ImGui::SetNextItemWidth(240.f);
        if (!ImGui::BeginCombo(label, preview, ImGuiComboFlags_HeightLargest)) return;
        for (int i = 0; i <= static_cast<int>(RadarData::TerrainBoundaryRenderMode::Off); ++i) {
            const auto mode = static_cast<RadarData::TerrainBoundaryRenderMode>(i);
            const bool selected = cfg.BoundaryRenderMode == mode;
            if (ImGui::Selectable(RadarData::TerrainBoundaryRenderModeName(mode), selected))
                cfg.BoundaryRenderMode = mode;
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    };
    auto drawDotRenderModeCombo = [&](const char* label) {
        const char* preview = RadarData::DotMatrixRenderModeName(cfg.DotRenderMode);
        ImGui::SetNextItemWidth(240.f);
        if (!ImGui::BeginCombo(label, preview, ImGuiComboFlags_HeightLargest)) return;
        for (int i = 0; i <= static_cast<int>(RadarData::DotMatrixRenderMode::VectorDotsDebug); ++i) {
            const auto mode = static_cast<RadarData::DotMatrixRenderMode>(i);
            const bool selected = cfg.DotRenderMode == mode;
            if (ImGui::Selectable(RadarData::DotMatrixRenderModeName(mode), selected))
                cfg.DotRenderMode = mode;
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    };
    auto drawBoundaryScopeCombo = [&](const char* label) {
        const char* preview = RadarData::TerrainBoundaryScopeModeName(cfg.BoundaryScope);
        ImGui::SetNextItemWidth(240.f);
        if (!ImGui::BeginCombo(label, preview, ImGuiComboFlags_HeightLargest)) return;
        for (int i = 0; i <= static_cast<int>(RadarData::TerrainBoundaryScopeMode::NearPlayerOnly); ++i) {
            const auto mode = static_cast<RadarData::TerrainBoundaryScopeMode>(i);
            const bool selected = cfg.BoundaryScope == mode;
            if (ImGui::Selectable(RadarData::TerrainBoundaryScopeModeName(mode), selected))
                cfg.BoundaryScope = mode;
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    };
    bool en = cfg.OverlayEnabled;
    ImGui::TextDisabled("%s", AltRadar::kVersionLabel);
    if (ImGui::Checkbox("Enable Alt Radar Overlay", &en)) cfg.OverlayEnabled = en;
    ImGui::Separator();

    if (ImGui::CollapsingHeader("Terrain Overlay", ImGuiTreeNodeFlags_DefaultOpen)) {
        const bool usesTexture = cfg.TerrainStyle == RadarData::TerrainRenderStyle::Texture
                                 || cfg.TerrainStyle == RadarData::TerrainRenderStyle::TextureAndDotMatrix;
        const bool usesDot = cfg.TerrainStyle == RadarData::TerrainRenderStyle::DotMatrix
                             || cfg.TerrainStyle == RadarData::TerrainRenderStyle::TextureAndDotMatrix;
        const auto effectiveDotMode = RadarData::EffectiveDotMatrixRenderMode(cfg.EnableDrawDebug,
                                                                              cfg.DotRenderMode);
        const bool supportsBoundaryEdges = usesTexture
                                           || (cfg.TerrainStyle == RadarData::TerrainRenderStyle::DotMatrix
                                               && effectiveDotMode == RadarData::DotMatrixRenderMode::CachedTexture);
        ImGui::Indent(12.f);
        ImGui::Checkbox("Enable Terrain Overlay", &cfg.DrawWalkableMap);
        ImGui::BeginDisabled(!cfg.DrawWalkableMap);
        drawTerrainRenderStyleCombo("Terrain Render Style");
        if (usesTexture) {
            ImGui::SetNextItemWidth(240.f);
            ImGui::ColorEdit4("Texture Interior Fill", &cfg.TextureInteriorColor.x,
                              ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar);
        }
        if (usesDot) {
            ImGui::SetNextItemWidth(240.f);
            ImGui::ColorEdit4("Dot Matrix Fill", &cfg.DotMatrixFillColor.x,
                              ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Dot Cell Step");
            ImGui::SameLine(160.f);
            ImGui::SetNextItemWidth(140.f);
            ImGui::SliderInt("##DotCellStep", &cfg.DotCellStep, 1, 16, "%d");
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Dot Size");
            ImGui::SameLine(160.f);
            ImGui::SetNextItemWidth(140.f);
            ImGui::SliderFloat("##DotSize", &cfg.DotSize, 0.5f, 6.0f, "%.1f");
        }
        if (supportsBoundaryEdges) {
            ImGui::Spacing();
            ImGui::SeparatorText("Boundary / Wall Edge");
            cfg.WalkableMapBorderThickness = RadarData::SanitizeBoundaryEdgeThickness(
                cfg.WalkableMapBorderThickness);
            ImGui::Checkbox("Show Boundary / Wall Edges", &cfg.ShowBoundaryEdges);
            ImGui::BeginDisabled(!cfg.ShowBoundaryEdges);
            ImGui::SetNextItemWidth(240.f);
            ImGui::ColorEdit4("Boundary Edge Colour", &cfg.TextureWallEdgeColor.x,
                              ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Edge Thickness");
            ImGui::SameLine(160.f);
            ImGui::SetNextItemWidth(140.f);
            ImGui::SliderInt("##EdgeThickness", &cfg.WalkableMapBorderThickness, 1, 3, "%d");
            ImGui::EndDisabled();
        }
        ImGui::EndDisabled();
        ImGui::Unindent(12.f);
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::CollapsingHeader("Minimap Overlay", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Indent(12.f);
        ImGui::Checkbox("Enemies", &cfg.DrawMiniMapEntities);
        ImGui::Unindent(12.f);
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::CollapsingHeader("Display Conditions", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Indent(12.f);
        ImGui::Checkbox("Hide in Towns/Hideouts", &cfg.DrawWhenNotInHideoutOrTown);
        ImGui::Checkbox("Hide on Pause", &cfg.DrawWhenNotPaused);
        ImGui::Checkbox("Hide when alt-tabbed", &cfg.HideWhenNotForeground);
        ImGui::Checkbox("Enable UI Blocker Detection", &cfg.EnableUiBlockerDetection);
        ImGui::Checkbox("Scale wisps by deposit size", &cfg.ScaleWispsBySize);
        ImGui::Checkbox("Find far wisp deposits", &cfg.ScanFarWisps);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("In the Wildwood and Flotsam (or once you meet a deposit), also read sleeping\n"
                              "entities so every deposit of the area shows. Costly: the game then reports\n"
                              "every sleeping entity of the map, so leave it off if frames get slow.");
        ImGui::Checkbox("Wisp counter", &cfg.ShowWispCounter);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Azmeri wisp deposits: large 100%%, medium 85%%, small 70%%.");
        ImGui::Unindent(12.f);
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::CollapsingHeader("Player Names", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Indent(12.f);
        ImGui::Checkbox("Draw player names", &cfg.ShowPlayerNames);
        ImGui::BeginDisabled(!cfg.ShowPlayerNames);
        ImGui::SetNextItemWidth(180.f);
        ImGui::Combo("Show", &cfg.PlayerNameStyle, "Character name\0\"Player\"\0");
        ImGui::SetNextItemWidth(180.f);
        ImGui::SliderFloat("Text size", &cfg.PlayerNameTextScale, 0.5f, 3.f, "%.1fx");
        ImGui::Checkbox("Include yourself", &cfg.PlayerNameIncludeSelf);
        ImGui::EndDisabled();
        ImGui::Unindent(12.f);
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::CollapsingHeader("Performance / Entity Limits", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Indent(12.f);
        ImGui::Checkbox("Hide Distant Entities (network bubble)", &cfg.HideOutsideNetworkBubble);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Max entities drawn");
        ImGui::SameLine(160.f);
        ImGui::SetNextItemWidth(160.f);
        ImGui::SliderInt("##MaxEntitiesDrawn", &cfg.MaxEntitiesDrawn, 64, 2048, "%d");
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Entity update every");
        ImGui::SameLine(160.f);
        ImGui::SetNextItemWidth(160.f);
        ImGui::SliderInt("##EntityUpdateIntervalMs", &cfg.EntityUpdateIntervalMs, 0, 250, "%d ms");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("How often monster/chest markers are refreshed. Higher is cheaper; POE2Fixer\n"
                              "disables a plugin whose frame time stays over 50 ms. 33 ms = 30 times a second.");
        ImGui::Unindent(12.f);
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::CollapsingHeader("Reset / Maintenance", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Indent(12.f);
        if (ImGui::Button("Reset General Settings", ImVec2(180.f, 0.f))) {
            ui.requestResetSettings = true;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Restore Alt Radar settings to their built-in defaults.\nDoes not change display rules or custom landmarks.");
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset Custom Landmarks", ImVec2(190.f, 0.f))) {
            ui.requestResetCustomLandmarks = true;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Delete custom map-picked landmarks saved in user.json.\nBundled curated landmarks and display rules stay unchanged.");
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset Landmark Overrides", ImVec2(210.f, 0.f))) {
            ui.requestResetLandmarkOverrides = true;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Delete bundled landmark changes saved in overrides.json.\nCustom user landmarks stay unchanged.");
        }
        ImGui::Unindent(12.f);
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::CollapsingHeader("Debug", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Indent(12.f);
        ImGui::Checkbox("Enable Debug Tools", &cfg.EnableDebugTools);
        if (cfg.EnableDebugTools) {
            if (ImGui::BeginTabBar("DebugTabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
                if (ImGui::BeginTabItem("Performance##DebugTabPerformance")) {
                    ui.selectedDebugTab = DebugTab::Performance;
                    ImGui::Checkbox("Enable Performance Debug", &cfg.EnablePerformanceDebug);
                    if (cfg.EnablePerformanceDebug) {
                        ImGui::Indent(12.f);
                        ImGui::Checkbox("Show performance timing debug panel", &cfg.ShowPerfTimingPanel);
                        if (cfg.ShowPerfTimingPanel) {
                            ImGui::Indent(12.f);
                            ImGui::Checkbox("Enable perf timing capture", &cfg.EnablePerfTimingCapture);
                            ImGui::Checkbox("Freeze timing display", &const_cast<RadarPerf::OverlayPerfTiming&>(overlay.perf).freezeDisplay);
                            if (ImGui::Button("Reset Timing Samples", ImVec2(150.f, 0.f)))
                                const_cast<RadarPerf::OverlayPerfTiming&>(overlay.perf).Reset();
                            if (ImGui::Button("Copy Last Frame Timings", ImVec2(150.f, 0.f))) {
                                const std::string report = overlay.perf.BuildLastFrameReport();
                                ImGui::SetClipboardText(report.c_str());
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Copy Rolling Timing Summary", ImVec2(170.f, 0.f))) {
                                const std::string report = overlay.perf.BuildRollingSummary();
                                ImGui::SetClipboardText(report.c_str());
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Copy Full Perf Report", ImVec2(150.f, 0.f))) {
                                const std::string report = overlay.perf.BuildFullReport(snap);
                                ImGui::SetClipboardText(report.c_str());
                            }
                            ImGui::Text("Samples: %zu",
                                        overlay.perf.Stats(RadarPerf::OverlayPerfTiming::Section::DrawUiTotal).sampleCount);
                            ImGui::Text("DrawUI total: last %.2f ms avg %.2f ms max %.2f ms",
                                        overlay.perf.Stats(RadarPerf::OverlayPerfTiming::Section::DrawUiTotal).lastMs,
                                        overlay.perf.Stats(RadarPerf::OverlayPerfTiming::Section::DrawUiTotal).avgMs,
                                        overlay.perf.Stats(RadarPerf::OverlayPerfTiming::Section::DrawUiTotal).maxMs);
                            for (size_t i = 1; i < RadarPerf::OverlayPerfTiming::kSectionCount; ++i) {
                                const auto section = static_cast<RadarPerf::OverlayPerfTiming::Section>(i);
                                const auto& stats = overlay.perf.Stats(section);
                                ImGui::Text("%s: last %.2f ms avg %.2f ms max %.2f ms samples %zu ran %s",
                                            RadarPerf::OverlayPerfTiming::Name(section), stats.lastMs,
                                            stats.avgMs, stats.maxMs, stats.sampleCount,
                                            stats.ranThisFrame ? "yes" : "no");
                            }
                            ImGui::Unindent(12.f);
                        }
                        ImGui::Unindent(12.f);
                    }
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("UI Discovery##DebugTabUiDiscovery")) {
                    ui.selectedDebugTab = DebugTab::UiDiscovery;
                    ImGui::Checkbox("Enable UI Discovery Debug", &cfg.EnableUiDiscoveryDebug);
                    if (cfg.EnableUiDiscoveryDebug) {
                        ImGui::Indent(12.f);
                        ImGui::Checkbox("Enable UI Discovery tools", &cfg.EnableUiDiscoveryTools);
                        if (cfg.EnableUiDiscoveryTools) {
                            ImGui::Indent(12.f);
                            ImGui::Checkbox("Auto refresh", &cfg.EnableUiDiscoveryAutoRefresh);
                            DrawUiDiscoverySection(ui.uiDiscovery, ctx, cfg.EnableUiDiscoveryAutoRefresh);
                            ImGui::Checkbox("Enable pinned UI candidate watch/resolve", &cfg.EnablePinnedUiWatch);
                            if (cfg.EnablePinnedUiWatch) {
                                ImGui::Indent(12.f);
                                ImGui::Text("Pinned candidates: %zu", ui.uiDiscovery.pins.size());
                                ImGui::Text("Pinned baseline results: %zu", ui.uiDiscovery.pinnedBaseline.size());
                                ImGui::Text("Pinned current results: %zu", ui.uiDiscovery.pinnedCurrent.size());
                                ImGui::Text("Show pinned compare: %s",
                                            ui.uiDiscovery.showPinnedCompare ? "yes" : "no");
                                DrawPinnedCandidatesSection(ui.uiDiscovery, ctx);
                                ImGui::Unindent(12.f);
                            } else {
                                ui.uiDiscovery.showPinnedCompare = false;
                            }
                            ImGui::Unindent(12.f);
                        } else {
                            ui.uiDiscovery.autoRefresh = false;
                            ui.uiDiscovery.showPinnedCompare = false;
                        }
                        ImGui::Unindent(12.f);
                    } else {
                        ui.uiDiscovery.autoRefresh = false;
                        ui.uiDiscovery.showPinnedCompare = false;
                    }
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("UI Blocker##DebugTabUiBlocker")) {
                    ui.selectedDebugTab = DebugTab::UiBlocker;
                    ImGui::Checkbox("Enable UI Blocker Debug", &cfg.EnableUiBlockerDebug);
                    if (cfg.EnableUiBlockerDebug) {
                        ImGui::Indent(12.f);
                        ImGui::Checkbox("Enable UI blocker debug details", &cfg.ShowUiBlockerDebugDetails);
                        if (cfg.ShowUiBlockerDebugDetails) {
                            ImGui::Indent(12.f);
                            ImGui::Text("UI blocker enabled: %s",
                                        overlay.uiBlocker.enabled ? "yes" : "no");
                            ImGui::Text("UI blocker active: %s",
                                        overlay.uiBlocker.active ? "yes" : "no");
                            ImGui::Text("Blocker rule: %s",
                                        overlay.uiBlocker.match.ruleName.empty()
                                            ? "(none)"
                                            : overlay.uiBlocker.match.ruleName.c_str());
                            ImGui::Text("Blocker reason: %s",
                                        overlay.uiBlocker.match.reason.empty()
                                            ? "(none)"
                                            : overlay.uiBlocker.match.reason.c_str());
                            ImGui::Text("Evaluated built-in rules: %d",
                                        overlay.perf.flags.uiBlockerEvaluatedRuleCount);
                            ImGui::Text("Matched built-in rules: %d",
                                        overlay.perf.flags.uiBlockerMatchedRuleCount);
                            ImGui::TextWrapped("Rejected built-in summary: %s",
                                               overlay.perf.flags.uiBlockerRejectedRulesSummary.empty()
                                                   ? "(none)"
                                                   : overlay.perf.flags.uiBlockerRejectedRulesSummary.c_str());
                            ImGui::Text("Atlas compatibility path: %s", overlay.uiBlocker.primary.path.c_str());
                            if (overlay.uiBlocker.match.hasRect) {
                                ImGui::Text("Blocker rect: (%.0f, %.0f %.0fx%.0f)",
                                            overlay.uiBlocker.match.rectX,
                                            overlay.uiBlocker.match.rectY,
                                            overlay.uiBlocker.match.rectW,
                                            overlay.uiBlocker.match.rectH);
                            } else {
                                ImGui::Text("Blocker rect: (none)");
                            }
                            if (overlay.uiBlocker.match.hasOverlap) {
                                ImGui::Text("Blocker overlap: (%.0f, %.0f %.0fx%.0f) area %.0f",
                                            overlay.uiBlocker.match.overlapX,
                                            overlay.uiBlocker.match.overlapY,
                                            overlay.uiBlocker.match.overlapW,
                                            overlay.uiBlocker.match.overlapH,
                                            overlay.uiBlocker.match.overlapArea);
                            } else {
                                ImGui::Text("Blocker overlap: (none)");
                            }
                            ImGui::Text("Built-in rules only. Rejected paths stay context-only.");
                            ImGui::SeparatorText("Atlas-specific details");
                            ImGui::Text("Primary valid: %s", overlay.uiBlocker.primary.valid ? "yes" : "no");
                            ImGui::Text("Primary Ui.IsVisible: %s",
                                        overlay.uiBlocker.primary.uiVisible ? "yes" : "no");
                            ImGui::Text("Primary LocalVisible: %s",
                                        overlay.uiBlocker.primary.localVisible ? "yes" : "no");
                            ImGui::Text("Primary flags: 0x%08X", overlay.uiBlocker.primary.flags);
                            ImGui::Text("Primary child count: %d", overlay.uiBlocker.primary.childCount);
                            ImGui::Text("Optional child path: %s", overlay.uiBlocker.optionalChild.path.c_str());
                            ImGui::Text("Optional child valid: %s",
                                        overlay.uiBlocker.optionalChild.valid ? "yes" : "no");
                            ImGui::Text("Optional child Ui.IsVisible: %s",
                                        overlay.uiBlocker.optionalChild.uiVisible ? "yes" : "no");
                            ImGui::Text("Optional child LocalVisible: %s",
                                        overlay.uiBlocker.optionalChild.localVisible ? "yes" : "no");
                            ImGui::Text("Optional child flags: 0x%08X", overlay.uiBlocker.optionalChild.flags);
                            ImGui::Text("Optional child child count: %d",
                                        overlay.uiBlocker.optionalChild.childCount);
                            const long long blockerAgeMs = overlay.uiBlocker.LastScanAgeMs();
                            if (blockerAgeMs >= 0)
                                ImGui::Text("UI blocker last scan age: %lld ms", blockerAgeMs);
                            else
                                ImGui::TextDisabled("UI blocker has not scanned yet.");
                            ImGui::SeparatorText("Built-in blocker rules");
                            DrawUiBlockerRuleTable("UiBlockerBuiltInRules", overlay.uiBlocker.builtInRuleStates);
                            ImGui::SeparatorText("Active matched blockers");
                            if (overlay.uiBlocker.matchedRuleStates.empty()) {
                                ImGui::TextUnformatted("(none)");
                            } else {
                                DrawUiBlockerRuleTable("UiBlockerMatchedRules",
                                                       overlay.uiBlocker.matchedRuleStates,
                                                       140.f);
                            }
                            ImGui::SeparatorText("Rejected/context-only paths");
                            DrawUiBlockerContextTable("UiBlockerContextOnlyPaths",
                                                      overlay.uiBlocker.contextOnlyStates);
                            ImGui::Unindent(12.f);
                        }
                        ImGui::Unindent(12.f);
                    }
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Draw Debug##DebugTabDrawDebug")) {
                    ui.selectedDebugTab = DebugTab::DrawDebug;
                    ImGui::Checkbox("Enable Draw Debug", &cfg.EnableDrawDebug);
                    if (cfg.EnableDrawDebug) {
                        ImGui::Indent(12.f);
                        ImGui::Checkbox("Show terrain texture debug", &cfg.ShowTerrainTextureDebug);
                        if (cfg.ShowTerrainTextureDebug) {
                            ImGui::Indent(12.f);
                            ImGui::Text("Heavy rebuild this frame: %s",
                                        overlay.cache.frameSafety.heavyRebuildThisFrame ? "yes" : "no");
                            ImGui::Text("Skipped optional terrain detail: %s",
                                        overlay.cache.frameSafety.skipOptionalDetailThisFrame ? "yes" : "no");
                            ImGui::Text("TerrainTextureBuildCalled: %s",
                                        overlay.perf.flags.terrainTextureBuildCalled ? "yes" : "no");
                            ImGui::Text("TerrainTextureWidth: %d", overlay.perf.flags.terrainTextureWidth);
                            ImGui::Text("TerrainTextureHeight: %d", overlay.perf.flags.terrainTextureHeight);
                            ImGui::Text("TerrainTexturePixelsWritten: %d",
                                        overlay.perf.flags.terrainTexturePixelsWritten);
                            ImGui::Text("TerrainTextureNonTransparentPixels: %d",
                                        overlay.perf.flags.terrainTextureNonTransparentPixels);
                            ImGui::Text("TerrainTextureUploadCalled: %s",
                                        overlay.perf.flags.terrainTextureUploadCalled ? "yes" : "no");
                            ImGui::Text("TerrainTextureUploadSucceeded: %s",
                                        overlay.perf.flags.terrainTextureUploadSucceeded ? "yes" : "no");
                            ImGui::Text("TerrainTextureDrawSubmitted: %s",
                                        overlay.perf.flags.terrainTextureDrawSubmitted ? "yes" : "no");
                            ImGui::Text("TerrainTextureDrawSkippedReason: %s",
                                        overlay.perf.flags.terrainTextureDrawSkippedReason
                                            ? overlay.perf.flags.terrainTextureDrawSkippedReason
                                            : "(none)");
                            ImGui::Text("TerrainTextureDrawTintAlpha: %.2f",
                                        overlay.perf.flags.terrainTextureDrawTintAlpha);
                            if (overlay.perf.flags.terrainTextureDrawRectValid) {
                                ImGui::Text("TerrainTextureDrawRect: [%.1f, %.1f] -> [%.1f, %.1f]",
                                            overlay.perf.flags.terrainTextureDrawRectMinX,
                                            overlay.perf.flags.terrainTextureDrawRectMinY,
                                            overlay.perf.flags.terrainTextureDrawRectMaxX,
                                            overlay.perf.flags.terrainTextureDrawRectMaxY);
                            } else {
                                ImGui::Text("TerrainTextureDrawRect: (none)");
                            }
                            ImGui::Unindent(12.f);
                        }
                        ImGui::Checkbox("Show dot matrix debug", &cfg.ShowDotMatrixDebug);
                        if (cfg.ShowDotMatrixDebug) {
                            ImGui::Indent(12.f);
                            drawDotRenderModeCombo("Dot Matrix Render Mode");
                            ImGui::Text("DotCandidatesTotal: %d", overlay.perf.flags.dotCandidatesTotal);
                            ImGui::Text("DotUserCellStep: %d", overlay.perf.flags.dotUserCellStep);
                            ImGui::Text("DotEffectiveCellStep: %d", overlay.perf.flags.dotEffectiveCellStep);
                            ImGui::Text("DotAdaptiveSamplingActive: %s",
                                        overlay.perf.flags.dotAdaptiveSamplingActive ? "yes" : "no");
                            ImGui::Text("DotCandidatesDrawn: %d", overlay.perf.flags.dotCandidatesDrawn);
                            ImGui::Text("DotMatrixDotsRasterized: %d", overlay.perf.flags.dotMatrixDotsRasterized);
                            ImGui::Text("DotMatrixTextureRebuilt: %s",
                                        overlay.perf.flags.dotTextureRebuilt ? "yes" : "no");
                            ImGui::Text("DotMatrixTextureBuildMs: %.2f", overlay.perf.flags.dotTextureBuildMs);
                            ImGui::Text("DotMatrixVectorDotsDrawn: %d", overlay.perf.flags.dotVectorDotsDrawn);
                            ImGui::Text("DotMatrixVectorDotsCulled: %d", overlay.perf.flags.dotVectorDotsCulled);
                            ImGui::Text("DotCandidatesCulled: %d", overlay.perf.flags.dotCandidatesCulled);
                            ImGui::Text("DotCullProjectionFailed: %d", overlay.perf.flags.dotCullProjectionFailed);
                            ImGui::Text("DotCullOutsideSurface: %d", overlay.perf.flags.dotCullOutsideSurface);
                            ImGui::Text("DotCullBudget: %d", overlay.perf.flags.dotCullBudget);
                            ImGui::Text("DotBudgetHit: %s", overlay.perf.flags.dotBudgetHit ? "yes" : "no");
                            ImGui::Text("DotSkipReason: %s",
                                        overlay.perf.flags.dotSkipReason ? overlay.perf.flags.dotSkipReason : "(none)");
                            ImGui::Unindent(12.f);
                        }
                        ImGui::Checkbox("Show boundary debug", &cfg.ShowBoundaryDebug);
                        if (cfg.ShowBoundaryDebug) {
                            ImGui::Indent(12.f);
                            drawBoundaryRenderModeCombo("Boundary Render Mode");
                            drawBoundaryQualityCombo("Boundary Quality");
                            drawBoundaryScopeCombo("Boundary Scope");
                            if (cfg.BoundaryScope == RadarData::TerrainBoundaryScopeMode::NearPlayerOnly) {
                                ImGui::AlignTextToFramePadding();
                                ImGui::TextUnformatted("Boundary Radius");
                                ImGui::SameLine(160.f);
                                ImGui::SetNextItemWidth(140.f);
                                ImGui::SliderFloat("##BoundaryRadius", &cfg.BoundaryNearPlayerRadius, 50.f, 5000.f,
                                                   "%.0f");
                            }
                            ImGui::Text("Skipped boundary lines: %s",
                                        overlay.cache.frameSafety.skippedBoundaryLinesThisFrame ? "yes" : "no");
                            ImGui::Text("Skipped dot matrix: %s",
                                        overlay.cache.frameSafety.skippedDotMatrixThisFrame ? "yes" : "no");
                            ImGui::Text("BoundaryRenderMode: %s",
                                        overlay.perf.flags.boundaryRenderMode ? overlay.perf.flags.boundaryRenderMode : "(none)");
                            ImGui::Text("BoundaryQualityMode: %s", overlay.perf.flags.boundaryQualityMode);
                            ImGui::Text("BoundaryScopeMode: %s", overlay.perf.flags.boundaryScopeMode);
                            ImGui::Text("BoundaryTargetDrawCount: %d", overlay.perf.flags.boundaryTargetDrawCount);
                            ImGui::Text("BoundarySegmentsTotal: %d", overlay.perf.flags.boundarySegmentsTotal);
                            ImGui::Text("BoundarySegmentsEligible: %d", overlay.perf.flags.boundarySegmentsEligible);
                            ImGui::Text("BoundarySegmentsDrawn: %d", overlay.perf.flags.boundarySegmentsDrawn);
                            ImGui::Text("BoundarySegmentsRasterized: %d", overlay.perf.flags.boundarySegmentsRasterized);
                            ImGui::Text("BoundarySegmentsCulled: %d", overlay.perf.flags.boundarySegmentsCulled);
                            ImGui::Text("BoundaryStride: %d", overlay.perf.flags.boundaryStride);
                            ImGui::Text("BoundaryBudgetHit: %s",
                                        overlay.perf.flags.boundaryBudgetHit ? "yes" : "no");
                            ImGui::Text("BoundaryTimeBudgetHit: %s",
                                        overlay.perf.flags.boundaryTimeBudgetHit ? "yes" : "no");
                            ImGui::Text("BoundaryTimeBudgetMs: %.2f", overlay.perf.flags.boundaryTimeBudgetMs);
                            ImGui::Text("BoundaryTextureRebuilt: %s",
                                        overlay.perf.flags.boundaryTextureRebuilt ? "yes" : "no");
                            ImGui::Text("BoundaryTextureBuildMs: %.2f", overlay.perf.flags.boundaryTextureBuildMs);
                            ImGui::Text("BoundarySkipReason: %s",
                                        overlay.perf.flags.boundarySkipReason ? overlay.perf.flags.boundarySkipReason : "(none)");
                            ImGui::Unindent(12.f);
                        }
                        ImGui::Unindent(12.f);
                    }
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
        ImGui::Unindent(12.f);
    }
}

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
        ImGui::PushStyleColor(ImGuiCol_Button,
                              checked ? ImVec4(0.38f, 0.29f, 0.08f, 1.f)
                                      : ImVec4(0.10f, 0.10f, 0.10f, 0.75f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                              checked ? ImVec4(0.46f, 0.36f, 0.10f, 1.f)
                                      : ImVec4(0.18f, 0.18f, 0.18f, 0.90f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                              checked ? ImVec4(0.32f, 0.24f, 0.06f, 1.f)
                                      : ImVec4(0.12f, 0.12f, 0.12f, 1.f));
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
            if (ImGui::Selectable(rowId.c_str(), selected, 0, ImVec2(0.f, 20.f)))
                shape = candidate;

            const ImVec2 min = ImGui::GetItemRectMin();
            const ImVec2 max = ImGui::GetItemRectMax();
            const float cy = (min.y + max.y) * 0.5f;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            if (dl) {
                RadarRender::DrawEntityMarker(dl, candidate, min.x + 10.f, cy, 5.f,
                                              IM_COL32(232, 220, 184, 255));
                dl->AddText(ImVec2(min.x + 20.f, min.y + 2.f),
                            ImGui::GetColorU32(selected ? ImGuiCol_Text : ImGuiCol_Text),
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
        RadarRender::DrawEntityMarker(dl, shape, min.x + 10.f, cy, 5.f, IM_COL32(232, 220, 184, 255));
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

inline void MarkDisplayRulesDirty(UiState& ui, const char* reason) {
    if (!ui.displayRulesDirty)
        RadarData::RadarLog::Instance().Info(std::string("display rules marked dirty: ") + reason);
    ui.displayRulesDirty = true;
}

inline void SaveDisplayRulesIfDirty(UiState& ui, RadarData::IconTables& icons,
                                    const std::filesystem::path& pluginDir) {
    if (!ui.displayRulesDirty) return;
    RadarData::DisplayRulesStore::EnsureStableIds(icons.displayRules);
    std::string note;
    if (RadarData::DisplayRulesStore::Save(pluginDir, icons.displayRules, note)) {
        RadarData::RadarLog::Instance().Info(note);
        ui.displayRulesDirty = false;
    } else {
        RadarData::RadarLog::Instance().Warn(note);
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

inline bool DrawTrashButton(const char* id, const ImVec2& size) {
    if (ImGui::InvisibleButton(id, size)) return true;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    const ImU32 bg = active ? ImGui::GetColorU32(ImGuiCol_ButtonActive)
                            : hovered ? ImGui::GetColorU32(ImGuiCol_ButtonHovered)
                                      : ImGui::GetColorU32(ImGuiCol_Button);
    const ImU32 border = ImGui::GetColorU32(ImGuiCol_Border);
    const ImU32 fg = ImGui::GetColorU32(ImGuiCol_Text);

    dl->AddRectFilled(min, max, bg, 4.f);
    dl->AddRect(min, max, border, 4.f);

    const float w = max.x - min.x;
    const float h = max.y - min.y;
    const float cx = min.x + w * 0.5f;
    const float lidY = min.y + h * 0.34f;
    const float bodyTop = min.y + h * 0.42f;
    const float bodyBottom = min.y + h * 0.76f;
    const float halfBody = w * 0.18f;

    dl->AddLine(ImVec2(cx - halfBody - 1.f, lidY), ImVec2(cx + halfBody + 1.f, lidY), fg, 1.4f);
    dl->AddLine(ImVec2(cx - w * 0.08f, lidY - h * 0.06f), ImVec2(cx + w * 0.08f, lidY - h * 0.06f),
                fg, 1.2f);
    dl->AddRect(ImVec2(cx - halfBody, bodyTop), ImVec2(cx + halfBody, bodyBottom), fg, 1.5f, 0, 1.2f);
    dl->AddLine(ImVec2(cx - w * 0.07f, bodyTop + 1.f), ImVec2(cx - w * 0.07f, bodyBottom - 1.f), fg, 1.f);
    dl->AddLine(ImVec2(cx, bodyTop + 1.f), ImVec2(cx, bodyBottom - 1.f), fg, 1.f);
    dl->AddLine(ImVec2(cx + w * 0.07f, bodyTop + 1.f), ImVec2(cx + w * 0.07f, bodyBottom - 1.f), fg, 1.f);
    return false;
}

inline bool DrawEditButton(const char* id, const ImVec2& size) {
    if (ImGui::InvisibleButton(id, size)) return true;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    const ImU32 bg = active ? ImGui::GetColorU32(ImGuiCol_ButtonActive)
                            : hovered ? ImGui::GetColorU32(ImGuiCol_ButtonHovered)
                                      : ImGui::GetColorU32(ImGuiCol_Button);
    const ImU32 border = ImGui::GetColorU32(ImGuiCol_Border);
    const ImU32 fg = ImGui::GetColorU32(ImGuiCol_Text);

    dl->AddRectFilled(min, max, bg, 4.f);
    dl->AddRect(min, max, border, 4.f);

    const float w = max.x - min.x;
    const float h = max.y - min.y;
    const ImVec2 p0(min.x + w * 0.30f, min.y + h * 0.68f);
    const ImVec2 p1(min.x + w * 0.66f, min.y + h * 0.32f);
    const ImVec2 tip(min.x + w * 0.74f, min.y + h * 0.24f);
    const float thick = 1.7f;

    dl->AddLine(p0, p1, fg, thick);
    dl->AddLine(ImVec2(p0.x - 1.5f, p0.y + 4.f), ImVec2(p0.x + 4.f, p0.y + 1.5f), fg, thick - 0.3f);
    dl->AddLine(p1, tip, fg, thick);
    dl->AddLine(ImVec2(tip.x - 3.f, tip.y + 1.f), ImVec2(tip.x - 1.f, tip.y + 3.f), fg, 1.2f);
    return false;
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
        if (DrawTrashButton("##delete", buttonSize)) remove = true;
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
    ImGui::SetNextWindowSize(ImVec2(760.f, 520.f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Add Rule From Game Data", &ui.rulePickerOpen)) {
        ImGui::End();
        return;
    }

    ImGui::InputTextWithHint("##ruleSearch", "filter by name / metadata ...",
                              ui.rulePickerSearch, IM_ARRAYSIZE(ui.rulePickerSearch));
    static constexpr const char* kKinds[] = {"All", "Entities", "Tiles", "Mods"};
    for (int i = 0; i < static_cast<int>(sizeof(kKinds) / sizeof(kKinds[0])); ++i) {
        if (i != 0) ImGui::SameLine();
        if (ImGui::RadioButton(kKinds[i], ui.rulePickerCategory == i))
            ui.rulePickerCategory = i;
    }
    ImGui::Separator();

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

    ImGui::BeginChild("##rulePickList", ImVec2(0, 0), true);
    for (const auto& row : rows) {
        const bool kindFiltered =
            ui.rulePickerCategory == 0
            || (ui.rulePickerCategory == 1 && row.kind == RulePickerRow::Kind::Entity)
            || (ui.rulePickerCategory == 2 && row.kind == RulePickerRow::Kind::Tile)
            || (ui.rulePickerCategory == 3 && row.kind == RulePickerRow::Kind::Mod);
        if (!kindFiltered) continue;
        if (!queryMatches(row.name, row.detail, row.category)) continue;

        ImGui::PushID(row.seedValue.c_str());
        if (ImGui::Selectable((row.name + "##pick").c_str(), false)) {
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
            MarkDisplayRulesDirty(ui, "add from game data");
            ui.rulePickerOpen = false;
            ImGui::PopID();
            break;
        }
        ImGui::SameLine(260.f);
        ImGui::TextDisabled("%s", row.category.c_str());
        ImGui::SameLine(340.f);
        ImGui::TextUnformatted(row.detail.c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::End();
}

inline void DrawDisplayRuleSection(const char* label, RuleSection section,
                                   RadarData::IconTables& icons) {
    if (!ImGui::CollapsingHeader(label, ImGuiTreeNodeFlags_DefaultOpen)) return;
    bool any = false;
    for (size_t i = 0; i < icons.displayRules.size();) {
        if (RadarData::IconTables::IsRuneShapeOwnedRule(icons.displayRules[i])) {
            ++i;
            continue;
        }
        if (GetRuleSection(icons.displayRules[i]) != section) {
            ++i;
            continue;
        }
        any = true;
        const size_t before = icons.displayRules.size();
        DrawDisplayRuleRow(i, icons, section);
        if (icons.displayRules.size() < before) continue;
        ++i;
    }
    if (!any) ImGui::TextDisabled("No rules in this section.");
}

inline void DrawDisplayRulesTab(RadarData::RadarConfig& cfg, RadarData::IconTables& icons,
                                UiState& ui, PluginSDK::Context* ctx,
                                const PluginSDK::Snapshot& snap,
                                const std::filesystem::path& pluginDir) {
    RadarData::DisplayRulesStore::EnsureStableIds(icons.displayRules);
    const std::string beforeRules = DisplayRulesFingerprint(icons.displayRules);
    ImGui::Checkbox("Edge Indicators (Minimap)", &cfg.EdgeIndicatorMinimap);
    ImGui::SameLine();
    ImGui::Checkbox("Edge Indicators (Large Map)", &cfg.EdgeIndicatorLargemap);
    ImGui::TextWrapped("Display rules are evaluated top-down. Custom rules can match category, "
                       "metadata, monster mods, rarity, reaction, life, chest state, subtype, state, "
                       "and minimap POI.");
    if (ImGui::Button("+ Add from game data...", ImVec2(0, 0))) {
        ui.rulePickerOpen = true;
        ui.rulePickerCategory = 0;
        ui.rulePickerSearch[0] = '\0';
    }
    ImGui::SameLine();
    if (ImGui::Button("+ Add blank rule", ImVec2(0, 0))) {
        RadarData::DisplayRule rule;
        rule.source = "User";
        icons.displayRules.insert(icons.displayRules.begin() + static_cast<std::ptrdiff_t>(UserRuleInsertIndex(icons.displayRules)),
                                   rule);
        RadarData::DisplayRulesStore::EnsureStableIds(icons.displayRules);
        MarkDisplayRulesDirty(ui, "add blank rule");
    }
    ImGui::SameLine();
    if (ImGui::Button("Restore defaults", ImVec2(0, 0))) {
        std::string note;
        if (RadarData::DisplayRulesStore::RestoreDefaults(pluginDir, icons.displayRules, note))
            RadarData::RadarLog::Instance().Info(note);
        else
            RadarData::RadarLog::Instance().Warn(note);
        MarkDisplayRulesDirty(ui, "restore defaults");
    }
    ImGui::Separator();

    ImGui::BeginChild("##ruleScroll", ImVec2(0, 0), false,
                      ImGuiWindowFlags_AlwaysVerticalScrollbar);
    DrawDisplayRuleSection("State Hides", RuleSection::StateHides, icons);
    DrawDisplayRuleSection("User Rules", RuleSection::User, icons);
    DrawDisplayRuleSection("Defaults", RuleSection::Seeded, icons);
    ImGui::EndChild();
    RadarData::DisplayRulesStore::EnsureStableIds(icons.displayRules);
    if (DisplayRulesFingerprint(icons.displayRules) != beforeRules)
        MarkDisplayRulesDirty(ui, "edit/delete/reorder");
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

inline void DrawRuneShapeTab(RadarData::RadarConfig& cfg, RadarData::IconTables& icons,
                             PluginSDK::Context* ctx) {
    ImGui::Checkbox("Show weights on map", &cfg.RuneShapeShowWeights);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Minimum weight");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(220.f);
    ImGui::SliderInt("##RuneShapeMinimumWeight", &cfg.RuneShapeMinimumWeight, -100, 100, "%d");
    if (ctx) {
        size_t count = 0;
        int best = 0;
        int bestReward = 0;
        try {
            const auto runeshapes = ctx->Runeshape.Runeshapes();
            count = runeshapes.size();
            for (const auto& r : runeshapes) {
                best = std::max(best, r.comboWeight);
                for (const auto& reward : ctx->Runeshape.Rewards(r.entityId))
                    bestReward = std::max(bestReward, reward.comboWeight);
            }
        } catch (...) {
            count = 0;
        }
        ImGui::Text("SDK runeshapes: %zu | best weight: %d | best reward weight: %d",
                    count, best, bestReward);
    }
    ImGui::SeparatorText("Expedition display rule");
    auto& rule = EnsureExpeditionRule(icons);
    rule.categories = {"Other"};
    rule.matchTerms = {"Expedition2/Expedition2Encounter"};
    rule.label = "Expedition";
    ImGui::PushID("RuneShapeExpeditionRule");
    ImGui::Checkbox("Enabled", &rule.enabled);
    ImGui::SameLine();
    ImGui::Checkbox("Use Runeshape Colour", &rule.useRuneshapeColor);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Glyph / Marker");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(180.f);
    DrawRuneShapeGlyphCombo("##ExpeditionGlyph", rule.markerShape);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Fallback colour");
    ImGui::SameLine();
    ImVec4 colorEdit = rule.markerColor.ToImVec4();
    if (ImGui::ColorEdit4("##ExpeditionFallbackColor", &colorEdit.x,
                          ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar))
        rule.markerColor = RadarData::Rgba8::FromImVec4(colorEdit);
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Marker size");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.f);
    ImGui::SliderFloat("##ExpeditionMarkerSize", &rule.size, 1.5f, 22.f, "%.1f");
    ImGui::PopID();

    // The map weights are the host's (PluginSDK::Runeshape::comboWeight), not editable from a plugin.
    ImGui::SeparatorText("Rune weights");
    ImGui::TextWrapped("Weights are set in POE2Fixer: Radar > RuneShape. Show weights and Minimum weight above use them.");
}

inline void PushPoiActionButtonStyle() {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f, 0.32f, 0.58f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.18f, 0.40f, 0.68f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.10f, 0.28f, 0.50f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 1.f));
}

inline void PopPoiActionButtonStyle() { ImGui::PopStyleColor(4); }

inline bool DrawPoiCategoryHeader(const char* id, const char* label, bool defaultOpen) {
    ImGui::PushID(id);
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.10f, 0.28f, 0.52f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.14f, 0.34f, 0.60f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.08f, 0.24f, 0.46f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 1.f));
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_Framed | ImGuiTreeNodeFlags_SpanAvailWidth
                               | ImGuiTreeNodeFlags_AllowOverlap;
    if (defaultOpen) flags |= ImGuiTreeNodeFlags_DefaultOpen;
    const bool open = ImGui::TreeNodeEx(label, flags);
    ImGui::PopStyleColor(4);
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
    RadarRender::DrawEntityMarker(ImGui::GetWindowDrawList(), shape, p.x + 12.f, p.y + 10.f, 5.f,
                                  iconDef.markerColor.ToImU32());
}

inline void DrawTargetIconFields(RadarData::TargetEntry& t, const RadarData::IconTables& icons) {
    ImGui::Checkbox("Show as Icon", &t.showIcon);
    if (!t.showIcon) return;
    ImGui::DragFloat("Icon Size", &t.iconSize, 1, 5, 80);
    // PoiDrawCache::ResolvePoiIcon uses the named icon only when no marker shape is set.
    if (ImGui::BeginCombo("Icon", t.iconName.empty() ? "(marker shape)" : t.iconName.c_str())) {
        if (ImGui::Selectable("(marker shape)", t.iconName.empty())) {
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
    if (!t.iconName.empty()) return;
    DrawMarkerShapeCombo("Marker Shape", t.markerShape);
    ImVec4 markerColor = t.markerColor.ToImVec4();
    if (ImGui::ColorEdit4("Marker Colour", &markerColor.x,
                          ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar))
        t.markerColor = RadarData::Rgba8::FromImVec4(markerColor);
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
                                     | ImGuiTableFlags_SizingFixedFit
                                     | ImGuiTableFlags_NoHostExtendX;
    if (!ImGui::BeginTable("poi", 8, tblFlags)) {
        ImGui::PopID();
        ImGui::PopStyleVar();
        return;
    }
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 24.f);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, 150.f);
    ImGui::TableSetupColumn("Path", ImGuiTableColumnFlags_WidthFixed, 620.f);
    ImGui::TableSetupColumn("Icon", ImGuiTableColumnFlags_WidthFixed, 36.f);
    ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 36.f);
    ImGui::TableSetupColumn("Count", ImGuiTableColumnFlags_WidthFixed, 40.f);
    ImGui::TableSetupColumn("Edit", ImGuiTableColumnFlags_WidthFixed, 30.f);
    ImGui::TableSetupColumn("Del", ImGuiTableColumnFlags_WidthFixed, 30.f);
    ImGui::TableHeadersRow();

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
            overlay.cache.InvalidatePoi();
            if (t.category == "User") db.SaveUser(pluginDir);
            else db.SaveBundledOverride(idx, pluginDir);
        }
        ImGui::TableSetColumnIndex(1);
        if (t.category == "User") {
            ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.f, 1.f), "%s", t.name.c_str());
        } else {
            ImGui::TextUnformatted(t.name.c_str());
        }
        ImGui::TableSetColumnIndex(2);
        ImGui::TextUnformatted(t.path.c_str());
        ImGui::TableSetColumnIndex(3);
        DrawTargetIconCell(t, overlay.icons);
        ImGui::TableSetColumnIndex(4);
        ImGui::Text("%.0f", t.iconSize);
        ImGui::TableSetColumnIndex(5);
        ImGui::Text("%d", t.expectedCount);
        ImGui::TableSetColumnIndex(6);
        ImGui::PushID(static_cast<int>(idx * 2));
        PushPoiActionButtonStyle();
        CenterCursorForCell(22.f, 20.f);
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
        ImGui::TableSetColumnIndex(7);
        ImGui::PushID(static_cast<int>(idx * 2 + 1));
        PushPoiActionButtonStyle();
        CenterCursorForCell(22.f, 20.f);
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

inline bool AreaHasMatchingTargets(const RadarData::TargetDatabase& db, const std::string& areaKey,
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
    if (!indices) return false;
    const std::string areaLabel = db.DisplayNameForArea(areaKey);
    for (size_t idx : *indices) {
        if (idx >= db.storage.size()) continue;
        const auto& target = db.storage[idx];
        if (!ShouldIncludeLandmarkTarget(db, target, key, userOnly)) continue;
        if (TargetMatchesLandmarkSearch(target, areaLabel, search)) return true;
    }
    return false;
}

inline bool DrawAreaSubNode(RadarData::TargetDatabase& db, const std::string& areaKey,
                            const std::string& label, bool isCurrent, bool defaultOpen,
                            UiState& ui, RadarRender::RadarOverlay& overlay,
                            const std::filesystem::path& pluginDir,
                            bool userOnly = false,
                            std::string_view search = {},
                            std::string_view globalSource = {}) {
    if (!AreaHasMatchingTargets(db, areaKey, userOnly, search, globalSource)) return false;
    ImGui::PushID(areaKey.c_str());
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (defaultOpen) flags |= ImGuiTreeNodeFlags_DefaultOpen;
    if (isCurrent) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.92f, 0.35f, 1.f));
    const bool open = ImGui::TreeNodeEx(label.c_str(), flags);
    if (isCurrent) ImGui::PopStyleColor();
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
        if (isCurrent) label += " [Current]";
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
    if (!ImGui::ColorEdit3(label, rgb, ImGuiColorEditFlags_NoInputs)) return false;
    c.r = static_cast<uint8_t>(rgb[0] * 255.f + 0.5f);
    c.g = static_cast<uint8_t>(rgb[1] * 255.f + 0.5f);
    c.b = static_cast<uint8_t>(rgb[2] * 255.f + 0.5f);
    return true;
}

inline void DrawEditTargetModal(UiState& ui, RadarData::TargetDatabase& db,
                                const std::filesystem::path& pluginDir,
                                RadarRender::RadarOverlay& overlay, const std::string& currentArea) {
    if (!ui.editModalOpen) return;
    ImGui::SetNextWindowSize(ImVec2(480, 300), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Edit Target", &ui.editModalOpen)) {
        ImGui::End();
        return;
    }
    char nameBuf[256];
    strncpy_s(nameBuf, ui.editTarget.name.c_str(), sizeof(nameBuf) - 1);
    ImGui::InputText("Name", nameBuf, sizeof(nameBuf));
    ui.editTarget.name = nameBuf;
    char pathBuf[512];
    strncpy_s(pathBuf, ui.editTarget.path.c_str(), sizeof(pathBuf) - 1);
    ImGui::InputText("Metadata Path", pathBuf, sizeof(pathBuf));
    ui.editTarget.path = pathBuf;
    ImGui::Checkbox("Enabled", &ui.editTarget.enabled);
    ImGui::SameLine();
    ImGui::Checkbox("Draw Path", &ui.editTarget.drawPath);
    ImGui::DragInt("Count", &ui.editTarget.expectedCount, 1, 1, 99);
    DrawRgbEdit("Name Colour", ui.editTarget.nameColor);
    ImGui::SameLine();
    DrawRgbEdit("Text Background", ui.editTarget.bgColor);
    DrawTargetIconFields(ui.editTarget, overlay.icons);
    const bool isUser = !(ui.editStorageIndex < db.storage.size()
                          && db.storage[ui.editStorageIndex].category != "User");
    std::string saveKey = ui.editAreaKey;
    if (isUser) {
        ImGui::Checkbox("Global (all areas)", &ui.editGlobal);
        saveKey = ui.editGlobal ? std::string("*") : (ui.editAreaKey == "*" ? currentArea : ui.editAreaKey);
    }
    const bool needsArea = isUser && saveKey.empty();
    if (needsArea) ImGui::TextDisabled("Enter an area to save a landmark for this area only.");
    ImGui::BeginDisabled(needsArea);
    const bool save = ImGui::Button("Save", ImVec2(90, 0));
    ImGui::EndDisabled();
    if (save) {
        if (!isUser) {
            db.storage[ui.editStorageIndex] = ui.editTarget;
            db.SaveBundledOverride(ui.editStorageIndex, pluginDir);
        } else {
            // Switching between one area and all areas moves the landmark to the other bucket.
            if (ui.editStorageIndex < db.storage.size() && saveKey != ui.editAreaKey) {
                db.RemoveUserTargetFromArea(ui.editStorageIndex, ui.editAreaKey);
                ui.editStorageIndex = SIZE_MAX;
            }
            db.UpsertUserTarget(saveKey, ui.editTarget, ui.editStorageIndex);
            db.SaveUser(pluginDir);
        }
        overlay.cache.InvalidatePoi();
        ui.editModalOpen = false;
        ui.editStorageIndex = SIZE_MAX;
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(90, 0))) ui.editModalOpen = false;
    // Entity landmarks only: a tile landmark (anchored) is not an entity the radar draws.
    if (!ui.editTarget.hasAnchor && !ui.editTarget.path.empty()) {
        ImGui::SameLine();
        if (ImGui::Button("Ignore this entity")) {
            db.AddIgnore(ui.editTarget.name, ui.editTarget.path);
            db.SaveIgnore(pluginDir);
            overlay.cache.InvalidatePoi();
            ui.editModalOpen = false;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Stop drawing entities with this path (Ignore tab).");
    }
    ImGui::End();
}

// Deposits of the area by kind, shown while there are any (like the Wisps plugin's HUD).
inline void DrawWispCounter(const std::array<int, 5>& counts) {
    if (std::all_of(counts.begin(), counts.end(), [](int c) { return c == 0; })) return;
    ImGui::SetNextWindowPos(ImVec2(20.f, 220.f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.55f);
    if (ImGui::Begin("Wisps##AltRadarWispCounter", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize
                         | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav
                         | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextUnformatted("Wisps");
        for (size_t i = 0; i < counts.size(); ++i)
            if (counts[i] > 0) ImGui::Text("%-8s %d", RadarData::kWispKindNames[i], counts[i]);
    }
    ImGui::End();
}

inline void SaveRoomTargets(RadarRender::RadarOverlay& overlay, const std::filesystem::path& pluginDir) {
    overlay.roomTargets.Save(pluginDir);
    overlay.cache.InvalidatePoi();
}

inline void DrawRoomTargetRows(UiState& ui, RadarRender::RadarOverlay& overlay,
                               const std::filesystem::path& pluginDir, const std::string& category,
                               const std::string& area) {
    if (!ImGui::BeginTable("rooms", 7, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg
                                           | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoHostExtendX))
        return;
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 24.f);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, 150.f);
    ImGui::TableSetupColumn("Pattern", ImGuiTableColumnFlags_WidthFixed, 480.f);
    ImGui::TableSetupColumn("Icon", ImGuiTableColumnFlags_WidthFixed, 36.f);
    ImGui::TableSetupColumn("Count", ImGuiTableColumnFlags_WidthFixed, 40.f);
    ImGui::TableSetupColumn("Edit", ImGuiTableColumnFlags_WidthFixed, 30.f);
    ImGui::TableSetupColumn("Del", ImGuiTableColumnFlags_WidthFixed, 30.f);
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
        ImGui::TextUnformatted(r.look.name.c_str());
        ImGui::TableSetColumnIndex(2);
        ImGui::TextUnformatted(r.pattern.c_str());
        ImGui::TableSetColumnIndex(3);
        DrawTargetIconCell(r.look, overlay.icons);
        ImGui::TableSetColumnIndex(4);
        if (r.look.expectedCount > 0) ImGui::Text("%d", r.look.expectedCount);
        else ImGui::TextUnformatted("all");
        PushPoiActionButtonStyle();
        ImGui::TableSetColumnIndex(5);
        CenterCursorForCell(22.f, 20.f);
        if (DrawEditButton("##edit", ImVec2(22.f, 20.f))) {
            ui.editRoom = r;
            ui.editRoomIndex = i;
            ui.editRoomGlobal = r.area == "*";
            ui.editRoomOpen = true;
        }
        ImGui::TableSetColumnIndex(6);
        CenterCursorForCell(22.f, 20.f);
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
    if (!ui.editRoomOpen) return;
    ImGui::SetNextWindowSize(ImVec2(520, 320), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Edit Room Target", &ui.editRoomOpen)) {
        ImGui::End();
        return;
    }
    auto& r = ui.editRoom;
    char nameBuf[256];
    strncpy_s(nameBuf, r.look.name.c_str(), sizeof(nameBuf) - 1);
    if (ImGui::InputText("Name", nameBuf, sizeof(nameBuf))) r.look.name = nameBuf;
    char patternBuf[512];
    strncpy_s(patternBuf, r.pattern.c_str(), sizeof(patternBuf) - 1);
    if (ImGui::InputTextWithHint("Room pattern", "e.g. *breach*", patternBuf, sizeof(patternBuf)))
        r.pattern = patternBuf;
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The whole room name must match; * matches anything. Empty matches nothing.");
    ImGui::Checkbox("Enabled", &r.look.enabled);
    ImGui::SameLine();
    ImGui::Checkbox("Draw Path", &r.look.drawPath);
    ImGui::DragInt("Count", &r.look.expectedCount, 1, 0, 99);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("0 = every matching room, N = the N nearest to you.");
    ImGui::Checkbox("Global (all areas in category)", &ui.editRoomGlobal);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", r.category == "Endgame" ? "Endgame" : "Acts (Level < 65)");
    DrawTargetIconFields(r.look, overlay.icons);

    const std::string area = ui.editRoomGlobal ? std::string("*") : (r.area == "*" ? currentArea : r.area);
    const char* blocked = r.pattern.empty() ? "Enter a room pattern."
                          : area.empty()    ? "Enter an area to save a target for this area only."
                                            : nullptr;
    if (blocked) ImGui::TextDisabled("%s", blocked);
    ImGui::BeginDisabled(blocked != nullptr);
    if (ImGui::Button("Save", ImVec2(90, 0))) {
        r.area = area;
        auto& targets = overlay.roomTargets.targets;
        if (ui.editRoomIndex < targets.size()) targets[ui.editRoomIndex] = r;
        else targets.push_back(r);
        SaveRoomTargets(overlay, pluginDir);
        ui.editRoomOpen = false;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(90, 0))) ui.editRoomOpen = false;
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
    ImGui::Checkbox("Enable PathFinder", &cfg.EnablePathFinder);
    ImGui::TextDisabled("Paths go to landmarks and room targets with Draw Path ticked (Landmarks tab), to the best\n"
                        "Runeshape and through wisp deposits (below). They are worked out in the background.");
    ImGui::BeginDisabled(!cfg.EnablePathFinder);

    ImGui::SeparatorText("Paths");
    ImGui::Checkbox("Multicolor", &cfg.PathMulticolor);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Give each path its own colour instead of its target's.");
    ImGui::SetNextItemWidth(200.f);
    ImGui::SliderInt("Hide within", &cfg.PathHideWithin, 0, 100, cfg.PathHideWithin == 0 ? "never" : "%d cells");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Stop drawing a path once you are this close to its target.");
    ImGui::Checkbox("Path to best Runeshape", &cfg.RuneShapePathToBest);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Draw the route to the Runeshape(s) with the highest weight (at least the minimum\n"
                          "weight on the RuneShape tab); equal weights each get a path.");

    ImGui::SeparatorText("Look");
    ImGui::SetNextItemWidth(200.f);
    ImGui::SliderFloat("Line width", &cfg.PathLineWidth, 0.5f, 3.f, "x%.1f");
    ImGui::Checkbox("Animated arrows", &cfg.PathArrows);
    ImGui::BeginDisabled(!cfg.PathArrows);
    ImGui::SetNextItemWidth(200.f);
    ImGui::SliderInt("Arrow spacing", &cfg.PathArrowSpacing, 12, 80, "%d px");
    ImGui::SetNextItemWidth(200.f);
    ImGui::SliderInt("Arrow speed", &cfg.PathArrowSpeed, 0, 120, cfg.PathArrowSpeed == 0 ? "still" : "%d px/s");
    ImGui::EndDisabled();

    ImGui::SeparatorText("On the ground");
    ImGui::Checkbox("Paths on the ground", &cfg.PathInWorld);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("While the large map is closed, also draw the paths on the ground around you.");
    ImGui::BeginDisabled(!cfg.PathInWorld);
    ImGui::SetNextItemWidth(200.f);
    ImGui::SliderInt("Ground range", &cfg.PathGroundRange, 60, 500, "%d cells");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("How much of each path, from you, is drawn on the ground.");
    ImGui::Checkbox("Light pillars on targets", &cfg.PathBeacons);
    {
        char buf[256];
        std::snprintf(buf, sizeof(buf), "%s", cfg.PathHidePanels.c_str());
        ImGui::SetNextItemWidth(260.f);
        if (ImGui::InputText("Hide under panels", buf, sizeof(buf))) cfg.PathHidePanels = buf;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Ground paths hide while a game panel whose UI control name starts with one of these\n"
                              "(comma-separated) covers 40%% or more of the screen, like the waypoint map.");
        auto& cap = UiPanelCapture();
        if (ImGui::Button(cap.pending ? "Capturing..." : "Capture panel names in 5 s")) {
            cap.pending = true;
            cap.baselinePending = true;
            cap.due = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Press with the panel closed, then open it (e.g. a waypoint) within 5 seconds. Lists\n"
                              "the large visible UI elements by control name, NEW for those that were not open\n"
                              "when you pressed; add the panel's to the list above.");
        if (!cap.lines.empty()) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Copy")) {
                std::string all;
                for (const auto& l : cap.lines) all += l + "\n";
                ImGui::SetClipboardText(all.c_str());
            }
            for (const auto& l : cap.lines) ImGui::TextDisabled("%s", l.c_str());
        }
    }
    ImGui::EndDisabled();

    ImGui::SeparatorText("Wisp harvest route");
    ImGui::Checkbox("Wisp harvest route", &cfg.WispRoute);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("A numbered walking route through the area's wisp deposits, picking the deposit\n"
                          "worth the most per step (kind weight x size, more in dense clusters).\n"
                          "Re-planned at most every 2 seconds.");
    ImGui::BeginDisabled(!cfg.WispRoute);
    ImGui::ColorEdit4("Route colour", &cfg.WispRouteColor.x, ImGuiColorEditFlags_NoInputs);
    ImGui::SetNextItemWidth(200.f);
    ImGui::SliderInt("Route stops", &cfg.WispRouteStops, 2, 48);
    static constexpr const char* kWispKinds[] = {"Vivid weight", "Primal weight", "Wild weight", "Sacred weight"};
    for (size_t i = 0; i < 4; ++i) {
        ImGui::SetNextItemWidth(200.f);
        ImGui::SliderFloat(kWispKinds[i], &cfg.WispRouteWeights[i], 0.f, 5.f, "%.1f");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("0 leaves this kind out of the route.");
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();  // Enable PathFinder

    ImGui::SeparatorText("Status");
    const auto st = overlay.paths.GetStatus(snap, cfg);
    if (!cfg.EnablePathFinder) {
        ImGui::TextDisabled("Off.");
        return;
    }
    if (!st.running) {
        ImGui::TextDisabled("Waiting for an area with something to path to.");
    } else {
        ImGui::Text("Area grid %d x %d | %s", st.gridWidth, st.gridHeight, st.busy ? "working..." : "idle");
    }
    if (st.routeWanted) ImGui::Text("Wisp route: %zu stops", st.routeStops);
    if (st.targets.empty()) {
        ImGui::TextDisabled("No targets in this area. Tick Draw Path on a landmark or room target.");
        return;
    }
    if (ImGui::BeginTable("PathTargets", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Target");
        ImGui::TableSetupColumn("Distance");
        ImGui::TableSetupColumn("Path");
        ImGui::TableHeadersRow();
        for (const auto& t : st.targets) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::ColorButton("##c", ImGui::ColorConvertU32ToFloat4(t.color),
                               ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker, ImVec2(12.f, 12.f));
            ImGui::SameLine();
            ImGui::TextUnformatted(t.name.empty() ? "(unnamed)" : t.name.c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%.0f cells", t.distance);
            ImGui::TableNextColumn();
            if (t.hidden) ImGui::TextDisabled("reached (hidden)");
            else if (t.found) ImGui::TextUnformatted("shown");
            else if (st.busy) ImGui::TextDisabled("working...");
            else ImGui::TextColored(ImVec4(1.f, 0.6f, 0.3f, 1.f), "no path (walled off?)");
        }
        ImGui::EndTable();
    }
}

// DEBUG: the quest flags read from game memory (data/QuestLog.h), to check the reader against
// the game before anything relies on it.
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

inline void DrawQuestLogTab(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay, PluginSDK::Context* ctx) {
    using namespace RadarQuest;
    ImGui::TextColored(ImVec4(1.f, 0.65f, 0.2f, 1.f), "DEBUG - experimental");
    ImGui::TextWrapped("Reads your character's quest flags straight from the game's memory: read-only, once a second, "
                       "through POE2Fixer's guarded memory reads. The SDK has no quest service, so the memory layout "
                       "(offsets) is borrowed from community projects (immo-poe, GameHelper2) and can stop matching after a "
                       "game patch. When it does, this tab says so; nothing else in the radar uses it yet.");
    ImGui::Checkbox("Read the quest log (debug)", &cfg.QuestLogDebug);
    if (!cfg.QuestLogDebug) {
        ImGui::TextDisabled("Off.");
        return;
    }
    const auto& st = overlay.questLog.Get();
    const bool ok = st.last.status == ReadStatus::Ok;

    ImGui::SeparatorText("Reader");
    const ImVec4 good(0.4f, 1.f, 0.5f, 1.f), bad(1.f, 0.45f, 0.35f, 1.f);
    ImGui::TextColored(ok ? good : bad, "Status: %s", StatusName(st.last.status));
    if (!st.last.why.empty()) ImGui::TextWrapped("%s", st.last.why.c_str());
    if (!ok && st.any) ImGui::TextDisabled("Showing the last good read.");
    if (st.corrected) ImGui::TextColored(ImVec4(1.f, 0.85f, 0.3f, 1.f), "Offsets corrected from the expected ones (see below).");
    if (st.cleared > 0)
        ImGui::TextColored(bad, "%zu flag(s) disappeared since the read before: checking the offsets again.", st.cleared);
    ImGui::Text("Character: %s | records %zu | flags set %zu", st.character.empty() ? "?" : st.character.c_str(),
                st.last.records, st.rows.size());
    if (st.last.unknownRows > 0)
        ImGui::TextDisabled("%zu flag(s) past AltRadar's quest table (the game is newer than its data).", st.last.unknownRows);
    if (ImGui::Button("Copy report")) ImGui::SetClipboardText(QuestLogReport(st).c_str());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Copies the status, offsets, check flags and quests in progress, to paste.");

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

    ImGui::SeparatorText("Check flags");
    ImGui::TextDisabled("The two tutorial flags are set on any character past its first skill gem and flask; EnteredHideout\n"
                        "once you have visited a hideout. Set means the read lines up with the game's flag table.");
    for (const char* id : {"CompletedSkillGemTutorial", "CompletedLifeFlaskTutorial", "EnteredHideout"}) {
        const bool set = overlay.questLog.Has(FlagRow(id));
        ImGui::TextColored(set ? good : ImVec4(0.7f, 0.7f, 0.7f, 1.f), "%s %s", set ? "[set]" : "[not set]", id);
    }

    ImGui::SeparatorText("Quests");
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
                                 ImVec2(0.f, 320.f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Act", ImGuiTableColumnFlags_WidthFixed, 70.f);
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

// The current campaign step on screen while the guide is on.
inline void DrawCampaignPanel(RadarRender::RadarOverlay& overlay) {
    const auto& cfg = overlay.cfg;
    if (!cfg.CampaignEnabled || !cfg.CampaignPanel) return;
    const auto& st = overlay.campaign;
    ImGui::SetNextWindowPos(ImVec2(20.f, 320.f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.6f);
    if (ImGui::Begin("Campaign##AltRadarCampaignPanel", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing
                         | ImGuiWindowFlags_NoNav)) {
        ImGui::PushTextWrapPos(360.f);
        if (st.step < 0) {
            ImGui::TextDisabled("Campaign: nothing left in the chapters switched on.");
        } else {
            const auto& step = RadarCampaign::kSteps[st.step];
            const auto* area = RadarCampaign::FindArea(step.area);
            ImGui::TextDisabled("%s - %s", RadarCampaign::kChapterNames[step.chapter], area ? area->name : step.area);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(RadarRender::RadarOverlay::CampaignColor(step.priority)), "%s",
                               step.text);
            if (*step.rewards) ImGui::Text("Rewards: %s", step.rewards);
            if (*step.guidance) ImGui::TextDisabled("%s", step.guidance);
            if (!st.hint.empty()) {
                ImGui::TextDisabled("%s", st.hint.c_str());
            } else if (step.area != st.area && !st.area.empty()) {
                const auto* next = RadarCampaign::FindArea(RadarCampaign::NextArea(st.area, step.area));
                if (next) ImGui::TextDisabled("Head to %s", next->name);
            }
        }
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
}

inline void DrawCampaignTab(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay,
                            const std::filesystem::path& pluginDir) {
    using RadarCampaignData::Priority;
    ImGui::Checkbox("Enable campaign guide", &cfg.CampaignEnabled);
    ImGui::TextDisabled("Acts 1-4 and the Interludes, from domistae's 0.5.5 route: the next step, its rewards, and a path to it\n"
                        "(red main story, yellow worth a reward, gray skippable). Progress is kept per character.");
    if (!cfg.CampaignEnabled) return;

    ImGui::SeparatorText("Chapters");
    for (int c = 0; c < RadarCampaign::kChapterCount; ++c) {
        bool on = (cfg.CampaignChapters >> c & 1) != 0;
        if (c > 0) ImGui::SameLine();
        if (ImGui::Checkbox(RadarCampaign::kChapterNames[c], &on))
            cfg.CampaignChapters = on ? (cfg.CampaignChapters | 1 << c) : (cfg.CampaignChapters & ~(1 << c));
    }

    ImGui::SeparatorText("Options");
    ImGui::Checkbox("Follow the quest log (experimental)", &cfg.CampaignUseQuestLog);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Reads which areas this character has entered from the game's quest flags (game memory,\n"
                          "read-only; see the Quest Log (Debug) tab), so the guide knows how far you are even on a new\n"
                          "install. Off: only the area you are in now and the steps you tick move it on.");
    ImGui::SameLine();
    ImGui::Checkbox("Show skippable steps", &cfg.CampaignShowSkippable);
    ImGui::Checkbox("Step on screen", &cfg.CampaignPanel);
    ImGui::SameLine();
    ImGui::Checkbox("Path to the step", &cfg.CampaignPath);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Drawn by the PathFinder (PathFinder tab), on the maps and on the ground.");

    const auto& st = overlay.campaign;
    auto progressIt = overlay.campaign.progress.find(st.character);
    ImGui::SeparatorText("Progress");
    ImGui::Text("Character: %s | area: %s", st.character.empty() ? "?" : st.character.c_str(),
                st.area.empty() ? "?" : st.area.c_str());
    if (cfg.CampaignUseQuestLog)
        ImGui::TextColored(st.usedQuestLog ? ImVec4(0.4f, 1.f, 0.5f, 1.f) : ImVec4(1.f, 0.6f, 0.3f, 1.f), "Quest log: %s",
                           st.usedQuestLog ? "read" : "not readable (see Quest Log (Debug)); using the current area only");
    if (progressIt == overlay.campaign.progress.end()) {
        ImGui::TextDisabled("Waiting for the game.");
        return;
    }
    auto& p = progressIt->second;
    bool changed = false;
    if (st.step >= 0) {
        const auto& step = RadarCampaign::kSteps[st.step];
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(RadarRender::RadarOverlay::CampaignColor(step.priority)), "Now: %s",
                           step.text);
        if (ImGui::Button("Done")) changed |= RadarCampaign::Tick(p, step.id);
        ImGui::SameLine();
    } else {
        ImGui::TextDisabled("Nothing left in the chapters switched on.");
    }
    ImGui::BeginDisabled(p.ticked.empty());
    if (ImGui::Button("Back")) changed |= RadarCampaign::Back(p);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Undoes the last step marked done. Steps behind an area you have entered stay done.");
    ImGui::SameLine();
    if (ImGui::Button("Reset this character")) ImGui::OpenPopup("ResetCampaign");
    if (ImGui::BeginPopup("ResetCampaign")) {
        ImGui::TextUnformatted("Forget this character's progress? Areas already entered move it on again.");
        if (ImGui::Button("Reset")) {
            p = {};
            changed = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // The steps of the current step's chapter (or the first chapter switched on).
    int chapter = st.step >= 0 ? RadarCampaign::kSteps[st.step].chapter : 0;
    ImGui::SeparatorText(RadarCampaign::kChapterNames[chapter]);
    if (ImGui::BeginTable("CampaignSteps", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY,
                          ImVec2(0.f, 360.f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Done", ImGuiTableColumnFlags_WidthFixed, 40.f);
        ImGui::TableSetupColumn("Step");
        ImGui::TableSetupColumn("Area");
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
            if (passed && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("Done: you have entered an area further along the route.");
            ImGui::TableNextColumn();
            const ImVec4 color = ImGui::ColorConvertU32ToFloat4(RadarRender::RadarOverlay::CampaignColor(step.priority));
            if (static_cast<int>(i) == st.step) ImGui::TextColored(color, "> %s", step.text);
            else if (done) ImGui::TextDisabled("%s", step.text);
            else ImGui::TextColored(color, "%s", step.text);
            if (ImGui::IsItemHovered() && (*step.rewards || *step.guidance))
                ImGui::SetTooltip("%s%s%s%s", *step.rewards ? "Rewards: " : "", step.rewards,
                                  *step.rewards && *step.guidance ? "\n" : "", step.guidance);
            ImGui::TableNextColumn();
            const auto* area = RadarCampaign::FindArea(step.area);
            ImGui::TextDisabled("%s", area ? area->name : step.area);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (changed) {
        RadarCampaign::Save(pluginDir, overlay.campaign.progress);
        overlay.campaign.step =
            RadarCampaign::Current(p, static_cast<unsigned>(cfg.CampaignChapters), cfg.CampaignShowSkippable);
    }
}

inline void DrawIgnoreTab(RadarData::TargetDatabase& db, UiState& ui, const std::filesystem::path& pluginDir,
                          RadarRender::RadarOverlay& overlay) {
    auto changed = [&] {
        db.RebuildIgnorePatterns();
        db.SaveIgnore(pluginDir);
        overlay.cache.InvalidatePoi();
    };
    ImGui::TextWrapped("Entities whose path matches an enabled pattern are not drawn on the radar. "
                       "* matches anything, e.g. Metadata/Chests/Barrels*.");
    if (ImGui::Button("Ignore Entity from Map")) {
        ui.pickerEntityMode = true;
        ui.pickerForIgnore = true;
        ui.pickerPoiMode = false;
        ui.pickerRoomMode = false;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click an entity to stop drawing everything with its path.");
    ImGui::SetNextItemWidth(160.f);
    ImGui::InputTextWithHint("##ignoreName", "name", ui.ignoreNewName, IM_ARRAYSIZE(ui.ignoreNewName));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(420.f);
    ImGui::InputTextWithHint("##ignorePattern", "path pattern", ui.ignoreNewPattern,
                             IM_ARRAYSIZE(ui.ignoreNewPattern));
    ImGui::SameLine();
    ImGui::BeginDisabled(ui.ignoreNewPattern[0] == '\0');
    if (ImGui::Button("Add")) {
        db.AddIgnore(ui.ignoreNewName, ui.ignoreNewPattern);
        ui.ignoreNewName[0] = ui.ignoreNewPattern[0] = '\0';
        changed();
    }
    ImGui::EndDisabled();

    if (!ImGui::BeginTable("ignore", 4, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg
                                            | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoHostExtendX))
        return;
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 24.f);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, 180.f);
    ImGui::TableSetupColumn("Pattern", ImGuiTableColumnFlags_WidthFixed, 520.f);
    ImGui::TableSetupColumn("Del", ImGuiTableColumnFlags_WidthFixed, 30.f);
    ImGui::TableHeadersRow();
    for (size_t i = 0; i < db.ignoreEntries.size(); ++i) {
        auto& e = db.ignoreEntries[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        if (ImGui::Checkbox("##en", &e.enabled)) changed();
        ImGui::TableSetColumnIndex(1);
        ImGui::TextUnformatted(e.name.c_str());
        ImGui::TableSetColumnIndex(2);
        char buf[256];
        strncpy_s(buf, e.path.c_str(), sizeof(buf) - 1);
        ImGui::SetNextItemWidth(-1.f);
        if (ImGui::InputText("##pattern", buf, sizeof(buf))) e.path = buf;
        if (ImGui::IsItemDeactivatedAfterEdit()) changed();
        ImGui::TableSetColumnIndex(3);
        PushPoiActionButtonStyle();
        CenterCursorForCell(22.f, 20.f);
        const bool remove = DrawTrashButton("##delete", ImVec2(22.f, 20.f));
        PopPoiActionButtonStyle();
        ImGui::PopID();
        if (remove) {
            db.ignoreEntries.erase(db.ignoreEntries.begin() + static_cast<std::ptrdiff_t>(i));
            changed();
            break;
        }
    }
    if (db.ignoreEntries.empty()) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(1);
        ImGui::TextDisabled("Nothing ignored");
    }
    ImGui::EndTable();
}

inline void DrawLandmarksTab(RadarData::RadarConfig& cfg, RadarData::TargetDatabase& db,
                             UiState& ui, const PluginSDK::Snapshot& snap,
                             const std::filesystem::path& pluginDir,
                             RadarRender::RadarOverlay& overlay) {
    if (ImGui::Checkbox("Landmarks / POI", &cfg.ShowImportantPOI)) {
        overlay.cache.InvalidatePoi();
        if (!cfg.ShowImportantPOI) overlay.cache.pois.Clear();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Show or hide curated landmarks and custom picked map targets on the overlay.");
    ImGui::SameLine(0.f, 8.f);
    ImGui::Checkbox("Text Background", &cfg.EnablePOIBackground);

    if (ImGui::Button("Add Landmark from Map", ImVec2(0, 0))) {
        ui.pickerPoiMode = true;
        ui.pickerEntityMode = false;
        ui.pickerRoomMode = false;
    }
    ImGui::SameLine();
    if (ImGui::Button("Add Entity from Map", ImVec2(0, 0))) {
        ui.pickerEntityMode = true;
        ui.pickerPoiMode = false;
        ui.pickerRoomMode = false;
    }
    ImGui::SameLine();
    if (ImGui::Button("Add Room from Map", ImVec2(0, 0))) {
        ui.pickerRoomMode = true;
        ui.pickerPoiMode = false;
        ui.pickerEntityMode = false;
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Open the large map, then click a room to mark the centre of every room like it.");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(260.f);
    ImGui::InputTextWithHint("##landmarkSearch", "Search loaded landmarks...",
                             ui.landmarkSearch, IM_ARRAYSIZE(ui.landmarkSearch));

    const std::string currentArea = ResolveCurrentAreaKey(snap, db);
    const std::string currentSection = ResolveCurrentAreaSection(db, currentArea);
    const std::string landmarkSearch = ui.landmarkSearch;

    ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, 12.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.f, 2.f));
    ImGui::BeginChild("##poiTree", ImVec2(0, 0), false, ImGuiWindowFlags_AlwaysVerticalScrollbar);
    DrawCustomTreeSection(db, currentArea, ui, overlay, pluginDir, landmarkSearch);
    DrawAreaTreeSection(db, "Endgame", "Endgame", currentArea, currentSection == "Endgame",
                        ui, overlay, pluginDir, landmarkSearch);
    DrawAreaTreeSection(db, "Acts (Level < 65)", "Acts", currentArea, currentSection != "Endgame",
                        ui, overlay, pluginDir, landmarkSearch);
    DrawRoomTargetSection("Room Targets (Level < 65)", "Acts", ui, overlay, pluginDir, currentArea);
    DrawRoomTargetSection("Room Targets Endgame", "Endgame", ui, overlay, pluginDir, currentArea);
    if (const auto missing = overlay.roomTargets.Missing(RadarData::RoomTargetStore::WildwoodTargets());
        !missing.empty() && ImGui::Button(("Add Wildwood room targets (" + std::to_string(missing.size()) + ")").c_str())) {
        overlay.roomTargets.targets.insert(overlay.roomTargets.targets.end(), missing.begin(), missing.end());
        SaveRoomTargets(overlay, pluginDir);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);

    DrawEditTargetModal(ui, db, pluginDir, overlay, currentArea);
    DrawEditRoomModal(ui, overlay, pluginDir, currentArea);
}

inline void DrawSettings(RadarRender::RadarOverlay& overlay, UiState& ui,
                         PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap,
                         const std::filesystem::path& pluginDir) {
        if (ImGui::BeginTabBar("AltRadarTabs")) {
        if (ImGui::BeginTabItem("General Settings")) {
            DrawGeneralTab(overlay.cfg, ui, overlay, ctx, snap);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Display Rules")) {
            DrawDisplayRulesTab(overlay.cfg, overlay.icons, ui, ctx, snap, pluginDir);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Landmarks")) {
            DrawLandmarksTab(overlay.cfg, overlay.targets, ui, snap, pluginDir, overlay);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("PathFinder")) {
            DrawPathFinderTab(overlay.cfg, overlay, snap);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Ignore")) {
            DrawIgnoreTab(overlay.targets, ui, pluginDir, overlay);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("RuneShape")) {
            DrawRuneShapeTab(overlay.cfg, overlay.icons, ctx);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Campaign")) {
            DrawCampaignTab(overlay.cfg, overlay, pluginDir);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Quest Log (Debug)")) {
            DrawQuestLogTab(overlay.cfg, overlay, ctx);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    DrawShapePicker(ui);
    DrawRulePicker(ui, ctx, snap, overlay.icons);
    SaveDisplayRulesIfDirty(ui, overlay.icons, pluginDir);
}

} // namespace RadarUi
