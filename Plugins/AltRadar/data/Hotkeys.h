#pragma once

// Hotkeys: the player's key chords for a few radar actions, and the game's own key bindings, read
// from its config file, so a chord on a key the game uses is flagged and never fires. The game
// writes a binding as "<virtual-key> [<modifiers>]" (1 Shift, 2 Ctrl, 4 Alt) under [ACTION_KEYS]
// (click to move) and [WASD_ACTION_KEYS] (WASD). Both are checked: the game can switch between
// them by itself. No SDK here; Radar.cpp polls the keys through KeyStateSource().

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#include <shlobj.h>  // SHGetFolderPathW: Documents, wherever the player moved it
#endif

namespace RadarData::Hotkeys {

enum Mod : uint8_t { kShift = 1, kCtrl = 2, kAlt = 4 };  // the game's own bits

struct Chord {
    int vk = 0;        // Windows virtual-key code; 0 = unbound
    uint8_t mods = 0;  // Mod bits
    bool Bound() const { return vk != 0; }
    bool operator==(const Chord&) const = default;
};

enum Action : int { kToggleRadar, kTogglePaths, kCampaignDone, kCampaignBack, kActionCount };
inline constexpr const char* kActionIds[kActionCount] = {"ToggleRadar", "TogglePaths", "CampaignDone", "CampaignBack"};
inline constexpr const char* kActionLabels[kActionCount] = {"Radar on / off", "Paths on / off", "Campaign: step done",
                                                            "Campaign: back one step"};
using Chords = std::array<Chord, kActionCount>;

struct GameBinding {
    std::string action;  // the game's name, e.g. "use_bound_skill4"
    bool wasd = false;   // from [WASD_ACTION_KEYS]
    Chord chord;
};

inline bool IsModifierKey(int vk) { return (vk >= 0x10 && vk <= 0x12) || (vk >= 0xA0 && vk <= 0xA5); }

/// Keys a hotkey may not use: the main mouse buttons (move, attack), Enter (chat), Esc, and the
/// modifier keys on their own.
inline bool Reserved(int vk) { return vk == 0x01 || vk == 0x02 || vk == 0x0D || vk == 0x1B || IsModifierKey(vk); }

/// The bound keys of both binding sections of the game's config text (unbound "0" left out).
inline std::vector<GameBinding> ParseGameBindings(std::string_view ini) {
    std::vector<GameBinding> out;
    int section = 0;  // 0 other, 1 [ACTION_KEYS], 2 [WASD_ACTION_KEYS]
    while (!ini.empty()) {
        const size_t eol = ini.find('\n');
        std::string_view line = ini.substr(0, eol);
        ini = eol == std::string_view::npos ? std::string_view{} : ini.substr(eol + 1);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        if (line.empty()) continue;
        if (line.front() == '[') {
            section = line == "[ACTION_KEYS]" ? 1 : line == "[WASD_ACTION_KEYS]" ? 2 : 0;
            continue;
        }
        const size_t eq = line.find('=');
        if (section == 0 || eq == std::string_view::npos) continue;
        const std::string value(line.substr(eq + 1));
        char* end = nullptr;
        const long vk = std::strtol(value.c_str(), &end, 10);
        const long mods = std::strtol(end, nullptr, 10);
        if (vk <= 0 || vk > 255) continue;
        out.push_back({std::string(line.substr(0, eq)), section == 2,
                       {static_cast<int>(vk), static_cast<uint8_t>(mods & 7)}});
    }
    return out;
}

/// The game's bindings on the key of `c`, whatever their modifiers: the game may still react to
/// its key while other modifiers are held, so no chord on a key the game uses is safe.
inline std::vector<const GameBinding*> Conflicts(const Chord& c, const std::vector<GameBinding>& game) {
    std::vector<const GameBinding*> out;
    if (!c.Bound()) return out;
    for (const auto& g : game)
        if (g.chord.vk == c.vk) out.push_back(&g);
    return out;
}

/// "Skill 4", "Flask 1", "Open inventory panel": the game's action name for people.
inline std::string GameActionLabel(std::string_view action) {
    struct Prefix { std::string_view prefix, label; };
    for (const Prefix& p : {Prefix{"use_bound_skill", "Skill "}, Prefix{"use_flask_in_slot", "Flask "},
                            Prefix{"use_temporary_skill", "Temporary skill "}})
        if (action.substr(0, p.prefix.size()) == p.prefix) return std::string(p.label) + std::string(action.substr(p.prefix.size()));
    std::string out(action);
    for (char& ch : out)
        if (ch == '_') ch = ' ';
    if (!out.empty() && out[0] >= 'a' && out[0] <= 'z') out[0] = static_cast<char>(out[0] - 'a' + 'A');
    return out;
}

/// F1-F12 the game leaves free, to suggest.
inline std::vector<int> FreeFunctionKeys(const std::vector<GameBinding>& game) {
    std::vector<int> out;
    for (int vk = 0x70; vk <= 0x7B; ++vk)
        if (Conflicts({vk, 0}, game).empty()) out.push_back(vk);
    return out;
}

/// Whether a key is down now. GetAsyncKeyState on Windows; the Linux test host sets its own.
inline std::function<bool(int)>& KeyStateSource() {
#if defined(_WIN32)
    static std::function<bool(int)> source = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
#else
    static std::function<bool(int)> source = [](int) { return false; };
#endif
    return source;
}

/// True on the frame the exact chord goes down: its key and modifiers held, no other modifier.
/// Holding it fires once.
struct Trigger {
    bool wasDown = false;
    bool Pressed(const Chord& c, const std::function<bool(int)>& down) {
        bool now = c.Bound() && down(c.vk);
        for (const auto [bit, vk] : {std::pair{kShift, 0x10}, std::pair{kCtrl, 0x11}, std::pair{kAlt, 0x12}})
            now = now && ((c.mods & bit) != 0) == down(vk);
        const bool pressed = now && !wasDown;
        wasDown = now;
        return pressed;
    }
};

// shortcut: chat counts as open from the game's chat key until that key or Esc again, so chat
// opened by a click is missed and a plain-key hotkey would fire while typing there. Upgrade to the
// chat panel's control name (General > Diagnostics > Game panels) once it is captured in game.
struct ChatGuard {
    bool open = false;
    bool chatKeyWasDown = false, escWasDown = false;
    void Update(int chatVk, const std::function<bool(int)>& down) {
        const bool chat = chatVk > 0 && down(chatVk), esc = down(0x1B);
        if (chat && !chatKeyWasDown) open = !open;
        if (esc && !escWasDown) open = false;
        chatKeyWasDown = chat;
        escWasDown = esc;
    }
};

/// Documents\My Games\Path of Exile 2\poe2_production_Config.ini. The Linux test host points
/// ALTRADAR_GAME_CONFIG at its own file.
inline std::filesystem::path GameConfigPath() {
#if defined(_WIN32)
    wchar_t docs[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, docs))) return {};
    return std::filesystem::path(docs) / L"My Games" / L"Path of Exile 2" / L"poe2_production_Config.ini";
