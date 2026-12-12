#pragma once

// Self-checks for the offset library: proofs that an offset is right which do not take a value
// from the SDK on trust. The game's own objects confirm themselves: a component points back at
// its entity, a vital points back at its Life component, a UI element points at itself and its
// children at it as their parent, the entity map is a tree whose size the map states, a game-file
// row holds the area id. The SDK only says which objects exist (entity and component addresses)
// and the area id it shows; the roots come from the quest log chain, proved by the valid quest
// flags read through it. Read-only; the caller supplies the reads.

#include "OffsetFinder.h"
#include "OffsetLibrary.h"
#include "QuestLog.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace RadarData::OffsetChecks {

/// What a check needs: the roots, and what the SDK says exists.
struct Inputs {
    struct Entity {
        uintptr_t address = 0;
        uint32_t id = 0;
        uintptr_t life = 0;
        std::vector<uintptr_t> components;  // every component address the SDK gives, 0s left out
    };
    bool chainProven = false;       // the quest log read valid flags through `chain`
    RadarQuest::ChainOffsets chain;
    uintptr_t inGameState = 0;
    uintptr_t areaInstance = 0;
    uintptr_t player = 0;
    std::vector<Entity> entities;
    std::u16string areaId;          // "G1_4"
};

struct Outcome {
    bool passed = false;
    std::string detail;
};

/// Library rows by "object|field".
using Outcomes = std::map<std::string, Outcome>;

inline std::string Key(const char* object, const char* field) { return std::string(object) + "|" + field; }

namespace detail {

inline uint64_t U64(const RadarQuest::ReadFn& read, uintptr_t a) {
    uint64_t v = 0;
    return a && read(a, &v, sizeof(v)) ? v : 0;
}
inline uint32_t U32(const RadarQuest::ReadFn& read, uintptr_t a) {
    uint32_t v = 0;
    return a && read(a, &v, sizeof(v)) ? v : 0;
}
inline uint8_t U8(const RadarQuest::ReadFn& read, uintptr_t a) {
    uint8_t v = 0;
    return a && read(a, &v, sizeof(v)) ? v : 0;
}

// The published offset of a library row (GameHelper2's, else imkk000's), as a number.
inline uint32_t Published(const char* object, const char* field) {
    for (const auto& f : OffsetLibrary::kFields)
        if (std::string_view(f.object) == object && std::string_view(f.field) == field) {
            const char* s = f.gameHelper2 ? f.gameHelper2 : f.imkk000;
            return s ? static_cast<uint32_t>(std::strtoul(s, nullptr, 16)) : Offsets::kNone;
        }
    return Offsets::kNone;
}

// Passed when at least `min` cases were tried and nearly all held.
inline void Tally(Outcomes& out, const char* object, const char* field, int held, int tried, int min, const char* what) {
    if (tried < min) return;
    const bool ok = held * 10 >= tried * 9;
    out[Key(object, field)] = {ok, std::to_string(held) + " of " + std::to_string(tried) + " " + what};
}

}  // namespace detail

