#pragma once

// Campaign tab and the campaign step window. Writes config/campaign.json (per-character progress).

#include "data/CampaignErrands.h"
#include "data/CampaignRewards.h"
#include "ui/RadarUiCommon.h"

namespace RadarUi {

// "Lvl 12, area 14: full XP" in green; yellow at the edge of the band, red outside it.
inline void DrawXpLine(int level, int areaLevel) {
    const PluginUi::Palette pal = PluginUi::Colors();
    const int off = RadarCampaign::XpOffBy(level, areaLevel);
    const bool edge = off == 0 && std::abs(level - areaLevel) == RadarCampaign::FullXpBand(level);
    char text[96];
    if (off == 0)
        std::snprintf(text, sizeof(text), "Lvl %d, area %d: full XP%s", level, areaLevel, edge ? " (at the edge)" : "");
    else
        std::snprintf(text, sizeof(text), "Lvl %d, area %d: %d level%s %s the full-XP range", level, areaLevel, std::abs(off),
                      std::abs(off) == 1 ? "" : "s", off > 0 ? "over" : "under");
    ImGui::TextColored(off != 0 ? pal.Error : edge ? pal.Warning : pal.Success, ICON_FA_CHART_LINE "  %s", text);
}

// "Return the Lute to Una  (The Lost Lute)", with the NPC when the objective names none.
inline std::string ErrandText(const RadarCampaign::Errand& e) {
    const auto& s = RadarQuestData::kStates[e.state];
    std::string text = s.message;
    if (e.npc && text.find(e.npc->name) == std::string::npos) text.append(": ").append(e.npc->name);
    return text.append("  (").append(RadarQuestData::kQuests[s.quest].name).append(")");
}

// In a town: what to hand in, take or use here, and permanent rewards left behind, a few lines of each.
// A reward carried unused shows everywhere.
inline void DrawErrands(const RadarRender::RadarOverlay& overlay) {
    const PluginUi::Palette pal = PluginUi::Colors();
    const auto& st = overlay.campaign;
    for (const auto& e : st.errands) {
        if (!e.town.empty() && e.town != st.area) continue;
        if (overlay.StepIsWith(e.npc)) continue;  // the step above already says so
        ImGui::TextColored(pal.Warning, "%s  %s", e.town.empty() ? ICON_FA_GIFT : ICON_FA_COMMENT, ErrandText(e).c_str());
    }
    constexpr size_t kMost = 3;
    for (size_t k = 0; k < st.leftBehind.size() && k < kMost; ++k) {
        const auto& s = RadarCampaign::kSteps[st.leftBehind[k]];
        const auto* area = RadarCampaign::FindArea(s.area);
        ImGui::TextColored(pal.Warning, ICON_FA_TRIANGLE_EXCLAMATION "  Left in %s: %s (%s)", RadarCampaign::kChapterNames[s.chapter],
                           s.rewards, area ? area->name : s.area);
    }
    if (st.leftBehind.size() > kMost)
        ImGui::TextDisabled("and %zu more: see the Campaign tab", st.leftBehind.size() - kMost);
}

// The current campaign step in its own window while the guide is on. The host's gear menu
// (PluginInfoWindow.h) locks it, takes it out of the game or resets its place; Close turns
// "Step window" off. Returns true when it was closed (the caller saves the settings).
inline bool DrawCampaignPanel(RadarRender::RadarOverlay& overlay, PluginSDK::Context* ctx,
                              const PluginSDK::Snapshot& snap) {
    auto& cfg = overlay.cfg;
    if (!ctx || !cfg.CampaignEnabled || !cfg.CampaignPanel) return false;
    const auto& st = overlay.campaign;
    const auto o = InfoWindowFor("campaign", "Campaign", cfg.CampaignPanelLocked, snap, 0.42f);
    ImGui::SetNextWindowBgAlpha(0.7f);
    {
        PluginSDK::InfoWindow window(ctx->Overlay, o, &cfg.CampaignPanel);
        if (window) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.f);
            if (st.step < 0) {
                ImGui::TextDisabled("Nothing left in the chapters switched on.");
            } else {
                const auto& step = RadarCampaign::kSteps[st.step];
                const auto* area = RadarCampaign::FindArea(step.area);
                ImGui::TextDisabled("%s  |  %s", RadarCampaign::kChapterNames[step.chapter], area ? area->name : step.area);
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(overlay.CampaignColor(step.priority)),
                                   "%s", step.text);
                if (*step.rewards) ImGui::Text(ICON_FA_GEM "  %s", step.rewards);
                if (*step.guidance && std::strcmp(step.guidance, step.text) != 0) ImGui::TextDisabled("%s", step.guidance);
                if (!st.hint.empty()) {
                    ImGui::TextDisabled(ICON_FA_COMPASS "  %s", st.hint.c_str());
                } else if (step.area != st.area && !st.area.empty()) {
                    const auto* next = RadarCampaign::FindArea(RadarCampaign::NextArea(st.area, step.area));
                    if (next) ImGui::TextDisabled(ICON_FA_COMPASS "  Head to %s", next->name);
                }
                if (const auto* here = RadarCampaign::FindArea(st.area); cfg.CampaignTips && here && *here->tip)
                    ImGui::TextDisabled(ICON_FA_EYE "  %s", here->tip);
            }
            DrawErrands(overlay);
            if (cfg.CampaignXp && st.level > 0 && st.areaLevel > 0 && !st.town) DrawXpLine(st.level, st.areaLevel);
            ImGui::PopTextWrapPos();
        }
    }
    return !cfg.CampaignPanel;
}

