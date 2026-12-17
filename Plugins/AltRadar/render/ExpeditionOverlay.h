#pragma once

// The Expedition planner on the radar: reads the encounter (detonator, charges, markers by type,
// buried strongboxes, explodable props, remnants, Runeshape monoliths, the area's expedition
// modifiers), asks the path worker for a charge
// plan (data/ExpeditionPlan.h), and draws the reach, the blasts and the plan on the maps and the
// ground. What it learnt of a dig is kept when the player leaves the area and back on return
// (data/ExpeditionMemory.h). Reads are throttled (entities 4 a second, memory twice a second, the area's modifiers every
// 5 seconds) and cached per entity, so DrawUI mostly pays for drawing.

#include "MapProjection.h"
#include "PathOverlay.h"
#include "PoiDrawCache.h"
#include "data/Expedition.h"
#include "data/ExpeditionMemory.h"
#include "data/ExpeditionPlan.h"
#include "data/PathMatcher.h"
#include "data/RadarConfig.h"
#include "plugin_sdk/PluginSDK.h"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace RadarRender {

class ExpeditionOverlay {
    static_assert(std::tuple_size_v<decltype(RadarData::RadarConfig::ExpeditionWorth)> == RadarExpedition::kRewardCount,
                  "one worth per RadarExpedition::Reward");

public:
    using Kind = RadarExpedition::Kind;
    using Clock = std::chrono::steady_clock;

    struct Target {
        uint32_t id = 0;
        Kind kind = Kind::None;
        float gx = 0.f, gy = 0.f;
        int reward = RadarExpedition::kUnknown;  // a marker's or strongbox's type (RadarExpedition::Reward)
        std::string icon;   // a marker's map icon id
        std::string model;  // a marker's model, once the game has streamed it in
        RadarExpedition::PropBlast blast;  // an explodable prop's own blast
        float extent = 2.25f;              // how far past a blast's radius it is caught
        bool wall = false;                 // a gate or barrier the detonation opens (OtherTarget::wall)
        std::string name;    // a monolith's anchor rune
        std::string best;    // a monolith's best reward, "3x Divine Orb"
        float price = 0.f;   // that reward's price in chaos, 0 = unpriced
        int runeWeight = 0;
        struct Option {      // a monolith's reward, as the host lists it
            std::string label;    // "3x Divine Orb"
            std::string carries;  // its propagating runes, "Cold, Time"
            float price = 0.f;    // 0 = unpriced
            int runeWeight = 0;   // the player's weights over its runes (POE2Fixer)
            int size = 0;         // runes used: one wave each
            RadarExpedition::RuneSet own = 0, carried = 0;
        };
        std::vector<Option> options;
        std::vector<RadarExpedition::PlanChoice> choices;  // options as the planner weighs them
        RadarExpedition::Monsters monsters;                 // a monster marker's pack
        int pick = -1;  // the option the plan assumes
        bool completed = false;
        RadarExpedition::MonolithChoice choice = RadarExpedition::MonolithChoice::Auto;  // the player's say (rewards window)
        std::vector<std::string> mods;  // a remnant's mod ids
        bool modsRead = false;
        bool avoid = false;
        float value = 0.f;
        bool inEncounter = false;  // within the chain's possible span of the detonator
        bool covered = false;      // a placed charge's blast reaches it
        bool planned = false;      // a planned charge's blast reaches it
        bool seen = false;         // read on this visit to the area, not only remembered
    };

    enum class Status { Off, NoEncounter, Computing, Ready, Detonated };

    // What the windows show.
    bool present = false;  // a detonator was seen in this area
    float detX = 0.f, detY = 0.f;
    bool activated = false;
    RadarExpedition::AreaMods mods;
    RadarExpedition::Physics phys;
    RadarExpedition::Charges charges;
    int total = 0;
    bool totalKnown = false;
    std::vector<std::pair<float, float>> placed;  // grid, in placement order
    size_t goneOff = 0;  // after detonation: how many of placed, in order, have gone off
    std::map<uint32_t, Target> targets;
    std::shared_ptr<const RadarPath::ExpeditionResult> plan;  // the latest, current or not
    bool planCurrent = false;
    Status status = Status::Off;

    void Reset() {
        auto memory = std::move(m_memory);
        *this = ExpeditionOverlay{};
        m_memory = std::move(memory);
    }

