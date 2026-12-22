#pragma once

// PathFinder on the radar: hands the area's walkable grid, the wanted targets and the wisp deposits
// to the RadarPath::PathService worker, and draws its latest paths and harvest route each frame
// (a few hundred points at most, so DrawUI only ever pays for drawing).

#include "MapProjection.h"
#include "data/ExpeditionMemory.h"
#include "data/LabelSpots.h"
#include "data/PathArrows.h"
#include "data/PathDismissals.h"
#include "data/PathService.h"
#include "data/RadarConfig.h"
#include "plugin_sdk/PluginSDK.h"

#include <imgui.h>

#include <chrono>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace RadarRender {

struct PathTargetSpec {
    uint64_t key = 0;  // stable while the target exists, so a moving target is not a new one
    float gridX = 0.f;
    float gridY = 0.f;
    ImU32 color = IM_COL32_WHITE;
    std::string name;  // for the Paths tab's status list
    bool label = false;  // also written at the target on the maps and the ground (an exit's "To: X")
};

class PathOverlay {
public:
    // What the Paths tab shows: is it running, and which targets got a path.
    struct Status {
        bool running = false;  // the worker exists (an area grid was handed over)
        bool busy = false;     // a request is being computed
        int gridWidth = 0, gridHeight = 0;
        struct Target {
            std::string name;
            ImU32 color = 0;
            float distance = 0.f;  // straight-line cells from the player
            bool found = false;    // the latest result has a path to it
            bool hidden = false;   // reached or clicked away (PathDismissals)
            uint64_t key = 0;
            float gridX = 0.f, gridY = 0.f;
        };
        std::vector<Target> targets;
        bool routeWanted = false;
        size_t routeStops = 0;
    };

    Status GetStatus(const PluginSDK::Snapshot& snap) const {
        Status st;
        st.running = service != nullptr;
        st.busy = service && service->Busy();
        st.gridWidth = gridWidth;
        st.gridHeight = gridHeight;
        const auto result = service ? service->Latest() : nullptr;
        const float px = snap.Player.GridPositionX, py = snap.Player.GridPositionY;
        for (const auto& t : targets) {
            Status::Target out{t.name, t.color, std::hypot(t.gridX - px, t.gridY - py)};
            if (result && result->gridId == gridId)
                for (const auto& path : result->paths) out.found |= path.key == t.key;
            out.hidden = dismissals.Hidden(t.key, t.gridX, t.gridY);
            out.key = t.key;
            out.gridX = t.gridX;
            out.gridY = t.gridY;
            st.targets.push_back(std::move(out));
        }
        st.routeWanted = routeWanted;
        if (const auto route = service && routeWanted ? service->LatestRoute() : nullptr; route && route->gridId == gridId)
            st.routeStops = route->route.stops.size();
        return st;
    }

    void Release() {
        service.reset();  // joins the worker
        gate.Reset();
        expeditionAsked = {};
        gridData = nullptr;
        targets.clear();
        dismissals.Reset();
        routeSentAt = {};
        routeDeposits = 0;
    }

    // Each frame: a new area's grid goes to the worker; a request goes when RequestGate allows.
    void Update(const PluginSDK::WalkableGridHandle& grid, const PluginSDK::Snapshot& snap,
                std::vector<PathTargetSpec> wanted, int hideWithin) {
        targets = std::move(wanted);
        if (targets.empty() || !EnsureGrid(grid, snap)) return;
        dismissals.Enter(RadarExpedition::AreaKey(snap.CurrentAreaName, snap.CurrentAreaHash), gridId != dismissalsGrid);
        dismissalsGrid = gridId;
        for (const auto& t : targets)
            dismissals.Observe(t.key, t.gridX, t.gridY,
                               RadarPath::WithinCells(snap.Player.GridPositionX, snap.Player.GridPositionY, t.gridX,
                                                      t.gridY, static_cast<float>(hideWithin)));
        std::vector<RadarPath::PathTarget> request;
        request.reserve(targets.size());
        for (const auto& t : targets) request.push_back({t.key, ToCell(t.gridX, t.gridY)});
        const auto player = ToCell(snap.Player.GridPositionX, snap.Player.GridPositionY);
        if (gate.ShouldSend(player, request, gridId, std::chrono::steady_clock::now()))
            service->Request(player, std::move(request));
    }

