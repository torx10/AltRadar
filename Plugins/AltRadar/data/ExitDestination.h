#pragma once

// Where an exit leads, read from game memory. An AreaTransition component points at the
// destination's WorldAreas row, whose Id (or Name) is a pointer to UTF-16 text. The slot is not
// known, so each of the first slots is tried and only text that is a known area code counts: a wrong
// slot cannot pass that, so no offset needs keeping up with patches. Read-only.

#include "CampaignGuide.h"
#include "QuestLog.h"

#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>

namespace RadarData {

// The area code the exit at `component` leads to, or "" when no slot holds a known area code other
// than `here` (the area the exit is in).
inline std::string ReadExitDestination(const RadarQuest::ReadFn& read, uintptr_t component, std::string_view here) {
    uint64_t slots[24] = {};
    if (!component || !read(component, slots, sizeof(slots))) return {};
    for (size_t i = 1; i < std::size(slots); ++i) {
        if (!RadarQuest::PlausiblePtr(slots[i])) continue;
        for (const uint64_t field : {0ull, 8ull}) {
            uint64_t text = 0;
            if (!read(static_cast<uintptr_t>(slots[i] + field), &text, sizeof(text)) || text < 0x10000
                || text >= 0x7FFFFFFFFFFFull || (text & 1))
                continue;
            uint16_t chars[24] = {};
            if (!read(static_cast<uintptr_t>(text), chars, sizeof(chars) - 2)) continue;
            std::string code;
            for (const uint16_t c : chars) {
                if (c == 0) break;
                if (c > 127) {
                    code.clear();
                    break;
                }
                code.push_back(static_cast<char>(c));
            }
            if (!code.empty() && code != here && RadarCampaign::FindArea(code)) return code;
        }
    }
    return {};
}

} // namespace RadarData
