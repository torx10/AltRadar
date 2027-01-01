#pragma once

// Case-insensitive matching of area keys and metadata paths (tile and entity paths, * wildcards),
// used by landmarks, room targets and the campaign guide. No SDK, no allocation per match.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace RadarData {

// ASCII only, like std::tolower in the "C" locale, without a library call per character: these
// run over every tile location and entity path of an area.
inline char PathLowerAscii(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c; }

inline std::string NormalizeAreaKey(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

inline bool AreaKeysEqual(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (PathLowerAscii(a[i]) != PathLowerAscii(b[i])) return false;
    }
    return true;
}

inline std::string NormalizePathLower(std::string_view path) {
    std::string out(path);
    for (char& c : out) c = PathLowerAscii(c);
    return out;
}

inline std::string NarrowPath(std::wstring_view path) {
    std::string out;
    out.reserve(path.size());
    for (wchar_t c : path)
        out.push_back(static_cast<char>(c));
    return out;
}

// Suffix after ':' (e.g. "1-y:1", "[]"). Empty when path has no suffix.
inline std::string ExtractTileSuffix(std::string_view path) {
    const auto colon = path.find(':');
    if (colon == std::string::npos) return {};
    return NormalizePathLower(path.substr(colon + 1));
}

inline bool TileSuffixMatches(std::string_view patternSuffix, std::string_view candidateSuffix) {
    if (patternSuffix.empty() || patternSuffix == "[]") return true;
    return patternSuffix == candidateSuffix;
}

// Game updates may use .tdtx, .tdbx, .tdb, .ot — match on path stem only.
inline std::string CanonicalTerrainPath(std::string_view path) {
    std::string s = NormalizePathLower(path);
    const auto colon = s.find(':');
    if (colon != std::string::npos) s.resize(colon);
    static const char* kExts[] = {".tdtx", ".tdbx", ".tdb", ".ot", ".idle"};
    for (const char* ext : kExts) {
        const size_t elen = strlen(ext);
        if (s.size() >= elen && s.compare(s.size() - elen, elen, ext) == 0) {
            s.resize(s.size() - elen);
            break;
        }
    }
    return s;
}

// A landmark path: a tile path, or "entity:A|B" (entity paths, any of them) or "minimap:Name"
// (an entity whose minimap icon, MinimapIcons.dat Id, is Name, NameActive or NameInactive), the
// forms GameHelper2's landmark list uses for landmarks on generic terrain; or "room:A|B|minimap:Name"
// (rooms of the area layout, '*' allowed, known as soon as the area loads, and optionally the icon
// that gives the exact spot once it is in range, or the only spot when the host lists no rooms);
// or "square:N:Tile" (the middle of the area's one NxN block of that tile, LoneSquare below).
struct CompiledPattern {
    std::string normalized;
    std::string tileSuffix;
    bool        hasWildcard = false;
    bool        entityOnly = false;               // never a tile; may be a sleeping (far) entity
    std::vector<CompiledPattern> alternatives;    // entity: paths
    std::string minimapIcon;                      // minimap: name, lower case
    std::vector<std::string> rooms;               // room: names (PluginSDK::AreaRoom::Matches)
    int         square = 0;                       // square: side in tiles, 0 for any other form
};

struct CompiledCandidate {
    std::string normalized;
    std::string tileSuffix;
};

inline bool StartsWithLower(std::string_view text, std::string_view lowerPrefix) {
    if (text.size() < lowerPrefix.size()) return false;
    for (size_t i = 0; i < lowerPrefix.size(); ++i)
        if (PathLowerAscii(text[i]) != lowerPrefix[i]) return false;
    return true;
}

inline CompiledPattern CompilePattern(std::string_view path) {
    CompiledPattern p;
    if (StartsWithLower(path, "entity:")) {
        p.entityOnly = true;
        for (std::string_view rest = path.substr(7); !rest.empty();) {
            const size_t bar = rest.find('|');
            if (const auto part = rest.substr(0, bar); !part.empty()) p.alternatives.push_back(CompilePattern(part));
            rest = bar == std::string_view::npos ? std::string_view{} : rest.substr(bar + 1);
        }
        return p;
    }
    if (StartsWithLower(path, "room:")) {
        p.entityOnly = true;
        for (std::string_view rest = path.substr(5); !rest.empty();) {
            const size_t bar = rest.find('|');
            if (const auto part = rest.substr(0, bar); StartsWithLower(part, "minimap:")) p.minimapIcon = NormalizePathLower(part.substr(8));
            else if (!part.empty()) p.rooms.emplace_back(part);
            rest = bar == std::string_view::npos ? std::string_view{} : rest.substr(bar + 1);
        }
        return p;
    }
    if (StartsWithLower(path, "minimap:")) {
        p.entityOnly = true;
        p.minimapIcon = NormalizePathLower(path.substr(8));
        return p;
    }
    if (StartsWithLower(path, "square:")) {
        const std::string_view rest = path.substr(7);
        size_t digits = 0;
        for (; digits < rest.size() && digits < 2 && rest[digits] >= '0' && rest[digits] <= '9'; ++digits)
            p.square = p.square * 10 + (rest[digits] - '0');
        // Not "N:Tile": the whole text stays a tile path, which matches nothing.
        if (p.square > 0 && digits < rest.size() && rest[digits] == ':') path = rest.substr(digits + 1);
        else p.square = 0;
    }
    p.tileSuffix = ExtractTileSuffix(path);
    p.normalized = CanonicalTerrainPath(path);
    p.hasWildcard = p.normalized.find('*') != std::string::npos;
    return p;
}

