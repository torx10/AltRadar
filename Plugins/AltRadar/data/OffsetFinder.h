#pragma once

// The offset finder: works out where values the SDK reports (your level, life, an entity's id,
// the area level...) sit inside the game objects the SDK points at, by reading those objects and
// keeping the offsets that held the value at every scan. Values change between scans (damage
// taken, XP gained, another area), so the candidates narrow to one. The result sits next to the
// offsets GameHelper2 and imkk000/poe2-offsets publish, for a quorum. Read-only; saved to
// config/offsets_found.json. No SDK here: the caller supplies the reads and the SDK's values.

#include "FileIo.h"
#include "QuestLog.h"

#include "../third_party/json.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace RadarData::Offsets {

enum class Kind : uint8_t { U8, I16, U32, I32, F32, F32Exact, Ptr };
inline constexpr uint32_t kNone = 0xFFFFFFFFu;

/// A value to locate: inside which object, its type, how far to look, and where the public
/// sources put it (kNone: they do not say). `zeroCounts`: a yes/no or a level that is often 0, so
/// a 0 narrows the candidates too, once a sample that is not 0 has.
struct Target {
    const char* id;
    const char* label;
    const char* anchor;  // the object the SDK gives the address of
    Kind kind;
    uint32_t window;     // bytes searched from the object's start
    uint32_t gameHelper2;
    uint32_t imkk000;
    bool zeroCounts = false;
};

inline constexpr Target kTargets[] = {
    {"player.level", "Character level", "Player component", Kind::U8, 0x400, 0x204, 0x204},
    {"player.xp", "Experience", "Player component", Kind::U32, 0x400, 0x1D8, kNone},
    {"life.current", "Life", "Life component", Kind::I32, 0x400, 0x1E0, 0x1E0},
    {"life.max", "Maximum life", "Life component", Kind::I32, 0x400, 0x1DC, 0x1DC},
    {"life.regen", "Life regeneration", "Life component", Kind::F32Exact, 0x400, 0x1D8, kNone},
    {"mana.current", "Mana", "Life component", Kind::I32, 0x400, 0x238, 0x238},
    {"mana.max", "Maximum mana", "Life component", Kind::I32, 0x400, 0x234, 0x234},
    {"mana.reservedFlat", "Mana reserved", "Life component", Kind::I32, 0x400, 0x218, kNone},
    {"mana.reservedPercent", "Mana reserved %", "Life component", Kind::I32, 0x400, 0x21C, kNone},
    {"es.current", "Energy shield", "Life component", Kind::I32, 0x400, 0x278, 0x278},
    {"es.max", "Maximum energy shield", "Life component", Kind::I32, 0x400, 0x274, 0x274},
    {"entity.id", "Entity id", "Entity", Kind::U32, 0x200, 0x88, kNone},
    {"entity.details", "Details pointer", "Entity", Kind::Ptr, 0x200, 0x08, 0x08},
    {"render.x", "World position X", "Render component", Kind::F32, 0x400, 0x138, 0x138},
    {"render.y", "World position Y", "Render component", Kind::F32, 0x400, 0x13C, 0x13C},
    {"render.z", "World position Z", "Render component", Kind::F32, 0x400, 0x140, kNone},
    {"render.boundsX", "Model size X", "Render component", Kind::F32, 0x400, 0x144, kNone},
    {"render.boundsY", "Model size Y", "Render component", Kind::F32, 0x400, 0x148, kNone},
    {"render.boundsZ", "Model size Z", "Render component", Kind::F32, 0x400, 0x14C, kNone},
    {"render.terrain", "Terrain height", "Render component", Kind::F32, 0x400, 0x1B0, kNone},
    {"positioned.reaction", "Reaction", "Positioned component", Kind::U8, 0x400, 0x1E0, 0x1E0},
    {"omp.rarity", "Monster rarity", "ObjectMagicProperties component", Kind::I32, 0x400, 0x144, 0x144, true},
    {"mods.rarity", "Item rarity", "Mods component", Kind::I32, 0x400, 0x94, kNone, true},
    {"mods.itemLevel", "Item level", "Mods component", Kind::I32, 0x400, kNone, kNone},
    {"mods.requiredLevel", "Required level", "Mods component", Kind::I32, 0x400, kNone, kNone},
    {"mods.crafted", "Crafted mods", "Mods component", Kind::I32, 0x400, kNone, kNone, true},
    {"mods.identified", "Identified", "Mods component", Kind::U8, 0x400, kNone, kNone, true},
    {"mods.corrupted", "Corrupted", "Mods component", Kind::U8, 0x400, kNone, kNone, true},
    {"mods.split", "Split", "Mods component", Kind::U8, 0x400, kNone, kNone, true},
    {"mods.mirrored", "Mirrored", "Mods component", Kind::U8, 0x400, kNone, kNone, true},
    {"mods.relic", "Relic", "Mods component", Kind::U8, 0x400, kNone, kNone, true},
    {"mods.synthesised", "Synthesised", "Mods component", Kind::U8, 0x400, kNone, kNone, true},
    {"chest.opened", "Chest opened", "Chest component", Kind::U8, 0x400, 0x168, 0x168, true},
    {"shrine.used", "Shrine used", "Shrine component", Kind::U8, 0x100, 0x24, 0x24, true},
    {"targetable.targetable", "Targetable", "Targetable component", Kind::U8, 0x100, 0x51, 0x69, true},
    {"targetable.highlightable", "Highlightable", "Targetable component", Kind::U8, 0x100, 0x52, 0x6A, true},
    {"targetable.targeted", "Targeted by you", "Targetable component", Kind::U8, 0x100, 0x53, 0x6B, true},
    {"targetable.hidden", "Hidden from you", "Targetable component", Kind::U8, 0x100, 0x59, 0x71, true},
    {"targetable.questState", "Meets quest state", "Targetable component", Kind::U8, 0x100, 0x56, kNone, true},
    {"targetable.itemRequirements", "Meets item requirements", "Targetable component", Kind::U8, 0x100, kNone, kNone, true},
    {"transitionable.state", "Transition state", "Transitionable component", Kind::I16, 0x400, 0x120, 0x120, true},
    {"blockage.blocked", "Passage blocked", "TriggerableBlockage component", Kind::U8, 0x100, 0x30, 0x30, true},
    {"stack.count", "Stack size", "Stack component", Kind::I32, 0x100, 0x18, kNone},
    {"charges.current", "Charges", "Charges component", Kind::I32, 0x100, 0x18, kNone},
    {"actor.animation", "Animation id", "Actor component", Kind::I32, 0x1000, 0x8B0, kNone},
    {"actor.actionFlags", "Action flags", "Actor component", Kind::I32, 0x1000, kNone, 0x2A0},
    {"actor.destX", "Action target X", "Actor component", Kind::I32, 0x1000, kNone, kNone},
    {"actor.destY", "Action target Y", "Actor component", Kind::I32, 0x1000, kNone, kNone},
    {"stats.weaponSet", "Weapon set", "Stats component", Kind::I32, 0x400, 0x168, kNone, true},
    {"animated.id", "Animated id", "Animated component", Kind::U32, 0x400, kNone, kNone},
    {"stateMachine.states", "States pointer", "StateMachine component", Kind::Ptr, 0x400, 0x158, kNone},
    {"minimapIcon.row", "Icon data row", "MinimapIcon component", Kind::Ptr, 0x100, kNone, 0x20},
    {"npc.owner", "Owner entity", "Npc component", Kind::Ptr, 0x100, kNone, kNone},
    {"diesAfterTime.owner", "Owner entity", "DiesAfterTime component", Kind::Ptr, 0x100, kNone, kNone},
    {"component.owner", "Owner entity", "Any component (the shared header)", Kind::Ptr, 0x100, 0x08, kNone},
    {"area.level", "Area level", "AreaInstance", Kind::U8, 0x1000, kNone, 0xBC},
    {"area.player", "Local player", "AreaInstance", Kind::Ptr, 0x1000, kNone, 0x5D0},
};

