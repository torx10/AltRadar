#pragma once

// DEBUG, off by default (RadarConfig::QuestLogDebug): the character's quest flags, read from game
// memory. The SDK has no quest service, so this walks the game's own structures with offsets
// borrowed from immo0815/immo-poe (MIT, docs/reading-quest-steps.md: the pointer chain, the
// 9-byte record format, how a quest's current step is picked) and Gordin/GameHelper2 (the 0.5.5g
// AreaInstance layout). A game patch can move them, so:
//   - every read goes through the host's guarded Memory.Read (a bad address returns false; nothing
//     here dereferences game memory itself), and every size and loop is bounded;
//   - every hop must be a plausible pointer and the records must pass immo-poe's guards, or the
//     read fails with a reason instead of guessing;
//   - a read only counts when the flags it finds name something the character has done (Visited-G1_1:
//     every character starts in The Riverbank), so a vector that merely looks right is not taken;
//   - when the expected offsets fail, nearby offsets are tried one hop at a time, then the last three
//     hops together.
// The quest tables (QuestData.h) come from the PoE2 data export, so nothing is read from the
// game's files at runtime.

#include "QuestData.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace RadarQuest {

using ReadFn = std::function<bool(uintptr_t addr, void* out, size_t size)>;

struct ChainOffsets {
    int rootDerefs = 1;           // the "Game States" address holds the GameState pointer
    uint32_t inGameState = 0x90;  // GameState.States 0x50 + InGameStateIndex 4 * entry 0x10
    uint32_t areaInstance = 0x290;
    uint32_t serverData = 0x5C8;  // AreaInstance.PlayerInfo (inline; its first qword is ServerData), 1.0
    uint32_t flagOwner = 0x60;
    uint32_t flagSet = 0x188;
    uint32_t records = 0x250;     // std::vector of 9-byte records: u8 chunk, then 64 flag bits; 0x248 before 1.0
    bool operator==(const ChainOffsets&) const = default;
};

inline constexpr const char* kHopNames[] = {"Game States", "GameState", "InGameState", "AreaInstance",
                                            "ServerData", "QuestFlagOwner", "QuestFlagSet"};
inline constexpr size_t kMaxRecords = 4096;

enum class ReadStatus { Off, NoRoot, BadPointer, BadRecords, NewerGame, Ok };

inline const char* StatusName(ReadStatus s) {
    switch (s) {
        case ReadStatus::Off: return "off";
        case ReadStatus::NoRoot: return "no Game States address";
        case ReadStatus::BadPointer: return "pointer chain broken";
        case ReadStatus::BadRecords: return "flag records not valid";
        case ReadStatus::NewerGame: return "game newer than AltRadar's quest data";
        case ReadStatus::Ok: return "ok";
    }
    return "?";
}

// A read is the quest flags when it holds every flag of any one group.
using Proofs = std::vector<std::vector<uint32_t>>;

struct FlagRead {
    ReadStatus status = ReadStatus::Off;
    std::string why;               // what failed, for the debug tab
    std::vector<uintptr_t> hops;   // address reached at each hop (kHopNames)
    size_t records = 0;
    std::vector<uint32_t> rows;    // set QuestFlags rows, ascending
    size_t unknownRows = 0;        // rows past kFlagCount (game data newer than AltRadar's)
};

// User-mode, 8-byte aligned: what any object pointer on Windows x64 looks like.
inline bool PlausiblePtr(uint64_t p) { return p >= 0x10000 && p < 0x7FFFFFFFFFFFull && (p & 7) == 0; }

