#pragma once

// Every player setting (config/settings.json): the fields, their defaults, load and save. Old key
// names are still read, so settings from earlier versions carry over.

#include "FileIo.h"
#include "Hotkeys.h"
#include "ValuableDrops.h"
#include "RadarLog.h"
#include "RadarTypes.h"

#include <algorithm>
#include <array>
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>

#include "../third_party/json.hpp"

namespace RadarData {

enum class TerrainRenderStyle : int {
    Texture = 0,
    DotMatrix = 1,
    TextureAndDotMatrix = 2,
};

inline int SanitizeBoundaryEdgeThickness(int thickness) {
    return std::clamp(thickness, 1, 3);
}

enum class MapLayerProjectionMode : int {
    NativeSdk = 0,
    Unified2D = 1,
};

inline Rgba8 ParseRgbString(const std::string& s, Rgba8 fallback = {}) {
    int r = fallback.r, g = fallback.g, b = fallback.b;
    if (sscanf_s(s.c_str(), "%d, %d, %d", &r, &g, &b) >= 3
        || sscanf_s(s.c_str(), "%d,%d,%d", &r, &g, &b) >= 3)
        return Rgba8{static_cast<uint8_t>(r), static_cast<uint8_t>(g),
                     static_cast<uint8_t>(b), fallback.a};
    return fallback;
}

struct RadarConfig {

