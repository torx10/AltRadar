#pragma once

// Keeps the borrowed memory offsets honest across a game patch. POE2Fixer says where the entities near
// you are and what they hold (position, rarity, a chest opened, the area's modifiers), so every offset
// the plugin reads by itself can be proven against that: one that still fits is kept, one that does not is
// looked for close by and taken only when it proves itself, and one that cannot be found switches off what
// needs it until it can. A few reads a frame, once an area, again every so often while something is missing.
// The layouts of std::map, of an entity's own header and of its component list are checked, not searched.
// Read-only. No SDK here: Radar.cpp supplies the evidence.

#include "FarEntityScan.h"
#include "MapContent.h"
#include "PathMatcher.h"
#include "QuestLog.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace RadarRepair {

using RadarFar::ReadFn;

enum class Field { AreaInstance, EntityMaps, Entity, Position, Height, ChestOpened, Rarity, Model, AreaStats, Count };
inline constexpr size_t kFieldCount = static_cast<size_t>(Field::Count);
inline constexpr const char* kFieldNames[kFieldCount] = {"area", "entity lists", "entity layout", "position", "ground height",
                                                         "chest opened", "rarity", "model", "area stats"};
// Unchecked: nothing to compare with yet, the published offset is used. Lost: contradicted, and not found.
enum class State { Unchecked, Same, Moved, Lost };
inline constexpr const char* kStateNames[] = {"not checked yet", "ok", "MOVED, found again", "LOST, switched off"};

// An entity as POE2Fixer reports it (never one the plugin read itself).
struct Thing {
    uint32_t id = 0;
    uintptr_t address = 0;
    std::string path;
    uintptr_t render = 0, chest = 0, omp = 0, animated = 0;  // component addresses, 0 when it has none
    float x = 0.f, y = 0.f, height = 0.f;
    int rarity = 0;
    bool opened = false;
};

struct Evidence {
    uintptr_t root = 0;    // the "Game States" address
    uintptr_t player = 0;  // the player's entity
    std::vector<Thing> things;  // best the ones that stand still first
    RadarContent::StatPairs areaMods;  // the area's modifiers: stat row, value
};

class OffsetRepair {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr size_t kEnough = 3;  // things that must agree

    // What to read with. Awake: the map of entities near you, else the sleeping one.
    RadarFar::Offsets Entities(bool awake) const {
        RadarFar::Offsets o = m_off;
        if (awake) o.sleepingMap = m_awakeMap;
        return o;
    }
    const RadarQuest::ChainOffsets& Chain() const { return m_chain; }
    uint32_t AreaStats() const { return m_areaStats; }

    State Get(Field f) const { return m_state[static_cast<size_t>(f)]; }
    bool Lost(Field f) const { return Get(f) == State::Lost; }
    // Walking the entity maps at all; `Lost` of a single field says what else to leave out.
    bool EntitiesReadable() const {
        return !Lost(Field::AreaInstance) && !Lost(Field::EntityMaps) && !Lost(Field::Entity) && !Lost(Field::Position);
    }
    int Rounds() const { return m_rounds; }
    std::string Describe(Field f) const {
        char b[160];
        const auto hex = [&](const char* format, auto... v) { std::snprintf(b, sizeof(b), format, v...); };
        switch (f) {
            case Field::AreaInstance: hex("+0x%X, +0x%X", m_chain.inGameState, m_chain.areaInstance); break;
            case Field::EntityMaps: hex("near +0x%X, far +0x%X", m_awakeMap, m_off.sleepingMap); break;
            case Field::Entity: hex("details +0x%X, components +0x%X", m_off.entityDetails, m_off.entityComponents); break;
            case Field::Position: hex("+0x%X", m_off.renderWorld); break;
            case Field::Height: hex("+0x%X", m_off.renderTerrainZ); break;
            case Field::ChestOpened: hex("+0x%X", m_off.chestOpened); break;
            case Field::Rarity: hex("+0x%X", m_off.ompRarity); break;
            case Field::Model: hex("+0x%X, +0x%X, +0x%X", m_off.animatedModel, m_off.modelRecord, m_off.recordName); break;
            case Field::AreaStats: hex("+0x%X", m_areaStats); break;
            case Field::Count: b[0] = 0; break;
        }
        return b;
    }

