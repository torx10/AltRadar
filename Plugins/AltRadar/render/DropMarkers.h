#pragma once

// Valuable drop markers: each ground item read once (rarity and name, then its price through
// POE2Fixer's shared price database by item identity, so any game language works), kept for the
// area, and marked on the minimap and large map when data/ValuableDrops.h says it is worth it.
// Value labels on the large map; on the minimap only for the top tier.

#include "EntityMarkers.h"
#include "MapProjection.h"
#include "data/RadarConfig.h"
#include "data/ValuableDrops.h"
#include "plugin_sdk/PluginSDK.h"

#include <imgui.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace RadarRender {

struct DropMarkers {
    struct Marker {
        uint64_t key = 0;
        float gridX = 0.f, gridY = 0.f, terrainZ = 0.f;
        RadarData::Drops::Tier tier = RadarData::Drops::Tier::None;
        bool unique = false;  // drawn in the unique colour whatever its tier, as the game does
        float value = 0.f;  // in the player's unit, for the order and the path
        std::string label;
    };
    // Game memory reads per rebuild (about 30 a second) stop after this long, nearest items
    // first: a loot explosion is read over a few frames instead of stalling one.
    static constexpr std::chrono::microseconds kReadBudget{1000};

    std::unordered_map<uint64_t, RadarData::Drops::Item> items;  // by entity id, for the area
    std::vector<Marker> markers;                                  // best last, drawn on top
    uint64_t areaCounter = 0;
    uint64_t snapshotTime = 0;
    bool pricesLoaded = false;
    bool byItem = false;  // the host prices items by identity (desktop 371+)

    void Clear() {
        items.clear();
        markers.clear();
        snapshotTime = 0;
    }

    /// The most valuable marked drop, or nullptr.
    const Marker* Best() const {
        for (auto it = markers.rbegin(); it != markers.rend(); ++it)
            if (it->tier != RadarData::Drops::Tier::Unique) return &*it;
        return nullptr;
    }

    static RadarData::Drops::Item ReadBasics(PluginSDK::Context* ctx, uintptr_t address) {
        RadarData::Drops::Item it;
        it.basicsRead = true;
        it.unique = ctx->Inventory.ReadItemRarity(address) >= 3;
        it.name = it.unique ? ctx->Inventory.ReadItemUniqueName(address) : std::string{};
        if (it.name.empty()) it.name = ctx->Inventory.ReadItemBaseTypeName(address);
        return it;
    }

    void ReadPrice(PluginSDK::Context* ctx, uintptr_t address, RadarData::Drops::Item& it) const {
        it.priceRead = true;
        PluginSDK::PriceResult price;
        if (byItem) {
            std::string english;
            price = ctx->Prices.LookupPriceByItem(address, &english);
            if (!english.empty()) it.name = english;
        } else if (!it.name.empty()) {
            price = ctx->Prices.LookupPrice(it.name);  // older host: by name (English clients)
        }
        if (!price.found) return;
        const float stack = static_cast<float>(std::max(1, ctx->Inventory.ReadItemStackCount(address)));
        it.priced = true;
        it.exalt = price.exalt * stack;
        it.divine = price.divine * stack;
    }

