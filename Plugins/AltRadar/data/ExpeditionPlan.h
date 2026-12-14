#pragma once

// The Expedition charge planner: where to put the remaining explosives. Pure data, run on the path
// worker (data/PathService.h), so DrawUI never waits for it.
//
// The rules it plans by: the charges form one chain from the detonator, each placed within the
// reach of the one before it measured along walkable ground; each blast uncovers what lies within
// its radius; a charge must not set off a remnant the player wants to avoid.
//
// The method is AltRadar's own, a greedy chain with goals: each step either takes the spot whose
// blast uncovers the most value now, or, when a richer group lies out of reach, walks the chain
// toward it ("a bridge"), whichever earns more per charge. Among equally good spots it keeps the
// one nearest the next goal, so the chain advances instead of circling.
// shortcut: greedy with a one-goal lookahead, not an optimal tour; a far group reached only through
// a dead end can be missed. Add a search over goal orders if plans are seen wasting charges.

#include "PathField.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace RadarExpedition {

using RadarPath::Cell;
using RadarPath::Grid;

struct PlanTarget {
    uint32_t id = 0;
    Cell cell;
    float value = 0.f;   // what uncovering it is worth; 0 = not a target
    bool avoid = false;  // no blast may reach it
};

struct PlanInput {
    Cell detonator;
    std::vector<Cell> placed;  // charges down, in order
    int charges = 0;           // the map's total
    float reach = 90.f;
    float radius = 30.f;
    std::vector<PlanTarget> targets;
};

struct PlanStep {
    Cell at;
    float gain = 0.f;              // value this charge newly uncovers
    bool bridge = false;           // placed to reach further, uncovering little or nothing itself
    std::vector<uint32_t> captures;
    std::vector<Cell> walk;        // the ground from the previous charge to this one
};

struct Plan {
    std::vector<PlanStep> steps;
    std::vector<uint32_t> covered;  // targets the placed charges already uncover
    float value = 0.f;              // the plan's total gain
    int unused = 0;                 // charges left over (nothing worth them)
};

inline bool Within(Cell a, Cell b, float r) {
    const float dx = static_cast<float>(a.x - b.x), dy = static_cast<float>(a.y - b.y);
    return dx * dx + dy * dy <= r * r;
}

inline float Dist(Cell a, Cell b) { return std::hypot(static_cast<float>(a.x - b.x), static_cast<float>(a.y - b.y)); }

// Plain walking distance (10 straight, 14 diagonal, no corner cutting, no lane penalty: the game
// measures length, not comfort) from one cell, out to a limit, in a window around it.
class ReachField {
public:
    static constexpr uint32_t kUnreached = UINT32_MAX;
    Cell from;
    int ox = 0, oy = 0, w = 0, h = 0;
    std::vector<uint32_t> cost;

    void Build(const Grid& g, Cell start, uint32_t limit) {
        from = start;
        const int span = static_cast<int>(limit / 10) + 2;
        ox = std::max(0, start.x - span);
        oy = std::max(0, start.y - span);
        w = std::min(g.width, start.x + span + 1) - ox;
        h = std::min(g.height, start.y + span + 1) - oy;
        cost.assign(static_cast<size_t>(std::max(0, w)) * std::max(0, h), kUnreached);
        if (w <= 0 || h <= 0 || !g.Walkable(start.x, start.y)) return;
        Flood(g, {start}, limit, nullptr);
    }

    // From several start cells at once (cost 0 each), out to the limit, over the whole grid: the
    // distance to a goal from every cell, stopping early once `stop` says enough.
    template <class Stop>
    void BuildFromGoal(const Grid& g, Cell goal, uint32_t limit, Stop stop) {
        from = goal;
        ox = oy = 0;
        w = g.width;
        h = g.height;
        cost.assign(static_cast<size_t>(w) * h, kUnreached);
        if (!g.Walkable(goal.x, goal.y)) return;
        Flood(g, {goal}, limit, &stop);
    }

    uint32_t At(int x, int y) const {
        const int lx = x - ox, ly = y - oy;
        return lx >= 0 && ly >= 0 && lx < w && ly < h ? cost[static_cast<size_t>(ly) * w + lx] : kUnreached;
    }

