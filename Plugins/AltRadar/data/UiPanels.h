#pragma once

// Finding the game panels the radar hides under (atlas, passive tree, store...) in a way a game
// patch does not break. The game's UI is a tree; the old detector named each panel by its child
// positions ("root/1/24"), which shift as soon as a patch adds an element. Here a panel is found:
//   1. by its control name, learned the first time its old position matched, or typed in by the
//      player (General > Diagnostics > Game panels). Names come from the game's UI layouts and
//      survive most patches.
//   2. by its position, checked against what the panel is (element type and child count). When
//      the position no longer holds the panel, the nearby positions are tried (DriftSearch): a patch
//      that adds or removes a sibling moves it by a few places.
// And never by an always-on layer (the HUD, the world view): a panel that turns out to be one is
// refused, so a moved position cannot hide the radar everywhere.
// No SDK here: the detector (ui/UiBlockerDetector.h) feeds it the tree; tests feed it a fake one.

#include "FileIo.h"

#include "../third_party/json.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace RadarData {

// What a UI element is, as far as telling panels apart goes.
struct UiNodeInfo {
    bool valid = false;
    uint16_t elementType = 0;
    int childCount = 0;
    std::string name;  // control name, often empty
};

// What a panel looks like: element type (0: any) and child count (-1: any). A rule with neither
// cannot be checked, so it is never moved by DriftSearch.
struct UiPanelSignature {
    uint16_t elementType = 0;
    int childCount = -1;
    bool Checkable() const { return elementType != 0 || childCount >= 0; }
    bool Matches(const UiNodeInfo& n) const {
        return n.valid && (elementType == 0 || n.elementType == elementType) && (childCount < 0 || n.childCount == childCount);
    }
};

// Full-screen layers that are always there (from a capture in game, 0.5.5): never a panel.
inline bool IsAlwaysOnLayer(std::string_view name) {
    for (const std::string_view layer : {"HUD", "WorldScreen", "vignette", "fade_to_black", "notification_display"})
        if (name == layer) return true;
    return false;
}

// Child positions of a path such as "root/1/24/0" (the leading "root" left out); empty if malformed.
inline std::vector<int> ParseUiPath(std::string_view path) {
    std::vector<int> out;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t slash = path.find('/', start);
        const std::string_view token = path.substr(start, slash == std::string_view::npos ? std::string_view::npos : slash - start);
        if (!token.empty() && token != "root") {
            int value = 0;
            for (const char c : token) {
                if (c < '0' || c > '9') return {};
                value = value * 10 + (c - '0');
            }
            out.push_back(value);
        }
        if (slash == std::string_view::npos) break;
        start = slash + 1;
    }
    return out;
}

using UiChildren = std::function<std::vector<uintptr_t>(uintptr_t)>;
using UiInfo = std::function<UiNodeInfo(uintptr_t)>;

// The element at `indices` below `root`, 0 if the path leaves the tree.
inline uintptr_t WalkUiPath(uintptr_t root, const std::vector<int>& indices, const UiChildren& children) {
    uintptr_t at = root;
    for (const int i : indices) {
        if (!at) return 0;
        const auto kids = children(at);
        if (i < 0 || static_cast<size_t>(i) >= kids.size()) return 0;
        at = kids[static_cast<size_t>(i)];
    }
    return at;
}

struct UiPathHit {
    uintptr_t node = 0;
    int shift = 0;  // places the panel moved at `level` (0: where the path says)
};

// The panel at `indices`, or, when that element does not match `sig`, the nearest one that does
// with the position at `level` moved by up to `maxShift` (closest first, ties to the lower one).
// Without a checkable signature only the path itself counts.
inline UiPathHit DriftSearch(uintptr_t root, std::vector<int> indices, const UiPanelSignature& sig, size_t level,
                             int maxShift, const UiChildren& children, const UiInfo& info) {
    const uintptr_t direct = WalkUiPath(root, indices, children);
    if (!sig.Checkable()) return {direct, 0};
    if (direct && sig.Matches(info(direct))) return {direct, 0};
    if (level >= indices.size()) return {};
    const int base = indices[level];
    for (int d = 1; d <= maxShift; ++d)
        for (const int shift : {-d, d}) {
            if (base + shift < 0) continue;
            indices[level] = base + shift;
            const uintptr_t node = WalkUiPath(root, indices, children);
            if (node && sig.Matches(info(node))) return {node, shift};
        }
    return {};
}

// Names learned for each rule (config/ui_panels.json), so a panel is found by name after a patch
// moved it.
struct LearnedPanels {
    std::map<std::string, std::string> byRule;

    // Keeps `name` for `rule` when it is one worth keeping; true when that changed anything.
    bool Learn(const std::string& rule, const std::string& name) {
        if (name.empty() || IsAlwaysOnLayer(name)) return false;
        auto& slot = byRule[rule];
        if (slot == name) return false;
        slot = name;
        return true;
    }
    std::string NameFor(const std::string& rule) const {
        const auto it = byRule.find(rule);
        return it == byRule.end() ? std::string{} : it->second;
    }

    static std::filesystem::path PathFor(const std::filesystem::path& pluginDir) {
        return pluginDir / "config" / "ui_panels.json";
    }
    void Load(const std::filesystem::path& pluginDir) {
        byRule.clear();
        std::ifstream in(PathFor(pluginDir), std::ios::binary);
        if (!in) return;
        const auto j = nlohmann::json::parse(in, nullptr, false);
        if (!j.is_object() || !j.contains("Learned") || !j["Learned"].is_object()) return;
        for (const auto& [rule, name] : j["Learned"].items())
            if (name.is_string()) Learn(rule, name.get<std::string>());
    }
    bool Save(const std::filesystem::path& pluginDir) const {
        nlohmann::json j;
        j["Learned"] = byRule;
        std::error_code ec;
        std::filesystem::create_directories(PathFor(pluginDir).parent_path(), ec);
        return WriteFileAtomic(PathFor(pluginDir), j.dump(2));
    }
};

// "a, b,c" -> {"a", "b", "c"}
inline std::vector<std::string> SplitPanelNames(std::string_view list) {
    std::vector<std::string> out;
    while (!list.empty()) {
        const size_t comma = list.find(',');
        std::string name(list.substr(0, comma));
        list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
        name.erase(0, name.find_first_not_of(' '));
        name.erase(name.find_last_not_of(' ') + 1);
        if (!name.empty()) out.push_back(std::move(name));
    }
    return out;
}

} // namespace RadarData
