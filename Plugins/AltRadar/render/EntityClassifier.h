#pragma once

// Decides how an entity is drawn: matches it against the marker rules and icon tables and returns
// the marker style, or hidden, or no match. Pure lookup; draws nothing.

#include "data/AzmeriSpirits.h"
#include "data/IconTables.h"
#include "data/RadarConfig.h"
#include "data/RadarTypes.h"
#include "plugin_sdk/PluginSDK.h"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <optional>

namespace RadarRender {

struct EntityMarkerStyle {
    RadarData::MarkerShape shape = RadarData::MarkerShape::None;
    ImU32                  color = 0;
    float                  size = 0.f;
    std::string            label;
};

struct EntityClassification {
    bool              matched = false;
    bool              hidden = false;
    bool              useRuneshapeColor = false;
    const RadarData::DisplayRule* matchedRule = nullptr;
    size_t            matchedRuleIndex = SIZE_MAX;
    EntityMarkerStyle style{};
};

inline ImU32 MarkerColor(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return IM_COL32(r, g, b, a);
}

inline ImU32 MarkerColor(const RadarData::Rgba8& color) { return color.ToImU32(); }

inline const RadarData::IconDef* FindIconDef(
    const std::unordered_map<std::string, RadarData::IconDef>& map, const char* key) {
    const auto it = map.find(key);
    return it != map.end() ? &it->second : nullptr;
}

inline float ResolveMarkerSize(const RadarData::IconDef* def, float defaultAtlasScale,
                               float defaultMarkerSize) {
    if (!def) return defaultMarkerSize;
    if (def->scale <= 0.f) return 0.f;
    if (defaultAtlasScale <= 0.01f) return defaultMarkerSize;
    const float scaled = defaultMarkerSize * (def->scale / defaultAtlasScale);
    return std::clamp(scaled, 1.5f, 22.f);
}

inline RadarData::MarkerShape ResolveMarkerShape(const RadarData::IconDef* def,
                                                 RadarData::MarkerShape fallbackShape) {
    if (def && def->markerShape != RadarData::MarkerShape::None) return def->markerShape;
    return fallbackShape;
}

inline std::optional<EntityMarkerStyle> BuildMarker(RadarData::MarkerShape fallbackShape,
                                                    ImU32 color, float defaultMarkerSize,
                                                    float defaultAtlasScale,
                                                    const RadarData::IconDef* def) {
    const float size = ResolveMarkerSize(def, defaultAtlasScale, defaultMarkerSize);
    const auto shape = ResolveMarkerShape(def, fallbackShape);
    std::string label;
    if (def) color = MarkerColor(def->markerColor);
    if (def) label = def->label;
    if (shape == RadarData::MarkerShape::None || size <= 0.f) return std::nullopt;
    return EntityMarkerStyle{shape, color, size, label};
}

inline const char* EntityCategoryName(const PluginSDK::Entity& e) {
    using ET = PluginSDK::EntityType;
    if (e.EntitySubtype == PluginSDK::EntitySubtype::PlayerOther
        || e.EntitySubtype == PluginSDK::EntitySubtype::PlayerSelf)
        return "Player";
    switch (e.EntityType) {
        case ET::Monster:
            return "Monster";
        case ET::Chest:
            return "Chest";
        case ET::NPC:
            return "Npc";
        case ET::AreaTransition:
            return "Transition";
        case ET::Shrine:
        case ET::OtherImportant:
        case ET::DeliriumBomb:
        case ET::DeliriumSpawner:
        case ET::ExpeditionMarker:
        case ET::ExpeditionRemnant:
        case ET::AzmeriWisp:
            return "Object";
        default:
            return "Other";
    }
}

inline const char* EntitySubtypeName(PluginSDK::EntitySubtype subtype) {
    using ES = PluginSDK::EntitySubtype;
    switch (subtype) {
        case ES::PlayerSelf: return "PlayerSelf";
        case ES::PlayerOther: return "PlayerOther";
        case ES::ChestMagic: return "ChestMagic";
        case ES::ChestRare: return "ChestRare";
        case ES::ExpeditionChest: return "ExpeditionChest";
        case ES::BreachChest: return "BreachChest";
        case ES::Strongbox: return "Strongbox";
        case ES::JewellerStrongbox: return "JewellerStrongbox";
        case ES::ResearcherStrongbox: return "ResearcherStrongbox";
        case ES::LargeStrongbox: return "LargeStrongbox";
        case ES::OmenChest: return "OmenChest";
        case ES::SpecialNPC: return "SpecialNPC";
        case ES::POIMonster: return "POIMonster";
        case ES::PinnacleBoss: return "PinnacleBoss";
        default: return "";
    }
}

inline const char* EntityStateName(PluginSDK::EntityState state) {
    using EST = PluginSDK::EntityState;
    switch (state) {
        case EST::PlayerLeader: return "PlayerLeader";
        case EST::MonsterFriendly: return "MonsterFriendly";
        case EST::PinnacleBossHidden: return "PinnacleBossHidden";
        default: return "";
    }
}

using RadarData::MatchesRuleTerm;

inline bool MatchesNamedList(const std::vector<std::string>& values, std::string_view candidate) {
    if (values.empty()) return true;
    if (candidate.empty()) return false;
    for (const auto& value : values) {
        if (RadarData::MarkerShapeNameEquals(value, candidate)) return true;
    }
    return false;
}

inline bool MatchesDisplayRule(const RadarData::DisplayRule& rule, const PluginSDK::Entity& e,
                               std::string_view path) {
    if (!rule.enabled) return false;
    if (!rule.categories.empty()) {
        bool categoryMatch = false;
        const char* category = EntityCategoryName(e);
        for (const auto& wanted : rule.categories) {
            if (RadarData::MarkerShapeNameEquals(wanted, category)) {
                categoryMatch = true;
                break;
            }
        }
        if (!categoryMatch) return false;
    }
    if (!MatchesNamedList(rule.subtypes, EntitySubtypeName(e.EntitySubtype))) return false;
    if (!MatchesNamedList(rule.states, EntityStateName(e.EntityState))) return false;
    if (!rule.matchTerms.empty()) {
        bool any = false;
        for (const auto& term : rule.matchTerms) {
            if (MatchesRuleTerm(path, term)) {
                any = true;
                break;
            }
        }
        if (!any) return false;
    }
    return true;
}

// Returns an entity's monster mods; lets a caller reuse them across refreshes (each read is a host call).
using MonsterModsLookup = std::function<const std::vector<PluginSDK::MonsterMod>&(const PluginSDK::Entity&)>;
// Returns an entity's buff names, one per instance; the same reuse as MonsterModsLookup.
using BuffNamesLookup = std::function<const std::vector<std::string>&(const PluginSDK::Entity&)>;

// Returns an entity's stats as (key, value) pairs; the same reuse as MonsterModsLookup.
using StatValuesLookup = std::function<const std::vector<std::pair<int, int>>&(const PluginSDK::Entity&)>;

inline std::vector<std::pair<int, int>> ReadStatValues(PluginSDK::Context* ctx, const PluginSDK::Entity& e) {
    std::vector<std::pair<int, int>> out;
    if (!ctx || e.Components.Stats == 0) return out;
    for (const auto& st : ctx->Components.EnumerateStats(e.Components.Stats)) out.emplace_back(st.Key, st.Value);
    return out;
}

inline std::vector<std::string> ReadBuffNames(PluginSDK::Context* ctx, const PluginSDK::Entity& e) {
    std::vector<std::string> out;
    if (!ctx || e.Components.Buffs == 0) return out;
    for (auto& b : ctx->Components.EnumerateBuffs(e.Components.Buffs)) out.push_back(std::move(b.Name));
    return out;
}

inline EntityClassification ClassifyByRules(const PluginSDK::Entity& e, PluginSDK::Context* ctx,
                                            std::string_view path,
                                            const RadarData::IconTables& icons,
                                            const RadarData::RadarConfig& cfg,
                                            const MonsterModsLookup* modsLookup = nullptr,
                                            const BuffNamesLookup* buffsLookup = nullptr,
                                            const StatValuesLookup* statsLookup = nullptr) {
    // Read on first use and shared by every rule that needs them (each read is a host call).
    std::vector<PluginSDK::MonsterMod> ownMods;
    const std::vector<PluginSDK::MonsterMod>* mods = nullptr;
    std::vector<std::string> ownBuffs;
    const std::vector<std::string>* buffs = nullptr;
    auto readBuffs = [&]() -> const std::vector<std::string>& {
        if (!buffs) buffs = buffsLookup ? &(*buffsLookup)(e) : &(ownBuffs = ReadBuffNames(ctx, e));
        return *buffs;
    };
    std::optional<bool> friendly;
    for (size_t ruleIndex = 0; ruleIndex < icons.displayRules.size(); ++ruleIndex) {
        const auto& rule = icons.displayRules[ruleIndex];
        if (!MatchesDisplayRule(rule, e, path)) continue;
        if (cfg.RuneShapeShowWeights && RadarData::IconTables::IsRuneShapeOwnedRule(rule)) continue;
        if (!rule.rarity.empty()) {
            const char* rarity = e.Rarity >= 3 ? "Unique" : e.Rarity == 2 ? "Rare" : e.Rarity == 1 ? "Magic" : "Normal";
            if (!RadarData::MarkerShapeNameEquals(rule.rarity, rarity)) continue;
        }
        if (!rule.reaction.empty()) {
            if (!friendly)
                friendly = ctx && e.Components.Positioned
                               ? ctx->Components.ReadPositioned(e.Components.Positioned).IsFriendly
                               : e.EntityState == PluginSDK::EntityState::MonsterFriendly;
            const bool isFriendly = *friendly;
            const bool wantsFriendly = RadarData::MarkerShapeNameEquals(rule.reaction, "Friendly");
            const bool wantsHostile = RadarData::MarkerShapeNameEquals(rule.reaction, "Hostile");
            if ((wantsFriendly && !isFriendly) || (wantsHostile && isFriendly)) continue;
        }
        if (!rule.life.empty()) {
            const bool alive = !RadarData::IsSlain(e.CurrentHP, e.MaxHP);
            const bool wantsAlive = RadarData::MarkerShapeNameEquals(rule.life, "Alive");
            const bool wantsDead = RadarData::MarkerShapeNameEquals(rule.life, "Dead");
            if ((wantsAlive && !alive) || (wantsDead && alive)) continue;
        }
        if (!rule.chest.empty()) {
            const bool wantsOpened = RadarData::MarkerShapeNameEquals(rule.chest, "Opened");
            const bool wantsUnopened = RadarData::MarkerShapeNameEquals(rule.chest, "Unopened");
            if ((wantsOpened && !e.IsChestOpened) || (wantsUnopened && e.IsChestOpened)) continue;
        }
        if (!rule.poi.empty()) {
            const bool hasPoi = e.Components.MinimapIcon != 0;
            const bool wantsPoi = RadarData::MarkerShapeNameEquals(rule.poi, "Yes");
            const bool wantsNoPoi = RadarData::MarkerShapeNameEquals(rule.poi, "No");
            if ((wantsPoi && !hasPoi) || (wantsNoPoi && hasPoi)) continue;
        }
        if (!rule.mods.empty()) {
            if (!ctx || e.Components.OMP == 0) continue;
            if (!mods) {
                if (modsLookup) mods = &(*modsLookup)(e);
                else mods = &(ownMods = ctx->Components.EnumerateMonsterMods(e.Components.OMP));
            }
            bool anyMod = false;
            for (const auto& term : rule.mods) {
                for (const auto& mod : *mods) {
                    if (MatchesRuleTerm(mod.Id, term) || MatchesRuleTerm(mod.Name, term)
                        || MatchesRuleTerm(mod.Metadata, term)) {
                        anyMod = true;
                        break;
                    }
                }
                if (anyMod) break;
            }
            if (!anyMod) continue;
        }
        if (!rule.models.empty()) {
            if (!ctx || e.Components.Animated == 0) continue;
            const auto model = ctx->Components.ReadAnimated(e.Components.Animated).Path;
            bool anyModel = false;
            for (const auto& term : rule.models)
                if (MatchesRuleTerm(model, term)) {
                    anyModel = true;
                    break;
                }
            if (!anyModel) continue;
        }
        // Buffs come last: they change from moment to moment, so they are read most often, and only
        // for what every other condition already let through.
        if (!rule.buffs.empty()) {
            if (!ctx || e.Components.Buffs == 0) continue;
            if (!RadarData::AnyBuffMatches(readBuffs(), rule.buffs)) continue;
        }
        EntityClassification out;
        out.matched = true;
        out.hidden = rule.hide || rule.size <= 0.f;
        out.useRuneshapeColor =
            rule.useRuneshapeColor && RadarData::IsRuneshapeColourEligible(rule);
        out.matchedRule = &rule;
        out.matchedRuleIndex = ruleIndex;
        out.style = EntityMarkerStyle{rule.markerShape, rule.markerColor.ToImU32(),
                                      std::clamp(rule.size, 1.5f, 22.f), rule.label};
        if (!rule.stackBuff.empty() && ctx && e.Components.Buffs != 0)
            out.style.label = RadarData::LabelWithStacks(rule.label, RadarData::BuffStacks(readBuffs(), rule.stackBuff));
        if (const int key = RadarData::StatKeyOf(rule.stat); key != 0 && ctx && e.Components.Stats != 0) {
            std::vector<std::pair<int, int>> ownStats;
            const auto& stats = statsLookup ? (*statsLookup)(e) : (ownStats = ReadStatValues(ctx, e));
            out.style.label = RadarData::LabelWithValue(std::move(out.style.label), RadarData::StatValue(stats, key));
        }
        // "{spirit}": the Azmeri spirit's animal, from the path of a free one or the mods of a monster or
        // chest it went into (data/AzmeriSpirits.h).
        if (RadarSpirits::HasSpiritToken(out.style.label)) {
            std::vector<std::string_view> ids;
            if (!mods && ctx && e.Components.OMP != 0 && path.find("TormentedSpiritofthe") == std::string_view::npos) {
                if (modsLookup) mods = &(*modsLookup)(e);
                else mods = &(ownMods = ctx->Components.EnumerateMonsterMods(e.Components.OMP));
            }
            if (mods)
                for (const auto& m : *mods) ids.push_back(m.Id);
            out.style.label = RadarSpirits::LabelWithSpirits(std::move(out.style.label), RadarSpirits::SpiritAnimals(path, ids));
        }
        if (!rule.showLabel) out.style.label.clear();  // the marker alone (Show label off)
        return out;
    }
    return {};
}

inline std::optional<EntityMarkerStyle> BuildBaseMarker(const RadarData::IconTables& icons,
                                                        const char* key,
                                                        RadarData::MarkerShape shape,
                                                        ImU32 color,
                                                        float defaultMarkerSize,
                                                        float defaultAtlasScale) {
    return BuildMarker(shape, color, defaultMarkerSize, defaultAtlasScale,
                       FindIconDef(icons.baseIcons, key));
}

inline std::optional<EntityMarkerStyle> BuildChestMarker(const RadarData::IconTables& icons,
                                                         const char* key,
                                                         RadarData::MarkerShape shape,
                                                         ImU32 color,
                                                         float defaultMarkerSize,
                                                         float defaultAtlasScale) {
    return BuildMarker(shape, color, defaultMarkerSize, defaultAtlasScale,
                       FindIconDef(icons.chestIcons, key));
}

inline std::optional<EntityMarkerStyle> ClassifyLegacySelf(const RadarData::IconTables& icons) {
    return BuildBaseMarker(icons, "Self", RadarData::MarkerShape::Ring,
                           MarkerColor(77, 242, 255), 4.6f, 15.f);
}

inline EntityClassification ClassifyByLegacy(const PluginSDK::Entity& e, std::string_view path,
                                             const RadarData::IconTables& icons) {
    using ET = PluginSDK::EntityType;
    using ES = PluginSDK::EntitySubtype;
    using EST = PluginSDK::EntityState;
    (void)path;

    auto wrap = [](std::optional<EntityMarkerStyle> style) {
        EntityClassification out;
        if (style) {
            out.matched = true;
            out.style = *style;
        }
        return out;
    };

    if (e.EntityState == EST::PlayerLeader) {
        return wrap(BuildBaseMarker(icons, "Leader", RadarData::MarkerShape::Crown,
                                    MarkerColor(77, 242, 255), 5.2f, 25.f));
    }

    switch (e.EntitySubtype) {
        case ES::PlayerSelf:
            return wrap(ClassifyLegacySelf(icons));
        case ES::PlayerOther:
            return wrap(BuildBaseMarker(icons, "Player", RadarData::MarkerShape::Person,
                                        MarkerColor(77, 242, 255), 3.4f, 15.f));
        case ES::SpecialNPC:
            return wrap(BuildBaseMarker(icons, "Special NPC", RadarData::MarkerShape::Chat,
                                        MarkerColor(255, 217, 51, 242), 4.8f, 30.f));
        case ES::POIMonster:
            // A boss on the player's side keeps the game's boss flag: it is a friendly (below).
            if (e.EntityState == EST::MonsterFriendly) break;
            return wrap(BuildMarker(RadarData::MarkerShape::Skull, MarkerColor(255, 115, 0), 8.0f,
                                    30.f, &icons.poiMonsterDefault));
        case ES::PinnacleBoss:
            return wrap(BuildBaseMarker(icons, "Pinnacle Boss Not Attackable",
                                        RadarData::MarkerShape::Skull,
                                        MarkerColor(255, 115, 0), 9.0f, 30.f));
        case ES::Strongbox:
            return wrap(BuildChestMarker(icons, "Strongbox", RadarData::MarkerShape::Chest,
                                         MarkerColor(255, 179, 0), 6.0f, 30.f));
        case ES::JewellerStrongbox:
            return wrap(BuildChestMarker(icons, "Jeweller's Strongbox",
                                         RadarData::MarkerShape::Chest,
                                         MarkerColor(255, 179, 0), 6.0f, 35.f));
        case ES::ResearcherStrongbox:
            return wrap(BuildChestMarker(icons, "Researcher's Strongbox",
                                         RadarData::MarkerShape::Chest,
                                         MarkerColor(255, 179, 0), 6.0f, 35.f));
        case ES::LargeStrongbox:
            return wrap(BuildChestMarker(icons, "Large Strongbox", RadarData::MarkerShape::Chest,
                                         MarkerColor(255, 179, 0), 6.2f, 35.f));
        case ES::OmenChest:
            return wrap(BuildChestMarker(icons, "Omen Chest", RadarData::MarkerShape::Crown,
                                         MarkerColor(255, 115, 0, 242), 5.5f, 40.f));
        case ES::ChestRare:
            return wrap(BuildChestMarker(icons, "Rare Chests", RadarData::MarkerShape::Chest,
                                         MarkerColor(255, 217, 38, 242), 5.0f, 30.f));
        case ES::ChestMagic:
            return wrap(BuildChestMarker(icons, "Magic Chests", RadarData::MarkerShape::Chest,
                                         MarkerColor(115, 166, 255, 236), 4.4f, 25.f));
        case ES::BreachChest:
            return wrap(BuildMarker(RadarData::MarkerShape::Chest, MarkerColor(242, 89, 242), 5.2f,
                                    20.f, FindIconDef(icons.breachIcons, "Breach Chest")));
        case ES::ExpeditionChest:
            return wrap(BuildMarker(RadarData::MarkerShape::Chest, MarkerColor(38, 230, 217), 5.2f,
                                    60.f, FindIconDef(icons.expeditionIcons, "Generic Expedition Chests")));
        default:
            break;
    }

    if (e.EntityType == ET::Monster) {
        if (e.EntityState == EST::MonsterFriendly) {
            return wrap(BuildBaseMarker(icons, "Friendly", RadarData::MarkerShape::Person,
                                        MarkerColor(102, 255, 153, 235), 3.6f, 15.f));
        }
        if (e.Rarity == 1)
            return wrap(BuildBaseMarker(icons, "Magic Monster", RadarData::MarkerShape::Fang,
                                        MarkerColor(115, 166, 255, 247), 5.5f, 30.f));
        if (e.Rarity == 2)
            return wrap(BuildBaseMarker(icons, "Rare Monster", RadarData::MarkerShape::Claw,
                                        MarkerColor(255, 217, 38), 7.5f, 30.f));
        if (e.Rarity >= 3)
            return wrap(BuildBaseMarker(icons, "Unique Monster", RadarData::MarkerShape::Skull,
                                        MarkerColor(255, 115, 0), 8.0f, 30.f));
        return wrap(BuildBaseMarker(icons, "Normal Monster", RadarData::MarkerShape::Circle,
                                    MarkerColor(255, 51, 51, 242), 2.6f, 30.f));
    }
    if (e.EntityType == ET::NPC) {
        return wrap(BuildBaseMarker(icons, "NPC", RadarData::MarkerShape::Chat,
                                    MarkerColor(255, 217, 51, 242), 4.2f, 15.f));
    }
    if (e.EntityType == ET::Chest) {
        const ImU32 chestColor = e.IsChestOpened ? MarkerColor(128, 148, 148, 176)
                                                 : MarkerColor(140, 191, 255, 224);
        return wrap(BuildChestMarker(icons, "All Other Chest", RadarData::MarkerShape::Chest,
                                     chestColor, 4.4f, 15.f));
    }
    return {};
}

inline std::optional<EntityMarkerStyle> ClassifySelfRule(const RadarData::IconTables& icons) {
    for (const auto& rule : icons.displayRules) {
        if (!rule.enabled) continue;
        if (rule.id == "stock.player_self"
            || std::find(rule.subtypes.begin(), rule.subtypes.end(), "PlayerSelf") != rule.subtypes.end()) {
            if (rule.markerShape == RadarData::MarkerShape::None || rule.size <= 0.f) return std::nullopt;
            return EntityMarkerStyle{rule.markerShape, rule.markerColor.ToImU32(),
                                     std::clamp(rule.size, 1.5f, 22.f), rule.label};
        }
    }
    return std::nullopt;
}

inline EntityClassification ClassifyEntity(PluginSDK::Context* ctx, const PluginSDK::Entity& e,
                                           std::string_view path,
                                           const RadarData::IconTables& icons,
                                           const RadarData::RadarConfig& cfg,
                                           const MonsterModsLookup* modsLookup = nullptr,
                                           const BuffNamesLookup* buffsLookup = nullptr,
                                           const StatValuesLookup* statsLookup = nullptr) {
    return cfg.UseLegacyClassifier ? ClassifyByLegacy(e, path, icons)
                                   : ClassifyByRules(e, ctx, path, icons, cfg, modsLookup, buffsLookup, statsLookup);
}

inline std::optional<EntityMarkerStyle> ClassifySelf(const RadarData::IconTables& icons,
                                                     const RadarData::RadarConfig& cfg) {
    return cfg.UseLegacyClassifier ? ClassifyLegacySelf(icons) : ClassifySelfRule(icons);
}

} // namespace RadarRender