/// Runs every check the inputs allow; a row without enough to go on is left out. Stops at
/// `deadline` (the entity walk is the long part), keeping what it has.
inline Outcomes Run(const RadarQuest::ReadFn& read, const Inputs& in,
                    std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::time_point::max()) {
    const auto late = [&] { return std::chrono::steady_clock::now() >= deadline; };
    using namespace detail;
    using Offsets::HeapLike;
    Outcomes out;

    // The quest log chain: valid quest flags came through these offsets.
    if (in.chainProven) {
        const auto proven = [&](const char* object, const char* field, uint32_t used) {
            const uint32_t lib = Published(object, field);
            char b[16];
            std::snprintf(b, sizeof(b), "0x%X", used);
            out[Key(object, field)] = {used == lib, std::string("quest flags read through ") + b};
        };
        proven("GameState", "InGameState", in.chain.inGameState);
        proven("InGameState", "AreaInstance", in.chain.areaInstance);
        proven("AreaInstance", "Server data", in.chain.serverData);
    }

    // Every component starts with a pointer back at its entity, and the entity lists it.
    {
        int owned = 0, tried = 0, listed = 0, lists = 0;
        const uint32_t owner = Published("Component", "Owner entity");
        const uint32_t comps = Published("Entity", "Components");
        for (const auto& e : in.entities) {
            for (uintptr_t c : e.components) {
                ++tried;
                owned += U64(read, c + owner) == e.address;
            }
            const uint64_t begin = U64(read, e.address + comps), end = U64(read, e.address + comps + 8);
            if (e.components.empty() || !HeapLike(begin) || end < begin || end - begin > 0x400 * 8 || (end - begin) % 8) {
                if (!e.components.empty()) ++lists;
                continue;
            }
            std::vector<uint64_t> list((end - begin) / 8);
            if (!list.empty() && !read(begin, list.data(), list.size() * 8)) continue;
            const std::unordered_set<uint64_t> has(list.begin(), list.end());
            ++lists;
            listed += std::all_of(e.components.begin(), e.components.end(), [&](uintptr_t c) { return has.count(c) > 0; });
        }
        Tally(out, "Component", "Owner entity", owned, tried, 8, "components point at their entity");
        Tally(out, "Entity", "Components", listed, lists, 4, "entities list all their components");
    }

    // Each vital starts with a vtable, then a pointer back at its Life component.
    {
        static constexpr const char* kVitals[] = {"Life (vital)", "Mana (vital)", "Energy shield (vital)", "Ward (vital)", "Divinity (vital)"};
        for (const char* vital : kVitals) {
            const uint32_t at = Published("Life", vital);
            int held = 0, tried = 0;
            for (const auto& e : in.entities) {
                if (!e.life) continue;
                ++tried;
                held += U64(read, e.life + at + 8) == e.life;
            }
            Tally(out, "Life", vital, held, tried, 4, "point back at their Life component");
        }
    }

    if (late()) return out;
    // The local player.
    if (in.areaInstance && in.player) {
        const bool ok = U64(read, in.areaInstance + Published("AreaInstance", "Local player")) == in.player;
        out[Key("AreaInstance", "Local player")] = {ok, ok ? "the player entity" : "not the player entity"};
    }

    // The entity maps: MSVC std::map, a head node whose parent is the root, size after it. A walk
    // of the tree finds as many nodes as the map says, holding the entities the SDK knows.
    if (in.areaInstance) {
        std::unordered_map<uint64_t, uint32_t> idOf;  // entity -> the node's key
        bool finished = true;  // a walk cut short by the deadline leaves the entity checks out
        const auto walk = [&](const char* field) {
            const uintptr_t map = in.areaInstance + Published("AreaInstance", field);
            const uint64_t head = U64(read, map);
            const uint32_t size = U32(read, map + 8);
            if (!HeapLike(head) || size == 0 || size > 20000) return;
            std::vector<uint64_t> todo{U64(read, head + 8)};
            std::unordered_set<uint64_t> seen{head};
            uint32_t nodes = 0;
            while (!todo.empty() && seen.size() < 2u * size + 2) {
                if ((seen.size() & 255) == 0 && late()) {
                    finished = false;
                    return;
                }
                const uint64_t n = todo.back();
                todo.pop_back();
                if (!HeapLike(n) || !seen.insert(n).second) continue;
                uint8_t node[0x30];
                if (!read(n, node, sizeof(node)) || node[0x19]) continue;  // nil: the tree's ends
                ++nodes;
                uint64_t left, right, entity;
                uint32_t id;
                std::memcpy(&left, node, 8);
                std::memcpy(&right, node + 0x10, 8);
                std::memcpy(&id, node + 0x20, 4);
                std::memcpy(&entity, node + 0x28, 8);
                idOf[entity] = id;
                todo.push_back(left);
                todo.push_back(right);
            }
            out[Key("AreaInstance", field)] = {nodes == size, std::to_string(nodes) + " nodes walked, the map says " + std::to_string(size)};
        };
        walk("Awake entities");
        walk("Sleeping entities");
        if (!finished) return out;
        int found = 0, keyed = 0, idHeld = 0;
        const uint32_t idAt = Published("Entity", "Id");
        for (const auto& e : in.entities) {
            const auto it = idOf.find(e.address);
            idHeld += U32(read, e.address + idAt) == e.id;
            if (it == idOf.end()) continue;
            ++found;
            keyed += it->second == e.id;
        }
        const int n = static_cast<int>(in.entities.size());
        Tally(out, "Entity map node", "Entity", found, n, 8, "entities the SDK knows are in the maps");
        Tally(out, "Entity map node", "Entity id", keyed, found, 8, "map keys are the entity's id");
        Tally(out, "Entity", "Id", idHeld, n, 8, "entities hold their id");
    }

    if (late()) return out;
    // The UI tree: the root and its children point at themselves, the children at the root.
    if (in.inGameState) {
        const uint64_t root = U64(read, in.inGameState + Published("InGameState", "UI root"));
        const uint32_t self = Published("UI element", "Self"), kids = Published("UI element", "Children");
        const uint32_t parent = Published("UI element", "Parent");
        const uint64_t begin = U64(read, root + kids), end = U64(read, root + kids + 8);
        if (HeapLike(root) && HeapLike(begin) && end > begin && end - begin <= 4096 * 8 && (end - begin) % 8 == 0) {
            std::vector<uint64_t> children(std::min<uint64_t>((end - begin) / 8, 64));
            if (read(begin, children.data(), children.size() * 8)) {
                int selfHeld = U64(read, root + self) == root, parentHeld = 0;
                for (uint64_t c : children) {
                    selfHeld += U64(read, c + self) == c;
                    parentHeld += U64(read, c + parent) == root;
                }
                const int n = static_cast<int>(children.size());
                Tally(out, "UI element", "Self", selfHeld, n + 1, 2, "elements point at themselves");
                Tally(out, "UI element", "Parent", parentHeld, n, 2, "of the root's children point at it");
                if (selfHeld * 10 >= (n + 1) * 9 && parentHeld * 10 >= n * 9) {
                    out[Key("UI element", "Children")] = {true, std::to_string(n) + " children of the root"};
                    out[Key("InGameState", "UI root")] = {true, "a UI element with children that point at it"};
                }
            }
        }
    }

    // The area's game-file row and the area info hold the id the SDK shows.
    if (!in.areaId.empty()) {
        const auto holdsId = [&](uint64_t text) { return Offsets::TextAt(read, text, in.areaId.size(), 2, in.areaId, true); };
        if (in.inGameState) {
            const uint64_t world = U64(read, in.inGameState + Published("InGameState", "WorldData"));
            const uint64_t details = U64(read, world + 0x98);
            const uint64_t row = U64(read, details + 0xA8);
            const bool ok = HeapLike(row) && holdsId(U64(read, row + Published("WorldAreas row", "Id")));
            out[Key("WorldData", "Area details")] = {ok, ok ? "leads to this area's WorldAreas row" : "no WorldAreas row with this area's id"};
            if (ok) {
                out[Key("InGameState", "WorldData")] = {true, "its area details hold this area's id"};
                out[Key("WorldAreas row", "Id")] = {true, "this area's id"};
            }
        }
        if (in.areaInstance) {
            const uint64_t info = U64(read, in.areaInstance + Published("AreaInstance", "Area info"));
            const bool ok = HeapLike(info) && holdsId(U64(read, info));
            out[Key("AreaInstance", "Area info")] = {ok, ok ? "holds this area's id" : "not this area's id"};
        }
    }
    return out;
}

}  // namespace RadarData::OffsetChecks
