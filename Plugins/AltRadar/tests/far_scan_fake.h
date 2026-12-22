#pragma once

// Test only: a fake SleepingEntities map in fake game memory, laid out as data/FarEntityScan.h
// expects, for the self-test and the test host.

#include "data/FarEntityScan.h"

#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace FarScanFake {

struct Memory {
    std::map<uintptr_t, std::vector<uint8_t>> blocks;  // start -> bytes
    uintptr_t next = 0x60000000;                        // bump allocator for new objects

    uint8_t* At(uintptr_t a, size_t n) {
        auto it = blocks.upper_bound(a);
        if (it != blocks.begin()) {
            --it;
            if (a >= it->first && a + n <= it->first + it->second.size()) return it->second.data() + (a - it->first);
        }
        return nullptr;
    }
    uintptr_t Alloc(size_t n) {
        const uintptr_t a = next;
        blocks[a] = std::vector<uint8_t>(n);
        next += (n + 0x3F) & ~uintptr_t{0x3F};
        return a;
    }
    // A block at a fixed address (the chain, the AreaInstance).
    void Place(uintptr_t a, size_t n) { blocks[a] = std::vector<uint8_t>(n); }
    template <class T> void Put(uintptr_t a, T v) { std::memcpy(At(a, sizeof(T)), &v, sizeof(T)); }
    bool Read(uintptr_t a, void* out, size_t n) {
        const uint8_t* p = At(a, n);
        if (!p) return false;
        std::memcpy(out, p, n);
        return true;
    }
};

struct Entity {
    std::string path;
    uint32_t id = 0;
    float x = 0.f, y = 0.f;
    int rarity = -1;     // ObjectMagicProperties, when >= 0
    int opened = -1;     // Chest, when >= 0
    std::string icon;    // MinimapIcon Id, when set
    std::string model;   // Animated's model file, when set
    float height = -5.f;
};

class World {
public:
    explicit World(Memory& m) : mem(m) {}

    RadarFar::Offsets off;  // where the components keep their values
    struct Built {
        uintptr_t entity = 0;
        std::map<std::string, uintptr_t> components;
    };
    std::map<uint32_t, Built> built;  // by entity id

    // Game States -> GameState -> +0x90 InGameState -> +0x290 AreaInstance, as RadarQuest::ChainOffsets.
    uintptr_t BuildChain(uintptr_t root = 0x10000000, RadarQuest::ChainOffsets o = {}) {
        mem.Place(root, 8);
        mem.Place(0x20000000, 0x100);
        mem.Place(0x30000000, 0x400);
        if (!mem.At(0x40000000, 0x800)) mem.Place(0x40000000, 0x1000);
        mem.Put<uint64_t>(root, 0x20000000);
        mem.Put<uint64_t>(0x20000000 + o.inGameState, 0x30000000);
        mem.Put<uint64_t>(0x30000000 + o.areaInstance, 0x40000000);
        return root;
    }

    // The sleeping map at AreaInstance + 0x760, one node per entity (a right-leaning chain: any
    // shape will do for a walk that does not rely on order).
    void BuildMap(uintptr_t areaInstance, const std::vector<Entity>& entities, uint32_t mapOffset = 0x760) {
        if (!mem.At(areaInstance, 0x800)) mem.Place(areaInstance, 0x1000);
        const uintptr_t sentinel = mem.Alloc(0x30);
        mem.Put<uint8_t>(sentinel + 0x19, 1);
        std::vector<uintptr_t> nodes;
        for (const auto& e : entities) nodes.push_back(Node(sentinel, e));
        for (size_t i = 0; i < nodes.size(); ++i) {
            mem.Put<uint64_t>(nodes[i], sentinel);
            mem.Put<uint64_t>(nodes[i] + 8, i ? nodes[i - 1] : sentinel);
            mem.Put<uint64_t>(nodes[i] + 0x10, i + 1 < nodes.size() ? nodes[i + 1] : sentinel);
        }
        mem.Put<uint64_t>(sentinel, nodes.empty() ? sentinel : nodes.front());
        mem.Put<uint64_t>(sentinel + 8, nodes.empty() ? sentinel : nodes.front());
        mem.Put<uint64_t>(sentinel + 0x10, nodes.empty() ? sentinel : nodes.back());
        mem.Put<uint64_t>(areaInstance + mapOffset, sentinel);
        mem.Put<uint64_t>(areaInstance + mapOffset + 8, nodes.size());
        lastNodes = nodes;
    }

    std::vector<uintptr_t> lastNodes;

private:
    uintptr_t Node(uintptr_t, const Entity& e) {
        const uintptr_t node = mem.Alloc(0x30);
        mem.Put<uint32_t>(node + 0x20, e.id);
        if (e.id >= RadarFar::kDecorationId && e.model.empty()) return node;  // never read past the node
        mem.Put<uint64_t>(node + 0x28, MakeEntity(e));
        return node;
    }

