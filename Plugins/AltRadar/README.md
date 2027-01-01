# Alt Radar: the full guide

Everything Alt Radar does, tab by tab. For a short overview and how to install it, see the
[front page](../../.github/README.md).

Current version: **AltRadar v1.1.4**. CI raises it with every update.
After 1.0: patch versions for fixes, minor for features, major when old settings no longer carry over.

- [Map](#map) · [Markers](#markers) · [Landmarks](#landmarks) · [Paths](#paths) · [Leagues](#leagues) ·
  [Campaign](#campaign) · [Misc](#misc) · [Setup](#setup)
- [Game panels and windows](#game-panels-and-windows) · [What it reads from the game](#what-it-reads-from-the-game)
- [Install and files](#install-and-files) · [Performance](#performance) · [SDK](#sdk) · [Build](#build)

## Settings

Open the Plugins tab → **Alt Radar**. Each tab is a page of cards, with a "?" or tooltip on anything not obvious. Options
that depend on another are dimmed, and every reset asks first. The line above the tabs says whether the radar is drawing
and, if not, why (off, your hotkey, town, paused, in the background, behind a game panel), the area and its level, and
anything that quietly stops a feature.

### Map

- The radar on or off, a marker size for each map, and edge arrows for marked targets off the map.
- When it hides: towns, pause, alt-tab, large game panels.
- The look of the terrain.
- Player names: character name or "Player", text size, optionally yourself.
- Performance limits.
- **Far chests and rares** (experimental, off by default): strongboxes, magic or better chests, shrines and rare or unique
  monsters from the game's far-entity list, faded because the server is not updating them. Setup → Diagnostics → Far
  entities shows what it found and what it cost.
- **Lines to where rares and bosses are going** (off by default): red to the target of the skill it is using, yellow to where
  it is walking, for the 12 nearest.
- **Keep labels apart**: a name that would cover another moves to the nearest free line.

### Markers

**In this area** lists every kind of monster, chest and object near you: how many there are, whether the map draws it and
which rule decides. Show and Path on a row write your own rule for that kind, in every area; a reset button takes it away.

**Display rules** decide what is drawn and how. Your own come first and can be reordered; the built-in ones follow in groups
(Monsters, Strongboxes and chests, Encounters, Travel and town, Quests and NPCs, Players, Hidden from the map), each with
a count, All on / All off and Names off / Names on. A rule can have:

- **Show label**: its text on the map. Off by default for strongboxes and the rare modifier rules.
- **Path to the nearest**: the PathFinder leads you to the nearest one.
- **When done**: what happens once the game marks a league encounter finished. **Dim** greys it with no path (a Ritual or
  Abyss, by default); **Hide** stops drawing it (a closed Breach). Finished ones stay finished after a trip to your hideout.
- **Hide when underground**: leaves burrowed monsters out; otherwise they are drawn before they come out.
- Conditions on an entity's path, model, modifiers, the buffs a monster has now, and stats. The model is how the Vaal,
  Ezomyte, Ventor's and Etched Beetle strongboxes are told apart. A label can show a buff's stack count or any stat by its
  game Id (`data/StatData.h`).

Marked out of the box:

- **Dangerous rares**: labelled Slow, Drain, Immune or Hazard (Magma Barrier, Shrouded and the Abyss versions included).
- **Amanamu's monsters**: labelled In Void while they cannot be hurt there, so pull them out.
- **Bond rares** in Expedition, which may pass a modifier to another rare when they die.
- **The Abyss spirit**, free or possessing a monster. A possessed monster's label counts its power.
- **Azmeri spirits**, free, inside a monster ("Possessed Owl") or inside a chest, coloured by wisp kind and named by animal.
  POE2Fixer does not hand plugins the free ones, so **Find free Azmeri spirits** (Leagues, on by default) reads them from
  the game's list of nearby entities. A free wisp's label shows its empowerment ("Vivid Wisp +35").

**Valuable drops** marks ground items worth at least an amount you set, in Exalted or Divine, at POE2Fixer's prices (poe2scout,
the league chosen in POE2Fixer) and by what the item is, so any game language works. A diamond, a star at ten times the
amount, uniques in their own colour (optionally every unique), names and values on the large map, and an optional path to
the most valuable. Each item is read once, nearest first, for at most 1 ms per entity update.

**Never drawn** at the bottom lists what is never drawn (`config/targets/ignore.json`): add by pattern or pick from the map.

### Landmarks

- **Here** (the area you are in), **Acts** (areas in campaign order), **Endgame** (maps by name), **Mine** (the ones you
  picked) and **Room targets**. The search looks through every area.
- Each row has the icon, the name, **Draw path**, edit and delete. The game path, size and count are in the tooltip.
- **Room targets** put a marker at the centre of every room whose name matches a pattern, for one area or every area of its
  category, saved in `config/targets/rooms.json`. The Viridian Wildwood's feature rooms are included.

### Paths

- The walking route to everything with Path ticked: landmarks, room targets, marker rules, the best Runeshape, the wisp
  deposits, the campaign step, the most valuable drop.
- **Paths to every exit** adds each exit the radar can see, labelled with where it leads ("To: The Grelwood").
- **Look**: the colour (the target's, one per path, or one for all), the line, its width and opacity, a dark edge, and the
  animated arrows.
- With the large map closed the paths are also drawn on the ground, with a light pillar on each target in view.
- A path is hidden once you are within a set distance of its target, and stays hidden after a trip to town or the hideout.
- A status list shows each target, its distance, and whether a path was found.

### Leagues

**Map content** is a window listing what the map has as you enter it (Breach, Abyss, Ritual, Expedition, Essences, Azmeri
spirit, Delirium, Incursion), from the area's own stats, with a count of the Abyss pits closed. Three previews draw faded
markers before the real thing comes into range:

- **Show where the Breach should be**, from the terrain tiles. "Breach?" on each place when there are a few.
- **Show supply chests from afar**: the Conquerors' supply chests, told by the props around them.
- **Show Abyss pits from afar**, told by the rubble around them. These are guesses, and some will be wrong.

Tick Path on the matching marker rule to be led to them.

**Incursion** numbers the crystals around the altar on both maps: green once done, a gold ring and a line to the next, and
the count at the altar, with an optional path to the next one. In the Temple, the large map says what each workbench does.

**Expedition and Runeshape** has weights on the map, a minimum weight, a path to the best Runeshape and the Expedition marker.
**Mark runes worth carrying** writes Opulent or Power by a monolith that can carry it on to the ones after it. **Rune
weights here** lists each Runeshape in the area with every recipe's weight, rune count and price. The per-rune weights are
set in POE2Fixer (Radar → RuneShape); plugins can read the results but not change them.

**Azmeri wisps** are shown by kind (Vivid, Primal, Wild, Sacred) and sized by deposit, with far deposits in the Wildwood and
Flotsam, a counter window, and a **harvest route** through them (a weight per kind; 0 leaves a kind out).

**The Expedition planner** plans a chain of charges until the detonator is pressed. It looks for a detonator anywhere in the
area, so the whole dig is planned from the start.

- *What it reads*: the charges left, the placement reach and the blast radius with the map's mods, in the game's own
  arithmetic. A blast catches a thing at its edge, so a buried strongbox from further away than a marker.
- *What it aims for*: chests and markers by type, buried and Vaal strongboxes, frozen bosses, Verisium Sentries, frozen
  zealots, caged rares, blast scenery, special relics, remnants and monoliths. Each has a worth you can edit
  (AutoExpedition's by default). Relics and runes that lift later targets are counted for the whole chain.
- *Monoliths*: worth their reward's price, your rune weights and the monsters of their waves. The planner picks each one's
  reward for the whole chain, so a cheaper reward that carries Opulent can win.
- *What it keeps out*: remnants with modifiers you choose to avoid, also through barrels and oil wells a charge sets off.
- *On the maps*: numbered charges, blast discs and the walk between them, and the next charges on the ground.
- *Info window*: charges, reach and the plan.
- *Rewards window*: what the plan uncovers and leaves. **Plan** on a monolith is Auto, Force or Skip. "On map" is what the
  dig's monoliths are worth together, with FARM or SKIP against **Map worth running from**.
- What it learnt of a dig is kept for the last 8 maps.

The rune table comes from the game (`scripts/gen_rune_data.py` after a patch).

### Campaign

Off by default: a guide through Acts 1–6 with the next step in a small window, its rewards and a path to it.

- *The route*: Acts 1–4 follow domistae's 0.5.5 route (via FurkanCodes/POE2Radar), checked against the 1.0 game data, with
  tips for finding the way. Acts 5–6 follow the game's own quest objectives, with about 50 optional places added: the
  free unique in Asala's Dream, the statue puzzle, the chess board, the bells and so on, each with its reward, how to get
  it and a mark on the map, for most as soon as the area loads. They tick themselves off when looted and the mark goes away.
- *Which steps*: the main story only, also side steps worth a reward (the default), or everything. Chapters switch on and
  off. Paths are vermillion for the main story, pink for a reward, grey for skippable steps; all can be changed.
- *Moving on*: by itself and forward only, from the quest flags, the areas and waypoints your character has been to, a boss
  seen dead, or a step you tick. It knows how far you are even on a new install.
- *The path* goes to what the step names (boss, quest object, exit, NPC). In another area it goes to the exit that leads
  there, or to a waypoint when one further along has been visited. In Acts 5–6, main objectives that name no one ("Reach
  the Gate", "Follow Cedrus") lead to the landmark they mean or to the next objective. The busts in the Estate get a path
  once one is near: their rooms differ each time.
- **Town reminders** (on with the guide, needs the quest log to be readable): in town, the step window lists the side-quest
  items to hand in and the rewards waiting there, with a path to who wants them. It also lists skill points, spirit,
  resistances and the like you left behind in the acts so far, and, on your last stop in an act's town, in that act. A
  skill book or other reward you carry unused shows everywhere.
- **Permanent rewards** counts quest skill points, spirit, resistances, life, mana, charm slots and ascendancy trials, and
  lists what is left in this act.
- The step window can show your level against the area's: green with full experience, red outside the band. The band is
  PoE1's and reported for PoE2.
- Progress is kept per character.

### Misc

**Snipe timing bar**: a cast bar that fills towards the Perfect Timing window while you channel Snipe.

- The window follows your attack speed. It is read from the game when the game has worked it out, otherwise measured from
  Snipe's end animation after each shot, so it follows a change one shot late.
- **Read the window from the game** (on by default) uses the game's own Perfect Timing state, so the window starts and ends
  exactly with the game's. It is found on your first channel of each session (state layout from the PerfectRelease plugin). If a
  patch moves it, it is looked for close by and used again once two shots have proven it.
- After each release the game's end animation says whether it was perfect, which keeps the window in place.
- **Find the attack speed in memory** (Timing) makes the bar follow a change at once: tick it and fire about six Snipes,
  standing still, at two or more attack speeds. Candidates are listed in `logs/snipe_memory.txt`.
- Size, colours, text, fade, towns and place are set on the tab, with a live preview. Unlock it to drag it, right-click to
  lock it. **Record to logs/snipe_timing.csv** logs each channel, release and verdict.

### Setup

- **Hotkeys** (none until you pick them): radar on/off, paths on/off, campaign step done, campaign back one step. A key the
  game uses is refused, read from the game's own settings file. They never fire while chat is open, the game is not in
  front, or POE2Fixer automation drives the game.
- **Shift picks Identify Items** (off by default): with an NPC's dialogue open, holding Shift clicks its "Identify Items"
  option once. It sends a mouse click to the game, only with the game in front, chat closed and no POE2Fixer automation
  running, and only on the English client.
- **Presets** (`presets/<name>.json`): your whole set-up in one file, except campaign progress. Loading one first keeps the
  current set-up as "Before the last load". Share one by sending its file.
- **Look**: AltRadar's own colours or your POE2Fixer theme.
- **Diagnostics**: **Copy full report** (what the game says, what the radar sees and draws, and how each part that reads the
  game is doing; no character name), frame times against POE2Fixer's 50 ms limit, memory offsets, the quest log reader,
  far entities and game panel names.

## Game panels and windows

The radar hides under large game panels (atlas, skill trees, store, market, large centre panels). A game patch can move
panels in the game's UI tree, so each is found by the name AltRadar learned for it (`config/ui_panels.json`), else at its place
checked against what the panel is, else a few places away. Diagnostics → Game panels shows how each was found and takes
extra names.

The map content, campaign step, wisp counter and Expedition windows each have a **Locked** option. Unlocked, drag a window by its
title bar; locked, it stays put and clicks go through it to the game. POE2Fixer remembers where you put them, and the gear menu
on the title bar can reset the place. Closing one turns its option off.

## What it reads from the game

Most of what is drawn comes from POE2Fixer. Some things it does not offer are read from the game's memory: never written, and
through POE2Fixer's guarded reads. The offsets are borrowed (THIRD_PARTY.md) and a patch can move them, so:

- **The quest log** only counts when the tutorial's flags line up. It looks close by when they do not, and shows a failure
  rather than a guess. After a quest patch, regenerate the tables with `scripts/gen_quest_data.py`.
- **Far entities, free spirits, supply chests, Abyss pits and the map's hidden stats** are checked by **Memory offsets**
  (Setup → Diagnostics, `data/OffsetRepair.h`) against what POE2Fixer reports of the entities near you. It looks close by
  for one that moved, switches off only what needs one it cannot find, and tries again every few seconds. Untick it to
  use the published offsets as they are.
- **Find where the game keeps something** (debug, in the quest log reader) looks for lists nobody has decoded: it compares
  the memory around the quest flags before and after you do the thing in game (`data/MemoryDiff.h`).

## Install and files

In POE2Fixer, open **Add from GitHub**, paste `https://github.com/torx10/AltRadar` and press **Add**.
POE2Fixer installs the `AltRadar.zip` of the newest release, tagged with the version (`vX.Y.Z`), and
updates when the version rises. X is the main version; Y.Z counts updates from 00 to 99, raised by CI
on every push to `main` that changes the DLL. X changes only by hand: at X.9.9 updates stop (CI warns) until
X is raised in `data/AltRadarVersion.h`. The repository must be public for this; POE2Fixer has no GitHub login.

By hand:

1. Build `AltRadar.sln` (repo root) Release|x64 → `Plugins/AltRadar/bin/Release/AltRadar.dll`
2. Copy into POE2Fixer:

```
POE2Fixer/Plugins/AltRadar/
  AltRadar.dll
```

3. Enable **Alt Radar** in the Plugins tab.

On first run, Alt Radar creates `logs/`, `config/`, `config/settings.json`,
`config/display_rules.json`, and `config/targets/`.

`config/display_rules.json`, `config/targets/acts.json`,
`config/targets/endgame.json`, and `config/targets/ignore.json` are embedded in
`AltRadar.dll` and generated on first run if missing.

- Existing target JSON files are never overwritten.
- Existing `config/display_rules.json` is never overwritten.
- You may edit generated target JSON files directly.
- Delete generated `display_rules.json` or target JSON to regenerate the default
  copy on next start.
- If a generated file is corrupt, Alt Radar logs a warning and uses embedded
  defaults in memory without overwriting the corrupt file.
- `config/targets/user.json` stays separate and is only created when user edits
  exist.

Minimum package remains:

```text
POE2Fixer/Plugins/AltRadar/
  AltRadar.dll
```

## Performance

POE2Fixer disables a plugin whose DrawUI is consistently over 50 ms, so DrawUI does little per frame:

- A light snapshot (player, maps) every frame; the full entity list every 33 ms (Map →
  Performance), classified against the display rules with a per-entity mod cache.
- The walkable grid is unpacked once per area. The large map's terrain texture is drawn on a
  background thread and shown when ready, so opening the large map never stalls a frame.
- Landmark tile locations are read on area load and re-checked every 5 s for new tiles.
- The PathFinder, the wisp harvest route and the Expedition planner run on their own worker thread.
- Sleeping entities are read only in the map pickers. Far chests, rares and wisp deposits come from the game's
  far-entity list, read a slice at a time (at most 2 ms a frame), and only when their options are on; so
  does the campaign step's NPC, boss or chest while the guide draws a path, so the path reaches across the area.

Measured with the real DrawUI against a simulated host (2600x2600 area, ~8000 entities): about
0.7 ms per frame on average, the 33 ms entity refreshes about 4 ms, and the area-load frame about
20 ms. Real host calls cost more than simulated ones, so treat these as lower bounds.

## SDK

Targets Plugin SDK **v6**. Headers come from the shared `POEFixer/plugin_sdk/` and `POEFixer/imgui/`
folders at the repo root (kept identical to upstream POEFixer/Radar - do not edit them)
and must match the host. `PluginUi.h`, `PluginInfoWindow.h` and `IconsFontAwesome6.h` are copied
unchanged from POEFixer/ExamplePlugin (upstream Radar does not ship them); info windows need
POE2Fixer 366 or newer (older hosts show a plain window).

## Build

```text
MSBuild AltRadar.sln -p:Configuration=Release -p:Platform=x64
```

Requires Visual Studio 2022 Build Tools (v143), Windows SDK, D3D11.
