#pragma once

// Expedition (the dig with the detonator and explosives): what the planner reads, without drawing.
//
// The game facts here are from yokkenUA/RunecraftHelper (a GameHelper2 plugin with no licence: only
// its findings are used, no code) as recorded with their history in immo0815/immo-poe (MIT,
// schema/poe2.offsets.json): the entity paths, the bases of reach and blast radius, the detonator's
// "activated" state, and the explosive controller's place in ServerData. See THIRD_PARTY.md.
//
// Every memory read goes through the host's guarded Memory.Read and is checked before it is
// believed; a wrong offset reads as "not known", never as a number.

#include "QuestLog.h"  // RadarQuest::ReadFn, PlausiblePtr

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace RadarExpedition {

using ReadFn = RadarQuest::ReadFn;

enum class Kind { None, Detonator, Explosive, Marker, Remnant, Monolith };

inline constexpr std::string_view kObjects = "Metadata/MiscellaneousObjects/Expedition/";
inline constexpr std::string_view kMonolith = "Expedition2/Expedition2Encounter";
// For the far-entity scan: a substring each (RadarFar::MatchesAnyTerm, no wildcard).
inline constexpr const char* kFarTerms = "Metadata/MiscellaneousObjects/Expedition/|Expedition2/Expedition2Encounter";

inline Kind KindOf(std::string_view path) {
    path = path.substr(0, path.find('@'));
    if (path.find(kMonolith) != std::string_view::npos) return Kind::Monolith;
    if (path.rfind(kObjects, 0) != 0) return Kind::None;
    const std::string_view name = path.substr(kObjects.size());
    if (name == "ExpeditionDetonator") return Kind::Detonator;
    if (name == "ExpeditionExplosive") return Kind::Explosive;
    if (name == "ExpeditionMarker") return Kind::Marker;
    if (name == "ExpeditionRelic") return Kind::Remnant;
    return Kind::None;
}

// What a buried chest holds, by its marker's map icon (MinimapIcons.dat "RewardChest<Type>").
enum Reward : int { kCurrencyRare, kCurrency, kUnique, kRunes, kGems, kGear, kOther, kRewardCount };
inline constexpr const char* kRewardNames[kRewardCount] = {"Rare currency", "Currency", "Uniques", "Runes",
                                                          "Gems", "Armour and weapons", "Other"};

inline Reward RewardOf(std::string_view icon) {
    constexpr std::string_view prefix = "RewardChest";
    if (icon.rfind(prefix, 0) != 0) return kOther;
    const std::string_view t = icon.substr(prefix.size());
    if (t == "CurrencyRare") return kCurrencyRare;
    if (t == "Currency") return kCurrency;
    if (t == "Unique") return kUnique;
    if (t == "Runes") return kRunes;
    if (t == "Gems") return kGems;
    if (t == "Armour" || t == "Weapons" || t == "Trinkets") return kGear;
    return kOther;
}

// A remnant's mod id, readable: "ExpeditionRelicDownsideMonsterLife2" -> "Downside: Monster Life".
inline std::string ModLabel(std::string_view id) {
    std::string_view rest = id;
    std::string out;
    for (std::string_view pre : {"ExpeditionRelicUpside", "ExpeditionRelicDownside", "ExpeditionRelicModifier",
                                 "ExpeditionRelic"})
        if (rest.rfind(pre, 0) == 0) {
            out = pre == "ExpeditionRelicUpside" ? "Upside: " : pre == "ExpeditionRelicDownside" ? "Downside: " : "";
            rest.remove_prefix(pre.size());
            break;
        }
    while (!rest.empty() && (std::isdigit(static_cast<unsigned char>(rest.back())) || rest.back() == '_')) rest.remove_suffix(1);
    for (size_t i = 0; i < rest.size(); ++i) {
        const char c = rest[i];
        if (i > 0 && std::isupper(static_cast<unsigned char>(c)) && !std::isupper(static_cast<unsigned char>(rest[i - 1])))
            out += ' ';
        out += c;
    }
    return out.empty() ? std::string(id) : out;
}

inline bool IsDownside(std::string_view modId) { return modId.find("Downside") != std::string_view::npos; }

// The area's expedition modifiers (GameService::GetAreaMods stat ids), summed.
struct AreaMods {
    int placementPct = 0;   // map_expedition_maximum_placement_distance_+%
    int radiusPct = 0;      // map_expedition_explosion_radius_+%
    int areaPct = 0;        // map_expedition_explosion_area_of_effect_+%
    int explosivesPct = 0;  // map_expedition_explosives_+%
    bool oneExplosive = false;  // map_expedition_only_one_explosive
    bool logbook = false;       // map_expedition_is_logbook_area

    void Add(std::string_view stat, int value) {
        if (stat == "map_expedition_maximum_placement_distance_+%") placementPct += value;
        else if (stat == "map_expedition_explosion_radius_+%") radiusPct += value;
        else if (stat == "map_expedition_explosion_area_of_effect_+%") areaPct += value;
        else if (stat == "map_expedition_explosives_+%") explosivesPct += value;
        else if (stat == "map_expedition_only_one_explosive") oneExplosive |= value != 0;
        else if (stat == "map_expedition_is_logbook_area") logbook |= value != 0;
    }
};

// A Grand expedition or a Logbook has the longer reach and the larger blast. The engine decides by
// an area-type test nobody has decoded; a Logbook is known by its area, a Grand one by its charge
// total reaching 10 (RunecraftHelper's proxy).
inline constexpr int kGrandChargeThreshold = 10;

struct Physics {
    bool grand = false;
    float reach = 90.f;   // grid cells a charge may be placed from the previous one, along the ground
    float radius = 30.f;  // grid cells a blast uncovers
};

// Bases in grid cells, from the game's own code (RunecraftHelper's disassembly): reach 108 / 90,
// radius 37 / 30, each scaled by its map modifier; an area-of-effect modifier scales the area, so
// the radius by its square root. A real blast reaches a little further (the engine adds to it for
// nearby uncovered ground), so these are the safe, smaller values.
inline Physics PhysicsFor(bool grand, const AreaMods& m) {
    Physics p;
    p.grand = grand;
    p.reach = (grand ? 108.f : 90.f) * std::max(0.1f, 1.f + m.placementPct / 100.f);
    p.radius = (grand ? 37.f : 30.f) * std::max(0.1f, 1.f + m.radiusPct / 100.f)
               * std::sqrt(std::max(0.1f, 1.f + m.areaPct / 100.f));
    return p;
}

// The charge total before the game holds it (its controller exists only once a charge is down):
// 5 on a map, 20 in a Logbook, scaled by the explosives modifier.
// shortcut: the bases are players' counts, not read from the game; the info window marks the total
// "estimated" until the controller resolves, and the plan is redone when it does.
inline int EstimatedCharges(const AreaMods& m) {
    if (m.oneExplosive) return 1;
    const float base = m.logbook ? 20.f : 5.f;
    return std::clamp(static_cast<int>(std::lround(base * (1.f + m.explosivesPct / 100.f))), 1, 64);
}

// The explosive controller hangs off ServerData; its slot has moved with patches (0x2618, 0x2598,
// 0x2730 on 1.0), so a window of ServerData is searched for the object that proves itself: its type
// id 0x33 at +0x30 and a pointer back to this very ServerData at +0x48. Its placement state (a
// one-element container at +0x1E0) holds the map's charge TOTAL as a byte at +0x68 and the placed
// charges' grid points as a vector at +0x40.
struct ControllerOffsets {
    uint32_t scanFrom = 0x2000, scanTo = 0x3000;
    uint32_t typeIdAt = 0x30;
    int32_t typeId = 0x33;
    uint32_t managerAt = 0x48;
    uint32_t placementAt = 0x1E0;
    uint32_t placedVec = 0x40;
    uint32_t totalAt = 0x68;
};

struct Charges {
    bool known = false;  // read from the game's controller
    int total = 0;
    std::vector<std::pair<int, int>> placed;  // grid points, in placement order
    uint32_t slot = 0;   // where in ServerData the controller was found
};

inline Charges ReadCharges(const ReadFn& read, uintptr_t serverData, uint32_t& cachedSlot,
                           const ControllerOffsets& o = {}) {
    Charges c;
    if (!serverData) return c;
    auto ptr = [&](uintptr_t a) -> uint64_t {
        uint64_t v = 0;
        return read(a, &v, sizeof(v)) && RadarQuest::PlausiblePtr(v) ? v : 0;
    };
    auto proves = [&](uint64_t ctl) {
        int32_t type = 0;
        return ctl && read(static_cast<uintptr_t>(ctl + o.typeIdAt), &type, sizeof(type)) && type == o.typeId
               && ptr(static_cast<uintptr_t>(ctl + o.managerAt)) == serverData;
    };
    uint64_t ctl = 0;
    if (cachedSlot && proves(ptr(serverData + cachedSlot))) ctl = ptr(serverData + cachedSlot);
    if (!ctl) {
        cachedSlot = 0;
        std::vector<uint64_t> window((o.scanTo - o.scanFrom) / 8);
        if (!read(serverData + o.scanFrom, window.data(), window.size() * 8)) return c;
        for (size_t i = 0; i < window.size() && !ctl; ++i)
            if (RadarQuest::PlausiblePtr(window[i]) && proves(window[i])) {
                ctl = window[i];
                cachedSlot = o.scanFrom + static_cast<uint32_t>(i * 8);
            }
        if (!ctl) return c;
    }
    const uint64_t state = ptr(static_cast<uintptr_t>(ctl + o.placementAt));
    if (!state || !ptr(static_cast<uintptr_t>(state))) return c;  // the state object starts with its vtable
    uint8_t total = 0;
    if (!read(static_cast<uintptr_t>(state + o.totalAt), &total, 1) || total < 1 || total > 64) return c;
    uint64_t vec[2] = {};
    if (!read(static_cast<uintptr_t>(state + o.placedVec), vec, sizeof(vec))) return c;
    if (vec[0] || vec[1]) {  // { 0, 0 } before the first charge: none placed, not a failed read
        if (!RadarQuest::PlausiblePtr(vec[0]) || vec[1] < vec[0] || (vec[1] - vec[0]) % 8 || vec[1] - vec[0] > 64 * 8)
            return c;
        std::vector<int32_t> pts(static_cast<size_t>((vec[1] - vec[0]) / 4));
        if (!pts.empty() && !read(static_cast<uintptr_t>(vec[0]), pts.data(), pts.size() * 4)) return c;
        for (size_t i = 0; i + 1 < pts.size(); i += 2) c.placed.emplace_back(pts[i], pts[i + 1]);
    }
    c.known = true;
    c.total = total;
    c.slot = cachedSlot;
    return c;
}

} // namespace RadarExpedition
