#pragma once

// What a map's scenery gives away before you get there: the Conquerors' supply chests, from the props
// that stand around them, and Abyss pits, from the bones and rubble scattered in a ring around each. The
// models, the room patterns and the ring's measures are GameHelper2's (Plugins/Radar/SupplyRooms.cs,
// SupplyChestInvestigation.md and AbyssScatter.cs, commit 9e922bb; THIRD_PARTY.md). The matching is our
// own, light enough for the draw thread. No game or host needed.

#include "data/ExpeditionMemory.h"
#include "data/PathMatcher.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace RadarContent {

struct Spot {
    float x = 0.f, y = 0.f;  // grid cells
};

inline float Distance(const Spot& a, const Spot& b) { return std::hypot(a.x - b.x, a.y - b.y); }

// A prop of a supply room: its model, under Metadata/Terrain/Doodads/ and without ".ao", and where it
// stands from the chest, in cells.
struct SupplyProp {
    std::string_view model;
    int x, y;
};

// The rooms with no prop of the supplies' own (kSupplyModels): told by how their props stand.
inline const std::vector<std::vector<SupplyProp>> kSupplyRooms = {
    // Mud Burrow, Act1/1_3/Rooms/Unique/Landmark_02.arm
    {{"Leagues/Expedition/Encampment/ExpBox_01", -11, 6},
     {"Leagues/Expedition/Encampment/ExpBarrel_01", -10, 12},
     {"Islands/PirateBay/BrinerotProps/Crates07", -12, -6},
     {"Islands/PirateBay/BrinerotProps/Crates10", -29, -1},
     {"Islands/PirateBay/BrinerotProps/BarrelCrates01", -18, 8},
     {"Woods/Mudburrow/SmallPile", -27, -13},
     {"Woods/Mudburrow/LargePile", -13, -5},
     {"Woods/Mudburrow/MediumPile", -31, -3}},
    // act1_supplies_02.arm
    {{"Woods/Village/wreckedWagon07", 23, 0},
     {"Islands/KedgeBay/ScatteredCrates/ScatteredCrates04", 13, -1},
     {"Islands/KedgeBay/KedgeScatter67", 3, 17},
     {"Islands/KedgeBay/KedgeScatter60", 31, 16},
     {"Islands/KedgeBay/KedgeScatter53", 40, 3},
     {"Islands/KedgeBay/KedgeScatter50", 20, 18},
     {"Woods/Village/villagescatter_5", 10, -13}},
    // act1_supplies_03.arm
    {{"Woods/Village/Wagon01", 5, -24},
     {"Woods/Village/wreckedWagon01", 14, -11},
     {"Islands/KedgeBay/KedgeScatter60", 13, 4},
     {"Islands/KedgeBay/KedgeScatter67", 26, 0},
     {"Islands/KedgeBay/ScatteredCrates/ScatteredCrates03", -6, -14},
     {"Islands/KedgeBay/ScatteredCrates/ScatteredCrates04", 21, -24}},
    // act4_supplies_precursor_01.arm
    {{"Islands/Precursor/PrecursorMachines/PrecursorMachine_02", 1, 16},
     {"Islands/Precursor/PrecursorProps/PrecursorProp058", -15, 1},
     {"Islands/Precursor/PrecursorProps/PrecursorProp04", 20, 19},
     {"Islands/Precursor/PrecursorProps/PrecursorProp012", 6, 34},
     {"Islands/Precursor/PrecursorRubble/PrecurserRubble03", 11, 10},
     {"Islands/Precursor/PrecursorRubble/PrecurserRubble_cnr04", 2, 16},
     {"Islands/Precursor/PrecursorRubble/PrecurserRubble_cnr05", 13, 16}},
    // act5_supplies_gemling_01.arm
    {{"Oriath/Estates/DirtMossPiles/Moss07", 4, 7},
     {"Oriath/Temples/TemplesCourtyard/temples_planter16", 16, 17},
     {"Oriath/Estates/EstatesBrokenPottery/VaseShattered_08", 13, -9},
     {"Oriath/Temples/TemplesCourtyard/vase_planter01", -8, 11},
     {"Oriath/Slums/SlumsCrates/SlumsCrateSmallGroup02", -2, 19},
     {"Oriath/Slums/SlumsCrates/SlumsCrateBroken01", 23, -10},
     {"Oriath/Slums/SlumsCrates/SlumsCrateBroken02", 11, -11},
     {"Oriath/Slums/SlumsCrates/SlumsCrateBroken03", 28, -9}},
    // act6_supplies_beast_01.arm
    {{"Nightmare/Nexus/NexusTeeth/TeethGroupLarge02", 2, -6},
     {"Nightmare/Nexus/NexusTeeth/TeethGroupMid02", -2, -17},
     {"Nightmare/Nexus/NexusTeeth/TeethGroupSmall01", 5, 11},
     {"Nightmare/Nexus/NexusTeeth/TeethGroupSmall03", 11, 4},
     {"Nightmare/Nexus/NexusTeeth/Tooth04", 14, 7}},
    // canopy_supplies_01.arm
    {{"Woods/Canopy/Canopy_Vat01", 24, -7},
     {"Woods/Canopy/Canopy_Storage03", 20, -3},
     {"Woods/Canopy/Canopy_Storage02", 30, -5},
     {"Woods/Canopy/Canopy_Storage01", 22, 1},
     {"Woods/Canopy/Canopy_BranchBase_St_01", 23, -11},
     {"Woods/Canopy/Canopy_backback", 27, -15},
     {"Woods/Canopy/Canopy_Basket01", 19, -17},
     {"Woods/Canopy/Canopy_Bowl01", 21, -11},
     {"Woods/Canopy/Canopy_Bowl03", 20, -15},
     {"Woods/Canopy/Canopy_Bowl02", 17, -16},
     {"Woods/Canopy/Canopy_Mallets02", 28, -18},
     {"Woods/Canopy/CanopyDangler_02", 27, 2},
     {"Woods/Canopy/CanopyBundle_05", 24, -9},
     {"Woods/Canopy/Canopy_Mallets01", 7, -13},
     {"Woods/Canopy/Canopy_Mallets03", 42, -10},
     {"Woods/Canopy/Canopy_Toy02", 20, -18}},
    // canopy_supplies_02.arm
    {{"Woods/Canopy/Canopy_Vat01", -1, 9},
     {"Woods/Canopy/Canopy_Storage03", 15, 15},
     {"Woods/Canopy/Canopy_Storage02", 1, 18},
     {"Woods/Canopy/Canopy_Storage01", 9, 8},
     {"Woods/Canopy/Canopy_BranchBase_St_01", 6, 21},
     {"Woods/Canopy/Canopy_backback", 2, 25},
     {"Woods/Canopy/Canopy_Basket01", 10, 27},
     {"Woods/Canopy/Canopy_Bowl01", 8, 21},
     {"Woods/Canopy/Canopy_Bowl03", 9, 27},
     {"Woods/Canopy/Canopy_Bowl02", 9, 25},
     {"Woods/Canopy/Canopy_Mallets02", 1, 28},
     {"Woods/Canopy/CanopyBundle_04", 6, 19},
     {"Woods/Canopy/Canopy_Mallets01", 21, 23},
     {"Woods/Canopy/Canopy_Mallets03", -13, 20},
     {"Woods/Canopy/Canopy_Toy02", 2, 20}},
    // canopy_supplies_03.arm
    {{"Woods/Canopy/Canopy_Vat01", 20, 7},
     {"Woods/Canopy/Canopy_Storage03", 24, 3},
     {"Woods/Canopy/Canopy_Storage02", 14, 5},
     {"Woods/Canopy/Canopy_Storage01", 21, 0},
     {"Woods/Canopy/Canopy_BranchBase_St_01", 21, 11},
     {"Woods/Canopy/Canopy_backback", 27, -1},
     {"Woods/Canopy/Canopy_Basket01", 25, 17},
     {"Woods/Canopy/Canopy_Bowl01", 23, 11},
     {"Woods/Canopy/Canopy_Bowl03", 24, 15},
     {"Woods/Canopy/Canopy_Bowl02", 27, 16},
     {"Woods/Canopy/Canopy_Mallets02", 7, 11},
     {"Woods/Canopy/CanopyDangler_02", 9, 0},
     {"Woods/Canopy/Canopy_Mallets01", 37, 11},
     {"Woods/Canopy/Canopy_Mallets03", 10, 5},
     {"Woods/Canopy/Canopy_Toy02", 24, 18},
     {"Woods/Canopy/CanopyBundle_04", 40, 8},
     {"Woods/Canopy/CanopyFrame_01", 11, 20}},
    // cemetery_supplies_01.arm
    {{"Woods/Village/wheelbarrow02", 36, 11},
     {"Islands/KedgeBay/KedgeScatter67", 16, -8},
     {"Islands/KedgeBay/KedgeScatter60", 2, 20},
     {"Islands/KedgeBay/KedgeScatter53", 20, 19},
     {"Islands/KedgeBay/KedgeScatter50", 10, 1},
     {"Woods/Village/villagescatter_5", 32, 2},
     {"Woods/Village/Crates_03", 19, 6},
     {"Woods/Village/Crates_01", 2, 12}},
    // cemetery_supplies_02.arm
    {{"Woods/Graveyard/GraveyardEdgeStack_01", 26, 16},
     {"Woods/Village/wreckedWagon10", 29, -1},
     {"Islands/KedgeBay/ScatteredCrates/ScatteredCrates04", 45, -19},
     {"Islands/KedgeBay/KedgeScatter67", 9, -16},
     {"Islands/KedgeBay/KedgeScatter60", 30, -24},
     {"Islands/KedgeBay/KedgeScatter53", 36, -19},
     {"Islands/KedgeBay/KedgeScatter50", 6, 1},
     {"Woods/Village/villagescatter_5", 47, -3}},
    // cemetery_supplies_03.arm
    {{"Woods/Graveyard/GraveyardCorner_03", -11, 7},
     {"Woods/Village/Wagon01", 12, 16},
     {"Islands/KedgeBay/ScatteredCrates/ScatteredCrates04", -3, 19},
     {"Islands/KedgeBay/KedgeScatter67", -11, 14},
     {"Islands/KedgeBay/KedgeScatter60", 2, -1},
     {"Islands/KedgeBay/KedgeScatter53", -18, 2},
     {"Islands/KedgeBay/KedgeScatter50", -3, -8},
     {"Woods/Village/villagescatter_5", 19, 8}},
    // manor_supplies_01.arm
    {{"Islands/KedgeBay/KedgeScatter67", 24, 14},
     {"Islands/KedgeBay/KedgeScatter50", 13, 24},
     {"Woods/Village/Crates_01", 19, 4},
     {"Woods/Village/CeramicPot02", 17, 6},
     {"Islands/KedgeBay/KedgeScatter59", -1, 1},
     {"Woods/Courtyard/BarrelTwoWet", -4, 13},
     {"Woods/Courtyard/BarrelWet", 5, 18},
     {"Islands/KedgeBay/KedgeScatter53", 15, -1}},
    // manor_supplies_02.arm
    {{"Woods/Manor/ManorCarpet_02", 16, -8},
     {"Woods/Village/Crates_01", 19, -23},
     {"Woods/Courtyard/BarrelTwoWet", 18, 3},
     {"Woods/Courtyard/BarrelWet", 18, -10},
     {"Woods/Courtyard/RockBucket", 15, -16},
     {"Woods/Manor/gothiccommode_2", 5, -17}},
    // manor_supplies_03.arm
    {{"Woods/Village/wheelbarrow02", -1, 9},
     {"Islands/KedgeBay/KedgeScatter67", 16, 27},
     {"Islands/KedgeBay/KedgeScatter60", 20, -5},
     {"Islands/KedgeBay/KedgeScatter53", 16, 0},
     {"Islands/KedgeBay/KedgeScatter50", 19, 8},
     {"Woods/Village/villagescatter_5", 3, 18},
     {"Woods/Village/wheelbarrow04", 7, 27},
     {"Woods/Village/Crates_01", 25, 19}},
};

