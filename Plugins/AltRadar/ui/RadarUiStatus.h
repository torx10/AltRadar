#pragma once

// The status line above the settings tabs: whether the radar draws (and if not, why), the area,
// and the things that can quietly stop a feature (prices, game keys, quest log).

#include "data/RadarStatus.h"
#include "ui/RadarUiCommon.h"

namespace RadarUi {

inline float PillWidth(const char* text) {
    return ImGui::CalcTextSize(text).x + ImGui::GetStyle().FramePadding.x * 1.5f;
}

inline void DrawStatusLine(RadarRender::RadarOverlay& overlay, UiState& ui, PluginSDK::Context* ctx,
                           const PluginSDK::Snapshot& snap) {
    using namespace PluginUi;
    using RadarData::Status::Hidden;
    const auto& cfg = overlay.cfg;
    const Palette pal = Colors();
    const bool inGame = snap.IsAttached && snap.State == PluginSDK::GameState::InGame;
    Flow flow;
    const auto pill = [&](const char* text, const ImVec4& colour, const char* tip) {
        flow.Next(PillWidth(text));
        StatusPill(text, ToU32(colour));
        Tip(tip);
    };

    RadarData::Status::RadarState s;
    s.enabled = cfg.OverlayEnabled;
    s.hotkeyHidden = ui.radarHidden;
    s.inGame = inGame;
    s.paused = snap.IsPaused;
    s.hideWhenPaused = cfg.DrawWhenNotPaused;
    s.foreground = snap.GameWindowForeground;
    s.hideInBackground = cfg.HideWhenNotForeground;
    s.town = snap.IsTown || snap.IsHideout;
    s.hideInTown = cfg.DrawWhenNotInHideoutOrTown;
    s.pathsInTown = overlay.WantsPathsInTown();
    s.panel = cfg.EnableUiBlockerDetection && overlay.uiBlocker.active;
    std::string panelText;
    switch (RadarData::Status::WhyHidden(s)) {
    case Hidden::None: pill("Radar on", pal.Success, nullptr); break;
    case Hidden::Off: pill("Radar off", pal.TextDisabled, "Map > Radar > Show the radar."); break;
    case Hidden::Hotkey: pill("Hidden by your hotkey", pal.Warning, "Press the Radar on / off key again (Setup > Hotkeys)."); break;
    case Hidden::NotInGame: pill("Not in game", pal.TextDisabled, "The radar draws once a character is in an area."); break;
    case Hidden::Paused: pill("Hidden: game paused", pal.Warning, "Map > Hide the radar > While the game is paused."); break;
    case Hidden::Background: pill("Hidden: game in the background", pal.Warning, "Map > Hide the radar > While the game is in the background."); break;
    case Hidden::Town: pill("Hidden in town", pal.TextSecondary, "Map > Hide the radar > In towns and hideouts."); break;
    case Hidden::TownPathsOnly:
        pill("In town: paths only", pal.TextSecondary,
             "Markers and terrain are hidden in towns (Map > Hide the radar); the campaign and exit paths still draw.");
        break;
    case Hidden::Panel:
        panelText = "Hidden behind " + (overlay.uiBlocker.match.ruleName.empty() ? std::string("a game panel")
                                                                                    : overlay.uiBlocker.match.ruleName);
        pill(panelText.c_str(), pal.Warning, "Map > Hide the radar > Behind large game panels.");
        break;
    }

    if (inGame && !snap.CurrentAreaName.empty()) {
        const std::string area = snap.CurrentAreaName + ", level " + std::to_string(snap.CurrentAreaLevel);
        pill(area.c_str(), pal.TextSecondary, nullptr);
    }
    if (cfg.ValuableDrops && ctx) {
        const PluginSDK::PriceStatus st = ctx->Prices.GetStatus();
        char text[48];
        if (st.loaded) std::snprintf(text, sizeof(text), "Prices: %d items", st.totalItems);
        pill(st.loaded ? text : "Prices loading", st.loaded ? pal.Success : pal.Warning,
             st.loaded ? nullptr : "POE2Fixer loads prices once per session. Until then only uniques are marked.");
    }
    const bool anyKey = std::any_of(cfg.HotkeyChords.begin(), cfg.HotkeyChords.end(),
                                    [](const RadarData::Hotkeys::Chord& c) { return c.Bound(); });
    if (anyKey) {
        ui.gameKeys.Refresh(std::chrono::steady_clock::now());
        if (!ui.gameKeys.found)
            pill("Game keys not found", pal.Warning, "Your hotkeys cannot be checked against the game's keys (Setup > Hotkeys).");
    }
    if (cfg.CampaignEnabled && cfg.CampaignUseQuestLog) {
        if (overlay.campaign.usedQuestLog) pill("Quest log read", pal.Success, nullptr);
        else if (overlay.questLog.Get().last.status == RadarQuest::ReadStatus::NewerGame)
            pill("Quest log: game updated", pal.Warning, "Campaign > Follow the quest log.");
        else pill("Quest log not readable", pal.Warning, "Campaign > Follow the quest log.");
    }

    // The version keeps to the right edge when it fits on the line.
    const char* version = AltRadar::kVersionLabel;
    const float w = PillWidth(version);
    if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + w <= flow.right) {
        ImGui::SameLine(0.f, 0.f);
        ImGui::SetCursorScreenPos(ImVec2(flow.right - w, ImGui::GetCursorScreenPos().y));
    }
    StatusPill(version, ToU32(pal.TextDisabled));
    ImGui::Spacing();
}

} // namespace RadarUi
