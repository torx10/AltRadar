# Third-party sources and their licences

AltRadar is a private fork, not released. This list records where code, data and ideas came from
and under what licence, or that it has none. The plugin is private and not for release, so the owner
uses sources whatever their licence; "No licence file" means the repository has none (all rights
reserved by default) and would need sorting out before any release. No licence or entitlement check
in any source is copied, decoded or worked around.

## Used in AltRadar now

| Source | Licence | What AltRadar uses | Where |
|---|---|---|---|
| [POEFixer/Radar](https://github.com/POEFixer/Radar) (upstream) | No licence file | The fork base: overlay, rules, landmarks, SDK headers | whole plugin, `POEFixer/plugin_sdk` |
| [POEFixer/ExamplePlugin](https://github.com/POEFixer/ExamplePlugin) | No licence file (the SDK authors' sample for plugin writers) | The plugin UI kit, info windows, and the Font Awesome 6 icon names, copied unchanged | `POEFixer/plugin_sdk/PluginUi.h`, `POEFixer/plugin_sdk/PluginInfoWindow.h`, `POEFixer/imgui/IconsFontAwesome6.h` |
| [IconFontCppHeaders](https://github.com/juliettef/IconFontCppHeaders) / [Font Awesome 6](https://github.com/FortAwesome/Font-Awesome) | zlib / CC BY 4.0 (icons; the font itself is POE2Fixer's) | Icon codepoint names (inside the ExamplePlugin copy) | `POEFixer/imgui/IconsFontAwesome6.h` |
| [nlohmann/json](https://github.com/nlohmann/json) | MIT | JSON library, as shipped | `third_party/json.hpp` |
| [stb_image](https://github.com/nothings/stb) | Public domain or MIT | Image loading, as shipped | `third_party/stb_image.h` |
| [repoe-fork/dat-export](https://github.com/repoe-fork/dat-export) | No licence file (game data © Grinding Gear Games) | PoE2 0.5.5 tables (Mods, Stats, Chests, MiscAnimated, Azmeri) read to write rules and checks; no file copied | `config/display_rules.json`, `data/RadarTypes.h`, tests |
| [InfernalVoooid/Wisps](https://github.com/InfernalVoooid/Wisps) | MIT | Idea: wisp value (kind × size, cluster boost), distance-field pathing; a deposit gone while you are near it was harvested | `data/WispRoute.h`, `data/PathField.h`, `data/FarEntityScan.h` |
| [Sikaka/POE2Radar](https://github.com/Sikaka/POE2Radar) | MIT | Menu and layout inspiration; A* and path smoothing as reference (own implementation) | `ui/`, `data/PathField.h` |
| [FurkanCodes/POE2Radar](https://github.com/FurkanCodes/POE2Radar), [VanviroDev/POE2Radar](https://github.com/VanviroDev/POE2Radar), [NattKh/POE2Radar](https://github.com/NattKh/POE2Radar) | MIT | Idea: paths drawn on the ground with a destination beacon | `render/PathOverlay.h` |
| [Gordin/GameHelper2](https://github.com/Gordin/GameHelper2) | No licence file | Idea: hide a path once its target is reached | `render/PathOverlay.h` |
| [devklex/ThreatSense](https://github.com/devklex/ThreatSense) | No licence file | Idea: mark rares with dangerous affixes (the affix list is our own, from the PoE2 data) | `config/display_rules.json` |
| [immo0815/immo-poe](https://github.com/immo0815/immo-poe) | MIT | The quest-flag pointer chain, the 9-byte record format and its guards, and how a quest's current step is picked (`docs/reading-quest-steps.md`, `schema/poe2.offsets.json`) | `data/QuestLog.h` |
| [Gordin/GameHelper2](https://github.com/Gordin/GameHelper2) `Plugins/Radar/important_tgt_files.txt` (commit ce40c41) | No licence file; used at the owner's choice | Landmark paths and names: 84 tile landmarks and 9 entity or minimap-icon landmarks added, 17 built-in ones renamed (2026-12-13); the `entity:` / `minimap:` key forms and one spot per landmark, as its `Plugins/Radar/EntityPois.cs` resolves them | `config/targets/acts.json`, `data/EmbeddedTargets.h`, `data/PathMatcher.h`, `render/PoiDrawCache.h` |
| [Gordin/GameHelper2](https://github.com/Gordin/GameHelper2) `GameOffsets` | No licence file | The 1.0 AreaInstance layout (PlayerInfo at 0x5C8, the entity maps at 0x750); its std::map node layout and the far-entity scan idea (`AreaInstance.ScanSleepingEntities`); its published offsets and the names of its static patterns, shown for comparison and as a reference in Diagnostics | `data/QuestLog.h`, `data/FarEntityScan.h`, `data/OffsetFinder.h`, `data/OffsetLibrary.h` |
| [imkk000/poe2-offsets](https://github.com/imkk000/poe2-offsets) | "Free to use however you like" (README; no licence file) | Its published offsets, shown for comparison and as a reference in Diagnostics; the entity, component lookup, Render, Chest and ObjectMagicProperties offsets the far-entity scan reads | `data/FarEntityScan.h`, `data/OffsetFinder.h`, `data/OffsetLibrary.h` |
| repoe-fork/dat-export `Quest`, `QuestStates`, `QuestFlags` | No licence file (game data © Grinding Gear Games) | The quest tables, generated into a header | `data/QuestData.h`, `scripts/gen_quest_data.py` |
| [FurkanCodes/POE2Radar](https://github.com/FurkanCodes/POE2Radar) `Campaign/Data/Objectives` | MIT (built from domistae/poe2-leveling, MIT) | The campaign route: steps, targets, rewards, optional steps, Interlude parts; generated into a header | `data/CampaignData.h`, `scripts/gen_campaign_data.py` |
| [domistae/poe2-leveling](https://github.com/domistae/poe2-leveling) | MIT | The route itself (through FurkanCodes' data), its 0.5.5 changes (commit 66eb88d) and each zone's visual cue (read from the act pages) | `data/CampaignData.h`, `scripts/gen_campaign_data.py` |
| repoe-fork/dat-export `WorldAreas` | No licence file (game data © Grinding Gear Games) | Area names, connections and each area's enter flag | `data/CampaignData.h` |
| repoe-fork/dat-export `NPCs` | No licence file (game data © Grinding Gear Games) | NPC names to their game paths, so a "talk to" step leads to the NPC | `data/CampaignData.h` |
| [guilhermesoaresdata-cpu/EasyExile](https://github.com/guilhermesoaresdata-cpu/EasyExile) | No licence file | Idea: read an exit's destination through its AreaTransition component (the offset is not used: AltRadar finds the slot by checking for a known area code) | `render/RadarOverlay.h` |
| repoe-fork/dat-export `MapPins` | No licence file (game data © Grinding Gear Games) | Which area each quest step is pinned to | `data/QuestData.h` |
| [syrairc/ExileCampaigns1](https://github.com/syrairc/ExileCampaigns1) | No licence file | Idea: count passive skill points from the quests' "reward book used" flags (it does so for PoE1; the PoE2 flags are our own, from QuestFlags) | `scripts/gen_campaign_data.py`, `data/CampaignRewards.h` |
| [SnosMe/poe-dat-viewer](https://github.com/SnosMe/poe-dat-viewer) `pathofexile-dat` (npm) | MIT | Reads the game's bundles and tables; a dev tool, not shipped | `scripts/export_game_data.mjs` |
| [poe-tool-dev/dat-schema](https://github.com/poe-tool-dev/dat-schema) | MIT | The tables' column layout, read by the exporter | `scripts/export_game_data.mjs` |
| PoE2 1.0 game tables (`Quest`, `QuestStates`, `QuestFlags`, `WorldAreas`, `NPCs`, `MapPins`, `PassiveSkillQuestStaticRewards`, `PassiveSkills`, `Stats`), exported by `scripts/export_game_data.mjs` | Game data © Grinding Gear Games | Since 1.0 in place of repoe-fork/dat-export's copies; Acts 5-6 are built from the quest objectives, and permanent rewards are the game's bonus passives | `data/QuestData.h`, `data/CampaignData.h` |
| [POEFixer/FixerWiki](https://github.com/POEFixer/FixerWiki) | No licence file | Feature reference for the official Radar | — |
| [yokkenUA/RunecraftHelper](https://github.com/yokkenUA/RunecraftHelper) | No licence file | Facts only, no code: the Expedition explosive placement reach and blast radius (108/37 Grand, 90/30 normal), how the map's percentage mods scale them, the Grand test, and where the explosive controller sits in ServerData with the fields that identify it (charge total, placed list), and the measured blast of the explodable props (fill barrel 55, Faridun explosive 74, oil well 112). The chain planner is our own | `data/Expedition.h`, `render/ExpeditionOverlay.h` |
| [bnc-anonymous/AutoExpedition](https://github.com/bnc-anonymous/AutoExpedition) (commit ff6b923) | MIT | Facts only, no code, and none of its automation: which marker model means which dug-up chest rarity or monster pack, that an empty model means the art has not streamed in yet, the props' explosion radii (barrel 60, Faridun explosive 80, oil well 110), that `ExplodingFill_StrongBox` is the mound over a buried strongbox, and its table of relative worths, used as our defaults | `data/Expedition.h`, `data/RadarConfig.h` |
| [bnc-anonymous/AutoExpedition](https://github.com/bnc-anonymous/AutoExpedition) (commit ff6b923) remnant runes | MIT | Data and model, none of its automation: each rune's effect on monster quantity, rarity and "more" (`weight_reference_table_defaults.json`), Bond's, Oath's, Time's and Death's own effects, Power and Bait empowering the others; the wave model (packs per wave, rare and magic odds, pack sizes, from `Weighing.PacksOfEachWave` and `WavesOfRemnant`); that carried runes compound and count once (`Planner.Best`, `DiscountedForDuplicates`, `Multiplied`); that remnant order matters (`RemnantOrder`); its half-the-pool stand-in for a greedy rune pick | `data/ExpeditionRunes.h`, `data/ExpeditionPlan.h` |
| [bnc-anonymous/AutoExpedition](https://github.com/bnc-anonymous/AutoExpedition) (commit ff6b923) placement | MIT | Facts read off the game's routines and measured in play: reach and blast radius in the game's integer arithmetic (the area modifier through an integer square root, truncated; `Detonator.cs`), how far past the radius a blast catches each kind of object (`Extents.cs`: 2.25 cells for a marker or remnant, about 4.3 for a buried strongbox, 5.2 for a barrel), and the Bond rune's monster mod (`BondTransfer.cs`) | `data/Expedition.h`, `data/ExpeditionPlan.h`, `config/display_rules.json` |
| [bnc-anonymous/AutoExpedition](https://github.com/bnc-anonymous/AutoExpedition) (commit ff6b923) frozen bosses | MIT | Facts only: a tablet's frozen bosses are the `…STANDALONEExpedition` monsters (`weight_reference_table_defaults.json`: worth 60, caught 2.25 cells past the blast like a marker), and that killing Tetzcatl can mark the whole map's Expedition complete (`Insisted.cs`). The Verisium Sentry: the dormant object is `Metadata/MiscellaneousObjects/Sentinel/SentinelRandomEncounterObject`, not the `KalguurDrone` it wakes into (`Scan.cs`), worth 22.3, caught at the 2.25 floor (`Extents.cs`). The tablet stat `map_expedition_num_frozen_bosses_+` and the five boss paths are from the game's Stats and MonsterVarieties tables | `data/Expedition.h`, `render/ExpeditionOverlay.h` |
| PoE2 1.0.0.3.3 game tables (`Mods`, `MonsterVarieties`, `BuffDefinitions`), exported by `scripts/export_game_data.mjs` | Game data © Grinding Gear Games | Checked the mods and monsters the new marker rules match: `SpiritPossessedAbyss` and `TormentedSpirits/Vampire` (the Abyss spirit), `MonsterAbyssLightlessFaction1` (Amanamu's), `ExpeditionMonsterModRuneBond` | `config/display_rules.json` |
| [pilattao/AbyssAmanamu](https://github.com/pilattao/AbyssAmanamu), [darkfirechanell-lab/AbyssHelper](https://github.com/darkfirechanell-lab/AbyssHelper) | No licence file | Mark Amanamu's monsters (the `MonsterAbyssLightlessFaction1` mod), and tell one inside its Void, where it cannot be hurt, by its `abyss_lightless_well_immune` buff | `config/display_rules.json` |
| [ParogDev/WhatsAnAzmeriWisp](https://github.com/ParogDev/WhatsAnAzmeriWisp) | No licence file | A possessed monster's power is its count of `tormented_spirit_power` buffs, one per stack; a free wisp's empowerment is one stat it gains once powered (its `EmpowerStatMap.cs`, live-checked there). It names the stat `LightningDamagePctFromRage` through ExileCore2's stat list; in 1.0.0.3.3 that name is 4 rows past `azmeri_spirit_boost`, so the stat it read is `azmeri_spirit_boost` under an older numbering, which is what AltRadar reads | `config/display_rules.json`, `data/RadarTypes.h` |
| PoE2 1.0.0.3.3 game table `Stats`, exported by `scripts/export_game_data.mjs` | Game data © Grinding Gear Games | Every stat Id and its key (row + 1, as the SDK's own examples show), hashed into a table so a marker rule can name a stat | `data/StatData.h`, `scripts/gen_stat_data.py` |
| PoE2 1.0.0.3.3 game tables `NPCTalk`, `NPCs` | Game data © Grinding Gear Games | The dialogue option "Identify Items" (its script calls `IdentifyItems`) and the NPCs that offer it | `data/IdentifyShortcut.h` |
| PoE2 1.0.0.3.3 game tables (`Expedition2Runes`, `Expedition2Recipes`, `BaseItemTypes`), exported by `scripts/export_game_data.mjs` | Game data © Grinding Gear Games | The 34 remnant runes and 324 recipes (reward, count, rune slots, level range), so a monolith's reward option is matched to its rune slots | `data/RuneData.h`, `scripts/gen_rune_data.py` |
| [distantguy-h/poe2-expedition-radar](https://github.com/distantguy-h/poe2-expedition-radar) | No licence file; it has its own paid licence check, which is not used or touched | Cross-check only: its rune row to name table (`recipes.json`) agreed with the game tables, and its MonolithReader (hole count, anchor slot and rune from the state machine) agreed with what the SDK's Runeshape gives | `data/RuneData.h`, `render/ExpeditionOverlay.h` |
| [immo0815/immo-poe](https://github.com/immo0815/immo-poe) | MIT | The Expedition detonator's state machine: state 0 turns to 1 once it is pressed | `render/ExpeditionOverlay.h` |

## Other campaign and quest projects (not used)

| Source | Licence | What it has |
|---|---|---|
| [ParogDev/WhatsARoute](https://github.com/ParogDev/WhatsARoute) | No licence file | Quest flags plus `QuestStates.dat` texts turned into objectives by regex rules; route order with permanent rewards |
| [Vyary/qutm](https://github.com/Vyary/qutm) | Apache-2.0 | Per-area guide steps and hand-drawn layout sketches by area code |
| [IronJade/ExileLevelingPoe2](https://github.com/IronJade/ExileLevelingPoe2) | MIT | Quests and their rewards per class, from game data |
| [Kami-Guru/path-of-levelling-2](https://github.com/Kami-Guru/path-of-levelling-2) | MIT | Act and zone notes; reads Client.txt for zone changes |
| [Lailloken/Exile-UI](https://github.com/Lailloken/Exile-UI) | MIT | Levelling tracker (AHK) |
| [noman-omen/poe2-splitstone](https://github.com/noman-omen/poe2-splitstone) | MIT | Campaign splits and Client.txt parsing |
| [ktu0216/poe2-saegida](https://github.com/ktu0216/poe2-saegida) | MIT | Campaign guide overlay from the game log |
| [ArtemNA/poe2-location-tracker](https://github.com/ArtemNA/poe2-location-tracker) | MIT | Zone knowledge base: routes, bosses |
| [guilhermesoaresdata-cpu/EasyExile](https://github.com/guilhermesoaresdata-cpu/EasyExile) | No licence file | Campaign route over 65 zones and 190 steps |

## Expedition planners (not used)

| Source | Licence | What it has |
|---|---|---|
| [FurkanCodes/POE2Radar](https://github.com/FurkanCodes/POE2Radar) Expedition planner | GPL-3.0 (a port of a RunecraftHelper fork) | A chain planner with tests; not copied, since its licence would carry over to AltRadar |
| [arturino009/ExpeditionRunePreview](https://github.com/arturino009/ExpeditionRunePreview) (ExileCore2) | No licence file | Rune keys (`RemnantRune*`, `RemnantRareRune*`), a recipes table, and the rune count read from the Expedition2Encounter state machine; the SDK already gives these |
| [iulicafarafrica/PathOfExpedition2](https://github.com/iulicafarafrica/PathOfExpedition2) | MIT | Rune tiers and hand-set "propagate" scores; AutoExpedition's measured effects are used instead |
| [portlek/scalpel-expedition](https://github.com/portlek/scalpel-expedition) | MIT | Prices read by OCR from the combinations window; POE2Fixer already prices the rewards |
| [SquirrelRat/InterestingLandmarks-PoE2](https://github.com/SquirrelRat/InterestingLandmarks-PoE2) (ExileCore2) | No licence file | Landmark and league-mechanic labels; nothing beyond what AltRadar has |
| [exCore2/ExpeditionIcons](https://github.com/exCore2/ExpeditionIcons) (ExileCore2) | No licence file | Expedition icons by marker and remnant mod; AltRadar's markers already cover them |

## Other ExileCore2 plugins surveyed (not used)

Searched GitHub for ExileCore2 plugins on 2026-12-14. Most automate the game (flasks, combat,
looting, crafting, ritual defers, strongbox orbs), which AltRadar does not do. The rest:

| Source | Licence | What it has, and why not |
|---|---|---|
| [ParogDev/WhatsAnAzmeriWisp](https://github.com/ParogDev/WhatsAnAzmeriWisp) (the rest) | No licence file | Its fallback for an animal with no stat named (the largest stat a fresh wisp lacks), and carrying a wisp's empowerment over to the monster it then possesses, matched by position; not needed while one stat covers every animal |
| [zelekharibo/EssenceHelper](https://github.com/zelekharibo/EssenceHelper) | MIT | Essence prices read from the monolith's ground label; the SDK has no ground labels |
| [SquirrelRat/IncursionHelper-PoE2](https://github.com/SquirrelRat/IncursionHelper-PoE2), [Strafeous/ExileCore2-MedallionTracker](https://github.com/Strafeous/ExileCore2-MedallionTracker) | No licence file / MIT | Vaal Temple pedestals, benches and medallions; not checked against 1.0 data |
| [devklex/WellWise](https://github.com/devklex/WellWise) | No licence file | Well of Souls tier badges on its choice window; an item-crafting panel, not a map feature |
| [deafwave/PathfindSanctum-PoE2](https://github.com/deafwave/PathfindSanctum-PoE2) | No licence file | Best route through a Sanctum's rooms from its room layer; a panel feature |
| [lodimasq/LifeRemnantHighlights](https://github.com/lodimasq/LifeRemnantHighlights) | No licence file | Circles on the player's own Life and Grim remnants (effects, not entities AltRadar lists) |
| [vash-silver/DangerMods](https://github.com/vash-silver/DangerMods) | No licence file | A sound on rares with chosen mods; AltRadar's dangerous-rare markers cover the marking |
| [SquirrelRat/SimpleInformation-PoE2](https://github.com/SquirrelRat/SimpleInformation-PoE2), [tdkfaktory/ExileStats](https://github.com/tdkfaktory/ExileStats) | No licence file | Information bars (area time, XP and gold per hour); not a map feature |
