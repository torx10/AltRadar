#pragma once

// DEBUG: where does the game keep the attack speed a Snipe channel runs at? The bar measures it a shot
// late (SnipeTiming.h EndAnimationClock); a value in memory would give it the moment a channel starts.
// At each channel's start the bar snapshots the player's Actor and Stats components and Snipe's skill
// data, and what each points to; when that shot's attack time is known (its end animation, or the
// game's own figure), the snapshot is kept with it. Across shots at different attack speeds, a value
// that moves in step with the attack time (or with attacks per second) is where it lives.
// Read-only, through the host's guarded memory reads.
//
// Once one value has kept in step over enough shots (Adoptable), the bar adopts it: it reads that value
// as each channel starts and turns it into the attack time (MemSpeedSource), checks each shot against
// the end animation's measure, and drops it if it drifts (MemorySpeedWatch).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace RadarSnipe {

using ReadMemory = std::function<bool(uintptr_t, void*, size_t)>;

struct MemBlock {
    std::string path;  // "actor", "actor[0x1a8]" (what the pointer at actor+0x1a8 points to)
    std::vector<uint8_t> bytes;
};

struct MemSample {
    float attackMs = 0.f;  // the shot's attack time
    std::vector<MemBlock> blocks;
};

inline bool PlausiblePointer(uint64_t v) { return v >= 0x10000 && v < 0x7FFFFFFFFFFFull && (v & 7) == 0; }

// A root block and, one level down, what each pointer in it points to.
inline void SnapshotTree(const ReadMemory& read, const char* name, uintptr_t root, size_t rootBytes, size_t childBytes,
                         size_t maxChildren, std::vector<MemBlock>& out) {
    if (!root || !read) return;
    MemBlock base{name, std::vector<uint8_t>(rootBytes)};
    if (!read(root, base.bytes.data(), rootBytes)) return;
    size_t children = 0;
    for (size_t off = 0; off + 8 <= rootBytes && children < maxChildren; off += 8) {
        uint64_t p = 0;
        std::memcpy(&p, base.bytes.data() + off, 8);
        if (!PlausiblePointer(p)) continue;
        char path[64];
        std::snprintf(path, sizeof(path), "%s[0x%zx]", name, off);
        MemBlock child{path, std::vector<uint8_t>(childBytes)};
        if (!read(static_cast<uintptr_t>(p), child.bytes.data(), childBytes)) continue;
        out.push_back(std::move(child));
        ++children;
    }
    out.insert(out.begin(), std::move(base));
}

struct MemHit {
    std::string path;
    uint32_t offset = 0;
    bool isFloat = false;
    bool speedLike = false;  // moves with attacks per second (value x attack time stays the same)
    float spread = 0.f;      // how far from exactly in step, as a share
    std::vector<double> values;
};

// Values in step with the attack time across the samples, closest first. Needs at least three
// samples whose attack times differ by 8% or more; otherwise empty.
inline std::vector<MemHit> FindSpeed(const std::vector<MemSample>& samples, size_t top = 30) {
    std::vector<MemHit> hits;
    if (samples.size() < 3) return hits;
    float lo = 1e9f, hi = 0.f;
    for (const auto& s : samples) {
        lo = std::min(lo, s.attackMs);
        hi = std::max(hi, s.attackMs);
    }
    if (lo <= 0.f || hi < lo * 1.08f) return hits;

    const auto cv = [](const std::vector<double>& v) {
        double mean = 0.0;
        for (double x : v) mean += x;
        mean /= static_cast<double>(v.size());
        if (std::fabs(mean) < 1e-12) return 1e9;
        double var = 0.0;
        for (double x : v) var += (x - mean) * (x - mean);
        return std::sqrt(var / static_cast<double>(v.size())) / std::fabs(mean);
    };
    for (const auto& block : samples.front().blocks) {
        // The same path in every sample, compared over the bytes they all have.
        std::vector<const MemBlock*> same;
        size_t bytes = block.bytes.size();
        for (const auto& s : samples) {
            const auto it = std::find_if(s.blocks.begin(), s.blocks.end(), [&](const MemBlock& b) { return b.path == block.path; });
            if (it == s.blocks.end()) break;
            same.push_back(&*it);
            bytes = std::min(bytes, it->bytes.size());
        }
        if (same.size() != samples.size()) continue;
        for (size_t off = 0; off + 4 <= bytes; off += 4) {
            for (int asFloat = 0; asFloat < 2; ++asFloat) {
                std::vector<double> v, product, ratio;
                bool ok = true;
                for (size_t i = 0; i < same.size() && ok; ++i) {
                    double x = 0.0;
                    if (asFloat) {
                        float f = 0.f;
                        std::memcpy(&f, same[i]->bytes.data() + off, 4);
                        x = f;
                        ok = std::isfinite(f) && std::fabs(f) > 1e-4f && std::fabs(f) < 1e7f;
                    } else {
                        int32_t n = 0;
                        std::memcpy(&n, same[i]->bytes.data() + off, 4);
                        x = n;
                        ok = n != 0 && std::abs(n) < 10000000;
                    }
                    v.push_back(x);
                    product.push_back(x * samples[i].attackMs);
                    ratio.push_back(x / samples[i].attackMs);
                }
                if (!ok || cv(v) < 0.02) continue;  // constant, or not a number here
                const double speed = cv(product), time = cv(ratio);
                const double best = std::min(speed, time);
                if (best > 0.03) continue;
                hits.push_back({block.path, static_cast<uint32_t>(off), asFloat == 1, speed < time, static_cast<float>(best), v});
            }
        }
    }
    std::sort(hits.begin(), hits.end(), [](const MemHit& a, const MemHit& b) { return a.spread < b.spread; });
    if (hits.size() > top) hits.resize(top);
    return hits;
}

