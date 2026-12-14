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

// The part of a screen rectangle anything is drawn in. Pieces outside it are not emitted, which keeps
// the work bounded however far a projected point lands (a ground point near the camera can project
// thousands of screen widths away, and a dash every few pixels along that would flood the draw list).
struct View {
    float minX = -1e9f, minY = -1e9f, maxX = 1e9f, maxY = 1e9f;
};

// The share [t0, t1] of segment a->b inside the view (Liang-Barsky); false when none of it is, or
// when a coordinate is not finite.
inline bool InsideShare(Vec2 a, Vec2 b, const View& v, double& t0, double& t1) {
    if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(b.x) || !std::isfinite(b.y)) return false;
    t0 = 0.0;
    t1 = 1.0;
    const double dx = static_cast<double>(b.x) - a.x, dy = static_cast<double>(b.y) - a.y;
    const double p[4] = {-dx, dx, -dy, dy};
    const double q[4] = {static_cast<double>(a.x) - v.minX, v.maxX - static_cast<double>(a.x),
                         static_cast<double>(a.y) - v.minY, v.maxY - static_cast<double>(a.y)};
    for (int i = 0; i < 4; ++i) {
        if (p[i] == 0.0) {
            if (q[i] < 0.0) return false;
            continue;
        }
        const double r = q[i] / p[i];
        if (p[i] < 0.0) t0 = std::max(t0, r);
        else t1 = std::min(t1, r);
    }
    return t0 <= t1;
}

// The first value of base + k * period (k a whole number) at or after `at`.
inline double NextOnGrid(double base, double period, double at) {
    return base + std::ceil((at - base) / period) * period;
}

inline std::vector<Arrow> ArrowsAlong(const std::vector<Vec2>& line, float spacing, float phase, const View& view = {}) {
    std::vector<Arrow> out;
    if (line.size() < 2 || !(spacing > 0.f)) return out;
    double base = std::fmod(static_cast<double>(phase), static_cast<double>(spacing));  // distance of the first arrow
    if (base < 0.0) base += spacing;
    double walked = 0.0, last = -1e300;  // the last arrow's distance: one on a corner is not drawn twice
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        double t0 = 0.0, t1 = 0.0;
        const bool inside = InsideShare(line[i], line[i + 1], view, t0, t1);
        const double dx = static_cast<double>(line[i + 1].x) - line[i].x, dy = static_cast<double>(line[i + 1].y) - line[i].y;
        const double len = std::sqrt(dx * dx + dy * dy);
        if (!std::isfinite(len)) break;  // nothing after a point at infinity is placed right
        if (len <= 0.0) continue;
        if (inside)
            for (double at = NextOnGrid(base, spacing, walked + t0 * len); at <= walked + t1 * len; at += spacing) {
                if (at < last + spacing * 0.5) continue;
                last = at;
                const double t = (at - walked) / len;
                out.push_back({{static_cast<float>(line[i].x + dx * t), static_cast<float>(line[i].y + dy * t)},
                               {static_cast<float>(dx / len), static_cast<float>(dy / len)}});
            }
        walked += len;
    }
    return out;
}

// The drawn pieces of a dashed line: `on` pixels drawn, then `off` skipped, from the line's start.
// A dash that turns a corner comes out as two pieces; one crossing the view's edge is cut there.
inline std::vector<std::pair<Vec2, Vec2>> DashesAlong(const std::vector<Vec2>& line, float on, float off,
                                                      const View& view = {}) {
    std::vector<std::pair<Vec2, Vec2>> out;
    if (line.size() < 2 || !(on > 0.f)) return out;
    const double period = static_cast<double>(on) + std::max(0.0, static_cast<double>(off));
    double walked = 0.0;  // distance along the line at line[i]
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        double t0 = 0.0, t1 = 0.0;
        const bool inside = InsideShare(line[i], line[i + 1], view, t0, t1);
        const double dx = static_cast<double>(line[i + 1].x) - line[i].x, dy = static_cast<double>(line[i + 1].y) - line[i].y;
        const double len = std::sqrt(dx * dx + dy * dy);
        if (!std::isfinite(len)) break;
        if (len <= 0.0) continue;
        if (inside) {
            const auto at = [&](double s) {
                return Vec2{static_cast<float>(line[i].x + dx * s / len), static_cast<float>(line[i].y + dy * s / len)};
            };
            const double from = t0 * len, to = t1 * len;
            // Each dash starts on the period grid; the one already running at `from` is cut there.
            for (double start = NextOnGrid(0.0, period, walked + from) - period; start < walked + to; start += period) {
                const double a = std::max(start - walked, from), b = std::min(start + on - walked, to);
                if (b > a) out.push_back({at(a), at(b)});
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
