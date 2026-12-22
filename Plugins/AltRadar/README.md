# Alt Radar — POE2Fixer Radar Fork

Self-contained radar overlay for Path of Exile 2: walkable terrain map, entity icons, POI labels and a pathfinder. This fork stays distinct from the official POE2Fixer Radar release.

Current version: **AltRadar v1.0.5**. CI raises it with every update (see Install).
After 1.0: patch versions for fixes, minor for features, major when old settings no longer carry over.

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

## Install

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

## Settings UI

Open the Plugins tab → **Alt Radar**. The settings use POE2Fixer's plugin UI kit (`PluginUi.h`):
one card per section, a "?" or tooltip on anything not obvious, dependent options dimmed rather than
hidden, and every reset asks first; on a wide panel the cards sit in two columns. A status line
above the tabs says whether the radar is drawing and, if not, why (off, your hotkey, town, paused,
in the background, behind a game panel), the area and its level, and anything that quietly stops a
feature (prices still loading, game keys not found for bound hotkeys, the quest log unreadable).
Seven tabs, grouped by what you are doing:

- **Map** — the radar on or off, edge arrows for marked targets off the minimap or the large
  map, a marker size for each map (times each rule's own size), when it hides (towns, pause, alt-tab, large game panels), the terrain look, player names
  (character name or "Player", text size, optionally yourself) and performance limits, and (experimental, off by default) **Far chests and rares**: strongboxes, magic or better
  chests, shrines and rare or unique monsters from the game's far-entity list, faded because the server
  is not updating them; Setup > Diagnostics > Far entities shows what it found and what it cost
- **Markers** — **In this area** first: every kind of monster, chest and object near you, grouped like
  the built-in rules, with how many there are, whether the map draws it and which rule decides. Show
  and Path on a row write your own rule for that kind (applied in every area; Path has the
  PathFinder lead you to the nearest one), and a reset button takes that rule away. Below it the
  display rules (generated vector markers and sizes, with a search; any rule can also have
  **Path to the nearest**): your own
  rules first (checked before the built-in ones, and the only ones you reorder), then the built-in
  rules in groups (Monsters, Strongboxes and chests, Encounters, Travel and town, Quests and NPCs,
  Players, Hidden from the map), each with a count, All on / All off and Names off / Names on.
  Each rule's **Show label** draws its text on the map or leaves the marker alone; strongboxes and the
  rare affix rules (Slow, Drain, Immune, Hazard, Bond, Amanamu) have it off by default. A rule's **When done**
  says what happens once the game marks a league encounter finished (its minimap icon turns
  inactive): **Dim** shows it greyed with no path (a finished Ritual or Abyss, by default), **Hide**
  stops drawing it (a closed Breach); finished ones stay finished after a trip to your hideout.
  Monsters that burrow are drawn before they come out; **Hide when underground** on a rule leaves
  that rule's monsters out while they are hidden. Rules can also match an entity's model (`Model`), which is how the Vaal, Ezomyte, Ventor's
  and Etched Beetle strongboxes are told apart. Rares with dangerous affixes (PoE2 1.0 data; Magma
  Barrier, Shrouded and the Abyss versions included) are
  marked and labelled Slow, Drain, Immune or Hazard; Amanamu's monsters (labelled In Void while
  they cannot be hurt there: pull them out), Expedition rares with the Bond rune (may pass a
  modifier to another rare when they die) and the Abyss spirit (free, or possessing a monster) have
  their own markers, and a possessed monster's label counts its power (one stack per touched
  monster slain before the possession). Azmeri spirits are shown free, inside a monster (Possessed,
  by the spirit's mods) and inside a chest (Possessed chest, by its PossessedChest mod, until it is
  opened), coloured by wisp kind and named by animal as Rite of Passage names them ("Vivid Wolf",
  "Possessed Owl", "Bear-touched"; a rule label's `{spirit}` is replaced by the animal). POE2Fixer
  does not hand plugins the free spirits (untouchable ghosts), so **Find free Azmeri spirits**
  (Leagues, on by default) reads them from the game's own list of nearby entities every 3 seconds
  and follows each one every frame. The daemons riding possessed monsters stay hidden. A rule can also match the buffs a monster has now, and show
  a buff's stack count after its label (read four times a second, only for monsters every other
  condition of the rule already matched). A free wisp's label shows its empowerment ("Vivid Wisp
  +35"), which grows as it touches monsters; a rule can show any stat this way by its game Id,
  looked up in a table made from the patch's own stat list (`data/StatData.h`). **Never drawn** at the bottom lists entities
  that are never drawn (`config/targets/ignore.json`): add by pattern or pick from the map
