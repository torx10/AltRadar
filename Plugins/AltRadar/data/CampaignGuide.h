#pragma once

// The campaign guide: where a character is on the route (CampaignData.h) and what comes next.
// Progress only moves forward, from five sources:
//   - areas entered. The quest flags record every area a character has ever entered
//     (WorldAreas.FlagOnEntered), and the current area counts too. Entering the area of a later
//     main-story step marks everything before that step done. The Interlude parts can be played
//     in any order, so each part moves on by itself. An area a step sends the character into
//     early (a waypoint to grab) counts only when entered again once the route has got there.
//   - areas the main story has left behind (QuestLog.h AreasLeftBehind): their steps are done, so a
//     character who beat the Mad Wolf before the guide was on is not sent back to Ogham Manor.
//   - quest flags that mark a step done (CampaignData doneFlags): that step, and for a main-story
//     step the route before it too (TickFlagged);
//   - a waypoint step once this character has been at that waypoint;
//   - a boss step is done once that boss is seen dead;
//   - a going instruction ("TP back to town", "Travel to The Grelwood") once the character is
//     where it goes, while it is the current step (InstructionFollowed);
//   - ticks in the Campaign tab (Back undoes the last one).
// Quest steps are not matched to route steps one by one: matching the wording linked the wrong
// quests too often; their map pins (which area a quest step is in) are used instead.

#include "CampaignData.h"
#include "FileIo.h"

#include "../third_party/json.hpp"

#include <algorithm>
#include <cctype>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace RadarCampaign {

using RadarCampaignData::kAreas;
using RadarCampaignData::kSteps;
using RadarCampaignData::Kind;
using RadarCampaignData::Priority;
using RadarCampaignData::Step;

// The Interludes keep chapter 4 (saved settings and data use it); 1.0 drops them for Acts 5 and 6.
inline constexpr int kChapterCount = 7;
inline constexpr const char* kChapterNames[kChapterCount] = {"Act 1", "Act 2", "Act 3", "Act 4",
                                                             "Interludes", "Act 5", "Act 6"};
inline constexpr int kInterludes = 4;  // the chapter whose steps are in parts (branch)
inline constexpr int kChapterOrder[kChapterCount] = {0, 1, 2, 3, 5, 6, 4};  // as played
inline constexpr unsigned kAllChapters = (1u << kChapterCount) - 1;

/// Whether the route has any step in `chapter` (none for an act the data does not cover yet).
inline bool ChapterHasSteps(int chapter) {
    for (const auto& s : kSteps)
        if (s.chapter == chapter) return true;
    return false;
}

struct Progress {
    int reached = -1;                    // the furthest main-story area entered, as a step index
    std::map<std::string, int> parts;    // the same per Interlude part
    std::vector<std::string> ticked;     // steps done by hand or by a boss kill, oldest first
    std::vector<std::string> waypoints;  // areas whose waypoint this character has been at
};

// The first main-story step of each area (per Interlude part): entering that area is how far the
// character has got. A town or hub seen again later does not count again.
struct Anchor {
    int step;
    std::string_view area;
    std::string_view part;
    // An area an earlier step sends the character into ahead of the story ("Enter Grim Tangle,
    // activate its waypoint, then return"): the first such step and the last main step elsewhere
    // before this anchor ("Travel to Grim Tangle"). -1 when the area is first entered on the route.
    int scout = -1;
    int gate = -1;
};

inline const std::vector<Anchor>& Anchors() {
    static const std::vector<Anchor> anchors = [] {
        std::vector<Anchor> out;
        std::vector<std::string> seen;
        for (size_t i = 0; i < std::size(kSteps); ++i) {
            const Step& s = kSteps[i];
            if (s.priority != Priority::Main || !*s.area) continue;
            std::string key = std::string(s.branch) + "/" + s.area;
            if (std::find(seen.begin(), seen.end(), key) != seen.end()) continue;
            seen.push_back(std::move(key));
            Anchor a{static_cast<int>(i), s.area, s.branch};
            for (size_t j = 0; j < i && a.scout < 0; ++j) {
                if (kSteps[j].destination != std::string_view(s.area) || kSteps[j].area == std::string_view(s.area)
                    || kSteps[j].branch != std::string_view(s.branch))
                    continue;
                for (size_t k = j + 1; k < i; ++k)
                    if (kSteps[k].priority == Priority::Main && kSteps[k].area != std::string_view(s.area)
                        && kSteps[k].branch == std::string_view(s.branch))
                        a.gate = static_cast<int>(k);
                if (a.gate >= 0) a.scout = static_cast<int>(j);
            }
            out.push_back(a);
        }
        return out;
    }();
    return anchors;
}

