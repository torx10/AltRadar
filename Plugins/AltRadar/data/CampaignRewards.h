#pragma once

// Permanent campaign rewards (skill points, spirit, resistances, life, ascendancy trials), summed
// from the route's reward text: what a character has collected and what the campaign holds. And
// the experience band around the area level. No SDK.

#include "CampaignGuide.h"

#include <cctype>
#include <cstdlib>
#include <functional>
#include <string>
#include <string_view>

namespace RadarCampaign {

struct RewardTotals {
    int skillPoints = 0;
    int weaponSetPoints = 0;
    int spirit = 0;
    int res[3] = {0, 0, 0};  // fire, cold, lightning, in %
    int life = 0;
    int lifePct = 0;
    int manaPct = 0;
    int charmSlots = 0;
    unsigned ascendancies = 0;  // bit per trial: 1st, 2nd...

    // The guides disagree on which quest points are weapon set points (the PoE2 wiki: all of them),
    // so the two are shown together.
    int QuestPoints() const { return skillPoints + weaponSetPoints; }
    int AscendancyCount() const {
        int n = 0;
        for (unsigned bits = ascendancies; bits; bits &= bits - 1) ++n;
        return n;
    }
};

/// Adds the permanent rewards in one step's reward text ("+2 Skill Points, Spirit Gem Lv4") to
/// `t`. Returns true when there was any. Items, gems and one-off loot are not permanent.
inline bool AddPermanent(std::string_view rewards, RewardTotals& t) {
    bool any = false;
    while (!rewards.empty()) {
        const size_t comma = rewards.find(", ");
        std::string part(rewards.substr(0, comma));
        rewards = comma == std::string_view::npos ? std::string_view{} : rewards.substr(comma + 2);
        for (char& c : part) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto has = [&](const char* word) { return part.find(word) != std::string::npos; };

        if (has("ascendancy") && !part.empty() && part[0] >= '1' && part[0] <= '9') {
            t.ascendancies |= 1u << (part[0] - '1');
            any = true;
            continue;
        }
        // A choice ("+25% Stun Threshold or +25% Mana Regeneration Rate") is none of its options.
        if (part.empty() || part[0] != '+' || has(" or ")) continue;
        char* end = nullptr;
        const long n = std::strtol(part.c_str() + 1, &end, 10);
        if (n <= 0) continue;
        const bool pct = *end == '%';
        const int v = static_cast<int>(n);
        if (has("weapon set skill point")) t.weaponSetPoints += v;
        else if (has("skill point")) t.skillPoints += v;
        else if (has("charm slot")) t.charmSlots += v;
        else if (has("spirit") && !has("gem")) t.spirit += v;
        else if (has("life")) (pct ? t.lifePct : t.life) += v;
        else if (has("mana") && pct) t.manaPct += v;
        else if (has("res") && pct) {
            const bool fire = has("fire"), cold = has("cold"), lightning = has("lightning");
            if (fire + cold + lightning != 1) continue;  // a choice of elements is not one of them
            if (fire) t.res[0] += v;
            else if (cold) t.res[1] += v;
            else t.res[2] += v;
        } else {
            continue;
        }
        any = true;
    }
    return any;
}

/// Whether a step's permanent reward has been taken: its reward flag when the quest flags are
/// readable (`flagged`) and it has one, else whether the step is done.
inline bool RewardTaken(const Progress& p, size_t i, const std::function<bool(int row)>& flagged) {
    if (flagged && kSteps[i].rewardFlag >= 0) return flagged(kSteps[i].rewardFlag);
    return Done(p, i);
}

/// Whether a step's permanent reward was given up for the other choice it is one of (the attribute
/// tattoo used instead of the resistance one). Known only from the quest flags.
inline bool RewardMissed(size_t i, const std::function<bool(int row)>& flagged) {
    return flagged && kSteps[i].missedFlag >= 0 && flagged(kSteps[i].missedFlag);
}

/// Sums the steps of `chapter` (-1: every chapter): the taken rewards into `got`, all still to be
/// had or taken into `all`.
inline void SumRewards(const Progress& p, int chapter, RewardTotals& got, RewardTotals& all,
                       const std::function<bool(int row)>& flagged = {}) {
    for (size_t i = 0; i < std::size(kSteps); ++i) {
        if ((chapter >= 0 && kSteps[i].chapter != chapter) || RewardMissed(i, flagged)) continue;
        if (AddPermanent(kSteps[i].rewards, all) && RewardTaken(p, i, flagged)) AddPermanent(kSteps[i].rewards, got);
    }
}

/// Levels either side of the area level that still give full experience. Path of Exile 1's rule
/// (3 + level / 16); reported to hold in PoE2, not confirmed.
inline int FullXpBand(int level) { return 3 + level / 16; }

/// How far outside the full-experience band a character is: 0 inside it, positive levels over
/// the area, negative under.
inline int XpOffBy(int level, int areaLevel) {
    const int d = level - areaLevel, band = FullXpBand(level);
    if (std::abs(d) <= band) return 0;
    return d > 0 ? d - band : d + band;
}

} // namespace RadarCampaign