// The finder's report, for logs/snipe_memory.txt.
inline std::string SpeedReport(const std::vector<MemSample>& samples, const std::vector<MemHit>& hits) {
    std::string out = "Snipe attack speed in memory: values in step with each shot's attack time\n\nshots (attack ms):";
    char buf[160];
    for (const auto& s : samples) {
        std::snprintf(buf, sizeof(buf), " %.0f", s.attackMs);
        out += buf;
    }
    out += "\n\n";
    if (hits.empty()) out += "nothing yet: needs 3 or more shots whose attack times differ by 8% or more\n";
    for (const auto& h : hits) {
        std::snprintf(buf, sizeof(buf), "%s +0x%x %s %s (off by %.2f%%):", h.path.c_str(), h.offset, h.isFloat ? "float" : "int32",
                      h.speedLike ? "speed-like" : "time-like", h.spread * 100.f);
        out += buf;
        for (double v : h.values) {
            std::snprintf(buf, sizeof(buf), " %.6g", v);
            out += buf;
        }
        out += "\n";
    }
    return out;
}

// An adopted value: where it lives and how it turns into an attack time.
struct MemSpeedSource {
    std::string path;  // as in MemBlock: "skill", "actor[0x1a8]"
    uint32_t offset = 0;
    bool isFloat = false;
    bool speedLike = false;  // ms = k / value; else ms = value * k
    double k = 0.0;

    bool Valid() const { return !path.empty() && k > 0.0 && std::isfinite(k); }
    float AttackMs(double value) const {
        if (!Valid() || !std::isfinite(value) || value == 0.0) return 0.f;
        const double ms = speedLike ? k / value : value * k;
        return ms >= 100.0 && ms <= 10000.0 ? static_cast<float>(ms) : 0.f;  // not an attack time: no reading
    }
};

inline bool KnownRoot(const std::string& root) {
    return root == "actor" || root == "stats" || root == "skill" || root == "skill-off-bar";
}

// "actor[0x1a8]" -> "actor", 0x1a8; "actor" -> "actor", -1.
inline bool SplitPath(const std::string& path, std::string& root, int64_t& child) {
    const size_t open = path.find('[');
    child = -1;
    root = path.substr(0, open);
    if (open != std::string::npos) {
        unsigned long long off = 0;
        char tail = 0;
        if (path.back() != ']' || std::sscanf(path.c_str() + open + 1, "0x%llx%c", &off, &tail) != 2 || tail != ']' || off > 0x100000)
            return false;
        child = static_cast<int64_t>(off);
    }
    return KnownRoot(root);
}

// For the config: "skill[0x1a8] +0x40 float speed k=100000".
inline std::string Encode(const MemSpeedSource& s) {
    if (!s.Valid()) return {};
    char buf[160];
    std::snprintf(buf, sizeof(buf), "%s +0x%x %s %s k=%.9g", s.path.c_str(), s.offset, s.isFloat ? "float" : "int32",
                  s.speedLike ? "speed" : "time", s.k);
    return buf;
}

inline std::optional<MemSpeedSource> Decode(const std::string& text) {
    char path[64] = {}, type[8] = {}, kind[8] = {};
    unsigned off = 0;
    double k = 0.0;
    if (std::sscanf(text.c_str(), "%63s +0x%x %7s %7s k=%lg", path, &off, type, kind, &k) != 5) return std::nullopt;
    MemSpeedSource s{path, off, std::string(type) == "float", std::string(kind) == "speed", k};
    std::string root;
    int64_t child = 0;
    if ((!s.isFloat && std::string(type) != "int32") || (!s.speedLike && std::string(kind) != "time") || !s.Valid()
        || !SplitPath(s.path, root, child) || off > 0x100000)
        return std::nullopt;
    return s;
}

