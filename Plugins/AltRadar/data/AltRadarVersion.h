#pragma once

// The plugin's version, shown in the settings header and stamped into presets and diagnostic reports.
// Radar.cpp's POEFIXER_PLUGIN_INFO and the README repeat it (the self-test checks they agree).
//   0.9.x  feature-complete, waiting on the in-game check; 1.0.0 once that passes.
//   After 1.0: patch for fixes, minor for features, major when old settings no longer carry over.

namespace AltRadar {

inline constexpr const char* kVersion = "0.9.1";
inline constexpr const char* kVersionLabel = "AltRadar v0.9.1";

} // namespace AltRadar