    // The far scan's terms: the detonator anywhere in the area, then every target of its dig, so the
    // whole dig is planned without walking up to it first. Empty once it is pressed.
    const char* FarTerms() const {
        if (!m_inMap || activated) return "";
        return present ? RadarExpedition::kFarTerms : RadarExpedition::kDetonatorTerm;
    }

    void Update(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, const RadarData::RadarConfig& cfg,
                PathOverlay& paths, const PluginSDK::WalkableGridHandle& grid, const RadarExpedition::ReadFn& read,
                const std::function<uintptr_t()>& serverData) {
        if (!ctx || !cfg.ExpeditionPlanner || snap.IsTown || snap.IsHideout) {
            if (status != Status::Off || present || m_inMap) Leave();
            return;
        }
        if (snap.AreaChangeCounter != m_area) {
            Leave();
            m_area = snap.AreaChangeCounter;
            m_areaKey = RadarExpedition::AreaKey(snap.CurrentAreaName, snap.CurrentAreaHash);
            m_recall = m_memory.Take(m_areaKey);
        }
        m_inMap = true;
        const auto now = Clock::now();
        if (now - m_entitiesAt >= std::chrono::milliseconds(250)) {
            m_entitiesAt = now;
            ReadEntities(ctx, snap);
        }
        if (!present) {
            status = Status::NoEncounter;
            return;
        }
        if (now - m_modsAt >= std::chrono::seconds(5)) {
            m_modsAt = now;
            mods = {};
            for (const auto& m : ctx->Game.GetAreaMods()) mods.Add(m.statId, m.value);
        }
        if (now - m_runesAt >= std::chrono::seconds(1)) {
            m_runesAt = now;
            ReadRuneshapes(ctx);
        }
        // After detonation the counts are frozen: one good read is enough for the info window.
        if ((!activated || !charges.known) && now - m_chargesAt >= std::chrono::milliseconds(activated ? 2000 : 500)) {
            m_chargesAt = now;
            const uintptr_t sd = serverData ? serverData() : 0;
            auto c = RadarExpedition::ReadCharges(read, sd, m_slot);
            if (c.known || !charges.known) charges = std::move(c);  // a passing miss keeps the last good read
        }

        totalKnown = charges.known;
        total = totalKnown ? charges.total : RadarExpedition::EstimatedCharges(mods);
        phys = RadarExpedition::PhysicsFor(mods.logbook || (totalKnown && total >= RadarExpedition::kGrandChargeThreshold), mods);
        placed.clear();
        m_placedFromCharges = charges.known && charges.placed.size() >= m_livePlaced.size();
        if (m_placedFromCharges)
            for (const auto& [x, y] : charges.placed) placed.emplace_back(static_cast<float>(x), static_cast<float>(y));
        else
            for (const auto& [id, p] : m_livePlaced) placed.push_back(p);
        Value(cfg);

        if (activated) {
            status = Status::Detonated;
            TrackGoneOff();
            return;
        }
        RadarExpedition::PlanInput in;
        in.detonator = Cell(detX, detY);
        for (const auto& [x, y] : placed) in.placed.push_back(Cell(x, y));
        in.charges = total;
        in.reach = phys.reach;
        in.radius = phys.radius;
        for (const auto& [id, t] : targets) {
            // A forced monolith is worth far more than anything else to the plan (taken off again when shown).
            const bool forced = Forced(t);
            auto choices = t.choices;
            if (forced)
                for (auto& c : choices) c.reward += RadarExpedition::kForceBonus;
            const float value = forced ? t.value + RadarExpedition::kForceBonus : t.value;
            if (t.inEncounter && (value > 0.f || t.avoid || t.blast.sure > 0.f || t.wall))
                in.targets.push_back({id, Cell(t.gx, t.gy), value, t.avoid, t.blast.sure, t.blast.most, t.extent, t.monsters,
                                      std::move(choices), t.wall});
        }
        const uint64_t hash = Fingerprint(in);
        plan = paths.LatestExpedition();
        planCurrent = plan && plan->inputHash == hash;
        // The last plan's charges still to place: the search starts from them, so a charge put where
        // the plan said keeps the rest of the plan unless something better turns up.
        if (plan && !planCurrent) {
            const size_t done = in.placed.size() - std::min(in.placed.size(), static_cast<size_t>(plan->plan.placedAtPlan));
            for (size_t i = done; i < plan->plan.steps.size(); ++i) in.hint.push_back(plan->plan.steps[i].at);
        }
        if (!planCurrent && !paths.ExpeditionAsked(hash) && now - m_sentAt >= std::chrono::milliseconds(300)
            && paths.RequestExpedition(grid, snap, std::move(in), hash))
            m_sentAt = now;
        status = planCurrent ? Status::Ready : Status::Computing;
        for (auto& [id, t] : targets) {
            t.planned = false;
            t.pick = -1;
        }
        if (plan) {
            for (const auto& [id, pick] : plan->plan.picks)
                if (auto it = targets.find(id); it != targets.end() && pick < static_cast<int>(it->second.options.size()))
                    it->second.pick = pick;
            for (const auto& s : plan->plan.steps)
                for (uint32_t id : s.captures)
                    if (auto it = targets.find(id); it != targets.end()) it->second.planned = true;
            for (uint32_t id : plan->plan.covered)  // a placed charge's props set off
                if (auto it = targets.find(id); it != targets.end()) it->second.covered = true;
        }
    }

