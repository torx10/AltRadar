#pragma once

// Feeds data/MapContent.h and data/MapDecor.h from the game and draws what they expect before it comes
// into range, each in its own marker rule's look but faded: the Breaches ("Breach" where there is no
// other place for one, "Breach?" on each place when there are a few), the Conquerors' supply chests and
// the Abyss pits. The Map content window is in ui/RadarUiLeagues.h.

#include "EntityDrawCache.h"
#include "EntityMarkers.h"
#include "MapProjection.h"
#include "data/FarEntityScan.h"
#include "data/IconTables.h"
#include "data/MapContent.h"
#include "data/OffsetRepair.h"
#include "data/RadarConfig.h"
#include "plugin_sdk/PluginSDK.h"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace RadarRender {

class MapContentOverlay {
public:
    using Clock = std::chrono::steady_clock;

    RadarContent::MapContent content;
    std::vector<RadarContent::Preview> previews;
    bool inMap = false;

    // For the diagnostics report.
    RadarContent::StatPairs stats;   // the area's own, as last read
    bool statsStale = false;         // the host numbers the stats differently: a patch moved them
    size_t tiles = 0;

    // Supply chests and Abyss pits, told by the scenery around them. Two walks of the game's entity maps,
    // the far one first; each piece of scenery is read once an area.
    RadarContent::DecorFinds finds;
    std::vector<RadarContent::Spot> chests, pits;  // expected, not in the entity list now
    RadarFar::FarEntityScanner farDecor{RadarFar::Offsets{}, std::chrono::seconds(5)};
    RadarFar::FarEntityScanner nearDecor{RadarFar::Offsets{.sleepingMap = RadarFar::Offsets::kAwakeMap}, std::chrono::seconds(5)};

    // The marker rule a preview is drawn as; null when it is off or gone.
    static const RadarData::DisplayRule* Rule(const RadarData::IconTables& icons, std::string_view id) {
        for (const auto& r : icons.displayRules)
            if (r.id == id) return r.enabled && !r.hide ? &r : nullptr;
        return nullptr;
    }
    static constexpr std::string_view kBreachRule = "stock.breach", kSupplyRule = "stock.conquerors_supplies",
                                      kAbyssRule = "stock.abyss";

    // Offsets found again after a game patch, and what to leave out while they are not.
    void Use(const RadarRepair::OffsetRepair& repair, bool on) {
        const RadarFar::Offsets published;
        farDecor.SetOffsets(on ? repair.Entities(false) : published);
        nearDecor.SetOffsets(on ? repair.Entities(true) : RadarFar::Offsets{.sleepingMap = RadarFar::Offsets::kAwakeMap});
        const uint32_t at = on ? repair.AreaStats() : RadarContent::kAreaStatsOffset;
        if (at != m_statsOffset) m_statsAt = {};
        m_statsOffset = at;
        m_decorReadable = !on || (repair.EntitiesReadable() && !repair.Lost(RadarRepair::Field::Model));
        m_statsReadable = !on || (!repair.Lost(RadarRepair::Field::AreaInstance) && !repair.Lost(RadarRepair::Field::AreaStats));
    }

    void Update(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, const RadarData::RadarConfig& cfg,
                const RadarQuest::ReadFn& read, const std::function<uintptr_t()>& areaInstance,
                const PluginSDK::WalkableGridHandle& walkable) {
        UpdateDecor(ctx, snap, cfg, read, areaInstance, walkable);
        inMap = ctx && snap.State == PluginSDK::GameState::InGame && !snap.IsTown && !snap.IsHideout
                && (cfg.MapContentPanel || cfg.BreachPreview);
        if (!inMap) {
            previews.clear();
            return;
        }
        const auto now = Clock::now();
        if (snap.AreaChangeCounter != m_area) {
            m_area = snap.AreaChangeCounter;
            m_statsAt = m_tilesAt = {};
            m_tileReads = 0;
            tiles = 0;
            stats.clear();
        }
        content.Enter(RadarExpedition::AreaKey(snap.CurrentAreaName, snap.CurrentAreaHash), snap.AreaChangeCounter);

        // The stats can arrive a moment after the area.
        if (now - m_statsAt >= std::chrono::milliseconds(stats.empty() ? 1000 : 5000)) {
            m_statsAt = now;
            ReadStats(ctx, read, areaInstance);
        }
        if (snap.LastUpdateTime != m_entitiesTime && now - m_entitiesAt >= std::chrono::milliseconds(500)) {
            m_entitiesTime = snap.LastUpdateTime;
            m_entitiesAt = now;
            for (const auto& e : snap.Entities)
                if (e.IsValid && e.Path.rfind(L"Metadata/Monsters/", 0) != 0)
                    content.ObserveEntity(RadarData::NarrowPath(e.Path), e.GridPositionX, e.GridPositionY);
            if (snap.Player.IsValid) content.ObservePlayer(snap.Player.GridPositionX, snap.Player.GridPositionY);
        }
        // Only a map with a Breach to find is worth reading every tile of; a few times, as tiles load late.
        const bool wanted = cfg.BreachPreview && content.CountOf(RadarContent::Kind::Breach) > content.BreachesSeen()
                            && !content.Has(RadarContent::Kind::Stronghold);
        if (wanted && m_tileReads < 4 && now - m_tilesAt >= std::chrono::seconds(5)) {
            m_tilesAt = now;
            RadarContent::BreachTileFinder finder;
            ctx->Terrain.EnumerateTgtLocations([&](const PluginSDK::TgtLocation& loc) {
                finder.Add(loc.Path, loc.X, loc.Y);
                return true;
            });
            ++m_tileReads;
            if (finder.Tiles() != tiles) {
                tiles = finder.Tiles();
                content.SetPlaces(finder.Find());
            }
        }
        if (cfg.BreachPreview) previews = content.Previews();
        else previews.clear();
    }