    bool  OverlayEnabled = true;
    bool  EnablePerfTimingCapture = false;  // Diagnostics "Record frame times"; not saved
    bool  DrawWhenNotInHideoutOrTown = true;
    bool  DrawWhenNotPaused = true;
    bool  HideWhenNotForeground = true;
    bool  EnableUiBlockerDetection = true;
    bool  HideOutsideNetworkBubble = false;
    bool  FarEntityScan = false;  // experimental: far chests, shrines, rares and landmarks (data/FarEntityScan.h)
    bool  DrawWalkableMap = true;
    bool  DrawMiniMapEntities = true;
    float MiniMapMarkerScale = 1.f;    // every marker's size on the minimap, times its rule's size
    float LargeMapMarkerScale = 1.f;   // the same on the large map
    bool  ShowBoundaryEdges = false;
    int   WalkableMapBorderThickness = 1;
    TerrainRenderStyle TerrainStyle = TerrainRenderStyle::Texture;
    int   DotCellStep = 2;
    float DotSize = 1.5f;
    bool  ShowPlayerNames = false;
    int   PlayerNameStyle = 0;          // 0 = character name, 1 = the word "Player"
    float PlayerNameTextScale = 1.f;
    bool  PlayerNameIncludeSelf = false;
    bool  OwnColours = true;            // AltRadar's palette in its settings; off follows the POE2Fixer theme
    bool  ScaleWispsBySize = true;
    bool  ScanFarWisps = false;   // read sleeping entities where wisps are, so far deposits show (costly)
    bool  TrackAzmeriSpirits = true;  // free spirits from the game's awake-entity map (data/AzmeriSpirits.h)
    int   EntityUpdateIntervalMs = 33;  // at most this often: full snapshot + entity marker rebuild
    bool  ShowWispCounter = true;
    bool  EnablePathFinder = true;     // draw the way to targets marked Draw Path
    int   PathColorMode = 0;           // 0 the target's colour, 1 a colour per path, 2 PathColor for every path
    ImVec4 PathColor{1.f, 170.f / 255.f, 40.f / 255.f, 1.f};
    bool  RuneShapePathToBest = false; // path to the best-weighted Runeshape(s)
    bool  PathArrows = true;           // animated arrows along paths and the wisp route
    bool  PathInWorld = true;          // also draw paths on the ground while the large map is closed
    int   PathHideWithin = 20;         // hide a target's path within this many cells of it (0 = never)
    float PathLineWidth = 1.f;         // path line and arrow size, x the built-in width
    float PathOpacity = 1.f;           // paths, their arrows and light pillars (0.1-1)
    int   PathLineStyle = 0;           // 0 solid, 1 dashed, 2 dotted
    bool  PathOutline = true;          // a dark edge along the line and arrows
    int   PathArrowShape = 0;          // 0 filled arrowhead, 1 open chevron, 2 dot
    float PathArrowSize = 1.f;         // arrows, x the line width's size
    int   PathArrowSpacing = 28;       // px between arrows on the maps (x1.7 on the ground)
    int   PathArrowSpeed = 30;         // px a second the arrows drift (0 = still)
    int   PathGroundRange = 250;       // cells of each path drawn on the ground
    bool  PathBeacons = true;          // a light pillar on each target in view (ground paths)
    bool  PathToExits = false;         // a path to every exit of the area, labelled with where it leads
    bool  PathUntrackedLandmarks = false;  // also path landmarks nothing marks done (LandmarkPathEnds)
    // Ground paths hide while a visible UI element whose control name starts with one of these
    // (comma-separated) covers 40%+ of the screen. visual_pin_layout is the waypoint map's pin layer
    // (inside map_control), from a capture in game; map_control itself is not used, as it may also
    // be there with the map closed.
    std::string PathHidePanels = "visual_pin_layout";
    // More panels the radar hides under, by control name (comma-separated), on top of the built-in
    // ones (ui/UiBlockerDetector.h): for a panel a game patch added or renamed.
    std::string RadarHidePanels;
    // The campaign step and wisp counter windows: unlocked they have a title bar (with POE2Fixer's
    // gear menu) and can be dragged; locked they are fixed, without a title bar, and clicks go
    // through them to the game.
    bool  CampaignPanelLocked = false;
    bool  WispCounterLocked = false;
    bool  MapContentPanel = true;      // window: the encounters this map has (data/MapContent.h)
    bool  MapContentLocked = false;
    bool  HeadingLines = false;        // lines to where rares and bosses are going (data/Heading.h)
    bool  IncursionCrystals = true;    // the crystals' order and count (data/Incursion.h)
    bool  IncursionPath = false;       // a path to the next one
    bool  IncursionBenches = true;     // what each Temple workbench does
    bool  BreachPreview = true;        // where a Breach should be, before it comes into range
    bool  SupplyPreview = true;        // the same for the Conquerors' supply chests and Abyss pits, told by
    bool  AbyssPitPreview = true;      // the scenery around them (data/MapDecor.h)
    ImVec4 WispRouteColor{64.f / 255.f, 224.f / 255.f, 208.f / 255.f, 1.f};
    ImVec4 ExitPathColor{90.f / 255.f, 200.f / 255.f, 255.f / 255.f, 1.f};
    bool  OffsetRepair = true;         // check the plugin's own memory offsets, find moved ones (data/OffsetRepair.h)
    bool  QuestLogDebug = false;       // DEBUG: read the quest flags from game memory (data/QuestLog.h)
    bool  CampaignEnabled = false;     // the campaign guide (data/CampaignGuide.h)
    int   CampaignChapters = 0x7F;     // bit per chapter (RadarCampaign::kChapterNames)
    bool  CampaignUseQuestLog = true;  // the areas entered, from the quest flags (game memory)
    int   CampaignDetail = 1;          // RadarCampaign::Detail: main story, + reward steps, everything
    bool  CampaignXp = true;           // level against the area level in the step window
    bool  CampaignTips = true;         // the zone's way-finding tip in the step window
    bool  CampaignErrands = true;      // what to hand in or take in town, and rewards left behind
    bool  CampaignPanel = true;        // the current step on screen
    bool  CampaignPath = true;         // the path to the current step (needs the PathFinder)
    // Step colours (text and path), from the Okabe-Ito colour-blind-safe palette lightened for dark
    // ground, and apart from the exit (sky blue), wisp (turquoise) and landmark (yellow) paths.
    ImVec4 CampaignMainColor{235.f / 255.f, 105.f / 255.f, 25.f / 255.f, 1.f};
    ImVec4 CampaignRewardColor{220.f / 255.f, 130.f / 255.f, 190.f / 255.f, 1.f};
    ImVec4 CampaignSkippableColor{155.f / 255.f, 155.f / 255.f, 155.f / 255.f, 1.f};
    Hotkeys::Chords HotkeyChords{};
    bool  ShiftIdentifies = false;  // Shift clicks "Identify Items" in an NPC's dialogue (data/IdentifyShortcut.h)
    // Valuable drops (render/DropMarkers.h): worth at least DropMinValue of DropUnit.
    bool  ValuableDrops = true;
    float DropMinValue = 1.f;
    int   DropUnit = Drops::kDivine;
    bool  DropAllUniques = true;        // every unique, whatever its price
    bool  DropLabels = true;            // name and value on the large map (minimap: top tier only)
    bool  DropPath = false;             // a path to the most valuable drop (needs the PathFinder)
    ImVec4 DropColor{1.f, 1.f, 1.f, 1.f};
    ImVec4 DropUniqueColor{175.f / 255.f, 96.f / 255.f, 37.f / 255.f, 1.f};  // the game's unique colour    // all unbound until the player picks keys (Setup > Hotkeys)
    bool  WispRoute = false;           // harvest route through the area's wisp deposits
    int   WispRouteStops = 16;
    std::array<float, 4> WispRouteWeights{1.f, 1.f, 1.f, 1.f};  // Vivid, Primal, Wild, Sacred; 0 = skip
    // The Expedition planner (render/ExpeditionOverlay.h). Values are in chaos, like the host's prices.
    bool  ExpeditionPlanner = false;
    bool  ExpeditionInfo = true;            // charges, reach and plan window
    bool  ExpeditionInfoLocked = false;
    bool  ExpeditionRewards = false;        // the rewards list window
    bool  ExpeditionRewardsLocked = false;
    bool  ExpeditionRewardsAll = false;     // every reward seen in the area, not only this encounter's
    bool  ExpeditionOnGround = true;        // the next planned charges on the ground
    int   ExpeditionGroundSteps = 3;        // how many of them
    float ExpeditionGroundRange = 150.f;    // within this many cells of the player
    // By RadarExpedition::Reward, defaults RadarExpedition::kDefaultWorth (the self-test checks they match).
    std::array<float, 38> ExpeditionWorth{90.f, 10.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 6.55f, 3.25f, 1.62f,
                                          24.f, 7.4f, 5.f, 40.f, 1.f, 60.f, 22.3f,
                                          20.f, 10.5f, 3.f, 5.f, 10.f, 2.f, 60.f, 60.f, 10.f, 120.f, 5.f, 10.f,
                                          10.f, 60.f, 1.f, 10.f, 1.f, 1.f, 1.f, 1.f};
    float ExpeditionPriceScale = 1.f;       // what a chaos of a monolith's price counts for beside those worths
    float ExpeditionWaveScale = 1.f;        // what a monolith's monster waves count for (1 = AutoExpedition's table)
    float ExpeditionRuneWeightValue = 1.f;  // a Runeshape's rune weight point, in chaos
    float ExpeditionRemnantValue = 1.f;     // a remnant without an avoided mod (AutoExpedition's relic worth)
    float ExpeditionMinValue = 0.f;         // targets worth less are left out
    float ExpeditionMapThreshold = 0.f;     // the rewards window's FARM / SKIP verdict, chaos; 0 = off
    std::vector<std::string> ExpeditionAvoidMods;  // remnant mod ids no blast may set off
    ImVec4 ExpeditionPlanColor{1.f, 150.f / 255.f, 40.f / 255.f, 1.f};
    ImVec4 ExpeditionBlastColor{1.f, 220.f / 255.f, 90.f / 255.f, 1.f};
    // The Snipe timing bar (Misc tab; data/SnipeTiming.h, render/SnipeBar.h).
    bool  SnipeBar = false;
    int   SnipeBarPlacement = 0;        // RadarSnipe::Placement
    float SnipeBarOffsetMs = 0.f;       // moves the window, to match what the game does
    float SnipeBarManualAttackMs = 1000.f;  // used when the game gives no attack time
    int   SnipeBarLearnedAnimation = 0;  // Snipe's channel animation as learnt on the Misc tab; 0 = not learnt
    bool  SnipeBarAutoPlace = true;     // place the window from the game's verdicts on each release
    bool  SnipeBarGameWindow = true;    // read the game's own window state while channelling (data/SnipeGameWindow.h)
    bool  SnipeBarCalibrated = false;   // and they have placed it:
    float SnipeBarCalibratedMs = 0.f;   // its start, ms after full charge
    std::string SnipeBarMemorySpeed;    // the attack speed's place in memory, once found (RadarSnipe::Encode); empty = none
    // How the bar looks and where it shows; the Misc tab's "Reset look" puts back these defaults.
    struct SnipeLook {
        int    Anchor = 1;                 // 0 above your character, 1 fixed on screen
        bool   Locked = true;              // unlocked: shown all the time, and dragged into place
        float  X = 0.5f, Y = 0.62f;        // fixed: the bar's centre, as a share of the screen
        float  Above = 140.f;              // above your character: px over your feet, before scaling
        float  Width = 220.f, Height = 10.f;
        float  Rounding = 3.5f;            // corner radius, px before scaling
        float  Scale = 1.f;
        bool   ScaleWithResolution = true;  // sizes are for 1080p
        bool   Frame = true;
        bool   Tick = true;                // full charge
        int    Text = 2;                   // 0 none, 1 the result, 2 the result and the time to the window
        float  TextSize = 14.f;
        bool   TextShadow = true;
        bool   Fade = true;
        float  ResultMs = 900.f;           // how long the bar stays after a release
        bool   InTowns = false, InHideouts = false;
        ImVec4 ChargeColor{0.88f, 0.88f, 0.88f, 0.9f};
        ImVec4 WindowColor{0.25f, 0.85f, 0.35f, 1.f};
        ImVec4 LateColor{0.92f, 0.31f, 0.24f, 1.f};
        ImVec4 BackColor{0.f, 0.f, 0.f, 0.67f};
        ImVec4 FrameColor{1.f, 1.f, 1.f, 0.35f};
        ImVec4 TextColor{0.95f, 0.95f, 0.95f, 1.f};
    };
    SnipeLook Snipe;
    bool  SnipeBarRecord = false;       // logs/snipe_timing.csv, for checking the timing; not saved
    bool  SnipeBarFindMemory = false;   // logs/snipe_memory.txt (data/SnipeMemoryFinder.h); not saved
    bool  ShowImportantPOI = true;
    bool  DrawPoiIcons = false;
    bool  EnablePOIBackground = true;
    bool  RuneShapeShowWeights = false;
    bool  RuneShapeMarkCarried = true;  // "Opulent", "Power" by a monolith that can carry it on
    bool  KeepLabelsApart = true;       // map labels move off each other (data/LabelSpots.h)
    int   RuneShapeMinimumWeight = 0;
    bool  EdgeIndicatorMinimap = true;
    bool  EdgeIndicatorLargemap = true;
    bool  UseLegacyClassifier = false;
    ImVec4 TextureInteriorColor{0.46f, 0.46f, 0.46f, 0.7f};
    ImVec4 TextureWallEdgeColor{60.0f / 255.0f, 220.0f / 255.0f, 1.0f, 180.0f / 255.0f};
    ImVec4 DotMatrixFillColor{0.46f, 0.46f, 0.46f, 0.7f};
    int   MaxEntitiesDrawn = 512;
    ImVec2 MainMenuSize{900.f, 600.f};

