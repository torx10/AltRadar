#pragma once

// The area's walkable grid baked once per area: a byte mask of walkable cells and the boundary
// segments the terrain edges are drawn from.

#include "WalkableGridView.h"
#include "data/WalkableMask.h"
#include "data/RadarConfig.h"
#include "plugin_sdk/PluginSDK.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace RadarRender {

struct WalkableBake {
    using BoundarySegment = RadarData::BoundarySegment;

    int                       width = 0;
    int                       height = 0;
    int                       walkableCellCount = 0;
    const uint8_t*            sourcePtr = nullptr;
    std::vector<uint8_t>      walkableMask;
    std::vector<BoundarySegment> boundarySegments;
    bool                      valid = false;

    void Clear() {
        width = 0;
        height = 0;
        walkableCellCount = 0;
        sourcePtr = nullptr;
        walkableMask.clear();
        boundarySegments.clear();
        valid = false;
    }

    size_t CellCount() const {
        return (width > 0 && height > 0)
                   ? static_cast<size_t>(width) * static_cast<size_t>(height)
                   : 0;
    }

    bool IsWalkable(int gx, int gy) const {
        if (gx < 0 || gy < 0 || gx >= width || gy >= height) return false;
        const size_t idx =
            static_cast<size_t>(gy) * static_cast<size_t>(width) + static_cast<size_t>(gx);
        return idx < walkableMask.size() && walkableMask[idx] != 0;
    }

    void Rebuild(PluginSDK::Context* ctx, const PluginSDK::WalkableGridHandle& grid,
                 const RadarData::RadarConfig& cfg) {
        (void)ctx;
        (void)cfg;

        Clear();
        if (!grid.Valid()) return;

        const uint8_t* data = grid.Data();
        const int w = grid.Width();
        const int h = grid.Height();
        const size_t sizeBytes = grid.SizeBytes();
        if (!data || w <= 0 || h <= 0) return;

        width = w;
        height = h;
        sourcePtr = data;

        walkableCellCount = RadarData::DecodeWalkableMask(data, sizeBytes, w, h, walkableMask);
        RadarData::BuildBoundarySegments(walkableMask, w, h, boundarySegments);
        valid = walkableCellCount > 0;
    }
};

} // namespace RadarRender