// Moves the character on to every anchor whose area `entered` says they have been in. Ask it
// about a scouted area (Scouted) only for a visit that is not the scouting one (ScoutingVisit):
// having been there says nothing about the route up to it.
inline bool Advance(Progress& p, const std::function<bool(std::string_view area)>& entered) {
    bool changed = false;
    for (const Anchor& a : Anchors()) {
        if (!entered(a.area)) continue;
        if (a.step > p.reached) {
            p.reached = a.step;
            changed = true;
        }
        if (!a.part.empty()) {
            auto [it, added] = p.parts.try_emplace(std::string(a.part), -1);
            if (a.step > it->second) {
                it->second = a.step;
                changed = true;
            }
        }
    }
    return changed;
}

inline bool IsTicked(const Progress& p, std::string_view id) {
    return std::find(p.ticked.begin(), p.ticked.end(), id) != p.ticked.end();
}

// Steps the quest flags mark done (CampaignData doneFlags) are ticked. Ticks they make stay ticked:
// Back cannot undo what the quest log says. A main-story step done by its flag also proves the
// route before it done (in its chapter's order; an Interlude part by itself), the way entering a
// later area does: beating Geonor means Candlemass upstairs is behind you, though he has no flag.
inline bool TickFlagged(Progress& p, const std::function<bool(int row)>& isSet) {
    bool changed = false;
    for (size_t i = 0; i < std::size(kSteps); ++i) {
        const Step& s = kSteps[i];
        bool set = false;
        for (const int row : s.doneFlags) set |= row >= 0 && isSet(row);
        if (!set) continue;
        if (!IsTicked(p, s.id)) {
            p.ticked.emplace_back(s.id);
            changed = true;
        }
        if (s.priority != Priority::Main) continue;
        const int past = static_cast<int>(i) + 1;
        if (!*s.branch) {
            if (past > p.reached) {
                p.reached = past;
                changed = true;
            }
        } else {
            auto [it, added] = p.parts.try_emplace(std::string(s.branch), -1);
            if (past > it->second) {
                it->second = past;
                changed = true;
            }
        }
    }
    return changed;
}

// Behind an area entered further on (forward only). A main-story step there is done; a side step
// there was skipped (Skipped) unless something marks it done.
inline bool PassedByArea(const Progress& p, size_t i) {
    const Step& s = kSteps[i];
    if (!*s.branch) return static_cast<int>(i) < p.reached;
    const auto it = p.parts.find(s.branch);
    return it != p.parts.end() && static_cast<int>(i) < it->second;
}

// A waypoint step is done once this character has been at that waypoint (Progress::waypoints).
inline bool WaypointReached(const Progress& p, size_t i) {
    const Step& s = kSteps[i];
    return s.kind == RadarCampaignData::Kind::Waypoint && *s.area
           && std::find(p.waypoints.begin(), p.waypoints.end(), s.area) != p.waypoints.end();
}

inline bool Done(const Progress& p, size_t i) {
    return (kSteps[i].priority == Priority::Main && PassedByArea(p, i)) || IsTicked(p, kSteps[i].id)
           || WaypointReached(p, i);
}

// For each step, the first main-story step after it (its Interlude part's, inside one) in another
// area; past the end when there is none.
inline const std::vector<int>& MovesOn() {
    static const std::vector<int> next = [] {
        std::vector<int> out(std::size(kSteps), static_cast<int>(std::size(kSteps)));
        for (size_t i = 0; i < std::size(kSteps); ++i)
            for (size_t k = i + 1; k < std::size(kSteps); ++k)
                if (kSteps[k].priority == Priority::Main && kSteps[k].area != std::string_view(kSteps[i].area)
                    && kSteps[k].branch == std::string_view(kSteps[i].branch)) {
                    out[i] = static_cast<int>(k);
                    break;
                }
        return out;
    }();
    return next;
}