inline FlagRead ReadFlags(const ReadFn& read, uintptr_t root, const ChainOffsets& o, uint32_t knownRows) {
    FlagRead r;
    if (!root) {
        r.status = ReadStatus::NoRoot;
        r.why = "POE2Fixer did not provide the \"Game States\" address";
        return r;
    }
    auto fail = [&](ReadStatus s, std::string why) {
        r.status = s;
        r.why = std::move(why);
        r.rows.clear();
        return r;
    };
    auto ptrAt = [&](uintptr_t addr, uint64_t& out) { return read(addr, &out, sizeof(out)) && PlausiblePtr(out); };
    auto hex = [](uint64_t v) {
        char b[24];
        std::snprintf(b, sizeof(b), "0x%llX", static_cast<unsigned long long>(v));
        return std::string(b);
    };

    uintptr_t cur = root;
    r.hops.push_back(cur);
    for (int i = 0; i < o.rootDerefs; ++i) {
        uint64_t p = 0;
        if (!ptrAt(cur, p)) return fail(ReadStatus::BadPointer, "GameState: no pointer at the Game States address");
        cur = static_cast<uintptr_t>(p);
    }
    r.hops.push_back(cur);
    const uint32_t steps[] = {o.inGameState, o.areaInstance, o.serverData, o.flagOwner, o.flagSet};
    for (size_t i = 0; i < std::size(steps); ++i) {
        uint64_t p = 0;
        if (!ptrAt(cur + steps[i], p))
            return fail(ReadStatus::BadPointer, std::string(kHopNames[i + 2]) + ": no pointer at +" + hex(steps[i]));
        cur = static_cast<uintptr_t>(p);
        r.hops.push_back(cur);
    }

    uint64_t vec[2] = {0, 0};
    if (!read(cur + o.records, vec, sizeof(vec))) return fail(ReadStatus::BadRecords, "records: unreadable");
    const uint64_t begin = vec[0], end = vec[1];
    if (begin == 0 || end <= begin || begin >= 0x7FFFFFFFFFFFull)
        return fail(ReadStatus::BadRecords, "records: empty or not a vector");
    const uint64_t size = end - begin;
    if (size % 9 != 0) return fail(ReadStatus::BadRecords, "records: size is not a multiple of 9");
    r.records = static_cast<size_t>(size / 9);
    if (r.records > kMaxRecords) return fail(ReadStatus::BadRecords, "records: implausibly many");
    std::vector<uint8_t> buf(static_cast<size_t>(size));
    if (!read(static_cast<uintptr_t>(begin), buf.data(), buf.size()))
        return fail(ReadStatus::BadRecords, "records: unreadable");
    // Room for the flags a big patch adds after QuestData.h was generated, but not for garbage.
    const int maxChunk = static_cast<int>((knownRows + 4096) / 64);
    int previous = -1;
    for (size_t i = 0; i < r.records; ++i) {
        const int chunk = buf[i * 9];
        if (chunk <= previous) return fail(ReadStatus::BadRecords, "records: chunks not in order");
        if (chunk > maxChunk) return fail(ReadStatus::BadRecords, "records: chunk past the flag table");
        previous = chunk;
        uint64_t word = 0;
        std::memcpy(&word, &buf[i * 9 + 1], sizeof(word));  // records straddle the 8-byte grid
        for (uint32_t bit = 0; bit < 64; ++bit)
            if (word >> bit & 1) {
                const uint32_t row = static_cast<uint32_t>(chunk) * 64 + bit;
                if (row >= knownRows) ++r.unknownRows;
                r.rows.push_back(row);
            }
    }
    if (r.rows.empty()) return fail(ReadStatus::BadRecords, "records: no flag set");
    r.status = ReadStatus::Ok;
    return r;
}

inline uint32_t FlagRow(std::string_view id) {
    for (int i = 0; i < RadarQuestData::kFlagCount; ++i)
        if (id == RadarQuestData::kFlagIds[i]) return static_cast<uint32_t>(i);
    return UINT32_MAX;
}

inline bool HasRow(const std::vector<uint32_t>& rows, uint32_t row) {
    return std::binary_search(rows.begin(), rows.end(), row);
}

inline bool HasProof(const std::vector<uint32_t>& rows, const Proofs& proofs) {
    return std::any_of(proofs.begin(), proofs.end(), [&](const std::vector<uint32_t>& group) {
        return std::all_of(group.begin(), group.end(), [&](uint32_t row) { return HasRow(rows, row); });
    });
}

