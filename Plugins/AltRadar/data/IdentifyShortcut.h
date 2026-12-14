#pragma once

// Shift picks "Identify Items" in an NPC's dialogue (RadarConfig::ShiftIdentifies, off by default):
// the Hooded One in every act, Doryani, Balbala and some hideout traders offer it (PoE2 1.0 NPCTalk).
// One click per Shift press: the option is searched for while Shift is held, an NPC is close and the
// game's own window is in front, and clicked once; Shift must be let go before it clicks again.
// No SDK and no Win32 here: ui/RadarUiHotkeys.h finds the option and clicks; tests drive it directly.

#include <chrono>
#include <functional>
#include <optional>

namespace RadarData::IdentifyShortcut {

// shortcut: the English client's text (NPCTalk.DialogueOption), so other languages never match;
// read the game's own string from the dialogue when a player on another language wants this.
inline constexpr const char* kOptionText = "Identify Items";
// A dialogue stays open only next to its NPC; the walk from the edge of this is a few steps.
inline constexpr float kNpcRange = 40.f;  // grid units
// Each search walks the open UI (a host call): a few a second is quick enough for a held key.
inline constexpr std::chrono::milliseconds kSearchEvery{200};

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
};
struct Point {
    float x = 0, y = 0;
};

// Radar.cpp plugs in Win32: whether the game's own window is in front, and a left click at a point
// of its client area. Unset (the tests, the test host), nothing is ever clicked.
struct Input {
    std::function<bool()> gameInFront;
    std::function<void(Point)> click;
};
inline Input& InputSource() {
    static Input input;
    return input;
}

class Trigger {
public:
    // Once a frame. ready: the game's window is in front, chat is closed and no host automation runs.
    // npcNear() and find() (the visible option's rect, if any) run only while a search is due.
    // Returns where to click, at most once a press.
    template <class NpcNear, class Find>
    std::optional<Point> Update(bool shiftDown, bool ready, std::chrono::steady_clock::time_point now, NpcNear&& npcNear,
                                Find&& find) {
        if (!shiftDown) {
            m_armed = true;
            return std::nullopt;
        }
        if (!m_armed || !ready || now - m_lastSearch < kSearchEvery) return std::nullopt;
        m_lastSearch = now;
        if (!npcNear()) return std::nullopt;
        const std::optional<Rect> r = find();
        if (!r || !(r->w > 0.f) || !(r->h > 0.f)) return std::nullopt;
        m_armed = false;
        return Point{r->x + r->w * 0.5f, r->y + r->h * 0.5f};
    }

private:
    bool m_armed = true;
    std::chrono::steady_clock::time_point m_lastSearch{};
};

}  // namespace RadarData::IdentifyShortcut
