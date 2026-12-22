#pragma once

// The Snipe timing bar (Misc tab): while the player channels Snipe, a bar fills towards the Perfect
// Timing window, which moves with the attack speed the game evaluates for the skill
// (data/SnipeTiming.h). Two host reads a frame (the player's animation and action); the skill and
// its stats every 250 ms, with the attack speed's place in memory once found (data/SnipeMemoryFinder.h),
// which is read again as each channel starts. While channelling, the game's own window state
// (data/SnipeGameWindow.h, a few reads a frame) moves the window to where the game opens it.
// Optionally records what it reads to logs/snipe_timing.csv.

#include "data/RadarConfig.h"
#include "data/RadarTypes.h"
#include "data/SnipeGameWindow.h"
#include "data/SnipeMemoryFinder.h"
#include "data/SnipeTiming.h"
#include "plugin_sdk/PluginSDK.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace RadarRender {

class SnipeBar {
public:
    using Clock = std::chrono::steady_clock;

    // What the Misc tab shows.
    struct Live {
        bool skillFound = false;
        RadarSnipe::Timing timing;
        int animationId = 0;
        std::string animationName;
        bool usingAbility = false;
        int flags = 0;  // the game's raw action flags, for the readout and the recording
        bool channelling = false;
        float startSpread = 0.f;  // how far the learnt window start may still be off, ms
    };
    Live live;

    // The memory finder's kept shots and what it found (Misc tab, logs/snipe_memory.txt).
    std::vector<RadarSnipe::MemSample> memSamples;
    std::vector<RadarSnipe::MemHit> memHits;
    // The value adopted from them, read as each channel starts and checked against each shot.
    RadarSnipe::MemorySpeedWatch memWatch;
    void ForgetMemorySpeed(RadarData::RadarConfig& cfg) {
        memWatch.Drop();
        cfg.SnipeBarMemorySpeed.clear();
        memSamples.clear();
        memHits.clear();
        m_memMs = m_shotMemMs = 0.f;
        m_skillsAt = {};  // the next frame picks the attack time again
    }

    // The game's own window state (RadarSnipe::GameWindowWatch), and the last state read.
    RadarSnipe::GameWindowWatch gameWindow;
    int gameWindowState = -1;

    // The game's verdicts on each release place the window (RadarSnipe::WindowCalibrator).
    RadarSnipe::WindowCalibrator calibrator;
    void ForgetWindow(RadarData::RadarConfig& cfg) {
        calibrator.Clear();
        cfg.SnipeBarCalibrated = false;
        live.startSpread = 0.f;
    }

    // The Perfect window for a shot with this timing: learnt from the verdicts once there are some,
    // else as set on the Misc tab.
    static RadarSnipe::Zone ZoneFor(const RadarSnipe::Timing& t, const RadarData::RadarConfig& cfg) {
        if (cfg.SnipeBarAutoPlace && cfg.SnipeBarCalibrated) {
            const float start = t.attackMs + cfg.SnipeBarCalibratedMs + cfg.SnipeBarOffsetMs;
            return {std::max(0.f, start), std::max(0.f, start + t.windowMs)};
        }
        return RadarSnipe::PerfectZone(t, static_cast<RadarSnipe::Placement>(cfg.SnipeBarPlacement), cfg.SnipeBarOffsetMs);
    }

    // Learning Snipe's animation (Misc tab): armed for a while, during which the player casts it.
    RadarSnipe::AnimationLearner learner;
    void ArmLearning() { learner.Arm(NowMs(), live.animationId); }

