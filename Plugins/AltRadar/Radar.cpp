// Alt Radar plugin — fork of the official Radar overlay.

#include "plugin_sdk/PluginSDK.h"

#include "data/DisplayRulesStore.h"
#include "data/RadarDefaults.h"
#include "data/RadarLog.h"
#define STB_IMAGE_IMPLEMENTATION
#include "third_party/stb_image.h"
#undef STB_IMAGE_IMPLEMENTATION  // the headers below include stb_image.h for its declarations only
#include "render/RadarOverlay.h"
#include "data/Presets.h"
#include "ui/RadarUi.h"

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <optional>
#include <unordered_set>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <shlobj.h>  // SHGetFolderPathW: Documents, wherever the player moved it
#endif

namespace {

constexpr float kPickerRadiusPx = 14.f;
constexpr float kPickerRadiusSq = kPickerRadiusPx * kPickerRadiusPx;

std::string PathBaseName(const std::string& path) {
    if (const size_t slash = path.find_last_of('/'); slash != std::string::npos)
        return path.substr(slash + 1);
    return path;
}

// A room's short name: its file name without folder or extension.
std::string RoomShortName(const std::string& name) {
    std::string base = PathBaseName(name);
    if (const size_t dot = base.find_last_of('.'); dot != std::string::npos) base.resize(dot);
    return base;
}

// q is convex and its corners go round in one direction.
bool PointInQuad(const ImVec2& p, const ImVec2 (&q)[4]) {
    int sign = 0;
    for (int i = 0; i < 4; ++i) {
        const ImVec2& a = q[i];
        const ImVec2& b = q[(i + 1) % 4];
        const float cross = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
        const int s = cross > 0.f ? 1 : (cross < 0.f ? -1 : 0);
        if (s == 0) continue;
        if (sign == 0) sign = s;
        else if (s != sign) return false;
    }
    return true;
}

void EnsureRuntimeDirectories(const std::filesystem::path& pluginDir) {
    std::error_code ec;
    std::filesystem::create_directories(pluginDir / "logs", ec);
    ec.clear();
    std::filesystem::create_directories(pluginDir / "config", ec);
    ec.clear();
    std::filesystem::create_directories(pluginDir / "config" / "targets", ec);
}

} // namespace

class RadarPlugin : public PluginSDK::Plugin {
public:
    const char* GetName() const override { return "Alt Radar"; }

    bool WantsOverlay() const override { return m_overlay.cfg.OverlayEnabled; }

    void OnEnable(bool /*isGameAttached*/) override {
        if (ctx()->ImGuiContext)
            ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
#if defined(_WIN32)
        RadarData::Hotkeys::KeyStateSource() = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
        auto& identify = RadarData::IdentifyShortcut::InputSource();
        identify.gameInFront = [this] {
            const HWND game = ctx()->Game.GetGameWindow();
            return game != nullptr && GetForegroundWindow() == game;
        };
        // The cursor moves to the option and stays there: put back at once, the game could read
        // the click where the cursor was before.
        identify.click = [this](RadarData::IdentifyShortcut::Point p) {
            POINT pt{static_cast<LONG>(p.x + 0.5f), static_cast<LONG>(p.y + 0.5f)};
            if (!ClientToScreen(ctx()->Game.GetGameWindow(), &pt) || !SetCursorPos(pt.x, pt.y)) return;
            INPUT clicks[2] = {};
            clicks[0].type = clicks[1].type = INPUT_MOUSE;
            clicks[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            clicks[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
            SendInput(2, clicks, sizeof(INPUT));
        };
        wchar_t documents[MAX_PATH] = {};
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, documents)))
            m_ui.gameKeys.path = RadarData::Hotkeys::GameConfigIn(documents);
#endif

        const auto pluginDir = DirectoryPath();
        EnsureRuntimeDirectories(pluginDir);
        m_overlay.pluginDir = pluginDir;
        m_overlay.runeIcons.SetPluginDir(pluginDir);
        RadarData::RadarLog::Instance().Init(pluginDir);
        const auto generatedTargets = RadarData::TargetDatabase::EnsureEmbeddedDefaultsWritten(pluginDir);
        RadarData::RadarLog::Instance().Info("Alt Radar pluginDir: " + pluginDir.string());
        RadarData::RadarLog::Instance().Info("Alt Radar targetDir: " + generatedTargets.targetDir.string());
        RadarData::RadarLog::Instance().Info(std::string("Target defaults generated: acts=")
                                             + (generatedTargets.actsGenerated ? "yes" : "no")
                                             + " endgame="
                                             + (generatedTargets.endgameGenerated ? "yes" : "no")
                                             + " ignore="
                                             + (generatedTargets.ignoreGenerated ? "yes" : "no"));

        LoadSetup(pluginDir);
        m_overlay.walkable = ctx()->Terrain.GetWalkableGrid();

