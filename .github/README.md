# Alt Radar

A radar overlay for **Path of Exile 2**, as a plugin for [POE2Fixer](https://github.com/POEFixer). It draws the
walkable map, monsters, chests, landmarks and league encounters on the minimap and the large map, and the walking route
to whatever you choose.

## Install

1. In POE2Fixer, open **Add from GitHub**.
2. Paste `https://github.com/torx10/AltRadar` and press **Add**.
3. Enable **Alt Radar** in the Plugins tab.

POE2Fixer offers new versions as they come out. What changed is in the
[releases](https://github.com/torx10/AltRadar/releases). Building it yourself:
[Build](../Plugins/AltRadar/README.md#build).

## What it does

| Tab | What you get |
|---|---|
| **Map** | The terrain, marker sizes, player names, edge arrows, when the radar hides, and far chests and rares (experimental) |
| **Markers** | What is drawn and how: monsters, strongboxes, dangerous rare modifiers, Azmeri spirits, league encounters. See what is around you and show, hide or path to it. Valuable ground items by price |
| **Landmarks** | Bosses, exits, quest places and rooms for every campaign area and endgame map; add your own |
| **Paths** | The walking route to landmarks, exits, encounters and drops, on both maps and on the ground |
| **Leagues** | What the map contains as you enter it, where its Breach, supply chests and Abyss pits should be, the order of Incursion crystals, an Expedition planner, Runeshape weights, Azmeri wisps and a route through them |
| **Campaign** | A step-by-step guide through Acts 1–6 that follows your quest log, with paths and permanent rewards (off by default) |
| **Misc** | A timing bar for Snipe |
| **Setup** | Hotkeys, presets, the look, and diagnostics |

Every option has a tooltip. The [full guide](../Plugins/AltRadar/README.md) goes through each tab.

## Something not right?

- **After a game patch**, update POE2Fixer first, then Alt Radar. Features that read the game by themselves check
  their own readings, find small changes again, and switch off what they cannot find.
- **Setup > Diagnostics > Copy full report** makes one text of what the radar sees and why something is off. It
  holds no character name.

## This repository

Alt Radar is a fork of [POEFixer/Radar](https://github.com/POEFixer/Radar) and lives in
[`Plugins/AltRadar/`](../Plugins/AltRadar). Everything else, the README in the root folder included, belongs to the
original Radar and is kept as it is there, so that its updates merge cleanly. Outside sources are listed in
[THIRD_PARTY.md](../Plugins/AltRadar/THIRD_PARTY.md).