/// A side step the character has moved past without anything marking it done (a tick, its quest
/// flag, its boss seen dead): left open in the list to come back to, but not where the guide sends
/// them next. Moved past means the story has gone on to another area: Ervig stays to do while the
/// character is in Grim Tangle, though entering it reaches the main step after him.
inline bool Skipped(const Progress& p, size_t i) {
    if (kSteps[i].priority == Priority::Main || !PassedByArea(p, i) || Done(p, i)) return false;
    const Step& s = kSteps[i];
    int reached = p.reached;
    if (*s.branch) {
        const auto it = p.parts.find(s.branch);
        reached = it == p.parts.end() ? -1 : it->second;
    }
    return MovesOn()[i] <= reached;
}

/// Whether an earlier step sends the character into `area` ahead of the story (Anchor::scout).
inline bool Scouted(std::string_view area) {
    for (const Anchor& a : Anchors())
        if (a.area == area && a.scout >= 0) return true;
    return false;
}

/// Whether arriving in `area` now is the early visit a step sends the character on: the main steps
/// from that step up to the one that leads there for real are not all done yet. Asked on arrival,
/// before the visit itself ticks the scouting step (its quest flag is entering the area).
inline bool ScoutingVisit(const Progress& p, std::string_view area) {
    for (const Anchor& a : Anchors()) {
        if (a.area != area || a.scout < 0) continue;
        for (int k = a.scout; k < a.gate; ++k)
            if (kSteps[k].priority == Priority::Main && kSteps[k].branch == a.part && !Done(p, static_cast<size_t>(k)))
                return true;
    }
    return false;
}

// How many steps the guide walks through: the main story only, also side steps worth a reward,
// or everything (also the skippable ones).
enum Detail : int { kMainOnly = 0, kWithRewards = 1, kEverything = 2 };

inline bool Shown(size_t i, unsigned chapters, int detail) {
    const Step& s = kSteps[i];
    const int needs = s.priority == Priority::Main ? kMainOnly : s.priority == Priority::Useful ? kWithRewards : kEverything;
    return (chapters >> s.chapter & 1u) && detail >= needs;
}

// The first step not done in the chapters switched on, or -1 (the campaign is finished there).
/// The Interlude part an area belongs to ("" outside the Interludes).
inline std::string_view PartOfArea(std::string_view area) {
    if (area.empty()) return {};
    for (const Step& s : kSteps)
        if (*s.branch && s.area == area) return s.branch;
    return {};
}

/// The step to do now: the first shown step not done, in route order. Inside an Interlude part
/// that still has steps left (`here`, the area you are in), the first of that part: the parts
/// are done in any order, so the guide follows the one you went into and then resumes the rest.
inline int Current(const Progress& p, unsigned chapters, int detail, std::string_view here = {}) {
    const std::string_view part = PartOfArea(here);
    // A character in an act after the Interludes (Act 5 in 1.0, which drops them) is not sent back
    // to them, though their steps stay undone. Being only at that act's first step is not enough:
    // leaving the last Interlude area moves progress there too.
    const auto laterAct = [](size_t i) { return !*kSteps[i].branch && kSteps[i].chapter > kInterludes; };
    bool pastParts = p.reached > 0 && p.reached < static_cast<int>(std::size(kSteps)) && laterAct(p.reached) &&
                     laterAct(p.reached - 1);
    for (size_t i = 0; i < std::size(kSteps) && !here.empty() && !pastParts; ++i)
        pastParts = laterAct(i) && kSteps[i].area == here;
    int first = -1;
    for (size_t i = 0; i < std::size(kSteps); ++i) {
        if (!Shown(i, chapters, detail) || Done(p, i) || Skipped(p, i)) continue;
        if (pastParts && *kSteps[i].branch && static_cast<int>(i) < p.reached && kSteps[i].branch != part) continue;
        if (part.empty() || kSteps[i].branch == part) return static_cast<int>(i);
        if (first < 0) first = static_cast<int>(i);
    }
    return first;
}