    /// On each new entity list: reads the items not read yet, nearest first, for up to
    /// kReadBudget, and marks the ones worth it.
    void Update(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, const RadarData::RadarConfig& cfg) {
        using RadarData::Drops::Tier;
        if (snap.AreaChangeCounter != areaCounter) {
            Clear();
            areaCounter = snap.AreaChangeCounter;
        }
        if (!ctx || !cfg.ValuableDrops) {
            markers.clear();
            return;
        }
        if (snap.LastUpdateTime == snapshotTime) return;
        snapshotTime = snap.LastUpdateTime;
        pricesLoaded = ctx->Prices.GetStatus().loaded;
        byItem = ctx->Prices.CanLookupByItem();
        const auto keyOf = [](const PluginSDK::Entity& e) { return e.Id ? uint64_t{e.Id} : (uint64_t{1} << 63) | e.Address; };
        const auto isItem = [](const PluginSDK::Entity& e) {
            return e.IsValid && e.EntityType == PluginSDK::EntityType::Item && e.Address;
        };
        std::vector<std::pair<float, const PluginSDK::Entity*>> unread;
        for (const auto& e : snap.Entities) {
            if (!isItem(e)) continue;
            const auto& it = items[keyOf(e)];
            if (!it.basicsRead || (!it.priceRead && pricesLoaded)) {
                const float dx = e.GridPositionX - snap.Player.GridPositionX, dy = e.GridPositionY - snap.Player.GridPositionY;
                unread.push_back({dx * dx + dy * dy, &e});
            }
        }
        std::sort(unread.begin(), unread.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        const auto deadline = std::chrono::steady_clock::now() + kReadBudget;
        for (const auto& [distance, e] : unread) {
            if (std::chrono::steady_clock::now() >= deadline) break;
            auto& it = items[keyOf(*e)];
            if (!it.basicsRead) it = ReadBasics(ctx, e->Address);
            if (!it.priceRead && pricesLoaded) ReadPrice(ctx, e->Address, it);
        }
        markers.clear();
        for (const auto& e : snap.Entities) {
            if (!isItem(e)) continue;
            const uint64_t key = keyOf(e);
            const auto& it = items[key];
            const Tier tier = RadarData::Drops::TierOf(it, cfg.DropMinValue, cfg.DropUnit, cfg.DropAllUniques);
            if (tier == Tier::None) continue;
            markers.push_back({key, e.GridPositionX, e.GridPositionY, e.TerrainHeight, tier, it.unique,
                               RadarData::Drops::ValueIn(it, cfg.DropUnit), RadarData::Drops::Label(it, cfg.DropUnit)});
        }
        std::sort(markers.begin(), markers.end(), [](const Marker& a, const Marker& b) {
            return a.tier != b.tier ? a.tier < b.tier : a.value < b.value;
        });
    }

    void Draw(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, ImDrawList* dl, const RadarData::RadarConfig& cfg,
              const MapLayerProjection* largeMapProj = nullptr) const {
        using RadarData::Drops::Tier;
        if (!dl || !ctx || markers.empty()) return;
        const bool large = snap.LargeMap.IsVisible && largeMapProj;
        const ImU32 color = ImGui::ColorConvertFloat4ToU32(cfg.DropColor);
        const ImU32 uniqueColor = ImGui::ColorConvertFloat4ToU32(cfg.DropUniqueColor);
        const float font = ImGui::GetFontSize();
        for (const auto& m : markers) {
            const ProjectedScreen scr = large ? ProjectGridLargeMapLayer(*largeMapProj, ctx, snap, m.gridX, m.gridY, m.terrainZ,
                                                                        MapLayerSubject::Entity)
                                              : ProjectEntityGridToScreen(ctx, snap, m.gridX, m.gridY, m.terrainZ);
            if (!scr.valid) continue;
            const bool top = m.tier == Tier::Top;
            const float radius = (top ? 9.f : m.tier == Tier::Valuable ? 7.f : 6.f)
                                 * (large ? cfg.LargeMapMarkerScale : cfg.MiniMapMarkerScale);
            const ImU32 fill = m.unique ? uniqueColor : color;
            DrawEntityMarker(dl, RadarData::MarkerShape::Diamond, scr.sx, scr.sy, radius + 1.5f, IM_COL32(0, 0, 0, 220));
            DrawEntityMarker(dl, top ? RadarData::MarkerShape::Star : RadarData::MarkerShape::Diamond, scr.sx, scr.sy,
                             radius, fill);
            if (!cfg.DropLabels || (!large && !top) || m.label.empty()) continue;
            const ImVec2 size = ImGui::CalcTextSize(m.label.c_str());
            const ImVec2 at = LabelAt(ImVec2(scr.sx + radius + 4.f, scr.sy - size.y * 0.5f), m.label.c_str());
            dl->AddRectFilled(ImVec2(at.x - 3.f, at.y - 1.f), ImVec2(at.x + size.x + 3.f, at.y + size.y + 1.f),
                              IM_COL32(0, 0, 0, 170), 3.f);
            dl->AddText(nullptr, font, at, fill, m.label.c_str());
        }
    }
};

} // namespace RadarRender
