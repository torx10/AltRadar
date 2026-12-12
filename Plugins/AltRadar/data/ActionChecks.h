#pragma once

// Action checks for the offset library: offsets proved by what you do in game. While watching, a
// baseline of each probe's object is read every 150 ms; when you press the game's own key for an
// action (swap weapons, open the passive tree, drink a flask), the same object is read again half
// a second later. An offset is proved when it changed the expected way on every press and never
// while no key or mouse button was down (a buff list changes by itself, so it only needs the
// presses). The published offsets are always followed; on the first press every
// offset in the probe's window that changed the expected way is followed too, so a moved field is
// found where it went. Nothing is sent to the game: the presses are yours. No SDK and no Win32:
// the caller supplies the reads, the object addresses and which keys went down.

#include "OffsetChecks.h"
#include "OffsetLibrary.h"
#include "QuestLog.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace RadarData::ActionChecks {

enum class Anchor : uint8_t { PlayerStats, PlayerBuffs, UiRoot, MapParent };
enum class Change : uint8_t {
    Toggles,         // an i32 that goes 0 -> 1 or 1 -> 0
    VisibleToggles,  // the element a pointer leads to turns its visible bit on or off
    Grows,           // a vector gets longer
};

/// One action, the library row it proves, and the window searched for where the field went.
struct Probe {
    const char* binding;  // the game's key binding ([ACTION_KEYS] in its config)
    const char* label;
    Anchor anchor;
    Change change;
    const char* object;   // the library row
    const char* field;
    uint32_t from, to;    // the window: offsets from the anchor, `to` excluded
};

inline constexpr Probe kProbes[] = {
    {"weapon_swap", "Swap weapons", Anchor::PlayerStats, Change::Toggles, "Stats", "Weapon set", 0x100, 0x400},
    {"open_passive_skills_panel", "Open the passive tree", Anchor::UiRoot, Change::VisibleToggles, "UI root", "Passive tree", 0x600, 0xC00},
    {"open_inventory_panel", "Open the inventory", Anchor::UiRoot, Change::VisibleToggles, "UI root", "Right panel", 0x600, 0xC00},
    {"open_character_panel", "Open the character panel", Anchor::UiRoot, Change::VisibleToggles, "UI root", "Left panel", 0x600, 0xC00},
    {"open_world_panel", "Open the world map", Anchor::UiRoot, Change::VisibleToggles, "UI root", "World map", 0x600, 0xC00},
    {"open_map", "Show the large map", Anchor::MapParent, Change::VisibleToggles, "Map parent", "Large map", 0x0, 0x400},
    {"use_flask_in_slot1", "Use flask 1", Anchor::PlayerBuffs, Change::Grows, "Buffs", "Status effects", 0x100, 0x300},
    {"use_flask_in_slot2", "Use flask 2", Anchor::PlayerBuffs, Change::Grows, "Buffs", "Status effects", 0x100, 0x300},
};
inline constexpr size_t kProbeCount = std::size(kProbes);

/// The objects the probes start from (0: not known now).
struct Anchors {
    uintptr_t stats = 0, buffs = 0, uiRoot = 0;
};

/// The offsets the sources publish for a row, GameHelper2's first.
inline std::vector<uint32_t> PublishedOffsets(const Probe& p) {
    std::vector<uint32_t> out;
    for (const auto& f : OffsetLibrary::kFields)
        if (std::string_view(f.object) == p.object && std::string_view(f.field) == p.field)
            for (const char* s : {f.gameHelper2, f.imkk000})
                if (s && std::strncmp(s, "0x", 2) == 0) {
                    const auto v = static_cast<uint32_t>(std::strtoul(s, nullptr, 16));
                    if (std::find(out.begin(), out.end(), v) == out.end()) out.push_back(v);
                }
    return out;
}

namespace detail {

inline uint32_t LibraryOffset(const char* object, const char* field) {
    for (const auto& f : OffsetLibrary::kFields)
        if (std::string_view(f.object) == object && std::string_view(f.field) == field && f.gameHelper2)
            return static_cast<uint32_t>(std::strtoul(f.gameHelper2, nullptr, 16));
    return 0;
}

inline uintptr_t Base(const RadarQuest::ReadFn& read, const Probe& p, const Anchors& a) {
    switch (p.anchor) {
        case Anchor::PlayerStats: return a.stats;
        case Anchor::PlayerBuffs: return a.buffs;
        case Anchor::UiRoot: return a.uiRoot;
        case Anchor::MapParent: {
            const uint64_t parent = OffsetChecks::detail::U64(read, a.uiRoot + LibraryOffset("UI root", "Map parent"));
            return a.uiRoot && Offsets::HeapLike(parent) ? parent : 0;
        }
    }
    return 0;
}

}  // namespace detail

