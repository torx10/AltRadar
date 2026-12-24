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
//
// The player's animations (Animation.dat, 1.0.1.1.2; rows move with a patch) tell the bar the rest: SnipeChannel (row 69, the
// one SnipePlayer names) while charging, then SnipeChannelEndPerfect (551) after a perfect release or
// SnipeChannelEnd (70) after any other. So the channel is seen by its animation, each release gets
// the game's own verdict, and the verdicts place the window (WindowCalibrator).

#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace RadarSnipe {

inline constexpr int kSnipeChannel = 69;           // Animation.dat SnipeChannel, SnipePlayer's animation
inline constexpr int kSnipeChannelEnd = 70;        // SnipeChannelEnd: released outside the window
inline constexpr int kSnipeChannelEndPerfect = 551;  // SnipeChannelEndPerfect: a perfect release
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

// Where the attack time came from, worst first. Memory: a value adopted by the memory finder
// (SnipeMemoryFinder.h), read as each channel starts.
enum class AttackSource { Hand, GameEarlier, Measured, Memory, Game };

struct Timing {
    float attackMs = 0.f;          // to the perfect release
    float windowMs = kBaseWindowMs;
    bool attackFromGame = false;   // the game's attack speed for the skill, evaluated now
    bool windowFromGame = false;   // false: the base window, unscaled
    AttackSource source = AttackSource::Hand;
};

inline const char* SourceName(AttackSource s) {
    switch (s) {
        case AttackSource::Game: return "game";
        case AttackSource::Memory: return "memory";
        case AttackSource::Measured: return "measured";
        case AttackSource::GameEarlier: return "game, earlier";
        default: return "by hand";
    }
}

// Snipe's attack time measured from its end animation, for when the game has not evaluated the
// skill's attack speed (it evaluates it only for the skill it shows stats for). The game plays the end
// animation for a set share of the attack time (channel_end_duration_as_%_of_use_time, 133 in
// SnipePlayer's stat set), so it follows every change of attack speed, one shot late. The share is
// learnt again whenever the game does give its own attack time. Only an end animation that ran its
// course counts: one followed by standing idle or the next channel, not cut short by a move or dodge.
// shortcut: the median of the last three, so a cut-short one that slips through moves it little.
class EndAnimationClock {
public:
    static constexpr float kShare = 1.33f;

    void Started(double nowMs) { m_startMs = nowMs; }
    void Ended(double nowMs, bool ranItsCourse) {
        if (m_startMs < 0.0) return;
        const float d = static_cast<float>(nowMs - m_startMs);
        m_startMs = -1.0;
        if (!ranItsCourse || d < 100.f || d > 6000.f) return;
        if (m_last.size() >= 3) m_last.erase(m_last.begin());
        m_last.push_back(d);
        ++m_count;
    }
    int Count() const { return m_count; }  // end animations measured so far
    void LearnShare(float gameAttackMs) {
        if (!m_last.empty() && gameAttackMs > 0.f) m_share = std::clamp(Median() / gameAttackMs, 0.2f, 4.f);
    }
    bool Known() const { return !m_last.empty(); }
    float AttackMs() const { return Median() / m_share; }
    float LastMs() const { return m_last.empty() ? 0.f : m_last.back(); }
    float Share() const { return m_share; }

private:
    float Median() const {
        if (m_last.empty()) return 0.f;
        std::vector<float> v = m_last;
        std::sort(v.begin(), v.end());
        return v[v.size() / 2];
    }
    double m_startMs = -1.0;
    std::vector<float> m_last;
    float m_share = kShare;
    int m_count = 0;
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
    t.source = t.attackFromGame ? AttackSource::Game : AttackSource::Hand;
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
        bool fromGame = false;  // perfect is the game's verdict, not the bar's guess
        float attackMs = 0.f;   // the shot's, for WindowCalibrator
        float windowMs = 0.f;
        float openMs = -1.f;    // when the game opened the window (SnipeGameWindow.h), -1 unseen
        float closeMs = -1.f;   // and closed it
    };

    // Returns the release when a channel ended in this call (a blip shorter than kBlipMs is dropped).
    // verdict: what the game made of it, from the animation that follows (Verdict), -1 when unknown.
    std::optional<Release> Update(double nowMs, bool channelling, const Timing& live, const Zone& zone, int verdict = -1) {
        std::optional<Release> out;
        if (channelling && !m_channelling) {
            m_startMs = nowMs;
            m_timing = live;
            m_zone = zone;
            m_openMs = m_closeMs = -1.f;
        } else if (!channelling && m_channelling) {
            const float held = static_cast<float>(nowMs - m_startMs);
            if (held >= kBlipMs) {
                out = Release{held, m_zone, verdict >= 0 ? verdict == 1 : m_zone.Holds(held), verdict >= 0,
                              m_timing.attackMs, m_timing.windowMs, m_openMs, m_closeMs};
                m_last = out;
                m_lastAtMs = nowMs;
            }
        }
        m_channelling = channelling;
        return out;
    }

    // The game's own window state during the channel (SnipeGameWindow.h): the window moves to where the
    // game opened it, keeping its length, and ends where the game closed it. offsetMs is the Misc tab's
    // offset (for ping), applied as to the predicted window.
    void GameState(double nowMs, int state, float offsetMs = 0.f) {
        if (!m_channelling) return;
        const float held = static_cast<float>(nowMs - m_startMs);
        if (state >= 1 && m_openMs < 0.f) {
            m_openMs = held;
            const float length = m_zone.endMs - m_zone.startMs;
            m_zone.startMs = std::max(0.f, held + offsetMs);
            m_zone.endMs = m_zone.startMs + length;
        }
        if (state >= 3 && m_openMs >= 0.f && m_closeMs < 0.f) {
            m_closeMs = held;
            m_zone.endMs = std::max(m_zone.startMs, held + offsetMs);
        }
    }
    bool GameOpened() const { return m_openMs >= 0.f; }

    // The game's verdict on the last release, once the animation after the channel shows it.
    const Release* Judge(bool perfect) {
        if (!m_last) return nullptr;
        m_last->perfect = perfect;
        m_last->fromGame = true;
        return &*m_last;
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
    float m_openMs = -1.f, m_closeMs = -1.f;  // this channel's, from the game's state
};

