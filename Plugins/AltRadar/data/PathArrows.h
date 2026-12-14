#pragma once

// Where to draw direction arrows along a path on screen: every `spacing` pixels, shifted by
// `phase` so that a phase growing with time makes the arrows flow toward the target. Spacing is in
// screen pixels, so the arrows stay evenly spread at any map zoom.

#include <algorithm>
#include <cmath>
#include <utility>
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

// The drawn pieces of a dashed line: `on` pixels drawn, then `off` skipped, from the line's start.
// A dash that turns a corner comes out as two pieces.
inline std::vector<std::pair<Vec2, Vec2>> DashesAlong(const std::vector<Vec2>& line, float on, float off) {
    std::vector<std::pair<Vec2, Vec2>> out;
    if (line.size() < 2 || on <= 0.f) return out;
    const float period = on + std::max(0.f, off);
    float walked = 0.f;  // distance along the line at line[i]
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const float dx = line[i + 1].x - line[i].x, dy = line[i + 1].y - line[i].y;
        const float len = std::sqrt(dx * dx + dy * dy);
        if (len <= 0.f) continue;
        const auto at = [&](float s) { return Vec2{line[i].x + dx * s / len, line[i].y + dy * s / len}; };
        for (float s = 0.f; s < len;) {
            const float inPeriod = std::fmod(walked + s, period);
            // At least a thousandth of a pixel a step, so rounding cannot stall the walk.
            if (inPeriod < on) {
                const float e = std::min(len, s + std::max(on - inPeriod, 1e-3f));
                out.push_back({at(s), at(e)});
                s = e;
            } else {
                s += std::max(period - inPeriod, 1e-3f);
            }
        }
        walked += len;
    }
    return out;
}

// Points every `step` along `line` from its start, up to `maxLength` along it, plus the line's end
// when that is within maxLength. A path drawn on the ground needs them: its waypoints can be 60
// cells apart, and each point takes the terrain height under it.
inline std::vector<Vec2> ResampleAlong(const std::vector<Vec2>& line, float step, float maxLength) {
    std::vector<Vec2> out;
    if (line.empty() || step <= 0.f) return out;
    out.push_back(line[0]);
    float walked = 0.f, next = step;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const float dx = line[i + 1].x - line[i].x, dy = line[i + 1].y - line[i].y;
        const float len = std::sqrt(dx * dx + dy * dy);
        if (len <= 0.f) continue;
        for (; next <= walked + len && next <= maxLength; next += step) {
            const float t = (next - walked) / len;
            out.push_back({line[i].x + dx * t, line[i].y + dy * t});
        }
        walked += len;
        if (walked > maxLength) return out;
    }
    const Vec2 end = line.back();
    if (out.back().x != end.x || out.back().y != end.y) out.push_back(end);
    return out;
}

// A path is hidden once the player is this close to its target (0 = never).
inline bool WithinCells(float ax, float ay, float bx, float by, float cells) {
    const float dx = ax - bx, dy = ay - by;
    return cells > 0.f && dx * dx + dy * dy <= cells * cells;
}

} // namespace RadarPath
