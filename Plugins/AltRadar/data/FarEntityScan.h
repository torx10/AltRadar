#pragma once

// Far entities (RadarConfig::FarEntityScan, off by default): the game's own SleepingEntities map,
// read from memory a slice at a time. POE2Fixer's sleeping scan hands every decoration's strings to
// the plugin each refresh (0.6.8 tripped the 50 ms watchdog); here a decoration costs one node
// read, the walk stops at a time limit each frame and resumes on the next, and only chests,
// shrines, rare or unique monsters, the area's entity landmarks (RadarConfig::FarEntityScan), Azmeri
// wisp deposits (RadarConfig::ScanFarWisps) and the campaign step's target are kept.
// Offsets: the AreaInstance entity maps and std::map node layout agree between Gordin/GameHelper2
// (ce40c41, no licence: THIRD_PARTY.md) and imkk000/poe2-offsets; the entity, component lookup and
// component fields are imkk000's, the same values GameHelper2 uses. A patch can move them, so
// every read goes through the host's guarded Memory.Read, every pointer and size is checked, and a
// pass that finds something off stops with a reason (shown in Diagnostics) instead of guessing.
// Nothing is written, and nothing read is followed without a check: a wrong offset or a map
// changing mid-walk costs wrong or missing markers, never a read outside the fixed buffers here.

#include "MapDecor.h"
#include "PathMatcher.h"
#include "QuestLog.h"
#include "RadarTypes.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace RadarFar {

using ReadFn = RadarQuest::ReadFn;

struct Offsets {
    uint32_t sleepingMap = 0x760;     // AreaInstance: AwakeEntities 0x750, SleepingEntities 0x760 (std::map); the map walked
    static constexpr uint32_t kAwakeMap = 0x750;
    uint32_t nodeIsNil = 0x19;        // std::map node: left 0, parent 8, right 0x10, colour 0x18
    uint32_t nodeId = 0x20;
    uint32_t nodeEntity = 0x28;
    uint32_t entityDetails = 0x08;    // entity: vtable, details, component pointers (begin, end)
    uint32_t entityComponents = 0x10;
    uint32_t detailsPath = 0x08;      // std::wstring
    uint32_t detailsLookup = 0x28;
    uint32_t lookupEntries = 0x28;    // vector of {char* name, u32 index}, 0x10 each
    uint32_t renderWorld = 0x138;     // float x, y, z
    uint32_t renderTerrainZ = 0x1B0;
    uint32_t chestOpened = 0x168;
    uint32_t ompRarity = 0x144;       // ObjectMagicProperties: 0 normal .. 3 unique
    uint32_t animatedModel = 0x440;   // Animated: the model object, -> its file record, whose name is a std::wstring
    uint32_t modelRecord = 0x18;
    uint32_t recordName = 0x08;
    bool operator==(const Offsets&) const = default;
};

inline constexpr uint32_t kDecorationId = 0x40000000;  // ids from here on are decorations
inline constexpr size_t kMaxNodes = 500000;              // GameHelper2's limit for this map
inline constexpr size_t kMaxKept = 2000;
inline constexpr size_t kMaxDecor = 20000;

enum class Kind { Chest, Shrine, Monster, Landmark, Wisp };

// What a pass keeps: the far chests, shrines, rares and landmarks, the wisp deposits, and entities
// whose path matches `targets` ('|'-separated RadarData::MatchesRuleTerm globs: the campaign
// step's NPC, boss or chest, whatever its kind and rarity).
struct Kinds {
    bool others = true;
    bool wisps = true;
    std::string targets;
    // The scenery supply chests and Abyss pits are told by (data/MapDecor.h), and nothing else: Decor()
    // has it, Results() stays empty. Each piece is read once an area.
    bool decor = false;
    bool operator==(const Kinds&) const = default;
    bool Any() const { return others || wisps || decor || !targets.empty(); }
};

struct DecorPiece {
    uint32_t id = 0;
    std::string model;  // as RadarContent::DecorModel gives it
    float worldX = 0.f, worldY = 0.f;
};

