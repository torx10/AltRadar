#pragma once

// Why the radar is not drawing right now, for the status line above the settings tabs. Mirrors
// the checks DrawUI and RadarOverlay::ShouldDraw make, in the order they make them.

namespace RadarData::Status {

enum class Hidden { None, Off, Hotkey, NotInGame, Paused, Background, Town, TownPathsOnly, Panel };

struct RadarState {
    bool enabled = true;     // Show the radar
    bool hotkeyHidden = false;
    bool inGame = true;      // attached and in game
    bool paused = false, hideWhenPaused = true;
    bool foreground = true, hideInBackground = false;
    bool town = false, hideInTown = true, pathsInTown = false;
    bool panel = false;      // a large game panel covers the map (as of the last drawn frame)
};

inline Hidden WhyHidden(const RadarState& s) {
    if (!s.enabled) return Hidden::Off;
    if (s.hotkeyHidden) return Hidden::Hotkey;
    if (!s.inGame) return Hidden::NotInGame;
    if (s.hideInTown && s.town) return s.pathsInTown ? Hidden::TownPathsOnly : Hidden::Town;
    if (s.hideWhenPaused && s.paused) return Hidden::Paused;
    if (s.hideInBackground && !s.foreground) return Hidden::Background;
    if (s.panel) return Hidden::Panel;
    return Hidden::None;
}

} // namespace RadarData::Status