        RadarData::RadarLog::Instance().Info(std::string("Alt Radar plugin enabled, ") + AltRadar::kVersionLabel);
        ctx()->Log.Info("Alt Radar plugin enabled — see logs/altradar.log in plugin folder");
    }

    // Settings, marker rules, icons, landmarks, room targets and the never-drawn list from config/:
    // at start, and again after a preset is loaded.
    void LoadSetup(const std::filesystem::path& pluginDir) {
        std::error_code ec;
        const bool hadSettings = std::filesystem::exists(pluginDir / "config" / "settings.json", ec);
        m_overlay.cfg = RadarData::RadarConfig{};
        m_overlay.cfg.Load(pluginDir);
        if (!hadSettings) m_overlay.cfg.Save(pluginDir);
        m_overlay.icons = RadarData::IconTables{};
        m_overlay.icons.Load(pluginDir);
        try {
            RadarData::DisplayRulesStore::Load(pluginDir, m_overlay.icons.displayRules);
        } catch (const std::exception& ex) {
            const auto path = RadarData::DisplayRulesStore::PathFor(pluginDir);
            RadarData::RadarLog::Instance().Warn("display_rules load failed for " + path.string() + ": " + ex.what());
        } catch (...) {
            const auto path = RadarData::DisplayRulesStore::PathFor(pluginDir);
            RadarData::RadarLog::Instance().Warn("display_rules load failed for " + path.string() + ": unknown error");
        }
        m_overlay.targets.Load(pluginDir);
        m_overlay.roomTargets.Load(pluginDir);
        if (const size_t moved = m_overlay.roomTargets.Adopt(m_overlay.targets)) {
            m_overlay.roomTargets.Save(pluginDir);
            m_overlay.targets.SaveUser(pluginDir);
            RadarData::RadarLog::Instance().Info("Moved " + std::to_string(moved)
                                                 + " room targets from user.json to rooms.json");
        }
        m_overlay.cache.Clear();
        m_overlay.cache.InvalidatePoi();
    }

    void OnDisable() override {
        RadarData::IdentifyShortcut::InputSource() = {};  // its calls reach this plugin's context
        const auto pluginDir = DirectoryPath();
        if (m_ui.displayRulesDirty) {
            RadarData::DisplayRulesStore::EnsureStableIds(m_overlay.icons.displayRules);
            std::string note;
            if (RadarData::DisplayRulesStore::Save(pluginDir, m_overlay.icons.displayRules, note)) {
                if (!note.empty()) RadarData::RadarLog::Instance().Info(note);
                m_ui.displayRulesDirty = false;
            } else {
                RadarData::RadarLog::Instance().Warn(note);
            }
        }
        EndPickerMode();
        SetSleepingScan(false);
        m_overlay.paths.Release();  // stops the path worker
        m_overlay.walkable.Reset();
        m_overlay.terrain.Release();
        m_overlay.runeIcons.Release();
        m_overlay.cache.Clear();
        RadarData::RadarLog::Instance().Info("Alt Radar plugin disabled");
        RadarData::RadarLog::Instance().Shutdown();
        ctx()->Log.Info("Alt Radar plugin disabled");
    }

    void DrawSettings() override {
        if (ctx()->ImGuiContext)
            ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));

        const auto pluginDir = DirectoryPath();
        m_overlay.pluginDir = pluginDir;
        m_overlay.runeIcons.SetPluginDir(pluginDir);
        if (m_ui.requestResetSettings) {
            m_ui.requestResetSettings = false;
            RadarData::ResetSettingsToDefaults(pluginDir, m_overlay.cfg);
            m_overlay.cache.Clear();
            m_overlay.cache.InvalidatePoi();
            RadarData::RadarLog::Instance().Info("General settings reset to defaults");
            ctx()->Log.Info("Alt Radar general settings reset to defaults");
        }
        if (m_ui.requestResetCustomLandmarks) {
            m_ui.requestResetCustomLandmarks = false;
            RadarData::ResetCustomTargets(pluginDir, m_overlay.targets);
            m_overlay.cache.Clear();
            m_overlay.cache.InvalidatePoi();
            RadarData::RadarLog::Instance().Info("Custom landmarks reset");
            ctx()->Log.Info("Alt Radar custom landmarks reset");
        }
        if (!m_ui.requestLoadPreset.empty()) {
            const std::string name = std::move(m_ui.requestLoadPreset);
            m_ui.requestLoadPreset.clear();
            std::string note;
            if (RadarData::Presets::Load(pluginDir, name, AltRadar::kVersionLabel, note)) {
                m_ui.displayRulesDirty = false;  // the preset's rules replace the ones in memory
                m_ui.rulesSave.Done();
                m_ui.rulesFingerprint.clear();
                LoadSetup(pluginDir);
                RadarData::RadarLog::Instance().Info(note);
            } else {
                RadarData::RadarLog::Instance().Warn(note);
            }
            m_ui.presetNote = note;
        }
        if (m_ui.requestResetLandmarkOverrides) {
            m_ui.requestResetLandmarkOverrides = false;
            RadarData::ResetTargetOverrides(pluginDir, m_overlay.targets);
            m_overlay.cache.Clear();
            m_overlay.cache.InvalidatePoi();
            RadarData::RadarLog::Instance().Info("Landmark overrides reset");
            ctx()->Log.Info("Alt Radar landmark overrides reset");
        }

        const auto snap = m_ui.rulePickerOpen ? ctx()->Game.GetSnapshot()
                                              : ctx()->Game.GetSnapshot(static_cast<PluginSDK::EntityType>(0x7FFFFFFF));
        const bool perfCaptureEnabled =
            m_overlay.cfg.EnablePerfTimingCapture;
        const auto settingsStart = perfCaptureEnabled ? std::optional(std::chrono::steady_clock::now())
                                                      : std::nullopt;
        RadarUi::DrawSettings(m_overlay, m_ui, const_cast<PluginSDK::Context*>(ctx()), snap, pluginDir);
        if (settingsStart) {
            m_overlay.perf.RecordExternal(
                RadarPerf::OverlayPerfTiming::Section::SettingsDebugUi,
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - *settingsStart)
                    .count(),
                perfCaptureEnabled, true);
        }
    }

    void DrawUI() override {
        if (!m_overlay.cfg.OverlayEnabled || !ctx()->Game.IsInGame()) {
            SetSleepingScan(false);
            return;
        }
        if (ctx()->ImGuiContext)
            ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
        RadarUi::RunHotkeys(const_cast<PluginSDK::Context*>(ctx()), m_overlay, m_ui, DirectoryPath(),
                            [this]() -> const PluginSDK::Snapshot& { return FrameSnapshot(false); });
        if (m_ui.radarHidden) {
            SetSleepingScan(false);
            return;
        }

        const bool picking = m_ui.pickerPoiMode || m_ui.pickerEntityMode || m_ui.pickerRoomMode;
        const auto& snap = FrameSnapshot(picking);
        // Debug, off by default: the quest flags, read-only, at most once a second (data/QuestLog.h).
        const bool questLog = m_overlay.cfg.QuestLogDebug
                              || (m_overlay.cfg.CampaignEnabled && m_overlay.cfg.CampaignUseQuestLog);
        m_overlay.questLog.Update([this](uintptr_t a, void* out, size_t n) { return ctx()->Memory.Read(a, out, n); },
                                  [this] { return ctx()->Memory.GetPatternAddress("Game States"); }, questLog,
                                  questLog ? RadarData::NarrowPath(snap.Player.PlayerName) : std::string{},
                                  std::chrono::steady_clock::now());
        m_overlay.UpdateCampaign(const_cast<PluginSDK::Context*>(ctx()), snap, DirectoryPath());
        m_overlay.runeIcons.SetPluginDir(DirectoryPath());

        if (picking) {
            DrawPicker(snap);  // the picker reads sleeping entities itself
            return;
        }
        m_overlay.snipe.Update(const_cast<PluginSDK::Context*>(ctx()), snap, m_overlay.cfg, DirectoryPath());
        m_overlay.snipe.Draw(const_cast<PluginSDK::Context*>(ctx()), snap, ImGui::GetBackgroundDrawList(), m_overlay.cfg);
        if (!m_overlay.memoryRead) {
            m_overlay.memoryRead = [this](uintptr_t a, void* out, size_t n) { return ctx()->Memory.Read(a, out, n); };
            m_overlay.areaInstance = [this]() -> uintptr_t {
                return RadarFar::AreaInstanceAddress(m_overlay.memoryRead, ctx()->Memory.GetPatternAddress("Game States"),
                                                     AreaChain());
            };
            m_overlay.serverData = [this]() -> uintptr_t {
                const auto& q = m_overlay.questLog.Get();
                const auto o = q.any ? q.offsets : RadarQuest::ChainOffsets{};
                const uintptr_t area = m_overlay.areaInstance();
                uint64_t sd = 0;  // PlayerInfo is inline in AreaInstance; its first qword is ServerData
                return area && m_overlay.memoryRead(area + o.serverData, &sd, sizeof(sd)) && RadarQuest::PlausiblePtr(sd)
                           ? static_cast<uintptr_t>(sd) : 0;
            };
        }
        UpdateOffsetRepair(snap);
        UpdateWispArea(snap);
        SetSleepingScan(m_overlay.cfg.ScanFarWisps && m_wispArea);
        UpdateFarScan(snap);
        UpdateSpirits(snap);
        m_overlay.mapContent.Update(const_cast<PluginSDK::Context*>(ctx()), snap, m_overlay.cfg, m_overlay.memoryRead,
                                    m_overlay.areaInstance, m_overlay.walkable);
        m_overlay.incursion.Update(const_cast<PluginSDK::Context*>(ctx()), snap, m_overlay.cfg, m_overlay.memoryRead);
        m_overlay.Draw(const_cast<PluginSDK::Context*>(ctx()), snap);
        auto* context = const_cast<PluginSDK::Context*>(ctx());
        // A window closed from its gear menu turns its setting off: keep that.
        if (RadarUi::DrawWispCounter(context, m_overlay.cfg, m_overlay.cache.entities.wispCounts, snap)
            | (m_overlay.ShouldDraw(snap) && RadarUi::DrawMapContent(context, m_overlay.cfg, m_overlay.mapContent, m_overlay.incursion.line, snap))
            | RadarUi::DrawCampaignPanel(m_overlay, context, snap)
            | RadarUi::DrawExpeditionInfo(context, m_overlay.cfg, m_overlay.expedition, snap)
            | RadarUi::DrawExpeditionRewards(context, m_overlay.cfg, m_overlay.expedition, snap))
            m_overlay.cfg.Save(DirectoryPath());
        RadarUi::RunPanelCapture(const_cast<PluginSDK::Context*>(ctx()), snap);
        RadarUi::RunMemDiffIdle(const_cast<PluginSDK::Context*>(ctx()), m_overlay);
        RadarUi::RunOffsetFinderIdle(const_cast<PluginSDK::Context*>(ctx()), m_overlay, snap);
        RadarUi::RunActionWatchIdle(const_cast<PluginSDK::Context*>(ctx()), m_overlay, m_ui, snap);
        RadarUi::SaveDisplayRulesIfDirty(m_ui, m_overlay.icons, DirectoryPath());
    }

    void SaveSettings() override {
        const auto dir = DirectoryPath();
        m_overlay.cfg.Save(dir);
        m_overlay.icons.Save(dir);
        RadarData::DisplayRulesStore::EnsureStableIds(m_overlay.icons.displayRules);
        std::string displayRulesNote;
        if (RadarData::DisplayRulesStore::Save(dir, m_overlay.icons.displayRules, displayRulesNote)) {
            if (!displayRulesNote.empty()) RadarData::RadarLog::Instance().Info(displayRulesNote);
            m_ui.displayRulesDirty = false;
        } else {
            RadarData::RadarLog::Instance().Warn(displayRulesNote);
        }
        m_overlay.targets.SaveUser(dir);
        m_overlay.roomTargets.Save(dir);
    }

