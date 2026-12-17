> **AltRadar fork.** The AltRadar plugin lives in [`Plugins/AltRadar/`](Plugins/AltRadar/README.md)
> and builds from `AltRadar.sln`. Everything else is kept identical to upstream
> [POEFixer/Radar](https://github.com/POEFixer/Radar), so syncing is just
> `git fetch upstream && git merge upstream/master`.

# Radar — POE2Fixer Plugin SDK Example

Current version: 1.0.8

Requires POE2Fixer 364 or newer.

Minimal radar overlay plugin demonstrating the v6 Plugin SDK. Draws
monsters / NPCs / chests / area transitions and the walkable map onto
the in-game large map.

## What It Does

Hooks into POE2Fixer's plugin system. When enabled, it draws colored
dots on the in-game large map for nearby entities, plus a translucent
walkable-tile overlay. Per-rarity monster colors, NPCs, chests
(closed vs opened), and area transitions are configurable from the
Plugins settings tab inside POE2Fixer.

### Misc tab

- **Snipe timing bar**: while you channel Snipe, a cast bar fills towards the Perfect Timing
  window. Snipe's attack time is the time to a perfect release, so the window moves with your
  attack speed: the bar takes the skill's attack speed from the game when it has evaluated it, and
  otherwise measures it from Snipe's end animation after each shot (133% of the attack time), so it
  follows attack speed changes one shot late. It knows the channel by Snipe's animation (SnipeChannel), and after each release the game's
  own end animation (SnipeChannelEndPerfect or SnipeChannelEnd) says whether it was perfect; those
  verdicts place the window, so it lines up with the game after a few shots. "Read the window from
  the game" (on by default) goes further: while you channel, it reads the game's own Perfect Timing
  state, so the window jumps to the exact moment the game opens it and ends when the game closes it,
  and each shot places the next ones exactly (state layout as documented by the PerfectRelease
  plugin). It finds where the game keeps this on your first channel of each session. Size, rounding, colours, text, fade,
  towns and hideouts, and its place (above your character or fixed on screen) are set on the tab,
  with a live preview. Unlock it to drag it where you want, then right-click to lock it. "Record to
  logs/snipe_timing.csv" logs each channel, release and verdict.
  "Find the attack speed in memory" (Timing section) looks for where the game keeps the attack
  speed, so the bar follows a change the moment a channel starts: tick it and fire about six Snipes
  (standing still, each shot finishing) at two or more attack speeds, e.g. plain, with a speed
  flask, then plain. Once a value has kept in step over 5 shots at two speeds the bar uses it (the
  attack time reads "memory") and remembers it between sessions; it checks every shot against the
  end animation and drops the value if it drifts. Candidates are listed in logs/snipe_memory.txt.

## Install

Install it from POE2Fixer → Plugins → Plugin Manager (one click, updates included), or download `Radar.zip` from [Releases](https://github.com/POEFixer/Radar/releases/latest) and extract it into the POE2Fixer folder (it creates `Plugins\Radar\`). Then enable the plugin in the Plugins tab.

## Build from source

This repository is the plugin folder from the POE2Fixer source tree (`Plugins/Radar/`) together with the host files it compiles against, kept at the same relative paths:

- `POEFixer/plugin_sdk/` - the POE2Fixer Plugin SDK v6 headers (`PluginAbi.h`, `PluginSDK.h`)
- `POEFixer/imgui/` - the Dear ImGui sources the DLL compiles against
- `tools/plugin_i18n/gen.py` - the translation tool: after editing `Plugins/Radar/lang/en.json` run `python tools/plugin_i18n/gen.py Plugins/Radar` (it rewrites the embedded English header); `--gate` checks every language file and the keys the sources use

1. Install Visual Studio 2022 with the "Desktop development with C++" workload (MSVC v143, Windows 10/11 SDK).
2. Open `Radar.sln`, select **Release | x64** and build the solution.
3. The plugin is written to `x64\Release\Plugins\Radar\Radar.dll` (Release builds carry no debug information, see `Directory.Build.targets`).
4. Copy `Radar.dll` into `Plugins\Radar\` next to the POE2Fixer executable, together with `Plugins\Radar\lang` from this repository (same folder names).