// This character's campaign progress, or nullptr before the game has said who is playing.
inline RadarCampaign::Progress* CurrentCampaignProgress(RadarRender::RadarOverlay& overlay) {
    const auto it = overlay.campaign.progress.find(overlay.campaign.character);
    return it == overlay.campaign.progress.end() ? nullptr : &it->second;
}

// Saves the progress and moves the guide to the step it now points at.
inline void CampaignProgressChanged(RadarRender::RadarOverlay& overlay, const std::filesystem::path& pluginDir) {
    auto* p = CurrentCampaignProgress(overlay);
    if (!p) return;
    RadarCampaign::Save(pluginDir, overlay.campaign.progress);
    overlay.campaign.step = RadarCampaign::Current(*p, static_cast<unsigned>(overlay.cfg.CampaignChapters),
                                                   overlay.cfg.CampaignDetail, overlay.campaign.area);
}

// A swatch per step priority, for the step text and its path. The defaults suit colour-blind
// players; Reset brings them back.
inline void DrawCampaignColours(RadarData::RadarConfig& cfg) {
    using namespace PluginUi;
    ImGui::Spacing();
    const struct { const char* id; const char* label; ImVec4* color; } kinds[] = {
        {"##campaignMainColour", "Main story", &cfg.CampaignMainColor},
        {"##campaignRewardColour", "Worth a reward", &cfg.CampaignRewardColor},
        {"##campaignSkippableColour", "Skippable", &cfg.CampaignSkippableColor},
    };
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Colours");
    for (const auto& k : kinds) {
        ImGui::SameLine(0.f, ImGui::GetStyle().ItemSpacing.x * 3.f);
        Swatch(k.id, *k.color);
        ImGui::SameLine();
        ImGui::TextUnformatted(k.label);
    }
    ImGui::SameLine(0.f, ImGui::GetStyle().ItemSpacing.x * 3.f);
    const RadarData::RadarConfig stock;
    const bool isStock = std::memcmp(&cfg.CampaignMainColor, &stock.CampaignMainColor, sizeof(ImVec4)) == 0
                      && std::memcmp(&cfg.CampaignRewardColor, &stock.CampaignRewardColor, sizeof(ImVec4)) == 0
                      && std::memcmp(&cfg.CampaignSkippableColor, &stock.CampaignSkippableColor, sizeof(ImVec4)) == 0;
    ImGui::BeginDisabled(isStock);
    if (SubtleButton(ICON_FA_ROTATE_LEFT "##campaignColoursReset")) {
        cfg.CampaignMainColor = stock.CampaignMainColor;
        cfg.CampaignRewardColor = stock.CampaignRewardColor;
        cfg.CampaignSkippableColor = stock.CampaignSkippableColor;
    }
    ImGui::EndDisabled();
    Tip("Back to the colour-blind-friendly defaults.");
}