private:
    RadarRender::RadarOverlay m_overlay;
    RadarUi::UiState          m_ui;
    // Far wisp deposits are sleeping entities. Like the FixerWiki Radar, scan them in the Wildwood
    // and Flotsam, and on any other map once a deposit has been seen up close.
    bool     m_wispArea = false;
    uint64_t m_wispAreaCounter = UINT64_MAX;
    bool     m_sleepingScan = false;
    bool     m_farFresh = false;  // the far scan's results changed: merge them on the next frame
    uint64_t m_farLoggedArea = UINT64_MAX;
    bool m_repairOn = true;
    std::string m_repairLogged;
    RadarFar::SpentWisps m_spentWisps;
    RadarFar::OpenedChests m_openedChests;
    uint64_t m_liveSeenTime = UINT64_MAX;  // the entity list they last saw

    // GetSnapshot() materializes every entity's strings (host calls + allocations), which DrawUI
    // cannot afford each frame (the host's watchdog disables a plugin whose DrawUI is consistently
    // over 50 ms). Fetch the entity list at most every EntityUpdateIntervalMs, or when forced; other
    // frames take a light snapshot (player, maps, area) and keep the last entity list with its
    // LastUpdateTime, so the entity cache sees nothing new until the next full fetch.
    PluginSDK::Snapshot                   m_snap;
    std::chrono::steady_clock::time_point m_lastFullSnapshot{};

    const PluginSDK::Snapshot& FrameSnapshot(bool forceEntities) {
        const auto start = std::chrono::steady_clock::now();
        // No entity has this type, and the SDK filters before materializing strings.
        auto light = ctx()->Game.GetSnapshot(static_cast<PluginSDK::EntityType>(0x7FFFFFFF));
        const bool due = forceEntities || light.AreaChangeCounter != m_snap.AreaChangeCounter
                         || (light.LastUpdateTime != m_snap.LastUpdateTime
                             && start - m_lastFullSnapshot
                                    >= std::chrono::milliseconds(m_overlay.cfg.EntityUpdateIntervalMs));
        if (due || m_farFresh) {
            m_snap = ctx()->Game.GetSnapshot();
            m_lastFullSnapshot = start;
            MergeFarEntities(m_snap);
            MergeSpirits(m_snap);
            if (m_farFresh) m_overlay.cache.InvalidatePoi();  // landmarks only the far list had
            m_farFresh = false;
        } else {
            auto entities = std::move(m_snap.Entities);
            const auto entitiesTime = m_snap.LastUpdateTime;
            m_snap = std::move(light);
            m_snap.Entities = std::move(entities);
            m_snap.LastUpdateTime = entitiesTime;
        }
        const bool capture = m_overlay.cfg.EnablePerfTimingCapture;
        m_overlay.perf.RecordExternal(
            RadarPerf::OverlayPerfTiming::Section::SnapshotFetch,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), capture,
            true);
        return m_snap;
    }

    void UpdateWispArea(const PluginSDK::Snapshot& snap) {
        if (snap.AreaChangeCounter != m_wispAreaCounter) {
            m_wispAreaCounter = snap.AreaChangeCounter;
            const std::string area = m_overlay.targets.ResolveAreaKey(snap.CurrentAreaHash, snap.CurrentAreaName);
            m_wispArea = area == "MAPUNIQUEWILDWOOD" || area == "MAPFLOTSAM";  // WorldAreas ids, 0.5.5
        }
        if (!m_wispArea)
            m_wispArea = std::any_of(snap.Entities.begin(), snap.Entities.end(), [](const PluginSDK::Entity& e) {
                return e.EntityType == PluginSDK::EntityType::AzmeriWisp;
            });
    }

    // Never EntityScan::IncludeSleeping: it returns the whole sleeping map and every decoration (tens
    // of thousands), and GetSnapshot copies each one's strings before we can skip it, so 0.6.8 tripped
    // POE2Fixer's 50 ms watchdog at once. Far entities, wisp deposits included, come from UpdateFarScan.
    // shortcut: kept for hosts that still put far deposits in the list (ids are merged once); drop it
    // once the far scan has found deposits in game.
    void SetSleepingScan(bool on) {
        if (on == m_sleepingScan) return;
        ctx()->Overlay.SetIncludeSleepingEntities(on);
        m_sleepingScan = on;
    }

    // The way to the area in memory: the quest log's once it has proven it, else what the repair found.
    RadarQuest::ChainOffsets AreaChain() const {
        const auto& q = m_overlay.questLog.Get();
        if (q.any) return q.offsets;
        return m_overlay.cfg.OffsetRepair ? m_overlay.offsetRepair.Chain() : RadarQuest::ChainOffsets{};
    }

    // Proves the plugin's own offsets against what POE2Fixer reports of the entities near you, and finds
    // the ones a game patch moved (data/OffsetRepair.h). Once an area, a small piece each frame.
    void UpdateOffsetRepair(const PluginSDK::Snapshot& snap) {
        auto& repair = m_overlay.offsetRepair;
        const bool on = m_overlay.cfg.OffsetRepair;
        if (!on && m_repairOn) repair.Reset();
        m_repairOn = on;
        const auto now = std::chrono::steady_clock::now();
        if (on && snap.State == PluginSDK::GameState::InGame) {
            if (repair.Due(snap.AreaChangeCounter, now)) {
                const auto& q = m_overlay.questLog.Get();
                repair.Begin(RepairEvidence(), q.any ? &q.offsets : nullptr, now);
            } else if (repair.Working() && repair.Step(m_overlay.memoryRead, now)) {
                std::string line;
                for (size_t i = 0; i < RadarRepair::kFieldCount; ++i) {
                    const auto f = static_cast<RadarRepair::Field>(i);
                    if (const auto s = repair.Get(f); s == RadarRepair::State::Moved || s == RadarRepair::State::Lost)
                        line += std::string(line.empty() ? "" : "; ") + RadarRepair::kFieldNames[i] + " "
                                + RadarRepair::kStateNames[static_cast<size_t>(s)] + " (" + repair.Describe(f) + ")";
                }
                if (line != m_repairLogged) RadarData::RadarLog::Instance().Info("Memory offsets: " + (line.empty() ? "ok" : line));
                m_repairLogged = line;
            }
        }
        m_overlay.mapContent.Use(repair, on);
    }

    // Straight from POE2Fixer: m_snap also holds entities the plugin read with the offsets in question.
    RadarRepair::Evidence RepairEvidence() {
        const auto fresh = ctx()->Game.GetSnapshot();
        RadarRepair::Evidence e;
        e.root = ctx()->Memory.GetPatternAddress("Game States");
        e.player = fresh.Player.Address;
        std::vector<RadarRepair::Thing> walking;
        size_t chests = 0;
        for (const auto& x : fresh.Entities) {
            if (!x.IsValid || x.IsSleeping || !x.Address || !x.Components.Render || x.Path.empty()) continue;
            RadarRepair::Thing t;
            t.id = x.Id;
            t.address = x.Address;
            t.path = RadarData::NarrowPath(x.Path);
            t.render = x.Components.Render;
            t.chest = x.Components.Chest;
            t.omp = x.Rarity >= 0 && x.Rarity <= 3 ? x.Components.OMP : 0;
            t.animated = x.Components.Animated;
            t.x = x.WorldX;
            t.y = x.WorldY;
            t.height = x.TerrainHeight;
            t.rarity = x.Rarity;
            t.opened = x.IsChestOpened;
            if (x.EntityType == PluginSDK::EntityType::Monster || x.EntityType == PluginSDK::EntityType::Player) {
                if (walking.size() < 25) walking.push_back(std::move(t));
            } else if (!t.chest || t.opened || t.rarity > 0 || ++chests <= 10) {  // leave room beside the barrels
                e.things.push_back(std::move(t));
            }
        }
        if (e.things.size() > 35) e.things.resize(35);
        for (auto& t : walking) e.things.push_back(std::move(t));
        for (const auto& m : ctx()->Game.GetAreaMods())
            if (m.statRowIndex != 0) e.areaMods.emplace_back(static_cast<int32_t>(m.statRowIndex), m.value);
        return e;
    }

    // The far scan (data/FarEntityScan.h) walks a slice of the game's sleeping map each frame: for
    // Far chests and rares anywhere, for Find far deposits where wisps are, and for the campaign
    // step's NPC, boss or chest when the guide draws a path to it (one at the far end of the area is
    // otherwise found only once it is near).
    void UpdateFarScan(const PluginSDK::Snapshot& snap) {
        auto& scan = m_overlay.farScan;
        const auto& cfg = m_overlay.cfg;
        std::string targets = CampaignFarTargets();
        if (const std::string_view terms = m_overlay.expedition.FarTerms(); !terms.empty())
            targets += (targets.empty() ? "" : "|") + std::string(terms);
        const auto& repair = m_overlay.offsetRepair;
        const bool readable = !cfg.OffsetRepair || repair.EntitiesReadable();
        // Without the rarity or the opened state every barrel and spent chest would be drawn.
        const bool told = !cfg.OffsetRepair || (!repair.Lost(RadarRepair::Field::Rarity) && !repair.Lost(RadarRepair::Field::ChestOpened));
        if (!readable) targets.clear();
        const RadarFar::Kinds kinds{cfg.FarEntityScan && readable && told, cfg.ScanFarWisps && m_wispArea && readable, std::move(targets)};
        scan.SetOffsets(cfg.OffsetRepair ? repair.Entities(false) : RadarFar::Offsets{});
        if (scan.GetKinds() != kinds) {
            scan.SetKinds(kinds);
            m_farFresh = true;
        }
        if (snap.LastUpdateTime != m_liveSeenTime) {
            m_liveSeenTime = snap.LastUpdateTime;
            std::vector<RadarFar::SpentWisps::Live> wisps;
            std::vector<uint32_t> opened;
            for (const auto& e : snap.Entities) {
                if (e.IsSleeping) continue;
                if (kinds.wisps && e.EntityType == PluginSDK::EntityType::AzmeriWisp)
                    wisps.push_back({e.Id, e.GridPositionX, e.GridPositionY});
                if (e.IsChestOpened) opened.push_back(e.Id);
            }
            if (kinds.wisps)
                m_spentWisps.Observe(snap.AreaChangeCounter, wisps, snap.Player.GridPositionX, snap.Player.GridPositionY);
            m_openedChests.Observe(snap.AreaChangeCounter, opened);
        }
        if (!kinds.Any() || snap.IsTown || snap.IsHideout || snap.State != PluginSDK::GameState::InGame) {
            if (scan.Active() || !scan.Results().empty()) {
                scan.Reset();
                m_farFresh = true;
            }
            return;
        }
        const RadarFar::ReadFn read = [this](uintptr_t a, void* out, size_t n) { return ctx()->Memory.Read(a, out, n); };
        const auto landmarks = [&] {
            std::vector<RadarData::CompiledPattern> out;
            if (!kinds.others) return out;
            for (const auto* t : m_overlay.targets.GetTargetsForArea(snap.CurrentAreaHash, snap.CurrentAreaName))
                if (auto p = RadarData::CompilePattern(t->path); p.entityOnly) out.push_back(std::move(p));
            return out;
        };
        // shortcut: a fixed 2 ms a frame; make it a setting if a slow machine needs less.
        const auto result = scan.Tick(read, snap.AreaChangeCounter, m_overlay.areaInstance, landmarks,
                                      std::chrono::steady_clock::now(), std::chrono::milliseconds(2));
        if (result == RadarFar::FarEntityScanner::TickResult::Idle) return;
        if (result == RadarFar::FarEntityScanner::TickResult::Finished) m_farFresh = true;
        if (m_farLoggedArea == snap.AreaChangeCounter) return;  // once an area, the first outcome
        m_farLoggedArea = snap.AreaChangeCounter;
        const auto& st = scan.Last();
        char line[400];
        std::snprintf(line, sizeof(line),
                      "Far entities in %s: %s; %zu nodes (%zu decorations), %zu entities read; kept %zu chests, "
                      "%zu shrines, %zu rare monsters, %zu landmarks, %zu wisp deposits, %zu campaign targets; %.1f ms over "
                      "%d frames, %zu reads",
                      snap.CurrentAreaName.c_str(), st.ended.c_str(), st.nodes, st.decorations, st.entities, st.chests,
                      st.shrines, st.monsters, st.landmarks, st.wisps, st.targets, st.ms, st.frames, st.reads);
        RadarData::RadarLog::Instance().Info(line);
    }

    // The entity globs of the campaign step the guide draws a path to, when it is in this area, and of the
    // NPCs a side quest wants seen in this town.
    std::string CampaignFarTargets() const {
        const auto& cfg = m_overlay.cfg;
        const auto& c = m_overlay.campaign;
        if (!cfg.CampaignEnabled || !cfg.CampaignPath || !cfg.EnablePathFinder) return {};
        std::string out;
        if (c.step >= 0 && c.area == RadarCampaign::kSteps[c.step].area) out = RadarCampaign::EntityGlobs(c.step);
        for (const auto* npc : m_overlay.ErrandNpcs()) out.append(out.empty() ? "" : "|").append(npc->globs);
        return out;
    }

    // Free Azmeri spirits from the game's awake map (RadarSpirits::SpiritTracker): found every 3 s, their
    // positions re-read each frame and merged with the next entity fetch.
    void UpdateSpirits(const PluginSDK::Snapshot& snap) {
        const auto& repair = m_overlay.offsetRepair;
        m_overlay.spirits.SetOffsets(m_overlay.cfg.OffsetRepair ? repair.Entities(true) : RadarSpirits::SpiritTracker::AwakeOffsets());
        const bool on = (!m_overlay.cfg.OffsetRepair || repair.EntitiesReadable()) && m_overlay.cfg.TrackAzmeriSpirits && !snap.IsTown && !snap.IsHideout && snap.State == PluginSDK::GameState::InGame;
        const RadarFar::ReadFn read = [this](uintptr_t a, void* out, size_t n) { return ctx()->Memory.Read(a, out, n); };
        // shortcut: 2 ms a frame like the far scan; the awake map is far smaller, so a pass usually ends at once.
        m_overlay.spirits.Tick(read, on, snap.AreaChangeCounter, m_overlay.areaInstance, std::chrono::steady_clock::now(),
                               std::chrono::milliseconds(2));
    }

    // Adds the tracked free spirits the live list does not have, as awake monsters with no life read.
    void MergeSpirits(PluginSDK::Snapshot& s) {
        const auto& found = m_overlay.spirits.Spirits();
        if (found.empty()) return;
        const float conv = s.WorldToGridConvertor > 1.f ? s.WorldToGridConvertor : ctx()->Terrain.GetWorldToGridConvertor();
        if (!(conv > 1.f)) return;
        std::unordered_set<uint32_t> live;
        for (const auto& e : s.Entities) live.insert(e.Id);
        for (const auto& f : found) {
            if (live.count(f.id)) continue;
            PluginSDK::Entity e;
            e.Id = f.id;
            e.Address = f.address;
            e.IsValid = true;
            e.EntityType = PluginSDK::EntityType::Monster;
            e.Path = f.path;
            e.WorldX = f.worldX;
            e.WorldY = f.worldY;
            e.WorldZ = f.worldZ;
            e.GridPositionX = f.worldX / conv;
            e.GridPositionY = f.worldY / conv;
            e.TerrainHeight = f.terrainZ;
            s.Entities.push_back(std::move(e));
        }
    }

    // Adds the far scan's entities to the entity list as sleeping ones; the live list wins.
    void MergeFarEntities(PluginSDK::Snapshot& s) {
        const auto& scan = m_overlay.farScan;
        if (scan.Results().empty() || scan.AreaCounter() != s.AreaChangeCounter) return;
        const float conv = s.WorldToGridConvertor > 1.f ? s.WorldToGridConvertor : ctx()->Terrain.GetWorldToGridConvertor();
        if (!(conv > 1.f)) return;
        std::unordered_set<uint32_t> live;
        for (const auto& e : s.Entities) live.insert(e.Id);
        for (const auto& f : scan.Results()) {
            if (live.count(f.id) || (f.kind == RadarFar::Kind::Wisp && m_spentWisps.Spent(f.id))
                || m_openedChests.Opened(f.id))
                continue;
            PluginSDK::Entity e;
            e.Id = f.id;
            e.Address = f.address;
            e.IsValid = true;
            e.IsSleeping = true;
            e.Zone = PluginSDK::NearbyZone::Far;
            e.Rarity = f.rarity;
            e.Path = f.path;
            e.WorldX = f.worldX;
            e.WorldY = f.worldY;
            e.WorldZ = f.worldZ;
            e.GridPositionX = f.worldX / conv;
            e.GridPositionY = f.worldY / conv;
            e.TerrainHeight = f.terrainZ;
            e.Components.Chest = f.chestComponent;
            e.Components.MinimapIcon = f.minimapComponent;
            e.Components.Animated = f.animatedComponent;
            e.Components.OMP = f.ompComponent;
            switch (f.kind) {
                case RadarFar::Kind::Chest:
                    e.EntityType = PluginSDK::EntityType::Chest;
                    e.EntitySubtype = RadarFar::IsStrongbox(RadarData::NarrowPath(f.path)) ? PluginSDK::EntitySubtype::Strongbox
                                      : f.rarity >= 2 ? PluginSDK::EntitySubtype::ChestRare
                                      : f.rarity == 1 ? PluginSDK::EntitySubtype::ChestMagic
                                      : PluginSDK::EntitySubtype::None;  // a campaign step's chest, a Conquerors one
                    break;
                case RadarFar::Kind::Shrine: e.EntityType = PluginSDK::EntityType::Shrine; break;
                case RadarFar::Kind::Monster: e.EntityType = PluginSDK::EntityType::Monster; break;
                case RadarFar::Kind::Wisp: e.EntityType = PluginSDK::EntityType::AzmeriWisp; break;
                case RadarFar::Kind::Landmark: break;  // only the landmark matcher looks at these
            }
            s.Entities.push_back(std::move(e));
        }
    }

    void EndPickerMode() {
        if (!m_ui.pickerPoiMode && !m_ui.pickerEntityMode && !m_ui.pickerRoomMode) return;
        m_ui.pickerPoiMode = false;
        m_ui.pickerEntityMode = false;
        m_ui.pickerRoomMode = false;
        m_ui.pickerForIgnore = false;
        ctx()->Overlay.SetIncludeSleepingEntities(false);
        m_sleepingScan = false;  // the next frame turns the wisp scan back on if wanted
        ctx()->Overlay.SetWantsOverlayInput(false);
    }

    void DrawPicker(const PluginSDK::Snapshot& snap) {
        ctx()->Overlay.SetIncludeSleepingEntities(true);
        ctx()->Overlay.SetWantsOverlayInput(true);

        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            EndPickerMode();
            return;
        }

        ImVec2 screenSize(static_cast<float>(snap.ScreenWidth),
                          static_cast<float>(snap.ScreenHeight));
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(screenSize);
        ImGui::Begin("##radar_picker", nullptr,
                      ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
                          | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground
                          | ImGuiWindowFlags_NoScrollbar);
        ImGui::InvisibleButton("##hit", screenSize);
        const bool clicked = ImGui::IsItemClicked();
        const ImVec2 mouse = ImGui::GetMousePos();
        ImGui::End();

        ImDrawList* dl = ImGui::GetForegroundDrawList();
        if (!dl) return;

        if (m_ui.pickerPoiMode) {
            auto* gameCtx = const_cast<PluginSDK::Context*>(ctx());
            struct Hit { PluginSDK::TgtLocation loc; ImVec2 pos; float distSq; };
            std::vector<Hit> hits;

            ctx()->Terrain.EnumerateTgtLocations([&](const PluginSDK::TgtLocation& loc) {
                const float tz = ctx()->Terrain.GetTerrainHeight(static_cast<int>(loc.X),
                                                                 static_cast<int>(loc.Y));
                const auto scr =
                    RadarRender::ProjectGridToScreen(gameCtx, snap, loc.X, loc.Y, tz);
                if (!scr.valid) return true;
                const float dx = mouse.x - scr.sx;
                const float dy = mouse.y - scr.sy;
                const float distSq = dx * dx + dy * dy;
                if (distSq < kPickerRadiusSq) hits.push_back({loc, ImVec2(scr.sx, scr.sy), distSq});
                return true;
            });

            const Hit* nearestHit = nullptr;
            for (const auto& h : hits)
                if (!nearestHit || h.distSq < nearestHit->distSq) nearestHit = &h;
            const PluginSDK::TgtLocation* nearest = nearestHit ? &nearestHit->loc : nullptr;

            if (nearest) {
                for (const auto& h : hits) {
                    const bool isNearest = &h == nearestHit;
                    dl->AddCircleFilled(h.pos, isNearest ? 9.f : 6.f,
                                        isNearest ? IM_COL32(0, 255, 255, 255)
                                                  : IM_COL32(255, 255, 0, 120));
                }
                dl->AddText(ImVec2(12.f, 32.f), IM_COL32(200, 255, 200, 255),
                            nearest->Path.c_str());
            }

            if (clicked && nearest) {
                m_ui.editTarget = {};
                m_ui.editTarget.path = nearest->Path;
                m_ui.editTarget.name = PathBaseName(nearest->Path);
                m_ui.editTarget.category = "User";
                m_ui.editTarget.enabled = true;
                m_ui.editTarget.showIcon = false;
                m_ui.editTarget.hasAnchor = true;
                m_ui.editTarget.anchorGridX = nearest->X;
                m_ui.editTarget.anchorGridY = nearest->Y;
                m_ui.editTarget.anchorTileX = nearest->TileX;
                m_ui.editTarget.anchorTileY = nearest->TileY;
                m_ui.editAreaKey = m_overlay.targets.ResolveAreaKey(snap.CurrentAreaHash,
                                                                    snap.CurrentAreaName);
                m_ui.editGlobal = false;
                m_ui.editIsNew = true;
                m_ui.editStorageIndex = SIZE_MAX;
                m_ui.editModalOpen = true;
                EndPickerMode();
            }
        }

        if (m_ui.pickerEntityMode) {
            auto* gameCtx = const_cast<PluginSDK::Context*>(ctx());
            struct Hit { const PluginSDK::Entity* ent; ImVec2 pos; float distSq; };
            std::vector<Hit> hits;

            for (const auto& e : snap.Entities) {
                if (!e.IsValid) continue;
                if (e.EntityState == PluginSDK::EntityState::Useless) continue;
                if (e.EntityType != PluginSDK::EntityType::Monster
                    && e.EntityType != PluginSDK::EntityType::Chest
                    && e.EntityType != PluginSDK::EntityType::NPC)
                    continue;
                const auto scr = RadarRender::ProjectEntityToScreen(gameCtx, snap, e);
                if (!scr.valid) continue;
                const float dx = mouse.x - scr.sx;
                const float dy = mouse.y - scr.sy;
                const float distSq = dx * dx + dy * dy;
                if (distSq < kPickerRadiusSq) hits.push_back({&e, ImVec2(scr.sx, scr.sy), distSq});
            }

            const Hit* nearestHit = nullptr;
            for (const auto& h : hits)
                if (!nearestHit || h.distSq < nearestHit->distSq) nearestHit = &h;
            const PluginSDK::Entity* nearestEnt = nearestHit ? nearestHit->ent : nullptr;

            if (nearestEnt) {
                for (const auto& h : hits) {
                    const bool isNearest = &h == nearestHit;
                    dl->AddCircleFilled(h.pos, isNearest ? 8.f : 5.f,
                                        isNearest ? IM_COL32(255, 128, 0, 255)
                                                  : IM_COL32(200, 200, 200, 120));
                }
                const std::string path = RadarUi::WideToUtf8(nearestEnt->Path);
                dl->AddText(ImVec2(12.f, 32.f), IM_COL32(255, 200, 150, 255), path.c_str());
            }

            if (clicked && nearestEnt && m_ui.pickerForIgnore) {
                const std::string path = RadarUi::WideToUtf8(nearestEnt->Path);  // exact; widen it in the Ignore tab
                m_overlay.targets.AddIgnore(PathBaseName(path), path);
                m_overlay.targets.SaveIgnore(DirectoryPath());
                m_overlay.cache.InvalidatePoi();
                EndPickerMode();
                return;
            }
            if (clicked && nearestEnt) {
                m_ui.editTarget = {};
                std::string path = RadarUi::WideToUtf8(nearestEnt->Path);
                if (path.find('*') == std::string::npos) path += '*';
                m_ui.editTarget.path = path;
                m_ui.editTarget.name = PathBaseName(path);
                m_ui.editTarget.category = "User";
                m_ui.editTarget.enabled = true;
                m_ui.editTarget.showIcon = true;
                m_ui.editTarget.expectedCount = 1;
                m_ui.editAreaKey = m_overlay.targets.ResolveAreaKey(snap.CurrentAreaHash,
                                                                    snap.CurrentAreaName);
                m_ui.editGlobal = false;
                m_ui.editIsNew = true;
                m_ui.editStorageIndex = SIZE_MAX;
                m_ui.editModalOpen = true;
                EndPickerMode();
            }
        }

        if (m_ui.pickerRoomMode) DrawRoomPicker(snap, dl, mouse, clicked);

        dl->AddText(ImVec2(12, 12), IM_COL32(255, 255, 255, 255),
                    m_ui.pickerPoiMode
                        ? "Click nearest yellow marker (cyan = selected, Esc to cancel)"
                        : m_ui.pickerRoomMode ? "Click a room to mark rooms like it (Esc to cancel)"
                        : m_ui.pickerForIgnore ? "Click an entity to ignore it (Esc to cancel)"
                                              : "Click nearest entity marker (Esc to cancel)");
    }

    // Outlines every room of the area on the map; clicking one opens the editor for a room target.
    void DrawRoomPicker(const PluginSDK::Snapshot& snap, ImDrawList* dl, const ImVec2& mouse,
                        bool clicked) {
        const auto rooms = ctx()->Terrain.GetAreaRooms();
        const char* status = !rooms.Supported      ? "This POE2Fixer version does not report rooms."
                             : !rooms.Ready         ? "Rooms are still loading..."
                             : !snap.LargeMap.IsVisible ? "Open the large map to pick a room."
                                                         : nullptr;
        if (status) {
            dl->AddText(ImVec2(12.f, 32.f), IM_COL32(255, 200, 120, 255), status);
            return;
        }
        constexpr float kTileCells = 23.f;  // one tile spans 23 grid cells (PluginSDK::AreaRoom)
        auto* gameCtx = const_cast<PluginSDK::Context*>(ctx());
        const PluginSDK::AreaRoom* hovered = nullptr;
        ImVec2 hoveredQuad[4];
        float hoveredDistSq = 0.f;
        for (const auto& room : rooms.Rooms) {
            const float z = ctx()->Terrain.GetTerrainHeight(static_cast<int>(room.GridX),
                                                           static_cast<int>(room.GridY));
            const float x0 = room.MinTileX * kTileCells, y0 = room.MinTileY * kTileCells;
            const float x1 = room.MaxTileX * kTileCells, y1 = room.MaxTileY * kTileCells;
            const float corners[4][2] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
            ImVec2 quad[4];
            bool onScreen = true;
            for (int i = 0; i < 4 && onScreen; ++i) {
                const auto s = RadarRender::ProjectGridToScreen(gameCtx, snap, corners[i][0], corners[i][1], z);
                onScreen = s.valid;
                quad[i] = ImVec2(s.sx, s.sy);
            }
            const auto centre = RadarRender::ProjectGridToScreen(gameCtx, snap, room.GridX, room.GridY, z);
            if (!onScreen || !centre.valid) continue;
            dl->AddPolyline(quad, 4, IM_COL32(255, 255, 0, 110), ImDrawFlags_Closed, 1.f);
            const std::string label = RoomShortName(room.Name);
            const ImVec2 size = ImGui::CalcTextSize(label.c_str());
            dl->AddText(ImVec2(centre.sx - size.x * 0.5f, centre.sy - size.y * 0.5f),
                        IM_COL32(255, 255, 160, 200), label.c_str());
            if (!PointInQuad(mouse, quad)) continue;
            const float dx = mouse.x - centre.sx, dy = mouse.y - centre.sy;
            if (hovered && dx * dx + dy * dy >= hoveredDistSq) continue;  // nested rooms: nearest centre wins
            hovered = &room;
            hoveredDistSq = dx * dx + dy * dy;
            std::copy(std::begin(quad), std::end(quad), hoveredQuad);
        }
        if (!hovered) return;

        dl->AddPolyline(hoveredQuad, 4, IM_COL32(0, 255, 255, 255), ImDrawFlags_Closed, 2.5f);
        ImGui::SetTooltip("%s\ntiles %d,%d - %d,%d  centre %.0f, %.0f", hovered->Name.c_str(),
                          hovered->MinTileX, hovered->MinTileY, hovered->MaxTileX, hovered->MaxTileY,
                          hovered->GridX, hovered->GridY);
        if (!clicked) return;
        const std::string area = m_overlay.targets.ResolveAreaKey(snap.CurrentAreaHash, snap.CurrentAreaName);
        RadarData::RoomTarget room;
        room.pattern = hovered->Name;  // the exact room; widen it with * in the editor
        room.category = m_overlay.targets.IsEndgameArea(area, snap.CurrentAreaLevel) ? "Endgame" : "Acts";
        room.area = area;
        room.look.name = RoomShortName(hovered->Name);
        room.look.category = "User";
        room.look.showIcon = true;
        room.look.expectedCount = 0;
        m_ui.editRoom = room;
        m_ui.editRoomIndex = SIZE_MAX;
        m_ui.editRoomGlobal = false;
        m_ui.editRoomOpen = true;
        EndPickerMode();
    }
};

extern "C" PLUGIN_API PluginSDK::Plugin* CreatePlugin() { return new RadarPlugin(); }

extern "C" PLUGIN_API void DestroyPlugin(PluginSDK::Plugin* p) { delete p; }

// Required by POE2Fixer since 2026-10-22: the host checks this before CreatePlugin.
// String literals only: the POEFixer publish tool reads this block as text.
// Keep the version equal to kVersion in data/AltRadarVersion.h.
POEFIXER_PLUGIN_INFO(
    "AltRadar",
    "Alt Radar",
    "1.1.5",
    "torx10",
    "Radar overlay for the in-game large map: monsters, NPCs, chests, POI landmarks and the walkable map.")
