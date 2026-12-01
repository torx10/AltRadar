#pragma once

// Presets: everything the player has set up, in one file to keep, load later or share.
//   presets/<name>.json = {"AltRadarPreset": 1, "Made": "<version>", "Files": {"<config path>": <its JSON>}}
// A preset holds the settings, the marker rules and icons, the player's landmarks and changes to
// the built-in ones, room targets and the never-drawn list. Not campaign progress (per character)
// nor the built-in landmark files (written at every start). Loading one first saves what is there
// now as "Before the last load", and a file the preset does not have is removed, so loading gives
// exactly the set-up that was saved.

#include "FileIo.h"

#include "../third_party/json.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace RadarData::Presets {

inline constexpr const char* kFiles[] = {
    "settings.json",        "display_rules.json",     "icons.json",          "targets/user.json",
    "targets/overrides.json", "targets/ignore.json", "targets/rooms.json",
};
inline constexpr const char* kBackupName = "Before the last load";

inline std::filesystem::path Dir(const std::filesystem::path& pluginDir) { return pluginDir / "presets"; }

// A name safe as a file name: letters, digits, space, - and _; at most 48 characters, trimmed.
inline std::string SafeName(std::string_view name) {
    std::string out;
    for (const char c : name)
        if (std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '-' || c == '_') out.push_back(c);
    out.erase(0, out.find_first_not_of(' '));
    out.erase(out.find_last_not_of(' ') + 1);
    if (out.size() > 48) out.resize(48);
    return out;
}

inline std::filesystem::path PathFor(const std::filesystem::path& pluginDir, std::string_view name) {
    return Dir(pluginDir) / (SafeName(name) + ".json");
}

// The saved presets' names, sorted (the backup last).
inline std::vector<std::string> List(const std::filesystem::path& pluginDir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(Dir(pluginDir), ec))
        if (entry.is_regular_file(ec) && entry.path().extension() == ".json") out.push_back(entry.path().stem().string());
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) {
        if ((a == kBackupName) != (b == kBackupName)) return b == kBackupName;
        return a < b;
    });
    return out;
}

inline bool Save(const std::filesystem::path& pluginDir, std::string_view name, std::string_view madeBy, std::string& note) {
    const std::string safe = SafeName(name);
    if (safe.empty()) {
        note = "Give the preset a name.";
        return false;
    }
    nlohmann::json j;
    j["AltRadarPreset"] = 1;
    j["Made"] = std::string(madeBy);
    j["Files"] = nlohmann::json::object();
    for (const char* rel : kFiles) {
        std::ifstream in(pluginDir / "config" / rel, std::ios::binary);
        if (!in) continue;
        auto content = nlohmann::json::parse(in, nullptr, false);
        if (content.is_discarded()) continue;  // a broken file is not carried along
        j["Files"][rel] = std::move(content);
    }
    std::error_code ec;
    std::filesystem::create_directories(Dir(pluginDir), ec);
    if (!WriteFileAtomic(PathFor(pluginDir, safe), j.dump(2))) {
        note = "Could not write " + PathFor(pluginDir, safe).string();
        return false;
    }
    note = "Saved \"" + safe + "\".";
    return true;
}

// Writes the preset's files over the set-up (after saving the current one as the backup). The
// caller reloads everything afterwards.
inline bool Load(const std::filesystem::path& pluginDir, std::string_view name, std::string_view madeBy, std::string& note) {
    std::ifstream in(PathFor(pluginDir, name), std::ios::binary);
    if (!in) {
        note = "No preset \"" + SafeName(name) + "\".";
        return false;
    }
    const auto j = nlohmann::json::parse(in, nullptr, false);
    if (!j.is_object() || !j.contains("AltRadarPreset") || !j.contains("Files") || !j["Files"].is_object()) {
        note = "\"" + SafeName(name) + "\" is not an AltRadar preset.";
        return false;
    }
    if (SafeName(name) != kBackupName) {
        std::string backupNote;
        if (!Save(pluginDir, kBackupName, madeBy, backupNote)) {
            note = "Not loaded: could not save the current set-up first. " + backupNote;
            return false;
        }
    }
    const auto& files = j["Files"];
    std::error_code ec;
    for (const char* rel : kFiles) {
        const auto target = pluginDir / "config" / rel;
        if (!files.contains(rel)) {
            std::filesystem::remove(target, ec);  // the saved set-up had none
            continue;
        }
        std::filesystem::create_directories(target.parent_path(), ec);
        if (!WriteFileAtomic(target, files[rel].dump(2))) {
            note = std::string("Stopped: could not write ") + rel + ". \"" + kBackupName + "\" has the set-up from before.";
            return false;
        }
    }
    note = "Loaded \"" + SafeName(name) + "\".";
    return true;
}

inline bool Remove(const std::filesystem::path& pluginDir, std::string_view name) {
    std::error_code ec;
    return std::filesystem::remove(PathFor(pluginDir, name), ec);
}

} // namespace RadarData::Presets
