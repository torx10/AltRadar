#pragma once

// The radar itself: each frame it reads the snapshot, updates the per-area caches and draws terrain,
// landmarks, entity markers, Runeshape weights, paths and the campaign guide on the maps and ground.
// Owns the settings, rules and landmark data in memory; Radar.cpp drives it.

#include "MapProjection.h"
#include "DropMarkers.h"
#include "ExpeditionOverlay.h"
#include "HeadingLines.h"
#include "IncursionOverlay.h"
#include "MapContentOverlay.h"
#include "PathOverlay.h"
#include "SnipeBar.h"
#include "data/QuestLog.h"
#include "data/AzmeriSpirits.h"
#include "data/FarEntityScan.h"
#include "data/CampaignErrands.h"
#include "data/CampaignGuide.h"
#include "data/CampaignRewards.h"
#include "data/ExitDestination.h"
#include "TerrainTexture.h"
#include "perf/AreaCache.h"
#include "perf/PerfTiming.h"
#include "data/RadarConfig.h"
#include "data/RadarLog.h"
#include "data/TargetDatabase.h"
#include "data/IconTables.h"
#include "ui/UiBlockerDetector.h"
#include "plugin_sdk/PluginSDK.h"
#include "third_party/stb_image.h"  // declarations; Radar.cpp compiles the implementation

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <imgui.h>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace RadarRender {

struct TerrainGridExtents {
    float gxMin = -0.25f;
    float gyMin = -0.25f;
    float gxSpan = 0.f;
    float gySpan = 0.f;
};

struct TerrainAnchorDelta {
    ImVec2 delta{};
    bool   valid = false;
};

struct TerrainTextureDrawStats {
    bool  submitted = false;
    const char* skippedReason = nullptr;
    float tintAlpha = 0.0f;
    bool  rectValid = false;
    float minX = 0.0f;
    float minY = 0.0f;
    float maxX = 0.0f;
    float maxY = 0.0f;
};

class RuneIconCache {
public:
    struct Entry {
        ID3D11ShaderResourceView* srv = nullptr;
        int width = 0;
        int height = 0;
        bool missing = false;
    };

    ~RuneIconCache() { Release(); }

    void SetPluginDir(std::filesystem::path pluginDir) {
        if (pluginDir == pluginDir_) return;
        pluginDir_ = std::move(pluginDir);
        directoryScanned_ = false;
        fileMap_.clear();
        ReleaseEntries();
    }

    void Release() {
        ReleaseEntries();
        fileMap_.clear();
        directoryScanned_ = false;
        pluginDir_.clear();
        device_ = nullptr;
    }

    const Entry* FindOrLoad(void* d3dDevice, std::string_view runeName) {
        if (runeName.empty()) return nullptr;
        if (device_ && d3dDevice && device_ != d3dDevice) ReleaseEntries();
        if (d3dDevice) device_ = d3dDevice;
        const std::string key = NormalizeName(runeName);
        if (key.empty()) return nullptr;
        auto it = entries_.find(key);
        if (it != entries_.end()) return it->second.missing ? nullptr : &it->second;

        Entry entry;
        if (!LoadEntry(d3dDevice, runeName, entry)) entry.missing = true;
        auto result = entries_.emplace(key, std::move(entry));
        return result.first->second.missing ? nullptr : &result.first->second;
    }

private:
    std::filesystem::path pluginDir_;
    void* device_ = nullptr;
    bool directoryScanned_ = false;
    std::unordered_map<std::string, std::filesystem::path> fileMap_;
    std::unordered_map<std::string, Entry> entries_;

    static std::string NormalizeName(std::string_view value) {
        std::string out;
        out.reserve(value.size());
        for (const unsigned char ch : value) {
            if (std::isalnum(ch) == 0) continue;
            out.push_back(static_cast<char>(std::tolower(ch)));
        }
        return out;
    }

    void ReleaseEntries() {
        for (auto& [_, entry] : entries_) {
            if (entry.srv) entry.srv->Release();
        }
        entries_.clear();
    }

    std::filesystem::path ResolveIconDirectory() const {
        const std::filesystem::path relative = std::filesystem::path("Resources") / "runeshape" / "runes";
        std::error_code ec;
        if (!pluginDir_.empty()) {
            const auto candidate = pluginDir_ / relative;
            if (std::filesystem::exists(candidate, ec)) return candidate;
        }
        ec.clear();
        const auto cwdCandidate = std::filesystem::current_path(ec) / relative;
        if (!ec && std::filesystem::exists(cwdCandidate, ec)) return cwdCandidate;
        return {};
    }

    void EnsureDirectoryIndex() {
        if (directoryScanned_) return;
        directoryScanned_ = true;
        fileMap_.clear();
        std::error_code ec;
        const auto dir = ResolveIconDirectory();
        if (dir.empty() || !std::filesystem::exists(dir, ec)) return;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (ec || !entry.is_regular_file()) continue;
            const auto ext = NormalizeName(entry.path().extension().string());
            if (ext != "png") continue;
            const auto stem = NormalizeName(entry.path().stem().string());
            if (!stem.empty()) fileMap_.emplace(stem, entry.path());
        }
    }

    std::filesystem::path ResolveIconPath(std::string_view runeName) {
        EnsureDirectoryIndex();
        const auto key = NormalizeName(runeName);
        const auto it = fileMap_.find(key);
        if (it == fileMap_.end()) return {};
        return it->second;
    }

    bool LoadEntry(void* d3dDevice, std::string_view runeName, Entry& out) {
        auto* dev = static_cast<ID3D11Device*>(d3dDevice);
        if (!dev) return false;
        if (device_ && device_ != d3dDevice) {
            ReleaseEntries();
        }
        device_ = d3dDevice;

        const auto path = ResolveIconPath(runeName);
        if (path.empty()) return false;
        int width = 0;
        int height = 0;
        int channels = 0;
        stbi_uc* pixels = stbi_load(path.string().c_str(), &width, &height, &channels, 4);
        if (!pixels || width <= 0 || height <= 0) {
            if (pixels) stbi_image_free(pixels);
            return false;
        }

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(width);
        desc.Height = static_cast<UINT>(height);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA sub{};
        sub.pSysMem = pixels;
        sub.SysMemPitch = static_cast<UINT>(width * 4);

        ID3D11Texture2D* tex = nullptr;
        ID3D11ShaderResourceView* srv = nullptr;
        const HRESULT texHr = dev->CreateTexture2D(&desc, &sub, &tex);
        if (SUCCEEDED(texHr) && tex)
            dev->CreateShaderResourceView(tex, nullptr, &srv);
        if (tex) tex->Release();
        stbi_image_free(pixels);
        if (!srv) return false;

        out.srv = srv;
        out.width = width;
        out.height = height;
        out.missing = false;
        return true;
    }
};

inline TerrainGridExtents ResolveTerrainGridExtents(const RadarData::RadarConfig& cfg,
                                                    const TerrainTexture& terrain) {
    (void)cfg;
    TerrainGridExtents extents;
    extents.gxMin = -0.5f;
    extents.gyMin = -0.5f;
    extents.gxSpan = static_cast<float>(terrain.Width());
    extents.gySpan = static_cast<float>(terrain.Height());
    return extents;
}

// Every terrain style draws from the cached texture (dots are rasterised into it).
inline bool UsesTextureTerrain(const RadarData::RadarConfig&) { return true; }

inline bool UsesDotMatrixTerrain(const RadarData::RadarConfig& cfg) {
    return cfg.TerrainStyle == RadarData::TerrainRenderStyle::DotMatrix
           || cfg.TerrainStyle == RadarData::TerrainRenderStyle::TextureAndDotMatrix;
}

inline ImU32 RuneshapeSdkColorToImU32(uint32_t color) {
    if (color == 0) return IM_COL32(38, 230, 217, 255);
    const uint8_t r = static_cast<uint8_t>(color & 0xFFu);
    const uint8_t g = static_cast<uint8_t>((color >> 8) & 0xFFu);
    const uint8_t b = static_cast<uint8_t>((color >> 16) & 0xFFu);
    uint8_t a = static_cast<uint8_t>((color >> 24) & 0xFFu);
    if (a == 0) a = 255;
    return IM_COL32(r, g, b, a);
}

inline ImU32 RuneshapeWeightTextColor(int weight) {
    if (weight > 0) return IM_COL32(90, 230, 120, 255);
    if (weight < 0) return IM_COL32(255, 105, 105, 255);
    return IM_COL32(168, 174, 182, 255);
}

inline std::string FormatRuneshapeWeight(int weight) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%+d", weight);
    if (weight == 0) std::snprintf(buf, sizeof(buf), "%d", weight);
    return std::string(buf);
}

inline void DrawRuneshapeBadgeIcon(ImDrawList* dl, const ImVec2& min, const ImVec2& max,
                                   RuneIconCache* iconCache, void* d3dDevice,
                                   std::string_view runeName, ImU32 accentColor) {
    if (!dl) return;
    dl->AddRectFilled(min, max, IM_COL32(24, 28, 34, 220), 4.f);
    const RuneIconCache::Entry* icon =
        iconCache ? iconCache->FindOrLoad(d3dDevice, runeName) : nullptr;
    if (icon && icon->srv) {
        dl->AddImage(ImTextureRef(reinterpret_cast<void*>(icon->srv)), min, max);
        dl->AddRect(min, max, accentColor, 4.f, 0, 1.0f);
        return;
    }
    dl->AddRect(min, max, accentColor, 4.f, 0, 1.0f);
    dl->AddRectFilled(ImVec2(min.x + 3.f, min.y + 3.f), ImVec2(max.x - 3.f, max.y - 3.f),
                      accentColor, 2.f);
}