// A structurally good read that lacks the proof flags is not the quest flags, or a patch moved the
// rows: it fails, saying so. One with flags past AltRadar's table is the game after a patch: every
// row may have moved, so none is used (a wrong one would tick the wrong campaign step for good)
// until QuestData.h is regenerated.
inline FlagRead Proven(FlagRead r, const Proofs& proofs) {
    if (r.status != ReadStatus::Ok) return r;
    if (!HasProof(r.rows, proofs)) {
        r.status = ReadStatus::BadRecords;
        r.why = "flags read, but neither Visited-G1_1 (The Riverbank) nor CompletedSkillGemTutorial with "
                "MillerDefeated is among them: a patch that moved the quest flags, or offsets that point at "
                "something else";
        r.rows.clear();
        return r;
    }
    if (r.unknownRows > 0) {
        r.status = ReadStatus::NewerGame;
        r.why = std::to_string(r.unknownRows) + " flag(s) past AltRadar's quest table: the game was patched after "
                "AltRadar's quest data was made, so its flags are not used until AltRadar is updated";
        r.rows.clear();
    }
    return r;
}

// The flag set was found: usable, or the right one from a newer game.
inline bool Located(const FlagRead& r) { return r.status == ReadStatus::Ok || r.status == ReadStatus::NewerGame; }

// Where the tail search looks, around the expected offsets: wide enough for a patch that grows each of
// the three objects by a few fields, small enough to stay a few hundred reads.
// shortcut: ServerData moving together with the tail is not searched, add it if a patch does that.
inline constexpr uint32_t kOwnerFrom = 0x20, kOwnerTo = 0xA0;
inline constexpr uint32_t kSetFrom = 0x108, kSetTo = 0x208;
inline constexpr uint32_t kRecordsFrom = 0x1C8, kRecordsTo = 0x2C8;

// The expected offsets; when they fail, each hop moved by up to 0x20 on its own, with and without
// the root dereference; then QuestFlagOwner, QuestFlagSet and the records moved together (one patch
// can grow all three objects). A list that has the records' shape but not the proof flags is named
// in the failure, so a report says where to look.
inline FlagRead FindFlags(const ReadFn& read, uintptr_t root, const ChainOffsets& expected, uint32_t knownRows,
                          const Proofs& proofs, ChainOffsets& found) {
    std::string nearMiss;
    auto attempt = [&](const ChainOffsets& c) {
        FlagRead raw = ReadFlags(read, root, c, knownRows);
        if (raw.status == ReadStatus::Ok && nearMiss.empty() && !HasProof(raw.rows, proofs)) {
            char b[200];
            std::snprintf(b, sizeof(b),
                          "; a list without the proof flags is at ServerData +0x%X, owner +0x%X, set +0x%X, records "
                          "+0x%X (%zu records, %zu flags)",
                          c.serverData, c.flagOwner, c.flagSet, c.records, raw.records, raw.rows.size());
            nearMiss = b;
        }
        return Proven(std::move(raw), proofs);
    };
    FlagRead first = attempt(expected);
    if (Located(first) || first.status == ReadStatus::NoRoot) {
        found = expected;
        return first;
    }
    uint32_t ChainOffsets::* const fields[] = {&ChainOffsets::serverData, &ChainOffsets::flagOwner,
                                                &ChainOffsets::flagSet,    &ChainOffsets::records,
                                                &ChainOffsets::areaInstance, &ChainOffsets::inGameState};
    uintptr_t serverData = first.hops.size() > 4 ? first.hops[4] : 0;
    ChainOffsets toServerData = expected;
    for (int derefs : {expected.rootDerefs, 1 - expected.rootDerefs}) {
        ChainOffsets o = expected;
        o.rootDerefs = derefs;
        if (derefs != expected.rootDerefs) {
            FlagRead r = attempt(o);
            if (Located(r)) {
                found = o;
                return r;
            }
            if (!serverData && r.hops.size() > 4) {
                serverData = r.hops[4];
                toServerData = o;
            }
        }
        for (auto field : fields)
            for (int delta = -0x20; delta <= 0x20; delta += 8) {
                if (delta == 0) continue;
                ChainOffsets c = o;
                c.*field = static_cast<uint32_t>(static_cast<int>(c.*field) + delta);
                FlagRead r = attempt(c);
                if (Located(r)) {
                    found = c;
                    return r;
                }
            }
    }
    if (serverData) {
        // One block read per object, and a full read only where a vector of 9-byte records could be.
        uint64_t owners[(kOwnerTo - kOwnerFrom) / 8 + 1] = {};
        uint64_t sets[(kSetTo - kSetFrom) / 8 + 1] = {};
        uint64_t recs[(kRecordsTo - kRecordsFrom) / 8 + 2] = {};
        if (read(serverData + kOwnerFrom, owners, sizeof(owners)))
            for (size_t a = 0; a < std::size(owners); ++a) {
                if (!PlausiblePtr(owners[a]) || !read(static_cast<uintptr_t>(owners[a]) + kSetFrom, sets, sizeof(sets)))
                    continue;
                for (size_t b = 0; b < std::size(sets); ++b) {
                    if (!PlausiblePtr(sets[b]) || !read(static_cast<uintptr_t>(sets[b]) + kRecordsFrom, recs, sizeof(recs)))
                        continue;
                    for (size_t k = 0; k + 1 < std::size(recs); ++k) {
                        const uint64_t begin = recs[k], end = recs[k + 1];
                        if (!PlausiblePtr(begin) || end <= begin || (end - begin) % 9 != 0 ||
                            (end - begin) / 9 > kMaxRecords)
                            continue;
                        ChainOffsets c = toServerData;
                        c.flagOwner = kOwnerFrom + static_cast<uint32_t>(a) * 8;
                        c.flagSet = kSetFrom + static_cast<uint32_t>(b) * 8;
                        c.records = kRecordsFrom + static_cast<uint32_t>(k) * 8;
                        FlagRead r = attempt(c);
                        if (Located(r)) {
                            found = c;
                            return r;
                        }
                    }
                }
            }
    }
    first.why += nearMiss;
    return first;  // the expected offsets' failure says the most
}