// What this character has of the campaign's permanent rewards, and what is left in this chapter.
inline void DrawRewardsCard(const RadarCampaign::Progress& p, int chapter, const RadarRender::RadarOverlay& overlay) {
    using namespace PluginUi;
    std::function<bool(int)> flagged;
    if (overlay.campaign.usedQuestLog)
        flagged = [&](int row) { return overlay.questLog.Has(static_cast<uint32_t>(row)); };
    RadarCampaign::RewardTotals got, all;
    RadarCampaign::SumRewards(p, -1, got, all, flagged);
    Card("##cRewards", ICON_FA_TROPHY, "Permanent rewards",
         "Skill points, spirit, resistances and the rest the campaign gives for good. With the quest log readable,\n"
         "the skill books, ascendancy trials and the Act 4 resistance tattoos count from the game's own quest flags\n"
         "(the reward taken, not just the step passed), and a resistance given up for the attribute tattoo drops out;\n"
         "everything else counts from the steps done.", [&] {
        const Palette pal = Colors();
        if (flagged) StatusPill("From the game's quest flags", ToU32(pal.Success));
        else StatusPill("From the steps done", ToU32(pal.TextSecondary));
        const auto row = [&](const char* name, int have, int total, const char* unit = "") {
            if (total == 0) return;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(name);
            ImGui::TableNextColumn();
            ImGui::TextColored(have >= total ? pal.Success : pal.Text, "%d%s / %d%s", have, unit, total, unit);
        };
        if (ImGui::BeginTable("rewards", 2, ImGuiTableFlags_SizingFixedFit)) {
            row("Quest skill points", got.QuestPoints(), all.QuestPoints());
            Tip("The skill points quests give. The guides disagree on whether they are weapon set points\n"
                "(the PoE2 wiki says all of them are), so both count here.");
            row("Spirit", got.spirit, all.spirit);
            row("Fire resistance", got.res[0], all.res[0], "%");
            row("Cold resistance", got.res[1], all.res[1], "%");
            row("Lightning resistance", got.res[2], all.res[2], "%");
            row("Maximum life", got.life, all.life);
            row("Maximum life", got.lifePct, all.lifePct, "%");
            row("Maximum mana", got.manaPct, all.manaPct, "%");
            row("Charm slots", got.charmSlots, all.charmSlots);
            row("Ascendancy trials", got.AscendancyCount(), all.AscendancyCount());
            ImGui::EndTable();
        }
        ImGui::PushTextWrapPos(0.f);
        if (!overlay.campaign.errands.empty()) {
            ImGui::Spacing();
            ImGui::TextDisabled("To hand in, take or use");
            for (const auto& e : overlay.campaign.errands) {
                const auto* town = RadarCampaign::FindArea(e.town);
                ImGui::BulletText("%s%s%s", ErrandText(e).c_str(), town ? ", " : "", town ? town->name : "");
            }
        }
        // The acts before this one: what was passed by.
        const auto behind = flagged ? RadarCampaign::LeftBehind(p, overlay.campaign.step,
                                                                static_cast<unsigned>(overlay.cfg.CampaignChapters), flagged)
                                    : std::vector<size_t>{};
        bool left = false;
        for (const size_t i : behind) {
            const auto& s = RadarCampaign::kSteps[i];
            if (s.chapter == chapter) continue;  // in the list below
            if (!left) {
                ImGui::Spacing();
                ImGui::TextDisabled("Left behind in earlier acts");
                left = true;
            }
            const auto* area = RadarCampaign::FindArea(s.area);
            ImGui::BulletText("%s  (%s, %s, %s)", s.rewards, RadarCampaign::kChapterNames[s.chapter], area ? area->name : s.area, s.text);
        }
        bool header = false;
        for (size_t i = 0; i < std::size(RadarCampaign::kSteps); ++i) {
            const auto& s = RadarCampaign::kSteps[i];
            RadarCampaign::RewardTotals one;
            if (s.chapter != chapter || RadarCampaign::RewardTaken(p, i, flagged) || RadarCampaign::RewardMissed(i, flagged)
                || !RadarCampaign::AddPermanent(s.rewards, one))
                continue;
            if (!header) {
                ImGui::Spacing();
                ImGui::TextDisabled("Still to get in %s", RadarCampaign::kChapterNames[chapter]);
                header = true;
            }
            const auto* area = RadarCampaign::FindArea(s.area);
            ImGui::BulletText("%s  (%s, %s)", s.rewards, area ? area->name : s.area, s.text);
        }
        ImGui::PopTextWrapPos();
        if (!header) Hint("Nothing permanent left in this chapter.");
    });
}

