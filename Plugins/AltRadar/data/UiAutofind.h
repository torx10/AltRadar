#pragma once

// Autofind for the offset library's UI rows, with no key pressed: each UI element the UI root
// points at is matched by what the game itself says it is. Its control name is the same in every
// client language. For the minimap and the large map, the match is where the SDK draws them on
// screen. Read-only; the caller supplies the reads, the names and the rects.

#include "ActionChecks.h"
#include "OffsetChecks.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace RadarData::UiAutofind {

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
};

/// A UI element pointer field of an object.
struct Element {
    uint32_t offset = 0;
    uintptr_t address = 0;
    std::string name;  // control name, "" when it has none
    bool visible = false;
};

struct Sources {
    RadarQuest::ReadFn read;
    std::function<std::string(uintptr_t)> name;
    std::function<bool(uintptr_t, Rect&)> rect;
    uintptr_t uiRoot = 0;
    std::optional<Rect> minimap, largeMap;  // where the SDK draws them, while shown
};

struct Result {
    OffsetChecks::Outcomes outcomes;
    std::vector<Element> rootSlots, mapSlots;  // what each field holds, to paste back when a name is not known
    uint32_t mapParentAt = Offsets::kNone;
};

/// The UI element pointers in [from, to) of `object`: a UI element points at itself.
inline std::vector<Element> Slots(const Sources& s, uintptr_t object, uint32_t from, uint32_t to) {
    std::vector<Element> out;
    std::vector<uint8_t> w(to - from);
    if (!object || !s.read(object + from, w.data(), w.size())) return out;
    const uint32_t flags = ActionChecks::detail::LibraryOffset("UI element", "Flags");
    for (uint32_t off = from; off + 8 <= to; off += 8) {
        uint64_t p;
        std::memcpy(&p, &w[off - from], 8);
        uint8_t head[0x170];
        if (!Offsets::HeapLike(p) || flags + 4 > sizeof(head) || !s.read(p, head, sizeof(head))) continue;
        uint64_t self;
        uint32_t bits;
        std::memcpy(&self, head + 8, 8);
        std::memcpy(&bits, head + flags, 4);
        if (self != p) continue;
        out.push_back({off, p, s.name ? s.name(p) : std::string{}, ((bits >> 0x0B) & 1) != 0});
    }
    return out;
}

/// A UI root row and the control names that say an element is it: one of `any`, with `also` in
/// it too when set, and never `unless`.
struct Named {
    const char* field;
    const char* any[2];
    const char* also = nullptr;
    const char* unless = nullptr;
};

// shortcut: names guessed from what the panels are called in game; a field whose name is not
// here shows in the pasted list, so pin the real name once a capture shows it.
inline constexpr Named kNamed[] = {
    {"Chat", {"chat", nullptr}},
    {"Left panel", {"character", "left_panel"}},
    {"Right panel", {"inventory", "right_panel"}},
    {"Passive tree", {"passive", nullptr}, nullptr, "atlas"},
    {"Atlas skills", {"atlas", nullptr}},
    {"Gemcutting", {"gemcutting", "gem_cutting"}, nullptr, "support"},
    {"Support gemcutting", {"gemcutting", "gem_cutting"}, "support"},
    {"World map", {"map_control", "world_map"}},
    {"Trial of the Sekhemas map", {"sekhema", "trial"}},
    {"Controller map parent", {"controller", nullptr}},
};

inline bool Has(const std::string& lower, const char* part) { return part && lower.find(part) != std::string::npos; }

inline bool NameMatches(const Named& n, std::string name) {
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return (Has(name, n.any[0]) || Has(name, n.any[1])) && (!n.also || Has(name, n.also)) && !Has(name, n.unless);
}

/// How much of the larger of two rects they share.
inline float Overlap(const Rect& a, const Rect& b) {
    const float w = std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x);
    const float h = std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y);
    const float big = std::max(a.w * a.h, b.w * b.h);
    return w > 0 && h > 0 && big > 0 ? w * h / big : 0.f;
}

namespace detail {

inline std::string Hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof(b), "0x%X", v);
    return b;
}

inline std::string Shown(const Element& e) { return e.name.empty() ? std::string("an element with no name") : e.name; }

inline const Element* At(const std::vector<Element>& slots, uint32_t off) {
    const auto it = std::find_if(slots.begin(), slots.end(), [&](const Element& e) { return e.offset == off; });
    return it == slots.end() ? nullptr : &*it;
}