    // On the minimap, or on the large map when largeMapProj is given.
    void Draw(ImDrawList* dl, PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap, const RadarData::RadarConfig& cfg,
              const MapLayerProjection* largeMapProj) const {
        if (!dl || !ctx || !present || status == Status::Off) return;
        const bool large = largeMapProj && largeMapProj->valid && snap.LargeMap.IsVisible;
        const Painter paint{dl, ctx, snap, largeMapProj, large ? View::LargeMap : View::MiniMap};
        const ImU32 planColor = ImGui::ColorConvertFloat4ToU32(cfg.ExpeditionPlanColor);
        const ImU32 blastColor = ImGui::ColorConvertFloat4ToU32(cfg.ExpeditionBlastColor);
        for (size_t i = activated ? goneOff : 0; i < placed.size(); ++i)
            paint.Disc(placed[i].first, placed[i].second, phys.radius, WithAlpha(blastColor, 50), WithAlpha(blastColor, 200));
        if (!activated) {
            const auto head = placed.empty() ? std::make_pair(detX, detY) : placed.back();
            const int left = total - static_cast<int>(placed.size());
            if (left > 0) paint.Disc(head.first, head.second, phys.reach, 0, WithAlpha(planColor, 110), 1.f);
        }
        for (const auto& [id, t] : targets) {
            if (!t.inEncounter) continue;
            if (t.kind == Kind::Prop) {
                // A prop's own blast, drawn once a charge (placed or planned) sets it off.
                if (t.covered || t.planned)
                    paint.Disc(t.gx, t.gy, t.blast.sure, WithAlpha(blastColor, 18), WithAlpha(t.covered ? blastColor : planColor, 120), 1.f);
                paint.Dot(t.gx, t.gy, IM_COL32(255, 120, 40, 255));
                continue;
            }
            if (t.avoid) paint.Cross(t.gx, t.gy, IM_COL32(255, 70, 70, 255));
            else if (t.covered) paint.Dot(t.gx, t.gy, IM_COL32(110, 230, 110, 255));
            else if (t.planned) paint.Ring(t.gx, t.gy, planColor);
        }
        if (activated || !plan) return;
        const ImU32 line = planCurrent ? planColor : WithAlpha(planColor, 110);
        for (size_t i = 0; i < plan->plan.steps.size(); ++i) {
            const auto& s = plan->plan.steps[i];
            paint.Walk(s.walk, line);
            paint.Disc(static_cast<float>(s.at.x), static_cast<float>(s.at.y), phys.radius, WithAlpha(planColor, 25),
                       WithAlpha(planColor, planCurrent ? 170 : 80), 1.f);
        }
        for (size_t i = 0; i < plan->plan.steps.size(); ++i)
            paint.Number(static_cast<float>(plan->plan.steps[i].at.x), static_cast<float>(plan->plan.steps[i].at.y),
                         placed.size() + i + 1, line, plan->plan.steps[i].bridge);
    }