inline void DrawCampaignTab(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay,
                            const std::filesystem::path& pluginDir) {
    using namespace PluginUi;
    const Palette pal = Colors();
    Card("##cMain", ICON_FA_FLAG, "Campaign guide",
         "Acts 1-4 from domistae's 0.5.5 levelling route, Acts 5-6 from the game's own quest objectives:\n"
         "the next step, its rewards and a path to it. Progress is kept per character and only moves\n"
         "forward.", [&] {
        Check("Guide me through the campaign", "campaign", &cfg.CampaignEnabled);
    });
    ImGui::BeginDisabled(!cfg.CampaignEnabled);

    Card("##cShow", ICON_FA_SLIDERS, "Show", nullptr, [&] {
        Flow flow;
        for (const int c : RadarCampaign::kChapterOrder) {
            if (!RadarCampaign::ChapterHasSteps(c)) continue;
            bool on = (cfg.CampaignChapters >> c & 1) != 0;
            flow.Next(Flow::CheckWidth(RadarCampaign::kChapterNames[c]));
            char id[16];
            std::snprintf(id, sizeof(id), "chapter%d", c);
            if (Check(RadarCampaign::kChapterNames[c], id, &on))
                cfg.CampaignChapters = on ? (cfg.CampaignChapters | 1 << c) : (cfg.CampaignChapters & ~(1 << c));
        }
        ImGui::Spacing();
        Check("Step window", "campaignPanel", &cfg.CampaignPanel, "The current step in a small window over the game.");
        ImGui::SameLine();
        ImGui::BeginDisabled(!cfg.CampaignPanel);
        Check("Locked", "campaignPanelLocked", &cfg.CampaignPanelLocked,
              "Unlocked: drag the window by its title bar to where you want it.\n"
              "Locked: it stays put, has no title bar, and clicks go through it to the game.");
        ImGui::EndDisabled();
        Check("Path to the step", "campaignPath", &cfg.CampaignPath, "Drawn by the PathFinder, on the maps and the ground.");
        {
            static constexpr const char* kDetail[] = {"Main story", "+ reward steps", "Everything"};
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Steps");
            ImGui::SameLine();
            Segmented("campaignDetail", kDetail, 3, cfg.CampaignDetail);
            Tip("Main story: only what the story needs (the bosses with permanent rewards are on it), for a fast run.\n"
                "+ reward steps: also side steps worth a reward (gems, currency, items).\n"
                "Everything: also the optional steps with no reward.");
        }
        Check("Level against the area", "campaignXp", &cfg.CampaignXp,
              "In the step window: green with full experience, yellow at the edge, red outside it.\n"
              "The band is Path of Exile 1's (3 levels plus 1 per 16 levels either side), reported for PoE2 too.");
        Check("Zone tips", "campaignTips", &cfg.CampaignTips,
              "How to find the way in zones that have a tell (glowing roots, a locust trail...), in the step window.");
        Check("Town reminders", "campaignErrands", &cfg.CampaignErrands,
              "In town, in the step window: quest items to hand in and rewards waiting there, with a path to who wants\n"
              "them, and skill points, spirit, resistances and the like left behind in the acts so far. A skill book or\n"
              "other reward you carry unused shows everywhere. Needs the quest log to be readable.");
        DrawCampaignColours(cfg);
    });

    Card("##cFollow", ICON_FA_BOOK, "Follow the quest log",
         "Reads which areas this character has entered, and which bosses and rewards are done, from the\n"
         "game's quest flags (game memory, read-only). The guide then knows how far you are, even on a\n"
         "new install. Off: only the area you are in and the steps you tick move it on.", [&] {
        Check("Follow the quest log (experimental)", "campaignQuestLog", &cfg.CampaignUseQuestLog);
        ImGui::SameLine();
        const auto& st = overlay.campaign;
        if (!cfg.CampaignEnabled || !cfg.CampaignUseQuestLog) StatusPill("Off", ToU32(pal.TextDisabled));
        else if (st.usedQuestLog) StatusPill("Reading", ToU32(pal.Success));
        else if (overlay.questLog.Get().last.status == RadarQuest::ReadStatus::NewerGame)
            StatusPill("Game updated", ToU32(pal.Warning));
        else StatusPill("Not readable", ToU32(pal.Warning));
        Tip("Not readable: the game changed where it keeps the flags. Game updated: a patch added quest flags\n"
            "AltRadar does not know yet, so none are used until AltRadar is updated. Either way the guide uses\n"
            "the area you are in. Details: Setup > Diagnostics > Quest log reader.");
    });
    ImGui::EndDisabled();
    if (!cfg.CampaignEnabled) return;

    const auto& st = overlay.campaign;
    auto progressIt = overlay.campaign.progress.find(st.character);
    if (progressIt == overlay.campaign.progress.end()) {
        Hint("Waiting for the game.");
        return;
    }
    auto& p = progressIt->second;
    DrawRewardsCard(p, st.step >= 0 ? RadarCampaign::kSteps[st.step].chapter : 0, overlay);
    bool changed = false;
    PluginUi::BeginCard("##cProgress");
    {
        char title[160];
        std::snprintf(title, sizeof(title), "Progress%s%s", st.character.empty() ? "" : "  |  ", st.character.c_str());
        Heading(ICON_FA_LIST_CHECK, title, "Done: tick the current step. Back: undo the last tick.\n"
                                           "Steps behind an area you have entered, or behind a step the game marks done, stay done.");
    }
    if (st.step >= 0) {
        const auto& step = RadarCampaign::kSteps[st.step];
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(overlay.CampaignColor(step.priority)), "%s",
                           step.text);
        ImGui::PopTextWrapPos();
        if (ImGui::Button(ICON_FA_CHECK "  Done")) changed |= RadarCampaign::Tick(p, step.id);
        ImGui::SameLine();
    } else {
        Hint("Nothing left in the chapters switched on.");
    }
    ImGui::BeginDisabled(p.ticked.empty());
    if (SubtleButton(ICON_FA_ARROW_LEFT "  Back")) changed |= RadarCampaign::Back(p);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ConfirmButton("Start over", "##resetCampaign",
                      "Forget this character's progress? Areas already entered move it on again.")) {
        p = {};
        changed = true;
    }

    // The steps of the current step's chapter (or the first chapter).
    const int chapter = st.step >= 0 ? RadarCampaign::kSteps[st.step].chapter : 0;
    ImGui::Spacing();
    ImGui::TextDisabled("%s", RadarCampaign::kChapterNames[chapter]);
    if (ImGui::BeginTable("CampaignSteps", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY,
                          ImVec2(0.f, ImGui::GetTextLineHeightWithSpacing() * 18.f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("##done", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight());
        ImGui::TableSetupColumn("Step", ImGuiTableColumnFlags_WidthStretch, 3.f);
        ImGui::TableSetupColumn("Area", ImGuiTableColumnFlags_WidthStretch, 1.f);
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < std::size(RadarCampaign::kSteps); ++i) {
            const auto& step = RadarCampaign::kSteps[i];
            if (step.chapter != chapter || !RadarCampaign::Shown(i, RadarCampaign::kAllChapters, cfg.CampaignDetail)) continue;
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const bool skipped = RadarCampaign::Skipped(p, i);
            const bool passed = RadarCampaign::PassedByArea(p, i) && !skipped && !RadarCampaign::IsTicked(p, step.id);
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
            if (passed) Tip("Done: you have entered an area further along the route, or the game marks a later step done.");
            ImGui::TableNextColumn();
            ImGui::PushTextWrapPos(0.f);
            const ImVec4 color = ImGui::ColorConvertU32ToFloat4(overlay.CampaignColor(step.priority));
            if (static_cast<int>(i) == st.step) {
                ImGui::TextColored(color, ICON_FA_ARROW_POINTER " %s", step.text);
                static int scrolledTo = -1;  // bring the current step into view once each time it changes
                if (scrolledTo != st.step) {
                    ImGui::SetScrollHereY(0.3f);
                    scrolledTo = st.step;
                }
            }
            else if (done) ImGui::TextDisabled("%s", step.text);
            else if (skipped) {
                ImGui::TextColored(color, ICON_FA_FORWARD " %s", step.text);
                Tip("Skipped: optional, and you have moved on past it. It stays here to come back to; tick it once done.");
            }
            else ImGui::TextColored(color, "%s", step.text);
            ImGui::PopTextWrapPos();
            if (*step.rewards || *step.guidance) {
                char tip[512];
                std::snprintf(tip, sizeof(tip), "%s%s%s%s", *step.rewards ? "Rewards: " : "", step.rewards,
                              *step.rewards && *step.guidance ? "\n" : "", step.guidance);
                Tip(tip);
            }
            ImGui::TableNextColumn();
            const auto* area = RadarCampaign::FindArea(step.area);
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextDisabled("%s", area ? area->name : step.area);
            if (skipped) ImGui::TextColored(PluginUi::Colors().Warning, "Skipped");
            ImGui::PopTextWrapPos();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    PluginUi::EndCard();
    if (changed) CampaignProgressChanged(overlay, pluginDir);
}

} // namespace RadarUi