    // Downhill from `to` back to the start: the walk, start first.
    std::vector<Cell> Trace(Cell to) const {
        std::vector<Cell> out;
        if (At(to.x, to.y) == kUnreached) return out;
        Cell c = to;
        out.push_back(c);
        for (int guard = 0; At(c.x, c.y) != 0 && guard < 100000; ++guard) {
            Cell best = c;
            uint32_t bestCost = At(c.x, c.y);
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if ((dx || dy) && At(c.x + dx, c.y + dy) < bestCost) {
                        bestCost = At(c.x + dx, c.y + dy);
                        best = {c.x + dx, c.y + dy};
                    }
            if (best == c) break;
            c = best;
            out.push_back(c);
        }
        std::reverse(out.begin(), out.end());
        return out;
    }

private:
    template <class Stop>
    void Flood(const Grid& g, std::vector<Cell> starts, uint32_t limit, Stop* stop) {
        std::vector<std::vector<uint32_t>> buckets(15);  // steps cost 10 or 14 (Dial's algorithm)
        size_t pending = 0;
        for (const Cell& s : starts) {
            cost[Index(s.x, s.y)] = 0;
            buckets[0].push_back(Index(s.x, s.y));
            ++pending;
        }
        static constexpr int kDx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
        static constexpr int kDy[8] = {0, 1, 1, 1, 0, -1, -1, -1};
        for (uint32_t d = 0; pending > 0 && d <= limit; ++d) {
            auto& bucket = buckets[d % buckets.size()];
            for (size_t i = 0; i < bucket.size(); ++i) {
                const uint32_t cur = bucket[i];
                --pending;
                if (cost[cur] != d) continue;
                const int cx = ox + static_cast<int>(cur % w), cy = oy + static_cast<int>(cur / w);
                if (stop && (*stop)(Cell{cx, cy}, d)) return;
                for (int k = 0; k < 8; ++k) {
                    const int nx = cx + kDx[k], ny = cy + kDy[k];
                    if (nx < ox || ny < oy || nx >= ox + w || ny >= oy + h || !g.Walkable(nx, ny)) continue;
                    const bool diag = (k & 1) != 0;
                    if (diag && (!g.Walkable(nx, cy) || !g.Walkable(cx, ny))) continue;
                    const uint32_t nd = d + (diag ? 14u : 10u);
                    const uint32_t ni = Index(nx, ny);
                    if (nd > limit || nd >= cost[ni]) continue;
                    cost[ni] = nd;
                    buckets[nd % buckets.size()].push_back(ni);
                    ++pending;
                }
            }
            bucket.clear();
        }
    }
    void Flood(const Grid& g, std::vector<Cell> starts, uint32_t limit, std::nullptr_t) {
        Flood<bool (*)(Cell, uint32_t)>(g, std::move(starts), limit, nullptr);
    }
    uint32_t Index(int x, int y) const { return static_cast<uint32_t>((y - oy) * w + (x - ox)); }
};