inline void DrawRuneshapeWeightBadge(ImDrawList* dl, float x, float y,
                                     const PluginSDK::Runeshape& runeshape,
                                     RuneIconCache* iconCache = nullptr,
                                     void* d3dDevice = nullptr) {
    if (!dl) return;
    const ImU32 accentColor = RuneshapeSdkColorToImU32(runeshape.color);
    const ImU32 weightColor = RuneshapeWeightTextColor(runeshape.comboWeight);
    const std::string weightText = FormatRuneshapeWeight(runeshape.comboWeight);
    const ImVec2 textSize = ImGui::CalcTextSize(weightText.c_str());
    constexpr float kPadX = 6.f;
    constexpr float kPadY = 4.f;
    constexpr float kGap = 6.f;
    constexpr float kMarkerSize = 20.f;
    const float badgeH = std::max(18.f, textSize.y + kPadY * 2.f);
    const float markerY = y + (badgeH - kMarkerSize) * 0.5f;
    const float textX = x + kPadX + kMarkerSize + kGap;
    const float badgeW = kPadX + kMarkerSize + kGap + textSize.x + kPadX;
    const ImVec2 min(x, y);
    const ImVec2 max(x + badgeW, y + badgeH);

    dl->AddRectFilled(min, max, IM_COL32(10, 12, 16, 190), 6.f);
    dl->AddRect(min, max, IM_COL32(0, 0, 0, 120), 6.f, 0, 1.0f);
    DrawRuneshapeBadgeIcon(dl, ImVec2(x + kPadX, markerY),
                           ImVec2(x + kPadX + kMarkerSize, markerY + kMarkerSize),
                           iconCache, d3dDevice, runeshape.anchorName, accentColor);
    dl->AddText(ImVec2(textX, y + (badgeH - textSize.y) * 0.5f), weightColor, weightText.c_str());
}

// "Opulent" or "Power" under a monolith with a reward that carries that rune on to the ones after it.
// The rewards are read again every second or so, not every frame.
inline void DrawCarriedRunes(ImDrawList* dl, PluginSDK::Context* ctx, uint64_t entityId, float x, float y) {
    using Clock = std::chrono::steady_clock;
    struct Known {
        Clock::time_point at{};
        std::string text;
    };
    static std::unordered_map<uint64_t, Known> known;
    const auto now = Clock::now();
    if (known.size() > 200) known.clear();
    Known& k = known[entityId];
    if (k.at == Clock::time_point{} || now - k.at >= std::chrono::seconds(1)) {
        k.at = now;
        RadarExpedition::RuneSet carried = 0;
        for (const auto& w : ctx->Runeshape.Rewards(entityId)) carried |= RadarExpedition::RuneSetOf(w.propagatingRunes);
        k.text = RadarExpedition::CarriedMark(carried);
    }
    if (k.text.empty()) return;
    const ImVec2 size = ImGui::CalcTextSize(k.text.c_str());
    const ImVec2 at = LabelAt(ImVec2(x - size.x * 0.5f, y + 10.f), k.text.c_str());
    dl->AddRectFilled(ImVec2(at.x - 3.f, at.y - 1.f), ImVec2(at.x + size.x + 3.f, at.y + size.y + 1.f), IM_COL32(0, 0, 0, 170), 3.f);
    dl->AddText(at, IM_COL32(120, 220, 255, 255), k.text.c_str());
}

inline void DrawRuneShapeSdkOverlay(ImDrawList* dl, PluginSDK::Context* ctx,
                                    const PluginSDK::Snapshot& snap,
                                    const RadarData::RadarConfig& cfg,
                                    const RadarData::IconTables& icons,
                                    RuneIconCache* iconCache = nullptr,
                                    const MapLayerProjection* largeMapProj = nullptr) {
    if (!dl || !ctx) return;
    std::vector<PluginSDK::Runeshape> runeshapes;
    try {
        runeshapes = ctx->Runeshape.Runeshapes();
    } catch (...) {
        return;
    }
    if (runeshapes.empty()) return;

    const RadarData::DisplayRule* expeditionRule = nullptr;
    for (const auto& rule : icons.displayRules) {
        if (RadarData::IconTables::IsRuneShapeOwnedRule(rule)) {
            expeditionRule = &rule;
            break;
        }
    }

    std::unordered_map<uint32_t, const PluginSDK::Entity*> entitiesById;
    entitiesById.reserve(snap.Entities.size());
    for (const auto& e : snap.Entities) {
        if (e.IsValid) entitiesById.emplace(e.Id, &e);
    }

    for (const auto& runeshape : runeshapes) {
        if (runeshape.entityId == 0 || runeshape.entityId > 0xFFFFFFFFull) continue;
        if (runeshape.completed) continue;
        const auto it = entitiesById.find(static_cast<uint32_t>(runeshape.entityId));
        if (it == entitiesById.end() || !it->second || !it->second->IsValid) continue;
        const auto& e = *it->second;
        const std::string path = RadarData::NarrowPath(e.Path);
        if (!RadarData::ContainsCaseInsensitiveRuleText(path,
                                                        "Expedition2/Expedition2Encounter"))
            continue;

        ProjectedScreen scr;
        if (snap.LargeMap.IsVisible && largeMapProj
            && largeMapProj->mode == RadarData::MapLayerProjectionMode::Unified2D) {
            scr = ProjectGridLargeMapLayer(*largeMapProj, ctx, snap, e.GridPositionX,
                                           e.GridPositionY, e.TerrainHeight,
                                           MapLayerSubject::Entity);
        } else {
            scr = ProjectEntityGridToScreen(ctx, snap, e.GridPositionX, e.GridPositionY,
                                            e.TerrainHeight);
        }
        if (!scr.valid) continue;

        const float drawX = scr.sx + (snap.LargeMap.IsVisible ? kLargeMapMarkerOffsetX : 0.0f);
        if (cfg.RuneShapeMarkCarried) DrawCarriedRunes(dl, ctx, runeshape.entityId, drawX, scr.sy);
        if (cfg.RuneShapeShowWeights) {
            if (runeshape.comboWeight < cfg.RuneShapeMinimumWeight) continue;
            DrawRuneshapeWeightBadge(dl, drawX + 8.f, scr.sy - 20.f, runeshape, iconCache,
                                     ctx ? ctx->D3DDevice : nullptr);
            continue;
        }
        if (!expeditionRule || !expeditionRule->enabled) continue;
        ImU32 glyphColor = expeditionRule->markerColor.ToImU32();
        if (expeditionRule->useRuneshapeColor)
            glyphColor = RuneshapeSdkColorToImU32(runeshape.color);
        const float size = std::clamp(expeditionRule->size, 1.5f, 22.f)
                           * (snap.LargeMap.IsVisible && largeMapProj ? cfg.LargeMapMarkerScale : cfg.MiniMapMarkerScale);
        DrawEntityMarker(dl, expeditionRule->markerShape, drawX, scr.sy, size, glyphColor);
        if (!expeditionRule->label.empty())
            dl->AddText(LabelAt(ImVec2(drawX + size + 4.f, scr.sy - size - 2.f), expeditionRule->label.c_str()),
                        glyphColor, expeditionRule->label.c_str());
    }
}

inline float ClampTerrainGrid(float value, int extent) {
    if (extent <= 0) return 0.f;
    const float maxValue = static_cast<float>(extent - 1);
    return std::clamp(value, 0.f, maxValue);
}

inline float ResolveTerrainProjectionZ(PluginSDK::Context* ctx, int gridWidth, int gridHeight, float gx, float gy) {
    const float sampleX = ClampTerrainGrid(gx, gridWidth);
    const float sampleY = ClampTerrainGrid(gy, gridHeight);
    return TerrainHeightAtGrid(ctx, sampleX, sampleY);
}

inline bool ProjectTerrainWithSdk(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap,
                                  bool useLargeMap, float gx, float gy, float terrainZ,
                                  float& sx, float& sy) {
    if (!ctx) return false;
    if (useLargeMap) return ctx->Render.GridToLargeMap(gx, gy, terrainZ, sx, sy);
    float rawX = 0.f;
    float rawY = 0.f;
    if (!ctx->Render.GridToMiniMap(gx, gy, terrainZ, rawX, rawY)) return false;
    if (MiniMapGridLooksLikeViewport(ctx, snap, rawX, rawY)) return false;
    sx = rawX;
    sy = rawY;
    return true;
}

inline void ApplyTerrainAnchorDelta(const TerrainAnchorDelta* anchor, float& sx, float& sy) {
    if (!anchor || !anchor->valid) return;
    sx += anchor->delta.x;
    sy += anchor->delta.y;
}