    void Load(const std::filesystem::path& pluginDir) {
        const auto path = pluginDir / "config" / "settings.json";
        if (!std::filesystem::exists(path)) return;
        std::ifstream in(path);
        if (!in.is_open()) return;
        nlohmann::json j;
        try {
            in >> j;
        } catch (const std::exception& ex) {
            RadarLog::Instance().Warn(std::string("settings.json parse failed; using defaults: ") + ex.what());
            BackupUnreadableFile(path);
            return;
        } catch (...) {
            RadarLog::Instance().Warn("settings.json parse failed; using defaults");
            BackupUnreadableFile(path);
            return;
        }
        auto readColor = [&](const char* key, ImVec4& out) {
            if (!j.contains(key) || !j[key].is_array() || j[key].size() < 4) return false;
            auto& a = j[key];
            out = ImVec4(a[0].get<float>(), a[1].get<float>(), a[2].get<float>(),
                         a[3].get<float>());
            return true;
        };

        try {
        OverlayEnabled = j.value("OverlayEnabled", OverlayEnabled);
        DrawWhenNotInHideoutOrTown = j.value("DrawWhenNotInHideoutOrTown", DrawWhenNotInHideoutOrTown);
        DrawWhenNotPaused = j.value("DrawWhenNotPaused", DrawWhenNotPaused);
        HideWhenNotForeground = j.value("HideWhenNotForeground", HideWhenNotForeground);
        EnableUiBlockerDetection = j.value("EnableUiBlockerDetection", EnableUiBlockerDetection);
        HideOutsideNetworkBubble = j.value("HideOutsideNetworkBubble", HideOutsideNetworkBubble);
        FarEntityScan = j.value("FarEntityScan", FarEntityScan);
        DrawWalkableMap = j.value("DrawWalkableMap", DrawWalkableMap);
        DrawMiniMapEntities = j.value("DrawMiniMapEntities", DrawMiniMapEntities);
        MiniMapMarkerScale = std::clamp(j.value("MiniMapMarkerScale", MiniMapMarkerScale), 0.5f, 2.5f);
        LargeMapMarkerScale = std::clamp(j.value("LargeMapMarkerScale", LargeMapMarkerScale), 0.5f, 2.5f);
        const int loadedBoundaryThickness =
            j.value("WalkableMapBorderThickness", WalkableMapBorderThickness);
        // Old settings switched edges off with BoundaryRenderMode 2 (the render modes are gone).
        const bool legacyBoundaryOff = j.value("BoundaryRenderMode", 0) == 2;
        const bool legacyBoundaryEnabled = loadedBoundaryThickness > 0
                                           && !legacyBoundaryOff;
        ShowBoundaryEdges = j.value("ShowBoundaryEdges", legacyBoundaryEnabled);
        WalkableMapBorderThickness = SanitizeBoundaryEdgeThickness(loadedBoundaryThickness);
        TerrainStyle = static_cast<TerrainRenderStyle>(
            std::clamp(j.value("TerrainStyle", static_cast<int>(TerrainStyle)), 0, 2));
        DotCellStep = std::clamp(j.value("DotCellStep", j.value("WalkableDecimation", DotCellStep)), 1, 16);
        DotSize = std::clamp(j.value("DotSize", DotSize), 0.5f, 6.0f);
        ShowPlayerNames = j.value("ShowPlayerNames", ShowPlayerNames);
        PlayerNameStyle = std::clamp(j.value("PlayerNameStyle", PlayerNameStyle), 0, 1);
        PlayerNameTextScale = std::clamp(j.value("PlayerNameTextScale", PlayerNameTextScale), 0.5f, 3.f);
        PlayerNameIncludeSelf = j.value("PlayerNameIncludeSelf", PlayerNameIncludeSelf);
        OwnColours = j.value("OwnColours", OwnColours);
        ScaleWispsBySize = j.value("ScaleWispsBySize", ScaleWispsBySize);
        ScanFarWisps = j.value("ScanFarWisps", ScanFarWisps);
        TrackAzmeriSpirits = j.value("TrackAzmeriSpirits", TrackAzmeriSpirits);
        EntityUpdateIntervalMs = std::clamp(j.value("EntityUpdateIntervalMs", EntityUpdateIntervalMs), 0, 250);
        ShowWispCounter = j.value("ShowWispCounter", ShowWispCounter);
        EnablePathFinder = j.value("EnablePathFinder", EnablePathFinder);
        PathArrows = j.value("PathArrows", PathArrows);
        PathInWorld = j.value("PathInWorld", PathInWorld);
        PathHideWithin = std::clamp(j.value("PathHideWithin", PathHideWithin), 0, 100);
        PathLineWidth = std::clamp(j.value("PathLineWidth", PathLineWidth), 0.5f, 3.f);
        PathOpacity = std::clamp(j.value("PathOpacity", PathOpacity), 0.1f, 1.f);
        PathLineStyle = std::clamp(j.value("PathLineStyle", PathLineStyle), 0, 2);
        PathOutline = j.value("PathOutline", PathOutline);
        PathArrowShape = std::clamp(j.value("PathArrowShape", PathArrowShape), 0, 2);
        PathArrowSize = std::clamp(j.value("PathArrowSize", PathArrowSize), 0.5f, 3.f);
        PathArrowSpacing = std::clamp(j.value("PathArrowSpacing", PathArrowSpacing), 12, 80);
        PathArrowSpeed = std::clamp(j.value("PathArrowSpeed", PathArrowSpeed), 0, 120);
        PathGroundRange = std::clamp(j.value("PathGroundRange", PathGroundRange), 60, 500);
        PathBeacons = j.value("PathBeacons", PathBeacons);
        PathToExits = j.value("PathToExits", PathToExits);
        PathUntrackedLandmarks = j.value("PathUntrackedLandmarks", PathUntrackedLandmarks);
        PathHidePanels = j.value("PathHidePanels", PathHidePanels);
        if (PathHidePanels == "world,waypoint,atlas") PathHidePanels = "visual_pin_layout";  // the old guess
        RadarHidePanels = j.value("RadarHidePanels", RadarHidePanels);
        CampaignPanelLocked = j.value("CampaignPanelLocked", CampaignPanelLocked);
        WispCounterLocked = j.value("WispCounterLocked", WispCounterLocked);
        MapContentPanel = j.value("MapContentPanel", MapContentPanel);
        MapContentLocked = j.value("MapContentLocked", MapContentLocked);
        HeadingLines = j.value("HeadingLines", HeadingLines);
        IncursionCrystals = j.value("IncursionCrystals", IncursionCrystals);
        IncursionPath = j.value("IncursionPath", IncursionPath);
        IncursionBenches = j.value("IncursionBenches", IncursionBenches);
        BreachPreview = j.value("BreachPreview", BreachPreview);
        SupplyPreview = j.value("SupplyPreview", SupplyPreview);
        AbyssPitPreview = j.value("AbyssPitPreview", AbyssPitPreview);
        OffsetRepair = j.value("OffsetRepair", OffsetRepair);
        QuestLogDebug = j.value("QuestLogDebug", QuestLogDebug);
        CampaignEnabled = j.value("CampaignEnabled", CampaignEnabled);
        // "CampaignChapters" held Acts 1-4 and the Interludes: Acts 5 and 6 start shown.
        CampaignChapters = j.contains("CampaignActs") ? j.value("CampaignActs", CampaignChapters) & 0x7F
                                                      : (j.value("CampaignChapters", 0x1F) & 0x1F) | 0x60;
        CampaignUseQuestLog = j.value("CampaignUseQuestLog", CampaignUseQuestLog);
        CampaignDetail = std::clamp(j.value("CampaignDetail", j.value("CampaignShowSkippable", false) ? 2 : 1), 0, 2);
        CampaignXp = j.value("CampaignXp", CampaignXp);
        CampaignTips = j.value("CampaignTips", CampaignTips);
        CampaignErrands = j.value("CampaignErrands", CampaignErrands);
        CampaignPanel = j.value("CampaignPanel", CampaignPanel);
        CampaignPath = j.value("CampaignPath", CampaignPath);
        readColor("WispRouteColor", WispRouteColor);
        readColor("ExitPathColor", ExitPathColor);
        readColor("CampaignMainColor", CampaignMainColor);
        readColor("CampaignRewardColor", CampaignRewardColor);
        readColor("CampaignSkippableColor", CampaignSkippableColor);
        ValuableDrops = j.value("ValuableDrops", ValuableDrops);
        DropMinValue = std::clamp(j.value("DropMinValue", DropMinValue), 0.f, 100000.f);
        DropUnit = std::clamp(j.value("DropUnit", DropUnit), 0, 1);
        DropAllUniques = j.value("DropAllUniques", DropAllUniques);
        DropLabels = j.value("DropLabels", DropLabels);
        DropPath = j.value("DropPath", DropPath);
        readColor("DropColor", DropColor);
        readColor("DropUniqueColor", DropUniqueColor);
        if (j.contains("Hotkeys") && j["Hotkeys"].is_object()) {
            const auto& keys = j["Hotkeys"];
            for (int a = 0; a < Hotkeys::kActionCount; ++a) {
                const char* id = Hotkeys::kActionIds[a];
                if (!keys.contains(id) || !keys[id].is_array() || keys[id].size() != 2 || !keys[id][0].is_number_integer()
                    || !keys[id][1].is_number_integer())
                    continue;
                const int vk = keys[id][0].get<int>();
                const int mods = keys[id][1].get<int>();
                HotkeyChords[static_cast<size_t>(a)] = vk > 0 && vk <= 255 && !Hotkeys::Reserved(vk)
                                                           ? Hotkeys::Chord{vk, static_cast<uint8_t>(mods & 7)}
                                                           : Hotkeys::Chord{};
            }
        }
        ShiftIdentifies = j.value("ShiftIdentifies", ShiftIdentifies);
        WispRoute = j.value("WispRoute", WispRoute);
        WispRouteStops = std::clamp(j.value("WispRouteStops", WispRouteStops), 2, 48);
        if (j.contains("WispRouteWeights") && j["WispRouteWeights"].is_array() && j["WispRouteWeights"].size() == 4)
            for (size_t i = 0; i < 4; ++i)
                if (j["WispRouteWeights"][i].is_number())
                    WispRouteWeights[i] = std::clamp(j["WispRouteWeights"][i].get<float>(), 0.f, 5.f);
        // PathMulticolor: the per-path colour option before there was a choice of three.
        PathColorMode = std::clamp(j.value("PathColorMode", j.value("PathMulticolor", false) ? 1 : 0), 0, 2);
        readColor("PathColor", PathColor);
        ExpeditionPlanner = j.value("ExpeditionPlanner", ExpeditionPlanner);
        ExpeditionInfo = j.value("ExpeditionInfo", ExpeditionInfo);
        ExpeditionInfoLocked = j.value("ExpeditionInfoLocked", ExpeditionInfoLocked);
        ExpeditionRewards = j.value("ExpeditionRewards", ExpeditionRewards);
        ExpeditionRewardsLocked = j.value("ExpeditionRewardsLocked", ExpeditionRewardsLocked);
        ExpeditionRewardsAll = j.value("ExpeditionRewardsAll", ExpeditionRewardsAll);
        ExpeditionOnGround = j.value("ExpeditionOnGround", ExpeditionOnGround);
        ExpeditionGroundSteps = std::clamp(j.value("ExpeditionGroundSteps", ExpeditionGroundSteps), 1, 20);
        ExpeditionGroundRange = std::clamp(j.value("ExpeditionGroundRange", ExpeditionGroundRange), 60.f, 400.f);
        // A new key with 0.7.7's worth types: the old ExpeditionRewardValues (7 types) is left behind.
        if (j.contains("ExpeditionWorth") && j["ExpeditionWorth"].is_array()
            && j["ExpeditionWorth"].size() <= ExpeditionWorth.size())  // an older, shorter list keeps the new defaults
            for (size_t i = 0; i < j["ExpeditionWorth"].size(); ++i)
                if (j["ExpeditionWorth"][i].is_number())
                    ExpeditionWorth[i] = std::clamp(j["ExpeditionWorth"][i].get<float>(), 0.f, 10000.f);
        ExpeditionRuneWeightValue = std::clamp(j.value("ExpeditionRuneWeightValue", ExpeditionRuneWeightValue), 0.f, 1000.f);
        ExpeditionPriceScale = std::clamp(j.value("ExpeditionPriceScale", ExpeditionPriceScale), 0.f, 100.f);
        ExpeditionWaveScale = std::clamp(j.value("ExpeditionWaveScale", ExpeditionWaveScale), 0.f, 10.f);
        ExpeditionRemnantValue = std::clamp(j.value("ExpeditionRemnantValue", ExpeditionRemnantValue), 0.f, 10000.f);
        ExpeditionMinValue = std::clamp(j.value("ExpeditionMinValue", ExpeditionMinValue), 0.f, 10000.f);
        ExpeditionMapThreshold = std::clamp(j.value("ExpeditionMapThreshold", ExpeditionMapThreshold), 0.f, 100000.f);
        if (j.contains("ExpeditionAvoidMods") && j["ExpeditionAvoidMods"].is_array()) {
            ExpeditionAvoidMods.clear();
            for (const auto& m : j["ExpeditionAvoidMods"])
                if (m.is_string()) ExpeditionAvoidMods.push_back(m.get<std::string>());
        }
        readColor("ExpeditionPlanColor", ExpeditionPlanColor);
        readColor("ExpeditionBlastColor", ExpeditionBlastColor);
        SnipeBar = j.value("SnipeBar", SnipeBar);
        SnipeBarPlacement = std::clamp(j.value("SnipeBarPlacement", SnipeBarPlacement), 0, 1);
        SnipeBarOffsetMs = std::clamp(j.value("SnipeBarOffsetMs", SnipeBarOffsetMs), -400.f, 400.f);
        SnipeBarManualAttackMs = std::clamp(j.value("SnipeBarManualAttackMs", SnipeBarManualAttackMs), 200.f, 4000.f);
        SnipeBarLearnedAnimation = std::max(0, j.value("SnipeBarLearnedAnimation", SnipeBarLearnedAnimation));
        SnipeBarAutoPlace = j.value("SnipeBarAutoPlace", SnipeBarAutoPlace);
        SnipeBarGameWindow = j.value("SnipeBarGameWindow", SnipeBarGameWindow);
        SnipeBarCalibrated = j.value("SnipeBarCalibrated", SnipeBarCalibrated);
        SnipeBarCalibratedMs = std::clamp(j.value("SnipeBarCalibratedMs", SnipeBarCalibratedMs), -2000.f, 2000.f);
        if (j.contains("SnipeBarMemorySpeed") && j["SnipeBarMemorySpeed"].is_string())
            SnipeBarMemorySpeed = j["SnipeBarMemorySpeed"].get<std::string>();
        {
            auto& l = Snipe;
            l.Anchor = std::clamp(j.value("SnipeBarAnchor", l.Anchor), 0, 1);
            l.Locked = j.value("SnipeBarLocked", l.Locked);
            l.X = std::clamp(j.value("SnipeBarX", l.X), 0.f, 1.f);
            l.Y = std::clamp(j.value("SnipeBarY", l.Y), 0.f, 1.f);
            l.Above = std::clamp(j.value("SnipeBarAbove", l.Above), -200.f, 600.f);
            l.Width = std::clamp(j.value("SnipeBarWidth", l.Width), 60.f, 800.f);
            l.Height = std::clamp(j.value("SnipeBarHeight", l.Height), 3.f, 48.f);
            l.Rounding = std::clamp(j.value("SnipeBarRounding", l.Rounding), 0.f, 24.f);
            l.Scale = std::clamp(j.value("SnipeBarScale", l.Scale), 0.5f, 3.f);
            l.ScaleWithResolution = j.value("SnipeBarScaleWithResolution", l.ScaleWithResolution);
            l.Frame = j.value("SnipeBarFrame", l.Frame);
            l.Tick = j.value("SnipeBarTick", l.Tick);
            l.Text = std::clamp(j.value("SnipeBarText", l.Text), 0, 2);
            l.TextSize = std::clamp(j.value("SnipeBarTextSize", l.TextSize), 8.f, 32.f);
            l.TextShadow = j.value("SnipeBarTextShadow", l.TextShadow);
            l.Fade = j.value("SnipeBarFade", l.Fade);
            l.ResultMs = std::clamp(j.value("SnipeBarResultMs", l.ResultMs), 0.f, 3000.f);
            l.InTowns = j.value("SnipeBarInTowns", l.InTowns);
            l.InHideouts = j.value("SnipeBarInHideouts", l.InHideouts);
            readColor("SnipeBarChargeColor", l.ChargeColor);
            readColor("SnipeBarWindowColor", l.WindowColor);
            readColor("SnipeBarLateColor", l.LateColor);
            readColor("SnipeBarBackColor", l.BackColor);
            readColor("SnipeBarFrameColor", l.FrameColor);
            readColor("SnipeBarTextColor", l.TextColor);
        }
        ShowImportantPOI = j.value("ShowImportantPOI", ShowImportantPOI);
        DrawPoiIcons = j.value("DrawPoiIcons", DrawPoiIcons);
        EnablePOIBackground = j.value("EnablePOIBackground", EnablePOIBackground);
        RuneShapeMarkCarried = j.value("RuneShapeMarkCarried", RuneShapeMarkCarried);
        KeepLabelsApart = j.value("KeepLabelsApart", KeepLabelsApart);
        RuneShapeShowWeights = j.value("RuneShapeShowWeights", RuneShapeShowWeights);
        // RuneShapeShowPath: the same option under an older name.
        RuneShapePathToBest = j.value("RuneShapePathToBest", j.value("RuneShapeShowPath", RuneShapePathToBest));
        RuneShapeMinimumWeight = std::clamp(j.value("RuneShapeMinimumWeight", RuneShapeMinimumWeight), -100, 100);
        EdgeIndicatorMinimap = j.value("EdgeIndicatorMinimap", EdgeIndicatorMinimap);
        EdgeIndicatorLargemap = j.value("EdgeIndicatorLargemap", EdgeIndicatorLargemap);
        UseLegacyClassifier = j.value("UseLegacyClassifier", UseLegacyClassifier);
        MaxEntitiesDrawn = std::clamp(j.value("MaxEntitiesDrawn", MaxEntitiesDrawn), 64, 4096);
        const bool hasTextureInterior = readColor("TextureInteriorColor", TextureInteriorColor);
        if (!hasTextureInterior) {
            const bool hasLegacyInterior = readColor("WalkableMapInteriorColor", TextureInteriorColor);
            if (!hasLegacyInterior)
                readColor("WalkableMapColor", TextureInteriorColor);
        }
        if (!readColor("TextureWallEdgeColor", TextureWallEdgeColor))
            readColor("WalkableMapEdgeColor", TextureWallEdgeColor);
        if (!readColor("DotMatrixFillColor", DotMatrixFillColor))
            DotMatrixFillColor = TextureInteriorColor;
        if (j.contains("MainMenuSize") && j["MainMenuSize"].is_array()
            && j["MainMenuSize"].size() >= 2) {
            MainMenuSize.x = j["MainMenuSize"][0].get<float>();
            MainMenuSize.y = j["MainMenuSize"][1].get<float>();
        }
        } catch (const std::exception& ex) {
            RadarLog::Instance().Warn(std::string("settings.json invalid; using loaded defaults where possible: ") + ex.what());
            BackupUnreadableFile(path);
        } catch (...) {
            RadarLog::Instance().Warn("settings.json invalid; using loaded defaults where possible");
            BackupUnreadableFile(path);
        }
    }