    void Reset() { *this = OffsetRepair{}; }

    // Whether a round wants evidence now; asked once a frame, so that it is only gathered when needed.
    bool Due(uint64_t areaCounter, Clock::time_point now) {
        if (areaCounter != m_area) {
            m_area = areaCounter;
            m_task = kIdle;
            m_next = now + std::chrono::seconds(1);  // let the area load
        }
        return m_task == kIdle && now >= m_next;
    }
    // `chain`: the quest log's, when it has proven one.
    void Begin(Evidence e, const RadarQuest::ChainOffsets* chain, Clock::time_point now) {
        m_next = now + std::chrono::seconds(5);
        if (e.things.size() < kEnough || !e.root) return;
        if (e.things.size() > kMostThings) e.things.resize(kMostThings);
        m_e = std::move(e);
        if (chain) m_chain = *chain;
        m_task = 0;
        m_guess = m_modelOf = 0;
        m_areaAt = 0;
    }
    bool Working() const { return m_task != kIdle; }

    // One small piece of a round; true when the round just ended.
    bool Step(const ReadFn& read, Clock::time_point now) {
        switch (m_task) {
            case 0:
                if (!CheckArea(read)) return false;  // still looking
                break;
            case 1: CheckMaps(read); break;
            case 2: CheckEntity(read); break;
            case 3: CheckPosition(read); break;
            case 4: CheckChest(read); break;
            case 5: CheckRarity(read); break;
            case 6:
                if (!CheckModel(read)) return false;
                break;
            case 7: CheckAreaStats(read); break;
            default: return false;
        }
        if (++m_task < 8) return false;
        m_task = kIdle;
        ++m_rounds;
        m_e = {};
        const bool missing = std::any_of(m_state.begin(), m_state.end(), [](State s) { return s == State::Lost; })
                             || std::any_of(m_strikes.begin(), m_strikes.end(), [](int n) { return n > 0; });
        const bool unchecked = std::any_of(m_state.begin(), m_state.end(), [](State s) { return s == State::Unchecked; });
        m_next = missing ? now + std::chrono::seconds(10) : unchecked ? now + std::chrono::seconds(30) : Clock::time_point::max();
        return true;
    }

private:
    static constexpr int kIdle = -1;
    static constexpr size_t kMostThings = 60;

    static std::vector<uint8_t> Block(const ReadFn& read, uintptr_t at, size_t size) {
        std::vector<uint8_t> out(size);
        if (read(at, out.data(), size)) return out;
        size_t have = 0;  // it may end before an unmapped page
        while (have < size && read(at + have, out.data() + have, std::min<size_t>(0x40, size - have))) have += 0x40;
        out.resize(std::min(have, size));
        return out;
    }
    template <class T>
    static bool At(const std::vector<uint8_t>& block, size_t off, T& v) {
        if (off + sizeof(T) > block.size()) return false;
        std::memcpy(&v, block.data() + off, sizeof(T));
        return true;
    }
    static uint64_t Ptr(const ReadFn& read, uintptr_t at) {
        uint64_t p = 0;
        return read(at, &p, sizeof(p)) && RadarFar::PlausiblePtr(p) ? p : 0;
    }
    // [from, to) in steps, the ones closest to `expected` first.
    static std::vector<uint32_t> Around(uint32_t expected, uint32_t from, uint32_t to, uint32_t step) {
        std::vector<uint32_t> out;
        for (uint32_t o = from; o < to; o += step) out.push_back(o);
        std::stable_sort(out.begin(), out.end(), [&](uint32_t a, uint32_t b) {
            return std::abs(static_cast<int>(a) - static_cast<int>(expected)) < std::abs(static_cast<int>(b) - static_cast<int>(expected));
        });
        return out;
    }

    void Good(Field f, bool moved) {
        m_strikes[static_cast<size_t>(f)] = 0;
        auto& s = m_state[static_cast<size_t>(f)];
        s = moved || s == State::Moved ? State::Moved : State::Same;
    }
    // Contradicted: lost the second time in a row, as a list read mid-change can disagree once.
    void Bad(Field f) {
        if (++m_strikes[static_cast<size_t>(f)] >= 2) m_state[static_cast<size_t>(f)] = State::Lost;
    }
    // Nothing to compare with: what was known stays.
    void None(Field) {}