// Whether an entity path matches any of the '|'-separated MatchesRuleTerm globs. The path's
// variant suffix ("...Boss@45") and the trailing '_' that tell MonsterVarieties rows apart
// ("...Boss_") are dropped first, so "*Metadata/.../MudBurrowerHeadBoss" names that monster alone
// and not MudBurrowerHeadBossMinion1.
inline bool MatchesAnyTerm(std::string_view path, std::string_view globs) {
    path = path.substr(0, path.find('@'));
    while (!path.empty() && path.back() == '_') path.remove_suffix(1);
    while (!globs.empty()) {
        const size_t bar = globs.find('|');
        const auto term = globs.substr(0, bar);
        if (!term.empty() && RadarData::MatchesRuleTerm(path, term)) return true;
        globs = bar == std::string_view::npos ? std::string_view{} : globs.substr(bar + 1);
    }
    return false;
}

struct FarEntity {
    uint32_t id = 0;
    uintptr_t address = 0;
    std::wstring path;
    Kind kind = Kind::Chest;
    int rarity = 0;
    float worldX = 0.f, worldY = 0.f, worldZ = 0.f, terrainZ = 0.f;
    uintptr_t chestComponent = 0;
    uintptr_t minimapComponent = 0;
    uintptr_t animatedComponent = 0;  // a wisp's kind and size, an Expedition marker's type: in its model
    uintptr_t ompComponent = 0;       // ObjectMagicProperties: an Expedition remnant's mods
    uintptr_t renderComponent = 0;    // its position, for re-reading it each frame (SpiritTracker)
};

struct PassStats {
    size_t nodes = 0, decorations = 0, entities = 0;   // map nodes, decorations among them, others read
    size_t chests = 0, shrines = 0, monsters = 0, landmarks = 0, wisps = 0;
    size_t targets = 0;   // of those, the campaign step's
    size_t doodads = 0, models = 0, decor = 0;  // scenery looked into, with a readable model, and of use
    size_t reads = 0;
    double ms = 0.0;      // time spent walking, summed over the frames it took
    int frames = 0;
    std::string ended;    // "done", or why the pass stopped early
    bool complete = false;
};

inline bool PlausiblePtr(uint64_t p) { return RadarQuest::PlausiblePtr(p); }

inline bool IsStrongbox(std::string_view path) {
    return RadarData::NormalizePathLower(path).find("strongbox") != std::string::npos;
}

// Normal-rarity chests worth walking to: strongboxes and the Conquerors of Wraeclast supplies and
// spoils (PoE2 1.0 Chests, Metadata/Chests/Conquerors/).
inline bool IsWorthyPlainChest(std::string_view path) {
    return IsStrongbox(path) || path.rfind("Metadata/Chests/Conquerors/", 0) == 0;
}

// Azmeri wisp deposits (AzmeriResourceBase and its kinds; the stock wisp rules match the same).
inline bool IsWispDeposit(std::string_view path) {
    return path.rfind("Metadata/MiscellaneousObjects/Azmeri/AzmeriResource", 0) == 0;
}

// Wisp deposits harvested this area. A harvested deposit leaves the live list while you stand
// next to it; one that only fell asleep left it at the edge of the network bubble. The far list
// can still hold a harvested one, so it is not drawn again (the Wisps plugin, THIRD_PARTY.md,
// counts harvests the same way).
class SpentWisps {
public:
    struct Live {
        uint32_t id;
        float gridX, gridY;
    };
    static constexpr float kNear = 60.f;  // grid units; well inside the bubble

    void Observe(uint64_t areaCounter, const std::vector<Live>& live, float playerX, float playerY) {
        if (areaCounter != m_area) {
            m_area = areaCounter;
            m_seen.clear();
            m_spent.clear();
        }
        std::unordered_map<uint32_t, std::pair<float, float>> now;
        for (const auto& w : live) now[w.id] = {w.gridX, w.gridY};
        for (const auto& [id, at] : m_seen) {
            const float dx = at.first - playerX, dy = at.second - playerY;
            if (!now.count(id) && dx * dx + dy * dy <= kNear * kNear) m_spent.insert(id);
        }
        m_seen = std::move(now);
    }
    bool Spent(uint32_t id) const { return m_spent.count(id) != 0; }
    size_t Count() const { return m_spent.size(); }

private:
    uint64_t m_area = UINT64_MAX;
    std::unordered_map<uint32_t, std::pair<float, float>> m_seen;  // live last time, where
    std::unordered_set<uint32_t> m_spent;
};

