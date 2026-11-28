#pragma once

// The terrain map's area-load work (WalkableBake): unpack the walkable grid into one byte per
// cell, and list the wall edges. It runs in DrawUI once per area, so both are plain row scans
// (a 2600x2600 area: ~14 ms, against ~46 ms for the per-cell version this replaced).

#include <cstddef>
#include <cstdint>
#include <vector>

namespace RadarData {

struct BoundarySegment {
    uint16_t x0 = 0;
    uint16_t y0 = 0;
    uint16_t x1 = 0;
    uint16_t y1 = 0;
};

// 4-bit packed grid, two cells per byte, low nibble first, row gy at gy * (w / 2); non-zero =
// walkable, and cells past sizeBytes are not. Returns the walkable count; mask gets w * h bytes.
inline int DecodeWalkableMask(const uint8_t* data, size_t sizeBytes, int w, int h, std::vector<uint8_t>& mask) {
    mask.assign(w > 0 && h > 0 ? static_cast<size_t>(w) * static_cast<size_t>(h) : 0, 0);
    if (!data || w <= 0 || h <= 0) return 0;
    int walkable = 0;
    const size_t rowStrideBytes = static_cast<size_t>(w / 2);
    for (int gy = 0; gy < h; ++gy) {
        const size_t rowStart = static_cast<size_t>(gy) * rowStrideBytes;
        if (rowStart >= sizeBytes) break;
        const size_t available = (sizeBytes - rowStart) * 2;  // cells this row can address
        const int rowCells = available < static_cast<size_t>(w) ? static_cast<int>(available) : w;
        const uint8_t* row = data + rowStart;
        uint8_t* out = mask.data() + static_cast<size_t>(gy) * static_cast<size_t>(w);
        int gx = 0;
        for (; gx + 1 < rowCells; gx += 2) {
            const uint8_t b = row[gx >> 1];
            const uint8_t lo = (b & 0x0F) != 0, hi = (b >> 4) != 0;
            out[gx] = lo;
            out[gx + 1] = hi;
            walkable += lo + hi;
        }
        if (gx < rowCells) {
            const uint8_t lo = (row[gx >> 1] & 0x0F) != 0;
            out[gx] = lo;
            walkable += lo;
        }
    }
    return walkable;
}

// One unit segment on each side of a walkable cell whose neighbour there is unwalkable or off the
// grid, per cell in row order: top, right, bottom, left.
inline void BuildBoundarySegments(const std::vector<uint8_t>& mask, int w, int h, std::vector<BoundarySegment>& out) {
    out.clear();
    if (w <= 0 || h <= 0 || mask.size() < static_cast<size_t>(w) * static_cast<size_t>(h)) return;
    for (int gy = 0; gy < h; ++gy) {
        const uint8_t* rowMask = mask.data() + static_cast<size_t>(gy) * static_cast<size_t>(w);
        const uint8_t* above = gy > 0 ? rowMask - w : nullptr;
        const uint8_t* below = gy + 1 < h ? rowMask + w : nullptr;
        for (int gx = 0; gx < w; ++gx) {
            if (!rowMask[gx]) continue;
            const auto x = static_cast<uint16_t>(gx), y = static_cast<uint16_t>(gy);
            const auto x1 = static_cast<uint16_t>(gx + 1), y1 = static_cast<uint16_t>(gy + 1);
            if (!above || !above[gx]) out.push_back({x, y, x1, y});
            if (gx + 1 >= w || !rowMask[gx + 1]) out.push_back({x1, y, x1, y1});
            if (!below || !below[gx]) out.push_back({x, y1, x1, y1});
            if (gx == 0 || !rowMask[gx - 1]) out.push_back({x, y, x, y1});
        }
    }
}

} // namespace RadarData