    // The nearest of the expected chests or pits, for their rule's Path tick.
    static std::optional<RadarContent::Spot> Nearest(const std::vector<RadarContent::Spot>& spots, const PluginSDK::Snapshot& snap) {
        const RadarContent::Spot player{snap.Player.GridPositionX, snap.Player.GridPositionY};
        const auto it = std::min_element(spots.begin(), spots.end(), [&](const auto& a, const auto& b) {
            return RadarContent::Distance(a, player) < RadarContent::Distance(b, player);
        });
        return it == spots.end() ? std::nullopt : std::optional(*it);
    }

    // The nearest Breach there is no doubt about, for the Breach rule's Path tick.
    std::optional<RadarContent::Spot> PathTo(const PluginSDK::Snapshot& snap) const {
        std::optional<RadarContent::Spot> best;
        float nearest = 0.f;
        for (const auto& p : previews) {
            const float d = std::hypot(p.at.x - snap.Player.GridPositionX, p.at.y - snap.Player.GridPositionY);
            if (!p.sure || (best && d >= nearest)) continue;
            best = p.at;
            nearest = d;
        }
        return best;
    }

    void Draw(ImDrawList* dl, PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, const RadarData::IconTables& icons,
              float scale, const MapLayerProjection* largeMapProj) const {
        if (!dl || !ctx) return;
        DrawAs(Rule(icons, kBreachRule), previews, dl, ctx, snap, scale, largeMapProj);
        const auto all = [](const std::vector<RadarContent::Spot>& spots, bool sure) {
            std::vector<RadarContent::Preview> out;
            for (const auto& s : spots) out.push_back({s, sure});
            return out;
        };
        if (!chests.empty()) DrawAs(Rule(icons, kSupplyRule), all(chests, true), dl, ctx, snap, scale, largeMapProj);
        if (!pits.empty()) DrawAs(Rule(icons, kAbyssRule), all(pits, false), dl, ctx, snap, scale, largeMapProj);
    }

private:
    static void DrawAs(const RadarData::DisplayRule* rule, const std::vector<RadarContent::Preview>& spots, ImDrawList* dl,
                       PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, float scale, const MapLayerProjection* largeMapProj) {
        if (!rule || rule->markerShape == RadarData::MarkerShape::None) return;
        for (const auto& p : spots) {
            const float tz = ctx->Terrain.GetTerrainHeight(static_cast<int>(p.at.x), static_cast<int>(p.at.y));
            const bool large = snap.LargeMap.IsVisible && largeMapProj;
            const ProjectedScreen scr = large ? ProjectGridLargeMapLayer(*largeMapProj, ctx, snap, p.at.x, p.at.y, tz,
                                                                         MapLayerSubject::Entity)
                                              : ProjectEntityGridToScreen(ctx, snap, p.at.x, p.at.y, tz);
            if (!scr.valid) continue;
            RadarData::Rgba8 faded = rule->markerColor;
            faded.a = static_cast<uint8_t>(faded.a * (p.sure ? 0.65f : 0.4f));
            const float x = scr.sx + (snap.LargeMap.IsVisible ? kLargeMapMarkerOffsetX : 0.f);
            const float size = rule->size * scale;
            DrawEntityMarker(dl, rule->markerShape, x, scr.sy, size, faded.ToImU32());
            if (!rule->showLabel || rule->label.empty()) continue;
            const std::string label = p.sure ? rule->label : rule->label + "?";
            dl->AddText(LabelAt(ImVec2(x + size + 4.f, scr.sy - size - 2.f), label.c_str()), faded.ToImU32(), label.c_str());
        }
    }