// Reads at most once a second while enabled, keeps the last good read, and notices a read that
// loses flags (progress only gains), which means the offsets drifted onto something else.
class QuestLogReader {
public:
    using Clock = std::chrono::steady_clock;

    struct State {
        FlagRead last;                 // the latest read, good or not
        std::vector<uint32_t> rows;    // the last good read's flags
        Clock::time_point goodAt{};
        ChainOffsets offsets;          // the offsets that last worked
        bool corrected = false;        // they differ from the expected ones
        size_t cleared = 0;            // flags the last good read lost against the one before
        std::string character;
        bool any = false;              // at least one good read for this character
    };

    void Update(const ReadFn& read, const std::function<uintptr_t()>& root, bool enabled,
                const std::string& character, Clock::time_point now) {
        if (!enabled) {
            if (m_state.any || m_state.last.status != ReadStatus::Off) *this = QuestLogReader{};
            return;
        }
        if (now - m_readAt < std::chrono::seconds(1)) return;
        m_readAt = now;
        if (character != m_state.character) {  // another character: its own flags, none to compare
            m_state.rows.clear();
            m_state.any = false;
            m_state.cleared = 0;
            m_state.character = character;
        }
        const uintptr_t base = root ? root() : 0;
        FlagRead r = m_searchNeeded ? FlagRead{}
                                    : Proven(ReadFlags(read, base, m_state.offsets, RadarQuestData::kFlagCount), proofs());
        if (!Located(r) && (m_searchNeeded || now - m_searchAt >= std::chrono::seconds(10))) {
            m_searchAt = now;
            m_searchNeeded = false;
            ChainOffsets found;
            r = FindFlags(read, base, ChainOffsets{}, RadarQuestData::kFlagCount, proofs(), found);
            if (Located(r)) {
                m_state.offsets = found;
                m_state.corrected = !(found == ChainOffsets{});
            }
        }
        if (r.status == ReadStatus::Ok) {
            size_t lost = 0;
            for (uint32_t row : m_state.rows)
                if (!HasRow(r.rows, row)) ++lost;
            m_state.cleared = lost;
            if (lost > 0) m_searchNeeded = true;  // look again next second
            m_state.rows = r.rows;
            m_state.goodAt = now;
            m_state.any = true;
        }
        m_state.last = std::move(r);
    }

    const State& Get() const { return m_state; }

    bool Has(uint32_t row) const { return HasRow(m_state.rows, row); }

