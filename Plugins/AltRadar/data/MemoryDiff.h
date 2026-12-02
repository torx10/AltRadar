#pragma once

// DEBUG: where does the game keep a list nobody has decoded (the quests it marks complete without a
// quest flag, the waypoints a character has unlocked)? Snapshot the memory around the quest flags
// (QuestLog.h's chain: QuestFlagOwner, QuestFlagSet, ServerData) and every short list those point
// to; snapshot it again a moment later with nothing done, to learn what changes on its own; then
// do the thing in game (touch a waypoint, finish a quest) and compare. What changed only then is
// where the game keeps it. Read-only, through the same guarded reads as the quest log.

#include "QuestLog.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace RadarQuest {

struct MemSnapshot {
    struct Block {
        std::string where;   // region name
        uint32_t offset = 0; // the region itself: 0; a list: where its begin/end pointers sit
        bool list = false;
        std::vector<uint8_t> bytes;
    };
    std::vector<Block> blocks;
    bool Empty() const { return blocks.empty(); }
};

// The regions near the quest flags and the bodies of the lists in them (begin/end pointer pairs
// to 4 bytes - 64 KB, `listBudget` bytes of bodies at most).
inline MemSnapshot TakeSnapshot(const ReadFn& read, const FlagRead& chain, size_t listBudget = 2u << 20) {
    MemSnapshot out;
    if (chain.hops.size() < 7) return out;
    const struct { const char* name; uintptr_t base; size_t size; } regions[] = {
        {"QuestFlagOwner", chain.hops[5], 0x1000}, {"QuestFlagSet", chain.hops[6], 0x1000}, {"ServerData", chain.hops[4], 0x8000}};
    for (const auto& region : regions) {
        MemSnapshot::Block head{region.name, 0, false, std::vector<uint8_t>(region.size)};
        for (size_t page = 0; page < region.size; page += 0x1000)  // a page that fails stays zero
            if (!read(region.base + page, head.bytes.data() + page, std::min<size_t>(0x1000, region.size - page)))
                std::fill(head.bytes.begin() + page, head.bytes.begin() + std::min(region.size, page + 0x1000), 0);
        for (size_t off = 0; off + 16 <= region.size; off += 8) {
            uint64_t begin = 0, end = 0;
            std::memcpy(&begin, &head.bytes[off], 8);
            std::memcpy(&end, &head.bytes[off + 8], 8);
            if (!PlausiblePtr(begin) || end <= begin || end - begin > 0x10000 || end - begin < 4) continue;
            const size_t size = static_cast<size_t>(end - begin);
            if (size > listBudget) break;
            MemSnapshot::Block body{region.name, static_cast<uint32_t>(off), true, std::vector<uint8_t>(size)};
            if (!read(static_cast<uintptr_t>(begin), body.bytes.data(), size)) continue;
            listBudget -= size;
            out.blocks.push_back(std::move(body));
        }
        out.blocks.push_back(std::move(head));
    }
    return out;
}

// What changed between `before` and `after` that did not also change between `before` and `idle`
// (the second snapshot, taken with nothing done), as report lines, most telling first: lists that
// grew or shrank (with the values added or removed, read as 2- and 4-byte numbers), then changed
// bytes in the regions. At most `maxLines`.
inline std::vector<std::string> DiffSnapshots(const MemSnapshot& before, const MemSnapshot& idle, const MemSnapshot& after,
                                              size_t maxLines = 60) {
    using Key = std::tuple<std::string, uint32_t, bool>;
    const auto index = [](const MemSnapshot& s) {
        std::map<Key, const std::vector<uint8_t>*> m;
        for (const auto& b : s.blocks) m[{b.where, b.offset, b.list}] = &b.bytes;
        return m;
    };
    const auto mb = index(before), mi = index(idle), ma = index(after);
    std::vector<std::string> lists, bytes;
    char line[512];
    const auto values = [](const std::vector<uint8_t>& v, int es) {
        std::vector<uint32_t> out;
        for (size_t i = 0; i + es <= v.size(); i += es) {
            uint32_t x = 0;
            std::memcpy(&x, &v[i], es);
            out.push_back(x);
        }
        std::sort(out.begin(), out.end());
        return out;
    };
    const auto listValues = [](const std::vector<uint32_t>& v) {
        std::string s;
        for (size_t i = 0; i < v.size() && i < 12; ++i) s += (i ? " " : "") + std::to_string(v[i]);
        if (v.size() > 12) s += " ...";
        return s.empty() ? std::string("-") : s;
    };
    for (const auto& [key, a] : ma) {
        const auto [where, offset, isList] = key;
        const auto itB = mb.find(key);
        const auto itI = mi.find(key);
        if (itB == mb.end()) {
            if (isList) {
                std::snprintf(line, sizeof(line), "new list %s+0x%X: %zu bytes", where.c_str(), offset, a->size());
                lists.emplace_back(line);
            }
            continue;
        }
        const auto& b = *itB->second;
        const std::vector<uint8_t>* idleBytes = itI == mi.end() ? nullptr : itI->second;
        if (isList) {
            if (b == *a) continue;
            if (idleBytes && *idleBytes != b) continue;  // changes by itself
            for (const int es : {4, 2}) {
                if (b.size() % es || a->size() % es) continue;
                const auto vb = values(b, es), va = values(*a, es);
                std::vector<uint32_t> added, removed;
                std::set_difference(va.begin(), va.end(), vb.begin(), vb.end(), std::back_inserter(added));
                std::set_difference(vb.begin(), vb.end(), va.begin(), va.end(), std::back_inserter(removed));
                std::snprintf(line, sizeof(line), "list %s+0x%X (%d-byte): %zu -> %zu items, added %s, removed %s",
                              where.c_str(), offset, es, b.size() / es, a->size() / es, listValues(added).c_str(),
                              listValues(removed).c_str());
                lists.emplace_back(line);
                break;
            }
            continue;
        }
        // Changes under 8 bytes apart make one line: a changed field often keeps some bytes (padding,
        // the high bytes of a small number), and one line per byte would bury it.
        const size_t n = std::min(b.size(), a->size());
        for (size_t i = 0; i < n;) {
            const auto quiet = [&](size_t k) { return !idleBytes || k >= idleBytes->size() || (*idleBytes)[k] == b[k]; };
            if (b[i] == (*a)[i] || !quiet(i)) {
                ++i;
                continue;
            }
            size_t end = i + 1, gap = 0;
            while (end < n && gap < 8) {
                if (b[end] != (*a)[end] && quiet(end)) gap = 0;
                else ++gap;
                ++end;
            }
            end -= gap;
            std::string from, to;
            for (size_t k = i; k < end && k < i + 16; ++k) {
                char hx[4];
                std::snprintf(hx, sizeof(hx), "%02X", b[k]);
                from += hx;
                std::snprintf(hx, sizeof(hx), "%02X", (*a)[k]);
                to += hx;
            }
            std::snprintf(line, sizeof(line), "%s+0x%zX (%zu bytes): %s -> %s", where.c_str(), i, end - i, from.c_str(),
                          to.c_str());
            bytes.emplace_back(line);
            i = end;
        }
    }
    std::vector<std::string> out(lists.begin(), lists.end());
    out.insert(out.end(), bytes.begin(), bytes.end());
    if (out.size() > maxLines) {
        const size_t more = out.size() - maxLines;
        out.resize(maxLines);
        out.push_back("... " + std::to_string(more) + " more");
    }
    return out;
}

} // namespace RadarQuest
