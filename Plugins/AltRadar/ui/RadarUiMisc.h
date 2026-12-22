#pragma once

// Misc tab: overlays that are not part of the radar. For now the Snipe timing bar.

#include "render/RadarOverlay.h"
#include "ui/RadarUiCommon.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace RadarUi {

// The look comes back to its defaults; where the bar is, and whether it is locked, stay.
inline void ResetSnipeLook(RadarData::RadarConfig::SnipeLook& look) {
    const auto kept = look;
    look = {};
    look.Anchor = kept.Anchor;
    look.Locked = kept.Locked;
    look.X = kept.X;
    look.Y = kept.Y;
    look.Above = kept.Above;
}

inline void DrawSnipeAppearance(RadarData::RadarConfig::SnipeLook& l) {
    using namespace PluginUi;
    TwoColumns("##snipeLookCols", [&] {
        Heading(ICON_FA_RULER, "Bar");
        const LabelColumn col({"Width", "Height", "Corner rounding"});
        SliderFloatRow(col, "Width", "##snipeW", &l.Width, 60.f, 800.f, "%.0f px");
        SliderFloatRow(col, "Height", "##snipeH", &l.Height, 3.f, 48.f, "%.0f px");
        SliderFloatRow(col, "Corner rounding", "##snipeRound", &l.Rounding, 0.f, 24.f, "%.1f px",
                       "0 for square corners; at most half the bar's height counts.");
        Check("Frame", "snipeFrame", &l.Frame);
        Check("Full-charge tick", "snipeTick", &l.Tick, "A line where the charge is full (the skill's attack time).");
    }, [&] {
        Heading(ICON_FA_PALETTE, "Text and colours");
        const LabelColumn col({"Text", "Charging", "Perfect window", "Missed", "Background", "Frame colour", "Text colour"});
        col.Row("Text");
        Combo("##snipeText", l.Text, {"None", "Result", "Result and countdown"});
        Tip("Result: Perfect, or how many ms early or late, after each release.\n"
            "Countdown: while charging, the time left to the window, then Release.");
        col.RowNoWidth("Charging");
        Swatch("##snipeCharge", l.ChargeColor);
        col.RowNoWidth("Perfect window");
        Swatch("##snipeWindow", l.WindowColor);
        col.RowNoWidth("Missed");
        Swatch("##snipeLate", l.LateColor);
        Tip("The fill once past the window, and the marker of a release outside it.");
        col.RowNoWidth("Background");
        Swatch("##snipeBack", l.BackColor);
        col.RowNoWidth("Frame colour");
        Swatch("##snipeFrameColour", l.FrameColor);
        col.RowNoWidth("Text colour");
        Swatch("##snipeTextColour", l.TextColor);
    });
    AlignRight(ButtonWidth(ICON_FA_ROTATE_LEFT "  Reset look"));
    if (SubtleButton(ICON_FA_ROTATE_LEFT "  Reset look##snipe")) ResetSnipeLook(l);
    Tip("Sizes, colours, text and motion back to their defaults. Where the bar is stays.");
}

