#pragma once

// The Snipe timing bar's model: when, after the channel starts, a release has Perfect Timing.
//
// Snipe's attack time is the time to its perfect release (its gem description says so; its attack
// speed multiplier, -55%, is set to match), so the release point moves with every change of attack
// speed. The game evaluates the skill's stats, so the live attack time and window come from it:
// hundred_times_attacks_per_second, and virtual_perfect_strike_timing_window_ms, else the base
// window (perfect_strike_timing_window_base_ms, 300 in SnipePlayer's stat set) scaled by
// perfect_timing_window_ms_+% (quality, supports). Game data: PoE2 1.0.0.3.3 GrantedEffects and
// GrantedEffectStatSets.

#include <algorithm>
#include <cctype>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace RadarSnipe {

inline constexpr int kSnipeAnimation = 69;         // SnipePlayer's GrantedEffects.Animation row
inline constexpr float kBaseWindowMs = 300.f;      // perfect_strike_timing_window_base_ms
inline constexpr float kMinimumChannelMs = 300.f;  // base_minimum_channel_time_ms
inline constexpr float kBlipMs = 80.f;             // shorter "channels" are a misread frame, not a shot

// The stat keys (Stats.dat row + 1) the timing reads, resolved for the running patch.
struct StatKeys {
    int attacksPerSecond = 0;  // hundred_times_attacks_per_second
    int windowMs = 0;          // virtual_perfect_strike_timing_window_ms
    int baseWindowMs = 0;      // perfect_strike_timing_window_base_ms
    int windowPct = 0;         // perfect_timing_window_ms_+%
};

struct Timing {
    float attackMs = 0.f;          // to the perfect release
    float windowMs = kBaseWindowMs;
    bool attackFromGame = false;   // false: the attack time set by hand
    bool windowFromGame = false;   // false: the base window, unscaled
};

// From the skill's evaluated stats (key, value), with the attack time set by hand when the game
// gave none.
inline Timing TimingFrom(const std::vector<std::pair<int, int>>& stats, const StatKeys& keys, float manualAttackMs) {
    int aps100 = 0, window = 0, base = 0, pct = 0;
    bool havePct = false;
    for (const auto& [key, value] : stats) {
        if (key == 0) continue;
        if (key == keys.attacksPerSecond) aps100 = std::max(aps100, value);
        else if (key == keys.windowMs) window = std::max(window, value);
        else if (key == keys.baseWindowMs) base = std::max(base, value);
        else if (key == keys.windowPct) pct = value, havePct = true;
    }
    Timing t;
    t.attackFromGame = aps100 > 0;
    t.attackMs = t.attackFromGame ? 100000.f / static_cast<float>(aps100) : manualAttackMs;
    if (window > 0) {
        t.windowMs = static_cast<float>(window);
        t.windowFromGame = true;
    } else if (base > 0 || havePct) {
        t.windowMs = std::max(0.f, (base > 0 ? static_cast<float>(base) : kBaseWindowMs) * (1.f + static_cast<float>(pct) / 100.f));
        t.windowFromGame = true;
    }
    return t;
}

enum class Placement { StartsAtCharge, CentredOnCharge };

struct Zone {
    float startMs = 0.f, endMs = 0.f;  // after the channel starts
    bool Holds(float ms) const { return ms >= startMs && ms <= endMs; }
};

// shortcut: where the window sits around the full charge is not in the game data. It starts at full
// charge by default, with a placement and an offset to set; a recording (Misc tab) of hits with and
// without the explosion would settle it.
inline Zone PerfectZone(const Timing& t, Placement placement, float offsetMs) {
    const float start = (placement == Placement::CentredOnCharge ? t.attackMs - t.windowMs * 0.5f : t.attackMs) + offsetMs;
    return {std::max(0.f, start), std::max(0.f, start + t.windowMs)};
}

// One channel at a time, fed once a frame with whether Snipe is being channelled. The timing is
// fixed when the channel starts: the game sets the shot's attack time then.
class Tracker {
public:
    struct Release {
        float heldMs = 0.f;
        Zone zone;
        bool perfect = false;
    };

