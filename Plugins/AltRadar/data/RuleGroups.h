#pragma once

// The groups the Markers tab shows the built-in rules in. Display only: the rules keep their
// first-match order in display_rules.json, whatever group they are shown under.

#include <string_view>

#include "data/RadarTypes.h"

namespace RadarData::RuleGroups {

enum class Group : int { Monsters, Chests, Encounters, Travel, Quests, Players, Hidden, Count };

inline constexpr const char* kNames[] = {"Monsters", "Strongboxes and chests", "Encounters", "Travel and town",
                                         "Quests and NPCs", "Players", "Hidden from the map"};
static_assert(sizeof(kNames) / sizeof(kNames[0]) == static_cast<int>(Group::Count));

struct Entry {
    std::string_view id;
    Group group;
};

// Every stock rule (the self-test checks), so a new one is placed on purpose.
inline constexpr Entry kStock[] = {
    {"stock.hide_dead_monsters", Group::Hidden}, {"stock.hide_opened_chests", Group::Hidden},
    {"stock.hide_no_flame_urn", Group::Hidden}, {"stock.hide_graveyard_dungeon_jug", Group::Hidden},
    {"stock.hide_flame_urn", Group::Hidden}, {"stock.hide_graveyard_dungeon_urn", Group::Hidden},
    {"stock.hide_riverbed_boulder", Group::Hidden}, {"stock.hide_traitors_passage_pots", Group::Hidden},
    {"stock.hide_pillar_pots", Group::Hidden}, {"stock.hide_abyss_crack", Group::Hidden},
    {"stock.hide_wisp_daemon", Group::Hidden}, {"stock.delirium_bomb", Group::Hidden},
    {"stock.hide_guard", Group::Hidden},

    {"stock.waypoint", Group::Travel}, {"stock.checkpoint", Group::Travel}, {"stock.entrance", Group::Travel},
    {"stock.stash", Group::Travel}, {"stock.portal", Group::Travel}, {"stock.town_portal", Group::Travel},
    {"stock.multiplex_portal", Group::Travel}, {"stock.reforging_bench", Group::Travel},

    {"stock.quest_chest", Group::Quests}, {"stock.quest_object", Group::Quests},
    {"stock.npc_metadata", Group::Quests}, {"stock.quest_marker", Group::Quests},
    {"stock.special_npc", Group::Quests},

    {"stock.abyss_crack", Group::Encounters}, {"stock.ritual", Group::Encounters},
    {"stock.abyss", Group::Encounters}, {"stock.breach", Group::Encounters},
    {"stock.delirium_spawner", Group::Encounters}, {"stock.runerock", Group::Encounters},
    {"stock.shrine", Group::Encounters}, {"stock.essence", Group::Encounters},
    {"stock.wisps_vivid", Group::Encounters}, {"stock.wisps_primal", Group::Encounters},
    {"stock.wisps_wild", Group::Encounters}, {"stock.wisps_sacred", Group::Encounters},
    {"stock.azmeri_wisps", Group::Encounters}, {"stock.wisp_fuel", Group::Encounters},
    {"stock.wisp_light", Group::Encounters}, {"stock.possessed_vivid", Group::Encounters},
    {"stock.possessed_primal", Group::Encounters}, {"stock.possessed_wild", Group::Encounters},
    {"stock.possessed_sacred", Group::Encounters}, {"stock.spirit_touched", Group::Encounters},
    {"stock.free_wisp_vivid", Group::Encounters}, {"stock.free_wisp_primal", Group::Encounters},
    {"stock.free_wisp_wild", Group::Encounters}, {"stock.free_wisp_sacred", Group::Encounters},
    {"stock.possessed_abyss", Group::Encounters}, {"stock.possessed_chest_vivid", Group::Encounters},
    {"stock.possessed_chest_primal", Group::Encounters}, {"stock.possessed_chest_wild", Group::Encounters},
    {"stock.possessed_chest_sacred", Group::Encounters}, {"stock.possessed_chest_abyss", Group::Encounters}, {"stock.free_wisp_abyss", Group::Encounters},
    {"stock.amanamu_in_void", Group::Encounters}, {"stock.amanamu_rare", Group::Encounters}, {"stock.expedition_bond", Group::Encounters},

    {"stock.vaal_strongbox", Group::Chests}, {"stock.ezomyte_strongbox", Group::Chests},
    {"stock.ventors_strongbox", Group::Chests}, {"stock.etched_beetle_strongbox", Group::Chests},
    {"stock.legacy_of_the_order", Group::Chests}, {"stock.researchers_strongbox", Group::Chests},
    {"stock.jewellers_strongbox", Group::Chests}, {"stock.ornate_strongbox", Group::Chests},
    {"stock.armourer_strongbox", Group::Chests}, {"stock.arcane_strongbox", Group::Chests},
    {"stock.blacksmiths_strongbox", Group::Chests}, {"stock.cartographers_strongbox", Group::Chests},
    {"stock.corruption_strongbox", Group::Chests}, {"stock.strongbox_large", Group::Chests},
    {"stock.strongbox_metadata", Group::Chests}, {"stock.abyssal_strongbox", Group::Chests},
    {"stock.omen_chest", Group::Chests}, {"stock.conquerors_supplies", Group::Chests},
    {"stock.conquerors_spoils", Group::Chests}, {"stock.chest_rare", Group::Chests},
    {"stock.chest_magic", Group::Chests}, {"stock.breach_chest", Group::Chests},
    {"stock.expedition_chest", Group::Chests}, {"stock.chest_generic", Group::Chests},

    {"stock.danger_slow", Group::Monsters}, {"stock.danger_drain", Group::Monsters},
    {"stock.danger_immune", Group::Monsters}, {"stock.danger_hazard", Group::Monsters},
    {"stock.poi_monster", Group::Monsters}, {"stock.pinnacle_boss", Group::Monsters},
    {"stock.monster_friendly", Group::Monsters}, {"stock.monster_normal", Group::Monsters},
    {"stock.monster_magic", Group::Monsters}, {"stock.monster_rare", Group::Monsters},
    {"stock.monster_unique", Group::Monsters},

    {"stock.player_self", Group::Players}, {"stock.player_other", Group::Players},
    {"stock.player_leader", Group::Players},
};

inline bool Listed(std::string_view id) {
    for (const auto& e : kStock)
        if (e.id == id) return true;
    return false;
}

/// The group a built-in rule is shown under: its listed one, else one by what it matches.
inline Group Of(const DisplayRule& rule) {
    for (const auto& e : kStock)
        if (e.id == rule.id) return e.group;
    if (rule.hide) return Group::Hidden;
    auto has = [&](std::string_view c) {
        for (const auto& cat : rule.categories)
            if (cat == c) return true;
        return false;
    };
    if (has("Player")) return Group::Players;
    if (has("Monster")) return Group::Monsters;
    if (has("Chest")) return Group::Chests;
    if (has("Npc")) return Group::Quests;
    return Group::Encounters;
}

} // namespace RadarData::RuleGroups
