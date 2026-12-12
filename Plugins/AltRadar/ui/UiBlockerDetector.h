#pragma once

// Tells the overlay when a game panel (atlas, passive tree, stash...) covers the maps or the ground,
// so the radar hides under it. Finds panels by name or checked position (data/UiPanels.h) and
// learns their names into config/ui_panels.json.

#include "data/UiPanels.h"
#include "render/MapProjection.h"
#include "plugin_sdk/PluginSDK.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace RadarUi {

struct UiBlockerDetector {
    struct NodeStatus {
        std::string path;
        uintptr_t   address = 0;
        uintptr_t   parentAddress = 0;
        float       rectX = 0.f;
        float       rectY = 0.f;
        float       rectW = 0.f;
        float       rectH = 0.f;
        int         childCount = 0;
        uint32_t    flags = 0;
        uint16_t    elementType = 0;
        bool        exists = false;
        bool        valid = false;
        bool        localVisible = false;
        bool        uiVisible = false;
        bool        hasRect = false;
    };

    struct MatchState {
        bool        blocked = false;
        std::string ruleName;
        std::string reason;
        float       rectX = 0.f;
        float       rectY = 0.f;
        float       rectW = 0.f;
        float       rectH = 0.f;
        bool        hasRect = false;
        float       overlapX = 0.f;
        float       overlapY = 0.f;
        float       overlapW = 0.f;
        float       overlapH = 0.f;
        float       overlapArea = 0.f;
        bool        hasOverlap = false;
    };

    struct RuleDebugState {
        std::string rootName;
        std::string ruleName;
        std::string path;
        std::string blockerType;
        std::string expectedShapeGate;
        std::string rejectedReason;
        std::string label;  // the panel, in words
        std::string how;  // how the panel was found: by name, at its place, moved, or not found
        NodeStatus  node;
        bool        enabled = false;
        bool        matched = false;
        float       overlapX = 0.f;
        float       overlapY = 0.f;
        float       overlapW = 0.f;
        float       overlapH = 0.f;
        float       overlapArea = 0.f;
        bool        hasOverlap = false;
    };

    bool        active = false;
    bool        enabled = true;
    MatchState  match{};
    std::vector<RuleDebugState> builtInRuleStates;
    std::vector<RuleDebugState> matchedRuleStates;
    RadarData::LearnedPanels learned;
    std::filesystem::path storeDir;
    bool learnedLoaded = false;
    std::vector<std::string> extraNames;
    std::string extraNamesSource;  // lets the per-frame SetExtraNames re-split only when the setting changes

    // Panels the radar always steps aside for, by control name: the world map with the quest list
    // (map_control, found in game) covers the minimap without being one of the built-in places.
    static constexpr const char* kAlwaysHideUnder[] = {"map_control"};

    void SetExtraNames(const std::string& csv) {
        if (csv == extraNamesSource && !extraNames.empty()) return;
        extraNamesSource = csv;
        extraNames = RadarData::SplitPanelNames(csv);
        for (const char* name : kAlwaysHideUnder)
            if (std::find(extraNames.begin(), extraNames.end(), name) == extraNames.end()) extraNames.emplace_back(name);
    }
    std::chrono::steady_clock::time_point lastScanTime = std::chrono::steady_clock::time_point{};
    uint64_t    lastAreaCounter = 0;

    static constexpr int kScanIntervalMs = 300;
    static constexpr int kNameSearchDepth = 12;  // the waypoint map's pin layer is 6 levels down
    static constexpr int kMaxDrift = 4;         // places a patch may move a panel among its siblings

    static bool LooksHeapLike(uintptr_t address) {
        return address >= 0x10000ull && address <= 0x00007FFFFFFFFFFFull;
    }