    void UpdateDecor(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, const RadarData::RadarConfig& cfg,
                     const RadarQuest::ReadFn& read, const std::function<uintptr_t()>& areaInstance,
                     const PluginSDK::WalkableGridHandle& walkable) {
        const bool playing = ctx && !snap.IsTown && !snap.IsHideout && snap.State == PluginSDK::GameState::InGame;
        const bool scan = playing && areaInstance && m_decorReadable && (cfg.SupplyPreview || cfg.AbyssPitPreview);
        chests.clear();
        pits.clear();
        if (!scan) {
            farDecor.Reset();  // read again once it is back on; what was found stays
            nearDecor.Reset();
        }
        if (!scan && !(playing && cfg.MapContentPanel)) return;  // the window counts the pits met without the scenery
        if (finds.Enter(RadarExpedition::AreaKey(snap.CurrentAreaName, snap.CurrentAreaHash), snap.AreaChangeCounter))
            m_decorNew = finds.Now().decor.Size() > 0;
        auto& now = finds.Now();
        const float conv = snap.WorldToGridConvertor > 1.f ? snap.WorldToGridConvertor : ctx->Terrain.GetWorldToGridConvertor();
        for (auto* walk : {&farDecor, &nearDecor}) {
            if (!scan || !(conv > 1.f)) break;
            walk->SetKinds({false, false, {}, true});
            // shortcut: 1 ms a frame each; most passes only see that nothing is new.
            if (walk->Tick(read, snap.AreaChangeCounter, areaInstance, [] { return std::vector<RadarData::CompiledPattern>{}; },
                           Clock::now(), std::chrono::milliseconds(1))
                != RadarFar::FarEntityScanner::TickResult::Finished)
                continue;
            for (const auto& d : walk->Decor()) m_decorNew |= now.decor.Add(d.id, d.model, d.worldX / conv, d.worldY / conv);
        }
        if (m_decorNew && walkable.Valid()) {
            m_decorNew = false;
            finds.Work([&](int x, int y) {
                if (x < 0 || y < 0 || x >= walkable.Width() || y >= walkable.Height()) return false;
                const size_t at = static_cast<size_t>(y) * static_cast<size_t>(walkable.Width() / 2) + static_cast<size_t>(x / 2);
                return at < walkable.SizeBytes() && ((walkable.Data()[at] >> ((x & 1) * 4)) & 0x0F) != 0;
            });
        }
        if (snap.LastUpdateTime != m_lookTime) {
            m_lookTime = snap.LastUpdateTime;
            now.chests.BeginLook();
            now.nodes.BeginLook();
            for (const auto& e : snap.Entities) {
                if (!e.IsValid) continue;
                const bool chest = e.Path.find(L"SuppliesChestCampaign") != std::wstring::npos;
                if (!chest && e.Path.find(L"AbyssFinalNodeBase") == std::wstring::npos) continue;
                const std::string path = RadarData::NarrowPath(e.Path);
                if (chest && RadarContent::DecorFinds::IsSupplyChest(path)) {
                    now.chests.See(e.GridPositionX, e.GridPositionY, e.IsChestOpened);
                } else if (RadarContent::DecorFinds::IsPit(path)) {
                    // AbyssNodeBase.ot: 1 untouched, 2 spawning, 3 and 4 closed (failed, done).
                    const auto t = e.Components.HasTransitionable() ? ctx->Components.ReadTransitionable(e.Components.Transitionable)
                                                                    : PluginSDK::Transitionable{};
                    now.nodes.See(e.GridPositionX, e.GridPositionY, t.Valid && (t.CurrentState == 3 || t.CurrentState == 4));
                }
            }
            if (snap.Player.IsValid) finds.ObservePlayer(snap.Player.GridPositionX, snap.Player.GridPositionY);
        }
        if (cfg.SupplyPreview) chests = finds.ExpectedChests();
        if (cfg.AbyssPitPreview) pits = finds.ExpectedPits();
    }

    void ReadStats(PluginSDK::Context* ctx, const RadarQuest::ReadFn& read, const std::function<uintptr_t()>& areaInstance) {
        statsStale = false;
        for (const auto& m : ctx->Game.GetAreaMods()) {
            content.ObserveStat(m.statId, m.value);  // by name: right whatever the patch
            const int key = RadarData::StatKeyOf(m.statId);
            statsStale |= key != 0 && m.statRowIndex != 0 && static_cast<uint32_t>(key) != m.statRowIndex;
        }
        stats = RadarContent::ReadAreaStats(read, areaInstance && m_statsReadable ? areaInstance() : 0, m_statsOffset);
        if (!statsStale) content.ObserveStats(stats);
    }

    uint64_t m_area = UINT64_MAX;
    uint64_t m_entitiesTime = UINT64_MAX, m_lookTime = UINT64_MAX;
    uint32_t m_statsOffset = RadarContent::kAreaStatsOffset;
    bool m_decorReadable = true, m_statsReadable = true;
    bool m_decorNew = false;  // scenery read since the chests and pits were last worked out
    Clock::time_point m_statsAt{}, m_tilesAt{}, m_entitiesAt{};
    int m_tileReads = 0;
};

}  // namespace RadarRender