/// The NPC a going-back instruction ("TP back to start of zone", "Back to Caravan") leads to: the
/// next main-story step, when it is talking to someone in the same area; -1 otherwise. Standing by
/// that NPC shows the instruction was followed, which entering an area cannot (it is the same area).
// shortcut: only instructions that start "TP" or "Back"; others ("Enter Halani Gates") can have
// the NPC close by before they are followed. Widen with a per-step list if one is missed.
// Whether `text` starts with `lower` (lower case), in any case.
inline bool StartsWith(std::string_view text, std::string_view lower) {
    return text.size() >= lower.size() && std::equal(lower.begin(), lower.end(), text.begin(), [](char l, char c) {
        return std::tolower(static_cast<unsigned char>(c)) == l;
    });
}

inline int InstructionLeadsTo(size_t i) {
    const Step& s = kSteps[i];
    const auto startsWith = [&](std::string_view w) { return StartsWith(s.text, w); };
    if (s.kind != RadarCampaignData::Kind::NonSpatial || !(startsWith("tp ") || startsWith("back"))) return -1;
    for (size_t j = i + 1; j < std::size(kSteps); ++j) {
        if (kSteps[j].priority != Priority::Main) continue;
        const Step& next = kSteps[j];
        const bool npc = next.kind == RadarCampaignData::Kind::Npc && *next.globs;
        return npc && std::string_view(next.area) == s.area && std::string_view(next.branch) == s.branch ? static_cast<int>(j) : -1;
    }
    return -1;
}

/// Whether step `i` names a place: an entity, an exit, a waypoint or a landmark.
inline bool HasPlace(size_t i) {
    return kSteps[i].kind != RadarCampaignData::Kind::NonSpatial || *kSteps[i].label;
}

/// The step whose place the path to step `i` leads to: `i` itself, or in Acts 5-6 for an objective
/// that names none ("Follow Cedrus", "Explore the Corrupted Expanse") the next step of the same area
/// that has one: a main-story step for a main-story one, one of the same quest for a side step.
/// Acts 1-4 keep their instructions without a path: the route's own texts say what to do there.
inline size_t PlaceStep(size_t i) {
    const Step& s = kSteps[i];
    if (HasPlace(i) || s.chapter < 5) return i;
    const auto quest = [](const Step& step) {  // "act5.act5waterwheel" of "act5.act5waterwheel.drink-the-vial"
        const std::string_view id = step.id;
        return id.substr(0, id.rfind('.'));
    };
    for (size_t j = i + 1; j < std::size(kSteps); ++j) {
        const Step& next = kSteps[j];
        if (s.priority == Priority::Main ? next.priority != Priority::Main : quest(next) != quest(s)) continue;
        if (std::string_view(next.area) != s.area) return i;
        if (HasPlace(j)) return j;
    }
    return i;
}

/// The entity globs that lead to step `i` in its area ("" when it is not found by an entity).
inline std::string_view EntityGlobs(size_t i) {
    using RadarCampaignData::Kind;
    const Step& s = kSteps[PlaceStep(i)];
    const bool entity = s.kind == Kind::Npc || s.kind == Kind::Boss || s.kind == Kind::QuestObject || s.kind == Kind::Place;
    return entity ? std::string_view(s.globs) : std::string_view{};
}

// A step that says to go somewhere: its text starts with one of these words.
inline bool IsGoing(const Step& s) {
    std::string_view text = s.text;
    for (const std::string_view w : {"tp", "return", "back", "travel", "town", "head", "go", "downstairs", "sail", "exit"}) {
        if (!StartsWith(text, w)) continue;
        const std::string_view rest = text.substr(w.size());
        if (rest.empty() || !std::isalpha(static_cast<unsigned char>(rest.front()))) return true;
    }
    return false;
}