/// What each offset in the probe's window holds now, where it can hold the probe's kind of value:
/// a 0/1 for Toggles and VisibleToggles, a byte length for Grows.
inline std::map<uint32_t, int64_t> ReadProbe(const RadarQuest::ReadFn& read, const Probe& p, const Anchors& a) {
    std::map<uint32_t, int64_t> out;
    const uintptr_t base = detail::Base(read, p, a);
    if (!base) return out;
    std::vector<uint8_t> w(p.to - p.from);
    if (!read(base + p.from, w.data(), w.size())) return out;
    const auto at = [&](uint32_t off, auto& v) { std::memcpy(&v, &w[off - p.from], sizeof(v)); };
    const uint32_t flags = detail::LibraryOffset("UI element", "Flags");
    for (uint32_t off = p.from; off + 16 <= p.to; off += p.change == Change::Toggles ? 4 : 8) {
        if (p.change == Change::Toggles) {
            int32_t v;
            at(off, v);
            if (v == 0 || v == 1) out[off] = v;
        } else if (p.change == Change::VisibleToggles) {
            uint64_t element;
            at(off, element);
            // A UI element points at itself; anything else in the window is not one. One read for both.
            uint8_t head[0x170];
            if (!Offsets::HeapLike(element) || flags + 4 > sizeof(head) || !read(element, head, sizeof(head))) continue;
            uint64_t self;
            uint32_t bits;
            std::memcpy(&self, head + 8, 8);
            std::memcpy(&bits, head + flags, 4);
            if (self == element) out[off] = (bits >> 0x0B) & 1;
        } else {
            uint64_t begin, end;
            at(off, begin);
            at(off + 8, end);
            if (Offsets::HeapLike(begin) && end >= begin && end - begin <= 0x10000) out[off] = static_cast<int64_t>(end - begin);
        }
    }
    return out;
}

inline bool Expected(Change c, int64_t before, int64_t after) {
    return c == Change::Grows ? after > before : before != after;
}

/// How an offset did: presses that changed it the expected way, presses that did not, and
/// changes with no key pressed.
struct Evidence {
    int hits = 0, misses = 0, noise = 0;
    bool Proved() const { return hits >= 2 && misses == 0 && noise == 0; }
};

struct ProbeState {
    int presses = 0;
    std::map<uint32_t, Evidence> offsets;  // followed: the published ones, and what changed on the first press
};

class Watcher {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto kBaselineEvery = std::chrono::milliseconds(150);
    static constexpr auto kSettle = std::chrono::milliseconds(500);
    static constexpr size_t kMaxFollowed = 48;

    /// Once a frame while watching: `pressed[i]` is true on the frame probe i's key went down;
    /// `input`: any key or mouse button is down now.
    void Tick(const RadarQuest::ReadFn& read, const Anchors& anchors, const std::vector<bool>& pressed, bool input,
              Clock::time_point now) {
        bool anyPressed = false;
        for (size_t i = 0; i < kProbeCount && i < pressed.size(); ++i) {
            if (!pressed[i] || pending_[i] || baseline_[i].empty()) continue;
            pending_[i] = Pending{baseline_[i], now + kSettle};
            anyPressed = true;
        }
        lastPress_ = anyPressed ? now : lastPress_;
        lastInput_ = input ? now : lastInput_;
        // Probes on the same object and window (the panels on the UI root) share one read a tick.
        std::map<std::tuple<Anchor, Change, uint32_t, uint32_t>, std::map<uint32_t, int64_t>> reads;
        const auto readProbe = [&](size_t i) {
            const Probe& p = kProbes[i];
            const auto key = std::make_tuple(p.anchor, p.change, p.from, p.to);
            auto it = reads.find(key);
            if (it == reads.end()) it = reads.emplace(key, ReadProbe(read, p, anchors)).first;
            return it->second;
        };
        for (size_t i = 0; i < kProbeCount; ++i)
            if (pending_[i] && now >= pending_[i]->due) {
                auto after = readProbe(i);
                Judge(i, pending_[i]->before, after);
                baseline_[i] = std::move(after);  // what the next press starts from
                pending_[i].reset();
                baselineAt_ = {};  // the others' baselines too, without the noise check across the press
            }
        if (anyPressed || now - baselineAt_ < kBaselineEvery) return;
        const bool quiet = std::none_of(std::begin(pending_), std::end(pending_), [](const auto& p) { return p.has_value(); })
                           && now - lastPress_ > kSettle + kBaselineEvery && now - lastInput_ > kSettle + kBaselineEvery;
        for (size_t i = 0; i < kProbeCount; ++i) {
            auto fresh = readProbe(i);
            // A followed offset that changed with no key pressed is not the action's.
            if (quiet && baselineAt_ != Clock::time_point{} && kProbes[i].change != Change::Grows)
                for (auto& [off, ev] : state_[i].offsets) {
                    const auto a = baseline_[i].find(off), b = fresh.find(off);
                    if (a != baseline_[i].end() && b != fresh.end() && a->second != b->second) ++ev.noise;
                }
            baseline_[i] = std::move(fresh);
        }
        baselineAt_ = now;
    }

