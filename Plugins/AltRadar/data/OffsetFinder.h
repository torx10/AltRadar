#pragma once

// The offset finder: works out where values the SDK reports (your level, life, an entity's id,
// the area level...) sit inside the game objects the SDK points at, by reading those objects and
// keeping the offsets that held the value at every scan. Values change between scans (damage
// taken, XP gained, another area), so the candidates narrow to one. The result sits next to the
// offsets GameHelper2 and imkk000/poe2-offsets publish, for a quorum. Text is matched however the
// game keeps it, and a value behind a pointer is found in two steps (the pointer, then the value
// where it points). Read-only; saved to config/offsets_found.json. No SDK here: the caller supplies
// the reads and the SDK's values.

#include "FileIo.h"
#include "QuestLog.h"

#include "../third_party/json.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace RadarData::Offsets {

// Text: a std::string or std::wstring (MSVC x64 layout) or a pointer to a null-terminated string,
// in 8- or 16-bit characters.
enum class Kind : uint8_t { U8, I16, U32, I32, F32, F32Exact, Ptr, Text };
inline constexpr uint32_t kNone = 0xFFFFFFFFu;

/// A value to locate: inside which object, its type, how far to look, and where the public
/// sources put it (kNone: they do not say). `zeroCounts`: a yes/no or a level that is often 0, so
/// a 0 narrows the candidates too, once a sample that is not 0 has. `inner`: the value is behind
/// a pointer in the window, searched for `inner` bytes where it points; its offsets are pairs
/// (Via).
struct Target {
    const char* id;
    const char* label;
    const char* anchor;  // the object the SDK gives the address of
    Kind kind;
    uint32_t window;     // bytes searched from the object's start
    uint32_t gameHelper2;
    uint32_t imkk000;
    bool zeroCounts = false;
    uint32_t inner = 0;
};

/// The offset of a value behind a pointer: the pointer's offset in the object, the value's offset
/// where it points. Both stay under 0x10000.
constexpr uint32_t Via(uint32_t pointer, uint32_t value) { return pointer << 16 | value; }

inline constexpr Target kTargets[] = {
    {"player.level", "Character level", "Player component", Kind::U8, 0x400, 0x204, 0x204},
    {"player.xp", "Experience", "Player component", Kind::U32, 0x400, 0x1D8, kNone},
    {"player.name", "Character name", "Player component", Kind::Text, 0x400, 0x1B0, 0x1B0},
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
    {"entity.path", "Path", "Entity", Kind::Text, 0x40, Via(0x08, 0x08), Via(0x08, 0x08), false, 0x40},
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
    // The two sources disagree on where the label flag lives: on the component, or in the chest data.
    {"chest.label", "Label visible", "Chest component", Kind::U8, 0x400, kNone, 0x21, true},
    {"chest.labelData", "Label visible (chest data)", "Chest component", Kind::U8, 0x400, Via(0x160, 0x21), kNone, true, 0x100},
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
    {"stack.max", "Stack maximum", "Stack component", Kind::I32, 0x40, Via(0x10, 0x28), kNone, false, 0x100},
    {"charges.current", "Charges", "Charges component", Kind::I32, 0x100, 0x18, kNone},
    {"charges.perUse", "Charges per use", "Charges component", Kind::I32, 0x40, Via(0x10, 0x18), kNone, false, 0x100},
    {"actor.animation", "Animation id", "Actor component", Kind::I32, 0x1000, 0x8B0, kNone},
    {"actor.animationName", "Animation name", "Actor component", Kind::Text, 0x1000, kNone, kNone},
    {"actor.actionFlags", "Action flags", "Actor component", Kind::I32, 0x1000, kNone, 0x2A0},
    {"actor.destX", "Action target X", "Actor component", Kind::I32, 0x1000, kNone, kNone},
    {"actor.destY", "Action target Y", "Actor component", Kind::I32, 0x1000, kNone, kNone},
    {"base.width", "Item width", "Base component", Kind::I32, 0x40, kNone, kNone, false, 0x100},
    {"base.height", "Item height", "Base component", Kind::I32, 0x40, kNone, kNone, false, 0x100},
    {"base.name", "Item name", "Base component", Kind::Text, 0x40, kNone, kNone, false, 0x100},
    {"stats.weaponSet", "Weapon set", "Stats component", Kind::I32, 0x400, 0x168, kNone, true},
    {"animated.id", "Animated id", "Animated component", Kind::U32, 0x400, kNone, kNone},
    {"stateMachine.states", "States pointer", "StateMachine component", Kind::Ptr, 0x400, 0x158, kNone},
    {"minimapIcon.row", "Icon data row", "MinimapIcon component", Kind::Ptr, 0x100, kNone, 0x20},
    {"npc.owner", "Owner entity", "Npc component", Kind::Ptr, 0x100, kNone, kNone},
    {"diesAfterTime.owner", "Owner entity", "DiesAfterTime component", Kind::Ptr, 0x100, kNone, kNone},
    {"component.owner", "Owner entity", "Any component (the shared header)", Kind::Ptr, 0x100, 0x08, kNone},
    {"area.level", "Area level", "AreaInstance", Kind::U8, 0x1000, 0xC4, 0xBC},
    {"area.hash", "Area hash", "AreaInstance", Kind::U32, 0x1000, 0x11C, 0x114},
    {"area.player", "Local player", "AreaInstance", Kind::Ptr, 0x1000, 0x5D8, 0x5D0},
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
        case Kind::Text: return 8;  // the pointer form; the std::string form reads 32 where they fit
    }
    return 1;
}

