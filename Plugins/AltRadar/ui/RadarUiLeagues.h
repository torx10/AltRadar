#pragma once

// Leagues tab (Expedition and Runeshape, the Expedition planner, Azmeri wisps, each with its path)
// and the map content, wisp counter and Expedition windows.

#include "render/ExpeditionOverlay.h"
#include "render/MapContentOverlay.h"
#include "ui/RadarUiMarkers.h"

#include <set>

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
// The Expedition planner's settings: what each target is worth and which remnant mods to avoid.
inline void DrawExpeditionCard(RadarData::RadarConfig& cfg, const RadarRender::ExpeditionOverlay& exp) {
    using namespace PluginUi;
    Card("##mExpPlan", ICON_FA_BOMB, "Expedition planner",
         "Where to put the explosives: a numbered chain from the detonator, each charge within reach of the one\n"
         "before it, laid where the blasts uncover the most value (markers by type, Runeshape monoliths by each\n"
         "reward's price, rune weight and monster waves). A rune in a monolith's propagating slot goes on to every\n"
         "monster the same charge or a later one uncovers, so the plan takes such a monolith early and picks the\n"
         "reward that pays most over the whole chain. Gates and barriers that only the detonation opens are walls\n"
         "to the plan: the chain stays on your side of them, and takes what its blasts reach from there.\n"
         "It is planned again whenever a charge goes down, and stops once the detonator is pressed. Reach and\n"
         "blast radius follow the map's Expedition modifiers.", [&] {
        Check("Plan the explosives", "expPlanner", &cfg.ExpeditionPlanner);
        ImGui::BeginDisabled(!cfg.ExpeditionPlanner);
        Check("Info window", "expInfo", &cfg.ExpeditionInfo, "Charges, reach, blast radius and the plan's value.");
        ImGui::SameLine();
        Check("Locked", "expInfoLocked", &cfg.ExpeditionInfoLocked,
              "Unlocked: drag the window by its title bar.\nLocked: no title bar, and clicks go through it to the game.");
        Check("Rewards window", "expRewards", &cfg.ExpeditionRewards,
              "Every reward of the dig: the reward the plan picks at each monolith and the runes it carries on,\n"
              "the buried chests by type, the remnants' mods, and which of them the plan uncovers.");
        ImGui::SameLine();
        Check("Locked", "expRewardsLocked", &cfg.ExpeditionRewardsLocked);
        Check("All seen in the area", "expRewardsAll", &cfg.ExpeditionRewardsAll,
              "The rewards window also lists what lies outside this dig's reach and the monoliths already done.");
        Check("Next charges on the ground", "expGround", &cfg.ExpeditionOnGround,
              "The next planned charges numbered on the ground, with their blast.");
        const LabelColumn col({"Plan colour", "Blast colour", "Rune weight point", "Remnant", "Leave out below",
                               "Monolith price scale", "Map worth running from", "Monster waves", "Charges shown", "Up to",
                               RadarExpedition::kRewardNames[RadarExpedition::kResearchStrongbox],
                               RadarExpedition::kRewardNames[RadarExpedition::kGear]});
        ImGui::BeginDisabled(!cfg.ExpeditionOnGround);
        SliderIntRow(col, "Charges shown", "##expGroundSteps", &cfg.ExpeditionGroundSteps, 1, 20, "%d",
                     "How many of the next planned charges the ground shows. The maps always show the whole plan.");
        SliderFloatRow(col, "Up to", "##expGroundRange", &cfg.ExpeditionGroundRange, 60.f, 400.f, "%.0f cells",
                       "How far from you a planned charge is still drawn on the ground. Raise it with a zoomed-out camera.");
        ImGui::EndDisabled();
        col.RowNoWidth("Plan colour");
        Swatch("##expPlanColour", cfg.ExpeditionPlanColor);
        col.RowNoWidth("Blast colour");
        Swatch("##expBlastColour", cfg.ExpeditionBlastColor);
        ImGui::TextDisabled("Worth of each target, in chaos");
        Tip("The defaults are bnc-anonymous/AutoExpedition's relative worths, read as chaos. Only the ratios\n"
            "matter to the plan: set one to 0 and no charge goes out of its way for it.");
        ImGui::SameLine();
        if (ImGui::SmallButton("Defaults##expWorth"))
            for (int i = 0; i < RadarExpedition::kRewardCount; ++i)
                cfg.ExpeditionWorth[static_cast<size_t>(i)] = RadarExpedition::kDefaultWorth[i];
        using namespace RadarExpedition;
        // The unseen-marker row sits with the markers, not after the strongboxes.
        static constexpr int kOrder[kRewardCount] = {kCurrencyRare, kCurrency, kUnique, kRunes, kGems, kGear, kMaps, kGrandOther,
                                                     kChestRare, kChestMagic, kChestNormal, kRareMonster, kMonster, kUnknown,
                                                     kStrongbox, kResearchStrongbox, kVaalStrongbox, kFrozenBoss, kSentry,
                                                     kCagedRares, kFrozenMonster, kClam, kSirenEgg, kEntrance, kGate, kWispTrap,
                                                     kFrozenChest, kGoblinHut, kAntHill, kBossEgg, kCaveWall, kArenaGate, kScenery,
                                                     kKaruiTotem, kRunicHenge, kGoblinTotem, kSulphite, kBeastSkin};
        for (int i : kOrder) {
            if (i == kCurrencyRare) ImGui::TextDisabled("Reward chests (Grand digs, by map icon)");
            else if (i == kChestRare) ImGui::TextDisabled("Markers (by their model)");
            else if (i == kStrongbox) ImGui::TextDisabled("Buried strongboxes");
            else if (i == kFrozenBoss) ImGui::TextDisabled("Bosses, sentries and monsters");
            else if (i == kClam) ImGui::TextDisabled("Other blast targets (mostly logbook sites)");
            else if (i == kKaruiTotem) ImGui::TextDisabled("Special relics (their effects carry to what comes after)");
            char id[32];
            std::snprintf(id, sizeof(id), "##expWorth%d", i);
            // %.3g shows the defaults exactly (3.25, 90) and rounds a dragged value to 3 digits.
            SliderFloatRow(col, kRewardNames[i], id, &cfg.ExpeditionWorth[static_cast<size_t>(i)],
                           0.f, 200.f, "%.3g",
                           i == RadarExpedition::kUnknown ? "A marker whose model has not loaded yet (the game streams it in as you get near)."
                                                         : nullptr);
        }
        ImGui::TextDisabled("Monoliths");
        SliderFloatRow(col, "Monolith price scale", "##expPriceScale", &cfg.ExpeditionPriceScale, 0.f, 5.f, "%.2f",
                       "A monolith reward's price (POE2Fixer, in chaos) counts this much. 1 when the worths above are chaos.");
        SliderFloatRow(col, "Map worth running from", "##expMapThreshold", &cfg.ExpeditionMapThreshold, 0.f, 2000.f, "%.0f c",
                       "The rewards window says FARM when the dig's monoliths (each at its best priced reward) add up to\n"
                       "this many chaos, else SKIP. 0 turns the verdict off. It does not change the plan.");
        SliderFloatRow(col, "Rune weight point", "##expRune", &cfg.ExpeditionRuneWeightValue, 0.f, 20.f, "%.1f",
                       "A monolith reward's rune weight (POE2Fixer, Radar > RuneShape) counts this much.");
        SliderFloatRow(col, "Monster waves", "##expWaves", &cfg.ExpeditionWaveScale, 0.f, 5.f, "%.2f",
                       "What a monolith's monster waves count for: one wave per rune its reward uses, with the runes'\n"
                       "effects, and the runes it carries on to later monsters. 1 is AutoExpedition's table (a normal\n"
                       "monster 0.5, magic 6.45, rare 20, as the marker worths above); 0 leaves the waves out.");
        SliderFloatRow(col, "Remnant", "##expRemnant", &cfg.ExpeditionRemnantValue, 0.f, 100.f, "%.0f",
                       "A remnant without an avoided mod; its mods apply when a blast reaches it.");
        SliderFloatRow(col, "Leave out below", "##expMin", &cfg.ExpeditionMinValue, 0.f, 100.f, "%.0f",
                       "Targets worth less than this are not planned for.");

        // Every remnant mod seen here, ticked when no blast may set it off.
        std::set<std::string> here;
        for (const auto& [id, t] : exp.targets)
            for (const auto& m : t.mods) here.insert(m);
        for (const auto& m : cfg.ExpeditionAvoidMods) here.insert(m);
        ImGui::TextDisabled("Remnant mods to avoid");
        Tip("A charge is never planned where its blast would reach a remnant with a ticked mod.\n"
            "Mods appear here once a remnant has been near enough to read.");
        if (here.empty()) Hint("No remnant read yet.");
        for (const auto& m : here) {
            auto& avoid = cfg.ExpeditionAvoidMods;
            const auto it = std::find(avoid.begin(), avoid.end(), m);
            bool on = it != avoid.end();
            ImGui::PushID(m.c_str());
            if (ImGui::Checkbox(RadarExpedition::ModLabel(m).c_str(), &on)) {
                if (on) avoid.push_back(m);
                else avoid.erase(it);
            }
            ImGui::PopID();
            Tip(m.c_str());
        }
        ImGui::EndDisabled();
    });
}

