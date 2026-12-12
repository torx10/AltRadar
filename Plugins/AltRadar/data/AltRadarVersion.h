#pragma once

// The plugin's version, shown in the settings header and stamped into presets and diagnostic reports.
// Radar.cpp's POEFIXER_PLUGIN_INFO and the README repeat it (the self-test checks they agree).
// X.Y.Z, the host's form (Y and Z one digit each): X is the main version, raised by hand; Y.Z counts
// updates from 00 to 99 and CI raises it on every push that changes the DLL (after X.9.9 comes
// X+1.0.0), so POE2Fixer's GitHub updater sees each one.

namespace AltRadar {

inline constexpr const char* kVersion = "0.9.2";
inline constexpr const char* kVersionLabel = "AltRadar v0.9.2";

} // namespace AltRadar