// Where a value of this kind can start: its own size, pointers and strings on 8.
inline uint32_t KindStep(Kind k) { return static_cast<uint32_t>(KindSize(k)); }

inline bool HeapLike(uint64_t p) { return p >= 0x10000 && p <= 0x00007FFFFFFFFFFFull; }

/// UTF-8 to UTF-16 (the SDK's names are UTF-8, the game's mostly UTF-16). Bad bytes become '?'.
inline std::u16string Utf16(std::string_view s) {
    std::u16string out;
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        const int extra = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : -1;
        if (extra < 0 || (extra > 0 && i + extra >= s.size())) { out.push_back(u'?'); ++i; continue; }
        uint32_t v = extra == 0 ? c : c & (extra == 1 ? 0x1F : 0x0F);
        for (int k = 1; k <= extra; ++k) v = v << 6 | (static_cast<unsigned char>(s[i + k]) & 0x3F);
        out.push_back(static_cast<char16_t>(v));
        i += extra + 1;
    }
    return out;
}

/// One object and the value the SDK says it holds (an entity's id: one sample per entity).
struct Sample {
    uintptr_t base = 0;
    double value = 0.0;
    std::u16string text;  // for Kind::Text
};

inline bool IsZero(const Target& t, const Sample& s) { return t.kind == Kind::Text ? s.text.empty() : s.value == 0.0; }

// Whether `want` is the text in a string of `size` characters of `width` bytes at `chars`.
inline bool TextAt(const RadarQuest::ReadFn& read, uint64_t chars, uint64_t size, int width, const std::u16string& want,
                   bool terminated) {
    if (size != want.size() || !HeapLike(chars)) return false;
    std::vector<uint8_t> b((size + terminated) * width);
    if (!read(chars, b.data(), b.size())) return false;
    for (size_t i = 0; i <= size; ++i) {
        if (i == size && !terminated) break;
        const uint32_t c = width == 1 ? b[i] : static_cast<uint32_t>(b[2 * i] | b[2 * i + 1] << 8);
        if (c != (i < size ? static_cast<uint32_t>(want[i]) : 0u)) return false;
    }
    return true;
}

