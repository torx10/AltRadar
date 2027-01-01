#pragma once

// Landmarks: the built-in lists (config/targets/acts.json, endgame.json, ignore.json, written from
// the embedded copies at start) and the player's own (config/targets/user.json), indexed by area.

#include "EmbeddedTargets.h"
#include "PathMatcher.h"
#include "RadarConfig.h"
#include "RadarLog.h"
#include "RadarTypes.h"
#include "TargetOverridesStore.h"

#include <algorithm>
#include <string_view>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <unordered_map>
#include <vector>

#include "../third_party/json.hpp"

namespace RadarData {

class TargetDatabase {
public:
    struct DefaultFileGenerationResult {
        std::filesystem::path targetDir;
        bool actsGenerated = false;
        bool endgameGenerated = false;
        bool ignoreGenerated = false;
    };

    std::vector<TargetEntry> storage;
    std::unordered_map<std::string, std::vector<size_t>> byArea;
    std::unordered_map<std::string, std::string>         areaSource;
    std::unordered_map<std::string, std::string>         areaDisplayNames;
    std::vector<size_t> actsGlobalTargets;
    std::vector<size_t> endgameGlobalTargets;
    std::vector<std::string> targetAreaKeys;
    std::vector<std::string> targetOverrideKeys;
    std::unordered_map<std::string, TargetEntry> bundledDefaults;
    TargetOverridesStore overrides;
    PatternMatcherSet ignorePatterns;  // built from the enabled ignoreEntries
    std::vector<TargetEntry> ignoreEntries;  // config/targets/ignore.json: entities not drawn
    // Room targets an earlier build saved in user.json; RoomTargetStore::Adopt moves them to rooms.json.
    std::vector<std::pair<std::string, nlohmann::json>> legacyRoomTargets;

    static TargetEntry ParseTarget(const nlohmann::json& o, const std::string& category) {
        TargetEntry t;
        t.category = category;
        t.name = o.value("Name", "");
        t.path = o.value("Path", "");
        t.enabled = o.value("Enabled", true);
        t.showIcon = o.value("Icon", false);
        t.iconName = o.value("IconName", "");
        t.iconSize = o.value("IconSize", 30.f);
        t.expectedCount = o.value("ExpectedCount", 1);
        t.markerShape = ParseMarkerShape(o.value("MarkerShape",
                                                 std::string(MarkerShapeName(DefaultTargetMarkerShape()))));
        if (t.markerShape == MarkerShape::None) t.markerShape = DefaultTargetMarkerShape();
        if (o.contains("MarkerColor") && o["MarkerColor"].is_array() && o["MarkerColor"].size() >= 4) {
            auto& a = o["MarkerColor"];
            t.markerColor = {static_cast<uint8_t>(a[0].get<int>()),
                             static_cast<uint8_t>(a[1].get<int>()),
                             static_cast<uint8_t>(a[2].get<int>()),
                             static_cast<uint8_t>(a[3].get<int>())};
        }
        if (o.contains("NameColor") && o["NameColor"].is_string())
            t.nameColor = ParseRgbString(o["NameColor"].get<std::string>(), t.nameColor);
        if (o.contains("BGColor") && o["BGColor"].is_string())
            t.bgColor = ParseRgbString(o["BGColor"].get<std::string>(), t.bgColor);
        if (o.contains("AnchorGridX") && o.contains("AnchorGridY")) {
            t.anchorGridX = o.value("AnchorGridX", 0.f);
            t.anchorGridY = o.value("AnchorGridY", 0.f);
            t.hasAnchor = true;
            t.anchorTileX = o.value("AnchorTileX", 0);
            t.anchorTileY = o.value("AnchorTileY", 0);
        }
        t.drawPath = o.value("DrawPath", false);
        return t;
    }

