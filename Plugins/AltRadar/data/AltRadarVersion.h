#pragma once

// The plugin's version, shown in the settings header and stamped into presets and diagnostic reports.
// Radar.cpp's POEFIXER_PLUGIN_INFO and the README repeat it (the self-test checks they agree).
// X.Y.Z, the host's form (Y and Z one digit each): X is the main version, raised by hand; Y.Z counts
// updates from 00 to 99 and CI raises it on every push that changes the DLL, so POE2Fixer's GitHub
// updater sees each one. CI never raises X: at X.9.9 it warns and keeps the version.

namespace AltRadar {

inline constexpr const char* kVersion = "0.6.0";
inline constexpr const char* kVersionLabel = "AltRadar v0.6.0";

} // namespace AltRadar