// The plan for the charges not yet placed.
inline Plan PlanCharges(const Grid& g, const PlanInput& in) {
    Plan plan;
    const float blast = std::max(1.f, in.radius - 1.f);  // a cell inside the floor, against rounding
    // Placing a charge at the very limit can fall a cell short of the game's measure: keep a cell spare.
    const uint32_t reachCost = static_cast<uint32_t>(std::max(10.f, (in.reach - 1.f) * 10.f));

    std::vector<bool> done(in.targets.size(), false);
    for (size_t i = 0; i < in.targets.size(); ++i) {
        const auto& t = in.targets[i];
        for (const Cell& p : in.placed)
            if (Within(p, t.cell, blast)) done[i] = true;
        if (done[i] && t.value > 0.f && !t.avoid) plan.covered.push_back(t.id);
        if (t.value <= 0.f || t.avoid) done[i] = true;
    }

    Cell head = in.placed.empty() ? in.detonator : in.placed.back();
    if (!RadarPath::NearestWalkable(g, head.x, head.y, 20, head)) return plan;
    int left = std::max(0, in.charges - static_cast<int>(in.placed.size()));

    auto safe = [&](Cell c) {
        for (const auto& t : in.targets)
            if (t.avoid && Within(c, t.cell, in.radius + 2.f)) return false;
        return true;
    };
    auto gainAt = [&](Cell c, std::vector<uint32_t>* ids) {
        float sum = 0.f;
        for (size_t i = 0; i < in.targets.size(); ++i)
            if (!done[i] && Within(c, in.targets[i].cell, blast)) {
                sum += in.targets[i].value;
                if (ids) ids->push_back(in.targets[i].id);
            }
        return sum;
    };

    ReachField reach, toGoal;
    std::vector<Cell> candidates;
    while (left > 0) {
        reach.Build(g, head, reachCost);
        candidates.clear();
        for (int y = reach.oy; y < reach.oy + reach.h; y += 2)
            for (int x = reach.ox; x < reach.ox + reach.w; x += 2)
                if (reach.At(x, y) != ReachField::kUnreached && safe({x, y})) candidates.push_back({x, y});
        for (size_t i = 0; i < in.targets.size(); ++i)  // a target's own cell is always a candidate
            if (!done[i] && reach.At(in.targets[i].cell.x, in.targets[i].cell.y) != ReachField::kUnreached
                && safe(in.targets[i].cell))
                candidates.push_back(in.targets[i].cell);

        // The richest group still out of reach, by value per charge needed to get there.
        size_t goal = SIZE_MAX;
        float goalRate = 0.f;
        for (size_t i = 0; i < in.targets.size(); ++i) {
            if (done[i]) continue;
            const bool now = std::any_of(candidates.begin(), candidates.end(),
                                         [&](Cell c) { return Within(c, in.targets[i].cell, blast); });
            if (now) continue;  // the immediate choice sees it
            // Behind a wall it can be close and still need a hop: at least two charges.
            const float d = Dist(head, in.targets[i].cell);
            const int hops = std::max(2, 1 + static_cast<int>(std::ceil((d - in.reach - blast) / std::max(1.f, in.reach - 1.f))));
            if (hops > left) continue;
            const float rate = gainAt(in.targets[i].cell, nullptr) / static_cast<float>(hops);
            if (rate > goalRate) {
                goalRate = rate;
                goal = i;
            }
        }

        // The best spot now; on a tie, the one nearest the goal, else the one furthest along.
        Cell best = head;
        float bestGain = 0.f, bestTie = 0.f;
        for (const Cell& c : candidates) {
            const float gain = gainAt(c, nullptr);
            if (gain <= 0.f) continue;
            const float tie = goal != SIZE_MAX ? -Dist(c, in.targets[goal].cell) : Dist(c, head);
            if (gain > bestGain + 1e-3f || (gain > bestGain - 1e-3f && tie > bestTie)) {
                best = c;
                bestGain = gain;
                bestTie = tie;
            }
        }

        PlanStep step;
        if (bestGain > 0.f && bestGain >= goalRate) {
            step.at = best;
        } else if (goal != SIZE_MAX) {
            // A bridge: the reachable cell with the shortest walk to the goal; within a few cells
            // of that, the one uncovering the most on the way.
            uint32_t first = ReachField::kUnreached;
            std::vector<std::pair<Cell, uint32_t>> closest;
            const uint32_t limit = static_cast<uint32_t>((static_cast<float>(left) * in.reach + in.radius) * 10.f);
            toGoal.BuildFromGoal(g, in.targets[goal].cell, limit, [&](Cell c, uint32_t d) {
                if (first != ReachField::kUnreached && d > first + 60) return true;
                if (reach.At(c.x, c.y) == ReachField::kUnreached || !safe(c)) return false;
                if (first == ReachField::kUnreached) first = d;
                closest.emplace_back(c, d);
                return false;
            });
            if (closest.empty()) {
                done[goal] = true;  // walled off from the chain: drop it and think again
                continue;
            }
            step.at = closest.front().first;
            float most = gainAt(step.at, nullptr);
            for (const auto& [c, d] : closest)
                if (const float gain = gainAt(c, nullptr); gain > most + 1e-3f) {
                    most = gain;
                    step.at = c;
                }
            step.bridge = most <= 0.f;
            if (step.at == head) {  // a dead end: the chain can get no nearer
                done[goal] = true;
                continue;
            }
        } else {
            break;  // nothing left worth a charge
        }
        step.gain = gainAt(step.at, &step.captures);
        for (size_t i = 0; i < in.targets.size(); ++i)
            if (!done[i] && Within(step.at, in.targets[i].cell, blast)) done[i] = true;
        step.walk = reach.Trace(step.at);
        plan.value += step.gain;
        plan.steps.push_back(std::move(step));
        head = plan.steps.back().at;
        --left;
    }
    plan.unused = left;
    return plan;
}

} // namespace RadarExpedition