inline CompiledCandidate CompileCandidate(std::string_view path) {
    CompiledCandidate c;
    c.tileSuffix = ExtractTileSuffix(path);
    c.normalized = CanonicalTerrainPath(path);
    return c;
}

inline CompiledCandidate CompileCandidate(std::wstring_view path) {
    return CompileCandidate(NarrowPath(path));
}

inline bool MatchPattern(const CompiledPattern& pattern, const CompiledCandidate& candidate) {
    if (!pattern.alternatives.empty()) {
        // Entity paths may carry a variant suffix ("...Chest@45").
        CompiledCandidate base = candidate;
        if (const size_t at = base.normalized.find('@'); at != std::string::npos) base.normalized.resize(at);
        for (const auto& alt : pattern.alternatives)
            if (MatchPattern(alt, base)) return true;
        return false;
    }
    if (pattern.normalized.empty()) return false;
    if (!TileSuffixMatches(pattern.tileSuffix, candidate.tileSuffix)) return false;
    const std::string_view cand = candidate.normalized;
    if (!pattern.hasWildcard) {
        return cand == pattern.normalized;
    }
    const auto& pat = pattern.normalized;
    const size_t onlyStar = pat.find('*');
    // Trailing * only: match entity paths like .../AldurRuneEncounterController
    if (onlyStar != std::string::npos && onlyStar == pat.size() - 1
        && pat.find('*', onlyStar + 1) == std::string::npos) {
        const std::string_view prefix = std::string_view(pat).substr(0, onlyStar);
        if (prefix.empty()) return true;
        if (cand.size() >= prefix.size()
            && cand.compare(cand.size() - prefix.size(), prefix.size(), prefix) == 0)
            return true;
        return cand.size() >= prefix.size()
               && cand.compare(0, prefix.size(), prefix) == 0;
    }
    // On a mismatch, let the last '*' swallow one more character and retry.
    size_t pi = 0, ci = 0, starPi = std::string::npos, starCi = 0;
    while (ci < cand.size()) {
        if (pi < pat.size() && pat[pi] == '*') {
            starPi = pi++;
            starCi = ci;
        } else if (pi < pat.size() && pat[pi] == cand[ci]) {
            ++pi;
            ++ci;
        } else if (starPi != std::string::npos) {
            pi = starPi + 1;
            ci = ++starCi;
        } else {
            return false;
        }
    }
    while (pi < pat.size() && pat[pi] == '*') ++pi;
    return pi == pat.size();
}

// The middle of the only complete `side` x `side` block of tiles in `points` (a grid position on each tile)
// with none of them along its sides: GameHelper2's way to find the boss arena of maps that leave its
// ground to one blank tile (Plugins/Radar, commits 000c88e and fbbe514). None when there are several.
inline std::optional<std::pair<float, float>> LoneSquare(const std::vector<std::pair<float, float>>& points, int side) {
    constexpr float kTile = 23.f;  // grid units along a terrain tile
    if (side <= 0) return std::nullopt;
    std::set<std::pair<int, int>> cells;
    for (const auto& [x, y] : points)
        cells.emplace(static_cast<int>(std::floor(x / kTile)), static_cast<int>(std::floor(y / kTile)));
    const auto has = [&](int x, int y) { return cells.count({x, y}) != 0; };
    std::optional<std::pair<float, float>> found;
    for (const auto& [cx, cy] : cells) {
        bool lone = true;
        for (int a = 0; lone && a < side; ++a) {
            for (int b = 0; lone && b < side; ++b) lone = has(cx + a, cy + b);
            lone = lone && !has(cx - 1, cy + a) && !has(cx + side, cy + a) && !has(cx + a, cy - 1) && !has(cx + a, cy + side);
        }
        if (!lone) continue;
        if (found) return std::nullopt;
        found.emplace((cx + side / 2.f) * kTile, (cy + side / 2.f) * kTile);
    }
    return found;
}

// Whether a minimap: pattern names this icon (MinimapIcons.dat Id, any case).
inline bool MatchMinimapIcon(const CompiledPattern& pattern, std::string_view icon) {
    if (pattern.minimapIcon.empty() || icon.size() < pattern.minimapIcon.size()) return false;
    if (!StartsWithLower(icon, pattern.minimapIcon)) return false;
    const auto rest = NormalizePathLower(icon.substr(pattern.minimapIcon.size()));
    return rest.empty() || rest == "active" || rest == "inactive";
}

inline bool MatchPattern(const CompiledPattern& pattern, std::string_view candidateRaw) {
    return MatchPattern(pattern, CompileCandidate(candidateRaw));
}

struct PatternMatcherSet {
    std::vector<CompiledPattern> patterns;
    void Add(std::string_view path) { patterns.push_back(CompilePattern(path)); }
    bool MatchesAny(std::string_view candidate) const {
        if (patterns.empty()) return false;
        const auto compiled = CompileCandidate(candidate);  // once, not once per pattern
        for (const auto& p : patterns)
            if (MatchPattern(p, compiled)) return true;
        return false;
    }
};

} // namespace RadarData