inline bool SameNoCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

// Whether the player's animation is Snipe's channel: by its Animation.dat row or its name, or the
// animation learnt on the Misc tab (AnimationLearner) if the host numbers them otherwise.
inline bool IsSnipeChannel(int id, std::string_view name, int learnt = 0) {
    return id == kSnipeChannel || SameNoCase(name, "SnipeChannel") || (learnt > 0 && id == learnt);
}

inline bool IsIdle(int id, std::string_view name) { return id == 0 || SameNoCase(name, "Idle"); }

// The game's verdict on a release, from the animation after the channel: 1 perfect, 0 not, -1 another
// animation (a dodge or a cancel, or a host that numbers animations otherwise).
inline int Verdict(int id, std::string_view name) {
    if (id == kSnipeChannelEndPerfect || SameNoCase(name, "SnipeChannelEndPerfect")) return 1;
    if (id == kSnipeChannelEnd || SameNoCase(name, "SnipeChannelEnd")) return 0;
    return -1;
}

// Where the Perfect window starts, in ms after full charge, from the game's verdicts: a perfect release
// held d ms past full charge puts the start between d - window and d; a miss before every perfect one
// puts it after the miss, a miss after them all puts the window's end before it. The middle of what is
// left is the answer.
// shortcut: in ms past full charge, the same at every attack speed; if verdicts disagree after the
// attack speed changes, the start may scale with the attack time instead.
class WindowCalibrator {
public:
    void Add(const Tracker::Release& r) {
        if (!r.fromGame) return;
        if (m_shots.size() >= 64) m_shots.erase(m_shots.begin());
        m_shots.push_back({r.heldMs - r.attackMs, r.windowMs, r.perfect});
    }
    // A window the game was seen to open (and close: lengthMs, 0 if not seen), past full charge as the
    // shot's attack time had it. These outrank the verdicts: the median of the last five.
    void AddOpening(float pastMs, float lengthMs) {
        if (m_openings.size() >= 5) m_openings.erase(m_openings.begin());
        m_openings.push_back({pastMs, lengthMs, true});
    }
    void Clear() {
        m_shots.clear();
        m_openings.clear();
    }
    int Shots() const { return static_cast<int>(m_shots.size() + m_openings.size()); }
    int Openings() const { return static_cast<int>(m_openings.size()); }
    bool Known() const {
        return !m_openings.empty() || std::any_of(m_shots.begin(), m_shots.end(), [](const Shot& s) { return s.perfect; });
    }
    // The window's length as the game last kept it open (median of the openings that closed), 0 if unseen.
    float OpenedWindowMs() const {
        std::vector<float> v;
        for (const Shot& s : m_openings)
            if (s.window > 0.f) v.push_back(s.window);
        if (v.empty()) return 0.f;
        std::sort(v.begin(), v.end());
        return v[v.size() / 2];
    }
    // The window's start after full charge, and (spread) how far either way it may still be.
    float StartMs(float* spread = nullptr) const {
        if (!m_openings.empty()) {
            std::vector<float> v;
            for (const Shot& s : m_openings) v.push_back(s.past);
            std::sort(v.begin(), v.end());
            if (spread) *spread = (v.back() - v.front()) * 0.5f;
            return v[v.size() / 2];
        }
        float lo = -1e9f, hi = 1e9f, firstPerfect = 1e9f, lastPerfect = -1e9f;
        for (const Shot& s : m_shots)
            if (s.perfect) {
                lo = std::max(lo, s.past - s.window);
                hi = std::min(hi, s.past);
                firstPerfect = std::min(firstPerfect, s.past);
                lastPerfect = std::max(lastPerfect, s.past);
            }
        if (lo > hi) std::swap(lo, hi);  // verdicts that disagree (frame timing): keep the range they span
        for (const Shot& s : m_shots) {
            if (s.perfect) continue;
            if (s.past < firstPerfect) lo = std::max(lo, std::min(s.past, hi));
            else if (s.past > lastPerfect) hi = std::max(lo, std::min(hi, s.past - s.window));
        }
        if (spread) *spread = (hi - lo) * 0.5f;
        return (lo + hi) * 0.5f;
    }

private:
    struct Shot {
        float past;    // held past full charge
        float window;  // the window's length then
        bool perfect;
    };
    std::vector<Shot> m_shots;
    std::vector<Shot> m_openings;  // windows the game was seen to open
};

