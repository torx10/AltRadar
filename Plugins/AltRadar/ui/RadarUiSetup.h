#pragma once

// Setup tab: hotkeys, presets, resets and the Diagnostics card (diagnostic report, frame times,
// quest log reader with its memory compare, game panels).

#include "data/ActionChecks.h"
#include "data/UiAutofind.h"
#include "data/OffsetChecks.h"
#include "data/OffsetFinder.h"
#include "data/OffsetLibrary.h"
#include "ui/RadarUiHotkeys.h"
#include "ui/RadarUiLeagues.h"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace RadarUi {

// Which large game panels are open, by control name: to learn the name of a panel (the waypoint
// map) that ground paths should hide under. Captured in DrawUI a few seconds after the button, so
// the panel can be opened meanwhile.
struct PanelCapture {
    std::chrono::steady_clock::time_point due{};
    bool pending = false;
    bool baselinePending = false;     // the frame after the button: what is open before the panel
    std::vector<std::string> before;  // control names visible then
    std::vector<std::string> lines;
};
inline PanelCapture& UiPanelCapture() {
    static PanelCapture capture;
    return capture;
}

struct PanelSeen {
    std::string name;
    int depth;
    float share;  // of the screen
};

// The visible named UI elements covering 25%+ of the screen, walked as the hide checks walk.
inline std::vector<PanelSeen> LargeVisiblePanels(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap) {
    std::vector<PanelSeen> out;
    const float screen = static_cast<float>(snap.ScreenWidth) * static_cast<float>(snap.ScreenHeight);
    if (screen <= 0.f) return out;
    UiBlockerDetector::ForEachVisibleNamed(ctx, 0, 10, [&](uintptr_t addr, int depth, const std::string& name) {
        float x = 0, y = 0, w = 0, h = 0;
        if (ctx->Ui.ComputeScreenRect(addr, x, y, w, h) && w * h >= 0.25f * screen) out.push_back({name, depth, w * h / screen});
        return out.size() < 60;
    });
    return out;
}

inline void RunPanelCapture(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap) {
    auto& cap = UiPanelCapture();
    if (!ctx) return;
    if (cap.baselinePending) {
        cap.baselinePending = false;
        cap.before.clear();
        for (const auto& p : LargeVisiblePanels(ctx, snap)) cap.before.push_back(p.name);
    }
    if (!cap.pending || std::chrono::steady_clock::now() < cap.due) return;
    cap.pending = false;
    cap.lines.clear();
    for (const auto& p : LargeVisiblePanels(ctx, snap)) {
        const bool fresh = std::find(cap.before.begin(), cap.before.end(), p.name) == cap.before.end();
        char line[200];
        std::snprintf(line, sizeof(line), "%*s%s  (%.0f%% of the screen, depth %d)%s", p.depth * 2, "", p.name.c_str(),
                      100.f * p.share, p.depth, fresh ? "  NEW" : "");
        cap.lines.emplace_back(line);
    }
    if (cap.lines.empty()) cap.lines.emplace_back("(no large named panel visible)");
}

// DEBUG: the quest flags read from game memory (data/QuestLog.h), to check the reader against
// the game before anything relies on it.
// DEBUG (data/MemoryDiff.h): snapshot before, a quiet snapshot 2 s later (taken in DrawUI, so
// closing the menu does not delay it), then compare after doing something in game.
struct MemDiffTool {
    RadarQuest::MemSnapshot before, idle;
    bool idlePending = false;
    std::chrono::steady_clock::time_point idleDue{};
    std::vector<std::string> lines;
    bool compared = false;
};
inline MemDiffTool& UiMemDiff() {
    static MemDiffTool tool;
    return tool;
}
inline void RunMemDiffIdle(PluginSDK::Context* ctx, const RadarRender::RadarOverlay& overlay) {
    auto& tool = UiMemDiff();
    if (!tool.idlePending || !ctx || std::chrono::steady_clock::now() < tool.idleDue) return;
    tool.idlePending = false;
    tool.idle = RadarQuest::TakeSnapshot([ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); },
                                         overlay.questLog.Get().last);
}

inline const char* QuestActName(int act, char (&buf)[16]) {
    if (act == 0) return "Other";
    if (act == 10) return "Endgame";
    std::snprintf(buf, sizeof(buf), "Act %d", act);
    return buf;
}

inline std::vector<RadarQuest::ListCandidate>& QuestListScan() {
    static std::vector<RadarQuest::ListCandidate> scan;  // the last scan, debug only
    return scan;
}

inline std::string QuestLogReport(const RadarQuest::QuestLogReader::State& st) {
    using namespace RadarQuest;
    std::string out = "AltRadar quest log (debug)\n";
    char line[256];
    std::snprintf(line, sizeof(line), "status: %s%s%s\n", StatusName(st.last.status), st.last.why.empty() ? "" : " - ",
                  st.last.why.c_str());
    out += line;
    const auto& o = st.offsets;
    std::snprintf(line, sizeof(line),
                  "offsets%s: derefs %d, InGameState +0x%X, AreaInstance +0x%X, ServerData +0x%X, owner +0x%X, set +0x%X, "
                  "records +0x%X\n",
                  st.corrected ? " (corrected)" : "", o.rootDerefs, o.inGameState, o.areaInstance, o.serverData,
                  o.flagOwner, o.flagSet, o.records);
    out += line;
    for (size_t i = 0; i < st.last.hops.size() && i < std::size(kHopNames); ++i) {
        std::snprintf(line, sizeof(line), "  %-14s 0x%llX\n", kHopNames[i], static_cast<unsigned long long>(st.last.hops[i]));
        out += line;
    }
    std::snprintf(line, sizeof(line), "records %zu, flags set %zu, unknown %zu, lost since last read %zu\n", st.last.records,
                  st.rows.size(), st.last.unknownRows, st.cleared);
    out += line;
    for (const char* id : {"Visited-G1_1", "CompletedSkillGemTutorial", "CompletedLifeFlaskTutorial", "EnteredHideout"}) {
        const uint32_t row = FlagRow(id);
        std::snprintf(line, sizeof(line), "  %s (row %u): %s\n", id, row, HasRow(st.rows, row) ? "set" : "not set");
        out += line;
    }
    for (const auto& q : QuestProgress(st.rows)) {
        if (q.current < 0 || q.complete) continue;
        const auto& quest = RadarQuestData::kQuests[q.quest];
        const auto& state = RadarQuestData::kStates[q.current];
        std::snprintf(line, sizeof(line), "  [act %d] %s: %s (order %d, %d holding)%s\n", quest.act, quest.name,
                      *state.message ? state.message : state.text, state.order, q.holding, q.uncertain ? " (?)" : "");
        out += line;
    }
    out += "flags:";
    for (uint32_t row : st.rows) out += " " + std::to_string(row);
    out += "\n";
    for (const auto& c : QuestListScan()) {
        std::snprintf(line, sizeof(line), "list %s+0x%X x%d: %zu values, %zu known%s:", c.where, c.offset, c.elementSize,
                      c.count, c.known, c.has4026 ? ", has 4026" : "");
        out += line;
        for (uint32_t v : c.sample) out += " " + std::to_string(v);
        out += "\n";
    }
    return out;
}

// The far scan's state in a few lines, for the Diagnostics section and the report.
inline std::vector<std::string> FarScanSummary(const RadarFar::FarEntityScanner& scan) {
    std::vector<std::string> out;
    char line[400];
    std::snprintf(line, sizeof(line), "chests and rares %s, wisp deposits %s, campaign target %s, walking now %s, "
                  "passes this area %d, entities from it %zu", scan.GetKinds().others ? "yes" : "no",
                  scan.GetKinds().wisps ? "yes" : "no", scan.GetKinds().targets.empty() ? "no" : "yes",
                  scan.Active() ? "yes" : "no", scan.PassesInArea(), scan.Results().size());
    out.push_back(line);
    const auto& l = scan.Last();
    if (l.ended.empty()) return out;
    std::snprintf(line, sizeof(line), "last pass: %s", l.ended.c_str());
    out.push_back(line);
    std::snprintf(line, sizeof(line), "  %zu nodes, %zu of them decorations, %zu entities read", l.nodes, l.decorations,
                  l.entities);
    out.push_back(line);
    std::snprintf(line, sizeof(line), "  kept %zu chests, %zu shrines, %zu rare or unique monsters, %zu landmarks, "
                  "%zu wisp deposits; %zu of them the campaign step's target", l.chests, l.shrines, l.monsters,
                  l.landmarks, l.wisps, l.targets);
    out.push_back(line);
    std::snprintf(line, sizeof(line), "  %.1f ms over %d frames (%.2f ms a frame), %zu memory reads", l.ms, l.frames,
                  l.frames ? l.ms / l.frames : 0.0, l.reads);
    out.push_back(line);
    return out;
}

// What the plugin's own memory offsets are proven to be (data/OffsetRepair.h), a row each.
inline std::vector<std::string> OffsetRepairSummary(const RadarRepair::OffsetRepair& repair, bool on) {
    if (!on) return {"not checked: the published offsets are used as they are"};
    std::vector<std::string> out{"rounds " + std::to_string(repair.Rounds())};
    for (size_t i = 0; i < RadarRepair::kFieldCount; ++i) {
        const auto f = static_cast<RadarRepair::Field>(i);
        out.push_back("  " + std::string(RadarRepair::kFieldNames[i]) + ": " + RadarRepair::kStateNames[static_cast<size_t>(repair.Get(f))]
                      + " (" + repair.Describe(f) + ")");
    }
    return out;
}

inline void DrawFarScanDiagnostics(const RadarRender::RadarOverlay& overlay) {
    using namespace PluginUi;
    for (const auto& row : FarScanSummary(overlay.farScan)) ImGui::TextDisabled("%s", row.c_str());
    const auto& found = overlay.farScan.Results();
    if (found.empty()) return;
    if (Disclosure("What it found", "diagFarList")) {
        for (size_t i = 0; i < found.size() && i < 40; ++i) {
            const auto& f = found[i];
            const char* kind = f.kind == RadarFar::Kind::Chest     ? "chest"
                               : f.kind == RadarFar::Kind::Shrine  ? "shrine"
                               : f.kind == RadarFar::Kind::Monster ? (f.rarity >= 3 ? "unique" : "rare")
                               : f.kind == RadarFar::Kind::Wisp    ? "wisp"
                                                                   : "landmark";
            ImGui::TextDisabled("%-8s %s", kind, RadarData::NarrowPath(f.path).c_str());
        }
        if (found.size() > 40) ImGui::TextDisabled("... and %zu more", found.size() - 40);
    }
}

