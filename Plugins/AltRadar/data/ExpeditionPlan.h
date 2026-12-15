#pragma once

// The Expedition charge planner: where to put the remaining explosives. Pure data, run on the path
// worker (data/PathService.h), so DrawUI never waits for it.
//
// The rules it plans by: the charges form one chain from the detonator, each placed within the
// reach of the one before it measured along walkable ground; each blast uncovers what lies within
// its radius, out to the thing's edge (PlanTarget::extent); an explodable prop a blast reaches goes off too and uncovers what lies within its own
// radius, setting off the props there in turn; no blast, nor any prop it sets off, may reach a
// remnant the player wants to avoid; a gate or barrier only the detonation opens (PlanTarget::wall)
// is shut to every walk, so the chain stays on the near side of it.
//
// The method is AltRadar's own. A greedy chain with goals builds the first answer: each step either
// takes the spot whose blast uncovers the most value now, or, when a richer group lies out of reach,
// walks the chain toward it ("a bridge"), whichever earns more per charge. Then a search improves
// it: greedy chains that sometimes take a lesser option, and repairs that cut the best chain at a
// random charge (or drop one charge from its middle) and regrow the rest. A fixed number of rounds
// from a fixed seed, so the same input gives the same plan; the previous plan's remaining charges
// are tried as well, so placing a charge where the plan said never makes the plan worse.
// shortcut: a few dozen rounds of randomised repair (at most 250 ms a plan), not an exact optimum;
// raise PlanInput::iterations if plans are seen missing groups a player would take.
//
// Runes (ExpeditionRunes.h): a Runeshape offers several rewards, each putting its own runes on the
// remnant, and the runes in its propagating slots go on to every monster the same charge or a later
// one unearths. So a chain is scored as a whole: by which charge uncovers what, with the runes in
// force on each monster group, and for each Runeshape the reward that scores best given the rest
// (settled by trying each in turn until none changes). A greedy chain cannot see ahead, so while it
// is built a carried rune is guessed worth its share of half the monsters not yet uncovered (the
// stand-in AutoExpedition uses before a chain exists); the search keeps the chain that scores best.

#include "ExpeditionRunes.h"
#include "PathField.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace RadarExpedition {

using RadarPath::Cell;
using RadarPath::Grid;

// One reward a Runeshape offers, as the planner weighs it.
struct PlanChoice {
    float reward = 0.f;   // the reward (and the player's own rune weights), in worth
    Monsters waves;       // the monsters its waves send up
    RuneSet own = 0;      // every rune it puts on the remnant
    RuneSet carries = 0;  // those its propagating slots pass on
    bool relic = false;   // a special relic's one option: its worth and the effect it carries, no reward to lift
};

struct PlanTarget {
    uint32_t id = 0;
    Cell cell;
    float value = 0.f;   // what uncovering it is worth; 0 = not a target. A Runeshape's best choice on its own
    bool avoid = false;  // no blast may reach it
    float sets = 0.f;      // an explodable prop: how far its own blast surely uncovers; 0 = not one
    float setsSafe = 0.f;  // and how far it may reach at most, for keeping avoided targets clear
    float extent = 2.25f;  // how far past a blast's radius it is still caught (Expedition.h ExtentOf)
    Monsters monsters;     // a monster marker's pack, worth more with runes in force
    std::vector<PlanChoice> choices;  // a Runeshape's rewards
    bool wall = false;  // a gate or barrier only the detonation opens: no walk crosses it before then
};

struct PlanInput {
    Cell detonator;
    std::vector<Cell> placed;  // charges down, in order
    int charges = 0;           // the map's total
    float reach = 90.f;
    float radius = 30.f;
    std::vector<PlanTarget> targets;
    std::vector<Cell> hint;  // the previous plan's charges still to place, tried as a starting chain
    int iterations = 30;     // search rounds after the first greedy chain
};

struct PlanStep {
    Cell at;
    float gain = 0.f;              // value this charge newly uncovers
    bool bridge = false;           // placed to reach further, uncovering little or nothing itself
    std::vector<uint32_t> captures;  // targets this charge uncovers, props it sets off among them
    std::vector<Cell> walk;        // the ground from the previous charge to this one
};

