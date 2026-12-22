#pragma once

// What runes do to the worth of the monsters a dig unearths, how many monsters a Runeshape's waves
// send up, and which rune each reward option puts in each slot. The Expedition planner prices a
// remnant (a Runeshape) by these, and the runes its propagating slot carries forward to every
// monster unearthed by the same charge or a later one (charges go off in placement order).
//
// The rune effects, the wave model and the monster worths are bnc-anonymous/AutoExpedition's (MIT,
// commit ff6b923: weight_reference_table_defaults.json, Weighing.PacksOfEachWave, Planner's
// compounding rule). Which slots hold which rune is the game's (RuneData.h). See THIRD_PARTY.md.
//
// How runes combine, as AutoExpedition pays them: each rune in force multiplies the monsters'
// worth by (1 + its share); a rune counts once however many slots or remnants bring it; Power and
// Bait ("rune.effect *= +100%") double every other rune's share, using the table's own empowered
// figure where it gives one. A remnant's own runes also change its own waves (more of one rarity,
// fewer of another, spawned or merged monsters); a carried rune brings only its share.

#include "RuneData.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

namespace RadarExpedition {

using RuneSet = uint64_t;  // a bit per Expedition2Runes row, kAnyRune for one not in the table
static_assert(RadarRuneData::kRuneCount < 59, "a rune set holds a bit per rune, four for relics and one for any other");
inline constexpr int kAnyRune = 63;
// A special relic's effect, carried like a rune to what is uncovered after it (Expedition.h kSpecialRelics).
inline constexpr int kGoblinTotemBit = 59, kSulphiteBit = 60, kBeastSkinBit = 61, kRunicHengeBit = 62;

inline constexpr float kNormalWorth = 0.5f, kMagicWorth = 6.45f, kRareWorth = 20.f;

// Monster counts by rarity.
struct Monsters {
    float normal = 0.f, magic = 0.f, rare = 0.f;
    float Worth() const { return normal * kNormalWorth + magic * kMagicWorth + rare * kRareWorth; }
    bool Any() const { return normal > 0.f || magic > 0.f || rare > 0.f; }
};

struct RuneEffect {
    std::string_view name;
    float quantity = 0.f;  // % worth of every monster it reaches ("as increased quantity")
    float more = 0.f;      // % worth on top of that (Opulent)
    float rare = 0.f, rareEmpowered = 0.f;  // % worth of rare monsters (Bond)
    bool empowers = false;                  // Power, Bait
    // On the remnant's own waves only:
    float ownNormal = 0.f, ownMagic = 0.f, ownRare = 0.f;  // % more or fewer of each (Bond, Oath)
    float spawn[3] = {}, spawnEmpowered[3] = {};           // Time: normal, magic, rare added per monster
    float mergeNormal = 0.f, mergeMagic = 0.f;             // Death: runemarked rares per normal, per magic
    float spawnerBoost = 0.f;                              // Oath: % stronger spawning runes (Time)
    float mergeCut = 0.f;                                  // Time: % weaker merging runes (Death)
    // A relic's: not on any remnant, so Power and Bait do not lift it; and the runic henge's lift
    // to each Runeshape's own reward after it (AutoExpedition: x2, then +100).
    bool relic = false;
    float rewardMore = 0.f, rewardFlat = 0.f;
};

// AutoExpedition's table, in percent. A rune it does not know (kAnyRune) is the common 2%.
inline constexpr RuneEffect kRuneEffects[] = {
    {"Fire", 2.01f}, {"Cold", 2.01f}, {"Lightning", 2.01f}, {"Tempest", 2.01f}, {"Momentum", 2.01f},
    {"Bloodletting", 2.f}, {"Stone", 2.01f}, {"Adaptive", 2.f}, {"Arcane", 2.f}, {"Toxic", 2.f},
    {"Electrocuting", 2.01f}, {"Protective", 2.f}, {"Cyclonic", 2.f}, {"Vision", 2.01f}, {"Tidal", 2.01f},
    {"Rebirth", 2.04f}, {"Prismatic", 2.f}, {"Gasp", 2.01f}, {"Moon", 2.01f}, {"Celestial", 2.f},
    {"Opulent", 3.6f, 75.f}, {"Rage", 2.f}, {"Wisdom", 3.52f}, {"Sky", 3.01f}, {"Earth", 3.01f},
    {"Life", 3.f}, {"Ward", 3.01f}, {"Soul", 3.07f},
    {.name = "Bond", .quantity = 3.53f, .rare = 15.f, .rareEmpowered = 18.f, .ownNormal = 34.f, .ownMagic = -78.f, .ownRare = -67.f},
    {.name = "Death", .quantity = 3.56f, .mergeNormal = 2.f, .mergeMagic = 4.f},
    {.name = "Oath", .quantity = 3.55f, .ownNormal = -33.f, .ownMagic = 70.f, .spawnerBoost = 37.f},
    {.name = "Time", .quantity = 3.58f, .spawn = {11.8f, 5.9f, 2.9f}, .spawnEmpowered = {4.7f, 27.f, 21.f}, .mergeCut = 60.f},
    {.name = "Power", .quantity = 3.59f, .empowers = true},
    {.name = "Bait", .quantity = 3.59f, .empowers = true},
};
inline constexpr RuneEffect kAnyRuneEffect{"", 2.f};
// The special relics' effects (AutoExpedition's table; the game's stats agree: item rarity +15% and
// +20% for the goblin totem and the sulphite, beyond-portal chance +30 valued at 10% for the beast skin).
inline constexpr RuneEffect kGoblinTotemEffect{.name = "Goblin totem", .quantity = 15.f, .relic = true};
inline constexpr RuneEffect kSulphiteEffect{.name = "Sulphite stalagmite", .quantity = 20.f, .relic = true};
inline constexpr RuneEffect kBeastSkinEffect{.name = "Crystalline beast skin", .quantity = 10.f, .relic = true};
inline constexpr RuneEffect kRunicHengeEffect{.name = "Runic henge", .relic = true, .rewardMore = 100.f, .rewardFlat = 100.f};

inline bool SameNoCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if ((a[i] | 0x20) != (b[i] | 0x20)) return false;
    return true;
}

