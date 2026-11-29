# Alt Radar — POE2Fixer Radar Fork

Self-contained radar overlay for Path of Exile 2: walkable terrain map, entity icons, POI labels and a pathfinder. This fork stays distinct from the official POE2Fixer Radar release.

Current version: **AltRadar v0.1.0**

## Performance

POE2Fixer disables a plugin whose DrawUI is consistently over 50 ms, so DrawUI does little per frame:

- A light snapshot (player, maps) every frame; the full entity list every 33 ms (General settings →
  Performance), classified against the display rules with a per-entity mod cache.
- The walkable grid is unpacked once per area. The large map's terrain texture is drawn on a
  background thread and shown when ready, so opening the large map never stalls a frame.
- Landmark tile locations are read on area load and re-checked every 5 s for new tiles.
- The PathFinder and the wisp harvest route run on their own worker thread.
- Sleeping entities are read only in the map pickers and, with Find far wisp deposits, in wisp areas.

Measured with the real DrawUI against a simulated host (2600x2600 area, ~8000 entities): about
0.7 ms per frame on average, the 33 ms entity refreshes about 4 ms, and the area-load frame about
20 ms. Real host calls cost more than simulated ones, so treat these as lower bounds.

## Install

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

Open the Plugins tab → **Alt Radar**:

- **General Settings** — overlay toggle, walkable map, visibility rules, player names (character
  name or "Player", text size, optionally yourself)
- **Azmeri wisps** — deposits by kind (Vivid, Primal, Wild, Sacred) scaled by size, far deposits in
  the Wildwood and Flotsam, a per-kind counter, Wildwood fuel and light, free wisps, and possessed
  or spirit-touched monsters by tier; optionally a numbered **harvest route** through the deposits
  (weights per kind, 0 leaves a kind out; PathFinder tab)
- **PathFinder** (its own tab) — the walking route to every landmark and room target with Draw Path
  ticked, and to the best Runeshape; one colour per target or Multicolor, with animated arrows.
  With the large map closed the paths are also drawn on the ground, with a light pillar on each
  target in view; a path is hidden once you are within a set distance of its target. The tab holds
  every global path setting (line width, arrow spacing and speed, ground range, the wisp route and
  its colour) and a status list: each target, its distance, and whether a path was found. Paths are
  computed on a worker thread, so they never slow the frame
- **Display Rules** — generated vector marker rules and sizes; rules can also match an entity's
  model (`Model`), which is how the Vaal, Ezomyte, Ventor's and Etched Beetle strongboxes are told apart.
  Rares with dangerous affixes (PoE2 0.5.5 data) are marked and labelled Slow, Drain, Immune or Hazard
- **Objects** — landmarks by area, Add POI/Entity from map
- **Room Targets** (Objects tab, Add Room from Map) — a marker at the centre of every room whose
  name matches a pattern, for one area or every area of its category (Acts or Endgame); saved in
  `config/targets/rooms.json`; ships with the Viridian Wildwood's feature rooms
- **Campaign** — off by default: a guide through Acts 1–4 and the Interludes (domistae's 0.5.5 route,
  via FurkanCodes/POE2Radar): the next step on screen with its rewards, and a path to it through the
  PathFinder — red for the main story, yellow for a step worth a reward, gray for skippable ones
  (hidden by default). It moves on by itself, forward only: from the areas the character has entered
  and the areas the main story has moved on from (both from the quest flags, so it knows how far you
  are even on a new install; or just the current area), a boss seen dead, and steps you tick. Away
  from the step's area, the path goes to the exit that leads toward it (read from the exit itself),
  or to this area's waypoint when a waypoint further along has been visited. Chapters switch on and
  off; progress is kept per character
- **Quest Log (Debug)** — off by default and experimental: reads your character's quest flags from
  the game's memory (read-only, once a second, through POE2Fixer's guarded reads) and shows each
  quest's current step from the game's own quest tables, with a copyable report. The SDK has no quest
  service, so the offsets are borrowed (immo-poe, GameHelper2) and can stop matching after a patch;
  every hop is checked, a read only counts when the tutorial flags line up, and a failure is shown
  rather than guessed. Regenerate the tables with `scripts/gen_quest_data.py` after a quest patch
- **Ignore** — entities that are never drawn (`config/targets/ignore.json`): add by pattern or
  from the map, switch or delete entries

## SDK

Targets Plugin SDK **v6**. Headers come from the shared `POEFixer/plugin_sdk/` and `POEFixer/imgui/`
folders at the repo root (kept identical to upstream POEFixer/Radar - do not edit them)
and must match the host.

## Build

```text
MSBuild AltRadar.sln -p:Configuration=Release -p:Platform=x64
```

Requires Visual Studio 2022 Build Tools (v143), Windows SDK, D3D11.