    static nlohmann::json WriteTarget(const TargetEntry& t) {
        nlohmann::json o = {
            {"Name", t.name},
            {"Path", t.path},
            {"Enabled", t.enabled},
            {"Icon", t.showIcon},
            {"IconName", t.iconName},
            {"IconSize", t.iconSize},
            {"ExpectedCount", t.expectedCount},
            {"MarkerShape", MarkerShapeName(t.markerShape)},
            {"MarkerColor", {t.markerColor.r, t.markerColor.g, t.markerColor.b, t.markerColor.a}},
            {"NameColor", std::to_string(t.nameColor.r) + ", " + std::to_string(t.nameColor.g) + ", "
                              + std::to_string(t.nameColor.b)},
            {"BGColor", std::to_string(t.bgColor.r) + ", " + std::to_string(t.bgColor.g) + ", "
                            + std::to_string(t.bgColor.b)},
        };
        if (t.drawPath) o["DrawPath"] = true;
        if (t.hasAnchor) {
            o["AnchorGridX"] = t.anchorGridX;
            o["AnchorGridY"] = t.anchorGridY;
            if (t.anchorTileX != 0 || t.anchorTileY != 0) {
                o["AnchorTileX"] = t.anchorTileX;
                o["AnchorTileY"] = t.anchorTileY;
            }
        }
        return o;
    }

    static std::filesystem::path TargetConfigDir(const std::filesystem::path& pluginDir) {
        return pluginDir / "config" / "targets";
    }

    static bool DecodeBase64(std::string_view input, std::string& out) {
        static constexpr unsigned char invalid = 255;
        unsigned char table[256];
        std::fill(table, table + 256, invalid);
        for (unsigned char c = 'A'; c <= 'Z'; ++c) table[c] = c - 'A';
        for (unsigned char c = 'a'; c <= 'z'; ++c) table[c] = c - 'a' + 26;
        for (unsigned char c = '0'; c <= '9'; ++c) table[c] = c - '0' + 52;
        table[static_cast<unsigned char>('+')] = 62;
        table[static_cast<unsigned char>('/')] = 63;

        out.clear();
        out.reserve(input.size() * 3 / 4);
        int val = 0;
        int bits = -8;
        for (unsigned char c : input) {
            if (c == '=') break;
            const unsigned char decoded = table[c];
            if (decoded == invalid) return false;
            val = (val << 6) | decoded;
            bits += 6;
            if (bits >= 0) {
                out.push_back(static_cast<char>((val >> bits) & 0xff));
                bits -= 8;
            }
        }
        return true;
    }

    static bool WriteEmbeddedFileIfMissing(const std::filesystem::path& path,
                                           std::string_view content,
                                           const char* label,
                                           bool* generated = nullptr) {
        std::error_code ec;
        if (generated) *generated = false;
        if (std::filesystem::exists(path, ec)) return true;
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            RadarLog::Instance().Warn(std::string("Failed to create directory for ") + label
                                      + ": " + ec.message());
            return false;
        }
        if (!WriteFileAtomic(path, content)) {
            RadarLog::Instance().Warn(std::string("Failed to write ") + label + ": " + path.string());
            return false;
        }
        if (generated) *generated = true;
        RadarLog::Instance().Info(std::string("Generated default ") + label + ": " + path.string());
        return true;
    }

    // FNV-1a 64 of every acts.json a release has written, line ends stripped of '\r'. Edits to
    // landmarks live in user.json and the overrides, so a file still equal to one of these was
    // never touched by hand and is replaced by the current list; a hand-edited one is kept (and
    // only gains whole new areas, LoadBuiltInAreasMissingFrom). Add the new hash whenever the
    // list changes (the self-test checks the current one is here).
    // The 2026-12-13 list takes landmarks and names from GameHelper2's
    // Plugins/Radar/important_tgt_files.txt (Gordin/GameHelper2 ce40c41): no licence (THIRD_PARTY.md).
    // The 2026-12-22 list adds two more from it (9e922bb).
    static constexpr uint64_t kShippedActsHashes[] = {
        0x3f31ce6da066e712ull,  // to 2026-12-12: Acts 1-4, Interludes, endgame
        0x8a39c09ee0685127ull,  // 2026-12-12: Acts 5 and 6
        0x8a87a7ae04601629ull,  // 2026-12-13: GameHelper2's landmarks merged in
        0x2d7b6cb8c7269fadull,  // 2026-12-13: and its entity: / minimap: landmarks
        0xab17f95316a9ba1bull,  // 2026-12-14: Mud Burrow's "To the Devourer" corridor tile is the Devourer
        0xea4e4d8d3e8e8316ull,  // 2026-12-22: the Artificer's Orb pillar and The Fair Marylene
        0xcd0416f1824c8dd6ull,  // 2026-12-22: the optional places of Acts 5 and 6
        0x592665b1f6b38022ull,  // 2026-12-24: three marks at the way in
    };

