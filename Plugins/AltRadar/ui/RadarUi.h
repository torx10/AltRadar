#pragma once

// The settings window: its eight tabs (Map, Markers, Landmarks, Paths, Leagues, Campaign, Misc, Setup),
// grouped by what the player is doing, the edit pop-ups, and the two overlay windows (wisp counter,
// campaign step). Writes settings and rules through the stores; never reads game memory itself.
// Each tab lives in its own ui/RadarUi<Tab>.h.

#include "ui/RadarUiMap.h"
#include "ui/RadarUiMarkers.h"
#include "ui/RadarUiLandmarks.h"
#include "ui/RadarUiPaths.h"
#include "ui/RadarUiLeagues.h"
#include "ui/RadarUiCampaign.h"
#include "ui/RadarUiMisc.h"
#include "ui/RadarUiSetup.h"
#include "ui/RadarUiStatus.h"
#include "ui/RadarUiTheme.h"

namespace RadarUi {

inline void DrawSettings(RadarRender::RadarOverlay& overlay, UiState& ui,
                         PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap,
                         const std::filesystem::path& pluginDir) {
    const ThemeScope theme(overlay.cfg.OwnColours);
    DrawStatusLine(overlay, ui, ctx, snap);
    if (ImGui::BeginTabBar("AltRadarTabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
        const auto tab = [](const char* label, auto&& body) {
            if (!ImGui::BeginTabItem(label)) return;
            ImGui::Spacing();
            body();
            ImGui::EndTabItem();
        };
        tab("Map", [&] { DrawMapTab(overlay.cfg); });
        tab("Markers", [&] { DrawDisplayRulesTab(overlay.cfg, overlay.icons, ui, ctx, snap, pluginDir, overlay.targets, overlay); });
        tab("Landmarks", [&] { DrawLandmarksTab(overlay.cfg, overlay.targets, ui, snap, pluginDir, overlay); });
        tab("Paths", [&] { DrawPathsTab(overlay.cfg, overlay, snap); });
        tab("Leagues", [&] { DrawLeaguesTab(overlay.cfg, overlay.icons, ctx, overlay.expedition); });
        tab("Campaign", [&] { DrawCampaignTab(overlay.cfg, overlay, pluginDir); });
        tab("Misc", [&] { DrawMiscTab(overlay.cfg, overlay); });
        tab("Setup", [&] { DrawSetupTab(overlay.cfg, ui, overlay, ctx, snap); });
        ImGui::EndTabBar();
    }
    DrawRulePicker(ui, ctx, snap, overlay.icons);
    SpotDisplayRuleEdits(ui, overlay.icons);
    SaveDisplayRulesIfDirty(ui, overlay.icons, pluginDir);
}

} // namespace RadarUi