    static uintptr_t WalkUpToRoot(PluginSDK::Context* ctx, uintptr_t start) {
        if (!ctx || !LooksHeapLike(start)) return 0;
        uintptr_t current = start;
        uintptr_t lastValid = start;
        for (int i = 0; i < 32; ++i) {
            const PluginSDK::UiElement element = ctx->Ui.Read(current);
            if (!element.Valid) break;
            lastValid = current;
            if (!LooksHeapLike(element.ParentAddress) || element.ParentAddress == current
                || element.ParentAddress == 0)
                break;
            current = element.ParentAddress;
        }
        return lastValid;
    }

    // What the element at `address` is and where it is on screen; `label` names how it was found.
    static NodeStatus StatusAt(PluginSDK::Context* ctx, uintptr_t address, std::string label) {
        NodeStatus out;
        out.path = std::move(label);
        if (!ctx || address == 0) return out;
        out.exists = true;
        out.address = address;
        const PluginSDK::UiElement element = ctx->Ui.Read(address);
        out.parentAddress = element.ParentAddress;
        out.valid = element.Valid;
        if (!element.Valid) return out;
        out.localVisible = element.IsVisible;
        out.uiVisible = ctx->Ui.IsVisible(address);
        out.flags = element.Flags;
        out.elementType = element.ElementType;
        out.childCount = element.ChildCount;
        float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
        if (ctx->Ui.ComputeScreenRect(address, x, y, w, h)) {
            out.hasRect = true;
            out.rectX = x;
            out.rectY = y;
            out.rectW = w;
            out.rectH = h;
        }
        return out;
    }

    static RadarData::UiChildren Children(PluginSDK::Context* ctx) {
        return [ctx](uintptr_t a) { return ctx->Ui.GetChildren(a); };
    }
    static RadarData::UiInfo Info(PluginSDK::Context* ctx) {
        return [ctx](uintptr_t a) {
            const PluginSDK::UiElement e = ctx->Ui.Read(a);
            RadarData::UiNodeInfo n;
            n.valid = e.Valid;
            n.elementType = e.ElementType;
            n.childCount = e.ChildCount;
            return n;
        };
    }

    void ForceRefresh(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap) {
        match = {};
        active = false;
        builtInRuleStates.clear();
        matchedRuleStates.clear();
        lastAreaCounter = snap.AreaChangeCounter;
        lastScanTime = std::chrono::steady_clock::now();
        if (!ctx || !enabled) return;
        if (!learnedLoaded && !storeDir.empty()) {
            learned.Load(storeDir);
            learnedLoaded = true;
        }

        const uintptr_t topUiRoot = WalkUpToRoot(ctx, ctx->Ui.GetUiRoot());

        bool learnedChanged = false;
        for (const RuleDef& rule : BuiltInRules()) {
            bool byName = false;
            std::string how = "no game UI";
            const NodeStatus node = topUiRoot ? FindPanel(ctx, topUiRoot, rule, how, byName) : NodeStatus{rule.path};
            RuleDebugState state = EvaluateRule(rule, node, ctx, snap, enabled, byName);
            state.how = how;
            state.label = rule.label;
            if (state.matched) {
                const std::string name = ctx->Ui.GetControlName(node.address);
                if (RadarData::IsAlwaysOnLayer(name)) {  // a moved place landed on the HUD or the world view
                    state.matched = false;
                    state.rejectedReason = "always-on layer " + name;
                } else if (!byName) {
                    learnedChanged |= learned.Learn(rule.name, name);
                }
            }
            builtInRuleStates.push_back(state);
            if (!state.matched) continue;
            matchedRuleStates.push_back(state);
            if (active) continue;

            match.blocked = true;
            match.ruleName = state.ruleName;
            match.reason = rule.reason;
            match.hasRect = state.node.hasRect;
            match.rectX = state.node.rectX;
            match.rectY = state.node.rectY;
            match.rectW = state.node.rectW;
            match.rectH = state.node.rectH;
            match.hasOverlap = state.hasOverlap;
            match.overlapX = state.overlapX;
            match.overlapY = state.overlapY;
            match.overlapW = state.overlapW;
            match.overlapH = state.overlapH;
            match.overlapArea = state.overlapArea;
            active = true;
        }

        if (learnedChanged && !storeDir.empty()) learned.Save(storeDir);

        if (active) return;
        std::string named;
        if (const uintptr_t hit = FindCoveringPanel(ctx, 0, extraNames, snap, true, &named)) {
            NodeStatus node{named};
            node.hasRect = ctx->Ui.ComputeScreenRect(hit, node.rectX, node.rectY, node.rectW, node.rectH);
            const OverlapInfo overlap = ComputeMapOverlap(ctx, snap, node);
            match.blocked = true;
            match.ruleName = "panel " + named;
            match.reason = "A panel you listed is open";
            match.hasRect = true;
            match.rectX = node.rectX;
            match.rectY = node.rectY;
            match.rectW = node.rectW;
            match.rectH = node.rectH;
            match.hasOverlap = true;
            match.overlapX = overlap.x;
            match.overlapY = overlap.y;
            match.overlapW = overlap.w;
            match.overlapH = overlap.h;
            match.overlapArea = overlap.area;
            active = true;
        }
    }