inline void DrawSnipeBehaviour(RadarData::RadarConfig::SnipeLook& l) {
    using namespace PluginUi;
    TwoColumns("##snipeBehaviourCols", [&] {
        Heading(ICON_FA_UP_DOWN_LEFT_RIGHT, "Position");
        const LabelColumn col({"Place", "Above your feet", "Across", "Down"});
        col.Row("Place");
        Combo("##snipeAnchor", l.Anchor, {"Above your character", "Fixed on screen"});
        if (l.Anchor == 0) {
            SliderFloatRow(col, "Above your feet", "##snipeAbove", &l.Above, -200.f, 600.f, "%.0f px");
        } else {
            SliderFloatRow(col, "Across", "##snipeX", &l.X, 0.f, 1.f, "%.3f");
            SliderFloatRow(col, "Down", "##snipeY", &l.Y, 0.f, 1.f, "%.3f");
        }
        Heading(ICON_FA_EYE, "Where to show");
        Check("In towns", "snipeTowns", &l.InTowns);
        Check("In hideouts", "snipeHideouts", &l.InHideouts);
        Heading(ICON_FA_WAND_MAGIC_SPARKLES, "Motion");
        Check("Fade in and out", "snipeFade", &l.Fade);
        const LabelColumn col2({"Result shown for"});
        SliderFloatRow(col2, "Result shown for", "##snipeResultMs", &l.ResultMs, 0.f, 3000.f, "%.0f ms",
                       "How long the bar stays after a release, with the result.");
    }, [&] {
        Heading(ICON_FA_RULER, "Size and text");
        const LabelColumn col({"Bar scale", "Text size"});
        float pct = l.Scale * 100.f;
        if (SliderFloatRow(col, "Bar scale", "##snipeScale", &pct, 50.f, 300.f, "%.0f%%")) l.Scale = pct / 100.f;
        Check("Scale with game resolution", "snipeScaleRes", &l.ScaleWithResolution, "Sizes are for 1080p, and grow or shrink with the game's height.");
        SliderFloatRow(col, "Text size", "##snipeTextSize", &l.TextSize, 8.f, 32.f, "%.0f px");
        Check("Text shadow", "snipeShadow", &l.TextShadow);
    });
}

