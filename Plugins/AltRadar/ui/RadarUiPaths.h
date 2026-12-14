#pragma once

// Paths tab: every global path setting and what the PathFinder is doing right now. The paths
// that belong to a league (best Runeshape, wisp route) are set on the Leagues tab.

#include "ui/RadarUiCommon.h"

namespace RadarUi {

inline void DrawPathsTab(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay,
                         const PluginSDK::Snapshot& snap) {
    using namespace PluginUi;
    TwoColumns("##pathCols", [&] {
        Card("##pfMain", ICON_FA_ROUTE, "PathFinder",
             "Walking paths to landmarks and room targets with Draw Path ticked (Landmarks tab), to the best\n"
             "Runeshape and through wisp deposits (Leagues tab) and to the campaign step. Worked out in the background.", [&] {
            Check("Draw paths", "pathFinder", &cfg.EnablePathFinder);
        });
        ImGui::BeginDisabled(!cfg.EnablePathFinder);
        Card("##pfPaths", ICON_FA_LOCATION_DOT, "Paths", nullptr, [&] {
            const LabelColumn col({"Hide within"});
            SliderIntRow(col, "Hide within", "##pathHideWithin", &cfg.PathHideWithin, 0, 100,
                         cfg.PathHideWithin == 0 ? "never" : "%d cells",
                         "Hide a path once you come this close to its end; it stays hidden in this area\n"
                         "until you click it in Now.");
            Check("Paths to every landmark", "pathUntracked", &cfg.PathUntrackedLandmarks,
                  "Off: landmark paths go only to bosses, rewards and waypoints the radar sees you finish\n"
                  "(and then go away), and to the ways into the next areas. On: also to every other landmark\n"
                  "with Draw Path ticked (Crop Circle, the Gallows, Interlude rewards, landmarks you added).");
            Check("Paths to every exit", "pathExits", &cfg.PathToExits,
                  "A path to each exit of the area the radar can see, labelled with where it leads\n"
                  "(\"To: The Grelwood\"; \"Exit\" when that is not a campaign area).");
            ImGui::SameLine();
            ImGui::BeginDisabled(!cfg.PathToExits);
            Swatch("##exitPathColour", cfg.ExitPathColor);
            ImGui::EndDisabled();
        });
        ImGui::EndDisabled();
    }, [&] {
        ImGui::BeginDisabled(!cfg.EnablePathFinder);
        Card("##pfLook", ICON_FA_PALETTE, "Look", nullptr, [&] {
            const LabelColumn col({"Colour", "Line", "Line width", "Opacity", "Arrows", "Arrow size", "Arrow spacing",
                                   "Arrow speed"});
            col.Row("Colour");
            Combo("##pathColorMode", cfg.PathColorMode, {"The target's", "One per path", "One for all"});
            Tip("The target's: each path in its landmark's or marker's colour. One per path: each its own,\n"
                "told apart where paths run side by side. One for all: the colour beside it.");
            if (cfg.PathColorMode == 2) {
                ImGui::SameLine();
                Swatch("##pathColour", cfg.PathColor);
            }
            col.Row("Line");
            Combo("##pathLineStyle", cfg.PathLineStyle, {"Solid", "Dashed", "Dotted"});
            SliderFloatRow(col, "Line width", "##pathWidth", &cfg.PathLineWidth, 0.5f, 3.f, "x%.1f");
            SliderFloatRow(col, "Opacity", "##pathOpacity", &cfg.PathOpacity, 0.1f, 1.f, "%.2f",
                           "The paths, their arrows and the light pillars on the ground; the wisp route too.");
            Check("Dark edge", "pathOutline", &cfg.PathOutline, "A dark edge along the line and arrows, so they read on any ground.");
            Check("Moving arrows along the path", "pathArrows", &cfg.PathArrows);
            ImGui::BeginDisabled(!cfg.PathArrows);
            col.Row("Arrows");
            Combo("##pathArrowShape", cfg.PathArrowShape, {"Arrowhead", "Chevron", "Dot"});
            SliderFloatRow(col, "Arrow size", "##arrowSize", &cfg.PathArrowSize, 0.5f, 3.f, "x%.1f");
            SliderIntRow(col, "Arrow spacing", "##arrowSpacing", &cfg.PathArrowSpacing, 12, 80, "%d px");
            SliderIntRow(col, "Arrow speed", "##arrowSpeed", &cfg.PathArrowSpeed, 0, 120,
                         cfg.PathArrowSpeed == 0 ? "still" : "%d px/s");
            ImGui::EndDisabled();
        });

        Card("##pfGround", ICON_FA_SHOE_PRINTS, "On the ground",
             "Also draws the paths on the ground around you while the large map is closed. They hide\n"
             "under the waypoint map (Setup > Diagnostics > Game panels).", [&] {
            Check("Paths on the ground", "pathGround", &cfg.PathInWorld);
            ImGui::BeginDisabled(!cfg.PathInWorld);
            const LabelColumn col({"Range"});
            SliderIntRow(col, "Range", "##groundRange", &cfg.PathGroundRange, 60, 500, "%d cells",
                         "How much of each path, from you, is drawn on the ground.");
            Check("Light pillars on targets", "pathBeacons", &cfg.PathBeacons);
            ImGui::EndDisabled();
        });
        ImGui::EndDisabled();
    });

    PluginUi::BeginCard("##pfStatus");
    Heading(ICON_FA_CIRCLE_INFO, "Now",
            "What the PathFinder is doing in this area. A path goes once you reach its end (Hide within);\n"
            "click shown or hidden to hide or bring back a path until you leave the area.");
    const auto st = overlay.paths.GetStatus(snap);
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
            ImGui::PushID(&t);
            const bool hidden = t.hidden;
            ImGui::PushStyleColor(ImGuiCol_Text, hidden    ? pal.TextDisabled
                                                 : t.found ? pal.Success
                                                 : st.busy ? pal.TextDisabled
                                                           : pal.Warning);
            const char* state = hidden ? "hidden" : t.found ? "shown" : st.busy ? "working..." : "no path (walled off?)";
            if (ImGui::Selectable(state, false, ImGuiSelectableFlags_None, ImGui::CalcTextSize(state)))
                overlay.paths.ToggleHidden(t.key, t.gridX, t.gridY);
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(hidden ? "Show this path again" : "Hide this path");
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    PluginUi::EndCard();
}

} // namespace RadarUi