    // ---- the area: GameState -> InGameState -> AreaInstance, known by the player's entity and the map of
    // the entities near you in it. Either will do where it always was, both are needed anywhere else.
    bool HasPlayer(const std::vector<uint8_t>& area) const {
        for (size_t o = 0x400; m_e.player && o + 8 <= area.size(); o += 8) {
            uint64_t p = 0;
            std::memcpy(&p, area.data() + o, sizeof(p));
            if (p == m_e.player) return true;
        }
        return false;
    }
    bool CheckArea(const ReadFn& read) {
        const RadarQuest::ChainOffsets published;
        if (m_guess == 0) {
            const uintptr_t area = RadarFar::AreaInstanceAddress(read, m_e.root, m_chain);
            const auto block = area ? Block(read, area, kAreaBytes) : std::vector<uint8_t>{};
            if (HasPlayer(block) || AwakeMapIn(read, block)) {
                m_areaAt = area;
                Good(Field::AreaInstance, m_chain.rootDerefs != published.rootDerefs || m_chain.inGameState != published.inGameState
                                              || m_chain.areaInstance != published.areaInstance);
                return true;
            }
            m_guesses.clear();
            for (const int derefs : {published.rootDerefs, 1 - published.rootDerefs})
                for (const uint32_t inGame : Around(published.inGameState, 0x40, 0xF0, 8))
                    for (const uint32_t at : Around(published.areaInstance, 0x200, 0x340, 8)) {
                        RadarQuest::ChainOffsets c = m_chain;
                        c.rootDerefs = derefs;
                        c.inGameState = inGame;
                        c.areaInstance = at;
                        m_guesses.push_back(c);
                    }
        }
        const size_t end = std::min(m_guess + 40, m_guesses.size());
        for (; m_guess < end; ++m_guess) {
            const uintptr_t area = RadarFar::AreaInstanceAddress(read, m_e.root, m_guesses[m_guess]);
            if (!area || !m_tried.insert(area).second) continue;
            const auto block = Block(read, area, kAreaBytes);
            if (!HasPlayer(block) || !AwakeMapIn(read, block)) continue;
            m_chain = m_guesses[m_guess];
            m_areaAt = area;
            m_tried.clear();
            Good(Field::AreaInstance, true);
            return true;
        }
        if (m_guess < m_guesses.size()) return false;
        m_tried.clear();
        Bad(Field::AreaInstance);
        return true;
    }