    // Each visible named element below `root` (0 = the game UI root), depth first, hidden subtrees
    // skipped whole, until visit(address, depth, name) returns false. The panel capture saw the world
    // map this way while the host's FindElements search did not, so every panel check walks the same.
    template <class Visit>
    static void ForEachVisibleNamed(PluginSDK::Context* ctx, uintptr_t root, int maxDepth, Visit&& visit) {
        if (!ctx || !ctx->Ui.HasControlNames()) return;
        struct Node {
            uintptr_t addr;
            int depth;
        };
        std::vector<Node> stack{{root ? root : ctx->Ui.GetGameUiRoot(), 0}};
        for (int budget = 4000; !stack.empty() && budget > 0; --budget) {  // elements read at most
            const Node n = stack.back();
            stack.pop_back();
            if (!n.addr || !ctx->Ui.IsVisible(n.addr)) continue;
            const std::string name = ctx->Ui.GetControlName(n.addr);
            if (!name.empty() && !visit(n.addr, n.depth, name)) return;
            if (n.depth < maxDepth)
                for (const uintptr_t child : ctx->Ui.GetChildren(n.addr)) stack.push_back({child, n.depth + 1});
        }
    }

    // A visible element whose control name starts with one of `names` and covers 40% or more of the
    // screen (with overMap, also over the minimap or the large map); `matchedName` gets the name that
    // found it. Always-on layers (HUD, world view) never count, so a short name such as "World" cannot
    // match one and hide things for good. 0 when none.
    static uintptr_t FindCoveringPanel(PluginSDK::Context* ctx, uintptr_t root, const std::vector<std::string>& names,
                                       const PluginSDK::Snapshot& snap, bool overMap, std::string* matchedName = nullptr) {
        const float screen = static_cast<float>(snap.ScreenWidth) * static_cast<float>(snap.ScreenHeight);
        if (names.empty() || screen <= 0.f) return 0;
        uintptr_t found = 0;
        ForEachVisibleNamed(ctx, root, kNameSearchDepth, [&](uintptr_t hit, int, const std::string& control) {
            const auto name = std::find_if(names.begin(), names.end(), [&](const std::string& n) {
                return !n.empty() && control.compare(0, n.size(), n) == 0;
            });
            if (name == names.end() || RadarData::IsAlwaysOnLayer(control)) return true;
            NodeStatus node{*name};
            node.hasRect = ctx->Ui.ComputeScreenRect(hit, node.rectX, node.rectY, node.rectW, node.rectH);
            if (!node.hasRect || node.rectW * node.rectH < 0.4f * screen) return true;
            if (overMap && !ComputeMapOverlap(ctx, snap, node).hasOverlap) return true;
            if (matchedName) *matchedName = *name;
            found = hit;
            return false;
        });
        return found;
    }

    bool ShouldBlock(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap) {
        if (!enabled) {
            active = false;
            match = {};
            return false;
        }
        const auto now = std::chrono::steady_clock::now();
        const bool shouldScan = lastScanTime.time_since_epoch().count() == 0
                                || snap.AreaChangeCounter != lastAreaCounter
                                || now - lastScanTime >= std::chrono::milliseconds(kScanIntervalMs);
        if (shouldScan) ForceRefresh(ctx, snap);
        return active;
    }