inline bool ProjectTerrainGridCorner(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap,
                                     const RadarData::RadarConfig& cfg, bool useLargeMap,
                                     int gridWidth, int gridHeight, float gx, float gy, float& sx,
                                     float& sy, const TerrainAnchorDelta* anchor = nullptr,
                                     const MapLayerProjection* largeMapProj = nullptr) {
    if (!ctx) return false;
    if (useLargeMap && largeMapProj) {
        // The 2D large-map layer ignores height, so skip the per-vertex height lookup (a host call;
        // up to 73x73 vertices every frame).
        const auto projected =
            ProjectGridLargeMapLayer(*largeMapProj, ctx, snap, gx, gy, 0.f, MapLayerSubject::Terrain);
        if (!projected.valid) return false;
        sx = projected.sx;
        sy = projected.sy;
    } else {
        const float terrainZ = ResolveTerrainProjectionZ(ctx, gridWidth, gridHeight, gx, gy);
        if (!ProjectTerrainWithSdk(ctx, snap, useLargeMap, gx, gy, terrainZ, sx, sy)) return false;
    }
    if (!useLargeMap || !largeMapProj
        || largeMapProj->mode == RadarData::MapLayerProjectionMode::NativeSdk)
        ApplyTerrainAnchorDelta(anchor, sx, sy);
    return true;
}

struct ProjectedTerrainVertex {
    ImVec2 pos{};
    bool   valid = false;
};

inline void BuildProjectedTerrainVertexGrid(std::vector<ProjectedTerrainVertex>& out,
                                            PluginSDK::Context* ctx,
                                            const PluginSDK::Snapshot& snap,
                                            const RadarData::RadarConfig& cfg,
                                            int gridWidth, int gridHeight, int cols, int rows,
                                            float gxMin, float gyMin, float gxSpan, float gySpan,
                                            const TerrainAnchorDelta* anchor = nullptr,
                                            const MapLayerProjection* largeMapProj = nullptr) {
    out.clear();
    out.resize(static_cast<size_t>(cols + 1) * static_cast<size_t>(rows + 1));

    for (int row = 0; row <= rows; ++row) {
        const float v = static_cast<float>(row) / static_cast<float>(rows);
        const float gy = gyMin + gySpan * v;

        for (int col = 0; col <= cols; ++col) {
            const float u = static_cast<float>(col) / static_cast<float>(cols);
            const float gx = gxMin + gxSpan * u;
            auto& vertex =
                out[static_cast<size_t>(row) * static_cast<size_t>(cols + 1)
                    + static_cast<size_t>(col)];

            float sx = 0.f;
            float sy = 0.f;
            vertex.valid = ProjectTerrainGridCorner(ctx, snap, cfg, true, gridWidth, gridHeight,
                                                    gx, gy, sx, sy, anchor, largeMapProj);
            if (vertex.valid) vertex.pos = ImVec2(sx, sy);
        }
    }
}

inline void DrawTerrainLargeMap(ImDrawList* dl, PluginSDK::Context* ctx,
                                const PluginSDK::Snapshot& snap, const TerrainTexture& terrain,
                                const RadarData::RadarConfig& cfg,
                                const MapLayerProjection& largeMapProj,
                                TerrainTextureDrawStats* stats = nullptr) {
    if (stats) *stats = {};
    if (!dl) {
        if (stats) stats->skippedReason = "no draw list";
        return;
    }
    if (!terrain.Valid()) {
        if (stats) stats->skippedReason = "terrain texture invalid";
        return;
    }
    if (terrain.Width() <= 0 || terrain.Height() <= 0) {
        if (stats) stats->skippedReason = "terrain texture dimensions invalid";
        return;
    }
    if (!largeMapProj.valid) {
        if (stats) stats->skippedReason = "large map projection invalid";
        return;
    }

    const TerrainGridExtents extents = ResolveTerrainGridExtents(cfg, terrain);
    constexpr float kTerrainTextureTintAlpha = 1.0f;
    if (stats) stats->tintAlpha = kTerrainTextureTintAlpha;

    // Unified2D is affine (ProjectGridUnified2D), so the texture rectangle maps exactly onto one
    // quad: draw it once, clipped to the map rect, instead of up to 72x72 cell quads that each
    // needed projecting every frame. The cell grid clipped by dropping cells that crossed the rect.
    const auto& t = largeMapProj.transform;
    if (largeMapProj.mode == RadarData::MapLayerProjectionMode::Unified2D && largeMapProj.map.IsVisible
        && t.IsVisible && largeMapProj.map.SizeX > 0.f && largeMapProj.map.SizeY > 0.f) {
        auto corner = [&](float gx, float gy) {
            const float dx = gx - t.PlayerGridX, dy = gy - t.PlayerGridY;
            return ImVec2(t.CenterX + (dx - dy) * t.ScaleX, t.CenterY - (dx + dy) * t.ScaleY);
        };
        const float gx0 = extents.gxMin, gy0 = extents.gyMin;
        const float gx1 = gx0 + extents.gxSpan, gy1 = gy0 + extents.gySpan;
        const ImVec2 p0 = corner(gx0, gy0), p1 = corner(gx1, gy0), p2 = corner(gx1, gy1), p3 = corner(gx0, gy1);
        constexpr float kMargin = 2.f;  // IsInsideMapRect's margin
        const auto& m = largeMapProj.map;
        dl->PushClipRect(ImVec2(m.CenterX - m.SizeX * 0.5f + kMargin, m.CenterY - m.SizeY * 0.5f + kMargin),
                         ImVec2(m.CenterX + m.SizeX * 0.5f - kMargin, m.CenterY + m.SizeY * 0.5f - kMargin), true);
        dl->AddImageQuad(terrain.TexRef(), p0, p1, p2, p3, ImVec2(0.f, 0.f), ImVec2(1.f, 0.f), ImVec2(1.f, 1.f),
                         ImVec2(0.f, 1.f), IM_COL32_WHITE);
        dl->PopClipRect();
        if (stats) {
            stats->submitted = stats->rectValid = true;
            stats->minX = std::min({p0.x, p1.x, p2.x, p3.x});
            stats->maxX = std::max({p0.x, p1.x, p2.x, p3.x});
            stats->minY = std::min({p0.y, p1.y, p2.y, p3.y});
            stats->maxY = std::max({p0.y, p1.y, p2.y, p3.y});
        }
        return;
    }

    const int cols = std::clamp(terrain.Width() / 20, 36, 72);
    const int rows = std::clamp(terrain.Height() / 20, 36, 72);
    std::vector<ProjectedTerrainVertex> vertices;
    BuildProjectedTerrainVertexGrid(vertices, ctx, snap, cfg, terrain.Width(),
                                    terrain.Height(), cols, rows, extents.gxMin, extents.gyMin,
                                    extents.gxSpan, extents.gySpan, nullptr,
                                    &largeMapProj);

    for (int row = 0; row < rows; ++row) {
        const float v0 = static_cast<float>(row) / static_cast<float>(rows);
        const float v1 = static_cast<float>(row + 1) / static_cast<float>(rows);

        for (int col = 0; col < cols; ++col) {
            const float u0 = static_cast<float>(col) / static_cast<float>(cols);
            const float u1 = static_cast<float>(col + 1) / static_cast<float>(cols);

            const size_t row0 = static_cast<size_t>(row) * static_cast<size_t>(cols + 1);
            const size_t row1 = static_cast<size_t>(row + 1) * static_cast<size_t>(cols + 1);
            const auto& vtx0 = vertices[row0 + static_cast<size_t>(col)];
            const auto& vtx1 = vertices[row0 + static_cast<size_t>(col + 1)];
            const auto& vtx2 = vertices[row1 + static_cast<size_t>(col + 1)];
            const auto& vtx3 = vertices[row1 + static_cast<size_t>(col)];
            if (!vtx0.valid || !vtx1.valid || !vtx2.valid || !vtx3.valid) continue;

            if (stats) {
                const ImVec2 points[4] = {vtx0.pos, vtx1.pos, vtx2.pos, vtx3.pos};
                for (const ImVec2& point : points) {
                    if (!stats->rectValid) {
                        stats->minX = stats->maxX = point.x;
                        stats->minY = stats->maxY = point.y;
                        stats->rectValid = true;
                    } else {
                        stats->minX = std::min(stats->minX, point.x);
                        stats->minY = std::min(stats->minY, point.y);
                        stats->maxX = std::max(stats->maxX, point.x);
                        stats->maxY = std::max(stats->maxY, point.y);
                    }
                }
            }

            dl->AddImageQuad(terrain.TexRef(), vtx0.pos, vtx1.pos, vtx2.pos, vtx3.pos,
                             ImVec2(u0, v0), ImVec2(u1, v0), ImVec2(u1, v1),
                             ImVec2(u0, v1), IM_COL32_WHITE);
            if (stats) stats->submitted = true;
        }
    }

    if (stats && !stats->submitted && !stats->skippedReason)
        stats->skippedReason = "no valid projected terrain quads";
}

class RadarOverlay {
public:
    RadarData::RadarConfig        cfg;
    RadarData::TargetDatabase     targets;
    RadarData::RoomTargetStore    roomTargets;
    PathOverlay                   paths;
    DropMarkers                   drops;
    RadarQuest::QuestLogReader    questLog;  // debug, off by default
    RadarFar::FarEntityScanner    farScan;   // experimental, off by default (RadarConfig::FarEntityScan)
    RadarSpirits::SpiritTracker   spirits;   // free Azmeri spirits the host leaves out (RadarConfig::TrackAzmeriSpirits)
    ExpeditionOverlay             expedition;
    SnipeBar                      snipe;     // Misc tab, off by default
    // Guarded game-memory reads and the ServerData address, for the Expedition charge count (set by Radar.cpp).
    RadarExpedition::ReadFn       memoryRead;
    std::function<uintptr_t()>    serverData;
    std::function<uintptr_t()>    areaInstance;
    RadarRepair::OffsetRepair     offsetRepair;  // proves the plugin's own memory offsets, and finds them again after a patch
    HeadingLines                  headings;    // where rares and bosses are going
    IncursionOverlay              incursion;   // the crystals and altar, and the Temple's workbenches
    MapContentOverlay             mapContent;  // the encounters this map has and where its Breaches should be