    void Save(const std::filesystem::path& pluginDir) const {
        const auto path = pluginDir / "config" / "settings.json";
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        nlohmann::json j;
        j["OverlayEnabled"] = OverlayEnabled;
        j["DrawWhenNotInHideoutOrTown"] = DrawWhenNotInHideoutOrTown;
        j["DrawWhenNotPaused"] = DrawWhenNotPaused;
        j["HideWhenNotForeground"] = HideWhenNotForeground;
        j["EnableUiBlockerDetection"] = EnableUiBlockerDetection;
        j["HideOutsideNetworkBubble"] = HideOutsideNetworkBubble;
        j["FarEntityScan"] = FarEntityScan;
        j["DrawWalkableMap"] = DrawWalkableMap;
        j["DrawMiniMapEntities"] = DrawMiniMapEntities;
        j["MiniMapMarkerScale"] = MiniMapMarkerScale;
        j["LargeMapMarkerScale"] = LargeMapMarkerScale;
        j["ShowBoundaryEdges"] = ShowBoundaryEdges;
        j["WalkableMapBorderThickness"] = SanitizeBoundaryEdgeThickness(WalkableMapBorderThickness);
        j["TerrainStyle"] = static_cast<int>(TerrainStyle);
        j["DotCellStep"] = DotCellStep;
        j["DotSize"] = DotSize;
        j["WalkableDecimation"] = DotCellStep;
        j["ShowImportantPOI"] = ShowImportantPOI;
        j["DrawPoiIcons"] = DrawPoiIcons;
        j["EnablePOIBackground"] = EnablePOIBackground;
        j["ShowPlayerNames"] = ShowPlayerNames;
        j["OwnColours"] = OwnColours;
        j["PlayerNameStyle"] = PlayerNameStyle;
        j["PlayerNameTextScale"] = PlayerNameTextScale;
        j["PlayerNameIncludeSelf"] = PlayerNameIncludeSelf;
        j["ScaleWispsBySize"] = ScaleWispsBySize;
        j["ScanFarWisps"] = ScanFarWisps;
        j["TrackAzmeriSpirits"] = TrackAzmeriSpirits;
        j["EntityUpdateIntervalMs"] = EntityUpdateIntervalMs;
        j["ShowWispCounter"] = ShowWispCounter;
        j["EnablePathFinder"] = EnablePathFinder;
        j["PathArrows"] = PathArrows;
        j["PathInWorld"] = PathInWorld;
        j["PathHideWithin"] = PathHideWithin;
        j["PathLineWidth"] = PathLineWidth;
        j["PathOpacity"] = PathOpacity;
        j["PathLineStyle"] = PathLineStyle;
        j["PathOutline"] = PathOutline;
        j["PathArrowShape"] = PathArrowShape;
        j["PathArrowSize"] = PathArrowSize;
        j["PathArrowSpacing"] = PathArrowSpacing;
        j["PathArrowSpeed"] = PathArrowSpeed;
        j["PathGroundRange"] = PathGroundRange;
        j["PathBeacons"] = PathBeacons;
        j["PathToExits"] = PathToExits;
        j["PathUntrackedLandmarks"] = PathUntrackedLandmarks;
        j["PathHidePanels"] = PathHidePanels;
        j["RadarHidePanels"] = RadarHidePanels;
        j["CampaignPanelLocked"] = CampaignPanelLocked;
        j["WispCounterLocked"] = WispCounterLocked;
        j["MapContentPanel"] = MapContentPanel;
        j["MapContentLocked"] = MapContentLocked;
        j["HeadingLines"] = HeadingLines;
        j["IncursionCrystals"] = IncursionCrystals;
        j["IncursionPath"] = IncursionPath;
        j["IncursionBenches"] = IncursionBenches;
        j["BreachPreview"] = BreachPreview;
        j["SupplyPreview"] = SupplyPreview;
        j["AbyssPitPreview"] = AbyssPitPreview;
        j["OffsetRepair"] = OffsetRepair;
        j["QuestLogDebug"] = QuestLogDebug;
        j["CampaignEnabled"] = CampaignEnabled;
        j["CampaignActs"] = CampaignChapters;
        j["CampaignUseQuestLog"] = CampaignUseQuestLog;
        j["CampaignDetail"] = CampaignDetail;
        j["CampaignXp"] = CampaignXp;
        j["CampaignTips"] = CampaignTips;
        j["CampaignErrands"] = CampaignErrands;
        j["CampaignPanel"] = CampaignPanel;
        j["CampaignPath"] = CampaignPath;
        j["WispRouteColor"] = {WispRouteColor.x, WispRouteColor.y, WispRouteColor.z, WispRouteColor.w};
        j["ExitPathColor"] = {ExitPathColor.x, ExitPathColor.y, ExitPathColor.z, ExitPathColor.w};
        for (const auto& [key, c] : {std::pair<const char*, const ImVec4&>{"CampaignMainColor", CampaignMainColor},
                                     {"CampaignRewardColor", CampaignRewardColor},
                                     {"CampaignSkippableColor", CampaignSkippableColor}})
            j[key] = {c.x, c.y, c.z, c.w};
        j["ValuableDrops"] = ValuableDrops;
        j["DropMinValue"] = DropMinValue;
        j["DropUnit"] = DropUnit;
        j["DropAllUniques"] = DropAllUniques;
        j["DropLabels"] = DropLabels;
        j["DropPath"] = DropPath;
        j["DropColor"] = {DropColor.x, DropColor.y, DropColor.z, DropColor.w};
        j["DropUniqueColor"] = {DropUniqueColor.x, DropUniqueColor.y, DropUniqueColor.z, DropUniqueColor.w};
        for (int a = 0; a < Hotkeys::kActionCount; ++a) {
            const auto& c = HotkeyChords[static_cast<size_t>(a)];
            j["Hotkeys"][Hotkeys::kActionIds[a]] = {c.vk, c.mods};
        }
        j["ShiftIdentifies"] = ShiftIdentifies;
        j["WispRoute"] = WispRoute;
        j["WispRouteStops"] = WispRouteStops;
        j["WispRouteWeights"] = WispRouteWeights;
        j["PathColorMode"] = PathColorMode;
        j["PathColor"] = {PathColor.x, PathColor.y, PathColor.z, PathColor.w};
        j["ExpeditionPlanner"] = ExpeditionPlanner;
        j["ExpeditionInfo"] = ExpeditionInfo;
        j["ExpeditionInfoLocked"] = ExpeditionInfoLocked;
        j["ExpeditionRewards"] = ExpeditionRewards;
        j["ExpeditionRewardsLocked"] = ExpeditionRewardsLocked;
        j["ExpeditionRewardsAll"] = ExpeditionRewardsAll;
        j["ExpeditionOnGround"] = ExpeditionOnGround;
        j["ExpeditionGroundSteps"] = ExpeditionGroundSteps;
        j["ExpeditionGroundRange"] = ExpeditionGroundRange;
        j["ExpeditionWorth"] = ExpeditionWorth;
        j["ExpeditionPriceScale"] = ExpeditionPriceScale;
        j["ExpeditionWaveScale"] = ExpeditionWaveScale;
        j["ExpeditionRuneWeightValue"] = ExpeditionRuneWeightValue;
        j["ExpeditionRemnantValue"] = ExpeditionRemnantValue;
        j["ExpeditionMinValue"] = ExpeditionMinValue;
        j["ExpeditionMapThreshold"] = ExpeditionMapThreshold;
        j["ExpeditionAvoidMods"] = ExpeditionAvoidMods;
        j["ExpeditionPlanColor"] = {ExpeditionPlanColor.x, ExpeditionPlanColor.y, ExpeditionPlanColor.z, ExpeditionPlanColor.w};
        j["ExpeditionBlastColor"] = {ExpeditionBlastColor.x, ExpeditionBlastColor.y, ExpeditionBlastColor.z, ExpeditionBlastColor.w};
        j["SnipeBar"] = SnipeBar;
        j["SnipeBarPlacement"] = SnipeBarPlacement;
        j["SnipeBarOffsetMs"] = SnipeBarOffsetMs;
        j["SnipeBarManualAttackMs"] = SnipeBarManualAttackMs;
        j["SnipeBarLearnedAnimation"] = SnipeBarLearnedAnimation;
        j["SnipeBarAutoPlace"] = SnipeBarAutoPlace;
        j["SnipeBarGameWindow"] = SnipeBarGameWindow;
        j["SnipeBarCalibrated"] = SnipeBarCalibrated;
        j["SnipeBarCalibratedMs"] = SnipeBarCalibratedMs;
        j["SnipeBarMemorySpeed"] = SnipeBarMemorySpeed;
        {
            const auto& l = Snipe;
            const auto colour = [](const ImVec4& c) { return nlohmann::json::array({c.x, c.y, c.z, c.w}); };
            j["SnipeBarAnchor"] = l.Anchor;
            j["SnipeBarLocked"] = l.Locked;
            j["SnipeBarX"] = l.X;
            j["SnipeBarY"] = l.Y;
            j["SnipeBarAbove"] = l.Above;
            j["SnipeBarWidth"] = l.Width;
            j["SnipeBarHeight"] = l.Height;
            j["SnipeBarRounding"] = l.Rounding;
            j["SnipeBarScale"] = l.Scale;
            j["SnipeBarScaleWithResolution"] = l.ScaleWithResolution;
            j["SnipeBarFrame"] = l.Frame;
            j["SnipeBarTick"] = l.Tick;
            j["SnipeBarText"] = l.Text;
            j["SnipeBarTextSize"] = l.TextSize;
            j["SnipeBarTextShadow"] = l.TextShadow;
            j["SnipeBarFade"] = l.Fade;
            j["SnipeBarResultMs"] = l.ResultMs;
            j["SnipeBarInTowns"] = l.InTowns;
            j["SnipeBarInHideouts"] = l.InHideouts;
            j["SnipeBarChargeColor"] = colour(l.ChargeColor);
            j["SnipeBarWindowColor"] = colour(l.WindowColor);
            j["SnipeBarLateColor"] = colour(l.LateColor);
            j["SnipeBarBackColor"] = colour(l.BackColor);
            j["SnipeBarFrameColor"] = colour(l.FrameColor);
            j["SnipeBarTextColor"] = colour(l.TextColor);
        }
        j["RuneShapePathToBest"] = RuneShapePathToBest;
        j["RuneShapeMarkCarried"] = RuneShapeMarkCarried;
        j["KeepLabelsApart"] = KeepLabelsApart;
        j["RuneShapeShowWeights"] = RuneShapeShowWeights;
        j["RuneShapeMinimumWeight"] = RuneShapeMinimumWeight;
        j["EdgeIndicatorMinimap"] = EdgeIndicatorMinimap;
        j["EdgeIndicatorLargemap"] = EdgeIndicatorLargemap;
        j["UseLegacyClassifier"] = UseLegacyClassifier;
        j["MaxEntitiesDrawn"] = MaxEntitiesDrawn;
        j["TextureInteriorColor"] = {TextureInteriorColor.x, TextureInteriorColor.y,
                                      TextureInteriorColor.z, TextureInteriorColor.w};
        j["TextureWallEdgeColor"] = {TextureWallEdgeColor.x, TextureWallEdgeColor.y,
                                      TextureWallEdgeColor.z, TextureWallEdgeColor.w};
        j["DotMatrixFillColor"] = {DotMatrixFillColor.x, DotMatrixFillColor.y,
                                    DotMatrixFillColor.z, DotMatrixFillColor.w};
        j["WalkableMapInteriorColor"] = {TextureInteriorColor.x, TextureInteriorColor.y,
                                          TextureInteriorColor.z, TextureInteriorColor.w};
        j["WalkableMapEdgeColor"] = {TextureWallEdgeColor.x, TextureWallEdgeColor.y,
                                      TextureWallEdgeColor.z, TextureWallEdgeColor.w};
        j["WalkableMapColor"] = {TextureInteriorColor.x, TextureInteriorColor.y,
                                  TextureInteriorColor.z, TextureInteriorColor.w};
        if (!WriteFileAtomic(path, j.dump(4)))
            RadarLog::Instance().Warn("Failed to save settings: " + path.string());
    }
};

} // namespace RadarData