    const ProbeState& State(size_t i) const { return state_[i]; }

    void Reset() { *this = Watcher{}; }

    /// The library rows the presses proved or disproved, with the rows they prove along the way.
    OffsetChecks::Outcomes Results() const {
        OffsetChecks::Outcomes out;
        std::map<std::string, const ProbeState*> byRow;  // flasks 1 and 2 prove the same row: the one pressed more
        std::map<std::string, size_t> probeOf;
        for (size_t i = 0; i < kProbeCount; ++i) {
            const std::string key = OffsetChecks::Key(kProbes[i].object, kProbes[i].field);
            if (!byRow.count(key) || state_[i].presses > byRow[key]->presses) {
                byRow[key] = &state_[i];
                probeOf[key] = i;
            }
        }
        bool panel = false, mapParent = false;
        for (const auto& [key, st] : byRow) {
            const Probe& p = kProbes[probeOf[key]];
            if (st->presses < 2) continue;
            const auto published = PublishedOffsets(p);
            std::string proved, missed;
            char b[48];
            for (const auto& [off, ev] : st->offsets) {
                const bool isPublished = std::find(published.begin(), published.end(), off) != published.end();
                std::snprintf(b, sizeof(b), "0x%X", off);
                if (ev.Proved()) proved += (proved.empty() ? "" : ", ") + std::string(b) + (isPublished ? "" : " (not published)");
                else if (isPublished) missed += (missed.empty() ? "" : ", ") + std::string(b);
            }
            const bool ok = std::any_of(published.begin(), published.end(), [&](uint32_t off) {
                const auto it = st->offsets.find(off);
                return it != st->offsets.end() && it->second.Proved();
            });
            std::string detail = std::to_string(st->presses) + " presses of \"" + p.label + "\": ";
            detail += proved.empty() ? "nothing changed every time" : "changed every time at " + proved;
            if (!missed.empty()) detail += "; not at " + missed;
            out[key] = {ok, detail};
            panel = panel || (ok && p.change == Change::VisibleToggles);
            mapParent = mapParent || (ok && p.anchor == Anchor::MapParent);
        }
        if (panel) out[OffsetChecks::Key("UI element", "Flags")] = {true, "its visible bit followed the panel presses"};
        if (mapParent) out[OffsetChecks::Key("UI root", "Map parent")] = {true, "leads to the large map the map key shows"};
        return out;
    }

private:
    struct Pending {
        std::map<uint32_t, int64_t> before;
        Clock::time_point due;
    };

    void Judge(size_t i, const std::map<uint32_t, int64_t>& before, const std::map<uint32_t, int64_t>& after) {
        ProbeState& st = state_[i];
        const Change c = kProbes[i].change;
        const auto changed = [&](uint32_t off) {
            const auto a = before.find(off), b = after.find(off);
            return a != before.end() && b != after.end() && Expected(c, a->second, b->second);
        };
        if (st.presses++ == 0) {
            for (uint32_t off : PublishedOffsets(kProbes[i])) st.offsets[off];
            for (const auto& [off, v] : before)
                if (st.offsets.size() < kMaxFollowed && changed(off)) st.offsets[off];
        }
        for (auto& [off, ev] : st.offsets) ++(changed(off) ? ev.hits : ev.misses);
    }

    ProbeState state_[kProbeCount];
    std::map<uint32_t, int64_t> baseline_[kProbeCount];
    std::optional<Pending> pending_[kProbeCount];
    Clock::time_point baselineAt_{}, lastPress_{}, lastInput_{};
};

}  // namespace RadarData::ActionChecks