    // On the ground: the next planned charges, numbered, with their blast, within the set range of the player.
    void DrawWorld(ImDrawList* dl, PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap,
                   const RadarData::RadarConfig& cfg) const {
        if (!dl || !ctx || !present || activated || !plan || !cfg.ExpeditionOnGround || !snap.Player.IsValid) return;
        Painter paint{dl, ctx, snap, nullptr, View::World};
        paint.worldScale = WorldToGridScale(snap, ctx);
        paint.playerHeight = TerrainHeightAtGrid(ctx, snap.Player.GridPositionX, snap.Player.GridPositionY);
        const ImU32 color = ImGui::ColorConvertFloat4ToU32(cfg.ExpeditionPlanColor);
        // Only the next few in order: a late step that loops back near the player would read as next.
        const size_t shown = static_cast<size_t>(std::max(1, cfg.ExpeditionGroundSteps));
        for (size_t i = 0; i < plan->plan.steps.size() && i < shown; ++i) {
            const auto& s = plan->plan.steps[i];
            const float x = static_cast<float>(s.at.x), y = static_cast<float>(s.at.y);
            if (std::hypot(x - snap.Player.GridPositionX, y - snap.Player.GridPositionY) > cfg.ExpeditionGroundRange) continue;
            paint.Disc(x, y, phys.radius, 0, WithAlpha(color, planCurrent ? 160 : 70), 2.f);
            paint.Number(x, y, placed.size() + i + 1, color, s.bridge);
        }
    }

    // Values in chaos the windows sum: what the plan uncovers, what placed charges already did.
    float PlannedValue() const {
        if (!plan) return 0.f;
        float v = plan->plan.value;
        for (const auto& step : plan->plan.steps)
            for (uint32_t id : step.captures)
                if (const auto it = targets.find(id); it != targets.end() && Forced(it->second)) v -= RadarExpedition::kForceBonus;
        return std::max(0.f, v);
    }
    static bool Forced(const Target& t) {
        return t.kind == Kind::Monolith && !t.completed && t.choice == RadarExpedition::MonolithChoice::Force;
    }
    // Every monolith of the dig (RadarExpedition::MapWorth).
    RadarExpedition::MapWorth MapWorth() const {
        RadarExpedition::MapWorth w;
        for (const auto& [id, t] : targets)
            if (t.kind == Kind::Monolith && t.inEncounter) RadarExpedition::AddMonolith(w, t.price, t.completed);
        return w;
    }

private:
    enum class View { MiniMap, LargeMap, World };

