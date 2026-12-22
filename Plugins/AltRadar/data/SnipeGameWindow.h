#pragma once

// The game's own Perfect Timing state, read live while Snipe is channelled.
//
// Every Perfect Timing skill (Snipe, Perfect Strike, Gathering Storm, ...) makes a small helper object
// when its use starts and keeps it among the parts of the player's current action: the action's part
// list runs from action+0x338 to action+0x340, 16-byte entries {u16 type, pointer}, the helper's type
// being 0x0B. The helper's int at +0x34 is its state: 0 charging, 1 the window opened, 2 the flash
// plays (about 65 ms later), 3 the window has closed. Layout as documented by the PerfectRelease plugin
// (github.com/why2000/PerfectRelease, TimingWatch.h); this is our own reading of it.
//
// The action is found as PerfectRelease does: a pointer in the player's Actor component whose target
// holds a helper, looked for while a channel is on. The helper is known by its part type and a state
// of 0 to 3; its vtable, seen then, must match on every later read. Learnt once a session (a few
// hundred guarded reads, at most every 100 ms while channelling until found); after that four or five
// reads a frame while channelling. Read-only, through the host's guarded memory reads.
//
// After three channels in a row with no helper to be found, a patch may have moved the part list or the
// state: both are then looked for close by. A place found that way is not used until it has shown two
// channels going from charging to the window opening; one that never does is dropped for the next.

#include "data/SnipeMemoryFinder.h"  // ReadMemory, PlausiblePointer

#include <cstdint>
#include <cstring>
#include <iterator>
#include <vector>

namespace RadarSnipe {

inline constexpr uint32_t kActionPartsOffset = 0x338;
inline constexpr uint16_t kHelperPartType = 0x0B;
inline constexpr uint32_t kHelperStateOffset = 0x34;
inline constexpr size_t kActorSearchBytes = 0x1000;

enum WindowState { kCharging = 0, kWindowOpen = 1, kFlash = 2, kWindowClosed = 3 };

// Where the action keeps its parts and the helper its state.
struct HelperLayout {
    uint32_t parts = kActionPartsOffset;
    uint32_t state = kHelperStateOffset;
    bool operator==(const HelperLayout&) const = default;
};

struct HelperRead {
    bool valid = false;
    int state = -1;
    uint64_t helper = 0;  // a new use of the skill has a new helper
    uint64_t vtable = 0;
};

// The action's Perfect Timing helper: the part of type 0x0B whose vtable is vt (any plausible one when
// vt is 0) and whose state is 0 to 3.
inline HelperRead HelperOf(const ReadMemory& read, uint64_t action, uint64_t vt, const HelperLayout& at = {}) {
    HelperRead out;
    uint64_t range[2] = {};
    if (!PlausiblePointer(action) || !read(static_cast<uintptr_t>(action + at.parts), range, sizeof(range))) return out;
    if (!PlausiblePointer(range[0]) || range[1] <= range[0] || range[1] - range[0] > 64 * 16 || (range[1] - range[0]) % 16) return out;
    std::vector<uint8_t> parts(static_cast<size_t>(range[1] - range[0]));
    if (!read(static_cast<uintptr_t>(range[0]), parts.data(), parts.size())) return out;
    for (size_t i = 0; i + 16 <= parts.size(); i += 16) {
        uint16_t type = 0;
        uint64_t obj = 0;
        std::memcpy(&type, parts.data() + i, 2);
        std::memcpy(&obj, parts.data() + i + 8, 8);
        if (type != kHelperPartType || !PlausiblePointer(obj)) continue;
        uint64_t v = 0;
        int32_t state = -1;
        if (!read(static_cast<uintptr_t>(obj), &v, 8) || !PlausiblePointer(v) || (vt && v != vt)) continue;
        if (!read(static_cast<uintptr_t>(obj + at.state), &state, 4) || state < kCharging || state > kWindowClosed) continue;
        out = {true, state, obj, v};
        return out;
    }
    return out;
}

// Finds the action pointer in the Actor component, then reads the helper through it.
class GameWindowWatch {
public:
    bool Learned() const { return m_offset >= 0; }
    bool Confirmed() const { return m_confirmed; }  // a window seen to open since it was learnt
    int64_t Offset() const { return m_offset; }
    int Shots() const { return m_shots; }  // channels read since it was learnt

