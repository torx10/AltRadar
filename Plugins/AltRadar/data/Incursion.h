#pragma once

// The Incursion encounter in a map: crystals on pedestals around an altar, activated one after another,
// and the workbenches of the Temple. How the crystals say which is next (SquirrelRat/IncursionHelper-PoE2):
// their state machine has "activated", 0 or the crystal's place in the order they were done, and "queued",
// 0 or the place of the crystal this one follows. The altar's "open" is above 0 once it is done.
//
// POE2Fixer gives a state machine's values by index but not the states' names, so the names are read from
// the component's definition (GameHelper2's layout) and only count when they are readable text and hold
// the ones looked for; a definition pointer moved by a patch is looked for close by.

#include "data/QuestLog.h"  // ReadFn, PlausiblePtr

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace RadarIncursion {

using ReadFn = RadarQuest::ReadFn;

// The crystal's number, 1 and up; 0 when the path is not one.
inline int PedestalNumber(std::string_view path) {
    constexpr std::string_view kCrystal = "LeagueIncursionNew/IncursionPedestalCrystal_";
    const size_t at = path.find(kCrystal);
    if (at == std::string_view::npos) return 0;
    int n = 0;
    for (const char c : path.substr(at + kCrystal.size())) {
        if (c < '0' || c > '9') break;
        n = n * 10 + (c - '0');
        if (n > 99) return 0;
    }
    return n;
}
inline bool IsAltar(std::string_view path) { return path.find("IncursionPedestalEncounter") != std::string_view::npos; }

struct Bench {
    std::string_view suffix;
    const char* does;
};
inline constexpr Bench kBenches[] = {
    {"ExtractAllSocketables", "Take out augments (destroys item)"},
    {"WeaponOrArmourQualityLow", "Quality"},
    {"WeaponOrArmourQualityMid", "Quality, more"},
    {"WeaponOrArmourQualityHigh", "Quality over 20% (may corrupt)"},
    {"WeaponOrArmourQualityHighMultiple", "Quality over 20%, several (may corrupt)"},
    {"ForgingMechanism", "Add a socket"},
    {"GemQualityLow", "Gem quality"},
    {"GemQualityMid", "Gem quality, more"},
    {"GemSockets", "3 support sockets on a gem"},
    {"DoubleCorruptGem", "Change a corrupted gem"},
    {"CorruptTablet", "Change a tablet (may destroy)"},
    {"MutateUnique", "Reroll a corrupted unique"},
    {"ModifySoulcore", "Change a soul core (may destroy)"},
    {"ModifySoulcoreAlchemyLab", "Make rare, 4 modifiers"},
    {"Doctor", "Corrupt an item"},
    {"CampaignCurrency", "Add a modifier to a rare"},
    {"Regal", "Magic to rare"},
    {"CorruptionInstiller", "Change corrupted gear or a jewel"},
};
// What a Temple workbench does; null for anything else.
inline const char* BenchDoes(std::string_view path) {
    constexpr std::string_view kBench = "LeagueIncursionNew/IncursionBench";
    const size_t at = path.find(kBench);
    if (at == std::string_view::npos) return nullptr;
    const std::string_view suffix = path.substr(at + kBench.size());
    for (const auto& b : kBenches)
        if (b.suffix == suffix) return b.does;
    return nullptr;
}

inline constexpr uint32_t kDefinitionOffset = 0x158;  // StateMachine component: its states' definition
inline constexpr uint32_t kDefinitionStates = 0x10;   // definition: the array of states
inline constexpr uint32_t kStateStride = 0xC0;        // one state, its name (std::string) first

// The names behind one definition pointer; empty when any is not a name.
inline std::vector<std::string> NamesAt(const ReadFn& read, uintptr_t pointerAt, int count) {
    uint64_t definition = 0, states = 0;
    if (!read(pointerAt, &definition, 8) || !RadarQuest::PlausiblePtr(definition)
        || !read(static_cast<uintptr_t>(definition) + kDefinitionStates, &states, 8) || !RadarQuest::PlausiblePtr(states))
        return {};
    std::vector<std::string> out;
    for (int i = 0; i < count; ++i) {
        uint8_t s[0x20] = {};
        if (!read(static_cast<uintptr_t>(states) + static_cast<uintptr_t>(i) * kStateStride, s, sizeof(s))) return {};
        uint64_t size = 0, capacity = 0;
        std::memcpy(&size, s + 0x10, 8);
        std::memcpy(&capacity, s + 0x18, 8);
        if (size == 0 || size > 64 || capacity < size) return {};
        std::string name(static_cast<size_t>(size), '\0');
        if (capacity < 16) {
            std::memcpy(name.data(), s, name.size());
        } else {
            uint64_t p = 0;
            std::memcpy(&p, s, 8);
            if (!RadarQuest::PlausiblePtr(p) || !read(static_cast<uintptr_t>(p), name.data(), name.size())) return {};
        }
        for (const char c : name)
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) return {};
        out.push_back(std::move(name));
    }
    return out;
}

// A state machine's state names, which must hold all of `wanted`; empty when they cannot be found.
inline std::vector<std::string> StateNames(const ReadFn& read, uintptr_t component, int count,
                                           std::initializer_list<std::string_view> wanted) {
    if (!read || !component || count <= 0 || count > 64) return {};
    const auto good = [&](const std::vector<std::string>& names) {
        return !names.empty() && std::all_of(wanted.begin(), wanted.end(), [&](std::string_view w) {
            return std::find(names.begin(), names.end(), w) != names.end();
        });
    };
    for (int step = 0; step <= 8; ++step)
        for (const int side : {1, -1}) {
            if (step == 0 && side < 0) continue;
            auto names = NamesAt(read, component + kDefinitionOffset + static_cast<intptr_t>(side) * step * 8, count);
            if (good(names)) return names;
        }
    return {};
}

struct Pedestal {
    int number = 0;
    float gx = 0.f, gy = 0.f, tz = 0.f;
    bool known = false;  // its states could be read
    int64_t activated = 0, queued = 0;
};

struct Progress {
    int done = 0, total = 0;
    int next = 0;  // the crystal's number; 0 when it cannot be told
    bool known = false;
    bool Complete() const { return known && total > 0 && done == total; }
};

inline Progress Work(const std::vector<Pedestal>& pedestals) {
    Progress p;
    int64_t last = 0;
    for (const auto& c : pedestals) {
        p.total = std::max(p.total, c.number);  // numbered 1 and up, so one not seen yet still counts
        p.known |= c.known;
        if (c.activated > 0) ++p.done;
        last = std::max(last, c.activated);
    }
    int queued = 0, only = 0;
    for (const auto& c : pedestals) {
        if (c.activated > 0 || c.queued <= 0) continue;
        ++queued;
        only = c.number;
        if (last > 0 && c.queued == last) p.next = c.number;
    }
    if (p.next == 0 && queued == 1) p.next = only;
    return p;
}

// "Incursion 2/6", "Incursion open"; empty when nothing is known of it.
inline std::string Line(const Progress& p, bool open) {
    if (open) return "Incursion open";
    if (!p.known || p.total == 0) return {};
    return "Incursion " + std::to_string(p.done) + "/" + std::to_string(p.total);
}

}  // namespace RadarIncursion