    // The Expedition charge plan (data/ExpeditionPlan.h), planned on the same worker and grid.
    bool RequestExpedition(const PluginSDK::WalkableGridHandle& grid, const PluginSDK::Snapshot& snap,
                           RadarExpedition::PlanInput input, uint64_t inputHash) {
        if (!EnsureGrid(grid, snap)) return false;
        service->RequestExpedition(std::move(input), inputHash);
        expeditionAsked = {inputHash, gridId};
        return true;
    }
    // Whether this worker, on this grid, was already asked for the plan with this input: false
    // again once the worker is restarted (Release) or the grid is sent anew, so the plan is asked
    // for again instead of waited on for ever.
    bool ExpeditionAsked(uint64_t inputHash) const {
        return service && expeditionAsked.first == inputHash && expeditionAsked.second == gridId;
    }
    std::shared_ptr<const RadarPath::ExpeditionResult> LatestExpedition() const {
        auto r = service ? service->LatestExpedition() : nullptr;
        return r && r->gridId == gridId ? r : nullptr;
    }
    bool ExpeditionPending() const { return service && service->ExpeditionPending(); }

    // The Paths tab's click on a target's path.
    void ToggleHidden(uint64_t key, float gx, float gy) { dismissals.Toggle(key, gx, gy); }

    // The wisp harvest route: re-planned when a deposit appears or goes, or the player has walked
    // away from the route's start, at most every 2 s (WispRoute.h; ~100 ms on the worker).
    // shortcut: a change is spotted by the deposit count, so one deposit harvested while another
    // appears in the same 2 s keeps the old route until the player walks 40 cells; and the route
    // ignores what was already collected (no "even out the kinds" mode). Compare deposit ids
    // instead of the count if players report a stale route; add the mode if they ask for it.
    void UpdateRoute(const PluginSDK::WalkableGridHandle& grid, const PluginSDK::Snapshot& snap,
                     std::vector<RadarPath::Deposit> deposits, int maxStops) {
        routeWanted = !deposits.empty();
        if (!routeWanted || !EnsureGrid(grid, snap)) return;
        const auto now = std::chrono::steady_clock::now();
        const auto player = ToCell(snap.Player.GridPositionX, snap.Player.GridPositionY);
        const int dx = player.x - routeFrom.x, dy = player.y - routeFrom.y;
        const bool changed = deposits.size() != routeDeposits || dx * dx + dy * dy > 40 * 40 || routeGridId != gridId;
        if (!changed || now - routeSentAt < std::chrono::seconds(2)) return;
        routeSentAt = now;
        routeFrom = player;
        routeDeposits = deposits.size();
        routeGridId = gridId;
        service->RequestRoute(player, std::move(deposits), maxStops);
    }

    // On the minimap, or on the large map when largeMapProj is given.
    void Draw(ImDrawList* dl, PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap,
              const RadarData::RadarConfig& cfg, const MapLayerProjection* largeMapProj) const {
        if (!dl || !ctx || !service || !snap.Player.IsValid) return;
        const bool large = largeMapProj && largeMapProj->valid && snap.LargeMap.IsVisible;
        DrawWith({dl, ctx, snap, largeMapProj, large ? View::LargeMap : View::MiniMap, cfg}, cfg);
    }

    // The labels of labelled targets (exits) on the minimap or the large map, after the markers and
    // landmark names so those do not cover them.
    void DrawLabels(ImDrawList* dl, PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap,
                    const RadarData::RadarConfig& cfg, const MapLayerProjection* largeMapProj) const {
        if (!dl || !ctx || !service || !snap.Player.IsValid || targets.empty()) return;
        const bool large = largeMapProj && largeMapProj->valid && snap.LargeMap.IsVisible;
        const Painter paint{dl, ctx, snap, largeMapProj, large ? View::LargeMap : View::MiniMap, cfg};
        const auto result = service->Latest();
        if (!result || result->gridId != gridId) return;
        for (const auto& path : result->paths)
            for (const auto& t : targets)
                if (t.key == path.key && t.label && !dismissals.Hidden(t.key, t.gridX, t.gridY))
                    paint.Label(t.gridX, t.gridY, t.name, ColorFor(cfg, path.key, t.color));
    }