    uintptr_t Name(const std::string& n) {
        auto it = names.find(n);
        if (it != names.end()) return it->second;
        const uintptr_t a = mem.Alloc(32);
        std::memcpy(mem.At(a, n.size()), n.data(), n.size());
        return names[n] = a;
    }

    uintptr_t MakeEntity(const Entity& e) {
        std::vector<std::string> comps = {"Positioned", "Render"};
        if (e.opened >= 0) comps.push_back("Chest");
        if (e.rarity >= 0) comps.push_back("ObjectMagicProperties");
        if (!e.icon.empty()) comps.push_back("MinimapIcon");
        if (RadarFar::IsWispDeposit(e.path) || !e.model.empty()) comps.push_back("Animated");
        std::string key;
        for (const auto& c : comps) key += c + ",";
        uintptr_t& lookup = lookups[key];  // one lookup per archetype, as in the game
        if (!lookup) {
            lookup = mem.Alloc(0x40);
            const uintptr_t entries = mem.Alloc(comps.size() * 0x10);
            for (size_t i = 0; i < comps.size(); ++i) {
                mem.Put<uint64_t>(entries + i * 0x10, Name(comps[i]));
                mem.Put<uint32_t>(entries + i * 0x10 + 8, static_cast<uint32_t>(i));
            }
            mem.Put<uint64_t>(lookup + 0x28, entries);
            mem.Put<uint64_t>(lookup + 0x30, entries + comps.size() * 0x10);
        }
        const uintptr_t details = mem.Alloc(0x30);
        const uintptr_t text = mem.Alloc(e.path.size() * 2 + 2);
        for (size_t i = 0; i < e.path.size(); ++i) mem.Put<uint16_t>(text + i * 2, static_cast<uint16_t>(e.path[i]));
        mem.Put<uint64_t>(details + 0x08, text);
        mem.Put<uint64_t>(details + 0x18, e.path.size());
        mem.Put<uint64_t>(details + 0x20, e.path.size() | 7);
        mem.Put<uint64_t>(details + 0x28, lookup);
        const uintptr_t list = mem.Alloc(comps.size() * 8);
        for (size_t i = 0; i < comps.size(); ++i) {
            const uintptr_t c = mem.Alloc(0x500);
            mem.Put<uint64_t>(list + i * 8, c);
            built[e.id].components[comps[i]] = c;
            if (comps[i] == "Render") {
                mem.Put<float>(c + off.renderWorld, e.x);
                mem.Put<float>(c + off.renderWorld + 4, e.y);
                mem.Put<float>(c + off.renderTerrainZ, e.height);
            } else if (comps[i] == "Chest") {
                mem.Put<uint8_t>(c + off.chestOpened, static_cast<uint8_t>(e.opened));
            } else if (comps[i] == "ObjectMagicProperties") {
                mem.Put<int32_t>(c + off.ompRarity, e.rarity);
            } else if (comps[i] == "MinimapIcon") {
                const uintptr_t row = mem.Alloc(8), id = mem.Alloc(e.icon.size() * 2 + 2);
                for (size_t k = 0; k < e.icon.size(); ++k) mem.Put<uint16_t>(id + k * 2, static_cast<uint16_t>(e.icon[k]));
                mem.Put<uint64_t>(row, id);
                mem.Put<uint64_t>(c + 0x20, row);
            } else if (comps[i] == "Animated" && !e.model.empty()) {
                uintptr_t& record = records[e.model];  // one file record per model, as in the game
                if (!record) {
                    record = mem.Alloc(0x40);
                    const uintptr_t name = mem.Alloc(e.model.size() * 2 + 2);
                    for (size_t k = 0; k < e.model.size(); ++k) mem.Put<uint16_t>(name + k * 2, static_cast<uint16_t>(e.model[k]));
                    mem.Put<uint64_t>(record + 0x08, name);
                    mem.Put<uint64_t>(record + 0x18, e.model.size());
                    mem.Put<uint64_t>(record + 0x20, e.model.size() | 7);
                }
                const uintptr_t object = mem.Alloc(0x40);
                mem.Put<uint64_t>(object + off.modelRecord, record);
                mem.Put<uint64_t>(c + off.animatedModel, object);
            }
        }
        const uintptr_t entity = built[e.id].entity = mem.Alloc(0x20);
        mem.Put<uint64_t>(entity + 0x08, details);
        mem.Put<uint64_t>(entity + 0x10, list);
        mem.Put<uint64_t>(entity + 0x18, list + comps.size() * 8);
        return entity;
    }

    Memory& mem;
    std::map<std::string, uintptr_t> names, lookups, records;
};

} // namespace FarScanFake