// Chests, and quest objects that open like one, seen opened in the live list this area: the far
// list may hold them from a pass made before they were opened, and must not bring them back.
class OpenedChests {
public:
    void Observe(uint64_t areaCounter, const std::vector<uint32_t>& opened) {
        if (areaCounter != m_area) {
            m_area = areaCounter;
            m_ids.clear();
        }
        m_ids.insert(opened.begin(), opened.end());
    }
    bool Opened(uint32_t id) const { return m_ids.count(id) != 0; }

private:
    uint64_t m_area = UINT64_MAX;
    std::unordered_set<uint32_t> m_ids;
};

// The AreaInstance address, along the quest log's chain (its offsets once it has found them).
inline uintptr_t AreaInstanceAddress(const ReadFn& read, uintptr_t root, const RadarQuest::ChainOffsets& o) {
    if (!root) return 0;
    uint64_t cur = root;
    for (int i = 0; i < o.rootDerefs; ++i)
        if (!read(static_cast<uintptr_t>(cur), &cur, sizeof(cur)) || !PlausiblePtr(cur)) return 0;
    for (const uint32_t step : {o.inGameState, o.areaInstance})
        if (!read(static_cast<uintptr_t>(cur) + step, &cur, sizeof(cur)) || !PlausiblePtr(cur)) return 0;
    return static_cast<uintptr_t>(cur);
}

// An MSVC std::wstring's 0x20 bytes: 8 characters or more live behind a pointer, fewer inline.
inline std::wstring DecodeWideString(const ReadFn& read, const uint8_t* s) {
    uint64_t size = 0, capacity = 0;
    std::memcpy(&size, s + 0x10, sizeof(size));
    std::memcpy(&capacity, s + 0x18, sizeof(capacity));
    if (size == 0 || size > 300 || capacity < size) return {};
    std::wstring out(static_cast<size_t>(size), L'\0');
    std::vector<uint16_t> units(static_cast<size_t>(size));
    if (capacity < 8) {
        std::memcpy(units.data(), s, static_cast<size_t>(size) * 2);
    } else {
        uint64_t p = 0;
        std::memcpy(&p, s, sizeof(p));
        if (!PlausiblePtr(p) || !read(static_cast<uintptr_t>(p), units.data(), units.size() * 2)) return {};
    }
    for (size_t i = 0; i < units.size(); ++i) {
        if (units[i] < 0x20 || units[i] > 0x7E) return {};  // metadata paths are ASCII
        out[i] = static_cast<wchar_t>(units[i]);
    }
    return out;
}
inline std::string ReadWideString(const ReadFn& read, uintptr_t at) {
    uint8_t s[0x20] = {};
    return read(at, s, sizeof(s)) ? RadarData::NarrowPath(DecodeWideString(read, s)) : std::string{};
}

class FarEntityScanner {
public:
    using Clock = std::chrono::steady_clock;
    using OutOfTime = std::function<bool()>;

    // The default walks the sleeping map; Offsets with sleepingMap = Offsets::kAwakeMap walks the awake
    // one (SpiritTracker), and a shorter rescan suits entities that come and go.
    explicit FarEntityScanner(Offsets o = {}, Clock::duration rescan = std::chrono::seconds(10)) : m_off(o), m_rescan(rescan) {}

