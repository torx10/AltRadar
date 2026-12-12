#pragma once

// The Markers tab's "In this area" list: a readable name for each kind of entity, and the player's
// own rule for one kind, which Show, Path and Reset on that list write. Rules stay first match: a
// kind's own rule sits among the player's rules, ahead of the built-in ones, so it decides.

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "data/RadarTypes.h"

namespace RadarData::AreaCensus {

// "Metadata/Monsters/Wolves/RottenWolf1" -> "Rotten Wolf", "NPCGuard" -> "NPC Guard".
inline std::string PrettyEntityName(std::string_view path) {
    const size_t slash = path.find_last_of('/');
    std::string_view base = slash == std::string_view::npos ? path : path.substr(slash + 1);
    const size_t at = base.find('@');  // a variant suffix ("Name@71")
    if (at != std::string_view::npos) base = base.substr(0, at);
    while (!base.empty() && (std::isdigit(static_cast<unsigned char>(base.back())) || base.back() == '_')) base.remove_suffix(1);
    if (base.empty()) return std::string(path);
    std::string out;
    for (size_t i = 0; i < base.size(); ++i) {
        const char c = base[i];
        if (c == '_') {
            if (!out.empty() && out.back() != ' ') out += ' ';
            continue;
        }
        const bool upper = std::isupper(static_cast<unsigned char>(c)) != 0;
        if (upper && i > 0 && !out.empty() && out.back() != ' ') {
            const char prev = base[i - 1];
            const bool prevLowerOrDigit = std::islower(static_cast<unsigned char>(prev)) || std::isdigit(static_cast<unsigned char>(prev));
            const bool acronymEnd = std::isupper(static_cast<unsigned char>(prev)) && i + 1 < base.size()
                                    && std::islower(static_cast<unsigned char>(base[i + 1]));
            if (prevLowerOrDigit || acronymEnd) out += ' ';
        }
        out += c;
    }
    return out;
}

// The player's own rule for one kind: theirs, matching exactly this path and this rarity.
// shortcut: the path term matches as a substring, so ".../Wolf1" also covers ".../Wolf10"; make
// it a whole-path match if two such kinds ever need different looks.
inline std::optional<size_t> FindOwnRule(const std::vector<DisplayRule>& rules, const std::string& path,
                                         const DisplayRule& seed) {
    for (size_t i = 0; i < rules.size(); ++i) {
        const auto& r = rules[i];
        if (r.source == "User" && r.matchTerms.size() == 1 && r.matchTerms[0] == path && r.rarity == seed.rarity)
            return i;
    }
    return std::nullopt;
}

// A new own rule for a kind: the seed's conditions (category, rarity, chest state) narrowed to the
// path, with the look of the rule that draws it now, if one does.
inline DisplayRule KindRule(const std::string& path, const DisplayRule& seed, const DisplayRule* drawing) {
    DisplayRule r = seed;
    r.id.clear();
    r.source = "User";
    r.enabled = true;
    r.matchTerms = {path};
    r.name = PrettyEntityName(path);
    if (drawing && !drawing->hide && drawing->size > 0.f && drawing->markerShape != MarkerShape::None) {
        r.markerShape = drawing->markerShape;
        r.markerColor = drawing->markerColor;
        r.size = drawing->size;
        r.label = drawing->label;
        r.useRuneshapeColor = drawing->useRuneshapeColor;
    }
    return r;
}

// Show or hide one kind everywhere. `drawing` is the rule that decides it now (may be null);
// `insertAt` is where the player's rules start. True when the rules changed.
inline bool SetShown(std::vector<DisplayRule>& rules, const std::string& path, const DisplayRule& seed,
                     const DisplayRule* drawing, bool show, size_t insertAt) {
    if (const auto own = FindOwnRule(rules, path, seed)) {
        auto& r = rules[*own];
        if (r.enabled && r.hide == !show) return false;
        r.enabled = true;
        r.hide = !show;
        if (!show) r.navigable = false;
        return true;
    }
    DisplayRule r = KindRule(path, seed, drawing);
    r.hide = !show;
    rules.insert(rules.begin() + static_cast<std::ptrdiff_t>(std::min(insertAt, rules.size())), std::move(r));
    return true;
}

// Have the PathFinder lead to the nearest of one kind, or stop. A path also shows the kind.
inline bool SetPath(std::vector<DisplayRule>& rules, const std::string& path, const DisplayRule& seed,
                    const DisplayRule* drawing, bool on, size_t insertAt) {
    if (const auto own = FindOwnRule(rules, path, seed)) {
        auto& r = rules[*own];
        if (r.navigable == on && (!on || (r.enabled && !r.hide))) return false;
        r.navigable = on;
        if (on) {
            r.enabled = true;
            r.hide = false;
        }
        return true;
    }
    if (!on) return false;
    DisplayRule r = KindRule(path, seed, drawing);
    r.navigable = true;
    rules.insert(rules.begin() + static_cast<std::ptrdiff_t>(std::min(insertAt, rules.size())), std::move(r));
    return true;
}

// Back to whatever the other rules say: removes the kind's own rule.
inline bool Reset(std::vector<DisplayRule>& rules, const std::string& path, const DisplayRule& seed) {
    const auto own = FindOwnRule(rules, path, seed);
    if (!own) return false;
    rules.erase(rules.begin() + static_cast<std::ptrdiff_t>(*own));
    return true;
}

} // namespace RadarData::AreaCensus