    int EvaluatedRuleCount() const {
        return static_cast<int>(builtInRuleStates.size());
    }

    int MatchedRuleCount() const {
        return static_cast<int>(matchedRuleStates.size());
    }

    std::string RejectedRulesSummary() const {
        std::ostringstream out;
        bool first = true;
        for (const auto& state : builtInRuleStates) {
            if (state.matched) continue;
            if (!first) out << "; ";
            out << state.ruleName << '=' << state.rejectedReason;
            first = false;
        }
        if (first) return {};
        return out.str();
    }

private:
    enum class Shape {
        Any,
        Fullscreen,
        LeftPanel,
        CenteredPanel,
    };

    struct RuleDef {
        const char* name;
        const char* rootName;
        const char* path;
        const char* reason;
        const char* blockerType;
        bool        builtInEnabled;
        uint16_t    elementType;
        int         childCount;
        Shape       shape;
        bool        isAtlasCompatibility;
        const char* label;
    };

    struct OverlapInfo {
        bool  hasOverlap = false;
        float x = 0.f;
        float y = 0.f;
        float w = 0.f;
        float h = 0.f;
        float area = 0.f;
    };

    static const std::array<RuleDef, 7>& BuiltInRules() {
        static const std::array<RuleDef, 7> rules{{
            {"TopUiRootAtlasBlocker", "TopUiRoot", "root/1/22", "Atlas UI visible", "AtlasCompatibility", true, 0, -1, Shape::Any, true, "Atlas"},
            {"TopUiRootPassiveTreeFullscreen", "TopUiRoot", "root/1/24", "Passive tree fullscreen UI visible", "FullscreenPanel", true, 0x5921, 8, Shape::Fullscreen, false, "Passive tree"},
            {"TopUiRootAtlasSkillsTreeFullscreen", "TopUiRoot", "root/1/25", "Atlas skills tree fullscreen UI visible", "FullscreenPanel", true, 0x5921, 9, Shape::Fullscreen, false, "Atlas skill tree"},
            {"TopUiRootMtxStoreFullscreen", "TopUiRoot", "root/1/29", "MTX store fullscreen UI visible", "FullscreenPanel", true, 0x0, 10, Shape::Fullscreen, false, "Store"},
            {"TopUiRootMarketPanel", "TopUiRoot", "root/1/98/1", "Market fullscreen child visible", "FullscreenPanel", true, 0x0, 1, Shape::Fullscreen, false, "Market"},
            {"TopUiRootCenteredPanel", "TopUiRoot", "root/1/76", "Large centered UI panel visible", "CenteredPanel", true, 0x0, -1, Shape::CenteredPanel, false, "Large panel in the middle"},
            {"TopUiRootLeftSidePanel", "TopUiRoot", "root/1/38", "Large left-side UI panel visible", "LeftPanel", false, 0x0, -1, Shape::LeftPanel, false, "Left side panel (off)"},
        }};
        return rules;
    }

    static const char* ShapeName(Shape shape) {
        switch (shape) {
            case Shape::Fullscreen: return "Fullscreen";
            case Shape::LeftPanel: return "LeftPanel";
            case Shape::CenteredPanel: return "CenteredPanel";
            case Shape::Any:
            default: return "Any";
        }
    }

    static bool IntersectRects(float ax, float ay, float aw, float ah,
                               float bx, float by, float bw, float bh,
                               OverlapInfo& out) {
        const float left = (ax > bx) ? ax : bx;
        const float top = (ay > by) ? ay : by;
        const float right = ((ax + aw) < (bx + bw)) ? (ax + aw) : (bx + bw);
        const float bottom = ((ay + ah) < (by + bh)) ? (ay + ah) : (by + bh);
        if (right <= left || bottom <= top) return false;
        out.hasOverlap = true;
        out.x = left;
        out.y = top;
        out.w = right - left;
        out.h = bottom - top;
        out.area = out.w * out.h;
        return true;
    }