    void Update(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, RadarData::RadarConfig& cfg,
                const std::filesystem::path& pluginDir) {
        const bool wanted = cfg.SnipeBar || cfg.SnipeBarRecord || cfg.SnipeBarFindMemory || learner.Armed(NowMs());
        const uintptr_t actor = snap.Player.IsValid ? snap.Player.Components.Actor : 0;
        if (!ctx || !wanted || !actor) {
            live = {};
            m_tracker = {};
            CloseRecord();
            return;
        }
        const auto now = Clock::now();
        if (now - m_skillsAt >= std::chrono::milliseconds(250)) {
            m_skillsAt = now;
            ReadSkill(ctx, snap, actor, cfg);
        }
        const auto anim = ctx->Components.ReadActor(actor);
        const auto action = ctx->Components.ReadActorAction(actor);
        live.animationId = anim.Valid ? anim.AnimationId : 0;
        live.animationName = anim.Valid ? anim.AnimationName : std::string{};
        live.usingAbility = action.Valid && action.IsUsingAbility();
        live.flags = action.Valid ? action.Flags : 0;
        const double nowMs = std::chrono::duration<double, std::milli>(now.time_since_epoch()).count();
        // The end animation's length measures the attack time (RadarSnipe::EndAnimationClock).
        if (live.animationId != m_prevAnim) {
            if (RadarSnipe::Verdict(m_prevAnim, m_prevName) >= 0) {
                m_endClock.Ended(nowMs, RadarSnipe::IsIdle(live.animationId, live.animationName)
                                            || RadarSnipe::IsSnipeChannel(live.animationId, live.animationName, cfg.SnipeBarLearnedAnimation));
                m_endMeasured = true;
            }
            if (RadarSnipe::Verdict(live.animationId, live.animationName) >= 0) m_endClock.Started(nowMs);
            m_prevAnim = live.animationId;
            m_prevName = live.animationName;
        }
        if (learner.Armed(nowMs))
            if (const int learnt = learner.Update(nowMs, live.animationId, live.animationName, live.usingAbility,
                                                  snap.Player.GridPositionX, snap.Player.GridPositionY))
                cfg.SnipeBarLearnedAnimation = learnt;
        live.channelling = RadarSnipe::IsSnipeChannel(live.animationId, live.animationName, cfg.SnipeBarLearnedAnimation);
        WatchMemory(ctx, snap, actor, cfg);
        FindMemory(ctx, snap, actor, cfg, pluginDir);

        auto release = m_tracker.Update(nowMs, live.channelling, live.timing, ZoneFor(live.timing, cfg));
        WatchGameWindow(ctx, actor, cfg, nowMs, release ? &*release : nullptr);
        if (release) m_judgeUntilMs = nowMs + 300.0;  // the end animation may start a frame or two late
        const RadarSnipe::Tracker::Release* judged = nullptr;
        if (m_judgeUntilMs > 0.0) {
            if (const int verdict = RadarSnipe::Verdict(live.animationId, live.animationName); verdict >= 0) {
                judged = m_tracker.Judge(verdict == 1);
                m_judgeUntilMs = 0.0;
                if (judged) {
                    calibrator.Add(*judged);
                    if (calibrator.Known()) {
                        cfg.SnipeBarCalibrated = true;
                        cfg.SnipeBarCalibratedMs = calibrator.StartMs(&live.startSpread);
                    }
                }
            } else if (nowMs > m_judgeUntilMs || live.channelling) {
                m_judgeUntilMs = 0.0;  // dodged or cancelled: no verdict
            }
        }
        Record(cfg, pluginDir, nowMs, release ? &*release : nullptr, judged);
    }

    // The bar on screen: while channelling, for a while after a release, and all the time while
    // unlocked, so it can be dragged into place.
    void Draw(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, ImDrawList* dl, RadarData::RadarConfig& cfg) const {
        auto& l = cfg.Snipe;
        if (!dl || !cfg.SnipeBar) return;
        const double nowMs = NowMs();
        const float scale = ScaleOf(l);
        const ImVec2 centre = CentreOf(ctx, snap, l, scale);
        if (!l.Locked) {
            Paint(dl, l, centre, scale, DemoView(nowMs, cfg));
            PlaceHandle(dl, l, centre, scale);
            return;
        }
        if ((snap.IsTown && !l.InTowns) || (snap.IsHideout && !l.InHideouts)) return;
        View v;
        v.timing = m_tracker.ShotTiming();
        v.zone = m_tracker.ShotZone();
        if (m_tracker.Channelling()) {
            v.heldMs = m_tracker.HeldMs(nowMs);
            v.charging = true;
            v.alpha = FadeIn(l, v.heldMs);
        } else if (const auto* recent = m_tracker.Recent(nowMs, l.ResultMs)) {
            v.heldMs = recent->heldMs;
            v.result = *recent;
            v.alpha = FadeOut(l, m_tracker.SinceReleaseMs(nowMs));
        } else {
            return;
        }
        Paint(dl, l, centre, scale, v);
    }