    // On the ground of the game view (the large map closed): the nearest PathGroundRange cells of
    // each path, and a beacon on targets in view.
    // shortcut: each ground point costs a terrain-height and a WorldToScreen host call every frame
    // (~500 for 6 paths); read the area's height grid once instead if host calls ever show up.
    void DrawWorld(ImDrawList* dl, PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap,
                   const RadarData::RadarConfig& cfg) const {
        if (!dl || !ctx || !service || !snap.Player.IsValid) return;
        Painter paint{dl, ctx, snap, nullptr, View::World, cfg};
        paint.worldScale = WorldToGridScale(snap, ctx);
        paint.playerHeight = TerrainHeightAtGrid(ctx, snap.Player.GridPositionX, snap.Player.GridPositionY);
        DrawWith(paint, cfg);
    }

    // A path's colour as the Paths tab sets it: its target's, its own, or one for all.
    static ImU32 ColorFor(const RadarData::RadarConfig& cfg, uint64_t key, ImU32 targetColor) {
        return cfg.PathColorMode == 1 ? PaletteColor(key)
               : cfg.PathColorMode == 2 ? ImGui::ColorConvertFloat4ToU32(cfg.PathColor)
                                        : targetColor;
    }

    static ImU32 PaletteColor(uint64_t key) {
        static constexpr ImU32 kColors[] = {IM_COL32(255, 90, 90, 255),  IM_COL32(90, 200, 255, 255),
                                            IM_COL32(120, 255, 120, 255), IM_COL32(255, 200, 60, 255),
                                            IM_COL32(220, 120, 255, 255), IM_COL32(255, 140, 200, 255),
                                            IM_COL32(80, 255, 220, 255),  IM_COL32(255, 255, 255, 255)};
        return kColors[(key * 0x9E3779B97F4A7C15ull) >> 61];
    }

private:
    using GridPoint = RadarPath::Vec2;
    enum class View { MiniMap, LargeMap, World };
    static constexpr float kWorldStepCells = 6.f;

    struct Painter;

    void DrawWith(const Painter& paint, const RadarData::RadarConfig& cfg) const {
        const auto& snap = paint.snap;
        const float px = snap.Player.GridPositionX, py = snap.Player.GridPositionY;

        if (routeWanted)
            if (const auto route = service->LatestRoute(); route && route->gridId == gridId && !route->route.stops.empty()) {
                const auto& pts = route->route.points;
                const auto first = route->route.stops.front();
                size_t firstStop = 0;
                while (firstStop + 1 < pts.size() && (pts[firstStop].x != first.x || pts[firstStop].y != first.y)) ++firstStop;
                paint.Line(JoinPlayer(px, py, pts, nullptr, firstStop + 1), ImGui::ColorConvertFloat4ToU32(cfg.WispRouteColor));
                for (size_t i = 0; i < route->route.stops.size(); ++i) paint.Stop(route->route.stops[i], i + 1);
            }

        if (targets.empty()) return;
        const auto result = service->Latest();
        if (!result || result->gridId != gridId) return;
        for (const auto& path : result->paths) {
            const PathTargetSpec* spec = nullptr;
            for (const auto& t : targets)
                if (t.key == path.key) spec = &t;
            if (!spec) continue;  // no longer wanted
            if (dismissals.Hidden(spec->key, spec->gridX, spec->gridY)) continue;  // reached or clicked away
            const ImU32 color = ColorFor(cfg, path.key, spec->color);
            paint.Line(JoinPlayer(px, py, path.points, spec), color);
            if (paint.view == View::World && cfg.PathBeacons) paint.Beacon(spec->gridX, spec->gridY, color);
            if (spec->label && paint.view == View::World) paint.Label(spec->gridX, spec->gridY, spec->name, color);
        }
    }