    // Visited-G1_1 is set on entering The Riverbank, where every character starts; the second group
    // is the proof used before, kept so a character that somehow lacks the first still reads.
    static const Proofs& proofs() {
        static const Proofs groups = {{FlagRow("Visited-G1_1")},
                                      {FlagRow("CompletedSkillGemTutorial"), FlagRow("MillerDefeated")}};
        return groups;
    }

private:
    State m_state;
    Clock::time_point m_readAt{};
    Clock::time_point m_searchAt{};
    bool m_searchNeeded = false;
};

// DEBUG, on a button: look for the list QuestStates columns 130/146 point into. 8 quests (one in
// the campaign, Finding the Forge) complete only through it, and no public schema or project has
// decoded it. Every vector header near the quest flags (QuestFlagOwner, QuestFlagSet) and in
// ServerData is read once, as 2, 4 and 8-byte elements, and ranked by how many of its values are
// values those columns use. A character that has finished Finding the Forge should show 4026.
struct ListCandidate {
    const char* where = "";
    uint32_t offset = 0;      // of the vector header in `where`
    int elementSize = 0;      // 2, 4 or 8 (the low 4 bytes counted)
    size_t count = 0;
    size_t known = 0;         // elements that are values the columns use
    bool has4026 = false;     // Finding the Forge's
    std::vector<uint32_t> sample;
};

inline std::vector<ListCandidate> ScanForStateLists(const ReadFn& read, const FlagRead& chain, size_t keep = 12) {
    std::vector<ListCandidate> out;
    if (chain.hops.size() < 7) return out;
    const struct { const char* name; uintptr_t base; size_t size; } regions[] = {
        {"QuestFlagOwner", chain.hops[5], 0x1000}, {"QuestFlagSet", chain.hops[6], 0x1000}, {"ServerData", chain.hops[4], 0x8000}};
    auto isKnown = [](uint32_t v) {
        return std::binary_search(std::begin(RadarQuestData::kExtraValues), std::end(RadarQuestData::kExtraValues),
                                  static_cast<int>(v));
    };
    size_t budget = 8u << 20;  // bytes of list bodies read, at most
    for (const auto& region : regions) {
        std::vector<uint8_t> head(region.size);
        for (size_t page = 0; page < region.size; page += 0x1000)  // a page that fails stays zero
            if (!read(region.base + page, head.data() + page, std::min<size_t>(0x1000, region.size - page)))
                std::fill(head.begin() + page, head.begin() + std::min(region.size, page + 0x1000), 0);
        for (size_t off = 0; off + 16 <= region.size; off += 8) {
            uint64_t begin = 0, end = 0;
            std::memcpy(&begin, &head[off], 8);
            std::memcpy(&end, &head[off + 8], 8);
            if (!PlausiblePtr(begin) || end <= begin || end - begin > 0x10000 || end - begin < 4) continue;
            const size_t size = static_cast<size_t>(end - begin);
            if (size > budget) break;
            budget -= size;
            std::vector<uint8_t> body(size);
            if (!read(static_cast<uintptr_t>(begin), body.data(), size)) continue;
            for (int es : {2, 4, 8}) {
                if (size % es != 0) continue;
                ListCandidate c{region.name, static_cast<uint32_t>(off), es, size / es};
                for (size_t i = 0; i < c.count; ++i) {
                    uint32_t v = 0;
                    std::memcpy(&v, &body[i * es], es == 2 ? 2 : 4);
                    if (isKnown(v)) ++c.known;
                    c.has4026 |= v == 4026;
                    if (c.sample.size() < 10) c.sample.push_back(v);
                }
                if (c.known >= 2) out.push_back(std::move(c));
            }
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const ListCandidate& a, const ListCandidate& b) {
        if (a.has4026 != b.has4026) return a.has4026;
        return a.known * b.count > b.known * a.count || (a.known * b.count == b.known * a.count && a.known > b.known);
    });
    if (out.size() > keep) out.resize(keep);
    return out;
}

