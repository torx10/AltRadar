#pragma once

// A harvest route through Azmeri wisp deposits, planned on the path worker. Idea from the PoE2
// plugin InfernalVoooid/Wisps (MIT): a deposit is worth its kind weight times its size, boosted
// when it sits in a dense cluster; the route repeatedly walks to the deposit worth the most per
// step of real walking distance. Each step's distance field stops once the nearest candidates are
// reached, so a step costs a small area, not the whole map.

#include "PathField.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace RadarPath {

struct Deposit {
    Cell cell;           // on walkable ground
    float value = 1.f;   // kind weight x size; 0 = skip
};

struct Route {
    std::vector<Cell> points;  // the walk, from the start through every stop
    std::vector<Cell> stops;   // deposits in visiting order
};

// 1 + factor * (value in the deposit's 3x3 block neighbourhood / the densest neighbourhood).
inline std::vector<float> ClusterBoost(const std::vector<Deposit>& deposits, int blockCells = 30, float factor = 2.f) {
    std::unordered_map<long long, float> blocks;
    auto blockKey = [&](int bx, int by) { return (static_cast<long long>(bx) << 32) ^ static_cast<unsigned>(by); };
    auto blockOf = [&](int v) { return v >= 0 ? v / blockCells : (v - blockCells + 1) / blockCells; };
    for (const auto& d : deposits) blocks[blockKey(blockOf(d.cell.x), blockOf(d.cell.y))] += d.value;
    std::vector<float> around(deposits.size(), 0.f);
    float peak = 0.f;
    for (size_t i = 0; i < deposits.size(); ++i) {
        const int bx = blockOf(deposits[i].cell.x), by = blockOf(deposits[i].cell.y);
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                if (auto it = blocks.find(blockKey(bx + dx, by + dy)); it != blocks.end()) around[i] += it->second;
        peak = std::max(peak, around[i]);
    }
    for (auto& a : around) a = peak > 0.f ? 1.f + factor * (a / peak) : 1.f;
    return around;
}

inline Route PlanRoute(const Grid& g, Cell start, const std::vector<Deposit>& deposits, int maxStops,
                       int candidates = 12) {
    Route route;
    if (!g.Walkable(start.x, start.y)) return route;
    const auto boost = ClusterBoost(deposits);
    std::vector<bool> done(deposits.size(), false);
    for (size_t i = 0; i < deposits.size(); ++i) done[i] = deposits[i].value <= 0.f;
    route.points.push_back(start);
    Cell cur = start;
    DistanceField field;
    std::vector<size_t> nearby;
    std::vector<Cell> cells;
    for (int stop = 0; stop < maxStops; ++stop) {
        // Only the `candidates` nearest by straight distance get a walking distance: the field search
        // stops once those cells are final, where all deposits would flood most of the area each stop.
        nearby.clear();
        for (size_t i = 0; i < deposits.size(); ++i)
            if (!done[i]) nearby.push_back(i);
        if (nearby.empty()) break;
        auto dist2 = [&](size_t i) {
            const long long dx = deposits[i].cell.x - cur.x, dy = deposits[i].cell.y - cur.y;
            return dx * dx + dy * dy;
        };
        const size_t k = std::min(nearby.size(), static_cast<size_t>(candidates));
        std::partial_sort(nearby.begin(), nearby.begin() + static_cast<std::ptrdiff_t>(k), nearby.end(),
                          [&](size_t a, size_t b) { return dist2(a) < dist2(b); });
        nearby.resize(k);
        cells.clear();
        for (size_t i : nearby) cells.push_back(deposits[i].cell);
        field.Build(g, cur, &cells);

        size_t best = SIZE_MAX;
        float bestScore = 0.f;
        for (size_t i : nearby) {
            const uint32_t c = field.CostAt(deposits[i].cell.x, deposits[i].cell.y);
            if (c == DistanceField::kUnreached) {
                done[i] = true;  // walled off from here
                continue;
            }
            // cost is in tenths of a cell; +20 cells keeps a deposit next to us from always winning
            const float score = deposits[i].value * boost[i] / (static_cast<float>(c) / 10.f + 20.f);
            if (best == SIZE_MAX || score > bestScore) {
                best = i;
                bestScore = score;
            }
        }
        if (best == SIZE_MAX) continue;
        const auto leg = TracePath(g, field, deposits[best].cell);
        route.points.insert(route.points.end(), leg.begin() + (leg.empty() ? 0 : 1), leg.end());
        cur = deposits[best].cell;
        route.stops.push_back(cur);
        for (size_t i = 0; i < deposits.size(); ++i) {  // deposits on the same spot come along
            const int dx = deposits[i].cell.x - cur.x, dy = deposits[i].cell.y - cur.y;
            if (dx * dx + dy * dy <= 16) done[i] = true;
        }
    }
    return route;
}

} // namespace RadarPath
