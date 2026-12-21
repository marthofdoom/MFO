#pragma once
// native/iaus/kernel/KLightField.h -- HOW LIT IS THIS PLACE, and the engine's detection formula, in the KERNEL SUBSET (GPU slice G5b,
// Docs/research/2026-12/gpu-g5-plan.md 5.3). MOVED, NOT REWRITTEN from iaus/Light.h (_agentlogs/mfo/gpu-g5b-scripts/gen_spots.py regenerates this file and
// logs each substitution); same namespace, same names, so every caller is unchanged. iaus/Light.h stays the documentation of what a level is, where
// samples come from and which numbers may change; it keeps the host's Field, CastTier (Decide's) and EachFormulaNumber (the dump).
// kernel/KLight.h (what Generate reads) stays free of the environment: this file includes KEnv.h, that one does not.
//   FIELD: one text over Light::Field (std::vector) and FieldK (SpanVec, kFieldSamples rows). Add drops the oldest at the bound, so a FieldK of
//   kFieldSamples rows never refuses. The spelling changes: MFO_HD; std:: floor / sqrt / fabs / trunc / pow / isfinite -> K::; std::clamp ->
//   Prune::ClampStd; std::erase_if, erase(min_element) -> Kern::EraseIf, EraseAt; size() -> Kern::Count; a score -> int through K::ToInt.
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KEnv.h"
#include "iaus/kernel/KList.h"
#include "iaus/kernel/KPrune.h"    // Prune::ClampStd
#include "iaus/kernel/KTuning.h"   // MoveTuningContract

#include <algorithm>   // std::max: constexpr, so host and device
#include <cstddef>
#include <cstdint>

namespace MFO::Iaus::Light {

    enum class Source : std::uint8_t { Actor = 0, Sampler, Lab };
    struct Sample { Env::Vec3 p; float level = 0.0f; double t = 0.0; Source source = Source::Actor; };
    struct Read { float level = -1.0f, conf = 0.0f; [[nodiscard]] MFO_HD bool Known() const { return level >= 0.0f; } };   // level < 0 = unknown

    inline constexpr float kCellU = 128.0f;             // one sample a cell of this
    inline constexpr std::size_t kFieldSamples = 256;   // memory bound, the oldest goes
    struct FieldK { Kern::SpanVec<Sample> samples; };   // Light::Field's kernel twin
    template <class F>
    concept FieldContract = Env::EnvGrowsBy<decltype(std::declval<F&>().samples), Sample>;

    template <FieldContract F>
    MFO_HD inline void Add(F& a_f, const Sample& a_s) {
        if (!K::IsFinite(a_s.p.x) || !K::IsFinite(a_s.p.y) || !K::IsFinite(a_s.p.z) || !K::IsFinite(a_s.level) || a_s.level < 0.0f || !K::IsFiniteD(a_s.t)) return;
        const auto cell = [](float v) { return K::Floor(v / kCellU); };
        for (Sample& o : a_f.samples)
            if (cell(o.p.x) == cell(a_s.p.x) && cell(o.p.y) == cell(a_s.p.y) && cell(o.p.z) == cell(a_s.p.z)) { if (a_s.t >= o.t) o = a_s; return; }
        if (Kern::Count(a_f.samples) >= kFieldSamples) { std::size_t old = 0; for (std::size_t i = 1; i < Kern::Count(a_f.samples); ++i) if (a_f.samples[i].t < a_f.samples[old].t) old = i; Kern::EraseAt(a_f.samples, old); }
        a_f.samples.push_back(a_s);
    }
    template <FieldContract F, Kernel::MoveTuningContract T>
    MFO_HD inline void Decay(F& a_f, double a_now, const T& a_t) {
        (void)Kern::EraseIf(a_f.samples, [&](const Sample& s) { return !(a_now - s.t >= 0.0 && a_now - s.t < static_cast<double>(a_t.lightMaxAgeSec)); });
    }
    // The level at a place. Unknown when nothing near and fresh enough says (confidence under t.lightMinConf).
    template <FieldContract F, Kernel::MoveTuningContract T>
    [[nodiscard]] MFO_HD inline Read At(const F& a_f, const Env::Vec3& a_p, double a_now, const T& a_t) {
        Read best; float bd = kInf;
        for (const Sample& s : a_f.samples) {
            const float dx = s.p.x - a_p.x, dy = s.p.y - a_p.y;
            const float d = K::Sqrt(dx * dx + dy * dy);
            const double age = a_now - s.t;
            if (!(d < a_t.lightNearU) || K::Abs(s.p.z - a_p.z) > a_t.lightStoreyU || !(age >= 0.0 && age < static_cast<double>(a_t.lightMaxAgeSec))) continue;
            const float conf = (1.0f - d / a_t.lightNearU) * (1.0f - static_cast<float>(age) / a_t.lightMaxAgeSec);
            if (conf < a_t.lightMinConf || !(d < bd)) continue;   // the NEAREST one that counts
            bd = d; best = { s.level, conf };
        }
        return best;
    }