    // Projects grid points, splits the line where it leaves the view, and draws it with arrows.
    struct Painter {
        ImDrawList* dl;
        PluginSDK::Context* ctx;
        const PluginSDK::Snapshot& snap;
        const MapLayerProjection* largeMapProj;
        View view;
        const RadarData::RadarConfig& cfg;
        float worldScale = 0.f;    // World: world units per grid cell
        float playerHeight = 0.f;  // World: terrain height under the player

        bool Project(float gx, float gy, ImVec2& out) const {
            if (view == View::World) {
                // Grid to world around the player (as ProjectGridToScreen does); the height is the
                // terrain's, relative to the player's feet.
                const float wx = snap.Player.WorldX + (gx - snap.Player.GridPositionX) * worldScale;
                const float wy = snap.Player.WorldY + (gy - snap.Player.GridPositionY) * worldScale;
                const float wz = snap.Player.WorldZ + TerrainHeightAtGrid(ctx, gx, gy) - playerHeight;
                return ctx->Render.WorldToScreen(wx, wy, wz, out.x, out.y) && std::isfinite(out.x) && std::isfinite(out.y);
            }
            const ProjectedScreen s =
                view == View::LargeMap
                    ? ProjectGridLargeMapLayer(*largeMapProj, ctx, snap, gx, gy, 0.f, MapLayerSubject::Terrain)
                    : ProjectGridToMiniMapScreen(ctx, snap, gx, gy, TerrainHeightAtGrid(ctx, gx, gy), 6.f);
            out = ImVec2(s.sx, s.sy);
            return s.valid && std::isfinite(out.x) && std::isfinite(out.y);
        }

