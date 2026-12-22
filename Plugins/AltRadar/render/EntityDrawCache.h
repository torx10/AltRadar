#pragma once

// The entity markers for this frame, rebuilt when the entity list changes, plus markers remembered
// until the area changes (rules with Remember until zone). A rule with "When done" set reads its
// entities' minimap icon to tell a finished encounter (data/EncounterState.h); one with "Hide when
// underground" reads its monsters' Targetable. Both only for the entities those rules match.

#include "EntityClassifier.h"
#include "EntityMarkers.h"
#include "MapProjection.h"
#include "PoiDrawCache.h"
#include "data/EncounterState.h"
#include "data/RadarConfig.h"
#include "data/TargetDatabase.h"
#include "data/TextUtil.h"
#include "plugin_sdk/PluginSDK.h"

#include <imgui.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <unordered_set>
#include <unordered_map>
#include <vector>

namespace RadarRender {

inline constexpr float kLargeMapMarkerOffsetX = 2.0f;

struct EntityDrawCache {
    struct RememberedMarker {
        std::string             ruleId;
        size_t                  ruleIndex = SIZE_MAX;
        float                   gridX = 0.f;
        float                   gridY = 0.f;
        float                   terrainZ = 0.f;
        RadarData::MarkerShape  markerShape = RadarData::MarkerShape::None;
        float                   markerSize = 0.f;
        ImU32                   markerColor = 0;
        std::string             label;
    };

    std::vector<RadarData::EntityDrawCmd> cmds;
    std::array<int, 5> wispCounts{};  // drawn wisp deposits by RadarData::WispKindIndex
    struct WispDeposit {
        float gridX = 0.f, gridY = 0.f;
        int kind = 4;      // RadarData::WispKindIndex
        float size = 1.f;  // RadarData::WispSizeScale
    };
    std::vector<WispDeposit> wispDeposits;  // for the harvest route
    // The nearest drawn entity of each rule with Path ticked (DisplayRule::navigable).
    struct PathHit {
        size_t ruleIndex = SIZE_MAX;
        uint32_t id = 0;
        float gridX = 0.f, gridY = 0.f, dist2 = 0.f;
        ImU32 color = 0;
        std::string label;
    };
    std::vector<PathHit> pathHits;
    // Monster mods by entity address, re-read once a second: the spirit rules read every
    // monster's mods, and mods rarely change (a possession is caught within a second).
    // shortcut: an address reused by a new entity in the same area keeps the old mods for up to
    // a second; key by entity id if that ever shows.
    struct CachedMods {
        std::chrono::steady_clock::time_point readAt;
        std::vector<PluginSDK::MonsterMod> mods;
    };
    std::unordered_map<uintptr_t, CachedMods> modCache;
    // Buff names the same way, re-read four times a second: a monster walks into and out of
    // Amanamu's Void, and a possession's stacks grow as touched monsters die.
    struct CachedBuffs {
        std::chrono::steady_clock::time_point readAt;
        std::vector<std::string> names;
    };
    std::unordered_map<uintptr_t, CachedBuffs> buffCache;
    // Stats as often, only for rules that show one: a free wisp's empowerment grows as it touches.
    struct CachedStats {
        std::chrono::steady_clock::time_point readAt;
        std::vector<std::pair<int, int>> values;
    };
    std::unordered_map<uintptr_t, CachedStats> statCache;
    std::unordered_map<std::string, RememberedMarker> remembered;
    // Finished encounters, kept per area (data/EncounterState.h), and minimap icon ids by entity
    // address, re-read twice a second: an encounter's icon changes once, when it ends.
    RadarData::EncounterMemory encounters;
    struct CachedIcon {
        std::chrono::steady_clock::time_point readAt;
        std::string id;
    };
    std::unordered_map<uintptr_t, CachedIcon> iconCache;
    const std::string& IconIdOf(PluginSDK::Context* ctx, const PluginSDK::Entity& e, std::chrono::steady_clock::time_point now) {
        auto& cached = iconCache[e.Address];
        if (cached.readAt == std::chrono::steady_clock::time_point{} || now - cached.readAt >= std::chrono::milliseconds(500)) {
            cached.id = PoiDrawCache::MinimapIconId(ctx, e);
            cached.readAt = now;
        }
        return cached.id;
    }
    std::unordered_set<std::string>                  liveRememberedKeys;
    uint64_t                              lastSnapshotTime = 0;

