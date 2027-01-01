// Self-checks for AltRadar's file and pattern logic. No game or host needed.
// Build and run from the repo root (CI does this before every build):
//   g++ -std=c++20 -IPlugins/AltRadar -IPOEFixer/imgui Plugins/AltRadar/tests/self_test.cpp -o self_test && ./self_test
#include <ctime>
#ifndef _WIN32
// Map the MSVC-only functions the data code uses, so this also runs on Linux.
#include <cmath>
#include <limits>
#include <cstdio>
#include <cstring>
#include <thread>
#define localtime_s(tmOut, timeIn) localtime_r(timeIn, tmOut)
#define sscanf_s sscanf  // only used with %d, where the two behave the same
#endif

#undef NDEBUG
#include "data/AltRadarVersion.h"
#include "data/DisplayRulesStore.h"
#include "data/IconTables.h"
#include "data/IdentifyShortcut.h"
#include "data/PathField.h"
#include "data/PathArrows.h"
#include "data/PathDismissals.h"
#include "data/PathService.h"
#include "data/QuestLog.h"
#include "data/Heading.h"
#include "data/Incursion.h"
#include "data/LabelSpots.h"
#include "data/MapContent.h"
#include "data/MemoryDiff.h"
#include "data/ExitDestination.h"
#include "data/CampaignGuide.h"
#include "data/CampaignErrands.h"
#include "data/CampaignRewards.h"
#include "data/OffsetFinder.h"
#include "data/ActionChecks.h"
#include "data/UiAutofind.h"
#include "data/AreaCensus.h"
#include "data/OffsetChecks.h"
#include "data/OffsetLibrary.h"
#include "data/PathMatcher.h"
#include "data/FarEntityScan.h"
#include "data/OffsetRepair.h"
#include "tests/far_scan_fake.h"
#include "data/RadarConfig.h"
#include "data/RadarStatus.h"
#include "data/RoomTargets.h"
#include "data/RuleGroups.h"
#include "data/TargetDatabase.h"
#include "data/WalkableMask.h"
#include "data/UiPanels.h"
#include "data/Presets.h"
#include "data/Debounce.h"
#include "data/Expedition.h"
#include "data/ExpeditionMemory.h"
#include "data/ExpeditionPlan.h"
#include "data/AzmeriSpirits.h"
#include "data/EncounterState.h"
#include "data/SnipeGameWindow.h"
#include "data/SnipeMemoryFinder.h"
#include "data/SnipeTiming.h"

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <iterator>
#include <sstream>
#include <string>

namespace fs = std::filesystem;
using namespace RadarData;

static bool Matches(const char* pattern, const char* candidate) {
    return MatchPattern(CompilePattern(pattern), candidate);
}

static std::string ReadAll(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static void WriteRaw(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

static void TestPathMatcher() {
    // Patterns from the shipped acts/endgame/ignore files that the old matcher missed.
    assert(Matches("*RitualRuneObject*", "Metadata/Terrain/Leagues/Ritual/RitualRuneObject"));
    assert(Matches("*RitualRuneObject*", "Metadata/MiscellaneousObjects/Ritual/RitualRuneObject_Interactable"));
    assert(Matches("*Doodad*", "Metadata/Terrain/Doodads/RockDoodad"));
    assert(Matches("Metadata/*/Boss", "Metadata/Monsters/Act1/Boss"));
    assert(Matches("Metadata/Terrain/Desert/BuriedCity/Features/QueenKabalaRoom_*_meta*",
                   "Metadata/Terrain/Desert/BuriedCity/Features/QueenKabalaRoom_a_b_meta.tdtx"));
    // Still no false matches.
    assert(!Matches("*RitualRuneObject*", "Metadata/Terrain/Leagues/Ritual/RitualAltar"));
    assert(!Matches("Metadata/*/Boss", "Metadata/Monsters/BossMinion"));
    assert(!Matches("*Doodad*", "Metadata/Chests/Strongbox"));
    // Behaviour kept from before: case-insensitive, extension and tile-suffix rules,
    // and a lone trailing '*' matching as prefix or suffix.
    assert(Matches("metadata/chests/strongbox", "Metadata/Chests/Strongbox"));
    assert(Matches("Metadata/Terrain/Arena.tdtx:[]", "Metadata/Terrain/Arena.tdbx:1-y:1"));
    assert(!Matches("Metadata/Terrain/Arena:1-y:1", "Metadata/Terrain/Arena:2-y:1"));
    assert(Matches("Metadata/Monsters/Boss*", "Metadata/Monsters/BossPhase2"));
    assert(Matches("AldurRuneEncounterController*", "Metadata/Leagues/AldurRuneEncounterController"));
    assert(!Matches("", "anything"));
}

static std::vector<FarScanFake::Entity> FarScanArea() {
    std::vector<FarScanFake::Entity> e;
    for (uint32_t i = 0; i < 50; ++i) e.push_back({"Metadata/Terrain/Doodads/Decoration", RadarFar::kDecorationId + i});
    e.push_back({"Metadata/Chests/StrongBoxes/Arcanist", 10, 1000.f, 2000.f, -1, 0});
    e.push_back({"Metadata/Chests/Barrels/Barrel1", 11, 1100.f, 2000.f, -1, 1});            // opened
    e.push_back({"Metadata/Monsters/Wolves/Wolf", 12, 1200.f, 2000.f, 2});                  // rare
    e.push_back({"Metadata/Monsters/Wolves/Wolf", 13, 1300.f, 2000.f, 0});                  // normal
    e.push_back({"Metadata/Monsters/Wolves/WolfBoss", 14, 1400.f, 2000.f, 3});              // unique
    e.push_back({"Metadata/Shrines/Shrine", 15, 1500.f, 2000.f});
    e.push_back({"Metadata/Terrain/Gallows/Act1/1_4/Objects/DeadMessengerChest", 16, 1600.f, 2000.f});
    e.push_back({"Metadata/Terrain/Gallows/Act3/3_8/Objects/Something", 17, 1700.f, 2000.f, -1, -1, "G3_8_ParasiteRareActive"});
    e.push_back({"Metadata/NPC/Somebody", 18, 1800.f, 2000.f});                             // not wanted
    e.push_back({"Metadata/Chests/Chest1", 19, 1900.f, 2000.f, 1, 0});                     // magic chest
    e.push_back({"Metadata/Chests/Barrels/Barrel1", 20, 2000.f, 2000.f, -1, 0});            // plain barrel
    e.push_back({"Metadata/MiscellaneousObjects/Azmeri/AzmeriResourceBase", 21, 2100.f, 2000.f});
    e.push_back({"Metadata/MiscellaneousObjects/Azmeri/AzmeriFuelResupply", 22, 2200.f, 2000.f});  // not a deposit
    return e;
}

static std::vector<RadarFar::FarEntity> RunFarScan(FarScanFake::Memory& mem, uintptr_t area, int slice,
                                                   RadarFar::PassStats& stats, RadarFar::Kinds kinds = {}) {
    const RadarFar::ReadFn read = [&](uintptr_t a, void* out, size_t n) { return mem.Read(a, out, n); };
    RadarFar::FarEntityScanner scan;
    scan.SetKinds(kinds);
    std::vector<CompiledPattern> landmarks = {CompilePattern("entity:Metadata/Terrain/Gallows/Act1/1_4/Objects/DeadMessengerChest"),
                                              CompilePattern("minimap:G3_8_ParasiteRare")};
    if (!scan.Begin(read, area, landmarks)) {
        stats = scan.Last();
        return {};
    }
    int steps = 0;
    for (int calls = 0; calls < 10000; ++calls) {
        int left = slice;
        if (scan.Step(read, [&] { return --left <= 0; })) break;
        ++steps;
    }
    stats = scan.Last();
    return scan.Results();
}

static void TestFarEntityScan() {
    FarScanFake::Memory mem;
    FarScanFake::World world(mem);
    const uintptr_t root = world.BuildChain();
    world.BuildMap(0x40000000, FarScanArea());
    const RadarFar::ReadFn read = [&](uintptr_t a, void* out, size_t n) { return mem.Read(a, out, n); };
    assert(RadarFar::AreaInstanceAddress(read, root, RadarQuest::ChainOffsets{}) == 0x40000000);
    RadarQuest::ChainOffsets moved;
    moved.areaInstance = 0x298;
    assert(RadarFar::AreaInstanceAddress(read, root, moved) == 0);

    RadarFar::PassStats all, sliced;
    const auto found = RunFarScan(mem, 0x40000000, 1000000, all);
    assert(all.complete && all.ended == "done");
    assert(all.nodes == 63 && all.decorations == 50 && all.entities == 13);
    assert(all.chests == 2 && all.monsters == 2 && all.shrines == 1 && all.landmarks == 2 && all.wisps == 1);
    std::set<uint32_t> ids;
    for (const auto& f : found) ids.insert(f.id);
    assert((ids == std::set<uint32_t>{10, 12, 14, 15, 16, 17, 19, 21}));
    for (const auto& f : found) {
        assert(f.worldY == 2000.f && f.terrainZ == -5.f);
        if (f.id == 14) assert(f.kind == RadarFar::Kind::Monster && f.rarity == 3);
        if (f.id == 10) assert(f.kind == RadarFar::Kind::Chest && f.chestComponent && f.path == L"Metadata/Chests/StrongBoxes/Arcanist");
        if (f.id == 17) assert(f.kind == RadarFar::Kind::Landmark && f.minimapComponent);
        if (f.id == 21) assert(f.kind == RadarFar::Kind::Wisp && f.animatedComponent && f.rarity == 0);
    }
    // Find far deposits alone: only the deposits; Far chests and rares alone: no deposits.
    RadarFar::PassStats wispsOnly, othersOnly;
    const auto deposits = RunFarScan(mem, 0x40000000, 1000000, wispsOnly, {false, true});
    assert(deposits.size() == 1 && deposits[0].id == 21 && wispsOnly.landmarks == 0);
    assert(RunFarScan(mem, 0x40000000, 1000000, othersOnly, {true, false}).size() == found.size() - 1);
    assert(othersOnly.wisps == 0);
    // The campaign step's targets alone: kept whatever their rarity, opened chests still not.
    RadarFar::PassStats targetsOnly;
    std::set<uint32_t> targetIds;
    for (const auto& f : RunFarScan(mem, 0x40000000, 1000000, targetsOnly,
                                    {false, false, "Metadata/Monsters/Wolves/Wolf|Metadata/Chests/Barrels/Barrel*"}))
        targetIds.insert(f.id);
    assert((targetIds == std::set<uint32_t>{12, 13, 14, 20}) && targetsOnly.targets == 4 && targetsOnly.wisps == 0);
    // One node per frame: the same result, over as many frames as nodes.
    const auto slow = RunFarScan(mem, 0x40000000, 1, sliced);
    assert(slow.size() == found.size() && sliced.complete && sliced.frames >= 63);
    // Decorations cost one read each: never their entity, path or components.
    assert(all.reads < 50 + 13 * 12);

    // Not a std::map where the sleeping map should be: a reason, nothing found.
    RadarFar::PassStats bad;
    assert(RunFarScan(mem, 0x30000000, 1000000, bad).empty() && !bad.complete && !bad.ended.empty());

    // A map that changes into a loop under the walk still ends.
    FarScanFake::Memory loopMem;
    FarScanFake::World loopWorld(loopMem);
    loopWorld.BuildMap(0x40000000, FarScanArea());
    const auto& nodes = loopWorld.lastNodes;
    loopMem.Put<uint64_t>(nodes.back() + 0x10, nodes.front());
    RadarFar::PassStats loop;
    RunFarScan(loopMem, 0x40000000, 1000000, loop);
    assert(!loop.ended.empty());

    // Garbage where the game's memory should be (a patch, a node freed and reused mid-walk): pointers
    // to other objects or random words. Every pass still ends, keeps at most what is there, and
    // (under -fsanitize=address) reads nothing outside its buffers.
    for (uint32_t seed = 1; seed <= 300; ++seed) {
        FarScanFake::Memory junk = mem;
        uint32_t r = seed;
        auto next = [&] { return r = r * 1664525u + 1013904223u; };
        std::vector<std::vector<uint8_t>*> blocks;
        for (auto& [start, bytes] : junk.blocks)
            if (start >= 0x60000000 && !bytes.empty()) blocks.push_back(&bytes);  // the map and entities
        for (int k = 0; k < 1 + static_cast<int>(seed % 40); ++k) {
            auto& bytes = *blocks[next() % blocks.size()];
            const size_t slot = next() % bytes.size() / 8 * 8;
            uint64_t v = seed % 2 ? 0x60000000 + (next() % 0x20000) * 8 : (uint64_t{next()} << 32 | next());
            std::memcpy(bytes.data() + slot, &v, std::min<size_t>(8, bytes.size() - slot));
        }
        RadarFar::PassStats st;
        const auto kept = RunFarScan(junk, 0x40000000, 7, st);
        assert(!st.ended.empty() && kept.size() <= 13);
    }
}

// The Riverbank's first steps name the game's own paths (NPCs.csv, Chests.csv, MonsterVarieties.csv):
// the route's paths matched nothing there, so the guide drew no path to them.
static void TestRiverbankTargets() {
    auto globsOf = [](std::string_view id) {
        for (const auto& s : RadarCampaign::kSteps)
            if (id == s.id) return std::string_view(s.globs);
        return std::string_view{};
    };
    assert(RadarFar::MatchesAnyTerm("Metadata/Terrain/Gallows/Act1/1_1/Objects/TutorialNPCZombie",
                                    globsOf("act1.riverbank.speak-wounded-man")));
    const auto chests = globsOf("act1.riverbank.loot-large-chests");
    for (const char* p : {"Metadata/Chests/GallowsTutorialChest1", "Metadata/Chests/GallowsTutorialChest2@3",
                          "Metadata/Chests/TutorialSupportGemChest"})
        assert(RadarFar::MatchesAnyTerm(p, chests));
    assert(!RadarFar::MatchesAnyTerm("Metadata/Chests/StrongBoxes/LargeStrongbox", chests));
    assert(RadarFar::MatchesAnyTerm("Metadata/Monsters/SwollenMiller/SwollenMillerBoss",
                                    globsOf("act1.riverbank.defeat-bloated-miller")));

    // The route named Anundr, the Sandworm, here; a dead minion must not tick the Devourer step.
    const auto devourer = globsOf("act1.mud-burrow.defeat-devourer");
    for (const char* p : {"Metadata/Monsters/MudBurrower/MudBurrowerHeadBoss",
                          "Metadata/Monsters/MudBurrower/MudBurrowerHeadBoss@12",
                          "Metadata/Monsters/MudBurrower/MudBurrowerHeadBossCampaignSTANDALONE_"})
        assert(RadarFar::MatchesAnyTerm(p, devourer));
    for (const char* p : {"Metadata/Monsters/MudBurrower/MudBurrowerHeadBossMinion1",
                          "Metadata/Monsters/MudBurrower/DevourerDuo/DevourerBossDuoHead"})
        assert(!RadarFar::MatchesAnyTerm(p, devourer));
    assert(RadarFar::MatchesAnyTerm("Metadata/Monsters/Quadrilla/QuadrillaBoss",
                                    globsOf("act3.jungle-ruins.kill-mighty-silverfist-2-skill-points")));
    assert(RadarFar::MatchesAnyTerm("Metadata/Monsters/VoodooKing/VoodooKingBoss2",
                                    globsOf("act1.freythorn.defeat-king-in-mists")));
    assert(!RadarFar::MatchesAnyTerm("Metadata/Monsters/VoodooKing/VoodooKingBoss2RitualPillar",
                                     globsOf("act1.freythorn.defeat-king-in-mists")));
    // Boss steps the route gave no entity get the area's boss (WorldAreas), its row's '_' dropped.
    assert(RadarFar::MatchesAnyTerm("Metadata/Monsters/QueenOfFilth/QueenofFilfthBoss_",
                                    globsOf("act3.apex-of-filth.kill-queen-of-filth")));
    assert(globsOf("act2.the-bone-pits.kill-hyenas-until-sun-clan-relic-drops").empty());
    assert(RadarFar::MatchesAnyTerm("Metadata/Terrain/Gallows/Act1/1_5/Objects/QuestChestBase",
                                    globsOf("act1.red-vale.activate-rust-obelisks")));
}

// A path goes once reached and stays gone; a click brings it back until you leave and return.
static void TestPathDismissals() {
    RadarPath::PathDismissals d;
    d.Observe(1, 100.f, 100.f, false);
    assert(!d.Hidden(1, 100.f, 100.f));
    d.Observe(1, 100.f, 100.f, true);   // reached
    d.Observe(1, 100.f, 100.f, false);  // walked off: still gone
    assert(d.Hidden(1, 100.f, 100.f));
    d.Toggle(1, 100.f, 100.f);  // shown again while far
    d.Observe(1, 100.f, 100.f, false);
    assert(!d.Hidden(1, 100.f, 100.f));
    d.Observe(1, 100.f, 100.f, true);  // reached again: gone
    assert(d.Hidden(1, 100.f, 100.f));
    d.Toggle(1, 100.f, 100.f);  // shown while standing at it: stays
    d.Observe(1, 100.f, 100.f, true);
    assert(!d.Hidden(1, 100.f, 100.f));
    d.Observe(1, 100.f, 100.f, false);
    d.Observe(1, 100.f, 100.f, true);  // left and came back
    assert(d.Hidden(1, 100.f, 100.f));
    // The same key at another place (the campaign step's next obelisk) is another target.
    assert(!d.Hidden(1, 300.f, 100.f));
    d.Toggle(2, 50.f, 50.f);  // clicked away
    assert(d.Hidden(2, 50.f, 50.f));
    d.Reset();
    assert(!d.Hidden(1, 100.f, 100.f) && !d.Hidden(2, 50.f, 50.f));
    // Kept across a trip to the hideout, whatever grid the area comes back with, not carried into it or
    // into another map of the same name.
    d.Enter("Bluff|1", true);
    d.Observe(1, 100.f, 100.f, true);
    d.Toggle(2, 50.f, 50.f);
    d.Enter("Bluff|1", true);  // the same area under a new grid
    assert(d.Hidden(1, 100.f, 100.f));
    d.Enter("Hideout|9", true);
    assert(!d.Hidden(1, 100.f, 100.f) && !d.Hidden(2, 50.f, 50.f));
    d.Enter("Bluff|1", true);
    assert(d.Hidden(1, 100.f, 100.f) && d.Hidden(2, 50.f, 50.f));
    d.Enter("Bluff|2", true);
    assert(!d.Hidden(1, 100.f, 100.f));
    // No area hash from the host: kept while the grid stays, gone with it.
    d.Enter("", true);
    d.Observe(1, 100.f, 100.f, true);
    d.Enter("", false);
    assert(d.Hidden(1, 100.f, 100.f));
    d.Enter("", true);
    assert(!d.Hidden(1, 100.f, 100.f));
}

// square:N:Tile, the boss arena of Creek and Vaal City: the only NxN block of one tile, standing alone.
static void TestLoneSquare() {
    using namespace RadarData;
    const auto pat = CompilePattern("square:6:Metadata/Terrain/forced_blank.tdtx");
    assert(pat.square == 6 && !pat.entityOnly && !pat.hasWildcard);
    assert(MatchPattern(pat, CompileCandidate("Metadata/Terrain/forced_blank.tdtx:0-y:0")));
    assert(!MatchPattern(pat, CompileCandidate("Metadata/Terrain/forced_blank_nodlp.tdtx:0-y:0")));
    assert(!MatchPattern(pat, CompileCandidate("Metadata/Terrain/Woods/forced_blank.tdtx:0-y:0")));
    for (const char* wrong : {"square:6", "square::A.tdtx", "square:0:A.tdtx", "square:123:A.tdtx", "square:x:A.tdtx"})
        assert(CompilePattern(wrong).square == 0 && !MatchPattern(CompilePattern(wrong), CompileCandidate("A.tdtx")));
    using Points = std::vector<std::pair<float, float>>;
    const auto block = [](Points& p, int cx, int cy, int w, int h) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) p.emplace_back((cx + x) * 23.f + 5.f, (cy + y) * 23.f + 5.f);
    };
    Points map;
    assert(!LoneSquare(map, 6));
    block(map, 30, 30, 3, 3);  // a Breach
    block(map, 50, 30, 7, 6);  // a larger patch
    assert(!LoneSquare(map, 6));
    block(map, 10, 20, 6, 6);
    const auto mid = LoneSquare(map, 6);
    assert(mid && mid->first == 13 * 23.f && mid->second == 23 * 23.f);
    assert(!LoneSquare(map, 0));
    Points side = map;
    side.emplace_back(16 * 23.f, 22 * 23.f);  // one more tile along a side
    assert(!LoneSquare(side, 6));
    block(map, 70, 70, 6, 6);  // two: no telling which
    assert(!LoneSquare(map, 6));
}

// A Breach stands on a lone 3x3 block of forced-blank tiles.
static void TestBreachTiles() {
    using namespace RadarContent;
    assert(std::is_sorted(std::begin(kForcedBlankTiles), std::end(kForcedBlankTiles)));
    assert(IsForcedBlank("metadata/terrain/woods/canopy/canopyforcedblank") && !IsForcedBlank("metadata/terrain/blank"));
    const auto block = [](BreachTileFinder& f, const char* path, int cx, int cy, int w = 3, int h = 3) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) f.Add(path, (cx - 1 + x) * 23.f, (cy - 1 + y) * 23.f);  // the tile's corner
    };
    const char* const canopy = "Metadata/Terrain/Woods/Canopy/CanopyForcedBlank.tdtx:0-y:0";
    BreachTileFinder plain;
    block(plain, canopy, 10, 20);
    block(plain, canopy, 30, 20, 4, 3);  // a larger patch is another feature
    block(plain, canopy, 40, 40, 2, 3);  // a smaller one too
    block(plain, "Metadata/Terrain/Woods/Canopy/CanopyFill.tdtx:0-y:0", 50, 50);
    const auto found = plain.Find();
    assert(found.size() == 1 && found[0].x == 10.5f * 23 && found[0].y == 20.5f * 23);

    const char* const halls = "Metadata/Terrain/Islands/Tiles/HallsOfTheDead/halls_forced_blank.tdtx:0-y:0";
    const char* const hallsBlank = "Metadata/Terrain/Islands/Tiles/HallsOfTheDead/halls_blank.tdtx:0-y:0";
    BreachTileFinder dead;
    block(dead, halls, 10, 10);
    block(dead, hallsBlank, 10, 8, 3, 1);  // rows above and below (block() starts one up and left)
    block(dead, hallsBlank, 10, 9, 3, 1);
    assert(dead.Find().empty());           // blank on one side only
    block(dead, hallsBlank, 10, 13, 3, 1);
    assert(dead.Find().size() == 1);
    BreachTileFinder deadSides;
    block(deadSides, halls, 10, 10);
    block(deadSides, hallsBlank, 9, 10, 1, 3);
    block(deadSides, hallsBlank, 13, 10, 1, 3);
    assert(deadSides.Find().size() == 1);

    BreachTileFinder rift;
    rift.Add("Metadata/Terrain/Maps/SinterRift/Tiles/Any_01.tdtx:0-y:0", 0.f, 0.f);
    block(rift, canopy, 10, 10);
    block(rift, canopy, 30, 10);
    assert(rift.Find().size() == 2);
    block(rift, "Metadata/Terrain/Blank.tdtx:0-y:0", 33, 10);
    assert(rift.Find().size() == 1 && rift.Find()[0].x == 10.5f * 23);
}

static void TestMapContent() {
    using namespace RadarContent;
    for (const auto& s : kContentStats) assert(RadarData::StatKeyOf(s.id) != 0);  // real stats of the patch
    const auto key = [](const char* id) { return RadarData::StatKeyOf(id); };

    // The area's stat vector, read whole or not at all.
    std::map<uintptr_t, std::vector<uint8_t>> mem;
    const uintptr_t area = 0x10000000, data = 0x20000000;
    const RadarQuest::ReadFn read = [&](uintptr_t a, void* out, size_t n) {
        for (const auto& [at, bytes] : mem)
            if (a >= at && a + n <= at + bytes.size()) {
                std::memcpy(out, bytes.data() + (a - at), n);
                return true;
            }
        return false;
    };
    const int32_t pairs[] = {key("map_contains_breach"), 1, key("map_contains_additional_breaches"), 1, key("map_no_essences"), 0};
    const auto vec = [&](uint64_t first, uint64_t last, uint64_t end) {
        const uint64_t v[3] = {first, last, end};
        mem[area].assign(0x200, 0);
        std::memcpy(mem[area].data() + kAreaStatsOffset, v, sizeof(v));
    };
    mem[data].resize(sizeof(pairs));
    std::memcpy(mem[data].data(), pairs, sizeof(pairs));
    vec(data, data + sizeof(pairs), data + sizeof(pairs));
    const auto stats = ReadAreaStats(read, area);
    assert(stats.size() == 3 && stats[1].second == 1);
    vec(data, data + 12, data + 24);  // not whole pairs
    assert(ReadAreaStats(read, area).empty());
    vec(data, data + 8 * 5000, data + 8 * 5000);
    assert(ReadAreaStats(read, area).empty());
    vec(data, data + 48, data + 48);  // past what can be read
    assert(ReadAreaStats(read, area).empty() && ReadAreaStats(read, 0).empty() && ReadAreaStats({}, area).empty());

    MapContent c;
    c.Enter("Bluff|1", 1);
    assert(!c.Any() && c.Previews().empty());
    c.SetPlaces({{100.f, 100.f}, {500.f, 100.f}, {900.f, 100.f}});
    assert(c.Previews().empty());  // no Breach in the map: blank floor is just that
    c.ObserveStats(stats);
    c.ObserveStats(stats);  // read again, not more Breaches
    assert(c.CountOf(Kind::Breach) == 2 && !c.Has(Kind::Essence) && !c.Has(Kind::Abyss));
    assert(c.Previews().size() == 3 && !c.Previews()[0].sure);  // 3 places for 2
    // Reached with nothing there, twice: not a Breach, which settles the other two.
    c.ObservePlayer(510.f, 100.f);
    assert(c.Previews().size() == 3);
    c.ObservePlayer(510.f, 100.f);
    assert(c.Previews().size() == 2 && c.Previews()[0].sure && c.Previews()[1].sure);
    c.SetPlaces({{100.f, 100.f}, {500.f, 100.f}, {900.f, 100.f}});  // the tiles read again
    assert(c.Previews().size() == 2);
    // One seen: only the other is still expected, and standing at the seen one rules nothing out.
    c.ObserveEntity("Metadata/MiscellaneousObjects/Brequel/BrequelInitiator", 102.f, 99.f);
    c.ObservePlayer(100.f, 100.f);
    c.ObservePlayer(100.f, 100.f);
    assert(c.CountOf(Kind::Breach) == 2 && c.Previews().size() == 1 && c.Previews()[0].at.x == 900.f);
    // Kept across the hideout; another map starts empty.
    c.Enter("Bluff|2", 2);
    assert(!c.Any() && c.Previews().empty());
    c.Enter("Bluff|1", 3);
    assert(c.CountOf(Kind::Breach) == 2 && c.Previews().size() == 1);
    c.Enter("", 4);
    c.ObserveStat("map_atlas_node_has_ritual", 1);
    assert(c.Has(Kind::Ritual));
    c.Enter("", 4);
    assert(c.Has(Kind::Ritual));
    c.Enter("", 5);  // no area hash: a new area by the counter
    assert(!c.Any());

    // A Stronghold takes the Breach's place, and stands elsewhere.
    c.ObserveStat("map_contains_breach", 1);
    c.ObserveStat("map_brequel_force_established_encounter", 1);
    c.SetPlaces({{100.f, 100.f}});
    assert(c.CountOf(Kind::Stronghold) == 1 && !c.Has(Kind::Breach) && c.Previews().empty());
    // A stat that rules a kind out wins over one that adds it, but not over seeing it.
    c.ObserveStat("map_extra_monoliths", 2);
    assert(c.Has(Kind::Essence));
    c.ObserveStat("map_no_essences", 1);
    assert(!c.Has(Kind::Essence));
    c.ObserveEntity("Metadata/MiscellaneousObjects/Monolith", 1.f, 1.f);
    assert(c.Has(Kind::Essence));
    // Too many places to mean anything.
    c.Enter("Bluff|9", 6);
    c.ObserveStat("map_contains_breach", 1);
    c.SetPlaces({{0, 100}, {200, 100}, {400, 100}, {600, 100}, {800, 100}});
    assert(c.Previews().empty() && c.Has(Kind::Breach));
}

static void TestMapDecor() {
    using namespace RadarContent;
    assert(IsDecorPath("Metadata/MiscellaneousObjects/Doodad@12") && !IsDecorPath("Metadata/MiscellaneousObjects/DoodadX"));
    const std::string root = "Metadata/Terrain/Doodads/";
    const std::string scatter = DecorModel(root + "Leagues/AbyssNew/Scatter/scatter12.ao@3");
    assert(scatter == "leagues/abyssnew/scatter/scatter12");
    assert(DecorModel(root + "Leagues/AbyssNew/Scatter/scatter13.ao").empty() && DecorModel(root + "Woods/Tree.ao").empty());
    assert(!DecorModel(root + "Leagues/AbyssNew/Scatter/DecalScatter01.ao").empty() && DecorModel("").empty());
    const std::string supplies = DecorModel(root + "Leagues/Conquerors/Supplies/Act3/Supplies_01.ao");
    assert(!supplies.empty());

    // Every room is found from its props, turned and mirrored in all 8 ways, with one prop gone, and only once.
    const auto turned = [](const SupplyProp& p, int way) {
        const float x = static_cast<float>((way & 1) ? p.y : p.x), y = static_cast<float>((way & 1) ? p.x : p.y);
        return Spot{(way & 2) ? -x : x, (way & 4) ? -y : y};
    };
    for (const auto& room : kSupplyRooms) {
        assert(room.size() >= 5);
        for (int way = 0; way < 8; ++way)
            for (size_t gone : {room.size(), size_t{0}, room.size() - 1}) {
                Decor d;
                uint32_t id = 1;
                for (size_t i = 0; i < room.size(); ++i) {
                    const std::string model = DecorModel(root + std::string(room[i].model) + ".ao");
                    assert(!model.empty());
                    const Spot o = turned(room[i], way);
                    if (i != gone) d.Add(id++, model, 500.f + o.x + (i % 2 ? 0.5f : 0.f), 700.f + o.y);
                    d.Add(id++, model, 1500.f + 90.f * static_cast<float>(i), 1500.f);  // others of the kind elsewhere
                }
                const auto found = d.Supplies();
                assert(found.size() == 1 && Distance(found[0], {500.f, 700.f}) <= 1.f);
            }
    }
    {   // Two props gone: nothing.
        Decor d;
        for (size_t i = 2; i < kSupplyRooms[0].size(); ++i)
            d.Add(static_cast<uint32_t>(i), DecorModel(root + std::string(kSupplyRooms[0][i].model) + ".ao"),
                  500.f + static_cast<float>(kSupplyRooms[0][i].x), 700.f + static_cast<float>(kSupplyRooms[0][i].y));
        assert(d.Supplies().empty());
    }

    // An Abyss pit: rubble in a ring around an empty middle, on a half-tile crossing.
    const auto ring = [&](Decor& d, uint32_t id, float x, float y, std::initializer_list<int> degrees) {
        for (const int a : degrees)
            d.Add(id++, scatter, x + 38.f * std::cos(static_cast<float>(a) * 0.0174533f), y + 38.f * std::sin(static_cast<float>(a) * 0.0174533f));
    };
    const auto anywhere = [](int, int) { return true; };
    Decor pits;
    ring(pits, 1, 460.f, 690.f, {0, 60, 120, 180, 240, 300});
    auto found = pits.Pits(anywhere);
    assert(found.size() == 1 && Distance(found[0], {460.f, 690.f}) < 0.1f);
    assert(pits.Pits([](int, int) { return false; }).empty());
    assert(!pits.Add(1, scatter, 0.f, 0.f) && pits.ScatterCount() == 6);  // the same piece again
    pits.Add(99, scatter, 465.f, 690.f);  // something in the middle
    for (const auto& p : pits.Pits(anywhere)) assert(Distance(p, {460.f, 690.f}) > 1.f);
    Decor heap;
    ring(heap, 1, 460.f, 690.f, {0, 8, 16, 24, 30});  // all on one side
    for (const auto& p : heap.Pits(anywhere)) assert(Distance(p, {460.f, 690.f}) > 1.f);
    assert(Decor{}.Pits(anywhere).empty() && Decor{}.Supplies().empty());

    // Guesses give way to the real thing, stay gone once it is opened, and survive a trip out and back.
    DecorFinds f;
    assert(f.Enter("Prison|1", 1) && !f.Enter("Prison|1", 1));
    f.Now().decor.Add(1, supplies, 1344.f, 799.f);
    f.Now().decor.Add(2, supplies, 300.f, 300.f);
    f.Now().decor.Add(3, supplies, 310.f, 300.f);  // the same chest's
    f.Work(anywhere);
    assert(f.ExpectedChests().size() == 2 && f.ExpectedPits().empty());
    f.Now().chests.See(1337.f, 789.f, false);
    assert(f.ExpectedChests().size() == 1);  // in the list: its own marker shows it
    f.Now().chests.BeginLook();
    assert(f.ExpectedChests().size() == 2 && f.ExpectedChests()[0].x == 1337.f);  // out of range again: where it stands
    f.Now().chests.See(1337.f, 789.f, true);
    f.Now().chests.BeginLook();
    assert(f.ExpectedChests().size() == 1 && f.Now().chests.Done() == 1);
    f.ObservePlayer(1337.f, 789.f);
    f.ObservePlayer(302.f, 300.f);
    assert(f.ExpectedChests().size() == 1);
    f.ObservePlayer(302.f, 300.f);  // stood there, nothing
    assert(f.ExpectedChests().empty() && f.Now().chests.RuledOut() == 1);
    f.Enter("Hideout|2", 2);
    assert(f.ExpectedChests().empty() && f.Now().decor.Size() == 0);
    f.Enter("Prison|1", 3);
    f.Work(anywhere);
    assert(f.ExpectedChests().empty() && f.Now().decor.Size() == 3 && f.Now().chests.Done() == 1);

    // The pit counter.
    f.Enter("Abyss|4", 4);
    assert(f.PitLine(true).empty());
    ring(f.Now().decor, 1, 460.f, 690.f, {0, 60, 120, 180, 240, 300});
    f.Work(anywhere);
    assert(f.PitLine(true) == "Abyss: 1 pit?" && f.PitLine(false).empty());
    f.Now().nodes.See(1000.f, 1000.f, false);
    assert(f.PitLine(true) == "Abyss: 0 of 1 pit closed (1 more?)");
    f.Now().nodes.See(462.f, 688.f, true);  // the guessed one, met and closed
    f.Now().nodes.See(462.f, 688.f, false);  // closed stays closed
    assert(f.PitLine(true) == "Abyss: 1 of 2 pits closed" && f.PitLine(false) == f.PitLine(true));

    // The walk that finds the scenery: each piece once, with nothing but the scenery's own entities looked into.
    FarScanFake::Memory mem;
    FarScanFake::World world(mem);
    auto area = FarScanArea();
    const auto doodad = [&](const char* path, uint32_t id, const std::string& model, float x) {
        FarScanFake::Entity e;
        e.path = path;
        e.id = id;
        e.model = root + model;
        e.x = x;
        e.y = 2000.f;
        area.push_back(e);
    };
    const uint32_t decorId = RadarFar::kDecorationId + 500;
    doodad("Metadata/MiscellaneousObjects/Doodad", decorId, "Leagues/Conquerors/Supplies/Supplies_01.ao", 1000.f);
    doodad("Metadata/MiscellaneousObjects/DoodadNoBlocking", 600, "Leagues/AbyssNew/Scatter/scatter01.ao", 1100.f);
    doodad("Metadata/MiscellaneousObjects/Doodad", decorId + 1, "Woods/Trees/Tree01.ao", 1200.f);
    doodad("Metadata/Effects/Effect", decorId + 2, "Leagues/AbyssNew/Scatter/scatter01.ao", 1300.f);
    world.BuildMap(0x40000000, area);
    const RadarFar::ReadFn read = [&](uintptr_t a, void* out, size_t n) { return mem.Read(a, out, n); };
    RadarFar::FarEntityScanner scan;
    scan.SetKinds({false, false, {}, true});
    assert(scan.Begin(read, 0x40000000, {}) && scan.Step(read, {}));
    assert(scan.Last().complete && scan.Results().empty() && scan.Last().doodads == 3 && scan.Last().models == 3);
    assert(scan.Decor().size() == 2);
    for (const auto& d : scan.Decor())
        assert(d.id == decorId ? d.model.find("supplies_01") != d.model.npos && d.worldX == 1000.f : d.id == 600 && d.worldX == 1100.f);
    const size_t firstReads = scan.Last().reads;
    assert(scan.Begin(read, 0x40000000, {}) && scan.Step(read, {}));
    assert(scan.Decor().empty() && scan.Last().doodads == 0 && scan.Last().reads < firstReads);  // nothing new

    // Garbage in place of any one object: the walk still ends.
    for (uint32_t seed = 1; seed <= 200; ++seed) {
        FarScanFake::Memory junk = mem;
        uint32_t r = seed;
        const auto next = [&] { return (r = r * 1664525u + 1013904223u) >> 8; };
        std::vector<uintptr_t> at;
        for (const auto& [a, bytes] : junk.blocks) at.push_back(a);
        for (int i = 0; i < 40; ++i) {
            const uintptr_t a = at[next() % at.size()];
            const size_t size = junk.blocks[a].size();
            if (size >= 8) junk.Put<uint64_t>(a + (next() % (size / 8)) * 8, next() % 3 ? at[next() % at.size()] : next());
        }
        const RadarFar::ReadFn bad = [&](uintptr_t a, void* out, size_t n) { return junk.Read(a, out, n); };
        RadarFar::FarEntityScanner s;
        s.SetKinds({false, false, {}, true});
        if (!s.Begin(bad, 0x40000000, {})) continue;
        assert(s.Step(bad, {}) && !s.Active() && s.Decor().size() <= area.size());
    }
}

// A game patch: what POE2Fixer says of the entities near you proves the plugin's own offsets, finds the ones
// that moved, and switches off what cannot be found.
struct PatchedGame {
    FarScanFake::Memory mem;
    FarScanFake::World world{mem};
    uintptr_t root = 0, player = 0x7A000000;
    RadarRepair::Evidence evidence;
    RadarFar::ReadFn read = [this](uintptr_t a, void* out, size_t n) { return mem.Read(a, out, n); };

    PatchedGame(RadarFar::Offsets off, uint32_t awakeMap, uint32_t farMap, RadarQuest::ChainOffsets chain, uint32_t statsAt) {
        world.off = off;
        root = world.BuildChain(0x10000000, chain);
        std::vector<FarScanFake::Entity> near_, far_;
        for (uint32_t i = 0; i < 16; ++i) {
            FarScanFake::Entity e;
            e.path = i % 2 ? "Metadata/Chests/Chest1" : "Metadata/MiscellaneousObjects/Doodad";
            e.id = 100 + i;
            e.x = 1000.f + 37.f * static_cast<float>(i);
            e.y = 2000.f - 11.f * static_cast<float>(i);
            e.height = -20.f - static_cast<float>(i);
            if (i % 2) e.opened = i % 4 == 1, e.rarity = static_cast<int>(i % 3);
            e.model = "Metadata/Terrain/Doodads/Woods/Tree" + std::to_string(i) + ".ao";
            near_.push_back(e);
            e.id = 5000 + i;
            e.x += 9000.f;
            far_.push_back(e);
        }
        world.BuildMap(0x40000000, near_, awakeMap);
        world.BuildMap(0x40000000, far_, farMap);
        mem.Put<uint64_t>(0x40000000 + 0xC00, player);
        const int32_t stats[] = {41, 1, 77, 25, 1300, 40};
        const uintptr_t list = mem.Alloc(sizeof(stats));
        std::memcpy(mem.At(list, sizeof(stats)), stats, sizeof(stats));
        for (const uint32_t k : {0u, 8u, 16u}) mem.Put<uint64_t>(0x40000000 + statsAt + k, k ? list + sizeof(stats) : list);
        evidence.root = root;
        evidence.player = player;
        evidence.areaMods = {{77, 25}, {1300, 40}};
        for (const auto& e : near_) {
            auto& b = world.built[e.id];
            evidence.things.push_back({e.id, b.entity, e.path, b.components["Render"], b.components["Chest"],
                                       b.components["ObjectMagicProperties"], b.components["Animated"], e.x, e.y, e.height,
                                       std::max(e.rarity, 0), e.opened > 0});
        }
    }
    // One round, in an area of its own; returns the area's number.
    uint64_t Round(RadarRepair::OffsetRepair& r, RadarRepair::OffsetRepair::Clock::time_point& now, const RadarFar::ReadFn& with) {
        static uint64_t area = 0;
        assert(!r.Due(++area, now));
        now += std::chrono::seconds(2);
        assert(r.Due(area, now));
        r.Begin(evidence, nullptr, now);
        assert(r.Working());
        int steps = 0;
        while (!r.Step(with, now)) assert(++steps < 200);
        assert(!r.Working());
        return area;
    }
};

static void TestHeading() {
    using namespace RadarData;
    struct Node { int X, Y; };
    int asked = 0;
    const auto route = [&] { ++asked; return std::vector<Node>{{100, 100}, {0, 0}, {900, 100}, {110, 100}, {130, 100}}; };
    const auto is = [](const std::optional<Heading>& h, int x, bool skill) { return h && h->x == x && h->y == 100 && h->skill == skill; };
    assert(is(HeadingOf({true, kActionUsingSkill | kActionMoving, 140, 100}, 100.f, 100.f, route), 140, true) && asked == 0);
    // Not the monster's own cell, nothing impossible: the first point after those.
    assert(is(HeadingOf({true, 0x1080, 140, 100}, 100.f, 100.f, route), 110, false));
    assert(is(HeadingOf({true, kActionUsingSkill | kActionMoving, 100, 101}, 100.f, 100.f, route), 110, false));  // a skill on itself
    assert(!HeadingOf({true, 0, 140, 100}, 100.f, 100.f, route) && asked == 2);  // standing still: its old route is not read
    assert(is(HeadingOf({}, 100.f, 100.f, route), 110, false));  // the action not readable
    assert(!HeadingOf({}, 100.f, 100.f, [] { return std::vector<Node>{}; }));
}

static void TestIncursion() {
    using namespace RadarIncursion;
    const std::string base = "Metadata/MiscellaneousObjects/LeagueIncursionNew/";
    assert(PedestalNumber(base + "IncursionPedestalCrystal_4") == 4 && PedestalNumber(base + "IncursionPedestalCrystal_12@7") == 12);
    assert(PedestalNumber(base + "IncursionPedestalEncounter") == 0 && IsAltar(base + "IncursionPedestalEncounter"));
    assert(std::string(BenchDoes(base + "IncursionBenchModifySoulcoreAlchemyLab")) == "Make rare, 4 modifiers");
    assert(!BenchDoes(base + "IncursionBenchNew") && !BenchDoes(base + "IncursionPedestalCrystal_1"));

    // None done and none queued, then in order; crystal 6 not seen yet by its neighbours still counts.
    std::vector<Pedestal> p;
    assert(Line(Work(p), false).empty());
    for (const int n : {1, 2, 3, 6}) p.push_back({n, 0.f, 0.f, 0.f, true, 0, 0});
    assert(Work(p).next == 0 && Line(Work(p), false) == "Incursion 0/6");
    p[2].queued = 1;
    assert(Work(p).next == 3);  // the only one queued
    p[1].activated = 1;
    p[0].queued = 2;
    assert(Work(p).next == 3 && Line(Work(p), false) == "Incursion 1/6");  // 3 follows the last done, 1 comes later
    p[2].activated = 2;
    assert(Work(p).next == 1 && !Work(p).Complete());
    assert(Line(Work(p), true) == "Incursion open");
    p = {{1, 0.f, 0.f, 0.f, true, 1, 0}, {2, 0.f, 0.f, 0.f, true, 2, 1}};
    assert(Work(p).Complete() && Work(p).next == 0);
    p = {{1, 0.f, 0.f, 0.f, false, 0, 0}};
    assert(Line(Work(p), false).empty());  // seen but not readable

    // The names, where they are expected and moved by a patch; a long name lives behind a pointer.
    for (const uint32_t moved : {0u, 0x18u}) {
        FarScanFake::Memory m;
        const auto read = [&](uintptr_t a, void* out, size_t n) { return m.Read(a, out, n); };
        const uintptr_t component = m.Alloc(0x200), definition = m.Alloc(0x40), states = m.Alloc(3 * kStateStride), text = m.Alloc(0x40);
        m.Put<uint64_t>(component + kDefinitionOffset + moved, definition);
        m.Put<uint64_t>(definition + kDefinitionStates, states);
        const char* names[] = {"activated", "a_rather_long_state_name", "queued"};
        for (int i = 0; i < 3; ++i) {
            const uintptr_t at = states + static_cast<uintptr_t>(i) * kStateStride;
            const size_t n = std::strlen(names[i]);
            if (n >= 16) m.Put<uint64_t>(at, text);
            std::memcpy(m.At(n >= 16 ? text : at, n), names[i], n);
            m.Put<uint64_t>(at + 0x10, n);
            m.Put<uint64_t>(at + 0x18, n >= 16 ? 31 : 15);
        }
        const auto got = StateNames(read, component, 3, {"activated", "queued"});
        assert(got.size() == 3 && got[1] == names[1] && got[2] == "queued");
        assert(StateNames(read, component, 3, {"open"}).empty());  // another object's states
        assert(StateNames(read, component, 5, {"queued"}).empty() && StateNames(read, component, 0, {"queued"}).empty());
        m.Put<uint8_t>(states + 1, 7);  // not text
        assert(StateNames(read, component, 3, {"queued"}).empty());
    }
}

static void TestLabelSpots() {
    RadarData::LabelSpots s;
    s.Begin(true);
    assert(s.Place(100.f, 100.f, 60.f, 13.f) == 100.f);
    assert(s.Place(130.f, 104.f, 60.f, 13.f) == 118.f);   // over the first: a line down
    assert(s.Place(300.f, 104.f, 60.f, 13.f) == 104.f);   // beside them
    assert(s.Place(159.f, 100.f, 10.f, 13.f) == 100.f);   // only touching
    s.Begin(true);
    std::set<float> lines;
    for (int i = 0; i < 7; ++i) lines.insert(s.Place(10.f, 50.f, 40.f, 13.f));
    assert(lines.size() == 7);  // seven on one spot, seven lines
    assert(s.Place(10.f, 50.f, 40.f, 13.f) == 50.f);  // nowhere left: its own place
    s.Begin(false);
    assert(s.Place(10.f, 50.f, 40.f, 13.f) == 50.f && s.Place(10.f, 50.f, 40.f, 13.f) == 50.f);

    using namespace RadarExpedition;
    assert(CarriedMark(RuneSetOf("Cold, Opulent")) == "Opulent" && CarriedMark(RuneSetOf("Power, Opulent")) == "Opulent, Power");
    assert(CarriedMark(RuneSetOf("Cold, Time")).empty() && CarriedMark(0).empty() && CarriedMark(RuneSetOf("No such rune")).empty());
}

static void TestOffsetRepair() {
    using namespace RadarRepair;
    using Clock = OffsetRepair::Clock;
    const auto all = [](const OffsetRepair& r, State want) {
        for (size_t i = 0; i < kFieldCount; ++i)
            if (r.Get(static_cast<Field>(i)) != want) return false;
        return true;
    };
    const RadarFar::Offsets published;
    {   // No patch: everything proven where it was, and nothing more to do in this area.
        PatchedGame g(published, 0x750, 0x760, {}, 0x148);
        OffsetRepair r;
        auto now = Clock::now();
        assert(all(r, State::Unchecked) && r.EntitiesReadable());
        const uint64_t area = g.Round(r, now, g.read);
        assert(all(r, State::Same) && r.Entities(false) == published && r.Entities(true).sleepingMap == 0x750);
        assert(!r.Due(area, now + std::chrono::hours(1)) && !r.Due(area + 1000, now) && r.Due(area + 1000, now + std::chrono::seconds(2)));
    }
    RadarFar::Offsets moved = published;
    moved.sleepingMap = 0x7A8;
    moved.renderWorld = 0x150;
    moved.renderTerrainZ = 0x1C8;
    moved.chestOpened = 0x178;
    moved.ompRarity = 0x15C;
    moved.animatedModel = 0x468;
    moved.modelRecord = 0x20;
    RadarQuest::ChainOffsets chain;
    chain.inGameState = 0xA0;
    chain.areaInstance = 0x2B8;
    {   // Everything moved at once: found again, and the walk reads the far entities with it.
        PatchedGame g(moved, 0x798, 0x7A8, chain, 0x170);
        OffsetRepair r;
        auto now = Clock::now();
        g.Round(r, now, g.read);
        for (const Field f : {Field::AreaInstance, Field::EntityMaps, Field::Position, Field::Height, Field::ChestOpened, Field::Rarity,
                              Field::Model, Field::AreaStats})
            assert(r.Get(f) == State::Moved);
        assert(r.Get(Field::Entity) == State::Same && r.Entities(false) == moved && r.Entities(true).sleepingMap == 0x798);
        assert(r.Chain() == chain && r.AreaStats() == 0x170);
        RadarFar::FarEntityScanner scan;
        assert(!scan.Begin(g.read, 0x40000000, {}));
        scan.SetOffsets(r.Entities(false));
        assert(scan.Begin(g.read, RadarFar::AreaInstanceAddress(g.read, g.root, r.Chain()), {}) && scan.Step(g.read, {}));
        assert(scan.Last().chests > 0 && scan.Results()[0].worldX >= 10000.f && scan.Results()[0].terrainZ < -19.f);
        g.Round(r, now, g.read);  // stays found
        assert(r.Get(Field::Position) == State::Moved && r.Entities(false) == moved);
    }
    {   // Most things walked on since POE2Fixer looked: the offset is still right.
        PatchedGame g(published, 0x750, 0x760, {}, 0x148);
        for (size_t i = 4; i < g.evidence.things.size(); ++i) g.evidence.things[i].x += 50.f;
        OffsetRepair r;
        auto now = Clock::now();
        g.Round(r, now, g.read);
        assert(r.Get(Field::Position) == State::Same && r.Entities(false).renderWorld == 0x138);
    }
    {   // Moved out of reach: off after the second look, back on once it is right again.
        RadarFar::Offsets gone = published;
        gone.renderWorld = 0x430;
        PatchedGame g(gone, 0x750, 0x760, {}, 0x148);
        OffsetRepair r;
        auto now = Clock::now();
        g.Round(r, now, g.read);
        assert(!r.Lost(Field::Position));
        g.Round(r, now, g.read);
        assert(r.Lost(Field::Position) && !r.EntitiesReadable() && !r.Lost(Field::EntityMaps));
        PatchedGame back(published, 0x750, 0x760, {}, 0x148);
        back.Round(r, now, back.read);
        assert(r.EntitiesReadable() && r.Get(Field::Position) == State::Same);
    }
    {   // No opened chest and nothing rare about: nothing proven, nothing switched off. Too few things: no round.
        PatchedGame g(published, 0x750, 0x760, {}, 0x148);
        std::erase_if(g.evidence.things, [](const Thing& t) { return t.opened || t.rarity > 0; });
        g.evidence.areaMods.clear();
        OffsetRepair r;
        auto now = Clock::now();
        g.Round(r, now, g.read);
        g.Round(r, now, g.read);
        assert(r.Get(Field::ChestOpened) == State::Unchecked && r.Get(Field::Rarity) == State::Unchecked);
        assert(r.Get(Field::AreaStats) == State::Unchecked && r.EntitiesReadable());
        OffsetRepair none;
        none.Begin({}, nullptr, now);
        assert(!none.Working());
    }
    {   // Nothing readable at all, then garbage: every round ends, and nothing is made up.
        PatchedGame g(published, 0x750, 0x760, {}, 0x148);
        OffsetRepair r;
        auto now = Clock::now();
        const RadarFar::ReadFn nothing = [](uintptr_t, void*, size_t) { return false; };
        g.Round(r, now, nothing);
        g.Round(r, now, nothing);
        assert(r.Lost(Field::AreaInstance) && !r.EntitiesReadable());
        for (uint32_t seed = 1; seed <= 60; ++seed) {
            PatchedGame junk(seed % 2 ? moved : published, 0x750, 0x760, {}, 0x148);
            uint32_t x = seed;
            const auto next = [&] { return (x = x * 1664525u + 1013904223u) >> 8; };
            std::vector<uintptr_t> at;
            for (const auto& [a, bytes] : junk.mem.blocks) at.push_back(a);
            for (int i = 0; i < 200; ++i) {
                const uintptr_t a = at[next() % at.size()];
                const size_t size = junk.mem.blocks[a].size();
                if (size >= 8) junk.mem.Put<uint64_t>(a + (next() % (size / 8)) * 8, next() % 3 ? at[next() % at.size()] : next());
            }
            OffsetRepair s;
            junk.Round(s, now, junk.read);
        }
    }
}

static void TestExpeditionData() {
    using namespace RadarExpedition;
    assert(KindOf("Metadata/MiscellaneousObjects/Expedition/ExpeditionDetonator") == Kind::Detonator);
    assert(KindOf("Metadata/MiscellaneousObjects/Expedition/ExpeditionExplosive@2") == Kind::Explosive);
    assert(KindOf("Metadata/MiscellaneousObjects/Expedition/ExpeditionMarker") == Kind::Marker);
    assert(KindOf("Metadata/MiscellaneousObjects/Expedition/ExpeditionRelic") == Kind::Remnant);
    assert(KindOf("Metadata/MiscellaneousObjects/Expedition2/Expedition2Encounter") == Kind::Monolith);
    assert(KindOf("Metadata/MiscellaneousObjects/Expedition/ExpeditionMarkerPole") == Kind::None);
    assert(KindOf("Metadata/Chests/LeaguesExpedition/Chest") == Kind::None);
    assert(RewardOf("RewardChestCurrencyRare") == kCurrencyRare && RewardOf("RewardChestCurrency") == kCurrency);
    assert(RewardOf("RewardChestWeapons") == kGear && RewardOf("RewardChestBreach") == kGrandOther && RewardOf("") == kUnknown);
    // Strongboxes the dig buries, and props that explode, with the smaller radius sure and the larger the most.
    assert(KindOf("Metadata/Chests/StrongBoxes/ResearchStrongboxExpedition") == Kind::Strongbox);
    assert(KindOf("Metadata/Chests/StrongBoxes/ArmourerStrongboxHigh") == Kind::None);
    assert(StrongboxReward("Metadata/Chests/StrongBoxes/ResearchStrongboxExpedition") == kResearchStrongbox);
    assert(StrongboxReward("Metadata/Chests/StrongBoxes/BasicStrongboxExpedition") == kStrongbox);
    assert(KindOf("Metadata/Terrain/Gallows/Leagues/Expedition/Objects/ExplodingFill_BoomBarrel") == Kind::Prop);
    assert(KindOf("Metadata/Terrain/Gallows/Leagues/Expedition/Objects/ExplodingFill_StrongBox") == Kind::None);
    // A tablet's frozen boss (1.0 MonsterVarieties); its usual map version is not one.
    assert(KindOf("Metadata/Monsters/VaalBossStatue/VaalStatueBossSTANDALONEExpedition") == Kind::Boss);
    assert(KindOf("Metadata/Monsters/Quadrilla/QuadrillaBossSTANDALONEExpedition@71") == Kind::Boss);
    assert(KindOf("Metadata/Monsters/ReaperBoss/EzomyteReaperBossSTANDALONE") == Kind::None);
    assert(std::string_view(kFarTerms).find("STANDALONEExpedition") != std::string_view::npos);
    assert(kDefaultWorth[kFrozenBoss] == 60.f && kSentry == kFrozenBoss + 1 && kBeastSkin == kRewardCount - 1);
    assert(KindOf("Metadata/MiscellaneousObjects/Sentinel/SentinelRandomEncounterObject@68") == Kind::Sentry);
    assert(KindOf("Metadata/Monsters/LeagueExpeditionNew/Sentinels/KalguurDrone") == Kind::None);  // already woken
    assert(std::string_view(kFarTerms).find("Sentinel/SentinelRandomEncounterObject") != std::string_view::npos);
    assert(kDefaultWorth[kSentry] == 22.3f);
    // The other blast targets (AutoExpedition's classifier): each kind, its worth and its extent.
    assert(KindOf("Metadata/Chests/StrongBoxes/Unique/UniqueVaalStrongboxInteractionObject") == Kind::Strongbox);
    assert(StrongboxReward("Metadata/Chests/StrongBoxes/Unique/UniqueVaalStrongboxInteractionObject@70") == kVaalStrongbox);
    assert(StrongboxReward("Metadata/Chests/StrongBoxes/ResearchStrongboxExpedition") == kResearchStrongbox);
    const auto other = [](std::string_view p) { const auto* o = OtherTargetOf(p); return o ? o->reward : kUnknown; };
    assert(other("Metadata/Terrain/Gallows/Leagues/Expedition/Logbook_Reef/Objects/ClamChest") == kClam);
    assert(other("Metadata/Terrain/Gallows/Leagues/Expedition/Logbook_Wastes/Objects/WastesSirenEgg") == kSirenEgg);
    assert(OtherTargetOf("Metadata/Terrain/Gallows/Leagues/Expedition/Logbook_Wastes/Objects/SirenEggBossSpawner") == nullptr);
    assert(other("Metadata/Terrain/Gallows/Leagues/Expedition/Logbook_Basin/Objects/AntSpawnerProxxy") == kAntHill);
    assert(other("Metadata/Terrain/Gallows/Leagues/Expedition/Objects/ExpeditionSubareaEntrance") == kEntrance);
    assert(other("Metadata/MiscellaneousObjects/Expedition2/Expedition2BlackKnightEntrance") == kGate);
    assert(other("Metadata/Terrain/Gallows/Leagues/Expedition/Logbook_Prairie/Objects/WispTrap_Vivid") == kWispTrap);
    assert(other("Metadata/Monsters/VaalMonsters/Zealots/VaalZealotSpearColdExpedition@65") == kFrozenMonster);
    assert(OtherTargetOf("Metadata/Monsters/VaalMonsters/Zealots/VaalZealotSpearCold") == nullptr);  // an ordinary zealot
    assert(other("Metadata/Terrain/Gallows/Leagues/Expedition/Logbook_Peninsula/Objects/ArenaGate") == kArenaGate);
    assert(KindOf("Metadata/Terrain/Gallows/Leagues/Expedition/Logbook_Gully/Objects/BossEgg") == Kind::Other);
    assert(KindOf("Metadata/Monsters/LeagueExpeditionNew/Expedition2/AntFaction/HoneyAntExpedition") == Kind::None);  // a wave monster
    assert(ExtentOf(Kind::Other, "Metadata/Terrain/Gallows/Leagues/Expedition/Objects/ExpeditionSubareaEntrance") == 17.3f);
    assert(ExtentOf(Kind::Other, "Metadata/Terrain/Gallows/Leagues/Expedition/Logbook_Prairie/Objects/GateBlocker") == 4.28f);
    for (const auto& o : kOtherTargets) {
        // The far scan finds a path holding any term, so some term must sit inside each fragment.
        bool termInside = false;
        for (std::string_view terms = kFarTerms; !terms.empty();) {
            const size_t bar = terms.find('|');
            termInside |= o.fragment.find(terms.substr(0, bar)) != std::string_view::npos;
            terms = bar == std::string_view::npos ? std::string_view{} : terms.substr(bar + 1);
        }
        assert(termInside);
        assert(KindOf(std::string("Metadata/Terrain/X/") + std::string(o.fragment)) == Kind::Other);
    }
    const std::string_view doodad = "Metadata/Terrain/Leagues/Expedition/Objects/ExpeditionShatterDoodadNoLoot";
    assert(NeedsModel(doodad) && OtherTargetOf(doodad)->reward == kScenery);
    assert(OtherTargetOf(doodad, "Art/Models/Terrain/Wastes/WastesCaveWall01.ao")->reward == kCaveWall);
    assert(OtherTargetOf(doodad, "Art/x/karui_fence_gate_01.ao")->reward == kEntrance);
    assert(other("Metadata/Terrain/Gallows/Leagues/Expedition/Logbook_Prairie/Objects/GateBlocker") == kGate);
    assert(kDefaultWorth[kGate] == 10.f && kDefaultWorth[kCaveWall] == 60.f && kDefaultWorth[kScenery] == 1.f);
    assert(kDefaultWorth[kArenaGate] == 120.f && kDefaultWorth[kCagedRares] == 60.f && kDefaultWorth[kClam] == 10.5f);
    // Gone off: a charge seen and gone, and every one before it; a charge never seen waits for a later one.
    assert(ChargesGoneOff({true, true, true}, {true, true, true}) == 0);
    assert(ChargesGoneOff({true, true, true}, {false, true, true}) == 1);
    assert(ChargesGoneOff({true, false, true}, {false, false, true}) == 1);  // the unseen second waits
    assert(ChargesGoneOff({true, false, true}, {false, false, false}) == 3);
    assert(ChargesGoneOff({false, false}, {false, false}) == 0);
    const PropBlast oil = PropBlastOf("Metadata/Terrain/Gallows/Leagues/Expedition/Logbook_Basin/Objects/OilWell@3");
    assert(oil.sure == 110.f && oil.most == 112.f);
    assert(PropBlastOf("Metadata/Terrain/Objects/OilWell").sure == 0.f);  // not the dig's
    // A marker's type: the icon first, then the model, never guessed from nothing.
    assert(MarkerReward("RewardChestUnique", "Art/Models/Terrain/Doodads/Leagues/Expedition/ChestMarkers/ChestCurrency.ao") == kUnique);
    assert(MarkerReward("", "Metadata/Terrain/Doodads/Leagues/Expedition/ChestMarkers/ChestCurrency.ao") == kGrandOther);
    assert(MarkerReward("", "Metadata/Terrain/Doodads/Leagues/Expedition/chestmarker3_02.ao") == kChestRare);
    assert(MarkerReward("", "Metadata/Terrain/Doodads/Leagues/Expedition/chestmarker2.ao") == kChestMagic);
    assert(MarkerReward("", "Metadata/Terrain/Doodads/Leagues/Expedition/chestmarker_signpost_03.ao") == kChestNormal);
    assert(MarkerReward("", "Metadata/Terrain/Doodads/Leagues/Expedition/elitemarker_02.ao") == kRareMonster);
    assert(MarkerReward("", "Metadata/Terrain/Doodads/Leagues/Expedition/MonsterMarker.ao") == kMonster);
    assert(MarkerReward("", "") == kUnknown && MarkerReward("", "something_else.ao") == kUnknown);
    // The config's defaults are the table's.
    const RadarData::RadarConfig defaults;
    for (int i = 0; i < kRewardCount; ++i) assert(defaults.ExpeditionWorth[static_cast<size_t>(i)] == kDefaultWorth[i]);
    assert(ModLabel("ExpeditionRelicDownsideMonsterLife2") == "Downside: Monster Life");
    assert(ModLabel("ExpeditionRelicUpsideItemQuantityChest") == "Upside: Item Quantity Chest");
    assert(IsDownside("ExpeditionRelicDownsideMonsterLife2") && !IsDownside("ExpeditionRelicUpsideX"));

    AreaMods m;
    m.Add("map_expedition_maximum_placement_distance_+%", 20);
    m.Add("map_expedition_explosion_radius_+%", 50);
    m.Add("map_some_other_stat", 99);
    const Physics normal = PhysicsFor(false, m), grand = PhysicsFor(true, AreaMods{});
    assert(std::fabs(normal.reach - 108.f) < 0.01f && std::fabs(normal.radius - 45.f) < 0.01f);
    assert(grand.reach == 108.f && grand.radius == 37.f);
    // The game's integer arithmetic (AutoExpedition): +8% area is a root of 103, a blast of 30 not 31;
    // +44% area a root of 120; +15% reach 103.5, truncated.
    assert(AreaRootPercent(0) == 100 && AreaRootPercent(8) == 103 && AreaRootPercent(44) == 120);
    AreaMods area8, area44, reach15;
    area8.Add("map_expedition_explosion_area_of_effect_+%", 8);
    area44.Add("map_expedition_explosion_area_of_effect_+%", 44);
    reach15.Add("map_expedition_maximum_placement_distance_+%", 15);
    assert(PhysicsFor(false, area8).radius == 30.f && PhysicsFor(true, area44).radius == 44.f);
    assert(PhysicsFor(false, reach15).reach == 103.f);
    assert(ExtentOf(Kind::Marker, "") == 2.25f && ExtentOf(Kind::Strongbox, "") > 4.f
           && ExtentOf(Kind::Prop, "Metadata/Terrain/Leagues/Expedition/ExplodingFill_BoomBarrel") > 5.f);
    assert(EstimatedCharges(AreaMods{}) == 5);
    m.Add("map_expedition_explosives_+%", 40);
    assert(EstimatedCharges(m) == 7);
    m.Add("map_expedition_is_logbook_area", 1);
    assert(EstimatedCharges(m) == 28);
    m.Add("map_expedition_only_one_explosive", 1);
    assert(EstimatedCharges(m) == 1);

    // The controller: found by its proof in a window of ServerData, wherever its slot moved to.
    std::map<uintptr_t, uint8_t> mem;
    auto put = [&](uintptr_t a, uint64_t v, size_t n) { for (size_t i = 0; i < n; ++i) mem[a + i] = static_cast<uint8_t>(v >> (8 * i)); };
    const ReadFn read = [&](uintptr_t a, void* out, size_t n) {
        auto* o = static_cast<uint8_t*>(out);
        for (size_t i = 0; i < n; ++i) o[i] = mem.count(a + i) ? mem[a + i] : 0;
        return true;
    };
    const uintptr_t sd = 0x100000, ctl = 0x200000, state = 0x300000, pts = 0x400000;
    uint32_t slot = 0;
    assert(!ReadCharges(read, sd, slot).known);
    put(sd + 0x2730, ctl, 8);
    put(ctl + 0x30, 0x33, 4);
    put(ctl + 0x48, sd + 8, 8);  // points at another ServerData: not ours
    assert(!ReadCharges(read, sd, slot).known);
    put(ctl + 0x48, sd, 8);
    put(ctl + 0x1E0, state, 8);
    put(state, 0x7FF600001000ull, 8);  // vtable
    put(state + 0x68, 15, 1);
    Charges c = ReadCharges(read, sd, slot);
    assert(c.known && c.total == 15 && c.placed.empty() && slot == 0x2730);
    put(state + 0x40, pts, 8);
    put(state + 0x48, pts + 16, 8);
    put(pts, 1113, 4); put(pts + 4, 666, 4); put(pts + 8, 1098, 4); put(pts + 12, 711, 4);
    c = ReadCharges(read, sd, slot);
    assert(c.known && c.placed.size() == 2 && c.placed[1] == std::make_pair(1098, 711));
    put(state + 0x68, 0, 1);  // a total out of 1..64 is not believed
    assert(!ReadCharges(read, sd, slot).known);
}

// The length of a walk, as the game measures it (straight steps 1, diagonal 1.414).
static float WalkLength(const std::vector<RadarPath::Cell>& walk) {
    float len = 0.f;
    for (size_t i = 0; i + 1 < walk.size(); ++i)
        len += (walk[i].x != walk[i + 1].x && walk[i].y != walk[i + 1].y) ? 1.4f : 1.f;
    return len;
}

// A dig is remembered per area instance through a trip to town, and its targets are taken back by
// id, or by kind and place when the game gave the entity another id.
static void TestSnipeTiming() {
    using namespace RadarSnipe;
    const auto close = [](float a, float b) { return std::fabs(a - b) < 0.01f; };
    const StatKeys keys{690, 18688, 18074, 18687};

    // Nothing from the game: the attack time by hand and the base window.
    Timing t = TimingFrom({}, keys, 1030.f);
    assert(!t.attackFromGame && close(t.attackMs, 1030.f) && close(t.windowMs, 300.f) && !t.windowFromGame);
    // 0.97 attacks a second is 1031 ms; quality's +20% window on the base.
    t = TimingFrom({{690, 97}, {18074, 300}, {18687, 20}, {0, 5}}, keys, 1000.f);
    assert(t.attackFromGame && close(t.attackMs, 100000.f / 97.f) && t.windowFromGame && close(t.windowMs, 360.f));
    // The evaluated window wins over base and increase; a missing base means 300.
    t = TimingFrom({{18688, 250}, {18074, 300}, {18687, 50}}, keys, 900.f);
    assert(close(t.windowMs, 250.f));
    t = TimingFrom({{18687, -40}}, keys, 900.f);
    assert(close(t.windowMs, 180.f));
    // Unresolved keys (0) never match a stat.
    t = TimingFrom({{690, 200}}, StatKeys{}, 900.f);
    assert(!t.attackFromGame && close(t.attackMs, 900.f));

    Timing shot;
    shot.attackMs = 1000.f;
    shot.windowMs = 300.f;
    Zone z = PerfectZone(shot, Placement::StartsAtCharge, 0.f);
    assert(close(z.startMs, 1000.f) && close(z.endMs, 1300.f));
    z = PerfectZone(shot, Placement::CentredOnCharge, -50.f);
    assert(close(z.startMs, 800.f) && close(z.endMs, 1100.f) && z.Holds(800.f) && !z.Holds(1100.5f));
    z = PerfectZone(shot, Placement::CentredOnCharge, -2000.f);  // never before the channel starts
    assert(close(z.startMs, 0.f) && close(z.endMs, 0.f));
    assert(close(BarSpanMs(PerfectZone(shot, Placement::StartsAtCharge, 0.f), shot), 1550.f));
    shot.attackMs = 400.f;
    assert(close(BarSpanMs(Zone{400.f, 700.f}, shot), 850.f));  // at least 150 ms past the window
    shot.attackMs = 1000.f;

    Tracker tr;
    assert(!tr.Update(0.0, true, shot, PerfectZone(shot, Placement::StartsAtCharge, 0.f)) && tr.Channelling());
    assert(close(tr.HeldMs(500.0), 500.f));
    assert(!tr.Update(50.0, false, shot, PerfectZone(shot, Placement::StartsAtCharge, 0.f)));  // a blip
    assert(!tr.Recent(60.0, 900.0));

    // The timing is held from the channel's start; a later attack speed change does not move it.
    assert(!tr.Update(1000.0, true, shot, PerfectZone(shot, Placement::StartsAtCharge, 0.f)));
    Timing faster = shot;
    faster.attackMs = 600.f;
    assert(!tr.Update(1500.0, true, faster, PerfectZone(faster, Placement::StartsAtCharge, 0.f)));
    assert(close(tr.ShotTiming().attackMs, 1000.f) && close(tr.ShotZone().startMs, 1000.f));
    auto release = tr.Update(2100.0, false, faster, PerfectZone(faster, Placement::StartsAtCharge, 0.f));
    assert(release && release->perfect && close(release->heldMs, 1100.f) && !tr.Channelling());
    assert(tr.Recent(2900.0, 900.0) && !tr.Recent(3100.0, 900.0));

    tr.Update(4000.0, true, shot, PerfectZone(shot, Placement::StartsAtCharge, 0.f));
    release = tr.Update(4900.0, false, shot, PerfectZone(shot, Placement::StartsAtCharge, 0.f));
    assert(release && !release->perfect && close(release->heldMs, 900.f));  // early
    tr.Update(6000.0, true, shot, PerfectZone(shot, Placement::StartsAtCharge, 0.f));
    release = tr.Update(7400.0, false, shot, PerfectZone(shot, Placement::StartsAtCharge, 0.f));
    assert(release && !release->perfect && release->heldMs > release->zone.endMs);  // late

    // The preview loop: perfect, early, late, each held then shown, and round again.
    const Zone loopZone{1000.f, 1300.f};
    auto demo = DemoAt(500.0, loopZone, 900.f);
    assert(!demo.release && close(demo.heldMs, 500.f));
    demo = DemoAt(1150.0 + 100.0, loopZone, 900.f);
    assert(demo.release && demo.release->perfect && close(demo.sinceReleaseMs, 100.f));
    demo = DemoAt(2050.0 + 850.0 + 10.0, loopZone, 900.f);
    assert(demo.release && !demo.release->perfect && demo.release->heldMs < loopZone.startMs);
    demo = DemoAt(2050.0 + 1750.0 + 1420.0 + 10.0, loopZone, 900.f);
    assert(demo.release && !demo.release->perfect && demo.release->heldMs > loopZone.endMs);
    const double loop = 2050.0 + 1750.0 + 2320.0;
    assert(!DemoAt(loop + 20.0, loopZone, 900.f).release && close(DemoAt(loop + 20.0, loopZone, 900.f).heldMs, 20.f));

    // Learning Snipe's animation: idle (5) at arming; a run (7, moving) is not it; a standing hold of
    // 12 the game flags as a skill is, as soon as it ends.
    AnimationLearner learn;
    learn.Arm(0.0, 5);
    assert(learn.Armed(100.0) && !learn.Armed(AnimationLearner::kArmedMs + 1.0));
    int learnt = 0;
    double ms = 0.0;
    const auto feed = [&](int id, bool flag, float x, double untilMs) {
        for (; ms < untilMs; ms += 16.0) learnt = learnt ? learnt : learn.Update(ms, id, "", flag, x, 0.f);
    };
    feed(5, false, 0.f, 500.0);
    for (float x = 0.f; ms < 1500.0; x += 0.5f) feed(7, false, x, ms + 16.0);  // running
    feed(5, false, 500.f, 2000.0);
    feed(12, true, 500.f, 3000.0);
    assert(learnt == 0);  // still held
    feed(5, false, 500.f, 3100.0);
    assert(learnt == 12 && !learn.Armed(ms));
    // Without the flag, the likeliest hold is kept until the window ends; a short blip is not one.
    learn.Arm(0.0, 5);
    learnt = 0;
    ms = 0.0;
    feed(9, false, 0.f, 200.0);    // too short
    feed(5, false, 0.f, 400.0);
    feed(14, false, 0.f, 1400.0);  // a usual hold
    feed(5, false, 0.f, AnimationLearner::kArmedMs + 50.0);
    assert(learnt == 14);
    learn.Arm(0.0, 5);
    learnt = 0;
    ms = 0.0;
    feed(5, false, 0.f, AnimationLearner::kArmedMs + 50.0);
    assert(learnt == 0 && !learn.Armed(ms));

    // The attack time from the end animation: 133% of it by default, the share learnt from the game.
    EndAnimationClock endClock;
    assert(!endClock.Known());
    endClock.Ended(500.0, true);  // never started: nothing
    endClock.Started(1000.0);
    endClock.Ended(2330.0, true);
    assert(endClock.Known() && close(endClock.AttackMs(), 1000.f) && close(endClock.LastMs(), 1330.f));
    endClock.Started(3000.0);
    endClock.Ended(3200.0, false);  // cut short by a move: not counted
    assert(close(endClock.AttackMs(), 1000.f));
    endClock.Started(4000.0);
    endClock.Ended(4040.0, true);   // too short to be one
    endClock.Started(5000.0);
    endClock.Ended(6064.0, true);   // faster now: 800 ms
    endClock.Started(7000.0);
    endClock.Ended(8064.0, true);
    assert(close(endClock.AttackMs(), 800.f));  // the median of 1330, 1064, 1064
    endClock.LearnShare(532.f);                 // the game says 532 ms: the animation is twice that
    assert(close(endClock.Share(), 2.f) && close(endClock.AttackMs(), 532.f));
    assert(std::string(SourceName(AttackSource::Measured)) == "measured" && IsIdle(0, "") && IsIdle(5, "idle") && !IsIdle(69, ""));

    // The channel and the game's verdict, by Animation.dat row or name.
    assert(IsSnipeChannel(69, "") && IsSnipeChannel(3, "snipechannel") && IsSnipeChannel(12, "", 12));
    assert(!IsSnipeChannel(70, "SnipeChannelEnd") && !IsSnipeChannel(499, "SnipersMark") && !IsSnipeChannel(0, "", 0));
    assert(Verdict(551, "") == 1 && Verdict(550, "") == -1 && Verdict(3, "SnipeChannelEndPerfect") == 1 && Verdict(70, "") == 0);
    assert(Verdict(3, "SnipeChannelEnd") == 0 && Verdict(0, "Idle") == -1);

    // A release judged by the game: the verdict replaces the bar's guess.
    Tracker judge;
    judge.Update(0.0, true, shot, PerfectZone(shot, Placement::StartsAtCharge, 0.f));
    release = judge.Update(900.0, false, shot, PerfectZone(shot, Placement::StartsAtCharge, 0.f));
    assert(release && !release->perfect && !release->fromGame && close(release->attackMs, 1000.f));
    const auto* judged = judge.Judge(true);
    assert(judged && judged->perfect && judged->fromGame && judge.Recent(950.0, 900.0)->perfect);

    // The window placed from verdicts: perfect at 40 and 110 ms past full charge with a 300 ms window
    // put its start between -190 and 40; misses at -170 (before them) and 300 (after) narrow it to -170..0.
    WindowCalibrator cal;
    const auto shotAt = [](float past, bool perfect) {
        Tracker::Release r;
        r.heldMs = 1000.f + past;
        r.attackMs = 1000.f;
        r.windowMs = 300.f;
        r.perfect = perfect;
        r.fromGame = true;
        return r;
    };
    cal.Add(shotAt(-170.f, false));
    assert(!cal.Known() && cal.Shots() == 1);
    Tracker::Release guess = shotAt(10.f, true);
    guess.fromGame = false;
    cal.Add(guess);  // the bar's own guess teaches nothing
    assert(cal.Shots() == 1);
    cal.Add(shotAt(40.f, true));
    cal.Add(shotAt(110.f, true));
    cal.Add(shotAt(300.f, false));
    float spread = 0.f;
    assert(cal.Known() && close(cal.StartMs(&spread), -85.f) && close(spread, 85.f));
    cal.Clear();
    assert(!cal.Known() && cal.Shots() == 0);
}

// The game's own Perfect Timing state: the helper among the action's parts, found from the Actor.
static void TestSnipeGameWindow() {
    using namespace RadarSnipe;
    const auto close = [](float a, float b) { return std::fabs(a - b) < 0.01f; };
    // A fake process: Actor -> (at +0x1a8) action -> parts list -> {0x05 decoy, 0x0B helper}.
    constexpr uintptr_t kActor = 0x100000, kAction = 0x200000, kParts = 0x300000, kHelper = 0x400000, kDecoy = 0x500000;
    constexpr uint64_t kVtable = 0x7FF600001000ull;
    std::map<uintptr_t, std::vector<uint8_t>> mem;
    mem[kActor].assign(0x1000, 0);
    mem[kAction].assign(0x400, 0);
    mem[kParts].assign(32, 0);
    mem[kHelper].assign(0x40, 0);
    mem[kDecoy].assign(0x40, 0);
    const auto put = [&](uintptr_t block, size_t off, const void* v, size_t n) { std::memcpy(mem[block].data() + off, v, n); };
    const auto put64 = [&](uintptr_t block, size_t off, uint64_t v) { put(block, off, &v, 8); };
    const auto setState = [&](int32_t st) { put(kHelper, kHelperStateOffset, &st, 4); };
    const ReadMemory read = [&](uintptr_t a, void* out, size_t n) {
        auto it = mem.upper_bound(a);
        if (it == mem.begin()) return false;
        --it;
        if (a + n > it->first + it->second.size()) return false;
        std::memcpy(out, it->second.data() + (a - it->first), n);
        return true;
    };
    put64(kActor, 0x40, kDecoy);    // a pointer to something without parts
    put64(kActor, 0x1a8, kAction);
    put64(kAction, kActionPartsOffset, kParts);
    put64(kAction, kActionPartsOffset + 8, kParts + 32);
    const uint16_t decoyType = 0x05, helperType = kHelperPartType;
    put(kParts, 0, &decoyType, 2);
    put64(kParts, 8, kDecoy);
    put(kParts, 16, &helperType, 2);
    put64(kParts, 24, kHelper);
    put64(kHelper, 0, kVtable);
    put64(kDecoy, 0, kVtable + 0x100);
    setState(kCharging);

    GameWindowWatch watch;
    assert(!watch.Read(read, kActor).valid);  // nothing learnt
    assert(watch.Learn(read, kActor) && watch.Offset() == 0x1a8 && !watch.Confirmed());
    auto h = watch.Read(read, kActor);
    assert(h.valid && h.state == kCharging && h.helper == kHelper && h.vtable == kVtable);
    setState(kWindowOpen);
    assert(watch.Read(read, kActor).state == kWindowOpen);
    setState(7);  // not a state: no helper
    assert(!watch.Read(read, kActor).valid);
    setState(kWindowClosed);
    put64(kHelper, 0, kVtable + 8);  // another object in its place: not the helper
    assert(!watch.Read(read, kActor).valid);
    put64(kHelper, 0, kVtable);
    put64(kAction, kActionPartsOffset + 8, kParts + 24);  // a list that is not whole entries
    assert(!watch.Read(read, kActor).valid);
    put64(kAction, kActionPartsOffset + 8, kParts + 32);
    watch.ChannelEnded(true, true);
    assert(watch.Confirmed() && watch.Shots() == 1);
    // Three channels in a row without a helper: learnt again.
    watch.ChannelEnded(false, false);
    watch.ChannelEnded(false, false);
    assert(watch.Learned());
    watch.ChannelEnded(false, false);
    assert(!watch.Learned());
    // Learnt but never seen to open a window in three channels: the wrong pointer, forgotten.
    assert(watch.Learn(read, kActor));
    for (int i = 0; i < 3; ++i) watch.ChannelEnded(true, false);
    assert(!watch.Learned());
    // A patch moved the part list and the state: after three blank channels both are looked for close by,
    // and used once two channels went from charging to open.
    {
        put64(kAction, kActionPartsOffset, 0);
        put64(kAction, kActionPartsOffset + 8, 0);
        put64(kAction, kActionPartsOffset + 0x18, kParts);
        put64(kAction, kActionPartsOffset + 0x20, kParts + 32);
        setState(99);
        const int32_t zero = kCharging;
        put(kHelper, kHelperStateOffset + 8, &zero, 4);
        GameWindowWatch moved;
        for (int i = 0; i < 3; ++i) {
            for (int n = 0; n < 20; ++n) assert(!moved.Learn(read, kActor));
            moved.ChannelEnded(false, false);
        }
        bool found = false;
        for (int n = 0; n < 20 && !found; ++n) found = moved.Learn(read, kActor);
        assert(found && moved.Moved() && !moved.Trusted());
        assert(moved.Layout().parts == kActionPartsOffset + 0x18 && moved.Layout().state == kHelperStateOffset + 8);
        assert(moved.Read(read, kActor).state == kCharging);
        moved.ChannelEnded(true, true);
        assert(!moved.Trusted());
        moved.ChannelEnded(true, true);
        assert(moved.Trusted());
        // One that never opens is dropped, and the next place is tried.
        GameWindowWatch wrong;
        for (int i = 0; i < 3; ++i) wrong.ChannelEnded(false, false);
        while (!wrong.Learn(read, kActor)) {}
        for (int i = 0; i < 3; ++i) wrong.ChannelEnded(true, false);
        assert(!wrong.Learned() && !wrong.Moved());
        put64(kAction, kActionPartsOffset, kParts);
        put64(kAction, kActionPartsOffset + 8, kParts + 32);
        setState(kCharging);
    }
    // No helper anywhere: nothing learnt.
    put64(kActor, 0x1a8, 0);
    assert(!watch.Learn(read, kActor) && !watch.Learn(read, 0) && !watch.Learn(nullptr, kActor));

    // The shot's window moves to where the game opened it, keeping its length, and ends where it closed.
    Timing shot;
    shot.attackMs = 1000.f;
    shot.windowMs = 300.f;
    Tracker t;
    t.Update(0.0, true, shot, PerfectZone(shot, Placement::StartsAtCharge, 0.f));
    t.GameState(500.0, kCharging);
    assert(!t.GameOpened() && close(t.ShotZone().startMs, 1000.f));
    t.GameState(1080.0, kWindowOpen, 20.f);  // opened 80 ms late; a 20 ms offset for ping
    assert(t.GameOpened() && close(t.ShotZone().startMs, 1100.f) && close(t.ShotZone().endMs, 1400.f));
    t.GameState(1150.0, kFlash);
    assert(close(t.ShotZone().startMs, 1100.f));
    t.GameState(1330.0, kWindowClosed, 20.f);  // a 250 ms window
    assert(close(t.ShotZone().endMs, 1350.f));
    auto rel = t.Update(1200.0, false, shot, {});
    assert(rel && rel->perfect && close(rel->openMs, 1080.f) && close(rel->closeMs, 1330.f));
    // A channel that never saw it keeps the prediction.
    t.Update(2000.0, true, shot, PerfectZone(shot, Placement::StartsAtCharge, 0.f));
    rel = t.Update(2500.0, false, shot, {});
    assert(rel && rel->openMs < 0.f && !rel->perfect);
    t.GameState(2600.0, kWindowOpen);  // not channelling: ignored
    assert(!t.GameOpened());

    // Openings place the window exactly, over verdicts: the median of the last five.
    WindowCalibrator cal;
    Tracker::Release verdict;
    verdict.heldMs = 1200.f;
    verdict.attackMs = 1000.f;
    verdict.windowMs = 300.f;
    verdict.perfect = true;
    verdict.fromGame = true;
    cal.Add(verdict);
    assert(cal.Known() && cal.Openings() == 0 && cal.OpenedWindowMs() == 0.f);
    for (float past : {80.f, 70.f, 90.f}) cal.AddOpening(past, 250.f);
    cal.AddOpening(500.f, 0.f);  // an odd one, and a window not seen to close
    float spread = 0.f;
    assert(cal.Openings() == 4 && close(cal.StartMs(&spread), 90.f) && close(spread, 215.f));
    for (float past : {80.f, 80.f, 80.f, 80.f}) cal.AddOpening(past, 260.f);
    assert(cal.Openings() == 5 && close(cal.StartMs(&spread), 80.f) && close(cal.OpenedWindowMs(), 260.f));
    cal.Clear();
    assert(!cal.Known() && cal.Shots() == 0);
}

// The Snipe memory finder: values in step with the attack time across shots, and the one adopted.
static void TestSnipeMemoryFinder() {
    using namespace RadarSnipe;
    const auto close = [](double a, double b, double tol = 0.01) { return std::fabs(a - b) <= tol * std::fabs(b); };
    // A fake process: two blocks, the root pointing to the child at +0x10.
    constexpr uintptr_t kRoot = 0x100000, kChild = 0x200000;
    std::vector<uint8_t> root(0x100), child(0x80);
    const ReadMemory read = [&](uintptr_t a, void* out, size_t n) {
        const auto from = [&](uintptr_t base, const std::vector<uint8_t>& b) {
            if (a < base || a + n > base + b.size()) return false;
            std::memcpy(out, b.data() + (a - base), n);
            return true;
        };
        return from(kRoot, root) || from(kChild, child);
    };
    uint32_t seed = 12345;
    const auto noise = [&] { return seed = seed * 1664525u + 1013904223u; };
    // One shot at this attack time: noise everywhere, a constant, the child pointer, a float 1000/A in the
    // child at +0x20 (speed-like) and an int32 A in the root at +0x40 (time-like).
    const auto shot = [&](float attackMs) {
        for (size_t i = 0; i < root.size(); i += 4) {
            const uint32_t n = noise();
            std::memcpy(root.data() + i, &n, 4);
        }
        for (size_t i = 0; i < child.size(); i += 4) {
            const uint32_t n = noise();
            std::memcpy(child.data() + i, &n, 4);
        }
        // Noise must not pass for pointers (the fake has only one child).
        for (size_t i = 0; i < root.size(); i += 8) root[i] |= 1;
        const uint64_t p = kChild;
        std::memcpy(root.data() + 0x10, &p, 8);
        const int32_t constant = 777, timeLike = static_cast<int32_t>(attackMs);
        std::memcpy(root.data() + 0x30, &constant, 4);
        std::memcpy(root.data() + 0x40, &timeLike, 4);
        const float speed = 1000.f / attackMs;
        std::memcpy(child.data() + 0x20, &speed, 4);
        MemSample s;
        s.attackMs = attackMs;
        SnapshotTree(read, "actor", kRoot, root.size(), child.size(), 8, s.blocks);
        return s;
    };

    // The snapshot: the root, then what its one pointer points to.
    {
        const auto s = shot(1000.f);
        assert(s.blocks.size() == 2 && s.blocks[0].path == "actor" && s.blocks[1].path == "actor[0x10]");
        assert(s.blocks[0].bytes.size() == 0x100 && s.blocks[1].bytes.size() == 0x80);
        std::vector<MemBlock> none;
        SnapshotTree(read, "actor", 0x999000, 0x100, 0x80, 8, none);  // unreadable root: nothing
        SnapshotTree(nullptr, "actor", kRoot, 0x100, 0x80, 8, none);
        assert(none.empty());
        std::vector<MemBlock> capped;
        SnapshotTree(read, "actor", kRoot, 0x100, 0x80, 0, capped);  // no children wanted
        assert(capped.size() == 1);
    }

    std::vector<MemSample> samples;
    for (float ms : {1000.f, 1000.f}) samples.push_back(shot(ms));
    assert(FindSpeed(samples).empty());  // two shots: too few
    samples.push_back(shot(1040.f));
    assert(FindSpeed(samples).empty());  // three, but 4% apart: too close to tell
    samples.push_back(shot(800.f));
    auto hits = FindSpeed(samples);
    const auto find = [&](const std::string& path, uint32_t off) {
        return std::find_if(hits.begin(), hits.end(), [&](const MemHit& h) { return h.path == path && h.offset == off; });
    };
    const auto speedHit = find("actor[0x10]", 0x20), timeHit = find("actor", 0x40);
    assert(speedHit != hits.end() && speedHit->isFloat && speedHit->speedLike);
    assert(timeHit != hits.end() && !timeHit->isFloat && !timeHit->speedLike);
    assert(find("actor", 0x30) == hits.end());  // constant
    assert(hits.size() <= 4);                   // noise does not keep in step
    assert(SpeedReport(samples, hits).find("actor[0x10] +0x20 float speed-like") != std::string::npos);

    // Adopting: four shots are too few; five at one speed and one at another cover one speed.
    assert(!Adoptable(samples, hits));
    std::vector<MemSample> lopsided;
    for (float ms : {1000.f, 1000.f, 1000.f, 1000.f, 800.f}) lopsided.push_back(shot(ms));
    assert(SpeedsCovered(lopsided) == 1 && !Adoptable(lopsided, FindSpeed(lopsided)));
    samples.push_back(shot(800.f));  // 1000 x2, 1040, 800 x2: two speeds, five shots
    assert(SpeedsCovered(samples) == 2);
    hits = FindSpeed(samples);
    const auto adopted = Adoptable(samples, hits);
    // Both fit exactly; the one read without a pointer wins: the int32 attack time, ms = value x 1.
    assert(adopted && adopted->path == "actor" && adopted->offset == 0x40 && !adopted->isFloat && !adopted->speedLike);
    assert(close(adopted->k, 1.0) && close(adopted->AttackMs(900.0), 900.0));

    // The speed-like one through its pointer: ms = 1000 / value.
    MemSpeedSource viaPointer{"actor[0x10]", 0x20, true, true, RatioOf(*find("actor[0x10]", 0x20), samples)};
    assert(close(viaPointer.k, 1000.0));
    shot(1250.f);  // the live process now attacks slower
    const auto v = ReadValue(read, viaPointer, kRoot);
    assert(v && close(viaPointer.AttackMs(*v), 1250.0));
    assert(!ReadValue(read, viaPointer, 0x999000) && !ReadValue(read, viaPointer, 0));
    const auto direct = ReadValue(read, *adopted, kRoot);
    assert(direct && close(adopted->AttackMs(*direct), 1250.0));
    assert(viaPointer.AttackMs(0.0) == 0.f && adopted->AttackMs(5.0) == 0.f);  // 5 ms is no attack time

    // Kept in the config as text.
    const std::string text = Encode(viaPointer);
    assert(text.rfind("actor[0x10] +0x20 float speed k=", 0) == 0);
    const auto back = Decode(text);
    assert(back && back->path == "actor[0x10]" && back->offset == 0x20 && back->isFloat && back->speedLike && close(back->k, viaPointer.k));
    assert(!Decode("") && !Decode("nonsense") && !Decode("elsewhere +0x20 float speed k=1000") && !Decode("actor +0x20 float speed k=-1"));
    assert(!Decode("actor[0x10 +0x20 float speed k=1000") && !Decode("actor +0x20 double speed k=1000"));
    std::string rootName;
    int64_t childOff = 0;
    assert(SplitPath("skill-off-bar[0x1a8]", rootName, childOff) && rootName == "skill-off-bar" && childOff == 0x1a8);
    assert(SplitPath("stats", rootName, childOff) && childOff == -1 && !SplitPath("actor[12]", rootName, childOff));

    // The per-shot check: three misses in six drop it.
    MemorySpeedWatch watch;
    assert(watch.Verify(1000.f, 1000.f) == MemorySpeedWatch::Check::None);  // nothing adopted
    watch.Adopt(viaPointer, true);
    assert(watch.Source() && watch.Verified());
    assert(watch.Verify(1000.f, 1050.f) == MemorySpeedWatch::Check::Hit);   // 5% off: in step
    assert(watch.Verify(1000.f, 800.f) == MemorySpeedWatch::Check::Miss);   // 25% off
    assert(watch.Verify(1000.f, 700.f) == MemorySpeedWatch::Check::Miss);
    assert(watch.Verify(1000.f, 1000.f) == MemorySpeedWatch::Check::Hit && watch.Source());
    assert(watch.Verify(1000.f, 1300.f) == MemorySpeedWatch::Check::Dropped && !watch.Source());
    // Six hits push old misses out of the six.
    watch.Adopt(viaPointer, true);
    watch.Verify(1000.f, 500.f);
    watch.Verify(1000.f, 500.f);
    for (int i = 0; i < 6; ++i) assert(watch.Verify(1000.f, 1000.f) == MemorySpeedWatch::Check::Hit);
    assert(watch.Verify(1000.f, 500.f) == MemorySpeedWatch::Check::Miss && watch.Source());
    // One remembered from an earlier session goes at two misses, unless three hits come first.
    watch.Adopt(viaPointer, false);
    assert(!watch.Verified() && watch.Verify(1000.f, 500.f) == MemorySpeedWatch::Check::Miss);
    assert(watch.Verify(1000.f, 500.f) == MemorySpeedWatch::Check::Dropped);
    watch.Adopt(viaPointer, false);
    for (int i = 0; i < 3; ++i) watch.Verify(1000.f, 1000.f);
    assert(watch.Verified() && watch.Verify(1000.f, 500.f) == MemorySpeedWatch::Check::Miss);
    assert(watch.Verify(1000.f, 500.f) == MemorySpeedWatch::Check::Miss && watch.Source());
    assert(std::string(SourceName(AttackSource::Memory)) == "memory");
    assert(AttackSource::Memory > AttackSource::Measured && AttackSource::Memory < AttackSource::Game);
}

static void TestExpeditionMemory() {
    using namespace RadarExpedition;
    const std::string detonator = std::string(kObjects) + "ExpeditionDetonator";
    assert(KindOf(detonator) == Kind::Detonator && RadarFar::MatchesAnyTerm(detonator, kDetonatorTerm));
    assert(!RadarFar::MatchesAnyTerm(std::string(kObjects) + "ExpeditionMarker", kDetonatorTerm));

    assert(AreaKey("Savannah", "").empty() && AreaKey("Savannah", "a1") != AreaKey("Savannah", "b2"));
    AreaMemory<int> memory;
    memory.Store("", 1);  // no hash: never kept
    assert(memory.Size() == 0);
    memory.Store("a", 1);
    memory.Store("a", 2);  // the latest visit replaces the earlier
    assert(memory.Size() == 1 && *memory.Take("a") == 2 && !memory.Take("a"));
    for (int i = 0; i <= static_cast<int>(AreaMemory<int>::kAreas); ++i) memory.Store("m" + std::to_string(i), i);
    assert(memory.Size() == AreaMemory<int>::kAreas && !memory.Take("m0") && *memory.Take("m1") == 1);

    struct T {
        Kind kind = Kind::None;
        float gx = 0.f, gy = 0.f;
        bool seen = false;
    };
    std::map<uint32_t, T> targets{{1, {Kind::Marker, 10.f, 10.f, false}},
                                  {2, {Kind::Remnant, 10.5f, 10.f, false}},
                                  {3, {Kind::Marker, 40.f, 40.f, true}}};
    assert(RecalledNear(targets, Kind::Marker, 10.4f, 10.6f)->first == 1u);
    assert(RecalledNear(targets, Kind::Remnant, 10.f, 10.f)->first == 2u);
    assert(RecalledNear(targets, Kind::Marker, 12.f, 10.f) == targets.end());  // too far
    assert(RecalledNear(targets, Kind::Marker, 40.f, 40.f) == targets.end());  // already read this visit
}

// Finished league encounters: by the game's minimap icon, what a rule does then, kept per area.
static void TestEncounterState() {
    using namespace RadarData;
    assert(IsFinishedIcon("RitualRuneFinished") && IsFinishedIcon("IncursionArchitectInactive") && IsFinishedIcon("AbyssPitInactive"));
    assert(IsFinishedIcon("DeliriumShardRedDeactive") && IsFinishedIcon("IncursionEncounterComplete") && IsFinishedIcon("TitanGrottoEntranceInActive"));
    assert(!IsFinishedIcon("RitualRune") && !IsFinishedIcon("IncursionArchitectActive") && !IsFinishedIcon("Breach") && !IsFinishedIcon(""));
    assert(WhenDoneOf("") == WhenDone::Keep && WhenDoneOf("dim") == WhenDone::Dim && WhenDoneOf("Hide") == WhenDone::Hide);
    assert(WhenDoneOf("other") == WhenDone::Keep);
    const unsigned dimmed = DimmedColor(0xFF2040E0u);  // ABGR: a strong red, opaque
    assert(((dimmed >> 24) & 0xFFu) == 0x7Fu && (dimmed & 0xFFu) == ((dimmed >> 8) & 0xFFu));  // half alpha, grey

    // Kept for the area: leaving and coming back keeps it; another area starts empty.
    EncounterMemory mem;
    mem.Enter("Map|a1");
    const std::string ritual = EncounterMemory::KeyOf("stock.ritual", "Metadata/Terrain/Leagues/Ritual/RitualRuneInteractable", 100.f, 200.f);
    assert(!mem.Finished(ritual));
    mem.MarkFinished(ritual);
    assert(mem.Finished(ritual) && mem.Finished(EncounterMemory::KeyOf("stock.ritual", "Metadata/Terrain/Leagues/Ritual/RitualRuneInteractable", 101.f, 199.f)));
    assert(!mem.Finished(EncounterMemory::KeyOf("stock.breach", "Metadata/Terrain/Leagues/Ritual/RitualRuneInteractable", 100.f, 200.f)));
    mem.Enter("Hideout|h1");
    assert(!mem.Finished(ritual) && mem.Count() == 0);
    mem.Enter("Map|a1");
    assert(mem.Finished(ritual));
    mem.Enter("Map|b2");
    assert(!mem.Finished(ritual));

    // The rule fields round-trip, and the stock rules carry their settings.
    DisplayRule r;
    r.encounter = "Dim";
    r.hideUnderground = true;
    const auto back = IconTables::ParseDisplayRule(IconTables::WriteDisplayRule(r));
    assert(back.encounter == "Dim" && back.hideUnderground);
    const auto defaults = IconTables::DefaultDisplayRules();
    auto stock = [&](const char* id) { return *std::find_if(defaults.begin(), defaults.end(), [&](const DisplayRule& d) { return d.id == id; }); };
    assert(stock("stock.ritual").encounter == "Dim" && stock("stock.breach").encounter == "Hide" && stock("stock.abyss").encounter == "Dim");
}

// Azmeri spirits: free ones by path whatever their type and with no life read, the ones in a monster
// or a chest by mod (PoE2 1.0.0.5.3 MonsterVarieties and Mods).
static void TestAzmeriSpiritRules() {
    using namespace RadarData;
    assert(IsSlain(0, 100) && !IsSlain(1, 100) && !IsSlain(0, 0));  // no life read is not dead
    const auto defaults = IconTables::DefaultDisplayRules();
    auto stock = [&](const char* id) { return *std::find_if(defaults.begin(), defaults.end(), [&](const DisplayRule& d) { return d.id == id; }); };
    auto index = [&](const char* id) {
        return std::find_if(defaults.begin(), defaults.end(), [&](const DisplayRule& d) { return d.id == id; }) - defaults.begin();
    };
    const auto vivid = stock("stock.free_wisp_vivid");
    assert(vivid.categories.empty() && vivid.life.empty());
    const auto matches = [](const DisplayRule& r, std::string_view path) {
        return std::any_of(r.matchTerms.begin(), r.matchTerms.end(), [&](const std::string& t) { return MatchesRuleTerm(path, t); });
    };
    assert(matches(vivid, "Metadata/Monsters/TormentedSpirits/TormentedSpiritoftheWolfVivid"));
    assert(matches(stock("stock.free_wisp_sacred"), "Metadata/Monsters/TormentedSpirits/TormentedSpiritoftheRabbitSacred_"));
    assert(matches(stock("stock.free_wisp_abyss"), "Metadata/Monsters/TormentedSpirits/Vampire/TormentedSpiritoftheVampire"));
    // The riding daemon matches the free-wisp glob too, so the hiding rule must come first.
    const char* daemon = "Metadata/Monsters/TormentedSpirits/TormentedSpiritoftheWolfVividPossesedDaemon";
    assert(matches(stock("stock.hide_wisp_daemon"), daemon) && stock("stock.hide_wisp_daemon").categories.empty());
    assert(index("stock.hide_wisp_daemon") < index("stock.free_wisp_vivid"));
    const auto modMatches = [](const DisplayRule& r, std::string_view mod) {
        return std::any_of(r.mods.begin(), r.mods.end(), [&](const std::string& t) { return MatchesRuleTerm(mod, t); });
    };
    assert(modMatches(stock("stock.possessed_vivid"), "SpiritOfTheWolfPossessed") && modMatches(stock("stock.possessed_vivid"), "SpiritPossessedDex"));
    assert(modMatches(stock("stock.possessed_sacred"), "SpiritOfTheRabbitRarePossessed"));
    assert(modMatches(stock("stock.possessed_abyss"), "SpiritOfTheVampirePosessed"));
    assert(modMatches(stock("stock.spirit_touched"), "SpiritOfTheOxTouched"));
    // A chest a spirit ran into, by kind, ahead of every strongbox rule, and only while unopened.
    const auto chest = stock("stock.possessed_chest_wild");
    assert(chest.categories == std::vector<std::string>{"Chest"} && chest.chest == "Unopened" && modMatches(chest, "PossessedChestOx"));
    assert(!modMatches(chest, "PossessedChestWolf") && modMatches(stock("stock.possessed_chest_vivid"), "PossessedChestWolf"));
    assert(modMatches(stock("stock.possessed_chest_abyss"), "PossessedChestAbyss") && modMatches(stock("stock.possessed_chest_sacred"), "PossessedChestFox"));
    assert(index("stock.possessed_chest_abyss") < index("stock.vaal_strongbox") && index("stock.possessed_chest_vivid") < index("stock.quest_chest"));

    // Named by animal: the stock labels carry "{spirit}".
    assert(stock("stock.free_wisp_vivid").label == "Vivid {spirit}" && stock("stock.possessed_wild").label == "Possessed {spirit}");
    assert(stock("stock.spirit_touched").label == "{spirit}-touched" && stock("stock.possessed_chest_sacred").label == "Possessed {spirit}");
}

// The spirit's animal for the labels, and free spirits read from the game's awake-entity map.
static void TestSpiritNames() {
    using namespace RadarSpirits;
    assert(AnimalAfter("Metadata/Monsters/TormentedSpirits/TormentedSpiritoftheWolfVivid", "TormentedSpiritofthe") == "Wolf");
    assert(AnimalAfter("SpiritOfTheMonkeyPossessed", "SpiritOfThe") == "Primate" && AnimalAfter("SpiritOfTheSnakeTouched", "SpiritOfThe") == "Serpent");
    assert(AnimalAfter("PossessedChestOx", "PossessedChest") == "Ox" && AnimalAfter("nothing here", "SpiritOfThe").empty());
    assert((SpiritAnimals("Metadata/Monsters/TormentedSpirits/TormentedSpiritoftheRabbitSacred_", {}) == std::vector<std::string>{"Rabbit"}));
    assert((SpiritAnimals("Metadata/Monsters/TormentedSpirits/Vampire/TormentedSpiritoftheVampire", {}) == std::vector<std::string>{"Abyss"}));
    // A possessed monster: its animals from the mods, the attribute mod and the player's own charm skipped.
    assert((SpiritAnimals("Metadata/Monsters/Skeletons/Archer", {"SpiritPossessedDex", "SpiritOfTheWolfPossessed",
                                                                  "SpiritOfTheOwlPossessedViper", "SpiritOfTheCatPossessedPlayer",
                                                                  "MonsterFast"})
            == std::vector<std::string>{"Wolf", "Owl"}));
    assert((SpiritAnimals("Metadata/Monsters/Skeletons/Archer", {"SpiritOfTheVampirePosessed"}) == std::vector<std::string>{"Abyss"}));
    assert((SpiritAnimals("Metadata/Chests/StrongBoxes/Arcanist", {"PossessedChestFox", "StrongboxMod"}) == std::vector<std::string>{"Fox"}));
    assert((SpiritAnimals("Metadata/Monsters/Skeletons/Archer", {"SpiritOfTheBearTouched"}) == std::vector<std::string>{"Bear"}));
    assert(LabelWithSpirits("Possessed {spirit}", {"Wolf", "Owl"}) == "Possessed Wolf, Owl");
    assert(LabelWithSpirits("{spirit}-touched", {}) == "Spirit-touched" && LabelWithSpirits("Rare", {"Wolf"}) == "Rare");
    assert(HasSpiritToken("Vivid {spirit}") && !HasSpiritToken("Vivid Wisp"));

    // The tracker: the awake map at AreaInstance + 0x750, free spirits only, followed each frame.
    FarScanFake::Memory mem;
    FarScanFake::World world(mem);
    world.BuildChain();
    const uintptr_t area = 0x40000000;
    world.BuildMap(area, {{"Metadata/Monsters/TormentedSpirits/TormentedSpiritoftheWolfVivid", 7, 1000.f, 500.f},
                          {"Metadata/Monsters/Skeletons/Archer", 8, 1100.f, 500.f, 1},
                          {"Metadata/Monsters/TormentedSpirits/TormentedSpiritoftheOwlPrimalPossesedDaemon", 9, 1200.f, 500.f},
                          {"Metadata/Chests/Barrels/Barrel1", 10, 1300.f, 500.f, -1, 0}},
                   RadarFar::Offsets::kAwakeMap);
    const RadarFar::ReadFn read = [&](uintptr_t a, void* out, size_t n) { return mem.Read(a, out, n); };
    SpiritTracker tracker;
    const auto t0 = RadarFar::FarEntityScanner::Clock::now();
    const auto areaFn = [&] { return area; };
    tracker.Tick(read, true, 1, areaFn, t0, std::chrono::milliseconds(50));  // waits for the area to load
    assert(tracker.Spirits().empty());
    tracker.Tick(read, true, 1, areaFn, t0 + std::chrono::seconds(3), std::chrono::seconds(5));
    std::set<uint32_t> ids;
    for (const auto& sp : tracker.Spirits()) ids.insert(sp.id);
    assert((ids == std::set<uint32_t>{7, 9}));  // the daemon too: the radar's rules hide it
    const auto wolf = *std::find_if(tracker.Spirits().begin(), tracker.Spirits().end(), [](const auto& sp) { return sp.id == 7; });
    assert(wolf.worldX == 1000.f && wolf.render != 0);
    mem.Put<float>(wolf.render + RadarFar::Offsets{}.renderWorld, 1234.f);  // it moved
    tracker.Refresh(read);
    assert(std::find_if(tracker.Spirits().begin(), tracker.Spirits().end(), [](const auto& sp) { return sp.id == 7; })->worldX == 1234.f);
    mem.Put<uint64_t>(wolf.address + 8, 0);  // the entity is gone (another one in its place)
    tracker.Refresh(read);
    assert(tracker.Spirits().size() == 1 && tracker.Spirits()[0].id == 9);
    tracker.Tick(read, false, 1, areaFn, t0 + std::chrono::seconds(4), std::chrono::seconds(1));  // turned off
    assert(tracker.Spirits().empty());
}

// The player's say on a monolith, and what the map's monoliths are worth together.
static void TestMonolithChoice() {
    using namespace RadarExpedition;
    assert(NextChoice(MonolithChoice::Auto) == MonolithChoice::Force && NextChoice(MonolithChoice::Force) == MonolithChoice::Skip);
    assert(NextChoice(MonolithChoice::Skip) == MonolithChoice::Auto && std::string(ChoiceName(MonolithChoice::Skip)) == "Skip");
    MapWorth w;
    assert(w.Verdict(100.f) == -1);  // no monoliths
    AddMonolith(w, 0.f, false);
    assert(w.Verdict(100.f) == -1 && w.unpriced == 1);  // none priced yet
    AddMonolith(w, 60.f, false);
    AddMonolith(w, 500.f, true);  // done: not counted
    assert(w.monoliths == 2 && std::fabs(w.chaos - 60.f) < 0.01f);
    assert(w.Verdict(100.f) == 0 && w.Verdict(50.f) == 1 && w.Verdict(0.f) == -1);
}

static void TestExpeditionPlan() {
    using namespace RadarExpedition;
    using RadarPath::Cell;
    using RadarPath::Grid;
    auto open = [](int w, int h) {
        Grid g;
        g.width = w;
        g.height = h;
        g.cells.assign(static_cast<size_t>(w) * h, 5);
        g.maxValue = 5;
        return g;
    };
    auto checkChain = [](const PlanInput& in, const Plan& p) {
        for (const auto& s : p.steps) {
            assert(!s.walk.empty() && WalkLength(s.walk) <= in.reach);
            for (const auto& t : in.targets)
                if (t.avoid) assert(!Within(s.at, t.cell, in.radius + t.extent));
        }
        for (size_t i = 0; i < p.steps.size(); ++i) {
            const Cell from = i == 0 ? (in.placed.empty() ? in.detonator : in.placed.back()) : p.steps[i - 1].at;
            assert(p.steps[i].walk.front() == from && p.steps[i].walk.back() == p.steps[i].at);
        }
        assert(p.steps.empty() || p.steps.back().gain > 0.f);  // never ends on a charge that uncovers nothing
    };
    auto captured = [](const Plan& p, uint32_t id) {
        for (const auto& s : p.steps)
            if (std::find(s.captures.begin(), s.captures.end(), id) != s.captures.end()) return true;
        return false;
    };

    // Two groups along a corridor: the chain takes the near one, then walks on to the far one.
    const Grid g = open(400, 60);
    PlanInput in;
    in.detonator = {5, 30};
    in.charges = 3;
    in.targets = {{1, {60, 30}, 10.f}, {2, {66, 34}, 5.f}, {3, {170, 30}, 10.f}, {4, {20, 58}, 0.f}};
    Plan p = PlanCharges(g, in);
    checkChain(in, p);
    assert(captured(p, 1) && captured(p, 2) && captured(p, 3) && !captured(p, 4));
    assert(std::fabs(p.value - 25.f) < 0.01f);
    assert(p.unused >= 0 && p.steps.size() + p.unused <= 3);

    // A rich group out of reach is worth a bridge over a little value nearby.
    in.targets = {{1, {30, 50}, 1.f}, {2, {250, 30}, 50.f}, {3, {255, 32}, 50.f}};
    in.charges = 3;
    p = PlanCharges(g, in);
    checkChain(in, p);
    assert(captured(p, 2) && captured(p, 3));
    // With one charge it is out of reach: take what is near.
    in.charges = 1;
    p = PlanCharges(g, in);
    assert(p.steps.size() == 1 && captured(p, 1) && !captured(p, 2));

    // No blast reaches a remnant to avoid, even when the value sits right by it.
    in.charges = 4;
    in.targets = {{1, {70, 30}, 10.f}, {9, {40, 30}, 0.f, true}};
    p = PlanCharges(g, in);
    checkChain(in, p);
    assert(captured(p, 1));

    // A blast catches a thing at its edge: one charge, at most 89 cells down the corridor, takes a
    // marker 31 cells past it (radius 30, a cell spare, 2.25 of marker) and not one 32 past.
    in.charges = 1;
    in.targets = {{1, {125, 30}, 10.f}};
    assert(captured(PlanCharges(g, in), 1));
    in.targets = {{1, {126, 30}, 10.f}};
    assert(!captured(PlanCharges(g, in), 1));
    // And no charge lands where the game would catch a remnant to avoid by its edge.
    in.charges = 2;
    in.targets = {{1, {80, 30}, 10.f}, {9, {113, 30}, 0.f, true}};
    p = PlanCharges(g, in);
    checkChain(in, p);
    for (const auto& s : p.steps) assert(!Within(s.at, {113, 30}, in.radius + 2.25f + 1.f));

    // Charges already down: what they uncover is done, and the chain goes on from the last one.
    in.targets = {{1, {60, 30}, 10.f}, {3, {170, 30}, 10.f}};
    in.placed = {{60, 30}};
    in.charges = 3;
    p = PlanCharges(g, in);
    checkChain(in, p);
    assert(p.covered.size() == 1 && p.covered[0] == 1 && !captured(p, 1) && captured(p, 3));
    in.placed.clear();

    // Reach is measured along the ground: a wall between makes the target several hops away.
    Grid walled = open(200, 120);
    for (int y = 0; y < 110; ++y) walled.cells[static_cast<size_t>(y) * 200 + 40] = 0;
    in.detonator = {20, 10};
    in.targets = {{1, {100, 10}, 10.f}};
    in.charges = 1;
    p = PlanCharges(walled, in);
    assert(!captured(p, 1));  // the walk round the wall is ~200 cells: out of one charge's reach
    in.charges = 4;
    p = PlanCharges(walled, in);
    checkChain(in, p);
    assert(captured(p, 1) && p.steps.size() >= 2);

    // A goal close as the crow flies but a long walk round, further than the charges left can go,
    // draws none of them: they go to what they can reach.
    in.targets = {{1, {100, 10}, 10.f}, {2, {20, 60}, 1.f}};
    in.charges = 2;
    p = PlanCharges(walled, in);
    checkChain(in, p);
    assert(!captured(p, 1) && captured(p, 2));
    in.charges = 3;
    p = PlanCharges(walled, in);
    checkChain(in, p);
    assert(captured(p, 1) && captured(p, 2));
    // A blast reaches over the wall where the walk cannot: just past it is one charge away.
    in.targets = {{1, {70, 10}, 10.f}};
    in.charges = 1;
    p = PlanCharges(walled, in);
    assert(captured(p, 1) && p.steps.size() == 1 && p.steps[0].at.x < 40);

    {
        // A gate only the detonation opens: the chain stays on the near side, and takes the gate
        // itself and what the blast reaches from there, but nothing behind it.
        const Grid lane = open(400, 7);
        PlanInput gated;
        gated.detonator = {5, 3};
        gated.charges = 4;
        gated.targets = {{1, {100, 3}, 5.f}, {2, {200, 3}, 10.f}, {3, {118, 3}, 3.f}};
        gated.targets[0].wall = true;
        Plan q = PlanCharges(lane, gated);
        checkChain(gated, q);
        assert(captured(q, 1) && captured(q, 3) && !captured(q, 2));
        for (const auto& s : q.steps)
            for (const Cell& c : s.walk) assert(c.x < 97);
        // Without the gate the same chain walks on to the far group.
        gated.targets[0].wall = false;
        q = PlanCharges(lane, gated);
        assert(captured(q, 2));
        // A thin wall shuts the walk but not the blast: what lies just past it is still taken.
        Grid thin = open(400, 7);
        for (int y = 0; y < 7; ++y) thin.cells[static_cast<size_t>(y) * 400 + 150] = 0;
        gated.targets = {{1, {160, 3}, 10.f}};
        q = PlanCharges(thin, gated);
        checkChain(gated, q);
        assert(captured(q, 1));
        for (const auto& s : q.steps) assert(s.at.x < 150);

        // Two equal choices: the route being followed (the hint) keeps its place.
        PlanInput tie;
        tie.detonator = {200, 30};
        tie.charges = 1;
        tie.targets = {{1, {150, 30}, 10.f}, {2, {250, 30}, 10.f}};
        q = PlanCharges(g, tie);
        const uint32_t other = captured(q, 1) ? 2 : 1;
        tie.hint = {other == 1 ? Cell{150, 30} : Cell{250, 30}};
        q = PlanCharges(g, tie);
        assert(captured(q, other) && q.steps.size() == 1);

        // A reward inside the detonator's own footprint (ground no charge stands on) is still taken,
        // and the spare charges go on to the rest.
        Grid square = open(400, 60);
        for (int y = 26; y <= 34; ++y)
            for (int x = 46; x <= 54; ++x) square.cells[static_cast<size_t>(y) * 400 + x] = 0;
        PlanInput det;
        det.detonator = {50, 30};
        det.charges = 3;
        det.targets = {{1, {52, 31}, 10.f}, {2, {170, 30}, 5.f}};
        q = PlanCharges(square, det);  // the walk starts beside the footprint, not on the detonator
        assert(captured(q, 1) && captured(q, 2));
    }

    // Nothing worth a charge: no plan, every charge unused.
    in.targets.clear();
    in.charges = 4;
    p = PlanCharges(g, in);
    assert(p.steps.empty() && p.unused == 4);

    // The search beats greedy: the richest first charge (north, 10) is a dead end, while east holds
    // 6 and then 9 for the two charges.
    Grid junction;
    junction.width = 300;
    junction.height = 120;
    junction.cells.assign(static_cast<size_t>(300) * 120, 0);
    junction.maxValue = 5;
    for (int y = 0; y < 120; ++y)
        for (int x = 0; x < 300; ++x)
            if ((x >= 27 && x <= 33 && y >= 10 && y <= 103) || (y >= 97 && y <= 103 && x >= 20 && x <= 290))
                junction.cells[static_cast<size_t>(y) * 300 + x] = 5;
    PlanInput trap;
    trap.detonator = {30, 100};
    trap.charges = 2;
    trap.targets = {{1, {30, 25}, 10.f}, {2, {120, 100}, 6.f}, {3, {205, 100}, 9.f}};
    PlanInput greedyOnly = trap;
    greedyOnly.iterations = 0;
    assert(std::fabs(PlanCharges(junction, greedyOnly).value - 10.f) < 0.01f);
    p = PlanCharges(junction, trap);
    checkChain(trap, p);
    assert(captured(p, 2) && captured(p, 3) && std::fabs(p.value - 15.f) < 0.01f);
    // The same input gives the same plan, and the previous plan offered back is never lost.
    const Plan again = PlanCharges(junction, trap);
    assert(again.steps.size() == p.steps.size());
    for (size_t i = 0; i < p.steps.size(); ++i) assert(again.steps[i].at == p.steps[i].at);
    greedyOnly.hint = {p.steps[0].at, p.steps[1].at};
    assert(std::fabs(PlanCharges(junction, greedyOnly).value - 15.f) < 0.01f);

    // A barrel a blast reaches goes off and uncovers what lies within its own radius, setting off
    // the next barrel in turn: one charge takes a target three times its blast away.
    PlanInput props;
    props.detonator = {5, 30};
    props.charges = 1;
    props.targets = {{1, {150, 30}, 10.f}, {2, {210, 30}, 7.f}, {50, {100, 30}, 0.f, false, 60.f, 60.f},
                     {51, {155, 30}, 0.f, false, 60.f, 60.f}};
    p = PlanCharges(g, props);
    checkChain(props, p);
    assert(captured(p, 1) && captured(p, 2) && captured(p, 50) && captured(p, 51));
    // A barrel whose chain could reach a remnant to avoid is never set off.
    props.targets.push_back({9, {200, 45}, 0.f, true});
    p = PlanCharges(g, props);
    checkChain(props, p);
    assert(!captured(p, 50) && !captured(p, 51) && !captured(p, 1));

    // Runes. A rune counts once however many bring it; Power doubles the others.
    const int opulent = RuneIndex("Opulent");
    assert(opulent == 20 && RuneIndex("Power Rune") == 32 && RuneIndex(" bait ") == 33 && RuneIndex("Nonsense") == kAnyRune);
    assert(RuneSetOf("Cold, Time") == (Bit(1) | Bit(31)) && RuneSetOf("") == 0);
    const Monsters pack{10.f, 2.f, 1.f};
    assert(std::fabs(WorthWith(pack, Bit(opulent), 0) - pack.Worth() * 1.75f * 1.036f) < 0.01f);
    assert(WorthWith(pack, Bit(opulent) | Bit(32), 0) > WorthWith(pack, Bit(opulent), 0) * 1.4f);
    // Bond carried raises rares; on its own waves it also trades magic and rare packs for normal ones.
    assert(WorthWith(pack, Bit(RuneIndex("Bond")), 0) > WorthWith(pack, Bit(RuneIndex("Bond")), Bit(RuneIndex("Bond"))));
    assert(RemnantWaves(4).Worth() > RemnantWaves(3).Worth() && RemnantWaves(3).Worth() > RemnantWaves(2).Worth());
    assert(std::fabs(MarkerMonsters(true, 24.f).Worth() - 24.f) < 0.01f && MarkerMonsters(false, 0.f).Worth() == 0.f);
    // An option's runes from the game's recipes: Orb of Augmentation is Tempest then Lightning.
    auto slots = OptionSlots(2, "Orb of Augmentation", 1, 3, 0, {1}, Bit(2));
    assert(slots.size() == 2 && slots[0] == 3 && slots[1] == 2);
    slots = OptionSlots(2, "Not a reward", 1, 3, 0, {1}, Bit(2));  // matched by its runes alone
    assert(slots[0] == 3 && slots[1] == 2 && SetOfSlots(slots) == (Bit(3) | Bit(2)));
    slots = OptionSlots(2, "Not a reward", 1, 3, 0, {1}, Bit(31));  // no recipe has these: anchor only
    assert(slots[0] == 3 && slots[1] == RadarRuneData::kNoRune);

    // Special relics: told by modifier or model; their effects carry like runes, Power does not lift
    // them, and the runic henge lifts a later Runeshape's reward (x2, +100).
    assert(SpecialRelicOf({"ExpeditionRelicUpsideSpecialGoblinTotem"}, "")->reward == kGoblinTotem);
    assert(SpecialRelicOf({"ExpeditionRelicDownsideMonsterLife2", "ExpeditionRelicModifierBeastSkin"}, "")->reward == kBeastSkin);
    assert(SpecialRelicOf({}, "Art/Models/Terrain/Heath/HeathHenge03.ao")->reward == kRunicHenge);
    assert(SpecialRelicOf({}, "Art/x/wasteskaruitotem.ao")->effectBit == -1);
    assert(SpecialRelicOf({"ExpeditionRelicUpsideItemQuantityChest"}, "Art/x/tundravaalremnant.ao") == nullptr);
    const Monsters relicPack = MarkerMonsters(true, 100.f);
    assert(std::fabs(WorthWith(relicPack, Bit(kGoblinTotemBit), 0) - relicPack.Worth() * 1.15f) < 0.01f);
    const int powerRune = RuneIndex("Power");
    assert(std::fabs(WorthWith(relicPack, Bit(kSulphiteBit) | Bit(powerRune), 0) - relicPack.Worth() * 1.2f * 1.0359f) < 0.05f);
    assert(RewardWith(50.f, Bit(kRunicHengeBit)) == 200.f && RewardWith(50.f, Bit(kGoblinTotemBit)) == 50.f);
    PlanInput relics;
    relics.detonator = {200, 30};
    relics.charges = 3;
    PlanTarget totem{20, {140, 30}, 1.f};
    totem.choices = {{1.f, {}, 0, Bit(kGoblinTotemBit), true}};
    PlanTarget pen{21, {260, 30}, 100.f};
    pen.monsters = relicPack;
    relics.targets = {totem, pen};
    p = PlanCharges(g, relics);
    assert(captured(p, 20) && captured(p, 21) && std::fabs(p.value - (1.f + 115.f)) < 0.05f);
    PlanTarget henge{22, {140, 30}, 1.f};
    henge.choices = {{1.f, {}, 0, Bit(kRunicHengeBit), true}};
    PlanTarget later{23, {260, 30}, 50.f};
    later.choices = {{50.f, {}, 0, 0}};
    relics.targets = {henge, later};
    p = PlanCharges(g, relics);
    assert(std::fabs(p.value - (1.f + 200.f)) < 0.05f);

    // A Runeshape whose propagating slot carries Opulent is worth taking before a rich monster pack,
    // even though the pack alone is worth more and greedy takes it first; and its lesser reward is
    // the one to choose, for the rune.
    PlanInput carry;
    carry.detonator = {200, 30};
    carry.charges = 3;
    PlanTarget shape{7, {140, 30}, 30.f};
    shape.choices = {{30.f, {}, Bit(1), 0}, {25.f, {}, Bit(opulent) | Bit(2), Bit(opulent)}};
    PlanTarget elite{8, {260, 30}, 100.f};
    elite.monsters = MarkerMonsters(true, 100.f);
    carry.targets = {shape, elite};
    const float withRune = 25.f + WorthWith(elite.monsters, Bit(opulent), 0);
    p = PlanCharges(g, carry);
    checkChain(carry, p);
    assert(!p.steps.empty() && std::find(p.steps[0].captures.begin(), p.steps[0].captures.end(), 7u) != p.steps[0].captures.end());
    assert(std::fabs(p.value - withRune) < 0.05f && captured(p, 8));
    assert(p.picks.size() == 1 && p.picks[0] == std::make_pair(7u, 1));
    float sum = 0.f;
    for (const auto& s : p.steps) sum += s.gain;
    assert(std::fabs(sum - p.value) < 0.05f);
    carry.iterations = 0;
    assert(PlanCharges(g, carry).value < p.value - 50.f);
    // Uncovered after the pack (two charges cannot reach it first), the rune reaches nothing: the
    // better reward on its own.
    carry.iterations = 30;
    carry.charges = 2;
    carry.targets[0].cell = {330, 30};
    carry.targets[1].cell = {230, 30};
    p = PlanCharges(g, carry);
    assert(std::fabs(p.value - 130.f) < 0.05f && p.picks.size() == 1 && p.picks[0].second == 0);
    // A charge already down on the Runeshape: its rune reaches everything the plan uncovers.
    carry.charges = 3;
    carry.targets[0].cell = {140, 30};
    carry.targets[1].cell = {260, 30};
    carry.placed = {{140, 30}};
    p = PlanCharges(g, carry);
    assert(std::fabs(p.value - (WorthWith(elite.monsters, Bit(opulent), 0) - 5.f)) < 0.05f);
    assert(p.picks.size() == 1 && p.picks[0].second == 1);
}

static void TestFarChestKeeping() {
    assert(RadarFar::IsWorthyPlainChest("Metadata/Chests/Conquerors/SuppliesChestCampaign"));
    assert(RadarFar::IsWorthyPlainChest("Metadata/Chests/Conquerors/Act1MissionsSpoilsLarge"));
    assert(RadarFar::IsWorthyPlainChest("Metadata/Chests/StrongBoxes/Arcanist"));
    assert(!RadarFar::IsWorthyPlainChest("Metadata/Chests/Barrels/Barrel1"));
    RadarFar::OpenedChests opened;
    opened.Observe(1, {7});
    opened.Observe(1, {});  // stays opened when it drops out of the live list
    assert(opened.Opened(7) && !opened.Opened(8));
    opened.Observe(2, {});  // a new area
    assert(!opened.Opened(7));
}

// A deposit that leaves the live list next to you was harvested; one far away fell asleep.
static void TestSpentWisps() {
    RadarFar::SpentWisps spent;
    spent.Observe(1, {{5, 100.f, 100.f}, {6, 400.f, 100.f}}, 100.f, 120.f);
    spent.Observe(1, {}, 110.f, 110.f);  // both gone: 5 beside you, 6 at the bubble's edge
    assert(spent.Spent(5) && !spent.Spent(6) && spent.Count() == 1);
    spent.Observe(1, {{6, 400.f, 100.f}}, 390.f, 100.f);  // 6 wakes up again: still not spent
    assert(!spent.Spent(6) && spent.Spent(5));
    spent.Observe(2, {}, 0.f, 0.f);  // a new area
    assert(!spent.Spent(5) && spent.Count() == 0);
}

// GameHelper2's landmark list places some landmarks on entities or minimap icons, not tiles.
static void TestEntityLandmarkPatterns() {
    const auto either = CompilePattern("entity:Metadata/Terrain/Gallows/Act3/3_2_1/Objects/AntRareMinimapIcon"
                                       "|Metadata/Monsters/AntCarrierMonster/AntCarrierLANDMARK__");
    assert(either.entityOnly && either.alternatives.size() == 2 && either.minimapIcon.empty());
    assert(MatchPattern(either, "Metadata/Terrain/Gallows/Act3/3_2_1/Objects/AntRareMinimapIcon"));
    assert(MatchPattern(either, "Metadata/Monsters/AntCarrierMonster/AntCarrierLANDMARK__@41"));
    assert(!MatchPattern(either, "Metadata/Monsters/AntCarrierMonster/AntCarrier"));
    assert(!MatchPattern(either, "entity:Metadata/Terrain/Gallows/Act3/3_2_1/Objects/AntRareMinimapIcon"));
    assert(CompilePattern("Entity:A").entityOnly);  // the prefix in any case

    const auto icon = CompilePattern("minimap:G3_8_ParasiteRare");
    assert(icon.entityOnly && icon.alternatives.empty() && icon.minimapIcon == "g3_8_parasiterare");
    assert(!MatchPattern(icon, "G3_8_ParasiteRare"));  // never a path
    assert(MatchMinimapIcon(icon, "G3_8_ParasiteRareActive"));
    assert(MatchMinimapIcon(icon, "G3_8_ParasiteRareInactive"));
    assert(MatchMinimapIcon(icon, "g3_8_parasiterare"));
    assert(!MatchMinimapIcon(icon, "G3_8_ParasiteRareBoss"));
    assert(!MatchMinimapIcon(icon, "G3_8_Parasite"));
    assert(!MatchMinimapIcon(CompilePattern("Metadata/Terrain/Arena"), "Arena"));

    const auto room = CompilePattern("room:Metadata/Rooms/Maze_01.arm|Metadata/Rooms/Maze_0*.arm|minimap:G5_9_Maze");
    assert(room.entityOnly && room.rooms.size() == 2 && room.rooms[0] == "Metadata/Rooms/Maze_01.arm");
    assert(room.minimapIcon == "g5_9_maze" && MatchMinimapIcon(room, "G5_9_MazeActive"));
    assert(!MatchPattern(room, "Metadata/Rooms/Maze_01.arm"));  // never a tile or an entity path
    assert(CompilePattern("Room:A").rooms.size() == 1 && CompilePattern("room:A").minimapIcon.empty());
    assert(CompilePattern("room:").rooms.empty() && !MatchPattern(CompilePattern("room:"), "anything"));

    const auto tile = CompilePattern("Metadata/Terrain/Arena.tdtx:[]");
    assert(!tile.entityOnly && tile.alternatives.empty());
}

static void TestWriteFileAtomic(const fs::path& dir) {
    const auto p = dir / "atomic.json";
    assert(WriteFileAtomic(p, "first"));
    assert(WriteFileAtomic(p, "second"));  // replaces an existing file
    assert(ReadAll(p) == "second");
    assert(!fs::exists(dir / "atomic.json.tmp"));
    assert(!WriteFileAtomic(dir / "missing-dir" / "x.json", "x"));  // fails cleanly
    // The host's once-a-minute save leaves a file that already holds the text alone.
    bool written = true;
    assert(WriteFileAtomic(p, "second", &written) && !written);
    assert(WriteFileAtomic(p, "secong", &written) && written && ReadAll(p) == "secong");  // same size, new text
    assert(WriteFileAtomic(p, "longer text", &written) && written && ReadAll(p) == "longer text");
}

// A broken user.json used to be replaced by an empty list on the next save.
static void TestBrokenUserTargetsAreKept(const fs::path& pluginDir) {
    const auto user = pluginDir / "config" / "targets" / "user.json";
    const std::string broken = "{ \"G1_1\": [ { \"Name\": \"My spot\", \"Path\": \"x\" } ";  // truncated
    WriteRaw(user, broken);

    TargetDatabase db;
    db.Load(pluginDir);
    db.SaveUser(pluginDir);

    assert(fs::exists(pluginDir / "config" / "targets" / "user.json.bad"));
    assert(ReadAll(pluginDir / "config" / "targets" / "user.json.bad") == broken);
}

static void TestBrokenSettingsAreKept(const fs::path& pluginDir) {
    const auto settings = pluginDir / "config" / "settings.json";
    const std::string broken = "{ \"OverlayEnabled\": tru";
    WriteRaw(settings, broken);

    RadarConfig cfg;
    cfg.Load(pluginDir);
    cfg.Save(pluginDir);

    assert(ReadAll(pluginDir / "config" / "settings.json.bad") == broken);
    assert(nlohmann::json::accept(ReadAll(settings)));  // the new file is complete JSON
}

// The Paths tab's settings survive a save and load; out-of-range values in a hand-edited file
// are clamped.
static void TestPathSettingsSaved(const fs::path& pluginDir) {
    RadarConfig cfg;
    cfg.PathLineWidth = 2.5f;
    cfg.PathArrowSpacing = 40;
    cfg.PathArrowSpeed = 0;
    cfg.PathGroundRange = 120;
    cfg.PathBeacons = false;
    cfg.WispRouteColor = ImVec4(0.25f, 0.5f, 0.75f, 1.f);
    cfg.MapContentPanel = cfg.BreachPreview = cfg.SupplyPreview = cfg.AbyssPitPreview = false;
    cfg.MapContentLocked = cfg.IncursionPath = cfg.HeadingLines = true;
    cfg.IncursionCrystals = cfg.IncursionBenches = false;
    cfg.OffsetRepair = cfg.KeepLabelsApart = cfg.RuneShapeMarkCarried = false;
    cfg.PathToExits = true;
    cfg.ExitPathColor = ImVec4(1.f, 0.5f, 0.25f, 1.f);
    cfg.CampaignRewardColor = ImVec4(0.1f, 0.2f, 0.3f, 1.f);
    cfg.OwnColours = false;
    cfg.MiniMapMarkerScale = 0.7f;
    cfg.LargeMapMarkerScale = 1.8f;
    cfg.Save(pluginDir);
    RadarConfig back;
    back.Load(pluginDir);
    assert(back.PathLineWidth == 2.5f && back.PathArrowSpacing == 40 && back.PathArrowSpeed == 0);
    assert(back.PathGroundRange == 120 && !back.PathBeacons && back.WispRouteColor.z == 0.75f);
    assert(back.PathToExits && back.ExitPathColor.y == 0.5f);
    assert(!back.MapContentPanel && !back.BreachPreview && !back.SupplyPreview && !back.AbyssPitPreview && back.MapContentLocked);
    assert(back.HeadingLines && back.IncursionPath && !back.IncursionCrystals && !back.IncursionBenches);
    assert(!back.KeepLabelsApart && !back.RuneShapeMarkCarried);
    assert(!back.OffsetRepair && RadarConfig{}.OffsetRepair);
    assert(!back.OwnColours && RadarConfig{}.OwnColours);
    assert(back.MiniMapMarkerScale == 0.7f && back.LargeMapMarkerScale == 1.8f);
    assert(back.CampaignRewardColor.z == 0.3f && back.CampaignMainColor.x == RadarConfig{}.CampaignMainColor.x);
    assert(!RadarConfig{}.PathToExits);  // off unless asked for

    WriteRaw(pluginDir / "config" / "settings.json",
             R"({"PathLineWidth": 9, "PathArrowSpacing": 1, "PathArrowSpeed": -5, "PathGroundRange": 99999})");
    RadarConfig clamped;
    clamped.Load(pluginDir);
    assert(clamped.PathLineWidth == 3.f && clamped.PathArrowSpacing == 12 && clamped.PathArrowSpeed == 0);
    assert(clamped.PathGroundRange == 500);

    // The look: saved, clamped, and the old per-path colour option read as its mode.
    RadarConfig look;
    look.PathColorMode = 2;
    look.PathColor = ImVec4(0.2f, 0.4f, 0.6f, 1.f);
    look.PathOpacity = 0.5f;
    look.PathLineStyle = 1;
    look.PathOutline = false;
    look.PathArrowShape = 2;
    look.PathArrowSize = 1.5f;
    look.Save(pluginDir);
    RadarConfig lookBack;
    lookBack.Load(pluginDir);
    assert(lookBack.PathColorMode == 2 && lookBack.PathColor.z == 0.6f && lookBack.PathOpacity == 0.5f);
    assert(lookBack.PathLineStyle == 1 && !lookBack.PathOutline && lookBack.PathArrowShape == 2 && lookBack.PathArrowSize == 1.5f);
    WriteRaw(pluginDir / "config" / "settings.json", R"({"PathMulticolor": true, "PathOpacity": 0, "PathLineStyle": 7})");
    RadarConfig oldLook;
    oldLook.Load(pluginDir);
    assert(oldLook.PathColorMode == 1 && oldLook.PathOpacity == 0.1f && oldLook.PathLineStyle == 2);
    // An Expedition worth list from before the frozen boss keeps its values and the boss's default.
    WriteRaw(pluginDir / "config" / "settings.json",
             R"({"ExpeditionWorth": [1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16]})");
    RadarConfig oldWorth;
    oldWorth.Load(pluginDir);
    assert(oldWorth.ExpeditionWorth[15] == 16.f && oldWorth.ExpeditionWorth[16] == 60.f && oldWorth.ExpeditionWorth[17] == 22.3f
           && oldWorth.ExpeditionWorth[29] == 10.f && oldWorth.ExpeditionWorth[32] == 1.f
           && oldWorth.ExpeditionWorth[33] == 10.f && oldWorth.ExpeditionWorth[37] == 1.f);

    // the old guessed panel list moves to the captured name; a list of the user's own stays
    WriteRaw(pluginDir / "config" / "settings.json", R"({"PathHidePanels": "world,waypoint,atlas"})");
    RadarConfig old;
    old.Load(pluginDir);
    assert(old.PathHidePanels == "visual_pin_layout");
    WriteRaw(pluginDir / "config" / "settings.json", R"({"PathHidePanels": "map_control"})");
    RadarConfig own;
    own.Load(pluginDir);
    assert(own.PathHidePanels == "map_control");

    // old debug render settings load without effect; edges switched off the old way stay off
    WriteRaw(pluginDir / "config" / "settings.json",
             R"({"BoundaryRenderMode": 1, "DotRenderMode": 1, "BoundaryQuality": 4, "EnableDrawDebug": true,
                 "EnablePerfTimingCapture": true})");
    RadarConfig debugged;
    debugged.Load(pluginDir);
    assert(!debugged.EnablePerfTimingCapture && debugged.ShowBoundaryEdges);
    WriteRaw(pluginDir / "config" / "settings.json", R"({"BoundaryRenderMode": 2})");
    RadarConfig edgesOff;
    edgesOff.Load(pluginDir);
    assert(!edgesOff.ShowBoundaryEdges);

    // keys of removed settings (the terrain height mode among them) still load, and change nothing
    WriteRaw(pluginDir / "config" / "settings.json",
             R"({"TerrainHeightMode": 2, "TerrainAlignment": 1, "TerrainProjection": 2, "MapLayerProjectionMode": 1,
                 "LargeMapScaleMultiplier": 9, "POIColor": [1, 0, 0, 1], "DrawMiniMapTerrain": true, "DotSize": 3})");
    RadarConfig retired;
    retired.Load(pluginDir);
    assert(retired.DotSize == 3.f);
}

static void TestBrokenIconsAreKept(const fs::path& pluginDir) {
    const auto icons = pluginDir / "config" / "icons.json";
    const std::string broken = "{ \"BaseIcons\": {";
    WriteRaw(icons, broken);

    IconTables tables;
    tables.Load(pluginDir);
    tables.Save(pluginDir);

    assert(ReadAll(pluginDir / "config" / "icons.json.bad") == broken);
}

static size_t IndexOf(const std::vector<DisplayRule>& rules, std::string_view id) {
    for (size_t i = 0; i < rules.size(); ++i)
        if (rules[i].id == id) return i;
    return SIZE_MAX;
}

static const char* const kUniqueBoxRules[] = {"stock.vaal_strongbox", "stock.ezomyte_strongbox",
                                              "stock.ventors_strongbox", "stock.etched_beetle_strongbox"};

// Unique strongboxes share a normal box's path, so their stock rules must come first and match on Model.
static void TestUniqueStrongboxDefaults() {
    const auto rules = IconTables::DefaultDisplayRules();
    for (const char* id : kUniqueBoxRules) {
        const size_t i = IndexOf(rules, id);
        assert(i != SIZE_MAX);
        assert(!rules[i].models.empty());
        assert(i < IndexOf(rules, "stock.researchers_strongbox"));
        assert(i < IndexOf(rules, "stock.strongbox_metadata"));
    }
    const auto& vaal = rules[IndexOf(rules, "stock.vaal_strongbox")];
    assert(vaal.models[0] == "VaalStrongbox");
    const auto back = IconTables::ParseDisplayRule(IconTables::WriteDisplayRule(vaal));
    assert(back.models == vaal.models);
}

static void WriteRulesFile(const fs::path& pluginDir, const std::vector<DisplayRule>& rules, int schema) {
    nlohmann::json j;
    j["SchemaVersion"] = schema;
    j["DisplayRules"] = nlohmann::json::array();
    for (const auto& r : rules) j["DisplayRules"].push_back(IconTables::WriteDisplayRule(r));
    WriteRaw(DisplayRulesStore::PathFor(pluginDir), j.dump(4));
}

static std::vector<std::string> StockIds(const std::vector<DisplayRule>& rules) {
    std::vector<std::string> ids;
    for (const auto& r : rules)
        if (r.id.rfind("stock.", 0) == 0) ids.push_back(r.id);
    return ids;
}

// Rules are first-match: a specific rule behind a catch-all never runs.
static void TestStockRuleOrder() {
    const auto rules = IconTables::DefaultDisplayRules();
    for (const auto& r : rules)
        for (const auto& term : r.matchTerms) assert(term.find('\\') == std::string::npos);  // game paths use '/'
    auto before = [&](const char* a, const char* b) { return IndexOf(rules, a) < IndexOf(rules, b); };
    for (const char* id : {"stock.legacy_of_the_order", "stock.researchers_strongbox", "stock.blacksmiths_strongbox",
                           "stock.cartographers_strongbox", "stock.corruption_strongbox", "stock.strongbox_large"})
        assert(before(id, "stock.strongbox_metadata"));
    for (const char* id : {"stock.omen_chest", "stock.breach_chest", "stock.expedition_chest", "stock.abyssal_strongbox",
                           "stock.conquerors_supplies", "stock.conquerors_spoils"})
        assert(before(id, "stock.chest_generic"));
    assert(before("stock.expedition", "stock.delirium_bomb"));  // the size-0 catch-all hides everything after it
    assert(before("stock.conquerors_supplies", "stock.conquerors_spoils"));
}

// Chest paths from the PoE2 0.5.5.10 and 1.0 Chests tables and the rule each should reach. Only
// rules that decide on path alone take part, which is how these chests are told apart.
static void TestChestPathsReachTheRightRule() {
    const auto rules = IconTables::DefaultDisplayRules();
    auto firstPathRule = [&](const std::string& path, const char* category = "Chest") -> std::string {
        for (const auto& r : rules) {
            if (!r.enabled || r.hide || r.categories.empty()
                || std::find(r.categories.begin(), r.categories.end(), category) == r.categories.end())
                continue;
            if (!r.models.empty() || !r.mods.empty() || !r.subtypes.empty() || !r.states.empty() || !r.rarity.empty())
                continue;
            if (r.matchTerms.empty()) return r.id;  // a catch-all (the hide rules come first and are skipped)
            for (const auto& term : r.matchTerms)
                if (MatchesRuleTerm(path, term)) return r.id;
        }
        return "";
    };
    const std::pair<const char*, const char*> cases[] = {
        {"StrongBoxes/ResearchStrongboxLow", "stock.researchers_strongbox"},
        {"StrongBoxes/ResearchStrongbox", "stock.researchers_strongbox"},
        {"StrongBoxes/JewellerStrongboxExpedition", "stock.jewellers_strongbox"},
        {"StrongBoxes/CasterStrongboxHigh", "stock.arcane_strongbox"},
        {"StrongBoxes/ArmourerStrongboxLow", "stock.armourer_strongbox"},
        {"StrongBoxes/OrnateStrongbox", "stock.ornate_strongbox"},
        {"StrongBoxes/MartialStrongbox", "stock.blacksmiths_strongbox"},
        {"StrongBoxes/MapStrongboxExpedition", "stock.cartographers_strongbox"},
        {"StrongBoxes/LargeStrongboxHigh", "stock.strongbox_large"},
        {"StrongBoxes/GemStrongbox", "stock.corruption_strongbox"},
        {"StrongBoxes/BasicStrongbox", "stock.strongbox_metadata"},
        {"StrongBoxes/LandmarkStrongbox/P1_4LandmarkStrongbox1", "stock.strongbox_metadata"},
        {"Abyss/AbyssStrongboxWeapons", "stock.abyssal_strongbox"},
        {"LeagueAzmeri/OmenChest", "stock.omen_chest"},
        {"LeagueAzmeri/LandmarkOmenChest", "stock.omen_chest"},
        {"Barrels/Barrel1", "stock.chest_generic"},
        // PoE2 1.0 (Conquerors of Wraeclast)
        {"Conquerors/SuppliesChestCampaign", "stock.conquerors_supplies"},
        {"Conquerors/Act1MissionsSpoilsEpic", "stock.conquerors_spoils"},
        {"Conquerors/MarakethCastleSpoilsLarge", "stock.conquerors_spoils"},
        {"Conquerors/VampireCastleSeviraChest", "stock.conquerors_spoils"},
        {"Conquerors/ItemContainers/PickOneMagicCurrency", "stock.conquerors_spoils"},
    };
    for (const auto& [path, want] : cases) {
        const auto got = firstPathRule(std::string("Metadata/Chests/") + path);
        if (got != want) std::fprintf(stderr, "%s -> %s (want %s)\n", path, got.c_str(), want);
        assert(got == want);
    }
    // Azmeri wisp deposits (MiscObjects AzmeriDustCloud): one path for every kind, shown as an
    // object instead of falling into the size-0 catch-all that hides other objects.
    assert(firstPathRule("Metadata/MiscellaneousObjects/Azmeri/AzmeriResourceBase", "Object") == "stock.azmeri_wisps");
    assert(firstPathRule("Metadata/MiscellaneousObjects/Azmeri/AzmeriResourcePrimalistBig", "Object") == "stock.azmeri_wisps");
    assert(firstPathRule("Metadata/MiscellaneousObjects/Azmeri/AzmeriFuelResupply", "Object") == "stock.wisp_fuel");
    assert(firstPathRule("Metadata/MiscellaneousObjects/Azmeri/AzmeriLightBomb", "Object") == "stock.wisp_light");
    assert(firstPathRule("Metadata/MiscellaneousObjects/SomethingElse", "Object") == "stock.delirium_bomb");
}

// Every built-in rule is placed in a Markers group on purpose, every group has rules, and the
// list names no rule that is gone.
// Markers > In this area: readable names, and Show / Path / Reset on one kind's own rule.
static void TestAreaCensus() {
    namespace AC = RadarData::AreaCensus;
    assert(AC::PrettyEntityName("Metadata/Monsters/Wolves/RottenWolf1") == "Rotten Wolf");
    assert(AC::PrettyEntityName("Metadata/NPC/Town/NPCGuard") == "NPC Guard");
    assert(AC::PrettyEntityName("Metadata/Chests/Conquerors/Act1MissionsSpoilsEpic") == "Act1 Missions Spoils Epic");
    assert(AC::PrettyEntityName("Metadata/Monsters/Thing/Spider_Large@71") == "Spider Large");
    assert(AC::PrettyEntityName("Metadata/MiscellaneousObjects/Waypoint") == "Waypoint");
    assert(AC::PrettyEntityName("12") == "12");

    const std::string wolf = "Metadata/Monsters/Wolves/RottenWolf1";
    DisplayRule seed;
    seed.categories = {"Monster"};
    seed.rarity = "Rare";
    DisplayRule stateHide;  // stands for the rules that come before the player's
    stateHide.id = "stock.hide_dead_monsters";
    stateHide.source = "Seeded";
    DisplayRule rares;
    rares.id = "stock.rare";
    rares.source = "Seeded";
    rares.categories = {"Monster"};
    rares.rarity = "Rare";
    rares.markerColor = {9, 8, 7, 255};
    rares.size = 4.f;
    std::vector<DisplayRule> rules = {stateHide, rares};

    // Hiding a kind drawn by a built-in rule adds the player's own rule, after the state hides.
    assert(AC::SetShown(rules, wolf, seed, &rules[1], false, 1));
    assert(rules.size() == 3 && rules[1].source == "User" && rules[1].hide);
    assert(rules[1].matchTerms == std::vector<std::string>{wolf} && rules[1].rarity == "Rare");
    assert(rules[1].name == "Rotten Wolf" && rules[1].markerColor.r == 9);  // keeps the look it had
    assert(AC::FindOwnRule(rules, wolf, seed) == 1u);
    assert(!AC::SetShown(rules, wolf, seed, &rules[1], false, 1));  // already hidden

    // Path shows it again and marks it; another rarity of the same monster is a different kind.
    assert(AC::SetPath(rules, wolf, seed, &rules[1], true, 1));
    assert(rules.size() == 3 && !rules[1].hide && rules[1].navigable);
    DisplayRule normal = seed;
    normal.rarity = "Normal";
    assert(!AC::FindOwnRule(rules, wolf, normal));
    assert(!AC::SetPath(rules, wolf, normal, nullptr, false, 1));  // nothing to turn off
    // Hiding drops the path; reset takes the rule away.
    assert(AC::SetShown(rules, wolf, seed, &rules[1], false, 1) && !rules[1].navigable);
    assert(AC::Reset(rules, wolf, seed) && rules.size() == 2 && !AC::Reset(rules, wolf, seed));

    // Showing an undrawn kind starts from the seed's look.
    seed.markerColor = {1, 1, 1, 255};
    assert(AC::SetShown(rules, wolf, seed, nullptr, true, 1));
    assert(!rules[1].hide && rules[1].markerColor.r == 1);
}

// The status line names the first reason the radar is not drawing, in DrawUI's order.
static void TestRadarStatus() {
    using RadarData::Status::Hidden;
    using RadarData::Status::RadarState;
    using RadarData::Status::WhyHidden;
    RadarState s;
    assert(WhyHidden(s) == Hidden::None);
    s.panel = true;
    assert(WhyHidden(s) == Hidden::Panel);
    s.foreground = false;
    assert(WhyHidden(s) == Hidden::Panel);  // not hidden in the background unless asked
    s.hideInBackground = true;
    assert(WhyHidden(s) == Hidden::Background);
    s.paused = true;
    assert(WhyHidden(s) == Hidden::Paused);
    s.town = true;
    assert(WhyHidden(s) == Hidden::Town);
    s.pathsInTown = true;
    assert(WhyHidden(s) == Hidden::TownPathsOnly);
    s.hideInTown = false;
    assert(WhyHidden(s) == Hidden::Paused);
    s.inGame = false;
    assert(WhyHidden(s) == Hidden::NotInGame);
    s.hotkeyHidden = true;
    assert(WhyHidden(s) == Hidden::Hotkey);
    s.enabled = false;
    assert(WhyHidden(s) == Hidden::Off);
}

static void TestRuleGroups() {
    using RadarData::RuleGroups::Group;
    const auto rules = IconTables::DefaultDisplayRules();
    int perGroup[static_cast<int>(Group::Count)] = {};
    for (const auto& r : rules) {
        if (IconTables::IsRuneShapeOwnedRule(r)) continue;
        if (!RadarData::RuleGroups::Listed(r.id)) std::fprintf(stderr, "no Markers group: %s\n", r.id.c_str());
        assert(RadarData::RuleGroups::Listed(r.id));
        ++perGroup[static_cast<int>(RadarData::RuleGroups::Of(r))];
        // Hide rules sit with the hidden ones, and no name is a game path.
        assert(!r.hide || RadarData::RuleGroups::Of(r) == Group::Hidden);
        assert(r.name.find_first_of("/?") == std::string::npos);
        for (size_t k = 1; k < r.name.size(); ++k)  // "NoFlameUrn"
            assert(!(std::islower(static_cast<unsigned char>(r.name[k - 1])) && std::isupper(static_cast<unsigned char>(r.name[k]))));
    }
    for (const int n : perGroup) assert(n > 0);
    for (const auto& e : RadarData::RuleGroups::kStock) assert(IndexOf(rules, e.id) != SIZE_MAX);
    // A rule the list does not know goes by what it matches.
    DisplayRule chest;
    chest.id = "stock.new_chest";
    chest.categories = {"Chest"};
    assert(RadarData::RuleGroups::Of(chest) == Group::Chests);
}

// An old file gets the later stock changes once and in place, without touching the user's edits.
static void TestDisplayRulesUpgrade(const fs::path& pluginDir) {
    const auto defaults = IconTables::DefaultDisplayRules();
    auto old = defaults;  // roughly the schema-1 defaults
    for (const char* id : {"stock.vaal_strongbox", "stock.ezomyte_strongbox", "stock.ventors_strongbox",
                           "stock.etched_beetle_strongbox", "stock.legacy_of_the_order", "stock.blacksmiths_strongbox",
                           "stock.cartographers_strongbox", "stock.corruption_strongbox", "stock.abyssal_strongbox",
                           "stock.azmeri_wisps", "stock.wisp_fuel", "stock.possessed_vivid", "stock.free_wisp_sacred"})
        old.erase(old.begin() + IndexOf(old, id));
    old[IndexOf(old, "stock.researchers_strongbox")].matchTerms = {"StrongBoxes/ResearchStrongboxHigh"};
    old[IndexOf(old, "stock.researchers_strongbox")].markerColor = {1, 2, 3, 255};  // user edit
    old[IndexOf(old, "stock.omen_chest")].matchTerms = {"Chests\\LeagueAzmeri\\OmenChest"};
    old[IndexOf(old, "stock.hide_no_flame_urn")].name = "NoFlameUrn";  // as it shipped
    old[IndexOf(old, "stock.player_self")].name = "Me";                // renamed by the user
    old[IndexOf(old, "stock.expedition")].navigable = true;            // set while Path did nothing
    for (const char* id : {"stock.strongbox_large", "stock.breach_chest", "stock.expedition_chest", "stock.expedition"}) {
        const auto rule = old[IndexOf(old, id)];  // where the old defaults had them
        old.erase(old.begin() + IndexOf(old, id));
        old.push_back(rule);
    }
    DisplayRule mine;
    mine.id = "user.my_rule";
    mine.source = "User";
    mine.name = "Mine";
    old.insert(old.begin(), mine);
    WriteRulesFile(pluginDir, old, 1);

    std::vector<DisplayRule> rules;
    DisplayRulesStore::Load(pluginDir, rules);
    assert(StockIds(rules) == StockIds(defaults));  // same order as a fresh install
    const auto& researchers = rules[IndexOf(rules, "stock.researchers_strongbox")];
    assert(researchers.matchTerms == defaults[IndexOf(defaults, "stock.researchers_strongbox")].matchTerms);
    assert(researchers.markerColor.r == 1);
    assert(rules[IndexOf(rules, "stock.omen_chest")].matchTerms == std::vector<std::string>{"OmenChest"});
    assert(rules[IndexOf(rules, "stock.hide_no_flame_urn")].name == "Unlit urns");
    assert(rules[IndexOf(rules, "stock.player_self")].name == "Me");
    assert(!rules[IndexOf(rules, "stock.expedition")].navigable);
    assert(IndexOf(rules, "user.my_rule") == 0);
    assert(nlohmann::json::parse(ReadAll(DisplayRulesStore::PathFor(pluginDir)))["SchemaVersion"] == DisplayRulesStore::kSchemaVersion);

    // Deleting a stock rule afterwards sticks.
    rules.erase(rules.begin() + IndexOf(rules, "stock.vaal_strongbox"));
    std::string note;
    assert(DisplayRulesStore::Save(pluginDir, rules, note));
    std::vector<DisplayRule> again;
    DisplayRulesStore::Load(pluginDir, again);
    assert(IndexOf(again, "stock.vaal_strongbox") == SIZE_MAX);

    // A schema-2 file (from the first unique-box build) gets only the schema-3 changes.
    auto v2 = defaults;
    v2.erase(v2.begin() + IndexOf(v2, "stock.ezomyte_strongbox"));  // deleted by the user under schema 2
    v2.erase(v2.begin() + IndexOf(v2, "stock.abyssal_strongbox"));
    v2.erase(v2.begin() + IndexOf(v2, "stock.azmeri_wisps"));
    WriteRulesFile(pluginDir, v2, 2);
    std::vector<DisplayRule> fromV2;
    DisplayRulesStore::Load(pluginDir, fromV2);
    assert(IndexOf(fromV2, "stock.ezomyte_strongbox") == SIZE_MAX);
    assert(IndexOf(fromV2, "stock.abyssal_strongbox") != SIZE_MAX);
    assert(IndexOf(fromV2, "stock.azmeri_wisps") != SIZE_MAX);

    // A schema-4 file (the first wisp build) gets the wider wisp path, keeping its colour.
    auto v4 = defaults;
    auto& wild = v4[IndexOf(v4, "stock.wisps_wild")];
    wild.matchTerms = {"MiscellaneousObjects/Azmeri/AzmeriResourceBase"};
    wild.markerColor = {9, 9, 9, 255};
    WriteRulesFile(pluginDir, v4, 4);
    std::vector<DisplayRule> fromV4;
    DisplayRulesStore::Load(pluginDir, fromV4);
    const auto& wildNow = fromV4[IndexOf(fromV4, "stock.wisps_wild")];
    assert(wildNow.matchTerms == std::vector<std::string>{"MiscellaneousObjects/Azmeri/AzmeriResource"});
    assert(wildNow.markerColor.r == 9);

    // A schema-6 file gets the dangerous-rare rules ahead of the rarity rules; the user's own
    // change to the rare rule stays.
    const char* const danger[] = {"stock.danger_slow", "stock.danger_drain", "stock.danger_immune", "stock.danger_hazard"};
    auto v6 = defaults;
    for (const char* id : danger) v6.erase(v6.begin() + static_cast<std::ptrdiff_t>(IndexOf(v6, id)));
    v6[IndexOf(v6, "stock.monster_rare")].markerColor = {8, 8, 8, 255};
    WriteRulesFile(pluginDir, v6, 6);
    std::vector<DisplayRule> fromV6;
    DisplayRulesStore::Load(pluginDir, fromV6);
    for (const char* id : danger) {
        assert(IndexOf(fromV6, id) != SIZE_MAX);
        assert(IndexOf(fromV6, id) < IndexOf(fromV6, "stock.poi_monster"));
        assert(IndexOf(fromV6, id) > IndexOf(fromV6, "stock.possessed_sacred"));
    }
    assert(fromV6[IndexOf(fromV6, "stock.monster_rare")].markerColor.r == 8);
    assert(StockIds(fromV6) == StockIds(defaults));

    // A schema-11 file gets the in-Void rule just ahead of the Amanamu rule, and the possessed rules
    // their stack count while keeping the user's colour.
    auto v11 = defaults;
    v11.erase(v11.begin() + static_cast<std::ptrdiff_t>(IndexOf(v11, "stock.amanamu_in_void")));
    auto& vivid = v11[IndexOf(v11, "stock.possessed_vivid")];
    vivid.stackBuff.clear();
    vivid.markerColor = {7, 7, 7, 255};
    WriteRulesFile(pluginDir, v11, 11);
    std::vector<DisplayRule> fromV11;
    DisplayRulesStore::Load(pluginDir, fromV11);
    assert(IndexOf(fromV11, "stock.amanamu_in_void") + 1 == IndexOf(fromV11, "stock.amanamu_rare"));
    const auto& vividNow = fromV11[IndexOf(fromV11, "stock.possessed_vivid")];
    assert(vividNow.stackBuff == "tormented_spirit_power" && vividNow.markerColor.r == 7);
    assert(fromV11[IndexOf(fromV11, "stock.amanamu_in_void")].buffs
           == std::vector<std::string>{"abyss_lightless_well_immune"});
    assert(StockIds(fromV11) == StockIds(defaults));
    const auto back = IconTables::ParseDisplayRule(IconTables::WriteDisplayRule(vividNow));
    assert(back.stackBuff == vividNow.stackBuff && back.buffs == vividNow.buffs);

    // A schema-12 file gets the free wisps' empowerment stat, keeping the user's colour.
    auto v12 = defaults;
    auto& freeVivid = v12[IndexOf(v12, "stock.free_wisp_vivid")];
    freeVivid.stat.clear();
    freeVivid.markerColor = {9, 9, 9, 255};
    WriteRulesFile(pluginDir, v12, 12);
    std::vector<DisplayRule> fromV12;
    DisplayRulesStore::Load(pluginDir, fromV12);
    const auto& freeVividNow = fromV12[IndexOf(fromV12, "stock.free_wisp_vivid")];
    assert(freeVividNow.stat == "azmeri_spirit_boost" && freeVividNow.markerColor.r == 9);
    assert(fromV12[IndexOf(fromV12, "stock.free_wisp_abyss")].stat == "azmeri_spirit_boost");
    assert(StockIds(fromV12) == StockIds(defaults));
    assert(IconTables::ParseDisplayRule(IconTables::WriteDisplayRule(freeVividNow)).stat == "azmeri_spirit_boost");

    // A schema-13 file gets the POI (boss) rule limited to hostiles, so a boss on the player's side (a
    // minion build's captured boss) shows as a friendly; the user's colour stays.
    assert(defaults[IndexOf(defaults, "stock.poi_monster")].reaction == "Hostile");
    assert(IndexOf(defaults, "stock.monster_friendly") != SIZE_MAX);
    auto v13 = defaults;
    auto& poi = v13[IndexOf(v13, "stock.poi_monster")];
    poi.reaction.clear();
    poi.markerColor = {6, 6, 6, 255};
    WriteRulesFile(pluginDir, v13, 13);
    std::vector<DisplayRule> fromV13;
    DisplayRulesStore::Load(pluginDir, fromV13);
    const auto& poiNow = fromV13[IndexOf(fromV13, "stock.poi_monster")];
    assert(poiNow.reaction == "Hostile" && poiNow.markerColor.r == 6);
    assert(StockIds(fromV13) == StockIds(defaults));

    // A schema-14 file gets the encounter settings on Ritual, Breach and Abyss, keeping the user's colour.
    auto v14 = defaults;
    auto& ritual = v14[IndexOf(v14, "stock.ritual")];
    ritual.encounter.clear();
    ritual.markerColor = {5, 5, 5, 255};
    v14[IndexOf(v14, "stock.breach")].encounter.clear();
    WriteRulesFile(pluginDir, v14, 14);
    std::vector<DisplayRule> fromV14;
    DisplayRulesStore::Load(pluginDir, fromV14);
    assert(fromV14[IndexOf(fromV14, "stock.ritual")].encounter == "Dim" && fromV14[IndexOf(fromV14, "stock.ritual")].markerColor.r == 5);
    assert(fromV14[IndexOf(fromV14, "stock.breach")].encounter == "Hide");

    // A schema-16 file gets the possessed-chest rules, and the possessed monsters' animal mods.
    auto v16 = defaults;
    for (const char* id : {"stock.possessed_chest_vivid", "stock.possessed_chest_primal", "stock.possessed_chest_wild",
                           "stock.possessed_chest_sacred", "stock.possessed_chest_abyss"})
        v16.erase(v16.begin() + static_cast<std::ptrdiff_t>(IndexOf(v16, id)));
    v16[IndexOf(v16, "stock.possessed_vivid")].mods = {"SpiritPossessedDex"};
    WriteRulesFile(pluginDir, v16, 16);
    std::vector<DisplayRule> fromV16;
    DisplayRulesStore::Load(pluginDir, fromV16);
    assert(StockIds(fromV16) == StockIds(defaults));
    assert(fromV16[IndexOf(fromV16, "stock.possessed_vivid")].mods.size() == 4);

    // A schema-17 file gets the spirit names in the labels, except a label the user changed.
    auto v17 = defaults;
    v17[IndexOf(v17, "stock.free_wisp_vivid")].label = "Vivid Wisp";
    v17[IndexOf(v17, "stock.possessed_wild")].label = "My wild one";
    v17[IndexOf(v17, "stock.spirit_touched")].label = "";
    WriteRulesFile(pluginDir, v17, 17);
    std::vector<DisplayRule> fromV17;
    DisplayRulesStore::Load(pluginDir, fromV17);
    assert(fromV17[IndexOf(fromV17, "stock.free_wisp_vivid")].label == "Vivid {spirit}");
    assert(fromV17[IndexOf(fromV17, "stock.possessed_wild")].label == "My wild one");
    assert(fromV17[IndexOf(fromV17, "stock.spirit_touched")].label == "{spirit}-touched");

    // Show label: off for every strongbox by default, on for the rest; a schema-18 file gets the strongboxes
    // turned off once, keeping their label text, and it round-trips.
    for (const auto& r : defaults) {
        const bool strongbox = r.id.find("strongbox") != std::string::npos || r.id == "stock.legacy_of_the_order";
        const bool rare = r.id.rfind("stock.danger_", 0) == 0 || r.id == "stock.expedition_bond" || r.id == "stock.amanamu_rare";
        assert(r.showLabel == !(strongbox || rare));
    }
    auto v18 = defaults;
    for (auto& r : v18) r.showLabel = true;
    WriteRulesFile(pluginDir, v18, 18);
    std::vector<DisplayRule> fromV18;
    DisplayRulesStore::Load(pluginDir, fromV18);
    const auto& vaal = fromV18[IndexOf(fromV18, "stock.vaal_strongbox")];
    assert(!vaal.showLabel && vaal.label == "Ixchel's Torment" && fromV18[IndexOf(fromV18, "stock.ritual")].showLabel);
    assert(!fromV18[IndexOf(fromV18, "stock.danger_slow")].showLabel && fromV18[IndexOf(fromV18, "stock.amanamu_in_void")].showLabel);

    // A schema-20 file gets the affixes added in 21, keeping the user's colour. Ids from the 1.0.0.5.3 Mods.
    auto v20 = defaults;
    for (const char* id : danger) v20[IndexOf(v20, id)].mods = {"MonsterOld"};
    v20[IndexOf(v20, "stock.danger_hazard")].markerColor = {6, 6, 6, 255};
    WriteRulesFile(pluginDir, v20, 20);
    std::vector<DisplayRule> fromV20;
    DisplayRulesStore::Load(pluginDir, fromV20);
    auto names = [&](const char* ruleId, const char* modId) {
        const auto& mods = fromV20[IndexOf(fromV20, ruleId)].mods;
        return std::any_of(mods.begin(), mods.end(), [&](const std::string& t) { return MatchesRuleTerm(modId, t); });
    };
    for (const char* id : {"MonsterMagmaBarrier1", "MonsterShroudWalker2", "MonsterVolatileRocks1", "MonsterAbyssVolatileRocks1",
                           "MonsterAbyssApparitionMirage1", "MonsterAbyssApparitionBeamcaster", "MonsterAbyssFactionRunes",
                           "MonsterAbyssGeyserWalls1", "MonsterAbyssShadeWalker1", "MonsterAbyssSoulcano1"})
        assert(names("stock.danger_hazard", id));
    assert(names("stock.danger_drain", "MonsterAbyssSiphonAura1") && names("stock.danger_immune", "MonsterAbyssImmuneAura1"));
    assert(!names("stock.danger_hazard", "MonsterAbyssLightlessFaction1"));  // Amanamu's own rule
    assert(fromV20[IndexOf(fromV20, "stock.danger_hazard")].markerColor.r == 6);
    DisplayRule hidden;
    hidden.showLabel = false;
    assert(!IconTables::ParseDisplayRule(IconTables::WriteDisplayRule(hidden)).showLabel);
    assert(IconTables::ParseDisplayRule(nlohmann::json::object()).showLabel);  // an older file: shown
}

// Stand-in for PluginSDK::AreaRoom (the SDK header needs Windows).
struct FakeRoom {
    std::string Name;
    float GridX = 0, GridY = 0;
    bool Matches(const std::string& pattern) const { return Name.find(pattern) != std::string::npos; }
};

// Restore defaults puts the built-in rules back as shipped and keeps the player's own rules and
// their Expedition marker (the Markers tab promises "your own rules stay").
static void TestRestoreDefaultsKeepsUserRules(const fs::path& pluginDir) {
    auto rules = IconTables::DefaultDisplayRules();
    DisplayRule mine;
    mine.id = "user.my_rule";
    mine.source = "User";
    mine.name = "My rule";
    mine.matchTerms = {"Metadata/Chests/Mine"};
    rules.insert(rules.begin() + 3, mine);
    rules[IndexOf(rules, "stock.omen_chest")].size = 99.f;  // an edit to a built-in rule
    rules[IndexOf(rules, "stock.expedition")].markerColor = {1, 2, 3, 255};
    std::string note;
    assert(DisplayRulesStore::RestoreDefaults(pluginDir, rules, note));
    const auto defaults = IconTables::DefaultDisplayRules();
    assert(rules[IndexOf(rules, "user.my_rule")].name == "My rule");
    assert(rules[IndexOf(rules, "stock.omen_chest")].size == defaults[IndexOf(defaults, "stock.omen_chest")].size);
    const auto& expedition = rules[IndexOf(rules, "stock.expedition")].markerColor;
    assert(expedition.r == 1 && expedition.g == 2 && expedition.b == 3);
    assert(rules.size() == defaults.size() + 1);
    std::vector<DisplayRule> back;
    DisplayRulesStore::Load(pluginDir, back);  // and that is what was saved
    assert(back.size() == rules.size() && back[IndexOf(back, "user.my_rule")].name == "My rule");
}

static void TestSelectRoomTargets() {
    const std::vector<FakeRoom> rooms = {
        {"Rooms/Breach_01.arm", 100, 0}, {"Rooms/Ritual_02.arm", 5, 0},
        {"Rooms/Breach_02.arm", 10, 0},  {"Rooms/Breach_03.arm", 50, 0}};
    assert(SelectRoomTargets(rooms, "Breach", 0, 0, 0).size() == 3);  // 0 = every match
    const auto nearest = SelectRoomTargets(rooms, "Breach", 2, 0, 0);
    assert(nearest.size() == 2 && nearest[0]->GridX == 10 && nearest[1]->GridX == 50);
    assert(SelectRoomTargets(rooms, "Breach", 9, 0, 0).size() == 3);  // more than exist
    assert(SelectRoomTargets(rooms, "Delirium", 0, 0, 0).empty());
    // A room: landmark: any of its names, ExpectedCount of them, the nearest first.
    const auto two = SelectRoomLandmarks(rooms, {"Breach_01", "Breach_03", "Ritual"}, 2, 0, 0);
    assert(two.size() == 2 && two[0]->GridX == 5 && two[1]->GridX == 50);
    assert(SelectRoomLandmarks(rooms, {"Breach"}, 0, 0, 0).size() == 1);  // at least one
    assert(SelectRoomLandmarks(rooms, {}, 3, 0, 0).empty() && SelectRoomLandmarks(rooms, {"Delirium"}, 3, 0, 0).empty());
}

static RoomTarget MakeRoom(const char* name, const char* pattern, const char* category, const char* area) {
    RoomTarget r;
    r.pattern = pattern;
    r.category = category;
    r.area = area;
    r.look.name = name;
    r.look.expectedCount = 0;
    return r;
}

static std::vector<std::string> Names(const std::vector<const RoomTarget*>& targets) {
    std::vector<std::string> out;
    for (const auto* t : targets) out.push_back(t->look.name);
    std::sort(out.begin(), out.end());
    return out;
}

// rooms.json round trip, and which targets an area gets: its own plus its category's globals.
static void TestRoomTargetStore(const fs::path& pluginDir) {
    {
        RoomTargetStore store;
        store.targets = {MakeRoom("Breach", "*breach*", "Acts", "*"), MakeRoom("Ritual", "*ritual*", "Acts", "G1_1"),
                         MakeRoom("Shrine", "*shrine*", "Acts", "G1_1"), MakeRoom("Boss", "*boss*", "Endgame", "*")};
        store.targets.back().look.iconSize = 42.f;
        auto off = MakeRoom("Off", "*off*", "Acts", "*");
        off.look.enabled = false;
        store.targets.push_back(off);
        assert(store.Save(pluginDir));
    }
    RoomTargetStore store;
    store.Load(pluginDir);
    assert(store.targets.size() == 5);
    assert(store.targets[3].look.iconSize == 42.f && store.targets[3].pattern == "*boss*");
    assert((Names(store.ForArea("G1_1", false)) == std::vector<std::string>{"Breach", "Ritual", "Shrine"}));
    assert((Names(store.ForArea("G2_3", false)) == std::vector<std::string>{"Breach"}));
    assert((Names(store.ForArea("MAPBLUFF", true)) == std::vector<std::string>{"Boss"}));

    WriteRaw(RoomTargetStore::PathFor(pluginDir), "{ \"RoomTargets\": [");  // broken file is kept
    store.Load(pluginDir);
    assert(store.targets.empty());
    assert(fs::exists(fs::path(RoomTargetStore::PathFor(pluginDir)) += ".bad"));
}

// The first room-target build stored them in user.json with RoomPattern; they move to rooms.json.
static void TestRoomTargetsMoveOutOfUserJson(const fs::path& pluginDir) {
    WriteRaw(pluginDir / "config" / "targets" / "user.json", R"({
        "G1_1": [{"Name": "Spot", "Path": "Metadata/Spot"},
                 {"Name": "Ritual", "Path": "", "RoomPattern": "*ritual*", "ExpectedCount": 2}],
        "MAPBLUFF": [{"Name": "Boss", "Path": "", "RoomPattern": "*boss*"}]
    })");
    TargetDatabase db;
    db.Load(pluginDir);
    for (const auto* t : db.GetTargetsForArea("G1_1", "G1_1")) assert(t->name != "Ritual");  // not a landmark
    RoomTargetStore store;
    assert(store.Adopt(db) == 2);
    assert(store.targets[0].pattern == "*ritual*" && store.targets[0].area == "G1_1");
    assert(store.targets[0].category == "Acts" && store.targets[0].look.expectedCount == 2);
    assert(store.targets[1].category == "Endgame");
    assert(db.SaveUser(pluginDir));
    const auto user = ReadAll(pluginDir / "config" / "targets" / "user.json");
    assert(user.find("RoomPattern") == std::string::npos && user.find("Metadata/Spot") != std::string::npos);
}

// The Ignore tab edits ignore.json: names and switches survive a save, and disabled entries stop matching.
static void TestIgnoreList(const fs::path& pluginDir) {
    const auto file = pluginDir / "config" / "targets" / "ignore.json";
    const char* armoury = "Metadata/Chests/LeagueIncursion/ArmouryTier3";
    {
        TargetDatabase db;
        db.Load(pluginDir);  // no file yet: the bundled list
        assert(db.ignoreEntries.size() == 7);
        assert(db.ignorePatterns.MatchesAny(armoury));
        db.ignoreEntries[0].enabled = false;  // the Armoury entry
        db.RebuildIgnorePatterns();
        assert(!db.ignorePatterns.MatchesAny(armoury));
        db.AddIgnore("Barrels", "Metadata/Chests/Barrels*");
        assert(db.ignorePatterns.MatchesAny("Metadata/Chests/Barrels/Barrel1"));
        assert(db.SaveIgnore(pluginDir));
    }
    TargetDatabase db;
    db.Load(pluginDir);
    assert(db.ignoreEntries.size() == 8 && !db.ignoreEntries[0].enabled);
    assert(db.ignoreEntries[7].name == "Barrels");
    assert(!db.ignorePatterns.MatchesAny(armoury));
    assert(db.ignorePatterns.MatchesAny("Metadata/Chests/Barrels/Barrel1"));

    WriteRaw(file, "{ \"*\": [");  // broken: kept, and the bundled list is used meanwhile
    db.Load(pluginDir);
    assert(fs::exists(fs::path(file) += ".bad"));
    assert(db.ignoreEntries.size() == 7);
}

// An acts.json from an older release keeps its own areas and gains the ones added since (Acts 5 and 6).
static void TestBuiltInAreasFillGaps(const fs::path& pluginDir) {
    WriteRaw(pluginDir / "config" / "targets" / "acts.json",
             R"({ "G1_1": [{"Name": "Mine", "Path": "Metadata/Mine"}] })");
    TargetDatabase db;
    db.Load(pluginDir);
    auto names = [&](const char* area) {
        std::vector<std::string> out;
        for (const auto* t : db.GetTargetsForArea(area, area)) out.push_back(t->name);
        return out;
    };
    auto has = [](const std::vector<std::string>& v, const char* n) { return std::find(v.begin(), v.end(), n) != v.end(); };
    assert(has(names("G1_1"), "Mine") && !has(names("G1_1"), "Encampment"));
    assert(has(names("G5_1"), "The Hideaway") && has(names("G5_1"), "Odyg, the Watch Sergeant"));
    assert(has(names("G6_6_2"), "The Beast (Phase 2)"));
    assert(has(names("G5_1"), "The Fair Marylene (3 Jewels)") && has(names("G2_8"), "Artificer's Orb pillar"));
}

// An acts.json a release wrote is replaced by the current list; one edited by hand is kept. The
// current list is among the shipped ones, so the next change to it has to add its own hash.
static void TestUneditedActsRefreshed(const fs::path& pluginDir) {
    std::string builtIn;
    assert(TargetDatabase::DecodeBase64(RadarData::EmbeddedTargets::kActsJsonBase64, builtIn));
    const uint64_t* first = TargetDatabase::kShippedActsHashes;
    const uint64_t* last = first + std::size(TargetDatabase::kShippedActsHashes);
    assert(std::find(first, last, TargetDatabase::ListTextHash(builtIn)) != last);
    const fs::path acts = pluginDir / "acts.json";
    const std::string old = "{\r\n    \"G1_1\": []\r\n}";
    const uint64_t shipped[] = {TargetDatabase::ListTextHash("{\n    \"G1_1\": []\n}")};
    WriteRaw(acts, old);
    TargetDatabase::RefreshUnedited(acts, "{}", shipped, 1);
    assert(ReadAll(acts) == "{}");
    WriteRaw(acts, "{ \"G1_1\": [] }");
    TargetDatabase::RefreshUnedited(acts, "{}", shipped, 1);
    assert(ReadAll(acts) == "{ \"G1_1\": [] }");

    // endgame.json likewise, and its maps are under the codes the game uses.
    std::string endgame;
    assert(TargetDatabase::DecodeBase64(RadarData::EmbeddedTargets::kEndgameJsonBase64, endgame));
    const auto& hashes = TargetDatabase::kShippedEndgameHashes;
    assert(std::find(std::begin(hashes), std::end(hashes), TargetDatabase::ListTextHash(endgame)) != std::end(hashes));
    assert(endgame.find("\"MapTrail\"") != std::string::npos && endgame.find("\"MapOverlook\"") != std::string::npos);
    assert(endgame.find("\"MapCreek\"") == std::string::npos && endgame.find("\"MapVaalCity\"") == std::string::npos);
}

// A user landmark saved for all areas shows everywhere and survives saving twice.
static void TestGlobalUserLandmark(const fs::path& pluginDir) {
    TargetEntry t;
    t.name = "Everywhere";
    t.path = "Metadata/Spot*";
    {
        TargetDatabase db;
        db.Load(pluginDir);
        db.UpsertUserTarget("*", t);
        assert(db.SaveUser(pluginDir));
    }
    for (int round = 0; round < 2; ++round) {
        TargetDatabase db;
        db.Load(pluginDir);
        for (const char* area : {"G1_1", "MAPBLUFF"}) {
            bool found = false;
            for (const auto* e : db.GetTargetsForArea(area, area)) found |= e->name == "Everywhere";
            assert(found);
        }
        assert(db.DisplayNameForArea("*") == "Global");
        assert(db.SaveUser(pluginDir));
    }
}

// Wisp models from AzmeriWoodsDustType.WispAnimations (0.5.5.10): each reaches exactly its kind
// rule, ahead of the Unknown fallback, and the size part sets the marker scale.
static void TestWispKinds() {
    const auto rules = IconTables::DefaultDisplayRules();
    const std::pair<const char*, const char*> kinds[] = {
        {"warden", "stock.wisps_vivid"}, {"primal", "stock.wisps_primal"},
        {"vodoo", "stock.wisps_wild"}, {"sacred", "stock.wisps_sacred"}};
    for (const auto& [kind, id] : kinds) {
        assert(IndexOf(rules, id) < IndexOf(rules, "stock.azmeri_wisps"));
        for (const char* size : {"sml", "med", "big"}) {
            const std::string model = std::string("Metadata/Effects/Spells/monsters_effects/League_Azmeri/resources/"
                                                  "wisp_doodads/wisp_") + kind + "_" + size + ".ao";
            std::string first;
            for (const auto& r : rules)
                if (!r.models.empty() && ContainsCaseInsensitiveRuleText(model, r.models[0]) && first.empty()) first = r.id;
            assert(first == id);
        }
    }
    assert(WispSizeScale("wisp_primal_big.ao") == 1.f);
    assert(WispSizeScale("wisp_primal_med.ao") == 0.85f);
    assert(WispSizeScale("wisp_primal_sml.ao") == 0.70f);
    assert(WispSizeScale("Metadata/MiscellaneousObjects/Azmeri/AzmeriResourceBase") == 1.f);
}

// First run gets the Wildwood feature rooms; every room file of AzmeriFeatureRooms matches one.
static void TestWildwoodRoomTargets(const fs::path& pluginDir) {
    // The Wildwood is MapUniqueWildwood, level 65, IsMapArea (WorldAreas 0.5.5): Endgame by id or by level.
    TargetDatabase db;
    assert(db.IsEndgameArea("MapUniqueWildwood"));
    assert(db.IsEndgameArea("The Viridian Wildwood", 65));
    assert(!db.IsEndgameArea("G1_1", 12));

    RoomTargetStore store;
    store.Load(pluginDir);  // no rooms.json yet
    assert(store.targets.size() == 14);
    assert(store.ForArea("MAPUNIQUEWILDWOOD", true).size() == 14 && store.ForArea("G1_1", false).empty());
    for (const char* file : {"clearing_ambush_01.arm","clearing_dustpile_02.arm","clearing_gruthkul_blood_01_01.arm","clearing_gruthkul_blood_01_02.arm","clearing_gruthkul_blood_01_03.arm","clearing_gruthkul_blood_01_04.arm","clearing_gruthkul_blood_02_01.arm","clearing_ambush_02.arm","clearing_dustpile_01.arm","clearing_treant_henge_01_01.arm","clearing_treant_henge_01_02.arm","clearing_treant_henge_01_03.arm","clearing_treant_henge_01_04.arm","clearing_treant_henge_02_01.arm","clearing_ambush_03.arm","clearing_dustpile_03.arm","clearing_huts_01_01.arm","clearing_huts_01_02.arm","clearing_huts_01_03.arm","clearing_huts_01_04.arm","clearing_huts_02_02.arm","clearing_huts_02_03.arm","clearing_huts_02_01.arm","clearing_huts_03_01.arm","clearing_huts_03_04.arm","clearing_wolves_01.arm","shrine_gruthkul.arm","clearing_spidernest_01.arm","clearing_saplings_01.arm","shrine_ryslatha.arm","clearing_trout_swamp_01.arm","shrine_lunaris.arm","shrine_sisters.arm","shrine_solaris.arm"}) {
        const std::string name = std::string("Metadata/Terrain/Maps/UniqueWildwood/Rooms/Features/") + file;
        int matches = 0;
        for (const auto& r : store.targets)  // every default pattern is "<prefix>*"
            matches += name.rfind(r.pattern.substr(0, r.pattern.size() - 1), 0) == 0;
        assert(matches == 1);
    }
    assert(store.Missing(RoomTargetStore::WildwoodTargets()).empty());
    store.targets.erase(store.targets.begin());
    assert(store.Missing(RoomTargetStore::WildwoodTargets()).size() == 1);
    assert(store.Save(pluginDir));
    RoomTargetStore again;  // an existing file is never re-seeded
    again.Load(pluginDir);
    assert(again.targets.size() == 13);
}

// Azmeri spirits from PoE2 0.5.5.10: free wisps by MonsterVarieties path, possessed and touched
// monsters by mod (SpiritPossessed<Attr> -> BuffTemplates TormentedSpiritPower<Tier>).
static void TestAzmeriSpirits() {
    const auto rules = IconTables::DefaultDisplayRules();
    auto firstMonsterRule = [&](const std::string& path, const std::string& modId) -> std::string {
        for (const auto& r : rules) {
            // No types: any type (the free spirits, whatever type the host gives them).
            if (!r.enabled || (!r.categories.empty() && std::find(r.categories.begin(), r.categories.end(), "Monster") == r.categories.end())) continue;
            // No buffs here: a rule that needs one never matches.
            if (!r.subtypes.empty() || !r.states.empty() || !r.rarity.empty() || r.life == "Dead" || !r.buffs.empty()) continue;
            bool ok = r.matchTerms.empty();
            for (const auto& t : r.matchTerms) ok |= MatchesRuleTerm(path, t);
            if (!r.mods.empty()) {
                bool mod = false;
                for (const auto& t : r.mods) mod |= !modId.empty() && MatchesRuleTerm(modId, t);
                ok &= mod;
            }
            if (ok) return r.id;
        }
        return "";
    };
    const std::string spirits = "Metadata/Monsters/TormentedSpirits/";
    const std::pair<const char*, const char*> free[] = {
        {"TormentedSpiritoftheWolfVivid", "stock.free_wisp_vivid"}, {"TormentedSpiritoftheStagVividViper", "stock.free_wisp_vivid"},
        {"TormentedSpiritoftheOwlPrimal", "stock.free_wisp_primal"}, {"TormentedSpiritoftheBearWildViper", "stock.free_wisp_wild"},
        {"TormentedSpiritoftheRabbitSacred_", "stock.free_wisp_sacred"}, {"TormentedSpiritoftheFoxSacred", "stock.free_wisp_sacred"},
        {"TormentedSpiritoftheOwlPrimalPossesedDaemon", "stock.hide_wisp_daemon"},
        {"TormentedSpiritoftheRabbitSacredPossesedDaemonPlayer", "stock.hide_wisp_daemon"},
        {"Vampire/TormentedSpiritoftheVampire", "stock.free_wisp_abyss"}};
    for (const auto& [name, want] : free) {
        const auto got = firstMonsterRule(spirits + name, "");
        if (got != want) std::fprintf(stderr, "%s -> %s (want %s)\n", name, got.c_str(), want);
        assert(got == want);
    }
    const std::pair<const char*, const char*> mods[] = {
        {"SpiritPossessedDex", "stock.possessed_vivid"}, {"SpiritPossessedInt", "stock.possessed_primal"},
        {"SpiritPossessedStr", "stock.possessed_wild"}, {"SpiritPossessedSacred", "stock.possessed_sacred"},
        {"SpiritTouchedDex", "stock.spirit_touched"}, {"SpiritTouchedSacred", "stock.spirit_touched"},
        {"SpiritPossessedAbyss", "stock.possessed_abyss"}, {"SpiritTouchedVampire", "stock.spirit_touched"},
        {"MonsterAbyssLightlessFaction1", "stock.amanamu_rare"}};
    for (const auto& [mod, want] : mods) assert(firstMonsterRule("Metadata/Monsters/Wolves/Wolf", mod) == want);
    // An ordinary monster reaches none of the spirit rules.
    const auto plain = firstMonsterRule("Metadata/Monsters/Wolves/Wolf", "SomeOtherMod");
    for (const char* prefix : {"stock.possessed_", "stock.spirit_touched", "stock.free_wisp_", "stock.hide_wisp_daemon",
                               "stock.danger_"})
        assert(plain.rfind(prefix, 0) != 0);
    // Rare-only affixes from PoE2 0.5.5 Mods reach the dangerous-rare rules; a possessed rare stays possessed.
    const std::pair<const char*, const char*> danger[] = {
        {"MonsterTemporalAura1", "stock.danger_slow"}, {"MonsterHinderAura1", "stock.danger_slow"},
        {"MonsterPreventRecoveryAura1", "stock.danger_drain"}, {"MonsterManaSiphonAura2", "stock.danger_drain"},
        {"MonsterFlaskRemovalAura1", "stock.danger_drain"}, {"MonsterProximalTangibilityHidden1", "stock.danger_immune"},
        {"MonsterImmuneAura2", "stock.danger_immune"}, {"MonsterVolatilePlants2", "stock.danger_hazard"},
        {"MonsterLightningMirage1", "stock.danger_hazard"}, {"MonsterFrostBeacons1", "stock.danger_hazard"}};
    for (const auto& [mod, want] : danger) assert(firstMonsterRule("Metadata/Monsters/Wolves/Wolf", mod) == want);
    for (const char* harmless : {"MonsterFireResistance1", "MonsterIncreasedSpeed1", "MonsterAdditionalProjectiles1"})
        assert(firstMonsterRule("Metadata/Monsters/Wolves/Wolf", harmless).rfind("stock.danger_", 0) != 0);
    assert(WispKindIndex(".../wisp_doodads/wisp_vodoo_big.ao") == 2 && WispKindIndex("") == 4);

    // Buffs: a rule matches on any buff name; a stack count is the instances of one buff.
    const std::vector<std::string> buffNames = {"abyss_lightless_well_immune", "tormented_spirit_power",
                                                "tormented_spirit_power", "Tormented_Spirit_Power"};
    assert(AnyBuffMatches(buffNames, {"abyss_lightless_well_immune"}) && !AnyBuffMatches(buffNames, {"chilled"}));
    assert(BuffStacks(buffNames, "tormented_spirit_power") == 3 && BuffStacks(buffNames, "tormented_spirit") == 0);
    assert(LabelWithStacks("Possessed Vivid", 3) == "Possessed Vivid (3)" && LabelWithStacks("Possessed Vivid", 0) == "Possessed Vivid");
    assert(LabelWithStacks("", 2) == "(2)");

    // Stats: keys are Stats.dat row + 1 (the SDK's own examples: 690 attacks per second, 694 casts).
    assert(StatKeyOf("hundred_times_attacks_per_second") == 690 && StatKeyOf("hundred_times_casts_per_second") == 694);
    assert(StatKeyOf("Azmeri_Spirit_Boost") == 25768 && StatKeyOf("level") == 1);
    assert(StatKeyOf("not_a_stat_at_all") == 0 && StatKeyOf("") == 0);
    const std::vector<std::pair<int, int>> stats = {{1, 70}, {25764, 30}, {25764, 5}};
    assert(StatValue(stats, 25764) == 35 && StatValue(stats, 2) == 0 && StatValue(stats, 0) == 0);
    assert(LabelWithValue("Vivid Wisp", 35) == "Vivid Wisp +35" && LabelWithValue("Vivid Wisp", 0) == "Vivid Wisp");
    assert(LabelWithValue("Wisp", -4) == "Wisp -4" && LabelWithValue("", 7) == "+7");
}

// A grid from text: '#' wall, digits = cell value (walkable), '.' = 5 (open ground).
static RadarPath::Grid GridFrom(std::initializer_list<const char*> rows) {
    RadarPath::Grid g;
    g.height = static_cast<int>(rows.size());
    for (const char* r : rows) {
        g.width = static_cast<int>(std::strlen(r));
        for (int x = 0; x < g.width; ++x) {
            const uint8_t v = r[x] == '#' ? 0 : r[x] == '.' ? 5 : static_cast<uint8_t>(r[x] - '0');
            g.cells.push_back(v);
            g.maxValue = std::max(g.maxValue, v);
        }
    }
    return g;
}

static void TestPathField() {
    using namespace RadarPath;
    // 4 bits per cell, low nibble first (PoE2 walkable grid).
    const uint8_t packed[] = {0x21, 0x03};
    const Grid d = DecodeWalkable(packed, sizeof(packed), 4, 1);
    assert((d.cells == std::vector<uint8_t>{1, 2, 3, 0}) && d.maxValue == 3);

    // The only way through the wall is the gap at the bottom.
    const Grid g = GridFrom({".....#.....",
                             ".....#.....",
                             ".....#.....",
                             "..........."});
    DistanceField f;
    f.Build(g, {0, 0});
    const auto path = TracePath(g, f, {10, 0});
    assert(path.size() >= 3 && path.front() == (Cell{0, 0}) && path.back() == (Cell{10, 0}));
    for (size_t i = 0; i + 1 < path.size(); ++i) assert(HasClearLine(g, path[i], path[i + 1]));
    bool viaGap = false;
    for (const auto& c : path) viaGap |= c.y == 3;
    assert(viaGap);

    // No squeezing diagonally between two wall corners.
    const Grid corner = GridFrom({".#",
                                  "#."});
    DistanceField fc;
    fc.Build(corner, {0, 0});
    assert(fc.CostAt(1, 1) == DistanceField::kUnreached && TracePath(corner, fc, {1, 1}).empty());
    assert(!HasClearLine(corner, {0, 0}, {1, 1}));

    // Same length both ways: the open lane (5) wins over the one along a wall (1).
    const Grid lanes = GridFrom({"1111111",
                                 "1#####1",
                                 ".......",});
    DistanceField fl;
    fl.Build(lanes, {0, 1});
    const auto lanePath = TracePath(lanes, fl, {6, 1}, 1);  // segment 1: keep every cell
    bool open = false;
    for (const auto& c : lanePath) open |= c.y == 2;
    assert(open);

    // Stopping once the target is final gives the full field's cost.
    DistanceField early;
    const std::vector<Cell> targets{{10, 0}};
    early.Build(g, {0, 0}, &targets);
    assert(early.CostAt(10, 0) == f.CostAt(10, 0));
    assert(TracePath(g, early, {10, 0}).back() == (Cell{10, 0}));

    Cell near;
    assert(NearestWalkable(g, 5, 1, 2, near) && g.Walkable(near.x, near.y) && std::abs(near.x - 5) == 1);
}

// The worker: a request gives a path, a new area drops the old paths, and a path traced on the
// worker matches the one traced directly.
static void TestPathService() {
    using namespace RadarPath;
    const Grid g = GridFrom({".....#.....",
                             ".....#.....",
                             "..........."});
    std::vector<uint8_t> packed((static_cast<size_t>(g.width) + 1) / 2 * g.height, 0);
    for (int y = 0; y < g.height; ++y)
        for (int x = 0; x < g.width; ++x)
            packed[static_cast<size_t>(y) * ((g.width + 1) / 2) + x / 2] |= static_cast<uint8_t>(g.At(x, y) << ((x & 1) * 4));
    auto waitFor = [](PathService& s, uint64_t gridId) {
        for (int i = 0; i < 400; ++i) {
            if (auto r = s.Latest(); r && r->gridId == gridId && !s.Busy()) return r;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return std::shared_ptr<const PathResult>{};
    };
    PathService service;
    service.SetGrid(packed, g.width, g.height, 1);
    service.Request({0, 0}, {{7, {10, 0}}, {8, {5, 0}}});  // (5,0) is a wall: snapped next to it
    auto r = waitFor(service, 1);
    assert(r && r->paths.size() == 2);
    DistanceField f;
    f.Build(g, {0, 0});
    assert(r->paths[0].key == 7 && r->paths[0].points == TracePath(g, f, {10, 0}));
    assert(g.Walkable(r->paths[1].points.back().x, r->paths[1].points.back().y));

    service.SetGrid(packed, g.width, g.height, 2);  // a new area: no paths until asked again
    assert(!service.Latest());
    service.Request({0, 0}, {{7, {10, 0}}});
    r = waitFor(service, 2);
    assert(r && r->paths.size() == 1);

    // When DrawUI sends a request.
    using clock = std::chrono::steady_clock;
    const auto t0 = clock::now();
    RequestGate gate;
    const std::vector<PathTarget> one{{1, {100, 100}}};
    assert(gate.ShouldSend({0, 0}, one, 1, t0));                                       // first
    assert(!gate.ShouldSend({10, 0}, one, 1, t0 + std::chrono::seconds(5)));           // moved a little
    assert(!gate.ShouldSend({40, 0}, one, 1, t0 + std::chrono::milliseconds(100)));    // far, too soon
    assert(gate.ShouldSend({40, 0}, one, 1, t0 + std::chrono::milliseconds(600)));     // far, later
    assert(gate.ShouldSend({40, 0}, {{2, {100, 100}}}, 1, t0 + std::chrono::milliseconds(601)));  // new target
    assert(gate.ShouldSend({40, 0}, {{2, {100, 100}}}, 2, t0 + std::chrono::milliseconds(602)));  // new area
}

// Draw Path is kept for your own landmarks, for bundled ones (as an override) and for room targets.
static void TestDrawPathSaved(const fs::path& pluginDir) {
    auto countBundled = [](const TargetDatabase& db) {  // the shipped files already set DrawPath on most
        int n = 0;
        for (const auto& t : db.storage) n += t.category != "User" && t.drawPath;
        return n;
    };
    int bundledBefore = 0;
    {
        TargetDatabase db;
        db.Load(pluginDir);
        bundledBefore = countBundled(db);
        TargetEntry mine;
        mine.name = "Mine";
        mine.path = "Metadata/Mine*";
        mine.drawPath = true;
        db.UpsertUserTarget("G1_1", mine);
        assert(db.SaveUser(pluginDir));
        size_t bundled = SIZE_MAX;  // the first bundled landmark
        for (size_t i = 0; i < db.storage.size() && bundled == SIZE_MAX; ++i)
            if (db.storage[i].category != "User" && !db.storage[i].drawPath) bundled = i;
        assert(bundled != SIZE_MAX);
        db.storage[bundled].drawPath = true;
        assert(db.SaveBundledOverride(bundled, pluginDir));
    }
    TargetDatabase db;
    db.Load(pluginDir);
    int user = 0;
    for (const auto& t : db.storage) user += t.category == "User" && t.drawPath;
    assert(user == 1 && countBundled(db) == bundledBefore + 1);

    RoomTargetStore rooms;
    rooms.targets = {MakeRoom("Arena", "*arena*", "Endgame", "*")};
    rooms.targets[0].look.drawPath = true;
    assert(rooms.Save(pluginDir));
    RoomTargetStore again;
    again.Load(pluginDir);
    assert(again.targets.size() == 1 && again.targets[0].look.drawPath);
}

static void TestPathArrows() {
    using namespace RadarPath;
    // An L: 100 px right, then 100 px down. Arrows every 40 px from 10 px in.
    const auto arrows = ArrowsAlong({{0, 0}, {100, 0}, {100, 100}}, 40.f, 10.f);
    assert(arrows.size() == 5);  // at 10, 50, 90 | 130, 170
    assert(std::fabs(arrows[0].pos.x - 10.f) < 1e-3f && arrows[0].dir.x == 1.f);
    assert(std::fabs(arrows[3].pos.y - 30.f) < 1e-3f && arrows[3].dir.y == 1.f);  // turned the corner
    // A larger phase moves every arrow along the path (they flow toward the end).
    const auto later = ArrowsAlong({{0, 0}, {100, 0}}, 40.f, 25.f);
    assert(std::fabs(later[0].pos.x - 25.f) < 1e-3f);
    assert(ArrowsAlong({{0, 0}}, 40.f, 0.f).empty());

    // Ground samples: every 6 along the L, kept to the first 20, with the start; the end is added
    // only when it is within reach.
    const auto ahead = ResampleAlong({{0, 0}, {10, 0}, {10, 30}}, 6.f, 20.f);
    assert(ahead.size() == 4);  // 0, 6, 12 (2 down the corner), 18
    assert(ahead[2].x == 10.f && std::fabs(ahead[2].y - 2.f) < 1e-3f);
    const auto all = ResampleAlong({{0, 0}, {10, 0}}, 6.f, 100.f);
    assert(all.size() == 3 && all.back().x == 10.f);  // 0, 6, then the end
    assert(ResampleAlong({{5, 5}}, 6.f, 100.f).size() == 1);

    // Dashes: 10 on, 5 off along the L; one turns the corner as two pieces.
    const auto dashes = DashesAlong({{0, 0}, {20, 0}, {20, 20}}, 10.f, 5.f);
    assert(dashes.size() == 4);  // 0-10 | 15-20 + corner 0-5 | 30-40 (y 10-20)
    assert(dashes[0].second.x == 10.f && dashes[1].first.x == 15.f && dashes[1].second.x == 20.f);
    assert(dashes[2].first.y == 0.f && std::fabs(dashes[2].second.y - 5.f) < 1e-3f);
    assert(std::fabs(dashes[3].first.y - 10.f) < 1e-3f && dashes[3].second.y == 20.f);
    assert(DashesAlong({{0, 0}}, 10.f, 5.f).empty() && DashesAlong({{0, 0}, {5, 0}}, 0.f, 5.f).empty());
    // Only what the view shows is emitted, however far a projected point lands: a path running a
    // billion pixels off a 1000 px screen gives the screen's worth, in the same places as unclipped.
    const View screen{0.f, 0.f, 1000.f, 1000.f};
    const std::vector<Vec2> distant = {{500, 500}, {1e9f, 500}};
    const auto farArrows = ArrowsAlong(distant, 40.f, 10.f, screen);
    assert(farArrows.size() == 13 && std::fabs(farArrows[0].pos.x - 510.f) < 1e-2f);  // 510 .. 990
    const auto farDashes = DashesAlong(distant, 10.f, 5.f, screen);
    assert(farDashes.size() == 34 && std::fabs(farDashes.back().second.x - 1000.f) < 1e-2f);  // cut at the edge
    // Starting off screen: the pattern keeps its place along the line.
    const auto entering = DashesAlong({{-1e9f, 10}, {100, 10}}, 10.f, 5.f, screen);
    for (const auto& [a, b] : entering) assert(a.x >= -1e-2f && b.x <= 100.01f && b.x - a.x <= 10.01f);
    assert(!entering.empty() && entering.size() <= 8);
    // A point at infinity ends the walk instead of looping for ever.
    const float inf = std::numeric_limits<float>::infinity();
    assert(ArrowsAlong({{0, 0}, {inf, 0}}, 40.f, 0.f, screen).empty());
    assert(DashesAlong({{0, 0}, {100, 0}, {inf, inf}}, 10.f, 5.f, screen).size() == 7);
    // An arrow landing on a corner is drawn once.
    assert(ArrowsAlong({{0, 0}, {40, 0}, {40, 40}}, 40.f, 0.f).size() == 3);  // at 0, 40 (the corner), 80
    // Hide a reached path; 0 never hides.
    assert(WithinCells(0, 0, 3, 4, 5.f) && !WithinCells(0, 0, 3, 4, 4.9f) && !WithinCells(0, 0, 0, 0, 0.f));
}

static void TestWispRoute() {
    using namespace RadarPath;
    // A 120-cell open strip (clusters are judged in 30-cell blocks) with a walled-off pocket.
    std::vector<std::string> rows(5, std::string(120, '.'));
    for (int x = 100; x <= 104; ++x) rows[0][x] = rows[2][x] = '#';
    rows[1][100] = rows[1][104] = '#';
    const Grid g = GridFrom({rows[0].c_str(), rows[1].c_str(), rows[2].c_str(), rows[3].c_str(), rows[4].c_str()});
    // 30 cells either way: one deposit on the left, a cluster of three on the right.
    std::vector<Deposit> ds = {{{30, 3}, 1.f},                                  // alone
                               {{90, 3}, 1.f}, {{92, 4}, 1.f}, {{94, 3}, 1.f},  // a cluster
                               {{102, 1}, 5.f},                                 // walled off: never a stop
                               {{60, 0}, 0.f}};                                 // kind weight 0: skipped
    const auto route = PlanRoute(g, {60, 3}, ds, 10);
    assert(!route.stops.empty() && route.stops.front().x >= 90);  // the cluster first
    for (const auto& s : route.stops) {
        assert(!(s == (Cell{102, 1})) && !(s == (Cell{60, 0})));
    }
    for (size_t i = 0; i + 1 < route.points.size(); ++i) assert(HasClearLine(g, route.points[i], route.points[i + 1]));
    // Every stop is on the walk, in order.
    size_t at = 0;
    for (const auto& s : route.stops) {
        while (at < route.points.size() && !(route.points[at] == s)) ++at;
        assert(at < route.points.size());
    }
    // The cluster is one stop (deposits within 4 cells are taken together), then the lone one.
    assert(route.stops.size() == 2 && route.stops.back() == (Cell{30, 3}));

    // The worker plans it too, and drops it on an area change.
    std::vector<uint8_t> packed((static_cast<size_t>(g.width) + 1) / 2 * g.height, 0);
    for (int y = 0; y < g.height; ++y)
        for (int x = 0; x < g.width; ++x)
            packed[static_cast<size_t>(y) * ((g.width + 1) / 2) + x / 2] |= static_cast<uint8_t>(g.At(x, y) << ((x & 1) * 4));
    PathService service;
    service.SetGrid(packed, g.width, g.height, 1);
    service.RequestRoute({60, 3}, ds, 10);
    std::shared_ptr<const RouteResult> r;
    for (int i = 0; i < 400 && !(r = service.LatestRoute()); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    assert(r && r->gridId == 1 && r->route.stops.size() == 2);
    service.SetGrid(packed, g.width, g.height, 2);
    assert(!service.LatestRoute());
}

// The row-scan bake must give exactly what the per-cell version it replaced gave (this is that
// version), including odd widths (rows overlap by a nibble) and a buffer shorter than the grid.
static void TestWalkableMask() {
    using RadarData::BoundarySegment;
    auto cellAt = [](const std::vector<uint8_t>& g, size_t size, int w, int h, int x, int y) {
        if (x < 0 || y < 0 || x >= w || y >= h) return false;
        const size_t i = static_cast<size_t>(y) * static_cast<size_t>(w / 2) + static_cast<size_t>(x / 2);
        if (i >= size) return false;
        return ((x & 1) ? (g[i] >> 4) : (g[i] & 0x0F)) != 0;
    };
    uint32_t seed = 12345;
    auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
    for (int run = 0; run < 40; ++run) {
        const int w = 1 + static_cast<int>(rnd() % 37), h = 1 + static_cast<int>(rnd() % 29);
        std::vector<uint8_t> g(static_cast<size_t>(w / 2 + 1) * static_cast<size_t>(h));
        const int fill = run == 0 ? 0 : run == 1 ? 16 : static_cast<int>(rnd() % 16);  // empty, full, mixed
        for (auto& b : g) b = static_cast<uint8_t>(((rnd() % 16) < static_cast<uint32_t>(fill) ? 0x03 : 0)
                                                   | ((rnd() % 16) < static_cast<uint32_t>(fill) ? 0x50 : 0));
        size_t size = static_cast<size_t>(w / 2) * static_cast<size_t>(h);
        if (run % 5 == 4) size = size / 2;  // truncated buffer
        size = std::min(size, g.size());

        std::vector<uint8_t> refMask(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
        int refCount = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (cellAt(g, size, w, h, x, y)) refMask[static_cast<size_t>(y) * w + x] = 1, ++refCount;
        auto walk = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && refMask[static_cast<size_t>(y) * w + x]; };
        std::vector<BoundarySegment> refSegs;
        auto u = [](int v) { return static_cast<uint16_t>(v); };
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                if (!walk(x, y)) continue;
                if (!walk(x, y - 1)) refSegs.push_back({u(x), u(y), u(x + 1), u(y)});
                if (!walk(x + 1, y)) refSegs.push_back({u(x + 1), u(y), u(x + 1), u(y + 1)});
                if (!walk(x, y + 1)) refSegs.push_back({u(x), u(y + 1), u(x + 1), u(y + 1)});
                if (!walk(x - 1, y)) refSegs.push_back({u(x), u(y), u(x), u(y + 1)});
            }

        std::vector<uint8_t> mask;
        std::vector<BoundarySegment> segs;
        const int count = RadarData::DecodeWalkableMask(g.data(), size, w, h, mask);
        RadarData::BuildBoundarySegments(mask, w, h, segs);
        assert(count == refCount && mask == refMask);
        assert(segs.size() == refSegs.size());
        for (size_t i = 0; i < segs.size(); ++i)
            assert(segs[i].x0 == refSegs[i].x0 && segs[i].y0 == refSegs[i].y0 && segs[i].x1 == refSegs[i].x1
                   && segs[i].y1 == refSegs[i].y1);
    }
    // A single walkable cell has its four sides.
    const std::vector<uint8_t> one = {0x01};
    std::vector<uint8_t> mask;
    std::vector<BoundarySegment> segs;
    assert(RadarData::DecodeWalkableMask(one.data(), one.size(), 2, 1, mask) == 1);
    RadarData::BuildBoundarySegments(mask, 2, 1, segs);
    assert(segs.size() == 4);
}

// Game memory for the quest-flag reader: address ranges with bytes; a read outside them fails,
// as the host's guarded read does for a bad address.
struct FakeMemory {
    std::vector<std::pair<uintptr_t, std::vector<uint8_t>>> blocks;
    uint8_t* At(uintptr_t addr, size_t size) {
        for (auto& [base, bytes] : blocks)
            if (addr >= base && addr + size <= base + bytes.size()) return bytes.data() + (addr - base);
        blocks.push_back({addr & ~uintptr_t{0xFFF}, std::vector<uint8_t>(0x2000)});
        return At(addr, size);
    }
    void Ptr(uintptr_t addr, uint64_t value) { std::memcpy(At(addr, 8), &value, 8); }
    bool Read(uintptr_t addr, void* out, size_t size) const {
        for (const auto& [base, bytes] : blocks)
            if (addr >= base && addr + size <= base + bytes.size()) {
                std::memcpy(out, bytes.data() + (addr - base), size);
                return true;
            }
        return false;
    }
    // The chain from a "Game States" static at 0x100000 to a QuestFlagSet holding `records`.
    void Chain(const RadarQuest::ChainOffsets& o, const std::vector<std::pair<uint8_t, uint64_t>>& records,
               uintptr_t serverData = 0x500000) {
        Ptr(0x100000, 0x200000);                       // static -> GameState
        Ptr(0x200000 + o.inGameState, 0x300000);       // -> InGameState
        Ptr(0x300000 + o.areaInstance, 0x400000);      // -> AreaInstance
        Ptr(0x400000 + o.serverData, serverData);      // PlayerInfo's first qword: ServerData
        Ptr(serverData + o.flagOwner, serverData + 0x10000);
        Ptr(serverData + 0x10000 + o.flagSet, serverData + 0x20000);
        const uintptr_t begin = serverData + 0x30000;
        Ptr(serverData + 0x20000 + o.flagSet * 0 + o.records, begin);
        Ptr(serverData + 0x20000 + o.records + 8, begin + 9 * records.size());
        for (size_t i = 0; i < records.size(); ++i) {
            uint8_t* rec = At(begin + i * 9, 9);
            rec[0] = records[i].first;
            std::memcpy(rec + 1, &records[i].second, 8);
        }
    }
};

static void TestQuestLog() {
    using namespace RadarQuest;
    const auto& proof = QuestLogReader::proofs();
    assert(FlagRow("CompletedSkillGemTutorial") == 11 && FlagRow("EnteredHideout") == 46);  // the export's rows match the game's (immo-poe)
    assert(proof.size() == 2 && proof[0] == std::vector<uint32_t>{45 * 64 + 9});  // Visited-G1_1
    assert((proof[1] == std::vector<uint32_t>{11, 45 * 64 + 54}));               // MillerDefeated
    const uint64_t tutorials = (1ull << 11) | (1ull << 22) | (1ull << 46);
    const std::pair<uint8_t, uint64_t> millerRec{45, 1ull << 54};
    const ChainOffsets expected;
    const uint32_t known = RadarQuestData::kFlagCount;
    auto reader = [](FakeMemory& m) { return ReadFn([&m](uintptr_t a, void* o, size_t n) { return m.Read(a, o, n); }); };

    // A good read: chunk c bit b is row c*64+b, records may straddle the 8-byte grid.
    FakeMemory mem;
    mem.Chain(expected, {{0, tutorials}, {0x1B, 1ull << 3}, millerRec});
    FlagRead r = ReadFlags(reader(mem), 0x100000, expected, known);
    assert(r.status == ReadStatus::Ok && r.records == 3 && r.hops.size() == 7);
    assert((r.rows == std::vector<uint32_t>{11, 22, 46, 0x1B * 64 + 3, 45 * 64 + 54}));
    ChainOffsets found;
    assert(FindFlags(reader(mem), 0x100000, expected, known, proof, found).status == ReadStatus::Ok && found == expected);

    // Every failure is reported, never guessed: no root, a broken hop, bad records.
    assert(ReadFlags(reader(mem), 0, expected, known).status == ReadStatus::NoRoot);
    FakeMemory broken = mem;
    broken.Ptr(0x300000 + expected.areaInstance, 0);
    assert(ReadFlags(reader(broken), 0x100000, expected, known).status == ReadStatus::BadPointer);
    FakeMemory unordered;
    unordered.Chain(expected, {{5, 1}, {2, 1}});
    assert(ReadFlags(reader(unordered), 0x100000, expected, known).status == ReadStatus::BadRecords);
    FakeMemory odd = mem;
    odd.Ptr(0x500000 + 0x20000 + expected.records + 8, 0x500000 + 0x30000 + 10);  // 10 bytes: not 9-byte records
    assert(ReadFlags(reader(odd), 0x100000, expected, known).status == ReadStatus::BadRecords);
    FakeMemory huge = mem;
    huge.Ptr(0x500000 + 0x20000 + expected.records + 8, 0x500000 + 0x30000 + 9ull * 100000000);
    assert(ReadFlags(reader(huge), 0x100000, expected, known).status == ReadStatus::BadRecords);
    FakeMemory far;
    far.Chain(expected, {{0, tutorials}, millerRec, {250, 1}});  // past any flag table
    assert(ReadFlags(reader(far), 0x100000, expected, known).status == ReadStatus::BadRecords);

    // Flags past the table are a patched game: its rows may all have moved, so none is used, and
    // no other offsets are tried (the chain is right).
    FakeMemory newer;
    newer.Chain(expected, {{0, tutorials}, millerRec, {RadarQuestData::kFlagCount / 64 + 1, 1}});
    const FlagRead patched = ReadFlags(reader(newer), 0x100000, expected, known);
    assert(patched.status == ReadStatus::Ok && patched.unknownRows == 1);
    assert(Proven(patched, proof).status == ReadStatus::NewerGame && Proven(patched, proof).rows.empty());
    assert(FindFlags(reader(newer), 0x100000, expected, known, proof, found).status == ReadStatus::NewerGame);
    {  // a patch that moves the chain and adds flags at once: found, and still not used
        ChainOffsets shifted = expected;
        shifted.serverData += 8;
        FakeMemory both;
        both.Chain(shifted, {{0, tutorials}, millerRec, {RadarQuestData::kFlagCount / 64 + 1, 1}});
        ChainOffsets at;
        assert(FindFlags(reader(both), 0x100000, expected, known, proof, at).status == ReadStatus::NewerGame && at == shifted);
        QuestLogReader patchedLog;
        patchedLog.Update(reader(both), [] { return uintptr_t{0x100000}; }, true, "A", QuestLogReader::Clock::now());
        assert(patchedLog.Get().last.status == ReadStatus::NewerGame && !patchedLog.Get().any && !patchedLog.Has(11));
        assert(patchedLog.Get().offsets == shifted);
    }
    // Without a proof group (rows moved, or not the flag set) nothing is used.
    FakeMemory noMiller;
    noMiller.Chain(expected, {{0, tutorials}});
    assert(Proven(ReadFlags(reader(noMiller), 0x100000, expected, known), proof).status == ReadStatus::BadRecords);
    // A new character still in The Riverbank, before any tutorial or boss: Visited-G1_1 proves it.
    const uint32_t samuel = FlagRow("SamuelDyingWords");
    FakeMemory fresh;
    fresh.Chain(expected, {{static_cast<uint8_t>(samuel / 64), 1ull << (samuel % 64)}, {45, 1ull << 9}});  // 43 before 45
    assert(Proven(ReadFlags(reader(fresh), 0x100000, expected, known), proof).status == ReadStatus::Ok);

    // A patch grows QuestFlagOwner, QuestFlagSet and the records' object at once (two or more hops
    // move): the one-hop search misses, the tail search finds it.
    {
        ChainOffsets tail = expected;
        tail.flagOwner += 0x10;
        tail.flagSet += 0x40;
        tail.records += 0x18;
        FakeMemory grown;
        grown.Chain(tail, {{45, 1ull << 9}});
        ChainOffsets at;
        assert(FindFlags(reader(grown), 0x100000, expected, known, proof, at).status == ReadStatus::Ok && at == tail);
        // The same layout without a proof flag: refused, and the failure names where the list is.
        FakeMemory unproven;
        unproven.Chain(tail, {{3, 0xFF}});
        const FlagRead miss = FindFlags(reader(unproven), 0x100000, expected, known, proof, at);
        assert(miss.status != ReadStatus::Ok && miss.why.find("owner +0x70, set +0x1C8, records +0x268") != std::string::npos);
    }

    // A patch moved ServerData by 8: found, and reported as corrected.
    ChainOffsets moved = expected;
    moved.serverData += 8;
    FakeMemory drift;
    drift.Chain(moved, {{0, tutorials}, millerRec});
    assert(ReadFlags(reader(drift), 0x100000, expected, known).status != ReadStatus::Ok);
    assert(FindFlags(reader(drift), 0x100000, expected, known, proof, found).status == ReadStatus::Ok);
    assert(found == moved);

    // A look-alike vector at the expected offset without the proof flag is refused; the real
    // one 8 bytes on is taken.
    FakeMemory decoy;
    decoy.Chain(moved, {{0, tutorials}, millerRec});
    decoy.Chain(expected, {{3, 0xFF}}, 0x900000);
    decoy.Ptr(0x400000 + moved.serverData, 0x500000);  // Chain() above overwrote nothing here; keep the real one
    assert(FindFlags(reader(decoy), 0x100000, expected, known, proof, found).status == ReadStatus::Ok && found == moved);
    FakeMemory onlyDecoy;
    onlyDecoy.Chain(expected, {{3, 0xFF}});
    assert(FindFlags(reader(onlyDecoy), 0x100000, expected, known, proof, found).status != ReadStatus::Ok);

    // The root may be the GameState itself rather than the static that holds it.
    assert(FindFlags(reader(mem), 0x200000, expected, known, proof, found).status == ReadStatus::Ok);
    assert(found.rootDerefs == 0);

    // The reader: once a second while on, reset when off, per character, and lost flags are noticed.
    QuestLogReader log;
    auto t = QuestLogReader::Clock::now();
    auto root = [] { return uintptr_t{0x100000}; };
    log.Update(reader(mem), root, true, "A", t);
    assert(log.Get().any && log.Has(46) && !log.Get().corrected);
    FakeMemory fewer;
    fewer.Chain(expected, {{0, (1ull << 11) | (1ull << 22)}, millerRec});
    log.Update(reader(fewer), root, true, "A", t + std::chrono::milliseconds(500));
    assert(log.Has(46));  // not a second yet
    log.Update(reader(fewer), root, true, "A", t + std::chrono::seconds(2));
    assert(log.Get().cleared == 2 && !log.Has(46));  // lost rows 46 and 0x1B*64+3
    log.Update(reader(fewer), root, true, "B", t + std::chrono::seconds(4));
    assert(log.Get().cleared == 0 && log.Get().character == "B");
    log.Update(reader(mem), root, false, "B", t + std::chrono::seconds(6));
    assert(!log.Get().any && log.Get().last.status == ReadStatus::Off);
    QuestLogReader none;
    none.Update(reader(mem), [] { return uintptr_t{0}; }, true, "A", t);
    assert(!none.Get().any && none.Get().last.status == ReadStatus::NoRoot);

    // The debug scan for the hidden quest list: a vector of known values in ServerData is found and
    // ranked first; one of unknown values is not taken for it.
    {
        FakeMemory scan = mem;
        const uintptr_t sd = 0x500000;
        const uint32_t list[] = {7, 182, 4026, 88};
        const uintptr_t body = 0xA00000, decoy = 0xA10000;
        std::memcpy(scan.At(body, sizeof(list)), list, sizeof(list));
        const uint32_t noise[] = {1, 2, 3, 99999};
        std::memcpy(scan.At(decoy, sizeof(noise)), noise, sizeof(noise));
        scan.Ptr(sd + 0x1230, body);
        scan.Ptr(sd + 0x1238, body + sizeof(list));
        scan.Ptr(sd + 0x2000, decoy);
        scan.Ptr(sd + 0x2008, decoy + sizeof(noise));
        const FlagRead chain = ReadFlags(reader(scan), 0x100000, expected, known);
        const auto found = ScanForStateLists(reader(scan), chain);
        assert(!found.empty() && std::string_view(found[0].where) == "ServerData" && found[0].offset == 0x1230);
        assert(found[0].elementSize == 4 && found[0].known == 4 && found[0].has4026);
        for (const auto& c : found) assert(c.offset != 0x2000);
        assert(ScanForStateLists(reader(scan), FlagRead{}).empty());  // no chain, no scan
    }

    // Before/after snapshots: a list that grows, a byte that flips, a byte that ticks by itself.
    {
        FakeMemory m = mem;
        const uintptr_t sd = 0x500000, body = 0xB00000;
        uint32_t wps[4] = {11, 12, 13, 0};
        std::memcpy(m.At(body, sizeof(wps)), wps, sizeof(wps));
        m.Ptr(sd + 0x3000, body);
        m.Ptr(sd + 0x3008, body + 12);  // three unlocked
        const FlagRead chain = ReadFlags(reader(m), 0x100000, expected, known);
        const MemSnapshot before = TakeSnapshot(reader(m), chain);
        *m.At(sd + 0x4000, 1) = 0x55;  // a timer
        const MemSnapshot idle = TakeSnapshot(reader(m), chain);
        *m.At(sd + 0x4000, 1) = 0x56;
        wps[3] = 21;
        std::memcpy(m.At(body, sizeof(wps)), wps, sizeof(wps));
        m.Ptr(sd + 0x3008, body + 16);  // a fourth waypoint
        *m.At(sd + 0x5004, 1) = 1;      // and a flag byte
        const MemSnapshot after = TakeSnapshot(reader(m), chain);
        const auto lines = DiffSnapshots(before, idle, after);
        bool sawList = false, sawByte = false;
        for (const auto& l : lines) {
            sawList |= l.find("list ServerData+0x3000 (4-byte): 3 -> 4 items, added 21, removed -") != std::string::npos;
            sawByte |= l.find("ServerData+0x5004 (1 bytes): 00 -> 01") != std::string::npos;
            assert(l.find("0x4000") == std::string::npos);  // changed by itself
        }
        assert(sawList && sawByte);
        assert(TakeSnapshot(reader(m), FlagRead{}).Empty());
    }

    // Quest progress (immo-poe Part 3) on a made-up quest: Order counts down, the current step
    // is the LAST that holds, ties keep table order, missing flags must be unset.
    using RadarQuestData::State;
    const RadarQuestData::Quest q[] = {{"Q", "Quest", 1}};
    const uint16_t refs[] = {0, 1, 2, /*order 2*/ 0, /*order 1a*/ 0, 1, /*order 1b*/ 0, 3, /*order 3*/ 0, 9};
    const State st[] = {{0, 0, 0, 3, 0, 0, "done", ""},      // order 0: A B C
                        {0, 2, 3, 1, 0, 0, "two", ""},       // order 2: A
                        {0, 1, 4, 2, 0, 0, "one-a", ""},     // order 1: A B
                        {0, 1, 6, 2, 0, 0, "one-b", ""},     // order 1: A D (a branch)
                        {0, 3, 8, 1, 9, 1, "three", ""}};    // order 3: A, but not flag 9
    auto at = [&](std::vector<uint32_t> rows) { return QuestProgress(q, 1, st, 5, refs, rows)[0]; };
    assert(at({}).current == -1 && !at({}).complete);
    assert(at({0}).current == 1);                       // order 3 and order 2 hold: 2 is further
    assert(at({0, 9}).current == 1 && at({0, 9}).holding == 1);  // order 3 needs 9 unset
    assert(at({0, 1}).current == 2);                    // order 1a
    assert(at({0, 1, 3}).current == 3);                 // both order-1 branches hold: the later one in table order
    assert(at({0, 1, 2}).current == 0 && at({0, 1, 2}).complete);
    // And on the game's own tables: The Bloated Miller.
    auto miller = [&](std::vector<uint32_t> rows) {
        const auto all = QuestProgress(rows);
        for (const auto& s : all)
            if (std::string_view(RadarQuestData::kQuests[s.quest].id) == "TheMiller") return s;
        return QuestStep{};
    };
    assert(miller({}).current == -1);
    assert(std::string_view(RadarQuestData::kStates[miller({2933}).current].message) == "Slay the Bloated Miller");
    assert(std::string_view(RadarQuestData::kStates[miller({2933, 2934, 2890}).current].message) == "Talk to the Blacksmith");
    assert(miller({2933, 2934, 2935, 2936}).complete);
    // A step with no present flags decides nothing: an Act 1 character's flags start no
    // endgame quest, and Finding the Forge is not complete for everyone.
    const State flagless[] = {{0, 0, 0, 0, 0, 0, "done", ""}, {0, 1, 3, 1, 0, 0, "two", ""}};
    assert(QuestProgress(q, 1, flagless, 2, refs, {}).at(0).current == -1);
    assert(QuestProgress(q, 1, flagless, 2, refs, {0}).at(0).current == 1);
    std::vector<uint32_t> act1;  // the in-game report: tutorials, Act 1 up to the Mad Wolf
    for (const char* id : {"CompletedSkillGemTutorial", "CompletedLifeFlaskTutorial", "HoodedOneEndOfActGossipSeen"})
        act1.push_back(FlagRow(id));
    for (const auto& s : QuestProgress(act1)) {
        const std::string_view id = RadarQuestData::kQuests[s.quest].id;
        if (id == "EndgameLeagueBreach" || id == "RenlysTools") assert(s.current == -1);
        if (id == "TheIronCount") {  // matches the game's tracker in the report's screenshot
            assert(std::string_view(RadarQuestData::kStates[s.current].message) == "Travel East");
            assert(!s.uncertain);
        }
    }
    // Finding the Forge completes on a step with only unreadable conditions, and its tools flag
    // clears when they are handed in: past "Find Renly's tools" it is marked uncertain.
    std::vector<uint32_t> forge = act1;
    for (const char* id : {"TreeOfSoulsMentorReleased", "RenlyToolsIntroductionSeen", "Visited-G1_13_2"})
        forge.push_back(FlagRow(id));
    for (const auto& s : QuestProgress(forge))
        if (std::string_view(RadarQuestData::kQuests[s.quest].id) == "RenlysTools") {
            assert(std::string_view(RadarQuestData::kStates[s.current].message) == "Find Renly's tools");
            assert(s.uncertain && !s.complete);
        }
}

// Quest items to hand in and rewards to take in town, and rewards left behind (data/CampaignErrands.h).
static void TestCampaignErrands() {
    using namespace RadarCampaign;
    const auto at = [](std::initializer_list<const char*> ids) {
        std::vector<uint32_t> rows;
        for (const char* id : ids) {
            rows.push_back(RadarQuest::FlagRow(id));
            assert(rows.back() < static_cast<uint32_t>(RadarQuestData::kFlagCount));
        }
        return Errands(RadarQuest::QuestProgress(rows));
    };
    const auto one = [&](std::initializer_list<const char*> ids, std::string_view town, std::string_view npc, std::string_view what) {
        const auto e = at(ids);
        assert(e.size() == 1 && e[0].town == town && std::string_view(RadarQuestData::kStates[e[0].state].message) == what);
        assert(npc.empty() ? !e[0].npc : e[0].npc && npc == e[0].npc->name);
    };
    assert(at({}).empty());
    one({"UnaLuteQuestHaveLute"}, "G1_town", "Una", "Return the Lute to Una");
    one({"SuicideNoteHeld"}, "G2_town", "Shambrin", "Return to the Caravan");  // names no one: the quest's own
    one({"BogWitchBroomHeld"}, "G3_town", "Servi", "Talk to Servi");
    one({"TreasureVaultHamerHeld"}, "G3_town", "Oswald", "Bring The Hammer of Kamasa to Oswald in Ziggurat Encampment");
    one({"Act4MapFragment2Held"}, "G4_town", "Dannig", "Take the Treasure Map to Dannig");
    one({"Act4DeliriumEncounterComplete"}, "G4_town", "Tujen", "Speak to Tujen");  // main by type, a side reward
    one({"CyclopsBossDropHeld"}, "G5_town", "Cedrus", "Speak to Cedrus");
    one({"UnaSkillBookHeld"}, "", "", "Use the Book of Specialisation");  // carried: anywhere
    one({"Act4KaomTotemHeld"}, "", "", "Use Kaom's Lesson");
    assert(at({"FlameRubyHeld"}).empty());  // the main story's: the guide has it
    assert(at({"SanctumIntroZarkaAncientTrialSeen"}).empty());  // "Use the Desert Map to travel to...": out of town
    assert(at({"UnaLuteQuestHaveLute", "UnaSkillBookUsed"}).empty());  // done

    // Every errand in a town leads to someone, apart from benches, caches and "take it" from the last one seen.
    for (const auto& s : RadarQuestData::kStates) {
        RadarQuest::QuestStep q;
        q.quest = s.quest;
        q.current = static_cast<int>(&s - RadarQuestData::kStates);
        for (const auto& e : Errands({q}))
            if (!e.town.empty() && !e.npc) {
                const std::string_view what = s.message;
                assert(what == "Use the Reforging Bench" || what == "Use the Verisium Anvil" || what == "Take the Verisium"
                       || what == "Take a Rare Weapon from the Weapon Cache");
            }
    }
    assert(!NpcNamed("Unable") && std::string_view(NpcNamed("Speak to Una")->name) == "Una");

    const auto idx = [](std::string_view id) {
        for (size_t i = 0; i < std::size(kSteps); ++i)
            if (id == kSteps[i].id) return i;
        assert(false);
        return size_t{0};
    };
    // The last stop in Clearfell Encampment is after Count Geonor, not the earlier ones.
    const size_t leave1 = idx("act1.clearfell-town.collect-end-rewards");
    assert(LastTownVisit(leave1) && !LastTownVisit(idx("act1.clearfell-town.speak-una-for-quest")));
    assert(!LastTownVisit(idx("act1.ogham-manor.defeat-geonor")));
    assert(LastTownVisit(idx("act2.the-ardura-caravan.talk-hooded-one")));

    const size_t crowbell = idx("act1.hunting-grounds.defeat-crowbell"), king = idx("act1.freythorn.defeat-king-in-mists");
    Progress p;
    p.reached = static_cast<int>(leave1);
    std::set<int> taken;
    for (const auto& s : kSteps)
        if (s.rewardFlag >= 0) taken.insert(s.rewardFlag);
    taken.erase(kSteps[king].rewardFlag);
    const std::function<bool(int)> flagged = [&](int row) { return taken.count(row) > 0; };
    const auto behind = [&](size_t step, unsigned chapters = kAllChapters) { return LeftBehind(p, static_cast<int>(step), chapters, flagged); };
    assert(behind(leave1) == std::vector<size_t>{king});
    assert(behind(idx("act1.clearfell-town.speak-una-for-quest")).empty());  // still ahead, or time to go back
    const size_t act2 = idx("act2.the-ardura-caravan.talk-to-zarka-sekhema-asala");
    assert(behind(act2) == std::vector<size_t>{king});   // an act later still says so
    assert(behind(act2, kAllChapters & ~1u).empty());    // not with Act 1 switched off
    taken.erase(kSteps[crowbell].rewardFlag);
    assert(behind(act2).size() == 2);
    taken.insert({kSteps[king].rewardFlag, kSteps[crowbell].rewardFlag});
    assert(behind(act2).empty());
    taken.clear();  // the trials are left for later on purpose, the Interludes are gone
    for (const size_t i : LeftBehind(p, -1, kAllChapters, flagged)) {
        RewardTotals t;
        assert(AddPermanent(kSteps[i].rewards, t) && t.AscendancyCount() == 0 && kSteps[i].chapter != kInterludes);
    }
}

// Panels found by name or by a checked place that may have moved (data/UiPanels.h).
static void TestUiPanels(const fs::path& pluginDir) {
    using namespace RadarData;
    assert((ParseUiPath("root/1/24/0") == std::vector<int>{1, 24, 0}));
    assert(ParseUiPath("root/1/x").empty());

    // A fake tree: root (1) -> container (2) -> 30 panels (100 + i); the passive tree is element
    // type 0x5921 with 8 children, everything else type 1 with 3.
    struct Tree {
        int passiveAt = 24;
        std::vector<uintptr_t> Kids(uintptr_t a) const {
            if (a == 1) return {50, 2};
            if (a == 2) {
                std::vector<uintptr_t> k;
                for (uintptr_t i = 0; i < 30; ++i) k.push_back(100 + i);
                return k;
            }
            return {};
        }
        UiNodeInfo Info(uintptr_t a) const {
            UiNodeInfo n;
            n.valid = a >= 100;
            n.elementType = a == 100u + passiveAt ? 0x5921 : 1;
            n.childCount = a == 100u + passiveAt ? 8 : 3;
            return n;
        }
    } tree;
    const UiChildren kids = [&](uintptr_t a) { return tree.Kids(a); };
    const UiInfo info = [&](uintptr_t a) { return tree.Info(a); };
    const UiPanelSignature passive{0x5921, 8};
    const auto path = ParseUiPath("root/1/24");
    auto hit = DriftSearch(1, path, passive, 1, 4, kids, info);
    assert(hit.node == 124 && hit.shift == 0);
    tree.passiveAt = 25;  // a patch added a sibling before it
    hit = DriftSearch(1, path, passive, 1, 4, kids, info);
    assert(hit.node == 125 && hit.shift == 1);
    tree.passiveAt = 22;  // ... or took two away
    hit = DriftSearch(1, path, passive, 1, 4, kids, info);
    assert(hit.node == 122 && hit.shift == -2);
    tree.passiveAt = 29;  // too far: not guessed
    assert(DriftSearch(1, path, passive, 1, 4, kids, info).node == 0);
    // no signature (the atlas rule): only the place itself, whatever is there
    hit = DriftSearch(1, path, UiPanelSignature{}, 1, 4, kids, info);
    assert(hit.node == 124 && hit.shift == 0);
    assert(DriftSearch(1, ParseUiPath("root/1/99"), passive, 1, 4, kids, info).node == 0);

    // learned names: never an always-on layer; kept across restarts
    LearnedPanels learned;
    assert(!learned.Learn("Passive", "") && !learned.Learn("Passive", "HUD") && !learned.Learn("Passive", "WorldScreen"));
    assert(learned.Learn("Passive", "passive_skill_tree") && !learned.Learn("Passive", "passive_skill_tree"));
    assert(learned.Save(pluginDir));
    LearnedPanels back;
    back.Load(pluginDir);
    assert(back.NameFor("Passive") == "passive_skill_tree" && back.NameFor("Atlas").empty());
    WriteRaw(LearnedPanels::PathFor(pluginDir), R"({"Learned": {"Atlas": "HUD", "Store": 5}})");
    back.Load(pluginDir);
    assert(back.byRule.empty());

    assert((SplitPanelNames(" a, b ,,c") == std::vector<std::string>{"a", "b", "c"}));
    assert(SplitPanelNames("").empty());
}

// Presets: save the set-up, change it, load it back exactly; the set-up from before is kept.
static void TestPresets(const fs::path& pluginDir) {
    using namespace RadarData;
    namespace P = RadarData::Presets;
    const auto cfgDir = pluginDir / "config";
    WriteRaw(cfgDir / "settings.json", R"({"PathToExits": true, "MaxEntitiesDrawn": 300})");
    WriteRaw(cfgDir / "targets" / "ignore.json", R"({"Ignore": [{"Name": "Barrels", "Path": "Metadata/Chests/Barrels*"}]})");
    std::string note;
    assert(P::Save(pluginDir, "Mapping", "test", note) && fs::exists(P::PathFor(pluginDir, "Mapping")));
    assert(!P::Save(pluginDir, "  ", "test", note));  // no name

    // change the set-up: other settings, no ignore list, an overrides file the preset did not have
    WriteRaw(cfgDir / "settings.json", R"({"PathToExits": false})");
    fs::remove(cfgDir / "targets" / "ignore.json");
    WriteRaw(cfgDir / "targets" / "overrides.json", R"({"Overrides": []})");
    assert(P::Load(pluginDir, "Mapping", "test", note));
    RadarConfig cfg;
    cfg.Load(pluginDir);
    assert(cfg.PathToExits && cfg.MaxEntitiesDrawn == 300);
    assert(fs::exists(cfgDir / "targets" / "ignore.json"));
    assert(!fs::exists(cfgDir / "targets" / "overrides.json"));  // the saved set-up had none

    // what was there before the load is the backup, and loading it undoes the load
    const auto names = P::List(pluginDir);
    assert((names == std::vector<std::string>{"Mapping", P::kBackupName}));
    assert(P::Load(pluginDir, P::kBackupName, "test", note));
    RadarConfig undone;
    undone.Load(pluginDir);
    assert(!undone.PathToExits && fs::exists(cfgDir / "targets" / "overrides.json"));
    assert(P::List(pluginDir).size() == 2);  // loading the backup does not back up over itself

    // not a preset, a missing one, and names that try to leave the folder
    WriteRaw(P::Dir(pluginDir) / "junk.json", R"({"Hello": 1})");
    assert(!P::Load(pluginDir, "junk", "test", note) && !P::Load(pluginDir, "nothing", "test", note));
    assert(P::SafeName("../../evil/..name") == "evilname" && P::PathFor(pluginDir, "../x").parent_path() == P::Dir(pluginDir));
    assert(P::Remove(pluginDir, "junk") && !fs::exists(P::Dir(pluginDir) / "junk.json"));
}

// A save held back until the edits stop: sixty changes in a second are one save, a held slider none.
static void TestDebounce() {
    using namespace std::chrono_literals;
    RadarData::Debounce d;
    const auto t0 = RadarData::Debounce::Clock::time_point{} + 100s;
    assert(!d.Due(t0, false));
    int saves = 0;
    for (int f = 0; f < 60; ++f) {  // dragging a slider for a second at 60 fps
        const auto now = t0 + f * 16ms;
        d.Changed(now);
        if (d.Due(now, false)) ++saves;
    }
    assert(saves == 0);
    const auto last = t0 + 59 * 16ms;
    assert(!d.Due(last + 999ms, false) && d.Due(last + 1s, false));
    assert(!d.Due(last + 5s, true));  // still holding the slider
    d.Done();
    assert(!d.Due(last + 10s, false));
}

// Where an exit leads: the area code behind one of its component's slots, whichever slot it is.
static void TestLogRotation(const fs::path& dir) {
    const fs::path log = dir / "rotate_test.log";
    const fs::path old = dir / "rotate_test.log.old";
    fs::remove(log);
    fs::remove(old);
    assert(!RadarData::RotateLogIfLarge(log, 10));
    { std::ofstream(log) << "short"; }
    assert(!RadarData::RotateLogIfLarge(log, 10) && fs::exists(log) && !fs::exists(old));
    { std::ofstream(old) << "previous"; }
    { std::ofstream(log) << "more than ten bytes"; }
    assert(RadarData::RotateLogIfLarge(log, 10));
    assert(!fs::exists(log) && fs::file_size(old) == 19);
    fs::remove(old);
}

// The version is written out in three places (the host's publish tool reads Radar.cpp as text);
// they must agree.
static void TestVersionAgrees() {
    const fs::path root = fs::path(__FILE__).parent_path().parent_path();
    const auto read = [](const fs::path& p) {
        std::ifstream in(p, std::ios::binary);
        assert(in && "run the self-test from the repository root");
        std::string text(std::istreambuf_iterator<char>(in), {});
        text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());  // Windows checkouts use CRLF
        return text;
    };
    const std::string version = AltRadar::kVersion;
    assert(std::string(AltRadar::kVersionLabel) == "AltRadar v" + version);
    assert(read(root / "Radar.cpp").find("    \"" + version + "\",\n    \"torx10\"") != std::string::npos);
    assert(read(root / "README.md").find("Current version: **AltRadar v" + version + "**") != std::string::npos);
}

// Shift clicks the Identify Items option once per press, only when ready, near an NPC and found.
static void TestIdentifyShortcut() {
    namespace Id = RadarData::IdentifyShortcut;
    using namespace std::chrono_literals;
    Id::Trigger t;
    auto now = std::chrono::steady_clock::time_point{} + 10s;
    int searches = 0;
    std::optional<Id::Rect> option = Id::Rect{100, 200, 80, 20};
    const auto find = [&] { ++searches; return option; };
    const auto near = [] { return true; };
    const auto far = [] { return false; };
    assert(!t.Update(false, true, now, near, find) && searches == 0);           // no Shift: nothing
    assert(!t.Update(true, false, now, near, find) && searches == 0);           // not ready
    assert(!t.Update(true, true, now, far, find) && searches == 0);             // no NPC close
    assert(!t.Update(true, true, now + 50ms, near, find) && searches == 0);     // a search just ran
    now += 1s;
    const auto at = t.Update(true, true, now, near, find);
    assert(at && at->x == 140.f && at->y == 210.f && searches == 1);
    now += 1s;
    assert(!t.Update(true, true, now, near, find) && searches == 1);            // held: clicked once
    assert(!t.Update(false, true, now, near, find));                            // let go: armed again
    option.reset();
    now += 1s;
    assert(!t.Update(true, true, now, near, find) && searches == 2);            // no option: keeps looking
    option = Id::Rect{0, 0, 0, 20};
    now += 1s;
    assert(!t.Update(true, true, now, near, find) && searches == 3);            // an empty rect is no option
    option = Id::Rect{10, 10, 20, 20};
    now += 1s;
    assert(t.Update(true, true, now, near, find) && searches == 4);             // opened while Shift was held
    assert(!Id::InputSource().click);                                           // nothing to click with here
}

static void TestHotkeys(const fs::path& dir) {
    using namespace RadarData::Hotkeys;
    const std::string ini =
        "[UI]\r\nshow_clock=true\r\n[ACTION_KEYS]\r\nmove_up=0\r\nuse_flask_in_slot1=49\r\nuse_bound_skill4=81\r\n"
        "use_bound_skill9=81 2\r\nchat=13\r\ntake_screenshot=119\r\nperformance_overlay=112\r\nopen_atlas_passives_screen=85 2\r\n"
        "[WASD_ACTION_KEYS]\r\nmove_up=87\r\nuse_dodge_roll=32 1\r\n[NOTIFICATIONS]\r\nx=5\r\n";
    const auto game = ParseGameBindings(ini);
    assert(game.size() == 9);  // unbound and other sections left out
    assert(game[2].action == "use_bound_skill9" && game[2].chord == (Chord{81, kCtrl}) && !game[2].wasd);
    assert(game[7].action == "move_up" && game[7].wasd && game[8].chord == (Chord{32, kShift}));
    assert(GameActionLabel("use_bound_skill9") == "Skill 9" && GameActionLabel("use_flask_in_slot1") == "Flask 1");
    assert(GameActionLabel("open_atlas_passives_screen") == "Open atlas passives screen");

    // A key the game uses is refused whatever the modifiers; WASD keys count too.
    assert(Conflicts({81, kCtrl | kShift}, game).size() == 2 && Conflicts({87, kAlt}, game).size() == 1);
    assert(Conflicts({0x71, 0}, game).empty());
    const std::vector<int> freeKeys = FreeFunctionKeys(game);  // F1 and F8 are the game's
    assert(freeKeys.size() == 10 && freeKeys.front() == 0x71 && std::find(freeKeys.begin(), freeKeys.end(), 0x77) == freeKeys.end());

    const auto name = [](int vk) { return "K" + std::to_string(vk); };
    Chords chords{};
    chords[kToggleRadar] = {0x71, kCtrl};
    chords[kTogglePaths] = {81, kCtrl | kAlt};
    chords[kCampaignDone] = {0x71, kCtrl};
    chords[kCampaignBack] = {0x02, 0};
    assert(Blocked(chords, kToggleRadar, game, name).empty());
    assert(Blocked(chords, kTogglePaths, game, name).find("Skill 4, Skill 9") != std::string::npos);
    assert(Blocked(chords, kCampaignDone, game, name).find("same keys") != std::string::npos);
    assert(Blocked(chords, kCampaignBack, game, name).find("Not usable") != std::string::npos);

    // Fires once per press, and only for the exact modifiers.
    std::set<int> held;
    const std::function<bool(int)> down = [&](int vk) { return held.count(vk) > 0; };
    Trigger t;
    const Chord ctrlF2{0x71, kCtrl};
    assert(!t.Pressed(ctrlF2, down));
    held = {0x71};
    assert(!t.Pressed(ctrlF2, down));  // F2 without Ctrl
    held = {0x11, 0x71};
    assert(t.Pressed(ctrlF2, down) && !t.Pressed(ctrlF2, down));  // held: once
    held = {};
    assert(!t.Pressed(ctrlF2, down));
    held = {0x11, 0x10, 0x71};
    assert(!t.Pressed(ctrlF2, down));  // Ctrl+Shift+F2 is another chord
    held = {};
    assert(!t.Pressed(ctrlF2, down));
    held = {0x11, 0x71};
    assert(t.Pressed(ctrlF2, down));

    ChatGuard chat;
    held = {13};
    chat.Update(13, down);
    assert(chat.open);
    chat.Update(13, down);  // still held: no change
    held = {};
    chat.Update(13, down);
    held = {0x1B};
    chat.Update(13, down);
    assert(!chat.open);

    RadarConfig cfg;
    assert(!cfg.HotkeyChords[kToggleRadar].Bound());  // nothing bound out of the box
    cfg.HotkeyChords[kTogglePaths] = {0x72, kCtrl | kShift};
    cfg.Save(dir);
    RadarConfig back;
    back.Load(dir);
    assert(back.HotkeyChords[kTogglePaths] == (Chord{0x72, kCtrl | kShift}) && !back.HotkeyChords[kToggleRadar].Bound());
    WriteRaw(dir / "config" / "settings.json", R"({"Hotkeys": {"ToggleRadar": [1, 0], "TogglePaths": [113, 15], "CampaignDone": "x"}})");
    RadarConfig odd;
    odd.Load(dir);
    assert(!odd.HotkeyChords[kToggleRadar].Bound());                             // left mouse refused
    assert(odd.HotkeyChords[kTogglePaths] == (Chord{113, 7}) && !odd.HotkeyChords[kCampaignDone].Bound());
}

static void TestValuableDrops(const fs::path& dir) {
    using namespace RadarData::Drops;
    Item divine{true, true, true, false, 400.f, 1.f, "Divine Orb"};
    Item exalts{true, true, true, false, 30.f, 0.075f, "Exalted Orb"};  // a stack of 30
    Item cheapUnique{true, true, true, true, 2.f, 0.005f, "Some Unique"};
    Item unpricedUnique{true, true, false, true, 0.f, 0.f, "New Unique"};
    Item junk{true, true, false, false, 0.f, 0.f, "Iron Ring"};

    assert(TierOf(divine, 1.f, kDivine, false) == Tier::Valuable);
    assert(TierOf(divine, 0.1f, kDivine, false) == Tier::Top);  // ten times the amount
    assert(TierOf(divine, 0.2f, kDivine, false) == Tier::Valuable);  // five times is not enough
    assert(TierOf(exalts, 1.f, kDivine, false) == Tier::None);
    assert(TierOf(exalts, 20.f, kExalted, false) == Tier::Valuable && TierOf(exalts, 3.f, kExalted, false) == Tier::Top);
    assert(TierOf(cheapUnique, 1.f, kDivine, true) == Tier::Unique && TierOf(cheapUnique, 1.f, kDivine, false) == Tier::None);
    assert(TierOf(unpricedUnique, 1.f, kDivine, true) == Tier::Unique);
    assert(TierOf(junk, 0.f, kExalted, true) == Tier::None);  // unpriced: never "worth at least 0"
    Item unread;
    assert(TierOf(unread, 0.f, kExalted, true) == Tier::None);

    assert(ValueText(1.f, kDivine) == "1.0 div" && ValueText(30.f, kExalted) == "30 ex" && ValueText(2.5f, kExalted) == "2.5 ex");
    assert(Label(divine, kDivine) == "Divine Orb  1.0 div" && Label(unpricedUnique, kDivine) == "New Unique");

    RadarConfig cfg;
    assert(cfg.ValuableDrops && cfg.DropUnit == kDivine && cfg.DropMinValue == 1.f && !cfg.DropPath);
    cfg.DropMinValue = 25.f;
    cfg.DropUnit = kExalted;
    cfg.DropAllUniques = false;
    cfg.Save(dir);
    RadarConfig back;
    back.Load(dir);
    assert(back.DropMinValue == 25.f && back.DropUnit == kExalted && !back.DropAllUniques);
    WriteRaw(dir / "config" / "settings.json", R"({"DropMinValue": -4, "DropUnit": 9})");
    RadarConfig odd;
    odd.Load(dir);
    assert(odd.DropMinValue == 0.f && odd.DropUnit == kDivine);
}

static void TestOffsetFinder(const fs::path& dir) {
    using namespace RadarData::Offsets;
    std::map<uintptr_t, std::vector<uint8_t>> mem;
    const auto put = [&](uintptr_t base, uint32_t off, const void* v, size_t n) {
        auto& m = mem[base];
        if (m.size() < 0x1000) m.resize(0x1000);
        std::memcpy(&m[off], v, n);
    };
    const RadarQuest::ReadFn read = [&](uintptr_t addr, void* out, size_t n) {
        for (const auto& [base, bytes] : mem)
            if (addr >= base && addr + n <= base + bytes.size()) { std::memcpy(out, &bytes[addr - base], n); return true; }
        return false;
    };
    // Ids are unique, and each object's targets sit together (the table heads each group once).
    std::set<std::string> seen, anchorsDone;
    for (size_t i = 0; i < std::size(kTargets); ++i) {
        assert(seen.insert(kTargets[i].id).second);
        if (i > 0 && std::strcmp(kTargets[i].anchor, kTargets[i - 1].anchor) != 0)
            assert(anchorsDone.insert(kTargets[i - 1].anchor).second && !anchorsDone.count(kTargets[i].anchor));
    }
    const Target& level = *FindTarget("player.level");
    assert(std::string(level.id) == "player.level" && level.gameHelper2 == 0x20C && level.imkk000 == 0x20C);

    // Before 1.0 the level was at 0x204. Scan 1: level 5 there, and two decoy bytes that also hold 5.
    const uintptr_t player = 0x10000;
    uint8_t five = 5, six = 6;
    put(player, 0x204, &five, 1);
    put(player, 0x050, &five, 1);
    put(player, 0x300, &five, 1);
    Learned l;
    Learn(l, Matches(read, level, {{player, 5}}));
    assert(l.candidates.size() == 3 && Describe(l) == "3 candidates");
    assert(Quorum(l, level.gameHelper2, level.imkk000) == std::make_pair(2, 2));  // ours not settled yet
    // Scan 2, after a level up (the decoys still hold 5): only 0x204 is left.
    put(player, 0x204, &six, 1);
    Learn(l, Matches(read, level, {{player, 6}}));
    assert(l.candidates == std::vector<uint32_t>{0x204} && l.scans == 2 && Describe(l) == "0x204");
    assert(Quorum(l, level.gameHelper2, level.imkk000) == std::make_pair(2, 3));  // the sources are on 1.0
    assert(Quorum(l, 0x204, level.imkk000) == std::make_pair(2, 3));
    assert(Quorum(l, 0x208, 0x20C) == std::make_pair(1, 3));

    // Entity ids: every entity must hold its own id at the offset, so one scan settles it.
    const Target& id = *FindTarget("entity.id");
    for (uint32_t k = 0; k < 3; ++k) {
        const uint32_t idv = 100 + k, decoy = 101;
        put(0x20000 + k * 0x1000, 0x88, &idv, 4);
        put(0x20000 + k * 0x1000, 0x40, &decoy, 4);  // the same number in every entity: only fits one
    }
    Learned ids;
    Learn(ids, Matches(read, id, {{0x20000, 100}, {0x21000, 101}, {0x22000, 102}}));
    assert(ids.candidates == std::vector<uint32_t>{0x88});
    // An entity gone before the read is left out; the others still settle it.
    assert(Matches(read, id, {{0x20000, 100}, {0x990000, 5}, {0x22000, 102}}) == std::vector<uint32_t>{0x88});
    // A zero says nothing (it would match every empty field): no sample, no candidates.
    assert(Matches(read, *FindTarget("mana.current"), {{player, 0}}).empty());
    // For a yes/no a zero counts, once a sample that is not zero has narrowed the offsets: two open
    // chests and a closed one settle it where open chests alone would leave a decoy.
    const Target& opened = *FindTarget("chest.opened");
    uint8_t yes = 1, no = 0;
    for (uint32_t k = 0; k < 3; ++k) {
        put(0x50000 + k * 0x1000, 0x10, &yes, 1);  // a decoy set in every chest
        put(0x50000 + k * 0x1000, 0x168, k < 2 ? &yes : &no, 1);
    }
    assert(Matches(read, opened, {{0x52000, 0}, {0x50000, 1}, {0x51000, 1}}) == std::vector<uint32_t>{0x168});
    assert(Matches(read, opened, {{0x52000, 0}}).empty());  // zeros alone say nothing
    // A 16-bit state, and a float that must match closely (a regeneration rate).
    const int16_t state = -3;
    put(0x60000, 0x120, &state, 2);
    assert(Matches(read, *FindTarget("transitionable.state"), {{0x60000, -3}}) == std::vector<uint32_t>{0x120});
    const float regen = 12.5f, near = 12.9f;
    put(0x70000, 0x1D8, &regen, 4);
    put(0x70000, 0x100, &near, 4);
    assert(Matches(read, *FindTarget("life.regen"), {{0x70000, 12.5}}) == std::vector<uint32_t>{0x1D8});

    // A patch moves the value: no old candidate matches, so it starts again from this scan.
    uint8_t seven = 7;
    put(player, 0x204, &five, 1);
    put(player, 0x20C, &seven, 1);
    Learn(l, Matches(read, level, {{player, 7}}));
    assert(l.restarted && l.candidates == std::vector<uint32_t>{0x20C} && l.scans == 1);
    // An unreadable object leaves what was learned alone.
    Learn(l, Matches(read, level, {{0x900000, 7}}));
    assert(l.candidates == std::vector<uint32_t>{0x20C});

    // Floats match within a unit (positions); pointers exactly.
    float x = 1234.5f;
    put(0x30000, 0x138, &x, 4);
    assert(Matches(read, *FindTarget("render.x"), {{0x30000, 1234.9}}) == std::vector<uint32_t>{0x138});
    const uint64_t self = 0x20000;
    put(0x40000, 0x5D0, &self, 8);
    assert(Matches(read, *FindTarget("area.player"), {{0x40000, static_cast<double>(self)}}) == std::vector<uint32_t>{0x5D0});

    // Text, however the game keeps it. A std::wstring short enough to sit inline (capacity 7)...
    const Target& name = *FindTarget("player.name");
    const auto putWide = [&](uintptr_t base, uint32_t off, std::u16string_view t) {
        for (size_t i = 0; i < t.size(); ++i) put(base, off + static_cast<uint32_t>(2 * i), &t[i], 2);
    };
    const auto putStd = [&](uintptr_t base, uint32_t off, uint64_t size, uint64_t cap) {
        put(base, off + 0x10, &size, 8);
        put(base, off + 0x18, &cap, 8);
    };
    putWide(0x80000, 0x1B0, u"Mia");
    putStd(0x80000, 0x1B0, 3, 7);
    putWide(0x80000, 0x300, u"Mia");  // the same characters, but not a string object: no size there
    assert(Matches(read, name, {{0x80000, 0, u"Mia"}}) == std::vector<uint32_t>{0x1B0});
    // ...one on the heap...
    const uint64_t heap = 0x81000;
    putWide(heap, 0, u"Wanderer");
    put(0x82000, 0x1B0, &heap, 8);
    putStd(0x82000, 0x1B0, 8, 15);
    assert(Matches(read, name, {{0x82000, 0, u"Wanderer"}}) == std::vector<uint32_t>{0x1B0});
    // ...a narrow std::string for ASCII, and a pointer to a null-terminated string.
    put(0x83000, 0x1B0, "Mia", 3);
    putStd(0x83000, 0x1B0, 3, 15);
    assert(Matches(read, name, {{0x83000, 0, u"Mia"}}) == std::vector<uint32_t>{0x1B0});
    put(0x84000, 0x1B0, &heap, 8);
    const char16_t nul = 0;
    put(heap, 16, &nul, 2);
    assert(Matches(read, name, {{0x84000, 0, u"Wanderer"}}) == std::vector<uint32_t>{0x1B0});
    assert(Matches(read, name, {{0x84000, 0, u"Wander"}}).empty());  // a prefix is not the text
    assert(RadarData::Offsets::Utf16("Ké") == u"K\u00E9");

    // Behind a pointer: the stack maximum sits in shared stack data the component points at.
    // Two stacks with different data settle which pointer and which offset.
    const Target& max = *FindTarget("stack.max");
    for (uint32_t k = 0; k < 2; ++k) {
        const uint64_t data = 0x90000 + k * 0x1000, other = 0x92000;
        const int32_t cap = k ? 20 : 40, decoy = k ? 40 : 20;
        put(0x94000 + k * 0x1000, 0x10, &data, 8);
        put(0x94000 + k * 0x1000, 0x30, &other, 8);
        put(data, 0x28, &cap, 4);
        put(data, 0x40, &cap, 4);  // a second field equal to the cap in both: two candidates left
        put(other, 0x28, &decoy, 4);
    }
    Learned stack;
    Learn(stack, Matches(read, max, {{0x94000, 40}, {0x95000, 20}}));
    assert((stack.candidates == std::vector<uint32_t>{Via(0x10, 0x28), Via(0x10, 0x40)}));
    assert(Describe(stack, &max) == "2 candidates" && OffsetText(&max, Via(0x10, 0x28)) == "0x10 -> 0x28");
    const int32_t other = 30;
    put(0x90000, 0x40, &other, 4);
    Learn(stack, Matches(read, max, {{0x94000, 40}}));
    assert(Describe(stack, &max) == "0x10 -> 0x28" && Quorum(stack, max.gameHelper2, max.imkk000) == std::make_pair(2, 2));
    // Text behind a pointer: an entity's path, in the details object it points at.
    const Target& path = *FindTarget("entity.path");
    const uint64_t details = 0x96000, chars = 0x97000;
    put(0xA0000, 0x08, &details, 8);
    put(details, 0x08, &chars, 8);
    putStd(details, 0x08, 4, 7);  // capacity 7 but 4 long would be inline: matched as a pointer only
    putWide(chars, 0, u"Path");
    put(chars, 8, &nul, 2);
    assert((Matches(read, path, {{0xA0000, 0, u"Path"}}) == std::vector<uint32_t>{Via(0x08, 0x08)}));

    Store st;
    st.byTarget["player.level"] = l;
    st.byTarget["entity.id"] = ids;
    assert(st.Save(dir));
    // The export lists settled values only, offsets as the table shows them.
    st.byTarget["stack.max"] = stack;
    st.byTarget["life.current"] = Learned{{0x1DC, 0x1E0}, 1};
    const std::string text = ExportSettled(st, 0x5C8);
    assert(text.find("Player component | player.level | 0x20C | 1 | 0x20C | 0x20C\n") != std::string::npos);
    assert(text.find("Stack component | stack.max | 0x10 -> 0x28 | 2 | 0x10 -> 0x28 | -\n") != std::string::npos);
    assert(text.find("life.current") == std::string::npos && text.find("area.serverData | 0x5C8 | quest log") != std::string::npos);
    assert(text.rfind("# AltRadar: offsets found in game, 3 of ", 0) == 0);
    // Pointer paths. GameState -> InGameState (+0x90) -> AreaInstance (+0x290), the local player at
    // +0x5E8; and a decoy holding the player too, through other objects.
    const auto ptr = [&](uintptr_t base, uint32_t off, uint64_t to) { put(base, off, &to, 8); };
    const uintptr_t gameState = 0x100000, igs = 0x110000, area = 0x120000, decoyA = 0x130000, decoyB = 0x140000;
    const uint64_t playerEntity = 0x19000;
    ptr(gameState, 0x90, igs);
    ptr(gameState, 0x10, decoyA);
    ptr(igs, 0x290, area);
    ptr(area, 0x5E8, playerEntity);
    ptr(decoyA, 0x40, decoyB);
    ptr(decoyB, 0x08, playerEntity);
    const PathTarget& local = kPathTargets[0];
    assert(std::string(local.id) == "path.localPlayer");
    PathGoal goal;
    goal.pointer = playerEntity;
    PathWalk walk;
    walk.Start(local, gameState);
    int slices = 0;
    // Two objects a slice, as a frame's time budget would allow.
    while (!walk.Step(read, goal, [&, n = 0]() mutable { return n++ >= 2; })) ++slices;
    assert(slices > 1);
    assert((walk.Found() == std::vector<std::string>{"0x10 -> 0x40 -> 0x8", "0x90 -> 0x290 -> 0x5E8"}));
    LearnedPaths paths;
    Learn(paths, walk.Found());
    assert(DescribePath(paths) == "2 candidates");
    // Next area: the decoy no longer holds the player; the chain still does.
    ptr(decoyB, 0x08, 0);
    walk.Start(local, gameState);
    while (!walk.Step(read, goal, [] { return false; })) {}
    Learn(paths, walk.Found());
    assert(DescribePath(paths) == "0x90 -> 0x290 -> 0x5E8" && QuorumPath(paths, local.gameHelper2, local.imkk000) == std::make_pair(3, 3));
    // The camera matrix, stored transposed, one hop from InGameState.
    const uintptr_t camera = 0x150000;
    ptr(igs, 0x368, camera);
    float matrix[16];
    for (int i = 0; i < 16; ++i) goal.matrix[i] = 0.5f + static_cast<float>(i);
    for (int i = 0; i < 16; ++i) matrix[i] = goal.matrix[(i % 4) * 4 + i / 4];
    put(camera, 0x1A0, matrix, sizeof(matrix));
    walk.Start(*std::find_if(std::begin(kPathTargets), std::end(kPathTargets), [](const PathTarget& t) { return std::string(t.id) == "path.camera"; }), igs);
    while (!walk.Step(read, goal, [] { return false; })) {}
    assert((walk.Found() == std::vector<std::string>{"0x368 -> 0x1A0"}));
    // The area id: AreaInstance -> its data row (+0x98), whose first field points at the characters.
    const uintptr_t row = 0x160000, idChars = 0x170000;
    ptr(area, 0x98, row);
    ptr(row, 0x00, idChars);
    putWide(idChars, 0, u"G1_1");
    put(idChars, 8, &nul, 2);
    goal.text = u"G1_1";
    const PathTarget& areaId = *std::find_if(std::begin(kPathTargets), std::end(kPathTargets), [](const PathTarget& t) { return std::string(t.id) == "path.areaId"; });
    walk.Start(areaId, area);
    while (!walk.Step(read, goal, [] { return false; })) {}
    assert((walk.Found() == std::vector<std::string>{"0x98 -> 0x0"}));
    st.paths["path.localPlayer"] = paths;
    st.autoScan = true;
    assert(ExportSettled(st, kNone).find("path from GameState | path.localPlayer | 0x90 -> 0x290 -> 0x5E8 | 2 | ") != std::string::npos);
    assert(st.Save(dir));
    Store back;
    back.Load(dir);
    assert(back.byTarget.at("player.level").candidates == l.candidates && back.byTarget.at("entity.id").candidates == ids.candidates);
    assert(back.paths.at("path.localPlayer").candidates == paths.candidates && back.paths.at("path.localPlayer").scans == 2 && back.autoScan);
}

// The offset library lists each field once, and where the offset finder checks a field in game,
// both say the same about the published offsets.
static void TestOffsetLibrary() {
    using namespace RadarData::OffsetLibrary;
    namespace Off = RadarData::Offsets;
    // "0x10 -> 0x28" is the finder's Via(0x10, 0x28); nullptr its kNone.
    const auto parse = [](const char* s) -> uint32_t {
        if (!s) return Off::kNone;
        char* end = nullptr;
        const auto first = static_cast<uint32_t>(std::strtoul(s, &end, 16));
        if (std::string_view(end).rfind(" -> ", 0) != 0) return first;
        return Off::Via(first, static_cast<uint32_t>(std::strtoul(end + 4, nullptr, 16)));
    };
    std::set<std::pair<std::string, std::string>> seen;
    std::set<std::string> linked;
    for (const Field& f : kFields) {
        assert(f.object && f.field && f.type && (f.gameHelper2 || f.imkk000));
        assert(seen.insert({f.object, f.field}).second);
        if (!f.finder) continue;
        assert(linked.insert(f.finder).second);
        if (const Off::Target* t = Off::FindTarget(f.finder)) {
            assert(parse(f.gameHelper2) == t->gameHelper2 && parse(f.imkk000) == t->imkk000);
            continue;
        }
        const auto path = std::find_if(std::begin(Off::kPathTargets), std::end(Off::kPathTargets),
                                       [&](const Off::PathTarget& p) { return std::string_view(p.id) == f.finder; });
        assert(path != std::end(Off::kPathTargets));
        const auto same = [](const char* a, const char* b) { return a && b ? std::strcmp(a, b) == 0 : a == b; };
        assert(same(path->gameHelper2, f.gameHelper2) && same(path->imkk000, f.imkk000));
    }
    const auto field = [](std::string_view object, std::string_view name) {
        for (const Field& f : kFields)
            if (object == f.object && name == f.field) return &f;
        return static_cast<const Field*>(nullptr);
    };
    assert(Compare(*field("AreaInstance", "Local player")) == Agreement::Same);
    assert(Compare(*field("AreaInstance", "Area hash")) == Agreement::Differ);
    assert(Compare(*field("Statics", "File root (loaded files)")) == Agreement::NotComparable);
    assert(Compare(*field("UI root", "Chat")) == Agreement::OneSource);
    const std::string md = ExportMarkdown("targetABLE");
    assert(md.find("| Targetable | Hidden from you | u8 | 0x73 | 0x71 | - |") != std::string::npos);
    assert(md.find("Life") == std::string::npos && ExportMarkdown().size() > md.size());
}

// The self-checks prove offsets from the game's own structure: back-pointers, the entity tree,
// the area id; a broken back-pointer fails its row.
static void TestOffsetChecks() {
    namespace Chk = RadarData::OffsetChecks;
    std::map<uintptr_t, std::vector<uint8_t>> mem;  // 0x1000-byte objects
    const auto put = [&](uintptr_t a, const void* v, size_t n) {
        auto& m = mem[a & ~uintptr_t(0xFFF)];
        m.resize(0x1000);
        std::memcpy(&m[a & 0xFFF], v, n);
    };
    const auto p64 = [&](uintptr_t a, uint64_t v) { put(a, &v, 8); };
    const auto p32 = [&](uintptr_t a, uint32_t v) { put(a, &v, 4); };
    const RadarQuest::ReadFn read = [&](uintptr_t a, void* out, size_t n) {
        const auto it = mem.find(a & ~uintptr_t(0xFFF));
        if (it == mem.end() || (a & 0xFFF) + n > 0x1000) return false;
        std::memcpy(out, &it->second[a & 0xFFF], n);
        return true;
    };
    Chk::Inputs in;
    const uintptr_t ai = 0x7000000000, igs = 0x7000100000, head = 0x7000200000;
    for (uint32_t i = 0; i < 10; ++i) {
        const uintptr_t e = 0x7100000000 + i * 0x1000, life = 0x7200000000 + i * 0x1000, list = 0x7300000000 + i * 0x1000;
        p64(life + 0x08, e);
        for (uint32_t v : {0x1B0u, 0x208u, 0x248u, 0x338u, 0x388u}) p64(life + v + 8, life);
        p64(e + 0x10, list);
        p64(e + 0x18, list + 8);
        p64(list, life);
        p32(e + 0x88, 100 + i);
        // A chain of map nodes: each the right child of the one before; the head is the nil end.
        const uintptr_t node = 0x7400000000 + i * 0x1000;
        p64(node, head);
        p64(node + 0x10, i < 9 ? node + 0x1000 : head);
        p32(node + 0x20, 100 + i);
        p64(node + 0x28, e);
        in.entities.push_back({e, 100 + i, life, {life}});
    }
    const uint8_t nil = 1;
    put(head + 0x19, &nil, 1);
    p64(head + 0x08, 0x7400000000);
    p64(ai + 0x750, head);
    p32(ai + 0x758, 10);
    p64(ai + 0x5E8, in.entities[0].address);
    // The UI root with three children; the world data down to the area's row; the area info.
    const uintptr_t root = 0x7500000000, kids = 0x7500001000;
    p64(igs + 0x308, root);
    p64(root + 0x08, root);
    p64(root + 0x10, kids);
    p64(root + 0x18, kids + 3 * 8);
    for (uint32_t i = 0; i < 3; ++i) {
        const uintptr_t c = 0x7500010000 + i * 0x1000;
        p64(kids + i * 8, c);
        p64(c + 0x08, c);
        p64(c + 0xB8, root);
    }
    const uintptr_t world = 0x7600000000, details = 0x7600001000, row = 0x7600002000, text = 0x7600003000, info = 0x7600004000;
    p64(igs + 0x328, world);
    p64(world + 0x98, details);
    p64(details + 0xA8, row);
    p64(row, text);
    put(text, u"G1_4", 10);
    p64(ai + 0xA8, info);
    p64(info, text);
    in.chainProven = true;
    in.inGameState = igs;
    in.areaInstance = ai;
    in.player = in.entities[0].address;
    in.areaId = u"G1_4";

    // The world data's hops are fixed in the check; they must stay the library's.
    assert(std::any_of(std::begin(RadarData::OffsetLibrary::kFields), std::end(RadarData::OffsetLibrary::kFields), [](const auto& f) {
        return std::string_view(f.object) == "WorldData" && std::string_view(f.field) == "Area details"
               && std::string_view(f.gameHelper2) == "0x98 -> 0xA8";
    }));
    const Chk::Outcomes ok = Chk::Run(read, in);
    for (const auto& [key, o] : ok) {
        const size_t bar = key.find('|');
        const bool inLibrary = std::any_of(std::begin(RadarData::OffsetLibrary::kFields), std::end(RadarData::OffsetLibrary::kFields),
                                           [&](const auto& f) { return key.substr(0, bar) == f.object && key.substr(bar + 1) == f.field; });
        assert(inLibrary && o.passed);
    }
    for (const char* key : {"GameState|InGameState", "AreaInstance|Server data", "Component|Owner entity", "Entity|Components",
                            "Life|Ward (vital)", "AreaInstance|Local player", "AreaInstance|Awake entities", "Entity map node|Entity id",
                            "Entity|Id", "UI element|Parent", "InGameState|UI root", "WorldAreas row|Id", "AreaInstance|Area info"})
        assert(ok.count(key));
    assert(!ok.count("AreaInstance|Sleeping entities"));  // an empty map proves nothing

    // A Ward that moved, a map one node short and another area's id fail their rows only.
    for (const auto& e : in.entities) p64(e.life + 0x338 + 8, 0);
    p32(ai + 0x758, 11);
    in.areaId = u"G1_5";
    in.chainProven = false;
    const Chk::Outcomes bad = Chk::Run(read, in);
    assert(!bad.at("Life|Ward (vital)").passed && bad.at("Life|Divinity (vital)").passed);
    assert(!bad.at("AreaInstance|Awake entities").passed && bad.at("Entity map node|Entity id").passed);
    assert(!bad.at("WorldData|Area details").passed && !bad.count("WorldAreas row|Id") && !bad.at("AreaInstance|Area info").passed);
    assert(!bad.count("GameState|InGameState"));
}

// Action checks: your own presses prove an offset that changes on every press and never by
// itself, and find where a field went when the published offset does not follow.
// Autofind: UI root fields matched by control name, the minimap by where the SDK draws it.
static void TestUiAutofind() {
    namespace Auto = RadarData::UiAutofind;
    std::map<uintptr_t, std::vector<uint8_t>> mem;
    const auto put = [&](uintptr_t a, const void* v, size_t n) {
        auto& m = mem[a & ~uintptr_t(0xFFF)];
        m.resize(0x1000);
        std::memcpy(&m[a & 0xFFF], v, n);
    };
    const auto p64 = [&](uintptr_t a, uint64_t v) { put(a, &v, 8); };
    std::map<uintptr_t, std::string> names;
    std::map<uintptr_t, Auto::Rect> rects;
    const auto element = [&](uintptr_t e, const char* name, Auto::Rect r = {}) {
        p64(e + 8, e);
        names[e] = name;
        rects[e] = r;
    };
    Auto::Sources s;
    s.read = [&](uintptr_t a, void* out, size_t n) {
        const auto it = mem.find(a & ~uintptr_t(0xFFF));
        if (it == mem.end() || (a & 0xFFF) + n > 0x1000) return false;
        std::memcpy(out, &it->second[a & 0xFFF], n);
        return true;
    };
    s.name = [&](uintptr_t a) { return names.count(a) ? names[a] : std::string{}; };
    s.rect = [&](uintptr_t a, Auto::Rect& r) {
        if (!rects.count(a)) return false;
        r = rects[a];
        return true;
    };
    const uintptr_t root = 0x7300000000, parent = 0x7400000000;
    s.uiRoot = root;
    p64(root + 8, root);
    element(0x7500000000, "passive_skill_tree_panel");
    element(0x7500001000, "atlas_passive_tree");
    element(0x7500002000, "InventoryPanel");
    element(0x7500003000, "support_gemcutting_panel");
    p64(root + 0x770, 0x7500000000);  // where GameHelper2 has it
    p64(root + 0x778, 0x7500001000);
    p64(root + 0x720, 0x7500002000);  // GameHelper2 has the right panel at 0x718
    p64(root + 0x7B8, 0x7500003000);
    p64(root + 0x810, 0x1234);        // not a UI element
    // The map parent where both sources put it; the minimap at imkk000's 0x370, unnamed, found by
    // its rect; a decoy at 0x30 elsewhere on screen.
    element(parent, "");
    p64(root + 0x808, parent);
    element(0x7500004000, "", {2200, 40, 320, 320});
    element(0x7500005000, "", {0, 0, 50, 50});
    p64(parent + 0x370, 0x7500004000);
    p64(parent + 0x30, 0x7500005000);
    s.minimap = Auto::Rect{2210, 50, 300, 300};

    const auto r = Auto::Run(s);
    const auto at = [&](const char* o, const char* f) { return r.outcomes.count(RadarData::OffsetChecks::Key(o, f)); };
    const auto ok = [&](const char* o, const char* f) { return r.outcomes.at(RadarData::OffsetChecks::Key(o, f)).passed; };
    assert((at("UI root", "Passive tree") && ok("UI root", "Passive tree")) && "autofind: passive tree by name at the published offset");
    assert((at("UI root", "Atlas skills") && ok("UI root", "Atlas skills")) && "autofind: the atlas tree is not the passive tree");
    assert((at("UI root", "Right panel") && !ok("UI root", "Right panel")
              && r.outcomes.at(RadarData::OffsetChecks::Key("UI root", "Right panel")).detail.find("0x720") != std::string::npos) && "autofind: a moved field says where it went");
    assert((at("UI root", "Support gemcutting") && ok("UI root", "Support gemcutting") && !at("UI root", "Gemcutting")) && "autofind: support gemcutting is not gemcutting");
    assert((!at("UI root", "Chat")) && "autofind: no outcome for a name not seen");
    assert((r.mapParentAt == 0x808 && ok("UI root", "Map parent")) && "autofind: map parent holds the minimap");
    assert((at("Map parent", "Minimap") && ok("Map parent", "Minimap")) && "autofind: minimap by where it is drawn");
    assert((!at("Map parent", "Large map")) && "autofind: no large map while it is not shown");
    assert((Auto::Describe(r).find("0x720  InventoryPanel") != std::string::npos) && "autofind: the fields list for pasting back");
}

static void TestActionChecks() {
    namespace Act = RadarData::ActionChecks;
    std::map<uintptr_t, std::vector<uint8_t>> mem;  // 0x1000-byte objects
    const auto put = [&](uintptr_t a, const void* v, size_t n) {
        auto& m = mem[a & ~uintptr_t(0xFFF)];
        m.resize(0x1000);
        std::memcpy(&m[a & 0xFFF], v, n);
    };
    const auto p64 = [&](uintptr_t a, uint64_t v) { put(a, &v, 8); };
    const auto p32 = [&](uintptr_t a, uint32_t v) { put(a, &v, 4); };
    const RadarQuest::ReadFn read = [&](uintptr_t a, void* out, size_t n) {
        const auto it = mem.find(a & ~uintptr_t(0xFFF));
        if (it == mem.end() || (a & 0xFFF) + n > 0x1000) return false;
        std::memcpy(out, &it->second[a & 0xFFF], n);
        return true;
    };
    const uintptr_t stats = 0x7100000000, buffs = 0x7200000000, root = 0x7300000000, parent = 0x7400000000;
    const auto element = [&](uintptr_t e, bool visible) {
        p64(e + 8, e);
        p32(e + 0x168, visible ? 1u << 0x0B : 0u);
    };
    const auto flip = [&](uintptr_t e) {
        uint32_t f = 0;
        read(e + 0x168, &f, 4);
        p32(e + 0x168, f ^ (1u << 0x0B));
    };
    p32(stats + 0x168, 0);
    p64(root + 8, root);
    // The passive tree at the published 0x770; a decoy panel at 0x780 that blinks by itself.
    const uintptr_t tree = 0x7500000000, decoy = 0x7500001000, large = 0x7500002000, ghost = 0x7500003000;
    element(tree, false);
    element(decoy, false);
    p64(root + 0x770, tree);
    p64(root + 0x780, decoy);
    // The large map: imkk000's 0x368 is it; GameHelper2's 0x28 is an element that stays hidden.
    p64(root + 0x808, parent);
    element(large, false);
    element(ghost, false);
    p64(parent + 0x368, large);
    p64(parent + 0x28, ghost);
    // The status effects: a vector that grows by an entry on each flask.
    const uintptr_t list = 0x7600000000;
    uint64_t effects = 0;
    p64(buffs + 0x160, list);
    p64(buffs + 0x168, list);
    const Act::Anchors anchors{stats, buffs, root};
    const auto index = [](const char* binding) {
        for (size_t i = 0; i < Act::kProbeCount; ++i)
            if (std::string_view(Act::kProbes[i].binding) == binding) return i;
        return Act::kProbeCount;
    };
    Act::Watcher w;
    auto now = std::chrono::steady_clock::time_point{} + std::chrono::hours(1);
    // `ms` of frames; on the first, the key of `binding` goes down and the game does `act`.
    const auto play = [&](int ms, const char* binding = nullptr, const std::function<void()>& act = {}) {
        for (int t = 0; t < ms; t += 16) {
            std::vector<bool> pressed(Act::kProbeCount);
            if (t == 0 && binding) pressed[index(binding)] = true;
            w.Tick(read, anchors, pressed, t == 0 && binding, now);
            if (t == 0 && act) act();
            now += std::chrono::milliseconds(16);
        }
    };
    play(400);
    for (int i = 0; i < 3; ++i) {
        play(800, "weapon_swap", [&] { uint32_t v = 0; read(stats + 0x168, &v, 4); p32(stats + 0x168, v ^ 1); });
        play(800, "open_passive_skills_panel", [&] { flip(tree); flip(decoy); });
        play(800);
        flip(decoy);  // the decoy changes with nothing pressed
        play(1200);
        play(800, "open_map", [&] { flip(large); });
        play(800, "use_flask_in_slot1", [&] { effects += 0x58; p64(buffs + 0x168, list + effects); });
    }
    const auto results = w.Results();
    assert(results.at("Stats|Weapon set").passed);
    const auto& passive = Act::kProbes[index("open_passive_skills_panel")];
    assert(passive.from == 0x600 && results.at("UI root|Passive tree").passed);
    const auto& followed = w.State(index("open_passive_skills_panel")).offsets;
    assert(followed.at(0x770).Proved() && followed.at(0x780).hits == 3 && followed.at(0x780).noise > 0);
    const auto& map = results.at("Map parent|Large map");
    assert(map.passed && map.detail.find("0x368") != std::string::npos && map.detail.find("not at 0x28") != std::string::npos);
    assert(results.at("UI element|Flags").passed && results.at("UI root|Map parent").passed);
    assert(results.at("Buffs|Status effects").passed);
    assert(!results.count("UI root|Right panel"));  // never pressed

    // A field that moved: the published offset fails, and the detail says where it went.
    w.Reset();
    p32(stats + 0x168, 7);
    p32(stats + 0x170, 0);
    play(400);
    for (int i = 0; i < 2; ++i)
        play(800, "weapon_swap", [&] { uint32_t v = 0; read(stats + 0x170, &v, 4); p32(stats + 0x170, v ^ 1); });
    const auto moved = w.Results().at("Stats|Weapon set");
    assert(!moved.passed && moved.detail.find("0x170 (not published)") != std::string::npos);
}

// The offset tools on memory that is not what they expect: plausible garbage (pointers back into
// it, small numbers, reads that fail) must end each check in bounded time, without an exception.
static void TestOffsetToolsOnGarbage() {
    namespace Off = RadarData::Offsets;
    const auto hash = [](uint64_t x) {
        x ^= x >> 33;
        x *= 0xFF51AFD7ED558CCDull;
        x ^= x >> 33;
        x *= 0xC4CEB9FE1A85EC53ull;
        return x ^ (x >> 33);
    };
    constexpr uint64_t kBase = 0x7000000000, kSpan = 0x1000000;
    const RadarQuest::ReadFn read = [&](uintptr_t a, void* out, size_t n) {
        if (n > 0x100000 || hash(a >> 12) % 10 == 0) return false;  // a page that is not there
        auto* b = static_cast<uint8_t*>(out);
        for (size_t i = 0; i < n;) {
            const uint64_t q = (a + i) & ~uint64_t(7), h = hash(q);
            uint64_t v = h % 4 == 0 ? kBase + (h >> 8) % kSpan : h % 4 == 1 ? (h >> 8) % 4 : h % 4 == 2 ? 0 : h;
            for (size_t k = (a + i) & 7; k < 8 && i < n; ++k, ++i) b[i] = static_cast<uint8_t>(v >> (8 * k));
        }
        return true;
    };
    const auto started = std::chrono::steady_clock::now();
    RadarData::OffsetChecks::Inputs in;
    in.chainProven = true;
    in.inGameState = kBase + 0x1000;
    in.areaInstance = kBase + 0x2000;
    in.player = kBase + 0x3000;
    in.areaId = u"G1_4";
    for (uint64_t i = 0; i < 64; ++i)
        in.entities.push_back({kBase + i * 0x4000, static_cast<uint32_t>(i), kBase + i * 0x4000 + 0x800, {kBase + i * 0x4000 + 0x800}});
    (void)RadarData::OffsetChecks::Run(read, in, std::chrono::steady_clock::now() + std::chrono::milliseconds(50));

    namespace Act = RadarData::ActionChecks;
    Act::Watcher w;
    auto now = std::chrono::steady_clock::time_point{} + std::chrono::hours(1);
    for (int f = 0; f < 200; ++f) {
        std::vector<bool> pressed(Act::kProbeCount, f % 40 == 0);
        w.Tick(read, Act::Anchors{kBase + 0x5000, kBase + 0x6000, kBase + 0x7000}, pressed, f % 40 == 0, now);
        now += std::chrono::milliseconds(16);
    }
    (void)w.Results();

    for (const Off::Target& t : Off::kTargets) {
        std::vector<Off::Sample> samples;
        for (uint64_t i = 0; i < 4; ++i) samples.push_back({kBase + i * 0x10000, 3.0, u"Metadata/x"});
        (void)Off::Matches(read, t, samples);
    }
    for (const Off::PathTarget& t : Off::kPathTargets) {
        Off::PathWalk walk;
        walk.Start(t, kBase);
        Off::PathGoal goal;
        goal.pointer = kBase + 0x1234;
        goal.text = u"G1_4";
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(20);
        (void)walk.Step(read, goal, [&] { return std::chrono::steady_clock::now() >= deadline; });
    }
    // The deadlines held: well under the host's patience even in a slow test build.
    assert(std::chrono::steady_clock::now() - started < std::chrono::seconds(5));
}

static void TestExitDestination() {
    FakeMemory m;
    const auto read = RadarQuest::ReadFn([&m](uintptr_t a, void* o, size_t n) { return m.Read(a, o, n); });
    const auto text = [&](uintptr_t at, std::string_view s) {
        for (size_t i = 0; i <= s.size(); ++i) {
            const uint16_t c = i < s.size() ? static_cast<uint16_t>(static_cast<unsigned char>(s[i])) : 0;
            std::memcpy(m.At(at + i * 2, 2), &c, 2);
        }
    };
    // slot 1 points at junk, slot 5 at the destination row, whose Id is "G1_2"
    const uintptr_t comp = 0x700000, junk = 0x710000, row = 0x720000, id = 0x730000;
    m.Ptr(comp + 8, junk);
    m.Ptr(comp + 40, row);
    m.Ptr(row, id);
    text(id, "G1_2");
    assert(RadarData::ReadExitDestination(read, comp, "G1_town") == "G1_2");
    // the area the exit is in does not count, nor text that is no known area
    assert(RadarData::ReadExitDestination(read, comp, "G1_2").empty());
    text(id, "Hello");
    assert(RadarData::ReadExitDestination(read, comp, "G1_town").empty());
    // the destination's Name field (+8) works as well as its Id; non-ASCII text and odd pointers fail
    const uintptr_t name = 0x740000;
    m.Ptr(row + 8, name);
    text(name, "G1_4");
    assert(RadarData::ReadExitDestination(read, comp, "G1_town") == "G1_4");
    text(name, "G1\xe9");
    assert(RadarData::ReadExitDestination(read, comp, "G1_town").empty());
    m.Ptr(row + 8, name + 1);
    assert(RadarData::ReadExitDestination(read, comp, "G1_town").empty());
    assert(RadarData::ReadExitDestination(read, 0, "G1_town").empty());
}

static void TestCampaignGuide(const fs::path& pluginDir) {
    using namespace RadarCampaign;
    using RadarCampaignData::Priority;
    const size_t n = std::size(kSteps);
    auto idx = [&](std::string_view id) {
        for (size_t i = 0; i < n; ++i)
            if (id == kSteps[i].id) return static_cast<int>(i);
        return -1;
    };
    auto firstMainIn = [&](std::string_view area, std::string_view part = "") {
        for (size_t i = 0; i < n; ++i)
            if (kSteps[i].area == area && kSteps[i].branch == part && kSteps[i].priority == Priority::Main)
                return static_cast<int>(i);
        return -1;
    };
    auto in = [](std::initializer_list<std::string_view> areas) {
        return [areas](std::string_view a) { return std::find(areas.begin(), areas.end(), a) != areas.end(); };
    };
    const unsigned all = kAllChapters;

    // The data: every step has an area the graph knows, and the route starts on the Riverbank.
    for (const auto& s : kSteps) assert(*s.area && FindArea(s.area));
    assert(std::string_view(kSteps[0].area) == "G1_1" && Anchors().front().step == 0);

    // The route can be followed: each main step is where the last one left you (its exit's
    // destination, else its area), one area on, or a waypoint or town away, walking at most one
    // area from there. A step in the wrong act or a misspelled area fails here.
    {
        auto teleport = [](const RadarCampaignData::Area& a) { return a.town || a.waypoint; };
        auto nextTo = [](std::string_view a, std::string_view b) { return RouteAreas(a, b).size() == 1; };
        const RadarCampaignData::Step* prev = nullptr;
        for (const auto& s : kSteps) {
            if (s.priority != Priority::Main) continue;
            assert(!*s.destination || FindArea(s.destination));
            if (prev) {
                const std::string_view at = *prev->destination ? prev->destination : prev->area;
                const auto* to = FindArea(s.area);
                bool ok = at == s.area || nextTo(at, s.area) || teleport(*to);
                for (const auto& a : kAreas) ok = ok || (teleport(a) && nextTo(a.code, s.area));
                if (!ok) std::fprintf(stderr, "unwalkable: %s -> %s\n", prev->id, s.id);
                assert(ok);
            }
            prev = &s;
        }
    }

    // A new character on the Riverbank: nothing done, the first step is current.
    Progress p;
    Advance(p, in({"G1_1"}));
    assert(Current(p, all, 1) == 0 && !Done(p, 0));
    // In Clearfell Encampment: everything before its first main step is done, nothing after.
    const int town = firstMainIn("G1_town");
    assert(town > 0 && Advance(p, in({"G1_town"})));
    assert(Done(p, town - 1) && !Done(p, town) && Current(p, all, 1) == town);
    // Forward only: back on the Riverbank changes nothing.
    assert(!Advance(p, in({"G1_1"})) && Current(p, all, 1) == town);

    // A side area is not progress: entering the optional Mud Burrow does not finish Clearfell.
    Progress side;
    Advance(side, in({"G1_3"}));
    assert(!Done(side, idx("act1.clearfell.defeat-beira")) && Current(side, all, 1) == 0);

    // Moving on to the Grelwood past the optional Mud Burrow: Beira (main story) is done, the Mud
    // Burrow steps are skipped, not done, and the guide does not send the character back for them.
    {
        Progress on;
        Advance(on, in({"G1_4"}));
        const auto burrow = idx("act1.clearfell.enter-mud-burrow");
        assert(Done(on, idx("act1.clearfell.defeat-beira")) && !Skipped(on, idx("act1.clearfell.defeat-beira")));
        assert(!Done(on, burrow) && Skipped(on, burrow));
        assert(kSteps[Current(on, all, kEverything)].area == std::string_view("G1_4"));
        assert(Tick(on, kSteps[burrow].id) && Done(on, burrow) && !Skipped(on, burrow));  // came back for it
    }

    // The Grelwood sends the character into Grim Tangle and The Red Vale early for their waypoints
    // (the in-game report: back from Grim Tangle, the guide had jumped to the Cemetery, ticking the
    // Red Vale, the seals and Una, and calling Ervig skipped). Being there early moves nothing on;
    // the real visit later does. `visit` stands for the overlay: arriving, then the quest flags.
    {
        assert(Scouted("G1_6") && Scouted("G1_5") && !Scouted("G1_4") && !Scouted("G1_2"));
        const auto flag = [&](std::string_view id) { return kSteps[idx(id)].doneFlags[0]; };
        Progress g;
        Advance(g, in({"G1_4"}));
        auto visit = [&](std::string_view area, std::initializer_list<int> flags) {
            const bool scouting = ScoutingVisit(g, area);
            Advance(g, [&](std::string_view a) { return a == area && !scouting; });
            TickFlagged(g, [&](int row) { return std::find(flags.begin(), flags.end(), row) != flags.end(); });
            return scouting;
        };
        const int grimFlag = flag("act1.grelwood.scout-grim-tangle"), valeFlag = flag("act1.grelwood.scout-red-vale");
        assert(visit("G1_6", {grimFlag}));
        assert(visit("G1_4", {grimFlag}) == false);
        assert(!Done(g, idx("act1.grelwood.enter-red-vale")) && !Done(g, idx("act1.grelwood.activate-runic-seals"))
               && !Done(g, idx("act1.clearfell-town.speak-una-after-seals")));
        assert(!Skipped(g, idx("act1.grim-tangle.defeat-ervig")) && !Skipped(g, idx("act1.grelwood.defeat-gerung")));
        assert(Current(g, all, kEverything) == idx("act1.grelwood.scout-red-vale"));
        assert(visit("G1_5", {grimFlag, valeFlag}));
        visit("G1_4", {grimFlag, valeFlag});
        assert(Current(g, all, kEverything) == idx("act1.grelwood.defeat-gerung"));
        // Into The Red Vale for real, Gerung and the hut left: they are skipped now.
        assert(!visit("G1_5", {grimFlag, valeFlag}));
        assert(Done(g, idx("act1.grelwood.enter-red-vale")) && Skipped(g, idx("act1.grelwood.defeat-gerung")));
        // Una's talk in town after the seals: Grim Tangle is next for real. Ervig, in Grim Tangle
        // before the main step there, stays to do until the story moves on to the Cemetery.
        const int unaFlag = flag("act1.clearfell-town.speak-una-after-seals");
        visit("G1_town", {grimFlag, valeFlag, unaFlag});
        assert(!visit("G1_6", {grimFlag, valeFlag, unaFlag}));
        assert(Current(g, all, kEverything) == idx("act1.grim-tangle.defeat-ervig"));
        assert(!Skipped(g, idx("act1.grim-tangle.defeat-ervig")));
        visit("G1_7", {grimFlag, valeFlag, unaFlag});
        assert(Skipped(g, idx("act1.grim-tangle.defeat-ervig")));
    }

    // Ticks move the current step on; Back undoes the last tick only.
    assert(Tick(p, kSteps[town].id) && !Tick(p, kSteps[town].id));
    assert(Current(p, all, 2) > town);
    assert(Back(p) && Current(p, all, 1) == town && !Back(p));

    // Gray steps are skipped unless shown; chapters that are off are skipped.
    int gray = -1;
    for (size_t i = 0; i < n && gray < 0; ++i)
        if (kSteps[i].priority == Priority::Skippable) gray = static_cast<int>(i);
    assert(gray >= 0 && !Shown(gray, all, 1) && Shown(gray, all, 2));
    Progress fresh;
    assert(kSteps[Current(fresh, 1u << 5, 1)].chapter == 5);  // Act 5 only

    // 1.0 has no Interludes: no step is in a part, and entering an Act 5 area finishes Acts 1-4.
    assert(!ChapterHasSteps(kInterludes) && std::none_of(std::begin(kSteps), std::end(kSteps), [](const auto& s) { return *s.branch; }));
    Progress inter;
    Advance(inter, in({"G5_2"}));
    assert(Done(inter, idx("act4.heart-of-the-tribe.kill-tavakai-final-act-4-boss-talk-to-him")));
    assert(kSteps[Current(inter, all, 1)].chapter == 5 && std::string_view(kSteps[Current(inter, all, 1)].area) == "G5_2");

    // The way between areas: from the Riverbank to the Grelwood, first to Clearfell Encampment.
    assert(NextArea("G1_1", "G1_4") == "G1_town");
    assert(NextArea("G1_4", "G1_4").empty() && NextArea("G1_1", "Nowhere").empty());
    assert(NextArea("G1_4", "G1_10") == "G1_10");  // only G1_10 lists the connection: walkable both ways

    // Landmark names: a reward note and a leading "The" are ignored; part of a name is weaker.
    assert(NameMatch("Beira of the Rotten (10% Cold Res)", "Beira of the Rotten") == 2);
    assert(NameMatch("The Grelwood", "Grelwood") == 2);
    assert(NameMatch("Encampment", "Clearfell Encampment") == 1);
    assert(NameMatch("Mud Burrow", "The Grelwood") == 0 && NameMatch("", "x") == 0);

    // Once Beira's resistance is taken (its reward flag), her landmark names a claimed reward and is
    // hidden; Clearfell's exits are not, and nothing is before the flag is set.
    {
        const int beira = kSteps[idx("act1.clearfell.defeat-beira")].rewardFlag;
        assert(beira >= 0);
        const Progress none;
        const auto claimed = FinishedLandmarkNames("G1_2", none, [&](int row) { return row == beira; });
        assert(NamesAny("Beira of the Rotten (10% Cold Res)", claimed));
        assert(!NamesAny("The Grelwood", claimed) && !NamesAny("Mud Burrow", claimed));
        assert(FinishedLandmarkNames("G1_2", none, [](int) { return false; }).empty());
        assert(FinishedLandmarkNames("G1_4", none, [&](int row) { return row == beira; }).empty());
        assert(FinishedLandmarkNames("G1_2", none, {}).empty());
        // Areagne's Hut: the cauldron's flask flag ticks its step, and the landmark names the hut.
        Progress hut;
        const int cauldron = kSteps[idx("act1.grelwood.open-cauldron-hut")].doneFlags[0];
        TickFlagged(hut, [&](int row) { return row == cauldron; });
        const auto grelwood = FinishedLandmarkNames("G1_4", hut, {});
        assert(NamesAny("Areagne's Hut (Support Gem Level 1 and Flasks)", grelwood));
        assert(!NamesAny("The Moving Bramble (Skill Gem Level 2)", grelwood) && !NamesAny("The Grim Tangle", grelwood)
               && !NamesAny("The Corpse Tree (waypoint)", grelwood));
        // The way into Freythorn, in the Hunting Grounds, goes once its King is beaten.
        Progress king;
        Tick(king, "act1.freythorn.defeat-king-in-mists");
        assert(NamesAny("Freythorn (+30 Spirit)", FinishedLandmarkNames("G1_11", king, {})));
        assert(!NamesAny("Freythorn (+30 Spirit)", FinishedLandmarkNames("G1_11", none, {})));
        // Talking to Asala comes before her fight: the talk alone leaves her landmark.
        Progress talk;
        for (size_t i = 0; i < std::size(kSteps); ++i)
            if (kSteps[i].area == std::string_view("G6_2") && kSteps[i].kind == Kind::Npc) Tick(talk, kSteps[i].id);
        assert(!NamesAny("Asala, the Divine Sekhema", FinishedLandmarkNames("G6_2", talk, {})));
        for (const auto& n : kLandmarkNames) assert(idx(n.step) >= 0);
        // Paths that go away by themselves (a flag, a boss, a waypoint, the way on) are drawn; the
        // rest only on request.
        assert(LandmarkPathEnds("G1_4", "Areagne's Hut (Support Gem Level 1 and Flasks)"));
        assert(LandmarkPathEnds("G1_4", "The Moving Bramble (Skill Gem Level 2)"));
        assert(LandmarkPathEnds("G1_4", "The Grim Tangle") && LandmarkPathEnds("G1_4", "The Red Vale"));
        assert(LandmarkPathEnds("G1_4", "The Corpse Tree (waypoint)"));
        assert(LandmarkPathEnds("G1_2", "Beira of the Rotten (10% Cold Res)"));
        assert(!LandmarkPathEnds("G1_13_1", "Crop Circle (Skill Gem Level 4)"));
        assert(!LandmarkPathEnds("G1_14", "Gallows (Support Gem Level 1)"));
        assert(!LandmarkPathEnds("G1_13_2", "Renly's Tools (Salvaging Bench)"));
        assert(!LandmarkPathEnds("P1_4", "Woven (+2 Skills)"));
    }

    // The quest log's own story progress, from a real end-of-Act-1 character (the in-game report:
    // The Mad Wolf of Ogham at "Travel East"): the story has left Ogham Manor behind, so the guide
    // moves on from Candlemass and Geonor to the town; it never treats a town as left behind.
    {
        const std::vector<uint32_t> report = {
        11, 22, 123, 131, 132, 133, 155, 219, 281, 370, 432, 534, 894, 933, 1208, 1209, 1521, 1759, 1760, 1771, 1772, 1773, 1774, 1784,
        1785, 1862, 2679, 2680, 2767, 2768, 2772, 2787, 2799, 2801, 2836, 2837, 2889, 2890, 2891, 2892, 2893, 2894, 2895, 2896, 2897, 2898, 2900, 2901,
        2902, 2903, 2904, 2905, 2924, 2925, 2926, 2927, 2929, 2931, 2932, 2933, 2934, 2935, 2936, 2940, 2941, 2942, 2944, 2947, 2948, 2950, 2951, 2952,
        2957, 2961, 2962, 2964, 2972, 2977, 2980, 2985, 2987, 2991, 2994, 3000, 3003, 3004, 3005, 3017, 3020, 3021, 3031, 3044, 3050, 3051, 3052, 3053,
        3055, 3058, 3064, 3066, 3068, 3081, 3083, 3088, 3123, 3148, 3150, 3151, 3152, 3154, 3155, 3353, 3452, 3455, 3456, 3458, 3733, 3735, 3738, 3741,
        4383, 4384, 4529, 4530, 4533, 4535, 4536, 4554, 4555, 4591, 4592, 4593, 4594, 4595, 4596, 4597, 4599, 4600, 4601, 4630, 4631, 4632, 4633, 4635,
        4641, 4661, 4663, 4664, 4666, 4667, 4668, 4669, 4678, 4679, 4694, 4696, 4701, 4702, 4705, 4707, 4710, 4711, 4712, 4713, 4714, 4718, 4719, 4720,
        4721, 4722, 4723, 4724, 4725, 4726, 4750, 4751, 4753, 4766, 4767, 4771, 4773, 4785, 4786, 4787, 4788, 4789, 4790, 4791, 4801, 4861, 4927, 4943,
        4986, 5042, 5110, 5111, 5113, 5115, 5219, 5220, 5221, 5222, 5223, 5224, 5225, 5226, 5227, 5229, 5230, 5231, 5232, 5434, 5442, 5547, 5549, 5642,
        5643, 5644, 5645, 5873, 5874, 5875, 5876, 5900, 5902, 5903, 5904, 5906, 6136, 6137, 6138, 6139, 6195,
        };
        const auto left = RadarQuest::AreasLeftBehind(RadarQuest::QuestProgress(report));
        auto has = [&](std::string_view a) { return std::find(left.begin(), left.end(), a) != left.end(); };
        assert(has("G1_15") && has("G1_5") && has("G1_7"));  // towns are listed too; AdvancePast skips them
        Progress act1;
        Advance(act1, in({"G1_15"}));
        assert(kSteps[Current(act1, all, 1)].area == std::string_view("G1_15"));  // Candlemass, before
        assert(AdvancePast(act1, [&](std::string_view a) { return has(a); }));
        const int now = Current(act1, all, 1);
        assert(kSteps[now].chapter == 0 && kSteps[now].area == std::string_view("G1_town"));
        assert(Done(act1, idx("act1.ogham-manor.defeat-geonor")) || Done(act1, now - 1));
        // Mid-fight with the Mad Wolf ("Kill the Mad Wolf", pinned to Ogham Manor like the steps
        // before it): the manor is not behind yet.
        std::vector<uint32_t> fighting;
        for (const char* id : {"LeitisIronCountQuestGivenSeen", "Visited-G1_15", "ManorSeenCountBelow",
                               "IronCountArenaEntered", "IronCountSeen"})
            fighting.push_back(RadarQuest::FlagRow(id));
        const auto stillThere = RadarQuest::AreasLeftBehind(RadarQuest::QuestProgress(fighting));
        assert(std::find(stillThere.begin(), stillThere.end(), "G1_15") == stillThere.end());
        // The Conquerors league quest (also Quest.Type 0) at "Gather Supplies from within the
        // Grelwood" after its Clearfell caravan: the story has not left Clearfell, so the guide
        // keeps Beira and the Mud Burrow (as it once did not).
        std::vector<uint32_t> league;
        for (const char* id : {"Visited-G1_2", "ConquerorsG1_2PrisonCartSeen", "ConquerorsG1_2GuardsKilled",
                               "ConquerorsG1_2CaravanOpened", "ConquerorsVarekRescued"})
            league.push_back(RadarQuest::FlagRow(id));
        const auto leagueLeft = RadarQuest::AreasLeftBehind(RadarQuest::QuestProgress(league));
        assert(std::find(leagueLeft.begin(), leagueLeft.end(), "G1_2") == leagueLeft.end());
        // And the flags that mark steps done finish the act: the end-of-act talks are behind this
        // character (the game says "Travel East"), so the guide is at Act 2.
        auto inReport = [&](int row) { return std::binary_search(report.begin(), report.end(), static_cast<uint32_t>(row)); };
        assert(TickFlagged(act1, inReport) && !TickFlagged(act1, inReport));
        assert(IsTicked(act1, "act1.clearfell-town.follow-beast-trail") && IsTicked(act1, "act1.ogham-manor.defeat-geonor"));
        assert(!IsTicked(act1, "act1.ogham-manor.defeat-candlemass"));  // no flag of its own...
        assert(Done(act1, idx("act1.ogham-manor.defeat-candlemass")));   // ...but Geonor's is after it
        assert(kSteps[Current(act1, all, 1)].chapter == 1);

        // Before and after: a later main-story flag proves the route before it done, an optional
        // step's flag only itself.
        {
            Progress fresh;
            const int rathbreaker = static_cast<int>(RadarQuest::FlagRow("G2_1RathbreakerBossKilled"));
            assert(TickFlagged(fresh, [&](int row) { return row == rathbreaker; }));
            const size_t kill = idx("act2.vastiri-outskirts.kill-rathbreaker");
            assert(Done(fresh, kill) && Done(fresh, idx("act1.riverbank.equip-starter-weapon")));
            assert(Done(fresh, idx("act2.vastiri-outskirts.talk-to-the-hooded-one")));
            assert(!Done(fresh, kill + 1) || kSteps[kill + 1].priority != Priority::Main);
            Progress opt;
            const int balbala = static_cast<int>(RadarQuest::FlagRow("G2_2BalbalaKilled"));
            assert(TickFlagged(opt, [&](int row) { return row == balbala; }));
            assert(opt.reached == -1 && !Done(opt, idx("act1.riverbank.equip-starter-weapon")));
            // Talking to The Hooded One on arriving in Act 2 ticks that step.
            Progress hooded;
            const int met = static_cast<int>(RadarQuest::FlagRow("Met-HoodedOneA2"));
            assert(TickFlagged(hooded, [&](int row) { return row == met; }));
            assert(Done(hooded, idx("act2.vastiri-outskirts.talk-to-the-hooded-one")));
            assert(!Done(hooded, idx("act2.vastiri-outskirts.kill-rathbreaker")));
            // The added steps sit after the step they follow and tick from their own flags; flags of
            // steps that late pass nothing but the route before them.
            const size_t passage = idx("act2.mastodon-badlands.enter-lightless-passage");
            const size_t well = idx("act2.the-well-of-souls.use-well-of-souls");
            const size_t kaimana = idx("act4.ngakanu.opt-give-shark-fin-to-kaimana");
            assert(passage == idx("act2.mastodon-badlands.opt-shrine-of-bones-effigy-near-checkpoint-support-gem-lv2") + 1);
            assert(well == passage + 1 && kaimana == idx("act4.heart-of-the-tribe.return-talk-to-hooded-one") + 1);
            assert(kSteps[kaimana].area == std::string_view("G4_town"));
            // 1.0's second Arastas and Ngakanu are the route's (the first are early visits it skips),
            // and the Water Goddess is in Buried Shrines.
            assert(kSteps[idx("act4.arastas.kill-torvian")].area == std::string_view("G4_8b"));
            assert(kSteps[idx("act4.arastas.enter-excavation")].destination == std::string_view("G4_10"));
            assert(kSteps[idx("act4.the-excavation.sail-to-ngakanu")].destination == std::string_view("G4_11_1b"));
            assert(kSteps[idx("act4.ngakanu.enter-heart-of-the-tribe")].area == std::string_view("G4_11_1b"));
            assert(kSteps[idx("act2.the-heart-of-keth.everburning-cinders")].area == std::string_view("G2_4_3"));
            const size_t rog = idx("act4.kingsmarch-hub.take-boat-charter-from-rog");
            assert(rog == idx("act4.kingsmarch-hub.continue-to-town-talk-to-alva-with-rog") + 1
                   && kSteps[rog].doneFlags[0] == static_cast<int>(RadarQuest::FlagRow("BoatCharterHeld")));
            // Talk steps find NPCs by their game path, which is not always their name.
            assert(std::string_view(kSteps[idx("act4.kingsmarch-hub.talk-to-makoru-on-ship-choose-destination")].globs)
                       .find("BoatCaptainFemale") != std::string_view::npos);
            assert(std::string_view(kSteps[idx("act4.eye-of-hinekora.talk-to-matiki-at-the-well-he-s-at-the-well-not-in-town-click-well")].globs)
                       .find("KaruiElder") != std::string_view::npos);
            assert(kSteps[passage].priority == Priority::Main && kSteps[well].priority == Priority::Main);
            assert(kSteps[kaimana].priority == Priority::Useful && kSteps[kaimana].kind == RadarCampaignData::Kind::Npc);
            Progress side;
            const int fin = static_cast<int>(RadarQuest::FlagRow("Act4MedicineWomanSharkFinTurnedIn"));
            assert(TickFlagged(side, [&](int row) { return row == fin; }));
            assert(Done(side, kaimana) && side.reached == -1);
            Progress abyss;
            const int used = static_cast<int>(RadarQuest::FlagRow("WellOfSoulsUsed"));
            assert(TickFlagged(abyss, [&](int row) { return row == used; }));
            assert(Done(abyss, well) && Done(abyss, passage) && !Done(abyss, idx("act2.mastodon-badlands.enter-the-bone-pits")));
            // Acts 5-6 come from the game's quest objectives: Act 5 opens on the Harbour, where the
            // guide is on it; a step is done by the flags of the quest state after it.
            // Spires of Deshar: the way up from the Path of Mourning, not back to Deshar.
            const auto& spires = kSteps[idx("act2.path-of-mourning.enter-the-spires-of-deshar")];
            assert(std::string_view(spires.destination) == "G2_9_2"
                   && spires.doneFlags[0] == static_cast<int>(RadarQuest::FlagRow("Visited-G2_9_2")));
            // Una's lute and the Final Letter give their books when handed in: side steps, so that doing
            // it early does not pass the route up to there.
            const auto handIn = [&](const char* find, const char* give, const char* held, const char* book) {
                const auto& f = kSteps[idx(find)];
                const auto& g = kSteps[idx(give)];
                const int used = static_cast<int>(RadarQuest::FlagRow(book));
                assert(used >= 0 && f.doneFlags[0] == static_cast<int>(RadarQuest::FlagRow(held)) && !*f.rewards && f.rewardFlag == -1);
                assert(g.priority == Priority::Useful && *g.rewards && g.rewardFlag == used && g.doneFlags[0] == used);
                Progress early;
                assert(TickFlagged(early, [&](int row) { return row == used; }));
                assert(Done(early, idx(give)) && early.reached == -1);
            };
            handIn("act1.ogham-farmlands.open-lute-box", "act1.clearfell-town.give-lute-to-una", "UnaLuteQuestHaveLute",
                   "UnaSkillBookUsed");
            handIn("act2.deshar.find-loot-fallen-dekhara-near-tower-2-skill-points",
                   "act2.the-ardura-caravan.give-final-letter-to-shambrin", "SuicideNoteHeld", "FinalLetterSkillBookUsed");
            // Every main objective of Acts 5-6 leads somewhere: to its own place, or the next one's in its area.
            for (size_t i = 0; i < std::size(kSteps); ++i) {
                const size_t place = PlaceStep(i);
                assert(place >= i && std::string_view(kSteps[place].area) == kSteps[i].area);
                if (kSteps[i].chapter < 5) assert(place == i);
                else if (kSteps[i].priority == Priority::Main && !HasPlace(place))
                    assert(std::string_view(kSteps[i].id) == "act6.a6beast.enter-the-ziggurat-refuge");
            }
            const size_t follow = idx("act5.act5siegeoforiath.follow-cedrus");
            assert(!HasPlace(follow) && PlaceStep(follow) > follow && kSteps[PlaceStep(follow)].priority == Priority::Main);
            assert(EntityGlobs(idx("act5.act5siegeoforiath.search-the-estate-for-busts")) == "KeyBustDispenser");
            assert(EntityGlobs(idx("act5.act5siegeoforiath.reach-the-gate")).empty());
            // A landmark of a Place is not its own: reaching the gate does not take the Gate's mark away.
            {
                Progress gate;
                Tick(gate, "act5.act5siegeoforiath.reach-the-gate");
                assert(FinishedLandmarkNames("G5_10", gate, {}).empty());
            }
            const size_t harbour = idx("act5.act5siegeoforiath.travel-inland");
            const size_t odyg = idx("act5.act5siegeoforiath.defeat-odyg-the-watch-sergeant");
            assert(ChapterHasSteps(5) && ChapterHasSteps(6) && std::string_view(kSteps[harbour].area) == "G5_1");
            assert(harbour == idx("act4.ngakanu.opt-give-shark-fin-to-kaimana") + 1);
            assert(kSteps[odyg].kind == RadarCampaignData::Kind::Boss && kSteps[odyg].priority == Priority::Main);
            Progress landed;
            Advance(landed, in({"G5_1"}));
            assert(Current(landed, all, 1, "G5_1") == static_cast<int>(harbour));
            // Talking to the Wounded Man sets SamuelDyingWords: a character started after it is past it.
            const size_t wounded = idx("act1.riverbank.speak-wounded-man");
            const int samuel = static_cast<int>(RadarQuest::FlagRow("SamuelDyingWords"));
            Progress started;
            assert(kSteps[wounded].doneFlags[0] == samuel);
            assert(TickFlagged(started, [&](int row) { return row == samuel; }) && Done(started, wounded));
            // Renly's gem completes Reaching Clearfell and hands out Treacherous Ground: either one says so.
            const size_t renly = idx("act1.clearfell-town.speak-renly-for-gem");
            const int burrow = static_cast<int>(RadarQuest::FlagRow("MudBurrowerQuestReceived"));
            Progress inTown;
            assert(TickFlagged(inTown, [&](int row) { return row == burrow; }) && Done(inTown, renly));
            assert(!Done(inTown, idx("act1.clearfell-town.enter-clearfell")));
            // Una offers her quest right after Renly.
            const size_t una = idx("act1.clearfell-town.speak-una-for-quest");
            assert(una == renly + 1 && kSteps[una].priority == Priority::Main);
            assert(kSteps[una].doneFlags[0] == static_cast<int>(RadarQuest::FlagRow("TreeOfSoulsQuestReceived")));
            // An "enter" step is done by the area's Visited flag on the route's first way in only: the
            // later trip back into Traitor's Passage has none, or it would tick at once. The route's
            // Ngakanu is the second one (G4_11_1b), entered only after the Excavation.
            const int traitors = static_cast<int>(RadarQuest::FlagRow("Visited-G2_2"));
            assert(kSteps[idx("act2.the-ardura-caravan.travel-to-traitor-s-passage")].doneFlags[0] == traitors);
            assert(kSteps[idx("act2.the-ardura-caravan.travel-to-traitor-s-passage-don-t-enter")].doneFlags[0] == -1);
            assert(kSteps[idx("act4.the-excavation.sail-to-ngakanu")].doneFlags[0] ==
                   static_cast<int>(RadarQuest::FlagRow("Visited-G4_11_1b")));
            // The flag is the area's own: Mawdun Quarry (G2_10_1) sets Visited-G2_10.
            assert(kSteps[idx("act2.the-ardura-caravan.travel-to-mawdun-quarry")].doneFlags[0] ==
                   static_cast<int>(RadarQuest::FlagRow("Visited-G2_10")));
            // A talk anchor ticks the steps before it: Asala's horn talk passes the Titan Grotto.
            const size_t horn = idx("act2.the-ardura-caravan.talk-to-zarka-sekhema-asala");
            Progress desert;
            assert(TickFlagged(desert, [&](int row) { return row == kSteps[horn].doneFlags[0]; }));
            assert(Done(desert, idx("act2.the-titan-grotto.tp-back-to-town")) && !Done(desert, horn + 1));
            Progress oriath;
            assert(TickFlagged(oriath, [&](int row) { return row == kSteps[odyg].doneFlags[0]; }));
            assert(Done(oriath, odyg) && Done(oriath, harbour) && !Done(oriath, odyg + 2));
            // A side quest is skippable apart from its rewards, and is done before the main story
            // leaves its area: the Grand Arena's before the way from the Plaza into the Eternal
            // Pantheon, and Dear Veronica's last talk is the Arena's, not the after-Act-5 one.
            const size_t thrax = idx("act5.act5trarthangladiator.defeat-thrax-cyclops-of-trarthus");
            const size_t book = idx("act5.act5trarthangladiator.use-the-book-of-specialisation");
            assert(kSteps[thrax].priority == Priority::Skippable && kSteps[book].priority == Priority::Useful);
            assert(thrax < idx("act5.act5siegeoforiath.enter-the-eternal-pantheon"));
            assert(kSteps[book].rewardFlag == static_cast<int>(RadarQuest::FlagRow("CyclopsBoss-InterludePart1SkillBookUsed")));
            assert(kSteps[idx("act5.act5trarthangladiator.speak-to-cedrus-again")].doneFlags[0]
                   == static_cast<int>(RadarQuest::FlagRow("Act5GladiatorArenaRewardSeen")));
            // The Water Wheel starts at the Hideaway well, before the Slums; its vial is the life.
            const size_t elwynian = idx("act5.act5waterwheel.speak-to-elwynian");
            assert(std::string_view(kSteps[elwynian].area) == "G5_town");
            assert(elwynian < idx("act5.act5siegeoforiath.enter-the-slums-of-theopolis"));
            const auto& vial = kSteps[idx("act5.act5waterwheel.drink-the-mysterious-vial")];
            assert(std::string_view(vial.rewards) == "+5% Maximum Life"
                   && vial.rewardFlag == static_cast<int>(RadarQuest::FlagRow("WaterWheelVial-TitansHeadUsed")));
            // Rafe in the Undercroft gives the Den and the Crypt, all before the Cradle.
            const size_t rafe = idx("act5.act5undercroftrafe.find-the-deranged-man");
            const size_t den = idx("act5.act5denofpleasure.locate-the-den-of-pleasure");
            const size_t crypt = idx("act5.act5blightedgraveyard.travel-to-the-blighted-crypt");
            assert(rafe < den && den < crypt && crypt < idx("act5.act5siegeoforiath.enter-the-cradle-of-the-nine"));
            // Rewards are the game's bonus passives, each with the flag of its own passive.
            assert(kSteps[idx("act1.clearfell.defeat-beira")].rewardFlag == static_cast<int>(RadarQuest::FlagRow("CroneDropUsed")));
            assert(kSteps[idx("act1.freythorn.defeat-king-in-mists")].rewardFlag
                   == static_cast<int>(RadarQuest::FlagRow("SpiritDraught1Used")));
            // A count is one step; Act 6's Dreams are freed while finding a way into Oriana's.
            assert(std::count_if(std::begin(kSteps), std::end(kSteps), [](const auto& s) {
                       return std::string_view(s.text) == "Search the Estate for Busts"; }) == 1);
            const size_t asala = idx("act6.a6asala.enter-asala-s-dream");
            assert(asala == idx("act6.a6beast.find-a-way-to-access-oriana-s-dream") + 1);
            assert(idx("act6.a6tavakai.speak-to-tavakai") < idx("act6.a6beast.enter-oriana-s-dream"));
            // The last two points are Doryani's book in the Ziggurat Refuge, not the Beast's drop.
            const size_t last = idx("act6.a6beast.use-the-book-of-specialisation");
            assert(last == n - 1 && std::string_view(kSteps[last].area) == "G_Endgame_Town");
            assert(kSteps[last].rewardFlag == static_cast<int>(RadarQuest::FlagRow("BeastKilled-InterludeFinalSkillBookUsed")));
            assert(!*kSteps[idx("act6.a6beast.defeat-the-beast")].rewards);
            // Every quest skill point is counted from the flag of its own book or quest item.
            for (const auto& s : kSteps) {
                RewardTotals one;
                if (AddPermanent(s.rewards, one) && one.QuestPoints() > 0) assert(s.rewardFlag >= 0);
            }
            assert(kSteps[idx("act4.trial-of-the-ancestors.talk-to-navali-and-hinekora-2-skill-points")].rewardFlag
                   == static_cast<int>(RadarQuest::FlagRow("A4Tattoo4Used")));
            // The optional places of Acts 5-6: a known reward is worth going for, random loot is
            // skippable; each is marked in its own area, and the mark goes with the quest flag.
            {
                TargetDatabase db;
                db.Load(pluginDir);
                int loot = 0;
                for (const auto& s : kSteps) {
                    if (std::string_view(s.id).find(".loot.") == std::string_view::npos) continue;
                    ++loot;
                    assert(s.priority == (*s.rewards ? Priority::Useful : Priority::Skippable));
                    RewardTotals one;
                    assert(!AddPermanent(s.rewards, one));  // nothing permanent among them
                    if (!*s.label) continue;
                    const auto marks = db.GetTargetsForArea(s.area, s.area);
                    const auto mark = std::find_if(marks.begin(), marks.end(), [&](const auto* t) { return NameMatch(t->name, s.label) == 2; });
                    assert(mark != marks.end());
                    if (s.doneFlags[0] < 0) continue;  // the Flaunted Wealth: ticked by hand
                    assert(LandmarkPathEnds(s.area, (*mark)->name));
                    Progress p;
                    assert(!NamesAny((*mark)->name, FinishedLandmarkNames(s.area, p, {})));
                    assert(TickFlagged(p, [&](int row) { return row == s.doneFlags[0]; }));
                    assert(NamesAny((*mark)->name, FinishedLandmarkNames(s.area, p, {})));
                }
                assert(loot == 50);
                assert(idx("act5.loot.the-fair-marylene") == idx("act5.loot.naval-boatshed") + 1);
                assert(idx("act5.loot.the-fair-marylene") < static_cast<int>(odyg));
                assert(idx("act6.loot.court-of-sacred-waters") < idx("act6.a6asala.defeat-asala-the-divine-sekhema"));
            }
            // Asala's Ambition is not Asala.
            assert(NameMatch("Asala's Ambition", "Asala") == 0 && NameMatch("Asala, the Divine Sekhema", "Asala") == 1);
            assert(NameMatch("Clearfell Encampment", "Encampment") == 1);
            assert(NameMatch("The Executioner (Executioner's Block)", "The Executioner") == 2);
            // A character in maps: the Beast's flag puts the whole campaign behind it.
            Progress maps;
            const size_t beast = idx("act6.a6beast.defeat-the-beast");
            assert(TickFlagged(maps, [&](int row) { return row == kSteps[beast].doneFlags[0]; }));
            for (const char* id : {"act4.heart-of-the-tribe.kill-tavakai-final-act-4-boss-talk-to-him",
                                   "act5.act5siegeoforiath.defeat-lumerius-the-saviour", "act6.a6asala.speak-to-asala"})
                assert(Done(maps, idx(id)));
        }
        // "TP back to start of zone" leads to Zarka, in the same area; a step that is not an
        // instruction leads nowhere.
        assert(InstructionLeadsTo(idx("act2.vastiri-outskirts.tp-back-to-start-of-zone"))
               == static_cast<int>(idx("act2.vastiri-outskirts.talk-to-zarka-uncut-skill-gem-lv5")));
        assert(InstructionLeadsTo(idx("act2.vastiri-outskirts.kill-rathbreaker")) == -1);
        assert(InstructionLeadsTo(idx("act2.the-ardura-caravan.enter-halani-gates")) == -1);  // Asala is near before
        // A going instruction is followed once the character is where the next step is: back in town
        // (or a hideout) after "Return to Clearfell Encampment", in the Grelwood after "Travel to The
        // Grelwood". Handing in the Spear looks past the TP after it. One that stays in its area
        // ("Back to Caravan") or is no instruction goes nowhere.
        {
            const size_t rustTown = idx("act1.red-vale.return-to-town");
            assert(InstructionGoesTo(rustTown) == "G1_town");
            assert(InstructionFollowed(rustTown, "G1_town", true));
            assert(InstructionFollowed(rustTown, "HideoutShoreline", true));
            assert(!InstructionFollowed(rustTown, "G1_5", false) && !InstructionFollowed(rustTown, "G1_4", false));
            assert(InstructionGoesTo(idx("act1.clearfell-town.travel-grelwood")) == "G1_4");
            assert(InstructionFollowed(idx("act1.clearfell-town.travel-grelwood"), "G1_4", false));
            assert(!InstructionFollowed(idx("act1.clearfell-town.travel-grelwood"), "G1_town", true));
            assert(InstructionGoesTo(idx("act3.azak-bog.return-ignagduk-s-ghastly-spear-to-servi-in-town-charm-choice-of-3"))
                   == "G3_town");
            assert(InstructionGoesTo(idx("act4.volcanic-warrens.tp-to-kingsmarch")) == "G4_town");  // the step names it
            assert(InstructionGoesTo(idx("act2.the-ardura-caravan.back-to-caravan")).empty());
            assert(InstructionGoesTo(idx("act1.red-vale.defeat-rust-king")).empty());
            assert(InstructionGoesTo(idx("act2.the-ardura-caravan.talk-to-sekhema-asala-part-2")).empty());
        }
        // A waypoint step is done once the character has been at that waypoint.
        {
            Progress wp;
            const size_t grelwoodWp = idx("act1.grelwood.activate-waypoint");
            assert(!Done(wp, grelwoodWp));
            wp.waypoints.push_back("G1_4");
            assert(Done(wp, grelwoodWp));
        }
        Progress townOnly;
        assert(!AdvancePast(townOnly, [](std::string_view a) { return a == "G1_town"; }));
    }
    assert((RouteAreas("G1_town", "G1_4") == std::vector<std::string>{"G1_2", "G1_4"}));
    // A talk step names its NPC by game path (NPCs.csv), so the guide can lead to Zarka in town;
    // one NPC with no path of its own (Farrow) is matched by name inside the path.
    {
        const auto& zarka = kSteps[idx("act2.the-ardura-caravan.talk-to-zarka")];
        assert(zarka.kind == RadarCampaignData::Kind::Npc && std::string_view(zarka.label) == "Zarka");
        const auto matches = [](std::string_view globs, std::string_view path) {
            while (!globs.empty()) {
                const size_t bar = globs.find('|');
                if (RadarData::MatchesRuleTerm(path, globs.substr(0, bar))) return true;
                globs = bar == std::string_view::npos ? std::string_view{} : globs.substr(bar + 1);
            }
            return false;
        };
        assert(matches(zarka.globs, "Metadata/NPC/Four_Act2/MarakethMystic@60"));
        assert(!matches(zarka.globs, "Metadata/NPC/Four_Act2/MarakethTrader"));  // Shambrin
        const auto& farrow = kSteps[idx("act4.kingsmarch-hub.talk-to-farrow")];
        assert(matches(farrow.globs, "Metadata/NPC/League/Expedition/FarrowTown_Sitting_Kingsmarch"));
    }

    // Detail levels: the main story only, also reward steps (the default), everything.
    {
        int useful = -1, gray2 = -1;
        for (size_t i = 0; i < std::size(kSteps); ++i) {
            if (useful < 0 && kSteps[i].priority == Priority::Useful) useful = static_cast<int>(i);
            if (gray2 < 0 && kSteps[i].priority == Priority::Skippable) gray2 = static_cast<int>(i);
        }
        assert(!Shown(useful, all, kMainOnly) && Shown(useful, all, kWithRewards) && Shown(useful, all, kEverything));
        assert(!Shown(gray2, all, kWithRewards) && Shown(gray2, all, kEverything) && Shown(town, all, kMainOnly));
        Progress fresh2;
        for (int i = 0, c = Current(fresh2, all, kMainOnly); c >= 0 && i < 40; ++i, c = Current(fresh2, all, kMainOnly)) {
            assert(kSteps[c].priority == Priority::Main);
            fresh2.ticked.push_back(kSteps[c].id);
        }
    }

    // Permanent rewards are summed from the reward text; gems and items are not permanent.
    {
        RewardTotals t;
        assert(AddPermanent("+2 Skill Points, Spirit Gem Lv4", t) && t.skillPoints == 2);
        assert(AddPermanent("+30 Spirit, Uncut Spirit Gem Lv10", t) && t.spirit == 30);
        assert(AddPermanent("+10% Cold Resistance", t) && t.res[1] == 10 && AddPermanent("+10% Fire Res", t) && t.res[0] == 10);
        assert(!AddPermanent("+5% Fire/Cold/Lightning Res", t) && t.res[0] == 10 && t.res[2] == 0);
        assert(AddPermanent("+20 Maximum Life", t) && t.life == 20 && AddPermanent("+5% Maximum Life", t) && t.lifePct == 5);
        assert(AddPermanent("+2 Weapon Set Skill Points", t) && t.weaponSetPoints == 2 && t.skillPoints == 2);
        assert(AddPermanent("2nd Ascendancy", t) && AddPermanent("2nd Ascendancy", t) && t.AscendancyCount() == 1);
        assert(AddPermanent("+1 Charm Slot + choose buff", t) && t.charmSlots == 1);
        assert(!AddPermanent("Support Gem Lv1, Artificer's Orb", t) && !AddPermanent("", t));
        // A choice is none of its options.
        assert(!AddPermanent("+25% Stun Threshold or +25% Mana Regeneration Rate", t));
        RewardTotals got, everything;
        SumRewards(Progress{}, -1, got, everything);
        assert(got.QuestPoints() == 0 && everything.QuestPoints() == 24);  // 4 per act in Acts 1-4, 8 in Acts 5-6
        assert(everything.spirit == 100 && everything.AscendancyCount() == 2);
        Progress act1Done;
        for (size_t i = 0; i < std::size(kSteps); ++i)
            if (kSteps[i].chapter == 0) act1Done.ticked.push_back(kSteps[i].id);
        RewardTotals got1, all1;
        SumRewards(act1Done, 0, got1, all1);
        assert(got1.QuestPoints() == 4 && all1.QuestPoints() == 4 && got1.spirit == 30 && got1.life == 20 && got1.res[1] == 10);

        // With the quest flags readable, a reward with a reward flag counts by its flag alone (taken
        // whether or not the step is done; not taken just because the step is done); the rest by step.
        {
            const int crowbell = kSteps[idx("act1.hunting-grounds.defeat-crowbell")].rewardFlag;
            const int trial1 = kSteps[idx("act2.trial-of-the-sekhemas.1st-ascendancy")].rewardFlag;
            const size_t medallion = idx("act2.valley-of-the-titans.find-medallion-relic-altar-place-both-relics-1-charm-slot-choose-buff");
            assert(crowbell >= 0 && trial1 >= 0 && kSteps[medallion].rewardFlag < 0);
            int mapped = 0;
            for (const auto& st : kSteps) mapped += st.rewardFlag >= 0;
            assert(mapped == 27);  // 6 of them in Acts 5-6
            const std::set<int> set = {crowbell, trial1};
            const std::function<bool(int)> flagged = [&](int row) { return set.count(row) > 0; };
            RewardTotals flagGot, flagAll;
            SumRewards(Progress{}, -1, flagGot, flagAll, flagged);
            assert(flagGot.QuestPoints() == 2 && flagGot.AscendancyCount() == 1 && flagGot.spirit == 0);
            RewardTotals act1Got, act1All;
            SumRewards(act1Done, 0, act1Got, act1All, [](int) { return false; });
            assert(act1Got.QuestPoints() == 0 && act1Got.spirit == 0 && act1Got.life == 0);  // every Act 1 reward has its flag
            Progress medallionDone;
            medallionDone.ticked.push_back(kSteps[medallion].id);
            RewardTotals stepGot, stepAll;
            SumRewards(medallionDone, 1, stepGot, stepAll, [](int) { return false; });
            assert(stepGot.charmSlots == 1);  // no flag of its own: by step
            RewardTotals noLogGot, noLogAll;
            SumRewards(act1Done, 0, noLogGot, noLogAll);  // no quest log: by step, as before
            assert(noLogGot.QuestPoints() == 4);
            // Each tattoo counts its own resistance, and only once that resistance tattoo is used.
            const int coldTattoo = static_cast<int>(RadarQuest::FlagRow("Tattoo2_2Used"));
            assert(kSteps[idx("act4.halls-of-the-dead.tasalio-s-test-tattoo")].rewardFlag == coldTattoo);
            RewardTotals act4Got, act4All;
            SumRewards(Progress{}, 3, act4Got, act4All, [&](int row) { return row == coldTattoo; });
            assert(act4All.res[0] == 5 && act4All.res[1] == 5 && act4All.res[2] == 5);
            assert(act4Got.res[0] == 0 && act4Got.res[1] == 5 && act4Got.res[2] == 0);
            // The Strength tattoo used instead: the fire resistance is no longer there to get.
            const int strengthTattoo = static_cast<int>(RadarQuest::FlagRow("Tattoo3Used"));
            const size_t ngamahu = idx("act4.halls-of-the-dead.ngamahu-s-test-tattoo");
            assert(kSteps[ngamahu].missedFlag == strengthTattoo && !RewardMissed(ngamahu, {}));
            RewardTotals strGot, strAll;
            SumRewards(Progress{}, 3, strGot, strAll, [&](int row) { return row == coldTattoo || row == strengthTattoo; });
            assert(RewardMissed(ngamahu, [&](int row) { return row == strengthTattoo; }));
            assert(strAll.res[0] == 0 && strAll.res[1] == 5 && strGot.res[1] == 5 && strAll.res[2] == 5);
        }

        // An old "show skippable steps" setting becomes Everything; the default is with rewards.
        WriteRaw(pluginDir / "config" / "settings.json", R"({"CampaignShowSkippable": true})");
        RadarConfig oldCfg;
        oldCfg.Load(pluginDir);
        assert(oldCfg.CampaignDetail == kEverything && RadarConfig{}.CampaignDetail == kWithRewards);
        // Old settings chose among Acts 1-4 and the Interludes: Acts 5 and 6 start shown; saved
        // again, the choice of all seven stays as made.
        WriteRaw(pluginDir / "config" / "settings.json", R"({"CampaignChapters": 15})");
        RadarConfig acts;
        acts.Load(pluginDir);
        assert(acts.CampaignChapters == (15 | 1 << 5 | 1 << 6) && RadarConfig{}.CampaignChapters == static_cast<int>(kAllChapters));
        WriteRaw(pluginDir / "config" / "settings.json", R"({"CampaignActs": 15, "CampaignChapters": 31})");
        acts.Load(pluginDir);
        assert(acts.CampaignChapters == 15);
        assert(std::string_view(kChapterNames[kChapterOrder[4]]) == "Act 5");
        WriteRaw(pluginDir / "config" / "settings.json", R"({"CampaignDetail": 0, "CampaignShowSkippable": true})");
        RadarConfig newCfg;
        newCfg.Load(pluginDir);
        assert(newCfg.CampaignDetail == kMainOnly);
        assert(FullXpBand(1) == 3 && FullXpBand(16) == 4 && FullXpBand(60) == 6);
        assert(XpOffBy(12, 14) == 0 && XpOffBy(20, 14) == 2 && XpOffBy(10, 15) == -2 && XpOffBy(17, 13) == 0);
    }

    // The 0.5.5 route (domistae 66eb88d): the Torn Maps are required, Runes of Aldur's Act 1 and
    // Act 3 Farrow steps are gone, and zones carry their visual cue. 1.0 drops the Interludes.
    {
        const auto has = [&](std::string_view id) {
            return std::any_of(std::begin(kSteps), std::end(kSteps), [&](const auto& st) { return id == st.id; });
        };
        assert(!has("act1.clearfell.speak-farrow") && !has("act3.azak-bog.runes-of-aldur-runeseeker"));
        assert(!has("act4.heart-of-the-tribe.unlocks-interludes"));
        assert(kSteps[idx("act4.kedge-bay-map.opt-dead-man-s-chest-smuggler-s-stash-torn-map-4-in-total")].priority == Priority::Main);
        assert(kSteps[idx("act1.hunting-grounds.speak-delwyn")].priority == Priority::Skippable);
        const auto* grelwood = FindArea("G1_4");
        assert(grelwood && std::string_view(grelwood->tip).find("Tree of Souls") != std::string_view::npos);
        assert(!*FindArea("G1_1")->tip);
    }

    // Per-character progress survives a save; a broken file loads as nothing, not a crash.
    p.waypoints = {"G1_town", "G1_4"};
    inter.parts["interlude-5.2"] = 3;  // saved before 1.0
    std::map<std::string, Progress> all2{{"Torx", p}, {"Alt", inter}};
    assert(Save(pluginDir, all2));
    const auto back = Load(pluginDir);
    assert(back.at("Torx").reached == p.reached && back.at("Alt").parts == inter.parts);
    assert(back.at("Torx").ticked == p.ticked && back.at("Torx").waypoints == p.waypoints);
    WriteRaw(PathFor(pluginDir), "{ \"Characters\": { \"Torx\": [");
    assert(Load(pluginDir).empty());
}

int main() {
    const auto dir = fs::temp_directory_path() / "altradar_self_test";
    fs::remove_all(dir);
    fs::create_directories(dir);

    TestPathMatcher();
    TestEntityLandmarkPatterns();
    TestFarEntityScan();
    TestSpentWisps();
    TestRiverbankTargets();
    TestPathDismissals();
    TestCampaignErrands();
    TestLoneSquare();
    TestBreachTiles();
    TestMapContent();
    TestMapDecor();
    TestOffsetRepair();
    TestLabelSpots();
    TestIncursion();
    TestHeading();
    TestFarChestKeeping();
    TestExpeditionData();
    TestExpeditionMemory();
    TestSnipeTiming();
    TestSnipeMemoryFinder();
    TestSnipeGameWindow();
    TestExpeditionPlan();
    TestMonolithChoice();
    TestEncounterState();
    TestAzmeriSpiritRules();
    TestSpiritNames();
    TestWriteFileAtomic(dir);
    TestBrokenUserTargetsAreKept(dir / "plugin1");
    TestBrokenSettingsAreKept(dir / "plugin2");
    TestBrokenIconsAreKept(dir / "plugin3");
    TestPathSettingsSaved(dir / "plugin11");
    TestUniqueStrongboxDefaults();
    TestStockRuleOrder();
    TestRuleGroups();
    TestAreaCensus();
    TestRadarStatus();
    TestChestPathsReachTheRightRule();
    TestDisplayRulesUpgrade(dir / "plugin4");
    TestRestoreDefaultsKeepsUserRules(dir / "plugin15");
    TestSelectRoomTargets();
    TestRoomTargetStore(dir / "plugin5");
    TestRoomTargetsMoveOutOfUserJson(dir / "plugin6");
    TestIgnoreList(dir / "plugin7");
    TestGlobalUserLandmark(dir / "plugin8");
    TestBuiltInAreasFillGaps(dir / "plugin19");
    TestUneditedActsRefreshed(dir / "plugin20");
    TestWispKinds();
    TestAzmeriSpirits();
    TestPathField();
    TestPathService();
    TestDrawPathSaved(dir / "plugin10");
    TestPathArrows();
    TestWispRoute();
    TestWalkableMask();
    TestQuestLog();
    TestCampaignGuide(dir / "plugin12");
    TestUiPanels(dir / "plugin13");
    TestPresets(dir / "plugin14");
    TestDebounce();
    TestLogRotation(dir);
    TestVersionAgrees();
    TestHotkeys(dir / "plugin16");
    TestIdentifyShortcut();
    TestValuableDrops(dir / "plugin17");
    TestOffsetFinder(dir / "plugin18");
    TestOffsetLibrary();
    TestOffsetChecks();
    TestActionChecks();
    TestUiAutofind();
    TestOffsetToolsOnGarbage();
    TestExitDestination();
    TestWildwoodRoomTargets(dir / "plugin9");

    fs::remove_all(dir);
    std::puts("AltRadar self-test: all checks passed");
    return 0;
}