    // The campaign guide's state for the character in game (data/CampaignGuide.h).
    struct CampaignState {
        std::map<std::string, RadarCampaign::Progress> progress;  // by character name
        bool loaded = false;
        std::string character;
        std::string area;       // the current WorldAreas code
        int step = -1;          // the current step, -1 none
        int level = 0;          // the character's level, 0 unknown
        int areaLevel = 0;
        bool town = false;      // the area is a town or hideout
        bool usedQuestLog = false;
        std::string visit;      // the area `scouting` was decided for
        bool scouting = false;  // this visit is the early one a step sends the character on (ScoutingVisit)
        std::vector<std::string_view> claimed;  // landmarks here with nothing left to go to: hidden
        bool waypointHere = false;              // this area's waypoint is unlocked: its landmark is not pathed to
        std::chrono::steady_clock::time_point at{};
        std::vector<RadarCampaign::Errand> errands;  // what the side quests want in a town (CampaignErrands)
        std::vector<size_t> leftBehind;              // in a town: steps whose permanent reward was passed by
        mutable std::string hint;  // "Head to X" / "Take the waypoint to X", set with the path
    } campaign;

    // The player's colour for a step of this priority (Campaign tab).
    ImU32 CampaignColor(RadarCampaignData::Priority p) const {
        switch (p) {
            case RadarCampaignData::Priority::Main: return ImGui::ColorConvertFloat4ToU32(cfg.CampaignMainColor);
            case RadarCampaignData::Priority::Useful: return ImGui::ColorConvertFloat4ToU32(cfg.CampaignRewardColor);
            case RadarCampaignData::Priority::Skippable: return ImGui::ColorConvertFloat4ToU32(cfg.CampaignSkippableColor);
        }
        return IM_COL32_WHITE;
    }

    // Grid units: about a screen's half-height away, as close as walking up to someone gets.
    static constexpr float kNearNpc = 40.f;

    // Once a second while the guide is on: the areas entered move the character on, a boss seen
    // dead finishes its step, and the progress is saved when it changes.
    void UpdateCampaign(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, const std::filesystem::path& dir) {
        if (!cfg.CampaignEnabled) {
            campaign.step = -1;
            campaign.claimed.clear();
            campaign.waypointHere = false;
            campaign.visit.clear();
            campaign.errands.clear();
            campaign.leftBehind.clear();
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now - campaign.at < std::chrono::seconds(1)) return;
        campaign.at = now;
        if (!campaign.loaded) {
            campaign.progress = RadarCampaign::Load(dir);
            campaign.loaded = true;
        }
        campaign.character = RadarData::NarrowPath(snap.Player.PlayerName);
        if (campaign.character.empty()) campaign.character = "(unnamed)";
        campaign.area = ctx ? ctx->Game.GetAreaId() : std::string{};
        campaign.level = ctx && snap.Player.Components.Player ? ctx->Components.ReadPlayer(snap.Player.Components.Player).Level : 0;
        campaign.areaLevel = snap.CurrentAreaLevel;
        campaign.town = snap.IsTown || snap.IsHideout;
        auto& p = campaign.progress[campaign.character];
        const auto& log = questLog.Get();
        campaign.usedQuestLog = cfg.CampaignUseQuestLog && log.any && log.last.status == RadarQuest::ReadStatus::Ok;
        // Decided on arrival: the visit itself ticks the step that sent the character here.
        if (campaign.visit != campaign.area) {
            campaign.visit = campaign.area;
            campaign.scouting = RadarCampaign::ScoutingVisit(p, campaign.area);
        }
        bool changed = RadarCampaign::Advance(p, [&](std::string_view code) {
            if (code == campaign.area) return !campaign.scouting;
            return campaign.usedQuestLog && Entered(code) && !RadarCampaign::Scouted(code);
        });
        if (campaign.usedQuestLog)  // steps the quest flags mark done (bosses, rewards, end-of-act talks)
            changed |= RadarCampaign::TickFlagged(p, [&](int row) { return questLog.Has(static_cast<uint32_t>(row)); });
        campaign.errands.clear();
        if (campaign.usedQuestLog) {  // the areas the main story has moved on from
            const auto quests = RadarQuest::QuestProgress(log.rows);
            if (cfg.CampaignErrands) campaign.errands = RadarCampaign::Errands(quests);
            const auto left = RadarQuest::AreasLeftBehind(quests);
            changed |= RadarCampaign::AdvancePast(p, [&](std::string_view code) {
                return std::find(left.begin(), left.end(), code) != left.end();
            });
        }
        // A waypoint stood next to is unlocked; a town's is once there. Kept per character, so the
        // guide only suggests waypoints this character has.
        if (!campaign.area.empty()
            && std::find(p.waypoints.begin(), p.waypoints.end(), campaign.area) == p.waypoints.end()) {
            const auto* here = RadarCampaign::FindArea(campaign.area);
            bool atWaypoint = here && here->town;
            for (const auto& e : snap.Entities)
                if (!atWaypoint && e.IsValid && MatchesAnyGlob(RadarData::NarrowPath(e.Path), "MiscellaneousObjects/Waypoint")
                    && std::hypot(e.GridPositionX - snap.Player.GridPositionX, e.GridPositionY - snap.Player.GridPositionY) < 25.f)
                    atWaypoint = true;
            if (atWaypoint) {
                p.waypoints.push_back(campaign.area);
                changed = true;
            }
        }
        for (size_t i = 0; i < std::size(RadarCampaign::kSteps); ++i) {
            const auto& s = RadarCampaign::kSteps[i];
            if (!s.bossDefeated || !*s.globs || campaign.area != s.area || RadarCampaign::Done(p, i)) continue;
            for (const auto& e : snap.Entities)
                // Live ones only: a far (sleeping) monster has no life read.
                if (e.IsValid && !e.IsSleeping && e.EntityType == PluginSDK::EntityType::Monster && RadarData::IsSlain(e.CurrentHP, e.MaxHP)
                    && MatchesAnyGlob(RadarData::NarrowPath(e.Path), s.globs)) {
                    changed |= RadarCampaign::Tick(p, s.id);
                    break;
                }
        }
        campaign.claimed = RadarCampaign::FinishedLandmarkNames(campaign.area, p, campaign.usedQuestLog
            ? std::function<bool(int)>([&](int row) { return questLog.Has(static_cast<uint32_t>(row)); })
            : std::function<bool(int)>());
        campaign.waypointHere = std::find(p.waypoints.begin(), p.waypoints.end(), campaign.area) != p.waypoints.end();
        campaign.step =
            RadarCampaign::Current(p, static_cast<unsigned>(cfg.CampaignChapters), cfg.CampaignDetail, campaign.area);
        // The current step is an instruction ("TP back to start of zone") and the NPC it leads to is
        // close by: it was followed. Only the current step, so passing that NPC earlier ticks nothing.
        if (campaign.step >= 0 && campaign.area == RadarCampaign::kSteps[campaign.step].area) {
            const int next = RadarCampaign::InstructionLeadsTo(static_cast<size_t>(campaign.step));
            for (const auto& e : snap.Entities)
                if (next >= 0 && e.IsValid && MatchesAnyGlob(RadarData::NarrowPath(e.Path), RadarCampaign::kSteps[next].globs)
                    && std::hypot(e.GridPositionX - snap.Player.GridPositionX, e.GridPositionY - snap.Player.GridPositionY) < kNearNpc) {
                    changed |= RadarCampaign::Tick(p, RadarCampaign::kSteps[campaign.step].id);
                    campaign.step = RadarCampaign::Current(p, static_cast<unsigned>(cfg.CampaignChapters), cfg.CampaignDetail,
                                                           campaign.area);
                    break;
                }
        }
        // The current step says to go somewhere ("TP back to town") and the character is there.
        while (campaign.step >= 0
               && RadarCampaign::InstructionFollowed(static_cast<size_t>(campaign.step), campaign.area, campaign.town)) {
            changed |= RadarCampaign::Tick(p, RadarCampaign::kSteps[campaign.step].id);
            campaign.step =
                RadarCampaign::Current(p, static_cast<unsigned>(cfg.CampaignChapters), cfg.CampaignDetail, campaign.area);
        }
        campaign.leftBehind.clear();
        // Only with the quest flags: without them a reward counts as left whenever its step was not ticked.
        const auto* here = RadarCampaign::FindArea(campaign.area);
        if (cfg.CampaignErrands && campaign.usedQuestLog && here && here->town)
            campaign.leftBehind = RadarCampaign::LeftBehind(p, campaign.step, static_cast<unsigned>(cfg.CampaignChapters),
                                                            [&](int row) { return questLog.Has(static_cast<uint32_t>(row)); });
        if (changed) RadarCampaign::Save(dir, campaign.progress);
    }

    // Whether the current step is to see `npc` in this area.
    bool StepIsWith(const RadarCampaignData::Npc* npc) const {
        if (!npc || campaign.step < 0) return false;
        const auto& s = RadarCampaign::kSteps[campaign.step];
        return campaign.area == s.area && std::string_view(s.label) == npc->name;
    }