        // A colour at the Paths tab's opacity, times `scale`.
        ImU32 Faded(ImU32 c, float scale) const {
            const float a = static_cast<float>((c >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(cfg.PathOpacity, 0.1f, 1.f) * scale;
            return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(std::clamp(a, 0.f, 255.f)) << IM_COL32_A_SHIFT);
        }

        void Line(const std::vector<GridPoint>& path, ImU32 color) const {
            const bool world = view == View::World;
            const std::vector<GridPoint> pts =
                world ? RadarPath::ResampleAlong(path, kWorldStepCells, static_cast<float>(cfg.PathGroundRange)) : path;
            const float thickness = (world ? 4.f : view == View::LargeMap ? 2.5f : 2.f) * cfg.PathLineWidth;
            color = Faded(color, 1.f);
            const ImU32 edge = Faded(IM_COL32(0, 0, 0, 150), 1.f);
            std::vector<RadarPath::Vec2> run;
            // Dashes, dots and arrows only where they can be seen (the screen, plus room for an arrow).
            const ImVec2 screen = ImGui::GetIO().DisplaySize;
            const float margin = 64.f * std::max(1.f, cfg.PathLineWidth * cfg.PathArrowSize);
            const RadarPath::View shown{-margin, -margin, screen.x + margin, screen.y + margin};
            auto segment = [&](ImVec2 a, ImVec2 b) {
                if (cfg.PathOutline) dl->AddLine(a, b, edge, thickness + 2.f);
                dl->AddLine(a, b, color, thickness);
            };
            auto flush = [&] {
                if (cfg.PathLineStyle == 1) {
                    for (const auto& [a, b] : RadarPath::DashesAlong(run, thickness * 5.f, thickness * 3.5f, shown))
                        segment(ImVec2(a.x, a.y), ImVec2(b.x, b.y));
                } else if (cfg.PathLineStyle == 2) {
                    for (const auto& d : RadarPath::ArrowsAlong(run, thickness * 3.f, 0.f, shown)) {
                        const ImVec2 c(d.pos.x, d.pos.y);
                        if (cfg.PathOutline) dl->AddCircleFilled(c, thickness * 0.75f + 1.f, edge);
                        dl->AddCircleFilled(c, thickness * 0.75f, color);
                    }
                } else {
                    for (size_t i = 0; i + 1 < run.size(); ++i)
                        segment(ImVec2(run[i].x, run[i].y), ImVec2(run[i + 1].x, run[i + 1].y));
                }
                if (cfg.PathArrows) {
                    // Drifting toward the target; further apart on the ground, where paths are larger.
                    const float spacing = static_cast<float>(cfg.PathArrowSpacing) * (world ? 1.7f : 1.f);
                    const float phase = static_cast<float>(ImGui::GetTime()) * static_cast<float>(cfg.PathArrowSpeed);
                    for (const auto& a : RadarPath::ArrowsAlong(run, spacing, phase, shown)) Chevron(a, color);
                }
                run.clear();
            };
            for (const auto& p : pts) {
                ImVec2 s;
                if (Project(p.x, p.y, s)) {
                    run.push_back({s.x, s.y});
                } else if (!run.empty()) {
                    flush();
                    if (view == View::MiniMap) break;  // left the minimap: the rest is off it too
                }
            }
            flush();
        }

        // color already carries the opacity (Line fades it).
        void Chevron(const RadarPath::Arrow& a, ImU32 color) const {
            const float size =
                (view == View::World ? 8.f : view == View::LargeMap ? 5.f : 4.f) * cfg.PathLineWidth * cfg.PathArrowSize;
            const ImU32 edge = Faded(IM_COL32(0, 0, 0, 170), 1.f);
            const ImVec2 at(a.pos.x, a.pos.y);
            if (cfg.PathArrowShape == 2) {
                if (cfg.PathOutline) dl->AddCircleFilled(at, size * 0.45f + 1.5f, edge);
                dl->AddCircleFilled(at, size * 0.45f, color);
                return;
            }
            const ImVec2 tip(a.pos.x + a.dir.x * size, a.pos.y + a.dir.y * size);
            const ImVec2 back(a.pos.x - a.dir.x * size, a.pos.y - a.dir.y * size);
            const ImVec2 side(-a.dir.y * size, a.dir.x * size);
            const ImVec2 l(back.x + side.x, back.y + side.y), r(back.x - side.x, back.y - side.y);
            if (cfg.PathArrowShape == 1) {
                const float w = std::max(1.5f, size * 0.25f);
                if (cfg.PathOutline) {
                    dl->AddLine(l, tip, edge, w + 2.f);
                    dl->AddLine(r, tip, edge, w + 2.f);
                }
                dl->AddLine(l, tip, color, w);
                dl->AddLine(r, tip, color, w);
                return;
            }
            if (cfg.PathOutline) dl->AddTriangleFilled(tip, l, r, edge);
            const ImVec2 l2(back.x + side.x * 0.6f, back.y + side.y * 0.6f), r2(back.x - side.x * 0.6f, back.y - side.y * 0.6f);
            dl->AddTriangleFilled(tip, l2, r2, color);
        }

        void Stop(RadarPath::Cell c, size_t number) const {
            ImVec2 s;
            if (!Project(static_cast<float>(c.x), static_cast<float>(c.y), s)) return;
            const float r = view == View::World ? 10.f : view == View::LargeMap ? 7.f : 5.5f;
            dl->AddCircleFilled(s, r, IM_COL32(0, 0, 0, 190));
            dl->AddCircle(s, r, ImGui::ColorConvertFloat4ToU32(cfg.WispRouteColor), 0, 1.5f);
            char label[8];
            std::snprintf(label, sizeof(label), "%zu", number);
            const ImVec2 size = ImGui::CalcTextSize(label);
            const float scale = view == View::World ? 1.f : view == View::LargeMap ? 0.8f : 0.65f;
            dl->AddText(nullptr, ImGui::GetFontSize() * scale,
                        ImVec2(s.x - size.x * scale * 0.5f, s.y - size.y * scale * 0.5f), IM_COL32_WHITE, label);
        }

        // The target's name above it, on a dark box so it reads on any ground. Off the view: nothing.
        void Label(float gx, float gy, const std::string& text, ImU32 color) const {
            ImVec2 s;
            if (text.empty() || !Project(gx, gy, s)) return;
            const float scale = view == View::World ? 1.f : view == View::LargeMap ? 0.85f : 0.7f;
            const float size = ImGui::GetFontSize() * scale;
            const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.f, text.c_str());
            // Above the pillar in the world; on the maps above the landmark name an exit usually has.
            const float lift = view == View::World ? 100.f : size * 1.9f;
            ImVec2 at(std::floor(s.x - extent.x * 0.5f), std::floor(s.y - lift - extent.y));
            if (view != View::World) at.y = std::floor(RadarData::mapLabels.Place(at.x, at.y, extent.x, extent.y));
            const float pad = std::floor(size * 0.25f);
            dl->AddRectFilled(ImVec2(at.x - pad, at.y - pad * 0.5f), ImVec2(at.x + extent.x + pad, at.y + extent.y + pad * 0.5f),
                              IM_COL32(0, 0, 0, 200), pad);
            dl->AddText(nullptr, size, at, color, text.c_str());
        }