inline constexpr std::string_view kModelRoot = "metadata/terrain/doodads/";  // all lower case, as compared
inline constexpr std::string_view kSupplyModels = "leagues/conquerors/supplies/";
inline constexpr std::string_view kScatterModels = "leagues/abyssnew/scatter/";

// The entities the scenery is made of; anything else is never looked into.
inline bool IsDecorPath(std::string_view path) {
    path = path.substr(0, path.find('@'));
    return path == "Metadata/MiscellaneousObjects/Doodad" || path == "Metadata/MiscellaneousObjects/DoodadNoBlocking"
           || path == "Metadata/MiscellaneousObjects/Conquerors/Doodad_Conquerors";
}

// The model as compared here: lower case, without the root, ".ao" and a variant. Empty: not one we use.
inline std::string DecorModel(std::string_view model) {
    static const std::unordered_set<std::string> roomModels = [] {
        std::unordered_set<std::string> s;
        for (const auto& room : kSupplyRooms)
            for (const auto& p : room) s.insert(RadarData::NormalizePathLower(p.model));
        return s;
    }();
    std::string m = RadarData::NormalizePathLower(model.substr(0, model.find('@')));
    if (m.rfind(kModelRoot, 0) != 0 || m.size() < 3 || m.compare(m.size() - 3, 3, ".ao") != 0) return {};
    m = m.substr(kModelRoot.size(), m.size() - kModelRoot.size() - 3);
    if (m.rfind(kSupplyModels, 0) == 0 || roomModels.count(m)) return m;
    if (m.rfind(kScatterModels, 0) == 0) {
        const auto name = std::string_view(m).substr(kScatterModels.size());
        if (name == "decalscatter01") return m;
        if (name.size() == 9 && name.substr(0, 7) == "scatter" && name >= "scatter01" && name <= "scatter12") return m;
    }
    return {};
}