    // ---- the entity maps in it
    struct Map {
        uintptr_t head = 0;
        uint64_t root = 0, size = 0;
    };
    bool MapAt(const ReadFn& read, const std::vector<uint8_t>& area, uint32_t off, Map& m) const {
        uint64_t head = 0;
        if (!At(area, off, head) || !At(area, off + 8, m.size) || !RadarFar::PlausiblePtr(head) || m.size > RadarFar::kMaxNodes) return false;
        uint8_t node[0x20] = {};
        if (!read(static_cast<uintptr_t>(head), node, sizeof(node)) || node[m_off.nodeIsNil] != 1) return false;
        m.head = static_cast<uintptr_t>(head);
        std::memcpy(&m.root, node + 8, sizeof(m.root));
        return RadarFar::PlausiblePtr(m.root) && (m.size == 0) == (m.root == head);
    }
    struct Node {
        uint64_t left = 0, right = 0, entity = 0;
        uint32_t id = 0;
    };
    bool NodeAt(const ReadFn& read, uint64_t at, Node& n) const {
        uint8_t b[0x30] = {};
        if (!RadarFar::PlausiblePtr(at) || !read(static_cast<uintptr_t>(at), b, sizeof(b)) || b[m_off.nodeIsNil]) return false;
        std::memcpy(&n.left, b, 8);
        std::memcpy(&n.right, b + 0x10, 8);
        std::memcpy(&n.id, b + m_off.nodeId, 4);
        std::memcpy(&n.entity, b + m_off.nodeEntity, 8);
        return true;
    }
    // Whether the map holds the entities near the player, by their addresses: looked up by id, or, should the
    // map not be in order of ids, met on a short walk.
    bool HoldsThings(const ReadFn& read, const Map& m) const {
        size_t hits = 0;
        for (size_t i = 0; i < m_e.things.size() && i < 12 && hits < kEnough; ++i) {
            uint64_t at = m.root;
            Node n;
            for (int depth = 0; depth < 48 && NodeAt(read, at, n); ++depth) {
                if (n.id == m_e.things[i].id) {
                    hits += n.entity == m_e.things[i].address;
                    break;
                }
                at = m_e.things[i].id < n.id ? n.left : n.right;
            }
        }
        if (hits >= kEnough) return true;
        std::unordered_set<uint64_t> known;
        for (const auto& t : m_e.things) known.insert(t.address);
        hits = 0;
        Walk(read, m, 1000, [&](const Node& n) { return (hits += known.erase(n.entity)) < kEnough; });
        return hits >= kEnough;
    }
    template <class Fn>
    void Walk(const ReadFn& read, const Map& m, size_t most, Fn&& fn) const {
        std::vector<uint64_t> stack{m.root};
        for (size_t seen = 0; !stack.empty() && seen < most; ++seen) {
            Node n;
            const uint64_t at = stack.back();
            stack.pop_back();
            if (at == m.head || !NodeAt(read, at, n)) continue;
            if (!fn(n)) return;
            stack.push_back(n.right);
            stack.push_back(n.left);
        }
    }
    uint32_t AwakeMapIn(const ReadFn& read, const std::vector<uint8_t>& block) const {
        for (const uint32_t off : Around(m_awakeMap, kMapsFrom, kMapsTo, 8)) {
            Map m;
            if (MapAt(read, block, off, m) && m.size >= kEnough && HoldsThings(read, m)) return off;
        }
        return 0;
    }
    std::string PathOf(const ReadFn& read, uint64_t entity) const {
        const uint64_t details = RadarFar::PlausiblePtr(entity) ? Ptr(read, static_cast<uintptr_t>(entity) + m_off.entityDetails) : 0;
        return details ? RadarFar::ReadWideString(read, static_cast<uintptr_t>(details) + m_off.detailsPath) : std::string{};
    }
    // 1: a map of entities (`others`: not those near you), 0: empty, so there is no telling, -1: no.
    int FarMap(const ReadFn& read, const std::vector<uint8_t>& block, uint32_t off, bool others) const {
        Map m;
        if (!MapAt(read, block, off, m)) return -1;
        if (m.size == 0) return 0;
        size_t seen = 0, entities = 0, near_ = 0;
        std::unordered_set<uint64_t> known;
        for (const auto& t : m_e.things) known.insert(t.address);
        Walk(read, m, 30, [&](const Node& n) {
            ++seen;
            near_ += known.count(n.entity);
            entities += PathOf(read, n.entity).rfind("Metadata/", 0) == 0;
            return true;
        });
        return seen > 0 && (!others || near_ < kEnough) && entities * 2 >= seen ? 1 : -1;
    }
    void CheckMaps(const ReadFn& read) {
        if (!m_areaAt || Get(Field::AreaInstance) == State::Lost) return None(Field::EntityMaps);
        const auto block = Block(read, m_areaAt, kAreaBytes);
        const uint32_t awake = AwakeMapIn(read, block);
        if (!awake) return Bad(Field::EntityMaps);
        // The far map has always come right after the near one.
        const uint32_t next = awake + (RadarFar::Offsets{}.sleepingMap - RadarFar::Offsets::kAwakeMap);
        uint32_t far_ = FarMap(read, block, next, false) >= 0 ? next : 0;
        if (!far_)
            for (const uint32_t off : Around(next, awake - 0x80, awake + 0x100, 8))
                if (off != awake && FarMap(read, block, off, true) == 1) {
                    far_ = off;
                    break;
                }
        if (!far_) return Bad(Field::EntityMaps);
        const bool moved = awake != m_awakeMap || far_ != m_off.sleepingMap;
        m_awakeMap = awake;
        m_off.sleepingMap = far_;
        Good(Field::EntityMaps, moved);
    }