        // A light pillar on a target in the game view, so it can be spotted past the path's end.
        void Beacon(float gx, float gy, ImU32 color) const {
            ImVec2 s;
            if (!Project(gx, gy, s)) return;
            const ImVec2 top(s.x, s.y - 90.f);
            color = Faded(color, 1.f);
            dl->AddLine(s, top, Faded(IM_COL32(0, 0, 0, 150), 1.f), 7.f);
            dl->AddLine(s, top, color, 4.f);
            dl->AddCircle(s, 12.f, Faded(IM_COL32(0, 0, 0, 170), 1.f), 0, 5.f);
            dl->AddCircle(s, 12.f, color, 0, 2.5f);
        }
    };

    // The live player, then the path past the waypoints already walked; with a target, the last
    // point is the target itself rather than its snapped cell.
    // Only points before searchEnd count as "walked", so a route that loops back past the player
    // is not cut short.
    static std::vector<GridPoint> JoinPlayer(float px, float py, const std::vector<RadarPath::Cell>& pts,
                                             const PathTargetSpec* target, size_t searchEnd = SIZE_MAX) {
        std::vector<GridPoint> out{{px, py}};
        if (pts.empty()) return out;
        size_t nearest = 0;
        float best = 1e30f;
        for (size_t i = 0; i < pts.size() && i < searchEnd; ++i) {
            const float dx = pts[i].x - px, dy = pts[i].y - py, d = dx * dx + dy * dy;
            if (d < best) {
                best = d;
                nearest = i;
            }
        }
        for (size_t i = nearest + 1; i < pts.size(); ++i)
            out.push_back({static_cast<float>(pts[i].x), static_cast<float>(pts[i].y)});
        if (target) {
            if (out.size() > 1) out.back() = {target->gridX, target->gridY};
            else out.push_back({target->gridX, target->gridY});
        }
        return out;
    }

    bool EnsureGrid(const PluginSDK::WalkableGridHandle& grid, const PluginSDK::Snapshot& snap) {
        if (!grid.Valid() || !snap.Player.IsValid) return false;
        if (!service) service = std::make_unique<RadarPath::PathService>();
        if (grid.Data() != gridData) {
            gridData = grid.Data();
            gridWidth = grid.Width();
            gridHeight = grid.Height();
            service->SetGrid(std::vector<uint8_t>(grid.Data(), grid.Data() + grid.SizeBytes()), grid.Width(),
                             grid.Height(), ++gridId);
            gate.Reset();
        }
        return true;
    }

    static RadarPath::Cell ToCell(float gx, float gy) {
        return {static_cast<int>(std::lround(gx)), static_cast<int>(std::lround(gy))};
    }

    std::unique_ptr<RadarPath::PathService> service;
    RadarPath::RequestGate gate;
    const uint8_t* gridData = nullptr;
    uint64_t gridId = 0;
    std::pair<uint64_t, uint64_t> expeditionAsked{};  // input hash, grid id
    int gridWidth = 0, gridHeight = 0;
    std::vector<PathTargetSpec> targets;
    RadarPath::PathDismissals dismissals;
    uint64_t dismissalsGrid = 0;  // the grid the dismissals were last entered with

    bool routeWanted = false;
    std::chrono::steady_clock::time_point routeSentAt{};
    RadarPath::Cell routeFrom;
    size_t routeDeposits = 0;
    uint64_t routeGridId = 0;
};

} // namespace RadarRender