struct Plan {
    std::vector<PlanStep> steps;
    std::vector<uint32_t> covered;  // targets (and props) the placed charges already uncover
    float value = 0.f;              // the plan's total gain
    int unused = 0;                 // charges left over (nothing worth them)
    int placedAtPlan = 0;           // charges already down when it was made
    std::vector<std::pair<uint32_t, int>> picks;  // the reward assumed at each Runeshape uncovered, placed charges' too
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
    std::vector<uint32_t> touched;  // cells a flood set, so the next goal flood clears only those

    void Build(const Grid& g, Cell start, uint32_t limit) {
        from = start;
        const int span = static_cast<int>(limit / 10) + 2;
        ox = std::max(0, start.x - span);
        oy = std::max(0, start.y - span);
        w = std::min(g.width, start.x + span + 1) - ox;
        h = std::min(g.height, start.y + span + 1) - oy;
        cost.assign(static_cast<size_t>(std::max(0, w)) * std::max(0, h), kUnreached);
        touched.clear();
        if (w <= 0 || h <= 0 || !g.Walkable(start.x, start.y)) return;
        Flood(g, {start}, limit, nullptr);
    }

    // From several start cells at once (cost 0 each), out to the limit, over the whole grid: the
    // distance to a goal's cells from every cell, stopping early once `stop` says enough.
    template <class Stop>
    void BuildFromGoal(const Grid& g, const std::vector<Cell>& goal, uint32_t limit, Stop stop) {
        from = goal.empty() ? Cell{} : goal.front();
        ox = oy = 0;
        // The whole grid each time: clearing only what the last flood touched keeps repeated goal
        // floods from paying for the full grid every time.
        if (w == g.width && h == g.height && cost.size() == static_cast<size_t>(w) * h) {
            for (uint32_t i : touched) cost[i] = kUnreached;
        } else {
            w = g.width;
            h = g.height;
            cost.assign(static_cast<size_t>(w) * h, kUnreached);
        }
        touched.clear();
        std::vector<Cell> starts;
        for (const Cell& c : goal)
            if (g.Walkable(c.x, c.y)) starts.push_back(c);
        if (!starts.empty()) Flood(g, std::move(starts), limit, &stop);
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
            touched.push_back(Index(s.x, s.y));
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
                    if (cost[ni] == kUnreached) touched.push_back(ni);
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

namespace detail {

// A small fixed-seed generator: the same input must give the same plan on every machine, which
// std's distributions do not promise.
struct Rng {
    uint64_t s = 0x9E3779B97F4A7C15ull;
    uint32_t Next() {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return static_cast<uint32_t>(s >> 32);
    }
    uint32_t Below(uint32_t n) { return n ? Next() % n : 0; }
};

struct Link {
    Cell at;
};

class Search {
public:
    Search(const Grid& g, const PlanInput& in) : m_walled(Walled(g, in)), m_g(m_walled.cells.empty() ? g : m_walled), m_in(in) {
        m_blast = std::max(1.f, in.radius - 1.f);  // a cell inside the floor, against rounding
        // Placing a charge at the very limit can fall a cell short of the game's measure: keep a cell spare.
        m_reachCost = static_cast<uint32_t>(std::max(10.f, (in.reach - 1.f) * 10.f));
        const size_t n = in.targets.size();
        m_mark.assign(n, 0);
        m_closure = Closures(false);
        const auto widest = Closures(true);
        for (size_t i = 0; i < n; ++i) {
            const auto& t = in.targets[i];
            // A prop is off limits when anything it could set off, at its widest, reaches an avoided target.
            bool danger = false;
            if (t.sets > 0.f) {
                auto reaches = [&](size_t p) {
                    const auto& prop = in.targets[p];
                    for (const auto& a : in.targets)
                        if (a.avoid && Within(prop.cell, a.cell, prop.setsSafe + 2.f + a.extent)) return true;
                    return false;
                };
                danger = reaches(i);
                for (size_t k : widest[i]) danger |= in.targets[k].sets > 0.f && reaches(k);
            }
            if (t.avoid || danger) m_forbid.emplace_back(t.cell, t.extent);
        }
        m_base.assign(n, 0);
        for (const Cell& p : in.placed) Apply(p, m_base);
        m_start = in.placed.empty() ? in.detonator : in.placed.back();
        m_ok = RadarPath::NearestWalkable(g, m_start.x, m_start.y, 20, m_start);
        m_left = std::max(0, in.charges - static_cast<int>(in.placed.size()));

        // Each Runeshape's best reward on its own, and the one greedy chains assume: on its own plus its
        // carried runes over half the monsters still to uncover.
        m_alonePick.assign(n, 0);
        m_greedyPick.assign(n, 0);
        m_carryHint.assign(n, 0.f);
        Monsters pool;
        for (size_t i = 0; i < n; ++i) {
            const auto& t = in.targets[i];
            m_alonePick[i] = BestAlone(t);
            if (m_base[i] || t.avoid) continue;
            const Monsters m = t.choices.empty() ? t.monsters : t.choices[static_cast<size_t>(m_alonePick[i])].waves;
            pool.normal += m.normal * 0.5f;
            pool.magic += m.magic * 0.5f;
            pool.rare += m.rare * 0.5f;
        }
        for (size_t i = 0; i < n; ++i) {
            const auto& t = in.targets[i];
            float most = -1.f;
            for (size_t c = 0; c < t.choices.size(); ++c) {
                const auto& ch = t.choices[c];
                const float hint = ch.carries ? WorthWith(pool, ch.carries, 0) - pool.Worth() : 0.f;
                const float v = ch.reward + WorthWith(ch.waves, ch.own, ch.own) + hint;
                if (v > most + 1e-4f) {
                    most = v;
                    m_greedyPick[i] = static_cast<int>(c);
                    m_carryHint[i] = m_base[i] ? 0.f : hint;
                }
            }
            for (const auto& ch : t.choices)
                if (ch.carries && !t.avoid) {
                    m_carriers.push_back(i);
                    break;
                }
        }
        m_baseline = Evaluate({}).value;
    }

    Plan Run() {
        Plan plan;
        plan.placedAtPlan = static_cast<int>(m_in.placed.size());
        for (size_t i = 0; i < m_in.targets.size(); ++i)
            if (m_base[i] && !m_in.targets[i].avoid && (m_in.targets[i].value > 0.f || m_in.targets[i].sets > 0.f))
                plan.covered.push_back(m_in.targets[i].id);
        if (!m_ok) return plan;

        // The route being followed comes first, so only a strictly better one replaces it: something
        // newly seen (a gate, a far marker) does not swap it for another of the same worth.
        std::vector<Link> best = Greedy(m_in.hint.empty() ? std::vector<Link>{} : Valid(m_in.hint), nullptr);
        Score bestScore = Evaluate(best);
        auto consider = [&](std::vector<Link> chain) {
            const Score s = Evaluate(chain);
            if (s.Beats(bestScore)) {
                best = std::move(chain);
                bestScore = s;
            }
        };
        if (!m_in.hint.empty()) consider(Greedy({}, nullptr));

        Rng rng;
        // The path worker also serves the routes: a big Logbook stops here and carries on next time,
        // since every new plan starts from the last one (PlanInput::hint).
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
        const int restarts = m_in.iterations / 3;
        for (int it = 0; it < m_in.iterations && std::chrono::steady_clock::now() < deadline; ++it) {
            if (it < restarts || best.empty()) {
                consider(Greedy({}, &rng));
                continue;
            }
            const uint32_t cut = rng.Below(static_cast<uint32_t>(best.size()));
            if (best.size() >= 2 && rng.Below(2)) {
                // Drop one charge from the middle, if its neighbours still link up, and spend it at the end.
                std::vector<Cell> kept;
                for (size_t k = 0; k < best.size(); ++k)
                    if (k != cut) kept.push_back(best[k].at);
                consider(Greedy(Valid(kept), &rng));
            } else {
                consider(Greedy(std::vector<Link>(best.begin(), best.begin() + cut), &rng));
            }
        }

        // A charge at the end that uncovers nothing (a walk toward a goal the charges ran out before)
        // is left unplaced.
        std::vector<float> gains;
        plan.value = Evaluate(best, &gains).value;
        while (!best.empty() && gains.back() <= 1e-4f) {
            best.pop_back();
            plan.value = Evaluate(best, &gains).value;
        }
        for (size_t i = 0; i < m_in.targets.size(); ++i)
            if (m_stepOf[i] >= 0 && !m_in.targets[i].choices.empty() && !m_in.targets[i].avoid)
                plan.picks.emplace_back(m_in.targets[i].id, m_pick[i]);
        std::vector<char> taken = m_base;
        Cell head = m_start;
        for (size_t k = 0; k < best.size(); ++k) {
            const Cell at = best[k].at;
            PlanStep step;
            step.at = at;
            Collect(at, taken, nullptr);
            for (size_t j : m_new) {
                step.captures.push_back(m_in.targets[j].id);
                taken[j] = 1;
            }
            step.gain = gains[k];
            step.bridge = step.gain <= 0.f;
            step.walk = NodeAt(head).field.Trace(at);
            plan.steps.push_back(std::move(step));
            head = at;
        }
        plan.unused = m_left - static_cast<int>(best.size());
        return plan;
    }

private:
    struct Node {
        ReachField field;
        std::vector<Cell> candidates;  // reachable, safe spots: a lattice plus the targets' own cells
    };
    struct Score {
        float value = 0.f;
        int charges = 0;
        uint64_t walk = 0;
        bool Beats(const Score& o) const {
            if (value > o.value + 1e-3f) return true;
            if (value < o.value - 1e-3f) return false;
            if (charges != o.charges) return charges < o.charges;
            return walk < o.walk;
        }
    };

    // What setting off each prop uncovers, props it sets off included: by the radius it surely
    // reaches, or (widest) the most it may.
    std::vector<std::vector<size_t>> Closures(bool widest) const {
        const size_t n = m_in.targets.size();
        std::vector<std::vector<size_t>> out(n);
        for (size_t i = 0; i < n; ++i) {
            if (m_in.targets[i].sets <= 0.f) continue;
            std::vector<char> seen(n, 0);
            std::vector<size_t> queue{i};
            seen[i] = 1;
            for (size_t q = 0; q < queue.size(); ++q) {
                const auto& p = m_in.targets[queue[q]];
                const float r = widest ? p.setsSafe + 2.f : std::max(1.f, p.sets - 1.f);
                for (size_t j = 0; j < n; ++j)
                    if (!seen[j] && Within(p.cell, m_in.targets[j].cell, widest ? r + m_in.targets[j].extent : r)) {
                        seen[j] = 1;
                        out[i].push_back(j);
                        if (m_in.targets[j].sets > 0.f) queue.push_back(j);
                    }
            }
        }
        return out;
    }

    bool Safe(Cell c) const {
        // A cell spare past where the game would catch it.
        for (const auto& [f, extent] : m_forbid)
            if (Within(c, f, m_in.radius + extent + 1.f)) return false;
        return true;
    }

    // What a charge at c newly uncovers, given what is taken, into m_new (marked with m_stamp).
    // local, when given, is the only targets worth looking at from here.
    void Collect(Cell c, const std::vector<char>& taken, const std::vector<size_t>* local) {
        ++m_stamp;
        m_new.clear();
        auto take = [&](size_t j) {
            if (taken[j] || m_mark[j] == m_stamp) return false;
            m_mark[j] = m_stamp;
            m_new.push_back(j);
            return true;
        };
        auto visit = [&](size_t j) {
            if (!Within(c, m_in.targets[j].cell, m_blast + m_in.targets[j].extent) || !take(j)) return;
            for (size_t k : m_closure[j]) take(k);
        };
        if (local)
            for (size_t j : *local) visit(j);
        else
            for (size_t j = 0; j < m_in.targets.size(); ++j) visit(j);
    }

    // A target's worth with these runes in force on it; a Runeshape's with the given reward.
    float Worth(size_t j, int pick, RuneSet inForce) const {
        const auto& t = m_in.targets[j];
        if (t.avoid) return 0.f;
        if (!t.choices.empty()) {
            const auto& c = t.choices[static_cast<size_t>(pick)];
            return (c.relic ? c.reward : RewardWith(c.reward, inForce)) + WorthWith(c.waves, c.own | inForce, c.own);
        }
        if (inForce && t.monsters.Any()) return t.value + WorthWith(t.monsters, inForce, 0) - t.monsters.Worth();
        return t.value;
    }

    static int BestAlone(const PlanTarget& t) {
        int best = 0;
        float most = -1.f;
        for (size_t c = 0; c < t.choices.size(); ++c) {
            const auto& ch = t.choices[c];
            if (const float v = ch.reward + WorthWith(ch.waves, ch.own, ch.own); v > most + 1e-4f) {
                most = v;
                best = static_cast<int>(c);
            }
        }
        return best;
    }

    // What a charge at c newly uncovers, as greedy chains weigh it, and (ids) which targets.
    float Gain(Cell c, const std::vector<char>& taken, std::vector<size_t>* ids, const std::vector<size_t>* local) {
        Collect(c, taken, local);
        if (ids) ids->insert(ids->end(), m_new.begin(), m_new.end());
        RuneSet inForce = 0;
        for (size_t k : m_carriers)
            if (taken[k] || m_mark[k] == m_stamp) inForce |= m_in.targets[k].choices[static_cast<size_t>(m_greedyPick[k])].carries;
        float sum = 0.f;
        for (size_t j : m_new) sum += Worth(j, m_greedyPick[j], inForce) + m_carryHint[j];
        return sum;
    }

    void Apply(Cell c, std::vector<char>& taken) {
        Collect(c, taken, nullptr);
        for (size_t k : m_new) taken[k] = 1;
    }

    const Node& NodeAt(Cell head) {
        const uint64_t key = static_cast<uint64_t>(static_cast<uint32_t>(head.x)) << 32 | static_cast<uint32_t>(head.y);
        if (auto it = m_nodes.find(key); it != m_nodes.end()) return *it->second;
        if (m_nodes.size() >= 64) {  // a bounded cache: each node holds a window of the grid
            m_nodes.erase(m_order.front());
            m_order.erase(m_order.begin());
        }
        auto node = std::make_unique<Node>();
        node->field.Build(m_g, head, m_reachCost);
        const ReachField& f = node->field;
        for (int y = f.oy; y < f.oy + f.h; y += 2)
            for (int x = f.ox; x < f.ox + f.w; x += 2)
                if (f.At(x, y) != ReachField::kUnreached && Safe({x, y})) node->candidates.push_back({x, y});
        for (const auto& t : m_in.targets)  // a target's own cell is always a candidate
            if (f.At(t.cell.x, t.cell.y) != ReachField::kUnreached && Safe(t.cell)) node->candidates.push_back(t.cell);
        m_order.push_back(key);
        return *m_nodes.emplace(key, std::move(node)).first->second;
    }

    // The grid with every shut gate and barrier taken out of the walkable ground; empty when there are none.
    // shortcut: each is a disc its blast extent across (its model's footprint is not read); a gate
    // much wider than that could still be walked round, so read its bounds if a plan slips past one.
    static Grid Walled(const Grid& g, const PlanInput& in) {
        Grid out;
        for (const auto& t : in.targets) {
            if (!t.wall) continue;
            if (out.cells.empty()) out = g;
            const float r = std::max(2.25f, t.extent) + 1.f;
            for (int y = t.cell.y - static_cast<int>(r); y <= t.cell.y + static_cast<int>(r); ++y)
                for (int x = t.cell.x - static_cast<int>(r); x <= t.cell.x + static_cast<int>(r); ++x)
                    if (out.Inside(x, y) && Within({x, y}, t.cell, r)) out.cells[static_cast<size_t>(y) * out.width + x] = 0;
        }
        return out;
    }

    // Charges after a bridge to walk the rest of the way, `walk` tenths of a cell along the ground.
    int HopsFor(uint32_t walk) const {
        return walk == 0 ? 0 : static_cast<int>((walk + m_reachCost - 1) / m_reachCost);
    }

    // The longest start of a chain that still holds: each charge reachable from the one before, and safe.
    std::vector<Link> Valid(const std::vector<Cell>& chain) {
        std::vector<Link> out;
        Cell head = m_start;
        for (const Cell& c : chain) {
            if (static_cast<int>(out.size()) >= m_left || !Safe(c) || NodeAt(head).field.At(c.x, c.y) == ReachField::kUnreached) break;
            out.push_back({c});
            head = c;
        }
        return out;
    }

    // A chain's score, exactly: which charge uncovers what (the placed charges' targets at step 0),
    // the runes in force on each target at its step, and each Runeshape's reward chosen to score best
    // given the others. gains, when given, gets what each charge adds. Leaves m_stepOf and m_pick set.
    Score Evaluate(const std::vector<Link>& chain, std::vector<float>* gains = nullptr) {
        Score s;
        const size_t n = m_in.targets.size();
        m_stepOf.assign(n, -1);
        for (size_t i = 0; i < n; ++i)
            if (m_base[i]) m_stepOf[i] = 0;
        std::vector<char> taken = m_base;
        Cell head = m_start;
        for (size_t k = 0; k < chain.size(); ++k) {
            Collect(chain[k].at, taken, nullptr);
            for (size_t j : m_new) {
                taken[j] = 1;
                m_stepOf[j] = static_cast<int>(k) + 1;
            }
            s.walk += NodeAt(head).field.At(chain[k].at.x, chain[k].at.y);
            head = chain[k].at;
        }
        s.charges = static_cast<int>(chain.size());

        // Targets runes change, scored together; the rest are worth their value at the step that takes them.
        float plain = 0.f;
        m_relevant.clear();
        m_pick = m_alonePick;
        if (gains) gains->assign(chain.size(), 0.f);
        for (size_t j = 0; j < n; ++j) {
            const auto& t = m_in.targets[j];
            if (m_stepOf[j] < 0 || t.avoid) continue;
            if (!t.choices.empty() || (!m_carriers.empty() && t.monsters.Any())) {
                m_relevant.push_back(j);
            } else if (m_stepOf[j] > 0) {
                plain += t.value;
                if (gains) (*gains)[static_cast<size_t>(m_stepOf[j] - 1)] += t.value;
            }
        }
        std::vector<RuneSet> inForce(chain.size() + 1, 0);
        auto score = [&] {
            std::fill(inForce.begin(), inForce.end(), 0);
            for (size_t k : m_carriers)
                if (m_stepOf[k] >= 0)
                    inForce[static_cast<size_t>(m_stepOf[k])] |= m_in.targets[k].choices[static_cast<size_t>(m_pick[k])].carries;
            for (size_t i = 1; i < inForce.size(); ++i) inForce[i] |= inForce[i - 1];
            float sum = 0.f;
            for (size_t j : m_relevant) sum += Worth(j, m_pick[j], inForce[static_cast<size_t>(m_stepOf[j])]);
            return sum;
        };
        float best = score();
        // Each Runeshape's reward in turn, keeping a change only when the chain scores more, until none changes.
        for (int pass = 0; pass < 4 && !m_carriers.empty(); ++pass) {
            bool changed = false;
            for (size_t j : m_relevant) {
                const int was = m_pick[j];
                for (int c = 0; c < static_cast<int>(m_in.targets[j].choices.size()); ++c) {
                    if (c == m_pick[j]) continue;
                    const int keep = m_pick[j];
                    m_pick[j] = c;
                    if (const float v = score(); v > best + 1e-4f) best = v;
                    else m_pick[j] = keep;
                }
                changed |= m_pick[j] != was;
            }
            if (!changed) break;
        }
        if (gains) {
            score();
            for (size_t j : m_relevant)
                if (m_stepOf[j] > 0)
                    (*gains)[static_cast<size_t>(m_stepOf[j] - 1)] += Worth(j, m_pick[j], inForce[static_cast<size_t>(m_stepOf[j])]);
            // What the chain adds to the placed charges' own targets (their carried runes or choices) goes to the first charge.
            float before = 0.f;
            for (size_t j : m_relevant)
                if (m_stepOf[j] == 0) before += Worth(j, m_pick[j], inForce[0]);
            if (!gains->empty()) (*gains)[0] += before - m_baseline;
        }
        s.value = plain + best - m_baseline;
        return s;
    }

    // The reachable cell with the shortest walk to where a charge would uncover the goal; within a
    // few cells of that, the one uncovering the most on the way. walk: from there to that spot, in
    // tenths of a cell. Remembered per head and goal: repairs ask again and again.
    bool Bridge(Cell head, size_t goal, const std::vector<char>& taken, Cell& out, uint32_t& walk) {
        const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(head.x)) << 40)
                             ^ (static_cast<uint64_t>(static_cast<uint32_t>(head.y)) << 20) ^ (goal * 0x9E3779B1ull);
        std::vector<std::pair<Cell, uint32_t>>* closest = nullptr;
        if (auto it = m_bridges.find(key); it != m_bridges.end()) {
            closest = &it->second;
        } else {
            const ReachField& reach = NodeAt(head).field;
            std::vector<std::pair<Cell, uint32_t>> found;
            uint32_t first = ReachField::kUnreached;
            // As far as every charge could walk, so the answer holds however many are left.
            const uint32_t limit = static_cast<uint32_t>((static_cast<float>(m_left) * m_in.reach + m_in.radius) * 10.f);
            // Where a charge would uncover it, safely: over a thin wall too, never through a shut gate.
            const PlanTarget& t = m_in.targets[goal];
            const float r = m_blast + t.extent;
            std::vector<Cell> spots;
            for (int y = t.cell.y - static_cast<int>(r); y <= t.cell.y + static_cast<int>(r); ++y)
                for (int x = t.cell.x - static_cast<int>(r); x <= t.cell.x + static_cast<int>(r); ++x)
                    if (Within({x, y}, t.cell, r) && m_g.Walkable(x, y) && Safe({x, y})) spots.push_back({x, y});
            m_toGoal.BuildFromGoal(m_g, spots, limit, [&](Cell c, uint32_t d) {
                if (first != ReachField::kUnreached && d > first + 60) return true;
                if (reach.At(c.x, c.y) == ReachField::kUnreached || !Safe(c)) return false;
                if (first == ReachField::kUnreached) first = d;
                found.emplace_back(c, d);
                return false;
            });
            closest = &m_bridges.emplace(key, std::move(found)).first->second;
        }
        if (closest->empty()) return false;
        out = closest->front().first;
        walk = closest->front().second;
        float most = Gain(out, taken, nullptr, nullptr);
        for (const auto& [c, d] : *closest)
            if (const float gain = Gain(c, taken, nullptr, nullptr); gain > most + 1e-3f) {
                most = gain;
                out = c;
                walk = d;
            }
        return !(out == head);  // at the head: a dead end, the chain can get no nearer
    }

    // A chain from the given start. Without rng, always the best option; with it, now and then one
    // of the next few, so repeated runs explore other orders.
    std::vector<Link> Greedy(std::vector<Link> chain, Rng* rng) {
        std::vector<char> taken = m_base;
        for (const Link& l : chain) Apply(l.at, taken);
        Cell head = chain.empty() ? m_start : chain.back().at;
        int left = m_left - static_cast<int>(chain.size());
        std::vector<char> dead(m_in.targets.size(), 0);  // goals walled off from this chain

        struct Scored {
            Cell at;
            float gain;
            uint64_t sig;
        };
        struct Option {
            float score;
            bool bridge;
            Cell at;
            size_t goal;   // a bridge's goal target
            uint64_t sig;  // a spot's set of targets uncovered
            float tie;
        };
        std::vector<size_t> local, ids;
        std::vector<Scored> scored;
        std::vector<char> coverable(m_in.targets.size(), 0);
        std::vector<Option> options;
        while (left > 0) {
            const Node& node = NodeAt(head);
            local.clear();
            for (size_t j = 0; j < m_in.targets.size(); ++j)
                if (!taken[j] && (m_in.targets[j].value > 0.f || m_in.targets[j].sets > 0.f)
                    && Within(head, m_in.targets[j].cell, m_in.reach + m_blast + 2.f))
                    local.push_back(j);

            std::fill(coverable.begin(), coverable.end(), 0);
            scored.clear();
            for (const Cell& c : node.candidates) {
                ids.clear();
                const float gain = Gain(c, taken, &ids, &local);
                if (gain <= 0.f) continue;
                uint64_t sig = 1469598103934665603ull;
                std::sort(ids.begin(), ids.end());
                for (size_t k : ids) {
                    coverable[k] = 1;
                    sig = (sig ^ k) * 1099511628211ull;
                }
                scored.push_back({c, gain, sig});
            }

            // The richest groups still out of reach, by value per charge needed to get there.
            size_t goals[2] = {SIZE_MAX, SIZE_MAX};
            float rates[2] = {0.f, 0.f};
            for (size_t i = 0; i < m_in.targets.size(); ++i) {
                if (taken[i] || dead[i] || coverable[i] || m_in.targets[i].value <= 0.f || m_in.targets[i].avoid) continue;
                // As the crow flies, for ranking; Bridge measures the walk and drops a goal the charges
                // left cannot reach along the ground.
                const float d = Dist(head, m_in.targets[i].cell);
                const int hops = std::max(1, 1 + static_cast<int>(std::ceil((d - m_in.reach - m_blast) / std::max(1.f, m_in.reach - 1.f))));
                if (hops > left) continue;
                const float rate = Gain(m_in.targets[i].cell, taken, nullptr, nullptr) / static_cast<float>(hops);
                if (rate > rates[0]) {
                    goals[1] = goals[0];
                    rates[1] = rates[0];
                    goals[0] = i;
                    rates[0] = rate;
                } else if (rate > rates[1]) {
                    goals[1] = i;
                    rates[1] = rate;
                }
            }

            // One option per set of targets uncovered: on a tie, the spot nearest the goal, else the one furthest along.
            options.clear();
            for (const Scored& s : scored) {
                const float tie = goals[0] != SIZE_MAX ? -Dist(s.at, m_in.targets[goals[0]].cell) : Dist(s.at, head);
                auto it = std::find_if(options.begin(), options.end(), [&](const Option& o) { return o.sig == s.sig; });
                if (it == options.end()) options.push_back({s.gain, false, s.at, SIZE_MAX, s.sig, tie});
                else if (s.gain > it->score + 1e-3f || (s.gain > it->score - 1e-3f && tie > it->tie)) *it = {s.gain, false, s.at, SIZE_MAX, s.sig, tie};
            }
            for (int k = 0; k < 2; ++k)
                if (goals[k] != SIZE_MAX) options.push_back({rates[k], true, head, goals[k], 0, 0.f});
            if (options.empty()) break;  // nothing left worth a charge
            std::stable_sort(options.begin(), options.end(), [](const Option& a, const Option& b) {
                if (a.score != b.score) return a.score > b.score;
                return !a.bridge && b.bridge;  // on a tie, uncover now rather than walk
            });

            size_t pick = 0;
            if (rng && options.size() > 1 && rng->Below(2)) pick = rng->Below(static_cast<uint32_t>(std::min<size_t>(3, options.size())));
            const Option o = options[pick];
            Cell at = o.at;
            uint32_t walk = 0;
            if (o.bridge && (!Bridge(head, o.goal, taken, at, walk) || 1 + HopsFor(walk) > left)) {
                // Walled off from the chain, or further along the ground than the charges left can
                // go: drop it, and the charges go to what they can still reach.
                dead[o.goal] = 1;
                continue;
            }
            Apply(at, taken);
            chain.push_back({at});
            head = at;
            --left;
        }
        return chain;
    }

    Grid m_walled;  // before m_g, which may refer to it
    const Grid& m_g;
    const PlanInput& m_in;
    float m_blast = 1.f;
    uint32_t m_reachCost = 10;
    Cell m_start;
    bool m_ok = false;
    int m_left = 0;
    std::vector<std::vector<size_t>> m_closure;
    std::vector<std::pair<Cell, float>> m_forbid;  // avoided targets, and props that would set one off, with their extent
    std::vector<char> m_base;    // what the placed charges already take
    std::vector<uint32_t> m_mark;
    uint32_t m_stamp = 0;
    std::unordered_map<uint64_t, std::unique_ptr<Node>> m_nodes;
    std::vector<uint64_t> m_order;
    std::unordered_map<uint64_t, std::vector<std::pair<Cell, uint32_t>>> m_bridges;
    ReachField m_toGoal;
    std::vector<size_t> m_new;          // what the last Collect uncovered
    std::vector<size_t> m_carriers;     // Runeshapes with a reward that passes runes on
    std::vector<int> m_alonePick;       // per Runeshape: its best reward on its own
    std::vector<int> m_greedyPick;      // and the one greedy chains assume
    std::vector<float> m_carryHint;     // what that reward's carried runes are guessed to add
    float m_baseline = 0.f;             // what the placed charges' targets score with no chain
    std::vector<int> m_stepOf;          // Evaluate's: the step that takes each target (0 placed, -1 none)
    std::vector<int> m_pick;            // and each Runeshape's reward
    std::vector<size_t> m_relevant;
};

} // namespace detail

// The plan for the charges not yet placed.
inline Plan PlanCharges(const Grid& g, const PlanInput& in) { return detail::Search(g, in).Run(); }

} // namespace RadarExpedition