    // ---- an entity: its path and its Render component, reached the way the walk reaches them
    void CheckEntity(const ReadFn& read) {
        size_t good = 0, seen = 0;
        for (const auto& t : m_e.things) {
            if (seen >= 12) break;
            ++seen;
            const std::string path = PathOf(read, t.address);
            if (path.empty() || path.substr(0, path.find('@')) != t.path.substr(0, t.path.find('@'))) continue;
            const uint64_t details = Ptr(read, t.address + m_off.entityDetails), lookup = Ptr(read, static_cast<uintptr_t>(details) + m_off.detailsLookup);
            uint64_t range[2] = {};
            if (!lookup || !read(static_cast<uintptr_t>(lookup) + m_off.lookupEntries, range, sizeof(range)) || range[1] <= range[0]
                || range[1] - range[0] > 64 * 0x10)
                continue;
            const uint64_t list = Ptr(read, t.address + m_off.entityComponents);
            for (uint64_t at = range[0]; list && at + 0x10 <= range[1]; at += 0x10) {
                uint64_t entry[2] = {};
                char name[8] = {};
                if (!read(static_cast<uintptr_t>(at), entry, sizeof(entry)) || !read(static_cast<uintptr_t>(entry[0]), name, 7)) break;
                const uint32_t index = static_cast<uint32_t>(entry[1]);
                if (std::strcmp(name, "Render") != 0 || index >= 64) continue;
                good += Ptr(read, static_cast<uintptr_t>(list) + index * 8) == t.render;
                break;
            }
        }
        if (good >= kEnough) Good(Field::Entity, false);
        else Bad(Field::Entity);
    }

    // ---- a value inside a component
    struct Sample {
        std::vector<uint8_t> block;
        const Thing* thing;
    };
    template <class Component>
    std::vector<Sample> Samples(const ReadFn& read, Component&& component, size_t size) const {
        std::vector<Sample> out;
        for (const auto& t : m_e.things)
            if (const uintptr_t at = component(t)) {
                auto block = Block(read, at, size);
                if (!block.empty()) out.push_back({std::move(block), &t});
            }
        return out;
    }
    static bool Is(const Sample& s, uint32_t off, float want) {
        float v = 0.f;
        return At(s.block, off, v) && std::fabs(v - want) <= 0.6f;
    }
    void CheckPosition(const ReadFn& read) {
        const auto s = Samples(read, [](const Thing& t) { return t.render; }, 0x400);
        std::set<std::pair<float, float>> places;
        for (const auto& one : s) places.insert({one.thing->x, one.thing->y});
        if (places.size() < kEnough) return None(Field::Position);
        const auto here = [](const Sample& one, uint32_t off) { return Is(one, off, one.thing->x) && Is(one, off + 4, one.thing->y); };
        if (!Settle(Field::Position, m_off.renderWorld, 0x40, 0x3F8, 4, [&](uint32_t off) {
                std::set<std::pair<float, float>> agree;
                for (const auto& one : s)
                    if (here(one, off)) agree.insert({one.thing->x, one.thing->y});
                return agree.size();
            }))
            return;

        // The ground's height is only where a far marker is drawn: without it, the entity's own will do.
        std::set<float> heights;
        std::vector<Sample> high;
        for (const auto& one : s)
            if (std::fabs(one.thing->height) > 1.f) {
                heights.insert(one.thing->height);
                high.push_back(one);
            }
        if (heights.size() < kEnough) return None(Field::Height);
        const auto ground = [](const Sample& one, uint32_t off) { return Is(one, off, one.thing->height); };
        if (!Settle(Field::Height, m_off.renderTerrainZ, 0x40, 0x3FC, 4, [&](uint32_t off) {
                std::set<float> agree;
                for (const auto& one : high)
                    if (ground(one, off)) agree.insert(one.thing->height);
                return agree.size();
            })
            && Lost(Field::Height))
            m_off.renderTerrainZ = m_off.renderWorld + 8;
    }
    // `agree`: how many different values fit at an offset. Three are proof enough, as things that walked on
    // since POE2Fixer looked fit nowhere. The offset when it still fits, else the one that fits best, the
    // nearest of equals. False when none does.
    template <class Agree>
    bool Settle(Field f, uint32_t& offset, uint32_t from, uint32_t to, uint32_t step, Agree&& agree) {
        if (agree(offset) >= kEnough) return Good(f, false), true;
        size_t most = kEnough - 1;
        uint32_t best = 0;
        for (const uint32_t off : Around(offset, from, to, step))
            if (const size_t n = agree(off); n > most) most = n, best = off;
        if (best == 0) return Bad(f), false;
        offset = best;
        return Good(f, true), true;
    }

