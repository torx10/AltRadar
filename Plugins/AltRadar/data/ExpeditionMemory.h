#pragma once

// What the Expedition planner learnt about an area's dig, kept when the player leaves it, so a trip
// to town or the hideout and back keeps the targets' rewards, models and mods (most are only read
// once the player is near) and whether the detonator was pressed.

#include <cmath>
#include <cstddef>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace RadarExpedition {

template <class T>
class AreaMemory {
public:
    static constexpr size_t kAreas = 8;  // a few maps' worth: older ones are long closed

    // An empty key (no area hash from the host) is never kept: two areas could not be told apart.
    void Store(const std::string& key, T value) {
        if (key.empty()) return;
        Take(key);
        if (m_entries.size() >= kAreas) m_entries.erase(m_entries.begin());
        m_entries.emplace_back(key, std::move(value));
    }

    std::optional<T> Take(const std::string& key) {
        for (auto it = m_entries.begin(); it != m_entries.end(); ++it)
            if (it->first == key) {
                T v = std::move(it->second);
                m_entries.erase(it);
                return v;
            }
        return std::nullopt;
    }

    size_t Size() const { return m_entries.size(); }

private:
    std::vector<std::pair<std::string, T>> m_entries;  // oldest first
};

// The area's key: its name with the host's instance hash, which differs between two maps of the
// same name. Empty when the host has no hash.
inline std::string AreaKey(const std::string& name, const std::string& hash) {
    return hash.empty() ? std::string{} : name + "|" + hash;
}

// A remembered target an entity now seen stands for: one not yet seen this visit, of the same kind,
// within a cell. Entity ids normally survive a return to the same instance; this covers them not.
template <class Map, class Kind>
typename Map::iterator RecalledNear(Map& targets, Kind kind, float gx, float gy) {
    for (auto it = targets.begin(); it != targets.end(); ++it) {
        const auto& t = it->second;
        if (!t.seen && t.kind == kind && std::hypot(t.gx - gx, t.gy - gy) <= 1.f) return it;
    }
    return targets.end();
}

}  // namespace RadarExpedition