    void Clear() {
        cmds.clear();
        wispCounts.fill(0);
        wispDeposits.clear();
        pathHits.clear();
        modCache.clear();
        buffCache.clear();
        statCache.clear();
        iconCache.clear();
        remembered.clear();
        liveRememberedKeys.clear();
        lastSnapshotTime = 0;
    }

    static int QuantizeRememberedGrid(float value) {
        return static_cast<int>(std::floor(value * 2.f + (value >= 0.f ? 0.5f : -0.5f)));
    }

    static std::string BuildRememberedKey(const PluginSDK::Entity& e, std::string_view path,
                                          const RadarData::DisplayRule* matchedRule,
                                          size_t matchedRuleIndex) {
        std::string key = matchedRule && !matchedRule->id.empty()
                              ? matchedRule->id
                              : std::string("rule#") + std::to_string(matchedRuleIndex);
        key += '|';
        key += path;
        key += '|';
        key += RadarData::NarrowPath(e.PlayerName);
        key += '|';
        if (e.Address != 0) {
            key += 'a';
            key += std::to_string(static_cast<unsigned long long>(e.Address));
        } else {
            key += 'g';
            key += std::to_string(QuantizeRememberedGrid(e.GridPositionX));
            key += ',';
            key += std::to_string(QuantizeRememberedGrid(e.GridPositionY));
        }
        return key;
    }

    static bool RuleAllowsRemembered(const RememberedMarker& rememberedMarker,
                                     const RadarData::IconTables& icons) {
        const RadarData::DisplayRule* rule = nullptr;
        if (!rememberedMarker.ruleId.empty()) {
            for (const auto& candidate : icons.displayRules) {
                if (candidate.id == rememberedMarker.ruleId) {
                    rule = &candidate;
                    break;
                }
            }
        } else if (rememberedMarker.ruleIndex < icons.displayRules.size()) {
            rule = &icons.displayRules[rememberedMarker.ruleIndex];
        }
        return rule && rule->enabled && rule->rememberUntilZone;
    }

    static void SetPlayerLabel(RadarData::EntityDrawCmd& cmd, const PluginSDK::Entity& e,
                               const RadarData::RadarConfig& cfg) {
        const std::string name = RadarData::WideToUtf8(e.PlayerName);
        cmd.label = cfg.PlayerNameStyle == 1 || name.empty() ? std::string("Player") : name;
        cmd.labelScale = cfg.PlayerNameTextScale;
    }

    static bool IsSelfEntity(const PluginSDK::Entity& e, const PluginSDK::Snapshot& snap) {
        if (!snap.Player.IsValid) return false;
        if (e.EntitySubtype == PluginSDK::EntitySubtype::PlayerSelf) return true;
        if (e.Address != 0 && e.Address == snap.Player.Address) return true;
        return false;
    }

    static bool AnyRuleUsesRuneshapeColor(const RadarData::IconTables& icons) {
        for (const auto& rule : icons.displayRules) {
            if (!rule.enabled || !rule.useRuneshapeColor) continue;
            if (RadarData::IsRuneshapeColourEligible(rule)) return true;
        }
        return false;
    }

    static ImU32 RuneshapeColorToImU32(uint32_t color) {
        const uint8_t r = static_cast<uint8_t>(color & 0xFFu);
        const uint8_t g = static_cast<uint8_t>((color >> 8) & 0xFFu);
        const uint8_t b = static_cast<uint8_t>((color >> 16) & 0xFFu);
        uint8_t a = static_cast<uint8_t>((color >> 24) & 0xFFu);
        if (a == 0) a = 255;
        return IM_COL32(r, g, b, a);
    }

    // Far entities (FarEntityScan, data/FarEntityScan.h) come from the game's sleeping map: the
    // server stopped updating them, so a chest may be open or a monster gone. Only the kinds worth
    // walking to.
    static bool IsWorthwhileFarEntity(const PluginSDK::Entity& e) {
        switch (e.EntityType) {
        case PluginSDK::EntityType::Chest: return !e.IsChestOpened;
        case PluginSDK::EntityType::Shrine: return true;
        case PluginSDK::EntityType::Monster: return e.Rarity >= 2;  // rare or unique
        default: return false;
        }
    }