// One row: passed when a found offset is one the sources publish.
inline void Judge(OffsetChecks::Outcomes& out, const char* object, const char* field, const std::vector<uint32_t>& published,
                  const std::vector<Element>& slots, const std::vector<const Element*>& found, const std::string& how) {
    if (found.empty()) return;
    for (const Element* e : found)
        if (std::find(published.begin(), published.end(), e->offset) != published.end()) {
            out[OffsetChecks::Key(object, field)] = {true, "holds " + Shown(*e) + " (" + how + ")"};
            return;
        }
    std::string detail = Shown(*found[0]) + " (" + how + ") is at " + Hex(found[0]->offset);
    for (uint32_t p : published) {
        const Element* e = At(slots, p);
        detail += "; " + Hex(p) + (e ? " holds " + Shown(*e) : std::string(" holds no UI element"));
    }
    out[OffsetChecks::Key(object, field)] = {false, detail};
}

// The minimap and the large map among an object's fields, by where the SDK draws them, else by name.
inline std::vector<const Element*> MapElements(const Sources& s, const std::vector<Element>& slots, const std::optional<Rect>& drawn,
                                               const char* nameA, const char* nameB, std::string& how) {
    std::vector<const Element*> out;
    if (drawn && s.rect)
        for (const auto& e : slots) {
            Rect r;
            if (s.rect(e.address, r) && Overlap(r, *drawn) >= 0.5f) out.push_back(&e);
        }
    if (!out.empty()) {
        how = "where the SDK draws it";
        return out;
    }
    const Named byName{"", {nameA, nameB}};
    for (const auto& e : slots)
        if (NameMatches(byName, e.name)) out.push_back(&e);
    how = "by its name";
    return out;
}

}  // namespace detail

inline Result Run(const Sources& s) {
    Result r;
    if (!s.uiRoot || !s.read) return r;
    r.rootSlots = Slots(s, s.uiRoot, 0x600, 0xC00);
    for (const Named& n : kNamed) {
        std::vector<const Element*> found;
        for (const auto& e : r.rootSlots)
            if (NameMatches(n, e.name)) found.push_back(&e);
        const uint32_t published = OffsetChecks::detail::Published("UI root", n.field);
        detail::Judge(r.outcomes, "UI root", n.field, {published}, r.rootSlots, found, "by its name");
    }

    // The map parent: the published field first, else whichever UI root field holds the minimap.
    const uint32_t published = OffsetChecks::detail::Published("UI root", "Map parent");
    std::vector<uint32_t> candidates{published};
    for (const auto& e : r.rootSlots)
        if (e.offset != published) candidates.push_back(e.offset);
    for (uint32_t off : candidates) {
        const Element* parent = detail::At(r.rootSlots, off);
        if (!parent) continue;
        auto slots = Slots(s, parent->address, 0x0, 0x400);
        std::string how;
        if (detail::MapElements(s, slots, s.minimap, "minimap", "mini_map", how).empty()) continue;
        r.mapParentAt = off;
        r.mapSlots = std::move(slots);
        break;
    }
    if (r.mapParentAt == Offsets::kNone) return r;
    const std::string where = r.mapParentAt == published ? std::string("its minimap is there")
                                                          : "its minimap is at " + detail::Hex(r.mapParentAt) + ", not " + detail::Hex(published);
    r.outcomes[OffsetChecks::Key("UI root", "Map parent")] = {r.mapParentAt == published, where};
    const auto publishedOf = [](const char* field) {  // both sources': they differ on these
        std::vector<uint32_t> out;
        for (const auto& f : OffsetLibrary::kFields)
            if (std::string_view(f.object) == "Map parent" && std::string_view(f.field) == field)
                for (const char* v : {f.gameHelper2, f.imkk000})
                    if (v && std::strncmp(v, "0x", 2) == 0) out.push_back(static_cast<uint32_t>(std::strtoul(v, nullptr, 16)));
        return out;
    };
    std::string how;
    auto mini = detail::MapElements(s, r.mapSlots, s.minimap, "minimap", "mini_map", how);
    detail::Judge(r.outcomes, "Map parent", "Minimap", publishedOf("Minimap"), r.mapSlots, mini, how);
    auto large = detail::MapElements(s, r.mapSlots, s.largeMap, "large_map", "largemap", how);
    detail::Judge(r.outcomes, "Map parent", "Large map", publishedOf("Large map"), r.mapSlots, large, how);
    return r;
}

/// The fields as text, to paste back: one line per UI element field.
inline std::string Describe(const Result& r) {
    std::string out = "UI root fields:\n";
    for (const auto& e : r.rootSlots) out += "  " + detail::Hex(e.offset) + "  " + detail::Shown(e) + (e.visible ? "  (shown)\n" : "\n");
    if (r.mapParentAt != Offsets::kNone) {
        out += "Map parent (UI root " + detail::Hex(r.mapParentAt) + ") fields:\n";
        for (const auto& e : r.mapSlots) out += "  " + detail::Hex(e.offset) + "  " + detail::Shown(e) + (e.visible ? "  (shown)\n" : "\n");
    }
    return out;
}

}  // namespace RadarData::UiAutofind
