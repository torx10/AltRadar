#pragma once

// Keeps map labels from covering each other: each label asks for its place, and one that would lie over
// another drawn this frame moves to the nearest free line above or below. No ImGui here.

#include <array>
#include <vector>

namespace RadarData {

class LabelSpots {
public:
    // Once per map drawn, before its first label.
    void Begin(bool on) {
        m_on = on;
        m_taken.clear();
    }

    // The y to draw a label of this size at. Its own when it is free, or when nothing near it is.
    float Place(float x, float y, float w, float h) {
        if (!m_on || w <= 0.f || h <= 0.f) return y;
        // shortcut: past this many labels the map is unreadable anyway, and the search stays cheap.
        if (m_taken.size() >= 300) return y;
        float at = y;
        for (const int line : std::array{0, 1, -1, 2, -2, 3, -3}) {
            const float tried = y + static_cast<float>(line) * (h + 1.f);
            if (!Free(x, tried, w, h)) continue;
            at = tried;
            break;
        }
        m_taken.push_back({x, at, x + w, at + h});
        return at;
    }

private:
    struct Rect {
        float x0, y0, x1, y1;
    };
    bool Free(float x, float y, float w, float h) const {
        constexpr float kTouch = 2.f;  // letters do not fill their line: this much may overlap
        for (const auto& r : m_taken)
            if (x + w - kTouch > r.x0 && r.x1 - kTouch > x && y + h - kTouch > r.y0 && r.y1 - kTouch > y) return false;
        return true;
    }
    std::vector<Rect> m_taken;
    bool m_on = false;
};

// The map being drawn; labels are only drawn from the draw thread.
inline LabelSpots mapLabels;

}  // namespace RadarData