// Learns which animation is Snipe's channel while the player casts it: armed from the Misc tab, it
// watches for animations other than the one at arming that last 0.3 to 5 s with the player standing
// still (Snipe is channelled standing; running is not), and keeps the likeliest: one the game flags
// as using a skill, else one named for Snipe, else one of a usual hold (0.5 to 3 s).
class AnimationLearner {
public:
    static constexpr double kArmedMs = 15000.0;

    void Arm(double nowMs, int baseId) {
        *this = {};
        m_until = nowMs + kArmedMs;
        m_base = baseId;
    }
    void Cancel() { m_until = 0.0; }
    bool Armed(double nowMs) const { return nowMs < m_until; }
    double LeftMs(double nowMs) const { return std::max(0.0, m_until - nowMs); }

    // Once a frame while armed. Returns the animation learnt, once: at the end of the window, or as
    // soon as a hold the game flagged as a skill ends; 0 otherwise.
    int Update(double nowMs, int id, std::string_view name, bool usingAbility, float gx, float gy) {
        if (m_until <= 0.0) return 0;
        if (id != m_id) {
            Close(nowMs);
            m_id = id;
            m_since = nowMs;
            m_x = gx;
            m_y = gy;
            m_flagged = false;
            m_named = IsSnipeChannel(id, name);
            m_moved = false;
        }
        m_flagged |= usingAbility;
        m_moved |= std::fabs(gx - m_x) > 1.f || std::fabs(gy - m_y) > 1.f;
        if (m_bestScore >= 3 || nowMs >= m_until) {
            const int learnt = m_best;
            m_until = 0.0;
            return learnt;
        }
        return 0;
    }

private:
    void Close(double nowMs) {
        const double held = nowMs - m_since;
        if (m_id == 0 || m_id == m_base || m_moved || held < 300.0 || held > 5000.0) return;
        const int score = (m_flagged ? 3 : 0) + (m_named ? 2 : 0) + (held >= 500.0 && held <= 3000.0 ? 1 : 0);
        if (score > m_bestScore) {
            m_bestScore = score;
            m_best = m_id;
        }
    }

    double m_until = 0.0;
    int m_base = 0;
    int m_id = 0;
    double m_since = 0.0;
    float m_x = 0.f, m_y = 0.f;
    bool m_flagged = false, m_named = false, m_moved = false;
    int m_best = 0, m_bestScore = 0;
};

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