inline const RuneEffect& EffectOf(int rune) {
    static const auto table = [] {
        std::array<const RuneEffect*, 64> t{};
        t.fill(&kAnyRuneEffect);
        for (int i = 0; i < RadarRuneData::kRuneCount; ++i)
            for (const auto& e : kRuneEffects)
                if (SameNoCase(e.name, RadarRuneData::kRuneNames[i])) t[static_cast<size_t>(i)] = &e;
        t[kGoblinTotemBit] = &kGoblinTotemEffect;
        t[kSulphiteBit] = &kSulphiteEffect;
        t[kBeastSkinBit] = &kBeastSkinEffect;
        t[kRunicHengeBit] = &kRunicHengeEffect;
        return t;
    }();
    return *table[static_cast<size_t>(rune & 63)];
}

// "Power", "Power Rune" or "power" -> its row; kAnyRune for a name the table does not have.
inline int RuneIndex(std::string_view name) {
    while (!name.empty() && name.front() == ' ') name.remove_prefix(1);
    while (!name.empty() && name.back() == ' ') name.remove_suffix(1);
    if (name.size() > 5 && SameNoCase(name.substr(name.size() - 5), " rune")) name.remove_suffix(5);
    for (int i = 0; i < RadarRuneData::kRuneCount; ++i)
        if (SameNoCase(name, RadarRuneData::kRuneNames[i])) return i;
    return kAnyRune;
}

inline RuneSet Bit(int rune) { return RuneSet{1} << (rune & 63); }

// The runes worth carrying on, as marked on the map: Opulent, and Power, which lifts the others.
inline std::string CarriedMark(RuneSet carried) {
    std::string out;
    for (const char* name : {"Opulent", "Power"}) {
        const int rune = RuneIndex(name);
        if (rune != kAnyRune && (carried & Bit(rune))) out += (out.empty() ? "" : ", ") + std::string(name);
    }
    return out;
}

// The host's list of names, "Cold, Time", as a set.
inline RuneSet RuneSetOf(std::string_view list) {
    RuneSet out = 0;
    while (!list.empty()) {
        const size_t comma = list.find(',');
        const std::string_view name = list.substr(0, comma);
        if (name.find_first_not_of(' ') != std::string_view::npos) out |= Bit(RuneIndex(name));
        list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
    }
    return out;
}

// The worth of these monsters with `runes` in force, `own` among them being the remnant's own
// (whose effects on its own waves apply too). Runemarked rares (Death's merges) are not changed
// by runes, as AutoExpedition's table has them.
inline float WorthWith(Monsters m, RuneSet runes, RuneSet own) {
    if (!runes) return m.Worth();
    bool lift = false;
    for (RuneSet r = runes; r; r &= r - 1) lift |= EffectOf(std::countr_zero(r)).empowers;
    auto lifted = [&](const RuneEffect& e) { return lift && !e.empowers && !e.relic ? 2.f : 1.f; };

    float spawnerBoost = 0.f, mergeCut = 0.f;
    for (RuneSet r = own; r; r &= r - 1) {
        const RuneEffect& e = EffectOf(std::countr_zero(r));
        m.normal *= 1.f + e.ownNormal / 100.f;
        m.magic *= 1.f + e.ownMagic / 100.f;
        m.rare *= 1.f + e.ownRare / 100.f;
        spawnerBoost += e.spawnerBoost;
        mergeCut += e.mergeCut;
    }
    float runemarked = 0.f;
    for (RuneSet r = own; r; r &= r - 1) {
        const RuneEffect& e = EffectOf(std::countr_zero(r));
        const float* spawn = lift && !e.empowers ? e.spawnEmpowered : e.spawn;
        if (spawn[0] + spawn[1] + spawn[2] > 0.f) {
            const float per = (m.normal + m.magic + m.rare) * (1.f + spawnerBoost / 100.f) / 100.f;
            m.normal += per * spawn[0];
            m.magic += per * spawn[1];
            m.rare += per * spawn[2];
        }
    }
    for (RuneSet r = own; r; r &= r - 1) {
        const RuneEffect& e = EffectOf(std::countr_zero(r));
        runemarked += (m.normal * e.mergeNormal + m.magic * e.mergeMagic) / 100.f * std::max(0.f, 1.f - mergeCut / 100.f);
    }

    float all = 1.f, rare = 1.f;
    for (RuneSet r = runes; r; r &= r - 1) {
        const RuneEffect& e = EffectOf(std::countr_zero(r));
        const float x = lifted(e);
        all *= (1.f + e.quantity * x / 100.f) * (1.f + e.more * x / 100.f);
        rare *= 1.f + (x > 1.f && e.rareEmpowered > 0.f ? e.rareEmpowered : e.rare) / 100.f;
    }
    const float rareWorth = m.rare * kRareWorth;
    return (m.Worth() - rareWorth) * all + rareWorth * all * rare + runemarked * kRareWorth;
}