    static OverlapInfo ComputeMapOverlap(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap,
                                         const NodeStatus& node) {
        OverlapInfo best;
        if (!node.hasRect) return best;

        if (snap.LargeMap.IsVisible && snap.LargeMap.SizeX > 0.f && snap.LargeMap.SizeY > 0.f) {
            const float halfW = snap.LargeMap.SizeX * 0.5f;
            const float halfH = snap.LargeMap.SizeY * 0.5f;
            OverlapInfo overlap;
            if (IntersectRects(node.rectX, node.rectY, node.rectW, node.rectH,
                               snap.LargeMap.CenterX - halfW, snap.LargeMap.CenterY - halfH,
                               snap.LargeMap.SizeX, snap.LargeMap.SizeY, overlap)
                && overlap.area > best.area) {
                best = overlap;
            }
        }

        if (snap.MiniMap.IsVisible && snap.MiniMap.SizeX > 0.f && snap.MiniMap.SizeY > 0.f) {
            float minimapCx = snap.MiniMap.CenterX;
            float minimapCy = snap.MiniMap.CenterY;
            RadarRender::GetMinimapClipOrigin(ctx, snap.MiniMap, minimapCx, minimapCy);
            const float halfW = snap.MiniMap.SizeX * 0.5f;
            const float halfH = snap.MiniMap.SizeY * 0.5f;
            OverlapInfo overlap;
            if (IntersectRects(node.rectX, node.rectY, node.rectW, node.rectH,
                               minimapCx - halfW, minimapCy - halfH,
                               snap.MiniMap.SizeX, snap.MiniMap.SizeY, overlap)
                && overlap.area > best.area) {
                best = overlap;
            }
        }

        return best;
    }

    static bool CoversFullscreen(const NodeStatus& node, const PluginSDK::Snapshot& snap) {
        const float screenW = snap.ScreenWidth > 0 ? static_cast<float>(snap.ScreenWidth) : 0.f;
        const float screenH = snap.ScreenHeight > 0 ? static_cast<float>(snap.ScreenHeight) : 0.f;
        if (screenW <= 0.f || screenH <= 0.f) return false;
        return node.rectX <= screenW * 0.02f && node.rectY <= screenH * 0.02f
               && node.rectW >= screenW * 0.90f && node.rectH >= screenH * 0.90f;
    }

    static bool CoversLeftPanel(const NodeStatus& node, const PluginSDK::Snapshot& snap) {
        const float screenW = snap.ScreenWidth > 0 ? static_cast<float>(snap.ScreenWidth) : 0.f;
        const float screenH = snap.ScreenHeight > 0 ? static_cast<float>(snap.ScreenHeight) : 0.f;
        if (screenW <= 0.f || screenH <= 0.f) return false;
        return node.rectX <= screenW * 0.02f && node.rectY <= screenH * 0.02f
               && node.rectH >= screenH * 0.90f && node.rectW >= screenW * 0.18f;
    }

    static bool CoversCenteredPanel(const NodeStatus& node, const PluginSDK::Snapshot& snap) {
        const float screenW = snap.ScreenWidth > 0 ? static_cast<float>(snap.ScreenWidth) : 0.f;
        const float screenH = snap.ScreenHeight > 0 ? static_cast<float>(snap.ScreenHeight) : 0.f;
        if (screenW <= 0.f || screenH <= 0.f) return false;
        const float centerX = node.rectX + node.rectW * 0.5f;
        const float centerY = node.rectY + node.rectH * 0.5f;
        return node.rectW >= screenW * 0.25f && node.rectH >= screenH * 0.50f
               && std::fabs(centerX - screenW * 0.5f) <= screenW * 0.15f
               && std::fabs(centerY - screenH * 0.5f) <= screenH * 0.20f;
    }