    // Starts a pass over the area's sleeping map; false (with the reason in Last()) when the map
    // does not look like one.
    bool Begin(const ReadFn& read, uintptr_t areaInstance, std::vector<RadarData::CompiledPattern> landmarks) {
        m_pass = Pass{};
        m_pass.landmarks = std::move(landmarks);
        m_pass.kinds = m_kinds;
        m_pass.wantIcons = false;
        for (const auto& p : m_pass.landmarks) m_pass.wantIcons |= !p.minimapIcon.empty();
        m_active = false;
        if (areaInstance != m_cacheArea) {  // lookups and names can be freed with the area they came with
            m_archetypes.clear();
            m_names.clear();
            m_models.clear();
            m_decorKnown.clear();
            m_cacheArea = areaInstance;
        }
        uint64_t map[2] = {0, 0};  // head (the sentinel node), size
        if (!areaInstance || !Read(read, areaInstance + m_off.sleepingMap, map, sizeof(map)))
            return Fail("no AreaInstance, or its sleeping map is unreadable");
        if (!PlausiblePtr(map[0]) || map[1] > kMaxNodes) return Fail("sleeping map head or size not plausible");
        uint8_t head[0x20] = {};
        if (!Read(read, static_cast<uintptr_t>(map[0]), head, sizeof(head)) || head[m_off.nodeIsNil] != 1)
            return Fail("sleeping map head is not a std::map sentinel");
        m_pass.sentinel = static_cast<uintptr_t>(map[0]);
        m_pass.size = static_cast<size_t>(map[1]);
        uint64_t root = 0;
        std::memcpy(&root, head + 8, sizeof(root));
        if (root != m_pass.sentinel && PlausiblePtr(root)) m_pass.stack.push_back(static_cast<uintptr_t>(root));
        m_active = true;
        return true;
    }

    // Walks until outOfTime() (checked after every node) or the end; true when the pass finished
    // this call, its entities then in Results().
    bool Step(const ReadFn& read, const OutOfTime& outOfTime) {
        if (!m_active) return false;
        const auto start = Clock::now();
        ++m_pass.stats.frames;
        bool finished = false;
        while (!m_pass.stack.empty()) {
            const uintptr_t node = m_pass.stack.back();
            m_pass.stack.pop_back();
            if (!m_pass.visited.insert(node).second) continue;
            // A map changing under the walk can send it in circles or off into freed nodes.
            if (m_pass.visited.size() > m_pass.size * 2 + 64) {
                finished = Stop("the map changed during the walk (more nodes than it holds)");
                break;
            }
            VisitNode(read, node);
            if (outOfTime && outOfTime()) break;
        }
        m_pass.stats.ms += std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        if (!finished && m_pass.stack.empty()) finished = Stop("done", true);
        return finished;
    }

    enum class TickResult { Idle, Finished, Failed };
    static constexpr auto kFirstPass = std::chrono::seconds(2);  // let the area finish loading
    static constexpr auto kRescan = std::chrono::seconds(10);
    static constexpr auto kRetry = std::chrono::seconds(5);

    // Once a frame: a pass soon after entering an area, then one every kRescan, each walked for at
    // most `budget` a frame.
    TickResult Tick(const ReadFn& read, uint64_t areaCounter, const std::function<uintptr_t()>& areaInstance,
                    const std::function<std::vector<RadarData::CompiledPattern>()>& landmarks, Clock::time_point now,
                    Clock::duration budget) {
        if (areaCounter != m_areaCounter) {
            Reset();
            m_areaCounter = areaCounter;
            m_nextPass = now + kFirstPass;
            m_passes = 0;
        }
        if (!m_active) {
            if (now < m_nextPass) return TickResult::Idle;
            if (!Begin(read, areaInstance(), landmarks())) {
                m_nextPass = now + kRetry;
                return TickResult::Failed;
            }
        }
        const auto deadline = now + budget;
        if (!Step(read, [&] { return Clock::now() >= deadline; })) return TickResult::Idle;
        m_nextPass = Clock::now() + m_rescan;
        ++m_passes;
        return TickResult::Finished;
    }

    uint64_t AreaCounter() const { return m_areaCounter; }
    int PassesInArea() const { return m_passes; }

    void Reset() {
        m_active = false;
        m_pass = Pass{};
        m_results.clear();
        m_decor.clear();
        m_decorKnown.clear();
        m_last = PassStats{};
    }

    bool Active() const { return m_active; }
    const std::vector<FarEntity>& Results() const { return m_results; }
    const std::vector<DecorPiece>& Decor() const { return m_decor; }  // of the last pass: only what it was the first to read
    const PassStats& Last() const { return m_last; }      // the last finished (or failed) pass
    const PassStats& Current() const { return m_pass.stats; }
    // A change of kinds starts a new pass at once.
    void SetKinds(Kinds k) {
        if (k == m_kinds) return;
        m_kinds = k;
        Reset();
        m_nextPass = {};
    }
    Kinds GetKinds() const { return m_kinds; }

