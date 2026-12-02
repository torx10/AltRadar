#pragma once

// The settings window: its six tabs (General, Markers, Landmarks, PathFinder, Mechanics, Campaign),
// the edit pop-ups, the diagnostics and presets cards, and the two overlay windows (wisp counter,
// campaign step). Writes settings and rules through the stores; never reads game memory itself.
// Each tab lives in its own ui/RadarUi<Tab>.h.

#include "ui/RadarUiGeneral.h"
#include "ui/RadarUiHotkeys.h"
#include "ui/RadarUiMarkers.h"
#include "ui/RadarUiLandmarks.h"
#include "ui/RadarUiPathFinder.h"
#include "ui/RadarUiMechanics.h"
#include "ui/RadarUiCampaign.h"

namespace RadarUi {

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