    // byName: found by its learned control name, so its element type and child count (which a
    // patch may change) are not checked; it must still be visible, over the map and the right shape.
    static RuleDebugState EvaluateRule(const RuleDef& rule, const NodeStatus& node,
                                       PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap,
                                       bool detectorEnabled, bool byName) {
        RuleDebugState out;
        out.rootName = rule.rootName;
        out.ruleName = rule.name;
        out.path = rule.path;
        out.blockerType = rule.blockerType;
        out.expectedShapeGate = ShapeName(rule.shape);
        out.enabled = detectorEnabled && rule.builtInEnabled;
        out.node = node;

        const OverlapInfo overlap = ComputeMapOverlap(ctx, snap, node);
        out.hasOverlap = overlap.hasOverlap;
        out.overlapX = overlap.x;
        out.overlapY = overlap.y;
        out.overlapW = overlap.w;
        out.overlapH = overlap.h;
        out.overlapArea = overlap.area;

        if (!detectorEnabled) {
            out.rejectedReason = "detector disabled";
            return out;
        }
        if (!rule.builtInEnabled) {
            out.rejectedReason = "rule disabled";
            return out;
        }
        if (!node.exists) {
            out.rejectedReason = "node missing";
            return out;
        }
        if (!node.valid) {
            out.rejectedReason = "node invalid";
            return out;
        }
        if (!node.localVisible) {
            out.rejectedReason = "LocalVisible=no";
            return out;
        }
        if (!node.uiVisible) {
            out.rejectedReason = "UiIsVisible=no";
            return out;
        }
        if (!node.hasRect) {
            out.rejectedReason = "HasRect=no";
            return out;
        }
        if (!byName && rule.childCount >= 0 && node.childCount != rule.childCount) {
            out.rejectedReason = "child count mismatch";
            return out;
        }
        if (!byName && !rule.isAtlasCompatibility && node.elementType != rule.elementType) {
            out.rejectedReason = "ElementType mismatch";
            return out;
        }
        if (!overlap.hasOverlap) {
            out.rejectedReason = "no map overlap";
            return out;
        }

        switch (rule.shape) {
            case Shape::Fullscreen:
                if (!CoversFullscreen(node, snap)) {
                    out.rejectedReason = "fullscreen gate failed";
                    return out;
                }
                break;
            case Shape::LeftPanel:
                if (!CoversLeftPanel(node, snap)) {
                    out.rejectedReason = "left-panel gate failed";
                    return out;
                }
                break;
            case Shape::CenteredPanel:
                if (!CoversCenteredPanel(node, snap)) {
                    out.rejectedReason = "centered-panel gate failed";
                    return out;
                }
                break;
            case Shape::Any:
            default:
                break;
        }

        out.matched = true;
        out.rejectedReason = "matched";
        return out;
    }

    // A rule's panel: by the name learned for it, else at its place in the tree or moved a few
    // places by a patch (data/UiPanels.h). `how` says which.
    NodeStatus FindPanel(PluginSDK::Context* ctx, uintptr_t root, const RuleDef& rule, std::string& how, bool& byName) const {
        byName = false;
        const std::string name = learned.NameFor(rule.name);
        if (!name.empty() && ctx->Ui.HasFindElements()) {
            const auto hits = ctx->Ui.FindElements(root, name, PluginSDK::UiMatchKind::ControlName, kNameSearchDepth, true, 1);
            if (!hits.empty()) {
                how = "by name " + name;
                byName = true;
                return StatusAt(ctx, hits.front(), rule.path);
            }
        }
        const RadarData::UiPanelSignature sig{rule.elementType, rule.childCount};
        const auto hit = RadarData::DriftSearch(root, RadarData::ParseUiPath(rule.path), sig, 1, kMaxDrift, Children(ctx), Info(ctx));
        if (!hit.node) {
            how = "not found";
            return NodeStatus{rule.path};
        }
        how = hit.shift == 0 ? "at its place" : "moved " + std::to_string(hit.shift) + " (game patch?)";
        return StatusAt(ctx, hit.node, rule.path);
    }
};

} // namespace RadarUi
