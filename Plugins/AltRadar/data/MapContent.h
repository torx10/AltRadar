#pragma once

// What a map holds before you have walked to it: the encounters its stats name (Breach, Abyss, Ritual
// and so on) and where its Breaches stand, worked out from the terrain tiles. The idea, the stats, the
// AreaInstance offset and the tile rules are GameHelper2's (Plugins/Radar/MapContent.cs, commit 9e922bb;
// THIRD_PARTY.md). No game or host needed here: render/MapContentOverlay.h feeds it.

#include "data/BreachTiles.h"
#include "data/ExpeditionMemory.h"
#include "data/PathMatcher.h"
#include "data/QuestLog.h"
#include "data/RadarTypes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace RadarContent {

enum class Kind { Breach, Stronghold, Abyss, Ritual, Expedition, Essence, Spirit, Delirium, Incursion, Count };
inline constexpr size_t kKindCount = static_cast<size_t>(Kind::Count);
inline constexpr const char* kKindNames[kKindCount] = {"Breach", "Breach Stronghold", "Abyss", "Ritual", "Expedition",
                                                       "Essences", "Azmeri spirit", "Delirium", "Incursion"};

// The area stats that say so (Stats.dat Ids). A stat with `rulesOut` says the kind cannot be here.
struct ContentStat {
    std::string_view id;
    Kind kind;
    bool rulesOut = false;
    bool additional = false;  // the value is how many more there are
};
inline constexpr ContentStat kContentStats[] = {
    {"map_contains_breach", Kind::Breach},
    {"map_atlas_node_has_breach", Kind::Breach},
    {"map_contains_additional_breaches", Kind::Breach, false, true},
    {"map_brequel_force_established_encounter", Kind::Stronghold},
    {"map_spawn_abysses", Kind::Abyss},
    {"map_num_extra_abysses", Kind::Abyss},
    {"map_atlas_node_has_abyss", Kind::Abyss},
    {"map_area_contains_rituals", Kind::Ritual},
    {"map_atlas_node_has_ritual", Kind::Ritual},
    {"map_spawn_expedition2_encounter", Kind::Expedition},
    {"map_extra_monoliths", Kind::Essence},  // map_has_monoliths only allows them
    {"map_no_essences", Kind::Essence, true},
    {"map_spawn_extra_torment_spirits", Kind::Spirit},
    {"map_hidden_spawn_extra_torment_spirits", Kind::Spirit},
    {"map_disable_torment_spirits", Kind::Spirit, true},
    {"map_atlas_node_has_delirium", Kind::Delirium},
    {"map_atlas_node_has_incursion", Kind::Incursion},
};

using StatPairs = std::vector<std::pair<int32_t, int32_t>>;  // stat key (Stats.dat row + 1), value

// AreaInstance.AreaStats: a std::vector of stat key and value pairs (PoE2 1.0).
inline constexpr uint32_t kAreaStatsOffset = 0x148;

// Every stat of the area, hidden ones included; the host only gives the lines the game shows. Empty
// when the memory does not look like such a vector.
inline StatPairs ReadAreaStats(const RadarQuest::ReadFn& read, uintptr_t areaInstance) {
    uint64_t v[3] = {};  // first, last, end of storage
    if (!read || !areaInstance || !read(areaInstance + kAreaStatsOffset, v, sizeof(v))) return {};
    if (!RadarQuest::PlausiblePtr(v[0]) || v[1] <= v[0] || v[2] < v[1]) return {};
    const uint64_t bytes = v[1] - v[0];
    if (bytes % 8 != 0 || bytes / 8 > 4096) return {};
    std::vector<int32_t> raw(static_cast<size_t>(bytes / 4));
    if (!read(static_cast<uintptr_t>(v[0]), raw.data(), static_cast<size_t>(bytes))) return {};
    StatPairs out;
    out.reserve(raw.size() / 2);
    for (size_t i = 0; i + 1 < raw.size(); i += 2) out.emplace_back(raw[i], raw[i + 1]);
    return out;
}

struct Spot {
    float x = 0.f, y = 0.f;  // grid cells
};

inline constexpr int kTileCells = 23;

// Collects the tiles that matter of an area, then finds its Breaches.
class BreachTileFinder {
public:
    // One tile location as the host lists it: its path with the cell suffix, and a grid position on it.
    void Add(std::string_view path, float gx, float gy) {
        ++m_tiles;
        const std::string canon = RadarData::CanonicalTerrainPath(path);
        const Cell cell{static_cast<int>(std::floor(gx / kTileCells)), static_cast<int>(std::floor(gy / kTileCells))};
        m_sinterRift |= canon.rfind("metadata/terrain/maps/sinterrift/", 0) == 0;
        if (IsForcedBlank(canon)) {
            m_blocks.insert(cell);
            m_halls |= canon == "metadata/terrain/islands/tiles/hallsofthedead/halls_forced_blank";
        } else if (canon == "metadata/terrain/islands/tiles/hallsofthedead/halls_blank") {
            m_hallsBlank.insert(cell);
        } else if (canon == "metadata/terrain/blank") {
            m_blank.insert(cell);
        }
    }