// The text at `p` (inside `len` bytes of an object): as a std::string / std::wstring (MSVC: the
// characters inline when short, else a pointer; size at +0x10, capacity at +0x18), or a pointer to
// a null-terminated string. 8-bit only when the text is ASCII.
inline bool HoldsText(const RadarQuest::ReadFn& read, const uint8_t* p, size_t len, const std::u16string& want,
                      bool pointerForm = true) {
    const bool ascii = std::all_of(want.begin(), want.end(), [](char16_t c) { return c < 0x80; });
    uint64_t first8;
    std::memcpy(&first8, p, 8);
    if (len >= 0x20) {
        uint64_t size, cap;
        std::memcpy(&size, p + 0x10, 8);
        std::memcpy(&cap, p + 0x18, 8);
        if (size == want.size() && cap >= size && cap < (1u << 20)) {
            for (const int width : {2, 1}) {
                if (width == 1 && !ascii) continue;
                const uint64_t inlineCap = 16 / width - 1;
                if (cap <= inlineCap) {
                    if (cap != inlineCap) continue;  // inline strings always report the inline capacity
                    bool same = true;
                    for (size_t i = 0; i < size && same; ++i)
                        same = (width == 1 ? p[i] : static_cast<uint32_t>(p[2 * i] | p[2 * i + 1] << 8)) == want[i];
                    if (same) return true;
                } else if (TextAt(read, first8, size, width, want, false)) {
                    return true;
                }
            }
        }
    }
    if (!pointerForm || !HeapLike(first8)) return false;
    return TextAt(read, first8, want.size(), 2, want, true) || (ascii && TextAt(read, first8, want.size(), 1, want, true));
}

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
        case Kind::Text: return false;  // HoldsText
    }
    return false;
}

// The offsets in `buf` (an object's first bytes) where the sample's value sits; only those in
// `keep` unless `all`. Each is passed to `encode` before the `keep` check and the output.
template <typename Encode>
void OffsetsIn(const RadarQuest::ReadFn& read, const Target& t, const Sample& s, const std::vector<uint8_t>& buf, bool all,
               const std::vector<uint32_t>& keep, Encode encode, std::vector<uint32_t>& out) {
    const size_t size = KindSize(t.kind);
    for (uint32_t off = 0; off + size <= buf.size(); off += KindStep(t.kind)) {
        const uint32_t code = encode(off);
        if (!all && !std::binary_search(keep.begin(), keep.end(), code)) continue;
        const bool holds = t.kind == Kind::Text ? HoldsText(read, &buf[off], buf.size() - off, s.text)
                                                : ValueAt(&buf[off], t.kind, s.value);
        if (holds) out.push_back(code);
    }
}

/// The offsets (aligned to the value's size, inside the target's window) where every readable
/// sample holds its value. A sample that cannot be read is left out (an entity can go between the
/// snapshot and the read), and so is a zero, which would match every empty field, unless the
/// target's zeros count and a sample that is not zero came first. Empty when no sample counts.
/// With `inner`, each pointer in the window is followed (after the first sample, only the
/// pointers still in the running) and the value looked for where it points.
inline std::vector<uint32_t> Matches(const RadarQuest::ReadFn& read, const Target& t, const std::vector<Sample>& samples) {
    std::vector<uint32_t> out;
    std::vector<uint8_t> buf(t.window), inner(t.inner);
    bool first = true;
    for (const bool zeros : {false, true}) {
        if (zeros && (first || !t.zeroCounts)) break;
        for (const Sample& s : samples) {
            if (!s.base || IsZero(t, s) != zeros || !read(s.base, buf.data(), buf.size())) continue;
            std::vector<uint32_t> here;
            if (!t.inner) {
                OffsetsIn(read, t, s, buf, first, out, [](uint32_t off) { return off; }, here);
            } else {
                for (uint32_t p = 0; p + 8 <= buf.size(); p += 8) {
                    const auto from = std::lower_bound(out.begin(), out.end(), Via(p, 0));
                    if (!first && (from == out.end() || *from >= Via(p + 8, 0))) continue;
                    uint64_t ptr;
                    std::memcpy(&ptr, &buf[p], 8);
                    if (!HeapLike(ptr) || !read(ptr, inner.data(), inner.size())) continue;
                    OffsetsIn(read, t, s, inner, first, out, [p](uint32_t off) { return Via(p, off); }, here);
                }
            }
            out.swap(here);
            first = false;
            if (out.empty()) return out;
        }
    }
    return out;
}

/// What scans have learned about one target: offsets, or pointer paths as text.
template <typename T>
struct LearnedOf {
    std::vector<T> candidates;  // sorted
    int scans = 0;
    bool restarted = false;  // the last scan matched none of the old candidates (a patch?)
};
using Learned = LearnedOf<uint32_t>;
using LearnedPaths = LearnedOf<std::string>;