inline void DrawSnipeTiming(RadarData::RadarConfig& cfg, RadarRender::SnipeBar& bar) {
    using namespace PluginUi;
    Check("Place the window from the game's verdicts", "snipeAuto", &cfg.SnipeBarAutoPlace,
          "After each release the game plays a perfect or an ordinary end animation (SnipeChannelEndPerfect or\n"
          "SnipeChannelEnd). The bar reads which, and places the window where your perfect releases were.");
    if (cfg.SnipeBarAutoPlace && cfg.SnipeBarCalibrated) {
        if (bar.calibrator.Shots() > 0)
            ImGui::Text("Learnt from %d releases: starts %.0f ms after full charge (within %.0f ms)", bar.calibrator.Shots(),
                        cfg.SnipeBarCalibratedMs, bar.live.startSpread);
        else
            ImGui::Text("Learnt earlier: starts %.0f ms after full charge", cfg.SnipeBarCalibratedMs);
        ImGui::SameLine();
        if (ImGui::SmallButton("Learn again##snipeForgetWindow")) bar.ForgetWindow(cfg);
    } else if (cfg.SnipeBarAutoPlace) {
        ImGui::TextDisabled("Not learnt yet: until your first perfect release, the window is placed as below.");
    }
    Check("Read the window from the game", "snipeGameWindow", &cfg.SnipeBarGameWindow,
          "While you channel, the bar reads the game's own Perfect Timing state and moves the window to the\n"
          "moment the game opens it, and ends it when the game closes it. Each shot then places the next\n"
          "ones exactly. It finds where the game keeps this on your first channel of the session.");
    if (cfg.SnipeBarGameWindow) {
        ImGui::SameLine();
        const auto& gw = bar.gameWindow;
        if (!gw.Learned()) ImGui::TextDisabled("looking: channel Snipe once");
        else ImGui::TextDisabled("found (Actor +0x%llx), %d channels%s%s", static_cast<unsigned long long>(gw.Offset()), gw.Shots(),
                                 !gw.Trusted() ? ", moved by a patch: being proven" : gw.Confirmed() ? "" : ", no window seen yet",
                                 bar.gameWindowState >= 0 ? (bar.gameWindowState == 0 ? ": charging" : bar.gameWindowState == 3 ? ": closed" : ": open")
                                                          : "");
        if (bar.calibrator.Openings() > 0) {
            ImGui::TextDisabled("Game's window: opens %.0f ms after full charge, %.0f ms long (last %d shots)",
                                cfg.SnipeBarCalibratedMs, bar.calibrator.OpenedWindowMs(), bar.calibrator.Openings());
        }
    }
    const LabelColumn col({"Window", "Offset", "Attack time by hand"});
    ImGui::BeginDisabled(cfg.SnipeBarAutoPlace && cfg.SnipeBarCalibrated);
    col.Row("Window");
    Combo("##snipePlacement", cfg.SnipeBarPlacement, {"Starts at full charge", "Centred on full charge"});
    Tip("Where the Perfect Timing window sits around the full charge, until the verdicts place it.");
    ImGui::EndDisabled();
    SliderFloatRow(col, "Offset", "##snipeOffset", &cfg.SnipeBarOffsetMs, -400.f, 400.f, "%.0f ms",
                   "Moves the window later (+) or earlier (-), e.g. to allow for your ping.");
    SliderFloatRow(col, "Attack time by hand", "##snipeManual", &cfg.SnipeBarManualAttackMs, 200.f, 4000.f, "%.0f ms",
                   "Used only when the game gives no attack speed for the skill: the Attack Time on Snipe's\n"
                   "skill-bar tooltip.");

    Heading(ICON_FA_STOPWATCH, "Live");
    const auto& live = bar.live;
    if (!cfg.SnipeBar && !cfg.SnipeBarRecord && !cfg.SnipeBarFindMemory) {
        ImGui::TextDisabled("Turn the bar on to read Snipe.");
    } else {
        const auto& t = live.timing;
        if (!live.skillFound) ImGui::Text("Snipe not found among your skills; attack time %.0f ms (%s)", t.attackMs,
                                          RadarSnipe::SourceName(t.source));
        else ImGui::Text("Attack time %.0f ms (%s), window %.0f ms (%s)", t.attackMs, RadarSnipe::SourceName(t.source),
                         t.windowMs, t.windowFromGame ? "game" : "base");
        Tip("game: the game's attack speed for Snipe, now (it works it out for the skill whose stats it shows).\n"
            "memory: the attack speed's place in memory, found below, read as each channel starts.\n"
            "measured: from how long Snipe's end animation lasted after your last shot, so it follows your\n"
            "attack speed one shot late. game, earlier: the game's last figure. by hand: the slider above,\n"
            "until the first shot or the game gives one.");
        ImGui::Text("Animation %d %s, action flags 0x%x%s", live.animationId, live.animationName.c_str(),
                    static_cast<unsigned>(live.flags), live.channelling ? ": channelling Snipe" : live.usingAbility ? ": using a skill" : "");
    }
    const double nowMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (bar.learner.Armed(nowMs)) {
        ImGui::Text("Learning: cast Snipe now, standing still, holding it about a second (%.0f s left)", bar.learner.LeftMs(nowMs) / 1000.0);
        ImGui::SameLine();
        if (ImGui::SmallButton("Stop##snipeLearn")) bar.learner.Cancel();
    } else {
        if (ImGui::SmallButton("Learn Snipe's animation##snipeLearn")) bar.ArmLearning();
        Tip("Only if the bar does not start when you channel Snipe (the line above should then say\n"
            "SnipeChannel): press this, close the settings, and within 15 seconds stand still and channel\n"
            "Snipe for about a second, once or twice. The bar then knows Snipe by that animation.");
        ImGui::SameLine();
        if (cfg.SnipeBarLearnedAnimation > 0) {
            ImGui::TextDisabled("learnt: animation %d", cfg.SnipeBarLearnedAnimation);
            ImGui::SameLine();
            if (ImGui::SmallButton("Forget##snipeForget")) cfg.SnipeBarLearnedAnimation = 0;
        } else {
            ImGui::TextDisabled("by the game's animation, SnipeChannel (row %d)", RadarSnipe::kSnipeChannel);
        }
    }
    Check("Record to logs/snipe_timing.csv", "snipeRecord", &cfg.SnipeBarRecord,
          "Writes what the bar reads each frame while you channel, each release and the game's verdict on it,\n"
          "and every change of animation. For checking the bar against the game. Not kept between sessions.");
    Check("Find the attack speed in memory (debug)", "snipeFindMemory", &cfg.SnipeBarFindMemory,
          "To make the bar follow attack speed the moment it changes: tick this, then fire Snipe a few times\n"
          "(standing still, letting each shot finish) at different attack speeds: plain, then with a speed\n"
          "flask, charges or a buff, then plain again. The bar notes your character's memory as each channel\n"
          "starts and lists the values that move in step with the attack speed in logs/snipe_memory.txt.\n"
          "Once one has kept in step over 5 shots at two speeds, the bar uses it (the attack time above\n"
          "says memory) and remembers it; you can untick this then. If it never does, send that file.\n"
          "Not kept between sessions.");
    if (cfg.SnipeBarFindMemory) {
        ImGui::SameLine();
        ImGui::TextDisabled("%d shots, %d values found", static_cast<int>(bar.memSamples.size()), static_cast<int>(bar.memHits.size()));
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear##snipeMemClear")) {
            bar.memSamples.clear();
            bar.memHits.clear();
        }
    }
    if (const auto* src = bar.memWatch.Source()) {
        ImGui::TextDisabled("Attack speed from memory: %s, %d shots in step, %d off%s", src->path.c_str(), bar.memWatch.Hits(),
                            bar.memWatch.Misses(), bar.memWatch.Verified() ? "" : " (checking on the first shots)");
        Tip("Read as each channel starts. Each shot is checked against its end animation; three shots more\n"
            "than 10% off in the last six (two, for one remembered from an earlier session) and it is dropped.");
        ImGui::SameLine();
        if (ImGui::SmallButton("Forget##snipeMemForget")) bar.ForgetMemorySpeed(cfg);
    }
}

