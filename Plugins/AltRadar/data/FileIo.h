#pragma once

// File helpers shared by every store: atomic writes, and setting aside a file that will not parse.

#include "RadarLog.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace RadarData {

// Whether path already holds exactly text. The host saves every plugin's settings once a minute,
// and rewriting unchanged files each time is disk work on the game's thread for nothing.
inline bool FileHolds(const std::filesystem::path& path, std::string_view text) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size != text.size()) return false;
    std::ifstream in(path, std::ios::binary);
    std::string held(text.size(), '\0');
    in.read(held.data(), static_cast<std::streamsize>(held.size()));
    return in && held == text;
}

// Writes <path>.tmp and renames it over path, so a crash mid-save never leaves a half-written file.
// A file that already holds text is left alone; written says which happened.
inline bool WriteFileAtomic(const std::filesystem::path& path, std::string_view text, bool* written = nullptr) {
    if (written) *written = false;
    if (FileHolds(path, text)) return true;
    if (written) *written = true;
    auto tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        if (!out) return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (!ec) return true;
    std::filesystem::remove(tmp, ec);
    return false;
}

// The next save overwrites a file we could not read, so keep the user's copy as <path>.bad.
inline void BackupUnreadableFile(const std::filesystem::path& path) {
    auto bad = path;
    bad += ".bad";
    std::error_code ec;
    std::filesystem::copy_file(path, bad, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec)
        RadarLog::Instance().Warn("Could not back up unreadable " + path.string() + ": " + ec.message());
    else
        RadarLog::Instance().Warn("Kept a copy of unreadable " + path.string() + " as " + bad.string());
}

} // namespace RadarData