    // Offsets found again after a game patch (data/OffsetRepair.h): a new pass at once. The entity's own
    // header and its details are read into buffers sized for the published offsets, so those never change.
    void SetOffsets(const Offsets& o) {
        if (o == m_off) return;
        m_off = o;
        m_cacheArea = 0;
        Reset();
        m_nextPass = {};
    }
    const Offsets& GetOffsets() const { return m_off; }

private:
    struct Archetype {  // component indices, shared by every entity with the same lookup
        int render = -1, chest = -1, omp = -1, minimap = -1, animated = -1;
        bool ok = false;
    };
    struct Pass {
        uintptr_t sentinel = 0;
        size_t size = 0;
        std::vector<uintptr_t> stack;
        std::unordered_set<uintptr_t> visited;
        std::vector<FarEntity> kept;
        std::vector<DecorPiece> decor;
        std::unordered_map<uint64_t, const Archetype*> decorDetails;  // entity details -> null: not scenery we use
        std::vector<RadarData::CompiledPattern> landmarks;
        bool wantIcons = false;
        Kinds kinds;
        PassStats stats;
    };

    bool Read(const ReadFn& read, uintptr_t addr, void* out, size_t n) {
        ++m_pass.stats.reads;
        return read(addr, out, n);
    }
    uint64_t ReadPtr(const ReadFn& read, uintptr_t addr) {
        uint64_t v = 0;
        return Read(read, addr, &v, sizeof(v)) && PlausiblePtr(v) ? v : 0;
    }

    bool Fail(std::string why) {
        m_pass.stats.ended = std::move(why);
        m_last = m_pass.stats;
        m_active = false;
        return false;
    }
    bool Stop(std::string why, bool complete = false) {
        m_pass.stats.ended = std::move(why);
        m_pass.stats.complete = complete;
        m_results = std::move(m_pass.kept);
        m_decor = std::move(m_pass.decor);
        m_last = m_pass.stats;
        m_active = false;
        return true;
    }

    void VisitNode(const ReadFn& read, uintptr_t node) {
        uint8_t n[0x30] = {};
        if (!Read(read, node, n, sizeof(n)) || n[m_off.nodeIsNil]) return;
        ++m_pass.stats.nodes;
        for (const size_t at : {size_t{0}, size_t{0x10}}) {  // left, right
            uint64_t child = 0;
            std::memcpy(&child, n + at, sizeof(child));
            if (child != m_pass.sentinel && PlausiblePtr(child)) m_pass.stack.push_back(static_cast<uintptr_t>(child));
        }
        uint32_t id = 0;
        uint64_t entity = 0;
        std::memcpy(&id, n + m_off.nodeId, sizeof(id));
        std::memcpy(&entity, n + m_off.nodeEntity, sizeof(entity));
        if (id >= kDecorationId) ++m_pass.stats.decorations;
        if (m_pass.kinds.decor) {
            if (PlausiblePtr(entity) && m_decorKnown.size() < kMaxNodes && !m_decorKnown.count(id)
                && VisitDecor(read, id, static_cast<uintptr_t>(entity)))
                m_decorKnown.insert(id);
            return;
        }
        if (id >= kDecorationId) return;
        if (!PlausiblePtr(entity) || m_pass.kept.size() >= kMaxKept) return;
        ++m_pass.stats.entities;
        VisitEntity(read, id, static_cast<uintptr_t>(entity));
    }