// The scenery seen in the current area, by entity id, added to by every scan.
class Decor {
public:
    static constexpr float kSameChest = 24.f;  // the farthest a supply prop stands from its chest is 20.6 cells

    void Clear() { *this = Decor{}; }

    // `model` as DecorModel gives it. True when it was not known yet.
    bool Add(uint32_t id, const std::string& model, float gx, float gy) {
        if (model.empty() || !m_seen.insert(id).second) return false;
        if (model.rfind(kScatterModels, 0) == 0) m_scatter.push_back({gx, gy});
        else if (model.rfind(kSupplyModels, 0) == 0) m_supplies.push_back({gx, gy});
        else {  // kept in order of x, for MatchRoom's search
            auto& spots = m_props[model];
            spots.insert(std::upper_bound(spots.begin(), spots.end(), gx, [](float x, const Spot& s) { return x < s.x; }), {gx, gy});
        }
        return true;
    }
    size_t Size() const { return m_seen.size(); }
    size_t ScatterCount() const { return m_scatter.size(); }

    // Where supply chests should be, within about 20 cells.
    std::vector<Spot> Supplies() const {
        std::vector<Spot> out;
        const auto add = [&](const Spot& s) {
            for (const auto& o : out)
                if (Distance(o, s) <= kSameChest) return;
            out.push_back(s);
        };
        for (const auto& room : kSupplyRooms) MatchRoom(room, add);
        for (const auto& s : m_supplies) add(s);
        return out;
    }