    // The settings preview: the bar as the game draws it, charging and releasing in a loop.
    void DrawPreview(ImDrawList* dl, const RadarData::RadarConfig& cfg, ImVec2 centre) const {
        Paint(dl, cfg.Snipe, centre, ScaleOf(cfg.Snipe), DemoView(NowMs(), cfg));
    }

    // The bar's size on screen, for the preview's height.
    static float ScaleOf(const RadarData::RadarConfig::SnipeLook& l) {
        const float h = ImGui::GetIO().DisplaySize.y;
        return l.Scale * (l.ScaleWithResolution && h > 0.f ? h / 1080.f : 1.f);
    }

    const std::filesystem::path& RecordPath() const { return m_recordPath; }

private:
    using Look = RadarData::RadarConfig::SnipeLook;

    struct View {
        RadarSnipe::Timing timing;
        RadarSnipe::Zone zone;
        float heldMs = 0.f;
        bool charging = false;
        std::optional<RadarSnipe::Tracker::Release> result;
        float alpha = 1.f;
    };

    static double NowMs() { return std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch()).count(); }
    static float FadeIn(const Look& l, float heldMs) { return l.Fade ? std::clamp(heldMs / 120.f, 0.f, 1.f) : 1.f; }
    static float FadeOut(const Look& l, float sinceMs) {
        return l.Fade ? std::clamp((l.ResultMs - sinceMs) / 250.f, 0.f, 1.f) : 1.f;
    }

    static ImVec2 CentreOf(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, const Look& l, float scale) {
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        float sx = 0.f, sy = 0.f;
        if (l.Anchor == 0 && ctx && snap.Player.IsValid
            && ctx->Render.WorldToScreen(snap.Player.WorldX, snap.Player.WorldY, snap.Player.WorldZ, sx, sy)
            && std::isfinite(sx) && std::isfinite(sy))
            return ImVec2(sx, sy - l.Above * scale);
        return ImVec2(display.x * l.X, display.y * l.Y);
    }

    View DemoView(double nowMs, const RadarData::RadarConfig& cfg) const {
        View v;
        v.timing = live.timing.attackMs > 0.f ? live.timing : RadarSnipe::TimingFrom({}, {}, cfg.SnipeBarManualAttackMs);
        v.zone = ZoneFor(v.timing, cfg);
        const auto demo = RadarSnipe::DemoAt(nowMs, v.zone, cfg.Snipe.ResultMs);
        v.heldMs = demo.heldMs;
        v.result = demo.release;
        v.charging = !demo.release;
        v.alpha = demo.release ? std::max(0.35f, FadeOut(cfg.Snipe, demo.sinceReleaseMs)) : std::max(0.35f, FadeIn(cfg.Snipe, demo.heldMs));
        return v;
    }

    static void Paint(ImDrawList* dl, const Look& l, ImVec2 centre, float scale, const View& v) {
        const float w = std::round(l.Width * scale), h = std::max(2.f, std::round(l.Height * scale));
        const ImVec2 a(std::round(centre.x - w * 0.5f), std::round(centre.y - h * 0.5f));
        const ImVec2 b(a.x + w, a.y + h);
        const float span = RadarSnipe::BarSpanMs(v.zone, v.timing);
        const auto xAt = [&](float ms) { return a.x + w * std::clamp(ms / span, 0.f, 1.f); };
        const auto col = [&](ImVec4 c, float k = 1.f) {
            c.w *= v.alpha * k;
            return ImGui::ColorConvertFloat4ToU32(c);
        };
        const float rounding = std::min(l.Rounding * scale, h * 0.5f);
        const bool inWindow = v.zone.Holds(v.heldMs);
        const bool late = v.heldMs > v.zone.endMs;

        dl->AddRectFilled(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), col(l.BackColor), rounding + 1);
        dl->AddRectFilled(ImVec2(xAt(v.zone.startMs), a.y), ImVec2(xAt(v.zone.endMs), b.y), col(l.WindowColor, 0.35f));
        const ImVec4& fill = inWindow ? l.WindowColor : late ? l.LateColor : l.ChargeColor;
        if (v.heldMs > 0.f) dl->AddRectFilled(a, ImVec2(xAt(v.heldMs), b.y), col(fill), rounding);
        dl->AddRect(ImVec2(xAt(v.zone.startMs), a.y), ImVec2(xAt(v.zone.endMs), b.y), col(l.WindowColor), 0.f, 0, std::max(1.f, 1.5f * scale));
        if (l.Tick) {
            const float x = std::round(xAt(v.timing.attackMs));
            dl->AddLine(ImVec2(x, a.y - 3 * scale), ImVec2(x, b.y + 3 * scale), col(l.TextColor, 0.85f), std::max(1.f, 1.5f * scale));
        }
        if (l.Frame) dl->AddRect(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), col(l.FrameColor), rounding + 1);

        float textY = b.y + 3 * scale;
        if (v.result) {
            const float x = xAt(v.result->heldMs);
            const float t = 6 * scale;
            dl->AddTriangleFilled(ImVec2(x, b.y + 2), ImVec2(x - t, b.y + 2 + t * 1.5f), ImVec2(x + t, b.y + 2 + t * 1.5f),
                                  col(v.result->perfect ? l.WindowColor : l.LateColor));
            textY = b.y + 4 + t * 1.5f;
        }
        char text[48] = "";
        ImVec4 textColour = l.TextColor;
        if (l.Text >= 1 && v.result) {
            const auto& r = *v.result;
            if (r.perfect) std::snprintf(text, sizeof(text), "Perfect");
            else if (r.heldMs < r.zone.startMs) std::snprintf(text, sizeof(text), "Early %.0f ms", r.zone.startMs - r.heldMs);
            else if (r.heldMs > r.zone.endMs) std::snprintf(text, sizeof(text), "Late %.0f ms", r.heldMs - r.zone.endMs);
            else std::snprintf(text, sizeof(text), "Missed");  // the game said no where the bar said yes: it learns from it
            textColour = r.perfect ? l.WindowColor : l.LateColor;
        } else if (l.Text == 2 && v.charging) {
            if (inWindow) std::snprintf(text, sizeof(text), "Release");
            else if (!late) std::snprintf(text, sizeof(text), "%.2f s", (v.zone.startMs - v.heldMs) / 1000.f);
        }
        if (!text[0]) return;
        ImFont* font = ImGui::GetFont();
        const float size = l.TextSize * scale;
        const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.f, text);
        const ImVec2 at(std::round(centre.x - extent.x * 0.5f), std::round(textY));
        if (l.TextShadow) dl->AddText(font, size, ImVec2(at.x + 1, at.y + 1), col(ImVec4(0, 0, 0, 0.85f)), text);
        dl->AddText(font, size, at, col(textColour), text);
    }

    // Unlocked: an invisible handle over the bar. Fixed on screen it drags anywhere; above your
    // character it drags up and down. Right-click locks it.
    static void PlaceHandle(ImDrawList* dl, Look& l, ImVec2 centre, float scale) {
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        const ImVec2 size(std::max(l.Width * scale, 60.f) + 20.f, l.Height * scale + 20.f);
        const ImVec2 min(centre.x - size.x * 0.5f, centre.y - size.y * 0.5f);
        dl->AddRect(min, ImVec2(min.x + size.x, min.y + size.y), IM_COL32(120, 190, 255, 200), 4.f, 0, 1.5f);
        const char* hint = l.Anchor == 1 ? "Drag to place, right-click to lock" : "Drag up or down, right-click to lock";
        const ImVec2 hintSize = ImGui::CalcTextSize(hint);
        const ImVec2 hintAt(std::round(centre.x - hintSize.x * 0.5f), std::round(min.y - hintSize.y - 4.f));
        dl->AddText(ImVec2(hintAt.x + 1, hintAt.y + 1), IM_COL32(0, 0, 0, 220), hint);
        dl->AddText(hintAt, IM_COL32(170, 215, 255, 255), hint);

        ImGui::SetNextWindowPos(min);
        ImGui::SetNextWindowSize(size);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
        constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground
                                         | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
        if (ImGui::Begin("##AltRadarSnipeBarPlace", nullptr, flags)) {
            ImGui::InvisibleButton("##drag", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left) && (delta.x != 0.f || delta.y != 0.f)) {
                if (l.Anchor == 1 && display.x > 0.f && display.y > 0.f) {
                    l.X = std::clamp(l.X + delta.x / display.x, 0.f, 1.f);
                    l.Y = std::clamp(l.Y + delta.y / display.y, 0.f, 1.f);
                } else if (scale > 0.f) {
                    l.Above = std::clamp(l.Above - delta.y / scale, -200.f, 600.f);
                }
            }
            if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) l.Locked = true;
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }
    static constexpr std::streamoff kRecordLimit = 4 << 20;  // a few minutes of channelling is plenty

    void ReadSkill(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, uintptr_t actor, const RadarData::RadarConfig& cfg) {
        if (!m_keys.attacksPerSecond) {
            m_keys.attacksPerSecond = RadarData::StatKeyOf("hundred_times_attacks_per_second");
            m_keys.windowMs = RadarData::StatKeyOf("virtual_perfect_strike_timing_window_ms");
            m_keys.baseWindowMs = RadarData::StatKeyOf("perfect_strike_timing_window_base_ms");
            m_keys.windowPct = RadarData::StatKeyOf("perfect_timing_window_ms_+%");
        }
        m_stats.clear();
        m_sets.clear();
        live.skillFound = false;
        // The skill's address is only good this frame: its stats are read straight after.
        bool onBar = false;
        uintptr_t skill = 0;
        for (const auto& s : ctx->Components.EnumerateActiveSkills(actor)) {
            // The one on the skill bar wins over a copy elsewhere (a weapon swap's).
            if (!IsSnipe(s.Name) || (live.skillFound && (onBar || !s.IsOnSkillBar))) continue;
            live.skillFound = true;
            onBar = s.IsOnSkillBar;
            skill = s.SkillDetailsAddr;
            m_stats.clear();
            m_sets.clear();
            for (const auto& st : ctx->Components.EnumerateSkillStats(s.SkillDetailsAddr)) {
                m_stats.emplace_back(st.StatId, st.Value);
                m_sets.push_back(st.SetIndex);
            }
        }
        m_memMs = MemoryMs(ctx, snap, actor, skill);
        live.timing = RadarSnipe::TimingFrom(m_stats, m_keys, cfg.SnipeBarManualAttackMs);
        auto& t = live.timing;
        if (t.attackFromGame) {
            m_lastGameMs = t.attackMs;
            if (m_endMeasured) m_endClock.LearnShare(t.attackMs);  // one fresh measure against one fresh value
        }
        if (!t.windowFromGame && calibrator.OpenedWindowMs() > 0.f) {
            t.windowMs = calibrator.OpenedWindowMs();  // as long as the game last kept it open
            t.windowFromGame = true;
        }
        if (t.attackFromGame) {
            // the game's own figure, set above
        } else if (m_memMs > 0.f) {
            t.attackMs = m_memMs;
            t.source = RadarSnipe::AttackSource::Memory;
        } else if (m_endClock.Known()) {
            t.attackMs = m_endClock.AttackMs();
            t.source = RadarSnipe::AttackSource::Measured;
        } else if (m_lastGameMs > 0.f) {
            t.attackMs = m_lastGameMs;
            t.source = RadarSnipe::AttackSource::GameEarlier;
        }
        m_endMeasured = false;
    }

    // The adopted memory value as an attack time, read now from its root; 0 if none or unreadable.
    // One or two guarded reads.
    float MemoryMs(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, uintptr_t actor, uintptr_t skill) const {
        const auto* src = memWatch.Source();
        if (!src || !ctx) return 0.f;
        std::string root;
        int64_t child = -1;
        if (!RadarSnipe::SplitPath(src->path, root, child)) return 0.f;
        // shortcut: "skill-off-bar" reads the Snipe the bar uses (the one on the skill bar if there is one);
        // upgrade if a build with two Snipes ever adopts the off-bar one.
        const uintptr_t base = root == "actor" ? actor : root == "stats" ? snap.Player.Components.Stats : skill;
        const RadarSnipe::ReadMemory read = [ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); };
        const auto v = RadarSnipe::ReadValue(read, *src, base);
        return v ? src->AttackMs(*v) : 0.f;
    }

    uintptr_t SnipeSkill(PluginSDK::Context* ctx, uintptr_t actor) const {
        uintptr_t found = 0;
        for (const auto& s : ctx->Components.EnumerateActiveSkills(actor))
            if (IsSnipe(s.Name)) {
                found = s.SkillDetailsAddr;
                if (s.IsOnSkillBar) break;
            }
        return found;
    }

    // The adopted value (RadarSnipe::MemorySpeedWatch): loaded from the config, read as each channel
    // starts so the shot uses the attack speed of that moment, and checked against the shot's measure
    // once its end animation has run. Dropped, and forgotten in the config, if it drifts.
    void WatchMemory(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, uintptr_t actor, RadarData::RadarConfig& cfg) {
        if (!memWatch.Source() && !cfg.SnipeBarMemorySpeed.empty()) {
            if (const auto s = RadarSnipe::Decode(cfg.SnipeBarMemorySpeed)) memWatch.Adopt(*s, false);  // checked again on the first shots
            else cfg.SnipeBarMemorySpeed.clear();
        }
        const bool starting = live.channelling && !m_memWasChannelling;
        m_memWasChannelling = live.channelling;
        if (!memWatch.Source()) return;
        if (m_shotMemMs > 0.f && m_endClock.Count() > m_shotCount) {
            const float measured = m_shotGameMs > 0.f ? m_shotGameMs : m_endClock.LastMs() / m_endClock.Share();
            const float predicted = m_shotMemMs;
            m_shotMemMs = 0.f;
            if (memWatch.Verify(predicted, measured) == RadarSnipe::MemorySpeedWatch::Check::Dropped) {
                ForgetMemorySpeed(cfg);
                return;
            }
        }
        if (!starting) return;
        m_shotMemMs = MemoryMs(ctx, snap, actor, SnipeSkill(ctx, actor));
        m_shotCount = m_endClock.Count();
        m_shotGameMs = live.timing.source == RadarSnipe::AttackSource::Game ? live.timing.attackMs : 0.f;
        if (m_shotMemMs > 0.f) {
            m_memMs = m_shotMemMs;
            if (live.timing.source != RadarSnipe::AttackSource::Game) {
                live.timing.attackMs = m_shotMemMs;
                live.timing.source = RadarSnipe::AttackSource::Memory;
            }
        }
    }

    // The game's own window (RadarSnipe::GameWindowWatch): learnt on a channel, then read each frame of
    // every channel; the shot's window moves to where the game opens it. A release whose window the game
    // was seen to open places the next shots' window exactly (WindowCalibrator::AddOpening).
    void WatchGameWindow(PluginSDK::Context* ctx, uintptr_t actor, RadarData::RadarConfig& cfg, double nowMs,
                         const RadarSnipe::Tracker::Release* release) {
        if (!cfg.SnipeBarGameWindow) {
            gameWindowState = -1;
            m_gwChannel = false;
            return;
        }
        const RadarSnipe::ReadMemory read = [ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); };
        if (m_tracker.Channelling()) {
            if (!m_gwChannel) {
                m_gwChannel = true;
                m_gwSawHelper = m_gwSawZero = m_gwSawOpen = false;
            }
            if (!gameWindow.Learned() && nowMs - m_gwTriedMs >= 100.0) {
                m_gwTriedMs = nowMs;
                gameWindow.Learn(read, actor);
            }
            const auto h = gameWindow.Read(read, actor);
            gameWindowState = h.valid && gameWindow.Trusted() ? h.state : -1;
            // The last channel's helper may still be there for a frame: a new one, or one seen charging.
            if (h.valid && (h.helper != m_gwLastHelper || m_gwSawZero)) {
                m_gwSawHelper = true;
                m_gwSawZero = m_gwSawZero || h.state == RadarSnipe::kCharging;
                m_gwHelper = h.helper;
                m_gwSawOpen = m_gwSawOpen || (m_gwSawZero && h.state == RadarSnipe::kWindowOpen);
                if (gameWindow.Trusted()) m_tracker.GameState(nowMs, h.state, cfg.SnipeBarOffsetMs);
            }
        } else if (m_gwChannel) {
            m_gwChannel = false;
            m_gwLastHelper = m_gwHelper;
            gameWindowState = -1;
            const bool opened = release && release->openMs >= 0.f;
            gameWindow.ChannelEnded(m_gwSawHelper, gameWindow.Trusted() ? opened : m_gwSawOpen);
            if (opened) {
                calibrator.AddOpening(release->openMs - release->attackMs,
                                      release->closeMs > release->openMs ? release->closeMs - release->openMs : 0.f);
                cfg.SnipeBarCalibrated = true;
                cfg.SnipeBarCalibratedMs = calibrator.StartMs(&live.startSpread);
            }
        }
    }

    static bool IsSnipe(const std::string& name) {
        if (name.size() != 5) return false;
        std::string lower(name);
        for (auto& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return lower == "snipe";
    }

    // A row a frame while channelling and just after; a row for each release; the skill's stats when
    // they change. Enough to check where the window really is against the explosions seen in game.
    void Record(const RadarData::RadarConfig& cfg, const std::filesystem::path& pluginDir, double nowMs,
                const RadarSnipe::Tracker::Release* release, const RadarSnipe::Tracker::Release* judged) {
        if (!cfg.SnipeBarRecord) {
            CloseRecord();
            return;
        }
        if (!m_record.is_open()) {
            m_recordPath = pluginDir / "logs" / "snipe_timing.csv";
            std::error_code ec;
            std::filesystem::create_directories(m_recordPath.parent_path(), ec);
            m_record.open(m_recordPath, std::ios::app);
            if (!m_record) return;
            m_record << "ms,event,usingAbility,flags,animationId,animationName,channelling,heldMs,attackMs,windowMs,zoneStart,zoneEnd,attackSource,endAnimMs,stats(set:key=value)\n";
            m_recordedStats.clear();
        }
        if (m_record.tellp() > kRecordLimit) return;
        // Every frame while a skill is in use and a second after; otherwise whenever the animation or
        // the action flags change, so a channel the bar does not recognise is still in the file.
        const bool changed = live.animationId != m_recordedAnim || live.flags != m_recordedFlags;
        m_recordedAnim = live.animationId;
        m_recordedFlags = live.flags;
        const bool active = changed || m_tracker.Channelling() || live.usingAbility || nowMs - m_lastActiveMs < 1000.0;
        if (m_tracker.Channelling() || live.usingAbility) m_lastActiveMs = nowMs;
        std::string stats;
        if (m_stats != m_recordedStats) {
            for (size_t i = 0; i < m_stats.size(); ++i)
                stats += std::to_string(i < m_sets.size() ? m_sets[i] : 0) + ":" + std::to_string(m_stats[i].first) + "="
                         + std::to_string(m_stats[i].second) + ";";
            m_recordedStats = m_stats;
        }
        if (judged) release = judged;
        if (!active && !release && stats.empty()) return;
        const auto& t = live.timing;
        const auto& z = release ? release->zone : m_tracker.ShotZone();
        std::string name = live.animationName;
        std::replace(name.begin(), name.end(), ',', ' ');
        char row[256];
        std::snprintf(row, sizeof(row), "%.1f,%s,%d,0x%x,%d,%s,%d,%.1f,%.1f,%.1f,%.1f,%.1f,%s,%.1f,", nowMs,
                      judged ? (judged->perfect ? "game-perfect" : "game-not-perfect")
                      : release ? (release->perfect ? "release-in-window" : "release-outside") : "frame",
                      live.usingAbility ? 1 : 0,
                      static_cast<unsigned>(live.flags), live.animationId, name.c_str(), live.channelling ? 1 : 0,
                      release ? release->heldMs : m_tracker.HeldMs(nowMs), t.attackMs, t.windowMs, z.startMs, z.endMs,
                      RadarSnipe::SourceName(t.source), m_endClock.LastMs());
        m_record << row << stats << '\n';
        if (release) m_record.flush();
    }

    // DEBUG (data/SnipeMemoryFinder.h): a snapshot as each channel starts, kept once that shot's
    // attack time is known: the game's own figure then, else its end animation's length.
    void FindMemory(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, uintptr_t actor, RadarData::RadarConfig& cfg,
                    const std::filesystem::path& pluginDir) {
        const bool starting = live.channelling && !m_finderWasChannelling;
        m_finderWasChannelling = live.channelling;
        if (!cfg.SnipeBarFindMemory) {
            m_pending.reset();
            return;
        }
        if (m_pending && m_endClock.Count() > m_pendingCount) {
            m_pending->attackMs = m_pendingGameMs > 0.f ? m_pendingGameMs : m_endClock.LastMs() / m_endClock.Share();
            if (memSamples.size() >= 16) memSamples.erase(memSamples.begin());
            memSamples.push_back(std::move(*m_pending));
            m_pending.reset();
            memHits = RadarSnipe::FindSpeed(memSamples);
            if (!memWatch.Source())
                if (const auto s = RadarSnipe::Adoptable(memSamples, memHits)) {
                    memWatch.Adopt(*s, true);
                    cfg.SnipeBarMemorySpeed = RadarSnipe::Encode(*s);
                    m_skillsAt = {};
                }
            std::string report = RadarSnipe::SpeedReport(memSamples, memHits);
            if (const auto* src = memWatch.Source())
                report += "\nin use: " + RadarSnipe::Encode(*src) + " (" + std::to_string(memWatch.Hits()) + " shots in step, "
                          + std::to_string(memWatch.Misses()) + " off)\n";
            else
                report += "\nnot in use yet: needs 5 shots over two attack speeds, two or more at each, and a value in step within 1.5%\n";
            std::error_code ec;
            std::filesystem::create_directories(pluginDir / "logs", ec);
            std::ofstream(pluginDir / "logs" / "snipe_memory.txt", std::ios::trunc) << report;
        }
        if (!starting) return;
        const RadarSnipe::ReadMemory read = [ctx](uintptr_t a, void* out, size_t n) { return ctx->Memory.Read(a, out, n); };
        RadarSnipe::MemSample sample;
        RadarSnipe::SnapshotTree(read, "actor", actor, 0x1000, 0x400, 64, sample.blocks);
        RadarSnipe::SnapshotTree(read, "stats", snap.Player.Components.Stats, 0x400, 0x400, 32, sample.blocks);
        for (const auto& s : ctx->Components.EnumerateActiveSkills(actor))
            if (IsSnipe(s.Name)) {
                RadarSnipe::SnapshotTree(read, s.IsOnSkillBar ? "skill" : "skill-off-bar", s.SkillDetailsAddr, 0x800, 0x400, 48,
                                         sample.blocks);
                if (s.IsOnSkillBar) break;
            }
        m_pending = std::move(sample);
        m_pendingCount = m_endClock.Count();
        m_pendingGameMs = live.timing.source == RadarSnipe::AttackSource::Game ? live.timing.attackMs : 0.f;
    }

    void CloseRecord() {
        if (m_record.is_open()) m_record.close();
    }

    RadarSnipe::Tracker m_tracker;
    RadarSnipe::StatKeys m_keys;
    std::vector<std::pair<int, int>> m_stats, m_recordedStats;
    std::vector<int> m_sets;  // each of m_stats' stat set
    RadarSnipe::EndAnimationClock m_endClock;
    bool m_endMeasured = false;  // an end animation ended since the last skill read
    float m_lastGameMs = 0.f;    // the game's attack time when it last gave one
    int m_prevAnim = -1;
    std::string m_prevName;
    std::optional<RadarSnipe::MemSample> m_pending;  // the memory finder's snapshot of the shot in flight
    int m_pendingCount = 0;
    float m_pendingGameMs = 0.f;
    bool m_finderWasChannelling = false;
    float m_memMs = 0.f;      // the adopted memory value as an attack time, last read
    float m_shotMemMs = 0.f;  // read as the shot in flight started; 0 = no shot to check
    int m_shotCount = 0;      // the end clock's count then
    float m_shotGameMs = 0.f; // the game's own attack time then, if it gave one
    bool m_memWasChannelling = false;
    bool m_gwChannel = false;           // a channel the game window watch is following
    bool m_gwSawHelper = false, m_gwSawZero = false;
    bool m_gwSawOpen = false;
    uint64_t m_gwHelper = 0, m_gwLastHelper = 0;
    double m_gwTriedMs = -1e9;
    Clock::time_point m_skillsAt{};
    std::ofstream m_record;
    std::filesystem::path m_recordPath;
    double m_lastActiveMs = 0.0;
    int m_recordedAnim = -1, m_recordedFlags = -1;
    double m_judgeUntilMs = 0.0;  // waiting for the game's verdict on the last release until then
};

}  // namespace RadarRender