/// The target with this id, or nullptr.
inline const Target* FindTarget(const char* id) {
    for (const Target& t : kTargets)
        if (std::strcmp(t.id, id) == 0) return &t;
    return nullptr;
}

inline size_t KindSize(Kind k) {
    switch (k) {
        case Kind::U8: return 1;
        case Kind::I16: return 2;
        case Kind::U32: case Kind::I32: case Kind::F32: case Kind::F32Exact: return 4;
        case Kind::Ptr: return 8;
    }
    return 1;
}

/// One object and the value the SDK says it holds (an entity's id: one sample per entity).
struct Sample {
    uintptr_t base = 0;
    double value = 0.0;
};

inline bool ValueAt(const uint8_t* p, Kind k, double want) {
    switch (k) {
        case Kind::U8: return p[0] == static_cast<uint8_t>(want);
        case Kind::I16: { int16_t v; std::memcpy(&v, p, 2); return v == static_cast<int16_t>(want); }
        case Kind::U32: { uint32_t v; std::memcpy(&v, p, 4); return v == static_cast<uint32_t>(want); }
        case Kind::I32: { int32_t v; std::memcpy(&v, p, 4); return v == static_cast<int32_t>(want); }
        case Kind::F32: {
            float v; std::memcpy(&v, p, 4);
            return std::isfinite(v) && std::fabs(static_cast<double>(v) - want) <= 1.0;  // positions are floats
        }
        case Kind::F32Exact: {
            float v; std::memcpy(&v, p, 4);
            return std::isfinite(v) && std::fabs(static_cast<double>(v) - want) <= 1e-4 * std::max(1.0, std::fabs(want));
        }
        case Kind::Ptr: { uint64_t v; std::memcpy(&v, p, 8); return v == static_cast<uint64_t>(want); }
    }
    return false;
}