inline void DrawQuestLogDiagnostics(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay,
                                    PluginSDK::Context* ctx) {
    using namespace RadarQuest;
    PluginUi::Hint("Reads your character's quest flags from game memory: read-only, once a second, through "
                   "POE2Fixer's guarded reads. The memory layout is borrowed from community projects (immo-poe, "
                   "GameHelper2) and can stop matching after a game patch; this shows when it does. The campaign "
                   "guide's \"Follow the quest log\" uses the same reader.");
    PluginUi::Check("Show what the reader sees", "questLogDebug", &cfg.QuestLogDebug,
                    "Also reads the flags when the campaign guide does not, and shows the quests below.");
    if (!cfg.QuestLogDebug) return;
    const auto& st = overlay.questLog.Get();
    const bool ok = st.last.status == ReadStatus::Ok;

    const PluginUi::Palette pal = PluginUi::Colors();
    const ImVec4 good = pal.Success, bad = pal.Error;
    ImGui::TextUnformatted("Status:");
    ImGui::SameLine();
    PluginUi::StatusPill(StatusName(st.last.status), ToU32(ok ? good : bad));
    if (!st.last.why.empty()) ImGui::TextWrapped("%s", st.last.why.c_str());
    if (!ok && st.any) ImGui::TextDisabled("Showing the last good read.");
    if (st.corrected) ImGui::TextColored(pal.Warning, "Offsets corrected from the expected ones (see below).");
    if (st.cleared > 0)
        ImGui::TextColored(bad, "%zu flag(s) disappeared since the read before: checking the offsets again.", st.cleared);
    ImGui::Text("Character: %s | records %zu | flags set %zu", st.character.empty() ? "?" : st.character.c_str(),
                st.last.records, st.rows.size());
    if (st.last.unknownRows > 0)
        ImGui::TextDisabled("%zu flag(s) past AltRadar's quest table (the game is newer than its data).", st.last.unknownRows);
    if (PluginUi::SubtleButton(ICON_FA_COPY "  Copy report")) ImGui::SetClipboardText(QuestLogReport(st).c_str());
    PluginUi::Tip("Copies the status, offsets, check flags and quests in progress, to paste.");

    if (ImGui::TreeNode("Offsets and pointer chain")) {
        const auto& o = st.offsets;
        ImGui::Text("Root dereferences %d | InGameState +0x%X | AreaInstance +0x%X | ServerData +0x%X", o.rootDerefs,
                    o.inGameState, o.areaInstance, o.serverData);
        ImGui::Text("QuestFlagOwner +0x%X | QuestFlagSet +0x%X | records +0x%X", o.flagOwner, o.flagSet, o.records);
        for (size_t i = 0; i < std::size(kHopNames); ++i) {
            if (i < st.last.hops.size())
                ImGui::Text("  %-14s 0x%llX", kHopNames[i], static_cast<unsigned long long>(st.last.hops[i]));
            else
                ImGui::TextDisabled("  %-14s -", kHopNames[i]);
        }
        ImGui::TreePop();
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Check flags");
    PluginUi::Tip("Visited-G1_1 is set on any character (everyone starts in The Riverbank); the two tutorial flags\n"
                  "after the first skill gem and flask; EnteredHideout once you have visited a hideout. Set means the\n"
                  "read lines up with the game's flag table.");
    for (const char* id : {"Visited-G1_1", "CompletedSkillGemTutorial", "CompletedLifeFlaskTutorial", "EnteredHideout"}) {
        const bool set = overlay.questLog.Has(FlagRow(id));
        ImGui::TextColored(set ? good : pal.TextDisabled, "%s %s", set ? ICON_FA_CHECK : "-", id);
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Quests");
    static int show = 0;  // 0 in progress, 1 completed, 2 all
    ImGui::RadioButton("In progress", &show, 0);
    ImGui::SameLine();
    ImGui::RadioButton("Completed", &show, 1);
    ImGui::SameLine();
    ImGui::RadioButton("All", &show, 2);
    if (st.rows.empty()) {
        ImGui::TextDisabled("No flags read yet.");
    } else if (ImGui::BeginTable("QuestLogQuests", 3,
                                 ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY,
                                 ImVec2(0.f, ImGui::GetTextLineHeightWithSpacing() * 16.f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Act", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 4.5f);
        ImGui::TableSetupColumn("Quest");
        ImGui::TableSetupColumn("Current step");
        ImGui::TableHeadersRow();
        for (const auto& q : QuestProgress(st.rows)) {
            const auto& quest = RadarQuestData::kQuests[q.quest];
            if (std::strncmp(quest.name, "[DNT", 4) == 0) continue;  // unused in the game
            const bool inProgress = q.current >= 0 && !q.complete;
            if ((show == 0 && !inProgress) || (show == 1 && !q.complete)) continue;
            char act[16];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(QuestActName(quest.act, act));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(*quest.name ? quest.name : quest.id);
            ImGui::TableNextColumn();
            if (q.current < 0) {
                ImGui::TextDisabled("not started");
                continue;
            }
            const auto& state = RadarQuestData::kStates[q.current];
            ImGui::TextUnformatted(q.complete ? "Complete" : (*state.message ? state.message : state.text));
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s\n\nOrder %d, %d step(s) holding", state.text, state.order, q.holding);
            if (q.uncertain) {
                ImGui::SameLine();
                ImGui::TextDisabled("(?)");
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("This quest has steps with conditions outside the quest flags, which AltRadar\n"
                                      "cannot read yet: it may be further along than shown, or complete.");
            }
        }
        ImGui::EndTable();
    }

    if (ImGui::TreeNode("Find where the game keeps something")) {
        auto& tool = UiMemDiff();
        PluginUi::Hint("For lists nobody has decoded yet. Unlocked waypoints: stand next to a waypoint you have not "
                       "used, press Before, wait 2 seconds, touch the waypoint, then press Compare. Completed quests: "
                       "press Before just before handing a quest in. Then Copy report and send it.");
        const auto read = [ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); };
        ImGui::BeginDisabled(!ok || !ctx);
        if (ImGui::Button("1. Before")) {
            tool.before = RadarQuest::TakeSnapshot(read, st.last);
            tool.idle = {};
            tool.idlePending = true;
            tool.idleDue = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            tool.lines.clear();
            tool.compared = false;
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(tool.before.Empty() || tool.idle.Empty());
        if (ImGui::Button("2. Compare")) {
            tool.lines = RadarQuest::DiffSnapshots(tool.before, tool.idle, RadarQuest::TakeSnapshot(read, st.last));
            tool.compared = true;
        }
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        const char* status = tool.idlePending                              ? "Hold still 2 s..."
                             : !tool.before.Empty() && !tool.compared ? "Ready: do it in game, then Compare."
                                                                      : nullptr;
        if (status) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", status);
        }
        if (tool.compared) {
            if (tool.lines.empty()) PluginUi::Hint("Nothing changed near the quest flags.");
            else {
                if (PluginUi::SubtleButton(ICON_FA_COPY "  Copy report")) {
                    std::string all = "AltRadar memory compare\n";
                    for (const auto& l : tool.lines) all += l + "\n";
                    ImGui::SetClipboardText(all.c_str());
                }
                for (const auto& l : tool.lines) ImGui::TextDisabled("%s", l.c_str());
            }
        }
        ImGui::TreePop();
    }

    if (ImGui::TreeNode("Hidden quest list (scan)")) {
        ImGui::TextWrapped("8 quests (Finding the Forge in Act 1) finish through a second list the quest tables point "
                           "into, which nobody has decoded yet. This looks for it near the quest flags: press Scan, then "
                           "Copy report and send it. A character that has finished Finding the Forge should show 4026.");
        ImGui::BeginDisabled(!ok || !ctx);
        if (ImGui::Button("Scan")) {
            QuestListScan() = ScanForStateLists(
                [ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); }, st.last);
        }
        ImGui::EndDisabled();
        const auto& scan = QuestListScan();
        if (scan.empty()) ImGui::TextDisabled("No scan yet, or no candidate found.");
        for (const auto& c : scan) {
            ImGui::Text("%s+0x%X  %d-byte x%zu  known %zu%s", c.where, c.offset, c.elementSize, c.count, c.known,
                        c.has4026 ? "  [4026]" : "");
        }
        ImGui::TreePop();
    }

    if (ImGui::TreeNode("Flags set")) {
        static char filter[64] = "";
        ImGui::SetNextItemWidth(220.f);
        ImGui::InputTextWithHint("##QuestFlagFilter", "filter", filter, sizeof(filter));
        int shown = 0;
        for (uint32_t row : st.rows) {
            const char* id = row < static_cast<uint32_t>(RadarQuestData::kFlagCount) ? RadarQuestData::kFlagIds[row] : "?";
            if (*filter && !RadarData::ContainsCaseInsensitiveRuleText(id, filter)) continue;
            if (++shown > 400) {
                ImGui::TextDisabled("... (filter to see more)");
                break;
            }
            ImGui::Text("%5u  %s", row, id);
        }
        ImGui::TreePop();
    }
}

// ---------------------------------------------------------------------------
// Diagnostics (Setup tab, last card): frame times, the quest log reader, game panels.
// ---------------------------------------------------------------------------
inline void DrawPerfDiagnostics(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay,
                                const PluginSDK::Snapshot& snap) {
    using namespace PluginUi;
    using Section = RadarPerf::OverlayPerfTiming::Section;
    Check("Record frame times", "perfCapture", &cfg.EnablePerfTimingCapture,
          "Times each part of the radar while on (not kept after a restart).\n"
          "POE2Fixer turns a plugin off when its frame stays over 50 ms.");
    if (!cfg.EnablePerfTimingCapture) return;
    auto& perf = overlay.perf;
    const auto& total = perf.Stats(Section::DrawUiTotal);
    const Palette pal = Colors();
    const ImVec4 tone = total.avgMs > 25.0 ? pal.Error : total.avgMs > 10.0 ? pal.Warning : pal.Success;
    ImGui::TextColored(tone, "Radar frame: %.2f ms now, %.2f ms average, %.2f ms worst", total.lastMs, total.avgMs,
                       total.maxMs);
    Tip("The limit is 50 ms. Under 10 ms is comfortable.");
    if (SubtleButton(ICON_FA_COPY "  Copy report")) ImGui::SetClipboardText(perf.BuildFullReport(snap).c_str());
    Tip("Copies every timing and what the radar drew, to paste when reporting slow frames.");
    ImGui::SameLine();
    if (SubtleButton(ICON_FA_ROTATE_LEFT "  Start over")) perf.Reset();
    ImGui::SameLine();
    ImGui::Checkbox("Freeze", &perf.freezeDisplay);
    if (Disclosure("Every part", "perfParts")) {
        if (ImGui::BeginTable("PerfParts", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Part");
            ImGui::TableSetupColumn("Now");
            ImGui::TableSetupColumn("Average");
            ImGui::TableSetupColumn("Worst");
            ImGui::TableHeadersRow();
            for (size_t i = 1; i < RadarPerf::OverlayPerfTiming::kSectionCount; ++i) {
                const auto section = static_cast<Section>(i);
                const auto& s = perf.Stats(section);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (s.ranThisFrame) ImGui::TextUnformatted(RadarPerf::OverlayPerfTiming::Name(section));
                else ImGui::TextDisabled("%s", RadarPerf::OverlayPerfTiming::Name(section));
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", s.lastMs);
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", s.avgMs);
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", s.maxMs);
            }
            ImGui::EndTable();
        }
    }
}

inline void DrawPanelDiagnostics(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay) {
    using namespace PluginUi;
    const auto& blocker = overlay.uiBlocker;
    ImGui::TextUnformatted("Radar hidden by a game panel:");
    ImGui::SameLine();
    if (!cfg.EnableUiBlockerDetection) StatusPill("Off", ToU32(Colors().TextDisabled));
    else if (blocker.active) StatusPill(blocker.match.ruleName.empty() ? "Yes" : blocker.match.ruleName.c_str(), ToU32(Colors().Warning));
    else StatusPill("No", ToU32(Colors().Success));
    Tip("Off: Map > Hide the radar > Behind large game panels.");

    if (Disclosure("Built-in panels", "blockerRules")) {
        Hint("How each built-in panel was found. After a game patch, \"moved\" means AltRadar found it a few "
             "places away; \"by name\" means it was found by the name learned before the patch.");
        if (ImGui::BeginTable("BlockerRules", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Panel");
            ImGui::TableSetupColumn("Found");
            ImGui::TableSetupColumn("Now");
            ImGui::TableHeadersRow();
            for (const auto& r : blocker.builtInRuleStates) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(r.label.c_str());
                const std::string learnedName = blocker.learned.NameFor(r.ruleName);
                if (!learnedName.empty()) Tip(("Learned name: " + learnedName).c_str());
                ImGui::TableNextColumn();
                if (r.how.rfind("moved", 0) == 0 || r.how == "not found") ImGui::TextColored(Colors().Warning, "%s", r.how.c_str());
                else ImGui::TextDisabled("%s", r.how.c_str());
                ImGui::TableNextColumn();
                if (r.matched) ImGui::TextColored(Colors().Warning, "open");
                else ImGui::TextDisabled("%s", r.rejectedReason.c_str());
            }
            ImGui::EndTable();
        }
    }

    ImGui::Spacing();
    const LabelColumn col({"Hide the radar under", "Hide ground paths under"});
    col.Row("Hide the radar under");
    InputString("##radarHidePanels", "panel names, comma-separated", cfg.RadarHidePanels);
    Tip("More panels the radar hides under, by UI control name (as the capture below lists them), for a\n"
        "panel a game patch added. It counts when it covers 40% or more of the screen over the map.\n"
        "map_control (the world map with the quest list) is always included.");
    col.Row("Hide ground paths under");
    InputString("##hidePanels", "panel names, comma-separated", cfg.PathHidePanels);
    Tip("Ground paths hide while one of these covers 40% or more of the screen.\n"
        "visual_pin_layout is the waypoint map.");

    auto& cap = UiPanelCapture();
    if (SubtleButton(cap.pending ? "Capturing..." : ICON_FA_CROSSHAIRS "  Capture panel names in 5 s")) {
        cap.pending = true;
        cap.baselinePending = true;
        cap.due = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    }
    Tip("Press with the panel closed, then open it (e.g. a waypoint) within 5 seconds.\n"
        "Lists the large visible UI elements by control name; NEW marks those that opened.");
    if (cap.lines.empty()) return;
    ImGui::SameLine();
    if (SubtleButton(ICON_FA_COPY "  Copy")) {
        std::string all;
        for (const auto& l : cap.lines) all += l + "\n";
        ImGui::SetClipboardText(all.c_str());
    }
    for (const auto& l : cap.lines) ImGui::TextDisabled("%s", l.c_str());
}

// Everything a "the radar broke after the patch" report needs, as one text to paste: the game's
// state, what the radar sees and draws, and how each reader that depends on the game's memory
// layout is doing. No character name in it.
// The settings window's snapshot leaves the entities out (to stay cheap), so the report takes a
// full one of its own.
inline std::string BuildDiagnosticReport(RadarRender::RadarOverlay& overlay, PluginSDK::Context* ctx,
                                         const PluginSDK::Snapshot& lightSnap) {
    const PluginSDK::Snapshot fullSnap = ctx ? ctx->Game.GetSnapshot() : PluginSDK::Snapshot{};
    const PluginSDK::Snapshot& snap = ctx ? fullSnap : lightSnap;
    const auto& cfg = overlay.cfg;
    std::string out;
    char line[512];
    const auto add = [&](const char* fmt, auto... args) {
        std::snprintf(line, sizeof(line), fmt, args...);
        out += line;
        out += '\n';
    };
    const auto yes = [](bool b) { return b ? "yes" : "no"; };
    add("%s - diagnostic report", AltRadar::kVersionLabel);

    out += "\n[game]\n";
    add("in game %s, attached %s, window in front %s, paused %s", yes(snap.State == PluginSDK::GameState::InGame),
        yes(snap.IsAttached), yes(snap.GameWindowForeground), yes(snap.IsPaused));
    const std::string areaId = ctx ? ctx->Game.GetAreaId() : std::string{};
    add("area %s \"%s\" level %d, town %s, hideout %s, area change #%llu", areaId.empty() ? "?" : areaId.c_str(),
        snap.CurrentAreaName.c_str(), snap.CurrentAreaLevel, yes(snap.IsTown), yes(snap.IsHideout),
        static_cast<unsigned long long>(snap.AreaChangeCounter));
    add("screen %dx%d, minimap %s (%.0fx%.0f), large map %s", snap.ScreenWidth, snap.ScreenHeight, yes(snap.MiniMap.IsVisible),
        snap.MiniMap.SizeX, snap.MiniMap.SizeY, yes(snap.LargeMap.IsVisible));
    add("player valid %s at cell %.0f,%.0f", yes(snap.Player.IsValid), snap.Player.GridPositionX, snap.Player.GridPositionY);

    out += "\n[entities]\n";
    std::map<std::string, int> byKind;
    for (const auto& e : snap.Entities)
        if (e.IsValid) ++byKind[RadarRender::EntityCategoryName(e)];
    std::string kinds;
    for (const auto& [k, n] : byKind) kinds += (kinds.empty() ? "" : ", ") + k + " " + std::to_string(n);
    add("%zu in the snapshot: %s", snap.Entities.size(), kinds.empty() ? "none" : kinds.c_str());

    out += "\n[terrain]\n";
    const auto& wb = overlay.cache.walkable;
    add("walkable grid %s %dx%d, %d walkable cells, %zu boundary segments", yes(wb.valid), wb.width, wb.height,
        wb.walkableCellCount, wb.boundarySegments.size());

    out += "\n[pathfinder]\n";
    const auto st = overlay.paths.GetStatus(snap);
    add("on %s, running %s, busy %s, grid %dx%d, exits %s", yes(cfg.EnablePathFinder), yes(st.running), yes(st.busy),
        st.gridWidth, st.gridHeight, yes(cfg.PathToExits));
    for (const auto& t : st.targets)
        add("  %-40s %6.0f cells  %s", t.name.c_str(), t.distance, t.hidden ? "hidden" : t.found ? "path" : "NO PATH");

    out += "\n[map content]\n";
    const auto& mc = overlay.mapContent;
    add("window %s, Breach preview %s, in a map %s, %zu area stats read, stat numbers %s", yes(cfg.MapContentPanel),
        yes(cfg.BreachPreview), yes(mc.inMap), mc.stats.size(), mc.statsStale ? "MOVED BY A PATCH (not used)" : "ok");
    for (size_t i = 0; i < RadarContent::kKindCount; ++i)
        if (const int n = mc.content.CountOf(static_cast<RadarContent::Kind>(i))) add("  %s: %d", RadarContent::kKindNames[i], n);
    for (const auto& s : RadarContent::kContentStats)
        for (const auto& [key, value] : mc.stats)
            if (key != 0 && key == RadarData::StatKeyOf(s.id)) add("  %s = %d", std::string(s.id).c_str(), value);
    add("  Breaches seen %d, terrain tiles read %zu, possible places %zu", mc.content.BreachesSeen(), mc.tiles,
        mc.content.Places().size());
    for (const auto& p : mc.previews) add("  expected at cell %.0f,%.0f%s", p.at.x, p.at.y, p.sure ? "" : " (one of these)");

    out += "\n[supply chests and abyss pits]\n";
    const auto& finds = mc.finds.Now();
    add("supplies %s, pits %s; scenery kept %zu, %zu of it Abyss rubble", yes(cfg.SupplyPreview), yes(cfg.AbyssPitPreview),
        finds.decor.Size(), finds.decor.ScatterCount());
    for (const auto* scan : {&mc.farDecor, &mc.nearDecor}) {
        const auto& l = scan->Last();
        add("  %s: passes %d, last %s; %zu nodes, %zu decorations, newly read %zu doodads, %zu models, %zu of use; "
            "%.1f ms over %d frames, %zu reads",
            scan == &mc.farDecor ? "far" : "near", scan->PassesInArea(), l.ended.empty() ? "-" : l.ended.c_str(), l.nodes,
            l.decorations, l.doodads, l.models, l.decor, l.ms, l.frames, l.reads);
    }
    add("  chests guessed %zu, met %zu (%zu opened), nothing there %zu", finds.supplies.size(), finds.chests.Count(),
        finds.chests.Done(), finds.chests.RuledOut());
    add("  pits guessed %zu, met %zu (%zu closed), nothing there %zu", finds.pits.size(), finds.nodes.Count(), finds.nodes.Done(),
        finds.nodes.RuledOut());
    for (const auto& s : mc.chests) add("  supplies expected at cell %.0f,%.0f", s.x, s.y);
    for (const auto& s : mc.pits) add("  pit expected at cell %.0f,%.0f", s.x, s.y);

    out += "\n[incursion]\n";
    const auto& inc = overlay.incursion;
    add("crystals %s, path %s, benches %s; %zu crystals, altar %s, open %s, next %d, benches %zu, states not readable %d",
        yes(cfg.IncursionCrystals), yes(cfg.IncursionPath), yes(cfg.IncursionBenches), inc.pedestals.size(), yes(inc.altar.has_value()),
        yes(inc.open), inc.progress.next, inc.benches.size(), inc.unreadable);
    for (const auto& p : inc.pedestals)
        add("  crystal %d at cell %.0f,%.0f: %s, activated %d, queued %d", p.number, p.gx, p.gy, p.known ? "read" : "NOT READ",
            static_cast<int>(p.activated), static_cast<int>(p.queued));

    out += "\n[exits]\n";
    int exits = 0;
    for (const auto& e : snap.Entities) {
        if (!e.IsValid || e.EntityType != PluginSDK::EntityType::AreaTransition) continue;
        ++exits;
        const std::string& to = overlay.ExitLeadsTo(ctx, snap, e);
        add("  %s at cell %.0f,%.0f -> %s", RadarData::NarrowPath(e.Path).c_str(), e.GridPositionX, e.GridPositionY,
            to.empty() ? "(unknown)" : to.c_str());
    }
    if (exits == 0) add("  none in the snapshot");

    out += "\n[valuable drops]\n";
    const auto& drops = overlay.drops;
    const auto priceStatus = ctx ? ctx->Prices.GetStatus() : PluginSDK::PriceStatus{};
    add("on %s, worth at least %g %s, prices loaded %s (%d items), by item %s, items read %zu, marked %zu",
        yes(cfg.ValuableDrops), cfg.DropMinValue, RadarData::Drops::kUnitNames[cfg.DropUnit], yes(priceStatus.loaded),
        priceStatus.totalItems, yes(drops.byItem), drops.items.size(), drops.markers.size());
    for (auto it = drops.markers.rbegin(); it != drops.markers.rend() && it - drops.markers.rbegin() < 5; ++it)
        add("  %s", it->label.c_str());

    out += "\n[campaign]\n";
    const auto& cs = overlay.campaign;
    add("on %s, area %s, step %s, follows the quest log %s", yes(cfg.CampaignEnabled), cs.area.empty() ? "?" : cs.area.c_str(),
        cs.step >= 0 ? RadarCampaign::kSteps[cs.step].id : "-", yes(cs.usedQuestLog));

    out += "\n[quest log reader]\n";
    const auto& q = overlay.questLog.Get();
    add("status %s%s%s, records %zu, flags %zu, offsets corrected %s", RadarQuest::StatusName(q.last.status),
        q.last.why.empty() ? "" : " - ", q.last.why.c_str(), q.last.records, q.rows.size(), yes(q.corrected));

    out += "\n[memory offsets]\n";
    for (const auto& row : OffsetRepairSummary(overlay.offsetRepair, cfg.OffsetRepair)) add("%s", row.c_str());

    const auto& gw = overlay.snipe.gameWindow;
    add("Snipe window: on %s, %s (Actor +0x%X, parts +0x%X, state +0x%X)", yes(cfg.SnipeBarGameWindow),
        !gw.Learned() ? "not looked for or not found yet" : !gw.Trusted() ? "MOVED, being proven" : gw.Moved() ? "MOVED, found again" : "ok",
        gw.Learned() ? static_cast<unsigned>(gw.Offset()) : 0u, gw.Layout().parts, gw.Layout().state);

    out += "\n[far entities]\n";
    for (const auto& row : FarScanSummary(overlay.farScan)) add("%s", row.c_str());

    out += "\n[game panels]\n";
    const auto& ub = overlay.uiBlocker;
    add("hiding behind panels %s, radar hidden now %s%s%s", yes(cfg.EnableUiBlockerDetection), yes(ub.active),
        ub.match.ruleName.empty() ? "" : " by ", ub.match.ruleName.c_str());
    for (const auto& r : ub.builtInRuleStates) {
        const std::string name = ub.learned.NameFor(r.ruleName);
        add("  %-26s %-28s %s%s%s", r.label.c_str(), r.how.c_str(), r.matched ? "open" : r.rejectedReason.c_str(),
            name.empty() ? "" : ", learned ", name.c_str());
    }
    add("  extra panels \"%s\", ground paths hide under \"%s\"", cfg.RadarHidePanels.c_str(), cfg.PathHidePanels.c_str());

    out += "\n[frame times]\n";
    if (cfg.EnablePerfTimingCapture) {
        const auto& total = overlay.perf.Stats(RadarPerf::OverlayPerfTiming::Section::DrawUiTotal);
        add("radar frame %.2f ms now, %.2f average, %.2f worst over %zu samples", total.lastMs, total.avgMs, total.maxMs,
            total.sampleCount);
    } else {
        add("not recorded (Diagnostics > Frame times > Record frame times)");
    }

    out += "\n[settings]\n";
    add("radar %s, terrain %s (style %d), minimap enemies %s, landmarks %s, most markers %d, refresh %d ms",
        yes(cfg.OverlayEnabled), yes(cfg.DrawWalkableMap), static_cast<int>(cfg.TerrainStyle), yes(cfg.DrawMiniMapEntities),
        yes(cfg.ShowImportantPOI), cfg.MaxEntitiesDrawn, cfg.EntityUpdateIntervalMs);
    add("hide in town %s, on pause %s, alt-tabbed %s; ground paths %s, wisp route %s", yes(cfg.DrawWhenNotInHideoutOrTown),
        yes(cfg.DrawWhenNotPaused), yes(cfg.HideWhenNotForeground), yes(cfg.PathInWorld), yes(cfg.WispRoute));
    return out;
}

// The offset finder's state for the session (data/OffsetFinder.h); loaded on first use.
struct OffsetFinderState {
    RadarData::Offsets::Store store;
    bool loaded = false;
    std::string note;
    // The pointer path search, a slice each frame (RunOffsetFinderIdle); one target at a time.
    RadarData::Offsets::PathWalk walk;
    RadarData::Offsets::PathGoal goal;
    size_t pathIndex = 0;
    bool walking = false;
    uintptr_t roots[3] = {};  // GameState, InGameState, AreaInstance
    uint64_t areaCounter = 0;
    uint64_t pointer[std::size(RadarData::Offsets::kPathTargets)] = {};
    std::u16string text[std::size(RadarData::Offsets::kPathTargets)];
    // Scanning by itself: a few seconds into each new area, once its entities have loaded.
    uint64_t autoArea = 0;
    std::chrono::steady_clock::time_point autoAt{};
    bool autoPending = false;
};
inline OffsetFinderState& UiOffsetFinder() {
    static OffsetFinderState state;
    return state;
}

// One scan: the SDK's values and object addresses from a fresh full snapshot, each target's
// matching offsets learned and saved. Returns what it did, for the note under the buttons.
inline std::string ScanOffsets(PluginSDK::Context* ctx, const RadarRender::RadarOverlay& overlay, RadarData::Offsets::Store& store) {
    using namespace RadarData::Offsets;
    if (!ctx || !ctx->Game.IsInGame()) return "Not in game.";
    const auto snap = ctx->Game.GetSnapshot();
    if (!snap.Player.IsValid) return "No player in the snapshot.";
    const RadarQuest::ReadFn read = [ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); };
    const auto& player = snap.Player;
    const auto playerData = player.Components.Player ? ctx->Components.ReadPlayer(player.Components.Player) : PluginSDK::Player{};
    auto& st = UiOffsetFinder();
    std::vector<uintptr_t> hops = overlay.questLog.Get().last.hops;
    if (hops.size() < 4)
        hops = RadarQuest::ReadFlags(read, ctx->Memory.GetPatternAddress("Game States"), RadarQuest::ChainOffsets{}, 0).hops;
    const uintptr_t areaInstance = hops.size() >= 4 ? hops[3] : 0;
    for (size_t i = 0; i < 3; ++i) st.roots[i] = hops.size() > i + 1 ? hops[i + 1] : 0;

    // Up to this many objects per value: most settle in one scan, and the reads (all in the click's
    // frame) stay short.
    constexpr size_t kMaxSamples = 16;
    std::vector<const PluginSDK::Entity*> ents{&player};
    for (const auto& e : snap.Entities)
        if (e.IsValid && e.Address) ents.push_back(&e);
    using CA = PluginSDK::ComponentAddresses;
    using Opt = std::optional<double>;
    // One sample per entity with the component, its value read now through the SDK (nullopt: none).
    const auto perEntity = [&](uintptr_t CA::*comp, const std::function<Opt(uintptr_t)>& of) {
        std::vector<Sample> out;
        for (const PluginSDK::Entity* e : ents) {
            if (out.size() >= kMaxSamples) break;
            if (const uintptr_t c = e->Components.*comp)
                if (const Opt v = of(c)) out.push_back({c, *v});
        }
        return out;
    };
    const auto life = [&](const std::function<double(const PluginSDK::Life&)>& of) {
        return perEntity(&CA::Life, [&](uintptr_t c) -> Opt {
            const auto l = ctx->Components.ReadLife(c);
            return l.Valid ? Opt(of(l)) : std::nullopt;
        });
    };
    const auto rend = [&](const std::function<double(const PluginSDK::Render&)>& of) {
        return perEntity(&CA::Render, [&](uintptr_t c) -> Opt {
            const auto r = ctx->Components.ReadRender(c);
            return r.Valid ? Opt(of(r)) : std::nullopt;
        });
    };
    // A component's field through the SDK's reader for that component.
    const auto field = [&](uintptr_t CA::*comp, auto reader, auto of) {
        return perEntity(comp, [&](uintptr_t c) -> Opt {
            const auto v = (ctx->Components.*reader)(c);
            return v.Valid ? Opt(double(of(v))) : std::nullopt;
        });
    };
    using CS = PluginSDK::ComponentsService;
    // A component's text field (UTF-8 from the SDK), for the text matcher.
    const auto text = [&](uintptr_t CA::*comp, auto reader, auto of) {
        std::vector<Sample> out;
        for (const PluginSDK::Entity* e : ents) {
            if (out.size() >= kMaxSamples) break;
            const uintptr_t c = e->Components.*comp;
            if (!c) continue;
            const auto v = (ctx->Components.*reader)(c);
            if (v.Valid && !of(v).empty()) out.push_back({c, 0.0, RadarData::Offsets::Utf16(of(v))});
        }
        return out;
    };

    const auto samplesFor = [&](const Target& t) -> std::vector<Sample> {
        const std::string id = t.id;
        if (id == "player.level" && playerData.Valid && playerData.Level) return {{player.Components.Player, double(playerData.Level)}};
        if (id == "player.xp" && playerData.Valid && playerData.Xp) return {{player.Components.Player, double(playerData.Xp)}};
        if (id == "player.name" && player.Components.Player) {
            const std::u16string name = !player.PlayerName.empty() ? std::u16string(player.PlayerName.begin(), player.PlayerName.end())
                                                                   : Utf16(playerData.Name);
            if (!name.empty()) return {{player.Components.Player, 0.0, name}};
        }
        if (id == "life.current") return life([](const PluginSDK::Life& l) { return double(l.Health.Current); });
        if (id == "life.max") return life([](const PluginSDK::Life& l) { return double(l.Health.Total); });
        if (id == "life.regen") return life([](const PluginSDK::Life& l) { return double(l.Health.Regeneration); });
        if (id == "mana.current") return life([](const PluginSDK::Life& l) { return double(l.Mana.Current); });
        if (id == "mana.max") return life([](const PluginSDK::Life& l) { return double(l.Mana.Total); });
        if (id == "mana.reservedFlat") return life([](const PluginSDK::Life& l) { return double(l.Mana.ReservedFlat); });
        if (id == "mana.reservedPercent") return life([](const PluginSDK::Life& l) { return double(l.Mana.ReservedPercent); });
        if (id == "es.current") return life([](const PluginSDK::Life& l) { return double(l.EnergyShield.Current); });
        if (id == "es.max") return life([](const PluginSDK::Life& l) { return double(l.EnergyShield.Total); });
        if (id == "entity.path") {
            std::vector<Sample> out;
            for (const PluginSDK::Entity* e : ents)
                if (!e->Path.empty() && out.size() < kMaxSamples) out.push_back({e->Address, 0.0, std::u16string(e->Path.begin(), e->Path.end())});
            return out;
        }
        if (id == "entity.details") {
            std::vector<Sample> out;
            for (const PluginSDK::Entity* e : ents)
                if (e->EntityDetailsAddress && out.size() < kMaxSamples) out.push_back({e->Address, double(e->EntityDetailsAddress)});
            return out;
        }
        if (id == "entity.id") {
            std::vector<Sample> out;
            for (const PluginSDK::Entity* e : ents)
                if (e->Id && out.size() < kMaxSamples) out.push_back({e->Address, double(e->Id)});
            return out;
        }
        if (id == "render.x") return rend([](const PluginSDK::Render& r) { return double(r.WorldX); });
        if (id == "render.y") return rend([](const PluginSDK::Render& r) { return double(r.WorldY); });
        if (id == "render.z") return rend([](const PluginSDK::Render& r) { return double(r.WorldZ); });
        if (id == "render.boundsX") return rend([](const PluginSDK::Render& r) { return double(r.ModelBoundsX); });
        if (id == "render.boundsY") return rend([](const PluginSDK::Render& r) { return double(r.ModelBoundsY); });
        if (id == "render.boundsZ") return rend([](const PluginSDK::Render& r) { return double(r.ModelBoundsZ); });
        if (id == "render.terrain") return rend([](const PluginSDK::Render& r) { return double(r.TerrainHeight); });
        if (id == "positioned.reaction") return field(&CA::Positioned, &CS::ReadPositioned, [](const auto& v) { return v.Reaction; });
        if (id == "omp.rarity") {
            std::vector<Sample> out;
            for (const PluginSDK::Entity* e : ents)
                if (e->Components.OMP && e->EntityType == PluginSDK::EntityType::Monster && out.size() < kMaxSamples)
                    out.push_back({e->Components.OMP, double(e->Rarity)});
            return out;
        }
        if (id == "mods.rarity") return field(&CA::Mods, &CS::ReadMods, [](const auto& v) { return v.Rarity; });
        if (id == "mods.itemLevel") return field(&CA::Mods, &CS::ReadMods, [](const auto& v) { return v.ItemLevel; });
        if (id == "mods.requiredLevel") return field(&CA::Mods, &CS::ReadMods, [](const auto& v) { return v.RequiredLevel; });
        if (id == "mods.crafted") return field(&CA::Mods, &CS::ReadMods, [](const auto& v) { return v.CraftedModCount; });
        if (id == "mods.identified") return field(&CA::Mods, &CS::ReadMods, [](const auto& v) { return v.IsIdentified; });
        if (id == "mods.corrupted") return field(&CA::Mods, &CS::ReadMods, [](const auto& v) { return v.IsCorrupted; });
        if (id == "mods.split") return field(&CA::Mods, &CS::ReadMods, [](const auto& v) { return v.IsSplit; });
        if (id == "mods.mirrored") return field(&CA::Mods, &CS::ReadMods, [](const auto& v) { return v.IsMirrored; });
        if (id == "mods.relic") return field(&CA::Mods, &CS::ReadMods, [](const auto& v) { return v.IsRelic; });
        if (id == "mods.synthesised") return field(&CA::Mods, &CS::ReadMods, [](const auto& v) { return v.IsSynthesised; });
        if (id == "chest.opened") return field(&CA::Chest, &CS::ReadChest, [](const auto& v) { return v.IsOpened; });
        if (id == "shrine.used") return field(&CA::Shrine, &CS::ReadShrine, [](const auto& v) { return v.IsUsed; });
        if (id == "targetable.targetable") return field(&CA::Targetable, &CS::ReadTargetable, [](const auto& v) { return v.IsTargetable; });
        if (id == "targetable.highlightable") return field(&CA::Targetable, &CS::ReadTargetable, [](const auto& v) { return v.IsHighlightable; });
        if (id == "targetable.targeted") return field(&CA::Targetable, &CS::ReadTargetable, [](const auto& v) { return v.IsTargetedByPlayer; });
        if (id == "targetable.hidden") return field(&CA::Targetable, &CS::ReadTargetable, [](const auto& v) { return v.HiddenFromPlayer; });
        if (id == "targetable.questState") return field(&CA::Targetable, &CS::ReadTargetable, [](const auto& v) { return v.MeetsQuestState; });
        if (id == "targetable.itemRequirements") return field(&CA::Targetable, &CS::ReadTargetable, [](const auto& v) { return v.MeetsItemRequirements; });
        if (id == "transitionable.state") return field(&CA::Transitionable, &CS::ReadTransitionable, [](const auto& v) { return v.CurrentState; });
        if (id == "blockage.blocked") return field(&CA::TriggerableBlockage, &CS::ReadTriggerableBlockage, [](const auto& v) { return v.IsBlocked; });
        if (id == "stack.count") return field(&CA::Stack, &CS::ReadStack, [](const auto& v) { return v.CurrentSize; });
        if (id == "charges.current") return field(&CA::Charges, &CS::ReadCharges, [](const auto& v) { return v.Current; });
        if (id == "actor.animation") return field(&CA::Actor, &CS::ReadActor, [](const auto& v) { return v.AnimationId; });
        if (id == "actor.actionFlags") return field(&CA::Actor, &CS::ReadActorAction, [](const auto& v) { return v.Flags; });
        if (id == "actor.destX") return field(&CA::Actor, &CS::ReadActorAction, [](const auto& v) { return v.DestX; });
        if (id == "actor.destY") return field(&CA::Actor, &CS::ReadActorAction, [](const auto& v) { return v.DestY; });
        if (id == "actor.animationName") return text(&CA::Actor, &CS::ReadActor, [](const auto& v) { return v.AnimationName; });
        if (id == "base.width") return field(&CA::Base, &CS::ReadBase, [](const auto& v) { return v.Width; });
        if (id == "base.height") return field(&CA::Base, &CS::ReadBase, [](const auto& v) { return v.Height; });
        if (id == "base.name") return text(&CA::Base, &CS::ReadBase, [](const auto& v) { return v.BaseTypeName; });
        if (id == "stack.max") return field(&CA::Stack, &CS::ReadStack, [](const auto& v) { return v.MaxSize; });
        if (id == "charges.perUse") return field(&CA::Charges, &CS::ReadCharges, [](const auto& v) { return v.PerUseCharges; });
        if (id == "chest.label" || id == "chest.labelData")
            return field(&CA::Chest, &CS::ReadChest, [](const auto& v) { return v.IsLabelVisible; });
        if (id == "stats.weaponSet") return field(&CA::Stats, &CS::ReadStats, [](const auto& v) { return v.CurrentWeaponIndex; });
        if (id == "animated.id") return field(&CA::Animated, &CS::ReadAnimated, [](const auto& v) { return v.Id; });
        if (id == "stateMachine.states") return field(&CA::StateMachine, &CS::ReadStateMachine, [](const auto& v) { return v.StatesPtr; });
        if (id == "minimapIcon.row") return field(&CA::MinimapIcon, &CS::ReadMinimapIcon, [](const auto& v) { return v.DatRowAddress; });
        if (id == "npc.owner") return field(&CA::Npc, &CS::ReadNpc, [](const auto& v) { return v.EntityOwnerAddress; });
        if (id == "diesAfterTime.owner") return field(&CA::DiesAfterTime, &CS::ReadDiesAfterTime, [](const auto& v) { return v.EntityOwnerAddress; });
        if (id == "component.owner") {  // every kind of component, a few per entity: the header is shared
            std::vector<Sample> out;
            for (const PluginSDK::Entity* e : ents) {
                int taken = 0;
                for (const uintptr_t c : {e->Components.Render, e->Components.Positioned, e->Components.Life, e->Components.Targetable,
                                          e->Components.Chest, e->Components.Actor, e->Components.Stats, e->Components.Base,
                                          e->Components.Mods, e->Components.Animated, e->Components.OMP, e->Components.Player})
                    if (c && taken < 4 && out.size() < kMaxSamples) {
                        out.push_back({c, double(e->Address)});
                        ++taken;
                    }
            }
            return out;
        }
        if (id == "area.level" && areaInstance && snap.CurrentAreaLevel > 0) return {{areaInstance, double(snap.CurrentAreaLevel)}};
        if (id == "area.hash" && areaInstance && !snap.CurrentAreaHash.empty()) {
            // Digits only: decimal; otherwise hexadecimal.
            const bool decimal = snap.CurrentAreaHash.find_first_not_of("0123456789") == std::string::npos;
            const double hash = static_cast<double>(std::strtoull(snap.CurrentAreaHash.c_str(), nullptr, decimal ? 10 : 16));
            return {{areaInstance, hash}};
        }
        if (id == "area.player" && areaInstance && player.Address) return {{areaInstance, double(player.Address)}};
        return {};
    };
    int scanned = 0, settled = 0;
    for (const Target& t : kTargets) {
        const auto now = Matches(read, t, samplesFor(t));
        if (now.empty()) continue;  // nothing read (or only zeros): nothing to learn
        auto& learned = store.byTarget[t.id];
        Learn(learned, now);
        ++scanned;
        settled += learned.candidates.size() == 1;
    }
    store.Save(overlay.pluginDir);
    // Then the pointer paths, over the next frames, each with what the SDK says it leads to.
    for (size_t i = 0; i < std::size(kPathTargets); ++i) {
        const std::string id = kPathTargets[i].id;
        st.pointer[i] = id == "path.localPlayer" ? player.Address
                        : id == "path.uiRoot"    ? ctx->Ui.GetUiRoot()
                        : id == "path.gameUi"    ? ctx->Ui.GetGameUiRoot()
                                                 : 0;
        st.text[i] = id == "path.areaId" ? Utf16(ctx->Game.GetAreaId()) : id == "path.areaName" ? Utf16(snap.CurrentAreaName) : u"";
    }
    st.areaCounter = snap.AreaChangeCounter;
    st.pathIndex = SIZE_MAX;
    st.walking = true;
    char note[96];
    std::snprintf(note, sizeof(note), "Scanned %d values; %d settled on one offset.", scanned, settled);
    return note;
}

// Starts the next path target with a root and something to look for, or ends the search.
inline void NextPathTarget(OffsetFinderState& st, const std::filesystem::path& pluginDir) {
    using namespace RadarData::Offsets;
    while (++st.pathIndex < std::size(kPathTargets)) {
        const PathTarget& t = kPathTargets[st.pathIndex];
        const uintptr_t root = st.roots[static_cast<int>(t.root)];
        const bool known = t.goal == Goal::Matrix || (t.goal == Goal::Pointer ? st.pointer[st.pathIndex] != 0 : !st.text[st.pathIndex].empty());
        if (!root || !known) continue;
        st.goal.pointer = st.pointer[st.pathIndex];
        st.goal.text = st.text[st.pathIndex];
        st.walk.Start(t, root);
        return;
    }
    st.walking = false;
    st.store.Save(pluginDir);
    int settled = 0;
    for (const auto& [id, l] : st.store.paths) settled += l.candidates.size() == 1;
    st.note = "Done; " + std::to_string(settled) + " pointer paths settled.";
}

// Each frame: the path search's slice (about 2 ms), and a scan by itself in a new area.
// The offset tools read the game's memory as data. Whatever is there, an exception (a list too long
// to hold, say) ends that one check, never the plugin.
inline std::string GuardedScan(PluginSDK::Context* ctx, const RadarRender::RadarOverlay& overlay, RadarData::Offsets::Store& store) {
    try {
        return ScanOffsets(ctx, overlay, store);
    } catch (...) {
        return "The scan stopped on memory it could not use.";
    }
}

inline void RunOffsetFinderIdle(PluginSDK::Context* ctx, const RadarRender::RadarOverlay& overlay, const PluginSDK::Snapshot& snap) {
    using namespace RadarData::Offsets;
    auto& st = UiOffsetFinder();
    if (!st.loaded) {
        st.store.Load(overlay.pluginDir);
        st.loaded = true;
    }
    const auto now = std::chrono::steady_clock::now();
    if (st.store.autoScan && !st.walking) {
        if (snap.AreaChangeCounter != st.autoArea) {
            st.autoArea = snap.AreaChangeCounter;
            st.autoAt = now + std::chrono::seconds(5);
            st.autoPending = true;
        } else if (st.autoPending && now >= st.autoAt) {
            st.autoPending = false;
            st.note = GuardedScan(ctx, overlay, st.store);
        }
    }
    if (!st.walking) return;
    if (snap.AreaChangeCounter != st.areaCounter) {  // the objects are gone
        st.walking = false;
        st.note = "Pointer paths stopped: the area changed. Scan again.";
        return;
    }
    if (st.pathIndex == SIZE_MAX) NextPathTarget(st, overlay.pluginDir);
    if (!st.walking) return;
    std::copy(std::begin(snap.WorldToScreenMatrix), std::end(snap.WorldToScreenMatrix), std::begin(st.goal.matrix));
    const RadarQuest::ReadFn read = [ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); };
    const auto deadline = now + std::chrono::milliseconds(2);
    try {
        if (!st.walk.Step(read, st.goal, [&] { return std::chrono::steady_clock::now() >= deadline; })) return;
    } catch (...) {
        st.walking = false;
        st.note = "Pointer paths stopped on memory they could not use.";
        return;
    }
    if (!st.walk.Found().empty()) Learn(st.store.paths[kPathTargets[st.pathIndex].id], st.walk.Found());
    NextPathTarget(st, overlay.pluginDir);
}

// Debug: offsets found in game next to the published ones (data/OffsetFinder.h).
inline void DrawOffsetFinder(PluginSDK::Context* ctx, const RadarRender::RadarOverlay& overlay) {
    using namespace PluginUi;
    using namespace RadarData::Offsets;
    auto& st = UiOffsetFinder();
    if (!st.loaded) {
        st.store.Load(overlay.pluginDir);
        st.loaded = true;
    }
    Hint("Finds where values the SDK reports sit in the game's objects, and puts them next to the offsets\n"
         "GameHelper2 and imkk000/poe2-offsets publish. Each scan reads you and up to 16 things nearby with that\n"
         "part (monsters, chests, shrines, doors, items), so scan near them. Scan again after the values change\n"
         "(take damage, gain XP, move, change area) until each settles on one offset. Read-only.");
    ImGui::BeginDisabled(st.walking);
    if (ImGui::Button(ICON_FA_MAGNIFYING_GLASS "  Scan now")) st.note = GuardedScan(ctx, overlay, st.store);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (SubtleButton(ICON_FA_COPY "  Copy confirmed")) {
        const auto& ql = overlay.questLog.Get();
        ImGui::SetClipboardText(ExportSettled(st.store, ql.any ? ql.offsets.serverData : kNone).c_str());
        st.note = "Copied the settled offsets.";
    }
    Tip("Copies every value that has settled on one offset, with the published ones beside it, as\n"
        "plain text. Offsets only: no names or values read from the game.");
    ImGui::SameLine();
    if (SubtleButton(ICON_FA_TRASH "  Forget")) {
        st.store.byTarget.clear();
        st.store.Save(overlay.pluginDir);
        st.note = "Forgotten.";
    }
    if (st.walking && st.pathIndex < std::size(kPathTargets)) {
        ImGui::SameLine();
        ImGui::TextDisabled("Following pointers: %s (%zu of %zu), %zu objects", kPathTargets[st.pathIndex].label,
                            st.pathIndex + 1, std::size(kPathTargets), st.walk.Visited());
    } else if (!st.note.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", st.note.c_str());
    }
    if (ImGui::Checkbox("Scan by itself in each new area", &st.store.autoScan)) st.store.Save(overlay.pluginDir);
    Tip("A scan five seconds into each area, the pointer paths over the next few seconds (about 2 ms a\n"
        "frame). Results build up as you play.");
    const Palette pal = Colors();
    const auto row = [&](const Target* t, const char* label, const Learned& ours, uint32_t gh2, uint32_t imkk) {
        const auto offsetText = [t](uint32_t v) { return OffsetText(t, v); };
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(label);
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(Describe(ours, t).c_str());
        if (ours.candidates.size() > 1 && ours.candidates.size() <= 8) {
            std::string list;
            for (uint32_t c : ours.candidates) list += (list.empty() ? "" : ", ") + offsetText(c);
            Tip(list.c_str());
        }
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(offsetText(gh2).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(offsetText(imkk).c_str());
        ImGui::TableNextColumn();
        const auto [agree, sources] = Quorum(ours, gh2, imkk);
        if (sources == 0) ImGui::TextDisabled("-");
        else if (sources == 1) ImGui::TextDisabled("1 source");
        else ImGui::TextColored(agree == sources ? pal.Success : agree * 2 > sources ? pal.Warning : pal.Error, "%d of %d", agree, sources);
    };
    if (ImGui::BeginTable("offsetFinder", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("Value");
        ImGui::TableSetupColumn("Found here");
        ImGui::TableSetupColumn("GameHelper2");
        ImGui::TableSetupColumn("imkk000");
        ImGui::TableSetupColumn("Agree");
        ImGui::TableHeadersRow();
        static const Learned kEmpty;
        const char* anchor = "";
        for (const Target& t : kTargets) {
            if (std::strcmp(anchor, t.anchor) != 0) {  // a heading row per object the offsets are in
                anchor = t.anchor;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", anchor);
            }
            const auto it = st.store.byTarget.find(t.id);
            row(&t, t.label, it == st.store.byTarget.end() ? kEmpty : it->second, t.gameHelper2, t.imkk000);
        }
        // The quest log reader proves its server data offset by reading valid quest flags through it.
        const auto& ql = overlay.questLog.Get();
        Learned serverData;
        if (ql.any) serverData.candidates = {ql.offsets.serverData};
        row(nullptr, "Server data", serverData, 0x5C8, 0x5C8);
        Tip("Found here: the offset the quest log reader reads valid quest flags through.");
        // Pointer paths, from the objects the quest log's chain reaches.
        Root root = Root::AreaInstance;
        bool firstPath = true;
        static const LearnedPaths kNoPath;
        for (const PathTarget& t : kPathTargets) {
            if (firstPath || t.root != root) {
                root = t.root;
                firstPath = false;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextDisabled("Pointer path from %s", kRootNames[static_cast<int>(root)]);
            }
            const auto it = st.store.paths.find(t.id);
            const LearnedPaths& ours = it == st.store.paths.end() ? kNoPath : it->second;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(t.label);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(DescribePath(ours).c_str());
            if (ours.candidates.size() > 1 && ours.candidates.size() <= 8) {
                std::string list;
                for (const auto& c : ours.candidates) list += (list.empty() ? "" : "\n") + c;
                Tip(list.c_str());
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(t.gameHelper2 ? t.gameHelper2 : "-");
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(t.imkk000 ? t.imkk000 : "-");
            ImGui::TableNextColumn();
            const auto [agree, sources] = QuorumPath(ours, t.gameHelper2, t.imkk000);
            if (sources == 0) ImGui::TextDisabled("-");
            else if (sources == 1) ImGui::TextDisabled("1 source");
            else ImGui::TextColored(agree == sources ? pal.Success : agree * 2 > sources ? pal.Warning : pal.Error, "%d of %d", agree, sources);
        }
        ImGui::EndTable();
    }
}

// The action checks (data/ActionChecks.h): on while "Watch my keys" is ticked, never saved.
struct ActionWatchState {
    bool on = false;
    RadarData::ActionChecks::Watcher watcher;
    RadarData::Hotkeys::Trigger triggers[RadarData::ActionChecks::kProbeCount];
    RadarData::Hotkeys::ChatGuard chat;
    std::string keys[RadarData::ActionChecks::kProbeCount];  // the bound key's name, "" unbound
    uintptr_t inGameState = 0;
    std::chrono::steady_clock::time_point rootAt{};
};

inline ActionWatchState& UiActionWatch() {
    static ActionWatchState state;
    return state;
}

// InGameState, which the UI root hangs off: from the quest log's chain, else a fresh read of it.
inline uintptr_t InGameStateNow(PluginSDK::Context* ctx, const RadarRender::RadarOverlay& overlay) {
    const auto& hops = overlay.questLog.Get().last.hops;
    if (hops.size() >= 3) return hops[2];
    const RadarQuest::ReadFn read = [ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); };
    const auto fresh = RadarQuest::ReadFlags(read, ctx->Memory.GetPatternAddress("Game States"), RadarQuest::ChainOffsets{}, 0).hops;
    return fresh.size() >= 3 ? fresh[2] : 0;
}

inline uintptr_t UiRootOf(const RadarQuest::ReadFn& read, uintptr_t inGameState) {
    return inGameState ? RadarData::OffsetChecks::detail::U64(read, inGameState + RadarData::ActionChecks::detail::LibraryOffset("InGameState", "UI root"))
                       : 0;
}

// One autofind run (data/UiAutofind.h): names and rects from the SDK, the map rects from the snapshot.
inline RadarData::UiAutofind::Result AutofindOffsets(PluginSDK::Context* ctx, const RadarRender::RadarOverlay& overlay) {
    namespace Auto = RadarData::UiAutofind;
    if (!ctx || !ctx->Game.IsInGame()) return {};
    const auto snap = ctx->Game.GetSnapshot();
    Auto::Sources s;
    s.read = [ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); };
    s.name = [ctx](uintptr_t a) { return ctx->Ui.GetControlName(a); };
    s.rect = [ctx](uintptr_t a, Auto::Rect& r) { return ctx->Ui.ComputeScreenRect(a, r.x, r.y, r.w, r.h); };
    s.uiRoot = UiRootOf(s.read, InGameStateNow(ctx, overlay));
    const auto drawn = [](const auto& m) -> std::optional<Auto::Rect> {
        if (!m.IsVisible || m.SizeX <= 0.f || m.SizeY <= 0.f) return std::nullopt;
        return Auto::Rect{m.CenterX - m.SizeX * 0.5f, m.CenterY - m.SizeY * 0.5f, m.SizeX, m.SizeY};
    };
    s.minimap = drawn(snap.MiniMap);
    s.largeMap = drawn(snap.LargeMap);
    return Auto::Run(s);
}

// The watcher's frame: the anchors, which probe keys went down, then the watcher itself.
inline void WatchKeys(PluginSDK::Context* ctx, const RadarRender::RadarOverlay& overlay, UiState& ui, const PluginSDK::Snapshot& snap,
                      ActionWatchState& st) {
    namespace Act = RadarData::ActionChecks;
    using namespace RadarData::Hotkeys;
    const auto now = std::chrono::steady_clock::now();
    const RadarQuest::ReadFn read = [ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); };
    // A fresh read of the chain at most once a second when the quest log has none.
    if (overlay.questLog.Get().last.hops.size() >= 3 || now - st.rootAt > std::chrono::seconds(1)) {
        st.rootAt = now;
        st.inGameState = InGameStateNow(ctx, overlay);
    }
    Act::Anchors anchors;
    anchors.stats = snap.Player.IsValid ? snap.Player.Components.Stats : 0;
    anchors.buffs = snap.Player.IsValid ? snap.Player.Components.Buffs : 0;
    anchors.uiRoot = UiRootOf(read, st.inGameState);
    ui.gameKeys.Refresh(now);
    const auto& down = KeyStateSource();
    st.chat.Update(ui.gameKeys.ChatKey(), down);
    const bool allowed = ctx->Game.IsForeground() && !ctx->Game.IsHostAutomationActive() && !st.chat.open;
    std::vector<bool> pressed(Act::kProbeCount);
    for (size_t i = 0; i < Act::kProbeCount; ++i) {
        const auto binding = std::find_if(ui.gameKeys.bindings.begin(), ui.gameKeys.bindings.end(),
                                          [&](const GameBinding& g) { return g.action == Act::kProbes[i].binding && !g.wasd; });
        const bool bound = binding != ui.gameKeys.bindings.end();
        st.keys[i] = bound ? ChordName(binding->chord) : std::string{};
        pressed[i] = bound && st.triggers[i].Pressed(binding->chord, down) && allowed;
    }
    bool input = false;
    for (int vk = 0x01; vk <= 0xFE && !input; ++vk) input = down(vk);
    st.watcher.Tick(read, anchors, pressed, input, now);
}

/// Once a frame in game: follows your presses of the probes' game keys. Reads only; sends nothing.
inline void RunActionWatchIdle(PluginSDK::Context* ctx, const RadarRender::RadarOverlay& overlay, UiState& ui,
                               const PluginSDK::Snapshot& snap) {
    auto& st = UiActionWatch();
    if (!st.on || !ctx) return;
    try {
        WatchKeys(ctx, overlay, ui, snap, st);
    } catch (...) {
        st.on = false;  // whatever it met, watching stops rather than the plugin
        st.watcher.Reset();
    }
}

// The keys to press and how far each has got.
inline void DrawActionWatch(const ActionWatchState& watch, const RadarData::OffsetChecks::Outcomes& acted) {
    namespace Act = RadarData::ActionChecks;
    const PluginUi::Palette pal = PluginUi::Colors();
    if (!ImGui::BeginTable("actionWatch", 4, ImGuiTableFlags_SizingFixedFit)) return;
    for (size_t i = 0; i < Act::kProbeCount; ++i) {
        const Act::Probe& p = Act::kProbes[i];
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(p.label);
        ImGui::TableNextColumn();
        if (watch.keys[i].empty()) ImGui::TextDisabled("not bound");
        else ImGui::TextUnformatted(watch.keys[i].c_str());
        ImGui::TableNextColumn();
        const int presses = watch.watcher.State(i).presses;
        ImGui::TextDisabled("%d presses", presses);
        ImGui::TableNextColumn();
        const auto it = acted.find(RadarData::OffsetChecks::Key(p.object, p.field));
        if (presses < 2) ImGui::TextDisabled("press %d more", 2 - presses);
        else if (it == acted.end()) ImGui::TextDisabled("-");
        else if (it->second.passed) ImGui::TextColored(pal.Success, "%s %s proved", p.object, p.field);
        else ImGui::TextColored(pal.Warning, "%s", it->second.detail.c_str());
    }
    ImGui::EndTable();
}

// One run of the self-checks (data/OffsetChecks.h): the roots from the quest log chain, which
// objects exist from the SDK.
inline RadarData::OffsetChecks::Outcomes CheckOffsetStructure(PluginSDK::Context* ctx, const RadarRender::RadarOverlay& overlay) {
    namespace Chk = RadarData::OffsetChecks;
    if (!ctx || !ctx->Game.IsInGame()) return {};
    const auto snap = ctx->Game.GetSnapshot();
    const auto& ql = overlay.questLog.Get();
    Chk::Inputs in;
    const auto& hops = ql.last.hops;
    in.chainProven = ql.last.status == RadarQuest::ReadStatus::Ok && hops.size() >= 4;
    in.chain = ql.offsets;
    in.inGameState = hops.size() >= 3 ? hops[2] : 0;
    in.areaInstance = hops.size() >= 4 ? hops[3] : 0;
    in.player = snap.Player.IsValid ? snap.Player.Address : 0;
    in.areaId = RadarData::Offsets::Utf16(ctx->Game.GetAreaId());
    const auto add = [&](const PluginSDK::Entity& e) {
        if (!e.IsValid || !e.Address) return;
        const auto& c = e.Components;
        Chk::Inputs::Entity out{e.Address, e.Id, c.Life, {}};
        for (uintptr_t a : {c.Render, c.Positioned, c.Life, c.Targetable, c.Chest, c.Shrine, c.Player, c.Npc, c.Buffs, c.WorldItem,
                            c.AreaTransition, c.MinimapIcon, c.Stats, c.Actor, c.Animated, c.Base, c.Charges, c.Mods, c.Stack,
                            c.Transitionable, c.StateMachine, c.DiesAfterTime, c.TriggerableBlockage, c.OMP})
            if (a) out.components.push_back(a);
        in.entities.push_back(std::move(out));
    };
    add(snap.Player);
    for (const auto& e : snap.Entities) {
        if (in.entities.size() >= 64) break;
        add(e);
    }
    const RadarQuest::ReadFn read = [ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); };
    return Chk::Run(read, in, std::chrono::steady_clock::now() + std::chrono::milliseconds(20));
}

