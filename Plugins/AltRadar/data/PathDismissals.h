#pragma once

// Which paths the player is done with in this area. A path goes once you come within Hide within
// of its end and stays gone when you walk off again; a click in the Paths tab hides or brings back
// any one. A path brought back while you stand at its end stays until you leave and come back.

#include "data/PathArrows.h"

#include <cstdint>
#include <unordered_map>
#include <unordered_set>

namespace RadarPath {

class PathDismissals {
public:
    // A target whose key comes back further than this from where it was hidden is another one (the
    // campaign step's next obelisk, a landmark list that lost an entry before it).
    static constexpr float kSamePlaceCells = 15.f;

    void Reset() {
        m_hidden.clear();
        m_shownNear.clear();
    }

    // Each update, for each target: `atEnd` is whether the player is within Hide within of it.
    void Observe(uint64_t key, float gx, float gy, bool atEnd) {
        if (!atEnd) {
            m_shownNear.erase(key);
            return;
        }
        if (!m_shownNear.count(key) && !Hidden(key, gx, gy)) m_hidden[key] = {gx, gy};
    }

    bool Hidden(uint64_t key, float gx, float gy) const {
        const auto it = m_hidden.find(key);
        return it != m_hidden.end() && WithinCells(it->second.x, it->second.y, gx, gy, kSamePlaceCells);
    }

    // The Paths tab's click: hide a shown path, or show a hidden one.
    void Toggle(uint64_t key, float gx, float gy) {
        if (Hidden(key, gx, gy)) {
            m_hidden.erase(key);
            m_shownNear.insert(key);  // dropped by the next Observe unless you stand at its end
        } else {
            m_hidden[key] = {gx, gy};
        }
    }

private:
    struct Place {
        float x = 0.f, y = 0.f;
    };
    std::unordered_map<uint64_t, Place> m_hidden;
    std::unordered_set<uint64_t> m_shownNear;
};

} // namespace RadarPath