inline const char* ExpeditionStatusText(const RadarRender::ExpeditionOverlay& exp, char* buf, size_t size) {
    using S = RadarRender::ExpeditionOverlay::Status;
    const auto* plan = exp.plan ? &exp.plan->plan : nullptr;
    switch (exp.status) {
        case S::Detonated: return "Detonated: the dig is under way.";
        case S::Computing: return plan ? "Plan outdated, computing route..." : "Computing route...";
        case S::Ready:
            if (!plan || plan->steps.empty()) return "Nothing worth a charge within reach.";
            std::snprintf(buf, size, "Plan: %zu charge%s uncover %.0fc%s", plan->steps.size(),
                          plan->steps.size() == 1 ? "" : "s", plan->value,
                          plan->unused > 0 ? (", " + std::to_string(plan->unused) + " spare").c_str() : "");
            return buf;
        default: return "";
    }
}

// Charges, reach and the plan's state. Returns true when it was closed (the caller saves).
inline bool DrawExpeditionInfo(PluginSDK::Context* ctx, RadarData::RadarConfig& cfg,
                               const RadarRender::ExpeditionOverlay& exp, const PluginSDK::Snapshot& snap) {
    if (!ctx || !cfg.ExpeditionPlanner || !cfg.ExpeditionInfo || !exp.present) return false;
    const auto o = InfoWindowFor("expedition", "Expedition", cfg.ExpeditionInfoLocked, snap, 0.30f);
    ImGui::SetNextWindowBgAlpha(0.7f);
    {
        PluginSDK::InfoWindow window(ctx->Overlay, o, &cfg.ExpeditionInfo);
        if (window) {
            const int placed = static_cast<int>(exp.placed.size());
            if (exp.totalKnown) ImGui::Text(ICON_FA_BOMB "  Charges %d / %d", placed, exp.total);
            else {
                ImGui::Text(ICON_FA_BOMB "  Charges %d / ~%d", placed, exp.total);
                PluginUi::Tip("Estimated: the game holds the total once the first charge is down.");
            }
            ImGui::TextDisabled("Reach %.0f  |  blast %.0f  |  %s", exp.phys.reach, exp.phys.radius,
                                exp.mods.logbook ? "Logbook" : exp.phys.grand ? "Grand" : "normal");
            if (exp.mods.placementPct || exp.mods.radiusPct || exp.mods.areaPct)
                ImGui::TextDisabled("Map: reach %+d%%, blast %+d%%, area %+d%%", exp.mods.placementPct, exp.mods.radiusPct,
                                    exp.mods.areaPct);
            char buf[160];
            ImGui::TextUnformatted(ExpeditionStatusText(exp, buf, sizeof(buf)));
        }
    }
    return !cfg.ExpeditionInfo;
}