    // The NPCs the errands of this town are with, each once; not the one the current step is about.
    std::vector<const RadarCampaignData::Npc*> ErrandNpcs() const {
        std::vector<const RadarCampaignData::Npc*> out;
        for (const auto& e : campaign.errands)
            if (e.npc && e.town == campaign.area && !StepIsWith(e.npc) && std::find(out.begin(), out.end(), e.npc) == out.end())
                out.push_back(e.npc);
        return out;
    }

    bool WaypointKnown(std::string_view code) const {
        const auto it = campaign.progress.find(campaign.character);
        return it != campaign.progress.end()
               && std::find(it->second.waypoints.begin(), it->second.waypoints.end(), code) != it->second.waypoints.end();
    }

    // A large game panel over the view (the waypoint / world map): ground paths would draw over it.
    // Checked at most every 250 ms; see RadarConfig::PathHidePanels.
    bool GroundCoveredByPanel(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap) const {
        const auto now = std::chrono::steady_clock::now();
        if (now - panelCheckAt < std::chrono::milliseconds(250)) return panelOpen;
        panelCheckAt = now;
        panelOpen = RadarUi::UiBlockerDetector::FindCoveringPanel(ctx, 0, RadarData::SplitPanelNames(cfg.PathHidePanels), snap,
                                                                  false) != 0;
        return panelOpen;
    }
    mutable bool panelOpen = false;
    mutable std::chrono::steady_clock::time_point panelCheckAt{};

    bool Entered(std::string_view code) const {
        const auto* a = RadarCampaign::FindArea(code);
        return a && a->enterFlag >= 0 && questLog.Has(static_cast<uint32_t>(a->enterFlag));
    }