    // The same for endgame.json.
    static constexpr uint64_t kShippedEndgameHashes[] = {
        0x0003f21f20dc44c7ull,  // to 2026-12-31
        0x5824a6352f0ca616ull,  // 2027-01-01: Creek and Vaal City under their live area codes
    };

    static uint64_t ListTextHash(std::string_view text) {
        uint64_t h = 0xcbf29ce484222325ull;
        for (const char c : text) {
            if (c == '\r') continue;
            h = (h ^ static_cast<unsigned char>(c)) * 0x100000001b3ull;
        }
        return h;
    }

    // Replaces an acts.json or endgame.json a release wrote and nobody edited with the current built-in list.
    static void RefreshUnedited(const std::filesystem::path& path, std::string_view builtIn,
                                const uint64_t* shipped, size_t shippedCount) {
        std::string onDisk;
        if (!ReadJsonFileText(path, onDisk)) return;
        const uint64_t have = ListTextHash(onDisk);
        if (have == ListTextHash(builtIn) || std::find(shipped, shipped + shippedCount, have) == shipped + shippedCount)
            return;
        if (WriteFileAtomic(path, builtIn))
            RadarLog::Instance().Info("Updated to the new built-in landmarks: " + path.string());
        else
            RadarLog::Instance().Warn("Failed to update the built-in landmarks: " + path.string());
    }

    static DefaultFileGenerationResult EnsureEmbeddedDefaultsWritten(const std::filesystem::path& pluginDir) {
        DefaultFileGenerationResult result;
        result.targetDir = TargetConfigDir(pluginDir);
        std::string actsJson;
        std::string endgameJson;
        std::string ignoreJson;
        if (DecodeBase64(EmbeddedTargets::kActsJsonBase64, actsJson)) {
            RefreshUnedited(result.targetDir / "acts.json", actsJson, kShippedActsHashes, std::size(kShippedActsHashes));
            WriteEmbeddedFileIfMissing(result.targetDir / "acts.json", actsJson,
                                       "acts.json", &result.actsGenerated);
        }
        else
            RadarLog::Instance().Warn("Failed to decode embedded acts.json defaults");
        if (DecodeBase64(EmbeddedTargets::kEndgameJsonBase64, endgameJson)) {
            RefreshUnedited(result.targetDir / "endgame.json", endgameJson, kShippedEndgameHashes,
                            std::size(kShippedEndgameHashes));
            WriteEmbeddedFileIfMissing(result.targetDir / "endgame.json", endgameJson,
                                       "endgame.json", &result.endgameGenerated);
        }
        else
            RadarLog::Instance().Warn("Failed to decode embedded endgame.json defaults");
        if (DecodeBase64(EmbeddedTargets::kIgnoreJsonBase64, ignoreJson))
            WriteEmbeddedFileIfMissing(result.targetDir / "ignore.json", ignoreJson,
                                       "ignore.json", &result.ignoreGenerated);
        else
            RadarLog::Instance().Warn("Failed to decode embedded ignore.json defaults");
        return result;
    }

    static bool ReadJsonFileText(const std::filesystem::path& path, std::string& out) {
        std::ifstream in(path, std::ios::binary);
        if (!in.is_open()) return false;
        std::ostringstream buffer;
        buffer << in.rdbuf();
        out = buffer.str();
        return in.good() || in.eof();
    }

