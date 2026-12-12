#pragma once

// Landmarks tab: the built-in and player landmarks by view (Here, Acts, Endgame, Mine, Rooms), their
// edit windows, and room targets. Writes config/targets/user.json, overrides.json and rooms.json.

#include "ui/RadarUiMarkers.h"

namespace RadarUi {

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

// An area's tree node and, when open, its landmark table; `count` is how many show.
inline bool DrawAreaNode(RadarData::TargetDatabase& db, const std::string& areaKey, const std::string& label, int count,
                         bool isCurrent, bool defaultOpen, UiState& ui, RadarRender::RadarOverlay& overlay,
                         const std::filesystem::path& pluginDir, bool userOnly, std::string_view search,
                         std::string_view globalSource) {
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

inline bool DrawAreaSubNode(RadarData::TargetDatabase& db, const std::string& areaKey,
                            const std::string& label, bool isCurrent, bool defaultOpen,
                            UiState& ui, RadarRender::RadarOverlay& overlay,
                            const std::filesystem::path& pluginDir,
                            bool userOnly = false,
                            std::string_view search = {},
                            std::string_view globalSource = {}) {
    const int count = CountMatchingTargets(db, areaKey, userOnly, search, globalSource);
    if (count == 0) return false;
    return DrawAreaNode(db, areaKey, label, count, isCurrent, defaultOpen, ui, overlay, pluginDir, userOnly, search,
                        globalSource);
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

// ---------------------------------------------------------------------------
// Landmarks: one view at a time instead of one long tree.
//   Here     - the area you are in: its landmarks, the ones for every area, its room targets
//   Acts     - by act, areas in the order the campaign visits them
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

// Where the campaign first goes to an area: its chapter (RadarCampaign::kChapterNames; -1 not on
// the route) and the step's place in the route, to list areas in the order they are played.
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


// An area of the Acts or Endgame view, labelled, placed and counted once per frame: the sort and
// the grouping read these instead of rebuilding labels and recounting in every comparison.
struct AreaRow {
    const std::string* key = nullptr;
    std::string label;
    RouteSpot spot;
    int count = 0;
};

// The areas of `section` that have landmarks to show.
inline std::vector<AreaRow> CollectAreaRows(const RadarData::TargetDatabase& db, const std::vector<std::string>& areas,
                                            std::string_view section) {
    std::vector<AreaRow> rows;
    rows.reserve(areas.size());
    for (const auto& a : areas) {
        const int n = CountMatchingTargets(db, a, false, {}, section);
        if (n > 0) rows.push_back({&a, LandmarkAreaLabel(db, a), RouteSpotOf(a), n});
    }
    return rows;
}

inline void DrawAreaRow(RadarData::TargetDatabase& db, const AreaRow& row, const std::string& currentArea,
                        std::string_view section, UiState& ui, RadarRender::RadarOverlay& overlay,
                        const std::filesystem::path& pluginDir) {
    const bool current = !currentArea.empty() && RadarData::AreaKeysEqual(*row.key, currentArea);
    const std::string label = current ? ICON_FA_LOCATION_DOT "  " + row.label : row.label;
    DrawAreaNode(db, *row.key, label, row.count, current, current, ui, overlay, pluginDir, false, {}, section);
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
    const auto areas = CollectAreasForSection(db, "Acts");
    auto rows = CollectAreaRows(db, areas, "Acts");
    std::stable_sort(rows.begin(), rows.end(), [](const AreaRow& a, const AreaRow& b) { return a.spot.order < b.spot.order; });
    if (!db.actsGlobalTargets.empty()) {
        ImGui::SetNextItemOpen(false, ImGuiCond_Once);
        DrawAreaSubNode(db, "*", "Every campaign area", false, false, ui, overlay, pluginDir, false, {}, "Acts");
    }
    const int currentChapter = RouteSpotOf(RadarData::NormalizeAreaKey(currentArea)).chapter;
    for (int g = 0; g <= RadarCampaign::kChapterCount; ++g) {  // the chapters as played, then the rest
        const int chapter = g < RadarCampaign::kChapterCount ? RadarCampaign::kChapterOrder[g] : -1;
        std::vector<const AreaRow*> inGroup;
        for (const auto& row : rows)
            if (row.spot.chapter == chapter) inGroup.push_back(&row);
        if (inGroup.empty()) continue;
        ImGui::PushID(chapter);
        const char* title = chapter >= 0 ? RadarCampaign::kChapterNames[chapter] : "Other areas";
        const bool open = DrawPoiCategoryHeader("group", title, chapter == currentChapter);
        if (open) {
            for (const auto* row : inGroup) DrawAreaRow(db, *row, currentArea, "Acts", ui, overlay, pluginDir);
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
}

inline void DrawLandmarksEndgame(RadarData::TargetDatabase& db, const std::string& currentArea, UiState& ui,
                                 RadarRender::RadarOverlay& overlay, const std::filesystem::path& pluginDir) {
    const auto areas = CollectAreasForSection(db, "Endgame");
    auto rows = CollectAreaRows(db, areas, "Endgame");
    std::sort(rows.begin(), rows.end(), [](const AreaRow& a, const AreaRow& b) { return a.label < b.label; });
    if (!db.endgameGlobalTargets.empty())
        DrawAreaSubNode(db, "*", "Every map", false, false, ui, overlay, pluginDir, false, {}, "Endgame");
    for (const auto& row : rows) DrawAreaRow(db, row, currentArea, "Endgame", ui, overlay, pluginDir);
    if (rows.empty() && db.endgameGlobalTargets.empty()) PluginUi::Hint("No endgame landmarks.");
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

} // namespace RadarUi