    // ── the engine's detection formula (iaus/Light.h says where it is from) ──
    struct DetectGmst {
        float base = -15.0f, skillMult = 0.5f, alertMod = 0.0f, combatMod = -0.4f;
        float percMin = 0.0f, percMax = 100.0f;
        float maxDist = 2500.0f, extDistMult = 2.1f, flyDistMult = 3.0f, attenExp = 2.0f;
        float nonTargetDistMult = 0.75f, losAngle = 60.0f, losMultExt = 0.5f, losMultInt = 0.75f, viewCone = 190.0f;
        float soundsMult = 1.0f, soundLosMult = 0.3f, actionMult = 2.0f, runningMult = 2.0f, weightBase = 12.0f, weightMult = 0.5f;
        float lightMult = 0.33f, lightExtMult = 0.5f, lightMoveMult = 0.01f, lightRunMult = 0.2f, lightMod = 15.0f, lightMax = 300.0f, largeSizeMult = 1.0f;
        float lostTime = 10.0f, lostNoticedDist = 256.0f;
        float barSneak = 70.0f, bar = 25.0f;
        float spMax = 100.0f, spRegenLostWait = 10.0f;
        float updateMin = 1.0f;
        float soundSilent = 10.0f, soundNormal = 50.0f, actionTimer = 1.2f;
    };

    struct DetectIn {      // O = the observer (a foe), T = the target (the follower)
        float dist = 0;
        float angleDeg = 0;         // O's heading to T, 0 = straight ahead
        bool  losGeom = true;       // nothing solid between them (the caller's ray); used only inside the shrunk range
        bool  exterior = false, flying = false;
        bool  inCombatO = true;
        bool  targetIsOsTarget = false;   // T is O's own combat target (else: range x fDetectionCombatNonTargetDistanceMult, alert + fSneakCombatMod)
        bool  oHasTarget = true;
        float skillO = 15, skillT = 15;   // Sneak actor values; skillT already carries perk entry 57
        bool  sneakingT = false, moving = false, running = false, invisible = false;
        float noiseMult = 1;        // T's MovementNoiseMult actor value
        float moveMod = 1;          // perk entry 48 ModDetectionMovement on lightMove (owner T)
        float weight = 0;           // T's equipped weight
        float action = 0;           // T's actionValue: the noise of what he is doing now
        float light = 0;            // T's light level, 0 .. iLightLevelMax (the caller's model of the cached level, after the interior / exterior mod)
    };
    struct DetectOut {
        int   level = -1000;        // the caller's init: the sight road did not run
        bool  ran = false, los = false, inViewCone = false;
        float sound = 0, light = 0, skill = 0, score = 0, range = 0;
    };

    // The light term alone: what a level adds to the score of somebody in view, before distance and movement.
    [[nodiscard]] MFO_HD inline float DetectLightTerm(float a_level, bool a_exterior, const DetectGmst& g) { return Prune::ClampStd(a_level, 0.0f, g.lightMax) * (a_exterior ? g.lightExtMult : g.lightMult) + g.lightMod; }

    // Section 3 (the range) then section 4 (the score) of calculate-detection-re.md.
    [[nodiscard]] MFO_HD inline DetectOut DetectLevel(const DetectGmst& g, const DetectIn& in) {
        DetectOut o;
        const float maxDist = g.maxDist * (in.exterior ? g.extDistMult : 1.0f) * (in.flying ? g.flyDistMult : 1.0f);
        float range = maxDist;
        if (in.inCombatO && !in.targetIsOsTarget) range *= g.nonTargetDistMult;   // a non-player target that is not O's own combat target
        o.range = range;
        if (!(in.dist < range)) return o;   // outside the first range nothing of the sight road runs
        o.ran = true;
        float shrunk = range;
        if (in.angleDeg > g.losAngle)
            shrunk *= 1.0f + (in.angleDeg - g.losAngle) / (180.0f - g.losAngle) * ((in.exterior ? g.losMultExt : g.losMultInt) - 1.0f);
        o.los = in.losGeom && in.dist < shrunk;   // the LOS test only inside the shrunk range
        o.inViewCone = o.los && in.angleDeg < 0.5f * g.viewCone;

        const bool busyO = in.oHasTarget && !in.targetIsOsTarget;
        const float alert = 1.0f + (in.inCombatO ? g.alertMod : 0.0f) + (busyO ? g.combatMod : 0.0f);
        const float perception = g.percMin + (g.percMax - g.percMin) * Prune::ClampStd(in.skillO, 0.0f, 100.0f) / 100.0f;
        const float distF = K::Pow((std::max)(0.0f, (maxDist - in.dist) / maxDist), g.attenExp);

        const float soundF = distF * (o.los ? 1.0f : g.soundLosMult);
        const float moveNoise = (in.moving ? 1.0f : 0.0f) * (std::max)(in.noiseMult, 0.0f) * (g.weightBase + g.weightMult * in.weight);
        o.sound = (std::max)(0.0f, (K::Trunc(g.actionMult) * in.action + (in.running ? g.runningMult : 1.0f) * moveNoise) * g.soundsMult * soundF);

        const float lightMove = (1.0f + g.lightMoveMult * (in.moving ? 1.0f : 0.0f) + g.lightRunMult * (in.running ? 1.0f : 0.0f)) * in.moveMod;
        const float lightBase = DetectLightTerm(in.light, in.exterior, g);
        o.light = (std::max)(0.0f, (o.inViewCone && !in.invisible ? 1.0f : 0.0f) * distF * lightMove * lightBase * g.largeSizeMult);

        o.skill = (distF * alert * perception - (in.sneakingT ? in.skillT : 0.0f)) * g.skillMult;
        o.score = g.base + o.sound + o.light + o.skill;
        o.level = o.score >= 1.0f ? K::ToInt(o.score) : o.score > 0.0f ? 1 : K::ToInt(o.score);
        if (o.level == 0) o.level = -1;   // CalculateDetection: a result of exactly 0 becomes -1
        return o;
    }
}