    // One piece of scenery. False when something could not be read, to try again on the next pass. Most
    // entities share their details (path and components) and their model with others: those are read once.
    bool VisitDecor(const ReadFn& read, uint32_t id, uintptr_t entity) {
        uint64_t head[4] = {};
        if (!Read(read, entity, head, sizeof(head))) return false;
        const uint64_t details = head[m_off.entityDetails / 8];
        const uint64_t compBegin = head[m_off.entityComponents / 8], compEnd = head[m_off.entityComponents / 8 + 1];
        if (!PlausiblePtr(details) || !PlausiblePtr(compBegin) || compEnd <= compBegin || compEnd - compBegin > 64 * 8)
            return false;
        auto known = m_pass.decorDetails.find(details);
        if (known == m_pass.decorDetails.end()) {
            uint8_t d[0x30] = {};
            if (!Read(read, static_cast<uintptr_t>(details), d, sizeof(d))) return false;
            const std::wstring path = ReadPath(read, d + m_off.detailsPath);
            if (path.empty()) return false;
            const Archetype* a = nullptr;
            if (RadarContent::IsDecorPath(RadarData::NarrowPath(path))) {
                uint64_t lookup = 0;
                std::memcpy(&lookup, d + m_off.detailsLookup, sizeof(lookup));
                a = &ArchetypeOf(read, lookup);
                if (!a->ok) return false;
            }
            known = m_pass.decorDetails.emplace(details, a).first;
        }
        const Archetype* a = known->second;
        if (!a || a->render < 0 || a->animated < 0) return true;
        ++m_pass.stats.doodads;
        const auto component = [&](int index) -> uintptr_t {
            if (static_cast<uint64_t>(index) >= (compEnd - compBegin) / 8) return 0;
            return static_cast<uintptr_t>(ReadPtr(read, static_cast<uintptr_t>(compBegin) + static_cast<uintptr_t>(index) * 8));
        };
        const uintptr_t animated = component(a->animated);
        const uint64_t object = animated ? ReadPtr(read, animated + m_off.animatedModel) : 0;
        const uint64_t record = object ? ReadPtr(read, static_cast<uintptr_t>(object) + m_off.modelRecord) : 0;
        if (!record) return false;
        auto model = m_models.find(record);
        if (model == m_models.end()) {
            uint8_t s[0x20] = {};
            if (!Read(read, static_cast<uintptr_t>(record) + m_off.recordName, s, sizeof(s))) return false;
            const std::wstring name = ReadPath(read, s);
            if (name.empty()) return false;
            model = m_models.emplace(record, RadarContent::DecorModel(RadarData::NarrowPath(name))).first;
        }
        ++m_pass.stats.models;
        if (model->second.empty() || m_pass.decor.size() >= kMaxDecor) return true;
        const uintptr_t render = component(a->render);
        float world[2] = {};
        if (!render || !Read(read, render + m_off.renderWorld, world, sizeof(world))) return false;
        for (const float v : world)
            if (!std::isfinite(v) || v <= 0.f || v > 1e6f) return false;
        ++m_pass.stats.decor;
        m_pass.decor.push_back({id, model->second, world[0], world[1]});
        return true;
    }