#else
    const char* path = std::getenv("ALTRADAR_GAME_CONFIG");
    return path ? std::filesystem::path(path) : std::filesystem::path{};
#endif
}

/// The game's bindings, re-read when the file changes (checked at most every 5 s), so a key
/// rebound in game counts without a restart.
struct GameKeys {
    std::filesystem::path path;
    std::vector<GameBinding> bindings;
    bool found = false;
    std::filesystem::file_time_type stamp{};
    std::chrono::steady_clock::time_point checkedAt{};

    void Refresh(std::chrono::steady_clock::time_point now) {
        if (checkedAt != std::chrono::steady_clock::time_point{} && now - checkedAt < std::chrono::seconds(5)) return;
        checkedAt = now;
        if (path.empty()) path = GameConfigPath();
        std::error_code ec;
        const auto t = std::filesystem::last_write_time(path, ec);
        if (ec) {
            found = false;
            bindings.clear();
            return;
        }
        if (found && t == stamp) return;
        std::ifstream in(path, std::ios::binary);
        if (!in) return;
        bindings = ParseGameBindings(std::string(std::istreambuf_iterator<char>(in), {}));
        stamp = t;
        found = true;
    }
    int ChatKey() const {
        for (const auto& g : bindings)
            if (g.action == "chat") return g.chord.vk;
        return 0x0D;
    }
};

/// Why a chord cannot be active, or "" when it can: a reserved key, a key the game uses, or the
/// same chord as an earlier action.
inline std::string Blocked(const Chords& chords, int action, const std::vector<GameBinding>& game,
                           const std::function<std::string(int)>& keyName) {
    const Chord& c = chords[static_cast<size_t>(action)];
    if (!c.Bound()) return {};
    if (Reserved(c.vk)) return "Not usable: the game needs " + keyName(c.vk) + ".";
    if (const auto clash = Conflicts(c, game); !clash.empty()) {
        std::string what;
        for (size_t i = 0; i < clash.size() && i < 3; ++i) {
            const std::string label = GameActionLabel(clash[i]->action);
            if (what.find(label) == std::string::npos) what += (what.empty() ? "" : ", ") + label;
        }
        return "Not active: the game uses " + keyName(c.vk) + " (" + what + ").";
    }
    for (int i = 0; i < action; ++i)
        if (chords[static_cast<size_t>(i)] == c) return std::string("Not active: same keys as \"") + kActionLabels[i] + "\".";
    return {};
}

} // namespace RadarData::Hotkeys
