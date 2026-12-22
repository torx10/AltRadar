#pragma once

// Where a monster is going, from what POE2Fixer reads of it: the target of the skill it is using, else
// the next point of its walking route. How to tell the two apart, and that a monster without the moving
// bit goes nowhere whatever its last route says, is from POEFixer/WhereAreYouGoing.

#include <algorithm>
#include <optional>
#include <vector>

namespace RadarData {

inline constexpr int kActionMoving = 0x80, kActionUsingSkill = 0x800;  // the game's action flags (PoE2 1.0)

struct Heading {
    int x = 0, y = 0;  // grid cell
    bool skill = false;
};
struct HeadingAction {
    bool valid = false;  // false: could not be read, the route alone decides
    int flags = 0;
    int x = 0, y = 0;
};

// Neither where the monster already is, nor further than a real target can be.
inline bool PlausibleHeading(int x, int y, float gx, float gy) {
    if (x <= 0 || y <= 0 || x >= 65535 || y >= 65535) return false;
    const float dx = static_cast<float>(x) - gx, dy = static_cast<float>(y) - gy;
    const float d2 = dx * dx + dy * dy;
    return d2 >= 2.f * 2.f && d2 <= 250.f * 250.f;
}

// `route` is only asked for when it is needed: it is a read of its own. It gives points with X and Y.
template <class Route>
std::optional<Heading> HeadingOf(const HeadingAction& a, float gx, float gy, Route&& route) {
    if (a.valid && (a.flags & kActionUsingSkill) && PlausibleHeading(a.x, a.y, gx, gy)) return Heading{a.x, a.y, true};
    if (a.valid && !(a.flags & kActionMoving)) return std::nullopt;
    for (const auto& n : route())
        if (PlausibleHeading(n.X, n.Y, gx, gy)) return Heading{n.X, n.Y, false};
    return std::nullopt;
}

}  // namespace RadarData
