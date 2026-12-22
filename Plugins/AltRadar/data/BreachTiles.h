#pragma once

// The terrain tiles tagged "forcedblank" in the game's .tdt files: a Breach stands on a 3x3 block of
// them (its room, BrequelPortal.arm, asks for nine). File names alone are unreliable, so the list is
// spelled out. From Gordin/GameHelper2 Plugins/Radar/BreachTiles.cs, commit 9e922bb (THIRD_PARTY.md).

#include <algorithm>
#include <iterator>
#include <string_view>

namespace RadarContent {

// Lower case, without "metadata/terrain/" and the extension. Sorted.
inline constexpr std::string_view kForcedBlankTiles[] = {
    "desert/cavepath/forced_blank_01_02",
    "desert/cavetitans/abyss/crucible/abyss_fill_forcedblank",
    "desert/cavetitans/forced_blank_fill_01",
    "desert/farudincarts/largecart/largecart_fill_forced",
    "desert/maraketh/abyss/sanctum/sandfill_01_blank",
    "desert/maraketh/features/forcedblank_01",
    "desert/maraketh/floor/blank_fill_01_forced",
    "desert/oasis/mudpool/mudfill_01_forcedblank",
    "dungeon/nextfeatures/dungeon_blank_fill_forced",
    "endgame/mapatlasprimordial/primordialboss1/tiles/doomswampislands/swamppoolflowing_middle_forcedblank",
    "forced_blank",
    "forced_blank_nodlp",
    "forcedblank_roofshadow",
    "gallows/act4/4_14/tiles/waterfill_forcedblank",
    "gallows/leagues/conquerors/castles/ezomyte/tiles/battlefieldsfill_01_forced",
    "gallows/leagues/conquerors/castles/maraketh/tiles/outerflatedge/nonwalkablefill_blank",
    "gallows/leagues/delirium/act3town/tiles/dungeon/nextfeatures/dungeon_blank_fill_forced",
    "gallows/leagues/delirium/hungerboss/tiles/doomswampislands/swamppoolflowing_middle_forcedblank",
    "hideouts/vampiremanor/tiles/forcedblank_01",
    "interlude/part2/gates/canyon_fill_blank_3x3",
    "islands/tiles/coraldungeon/fill_01_forcedblank",
    "islands/tiles/hallsofthedead/halls_forced_blank",
    "islands/tiles/island/volcano/goblins/goblinblankground_forced",
    "islands/tiles/prison/prison_forced_blank_01",
    "islands/tiles/prison/thinwall/dungeon_prison_wall_thin_v02_01_blank",
    "islands/tiles/tropicalisland/ground/settlementground_01_blank",
    "islands/tiles/tropicalisland/ground/settlementground_02_blank",
    "islands/tiles/tropicalisland/ground/settlementground_03_blank",
    "islands/tiles/tropicalisland/ground/settlementground_04_blank",
    "islands/tiles/tropicalisland/ground/settlementground_05_blank",
    "islands/tiles/tropicalisland/ground/settlementground_06_blank",
    "islands/tiles/tropicalisland/ground/tropicalground_01_blank",
    "islands/tiles/tropicalisland/ground/tropicalground_02_blank",
    "islands/tiles/tropicalisland/ground/tropicalground_03_blank",
    "islands/tiles/tropicalisland/ground/tropicalground_04_blank",
    "islands/tiles/tropicalisland/ground/tropicalground_05_blank",
    "islands/tiles/tropicalisland/ground/tropicalground_06_blank",
    "islands/tiles/tropicalisland/ground/tropicalground_07_blank",
    "islands/tiles/tropicalisland/ground/tropicalground_08_blank",
    "islands/tiles/tropicalisland/ground/tropicalground_09_blank",
    "islands/tiles/tropicalisland/ground/tropicalground_10_blank",
    "islands/tiles/tropicalisland/ground/tropicalground_11_blank",
    "islands/tiles/tropicalisland/ground/tropicalground_12_blank",
    "islands/tiles/twilightisland/fills/townground_blank",
    "islands/tiles/whalestranding/rockpool/poolfill_01_forced",
    "islands/tiles/whalestranding/shore/shallow_forceblank_01",
    "jungle/chaostemple/ground_fill_forcedblank",
    "jungle/jungleexterior/bog/bogforcedblank_upper_01",
    "jungle/jungleexterior/sandtowater/sand_forcedblank",
    "jungle/snakepit/forcedblank_04",
    "jungle/snakepit/forcedblank_05",
    "leagues/expedition/tiles/kalguurdungeon/groundseals/groundseal_fill_02",
    "maps/archives/tiles/upperground_forced_blank_01",
    "maps/asylum/tiles/asylum_forced_blank_01",
    "maps/catacombs/tiles/forced_blank_blighted",
    "maps/cloister/tiles/templescourtyard/courtyard_fill_forcedblank_01",
    "maps/cloister/tiles/templesinterior/temples_interiorground_fill_forcedblank",
    "maps/decay/tiles/grimtangle/forcedblank_01",
    "maps/decay/tiles/grimtangle/forcedblank_02",
    "maps/decay/tiles/grimtangle/forcedblank_03",
    "maps/decay/tiles/grimtangle/forcedblank_04",
    "maps/decay/tiles/grimtangle/forcedblank_05",
    "maps/derelict/tiles/courtyard/courtyardfillblank_01",
    "maps/derelict/tiles/forcedblank_01",
    "maps/karst/tiles/interior/karstinterior_forcedblank",
    "maps/mire/tiles/mire_blank_feature_01",
    "maps/mire/tiles/mire_blank_feature_02",
    "maps/mire/tiles/mire_blank_feature_03",
    "maps/mothersoul/tiles/female/features/precursor_forcedblank_02",
    "maps/seepage/tiles/nextfeatures/dungeon_blank_fill_forced",
    "maps/snowfall/tiles/fills/townground_blank",
    "maps/swamptower/tiles/swamptower_basementforcedblank",
    "maps/swamptower/tiles/swamptower_forcedblank",
    "maps/swamptower/tiles/upper_exterior/swamptower_upstairsforcedblank",
    "nightmare/countess/walkway/countess_walkway_st_forcedblank",
    "oriath/cistern/channels_fill_small_forcedblank_01",
    "oriath/cradle/fill_blank_01",
    "oriath/denofpleasure/denfill_01_blank2",
    "oriath/denofpleasure/denfill_01_forcedblank",
    "oriath/dominus/dominusfill_forcedblank_01",
    "oriath/procession/upperground_forced_blank_01",
    "oriath/temples/templescourtyard/courtyard_fill_forcedblank_01",
    "oriath/temples/templesinterior/temples_interiorground_fill_forcedblank",
    "woods/canopy/canopyforcedblank",
    "woods/graveyard/forced_blankgrass1",
    "woods/graveyard/forced_blankgrass2",
    "woods/graveyard/forced_blankgrass3",
    "woods/grimtangle/forcedblank_01",
    "woods/grimtangle/forcedblank_02",
    "woods/grimtangle/forcedblank_03",
    "woods/grimtangle/forcedblank_04",
    "woods/grimtangle/forcedblank_05",
    "woods/huntinggrounds/forced_blankgrass1",
    "woods/huntinggrounds/forced_blankgrass2",
    "woods/huntinggrounds/forced_blankgrass3",
    "woods/manor/interior/features/forcedblank_01",
};

// `path`: as RadarData::CanonicalTerrainPath gives it (lower case, no extension or cell suffix).
inline bool IsForcedBlank(std::string_view path) {
    constexpr std::string_view root = "metadata/terrain/";
    return path.substr(0, root.size()) == root
           && std::binary_search(std::begin(kForcedBlankTiles), std::end(kForcedBlankTiles), path.substr(root.size()));
}

}  // namespace RadarContent
