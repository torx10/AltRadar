#pragma once

// Hotkeys: the settings card (General tab) and, every frame in game, the bound actions fired
// and a short note on screen saying what changed. Keys come from data/Hotkeys.h; a chord on a
// key the game uses never fires.

#include "ui/RadarUiCampaign.h"

namespace RadarUi {

inline std::string HotkeyKeyName(int vk) { return PluginUi::KeyName(vk); }

inline std::string ChordName(const RadarData::Hotkeys::Chord& c) {
    using namespace RadarData::Hotkeys;
    std::string out;
    if (c.mods & kCtrl) out += "Ctrl+";
    if (c.mods & kShift) out += "Shift+";
    if (c.mods & kAlt) out += "Alt+";
    return out + HotkeyKeyName(c.vk);
}

inline void ShowToast(UiState& ui, std::string text) {
    ui.toast = std::move(text);
    ui.toastAt = std::chrono::steady_clock::now();
}

inline void DrawToast(const UiState& ui, std::chrono::steady_clock::time_point now) {
    if (ui.toast.empty() || now - ui.toastAt > std::chrono::milliseconds(1800)) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 size = ImGui::CalcTextSize(ui.toast.c_str());
    const ImVec2 view = ImGui::GetMainViewport()->Size;
    const ImVec2 at(std::floor((view.x - size.x) * 0.5f), std::floor(view.y * 0.12f));
    const float pad = ImGui::GetFontSize() * 0.5f;
    dl->AddRectFilled(ImVec2(at.x - pad, at.y - pad), ImVec2(at.x + size.x + pad, at.y + size.y + pad),
                      IM_COL32(0, 0, 0, 190), pad);
    dl->AddText(at, IM_COL32_WHITE, ui.toast.c_str());
}

inline void RunHotkeyAction(int action, RadarRender::RadarOverlay& overlay, UiState& ui,
                            const std::filesystem::path& pluginDir) {
    using namespace RadarData::Hotkeys;
    auto& cfg = overlay.cfg;
    switch (action) {
        case kToggleRadar:
            ui.radarHidden = !ui.radarHidden;
            ShowToast(ui, ui.radarHidden ? "Radar hidden" : "Radar shown");
            return;
        case kTogglePaths:
            cfg.EnablePathFinder = !cfg.EnablePathFinder;
            cfg.Save(pluginDir);
            overlay.pathTargetsAt = {};  // collect the targets on the next frame, not up to 200 ms later
            ShowToast(ui, cfg.EnablePathFinder ? "Paths on" : "Paths off");
            return;
        case kCampaignDone:
        case kCampaignBack: {
            auto* p = cfg.CampaignEnabled ? CurrentCampaignProgress(overlay) : nullptr;
            if (!p) {
                ShowToast(ui, cfg.CampaignEnabled ? "Campaign: waiting for the game" : "Campaign guide is off");
                return;
            }
            const int step = overlay.campaign.step;
            const bool changed = action == kCampaignDone
                                     ? step >= 0 && RadarCampaign::Tick(*p, RadarCampaign::kSteps[step].id)
                                     : RadarCampaign::Back(*p);
            if (!changed) {
                ShowToast(ui, action == kCampaignDone ? "Campaign: nothing to tick" : "Campaign: nothing to undo");
                return;
            }
            CampaignProgressChanged(overlay, pluginDir);
            const int now = overlay.campaign.step;
            ShowToast(ui, std::string(action == kCampaignDone ? "Done. Next: " : "Back to: ")
                              + (now >= 0 ? RadarCampaign::kSteps[now].text : "nothing left"));
            return;
        }
        default:
            return;
    }
}

/// Once a frame in game: fires the actions whose chord went down. Never while the game is not
/// in front, chat is open, a key is being bound or POE2Fixer automation drives the game.
inline void RunHotkeys(PluginSDK::Context* ctx, RadarRender::RadarOverlay& overlay, UiState& ui,
                       const std::filesystem::path& pluginDir) {
    using namespace RadarData::Hotkeys;
    const auto now = std::chrono::steady_clock::now();
    const auto& chords = overlay.cfg.HotkeyChords;
    if (std::any_of(chords.begin(), chords.end(), [](const RadarData::Hotkeys::Chord& c) { return c.Bound(); })) {
        ui.gameKeys.Refresh(now);
        const auto& down = KeyStateSource();
        ui.chat.Update(ui.gameKeys.ChatKey(), down);
        const bool allowed = ctx && ctx->Game.IsForeground() && !ctx->Game.IsHostAutomationActive()
                             && !PluginUi::IsCapturingHotkey() && !ui.chat.open;
        for (int a = 0; a < kActionCount; ++a) {
            const bool pressed = ui.hotkeyTriggers[static_cast<size_t>(a)].Pressed(chords[static_cast<size_t>(a)], down);
            if (pressed && allowed && Blocked(chords, a, ui.gameKeys.bindings, HotkeyKeyName).empty())
                RunHotkeyAction(a, overlay, ui, pluginDir);
        }
    }
    DrawToast(ui, now);
}

inline bool IsTypingKey(int vk) {
    return vk == 0x20 || (vk >= 0x30 && vk <= 0x5A) || (vk >= 0x60 && vk <= 0x6F) || (vk >= 0xBA && vk <= 0xDF);
}

/// General tab: a key and its modifiers per action, each checked against the game's bindings.
inline void DrawHotkeysCard(RadarData::RadarConfig& cfg, UiState& ui) {
    using namespace PluginUi;
    using namespace RadarData::Hotkeys;
    Card("##gHotkeys", ICON_FA_KEYBOARD, "Hotkeys",
         "Keys for a few radar actions, in game only. Nothing is bound until you pick a key.\n"
         "They never fire while you type in chat, while a key is being bound, or while POE2Fixer\n"
         "automation drives the game. A key the game uses is refused.", [&] {
        const Palette pal = Colors();
        ui.gameKeys.Refresh(std::chrono::steady_clock::now());
        if (ui.gameKeys.found) {
            StatusPill("Game keys checked", ToU32(pal.Success));
            Tip(("Your key bindings, read from\n" + ui.gameKeys.path.string() + "\nRebinding in game is picked up by itself.").c_str());
            std::string freeKeys;
            for (const int vk : FreeFunctionKeys(ui.gameKeys.bindings)) freeKeys += (freeKeys.empty() ? "" : " ") + HotkeyKeyName(vk);
            if (!freeKeys.empty()) {
                ImGui::SameLine();
                ImGui::TextDisabled("Free in your game: %s", freeKeys.c_str());
            }
        } else {
            StatusPill("Game keys not found", ToU32(pal.Warning));
            Tip(("Looked for\n" + (ui.gameKeys.path.empty() ? std::string("(no Documents folder)") : ui.gameKeys.path.string())
                 + "\nWithout it a hotkey cannot be checked against the game's keys.").c_str());
        }
        ImGui::Spacing();
        const LabelColumn col({kActionLabels[0], kActionLabels[1], kActionLabels[2], kActionLabels[3]});
        for (int a = 0; a < kActionCount; ++a) {
            auto& c = cfg.HotkeyChords[static_cast<size_t>(a)];
            ImGui::PushID(a);
            col.RowNoWidth(kActionLabels[a]);
            if (HotkeyCapture("##key", &c.vk, "Click, then press a key. Esc cancels; Clear unbinds.") && !c.Bound()) c.mods = 0;
            ImGui::BeginDisabled(!c.Bound());
            for (const auto& [bit, name] : {std::pair{kCtrl, "Ctrl"}, std::pair{kShift, "Shift"}, std::pair{kAlt, "Alt"}}) {
                ImGui::SameLine();
                bool on = (c.mods & bit) != 0;
                if (ImGui::Checkbox(name, &on)) c.mods = static_cast<uint8_t>(on ? (c.mods | bit) : (c.mods & ~bit));
            }
            ImGui::EndDisabled();
            const std::string blocked = Blocked(cfg.HotkeyChords, a, ui.gameKeys.bindings, HotkeyKeyName);
            if (!blocked.empty()) {
                col.RowNoWidth("");
                ImGui::TextColored(pal.Warning, ICON_FA_TRIANGLE_EXCLAMATION "  %s", blocked.c_str());
            } else if (c.Bound() && IsTypingKey(c.vk) && !(c.mods & (kCtrl | kAlt))) {
                col.RowNoWidth("");
                Hint("Add Ctrl or Alt: typing in a chat opened by a click could press it.");
            }
            ImGui::PopID();
        }
    });
}

} // namespace RadarUi