    size_t Tiles() const { return m_tiles; }

    // The centres of the lone 3x3 blocks. Other features use forced blanks too, mostly in larger patches.
    std::vector<Spot> Find() const {
        std::vector<Cell> found;
        for (const Cell& c : m_blocks) {
            if (!Block(m_blocks, c) || Touches(c)) continue;
            // Halls of the Dead: the Breach's block has ordinary blank rows on two opposite sides.
            if (m_halls && !Flanked(c, 1, 0) && !Flanked(c, 0, 1)) continue;
            found.push_back(c);
        }
        // Sinter Rift: competing rooms adjoin a full 3x3 of plain blank tiles, the Breach's does not.
        if (m_sinterRift && found.size() > 1) {
            std::vector<Cell> lone;
            for (const Cell& c : found)
                if (!Block(m_blank, {c.first + 3, c.second}) && !Block(m_blank, {c.first - 3, c.second})
                    && !Block(m_blank, {c.first, c.second + 3}) && !Block(m_blank, {c.first, c.second - 3}))
                    lone.push_back(c);
            if (lone.size() == 1) found = lone;
        }
        std::vector<Spot> out;
        for (const Cell& c : found) out.push_back({(c.first + 0.5f) * kTileCells, (c.second + 0.5f) * kTileCells});
        return out;
    }

private:
    using Cell = std::pair<int, int>;
    using Cells = std::set<Cell>;

    static bool Line(const Cells& set, Cell mid, int ax, int ay) {
        for (int i = -1; i <= 1; ++i)
            if (!set.count({mid.first + i * ax, mid.second + i * ay})) return false;
        return true;
    }
    static bool Block(const Cells& set, Cell c) {
        for (int i = -1; i <= 1; ++i)
            if (!Line(set, {c.first, c.second + i}, 1, 0)) return false;
        return true;
    }
    // More forced blanks against a side: this 3x3 is part of a larger patch.
    bool Touches(Cell c) const {
        for (int i = -1; i <= 1; ++i)
            if (m_blocks.count({c.first + i, c.second - 2}) || m_blocks.count({c.first + i, c.second + 2})
                || m_blocks.count({c.first - 2, c.second + i}) || m_blocks.count({c.first + 2, c.second + i}))
                return true;
        return false;
    }
    // Rows of ordinary blank along (ax, ay) on both sides.
    bool Flanked(Cell c, int ax, int ay) const {
        return Line(m_hallsBlank, {c.first - 2 * ay, c.second - 2 * ax}, ax, ay)
               && Line(m_hallsBlank, {c.first + 2 * ay, c.second + 2 * ax}, ax, ay);
    }

    Cells m_blocks, m_hallsBlank, m_blank;
    bool m_halls = false, m_sinterRift = false;
    size_t m_tiles = 0;
};

// Where a Breach should be. `sure`: there are no more places than Breaches still to find.
struct Preview {
    Spot at;
    bool sure = false;
};

// What is known of the current area; kept across a trip out and back.
class MapContent {
public:
    // A place this close to a Breach seen is that Breach; a place the player stood this close to with no
    // Breach there is none. Grid cells; entities load well before this.
    static constexpr float kSamePlace = 35.f;
    static constexpr size_t kMostGuesses = 4;  // more places than this say nothing

    // `areaCounter` tells areas apart when the host gives no area hash (then nothing is kept).
    void Enter(const std::string& areaKey, uint64_t areaCounter) {
        if (m_entered && areaKey == m_area && (!areaKey.empty() || areaCounter == m_counter)) return;
        m_memory.Store(m_area, std::move(m_now));
        m_now = {};
        if (auto back = m_memory.Take(areaKey)) m_now = std::move(*back);
        m_area = areaKey;
        m_counter = areaCounter;
        m_entered = true;
    }

    void ObserveStat(std::string_view id, int32_t value) {
        if (value <= 0) return;
        for (const auto& s : kContentStats)
            if (s.id == id) Apply(s, value);
    }
    void ObserveStats(const StatPairs& stats) {
        static const auto keys = [] {
            std::array<int, std::size(kContentStats)> k{};
            for (size_t i = 0; i < k.size(); ++i) k[i] = RadarData::StatKeyOf(kContentStats[i].id);
            return k;
        }();
        for (const auto& [key, value] : stats) {
            if (value <= 0 || key == 0) continue;
            for (size_t i = 0; i < keys.size(); ++i)
                if (keys[i] == key) Apply(kContentStats[i], value);
        }
    }

    // An entity seen in the area, by its path.
    void ObserveEntity(std::string_view path, float gx, float gy) {
        const auto has = [&](std::string_view part) { return path.find(part) != std::string_view::npos; };
        if (has("Brequel/BrequelInitiator")) See(Kind::Breach, m_now.breaches, gx, gy);
        else if (has("Brequel/BrequelStabiliser")) See(Kind::Stronghold, m_now.strongholds, gx, gy);
        else if (has("Abyss/AbyssFinalNodeBase")) Set(Kind::Abyss);
        else if (has("RitualRuneInteractable")) Set(Kind::Ritual);
        else if (has("Expedition2/Expedition2Encounter")) Set(Kind::Expedition);
        else if (path == "Metadata/MiscellaneousObjects/Monolith") Set(Kind::Essence);
        else if (has("DeliriumInitiator")) Set(Kind::Delirium);
    }