    static RadarPath::Cell Cell(float x, float y) {
        return {static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y))};
    }
    static ImU32 WithAlpha(ImU32 c, int a) { return (c & 0x00FFFFFFu) | (static_cast<ImU32>(a) << 24); }

    struct Remembered {
        float detX = 0.f, detY = 0.f;
        bool activated = false;
        std::map<uint32_t, Target> targets;
    };

    // Keeps what was learnt of this area's dig, then forgets it here.
    void Leave() {
        if (present) {
            for (auto& [id, t] : targets) t.seen = false;
            m_memory.Store(m_areaKey, Remembered{detX, detY, activated, std::move(targets)});
        } else if (m_recall) {  // left before its detonator was seen again
            m_memory.Store(m_areaKey, std::move(*m_recall));
        }
        Reset();
    }

    // The entity's target: by id, else a remembered one it stands for, now under its id.
    Target& TargetFor(uint32_t id, Kind kind, float gx, float gy) {
        if (auto it = targets.find(id); it != targets.end()) return it->second;
        Target t;
        if (auto old = RadarExpedition::RecalledNear(targets, kind, gx, gy); old != targets.end()) {
            t = std::move(old->second);
            targets.erase(old);
        }
        return targets[id] = std::move(t);
    }

    // Which placed charges are still standing: a charge is its explosive entity, gone once it goes off.
    void TrackGoneOff() {
        if (!m_placedFromCharges) {  // the live charges themselves: one gone off is already not in placed
            goneOff = 0;
            return;
        }
        std::vector<bool> live(placed.size(), false);
        for (size_t i = 0; i < placed.size(); ++i)
            for (const auto& [id, p] : m_livePlaced)
                live[i] = live[i] || std::hypot(p.first - placed[i].first, p.second - placed[i].second) <= 3.f;
        m_seen.resize(placed.size(), false);
        for (size_t i = 0; i < placed.size(); ++i) m_seen[i] = m_seen[i] || live[i];
        goneOff = std::max(goneOff, RadarExpedition::ChargesGoneOff(m_seen, live));
    }

    void ReadEntities(PluginSDK::Context* ctx, const PluginSDK::Snapshot& snap) {
        m_livePlaced.clear();
        for (const auto& e : snap.Entities) {
            const auto kind = RadarExpedition::KindOf(RadarData::NarrowPath(e.Path));
            if (kind == Kind::None) continue;
            if (kind == Kind::Detonator) {
                // What was learnt here before, once its detonator is where it was: the area key may
                // name every map of this name, not this one. What this pass read so far is read
                // again in the next.
                if (m_recall && std::hypot(e.GridPositionX - m_recall->detX, e.GridPositionY - m_recall->detY) <= 5.f) {
                    activated = m_recall->activated;
                    targets = std::move(m_recall->targets);
                }
                m_recall.reset();
                present = true;
                detX = e.GridPositionX;
                detY = e.GridPositionY;
                // The detonator's state 0 is "activated": 1 once it is pressed (immo-poe, 0.5.4).
                uint64_t v = 0;
                if (!e.IsSleeping && e.Components.HasStateMachine()
                    && ctx->Sekhema.GetStateMachineValue(e.Components.StateMachine, 0, v) && v != 0)
                    activated = true;
                continue;
            }
            if (kind == Kind::Explosive) {
                m_livePlaced.emplace_back(e.Id, std::make_pair(e.GridPositionX, e.GridPositionY));
                continue;
            }
            auto& t = TargetFor(e.Id, kind, e.GridPositionX, e.GridPositionY);
            t.id = e.Id;
            t.seen = true;
            t.kind = kind;
            t.gx = e.GridPositionX;
            t.gy = e.GridPositionY;
            t.extent = RadarExpedition::ExtentOf(kind, RadarData::NarrowPath(e.Path));
            if (kind == Kind::Marker) {
                if (t.icon.empty() && e.Components.HasMinimapIcon()) t.icon = PoiDrawCache::MinimapIconId(ctx, e);
                if (t.model.empty() && e.Components.HasAnimated()) t.model = ctx->Components.ReadAnimated(e.Components.Animated).Path;
                t.reward = RadarExpedition::MarkerReward(t.icon, t.model);
            } else if (kind == Kind::Strongbox) {
                t.reward = RadarExpedition::StrongboxReward(RadarData::NarrowPath(e.Path));
                t.completed = e.Components.Chest && ctx->Components.IsChestOpened(e.Components.Chest);
            } else if (kind == Kind::Prop) {
                t.blast = RadarExpedition::PropBlastOf(RadarData::NarrowPath(e.Path));
            } else if (kind == Kind::Boss) {
                t.reward = RadarExpedition::kFrozenBoss;
                t.completed = e.MaxHP > 0 && e.CurrentHP <= 0;  // slain: freed earlier
            } else if (kind == Kind::Sentry) {
                // shortcut: always counted as dormant. Only a blast wakes one and plans are made before
                // the detonator is pressed; its "activated" state (AutoExpedition) would be needed if a
                // sentry ever outlives an encounter.
                t.reward = RadarExpedition::kSentry;
            } else if (kind == Kind::Other) {
                const std::string path = RadarData::NarrowPath(e.Path);
                if (RadarExpedition::NeedsModel(path) && t.model.empty() && e.Components.HasAnimated())
                    t.model = ctx->Components.ReadAnimated(e.Components.Animated).Path;
                const auto* o = RadarExpedition::OtherTargetOf(path, t.model);
                t.reward = o->reward;
                t.extent = o->extent;
                t.wall = o->wall;
                t.completed = e.MaxHP > 0 && e.CurrentHP <= 0;  // a frozen zealot already slain
            }
            if (kind == Kind::Remnant && t.model.empty() && e.Components.HasAnimated())
                t.model = ctx->Components.ReadAnimated(e.Components.Animated).Path;
            if (kind == Kind::Remnant && !t.modsRead && e.Components.HasOMP()) {
                for (const auto& m : ctx->Components.EnumerateMonsterMods(e.Components.OMP))
                    if (m.Id.rfind("ExpeditionRelic", 0) == 0) t.mods.push_back(m.Id);
                t.modsRead = !t.mods.empty();
            }
        }
        // Charges are numbered by entity id, which grows in placement order.
        std::sort(m_livePlaced.begin(), m_livePlaced.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    }

    void ReadRuneshapes(PluginSDK::Context* ctx) {
        std::vector<PluginSDK::Runeshape> runeshapes;
        try {
            runeshapes = ctx->Runeshape.Runeshapes();
        } catch (...) {
            return;
        }
        for (const auto& r : runeshapes) {
            auto it = targets.find(static_cast<uint32_t>(r.entityId));
            if (it == targets.end() || it->second.kind != Kind::Monolith) continue;
            auto& t = it->second;
            t.name = r.anchorName;
            t.completed = r.completed;
            t.runeWeight = r.comboWeight;
            t.best.clear();
            t.price = 0.f;
            t.options.clear();
            for (const auto& w : ctx->Runeshape.Rewards(r.entityId)) {
                Target::Option o;
                o.label = w.count > 1 ? std::to_string(w.count) + "x " + w.name : w.name;
                o.carries = w.propagatingRunes;
                o.price = w.priced ? w.totalChaos : 0.f;
                o.runeWeight = w.comboWeight;
                o.size = w.recipeSize > 0 ? w.recipeSize : r.holeCount;
                o.carried = RadarExpedition::RuneSetOf(w.propagatingRunes);
                o.own = RadarExpedition::SetOfSlots(RadarExpedition::OptionSlots(o.size, w.name, w.count, r.anchorRuneIdx,
                                                                                r.anchorPos, r.propagatingSlots, o.carried))
                        | o.carried;
                if (w.priced && w.totalChaos > t.price) {
                    t.price = w.totalChaos;
                    t.best = o.label;
                }
                t.options.push_back(std::move(o));
            }
        }
    }

    void Value(const RadarData::RadarConfig& cfg) {
        const float span = static_cast<float>(total) * phys.reach + phys.radius;
        for (auto& [id, t] : targets) {
            // shortcut: a monolith counts as the dig's when it is within the chain's span of the
            // detonator; the game's own flag for a standalone one (RuneStation RecipeMode) is not in
            // the SDK. Read it if standalone monoliths turn up in plans.
            t.inEncounter = std::hypot(t.gx - detX, t.gy - detY) <= span;
            t.covered = false;
            for (const auto& [x, y] : placed)
                t.covered |= std::hypot(t.gx - x, t.gy - y) <= std::max(1.f, phys.radius - 1.f) + t.extent;
            t.avoid = false;
            for (const auto& m : t.mods)
                t.avoid |= std::find(cfg.ExpeditionAvoidMods.begin(), cfg.ExpeditionAvoidMods.end(), m)
                           != cfg.ExpeditionAvoidMods.end();
            t.choices.clear();
            t.monsters = {};
            switch (t.kind) {
                case Kind::Marker:
                    t.value = cfg.ExpeditionWorth[static_cast<size_t>(t.reward)];
                    if (t.reward == RadarExpedition::kRareMonster || t.reward == RadarExpedition::kMonster)
                        t.monsters = RadarExpedition::MarkerMonsters(t.reward == RadarExpedition::kRareMonster, t.value);
                    break;
                case Kind::Strongbox:
                case Kind::Boss:
                case Kind::Sentry:
                case Kind::Other: t.value = t.completed ? 0.f : cfg.ExpeditionWorth[static_cast<size_t>(t.reward)]; break;
                case Kind::Monolith:
                    t.value = t.completed ? 0.f
                                          : t.price * cfg.ExpeditionPriceScale
                                                + static_cast<float>(std::max(0, t.runeWeight)) * cfg.ExpeditionRuneWeightValue;
                    // Each reward: its price, the player's rune weights, and its waves' monsters with its own runes.
                    if (!t.completed && !t.options.empty()) {
                        t.value = 0.f;
                        for (const auto& o : t.options) {
                            RadarExpedition::PlanChoice c;
                            c.reward = o.price * cfg.ExpeditionPriceScale
                                       + static_cast<float>(std::max(0, o.runeWeight)) * cfg.ExpeditionRuneWeightValue;
                            const auto w = RadarExpedition::RemnantWaves(o.size);
                            c.waves = {w.normal * cfg.ExpeditionWaveScale, w.magic * cfg.ExpeditionWaveScale, w.rare * cfg.ExpeditionWaveScale};
                            c.own = o.own;
                            c.carries = o.carried;
                            t.value = std::max(t.value, c.reward + RadarExpedition::WorthWith(c.waves, c.own, c.own));
                            t.choices.push_back(c);
                        }
                    }
                    break;
                case Kind::Remnant: {
                    const auto* special = RadarExpedition::SpecialRelicOf(t.mods, t.model);
                    t.reward = special ? special->reward : RadarExpedition::kUnknown;
                    t.value = t.avoid ? 0.f : special ? cfg.ExpeditionWorth[static_cast<size_t>(special->reward)] : cfg.ExpeditionRemnantValue;
                    if (special && special->effectBit >= 0 && t.value > 0.f) {
                        RadarExpedition::PlanChoice c;
                        c.reward = t.value;
                        c.carries = RadarExpedition::Bit(special->effectBit);
                        c.relic = true;
                        t.choices.push_back(c);
                    }
                    break;
                }
                default: t.value = 0.f;
            }
            if (t.value < cfg.ExpeditionMinValue || (t.kind == Kind::Monolith && t.choice == RadarExpedition::MonolithChoice::Skip)) {
                t.value = 0.f;
                t.choices.clear();
                t.monsters = {};
            }
        }
    }

    static uint64_t Fingerprint(const RadarExpedition::PlanInput& in) {
        uint64_t h = 1469598103934665603ull;
        auto mix = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
        mix(static_cast<uint64_t>(in.detonator.x) << 32 | static_cast<uint32_t>(in.detonator.y));
        for (const auto& p : in.placed) mix(static_cast<uint64_t>(p.x) << 32 | static_cast<uint32_t>(p.y));
        mix(static_cast<uint64_t>(in.charges));
        mix(static_cast<uint64_t>(std::lround(in.reach * 10.f)) << 32 | static_cast<uint64_t>(std::lround(in.radius * 10.f)));
        for (const auto& t : in.targets) {
            mix(t.id);
            mix(static_cast<uint64_t>(t.cell.x) << 32 | static_cast<uint32_t>(t.cell.y));
            mix(static_cast<uint64_t>(std::lround(t.value * 10.f)) << 2 | (t.wall ? 2u : 0u) | (t.avoid ? 1u : 0u));
            mix(static_cast<uint64_t>(std::lround(t.sets * 10.f)) << 16 | static_cast<uint64_t>(std::lround(t.extent * 10.f)));
            mix(static_cast<uint64_t>(std::lround(t.monsters.Worth() * 10.f)));
            for (const auto& c : t.choices) {
                mix(static_cast<uint64_t>(std::lround(c.reward * 10.f)) << 20 ^ static_cast<uint64_t>(std::lround(c.waves.Worth() * 10.f)));
                mix(c.own);
                mix(c.carries);
            }
        }
        return h;
    }

    // Grid to screen as PathOverlay's painter does. A circle is three projections (its centre and
    // two axes) drawn as an ellipse: the maps are affine around a point, and the ground nearly so.
    struct Painter {
        ImDrawList* dl;
        PluginSDK::Context* ctx;
        const PluginSDK::Snapshot& snap;
        const MapLayerProjection* largeMapProj;
        View view;
        float worldScale = 0.f;
        float playerHeight = 0.f;

        bool Project(float gx, float gy, float height, ImVec2& out) const {
            if (view == View::World) {
                const float wx = snap.Player.WorldX + (gx - snap.Player.GridPositionX) * worldScale;
                const float wy = snap.Player.WorldY + (gy - snap.Player.GridPositionY) * worldScale;
                return ctx->Render.WorldToScreen(wx, wy, snap.Player.WorldZ + height - playerHeight, out.x, out.y);
            }
            const ProjectedScreen s = view == View::LargeMap
                                          ? ProjectGridLargeMapLayer(*largeMapProj, ctx, snap, gx, gy, 0.f, MapLayerSubject::Terrain)
                                          : ProjectGridToMiniMapScreen(ctx, snap, gx, gy, height, -2000.f);
            out = ImVec2(s.sx, s.sy);
            return s.valid;
        }
        float Height(float gx, float gy) const { return view == View::LargeMap ? 0.f : TerrainHeightAtGrid(ctx, gx, gy); }

        void Disc(float gx, float gy, float r, ImU32 fill, ImU32 edge, float thickness = 1.5f) const {
            const float h = Height(gx, gy);
            ImVec2 c, ax, ay;
            constexpr float kAxis = 8.f;
            if (!Project(gx, gy, h, c) || !Project(gx + kAxis, gy, h, ax) || !Project(gx, gy + kAxis, h, ay)) return;
            const float s = r / kAxis;
            const ImVec2 u((ax.x - c.x) * s, (ax.y - c.y) * s), v((ay.x - c.x) * s, (ay.y - c.y) * s);
            constexpr int kSegments = 40;
            ImVec2 pts[kSegments];
            for (int i = 0; i < kSegments; ++i) {
                const float a = 6.2831853f * static_cast<float>(i) / kSegments;
                pts[i] = ImVec2(c.x + u.x * std::cos(a) + v.x * std::sin(a), c.y + u.y * std::cos(a) + v.y * std::sin(a));
            }
            if (fill & 0xFF000000u) dl->AddConvexPolyFilled(pts, kSegments, fill);
            if (edge & 0xFF000000u) dl->AddPolyline(pts, kSegments, edge, ImDrawFlags_Closed, thickness);
        }

        void Walk(const std::vector<RadarPath::Cell>& walk, ImU32 color) const {
            if (walk.size() < 2) return;
            // Every few cells is enough for a line, and keeps the host calls down.
            ImVec2 prev;
            bool have = false;
            for (size_t i = 0; i < walk.size(); i = i + 4 < walk.size() || i + 1 == walk.size() ? i + 4 : walk.size() - 1) {
                ImVec2 s;
                const float gx = static_cast<float>(walk[i].x), gy = static_cast<float>(walk[i].y);
                if (!Project(gx, gy, Height(gx, gy), s)) {
                    have = false;
                    continue;
                }
                if (have) {
                    dl->AddLine(prev, s, IM_COL32(0, 0, 0, 140), 3.5f);
                    dl->AddLine(prev, s, color, 1.8f);
                }
                prev = s;
                have = true;
            }
        }

        void Number(float gx, float gy, size_t number, ImU32 color, bool bridge) const {
            ImVec2 s;
            if (!Project(gx, gy, Height(gx, gy), s)) return;
            const float r = view == View::World ? 12.f : view == View::LargeMap ? 8.f : 6.f;
            dl->AddCircleFilled(s, r, IM_COL32(0, 0, 0, 200));
            dl->AddCircle(s, r, color, 0, bridge ? 1.f : 2.f);
            char label[8];
            std::snprintf(label, sizeof(label), "%zu", number);
            const float scale = view == View::World ? 1.f : view == View::LargeMap ? 0.8f : 0.65f;
            const ImVec2 size = ImGui::CalcTextSize(label);
            dl->AddText(nullptr, ImGui::GetFontSize() * scale,
                        ImVec2(s.x - size.x * scale * 0.5f, s.y - size.y * scale * 0.5f), IM_COL32_WHITE, label);
        }

        void Dot(float gx, float gy, ImU32 color) const {
            ImVec2 s;
            if (!Project(gx, gy, Height(gx, gy), s)) return;
            dl->AddCircleFilled(s, 3.f, IM_COL32(0, 0, 0, 200));
            dl->AddCircleFilled(s, 2.f, color);
        }
        void Ring(float gx, float gy, ImU32 color) const {
            ImVec2 s;
            if (!Project(gx, gy, Height(gx, gy), s)) return;
            dl->AddCircle(s, 6.f, IM_COL32(0, 0, 0, 200), 0, 3.f);
            dl->AddCircle(s, 6.f, color, 0, 1.5f);
        }
        void Cross(float gx, float gy, ImU32 color) const {
            ImVec2 s;
            if (!Project(gx, gy, Height(gx, gy), s)) return;
            constexpr float d = 5.f;
            for (const ImU32 c : {IM_COL32(0, 0, 0, 220), color}) {
                const float w = c == color ? 2.f : 4.f;
                dl->AddLine(ImVec2(s.x - d, s.y - d), ImVec2(s.x + d, s.y + d), c, w);
                dl->AddLine(ImVec2(s.x - d, s.y + d), ImVec2(s.x + d, s.y - d), c, w);
            }
        }
    };

    uint64_t m_area = UINT64_MAX;
    Clock::time_point m_entitiesAt{}, m_modsAt{}, m_runesAt{}, m_chargesAt{}, m_sentAt{};
    std::vector<std::pair<uint32_t, std::pair<float, float>>> m_livePlaced;
    std::vector<bool> m_seen;  // after detonation: each placed charge seen standing since
    bool m_placedFromCharges = false;  // placed is the game's list, not the live explosives
    uint32_t m_slot = 0;
    bool m_inMap = false;  // the planner is on in a map: the far scan looks for a detonator
    std::string m_areaKey;
    std::optional<Remembered> m_recall;  // this area's memory, until its detonator is seen
    RadarExpedition::AreaMemory<Remembered> m_memory;  // kept through Reset
};

} // namespace RadarRender
