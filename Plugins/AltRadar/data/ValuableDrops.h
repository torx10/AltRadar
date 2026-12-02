#pragma once

// Valuable drops: which ground items get a marker, from their price (POE2Fixer's shared poe2scout
// prices, looked up once per item) against the player's threshold, "X Exalted" or "X Divine".
// Ten times the threshold is the top tier. Uniques can be marked whatever their price. No SDK
// here: render/DropMarkers.h reads the items and draws.

#include <cstdio>
#include <string>

namespace RadarData::Drops {

enum Unit : int { kExalted = 0, kDivine = 1 };
inline constexpr const char* kUnitNames[] = {"Exalted", "Divine"};

/// One ground item as read from the game: once for its name and rarity, once more for its
/// price when the host's prices are loaded.
struct Item {
    bool basicsRead = false;
    bool priceRead = false;
    bool priced = false;   // the price database knows it
    bool unique = false;
    float exalt = 0.f;     // the whole stack
    float divine = 0.f;
    std::string name;      // English when the host gave it, else as the game shows it
};

enum class Tier : int { None, Unique, Valuable, Top };

/// Which marker an item gets for a threshold of `minValue` in `unit`.
inline Tier TierOf(const Item& it, float minValue, int unit, bool allUniques) {
    const float value = unit == kDivine ? it.divine : it.exalt;
    if (it.priced && minValue > 0.f && value >= minValue * 10.f) return Tier::Top;
    if (it.priced && value >= minValue) return Tier::Valuable;
    if (it.unique && allUniques) return Tier::Unique;
    return Tier::None;
}

inline float ValueIn(const Item& it, int unit) { return unit == kDivine ? it.divine : it.exalt; }

/// "1.5 div", "12 ex": whole numbers from 10 up.
inline std::string ValueText(float value, int unit) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), value >= 10.f ? "%.0f %s" : "%.1f %s", value, unit == kDivine ? "div" : "ex");
    return buf;
}

/// "Divine Orb  1.0 div", or the name alone when the item has no price.
inline std::string Label(const Item& it, int unit) {
    return it.priced ? it.name + "  " + ValueText(ValueIn(it, unit), unit) : it.name;
}

} // namespace RadarData::Drops
