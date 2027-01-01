#pragma once

// What to do in town beside the route: quest items to hand in, rewards waiting to be taken, and rewards
// carried but not used yet, all read off the game's own side quests (data/QuestData.h); and the
// permanent rewards left behind in the acts so far. No SDK.

#include "CampaignRewards.h"
#include "QuestLog.h"

#include <algorithm>
#include <functional>
#include <iterator>
#include <string_view>
#include <vector>

namespace RadarCampaign {

struct Errand {
    int state = -1;         // RadarQuestData::kStates index: its message says what to do
    std::string_view town;  // the town's area code; empty for a reward in the inventory, used anywhere
    const RadarCampaignData::Npc* npc = nullptr;  // who to see, when known
};

/// The NPC of the campaign towns that `message` names first; nullptr when it names none.
inline const RadarCampaignData::Npc* NpcNamed(std::string_view message) {
    const RadarCampaignData::Npc* best = nullptr;
    size_t bestAt = std::string_view::npos;
    const auto letter = [&](size_t i) { return i < message.size() && std::isalpha(static_cast<unsigned char>(message[i])); };
    for (const auto& n : RadarCampaignData::kTownNpcs) {
        const std::string_view name = n.name;
        const size_t at = message.find(name);
        if (at >= bestAt || (at > 0 && letter(at - 1)) || letter(at + name.size())) continue;
        best = &n;
        bestAt = at;
    }
    return best;
}

/// Who a quest whose objective names no one ("Take the Reward") is about.
inline const RadarCampaignData::Npc* NpcOfQuest(std::string_view quest) {
    static constexpr std::string_view kWho[][2] = {
        {"FindTheSuicideNote", "Shambrin"}, {"KillTheBogWitch", "Servi"},     {"CleanseTheSnakePit", "Servi"},
        {"AscentToPower", "Zarka"},         {"Act4DeliriumUnlock", "Tujen"}, {"Act5TrarthanGladiator", "Cedrus"},
    };
    for (const auto& [id, name] : kWho)
        if (id == quest) return NpcNamed(name);
    return nullptr;
}

/// What the side quests of the campaign want done in a town now, and the quest rewards carried unused.
/// The main story is the guide's own, apart from Act 4's Dark Mists (its skill book is a side reward).
/// A quest marked uncertain says nothing: it may be further along than its flags show.
// shortcut: told by the first word of the objective (English, from QuestData.h); "Travel to", "Explore"
// and "Use the Desert Map" are the way out of town again. Widen the lists if a quest is missed.
inline std::vector<Errand> Errands(const std::vector<RadarQuest::QuestStep>& progress) {
    using namespace RadarQuestData;
    std::vector<Errand> out;
    const auto starts = [](std::string_view text, std::initializer_list<std::string_view> words) {
        return std::any_of(words.begin(), words.end(), [&](std::string_view w) { return text.substr(0, w.size()) == w; });
    };
    for (const auto& q : progress) {
        if (q.current < 0 || q.complete || q.uncertain) continue;
        const Quest& quest = kQuests[q.quest];
        if (quest.act < 1 || quest.act > 6 || (quest.main && std::string_view(quest.id) != "Act4DeliriumUnlock")) continue;
        const State& s = kStates[q.current];
        const std::string_view what = s.message, where = s.areas;
        const bool use = starts(what, {"Use the Book of ", "Use the Tome", "Use the Tattoo ", "Use Kaom's ", "Use Rakiata's ",
                                       "Use the Molten One's ", "Drink ", "Consume "});
        if (use) {
            out.push_back({q.current, {}, nullptr});
            continue;
        }
        const auto* area = FindArea(where);  // not several ("A|B"): then the town is only one of the places
        if (!area || !area->town
            || !starts(what, {"Talk ", "Speak ", "Return ", "Bring ", "Take ", "Listen ", "Use the Reforging Bench", "Use the Verisium Anvil"}))
            continue;
        const auto* npc = NpcNamed(what);
        out.push_back({q.current, area->code, npc ? npc : NpcOfQuest(quest.id)});
    }
    return out;
}

/// Whether the route comes through a town for the last time in step `i`'s act: from here it leaves for
/// good, so what the act still holds is about to be left behind.
inline bool LastTownVisit(size_t i) {
    const auto town = [](size_t k) {
        const auto* a = FindArea(kSteps[k].area);
        return a && a->town;
    };
    if (!town(i)) return false;
    bool left = false;
    for (size_t k = i + 1; k < std::size(kSteps) && kSteps[k].chapter == kSteps[i].chapter; ++k) {
        if (kSteps[k].priority != Priority::Main) continue;
        if (!town(k)) left = true;
        else if (left) return false;
    }
    return true;
}

/// The steps with a permanent reward not taken that the guide is past: those of the acts before the one
/// `step` is in, and on the last town visit of an act those of it before `step` (-1: the guide is through,
/// so every act's). Not the trials, which many leave for later on purpose, nor the Interludes, which 1.0
/// dropped. Only the chapters switched on.
inline std::vector<size_t> LeftBehind(const Progress& p, int step, unsigned chapters, const std::function<bool(int row)>& flagged) {
    std::vector<size_t> out;
    const auto played = [](int chapter) { return std::find(std::begin(kChapterOrder), std::end(kChapterOrder), chapter) - std::begin(kChapterOrder); };
    const bool leaving = step >= 0 && LastTownVisit(static_cast<size_t>(step));
    for (size_t i = 0; i < std::size(kSteps); ++i) {
        const int c = kSteps[i].chapter;
        if (c == kInterludes || !(chapters >> c & 1)) continue;
        if (step >= 0) {
            const int now = kSteps[step].chapter;
            if (c == now ? !leaving || static_cast<int>(i) >= step : played(c) > played(now)) continue;
        }
        RewardTotals one;
        if (!AddPermanent(kSteps[i].rewards, one) || one.ascendancies || RewardTaken(p, i, flagged) || RewardMissed(i, flagged)) continue;
        out.push_back(i);
    }
    return out;
}

} // namespace RadarCampaign