- **Landmarks** — one view at a time: **Here** (the area you are in, the landmarks for every area,
  and its room targets), **Acts** (by act, areas in the order the campaign visits them, with how many
  landmarks each has), **Endgame** (maps by name), **Mine** (the ones you picked) and **Room
  targets**; the search looks through every area. Each row shows the landmark's icon and name (its game
  path, size and count in the name's tooltip and the editor), with a Draw path toggle (the PathFinder leads you there) and edit / delete. **Room targets** put a marker at the centre of every room whose name matches a pattern,
  for one area or every area of its category (Acts or Endgame); saved in `config/targets/rooms.json`;
  ships with the Viridian Wildwood's feature rooms
- **Paths** — the walking route to every landmark and room target with Draw Path ticked, to the
  best Runeshape and through the wisp deposits (both set on Leagues) and to the campaign step, with animated arrows. **Look** sets the colour (the target's, one per path, or one
  for all), the line (solid, dashed or dotted), its width and opacity, a dark edge, and the arrows'
  shape (arrowhead, chevron or dot), size, spacing and speed. With the large map closed the paths are also drawn on the ground, with a light pillar on
  each target in view; a path is hidden once you are within a set distance of its target
  (and stays hidden after a trip to town or the hideout: the last 8 areas are remembered), and
  ground paths hide under the waypoint map. **Paths to every exit** adds a path to each exit the
  radar can see, labelled with where it leads ("To: The Grelwood"; "Exit" when that is not a
  campaign area), the label drawn over the landmark names. A status list shows each target, its distance, and whether a path was found.
  Paths are computed on a worker thread, so they never slow the frame