    static std::string ExitDestination(PluginSDK::Context* ctx, uintptr_t component, std::string_view here) {
        if (!ctx) return {};
        return RadarData::ReadExitDestination([ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); },
                                              component, here);
    }

    // Where each exit of this area leads (ExitDestination), read once per exit; "" when the
    // destination is not a known area. Cleared on every area change, not when the area code changes:
    // a town entered again is a new instance whose entity ids mean other exits.
    mutable std::unordered_map<uint32_t, std::string> exitNames;
    mutable uint64_t exitNamesArea = ~0ull;
    mutable std::string exitNamesHere;
    const std::string& ExitLeadsTo(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, const PluginSDK::Entity& e) const {
        if (snap.AreaChangeCounter != exitNamesArea) {
            exitNames.clear();
            exitNamesArea = snap.AreaChangeCounter;
            exitNamesHere = ctx ? ctx->Game.GetAreaId() : std::string{};
        }
        auto it = exitNames.find(e.Id);
        if (it == exitNames.end())
            it = exitNames.emplace(e.Id, ExitDestination(ctx, e.Components.AreaTransition, exitNamesHere)).first;
        return it->second;
    }

    // "To: The Grelwood" for an exit to a known area, else "Exit".
    static std::string ExitLabel(std::string_view code) {
        if (const auto* a = RadarCampaign::FindArea(code)) return std::string("To: ") + a->name;
        return "Exit";
    }

    // The far scan's matcher, so a step's target is the same entity near and far.
    static bool MatchesAnyGlob(std::string_view path, std::string_view globs) {
        return RadarFar::MatchesAnyTerm(path, globs);
    }

    // Whether the game lets `e` be clicked; true when the host cannot say. An NPC can have a hidden
    // copy where a later quest step puts it (Finn in Clearfell Encampment), and Clearfell
    // Encampment has three ways into Clearfell of which only the north gate is open.
    static bool Clickable(PluginSDK::Context* ctx, const PluginSDK::Entity& e) {
        if (!ctx || !e.Components.Targetable) return true;
        const auto t = ctx->Components.ReadTargetable(e.Components.Targetable);
        return !t.Valid || (t.IsTargetable && !t.HiddenFromPlayer);
    }

    // Where the path to the current step goes. Elsewhere: this area's waypoint when one further
    // along the way has been visited (two or more areas off), else the exit to the next area (by
    // where it leads, else a landmark of that name). Here: the entity it names (nearest), the exit
    // it names, a waypoint, or the landmark of its name; for a step that names none, those of the next
    // one that does (PlaceStep).
    bool CampaignTarget(PluginSDK::Context* ctx, int i, const PluginSDK::Snapshot& snap, float& gx, float& gy) const {
        // The step itself, or the next one with a place for an objective that names none.
        const auto& s = RadarCampaign::kSteps[RadarCampaign::PlaceStep(i)];
        const float px = snap.Player.GridPositionX, py = snap.Player.GridPositionY;
        auto landmark = [&](std::string_view name) {
            int best = 0;
            float bestDist = 0.f;
            for (const auto& poi : cache.pois.pois) {
                const int score = RadarCampaign::NameMatch(poi.name, name);
                const float d = std::hypot(poi.gridX - px, poi.gridY - py);
                if (score > best || (score == best && score > 0 && d < bestDist)) {
                    best = score;
                    bestDist = d;
                    gx = poi.gridX;
                    gy = poi.gridY;
                }
            }
            return best > 0;
        };
        auto clickable = [&](const PluginSDK::Entity& e) { return Clickable(ctx, e); };
        // The nearest entity that `wanted` accepts, clickable ones first.
        auto nearest = [&](const auto& wanted) {
            bool found = false, bestOpen = false;
            float bestDist = 0.f;
            for (const auto& e : snap.Entities) {
                if (!e.IsValid || !wanted(e)) continue;
                const bool open = clickable(e);
                const float d = std::hypot(e.GridPositionX - px, e.GridPositionY - py);
                if (!found || (open && !bestOpen) || (open == bestOpen && d < bestDist)) {
                    found = true;
                    bestOpen = open;
                    bestDist = d;
                    gx = e.GridPositionX;
                    gy = e.GridPositionY;
                }
            }
            return found;
        };
        // An opened chest, or quest object that opens like one (an Obelisk of Rust), is done with:
        // the next one. Its Chest component is read here as well: the entity list may say opened only
        // for chests, and a far copy holds the state of its pass.
        auto opened = [&](const PluginSDK::Entity& e) {
            return e.IsChestOpened || (ctx && e.Components.HasChest() && ctx->Components.IsChestOpened(e.Components.Chest));
        };
        auto entity = [&](std::string_view globs) {
            return nearest([&](const PluginSDK::Entity& e) {
                return MatchesAnyGlob(RadarData::NarrowPath(e.Path), globs) && !opened(e);
            });
        };
        auto exitTo = [&](std::string_view code) {  // the exit of this area that leads to `code`
            return nearest([&](const PluginSDK::Entity& e) {
                return e.EntityType == PluginSDK::EntityType::AreaTransition && ExitLeadsTo(ctx, snap, e) == code;
            });
        };
        campaign.hint.clear();
        if (campaign.area != s.area) {
            const auto route = RadarCampaign::RouteAreas(campaign.area, s.area);
            if (route.empty()) return false;
            if (route.size() >= 2)
                for (size_t k = route.size() - 1; k >= 1; --k) {
                    const auto* ahead = RadarCampaign::FindArea(route[k]);
                    if (!ahead || !ahead->waypoint || !WaypointKnown(route[k])) continue;
                    if (!entity("MiscellaneousObjects/Waypoint")) break;  // none here: walk
                    campaign.hint = std::string("Take the waypoint to ") + ahead->name;
                    return true;
                }
            const auto* next = RadarCampaign::FindArea(route.front());
            if (!next) return false;
            campaign.hint = std::string("Head to ") + next->name;
            return exitTo(route.front()) || landmark(next->name);
        }
        using RadarCampaignData::Kind;
        if (const auto globs = RadarCampaign::EntityGlobs(i); !globs.empty()) {
            // A place's object only counts while it can be used: a bust already taken is done with, and
            // the landmark leads to a cocoon or sarcophagus that cannot be opened yet.
            if (s.kind != Kind::Place ? entity(globs) : nearest([&](const PluginSDK::Entity& e) {
                    return MatchesAnyGlob(RadarData::NarrowPath(e.Path), globs) && !opened(e) && clickable(e);
                }))
                return true;
        }
        if (s.kind == Kind::AreaTransition && *s.destination) {
            if (exitTo(s.destination)) return true;
            if (const auto* dest = RadarCampaign::FindArea(s.destination); dest && landmark(dest->name)) return true;
        }
        if (s.kind == Kind::Waypoint && entity("MiscellaneousObjects/Waypoint")) return true;
        return *s.label && landmark(s.label);
    }
    // The paths and their labels without markers or terrain (a town with the radar hidden there).
    void DrawPathsOnly(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap) {
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl) return;
        if (snap.LargeMap.IsVisible) {
            const MapLayerProjection largeMapProj = BuildLargeMapLayerProjection(ctx, snap, cfg);
            MapClipScope clip(dl, snap.LargeMap, false);
            RadarData::mapLabels.Begin(cfg.KeepLabelsApart);
            paths.Draw(dl, ctx, snap, cfg, &largeMapProj);
            paths.DrawLabels(dl, ctx, snap, cfg, &largeMapProj);
        } else if (snap.MiniMap.IsVisible) {
            MapClipScope clip(dl, snap.MiniMap, true);
            RadarData::mapLabels.Begin(cfg.KeepLabelsApart);
            if (cfg.PathInWorld && !GroundCoveredByPanel(ctx, snap)) paths.DrawWorld(dl, ctx, snap, cfg);
            paths.Draw(dl, ctx, snap, cfg, nullptr);
            paths.DrawLabels(dl, ctx, snap, cfg, nullptr);
        }
    }
    std::vector<PathTargetSpec>   pathTargets;
    std::chrono::steady_clock::time_point pathTargetsAt{};

    // What PathFinder draws a way to: POIs marked Draw Path (landmarks, room targets), the nearest
    // entity of each marker rule with Path ticked, and, with
    // RuneShapePathToBest, the unfinished Runeshape(s) with the best weight (ties each get one).
    // LandmarkPathEnds by landmark name, for the area it was worked out in.
    mutable std::unordered_map<std::string, bool> pathEnds;
    mutable std::string pathEndsArea;

    std::vector<PathTargetSpec> CollectPathTargets(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap) const {
        std::vector<PathTargetSpec> out;
        if (!cfg.EnablePathFinder) return out;
        std::unordered_map<std::string, int> seen;  // key: name + which one of that name
        const std::string area = ctx ? ctx->Game.GetAreaId() : std::string{};
        if (area != pathEndsArea) {
            pathEndsArea = area;
            pathEnds.clear();
        }
        for (const auto& p : cache.pois.pois) {
            if (!p.drawPath) continue;
            if (!cfg.PathUntrackedLandmarks) {
                auto [it, added] = pathEnds.try_emplace(p.name, false);
                if (added) it->second = RadarCampaign::LandmarkPathEnds(area, p.name);
                if (!it->second) continue;
            }
            const uint64_t key = std::hash<std::string>{}(p.name) * 31u + static_cast<uint64_t>(seen[p.name]++);
            out.push_back({key, p.gridX, p.gridY, p.markerColor.ToImU32(), p.name});
        }
        if (cfg.CampaignEnabled && cfg.CampaignPath && campaign.step >= 0) {
            float gx = 0.f, gy = 0.f;
            if (CampaignTarget(ctx, campaign.step, snap, gx, gy)) {
                const auto& s = RadarCampaign::kSteps[campaign.step];
                out.push_back({0x4000000000000000ull | static_cast<uint64_t>(campaign.step), gx, gy,
                               CampaignColor(s.priority), std::string("Campaign: ") + s.text});
            }
        }
        if (cfg.CampaignEnabled && cfg.CampaignPath)  // who to see in this town besides the step (the nearest copy)
            for (const auto* npc : ErrandNpcs()) {
                const PluginSDK::Entity* best = nullptr;
                float bestDist = 0.f;
                for (const auto& e : snap.Entities) {
                    if (!e.IsValid || !MatchesAnyGlob(RadarData::NarrowPath(e.Path), npc->globs) || !Clickable(ctx, e)) continue;
                    const float d = std::hypot(e.GridPositionX - snap.Player.GridPositionX, e.GridPositionY - snap.Player.GridPositionY);
                    if (!best || d < bestDist) best = &e, bestDist = d;
                }
                if (best)
                    out.push_back({0x4100000000000000ull | static_cast<uint64_t>(npc - RadarCampaignData::kTownNpcs),
                                   best->GridPositionX, best->GridPositionY, CampaignColor(RadarCampaignData::Priority::Useful),
                                   std::string("Quest: ") + npc->name});
            }
        for (const auto& h : cache.entities.pathHits)  // marker rules with Path ticked
            out.push_back({0x6000000000000000ull | (static_cast<uint64_t>(h.ruleIndex & 0xFFFFFF) << 32) | h.id,
                           h.gridX, h.gridY, h.color, h.label});
        // Path on the Breach, supplies or Abyss rule also leads to one still out of range, while none is in it.
        const auto expected = [&](std::string_view ruleId, uint64_t kind, const char* label, auto&& where) {
            const auto* rule = MapContentOverlay::Rule(icons, ruleId);
            if (!rule || !rule->navigable) return;
            const bool live = std::any_of(cache.entities.pathHits.begin(), cache.entities.pathHits.end(), [&](const auto& h) {
                const auto i = static_cast<size_t>(h.ruleIndex);
                return i < icons.displayRules.size() && &icons.displayRules[i] == rule;
            });
            if (const auto spot = live ? std::nullopt : where())
                out.push_back({0x1000000000000000ull | (kind << 48) | (static_cast<uint64_t>(std::lround(spot->x)) << 20)
                                   | static_cast<uint64_t>(std::lround(spot->y)),
                               spot->x, spot->y, rule->markerColor.ToImU32(), label});
        };
        expected(MapContentOverlay::kBreachRule, 0, "Breach (expected)", [&] { return mapContent.PathTo(snap); });
        expected(MapContentOverlay::kSupplyRule, 1, "Supplies (expected)",
                 [&] { return MapContentOverlay::Nearest(mapContent.chests, snap); });
        expected(MapContentOverlay::kAbyssRule, 2, "Abyss pit (expected)",
                 [&] { return MapContentOverlay::Nearest(mapContent.pits, snap); });
        if (cfg.IncursionCrystals && cfg.IncursionPath)
            if (const auto* next = incursion.Next())
                out.push_back({0x3000000000000000ull | static_cast<uint64_t>(next->number), next->gx, next->gy,
                               IM_COL32(255, 205, 90, 255), "Next Incursion crystal"});
        if (cfg.DropPath && cfg.ValuableDrops) {
            if (const auto* best = drops.Best())
                out.push_back({0x5000000000000000ull | (best->key & 0x0FFFFFFFFFFFFFFFull), best->gridX, best->gridY,
                               ImGui::ColorConvertFloat4ToU32(cfg.DropColor), "Drop: " + best->label});
        }
        if (cfg.PathToExits && ctx) {  // every exit of the area, labelled with where it leads
            const ImU32 color = ImGui::ColorConvertFloat4ToU32(cfg.ExitPathColor);
            for (const auto& e : snap.Entities) {
                if (!e.IsValid || e.EntityType != PluginSDK::EntityType::AreaTransition) continue;
                if (RadarData::ContainsCaseInsensitiveRuleText(RadarData::NarrowPath(e.Path), "TownPortal")) continue;  // a player's portal
                PathTargetSpec t{0x2000000000000000ull | e.Id, e.GridPositionX, e.GridPositionY, color,
                                 ExitLabel(ExitLeadsTo(ctx, snap, e))};
                t.label = true;
                out.push_back(std::move(t));
            }
        }
        if (cfg.RuneShapePathToBest && ctx) {
            const auto runeshapes = ctx->Runeshape.Runeshapes();
            int best = INT_MIN;
            for (const auto& r : runeshapes)
                if (!r.completed && r.comboWeight >= cfg.RuneShapeMinimumWeight) best = std::max(best, r.comboWeight);
            for (const auto& r : runeshapes) {
                if (r.completed || r.comboWeight != best) continue;
                for (const auto& e : snap.Entities)
                    if (e.IsValid && e.Id == static_cast<uint32_t>(r.entityId)) {
                        out.push_back({0x8000000000000000ull | r.entityId, e.GridPositionX, e.GridPositionY,
                                       RuneshapeSdkColorToImU32(r.color), "Best Runeshape"});
                        break;
                    }
            }
        }
        return out;
    }
    RadarData::IconTables         icons;
    TerrainTexture                terrain;
    RadarPerf::AreaCacheState     cache;
    RadarPerf::OverlayPerfTiming  perf;
    PluginSDK::WalkableGridHandle walkable;
    RadarUi::UiBlockerDetector    uiBlocker;
    RuneIconCache                 runeIcons;
    std::filesystem::path         pluginDir;
    bool                          mapWasVisible = false;

    bool HiddenInTown(const PluginSDK::Snapshot& snap) const {
        return cfg.DrawWhenNotInHideoutOrTown && (snap.IsTown || snap.IsHideout);
    }
    // Hiding the radar in towns hides markers and terrain, not the way: towns are where the campaign's
    // "talk to" steps and the exits are.
    bool WantsPathsInTown() const {
        return cfg.EnablePathFinder && ((cfg.CampaignEnabled && cfg.CampaignPath) || cfg.PathToExits);
    }

    bool ShouldDraw(const PluginSDK::Snapshot& snap) const {
        if (!cfg.OverlayEnabled) return false;
        if (!snap.IsAttached) return false;
        if (snap.State != PluginSDK::GameState::InGame) return false;
        if (HiddenInTown(snap) && !WantsPathsInTown()) return false;
        if (cfg.DrawWhenNotPaused && snap.IsPaused) return false;
        if (cfg.HideWhenNotForeground && !snap.GameWindowForeground) return false;
        return true;
    }

    void Draw(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap) {
        if (!ShouldDraw(snap)) return;

        const bool perfCaptureEnabled = cfg.EnablePerfTimingCapture;
        const auto drawStart = std::chrono::steady_clock::now();
        cache.BeginOverlayFrame(perfCaptureEnabled);
        uiBlocker.enabled = cfg.EnableUiBlockerDetection;
        if (uiBlocker.storeDir != pluginDir) uiBlocker.storeDir = pluginDir;
        uiBlocker.SetExtraNames(cfg.RadarHidePanels);

        const bool mapVisible = snap.LargeMap.IsVisible || snap.MiniMap.IsVisible;
        RadarPerf::OverlayPerfTiming::FrameFlags frameFlags{};
        frameFlags.mapVisible = mapVisible;
        frameFlags.perfTimingCaptureEnabled = cfg.EnablePerfTimingCapture;
        frameFlags.dotUserCellStep = cfg.DotCellStep;
        perf.BeginFrame(perfCaptureEnabled, frameFlags);
        if (!mapVisible) {
            mapWasVisible = false;
            perf.Record(RadarPerf::OverlayPerfTiming::Section::DrawUiTotal,
                        std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - drawStart)
                            .count(),
                        true);
            perf.EndFrame();
            return;
        }
        if (!mapWasVisible) cache.InvalidatePoi();
        mapWasVisible = true;

        const auto blockerStart = std::chrono::steady_clock::now();
        const bool uiBlocked = uiBlocker.ShouldBlock(ctx, snap);
        perf.Record(RadarPerf::OverlayPerfTiming::Section::UiBlockerCheck,
                    std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - blockerStart)
                        .count(),
                    true);
        if (perfCaptureEnabled) {  // only the frame-time report reads these
            perf.flags.uiBlocked = uiBlocked;
            perf.flags.atlasBlocked = uiBlocked;
            perf.flags.uiBlockerRule = uiBlocked ? uiBlocker.match.ruleName : std::string{};
            perf.flags.uiBlockerReason = uiBlocked ? uiBlocker.match.reason : std::string{};
            perf.flags.uiBlockerRectValid = uiBlocked && uiBlocker.match.hasRect;
            perf.flags.uiBlockerRectX = uiBlocker.match.rectX;
            perf.flags.uiBlockerRectY = uiBlocker.match.rectY;
            perf.flags.uiBlockerRectW = uiBlocker.match.rectW;
            perf.flags.uiBlockerRectH = uiBlocker.match.rectH;
            perf.flags.uiBlockerOverlapValid = uiBlocked && uiBlocker.match.hasOverlap;
            perf.flags.uiBlockerOverlapX = uiBlocker.match.overlapX;
            perf.flags.uiBlockerOverlapY = uiBlocker.match.overlapY;
            perf.flags.uiBlockerOverlapW = uiBlocker.match.overlapW;
            perf.flags.uiBlockerOverlapH = uiBlocker.match.overlapH;
            perf.flags.uiBlockerOverlapArea = uiBlocker.match.overlapArea;
            perf.flags.uiBlockerMatchedRuleCount = uiBlocker.MatchedRuleCount();
            perf.flags.uiBlockerEvaluatedRuleCount = uiBlocker.EvaluatedRuleCount();
            perf.flags.uiBlockerRejectedRulesSummary = uiBlocker.RejectedRulesSummary();
        }
        if (uiBlocked) {
            perf.flags.heavyRebuildFrame = cache.frameSafety.heavyRebuildThisFrame;
            perf.flags.skippedOptionalDetail = cache.frameSafety.skipOptionalDetailThisFrame;
            perf.flags.optionalDetailSkipReason = cache.frameSafety.optionalDetailSkipReason;
            perf.Record(RadarPerf::OverlayPerfTiming::Section::DrawUiTotal,
                        std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - drawStart)
                            .count(),
                        true);
            perf.EndFrame();
            return;
        }

        const auto areaCacheStart = std::chrono::steady_clock::now();
        auto current = ctx->Terrain.GetWalkableGrid();
        if (current.Data() != walkable.Data()) walkable = std::move(current);
        // Path targets change slowly; collect them a few times a second, not every frame.
        if (const auto now = std::chrono::steady_clock::now(); now - pathTargetsAt >= std::chrono::milliseconds(200)) {
            pathTargets = CollectPathTargets(ctx, snap);
            pathTargetsAt = now;
        }
        paths.Update(walkable, snap, pathTargets, cfg.PathHideWithin);
        if (HiddenInTown(snap)) {
            DrawPathsOnly(ctx, snap);
            perf.Record(RadarPerf::OverlayPerfTiming::Section::DrawUiTotal,
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - drawStart).count(),
                        true);
            perf.EndFrame();
            return;
        }

        if (cache.NeedsFullRebuild(snap, walkable.Data())) {
            cache.RebuildAll(ctx, snap, walkable, cfg, targets, roomTargets, icons);
        } else {
            cache.PollPoiDiscovery(ctx, snap, cfg, targets);
            cache.RebuildPoiIfNeeded(ctx, snap, cfg, targets, roomTargets, icons);
            if (cache.NeedsEntityRebuild(snap))
                cache.RebuildEntitiesOnly(ctx, snap, cfg, targets, icons);
        }
        // A landmark with nothing left to go to (Beira's resistance taken, Areagne's Hut opened) is not
        // drawn or pathed to; a waypoint landmark already unlocked stays on the map as a place, unpathed.
        if (!campaign.claimed.empty())
            cache.pois.pois.erase(std::remove_if(cache.pois.pois.begin(), cache.pois.pois.end(),
                                                 [&](const auto& p) { return RadarCampaign::NamesAny(p.name, campaign.claimed); }),
                                  cache.pois.pois.end());
        if (campaign.waypointHere)
            for (auto& p : cache.pois.pois)
                if (RadarData::ContainsCaseInsensitiveRuleText(p.name, "waypoint")) p.drawPath = false;
        // The harvest route reads the deposits the entity rebuild just found. Empty = no route.
        std::vector<RadarPath::Deposit> deposits;
        if (cfg.EnablePathFinder && cfg.WispRoute)
            for (const auto& d : cache.entities.wispDeposits) {
                const float weight = d.kind < 4 ? cfg.WispRouteWeights[static_cast<size_t>(d.kind)] : 1.f;
                if (weight > 0.f)
                    deposits.push_back({{static_cast<int>(std::lround(d.gridX)), static_cast<int>(std::lround(d.gridY))},
                                        weight * d.size});
            }
        paths.UpdateRoute(walkable, snap, std::move(deposits), cfg.WispRouteStops);
        expedition.Update(ctx, snap, cfg, paths, walkable, memoryRead, serverData);
        perf.Record(RadarPerf::OverlayPerfTiming::Section::AreaCacheUpdate,
                    std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - areaCacheStart)
                        .count(),
                    true);
        constexpr double kHeavyAreaCacheThresholdMs = 16.0;
        constexpr double kHeavyRebuildSectionThresholdMs = 8.0;
        const double areaCacheUpdateMs = std::chrono::duration<double, std::milli>(
                                             std::chrono::steady_clock::now() - areaCacheStart)
                                             .count();
        if (areaCacheUpdateMs >= kHeavyAreaCacheThresholdMs)
            cache.frameSafety.PromoteHeavy("heavy area cache update");
        if (cache.perfDebug.walkableRebuildRan)
            perf.Record(RadarPerf::OverlayPerfTiming::Section::TerrainBakeRebuild,
                        cache.perfDebug.walkableRebuildMs, true);
        else
            perf.MarkSkipped(RadarPerf::OverlayPerfTiming::Section::TerrainBakeRebuild);
        if (cache.perfDebug.poiRebuildRan)
            perf.Record(RadarPerf::OverlayPerfTiming::Section::PoiCacheRebuild,
                        cache.perfDebug.poiRebuildMs, true);
        else
            perf.MarkSkipped(RadarPerf::OverlayPerfTiming::Section::PoiCacheRebuild);
        if (cache.perfDebug.entityRebuildRan)
            perf.Record(RadarPerf::OverlayPerfTiming::Section::EntityCacheRebuild,
                        cache.perfDebug.entityRebuildMs, true);
        else
            perf.MarkSkipped(RadarPerf::OverlayPerfTiming::Section::EntityCacheRebuild);
        if (cache.perfDebug.walkableRebuildMs >= kHeavyRebuildSectionThresholdMs)
            cache.frameSafety.PromoteHeavy("terrain rebuild");
        if (cache.perfDebug.poiRebuildMs >= kHeavyRebuildSectionThresholdMs)
            cache.frameSafety.PromoteHeavy("POI rebuild");
        if (cache.perfDebug.entityRebuildMs >= kHeavyRebuildSectionThresholdMs)
            cache.frameSafety.PromoteHeavy("entity rebuild");

        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl) {
            RadarData::RadarLog::Instance().Warn("DrawUI: no background draw list");
            perf.Record(RadarPerf::OverlayPerfTiming::Section::DrawUiTotal,
                        std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - drawStart)
                            .count(),
                        true);
            perf.EndFrame();
            return;
        }

        drops.Update(ctx, snap, cfg);
        if (snap.LargeMap.IsVisible) {
            bool terrainReady = false;
            bool boundaryTextureRebuilt = false;
            double boundaryTextureBuildMs = 0.0;
            bool dotTextureRebuilt = false;
            double dotTextureBuildMs = 0.0;
            TerrainTextureDrawStats terrainDrawStats;
            if (cfg.DrawWalkableMap && UsesTextureTerrain(cfg)) {
                const auto textureBuildStart = std::chrono::steady_clock::now();
                const bool textureWasCurrent = terrain.IsCurrent(ctx->D3DDevice, cache.walkable, cfg,
                                                                 snap.AreaChangeCounter, walkable.Data());
                const bool skipTerrainTextureBuild =
                    cache.frameSafety.skipOptionalDetailThisFrame
                    && !terrain.IsCurrent(ctx->D3DDevice, cache.walkable, cfg,
                                          snap.AreaChangeCounter, walkable.Data());
                if (skipTerrainTextureBuild) {
                    cache.frameSafety.skippedTerrainTextureBuildThisFrame = true;
                    perf.MarkSkipped(RadarPerf::OverlayPerfTiming::Section::TerrainTextureBuild);
                } else {
                    terrainReady = terrain.EnsureBuilt(ctx->D3DDevice, cache.walkable, cfg,
                                                      snap.AreaChangeCounter, walkable.Data());
                    boundaryTextureRebuilt = !textureWasCurrent && terrainReady
                                             && cfg.ShowBoundaryEdges
                                             && cfg.WalkableMapBorderThickness > 0;
                    dotTextureRebuilt = !textureWasCurrent && terrainReady && UsesDotMatrixTerrain(cfg);
                    boundaryTextureBuildMs = std::chrono::duration<double, std::milli>(
                                                 std::chrono::steady_clock::now() - textureBuildStart)
                                                 .count();
                    dotTextureBuildMs = boundaryTextureBuildMs;
                    perf.Record(RadarPerf::OverlayPerfTiming::Section::TerrainTextureBuild,
                                boundaryTextureBuildMs,
                                true);
                }
            }
            const MapLayerProjection largeMapProj = BuildLargeMapLayerProjection(ctx, snap, cfg);
            MapClipScope clip(dl, snap.LargeMap, false);
            if (!cfg.DrawWalkableMap) {
                terrainDrawStats.skippedReason = "disabled setting";
            } else if (!UsesTextureTerrain(cfg)) {
                terrainDrawStats.skippedReason = "texture terrain mode disabled";
            } else if (!terrainReady) {
                terrainDrawStats.skippedReason = "terrain texture not ready";
            } else {
                DrawTerrainLargeMap(dl, ctx, snap, terrain, cfg, largeMapProj, &terrainDrawStats);
            }
            const int effectiveCachedDotCount = UsesDotMatrixTerrain(cfg)
                                                    ? (cache.walkable.walkableCellCount
                                                       / std::max(1, cfg.DotCellStep * cfg.DotCellStep))
                                                    : 0;
            perf.flags.dotCandidatesTotal = effectiveCachedDotCount;
            perf.flags.dotUserCellStep = cfg.DotCellStep;
            perf.flags.dotMatrixDotsRasterized = effectiveCachedDotCount;
            perf.flags.dotTextureRebuilt = dotTextureRebuilt;
            perf.flags.dotTextureBuildMs = dotTextureBuildMs;
            const auto& terrainDebug = terrain.LastDebug();
            perf.flags.terrainTextureBuildCalled = terrainDebug.buildCalled;
            perf.flags.terrainTextureWidth = terrainDebug.width;
            perf.flags.terrainTextureHeight = terrainDebug.height;
            perf.flags.terrainTexturePixelsWritten = terrainDebug.pixelsWritten;
            perf.flags.terrainTextureNonTransparentPixels = terrainDebug.nonTransparentPixels;
            perf.flags.terrainTextureUploadCalled = terrainDebug.uploadCalled;
            perf.flags.terrainTextureUploadSucceeded = terrainDebug.uploadSucceeded;
            perf.flags.terrainTextureDrawSubmitted = terrainDrawStats.submitted;
            perf.flags.terrainTextureDrawSkippedReason = terrainDrawStats.skippedReason;
            perf.flags.terrainTextureDrawTintAlpha = terrainDrawStats.tintAlpha;
            perf.flags.terrainTextureDrawRectValid = terrainDrawStats.rectValid;
            perf.flags.terrainTextureDrawRectMinX = terrainDrawStats.minX;
            perf.flags.terrainTextureDrawRectMinY = terrainDrawStats.minY;
            perf.flags.terrainTextureDrawRectMaxX = terrainDrawStats.maxX;
            perf.flags.terrainTextureDrawRectMaxY = terrainDrawStats.maxY;
            if (cfg.ShowBoundaryEdges && cfg.WalkableMapBorderThickness > 0) {
                perf.flags.boundarySegmentsRasterized = static_cast<int>(cache.walkable.boundarySegments.size());
                perf.flags.boundaryTextureRebuilt = boundaryTextureRebuilt;
                perf.flags.boundaryTextureBuildMs = boundaryTextureBuildMs;
                perf.flags.boundarySkipReason = boundaryTextureRebuilt ? "cached texture rebuilt"
                                                                       : "cached texture reused";
            } else if (!cfg.ShowBoundaryEdges) {
                perf.flags.boundarySkipReason = "boundary edges disabled";
            }
            paths.Draw(dl, ctx, snap, cfg, &largeMapProj);  // under the markers
            expedition.Draw(dl, ctx, snap, cfg, &largeMapProj);
            const auto entityDrawStart = std::chrono::steady_clock::now();
            RadarData::mapLabels.Begin(cfg.KeepLabelsApart);
            mapContent.Draw(dl, ctx, snap, icons, cfg.LargeMapMarkerScale, &largeMapProj);
            headings.Draw(dl, ctx, snap, cfg, &largeMapProj);  // under the markers
            cache.entities.Draw(ctx, snap, dl, cfg.LargeMapMarkerScale, &largeMapProj);
            incursion.Draw(dl, ctx, snap, cfg, &largeMapProj);
            drops.Draw(ctx, snap, dl, cfg, &largeMapProj);
            DrawRuneShapeSdkOverlay(dl, ctx, snap, cfg, icons, &runeIcons, &largeMapProj);
            perf.Record(RadarPerf::OverlayPerfTiming::Section::EntityDraw,
                        std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - entityDrawStart)
                            .count(),
                        true);
            if (cfg.ShowImportantPOI) {
                cache.pois.UpdateScreenPositions(ctx, snap, &largeMapProj);
                const auto poiDrawStart = std::chrono::steady_clock::now();
                cache.pois.Draw(dl, cfg, cfg.EdgeIndicatorLargemap, cfg.EdgeIndicatorMinimap,
                                ctx, &snap);
                perf.Record(RadarPerf::OverlayPerfTiming::Section::PoiDraw,
                            std::chrono::duration<double, std::milli>(
                                std::chrono::steady_clock::now() - poiDrawStart)
                                .count(),
                            true);
                if (cache.frameSafety.skipOptionalDetailThisFrame) {
                    cache.frameSafety.skippedPoiEdgeIndicatorsThisFrame = true;
                } else {
                    cache.pois.DrawEdgeIndicators(ctx, dl, snap.LargeMap,
                                                  cfg.EdgeIndicatorLargemap, false);
                }
            } else {
                cache.pois.Clear();
            }
            paths.DrawLabels(dl, ctx, snap, cfg, &largeMapProj);  // exit names over everything
        } else if (snap.MiniMap.IsVisible) {
            MapClipScope clip(dl, snap.MiniMap, true);
            perf.flags.terrainTextureDrawSkippedReason = UsesTextureTerrain(cfg)
                                                            ? "cached terrain large-map only"
                                                            : "texture terrain mode disabled";
            if (cfg.PathInWorld && !GroundCoveredByPanel(ctx, snap)) paths.DrawWorld(dl, ctx, snap, cfg);
            if (!GroundCoveredByPanel(ctx, snap)) expedition.DrawWorld(dl, ctx, snap, cfg);
            paths.Draw(dl, ctx, snap, cfg, nullptr);
            expedition.Draw(dl, ctx, snap, cfg, nullptr);
            RadarData::mapLabels.Begin(cfg.KeepLabelsApart);
            if (cfg.DrawMiniMapEntities) {
                const auto entityDrawStart = std::chrono::steady_clock::now();
                mapContent.Draw(dl, ctx, snap, icons, cfg.MiniMapMarkerScale, nullptr);
                headings.Draw(dl, ctx, snap, cfg, nullptr);
                cache.entities.Draw(ctx, snap, dl, cfg.MiniMapMarkerScale);
                DrawRuneShapeSdkOverlay(dl, ctx, snap, cfg, icons, &runeIcons);
                perf.Record(RadarPerf::OverlayPerfTiming::Section::EntityDraw,
                            std::chrono::duration<double, std::milli>(
                                std::chrono::steady_clock::now() - entityDrawStart)
                                .count(),
                            true);
            } else {
                perf.MarkSkipped(RadarPerf::OverlayPerfTiming::Section::EntityDraw);
            }
            incursion.Draw(dl, ctx, snap, cfg, nullptr);
            drops.Draw(ctx, snap, dl, cfg);
            if (cfg.ShowImportantPOI) {
                cache.pois.UpdateScreenPositions(ctx, snap);
                const auto poiDrawStart = std::chrono::steady_clock::now();
                cache.pois.Draw(dl, cfg, cfg.EdgeIndicatorLargemap, cfg.EdgeIndicatorMinimap,
                                ctx, &snap);
                perf.Record(RadarPerf::OverlayPerfTiming::Section::PoiDraw,
                            std::chrono::duration<double, std::milli>(
                                std::chrono::steady_clock::now() - poiDrawStart)
                                .count(),
                            true);
                if (cache.frameSafety.skipOptionalDetailThisFrame) {
                    cache.frameSafety.skippedPoiEdgeIndicatorsThisFrame = true;
                } else {
                    cache.pois.DrawEdgeIndicators(ctx, dl, snap.MiniMap, cfg.EdgeIndicatorMinimap,
                                                  true);
                }
            } else {
                cache.pois.Clear();
            }
            paths.DrawLabels(dl, ctx, snap, cfg, nullptr);
        }
        perf.flags.heavyRebuildFrame = cache.frameSafety.heavyRebuildThisFrame;
        perf.flags.skippedOptionalDetail = cache.frameSafety.skipOptionalDetailThisFrame;
        perf.flags.optionalDetailSkipReason = cache.frameSafety.optionalDetailSkipReason;
        perf.Record(RadarPerf::OverlayPerfTiming::Section::DrawUiTotal,
                    std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - drawStart)
                        .count(),
                    true);
        perf.EndFrame();
    }
};

} // namespace RadarRender
