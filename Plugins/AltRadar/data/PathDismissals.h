#pragma once

// Which paths the player is done with in this area. A path goes once you come within Hide within
// of its end and stays gone when you walk off again; a click in the Paths tab hides or brings back
// any one. A path brought back while you stand at its end stays until you leave and come back.
// Kept per area, so a trip to town or the hideout and back does not bring the done ones back.

#include "data/ExpeditionMemory.h"
#include "data/PathArrows.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace RadarPath {

class PathDismissals {
public:
    // A target whose key comes back further than this from where it was hidden is another one (the
    // campaign step's next obelisk, a landmark list that lost an entry before it).
    static constexpr float kSamePlaceCells = 15.f;

    void Reset() {
        m_now = {};
        m_area.clear();
        m_memory = {};
    }

    // Call with the area's key (RadarExpedition::AreaKey) before Observe: switching areas puts the last
    // one's away and brings this one's back. With no key (no area hash from the host) nothing can be
    // kept, and a new walkable grid stands for a new area.
    void Enter(const std::string& areaKey, bool newGrid) {
        if (areaKey == m_area) {
            if (areaKey.empty() && newGrid) m_now = {};
            return;
        }
        m_memory.Store(m_area, std::move(m_now));
        m_now = {};
        m_area = areaKey;
        if (auto back = m_memory.Take(areaKey)) m_now = std::move(*back);
    }

    // Each update, for each target: `atEnd` is whether the player is within Hide within of it.
    void Observe(uint64_t key, float gx, float gy, bool atEnd) {
        if (!atEnd) {
            m_now.shownNear.erase(key);
            return;
        }
        if (!m_now.shownNear.count(key) && !Hidden(key, gx, gy)) m_now.hidden[key] = {gx, gy};
    }

    bool Hidden(uint64_t key, float gx, float gy) const {
        const auto it = m_now.hidden.find(key);
        return it != m_now.hidden.end() && WithinCells(it->second.x, it->second.y, gx, gy, kSamePlaceCells);
    }

    // The Paths tab's click: hide a shown path, or show a hidden one.
    void Toggle(uint64_t key, float gx, float gy) {
        if (Hidden(key, gx, gy)) {
            m_now.hidden.erase(key);
            m_now.shownNear.insert(key);  // dropped by the next Observe unless you stand at its end
        } else {
            m_now.hidden[key] = {gx, gy};
        }
    }

private:
    struct Place {
        float x = 0.f, y = 0.f;
    };
    struct Area {
        std::unordered_map<uint64_t, Place> hidden;
        std::unordered_set<uint64_t> shownNear;
    };
    Area m_now;
    std::string m_area;
    RadarExpedition::AreaMemory<Area> m_memory;
};

} // namespace RadarPath