    void LoadAreaJson(const nlohmann::json& j, const std::string& category) {
        if (!j.is_object()) return;
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (!it.value().is_array()) continue;
            const std::string areaKey = NormalizeAreaKey(it.key());
            std::string display = it.key();
            if (display == "*") display = "Global";
            areaDisplayNames[areaKey] = display;
            if (category != "User" || !areaSource.count(areaKey))
                areaSource[areaKey] = category;
            for (const auto& entry : it.value()) {
                if (category == "User" && entry.contains("RoomPattern")) {
                    legacyRoomTargets.emplace_back(areaKey, entry);
                    continue;
                }
                size_t idx = storage.size();
                storage.push_back(ParseTarget(entry, category));
                targetAreaKeys.push_back(areaKey);
                targetOverrideKeys.emplace_back();
                if ((areaKey == "*" || areaKey == "GLOBAL") && category != "User") {
                    if (category == "Endgame") endgameGlobalTargets.push_back(idx);
                    else actsGlobalTargets.push_back(idx);
                } else {
                    byArea[areaKey].push_back(idx);
                }
            }
        }
    }

    bool LoadAreaText(std::string_view jsonText, const std::string& category,
                      const std::string& sourceLabel, bool fallbackOnly = false) {
        try {
            const auto parsed = nlohmann::json::parse(jsonText.begin(), jsonText.end());
            LoadAreaJson(parsed, category);
            if (fallbackOnly)
                RadarLog::Instance().Warn("Using embedded default targets in memory for " + sourceLabel);
            return true;
        } catch (const std::exception& ex) {
            RadarLog::Instance().Warn("Failed to parse " + sourceLabel + ": " + ex.what());
        } catch (...) {
            RadarLog::Instance().Warn("Failed to parse " + sourceLabel);
        }
        return false;
    }

    void LoadIgnoreJson(const nlohmann::json& j) {
        auto loadArr = [&](const nlohmann::json& arr) {
            if (!arr.is_array()) return;
            for (const auto& e : arr) {
                TargetEntry entry;
                if (e.is_string()) entry.name = entry.path = e.get<std::string>();
                else if (e.is_object() && e.contains("Path")) entry = ParseTarget(e, "Ignore");
                else continue;
                ignoreEntries.push_back(std::move(entry));
            }
        };
        if (j.is_array()) loadArr(j);
        else if (j.is_object())
            for (auto it = j.begin(); it != j.end(); ++it) loadArr(it.value());
        RebuildIgnorePatterns();
    }

    void RebuildIgnorePatterns() {
        ignorePatterns.patterns.clear();
        for (const auto& e : ignoreEntries)
            if (e.enabled && !e.path.empty()) ignorePatterns.Add(e.path);
    }

    void AddIgnore(const std::string& name, const std::string& path) {
        TargetEntry e;
        e.name = name.empty() ? path : name;
        e.path = path;
        e.category = "Ignore";
        ignoreEntries.push_back(std::move(e));
        RebuildIgnorePatterns();
    }

    bool SaveIgnore(const std::filesystem::path& pluginDir) const {
        nlohmann::json j;
        j["*"] = nlohmann::json::array();
        for (const auto& e : ignoreEntries) j["*"].push_back(WriteTarget(e));
        const auto path = TargetConfigDir(pluginDir) / "ignore.json";
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        if (WriteFileAtomic(path, j.dump(4))) return true;
        RadarLog::Instance().Warn("Failed to save ignore list: " + path.string());
        return false;
    }

    bool LoadIgnoreText(std::string_view jsonText, const std::string& sourceLabel,
                        bool fallbackOnly = false) {
        try {
            const auto parsed = nlohmann::json::parse(jsonText.begin(), jsonText.end());
            LoadIgnoreJson(parsed);
            if (fallbackOnly)
                RadarLog::Instance().Warn("Using embedded ignore defaults in memory for " + sourceLabel);
            return true;
        } catch (const std::exception& ex) {
            RadarLog::Instance().Warn("Failed to parse " + sourceLabel + ": " + ex.what());
        } catch (...) {
            RadarLog::Instance().Warn("Failed to parse " + sourceLabel);
        }
        return false;
    }

    void LoadAreaFileOrEmbedded(const std::filesystem::path& path, const std::string& category,
                                std::string_view embeddedJson, const char* label) {
        std::string fileText;
        if (ReadJsonFileText(path, fileText) && LoadAreaText(fileText, category, path.string())) {
            LoadBuiltInAreasMissingFrom(fileText, embeddedJson, category, path.filename().string());
            return;
        }
        if (std::filesystem::exists(path))
            RadarLog::Instance().Warn(std::string("Falling back to embedded default for corrupt target file: ")
                                      + path.string());
        LoadAreaText(embeddedJson, category, std::string(label), true);
    }

    // The file is written once, on first run, and releases ship only the DLL, so areas added to the
    // built-in list later (Acts 5 and 6) would never reach an existing install. Edits to landmarks
    // live in user.json and the overrides, so filling in whole missing areas undoes none of them.
    void LoadBuiltInAreasMissingFrom(std::string_view fileText, std::string_view embeddedJson,
                                     const std::string& category, const std::string& fileName) {
        try {
            const auto onDisk = nlohmann::json::parse(fileText.begin(), fileText.end());
            const auto builtIn = nlohmann::json::parse(embeddedJson.begin(), embeddedJson.end());
            if (!onDisk.is_object() || !builtIn.is_object()) return;
            std::set<std::string> have;
            for (auto it = onDisk.begin(); it != onDisk.end(); ++it) have.insert(NormalizeAreaKey(it.key()));
            nlohmann::json missing = nlohmann::json::object();
            for (auto it = builtIn.begin(); it != builtIn.end(); ++it)
                if (!have.count(NormalizeAreaKey(it.key()))) missing[it.key()] = it.value();
            if (missing.empty()) return;
            LoadAreaJson(missing, category);
            RadarLog::Instance().Info("Added " + std::to_string(missing.size()) + " built-in areas missing from "
                                      + fileName);
        } catch (...) {
            RadarLog::Instance().Warn("Could not add built-in areas missing from " + fileName);
        }
    }

    void LoadIgnoreFileOrEmbedded(const std::filesystem::path& path, std::string_view embeddedJson,
                                  const char* label) {
        std::string fileText;
        if (ReadJsonFileText(path, fileText) && LoadIgnoreText(fileText, path.string())) return;
        if (std::filesystem::exists(path)) {
            RadarLog::Instance().Warn(std::string("Falling back to embedded default for corrupt ignore file: ")
                                      + path.string());
            BackupUnreadableFile(path);
        }
        LoadIgnoreText(embeddedJson, std::string(label), true);
    }

    void LoadAreaFile(const std::filesystem::path& path, const std::string& category) {
        if (!std::filesystem::exists(path)) return;
        std::ifstream in(path);
        if (!in.is_open()) return;
        nlohmann::json j;
        try {
            in >> j;
            LoadAreaJson(j, category);
        } catch (const std::exception& ex) {
            RadarLog::Instance().Warn("Skipping target file " + path.string() + ": " + ex.what());
            BackupUnreadableFile(path);
        } catch (...) {
            RadarLog::Instance().Warn("Skipping target file " + path.string() + ": parse failed");
            BackupUnreadableFile(path);
        }
    }

    void Load(const std::filesystem::path& pluginDir) {
        storage.clear();
        byArea.clear();
        areaSource.clear();
        areaDisplayNames.clear();
        actsGlobalTargets.clear();
        endgameGlobalTargets.clear();
        targetAreaKeys.clear();
        targetOverrideKeys.clear();
        bundledDefaults.clear();
        overrides.Clear();
        ignorePatterns.patterns.clear();
        ignoreEntries.clear();
        legacyRoomTargets.clear();
        const auto targetDir = TargetConfigDir(pluginDir);
        std::string actsJson;
        std::string endgameJson;
        std::string ignoreJson;
        if (!DecodeBase64(EmbeddedTargets::kActsJsonBase64, actsJson))
            RadarLog::Instance().Warn("Failed to decode embedded acts.json defaults");
        if (!DecodeBase64(EmbeddedTargets::kEndgameJsonBase64, endgameJson))
            RadarLog::Instance().Warn("Failed to decode embedded endgame.json defaults");
        if (!DecodeBase64(EmbeddedTargets::kIgnoreJsonBase64, ignoreJson))
            RadarLog::Instance().Warn("Failed to decode embedded ignore.json defaults");
        auto countGroupsFor = [&](const std::string& source) {
            size_t count = 0;
            for (const auto& [_, areaSourceName] : areaSource)
                if (areaSourceName == source) ++count;
            return count;
        };
        size_t beforeTargets = storage.size();
        LoadAreaFileOrEmbedded(targetDir / "acts.json", "Acts", actsJson,
                               "embedded acts defaults");
        RadarLog::Instance().Info("Target load Acts: groups=" + std::to_string(countGroupsFor("Acts"))
                                  + " targets=" + std::to_string(storage.size() - beforeTargets));
        beforeTargets = storage.size();
        LoadAreaFileOrEmbedded(targetDir / "endgame.json", "Endgame", endgameJson,
                               "embedded endgame defaults");
        RadarLog::Instance().Info("Target load Endgame: groups=" + std::to_string(countGroupsFor("Endgame"))
                                  + " targets=" + std::to_string(storage.size() - beforeTargets));
        const size_t ignoreBefore = ignorePatterns.patterns.size();
        LoadIgnoreFileOrEmbedded(targetDir / "ignore.json", ignoreJson,
                                 "embedded ignore defaults");
        RadarLog::Instance().Info("Target load Ignore: patterns="
                                  + std::to_string(ignorePatterns.patterns.size() - ignoreBefore));
        const auto userPath = pluginDir / "config" / "targets" / "user.json";
        if (std::filesystem::exists(userPath)) {
            beforeTargets = storage.size();
            LoadAreaFile(userPath, "User");
            RadarLog::Instance().Info("Target load User: groups=" + std::to_string(countGroupsFor("User"))
                                      + " targets=" + std::to_string(storage.size() - beforeTargets));
        }

        CaptureBundledDefaults();
        overrides.Load(pluginDir);
        ApplyOverrides();

        RadarLog::Instance().Info("TargetDatabase loaded: " + std::to_string(storage.size())
                                  + " targets, " + std::to_string(byArea.size()) + " areas");
    }

    bool SaveUser(const std::filesystem::path& pluginDir) const {
        nlohmann::json j = nlohmann::json::object();
        for (const auto& [area, indices] : byArea) {
            nlohmann::json arr = nlohmann::json::array();
            for (size_t idx : indices) {
                if (idx >= storage.size() || storage[idx].category != "User") continue;
                arr.push_back(WriteTarget(storage[idx]));
            }
            if (!arr.empty()) j[area] = arr;
        }
        const auto path = pluginDir / "config" / "targets" / "user.json";
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            RadarLog::Instance().Warn("Failed to create target config directory: " + ec.message());
            return false;
        }
        if (!WriteFileAtomic(path, j.dump(4))) {
            RadarLog::Instance().Warn("Failed to write user target file: " + path.string());
            return false;
        }
        return true;
    }

    static bool SameColor(const Rgba8& a, const Rgba8& b) {
        return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
    }

    std::string StableTargetKey(size_t idx) const {
        if (idx >= storage.size()) return {};
        if (idx < targetOverrideKeys.size() && !targetOverrideKeys[idx].empty())
            return targetOverrideKeys[idx];
        const auto& t = storage[idx];
        const std::string area = idx < targetAreaKeys.size() ? targetAreaKeys[idx] : "";
        return t.category + "|" + DisplayNameForArea(area) + "|" + t.name + "|" + t.path;
    }

    void CaptureBundledDefaults() {
        targetOverrideKeys.resize(storage.size());
        for (size_t idx = 0; idx < storage.size(); ++idx) {
            if (storage[idx].category == "User") continue;
            const auto& t = storage[idx];
            const std::string area = idx < targetAreaKeys.size() ? targetAreaKeys[idx] : "";
            const std::string key = t.category + "|" + DisplayNameForArea(area) + "|" + t.name + "|" + t.path;
            if (!key.empty()) bundledDefaults[key] = storage[idx];
            targetOverrideKeys[idx] = key;
        }
    }

    void ApplyOverride(TargetEntry& t, const TargetOverrideEntry& o) {
        if (o.enabled) t.enabled = *o.enabled;
        if (o.name) t.name = *o.name;
        if (o.path) t.path = *o.path;
        if (o.showIcon) t.showIcon = *o.showIcon;
        if (o.iconName) t.iconName = *o.iconName;
        if (o.iconSize) t.iconSize = *o.iconSize;
        if (o.expectedCount) t.expectedCount = *o.expectedCount;
        if (o.markerShape) t.markerShape = *o.markerShape;
        if (o.markerColor) t.markerColor = *o.markerColor;
        if (o.nameColor) t.nameColor = *o.nameColor;
        if (o.bgColor) t.bgColor = *o.bgColor;
        if (o.drawPath) t.drawPath = *o.drawPath;
    }

    void ApplyOverrides() {
        for (size_t idx = 0; idx < storage.size(); ++idx) {
            if (storage[idx].category == "User") continue;
            const std::string key = StableTargetKey(idx);
            auto it = overrides.entries.find(key);
            if (it != overrides.entries.end()) ApplyOverride(storage[idx], it->second);
        }
    }

    bool SaveBundledOverride(size_t idx, const std::filesystem::path& pluginDir) {
        if (idx >= storage.size() || storage[idx].category == "User") return false;
        const std::string key = StableTargetKey(idx);
        auto defIt = bundledDefaults.find(key);
        if (key.empty() || defIt == bundledDefaults.end()) return false;
        const auto& t = storage[idx];
        const auto& d = defIt->second;
        TargetOverrideEntry o;
        o.key = key;
        if (t.enabled != d.enabled) o.enabled = t.enabled;
        if (t.name != d.name) o.name = t.name;
        if (t.path != d.path) o.path = t.path;
        if (t.showIcon != d.showIcon) o.showIcon = t.showIcon;
        if (t.iconName != d.iconName) o.iconName = t.iconName;
        if (t.iconSize != d.iconSize) o.iconSize = t.iconSize;
        if (t.expectedCount != d.expectedCount) o.expectedCount = t.expectedCount;
        if (t.markerShape != d.markerShape) o.markerShape = t.markerShape;
        if (!SameColor(t.markerColor, d.markerColor)) o.markerColor = t.markerColor;
        if (!SameColor(t.nameColor, d.nameColor)) o.nameColor = t.nameColor;
        if (!SameColor(t.bgColor, d.bgColor)) o.bgColor = t.bgColor;
        if (t.drawPath != d.drawPath) o.drawPath = t.drawPath;
        if (!o.enabled && !o.name && !o.path && !o.showIcon && !o.iconName && !o.iconSize && !o.expectedCount
            && !o.markerShape && !o.markerColor && !o.nameColor && !o.bgColor && !o.drawPath) {
            overrides.entries.erase(key);
        } else {
            overrides.entries[key] = std::move(o);
        }
        return overrides.Save(pluginDir);
    }

    static bool SameTargetIdentity(const TargetEntry& a, const TargetEntry& b) {
        if (a.path != b.path) return false;
        if (a.hasAnchor != b.hasAnchor) return !a.hasAnchor && !b.hasAnchor;
        if (!a.hasAnchor) return true;
        return a.anchorTileX == b.anchorTileX && a.anchorTileY == b.anchorTileY
               && a.anchorGridX == b.anchorGridX && a.anchorGridY == b.anchorGridY;
    }

    bool HasUserOverrideFor(const std::string& areaKey, const TargetEntry& candidate) const {
        auto hasMatchIn = [&](const std::vector<size_t>* indices) {
            if (!indices) return false;
            for (size_t idx : *indices) {
                if (idx >= storage.size()) continue;
                const auto& entry = storage[idx];
                if (entry.category != "User") continue;
                if (SameTargetIdentity(entry, candidate)) return true;
            }
            return false;
        };
        if (hasMatchIn(areaKey == "*" || areaKey == "GLOBAL" ? &actsGlobalTargets : nullptr))
            return true;
        if (hasMatchIn(areaKey == "*" || areaKey == "GLOBAL" ? &endgameGlobalTargets : nullptr))
            return true;
        if (const auto it = byArea.find(areaKey); it != byArea.end() && hasMatchIn(&it->second))
            return true;
        return false;
    }

    std::string DisplayNameForArea(std::string_view areaKey) const {
        const std::string key = NormalizeAreaKey(std::string(areaKey));
        if (auto it = areaDisplayNames.find(key); it != areaDisplayNames.end())
            return it->second;
        if (key == "*") return "Global";
        return key;
    }

    bool HasAreaBucket(const std::string& key) const {
        if (key.empty()) return false;
        if (key == "*" || key == "GLOBAL")
            return !actsGlobalTargets.empty() || !endgameGlobalTargets.empty();
        return byArea.find(key) != byArea.end();
    }

    // Host CurrentAreaHash is often a runtime hex id; acts.json keys use zone ids (e.g. P1_4).
    std::string ResolveAreaKey(std::string_view areaHash, std::string_view areaName) const {
        const std::string name = NormalizeAreaKey(std::string(areaName));
        const std::string hash = NormalizeAreaKey(std::string(areaHash));
        if (HasAreaBucket(name)) return name;
        if (HasAreaBucket(hash)) return hash;
        if (!name.empty()) return name;
        return hash;
    }

    std::vector<std::string> ListAreas(const std::string& source) const {
        std::vector<std::string> areas;
        for (const auto& [area, src] : areaSource) {
            if (src != source) continue;
            if (area == "*" || area == "GLOBAL") continue;
            areas.push_back(area);
        }
        std::sort(areas.begin(), areas.end());
        return areas;
    }

    // Endgame when the bundled files say so, the area id looks like a map (areas only the user added
    // have no Acts/Endgame source), or the area level is 65+ (maps are; WorldAreas 0.5.5).
    bool IsEndgameArea(std::string_view areaKey, int areaLevel = 0) const {
        const std::string key = NormalizeAreaKey(std::string(areaKey));
        const auto it = areaSource.find(key);
        return (it != areaSource.end() && it->second == "Endgame")
               || (key.size() >= 3 && (key.rfind("MAP", 0) == 0 || key.rfind("SANCTUM", 0) == 0))
               || areaLevel >= 65;
    }

    std::vector<const TargetEntry*> GetTargetsForArea(std::string_view areaHash,
                                                    std::string_view areaName = {}) const {
        std::vector<const TargetEntry*> result;
        result.reserve(32);
        auto addIndices = [&](const std::vector<size_t>& indices, const std::string& areaKey) {
            for (size_t i : indices)
                if (i < storage.size() && storage[i].enabled
                    && (storage[i].category == "User" || !HasUserOverrideFor(areaKey, storage[i])))
                    result.push_back(&storage[i]);
        };
        addIndices(actsGlobalTargets, "*");
        if (auto it = byArea.find("*"); it != byArea.end()) addIndices(it->second, "*");  // user, all areas
        const std::string key = ResolveAreaKey(areaHash, areaName);
        if (IsEndgameArea(key)) addIndices(endgameGlobalTargets, "*");
        if (auto it = byArea.find(key); it != byArea.end()) addIndices(it->second, key);
        else {
            for (const auto& [k, v] : byArea) {
                if (AreaKeysEqual(k, key)) addIndices(v, k);
            }
        }
        return result;
    }

    void AddUserTarget(const std::string& area, TargetEntry t) {
        t.category = "User";
        const std::string key = NormalizeAreaKey(area);
        size_t idx = storage.size();
        storage.push_back(std::move(t));
        targetAreaKeys.push_back(key);
        targetOverrideKeys.emplace_back();
        byArea[key].push_back(idx);
        // Keep Acts/Endgame source for bundled areas — only tag new areas as User.
        if (!areaSource.count(key)) {
            areaSource[key] = "User";
            areaDisplayNames[key] = key == "*" ? "Global" : key;
        }
    }

    void UpsertUserTarget(const std::string& area, TargetEntry t, size_t existingStorageIndex = SIZE_MAX) {
        t.category = "User";
        const std::string key = NormalizeAreaKey(area);
        if (existingStorageIndex < storage.size() && storage[existingStorageIndex].category == "User") {
            storage[existingStorageIndex] = std::move(t);
            return;
        }
        if (auto it = byArea.find(key); it != byArea.end()) {
            for (size_t idx : it->second) {
                if (idx >= storage.size() || storage[idx].category != "User") continue;
                if (SameTargetIdentity(storage[idx], t)) {
                    storage[idx] = std::move(t);
                    return;
                }
            }
        }
        AddUserTarget(key, std::move(t));
    }

    std::vector<std::string> ListUserAreas() const { return ListAreas("User"); }

    bool RemoveUserTargetFromArea(size_t storageIndex, const std::string& areaKey) {
        const std::string key = NormalizeAreaKey(areaKey);
        auto it = byArea.find(key);
        if (it == byArea.end()) return false;
        auto& indices = it->second;
        const auto pos = std::find(indices.begin(), indices.end(), storageIndex);
        if (pos == indices.end()) return false;
        indices.erase(pos);
        if (storageIndex < storage.size()) storage[storageIndex].enabled = false;
        return true;
    }
};

} // namespace RadarData
