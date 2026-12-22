#pragma once

// Draws data/Incursion.h on the maps: the crystals with their numbers, the done ones green, the next one
// ringed in gold with a line to it from the last; the altar with its count; and what each Temple
// workbench does.

#include "EntityDrawCache.h"
#include "EntityMarkers.h"
#include "MapProjection.h"
#include "data/Incursion.h"
#include "data/RadarConfig.h"
#include "plugin_sdk/PluginSDK.h"

#include <imgui.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace RadarRender {

class IncursionOverlay {
public:
    struct Place {
        uint32_t id = 0;
        float gx = 0.f, gy = 0.f, tz = 0.f;
        const char* does = nullptr;
    };
    // shortcut: one encounter an area, so a crystal is known by its number.
    std::vector<RadarIncursion::Pedestal> pedestals;
    std::vector<Place> benches;
    std::optional<Place> altar;
    bool open = false;
    RadarIncursion::Progress progress;
    std::string line;      // for the map content window
    int unreadable = 0;    // state machines whose names were not found, for the report

    void Update(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, const RadarData::RadarConfig& cfg,
                const RadarQuest::ReadFn& read) {
        const bool on = ctx && snap.State == PluginSDK::GameState::InGame && (cfg.IncursionCrystals || cfg.IncursionBenches);
        if (!on || snap.AreaChangeCounter != m_area) {
            m_area = on ? snap.AreaChangeCounter : UINT64_MAX;
            m_time = UINT64_MAX;
            pedestals.clear();
            benches.clear();
            altar.reset();
            m_names.clear();
            line.clear();
            open = false;
            unreadable = 0;
            progress = {};
            if (!on) return;
        }
        if (snap.LastUpdateTime == m_time) return;
        m_time = snap.LastUpdateTime;
        for (const auto& e : snap.Entities) {
            if (!e.IsValid || e.Path.find(L"Incursion") == std::wstring::npos) continue;
            const std::string path = RadarData::NarrowPath(e.Path);
            if (const int number = RadarIncursion::PedestalNumber(path)) {
                auto it = std::find_if(pedestals.begin(), pedestals.end(), [&](const auto& p) { return p.number == number; });
                if (it == pedestals.end()) it = pedestals.insert(pedestals.end(), RadarIncursion::Pedestal{number});
                it->gx = e.GridPositionX;
                it->gy = e.GridPositionY;
                it->tz = e.TerrainHeight;
                const auto activated = State(ctx, read, e, "activated", {"activated", "queued"});
                const auto queued = State(ctx, read, e, "queued", {"activated", "queued"});
                if (activated && queued) {
                    it->known = true;
                    it->activated = *activated;
                    it->queued = *queued;
                }
            } else if (RadarIncursion::IsAltar(path)) {
                altar = Place{e.Id, e.GridPositionX, e.GridPositionY, e.TerrainHeight, nullptr};
                if (const auto v = State(ctx, read, e, "open", {"open"})) open = *v > 0;
            } else if (const char* does = RadarIncursion::BenchDoes(path)) {
                const Place at{e.Id, e.GridPositionX, e.GridPositionY, e.TerrainHeight, does};
                const auto it = std::find_if(benches.begin(), benches.end(), [&](const auto& b) { return b.id == e.Id; });
                if (it == benches.end()) benches.push_back(at);
                else *it = at;
            }
        }
        progress = RadarIncursion::Work(pedestals);
        line = RadarIncursion::Line(progress, open);
    }

    // The crystal to do next, for the path.
    const RadarIncursion::Pedestal* Next() const { return open ? nullptr : Find(progress.next); }

