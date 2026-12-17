#pragma once

// Expedition (the dig with the detonator and explosives): what the planner reads, without drawing.
//
// The game facts here are from yokkenUA/RunecraftHelper (a GameHelper2 plugin with no licence: only
// its findings are used, no code) as recorded with their history in immo0815/immo-poe (MIT,
// schema/poe2.offsets.json): the entity paths, the bases of reach and blast radius, the detonator's
// "activated" state, and the explosive controller's place in ServerData. What the markers' models
// mean, the props' blast radii and the default worths are bnc-anonymous/AutoExpedition's (MIT,
// commit ff6b923). See THIRD_PARTY.md.
//
// Every memory read goes through the host's guarded Memory.Read and is checked before it is
// believed; a wrong offset reads as "not known", never as a number.

#include "ExpeditionRunes.h"  // the relic effect bits
#include "QuestLog.h"  // RadarQuest::ReadFn, PlausiblePtr

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace RadarExpedition {

using ReadFn = RadarQuest::ReadFn;

enum class Kind { None, Detonator, Explosive, Marker, Remnant, Monolith, Strongbox, Prop, Boss, Sentry, Other };

inline constexpr std::string_view kObjects = "Metadata/MiscellaneousObjects/Expedition/";
inline constexpr std::string_view kMonolith = "Expedition2/Expedition2Encounter";
inline constexpr std::string_view kStrongboxes = "Metadata/Chests/StrongBoxes/";
// For the far-entity scan: a substring each (RadarFar::MatchesAnyTerm, no wildcard).
// The far scan looks for this in every map while the planner is on, and for kFarTerms once found.
inline constexpr const char* kDetonatorTerm = "Metadata/MiscellaneousObjects/Expedition/ExpeditionDetonator";
inline constexpr const char* kFarTerms =
    "Metadata/MiscellaneousObjects/Expedition/|Expedition2/Expedition2Encounter|StrongboxExpedition|"
    "ExplodingFill_BoomBarrel|Objects/FaridunExplosive|Objects/OilWell|STANDALONEExpedition|Sentinel/SentinelRandomEncounterObject|"
    "UniqueVaalStrongbox|ClamChest|SirenEgg|SubareaEntrance|GateBlocker|KaruiGateExplodable|BossCave|"
    "BlackKnightEntrance|WispTrap_|RhoaEncounterGate|Objects/BossEgg|GoblinSwapDoodad|Objects/ArenaGate|"
    "AntSpawnerProxxy|ExpeditionMapChest|Zealots/VaalZealot|ExplodingFill_BoxxesofGold|DigsiteDestructable|"
    "EncasedShrine|Lighthouse_Destructable|DevourerSegment|Objects/RootBlocker|ExpeditionUltimatiumRelic|"
    "ShatterDoodadNoLoot";

// An explodable prop: how far its own blast surely uncovers, and how far it may reach. The game
// states each prop's radius (inherent_explosion_radius, read by bnc-anonymous/AutoExpedition, MIT);
// RunecraftHelper measured a little less for two of them. Coverage takes the smaller figure, keeping
// avoided remnants clear the larger.
struct PropBlast {
    float sure = 0.f;
    float most = 0.f;
};

inline PropBlast PropBlastOf(std::string_view path) {
    path = path.substr(0, path.find('@'));
    if (path.find("Leagues/Expedition/") == std::string_view::npos) return {};
    if (path.find("ExplodingFill_BoomBarrel") != std::string_view::npos) return {55.f, 60.f};
    if (path.find("/Objects/FaridunExplosive") != std::string_view::npos) return {74.f, 80.f};
    if (path.find("/Objects/OilWell") != std::string_view::npos) return {110.f, 112.f};
    return {};
}

struct OtherTarget;
inline const OtherTarget* OtherTargetOf(std::string_view path, std::string_view model = {});
inline constexpr std::string_view kVaalStrongboxPath = "Metadata/Chests/StrongBoxes/Unique/UniqueVaalStrongboxInteractionObject";

inline Kind KindOf(std::string_view path) {
    path = path.substr(0, path.find('@'));
    if (path.find(kMonolith) != std::string_view::npos) return Kind::Monolith;
    // A strongbox the dig buries: Metadata/Chests/StrongBoxes/<Type>StrongboxExpedition.
    if (path.rfind(kStrongboxes, 0) == 0 && path.size() > 10 && path.substr(path.size() - 10) == "Expedition")
        return Kind::Strongbox;
    if (path == kVaalStrongboxPath) return Kind::Strongbox;
    if (PropBlastOf(path).sure > 0.f) return Kind::Prop;
    // A boss frozen in the dig, freed by a blast (a tablet's "additional frozen boss",
    // map_expedition_num_frozen_bosses_+): Metadata/Monsters/<Family>/<Boss>STANDALONEExpedition,
    // five of them in 1.0 MonsterVarieties (Zekoa, Oloton, Tetzcatl, Yaota, Xilozoma).
    if (path.rfind("Metadata/Monsters/", 0) == 0 && path.size() > 20 && path.substr(path.size() - 20) == "STANDALONEExpedition")
        return Kind::Boss;
    // A dormant Verisium Sentry: a blast wakes it into an allied drone that empowers monsters. It is
    // filed with the scenery and its path never says Expedition (bnc-anonymous/AutoExpedition, MIT).
    if (path == "Metadata/MiscellaneousObjects/Sentinel/SentinelRandomEncounterObject") return Kind::Sentry;
    if (OtherTargetOf(path)) return Kind::Other;
    if (path.rfind(kObjects, 0) != 0) return Kind::None;
    const std::string_view name = path.substr(kObjects.size());
    if (name == "ExpeditionDetonator") return Kind::Detonator;
    if (name == "ExpeditionExplosive") return Kind::Explosive;
    if (name == "ExpeditionMarker") return Kind::Marker;
    if (name == "ExpeditionRelic") return Kind::Remnant;
    return Kind::None;
}

// What a target is, for its worth. A Grand dig's reward chests say their type by map icon
// (MinimapIcons.dat "RewardChest<Type>"); every other marker by its model, which also tells a buried
// chest's rarity from a monster's marker (bnc-anonymous/AutoExpedition's findings, MIT).
enum Reward : int {
    kCurrencyRare, kCurrency, kUnique, kRunes, kGems, kGear, kMaps, kGrandOther,
    kChestRare, kChestMagic, kChestNormal, kRareMonster, kMonster, kStrongbox, kResearchStrongbox, kUnknown,
    // After kUnknown: worths are saved by position, so a new one goes on the end.
    kFrozenBoss, kSentry, kVaalStrongbox, kClam, kSirenEgg, kEntrance, kWispTrap, kFrozenMonster, kCagedRares,
    kBossEgg, kGoblinHut, kArenaGate, kAntHill, kFrozenChest, kGate, kCaveWall, kScenery, kKaruiTotem, kRunicHenge,
    kGoblinTotem, kSulphite, kBeastSkin,
    kRewardCount
};
inline constexpr const char* kRewardNames[kRewardCount] = {
    "Rare currency", "Currency", "Uniques", "Runes", "Gems", "Armour and weapons", "Maps", "Other reward chest",
    "Rare chest", "Magic chest", "Chest", "Rare monster marker", "Monster marker", "Strongbox",
    "Researcher's strongbox", "Marker not yet seen", "Frozen boss", "Verisium Sentry", "Vaal strongbox", "Clam (gold)",
    "Siren egg", "Way into a sub-area", "Imprisoned wisp", "Frozen zealot", "Caged rares", "Devourer egg (boss)",
    "Goblin hut", "Arena gate", "Ant hill", "Frozen chest", "Gate (chests behind)", "Cave wall (Wastes)",
    "Other blast scenery", "Karui totem", "Runic henge", "Goblin totem", "Sulphite stalagmite",
    "Crystalline beast skin"};

// Defaults from AutoExpedition's own table: its relative worths, here read as chaos. The monster
// markers are its pack figures summed (a rare marker 1.05 rares, 0.41 magic, 0.77 normal at 20 /
// 6.45 / 0.5; a monster marker 1.39 normal, 0.74 magic, 0.095 rare); a type it does not price is 1.
// A frozen boss is 60, as each of the five is in its table (the same as a monolith's boss); a
// Verisium Sentry is its 22.3. The rest are its table's too: three caged rares at 20 each.
inline constexpr float kDefaultWorth[kRewardCount] = {
    90.f, 10.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 6.55f, 3.25f, 1.62f, 24.f, 7.4f, 5.f, 40.f, 1.f, 60.f, 22.3f,
    20.f, 10.5f, 3.f, 5.f, 10.f, 2.f, 60.f, 60.f, 10.f, 120.f, 5.f, 10.f, 10.f, 60.f, 1.f,
    10.f, 1.f, 1.f, 1.f, 1.f};

inline Reward RewardOf(std::string_view icon) {
    constexpr std::string_view prefix = "RewardChest";
    if (icon.rfind(prefix, 0) != 0) return kUnknown;
    const std::string_view t = icon.substr(prefix.size());
    if (t == "CurrencyRare") return kCurrencyRare;
    if (t == "Currency") return kCurrency;
    if (t == "Unique") return kUnique;
    if (t == "Runes") return kRunes;
    if (t == "Gems") return kGems;
    if (t == "Armour" || t == "Weapons" || t == "Trinkets") return kGear;
    if (t == "Maps") return kMaps;
    return kGrandOther;
}

inline bool ContainsNoCase(std::string_view hay, std::string_view needle) {
    return std::search(hay.begin(), hay.end(), needle.begin(), needle.end(), [](char a, char b) {
               return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
           }) != hay.end();
}

// A marker's type from its map icon, else its model (Animated path): "elitemarker", "monstermarker",
// "chestmarker3" (rare), "chestmarker2" (magic), "chestmarker_signpost" (normal); a Grand dig's chests
// wear ChestMarkers/Chest<Type> and are told apart by icon. An empty model (art not streamed in yet)
// or an unknown one is kUnknown, not assumed to be a plain chest.
inline Reward MarkerReward(std::string_view icon, std::string_view model) {
    if (const Reward r = RewardOf(icon); r != kUnknown) return r;
    if (ContainsNoCase(model, "elitemarker")) return kRareMonster;
    if (ContainsNoCase(model, "monstermarker")) return kMonster;
    if (ContainsNoCase(model, "chestmarkers/")) return kGrandOther;
    if (ContainsNoCase(model, "chestmarker3")) return kChestRare;
    if (ContainsNoCase(model, "chestmarker2")) return kChestMagic;
    if (ContainsNoCase(model, "chestmarker_signpost")) return kChestNormal;
    return kUnknown;
}

inline Reward StrongboxReward(std::string_view path) {
    if (path.substr(0, path.find('@')) == kVaalStrongboxPath) return kVaalStrongbox;
    return path.find("ResearchStrongbox") != std::string_view::npos ? kResearchStrongbox : kStrongbox;
}

// Blast targets that are not markers, remnants or monoliths, by a fragment of their path, with how far
// past the blast radius one is caught in grid cells (bnc-anonymous/AutoExpedition's classifier, worths
// and measured extents, MIT). Mostly logbook sites; each is valued until the detonator is pressed.
// shortcut: named objects only. AutoExpedition also takes anything carrying the game's glow_epk state
// (what a blast acts on), which needs state names; add that if the SDK ever reads them by name.
struct OtherTarget {
    std::string_view fragment;
    Reward reward;
    float extent;
    bool wall = false;  // a gate or barrier across the ground, open only once the detonation breaks it
};
inline constexpr OtherTarget kOtherTargets[] = {
    {"ClamChest", kClam, 2.3f},
    {"SirenEgg", kSirenEgg, 17.3f},
    {"SubareaEntrance", kEntrance, 17.3f},
    {"GateBlocker", kGate, 4.28f, true},
    {"KaruiGateExplodable", kEntrance, 17.3f, true},
    {"BossCave", kEntrance, 17.3f},
    {"Expedition2BlackKnightEntrance", kGate, 2.25f, true},
    {"Objects/WispTrap_", kWispTrap, 3.25f},
    {"RhoaEncounterGate", kCagedRares, 2.25f},
    {"Logbook_Gully/Objects/BossEgg", kBossEgg, 17.3f},
    {"Objects/GoblinSwapDoodad", kGoblinHut, 15.f},
    {"Objects/ArenaGate", kArenaGate, 2.25f, true},
    {"Objects/AntSpawnerProxxy", kAntHill, 2.25f},
    {"Objects/ExpeditionMapChest", kFrozenChest, 2.25f},
    {"ExplodingFill_BoxxesofGold", kScenery, 2.25f},
    {"DigsiteDestructable", kScenery, 2.25f},
    {"EncasedShrine", kScenery, 2.25f},
    {"Lighthouse_Destructable", kScenery, 2.25f},
    {"DevourerSegment", kScenery, 2.25f},
    {"Objects/RootBlocker", kScenery, 2.25f, true},
    {"ExpeditionUltimatiumRelic", kScenery, 2.25f},
    {"ShatterDoodadNoLoot", kScenery, 2.25f},  // by its model, see OtherTargetOf
};
// A zealot frozen in the dig: Metadata/Monsters/VaalMonsters/Zealots/VaalZealot<Type>Expedition.
inline constexpr OtherTarget kFrozenZealot{"Zealots/VaalZealot", kFrozenMonster, 2.25f};
// A no-loot shatter doodad is worth what its model hides: the Wastes cave wall, or a Karui fence gate.
inline constexpr OtherTarget kWastesCaveWall{"wastescavewall", kCaveWall, 17.3f, true};
inline constexpr OtherTarget kKaruiFenceGate{"karui_fence_gate", kEntrance, 2.25f, true};

// model: the Animated path, needed only for a ShatterDoodadNoLoot (NeedsModel).
inline const OtherTarget* OtherTargetOf(std::string_view path, std::string_view model) {
    path = path.substr(0, path.find('@'));
    if (path.find("ShatterDoodadNoLoot") != std::string_view::npos) {
        if (ContainsNoCase(model, kWastesCaveWall.fragment)) return &kWastesCaveWall;
        if (ContainsNoCase(model, kKaruiFenceGate.fragment)) return &kKaruiFenceGate;
    }
    if (path.rfind("Metadata/Monsters/VaalMonsters/Zealots/", 0) == 0 && path.size() > 10
        && path.substr(path.size() - 10) == "Expedition")
        return &kFrozenZealot;
    // Each siren nest also has SirenEgg*Spawner pins, which nothing sets off.
    if (path.find("SirenEgg") != std::string_view::npos && path.find("Spawner") != std::string_view::npos) return nullptr;
    for (const auto& o : kOtherTargets)
        if (path.find(o.fragment) != std::string_view::npos) return &o;
    return nullptr;
}
// A special relic: an ordinary remnant (ExpeditionRelic) told by its modifier, or by its model where
// the modifiers have not streamed in. Each is worth its own weight instead of a remnant's, and all but
// the Karui totem carry an effect to what is uncovered after them (bnc-anonymous/AutoExpedition, MIT;
// the goblin totem has no model there).
struct SpecialRelic {
    std::string_view mod;    // its Upside modifier, matched whole
    std::string_view mod2;   // the Modifier form AutoExpedition also lists
    std::string_view model;  // a fragment of its Animated path; empty = by modifier only
    Reward reward;
    int effectBit;  // ExpeditionRunes.h, or -1 for none
};
inline constexpr SpecialRelic kSpecialRelics[] = {
    {"ExpeditionRelicUpsideSpecialKaruiTotem", "ExpeditionRelicModifierSpecialKaruiTotem", "wasteskaruitotem", kKaruiTotem, -1},
    {"ExpeditionRelicUpsideSpecialRunicHenge", "ExpeditionRelicModifierSpecialRunicHenge", "heathhenge", kRunicHenge, kRunicHengeBit},
    {"ExpeditionRelicUpsideSpecialGoblinTotem", "ExpeditionRelicModifierSpecialGoblinTotem", "", kGoblinTotem, kGoblinTotemBit},
    {"ExpeditionRelicUpsideSpecialSulphite", "ExpeditionRelicModifierSpecialSulphite", "wastessulphitepillar", kSulphite, kSulphiteBit},
    {"ExpeditionRelicModifierBeastSkin", "ExpeditionRelicModifierBeastSkin", "crystallinebeastskincluster", kBeastSkin, kBeastSkinBit},
};

inline const SpecialRelic* SpecialRelicOf(const std::vector<std::string>& mods, std::string_view model) {
    for (const auto& s : kSpecialRelics)
        for (const auto& m : mods)
            if (m == s.mod || m == s.mod2) return &s;
    for (const auto& s : kSpecialRelics)
        if (!s.model.empty() && ContainsNoCase(model, s.model)) return &s;
    return nullptr;
}

inline bool NeedsModel(std::string_view path) { return path.find("ShatterDoodadNoLoot") != std::string_view::npos; }

// A remnant's mod id, readable: "ExpeditionRelicDownsideMonsterLife2" -> "Downside: Monster Life".
inline std::string ModLabel(std::string_view id) {
    std::string_view rest = id;
    std::string out;
    for (std::string_view pre : {"ExpeditionRelicUpside", "ExpeditionRelicDownside", "ExpeditionRelicModifier",
                                 "ExpeditionRelic"})
        if (rest.rfind(pre, 0) == 0) {
            out = pre == "ExpeditionRelicUpside" ? "Upside: " : pre == "ExpeditionRelicDownside" ? "Downside: " : "";
            rest.remove_prefix(pre.size());
            break;
        }
    while (!rest.empty() && (std::isdigit(static_cast<unsigned char>(rest.back())) || rest.back() == '_')) rest.remove_suffix(1);
    for (size_t i = 0; i < rest.size(); ++i) {
        const char c = rest[i];
        if (i > 0 && std::isupper(static_cast<unsigned char>(c)) && !std::isupper(static_cast<unsigned char>(rest[i - 1])))
            out += ' ';
        out += c;
    }
    return out.empty() ? std::string(id) : out;
}

inline bool IsDownside(std::string_view modId) { return modId.find("Downside") != std::string_view::npos; }

// The area's expedition modifiers (GameService::GetAreaMods stat ids), summed.
struct AreaMods {
    int placementPct = 0;   // map_expedition_maximum_placement_distance_+%
    int radiusPct = 0;      // map_expedition_explosion_radius_+%
    int areaPct = 0;        // map_expedition_explosion_area_of_effect_+%
    int explosivesPct = 0;  // map_expedition_explosives_+%
    bool oneExplosive = false;  // map_expedition_only_one_explosive
    bool logbook = false;       // map_expedition_is_logbook_area

    void Add(std::string_view stat, int value) {
        if (stat == "map_expedition_maximum_placement_distance_+%") placementPct += value;
        else if (stat == "map_expedition_explosion_radius_+%") radiusPct += value;
        else if (stat == "map_expedition_explosion_area_of_effect_+%") areaPct += value;
        else if (stat == "map_expedition_explosives_+%") explosivesPct += value;
        else if (stat == "map_expedition_only_one_explosive") oneExplosive |= value != 0;
        else if (stat == "map_expedition_is_logbook_area") logbook |= value != 0;
    }
};

// A Grand expedition or a Logbook has the longer reach and the larger blast. The engine decides by
// an area-type test nobody has decoded; a Logbook is known by its area, a Grand one by its charge
// total reaching 10 (RunecraftHelper's proxy).
inline constexpr int kGrandChargeThreshold = 10;

// The player's say on one monolith (the Expedition rewards window): the plan weighs it as usual, goes
// for it whatever it is worth, or leaves it out. An idea from Aloqq/ExpeditionPlanner (Auto / Force /
// Skip); kept with the dig, so it holds after a trip to the hideout.
enum class MonolithChoice : int { Skip = -1, Auto = 0, Force = 1 };
inline constexpr float kForceBonus = 100000.f;  // added to a forced monolith's worth in the plan, never shown
inline MonolithChoice NextChoice(MonolithChoice c) {
    return c == MonolithChoice::Auto ? MonolithChoice::Force : c == MonolithChoice::Force ? MonolithChoice::Skip : MonolithChoice::Auto;
}
inline const char* ChoiceName(MonolithChoice c) {
    return c == MonolithChoice::Force ? "Force" : c == MonolithChoice::Skip ? "Skip" : "Auto";
}

// What the map's monoliths offer: each one's best priced reward, done ones left out, skipped ones
// counted (the map is worth them whether or not the plan takes them). Against a threshold (0 = none)
// it says whether the map is worth running: 1 farm, 0 skip, -1 no threshold or no price yet.
struct MapWorth {
    float chaos = 0.f;
    int monoliths = 0, unpriced = 0;
    int Verdict(float threshold) const { return threshold <= 0.f || monoliths == unpriced ? -1 : chaos >= threshold ? 1 : 0; }
};
inline void AddMonolith(MapWorth& w, float bestPrice, bool completed) {
    if (completed) return;
    ++w.monoliths;
    if (bestPrice > 0.f) w.chaos += bestPrice;
    else ++w.unpriced;
}

struct Physics {
    bool grand = false;
    float reach = 90.f;   // grid cells a charge may be placed from the previous one, along the ground
    float radius = 30.f;  // grid cells a blast uncovers
};

// Bases in grid cells, from the game's own code (RunecraftHelper's disassembly): reach 108 / 90,
// radius 37 / 30, each scaled by its map modifier. The game works in integers and truncates
// (bnc-anonymous/AutoExpedition, MIT, read off the routines that apply them): the reach is
// (100 + placement%) * base / 100; an area-of-effect modifier scales the area, so the radius takes
// the integer square root of (100 + area%) * 100, over 100, times (1 + radius%), times the base. At
// +8% area that is 30, where a float root gives 31 and the game leaves the extra cell unlit.
inline int AreaRootPercent(int areaPct) {
    const int squared = std::max(0, (areaPct + 100) * 100);
    int root = static_cast<int>(std::sqrt(static_cast<double>(squared)));
    while (root > 0 && root * root > squared) --root;
    while ((root + 1) * (root + 1) <= squared) ++root;
    return root;
}

inline Physics PhysicsFor(bool grand, const AreaMods& m) {
    Physics p;
    p.grand = grand;
    p.reach = std::floor(std::max(1.f, 100.f + static_cast<float>(m.placementPct)) * (grand ? 108.f : 90.f) / 100.f);
    const float scale = std::max(0.01f, static_cast<float>(AreaRootPercent(m.areaPct)) / 100.f)
                        * std::max(0.01f, 1.f + static_cast<float>(m.radiusPct) / 100.f);
    p.radius = std::max(1.f, std::floor((grand ? 37.f : 30.f) * scale));
    return p;
}

// How far past the blast radius a thing is still caught: a blast catches a thing when it reaches
// its edge. AutoExpedition (MIT) measured it from where the placement circle lights and unlights
// each object: 2.25 cells for a marker, a remnant and anything else one cell across, about 4.3 for
// a buried strongbox (two cells across), 5.2 for a barrel.
// shortcut: the Faridun explosive and oil well take the one-cell figure; measure them if a plan
// misses one by a few cells.
inline float ExtentOf(Kind kind, std::string_view path) {
    if (kind == Kind::Strongbox) return 4.25f;
    if (kind == Kind::Other) return OtherTargetOf(path) ? OtherTargetOf(path)->extent : 2.25f;
    if (kind == Kind::Prop && path.find("ExplodingFill_BoomBarrel") != std::string_view::npos) return 5.2f;
    return 2.25f;
}

// How many charges, in placement order, have gone off since the detonator was pressed. A charge
// seen since then and gone now went off, and so did every charge before it: the chain goes off in
// order. A charge never seen (out of the game's range for the player) goes with the next seen one.
// shortcut: a seen charge that leaves the player's range counts as gone off; the game's own
// "exploded" state would tell them apart if a drawn blast ever drops early.
inline size_t ChargesGoneOff(const std::vector<bool>& seen, const std::vector<bool>& liveNow) {
    size_t gone = 0;
    for (size_t i = 0; i < seen.size() && i < liveNow.size(); ++i)
        if (seen[i] && !liveNow[i]) gone = i + 1;
    return gone;
}

// The charge total before the game holds it (its controller exists only once a charge is down):
// 5 on a map, 20 in a Logbook, scaled by the explosives modifier.
// shortcut: the bases are players' counts, not read from the game; the info window marks the total
// "estimated" until the controller resolves, and the plan is redone when it does.
inline int EstimatedCharges(const AreaMods& m) {
    if (m.oneExplosive) return 1;
    const float base = m.logbook ? 20.f : 5.f;
    return std::clamp(static_cast<int>(std::lround(base * (1.f + m.explosivesPct / 100.f))), 1, 64);
}

// The explosive controller hangs off ServerData; its slot has moved with patches (0x2618, 0x2598,
// 0x2730 on 1.0), so a window of ServerData is searched for the object that proves itself: its type
// id 0x33 at +0x30 and a pointer back to this very ServerData at +0x48. Its placement state (a
// one-element container at +0x1E0) holds the map's charge TOTAL as a byte at +0x68 and the placed
// charges' grid points as a vector at +0x40.
struct ControllerOffsets {
    uint32_t scanFrom = 0x2000, scanTo = 0x3000;
    uint32_t typeIdAt = 0x30;
    int32_t typeId = 0x33;
    uint32_t managerAt = 0x48;
    uint32_t placementAt = 0x1E0;
    uint32_t placedVec = 0x40;
    uint32_t totalAt = 0x68;
};

struct Charges {
    bool known = false;  // read from the game's controller
    int total = 0;
    std::vector<std::pair<int, int>> placed;  // grid points, in placement order
    uint32_t slot = 0;   // where in ServerData the controller was found
};

inline Charges ReadCharges(const ReadFn& read, uintptr_t serverData, uint32_t& cachedSlot,
                           const ControllerOffsets& o = {}) {
    Charges c;
    if (!serverData) return c;
    auto ptr = [&](uintptr_t a) -> uint64_t {
        uint64_t v = 0;
        return read(a, &v, sizeof(v)) && RadarQuest::PlausiblePtr(v) ? v : 0;
    };
    auto proves = [&](uint64_t ctl) {
        int32_t type = 0;
        return ctl && read(static_cast<uintptr_t>(ctl + o.typeIdAt), &type, sizeof(type)) && type == o.typeId
               && ptr(static_cast<uintptr_t>(ctl + o.managerAt)) == serverData;
    };
    uint64_t ctl = 0;
    if (cachedSlot && proves(ptr(serverData + cachedSlot))) ctl = ptr(serverData + cachedSlot);
    if (!ctl) {
        cachedSlot = 0;
        std::vector<uint64_t> window((o.scanTo - o.scanFrom) / 8);
        if (!read(serverData + o.scanFrom, window.data(), window.size() * 8)) return c;
        for (size_t i = 0; i < window.size() && !ctl; ++i)
            if (RadarQuest::PlausiblePtr(window[i]) && proves(window[i])) {
                ctl = window[i];
                cachedSlot = o.scanFrom + static_cast<uint32_t>(i * 8);
            }
        if (!ctl) return c;
    }
    const uint64_t state = ptr(static_cast<uintptr_t>(ctl + o.placementAt));
    if (!state || !ptr(static_cast<uintptr_t>(state))) return c;  // the state object starts with its vtable
    uint8_t total = 0;
    if (!read(static_cast<uintptr_t>(state + o.totalAt), &total, 1) || total < 1 || total > 64) return c;
    uint64_t vec[2] = {};
    if (!read(static_cast<uintptr_t>(state + o.placedVec), vec, sizeof(vec))) return c;
    if (vec[0] || vec[1]) {  // { 0, 0 } before the first charge: none placed, not a failed read
        if (!RadarQuest::PlausiblePtr(vec[0]) || vec[1] < vec[0] || (vec[1] - vec[0]) % 8 || vec[1] - vec[0] > 64 * 8)
            return c;
        std::vector<int32_t> pts(static_cast<size_t>((vec[1] - vec[0]) / 4));
        if (!pts.empty() && !read(static_cast<uintptr_t>(vec[0]), pts.data(), pts.size() * 4)) return c;
        for (size_t i = 0; i + 1 < pts.size(); i += 2) c.placed.emplace_back(pts[i], pts[i + 1]);
    }
    c.known = true;
    c.total = total;
    c.slot = cachedSlot;
    return c;
}

} // namespace RadarExpedition