/// The offsets (aligned to the value's size, inside the target's window) where every readable
/// sample holds its value. A sample that cannot be read is left out (an entity can go between the
/// snapshot and the read), and so is a zero, which would match every empty field, unless the
/// target's zeros count and a sample that is not zero came first. Empty when no sample counts.
inline std::vector<uint32_t> Matches(const RadarQuest::ReadFn& read, const Target& t, const std::vector<Sample>& samples) {
    std::vector<uint32_t> out;
    const size_t size = KindSize(t.kind);
    std::vector<uint8_t> buf(t.window);
    bool first = true;
    for (const bool zeros : {false, true}) {
        if (zeros && (first || !t.zeroCounts)) break;
        for (const Sample& s : samples) {
            if (!s.base || (s.value == 0.0) != zeros || !read(s.base, buf.data(), buf.size())) continue;
            std::vector<uint32_t> here;
            for (uint32_t off = 0; off + size <= t.window; off += static_cast<uint32_t>(size))
                if ((first || std::binary_search(out.begin(), out.end(), off)) && ValueAt(&buf[off], t.kind, s.value))
                    here.push_back(off);
            out.swap(here);
            first = false;
            if (out.empty()) return out;
        }
    }
    return out;
}

/// What scans have learned about one target.
struct Learned {
    std::vector<uint32_t> candidates;  // sorted
    int scans = 0;
    bool restarted = false;  // the last scan matched none of the old candidates (a patch?)
};

/// Keeps the candidates this scan agrees with; when none are left, starts again from this scan.
inline void Learn(Learned& l, const std::vector<uint32_t>& now) {
    if (now.empty()) return;  // nothing read: keep what we have
    std::vector<uint32_t> kept;
    if (l.scans > 0) std::set_intersection(l.candidates.begin(), l.candidates.end(), now.begin(), now.end(), std::back_inserter(kept));
    l.restarted = l.scans > 0 && kept.empty();
    l.candidates = kept.empty() ? now : kept;
    l.scans = kept.empty() ? 1 : l.scans + 1;
}

/// "0x204" once one offset is left, "N candidates" before, "-" when never scanned.
inline std::string Describe(const Learned& l) {
    char b[32];
    if (l.candidates.size() == 1) std::snprintf(b, sizeof(b), "0x%X", l.candidates[0]);
    else if (l.candidates.empty()) return "-";
    else std::snprintf(b, sizeof(b), "%zu candidates", l.candidates.size());
    return b;
}

/// How many of the sources that give an offset agree with the most common one: ours (once it is
/// a single offset), GameHelper2's, imkk000's. {agreeing, sources}.
inline std::pair<int, int> Quorum(const Learned& ours, uint32_t gameHelper2, uint32_t imkk000) {
    std::vector<uint32_t> votes;
    if (ours.candidates.size() == 1) votes.push_back(ours.candidates[0]);
    if (gameHelper2 != kNone) votes.push_back(gameHelper2);
    if (imkk000 != kNone) votes.push_back(imkk000);
    int best = 0;
    for (uint32_t v : votes) best = std::max(best, static_cast<int>(std::count(votes.begin(), votes.end(), v)));
    return {best, static_cast<int>(votes.size())};
}

struct Store {
    std::map<std::string, Learned> byTarget;

    static std::filesystem::path PathFor(const std::filesystem::path& pluginDir) {
        return pluginDir / "config" / "offsets_found.json";
    }
    void Load(const std::filesystem::path& pluginDir) {
        byTarget.clear();
        std::ifstream in(PathFor(pluginDir), std::ios::binary);
        if (!in) return;
        const auto j = nlohmann::json::parse(in, nullptr, false);
        if (!j.is_object() || !j.contains("Targets") || !j["Targets"].is_object()) return;
        for (const auto& [id, v] : j["Targets"].items()) {
            if (!v.is_object() || !v.contains("Candidates") || !v["Candidates"].is_array()) continue;
            Learned l;
            for (const auto& c : v["Candidates"])
                if (c.is_number_unsigned()) l.candidates.push_back(c.get<uint32_t>());
            std::sort(l.candidates.begin(), l.candidates.end());
            l.scans = v.value("Scans", l.candidates.empty() ? 0 : 1);
            byTarget[id] = std::move(l);
        }
    }
    bool Save(const std::filesystem::path& pluginDir) const {
        nlohmann::json j;
        j["Targets"] = nlohmann::json::object();
        for (const auto& [id, l] : byTarget) j["Targets"][id] = {{"Candidates", l.candidates}, {"Scans", l.scans}};
        std::error_code ec;
        std::filesystem::create_directories(PathFor(pluginDir).parent_path(), ec);
        return WriteFileAtomic(PathFor(pluginDir), j.dump(2));
    }
};

} // namespace RadarData::Offsets