    void VisitEntity(const ReadFn& read, uint32_t id, uintptr_t entity) {
        uint64_t head[4] = {};  // vtable, details, components begin, end
        if (!Read(read, entity, head, sizeof(head))) return;
        const uint64_t details = head[m_off.entityDetails / 8];
        const uint64_t compBegin = head[m_off.entityComponents / 8], compEnd = head[m_off.entityComponents / 8 + 1];
        if (!PlausiblePtr(details) || !PlausiblePtr(compBegin) || compEnd <= compBegin || compEnd - compBegin > 64 * 8)
            return;
        uint8_t d[0x30] = {};  // std::wstring path (buffer or pointer, size, capacity), then the lookup
        if (!Read(read, static_cast<uintptr_t>(details), d, sizeof(d))) return;
        const std::wstring path = ReadPath(read, d + m_off.detailsPath);
        if (path.empty()) return;
        const std::string narrow = RadarData::NarrowPath(path);

        Kind kind = Kind::Landmark;
        bool keep = false;
        const bool others = m_pass.kinds.others;
        const bool target = MatchesAnyTerm(narrow, m_pass.kinds.targets);
        if (narrow.rfind("Metadata/Chests/", 0) == 0) kind = Kind::Chest, keep = others;
        else if (narrow.rfind("Metadata/Monsters/", 0) == 0) kind = Kind::Monster, keep = others;
        else if (narrow.rfind("Metadata/Shrines/", 0) == 0) kind = Kind::Shrine, keep = others;
        else if (IsWispDeposit(narrow)) kind = Kind::Wisp, keep = m_pass.kinds.wisps;
        else if (others && !m_pass.landmarks.empty()) {
            const auto cand = RadarData::CompileCandidate(narrow);
            for (const auto& p : m_pass.landmarks) keep |= p.minimapIcon.empty() && RadarData::MatchPattern(p, cand);
        }
        keep |= target;
        if (!keep && (kind != Kind::Landmark || !others || !m_pass.wantIcons)) return;

        uint64_t lookup = 0;
        std::memcpy(&lookup, d + m_off.detailsLookup, sizeof(lookup));
        const Archetype& a = ArchetypeOf(read, lookup);
        if (!a.ok || a.render < 0) return;
        const size_t comps = static_cast<size_t>((compEnd - compBegin) / 8);
        auto component = [&](int index) -> uintptr_t {
            if (index < 0 || static_cast<size_t>(index) >= comps) return 0;
            return static_cast<uintptr_t>(ReadPtr(read, static_cast<uintptr_t>(compBegin) + static_cast<uintptr_t>(index) * 8));
        };

        FarEntity f;
        if (!keep) {  // only a minimap: landmark can still want it
            if (a.minimap < 0) return;
            f.minimapComponent = component(a.minimap);
            const std::string icon = IconId(read, f.minimapComponent);
            for (const auto& p : m_pass.landmarks) keep |= RadarData::MatchMinimapIcon(p, icon);
            if (!keep) return;
        }
        f.id = id;
        f.address = entity;
        f.path = path;
        f.kind = kind;
        auto rarityOf = [&]() -> int {
            const uintptr_t omp = a.omp >= 0 ? component(a.omp) : 0;
            int32_t rarity = 0;
            return omp && Read(read, omp + m_off.ompRarity, &rarity, sizeof(rarity)) && rarity >= 0 && rarity <= 3 ? rarity : 0;
        };
        // Whatever opens like a chest is done with once opened: chests, and quest objects such as
        // the Red Vale's Obelisks of Rust (QuestChestBase), whose path is not under Metadata/Chests.
        if (a.chest >= 0) {
            f.chestComponent = component(a.chest);
            uint8_t opened = 0;
            if (f.chestComponent && Read(read, f.chestComponent + m_off.chestOpened, &opened, 1) && opened) return;
        }
        if (kind == Kind::Chest) {
            // Plain barrels and urns would cover the map: magic or better chests, strongboxes and the
            // Conquerors' supplies and spoils only.
            f.rarity = rarityOf();
            if (f.rarity < 1 && !IsWorthyPlainChest(narrow) && !target) return;
        } else if (kind == Kind::Monster) {
            f.rarity = rarityOf();
            if (f.rarity < 2 && !target) return;
        }
        if (a.minimap >= 0 && !f.minimapComponent) f.minimapComponent = component(a.minimap);
        // A wisp's kind and size, an Expedition marker's type: both are in the model.
        if ((kind == Kind::Wisp || kind == Kind::Landmark) && a.animated >= 0) f.animatedComponent = component(a.animated);
        if (kind == Kind::Landmark && a.omp >= 0) f.ompComponent = component(a.omp);
        const uintptr_t render = component(a.render);
        float world[3] = {};
        float tz = 0.f;
        if (!render || !Read(read, render + m_off.renderWorld, world, sizeof(world))
            || !Read(read, render + m_off.renderTerrainZ, &tz, sizeof(tz)))
            return;
        for (const float v : {world[0], world[1]})
            if (!std::isfinite(v) || v < 0.f || v > 1e6f) return;
        f.worldX = world[0];
        f.worldY = world[1];
        f.worldZ = std::isfinite(world[2]) ? world[2] : 0.f;
        f.terrainZ = std::isfinite(tz) ? tz : 0.f;
        f.renderComponent = render;
        switch (kind) {
            case Kind::Chest: ++m_pass.stats.chests; break;
            case Kind::Shrine: ++m_pass.stats.shrines; break;
            case Kind::Monster: ++m_pass.stats.monsters; break;
            case Kind::Landmark: ++m_pass.stats.landmarks; break;
            case Kind::Wisp: ++m_pass.stats.wisps; break;
        }
        if (target) ++m_pass.stats.targets;
        m_pass.kept.push_back(std::move(f));
    }

