#pragma once

// Lines on the maps from the rare and unique monsters near you to where they are going (data/Heading.h).

#include "EntityDrawCache.h"
#include "MapProjection.h"
#include "data/Heading.h"
#include "data/RadarConfig.h"
#include "plugin_sdk/PluginSDK.h"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <vector>

namespace RadarRender {

class HeadingLines {
public:
    static constexpr size_t kMost = 12;  // the nearest ones: one or two reads each, ten times a second

    void Draw(ImDrawList* dl, PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, const RadarData::RadarConfig& cfg,
              const MapLayerProjection* largeMapProj) {
        if (!dl || !ctx || !cfg.HeadingLines || snap.IsTown || snap.IsHideout) {
            m_lines.clear();
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        if (snap.AreaChangeCounter != m_area || now - m_at >= std::chrono::milliseconds(100)) {
            m_area = snap.AreaChangeCounter;
            m_at = now;
            Read(ctx, snap);
        }
        const bool large = snap.LargeMap.IsVisible && largeMapProj;
        const float offset = large ? kLargeMapMarkerOffsetX : 0.f;
        const auto project = [&](float gx, float gy, float tz) {
            return large ? ProjectGridLargeMapLayer(*largeMapProj, ctx, snap, gx, gy, tz, MapLayerSubject::Entity)
                         : ProjectEntityGridToScreen(ctx, snap, gx, gy, tz);
        };
        for (const auto& l : m_lines) {
            const auto a = project(l.gx, l.gy, l.tz);
            const auto b = project(l.tx, l.ty, l.ttz);
            if (!a.valid || !b.valid) continue;
            const ImU32 color = l.skill ? IM_COL32(255, 80, 60, 230) : IM_COL32(255, 200, 90, 200);
            const ImVec2 to(b.sx + offset, b.sy);
            dl->AddLine(ImVec2(a.sx + offset, a.sy), to, color, 1.5f);
            if (l.skill) dl->AddCircleFilled(to, 3.f, color);
            else dl->AddCircle(to, 3.f, color, 0, 1.5f);
        }
    }

private:
    struct Line {
        float gx, gy, tz, tx, ty, ttz;
        bool skill;
    };

    void Read(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap) {
        m_lines.clear();
        struct Near {
            const PluginSDK::Entity* e;
            float d2;
        };
        std::vector<Near> near_;
        for (const auto& e : snap.Entities) {
            if (!e.IsValid || !e.Address || e.IsSleeping || e.EntityType != PluginSDK::EntityType::Monster || e.CurrentHP <= 0
                || e.EntityState == PluginSDK::EntityState::MonsterFriendly
                || e.EntityState == PluginSDK::EntityState::PinnacleBossHidden
                || e.Rarity < 2)
                continue;
            const float dx = e.GridPositionX - snap.Player.GridPositionX, dy = e.GridPositionY - snap.Player.GridPositionY;
            near_.push_back({&e, dx * dx + dy * dy});
        }
        const size_t n = std::min(near_.size(), kMost);
        std::partial_sort(near_.begin(), near_.begin() + static_cast<std::ptrdiff_t>(n), near_.end(),
                          [](const Near& a, const Near& b) { return a.d2 < b.d2; });
        for (size_t i = 0; i < n; ++i) {
            const auto& e = *near_[i].e;
            RadarData::HeadingAction action;
            if (e.Components.HasActor()) {
                const auto a = ctx->Components.ReadActorAction(e.Components.Actor);
                action = {a.Valid, a.Flags, a.DestX, a.DestY};
            }
            const auto to = RadarData::HeadingOf(action, e.GridPositionX, e.GridPositionY,
                                                 [&] { return ctx->Components.ReadPathfinding(e.Address); });
            if (!to) continue;
            m_lines.push_back({e.GridPositionX, e.GridPositionY, e.TerrainHeight, static_cast<float>(to->x), static_cast<float>(to->y),
                               ctx->Terrain.GetTerrainHeight(to->x, to->y), to->skill});
        }
    }

    std::vector<Line> m_lines;
    uint64_t m_area = UINT64_MAX;
    std::chrono::steady_clock::time_point m_at{};
};

}  // namespace RadarRender
