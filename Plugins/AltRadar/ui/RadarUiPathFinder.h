#pragma once

// PathFinder tab: every global path setting and what the path finder is doing right now.

#include "ui/RadarUiCommon.h"

namespace RadarUi {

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

} // namespace RadarUi