    void Draw(ImDrawList* dl, PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, const RadarData::RadarConfig& cfg,
              const MapLayerProjection* largeMapProj) const {
        if (!dl || !ctx) return;
        const bool large = snap.LargeMap.IsVisible && largeMapProj;
        const float scale = large ? cfg.LargeMapMarkerScale : cfg.MiniMapMarkerScale;
        const auto place = [&](float gx, float gy, float tz, ImVec2& out) {
            const ProjectedScreen scr = large ? ProjectGridLargeMapLayer(*largeMapProj, ctx, snap, gx, gy, tz, MapLayerSubject::Entity)
                                              : ProjectEntityGridToScreen(ctx, snap, gx, gy, tz);
            out = ImVec2(scr.sx + (large ? kLargeMapMarkerOffsetX : 0.f), scr.sy);
            return scr.valid;
        };
        const auto write = [&](ImVec2 at, const char* text, ImU32 color) {
            at = LabelAt(at, text);
            const ImVec2 size = ImGui::CalcTextSize(text);
            dl->AddRectFilled(ImVec2(at.x - 3.f, at.y - 1.f), ImVec2(at.x + size.x + 3.f, at.y + size.y + 1.f),
                              IM_COL32(0, 0, 0, 170), 3.f);
            dl->AddText(at, color, text);
        };
        ImVec2 s;
        if (cfg.IncursionBenches && large)
            for (const auto& b : benches) {
                if (!place(b.gx, b.gy, b.tz, s)) continue;
                DrawEntityMarker(dl, RadarData::MarkerShape::Diamond, s.x, s.y, 5.f * scale, kBench);
                write(ImVec2(s.x + 5.f * scale + 5.f, s.y - ImGui::GetFontSize() * 0.5f), b.does, kBench);
            }
        if (!cfg.IncursionCrystals) return;
        if (!open && !progress.Complete()) {
            const auto* next = Next();
            const auto last = std::max_element(pedestals.begin(), pedestals.end(),
                                               [](const auto& a, const auto& b) { return a.activated < b.activated; });
            ImVec2 from;
            if (next && last != pedestals.end() && last->activated > 0 && place(last->gx, last->gy, last->tz, from)
                && place(next->gx, next->gy, next->tz, s))
                dl->AddLine(from, s, kNext, 2.f);
            const float r = 6.f * scale;
            for (const auto& p : pedestals) {
                if (!place(p.gx, p.gy, p.tz, s)) continue;
                const bool isNext = &p == next;
                dl->AddCircleFilled(s, r, p.activated > 0 ? kDone : kWaiting);
                dl->AddCircle(s, isNext ? r + 2.f : r, isNext ? kNext : IM_COL32(0, 0, 0, 220), 0, isNext ? 2.5f : 1.f);
                char number[8];
                std::snprintf(number, sizeof(number), "%d", p.number);
                const float font = ImGui::GetFontSize() * std::clamp(0.7f * scale, 0.6f, 1.2f);
                const ImVec2 size = ImGui::GetFont()->CalcTextSizeA(font, 1000.f, 0.f, number);
                dl->AddText(nullptr, font, ImVec2(s.x - size.x * 0.5f, s.y - size.y * 0.5f), IM_COL32_WHITE, number);
            }
        }
        if (altar && !line.empty() && place(altar->gx, altar->gy, altar->tz, s))
            write(ImVec2(s.x - ImGui::CalcTextSize(line.c_str()).x * 0.5f, s.y - ImGui::GetFontSize() * 0.5f), line.c_str(),
                  open ? kDoneText : kNext);
    }

private:
    static constexpr ImU32 kDone = IM_COL32(40, 130, 60, 235), kDoneText = IM_COL32(110, 230, 130, 255),
                           kWaiting = IM_COL32(70, 70, 78, 235), kNext = IM_COL32(255, 205, 90, 255),
                           kBench = IM_COL32(235, 150, 110, 255);

    const RadarIncursion::Pedestal* Find(int number) const {
        for (const auto& p : pedestals)
            if (number != 0 && p.number == number) return &p;
        return nullptr;
    }

    struct Names {
        std::vector<std::string> names;
        int tries = 0;
    };

    std::optional<int64_t> State(PluginSDK::Context* ctx, const RadarQuest::ReadFn& read, const PluginSDK::Entity& e,
                                 std::string_view name, std::initializer_list<std::string_view> wanted) {
        if (e.IsSleeping || !e.Components.HasStateMachine()) return std::nullopt;
        const uintptr_t component = e.Components.StateMachine;
        auto& known = m_names[component];
        if (known.names.empty()) {
            // They can arrive a moment after the object; given up on after a few seconds.
            if (known.tries >= 100) return std::nullopt;
            const auto machine = ctx->Components.ReadStateMachine(component);
            if (machine.Valid) known.names = RadarIncursion::StateNames(read, component, machine.StatesCount, wanted);
            if (known.names.empty()) {
                if (++known.tries == 100) ++unreadable;
                return std::nullopt;
            }
        }
        const auto it = std::find(known.names.begin(), known.names.end(), name);
        uint64_t v = 0;
        if (it == known.names.end()
            || !ctx->Sekhema.GetStateMachineValue(component, static_cast<int>(it - known.names.begin()), v))
            return std::nullopt;
        const auto value = static_cast<int64_t>(v);
        return value >= 0 && value < 1000 ? std::optional(value) : std::nullopt;
    }

    uint64_t m_area = UINT64_MAX, m_time = UINT64_MAX;
    std::unordered_map<uintptr_t, Names> m_names;  // by component
};

}  // namespace RadarRender
