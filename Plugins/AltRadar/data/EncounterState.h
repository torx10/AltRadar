#pragma once

// Whether a league encounter (Ritual, Breach, Abyss, a Waygate's rooms, ...) is finished, and what a
// marker rule does with it then (DisplayRule::encounter): show it dimmed with no path, or hide it.
//
// The game says so itself: it swaps the object's minimap icon for a finished one. MinimapIcons.dat
// (PoE2 1.0.0.5.2) pairs RitualRune with RitualRuneFinished, IncursionArchitectActive with
// IncursionArchitectInactive, AbyssPitActive with AbyssPitInactive, DeliriumShard...Active with
// ...Deactive, ConquerorsEncounter with ConquerorsEncounterInactive, and has IncursionEncounterComplete.
// So an icon id that ends in Finished, Inactive, Deactive or Complete is a finished encounter.
//
// Finished ones are remembered for the area (by rule, path and spot), so a trip to the hideout and
// back, after which the game may stream the object in again before its icon, keeps them finished.

#include "data/ExpeditionMemory.h"  // AreaMemory

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>
#include <unordered_set>

namespace RadarData {

enum class WhenDone { Keep, Dim, Hide };

// DisplayRule::encounter: "" keeps the marker as it is, "Dim" dims it and drops its path, "Hide" hides it.
inline WhenDone WhenDoneOf(std::string_view encounter) {
    auto is = [&](std::string_view w) {
        if (encounter.size() != w.size()) return false;
        for (size_t i = 0; i < w.size(); ++i)
            if (std::tolower(static_cast<unsigned char>(encounter[i])) != std::tolower(static_cast<unsigned char>(w[i]))) return false;
        return true;
    };
    return is("Dim") ? WhenDone::Dim : is("Hide") ? WhenDone::Hide : WhenDone::Keep;
}

inline bool EndsWithNoCase(std::string_view s, std::string_view tail) {
    if (tail.size() > s.size()) return false;
    for (size_t i = 0; i < tail.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(s[s.size() - tail.size() + i]))
            != std::tolower(static_cast<unsigned char>(tail[i])))
            return false;
    return true;
}

// The game's minimap icon for a finished encounter (see above).
inline bool IsFinishedIcon(std::string_view iconId) {
    return EndsWithNoCase(iconId, "Finished") || EndsWithNoCase(iconId, "Inactive") || EndsWithNoCase(iconId, "Deactive")
           || EndsWithNoCase(iconId, "Complete");
}

// A dimmed marker: a quarter of its alpha, in grey.
inline unsigned DimmedColor(unsigned rgba) {
    const unsigned r = rgba & 0xFFu, g = (rgba >> 8) & 0xFFu, b = (rgba >> 16) & 0xFFu, a = (rgba >> 24) & 0xFFu;
    const unsigned grey = (r * 3 + g * 6 + b) / 10;
    const unsigned mixed = (grey + 160u) / 2u;  // lighter, so it still reads on a dark map
    return mixed | (mixed << 8) | (mixed << 16) | (std::max(40u, a / 2u) << 24);
}

// The finished encounters of the current area, kept across a trip out and back.
class EncounterMemory {
public:
    // Call with the area's key (RadarExpedition::AreaKey) on every rebuild; switching areas puts the
    // last one's away and brings this one's back.
    void Enter(const std::string& areaKey) {
        if (areaKey == m_area) return;
        if (!m_area.empty()) m_memory.Store(m_area, std::move(m_finished));
        m_finished.clear();
        m_area = areaKey;
        if (auto back = m_memory.Take(areaKey)) m_finished = std::move(*back);
    }
    static std::string KeyOf(std::string_view ruleId, std::string_view path, float gx, float gy) {
        std::string key(ruleId);
        key += '|';
        key += path;
        key += '|';
        key += std::to_string(static_cast<long>(std::lround(gx / 4.f)));  // within a few cells is the same object
        key += ',';
        key += std::to_string(static_cast<long>(std::lround(gy / 4.f)));
        return key;
    }
    void MarkFinished(const std::string& key) { m_finished.insert(key); }
    bool Finished(const std::string& key) const { return m_finished.count(key) != 0; }
    size_t Count() const { return m_finished.size(); }

private:
    std::string m_area;
    std::unordered_set<std::string> m_finished;
    RadarExpedition::AreaMemory<std::unordered_set<std::string>> m_memory;
};

}  // namespace RadarData