/// Where going instruction `i` ("TP back to town", "Travel to The Grelwood") takes the character:
/// the area it names ("TP to Kingsmarch"), else that of the next main-story step somewhere else,
/// looking past more going instructions in
/// the same area ("Return the Spear to Servi", then "TP back to town"). "" when `i` is not one, or
/// the step after it is not a going one and is in the same area ("Back to Caravan").
inline std::string_view InstructionGoesTo(size_t i) {
    const Step& s = kSteps[i];
    if (!IsGoing(s) || !*s.area) return {};
    if (*s.destination) return s.destination;
    for (size_t j = i + 1; j < std::size(kSteps); ++j) {
        const Step& next = kSteps[j];
        if (next.priority != Priority::Main || std::string_view(next.branch) != s.branch) continue;
        if (next.chapter != s.chapter) return {};
        if (std::string_view(next.area) != s.area) return next.area;
        if (!IsGoing(next)) return {};
    }
    return {};
}

inline bool Tick(Progress& p, std::string_view id) {
    if (IsTicked(p, id)) return false;
    p.ticked.emplace_back(id);
    return true;
}

// Undoes the last tick. Steps passed by entering a later area stay done.
inline bool Back(Progress& p) {
    if (p.ticked.empty()) return false;
    p.ticked.pop_back();
    return true;
}

inline const RadarCampaignData::Area* FindArea(std::string_view code) {
    for (const auto& a : kAreas)
        if (code == a.code) return &a;
    return nullptr;
}

/// Whether going instruction `i` has been followed: the character is in the area it goes to, or
/// in any town or hideout when it goes to a town (a TP lands in the hideout once there is one).
/// Only for the current step: being in town while an earlier step is due proves nothing.
inline bool InstructionFollowed(size_t i, std::string_view here, bool inTown) {
    const std::string_view to = InstructionGoesTo(i);
    if (to.empty() || here.empty()) return false;
    if (to == here) return true;
    const auto* area = FindArea(to);
    return inTown && area && area->town && here != kSteps[i].area;
}

// The areas on the shortest way from `from` to `to` through the area connections, `to` last and
// `from` left out; empty when already there or there is no way.
inline std::vector<std::string> RouteAreas(std::string_view from, std::string_view to) {
    if (from.empty() || to.empty() || from == to) return {};
    static const std::unordered_map<std::string, std::vector<std::string>> graph = [] {
        std::unordered_map<std::string, std::vector<std::string>> g;
        for (const auto& a : kAreas) {
            std::string_view rest = a.connections;
            while (!rest.empty()) {
                const size_t bar = rest.find('|');
                const std::string_view next = rest.substr(0, bar);
                g[a.code].emplace_back(next);
                g[std::string(next)].emplace_back(a.code);  // walkable both ways
                rest = bar == std::string_view::npos ? std::string_view{} : rest.substr(bar + 1);
            }
        }
        return g;
    }();
    std::unordered_map<std::string, std::string> cameFrom;
    std::deque<std::string> queue;
    const std::string start(from);
    cameFrom[start] = "";
    queue.push_back(start);
    while (!queue.empty()) {
        const std::string at = queue.front();
        queue.pop_front();
        const auto it = graph.find(at);
        if (it == graph.end()) continue;
        for (const std::string& next : it->second) {
            if (cameFrom.count(next)) continue;
            cameFrom[next] = at;
            if (next == to) {
                std::vector<std::string> route;
                for (std::string a = next; a != start; a = cameFrom[a]) route.push_back(a);
                std::reverse(route.begin(), route.end());
                return route;
            }
            queue.push_back(next);
        }
    }
    return {};
}

// The next area on the way, or "" when already there or there is no way.
inline std::string NextArea(std::string_view from, std::string_view to) {
    const auto route = RouteAreas(from, to);
    return route.empty() ? std::string{} : route.front();
}