    // Whether an entity is drawn at all, before its rules are looked at (also the Markers tab list).
    static bool ShouldListEntity(const PluginSDK::Entity& e, const RadarData::RadarConfig& cfg) {
        if (e.EntityState == PluginSDK::EntityState::Useless) return false;
        const bool wisp = e.EntityType == PluginSDK::EntityType::AzmeriWisp;
        if (e.IsSleeping && !wisp && !(cfg.FarEntityScan && IsWorthwhileFarEntity(e))) return false;
        if (cfg.HideOutsideNetworkBubble && e.Zone == PluginSDK::NearbyZone::Far && !wisp && !e.IsSleeping)
            return false;
        if (e.EntityType == PluginSDK::EntityType::Monster && e.CurrentHP <= 0) {
            if (RadarData::IsSlain(e.CurrentHP, e.MaxHP)) return false;  // dead
            // No life read: a sleeping (far) monster has none, and a free Azmeri spirit has no Life at
            // all (an untouchable ghost; WhatsAnAzmeriWisp finds them by path alone). Other awake
            // monsters without life are invisible effects and daemons, not drawn.
            if (!e.IsSleeping && e.Path.find(L"TormentedSpirits/") == std::wstring::npos) return false;
        }
        return true;
    }

    static ImU32 HalveAlpha(ImU32 c) {
        const ImU32 a = ((c >> IM_COL32_A_SHIFT) & 0xFFu) / 2u;
        return (c & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
    }

    void Rebuild(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap,
                 const RadarData::RadarConfig& cfg, const RadarData::TargetDatabase& db,
                 const RadarData::IconTables& icons) {
        cmds.clear();
        wispCounts.fill(0);
        wispDeposits.clear();
        pathHits.clear();
        liveRememberedKeys.clear();
        const auto now = std::chrono::steady_clock::now();
        const MonsterModsLookup modsLookup = [&](const PluginSDK::Entity& e) -> const std::vector<PluginSDK::MonsterMod>& {
            auto& cached = modCache[e.Address];
            if (cached.readAt == std::chrono::steady_clock::time_point{} || now - cached.readAt >= std::chrono::seconds(1)) {
                cached.mods = ctx->Components.EnumerateMonsterMods(e.Components.OMP);
                cached.readAt = now;
            }
            return cached.mods;
        };
        const BuffNamesLookup buffsLookup = [&](const PluginSDK::Entity& e) -> const std::vector<std::string>& {
            auto& cached = buffCache[e.Address];
            if (cached.readAt == std::chrono::steady_clock::time_point{} || now - cached.readAt >= std::chrono::milliseconds(250)) {
                cached.names = ReadBuffNames(ctx, e);
                cached.readAt = now;
            }
            return cached.names;
        };
        const StatValuesLookup statsLookup = [&](const PluginSDK::Entity& e) -> const std::vector<std::pair<int, int>>& {
            auto& cached = statCache[e.Address];
            if (cached.readAt == std::chrono::steady_clock::time_point{} || now - cached.readAt >= std::chrono::milliseconds(250)) {
                cached.values = ReadStatValues(ctx, e);
                cached.readAt = now;
            }
            return cached.values;
        };
        if (!ctx) return;
        encounters.Enter(RadarExpedition::AreaKey(snap.CurrentAreaName, snap.CurrentAreaHash));
        std::unordered_map<uint32_t, ImU32> runeshapeColors;
        if (AnyRuleUsesRuneshapeColor(icons)) {
            try {
                for (const auto& runeshape : ctx->Runeshape.Runeshapes()) {
                    if (runeshape.entityId == 0 || runeshape.entityId > 0xFFFFFFFFull) continue;
                    runeshapeColors.emplace(static_cast<uint32_t>(runeshape.entityId),
                                            RuneshapeColorToImU32(runeshape.color));
                }
            } catch (...) {
            }
        }
        cmds.reserve(static_cast<size_t>(std::min(cfg.MaxEntitiesDrawn, 2048)));

        // Live entities first, so far (sleeping) ones never push them past MaxEntitiesDrawn.
        std::vector<const PluginSDK::Entity*> order;
        order.reserve(snap.Entities.size());
        for (const auto& e : snap.Entities) order.push_back(&e);
        std::stable_partition(order.begin(), order.end(), [](const PluginSDK::Entity* e) { return !e->IsSleeping; });

        int count = 0;
        for (const PluginSDK::Entity* entity : order) {
            const auto& e = *entity;
            if (count >= cfg.MaxEntitiesDrawn) break;
            if (!e.IsValid) continue;
            if (IsSelfEntity(e, snap)) continue;
            if (!ShouldListEntity(e, cfg)) continue;
            const bool wisp = e.EntityType == PluginSDK::EntityType::AzmeriWisp;

            const std::string path = RadarData::NarrowPath(e.Path);
            if (!path.empty() && db.ignorePatterns.MatchesAny(path)) continue;

            RadarData::EntityDrawCmd cmd;
            cmd.gridX = e.GridPositionX;
            cmd.gridY = e.GridPositionY;
            cmd.terrainZ = e.TerrainHeight;

            const auto marker = ClassifyEntity(ctx, e, path, icons, cfg, &modsLookup, &buffsLookup, &statsLookup);
            if (!marker.matched || marker.hidden) continue;
            // A monster hidden underground, for rules that leave those out: alive but not targetable.
            if (marker.matchedRule && marker.matchedRule->hideUnderground && e.EntityType == PluginSDK::EntityType::Monster
                && e.Components.Targetable != 0) {
                const auto t = ctx->Components.ReadTargetable(e.Components.Targetable);
                if (t.Valid && (!t.IsTargetable || t.HiddenFromPlayer)) continue;
            }
            // A finished encounter: dimmed with no path, or not drawn, as its rule says.
            bool done = false;
            if (marker.matchedRule) {
                const auto when = RadarData::WhenDoneOf(marker.matchedRule->encounter);
                if (when != RadarData::WhenDone::Keep) {
                    const std::string key = RadarData::EncounterMemory::KeyOf(marker.matchedRule->id, path, e.GridPositionX, e.GridPositionY);
                    done = encounters.Finished(key);
                    if (!done && e.Components.HasMinimapIcon() && RadarData::IsFinishedIcon(IconIdOf(ctx, e, now))) {
                        done = true;
                        encounters.MarkFinished(key);
                    }
                    if (done && when == RadarData::WhenDone::Hide) continue;
                }
            }
            cmd.markerShape = marker.style.shape;
            cmd.markerSize = marker.style.size;
            cmd.markerColor = marker.style.color;
            cmd.label = marker.style.label;
            if (cfg.ShowPlayerNames && e.EntitySubtype == PluginSDK::EntitySubtype::PlayerOther)
                SetPlayerLabel(cmd, e, cfg);
            if (wisp) {
                const std::string model = ctx && e.Components.Animated
                                              ? ctx->Components.ReadAnimated(e.Components.Animated).Path
                                              : std::string{};
                const int kind = RadarData::WispKindIndex(model);
                const float size = RadarData::WispSizeScale(model);
                ++wispCounts[static_cast<size_t>(kind)];
                wispDeposits.push_back({e.GridPositionX, e.GridPositionY, kind, size});
                if (cfg.ScaleWispsBySize) cmd.markerSize *= size;
            }
            if (marker.useRuneshapeColor && e.Id != 0) {
                if (const auto it = runeshapeColors.find(e.Id); it != runeshapeColors.end())
                    cmd.markerColor = it->second;
            }
            if (e.IsSleeping && !wisp) cmd.markerColor = HalveAlpha(cmd.markerColor);
            if (done) cmd.markerColor = RadarData::DimmedColor(cmd.markerColor);

            if (marker.matchedRule && marker.matchedRule->navigable && snap.Player.IsValid && !done) {
                const float dx = e.GridPositionX - snap.Player.GridPositionX, dy = e.GridPositionY - snap.Player.GridPositionY;
                const float d2 = dx * dx + dy * dy;
                auto hit = std::find_if(pathHits.begin(), pathHits.end(),
                                        [&](const PathHit& h) { return h.ruleIndex == marker.matchedRuleIndex; });
                if (hit == pathHits.end()) hit = pathHits.insert(pathHits.end(), PathHit{marker.matchedRuleIndex});
                else if (hit->dist2 <= d2) hit = pathHits.end();
                if (hit != pathHits.end()) {
                    hit->id = e.Id;
                    hit->gridX = e.GridPositionX;
                    hit->gridY = e.GridPositionY;
                    hit->dist2 = d2;
                    hit->color = cmd.markerColor;
                    hit->label = !cmd.label.empty() ? cmd.label : marker.matchedRule->name;
                }
            }

            if (!cfg.UseLegacyClassifier && marker.matchedRule
                && marker.matchedRule->rememberUntilZone
                && cmd.markerShape != RadarData::MarkerShape::None && cmd.markerSize > 0.f) {
                const std::string key =
                    BuildRememberedKey(e, path, marker.matchedRule, marker.matchedRuleIndex);
                liveRememberedKeys.insert(key);
                remembered[key] = RememberedMarker{marker.matchedRule->id,
                                                   marker.matchedRuleIndex,
                                                   cmd.gridX,
                                                   cmd.gridY,
                                                   cmd.terrainZ,
                                                   cmd.markerShape,
                                                   cmd.markerSize,
                                                   cmd.markerColor,
                                                   cmd.label};
            }

            cmds.push_back(cmd);
            ++count;
        }

        for (auto it = remembered.begin(); it != remembered.end();) {
            if (!RuleAllowsRemembered(it->second, icons)) {
                it = remembered.erase(it);
                continue;
            }
            const auto& key = it->first;
            const auto& rememberedMarker = it->second;
            if (liveRememberedKeys.contains(key)) {
                ++it;
                continue;
            }
            if (rememberedMarker.markerShape == RadarData::MarkerShape::None
                || rememberedMarker.markerSize <= 0.f) {
                ++it;
                continue;
            }
            RadarData::EntityDrawCmd cmd;
            cmd.gridX = rememberedMarker.gridX;
            cmd.gridY = rememberedMarker.gridY;
            cmd.terrainZ = rememberedMarker.terrainZ;
            cmd.markerShape = rememberedMarker.markerShape;
            cmd.markerSize = rememberedMarker.markerSize;
            cmd.markerColor = rememberedMarker.markerColor;
            cmd.label = rememberedMarker.label;
            cmds.push_back(std::move(cmd));
            ++it;
        }

        if (snap.Player.IsValid) {
            if (auto marker = ClassifySelf(icons, cfg)) {
                RadarData::EntityDrawCmd cmd;
                cmd.gridX = snap.Player.GridPositionX;
                cmd.gridY = snap.Player.GridPositionY;
                cmd.terrainZ = snap.Player.TerrainHeight;
                cmd.markerShape = marker->shape;
                cmd.markerSize = marker->size;
                cmd.markerColor = marker->color;
                cmd.label = marker->label;
                if (cfg.ShowPlayerNames && cfg.PlayerNameIncludeSelf) SetPlayerLabel(cmd, snap.Player, cfg);
                cmds.push_back(cmd);
            }
        }

        lastSnapshotTime = snap.LastUpdateTime;
    }

    // scale: the map's marker size (RadarConfig::MiniMapMarkerScale / LargeMapMarkerScale).
    void Draw(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, ImDrawList* dl, float scale,
              const MapLayerProjection* largeMapProj = nullptr) const {
        if (!dl || !ctx) return;
        for (const auto& c : cmds) {
            if (c.markerShape == RadarData::MarkerShape::None || c.markerSize <= 0.f) continue;
            ProjectedScreen scr;
            if (snap.LargeMap.IsVisible && largeMapProj
                && largeMapProj->mode == RadarData::MapLayerProjectionMode::Unified2D) {
                scr = ProjectGridLargeMapLayer(*largeMapProj, ctx, snap, c.gridX, c.gridY,
                                               c.terrainZ, MapLayerSubject::Entity);
            } else {
                scr = ProjectEntityGridToScreen(ctx, snap, c.gridX, c.gridY, c.terrainZ);
            }
            if (!scr.valid) continue;
            const float drawX = scr.sx + (snap.LargeMap.IsVisible ? kLargeMapMarkerOffsetX : 0.0f);
            const float size = c.markerSize * scale;
            DrawEntityMarker(dl, c.markerShape, drawX, scr.sy, size, c.markerColor);
            if (!c.label.empty())
                dl->AddText(nullptr, ImGui::GetFontSize() * c.labelScale,
                            LabelAt(ImVec2(drawX + size + 4.f, scr.sy - size - 2.f), c.label.c_str(), c.labelScale),
                            c.markerColor, c.label.c_str());
        }
    }
};

} // namespace RadarRender