// The bar as the game draws it, charging and releasing in a loop, on a dark strip.
inline void DrawSnipePreview(const RadarData::RadarConfig& cfg, const RadarRender::SnipeBar& bar) {
    const float scale = RadarRender::SnipeBar::ScaleOf(cfg.Snipe);
    const float height = std::clamp(cfg.Snipe.Height * scale + cfg.Snipe.TextSize * scale + 46.f, 64.f, 220.f);
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 max(min.x + ImGui::GetContentRegionAvail().x, min.y + height);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilledMultiColor(min, max, IM_COL32(52, 44, 34, 255), IM_COL32(52, 44, 34, 255), IM_COL32(24, 20, 16, 255),
                                IM_COL32(24, 20, 16, 255));
    dl->PushClipRect(min, max, true);
    bar.DrawPreview(dl, cfg, ImVec2((min.x + max.x) * 0.5f, min.y + 24.f + cfg.Snipe.Height * scale * 0.5f));
    dl->PopClipRect();
    ImGui::Dummy(ImVec2(max.x - min.x, height));
}

inline void DrawSnipeCard(RadarData::RadarConfig& cfg, RadarRender::SnipeBar& bar) {
    using namespace PluginUi;
    Card("##miscSnipe", ICON_FA_CROSSHAIRS, "Snipe timing bar",
         "While you channel Snipe, a bar fills towards its Perfect Timing window. Snipe's attack time is the time\n"
         "to a perfect release, so the window moves with your attack speed: the bar reads the skill's attack speed\n"
         "and window from the game each time a channel starts. Release in the window for the perfect shot; the\n"
         "bar then says Perfect, or how many ms early or late you were.", [&] {
        Check("Show the bar", "snipeBar", &cfg.SnipeBar);
        ImGui::SameLine();
        Check("Locked", "snipeLocked", &cfg.Snipe.Locked,
              "Unlocked: the bar stays on screen with a frame round it; drag it where you want it,\n"
              "then right-click it (or tick this) to lock it.");
        DrawSnipePreview(cfg, bar);
        if (!ImGui::BeginTabBar("##snipeTabs")) return;
        if (ImGui::BeginTabItem(ICON_FA_PALETTE "  Appearance")) {
            DrawSnipeAppearance(cfg.Snipe);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(ICON_FA_SLIDERS "  Behaviour")) {
            DrawSnipeBehaviour(cfg.Snipe);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(ICON_FA_STOPWATCH "  Timing")) {
            DrawSnipeTiming(cfg, bar);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    });
}

inline void DrawMiscTab(RadarData::RadarConfig& cfg, RadarRender::RadarOverlay& overlay) {
    DrawSnipeCard(cfg, overlay.snipe);
}

}  // namespace RadarUi
