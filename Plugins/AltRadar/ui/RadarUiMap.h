#pragma once

// Map tab: what the radar draws on the minimap and the large map, and when it steps aside.

#include "ui/RadarUiCommon.h"

namespace RadarUi {

inline void DrawMapTab(RadarData::RadarConfig& cfg) {
    using namespace PluginUi;
    TwoColumns("##mapCols", [&] {
        Card("##gRadar", ICON_FA_SATELLITE_DISH, "Radar", nullptr, [&] {
            Check("Show the radar", "overlayEnabled", &cfg.OverlayEnabled,
                  "AltRadar's markers, terrain and paths on the minimap and the large map.");
            ImGui::BeginDisabled(!cfg.OverlayEnabled);
            Check("Enemies on the minimap", "miniEnemies", &cfg.DrawMiniMapEntities,
                  "Off: monsters show on the large map only.");
            Check("Edge arrows on the minimap", "edgeMini", &cfg.EdgeIndicatorMinimap,
                  "An arrow at the map's edge for a marked target outside the minimap.");
            Check("Edge arrows on the large map", "edgeLarge", &cfg.EdgeIndicatorLargemap);
            Check("Lines to where rares and bosses are going", "headingLines", &cfg.HeadingLines,
                  "From each of the 12 nearest rare and unique monsters: red with a dot to the target of the skill it is\n"
                  "using, yellow with a ring to where it is walking.");
            Check("Keep labels apart", "labelsApart", &cfg.KeepLabelsApart,
                  "A name that would cover another on the map moves to the nearest free line above or below.");
            const LabelColumn col({"Markers on the minimap", "Markers on the large map"});
            SliderFloatRow(col, "Markers on the minimap", "##miniScale", &cfg.MiniMapMarkerScale, 0.5f, 2.5f, "%.1fx",
                           "Every marker's size on the minimap, times the size its rule gives it.");
            SliderFloatRow(col, "Markers on the large map", "##largeScale", &cfg.LargeMapMarkerScale, 0.5f, 2.5f, "%.1fx",
                           "Every marker's size on the large map, times the size its rule gives it.");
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
    }, [&] {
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

        Card("##gPerf", ICON_FA_GAUGE_HIGH, "Performance",
             "Lower these if frames get slow: POE2Fixer turns a plugin off when its frame stays over 50 ms.\n"
             "Setup > Diagnostics > Frame times shows how long the radar takes.", [&] {
            Check("Only entities near you", "networkBubble", &cfg.HideOutsideNetworkBubble,
                  "Skip entities outside the game's network bubble (the ones the server is not updating).");
            Check("Far chests and rares (experimental)", "farEntities", &cfg.FarEntityScan,
                  "Reads the game's list of far entities from memory, at most 2 ms a frame, and shows chests,\n"
                  "shrines and rare or unique monsters from it, faded: the server is not updating them, so a\n"
                  "chest may already be open or a monster moved or dead. Entity landmarks are found from\n"
                  "across the map too. Setup > Diagnostics > Far entities shows what it found and its cost.");
            const LabelColumn col({"Most markers", "Refresh every"});
            SliderIntRow(col, "Most markers", "##maxEntities", &cfg.MaxEntitiesDrawn, 64, 2048, "%d",
                         "The most monster and chest markers drawn at once.");
            SliderIntRow(col, "Refresh every", "##entityInterval", &cfg.EntityUpdateIntervalMs, 0, 250, "%d ms",
                         "How often markers are updated. Higher is cheaper; 33 ms is 30 times a second.");
        });
    });
}

} // namespace RadarUi