// Where each quest stands, from a set of flags (immo-poe, Part 3): a step holds when its present
// flags are all set and its missing flags none; steps run by Order DESCENDING (a quest's last
// state is Order 0; ties keep table order), and the current step is the LAST one that holds.
// A step with no present flags never counts: 157 of the 159 in 0.5.5 depend on two condition
// arrays QuestStates has besides the flags (columns 130 and 146, pointing into a table AltRadar
// cannot read), so it would otherwise "hold" for every character (an Act 1 character showed the
// endgame Breach quest in progress, and Finding the Forge would read complete for everyone).
// shortcut: such a step is skipped, so a quest whose last step only has those conditions shows
// the step before it; decode columns 130/146 if that ever matters.
struct QuestStep {
    int quest = -1;
    int current = -1;  // index into states, -1 = not started
    bool complete = false;
    int holding = 0;   // how many steps hold (several is ordinary: steps are cumulative)
    // The current step has conditions outside the flags, or a later step has only those: the
    // quest may be further along than shown (Finding the Forge completes on such a step).
    bool uncertain = false;
};

inline std::vector<QuestStep> QuestProgress(const RadarQuestData::Quest* quests, size_t questCount,
                                            const RadarQuestData::State* states, size_t stateCount,
                                            const uint16_t* refs, std::vector<uint32_t> setRows) {
    std::sort(setRows.begin(), setRows.end());  // the reader's rows already are; any caller's may not be
    auto isSet = [&](uint32_t row) { return std::binary_search(setRows.begin(), setRows.end(), row); };
    std::vector<std::vector<int>> byQuest(questCount);
    for (size_t i = 0; i < stateCount; ++i)
        if (states[i].quest < questCount) byQuest[states[i].quest].push_back(static_cast<int>(i));
    std::vector<QuestStep> out;
    out.reserve(questCount);
    for (size_t q = 0; q < questCount; ++q) {
        auto& steps = byQuest[q];
        std::stable_sort(steps.begin(), steps.end(), [&](int a, int b) { return states[a].order > states[b].order; });
        QuestStep step;
        step.quest = static_cast<int>(q);
        for (int s : steps) {
            const auto& st = states[s];
            if (st.presentCount == 0) continue;  // not decidable from the flags (see above)
            bool holds = true;
            for (uint16_t k = 0; holds && k < st.presentCount; ++k) holds = isSet(refs[st.present + k]);
            for (uint16_t k = 0; holds && k < st.missingCount; ++k) holds = !isSet(refs[st.missing + k]);
            if (!holds) continue;
            ++step.holding;
            step.current = s;
        }
        step.complete = step.current >= 0 && states[step.current].order == 0;
        if (step.current >= 0 && !step.complete) {
            step.uncertain = states[step.current].extra;
            for (int s : steps)
                step.uncertain |= states[s].presentCount == 0 && states[s].order < states[step.current].order;
        }
        out.push_back(step);
    }
    return out;
}

// The areas the main story has moved on from: a main quest whose current step (or completion) is
// past every one of its steps pinned to an area (QuestStates map pins), and none still to come is
// pinned there. A quest marked uncertain does not count. Each area once.
inline std::vector<std::string> AreasLeftBehind(const std::vector<QuestStep>& progress) {
    using namespace RadarQuestData;
    std::vector<std::string> out;
    auto split = [](std::string_view list, std::vector<std::string>& into) {
        while (!list.empty()) {
            const size_t bar = list.find('|');
            into.emplace_back(list.substr(0, bar));
            list = bar == std::string_view::npos ? std::string_view{} : list.substr(bar + 1);
        }
    };
    for (const auto& q : progress) {
        if (q.current < 0 || q.uncertain || !kQuests[q.quest].main) continue;
        const int now = kStates[q.current].order;
        std::vector<std::string> earlier, still;
        for (const auto& s : kStates)
            if (s.quest == q.quest) split(s.areas, s.order > now ? earlier : still);
        for (const auto& a : earlier)
            if (std::find(still.begin(), still.end(), a) == still.end() && std::find(out.begin(), out.end(), a) == out.end())
                out.push_back(a);
    }
    return out;
}

inline std::vector<QuestStep> QuestProgress(const std::vector<uint32_t>& setRows) {
    using namespace RadarQuestData;
    return QuestProgress(kQuests, std::size(kQuests), kStates, std::size(kStates), kFlagRefs, setRows);
}

} // namespace RadarQuest