    const HelperLayout& Layout() const { return m_layout; }
    bool Moved() const { return !(m_layout == HelperLayout{}); }
    // Whether what it reads may move the bar's window: the published layout, or a found one that has proven itself.
    bool Trusted() const { return Learned() && (!Moved() || m_opened >= 2); }

    // While a channel is on and nothing is learnt: a pointer in the Actor whose target holds a helper.
    bool Learn(const ReadMemory& read, uint64_t actor) {
        if (Learned() || !read || !PlausiblePointer(actor)) return Learned();
        std::vector<uint8_t> block(kActorSearchBytes);
        if (!read(static_cast<uintptr_t>(actor), block.data(), block.size())) return false;
        // Every other try with the published layout, once others are tried at all.
        const bool search = m_blank >= 3 && (m_try++ % 2) == 1;
        const uint32_t state = search ? kHelperStateOffset + kStateShifts[m_shift++ % std::size(kStateShifts)] : kHelperStateOffset;
        for (size_t off = 0; off + 8 <= block.size(); off += 8) {
            uint64_t p = 0;
            std::memcpy(&p, block.data() + off, 8);
            if (!PlausiblePointer(p) || p == actor) continue;
            if (search ? Search(read, p, state) : Take(read, p, {})) {
                m_offset = static_cast<int64_t>(off);
                return true;
            }
        }
        return false;
    }

    HelperRead Read(const ReadMemory& read, uint64_t actor) const {
        if (!Learned() || !read || !PlausiblePointer(actor)) return {};
        uint64_t action = 0;
        if (!read(static_cast<uintptr_t>(actor + static_cast<uint64_t>(m_offset)), &action, 8)) return {};
        return HelperOf(read, action, m_vtable, m_layout);
    }

    // Each channel's end: whether its window was seen to open. Three channels in a row without a
    // helper, or three without a window seen to open before the first one, forget the place, to learn
    // it again (a patch moved it, or it was the wrong pointer).
    void ChannelEnded(bool sawHelper, bool sawOpen) {
        if (!Learned()) {
            ++m_blank;
            return;
        }
        ++m_shots;
        if (sawOpen) {
            m_confirmed = true;
            m_blank = 0;
            ++m_opened;
        }
        m_missed = sawHelper ? 0 : m_missed + 1;
        // A pointer that holds something like a helper but never opens a window is the wrong one.
        if (m_missed >= 3 || (!m_confirmed && m_shots >= 3)) {
            m_blank = 3;  // so the next search also looks close by
            Forget();
        }
    }
    void Forget() {
        m_offset = -1;
        m_vtable = 0;
        m_confirmed = false;
        m_shots = m_missed = m_opened = 0;
        m_layout = {};
    }

private:
    static constexpr int kStateShifts[] = {0, 8, -8, 4, -4, 0x10, -0x10};
    static constexpr uint32_t kPartsReach = 0x40;  // either way

    bool Take(const ReadMemory& read, uint64_t action, const HelperLayout& at) {
        const HelperRead h = HelperOf(read, action, 0, at);
        if (!h.valid) return false;
        m_layout = at;
        m_vtable = h.vtable;
        m_confirmed = false;
        m_shots = m_missed = m_opened = 0;
        return true;
    }
    // One read of the action finds what looks like a part list; only those are followed.
    bool Search(const ReadMemory& read, uint64_t action, uint32_t state) {
        uint64_t words[2 * kPartsReach / 8 + 2] = {};
        const uint32_t from = kActionPartsOffset - kPartsReach;
        if (!read(static_cast<uintptr_t>(action + from), words, sizeof(words))) return false;
        for (size_t i = 0; i + 1 < std::size(words); ++i) {
            if (!PlausiblePointer(words[i]) || words[i + 1] <= words[i] || words[i + 1] - words[i] > 64 * 16) continue;
            if (Take(read, action, {from + static_cast<uint32_t>(i) * 8, state})) return true;
        }
        return false;
    }

    int64_t m_offset = -1;
    uint64_t m_vtable = 0;
    bool m_confirmed = false;
    int m_shots = 0, m_missed = 0;
    HelperLayout m_layout;
    int m_opened = 0;     // channels whose window was seen to open, with this layout
    int m_blank = 0;      // channels in a row with nothing learnt
    size_t m_try = 0, m_shift = 0;
};

}  // namespace RadarSnipe
