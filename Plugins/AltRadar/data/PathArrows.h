#pragma once

// Where to draw direction arrows along a path on screen: every `spacing` pixels, shifted by
// `phase` so that a phase growing with time makes the arrows flow toward the target. Spacing is in
// screen pixels, so the arrows stay evenly spread at any map zoom.

#include <cmath>
#include <vector>

namespace RadarPath {

struct Vec2 {
    float x = 0.f;
    float y = 0.f;
};

struct Arrow {
    Vec2 pos;
    Vec2 dir;  // unit vector along the path
};

inline std::vector<Arrow> ArrowsAlong(const std::vector<Vec2>& line, float spacing, float phase) {
    std::vector<Arrow> out;
    if (line.size() < 2 || spacing <= 0.f) return out;
    float next = std::fmod(phase, spacing);  // distance along the line of the next arrow
    if (next < 0.f) next += spacing;
    float walked = 0.f;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const float dx = line[i + 1].x - line[i].x, dy = line[i + 1].y - line[i].y;
        const float len = std::sqrt(dx * dx + dy * dy);
        if (len <= 0.f) continue;
        for (; next <= walked + len; next += spacing) {
            const float t = (next - walked) / len;
            out.push_back({{line[i].x + dx * t, line[i].y + dy * t}, {dx / len, dy / len}});
        }
        walked += len;
    }
    return out;
}

} // namespace RadarPath