    // ---- a small number that is mostly 0: only things of both kinds prove it, and a byte that happens to
    // fit is common, so a new place is taken only when it is the only one left that fits everything seen.
    struct Narrowing {
        std::vector<bool> out;  // by offset: does not fit
        size_t zeros = 0, others = 0;
    };
    template <class Value>
    void CheckSmall(Field f, uint32_t& offset, Narrowing& n, const std::vector<Sample>& s, uint32_t step, uint32_t from, Value&& want) {
        if (s.empty()) return None(f);
        size_t zeros = 0, others = 0, good = 0;
        const auto fits = [&](const Sample& one, uint32_t off) {
            int32_t v = 0;
            if (off + step > one.block.size()) return false;
            std::memcpy(&v, one.block.data() + off, step);
            return v == want(*one.thing);
        };
        for (const auto& one : s) {
            ++(want(*one.thing) == 0 ? zeros : others);
            good += fits(one, offset);
        }
        if (good * 10 >= s.size() * 8) {
            n = {};
            if (zeros > 0 && others > 0 && good >= kEnough) Good(f, false);
            else if (!Lost(f)) m_strikes[static_cast<size_t>(f)] = 0;
            return;
        }
        if (s.size() < kEnough) return None(f);
        n.out.resize(0x400 / step);
        n.zeros += zeros;
        n.others += others;
        uint32_t left = 0, only = 0;
        for (uint32_t i = 0; i < n.out.size(); ++i) {
            const uint32_t off = i * step;
            for (const auto& one : s) n.out[i] = n.out[i] || off < from || !fits(one, off);
            if (!n.out[i]) ++left, only = off;
        }
        if (left == 1 && n.zeros >= 2 && n.others >= 2) {
            offset = only;
            n = {};
            return Good(f, true);
        }
        if (left == 0) n = {};
        Bad(f);
    }
    void CheckChest(const ReadFn& read) {
        CheckSmall(Field::ChestOpened, m_off.chestOpened, m_chests, Samples(read, [](const Thing& t) { return t.chest; }, 0x400), 1, 0x18,
                   [](const Thing& t) { return t.opened ? 1 : 0; });
    }
    void CheckRarity(const ReadFn& read) {
        CheckSmall(Field::Rarity, m_off.ompRarity, m_rarities, Samples(read, [](const Thing& t) { return t.omp; }, 0x400), 4, 0x18,
                   [](const Thing& t) { return t.rarity; });
    }

