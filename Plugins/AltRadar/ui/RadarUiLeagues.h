#pragma once

// Leagues tab (Expedition and Runeshape, Azmeri wisps, each with its path) and the wisp counter
// window.

#include "ui/RadarUiMarkers.h"

namespace RadarUi {

inline RadarData::DisplayRule BuildExpeditionRuleDefault() {
    RadarData::DisplayRule rule;
    rule.enabled = true;
    rule.id = "stock.expedition";
    rule.source = RadarData::IconTables::kRuneShapeOwnedSource;
    rule.name = "Expedition";
    rule.categories = {"Other"};
    rule.matchTerms = {"Expedition2/Expedition2Encounter"};
    rule.markerShape = RadarData::MarkerShape::Square;
    rule.markerColor = {38, 230, 217, 255};
    rule.size = 7.f;
    rule.label = "Expedition";
    rule.useRuneshapeColor = true;
    return rule;
}

inline RadarData::DisplayRule& EnsureExpeditionRule(RadarData::IconTables& icons) {
    size_t keepIndex = SIZE_MAX;
    for (size_t i = 0; i < icons.displayRules.size(); ++i) {
        auto& rule = icons.displayRules[i];
        if (!RadarData::IconTables::IsRuneShapeOwnedRule(rule)) continue;
        RadarData::IconTables::NormalizeDisplayRule(rule);
        if (keepIndex == SIZE_MAX) {
            keepIndex = i;
            continue;
        }
    }
    if (keepIndex != SIZE_MAX) {
        for (size_t i = icons.displayRules.size(); i-- > 0;) {
            if (i == keepIndex || !RadarData::IconTables::IsRuneShapeOwnedRule(icons.displayRules[i])) continue;
            icons.displayRules.erase(icons.displayRules.begin() + static_cast<std::ptrdiff_t>(i));
            if (i < keepIndex) --keepIndex;
        }
        return icons.displayRules[keepIndex];
    }
    icons.displayRules.push_back(BuildExpeditionRuleDefault());
    return icons.displayRules.back();
}

// League mechanics: Expedition / Runeshape and the Azmeri wisps.
inline void DrawLeaguesTab(RadarData::RadarConfig& cfg, RadarData::IconTables& icons, PluginSDK::Context* ctx) {
    using namespace PluginUi;
    TwoColumns("##leagueCols", [&] {
        Card("##mRuneshape", ICON_FA_GEM, "Expedition and Runeshape",
             "Rune weights come from POE2Fixer (Radar > RuneShape); a plugin cannot change them.", [&] {
            Check("Show weights on the map", "runeWeights", &cfg.RuneShapeShowWeights);
            const LabelColumn col({"Minimum weight", "Marker", "Colour", "Size"});
            SliderIntRow(col, "Minimum weight", "##runeMinWeight", &cfg.RuneShapeMinimumWeight, -100, 100, "%d",
                         "Runeshapes below this weight get no weight label and no path.");
            ImGui::BeginDisabled(!cfg.EnablePathFinder);
            Check("Path to the best Runeshape", "pathRuneshape", &cfg.RuneShapePathToBest,
                  "The route to the Runeshape(s) with the highest weight (at least the minimum weight);\n"
                  "equal weights each get a path. Needs Draw paths on the Paths tab.");
            ImGui::EndDisabled();

            ImGui::Spacing();
            auto& rule = EnsureExpeditionRule(icons);
            rule.categories = {"Other"};
            rule.matchTerms = {"Expedition2/Expedition2Encounter"};
            rule.label = "Expedition";
            ImGui::PushID("RuneShapeExpeditionRule");
            Check("Expedition marker", "expeditionRule", &rule.enabled, "The marker on Expedition encounters.");
            ImGui::BeginDisabled(!rule.enabled);
            col.Row("Marker");
            DrawRuneShapeGlyphCombo("##ExpeditionGlyph", rule.markerShape);
            col.RowNoWidth("Colour");
            ImGui::Checkbox("Runeshape colour", &rule.useRuneshapeColor);
            Tip("Use the Runeshape's own colour; the swatch is used when it has none.");
            ImGui::SameLine();
            ImVec4 colorEdit = rule.markerColor.ToImVec4();
            if (Swatch("##ExpeditionFallbackColor", colorEdit)) rule.markerColor = RadarData::Rgba8::FromImVec4(colorEdit);
            SliderFloatRow(col, "Size", "##ExpeditionMarkerSize", &rule.size, 1.5f, 22.f, "%.1f");
            ImGui::EndDisabled();
            ImGui::PopID();
        });
    }, [&] {
        Card("##mWisps", ICON_FA_WIND, "Azmeri wisps",
             "Wisp deposits in the Wildwood and Flotsam.", [&] {
            Check("Size the markers by deposit", "wispScale", &cfg.ScaleWispsBySize,
                  "Large deposits 100%, medium 85%, small 70%.");
            Check("Wisp counter window", "wispCounter", &cfg.ShowWispCounter, "How many deposits of each kind the area has.");
            ImGui::SameLine();
            ImGui::BeginDisabled(!cfg.ShowWispCounter);
            Check("Locked", "wispCounterLocked", &cfg.WispCounterLocked,
                  "Unlocked: drag the window by its title bar to where you want it.\n"
                  "Locked: it stays put, has no title bar, and clicks go through it to the game.");
            ImGui::EndDisabled();
            Check("Find far deposits", "wispFar", &cfg.ScanFarWisps,
                  "Also shows the deposits outside the network bubble, in the Wildwood, the Flotsam and any map\n"
                  "where a deposit has been seen. Read from the game's far-entity list, at most 2 ms a frame;\n"
                  "Setup > Diagnostics > Far entities shows what it found and its cost.");
        });
        ImGui::BeginDisabled(!cfg.EnablePathFinder);
        Card("##pfWisps", ICON_FA_WIND, "Wisp harvest route",
             "A numbered walking route through the area's wisp deposits, picking the deposit worth the most\n"
             "per step (kind weight x size, more in dense clusters). Re-planned at most every 2 seconds.\n"
             "Needs Draw paths on the Paths tab.", [&] {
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
        ImGui::EndDisabled();
    });

    Card("##mWeights", ICON_FA_SCALE_BALANCED, "Rune weights here",
         "The weights POE2Fixer gives each Runeshape in this area and each recipe it can make: a recipe's\n"
         "weight is the sum of your per-rune weights over its slots. Change the per-rune weights in\n"
         "POE2Fixer: Radar > RuneShape (a plugin can read the results but not the weights themselves).", [&] {
        std::vector<PluginSDK::Runeshape> runeshapes;
        if (ctx) {
            try {
                runeshapes = ctx->Runeshape.Runeshapes();
            } catch (...) {
                runeshapes.clear();
            }
        }
        if (runeshapes.empty()) {
            Hint("No Runeshapes in this area. Stand in an Expedition area to see their weights.");
            return;
        }
        std::stable_sort(runeshapes.begin(), runeshapes.end(),
                         [](const auto& a, const auto& b) { return a.comboWeight > b.comboWeight; });
        bool anyWeight = false;
        for (const auto& r : runeshapes) anyWeight |= r.comboWeight != 0;
        if (!anyWeight) Hint("Every weight is 0: no per-rune weights are set in POE2Fixer (Radar > RuneShape).");
        const Palette pal = Colors();
        for (const auto& r : runeshapes) {
            ImGui::PushID(static_cast<int>(r.entityId & 0x7FFFFFFF));
            char title[160];
            std::snprintf(title, sizeof(title), "%s  |  best weight %d%s", r.anchorName.empty() ? "Runeshape" : r.anchorName.c_str(),
                          r.comboWeight, r.completed ? "  (done)" : "");
            const bool belowMin = r.comboWeight < cfg.RuneShapeMinimumWeight;
            ImGui::PushStyleColor(ImGuiCol_Text, r.completed || belowMin ? pal.TextDisabled : pal.Text);
            const bool open = Disclosure(title, "runeshape");
            ImGui::PopStyleColor();
            if (belowMin && !r.completed) Tip("Below the minimum weight: no weight label and no path.");
            if (open) {
                auto rewards = ctx->Runeshape.Rewards(r.entityId);
                std::stable_sort(rewards.begin(), rewards.end(),
                                 [](const auto& a, const auto& b) { return a.comboWeight > b.comboWeight; });
                if (rewards.empty()) Hint("No recipes read yet.");
                else if (ImGui::BeginTable("recipes", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::TableSetupColumn("Reward", ImGuiTableColumnFlags_WidthStretch, 2.f);
                    ImGui::TableSetupColumn("Weight", ImGuiTableColumnFlags_WidthStretch, 0.6f);
                    ImGui::TableSetupColumn("Runes", ImGuiTableColumnFlags_WidthStretch, 0.6f);
                    ImGui::TableSetupColumn("Price", ImGuiTableColumnFlags_WidthStretch, 0.8f);
                    ImGui::TableHeadersRow();
                    for (const auto& w : rewards) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        if (w.count > 1) ImGui::Text("%dx %s", w.count, w.name.c_str());
                        else ImGui::TextUnformatted(w.name.c_str());
                        if (!w.propagatingRunes.empty())
                            Tip(("Carries over to the next remnant: " + w.propagatingRunes).c_str());
                        ImGui::TableNextColumn();
                        if (w.comboWeight == r.comboWeight && r.comboWeight != 0) ImGui::TextColored(pal.Accent, "%d", w.comboWeight);
                        else ImGui::Text("%d", w.comboWeight);
                        ImGui::TableNextColumn();
                        ImGui::Text("%d", w.recipeSize);
                        ImGui::TableNextColumn();
                        if (w.priced) ImGui::Text("%.0fc", w.totalChaos);
                        else ImGui::TextDisabled("-");
                    }
                    ImGui::EndTable();
                }
            }
            ImGui::PopID();
        }
    });
}

// Wisp deposits by kind, in a window with the host's gear menu. Returns true when it was closed.
inline bool DrawWispCounter(PluginSDK::Context* ctx, RadarData::RadarConfig& cfg, const std::array<int, 5>& counts,
                            const PluginSDK::Snapshot& snap) {
    if (!ctx || !cfg.ShowWispCounter || std::all_of(counts.begin(), counts.end(), [](int c) { return c == 0; })) return false;
    const auto o = InfoWindowFor("wisps", "Wisps", cfg.WispCounterLocked, snap, 0.25f);
    ImGui::SetNextWindowBgAlpha(0.6f);
    {
        PluginSDK::InfoWindow window(ctx->Overlay, o, &cfg.ShowWispCounter);
        if (window)
            for (size_t i = 0; i < counts.size(); ++i)
                if (counts[i] > 0) ImGui::Text("%-8s %d", RadarData::kWispKindNames[i], counts[i]);
    }
    return !cfg.ShowWispCounter;
}

} // namespace RadarUi