// The dig's rewards and what the plan does with them. Returns true when it was closed.
inline bool DrawExpeditionRewards(PluginSDK::Context* ctx, RadarData::RadarConfig& cfg,
                                  RadarRender::ExpeditionOverlay& exp, const PluginSDK::Snapshot& snap) {
    using Kind = RadarExpedition::Kind;
    if (!ctx || !cfg.ExpeditionPlanner || !cfg.ExpeditionRewards || !exp.present) return false;
    const auto o = InfoWindowFor("expeditionRewards", "Expedition rewards", cfg.ExpeditionRewardsLocked, snap, 0.48f);
    ImGui::SetNextWindowBgAlpha(0.7f);
    {
        PluginSDK::InfoWindow window(ctx->Overlay, o, &cfg.ExpeditionRewards);
        if (window) {
            const PluginUi::Palette pal = PluginUi::Colors();
            auto shown = [&](const RadarRender::ExpeditionOverlay::Target& t) {
                return cfg.ExpeditionRewardsAll || (t.inEncounter && !t.completed);
            };
            auto state = [&](const RadarRender::ExpeditionOverlay::Target& t) {
                if (t.completed) ImGui::TextDisabled("done");
                else if (t.covered) ImGui::TextColored(pal.Success, "uncovered");
                else if (t.planned) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ImGui::ColorConvertFloat4ToU32(cfg.ExpeditionPlanColor)), "planned");
                else if (!t.inEncounter) ImGui::TextDisabled("out of reach");
                else if (t.avoid) ImGui::TextColored(pal.Error, "avoided");
                else if (t.value <= 0.f) ImGui::TextDisabled("no value set");
                else ImGui::TextDisabled("left out");
            };
            float uncovered = 0.f;
            for (const auto& [id, t] : exp.targets)
                if (t.inEncounter && t.covered) uncovered += t.value;
            ImGui::Text("Planned %.0fc  |  uncovered %.0fc", exp.PlannedValue(), uncovered);
            PluginUi::Tip("Planned is what the remaining charges add, runes carried on included. A monolith counts the one\n"
                "reward the plan picks (its price, rune weight and monster waves); an unpriced reward counts 0 here, not\n"
                "as worthless. Chests count the worth set per type in the Leagues tab.");
            if (const auto worth = exp.MapWorth(); worth.monoliths > 0) {
                ImGui::SameLine();
                ImGui::Text("|  on map %.0fc%s", worth.chaos, worth.unpriced ? "?" : "");
                PluginUi::Tip("Every monolith of the dig not yet done, each at its best priced reward, whether or not the plan\n"
                              "takes it (skipped ones too). A question mark: some rewards have no price yet.");
                if (const int v = worth.Verdict(cfg.ExpeditionMapThreshold); v >= 0) {
                    ImGui::SameLine();
                    ImGui::TextColored(v ? pal.Success : pal.Error, v ? "FARM" : "SKIP");
                    PluginUi::Tip("Against \"Map worth running from\" in the Leagues tab.");
                }
            }

            if (ImGui::BeginTable("##expMonoliths", 6, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
                bool any = false;
                for (auto& [id, t] : exp.targets) {
                    if (t.kind != Kind::Monolith || !shown(t)) continue;
                    if (!any) {
                        ImGui::TableSetupColumn("Monolith");
                        ImGui::TableSetupColumn("Reward");
                        ImGui::TableSetupColumn("Price");
                        ImGui::TableSetupColumn("Carries");
                        ImGui::TableSetupColumn("");
                        ImGui::TableSetupColumn("Plan");
                        ImGui::TableHeadersRow();
                        any = true;
                    }
                    // The plan's pick where it has one, else the best priced.
                    const RadarRender::ExpeditionOverlay::Target::Option* o = nullptr;
                    if (t.pick >= 0) o = &t.options[static_cast<size_t>(t.pick)];
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(t.name.empty() ? "Runeshape" : t.name.c_str());
                    ImGui::TableNextColumn();
                    const std::string& label = o ? o->label : t.best;
                    if (label.empty()) ImGui::TextDisabled("-");
                    else ImGui::TextUnformatted(label.c_str());
                    if (o && o->label != t.best && !t.best.empty())
                        PluginUi::Tip(("The plan picks this over " + t.best + " for the runes it carries on or its waves.").c_str());
                    ImGui::TableNextColumn();
                    if (const float price = o ? o->price : t.price; price > 0.f) ImGui::Text("%.0fc", price);
                    else ImGui::TextDisabled("?");
                    ImGui::TableNextColumn();
                    if (o && !o->carries.empty()) ImGui::TextUnformatted(o->carries.c_str());
                    else ImGui::TextDisabled("-");
                    ImGui::TableNextColumn();
                    state(t);
                    ImGui::TableNextColumn();
                    char button[48];
                    std::snprintf(button, sizeof(button), "%s##expChoice%u", RadarExpedition::ChoiceName(t.choice), id);
                    if (ImGui::SmallButton(button)) t.choice = RadarExpedition::NextChoice(t.choice);
                    PluginUi::Tip("Auto: the plan weighs this monolith with the rest. Force: the plan goes for it whatever it is\n"
                                  "worth. Skip: the plan leaves it out. Click to change; kept for this dig, also after a hideout trip.");
                }
                ImGui::EndTable();
            }

            // Markers and strongboxes by type: how many, and how many the plan and the placed charges reach.
            struct Row { int count = 0, planned = 0, uncovered = 0; };
            Row rows[RadarExpedition::kRewardCount];
            int props = 0, propsSet = 0;
            for (const auto& [id, t] : exp.targets) {
                if (t.kind == Kind::Prop && shown(t)) {
                    ++props;
                    propsSet += t.planned || t.covered;
                }
                if ((t.kind != Kind::Marker && t.kind != Kind::Strongbox && t.kind != Kind::Boss && t.kind != Kind::Sentry
                     && t.kind != Kind::Other && !(t.kind == Kind::Remnant && t.reward != RadarExpedition::kUnknown)) || !shown(t)) continue;
                auto& r = rows[t.reward];
                ++r.count;
                r.planned += t.planned && !t.covered;
                r.uncovered += t.covered;
            }
            if (ImGui::BeginTable("##expChests", 4, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
                bool any = false;
                for (int i = 0; i < RadarExpedition::kRewardCount; ++i) {
                    if (!rows[i].count) continue;
                    if (!any) {
                        ImGui::TableSetupColumn("Markers");
                        ImGui::TableSetupColumn("Found");
                        ImGui::TableSetupColumn("Planned");
                        ImGui::TableSetupColumn("Uncovered");
                        ImGui::TableHeadersRow();
                        any = true;
                    }
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(RadarExpedition::kRewardNames[i]);
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", rows[i].count);
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", rows[i].planned);
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", rows[i].uncovered);
                }
                ImGui::EndTable();
            }

            if (props) {
                ImGui::Text("Explodable props: %d, %d set off by the plan", props, propsSet);
                PluginUi::Tip("Barrels, Faridun explosives and oil wells go off when a blast reaches them, uncovering what\n"
                    "lies within their own, larger radius.");
            }
            for (const auto& [id, t] : exp.targets) {
                if (t.kind != Kind::Remnant || !shown(t)) continue;
                ImGui::PushID(static_cast<int>(id));
                ImGui::TextColored(t.avoid ? pal.Error : pal.Text, "%s Remnant", t.avoid ? ICON_FA_BAN : ICON_FA_GEM);
                ImGui::SameLine();
                state(t);
                if (t.mods.empty()) ImGui::TextDisabled("    mods not read yet");
                for (const auto& m : t.mods)
                    ImGui::TextColored(RadarExpedition::IsDownside(m) ? pal.Warning : pal.TextDisabled, "    %s",
                                       RadarExpedition::ModLabel(m).c_str());
                ImGui::PopID();
            }
        }
    }
    return !cfg.ExpeditionRewards;
}

