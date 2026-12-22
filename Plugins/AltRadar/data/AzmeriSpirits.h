#pragma once

// Azmeri spirits: their animal for the radar's labels, and the free ones POE2Fixer's entity list
// leaves out.
//
// Names: a rule label with "{spirit}" gets the spirit's animal, as the game names it when Rite of
// Passage goes off. From the path of a free spirit (MonsterVarieties, PoE2 1.0.0.5.3:
// TormentedSpiritofthe<Animal><Tier>, ...PossesedDaemon for one riding a possessed monster), and from
// the mods of a possessed or touched monster (SpiritOfThe<Animal>Possessed / Touched; the mods say
// Monkey and Snake where the paths say Primate and Serpent) or of a possessed chest
// (PossessedChest<Animal>). Unknown: "Spirit".
//
// Free spirits: untargetable ghosts with no life, which the host does not hand plugins (it keeps
// such entities for its full sleeping scan, far too costly to turn on). SpiritTracker walks the
// game's own awake-entity map for their paths every few seconds (FarEntityScanner with the awake
// map's offset, 2 ms a frame at most) and re-reads each one's position from its Render component
// every frame, dropping one whose entity no longer reads the same.

#include "FarEntityScan.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace RadarSpirits {

// The animal named after `prefix` in `text` ("TormentedSpiritofthe" + "WolfVivid" -> "Wolf"), or "".
inline std::string AnimalAfter(std::string_view text, std::string_view prefix) {
    static constexpr std::pair<std::string_view, std::string_view> kAnimals[] = {
        {"Wolf", "Wolf"}, {"Cat", "Cat"}, {"Stag", "Stag"}, {"Owl", "Owl"}, {"Primate", "Primate"}, {"Monkey", "Primate"},
        {"Serpent", "Serpent"}, {"Snake", "Serpent"}, {"Bear", "Bear"}, {"Boar", "Boar"}, {"Ox", "Ox"}, {"Fox", "Fox"},
        {"Rabbit", "Rabbit"}, {"Abyss", "Abyss"}, {"Vampire", "Abyss"}};
    auto lower = [](char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); };
    auto startsAt = [&](size_t at, std::string_view word) {
        if (at + word.size() > text.size()) return false;
        for (size_t i = 0; i < word.size(); ++i)
            if (lower(text[at + i]) != lower(word[i])) return false;
        return true;
    };
    for (size_t at = 0; at + prefix.size() <= text.size(); ++at) {
        if (!startsAt(at, prefix)) continue;
        for (const auto& [word, name] : kAnimals)
            if (startsAt(at + prefix.size(), word)) return std::string(name);
    }
    return {};
}

// Every spirit an entity carries: its own (a free one, by path), else those its mods name, in order.
inline std::vector<std::string> SpiritAnimals(std::string_view path, const std::vector<std::string_view>& modIds) {
    std::vector<std::string> out;
    auto add = [&](std::string a) {
        if (!a.empty() && std::find(out.begin(), out.end(), a) == out.end()) out.push_back(std::move(a));
    };
    add(AnimalAfter(path, "TormentedSpiritofthe"));
    if (!out.empty()) return out;
    for (const auto mod : modIds) {
        if (mod.find("Player") != std::string_view::npos) continue;  // the player's own charm
        std::string a = AnimalAfter(mod, "PossessedChest");
        if (a.empty() && (mod.find("Possess") != std::string_view::npos || mod.find("Posess") != std::string_view::npos
                          || mod.find("Touched") != std::string_view::npos))
            a = AnimalAfter(mod, "SpiritOfThe");
        add(std::move(a));
    }
    return out;
}

inline constexpr std::string_view kToken = "{spirit}";

inline bool HasSpiritToken(std::string_view label) { return label.find(kToken) != std::string_view::npos; }

// The label with "{spirit}" replaced by the animals ("Wolf", "Wolf, Owl"), or "Spirit" when unknown.
inline std::string LabelWithSpirits(std::string label, const std::vector<std::string>& animals) {
    const size_t at = label.find(kToken);
    if (at == std::string::npos) return label;
    std::string names;
    for (const auto& a : animals) names += (names.empty() ? "" : ", ") + a;
    label.replace(at, kToken.size(), names.empty() ? std::string("Spirit") : names);
    return label;
}

// Free spirits from the game's awake-entity map, with live positions.
class SpiritTracker {
public:
    static constexpr const char* kTerms = "*TormentedSpirits/TormentedSpiritofthe*";
    struct Spirit {
        uint32_t id = 0;
        uintptr_t address = 0, render = 0;
        uint64_t details = 0;  // the entity's details pointer when found: a different one means a different entity
        std::wstring path;
        float worldX = 0.f, worldY = 0.f, worldZ = 0.f, terrainZ = 0.f;
    };

    static RadarFar::Offsets AwakeOffsets() {
        RadarFar::Offsets o;
        o.sleepingMap = RadarFar::Offsets::kAwakeMap;
        return o;
    }

    // Once a frame in a map. enabled false clears it.
    void Tick(const RadarFar::ReadFn& read, bool enabled, uint64_t areaCounter, const std::function<uintptr_t()>& areaInstance,
              RadarFar::FarEntityScanner::Clock::time_point now, RadarFar::FarEntityScanner::Clock::duration budget) {
        if (!enabled || areaCounter != m_area) {
            m_scan.Reset();
            m_spirits.clear();
            m_area = areaCounter;
            if (!enabled) return;
        }
        m_scan.SetKinds({false, false, kTerms});
        const auto result = m_scan.Tick(read, areaCounter, areaInstance, [] { return std::vector<RadarData::CompiledPattern>{}; },
                                        now, budget);
        if (result == RadarFar::FarEntityScanner::TickResult::Finished) {
            std::vector<Spirit> found;
            for (const auto& f : m_scan.Results()) {
                Spirit s{f.id, f.address, f.renderComponent, 0, f.path, f.worldX, f.worldY, f.worldZ, f.terrainZ};
                if (!read(f.address + 8, &s.details, sizeof(s.details))) continue;
                found.push_back(std::move(s));
            }
            m_spirits = std::move(found);
        }
        Refresh(read);
    }

    void SetOffsets(const RadarFar::Offsets& awake) { m_scan.SetOffsets(awake); }
    const std::vector<Spirit>& Spirits() const { return m_spirits; }
    const RadarFar::PassStats& LastPass() const { return m_scan.Last(); }

    // Each spirit's position now; one whose entity no longer reads the same is gone (it possessed a
    // monster or a chest, or left).
    void Refresh(const RadarFar::ReadFn& read) {
        m_spirits.erase(std::remove_if(m_spirits.begin(), m_spirits.end(),
                                       [&](Spirit& s) {
                                           uint64_t details = 0;
                                           float world[3] = {};
                                           if (!read(s.address + 8, &details, sizeof(details)) || details != s.details
                                               || !s.render || !read(s.render + m_scan.GetOffsets().renderWorld, world, sizeof(world)))
                                               return true;
                                           if (!std::isfinite(world[0]) || !std::isfinite(world[1]) || world[0] < 0.f || world[1] < 0.f)
                                               return true;
                                           s.worldX = world[0];
                                           s.worldY = world[1];
                                           if (std::isfinite(world[2])) s.worldZ = world[2];
                                           return false;
                                       }),
                        m_spirits.end());
    }

private:
    RadarFar::FarEntityScanner m_scan{AwakeOffsets(), std::chrono::seconds(3)};
    std::vector<Spirit> m_spirits;
    uint64_t m_area = UINT64_MAX;
};

}  // namespace RadarSpirits