// Debug: the published offsets a reader of the game needs (data/OffsetLibrary.h), with what the
// offset finder found for the ones it checks and what the self-checks proved.
inline void DrawOffsetLibrary(PluginSDK::Context* ctx, const RadarRender::RadarOverlay& overlay) {
    using namespace PluginUi;
    namespace Lib = RadarData::OffsetLibrary;
    namespace Off = RadarData::Offsets;
    auto& st = UiOffsetFinder();
    if (!st.loaded) {
        st.store.Load(overlay.pluginDir);
        st.loaded = true;
    }
    static char filter[64] = "";
    static RadarData::OffsetChecks::Outcomes checked;
    int same = 0, differ = 0;
    for (const Lib::Field& f : Lib::kFields) {
        const Lib::Agreement a = Lib::Compare(f);
        same += a == Lib::Agreement::Same;
        differ += a == Lib::Agreement::Differ;
    }
    Hint("The offsets an overlay reads, from the game states down to entities, components, UI elements,\n"
         "inventories and game files, as GameHelper2 and imkk000/poe2-offsets publish them for 1.0. For\n"
         "building or checking a reader; AltRadar reads the game through the SDK, not these. \"Found here\"\n"
         "is the offset finder's result (Offsets, above) where it checks that field. \"Self-check\" proves an\n"
         "offset from the game's own structure, not from the SDK's values: back-pointers (a component to\n"
         "its entity, a vital to its Life, a UI element to itself and its parent), a walk of the entity\n"
         "tree against the size the map states, the area id in the game's area row, and the quest flags\n"
         "read through the chain.");
    if (ImGui::Button(ICON_FA_LIST_CHECK "  Self-check")) {
        try {
            checked = CheckOffsetStructure(ctx, overlay);
        } catch (...) {
            checked.clear();
        }
    }
    Tip("Checks the offsets it can against the game's own structure, now. Read-only; best in a busy area.");
    ImGui::SameLine();
    static RadarData::UiAutofind::Result autofound;
    if (ImGui::Button(ICON_FA_WAND_MAGIC_SPARKLES "  Autofind offsets")) {
        try {
            autofound = AutofindOffsets(ctx, overlay);
        } catch (...) {
            autofound = {};
        }
    }
    Tip("Finds the UI root's panels and the map parent's minimap and large map with no key pressed:\n"
        "each field the UI root points at is matched by the game's own name for that element, and the\n"
        "minimap by where it is drawn. Open the large map (Tab) first to find it too. Read-only.");
    ImGui::SameLine();
    auto& watch = UiActionWatch();
    if (ImGui::Checkbox("Watch my keys", &watch.on) && !watch.on) watch.watcher.Reset();
    Tip("While ticked, each time you press one of the game keys below in game, AltRadar reads the\n"
        "object before and half a second after, and proves the offset that changed on every press and\n"
        "never while you pressed nothing. It sends nothing to the game: the presses are yours. Press\n"
        "each key at least twice (open and close a panel, swap and swap back). Unticking forgets.");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(220.f);
    ImGui::InputTextWithHint("##offsetLibraryFilter", ICON_FA_MAGNIFYING_GLASS "  Object or field", filter, sizeof(filter));
    ImGui::SameLine();
    if (SubtleButton(ICON_FA_COPY "  Copy as Markdown")) ImGui::SetClipboardText(Lib::ExportMarkdown(filter).c_str());
    Tip("Copies the rows shown as a Markdown table.");
    ImGui::TextDisabled("%zu fields: %d agree, %d differ", std::size(Lib::kFields), same, differ);
    const Palette pal = Colors();
    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollY;
    const auto acted = watch.watcher.Results();
    if (watch.on) DrawActionWatch(watch, acted);
    if (!checked.empty()) {
        int passed = 0;
        for (const auto& [key, o] : checked) passed += o.passed;
        ImGui::TextDisabled("Self-check: %d passed, %d failed", passed, static_cast<int>(checked.size()) - passed);
    }
    if (!autofound.rootSlots.empty()) {
        int found = 0;
        for (const auto& [key, o] : autofound.outcomes) found += o.passed;
        ImGui::TextDisabled("Autofind: %d agree, %d moved, from %zu UI root fields", found, static_cast<int>(autofound.outcomes.size()) - found,
                            autofound.rootSlots.size());
        ImGui::SameLine();
        if (SubtleButton(ICON_FA_COPY "  Copy the fields")) ImGui::SetClipboardText(RadarData::UiAutofind::Describe(autofound).c_str());
        Tip("Copies each UI root field with the game's name for what it holds, to paste back when a\n"
            "panel was not found: its name tells which row it is.");
    }
    if (!ImGui::BeginTable("offsetLibrary", 9, flags, ImVec2(0.f, 420.f))) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Field");
    ImGui::TableSetupColumn("Type");
    ImGui::TableSetupColumn("GameHelper2");
    ImGui::TableSetupColumn("imkk000");
    ImGui::TableSetupColumn("Agree");
    ImGui::TableSetupColumn("Found here");
    ImGui::TableSetupColumn("Self-check");
    ImGui::TableSetupColumn("Autofind");
    ImGui::TableSetupColumn("Your keys");
    ImGui::TableHeadersRow();
    static const Off::Learned kEmpty;
    static const Off::LearnedPaths kNoPath;
    const char* object = "";
    for (const Lib::Field& f : Lib::kFields) {
        if (!Lib::Matches(f, filter)) continue;
        if (std::strcmp(object, f.object) != 0) {  // a heading row per object
            object = f.object;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", object);
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(f.field);
        if (f.note) Tip(f.note);
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", f.type);
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(f.gameHelper2 ? f.gameHelper2 : "-");
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(f.imkk000 ? f.imkk000 : "-");
        ImGui::TableNextColumn();
        switch (Lib::Compare(f)) {
            case Lib::Agreement::Same: ImGui::TextColored(pal.Success, "same"); break;
            case Lib::Agreement::Differ: ImGui::TextColored(pal.Warning, "differ"); break;
            default: ImGui::TextDisabled("-"); break;
        }
        ImGui::TableNextColumn();
        if (const Off::Target* t = f.finder ? Off::FindTarget(f.finder) : nullptr) {
            const auto it = st.store.byTarget.find(t->id);
            ImGui::TextUnformatted(Off::Describe(it == st.store.byTarget.end() ? kEmpty : it->second, t).c_str());
        } else if (f.finder) {
            const auto it = st.store.paths.find(f.finder);
            ImGui::TextUnformatted(Off::DescribePath(it == st.store.paths.end() ? kNoPath : it->second).c_str());
        }
        const std::string key = RadarData::OffsetChecks::Key(f.object, f.field);
        const RadarData::OffsetChecks::Outcomes* const columns[] = {&checked, &autofound.outcomes, &acted};
        for (const auto* outcomes : columns) {
            ImGui::TableNextColumn();
            const auto it = outcomes->find(key);
            if (it == outcomes->end()) continue;
            if (it->second.passed) ImGui::TextColored(pal.Success, "passed");
            else ImGui::TextColored(pal.Error, "failed");
            Tip(it->second.detail.c_str());
        }
    }
    ImGui::EndTable();
}

inline void DrawDiagnostics(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay, PluginSDK::Context* ctx,
                            const PluginSDK::Snapshot& snap) {
    using namespace PluginUi;
    if (!BeginDiagnostics("Tools for checking AltRadar against the game: frame times, the quest log reader and the\n"
                          "names of game panels. Nothing here is needed for normal play."))
        return;
    // One text with everything below and what the radar sees, to paste when something broke.
    if (ImGui::Button(ICON_FA_COPY "  Copy full report")) ImGui::SetClipboardText(BuildDiagnosticReport(overlay, ctx, snap).c_str());
    Tip("Copies the game's state, what the radar sees and draws, and how each part that reads the\n"
        "game is doing, in one text to paste. Has no character name in it.");
    const float indent = ImGui::GetFontSize();
    if (Disclosure("Report preview", "diagReport")) {
        ImGui::Indent(indent);
        static std::string text;  // rebuilt once a second while open: a full snapshot is not free
        static std::chrono::steady_clock::time_point builtAt{};
        if (const auto now = std::chrono::steady_clock::now(); text.empty() || now - builtAt >= std::chrono::seconds(1)) {
            text = BuildDiagnosticReport(overlay, ctx, snap);
            builtAt = now;
        }
        size_t start = 0;
        while (start < text.size()) {
            const size_t end = text.find('\n', start);
            const std::string row = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
            ImGui::TextDisabled("%s", row.empty() ? " " : row.c_str());
            if (end == std::string::npos) break;
            start = end + 1;
        }
        ImGui::Unindent(indent);
    }
    if (Disclosure("Frame times", "diagPerf")) {
        ImGui::Indent(indent);
        DrawPerfDiagnostics(cfg, overlay, snap);
        ImGui::Unindent(indent);
    }
    if (Disclosure("Quest log reader (experimental)", "diagQuest")) {
        ImGui::Indent(indent);
        DrawQuestLogDiagnostics(cfg, overlay, ctx);
        ImGui::Unindent(indent);
    }
    if (Disclosure("Memory offsets", "diagRepair")) {
        ImGui::Indent(indent);
        Check("Check and repair memory offsets", "offsetRepair", &cfg.OffsetRepair,
              "Compares what the plugin reads by itself (far entities, spirits, supply chests, Abyss pits, the map's\n"
              "stats) with what POE2Fixer reports. After a game patch it looks for what moved, and switches off what\n"
              "it cannot find. Untick to use the published offsets as they are, whatever the check says.");
        for (const auto& row : OffsetRepairSummary(overlay.offsetRepair, cfg.OffsetRepair)) ImGui::TextDisabled("%s", row.c_str());
        ImGui::Unindent(indent);
    }
    if (Disclosure("Far entities (experimental)", "diagFar")) {
        ImGui::Indent(indent);
        DrawFarScanDiagnostics(overlay);
        ImGui::Unindent(indent);
    }
    if (Disclosure("Game panels", "diagPanels")) {
        ImGui::Indent(indent);
        DrawPanelDiagnostics(cfg, overlay);
        ImGui::Unindent(indent);
    }
    if (Disclosure("Offsets", "diagOffsets")) {
        ImGui::Indent(indent);
        DrawOffsetFinder(ctx, overlay);
        ImGui::Unindent(indent);
    }
    if (Disclosure("Offset library", "diagOffsetLibrary")) {
        ImGui::Indent(indent);
        DrawOffsetLibrary(ctx, overlay);
        ImGui::Unindent(indent);
    }
    EndDiagnostics();
}

// ---------------------------------------------------------------------------
// Setup tab: hotkeys, presets, resets and the diagnostics.
inline void DrawSetupTab(RadarData::RadarConfig& cfg, UiState& ui, RadarRender::RadarOverlay& overlay,
                         PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap) {
    using namespace PluginUi;
    DrawHotkeysCard(cfg, ui);  // its key rows need the full width
    TwoColumns("##setupCols", [&] {
        Card("##gPresets", ICON_FA_FLOPPY_DISK, "Presets",
             "Your whole set-up in one file: settings, marker rules and icons, your landmarks and changes\n"
             "to the built-in ones, room targets and the never-drawn list (not campaign progress).\n"
             "Keep one per play style, or share the file from the presets folder.", [&] {
            const auto dir = overlay.pluginDir;
            const float avail = ImGui::GetContentRegionAvail().x;
            const char* saveLabel = ICON_FA_FLOPPY_DISK "  Save";
            ImGui::SetNextItemWidth(avail - ButtonWidth(saveLabel) - ImGui::GetStyle().ItemSpacing.x);
            InputString("##presetName", "name, e.g. Mapping", ui.presetName);
            ImGui::SameLine();
            const bool exists = !RadarData::Presets::SafeName(ui.presetName).empty()
                                && std::filesystem::exists(RadarData::Presets::PathFor(dir, ui.presetName));
            ImGui::BeginDisabled(RadarData::Presets::SafeName(ui.presetName).empty());
            if (exists ? ConfirmButton(saveLabel, "##presetOverwrite", "A preset of that name exists. Replace it?")
                       : ImGui::Button(saveLabel)) {
                std::string note;
                RadarData::Presets::Save(dir, ui.presetName, AltRadar::kVersionLabel, note);
                ui.presetNote = note;
            }
            ImGui::EndDisabled();
            if (!ui.presetNote.empty()) Hint(ui.presetNote.c_str());

            const auto names = RadarData::Presets::List(dir);
            if (names.empty()) {
                Hint("No presets yet.");
            } else if (ImGui::BeginTable("presets", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("##name", ImGuiTableColumnFlags_WidthStretch, 1.f);
                ImGui::TableSetupColumn("##load", ImGuiTableColumnFlags_WidthFixed, ButtonWidth(ICON_FA_UPLOAD "  Load"));
                ImGui::TableSetupColumn("##del", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight());
                for (const auto& name : names) {
                    ImGui::PushID(name.c_str());
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    if (name == RadarData::Presets::kBackupName) ImGui::TextDisabled("%s", name.c_str());
                    else ImGui::TextUnformatted(name.c_str());
                    if (name == RadarData::Presets::kBackupName) Tip("Your set-up as it was before the last load. Load it to undo that load.");
                    ImGui::TableNextColumn();
                    const std::string question = "Load \"" + name + "\"? It replaces your settings, marker rules and landmarks; "
                                                 "the current ones are kept as \"" + RadarData::Presets::kBackupName + "\".";
                    if (ConfirmButton(ICON_FA_UPLOAD "  Load", "##load", question.c_str())) ui.requestLoadPreset = name;
                    ImGui::TableNextColumn();
                    if (DrawTrashButton("##delete", ImVec2())) {
                        RadarData::Presets::Remove(dir, name);
                        ui.presetNote = "Deleted \"" + name + "\".";
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
#if defined(_WIN32)
            if (SubtleButton(ICON_FA_FOLDER_OPEN "  Open the presets folder")) {
                std::error_code ec;
                std::filesystem::create_directories(RadarData::Presets::Dir(dir), ec);
                ShellExecuteW(nullptr, L"open", RadarData::Presets::Dir(dir).wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            Tip("To share a preset, send its file; to use one you were sent, put it in this folder.");
#endif
        });
    }, [&] {
        Card("##gReset", ICON_FA_ROTATE_LEFT, "Reset", "Each asks before it resets.", [&] {
            Flow flow;
            flow.Next(ButtonWidth("All settings"));
            if (ConfirmButton("All settings", "##resetSettings",
                              "Put every setting back to its default? Marker rules, landmarks and campaign progress stay.",
                              "Every option on every tab, but not the marker rules, landmarks or campaign progress."))
                ui.requestResetSettings = true;
            flow.Next(ButtonWidth("My landmarks"));
            if (ConfirmButton("My landmarks", "##resetLandmarks",
                              "Delete every landmark you picked from the map? The built-in landmarks stay.",
                              "Deletes the landmarks you added (config/targets/user.json)."))
                ui.requestResetCustomLandmarks = true;
            flow.Next(ButtonWidth("Changes to built-in landmarks"));
            if (ConfirmButton("Changes to built-in landmarks", "##resetOverrides",
                              "Undo your changes to the built-in landmarks? Landmarks you added stay.",
                              "Deletes config/targets/overrides.json."))
                ui.requestResetLandmarkOverrides = true;
        });
        Card("##gLook", ICON_FA_PALETTE, "Look", nullptr, [&] {
            Check("AltRadar's own colours", "ownColours", &cfg.OwnColours,
                  "Off: these settings follow your POE2Fixer theme, like its other tabs.");
        });
    });

    DrawDiagnostics(cfg, overlay, ctx, snap);
}

} // namespace RadarUi