    // ---- the model file's name, which says what it is by itself
    static bool IsModel(const ReadFn& read, uint64_t object, uint32_t record, uint32_t name) {
        const uint64_t file = object ? Ptr(read, static_cast<uintptr_t>(object) + record) : 0;
        uint8_t s[0x20] = {};
        return file && read(static_cast<uintptr_t>(file) + name, s, sizeof(s)) && IsModelName(RadarFar::DecodeWideString(read, s));
    }
    static bool IsModelName(const std::wstring& wide) {
        const std::string s = RadarData::NarrowPath(wide);
        const std::string_view path = std::string_view(s).substr(0, s.find('@'));
        return path.rfind("Metadata/", 0) == 0 && path.size() > 12 && path.substr(path.size() - 3) == ".ao";
    }
    // False while there is more to look at.
    bool CheckModel(const ReadFn& read) {
        std::vector<uintptr_t> at;
        for (const auto& t : m_e.things)
            if (t.animated && at.size() < 10) at.push_back(t.animated);
        if (at.size() < kEnough) return true;
        const auto fits = [&](uint32_t model, uint32_t record, uint32_t name) {
            size_t good = 0;
            for (const uintptr_t a : at) good += IsModel(read, Ptr(read, a + model), record, name);
            return good >= kEnough && good * 2 >= at.size();
        };
        if (fits(m_off.animatedModel, m_off.modelRecord, m_off.recordName)) return Good(Field::Model, false), true;
        // One entity's a frame, three in turn, should one have no model.
        const auto block = Block(read, at[m_modelOf], 0x700);
        for (const uint32_t model : Around(m_off.animatedModel, 0x200, 0x700, 8)) {
            uint64_t object = 0;
            if (!At(block, model, object) || !RadarFar::PlausiblePtr(object)) continue;
            const auto inside = Block(read, static_cast<uintptr_t>(object), 0x40);
            for (const uint32_t record : Around(RadarFar::Offsets{}.modelRecord, 0x08, 0x40, 8)) {
                uint64_t file = 0;
                if (!At(inside, record, file) || !RadarFar::PlausiblePtr(file)) continue;
                const auto names = Block(read, static_cast<uintptr_t>(file), 0x40);
                for (const uint32_t name : Around(RadarFar::Offsets{}.recordName, 0x00, 0x20, 8)) {
                    if (name + 0x20 > names.size() || !IsModelName(RadarFar::DecodeWideString(read, names.data() + name))
                        || !fits(model, record, name))
                        continue;
                    m_off.animatedModel = model;
                    m_off.modelRecord = record;
                    m_off.recordName = name;
                    return Good(Field::Model, true), true;
                }
            }
        }
        if (++m_modelOf < kEnough) return false;
        return Bad(Field::Model), true;
    }

    // ---- the area's stats, known by the modifiers POE2Fixer lists
    void CheckAreaStats(const ReadFn& read) {
        if (!m_areaAt || Get(Field::AreaInstance) == State::Lost || m_e.areaMods.empty()) return None(Field::AreaStats);
        const auto hits = [&](uint32_t off) {
            const auto stats = RadarContent::ReadAreaStats(read, m_areaAt, off);
            size_t n = 0;
            for (const auto& mod : m_e.areaMods) n += std::find(stats.begin(), stats.end(), mod) != stats.end();
            return n;
        };
        if (hits(m_areaStats) > 0) return Good(Field::AreaStats, false);
        // Two that agree in both number and value are no accident; one could be.
        if (m_e.areaMods.size() >= 2)
            for (const uint32_t off : Around(m_areaStats, 0x40, 0x400, 8))
                if (hits(off) >= 2) {
                    m_areaStats = off;
                    return Good(Field::AreaStats, true);
                }
        // Stats that name none of the modifiers can still be right (POE2Fixer may number them otherwise);
        // something that is no list of stats at all is not.
        uint64_t first = 0;
        if (read(m_areaAt + m_areaStats, &first, sizeof(first)) && first == 0) return None(Field::AreaStats);
        if (RadarContent::ReadAreaStats(read, m_areaAt, m_areaStats).empty()) Bad(Field::AreaStats);
        else None(Field::AreaStats);
    }

    static constexpr size_t kAreaBytes = 0x1000;
    static constexpr uint32_t kMapsFrom = 0x500, kMapsTo = 0xA00;

    RadarFar::Offsets m_off;
    uint32_t m_awakeMap = RadarFar::Offsets::kAwakeMap;
    RadarQuest::ChainOffsets m_chain;
    uint32_t m_areaStats = RadarContent::kAreaStatsOffset;
    std::array<State, kFieldCount> m_state{};
    std::array<int, kFieldCount> m_strikes{};

    Evidence m_e;
    uint64_t m_area = UINT64_MAX;
    Clock::time_point m_next{};
    int m_task = kIdle, m_rounds = 0;
    uintptr_t m_areaAt = 0;
    std::vector<RadarQuest::ChainOffsets> m_guesses;
    size_t m_guess = 0, m_modelOf = 0;
    std::unordered_set<uintptr_t> m_tried;
    Narrowing m_chests, m_rarities;
};

}  // namespace RadarRepair