- **Leagues** — **Map content**: a window listing what the map has as you enter it (Breach, Abyss, Ritual,
  Expedition, Essences, Azmeri spirit, Delirium, Incursion), from the area's own stats, with a count of the Abyss pits closed, and **Show where the Breach
  should be**: a faded Breach marker worked out from the terrain tiles before it comes into range ("Breach?" on
  each place when there are a few), with a path to it when the Breach rule's Path is ticked; **Show supply chests from afar** and **Show Abyss pits
  from afar**: faded markers for the Conquerors' supply chests and Abyss pits, told by the props and rubble around
  them (pits are guesses, some will be wrong); then Expedition and Runeshape (weights on the map, minimum weight, a path to the best
  Runeshape, the Expedition marker; **Rune weights here** lists each Runeshape in the area with its best weight and every
  recipe's weight, rune count and price; the per-rune weights themselves are set in POE2Fixer, Radar
  → RuneShape, which plugins can read the results of but not change) and the **Azmeri wisps**: deposits by kind (Vivid, Primal, Wild, Sacred) sized by deposit,
  far deposits in the Wildwood and Flotsam, a counter window, and the **harvest route** through
  them (weights per kind, 0 leaves a kind out)
  and the **Expedition planner**: while the detonator is unpressed it reads the charges left
  (the game's explosive controller, else an estimate from the map's mods), the placement reach
  and blast radius with the map's mods (in the game's own integer arithmetic; a blast catches a thing
  at its edge, so a buried strongbox or barrel from further away than a marker), and plans a chain of charges over the walkable grid to
  the chests, markers, buried strongboxes, a tablet's frozen bosses (worth 60 each by default), Verisium Sentries (22.3; a blast wakes one into a drone that empowers monsters), Vaal strongboxes, frozen zealots, caged rares, and the logbook sites' clams, siren eggs, ways into sub-areas and gates, imprisoned wisps, goblin huts, ant hills, the Devourer's egg, the arena gate, the Wastes cave wall, frozen chests and other blast scenery (each at AutoExpedition's weight, all editable), the special relics (Karui totem, runic henge, goblin totem, sulphite stalagmite, crystalline beast skin, told by modifier or model; the goblin, sulphite and beast skin lift the monsters uncovered after them 15/20/10% and the henge doubles a later monolith's reward and adds 100, carried like a monolith's runes), monoliths and remnants worth most (a worth per reward
  chest type, per marker read from its model, per strongbox, a price scale and rune weights for the
  monoliths, remnants with mods you pick to avoid are kept out of every blast). It also counts
  the monsters: each monolith's waves and the packs a marker brings, with the remnant runes a
  monolith carries forward applied to everything later charges uncover (the planner picks each
  monolith's reward for the whole chain, so a cheaper reward that carries Opulent can win; the
  rewards window shows the pick and what it carries, and **Monster waves** scales the waves).
  Each monolith in the rewards window has a **Plan** button: Auto, Force (the plan goes for it
  whatever it is worth) or Skip (left out), kept for the dig. The window also shows what the dig's
  monoliths are worth together ("on map", each at its best priced reward), with FARM or SKIP
  against **Map worth running from** (0 = off).
  The rune table comes from the game (`scripts/gen_rune_data.py` after a patch). Explodable barrels,
  Faridun explosives and oil wells a charge sets off are counted with their own blast, and never
  one that would reach an avoided remnant. The plan starts greedy, then spends up to a quarter of a
  second on the worker thread trying restarts and repairs, and keeps the best. The plan is drawn
  on the minimap and large map (numbered charges, blast discs, the walk between them; once the detonator is pressed each blast's
  disc goes as its charge goes off) and the next charges on the ground (how many, and how far from
  you, are settings); an info window shows charges, reach and the plan, and a rewards window
  lists what the plan uncovers and what it leaves. In every map it looks for a detonator anywhere in
  the area, so the whole dig is read and planned from the start, not once you walk up to it. What it
  learnt of a dig (each target's reward, model and mods, and whether the detonator was pressed) is
  kept for the last 8 maps, so a trip to town or the hideout and back loses nothing
- **Valuable drops** (Markers tab) — ground items worth at least an amount you set, in Exalted or
  Divine, priced by POE2Fixer (poe2scout, the league chosen in POE2Fixer) by what the item is, so
  any game language works. A diamond on the minimap and large map, a star at ten times the amount,
  uniques in the unique colour (optionally every unique, whatever its price), names and values on
  the large map, and an optional path to the most valuable. Each item is read once, nearest first,
  for at most 1 ms per entity update.
- **Campaign** — off by default: a guide through Acts 1–6. Acts 1–4 follow domistae's 0.5.5
  route (via FurkanCodes/POE2Radar, brought up to date with domistae's 0.5.5 changes and checked
  against the 1.0 game data; in zones that have a tell, domistae's tip for finding the way), Acts 5–6
  the game's own quest objectives: the next step in a small window with its
  rewards, and a path to it through the PathFinder — vermillion for the main story, pink for a step
  worth a reward, gray for skippable ones (hidden by default; all three colours can be changed). It
  moves on by itself, forward only: from the areas the character has entered and the areas the main
  story has moved on from (both from the quest flags, so it knows how far you are even on a new
  install; or just the current area), the quest flags that mark a step done (bosses and quest items
  in every act; a main-story step done this way also marks the route before it done), waypoints the
  character has been at, a boss seen dead, a "TP back to town" or "Travel to ..." step once you are
  where it goes (only while it is the current step), and steps you tick. In the step's area the path goes to
  what the step names: the boss, the quest object, the exit, or for a "talk to" step the NPC (named
  from the game's NPC table; the one you can click, not a hidden copy where a later quest puts it). Away from the step's area, the path goes to the exit that leads toward
  it (read from the exit itself; an open one first, as Clearfell Encampment also has closed gates
  to Clearfell), or to this area's waypoint when a waypoint further along has been
  visited. Chapters switch on and off, and the steps it walks through are the main story only, also
  side steps worth a reward (the default), or everything. A Permanent rewards card counts the quest
  skill points, spirit, resistances, life, mana, charm slots and ascendancy trials collected out of
  what the campaign holds (with the quest log readable, the skill books, ascendancy trials and the
  Act 4 tattoo count from the game's own reward flags), and lists what is left in this act; the step
  window can show your level against the area's (green with full experience, red outside the band,
  which is PoE1's and reported for PoE2). Progress is kept per character
- **Setup** — **Hotkeys**, **Presets**, resets, **Look** and **Diagnostics**. Look: AltRadar's own
  colours (warm charcoal, copper headings, sage green for what is on) or your POE2Fixer theme. Hotkeys (none bound until you pick keys):
  radar on/off, paths on/off, campaign step done, campaign back one step; each a key plus
  Ctrl/Shift/Alt. They are checked against the game's own bindings (both click-to-move and WASD,
  read from `Documents\My Games\Path of Exile 2\poe2_production_Config.ini`): a key the game uses is
  refused, and the keys the game leaves free are listed. They never fire while chat is open, a key
  is being bound, the game is not in front, or POE2Fixer automation drives the game. **Shift picks
  Identify Items** (off unless turned on): with an NPC's dialogue open (the Hooded One, Doryani,
  Balbala...), holding Shift clicks its "Identify Items" option once; it sends a mouse click to the
  game, only with the game's own window in front, chat closed and no POE2Fixer automation running,
  and only on the English client. A preset (`presets/<name>.json`) is your whole set-up
  in one file: settings, marker rules and icons, your landmarks and changes to the built-in ones,
  room targets and the never-drawn list (not campaign progress). Loading one first keeps the
  current set-up as "Before the last load", so a load can be undone; share a preset by sending its
  file. The closed **Diagnostics** card at the bottom holds the
  checking tools: **Copy full report** (one text with the game's state, what the radar sees and draws, the
  exits and where they lead, and how each part that reads the game is doing; no character name),
  frame times against POE2Fixer's 50 ms limit, the quest log reader, and game panel names (which panels ground paths hide under, and a capture to find a panel's name)

The radar hides under large game panels (atlas, passive and atlas skill trees, store, market,
large centre panels). A game patch that adds UI elements moves panels around in the game's UI
tree, so each panel is found by the control name AltRadar learned for it (`config/ui_panels.json`),
else at its place checked against what the panel is, else a few places away; an always-on layer
(HUD, world view) is never taken for a panel. Diagnostics → Game panels shows how each was found
and takes extra panel names for one a patch added.

The campaign step, the wisp counter and the two Expedition windows are overlay windows, each with a **Locked** option next to it
(Campaign tab, Leagues tab). Unlocked, a window has a title bar: drag it where you want it.
Locked, it stays put with no title bar, and clicks go through it to the game. They first appear on
the left side, at a share of the screen height so it works on any resolution; POE2Fixer remembers
where you put them (`PluginInfoWindow.h`; its gear menu on the title bar can also reset the place
or take a window out of the game). Closing one turns its option off.

The quest log reader (Setup → Diagnostics, and the campaign's "Follow the quest log") reads your
character's quest flags from the game's memory (read-only, once a second, through POE2Fixer's
guarded reads) and shows each quest's current step from the game's own quest tables. The SDK has no
quest service, so the offsets are borrowed (immo-poe, GameHelper2) and can stop matching after a
patch; every hop is checked, a read only counts when the tutorial flags line up, and a failure is
shown rather than guessed. Regenerate the tables with `scripts/gen_quest_data.py` after a quest patch.

The far entities, free spirits, supply chests, Abyss pits and the map's hidden stats are read the same way, with borrowed
offsets that a patch can move. **Memory offsets** (Setup → Diagnostics) checks each one against what POE2Fixer reports
of the entities near you, looks close by for one that moved, and switches off only what needs one it cannot find,
trying again every few seconds (`data/OffsetRepair.h`). POE2Fixer itself has to be up to date for that. Untick it to use the
published offsets as they are.

The quest log's **Find where the game keeps something** tool (debug) looks for lists nobody has decoded, such
as a character's unlocked waypoints or the quests the game completes without a quest flag: it
snapshots the memory around the quest flags and the lists it points to, again 2 seconds later to
learn what changes by itself, then after you do the thing in game, and reports only what changed
because of it (`data/MemoryDiff.h`).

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