inline void DrawLeaguesTab(RadarData::RadarConfig& cfg, RadarData::IconTables& icons, PluginSDK::Context* ctx,
                           const RadarRender::ExpeditionOverlay& expedition) {
    using namespace PluginUi;
    TwoColumns("##leagueCols", [&] {
        Card("##mMapContent", ICON_FA_MAP, "Map content",
             "What the map you are in has, known as you enter it.", [&] {
            Check("Map content window", "mapContent", &cfg.MapContentPanel,
                  "Lists the map's Breach, Abyss, Ritual, Expedition, Essences, Azmeri spirit, Delirium and Incursion,\n"
                  "from the map's own stats and what you have seen in it. Hidden when it has none, and in towns.\n"
                  "An Abyss counts its pits: closed, of those you have come across, and \"more?\" for those only guessed\n"
                  "(Show Abyss pits from afar).");
            ImGui::SameLine();
            ImGui::BeginDisabled(!cfg.MapContentPanel);
            Check("Locked", "mapContentLocked", &cfg.MapContentLocked,
                  "Unlocked: drag the window by its title bar to where you want it.\n"
                  "Locked: it stays put, has no title bar, and clicks go through it to the game.");
            ImGui::EndDisabled();
            Check("Show where the Breach should be", "breachPreview", &cfg.BreachPreview,
                  "A faded Breach marker before the Breach comes into range, worked out from the map's terrain.\n"
                  "\"Breach?\" marks each possible place when there are a few. It looks like the Breach rule on the\n"
                  "Markers tab; tick Path there to be led to it.");
            Check("Show supply chests from afar", "supplyPreview", &cfg.SupplyPreview,
                  "A faded marker where one of the Conquerors' supply chests should be, told by the props around it,\n"
                  "within about 20 cells. It goes when you open the chest, or when you get there and find none.\n"
                  "It looks like the Conquerors supplies rule on the Markers tab; tick Path there to be led to one.");
            Check("Show Abyss pits from afar", "abyssPitPreview", &cfg.AbyssPitPreview,
                  "A faded marker where an Abyss pit seems to be, guessed from the rubble scattered around it, so some\n"
                  "will be wrong. A pit you have seen stays marked until it is closed. It looks like the Abyss rule on\n"
                  "the Markers tab; tick Path there to be led to the nearest.");
        });
        Card("##mIncursion", ICON_FA_GEM, "Incursion", nullptr, [&] {
            Check("Show the crystals' order", "incursionCrystals", &cfg.IncursionCrystals,
                  "Numbers the crystals around the altar on both maps: green once done, a gold ring and a line to the\n"
                  "next one, and how many are done at the altar.");
            ImGui::BeginDisabled(!cfg.IncursionCrystals);
            Check("Path to the next crystal", "incursionPath", &cfg.IncursionPath);
            ImGui::EndDisabled();
            Check("Name the Temple's workbenches", "incursionBenches", &cfg.IncursionBenches,
                  "What each one does, on the large map.");
        });
        Card("##mRuneshape", ICON_FA_GEM, "Expedition and Runeshape",
             "Rune weights come from POE2Fixer (Radar > RuneShape); a plugin cannot change them.", [&] {
            Check("Show weights on the map", "runeWeights", &cfg.RuneShapeShowWeights);
            Check("Mark runes worth carrying", "runeCarried", &cfg.RuneShapeMarkCarried,
                  "Writes Opulent or Power by a monolith with a reward that carries that rune on to the monoliths\n"
                  "after it: Opulent makes them worth more, Power lifts the other runes.");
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
        DrawExpeditionCard(cfg, expedition);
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
            Check("Find free Azmeri spirits", "spiritTrack", &cfg.TrackAzmeriSpirits,
                  "Free spirits are untouchable ghosts POE2Fixer does not hand plugins. This reads them from the\n"
                  "game's own list of nearby entities every 3 seconds (at most 2 ms a frame) and follows each one\n"
                  "every frame, so the Free Wisp markers show, named by animal (\"Vivid Wolf\").");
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

// The encounters this map has, in a window with the host's gear menu. Returns true when it was closed.
inline bool DrawMapContent(PluginSDK::Context* ctx, RadarData::RadarConfig& cfg, const RadarRender::MapContentOverlay& map,
                           const std::string& incursion, const PluginSDK::Snapshot& snap) {
    if (!ctx || !cfg.MapContentPanel || !map.inMap || !map.content.Any()) return false;
    const auto o = InfoWindowFor("mapContent", "Map content", cfg.MapContentLocked, snap, 0.18f);
    ImGui::SetNextWindowBgAlpha(0.6f);
    {
        PluginSDK::InfoWindow window(ctx->Overlay, o, &cfg.MapContentPanel);
        if (window)
            for (size_t i = 0; i < RadarContent::kKindCount; ++i) {
                const auto kind = static_cast<RadarContent::Kind>(i);
                const int n = map.content.CountOf(kind);
                if (kind == RadarContent::Kind::Abyss && n > 0)
                    if (const std::string pits = map.finds.PitLine(cfg.AbyssPitPreview); !pits.empty()) {
                        ImGui::TextUnformatted(pits.c_str());
                        continue;
                    }
                if (kind == RadarContent::Kind::Incursion && !incursion.empty()) {
                    ImGui::TextUnformatted(incursion.c_str());
                    continue;
                }
                if (n > 1) ImGui::Text("%s x%d", RadarContent::kKindNames[i], n);
                else if (n == 1) ImGui::TextUnformatted(RadarContent::kKindNames[i]);
            }
    }
    return !cfg.MapContentPanel;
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