    std::wstring ReadPath(const ReadFn& read, const uint8_t* s) {
        return DecodeWideString([&](uintptr_t a, void* out, size_t n) { return Read(read, a, out, n); }, s);
    }

    // The MinimapIcons.dat Id: the component points at its row, whose first field is the UTF-16 Id.
    std::string IconId(const ReadFn& read, uintptr_t component) {
        if (!component) return {};
        const uint64_t row = ReadPtr(read, component + 0x20);
        const uint64_t text = row ? ReadPtr(read, static_cast<uintptr_t>(row)) : 0;
        if (!text) return {};
        std::string out;
        for (uintptr_t at = static_cast<uintptr_t>(text); out.size() < 64; at += 16) {  // small reads: a string can end a page
            uint16_t units[8] = {};
            if (!Read(read, at, units, sizeof(units))) return {};
            for (const uint16_t u : units) {
                if (u == 0) return out;
                if (u < 0x20 || u > 0x7E) return {};
                out.push_back(static_cast<char>(u));
            }
        }
        return {};
    }

    const Archetype& ArchetypeOf(const ReadFn& read, uint64_t lookup) {
        auto [it, fresh] = m_archetypes.try_emplace(lookup);
        if (!fresh) return it->second;
        Archetype& a = it->second;
        uint64_t range[2] = {0, 0};
        if (!PlausiblePtr(lookup) || !Read(read, static_cast<uintptr_t>(lookup) + m_off.lookupEntries, range, sizeof(range))
            || !PlausiblePtr(range[0]) || range[1] <= range[0] || range[1] - range[0] > 64 * 0x10 || (range[1] - range[0]) % 0x10)
            return a;
        std::vector<uint8_t> entries(static_cast<size_t>(range[1] - range[0]));
        if (!Read(read, static_cast<uintptr_t>(range[0]), entries.data(), entries.size())) return a;
        for (size_t at = 0; at + 0x10 <= entries.size(); at += 0x10) {
            uint64_t name = 0;
            uint32_t index = 0;
            std::memcpy(&name, entries.data() + at, sizeof(name));
            std::memcpy(&index, entries.data() + at + 8, sizeof(index));
            const std::string& n = NameAt(read, name);
            const int i = static_cast<int>(index);
            if (n == "Render") a.render = i;
            else if (n == "Chest") a.chest = i;
            else if (n == "ObjectMagicProperties") a.omp = i;
            else if (n == "MinimapIcon") a.minimap = i;
            else if (n == "Animated") a.animated = i;
        }
        a.ok = true;
        return a;
    }

    const std::string& NameAt(const ReadFn& read, uint64_t addr) {
        auto [it, fresh] = m_names.try_emplace(addr);
        if (!fresh || !addr) return it->second;
        std::string name;
        for (uintptr_t at = static_cast<uintptr_t>(addr); name.size() < 48; at += 16) {  // small reads, as IconId
            char buf[16] = {};
            if (!Read(read, at, buf, sizeof(buf))) return it->second;
            const size_t n = strnlen(buf, sizeof(buf));
            name.append(buf, n);
            if (n < sizeof(buf)) return it->second = name;
        }
        return it->second;
    }

    Offsets m_off;
    const Clock::duration m_rescan;
    Kinds m_kinds;
    uint64_t m_areaCounter = UINT64_MAX;
    Clock::time_point m_nextPass{};
    int m_passes = 0;
    Pass m_pass;
    bool m_active = false;
    std::vector<FarEntity> m_results;
    std::vector<DecorPiece> m_decor;
    PassStats m_last;
    uintptr_t m_cacheArea = 0;  // the AreaInstance the two caches below were filled in
    std::unordered_map<uint64_t, Archetype> m_archetypes;
    std::unordered_map<uint64_t, std::string> m_names;
    std::unordered_map<uint64_t, std::string> m_models;  // model file record -> its DecorModel
    std::unordered_set<uint32_t> m_decorKnown;           // entity ids read this area
};

} // namespace RadarFar