// A Runeshape's own reward with these runes in force: the runic henge's lift.
inline float RewardWith(float reward, RuneSet runes) {
    for (RuneSet r = runes; r; r &= r - 1) {
        const RuneEffect& e = EffectOf(std::countr_zero(r));
        reward = reward * (1.f + e.rewardMore / 100.f) + e.rewardFlat;
    }
    return reward;
}

// A remnant's waves with nothing done before it and no map mods: AutoExpedition's packs per wave
// (3.54 in wave 3 of five, x1.13 a later wave, x1.04 a wave beyond five), a pack rare or magic in
// proportion to its weight (rare 0.13 x1.39 a later wave, magic 0.3, normal 1), and what each pack
// holds (a rare and 2.6 escorts, 1.96 magic, 1.83 normal). One wave per rune the recipe uses.
inline Monsters RemnantWaves(int waves) {
    Monsters out;
    for (int w = 1; w <= waves; ++w) {
        const float packs = 3.54f * std::pow(1.13f, static_cast<float>(w - 3)) * std::pow(1.04f, static_cast<float>(waves - 5));
        const float rareOdds = 0.13f * std::pow(1.39f, static_cast<float>(w - 3));
        const float magicOdds = 0.3f;
        const float total = 1.f + rareOdds + magicOdds;
        out.rare += packs * rareOdds / total;
        out.normal += packs * rareOdds / total * 2.6f + packs / total * 1.83f;
        out.magic += packs * magicOdds / total * 1.96f;
    }
    return out;
}

// A monster marker's pack (AutoExpedition: an elite marker 1.05 rare, 0.41 magic, 0.77 normal; a
// monster marker 1.39 normal, 0.74 magic, 0.095 rare), scaled to the worth set for it.
inline Monsters MarkerMonsters(bool elite, float worth) {
    const Monsters m = elite ? Monsters{0.77f, 0.41f, 1.05f} : Monsters{1.39f, 0.74f, 0.095f};
    const float s = m.Worth() > 0.f ? worth / m.Worth() : 0.f;
    return {m.normal * s, m.magic * s, m.rare * s};
}

// The runes a reward option puts on its remnant, per slot (kNoRune where the recipes leave it open):
// the game's recipes of that size that have the remnant's anchor rune in its slot, the option's
// propagating runes in the propagating slots and (when any do) the option's reward; where several
// fit, only the slots they agree on. Always holds the anchor and the propagating runes.
inline std::vector<uint8_t> OptionSlots(int size, std::string_view reward, int count, int anchor, int anchorPos,
                                        const std::vector<int>& propagatingSlots, RuneSet propagating) {
    using namespace RadarRuneData;
    std::vector<uint8_t> out(static_cast<size_t>(std::max(0, size)), kNoRune);
    if (size <= 0 || size > kMostSlots) return out;
    auto fits = [&](const Recipe& r, bool byReward) {
        if (r.size != size) return false;
        if (anchor >= 0 && anchorPos >= 0 && anchorPos < size && r.runes[anchorPos] != anchor) return false;
        RuneSet at = 0;
        for (int s : propagatingSlots)
            if (s >= 0 && s < size) at |= Bit(r.runes[s]);
        if (at != (propagating & ~Bit(kAnyRune))) return false;
        return !byReward || (r.count == count && SameNoCase(r.reward, reward));
    };
    for (bool byReward : {true, false}) {
        bool any = false;
        for (const Recipe& r : kRecipes) {
            if (!fits(r, byReward)) continue;
            for (int s = 0; s < size; ++s)
                out[static_cast<size_t>(s)] = !any || out[static_cast<size_t>(s)] == r.runes[s] ? r.runes[s] : kNoRune;
            any = true;
        }
        if (any) break;
    }
    if (anchor >= 0 && anchorPos >= 0 && anchorPos < size) out[static_cast<size_t>(anchorPos)] = static_cast<uint8_t>(anchor);
    return out;
}

// A slot list as a set; an open slot counts as some other rune.
inline RuneSet SetOfSlots(const std::vector<uint8_t>& slots) {
    RuneSet out = 0;
    for (uint8_t s : slots) out |= Bit(s == RadarRuneData::kNoRune ? kAnyRune : s);
    return out;
}

} // namespace RadarExpedition