    // Where the area's terrain says a Breach can stand.
    void SetPlaces(std::vector<Spot> places) {
        m_now.places = std::move(places);
        m_now.places.erase(std::remove_if(m_now.places.begin(), m_now.places.end(),
                                          [&](const Spot& p) { return NearAny(m_now.ruledOut, p); }),
                           m_now.places.end());
    }

    // After the area's entities were observed with the player here: a place reached with no Breach is none.
    // Twice in a row, in case the list was read just before the Breach came into it.
    void ObservePlayer(float gx, float gy) {
        for (size_t i = 0; i < m_now.places.size(); ++i) {
            const Spot p = m_now.places[i];
            if (std::hypot(p.x - gx, p.y - gy) > kSamePlace) continue;
            if (NearAny(m_now.breaches, p) || NearAny(m_now.strongholds, p)) return;
            if (++m_nearCount < 2) return;
            m_now.ruledOut.push_back(p);
            m_now.places.erase(m_now.places.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
        m_nearCount = 0;
    }

    bool Has(Kind k) const {
        if (k == Kind::Breach) return Breaches() > 0;
        if (k == Kind::Stronghold) return Strongholds() > 0;
        return m_now.has[static_cast<size_t>(k)] && (Seen(k) || !m_now.ruled[static_cast<size_t>(k)]);
    }
    // How many there are, as far as known: 1 for the kinds that are not counted.
    int CountOf(Kind k) const {
        return k == Kind::Breach ? Breaches() : k == Kind::Stronghold ? Strongholds() : Has(k) ? 1 : 0;
    }
    bool Any() const {
        for (size_t i = 0; i < kKindCount; ++i)
            if (Has(static_cast<Kind>(i))) return true;
        return false;
    }
    int BreachesSeen() const { return static_cast<int>(m_now.breaches.size()); }
    const std::vector<Spot>& Places() const { return m_now.places; }

    // The Breaches still to find. None in a Stronghold map: the Stronghold takes the Breach's place, and
    // it does not stand on such a block.
    std::vector<Preview> Previews() const {
        std::vector<Preview> out;
        const int missing = Breaches() - BreachesSeen();
        if (Strongholds() > 0 || missing <= 0) return out;
        for (const Spot& p : m_now.places)
            if (!NearAny(m_now.breaches, p)) out.push_back({p, false});
        if (out.size() <= static_cast<size_t>(missing))
            for (auto& p : out) p.sure = true;
        else if (out.size() > kMostGuesses)
            out.clear();
        return out;
    }

private:
    struct Area {
        std::array<bool, kKindCount> has{};    // a stat or an entity says so
        std::array<bool, kKindCount> seen{};   // an entity does
        std::array<bool, kKindCount> ruled{};  // a stat rules it out
        int additionalBreaches = 0;
        std::vector<Spot> breaches, strongholds;  // seen
        std::vector<Spot> places;                 // from the terrain
        std::vector<Spot> ruledOut;               // reached, nothing there
    };

    static bool NearAny(const std::vector<Spot>& spots, const Spot& p) {
        return std::any_of(spots.begin(), spots.end(),
                           [&](const Spot& s) { return std::hypot(s.x - p.x, s.y - p.y) <= kSamePlace; });
    }
    void Set(Kind k) {
        m_now.has[static_cast<size_t>(k)] = true;
        m_now.seen[static_cast<size_t>(k)] = true;
    }
    void See(Kind k, std::vector<Spot>& spots, float gx, float gy) {
        Set(k);
        if (!NearAny(spots, {gx, gy})) spots.push_back({gx, gy});
    }
    bool Seen(Kind k) const { return m_now.seen[static_cast<size_t>(k)]; }
    void Apply(const ContentStat& s, int32_t value) {
        const auto i = static_cast<size_t>(s.kind);
        if (s.rulesOut) m_now.ruled[i] = true;
        else if (!s.additional) m_now.has[i] = true;
        else if (value <= 20) m_now.additionalBreaches = std::max(m_now.additionalBreaches, static_cast<int>(value));
    }
    int Strongholds() const {
        return std::max(m_now.has[static_cast<size_t>(Kind::Stronghold)] ? 1 : 0, static_cast<int>(m_now.strongholds.size()));
    }
    // The base Breach (a Stronghold takes its place) and the additional ones, or those seen when more.
    int Breaches() const {
        const int base = m_now.has[static_cast<size_t>(Kind::Breach)] && Strongholds() == 0 ? 1 : 0;
        return std::max(base + m_now.additionalBreaches, BreachesSeen());
    }

    Area m_now;
    std::string m_area;
    uint64_t m_counter = 0;
    bool m_entered = false;
    int m_nearCount = 0;
    RadarExpedition::AreaMemory<Area> m_memory;
};

}  // namespace RadarContent