    // Returns the release when a channel ended in this call (a blip shorter than kBlipMs is dropped).
    std::optional<Release> Update(double nowMs, bool channelling, const Timing& live, Placement placement, float offsetMs) {
        std::optional<Release> out;
        if (channelling && !m_channelling) {
            m_startMs = nowMs;
            m_timing = live;
            m_zone = PerfectZone(live, placement, offsetMs);
        } else if (!channelling && m_channelling) {
            const float held = static_cast<float>(nowMs - m_startMs);
            if (held >= kBlipMs) {
                out = Release{held, m_zone, m_zone.Holds(held)};
                m_last = out;
                m_lastAtMs = nowMs;
            }
        }
        m_channelling = channelling;
        return out;
    }

    bool Channelling() const { return m_channelling; }
    float HeldMs(double nowMs) const { return m_channelling ? static_cast<float>(nowMs - m_startMs) : 0.f; }
    const Timing& ShotTiming() const { return m_timing; }
    const Zone& ShotZone() const { return m_zone; }
    // The last release while it is still shown, for showMs after it.
    const Release* Recent(double nowMs, double showMs) const {
        return m_last && nowMs - m_lastAtMs <= showMs ? &*m_last : nullptr;
    }
    float SinceReleaseMs(double nowMs) const { return static_cast<float>(nowMs - m_lastAtMs); }

private:
    bool m_channelling = false;
    double m_startMs = 0.0;
    Timing m_timing;
    Zone m_zone;
    std::optional<Release> m_last;
    double m_lastAtMs = 0.0;
};

// Whether the player's animation is Snipe's channel: the animation set on the Misc tab (by default
// SnipePlayer's row), or one whose name says Snipe.
// shortcut: the host's animation id is taken to be the GrantedEffects.Animation row; the Misc tab's
// live readout and "Use this animation" button cover it being another numbering.
inline bool IsSnipeAnimation(int id, std::string_view name, int wantId) {
    if (wantId > 0 && id == wantId) return true;
    constexpr std::string_view kSnipe = "snipe";
    if (name.size() < kSnipe.size()) return false;
    for (size_t i = 0; i + kSnipe.size() <= name.size(); ++i) {
        size_t j = 0;
        while (j < kSnipe.size() && std::tolower(static_cast<unsigned char>(name[i + j])) == kSnipe[j]) ++j;
        if (j == kSnipe.size()) return true;
    }
    return false;
}

// The settings preview's loop: a perfect, an early and a late shot, each charged and then its result
// shown for resultMs. Returns the held time and, once released, the release and how long ago it was.
struct DemoFrame {
    float heldMs = 0.f;
    std::optional<Tracker::Release> release;
    float sinceReleaseMs = 0.f;
};
inline DemoFrame DemoAt(double ms, const Zone& zone, float resultMs) {
    const float shown = std::max(resultMs, 500.f);
    const float holds[3] = {(zone.startMs + zone.endMs) * 0.5f, std::max(100.f, zone.startMs - 150.f), zone.endMs + 120.f};
    double total = 0.0;
    for (float h : holds) total += h + shown;
    double t = total > 0.0 ? ms - total * static_cast<double>(static_cast<long long>(ms / total)) : 0.0;
    DemoFrame f;
    for (float h : holds) {
        if (t < h) {
            f.heldMs = static_cast<float>(t);
            return f;
        }
        if (t < h + shown) {
            f.heldMs = h;
            f.release = Tracker::Release{h, zone, zone.Holds(h)};
            f.sinceReleaseMs = static_cast<float>(t - h);
            return f;
        }
        t -= h + shown;
    }
    return f;
}

// How far the bar runs: past the window by a quarter of the attack time, at least 150 ms.
inline float BarSpanMs(const Zone& zone, const Timing& t) {
    return std::max(zone.endMs + std::max(150.f, t.attackMs * 0.25f), 1.f);
}

}  // namespace RadarSnipe