// The value now, following the path from its root (one pointer at most); nullopt if unreadable.
inline std::optional<double> ReadValue(const ReadMemory& read, const MemSpeedSource& s, uintptr_t root) {
    std::string name;
    int64_t child = -1;
    if (!root || !read || !SplitPath(s.path, name, child)) return std::nullopt;
    uintptr_t at = root;
    if (child >= 0) {
        uint64_t p = 0;
        if (!read(root + static_cast<uintptr_t>(child), &p, 8) || !PlausiblePointer(p)) return std::nullopt;
        at = static_cast<uintptr_t>(p);
    }
    uint8_t raw[4];
    if (!read(at + s.offset, raw, 4)) return std::nullopt;
    if (s.isFloat) {
        float f = 0.f;
        std::memcpy(&f, raw, 4);
        if (!std::isfinite(f)) return std::nullopt;
        return f;
    }
    int32_t n = 0;
    std::memcpy(&n, raw, 4);
    return n;
}

// The ratio that turns a hit's values into the samples' attack times.
inline double RatioOf(const MemHit& h, const std::vector<MemSample>& samples) {
    if (h.values.size() != samples.size() || samples.empty()) return 0.0;
    double sum = 0.0;
    for (size_t i = 0; i < samples.size(); ++i)
        sum += h.speedLike ? h.values[i] * samples[i].attackMs : samples[i].attackMs / h.values[i];
    return sum / static_cast<double>(samples.size());
}

// How many attack speeds the samples cover with at least two shots each (times within 4% are one).
inline int SpeedsCovered(const std::vector<MemSample>& samples) {
    std::vector<float> t;
    for (const auto& s : samples) t.push_back(s.attackMs);
    std::sort(t.begin(), t.end());
    int speeds = 0;
    for (size_t i = 0; i < t.size();) {
        size_t j = i + 1;
        while (j < t.size() && t[j] <= t[i] * 1.04f) ++j;
        if (j - i >= 2) ++speeds;
        i = j;
    }
    return speeds;
}

// The value to adopt, once there are enough shots: at least kShots over at least two attack speeds, and
// the best hit in step within 1.5%. Among hits about as close, the one read most directly (no pointer)
// wins, as the steadiest across patches and restarts.
// shortcut: "clear best" is a tight fit, not a margin over the rest, since every hit that close predicts
// the same times on these shots; the per-shot check (MemorySpeedWatch) weeds out one that later parts
// ways. Upgrade if a wrong one is ever adopted: keep the runners-up and switch on a drop.
inline constexpr size_t kAdoptShots = 5;
inline std::optional<MemSpeedSource> Adoptable(const std::vector<MemSample>& samples, const std::vector<MemHit>& hits) {
    if (samples.size() < kAdoptShots || hits.empty() || SpeedsCovered(samples) < 2) return std::nullopt;
    const MemHit& best = hits.front();
    if (best.spread > 0.015f) return std::nullopt;
    const MemHit* pick = &best;
    for (const auto& h : hits)
        if (h.spread <= best.spread + 0.005f && h.path.find('[') == std::string::npos && pick->path.find('[') != std::string::npos) pick = &h;
    MemSpeedSource s{pick->path, pick->offset, pick->isFloat, pick->speedLike, RatioOf(*pick, samples)};
    if (!s.Valid()) return std::nullopt;
    return s;
}

// The adopted value's record: each shot's reading at the channel's start against the attack time the
// shot then showed (end animation, or the game's own figure). A miss is more than 10% off. Three misses
// in the last six shots drop it; one loaded from the config (not yet seen working this session) goes
// at two misses before its third hit.
class MemorySpeedWatch {
public:
    static constexpr float kMissShare = 0.10f;
    enum class Check { None, Hit, Miss, Dropped };

    void Adopt(const MemSpeedSource& s, bool verified) {
        m_source = s;
        m_verified = verified;
        m_recent.clear();
        m_hits = m_misses = 0;
    }
    void Drop() { Adopt({}, false); }
    const MemSpeedSource* Source() const { return m_source.Valid() ? &m_source : nullptr; }
    bool Verified() const { return m_verified; }
    int Hits() const { return m_hits; }
    int Misses() const { return m_misses; }

    Check Verify(float predictedMs, float measuredMs) {
        if (!Source() || predictedMs <= 0.f || measuredMs <= 0.f) return Check::None;
        const bool hit = std::fabs(predictedMs - measuredMs) <= measuredMs * kMissShare;
        hit ? ++m_hits : ++m_misses;
        m_recent.push_back(hit);
        if (m_recent.size() > 6) m_recent.erase(m_recent.begin());
        const int recentMisses = static_cast<int>(std::count(m_recent.begin(), m_recent.end(), false));
        if (recentMisses >= 3 || (!m_verified && m_misses >= 2)) {
            Drop();
            return Check::Dropped;
        }
        if (!m_verified && m_hits >= 3) m_verified = true;
        return hit ? Check::Hit : Check::Miss;
    }

private:
    MemSpeedSource m_source;
    bool m_verified = false;
    std::vector<bool> m_recent;
    int m_hits = 0, m_misses = 0;
};

}  // namespace RadarSnipe