// The quest log says the story has left an area behind (QuestLog.h AreasLeftBehind): the steps in
// it (in that chapter and Interlude part) are done, as if the next area had been entered. Towns
// never count, the story always comes back to them.
inline bool AdvancePast(Progress& p, const std::function<bool(std::string_view area)>& leftBehind) {
    bool changed = false;
    for (const Anchor& a : Anchors()) {
        if (!leftBehind(a.area)) continue;
        const auto* area = FindArea(a.area);
        if (!area || area->town) continue;
        int last = a.step;
        for (size_t i = static_cast<size_t>(a.step); i < std::size(kSteps); ++i)
            if (kSteps[i].chapter == kSteps[a.step].chapter && kSteps[i].branch == a.part && kSteps[i].area == a.area)
                last = static_cast<int>(i);
        const int past = last + 1;
        if (past > p.reached) {
            p.reached = past;
            changed = true;
        }
        if (!a.part.empty()) {
            auto [it, added] = p.parts.try_emplace(std::string(a.part), -1);
            if (past > it->second) {
                it->second = past;
                changed = true;
            }
        }
    }
    return changed;
}

// How well a landmark name names what the guide looks for: 2 the same, 1 one contains the other,
// 0 neither. Case, a leading "The" and a "(reward)" note are ignored ("Beira of the Rotten (10%
// Cold Res)" is "Beira of the Rotten"; "Encampment" is part of "Clearfell Encampment"). A name that
// is only the owner in the other one is not part of it ("Asala" and "Asala's Ambition").
inline std::string NameKey(std::string_view name) {
    std::string out;
    int depth = 0;
    for (const char c : name) {
        if (c == '(') ++depth;
        else if (c == ')') depth = std::max(0, depth - 1);
        else if (depth == 0) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    std::string words;
    std::istringstream in(out);
    for (std::string w; in >> w;) {
        if (words.empty() && w == "the") continue;
        if (!words.empty()) words.push_back(' ');
        words += w;
    }
    return words;
}

inline int NameMatch(std::string_view landmark, std::string_view wanted) {
    const std::string a = NameKey(landmark), b = NameKey(wanted);
    if (a.empty() || b.empty()) return 0;
    if (a == b) return 2;
    const std::string& shorter = a.size() < b.size() ? a : b;
    const std::string& longer = a.size() < b.size() ? b : a;
    if (shorter.size() < 4) return 0;
    for (size_t at = longer.find(shorter); at != std::string::npos; at = longer.find(shorter, at + 1))
        if (longer.compare(at + shorter.size(), 2, "'s") != 0) return 1;
    return 0;
}

// config/campaign.json: each character's progress, by character name.
inline std::filesystem::path PathFor(const std::filesystem::path& pluginDir) {
    return pluginDir / "config" / "campaign.json";
}

inline std::map<std::string, Progress> Load(const std::filesystem::path& pluginDir) {
    std::map<std::string, Progress> out;
    std::ifstream in(PathFor(pluginDir), std::ios::binary);
    if (!in) return out;
    const auto j = nlohmann::json::parse(in, nullptr, false);
    if (!j.is_object() || !j.contains("Characters") || !j["Characters"].is_object()) return out;
    for (const auto& [name, c] : j["Characters"].items()) {
        if (!c.is_object()) continue;
        Progress p;
        p.reached = c.value("Reached", -1);
        if (c.contains("Parts") && c["Parts"].is_object())
            for (const auto& [part, v] : c["Parts"].items())
                if (v.is_number_integer()) p.parts[part] = v.get<int>();
        if (c.contains("Ticked") && c["Ticked"].is_array())
            for (const auto& id : c["Ticked"])
                if (id.is_string()) p.ticked.push_back(id.get<std::string>());
        if (c.contains("Waypoints") && c["Waypoints"].is_array())
            for (const auto& code : c["Waypoints"])
                if (code.is_string()) p.waypoints.push_back(code.get<std::string>());
        out[name] = std::move(p);
    }
    return out;
}

inline bool Save(const std::filesystem::path& pluginDir, const std::map<std::string, Progress>& all) {
    nlohmann::json j;
    j["Characters"] = nlohmann::json::object();
    for (const auto& [name, p] : all)
        j["Characters"][name] = {{"Reached", p.reached}, {"Parts", p.parts}, {"Ticked", p.ticked}, {"Waypoints", p.waypoints}};
    std::error_code ec;
    std::filesystem::create_directories(PathFor(pluginDir).parent_path(), ec);
    return RadarData::WriteFileAtomic(PathFor(pluginDir), j.dump(2));
}

} // namespace RadarCampaign
