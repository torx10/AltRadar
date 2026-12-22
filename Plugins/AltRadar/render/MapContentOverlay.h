#pragma once

// Feeds data/MapContent.h from the game and draws the Breaches it expects, before they come into range,
// in the Breach marker rule's own look but faded: "Breach" where there is no other place for one,
// "Breach?" on each place when there are a few. The Map content window is in ui/RadarUiLeagues.h.

#include "EntityDrawCache.h"
#include "EntityMarkers.h"
#include "MapProjection.h"
#include "data/IconTables.h"
#include "data/MapContent.h"
#include "data/RadarConfig.h"
#include "plugin_sdk/PluginSDK.h"

#include <imgui.h>

#include <chrono>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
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

    static const RadarData::DisplayRule* BreachRule(const RadarData::IconTables& icons) {
        for (const auto& r : icons.displayRules)
            if (r.id == "stock.breach") return r.enabled && !r.hide ? &r : nullptr;
        return nullptr;
    }

    void Update(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, const RadarData::RadarConfig& cfg,
                const RadarQuest::ReadFn& read, const std::function<uintptr_t()>& areaInstance) {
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
        if (!dl || !ctx || previews.empty()) return;
        const auto* rule = BreachRule(icons);
        if (!rule || rule->markerShape == RadarData::MarkerShape::None) return;
        for (const auto& p : previews) {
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
            dl->AddText(ImVec2(x + size + 4.f, scr.sy - size - 2.f), faded.ToImU32(), label.c_str());
        }
    }

private:
    void ReadStats(PluginSDK::Context* ctx, const RadarQuest::ReadFn& read, const std::function<uintptr_t()>& areaInstance) {
        statsStale = false;
        for (const auto& m : ctx->Game.GetAreaMods()) {
            content.ObserveStat(m.statId, m.value);  // by name: right whatever the patch
            const int key = RadarData::StatKeyOf(m.statId);
            statsStale |= key != 0 && m.statRowIndex != 0 && static_cast<uint32_t>(key) != m.statRowIndex;
        }
        stats = RadarContent::ReadAreaStats(read, areaInstance ? areaInstance() : 0);
        if (!statsStale) content.ObserveStats(stats);
    }

    uint64_t m_area = UINT64_MAX;
    uint64_t m_entitiesTime = UINT64_MAX;
    Clock::time_point m_statsAt{}, m_tilesAt{}, m_entitiesAt{};
    int m_tileReads = 0;
};

}  // namespace RadarRender