/// Keeps the candidates this scan agrees with; when none are left, starts again from this scan.
template <typename T>
void Learn(LearnedOf<T>& l, const std::vector<T>& now) {
    if (now.empty()) return;  // nothing read: keep what we have
    std::vector<T> kept;
    if (l.scans > 0) std::set_intersection(l.candidates.begin(), l.candidates.end(), now.begin(), now.end(), std::back_inserter(kept));
    l.restarted = l.scans > 0 && kept.empty();
    l.candidates = kept.empty() ? now : kept;
    l.scans = kept.empty() ? 1 : l.scans + 1;
}

/// "0x204", or "0x10 -> 0x28" behind a pointer (`t` has `inner`); "-" for kNone.
inline std::string OffsetText(const Target* t, uint32_t v) {
    char b[32];
    if (v == kNone) return "-";
    if (t && t->inner) std::snprintf(b, sizeof(b), "0x%X -> 0x%X", v >> 16, v & 0xFFFF);
    else std::snprintf(b, sizeof(b), "0x%X", v);
    return b;
}

/// The offset once one is left, "N candidates" before, "-" when never scanned.
inline std::string Describe(const Learned& l, const Target* t = nullptr) {
    if (l.candidates.size() == 1) return OffsetText(t, l.candidates[0]);
    if (l.candidates.empty()) return "-";
    return std::to_string(l.candidates.size()) + " candidates";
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

// --- Pointer paths ---------------------------------------------------------------------------
// From an object the quest log reader's chain reaches (proved by the quest flags it reads), follow
// every pointer a few hops deep and look for something the SDK knows: the local player's address,
// the camera matrix, a UI root, the area's id. A path is the pointer offsets followed, then the
// field's offset: "0x90 -> 0x290 -> 0x5D8".

enum class Root : uint8_t { GameState, InGameState, AreaInstance };
inline constexpr const char* kRootNames[] = {"GameState", "InGameState", "AreaInstance"};
enum class Goal : uint8_t { Pointer, Matrix, Text };

struct PathTarget {
    const char* id;
    const char* label;
    Root root;
    Goal goal;
    uint8_t depth;           // pointer hops from the root, at most 2
    uint32_t window[3];      // bytes read at each depth
    const char* gameHelper2; // published path, nullptr: none
    const char* imkk000;
};

inline constexpr PathTarget kPathTargets[] = {
    {"path.localPlayer", "Local player", Root::GameState, Goal::Pointer, 2, {0x200, 0x1000, 0x1000},
     "0x90 -> 0x290 -> 0x5D8", "0x90 -> 0x290 -> 0x5D0"},
    {"path.camera", "Camera matrix", Root::InGameState, Goal::Matrix, 1, {0x1000, 0x800, 0}, "0x368 -> 0x1A0", "0x368 -> 0x1A0"},
    {"path.uiRoot", "UI root", Root::InGameState, Goal::Pointer, 1, {0x1000, 0x1000, 0}, "0x2F0 -> 0x340", nullptr},
    {"path.gameUi", "Game UI root", Root::InGameState, Goal::Pointer, 1, {0x1000, 0x1000, 0}, "0x2F0 -> 0xBE0", nullptr},
    {"path.areaId", "Area id", Root::AreaInstance, Goal::Text, 1, {0x1000, 0x40, 0}, nullptr, "0x98 -> 0x0"},
    {"path.areaName", "Area name", Root::AreaInstance, Goal::Text, 1, {0x1000, 0x40, 0}, nullptr, nullptr},
};

/// What a path search looks for; the camera matrix is refreshed each frame (the camera moves).
struct PathGoal {
    uint64_t pointer = 0;
    float matrix[16] = {};
    std::u16string text;
};

inline std::string PathText(const std::vector<uint32_t>& offsets) {
    std::string out;
    char b[16];
    for (uint32_t o : offsets) {
        std::snprintf(b, sizeof(b), "0x%X", o);
        out += (out.empty() ? "" : " -> ") + std::string(b);
    }
    return out;
}

// The 16 floats at `p` are the matrix, as stored or transposed (within rounding: the SDK copies it).
inline bool MatrixAt(const uint8_t* p, const float (&want)[16]) {
    float m[16];
    std::memcpy(m, p, sizeof(m));
    const auto closeTo = [](float a, float b) { return std::isfinite(a) && std::fabs(a - b) <= 1e-3f * std::max(1.f, std::fabs(b)); };
    bool same = true, transposed = true;
    for (int i = 0; i < 16 && (same || transposed); ++i) {
        same = same && closeTo(m[i], want[i]);
        transposed = transposed && closeTo(m[i], want[(i % 4) * 4 + i / 4]);
    }
    const bool blank = std::all_of(std::begin(want), std::end(want), [](float v) { return v == 0.f; });
    return !blank && (same || transposed);
}

/// One path search, a few objects at a time: Step until it says it is done.
class PathWalk {
public:
    static constexpr size_t kMaxObjects = 50000;

    void Start(const PathTarget& t, uintptr_t root) {
        *this = PathWalk{};
        target_ = &t;
        if (root) queue_.push_back({root, 0, {}});
        seen_.insert(root);
    }
    /// Visits objects until `outOfTime` says stop. True once there is nothing left to visit.
    bool Step(const RadarQuest::ReadFn& read, const PathGoal& goal, const std::function<bool()>& outOfTime) {
        std::vector<uint8_t> buf;
        while (!queue_.empty() && visited_ < kMaxObjects) {
            if (outOfTime()) return false;
            Node n = std::move(queue_.front());
            queue_.pop_front();
            ++visited_;
            if (!ReadNode(read, n, buf)) continue;
            Check(read, goal, n, buf);
            if (n.depth < target_->depth) Expand(n, buf);
        }
        std::sort(found_.begin(), found_.end());
        found_.erase(std::unique(found_.begin(), found_.end()), found_.end());
        return true;
    }
    const std::vector<std::string>& Found() const { return found_; }
    size_t Visited() const { return visited_; }

private:
    struct Node {
        uintptr_t address;
        uint8_t depth;
        std::vector<uint32_t> path;
    };

    // An object near the end of its memory can fail a long read: try shorter ones.
    bool ReadNode(const RadarQuest::ReadFn& read, const Node& n, std::vector<uint8_t>& buf) const {
        for (uint32_t size = target_->window[n.depth]; size >= 0x40; size /= 4) {
            buf.resize(size);
            if (read(n.address, buf.data(), buf.size())) return true;
        }
        return false;
    }
    void Check(const RadarQuest::ReadFn& read, const PathGoal& goal, const Node& n, const std::vector<uint8_t>& buf) {
        const auto hit = [&](uint32_t off) {
            auto path = n.path;
            path.push_back(off);
            found_.push_back(PathText(path));
        };
        switch (target_->goal) {
            case Goal::Pointer:
                for (uint32_t off = 0; off + 8 <= buf.size(); off += 8) {
                    uint64_t v;
                    std::memcpy(&v, &buf[off], 8);
                    if (v == goal.pointer && v) hit(off);
                }
                break;
            case Goal::Matrix:
                for (uint32_t off = 0; off + 64 <= buf.size(); off += 4)
                    if (MatrixAt(&buf[off], goal.matrix)) hit(off);
                break;
            case Goal::Text:
                // A pointer to characters costs a read per pointer: only in the last, small objects.
                for (uint32_t off = 0; off + 8 <= buf.size(); off += 8)
                    if (!goal.text.empty() && HoldsText(read, &buf[off], buf.size() - off, goal.text, n.depth == target_->depth))
                        hit(off);
                break;
        }
    }
    void Expand(const Node& n, const std::vector<uint8_t>& buf) {
        for (uint32_t off = 0; off + 8 <= buf.size(); off += 8) {
            uint64_t p;
            std::memcpy(&p, &buf[off], 8);
            // Heap objects only: module addresses (code, vtables, static data) sit above this.
            if (p < 0x10000 || p >= 0x7F0000000000ull || !seen_.insert(static_cast<uintptr_t>(p)).second) continue;
            auto path = n.path;
            path.push_back(off);
            queue_.push_back({static_cast<uintptr_t>(p), static_cast<uint8_t>(n.depth + 1), std::move(path)});
        }
    }

    const PathTarget* target_ = nullptr;
    std::deque<Node> queue_;
    std::unordered_set<uintptr_t> seen_;
    std::vector<std::string> found_;
    size_t visited_ = 0;
};

/// "0x90 -> 0x290 -> 0x5D8" once one path is left, "N candidates" before, "-" when never found.
inline std::string DescribePath(const LearnedPaths& l) {
    if (l.candidates.size() == 1) return l.candidates[0];
    if (l.candidates.empty()) return "-";
    return std::to_string(l.candidates.size()) + " candidates";
}

/// Quorum (above) for paths.
inline std::pair<int, int> QuorumPath(const LearnedPaths& ours, const char* gameHelper2, const char* imkk000) {
    std::vector<std::string> votes;
    if (ours.candidates.size() == 1) votes.push_back(ours.candidates[0]);
    if (gameHelper2) votes.emplace_back(gameHelper2);
    if (imkk000) votes.emplace_back(imkk000);
    int best = 0;
    for (const auto& v : votes) best = std::max(best, static_cast<int>(std::count(votes.begin(), votes.end(), v)));
    return {best, static_cast<int>(votes.size())};
}

struct Store {
    std::map<std::string, Learned> byTarget;
    std::map<std::string, LearnedPaths> paths;
    bool autoScan = false;  // scan by itself a few seconds into each new area

    static std::filesystem::path PathFor(const std::filesystem::path& pluginDir) {
        return pluginDir / "config" / "offsets_found.json";
    }
    void Load(const std::filesystem::path& pluginDir) {
        byTarget.clear();
        paths.clear();
        std::ifstream in(PathFor(pluginDir), std::ios::binary);
        if (!in) return;
        const auto j = nlohmann::json::parse(in, nullptr, false);
        if (!j.is_object()) return;
        autoScan = j.value("AutoScan", false);
        if (j.contains("Paths") && j["Paths"].is_object())
            for (const auto& [id, v] : j["Paths"].items()) {
                if (!v.is_object() || !v.contains("Candidates") || !v["Candidates"].is_array()) continue;
                LearnedPaths l;
                for (const auto& c : v["Candidates"])
                    if (c.is_string()) l.candidates.push_back(c.get<std::string>());
                std::sort(l.candidates.begin(), l.candidates.end());
                l.scans = v.value("Scans", l.candidates.empty() ? 0 : 1);
                paths[id] = std::move(l);
            }
        if (!j.contains("Targets") || !j["Targets"].is_object()) return;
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
        j["Paths"] = nlohmann::json::object();
        for (const auto& [id, l] : paths) j["Paths"][id] = {{"Candidates", l.candidates}, {"Scans", l.scans}};
        j["AutoScan"] = autoScan;
        std::error_code ec;
        std::filesystem::create_directories(PathFor(pluginDir).parent_path(), ec);
        return WriteFileAtomic(PathFor(pluginDir), j.dump(2));
    }
};

/// The settled offsets as text to paste elsewhere: one line per value (object | value | offset |
/// scans | GameHelper2 | imkk000), and the quest log's server data offset when it has one
/// (`serverData`, kNone: not read). Offsets only, never the values read.
inline std::string ExportSettled(const Store& store, uint32_t serverData) {
    std::string lines;
    int settled = 0;
    for (const Target& t : kTargets) {
        const auto it = store.byTarget.find(t.id);
        if (it == store.byTarget.end() || it->second.candidates.size() != 1) continue;
        ++settled;
        lines += std::string(t.anchor) + " | " + t.id + " | " + OffsetText(&t, it->second.candidates[0]) + " | " +
                 std::to_string(it->second.scans) + " | " + OffsetText(&t, t.gameHelper2) + " | " + OffsetText(&t, t.imkk000) + "\n";
    }
    if (serverData != kNone) lines += "AreaInstance | area.serverData | " + OffsetText(nullptr, serverData) + " | quest log | 0x5B8 | 0x5B0\n";
    for (const PathTarget& t : kPathTargets) {
        const auto it = store.paths.find(t.id);
        if (it == store.paths.end() || it->second.candidates.size() != 1) continue;
        ++settled;
        lines += std::string("path from ") + kRootNames[static_cast<int>(t.root)] + " | " + t.id + " | " + it->second.candidates[0] +
                 " | " + std::to_string(it->second.scans) + " | " + (t.gameHelper2 ? t.gameHelper2 : "-") + " | " +
                 (t.imkk000 ? t.imkk000 : "-") + "\n";
    }
    return "# AltRadar: offsets found in game, " + std::to_string(settled) + " of " +
           std::to_string(std::size(kTargets) + std::size(kPathTargets)) +
           " values settled\n# object | value | offset | scans | GameHelper2 | imkk000\n" + lines;
}

} // namespace RadarData::Offsets