    // Where Abyss pits should be: a walkable spot with nothing within 33 cells and props 33 to 43 cells
    // away on at least three sides. Pits stand on half-tile crossings.
    std::vector<Spot> Pits(const std::function<bool(int, int)>& walkable) const {
        constexpr float kStep = 11.5f, kEmpty = 33.f, kRing = 43.f;
        constexpr int kReach = 4;
        std::vector<Spot> out;
        int w = 0, h = 0;
        for (const auto& p : m_scatter) {
            w = std::max(w, static_cast<int>(std::lround(p.x / kStep)) + kReach + 1);
            h = std::max(h, static_cast<int>(std::lround(p.y / kStep)) + kReach + 1);
        }
        if (w <= 0 || h <= 0 || w > 2000 || h > 2000) return out;
        // Per crossing: how many props are in its ring; -1 once one is inside the ring.
        std::vector<int> count(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
        for (const auto& p : m_scatter) {
            const int ox = static_cast<int>(std::lround(p.x / kStep)), oy = static_cast<int>(std::lround(p.y / kStep));
            for (int y = std::max(0, oy - kReach); y <= oy + kReach; ++y)
                for (int x = std::max(0, ox - kReach); x <= ox + kReach; ++x) {
                    const float dx = p.x - x * kStep, dy = p.y - y * kStep, d2 = dx * dx + dy * dy;
                    int& c = count[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
                    if (d2 < kEmpty * kEmpty) c = -1;
                    else if (d2 <= kRing * kRing && c >= 0) ++c;
                }
        }
        std::vector<std::pair<int, size_t>> best;  // most props first, then in map order
        for (size_t i = 0; i < count.size(); ++i)
            if (count[i] >= 4) best.emplace_back(-count[i], i);
        std::sort(best.begin(), best.end());
        for (const auto& [c, i] : best) {
            const Spot at{static_cast<float>(i % static_cast<size_t>(w)) * kStep, static_cast<float>(i / static_cast<size_t>(w)) * kStep};
            if (at.x <= 0.f || at.y <= 0.f || (walkable && !walkable(static_cast<int>(at.x), static_cast<int>(at.y)))) continue;
            if (std::any_of(out.begin(), out.end(), [&](const Spot& o) { return Distance(o, at) < kEmpty; })) continue;
            if (ThreeSided(at, kEmpty, kRing)) out.push_back(at);
        }
        return out;
    }

private:
    // Three props at least 45 degrees apart, so not a line of rubble along a crack nor a heap on one side.
    bool ThreeSided(const Spot& at, float inner, float outer) const {
        std::vector<Spot> dirs;
        for (const auto& p : m_scatter)
            if (const float d = Distance(p, at); d >= inner && d <= outer) dirs.push_back({(p.x - at.x) / d, (p.y - at.y) / d});
        const auto apart = [&](size_t a, size_t b) { return dirs[a].x * dirs[b].x + dirs[a].y * dirs[b].y <= 0.707107f; };
        for (size_t i = 0; i < dirs.size(); ++i)
            for (size_t j = 0; j < i; ++j) {
                if (!apart(i, j)) continue;
                for (size_t k = 0; k < j; ++k)
                    if (apart(i, k) && apart(j, k)) return true;
            }
        return false;
    }

    static constexpr float kOff = 2.f;  // how far a prop may be from its place in a room

    // One of the 8 ways a room can be turned or mirrored.
    static Spot Turned(const SupplyProp& p, int way) {
        const int x = (way & 1) ? p.y : p.x, y = (way & 1) ? p.x : p.y;
        return {static_cast<float>((way & 2) ? -x : x), static_cast<float>((way & 4) ? -y : y)};
    }

    // Every place all the room's props but one stand around as they should, each within 2 cells. At most one
    // can be missing, so of its two rarest one is there: only those are tried as the starting point.
    template <class Add>
    void MatchRoom(const std::vector<SupplyProp>& room, const Add& add) const {
        std::vector<std::pair<const SupplyProp*, const std::vector<Spot>*>> have;
        for (const auto& p : room)
            if (const auto it = m_props.find(RadarData::NormalizePathLower(p.model)); it != m_props.end()) have.emplace_back(&p, &it->second);
        if (have.size() + 1 < room.size()) return;
        std::sort(have.begin(), have.end(), [](const auto& a, const auto& b) { return a.second->size() < b.second->size(); });
        for (size_t first = 0; first < have.size() && first < 2; ++first)
            for (int way = 0; way < 8; ++way) {
                const Spot from = Turned(*have[first].first, way);
                for (const auto& s : *have[first].second) {
                    const Spot chest{s.x - from.x, s.y - from.y};
                    size_t missing = room.size() - have.size();
                    for (size_t i = 0; i < have.size() && missing <= 1; ++i) {
                        const Spot o = Turned(*have[i].first, way);
                        const Spot want{chest.x + o.x, chest.y + o.y};
                        const auto& spots = *have[i].second;
                        auto q = std::lower_bound(spots.begin(), spots.end(), want.x - kOff, [](const Spot& s, float x) { return s.x < x; });
                        while (q != spots.end() && q->x <= want.x + kOff && Distance(*q, want) > kOff) ++q;
                        missing += q == spots.end() || q->x > want.x + kOff;
                    }
                    if (missing <= 1) add(chest);
                }
            }
    }

    std::unordered_set<uint32_t> m_seen;
    std::vector<Spot> m_scatter, m_supplies;
    std::unordered_map<std::string, std::vector<Spot>> m_props;
};

// The real things the scenery points to, as they are met: chests (done once opened) or pits (done once closed).
class Met {
public:
    // Seen in this look at the area's entities; BeginLook starts one.
    void BeginLook() {
        for (auto& t : m_things) t.live = false;
    }
    void See(float gx, float gy, bool done) {
        for (auto& t : m_things)
            if (Distance(t.at, {gx, gy}) <= 2.f) {
                t.live = true;
                t.done |= done;
                return;
            }
        m_things.push_back({{gx, gy}, done, true});
    }
    // Reached with nothing there: a wrong guess, or something opened before the plugin was on. Twice in a
    // row, in case the list was read just before it came in.
    void ObservePlayer(const std::vector<Spot>& guesses, float reach, float gx, float gy) {
        for (const auto& g : guesses) {
            if (Distance(g, {gx, gy}) > kStoodAt || Near(g, reach) || Empty(g)) continue;
            if (++m_near < 2) return;
            m_empty.push_back(g);
            break;
        }
        m_near = 0;
    }
    // What is still to be visited and not in the entity list now: those met, where they stand, and the
    // guesses with nothing met within `reach`.
    std::vector<Spot> Expected(const std::vector<Spot>& guesses, float reach) const {
        std::vector<Spot> out;
        for (const auto& t : m_things)
            if (!t.done && !t.live) out.push_back(t.at);
        for (const auto& g : guesses)
            if (!Near(g, reach) && !Empty(g)) out.push_back(g);
        return out;
    }
    size_t Count() const { return m_things.size(); }
    size_t Done() const {
        return static_cast<size_t>(std::count_if(m_things.begin(), m_things.end(), [](const Thing& t) { return t.done; }));
    }
    size_t RuledOut() const { return m_empty.size(); }
    // The guesses still open: nothing met there, not reached yet.
    size_t Unmet(const std::vector<Spot>& guesses, float reach) const {
        return static_cast<size_t>(std::count_if(guesses.begin(), guesses.end(),
                                                 [&](const Spot& g) { return !Near(g, reach) && !Empty(g); }));
    }

private:
    static constexpr float kStoodAt = 20.f;
    struct Thing {
        Spot at;
        bool done = false, live = false;
    };
    bool Near(const Spot& s, float reach) const {
        return std::any_of(m_things.begin(), m_things.end(), [&](const Thing& t) { return Distance(t.at, s) <= reach; });
    }
    bool Empty(const Spot& s) const {
        return std::any_of(m_empty.begin(), m_empty.end(), [&](const Spot& e) { return Distance(e, s) <= 2.f; });
    }
    std::vector<Thing> m_things;
    std::vector<Spot> m_empty;
    int m_near = 0;
};

// The supply chests and Abyss pits of the current area; kept across a trip out and back.
class DecorFinds {
public:
    static constexpr float kSamePit = 23.f;

    struct Area {
        Decor decor;
        std::vector<Spot> supplies, pits;  // guessed from the scenery
        Met chests, nodes;
    };

    // True for a new area, whose scenery is to be read again. `areaCounter` tells areas apart when the
    // host gives no area hash (then nothing is kept).
    bool Enter(const std::string& areaKey, uint64_t areaCounter) {
        if (m_entered && areaKey == m_area && (!areaKey.empty() || areaCounter == m_counter)) return false;
        m_memory.Store(m_area, std::move(m_now));
        m_now = {};
        if (auto back = m_memory.Take(areaKey)) m_now = std::move(*back);
        m_area = areaKey;
        m_counter = areaCounter;
        return m_entered = true;
    }
    void Work(const std::function<bool(int, int)>& walkable) {
        m_now.supplies = m_now.decor.Supplies();
        m_now.pits = m_now.decor.Pits(walkable);
    }
    static bool IsSupplyChest(std::string_view path) { return path.find("Chests/Conquerors/SuppliesChestCampaign") != path.npos; }
    static bool IsPit(std::string_view path) { return path.find("Abyss/AbyssFinalNodeBase") != path.npos; }

    void ObservePlayer(float gx, float gy) {
        m_now.chests.ObservePlayer(m_now.supplies, Decor::kSameChest, gx, gy);
        m_now.nodes.ObservePlayer(m_now.pits, kSamePit, gx, gy);
    }
    std::vector<Spot> ExpectedChests() const { return m_now.chests.Expected(m_now.supplies, Decor::kSameChest); }
    std::vector<Spot> ExpectedPits() const { return m_now.nodes.Expected(m_now.pits, kSamePit); }

    // The Abyss line of the Map content window: "Abyss: 1 of 3 pits closed", and " (2 more?)" for the pits
    // only guessed. Empty while no pit has been met or guessed.
    std::string PitLine(bool guesses) const {
        const size_t met = m_now.nodes.Count(), more = guesses ? m_now.nodes.Unmet(m_now.pits, kSamePit) : 0;
        if (met + more == 0) return {};
        if (met == 0) return "Abyss: " + std::to_string(more) + (more == 1 ? " pit?" : " pits?");
        std::string line = "Abyss: " + std::to_string(m_now.nodes.Done()) + " of " + std::to_string(met)
                           + (met == 1 ? " pit closed" : " pits closed");
        if (more > 0) line += " (" + std::to_string(more) + " more?)";
        return line;
    }

    Area& Now() { return m_now; }
    const Area& Now() const { return m_now; }

private:
    Area m_now;
    std::string m_area;
    uint64_t m_counter = 0;
    bool m_entered = false;
    RadarExpedition::AreaMemory<Area> m_memory;
};

}  // namespace RadarContent
