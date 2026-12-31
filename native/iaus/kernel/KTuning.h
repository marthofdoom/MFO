#pragma once
// native/iaus/kernel/KTuning.h -- the TUNING VIEW the generator reads, in the KERNEL SUBSET (GPU slice G4c2, Docs/research/2026-12/gpu-sim-plan.md
// 4 and 8; marth 2026-12-16, option A: one text, templated over the type).
//
// iaus/Core.h's Tuning is the DLL's whole table (std::array rows, the movement and light knobs, the scorer's curves). Generate (kernel/KGenerate.h)
// and its callees read only the members listed below, so a GPU / slot-world build hands them a TuningView: the same member names, types and
// defaults, plain data. THE CONTRACT (TuningContract) is the list: the generator is constrained by it, iaus/Core.h static_asserts that Tuning
// satisfies it and this file that the view does; tools/gpu/dllequiv/ViewOf.h copies the members and compares the defaults with Tuning's.
//   WorthTable worth (kernel/KWorth.h) and SpellWorth spellWorth (kernel/KSpellWorth.h) are plain data already: host and view hold the same type.
// TO ADD a member the generator reads: the host's Tuning member (iaus/Core.h) AND one row of MFO_K_TUNING_SCALARS (type, name, Tuning's default),
// in Tuning's order.
//
// EmergencyLevelOf: the body of iaus/Core.h's EmergencyLevel (Catalogue.cpp), MOVED as a template over this contract (Generate calls it; the host
// EmergencyLevel is a one-line call of it, so there is one text).
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KGear.h"         // Gear::GearTuning
#include "iaus/kernel/KScore.h"        // Kernel::Clamp (EmergencyLevel's)
#include "iaus/kernel/KSpellWorth.h"   // SpellWorth
#include "iaus/kernel/KWorth.h"        // WorthTable

#include <concepts>
#include <type_traits>

// THE SCALAR MEMBERS the generator reads, X(type, name, Tuning's default), in Tuning's order (iaus/Core.h documents each one).
#define MFO_K_TUNING_SCALARS(X) \
    X(float, bowWeaponRange, 3000.0f) \
    X(float, emergencyHpHigh, 0.35f) \
    X(float, emergencyHpLow, 0.10f) \
    X(float, rowlessPowerCooldownSec, 10.0f) \
    X(float, rowlessTauntCooldownSec, 30.0f) \
    X(float, concChannelSec, 11.5f) \
    X(float, handRedrawSec, 0.65f) \
    X(float, spellCastSec, 1.5f) \
    X(float, groundCooldownSec, 3.0f) \
    X(float, disengageCooldownSec, 25.0f) \
    X(float, blockCooldownSec, 2.0f) \
    X(float, bashCooldownSec, 4.0f) \
    X(float, backOffCooldownSec, 6.0f) \
    X(float, stepCooldownSec, 3.0f) \
    X(float, regroupCooldownSec, 6.0f) \
    X(float, unmeasuredDamage, 0.5f) \
    X(float, lightDarkHoldSec, 6.0f) \
    X(float, sidestepCooldownSec, 3.0f) \
    X(float, sidestepStep, 150.0f) \
    X(float, sidestepMaxSec, 2.0f) \
    X(float, sidestepLateSec, 0.2f) \
    X(float, sidestepBlowSec, 1.25f) \
    /* end */

// THE SCALAR MEMBERS the movement pass reads (GPU slice G5b: kernel/KSpots.h, KLightField.h; the pass itself: G5c), the same way. spotActionMomentum is not
// here: the action scorer's caller reads it, no movement code.
#define MFO_K_MOVE_SCALARS(X) \
    X(float, spotPinKinds, 0.0f) \
    X(float, spotMomentum, 1.25f) \
    X(float, spotPreempt, 0.15f) \
    X(float, spotRadius, 1500.0f) \
    X(float, spotSplitArea, 160000.0f) \
    X(float, spotEyeU, 110.0f) \
    X(float, spotHighU, 96.0f) \
    X(float, spotPortalU, 180.0f) \
    X(float, spotPortalStandU, 100.0f) \
    X(float, spotExitU, 500.0f) \
    X(float, spotPeelU, 250.0f) \
    X(float, orderLeash, 64.0f) \
    X(float, orderLeashPin, 40.0f) \
    X(float, orderArrive, 24.0f) \
    X(float, orderHoldMomentum, 1.25f) \
    X(float, orderLeadSec, 2.0f) \
    X(float, spotArriveU, 90.0f) \
    X(float, spotFactMoveU, 128.0f) \
    X(float, spotFactMaxAgeSec, 5.0f) \
    X(float, spotKeptAgeSec, 1.0f) \
    X(float, spotUnknownExposure, 0.75f) \
    X(float, lightNearU, 256.0f) \
    X(float, lightStoreyU, 96.0f) \
    X(float, lightMaxAgeSec, 20.0f) \
    X(float, lightMinConf, 0.25f) \
    X(float, lightLitLevel, 45.0f) \
    X(float, lightGenU, 900.0f) \
    /* end */

namespace MFO::Iaus::Kernel {

#define MFO_K_TREQ(T, n, d) requires std::same_as<decltype(c.n), T>;
    template <class TU>
    concept TuningContract = requires(const TU& c) {
        MFO_K_TUNING_SCALARS(MFO_K_TREQ)
        requires std::same_as<decltype(c.worth), WorthTable>;
        requires std::same_as<decltype(c.spellWorth), SpellWorth>;
    };
#undef MFO_K_TREQ

#define MFO_K_TDECL(T, n, d) T n = d;
    struct TuningView {
        MFO_K_TUNING_SCALARS(MFO_K_TDECL)
        WorthTable worth{};
        SpellWorth spellWorth{};
    };
#undef MFO_K_TDECL
    static_assert(TuningContract<TuningView>, "TuningView breaks the Tuning contract");
    static_assert(std::is_trivially_copyable_v<TuningView>, "a kernel view is trivially copyable");

    // ── the gear judge's table (EQ-2, kernel/KGear.h) ──
    // Its own view, not a member of TuningView: the generator reads no gear, and TuningContract is what the host's Tuning must satisfy, which has no
    // `gear` until the slice that loads gear.txt adds `Gear::GearTuning gear{};` to iaus/Core.h and asserts GearTuningContract<Tuning> there.
    // (That line, not this one, changes sizeof(Tuning), which tools/gpu/w0/BoardFile.h writes into a recorded board file: old files are then refused.)
    template <class TU>
    concept GearTuningContract = requires(const TU& c) { requires std::same_as<decltype(c.gear), Gear::GearTuning>; };
    struct GearTuningView { Gear::GearTuning gear{}; };
    static_assert(GearTuningContract<GearTuningView>, "GearTuningView breaks the gear tuning contract");
    static_assert(std::is_trivially_copyable_v<GearTuningView>, "a kernel view is trivially copyable");

    // ── the movement pass's tuning (G5b): its scalars and the shared curve table (kCons curves; a class's own come with its ScoreProfile) ──
    template <class TU>
    [[nodiscard]] MFO_HD inline const Curve* CurvesOf(const TU& t) { if constexpr (requires { t.curve.data(); }) return t.curve.data(); else return t.curve; }
#define MFO_K_TREQ(T, n, d) requires std::same_as<decltype(c.n), T>;
    template <class TU>
    concept MoveTuningContract = requires(const TU& c) {
        MFO_K_MOVE_SCALARS(MFO_K_TREQ)
        { CurvesOf(c) } -> std::same_as<const Curve*>;
    };
#undef MFO_K_TREQ
#define MFO_K_TDECL(T, n, d) T n = d;
    struct MoveTuningView {
        MFO_K_MOVE_SCALARS(MFO_K_TDECL)
        const Curve* curve = nullptr;   // Tuning::curve's rows. Never owns
    };
#undef MFO_K_TDECL
    static_assert(MoveTuningContract<MoveTuningView>, "MoveTuningView breaks the movement tuning contract");
    static_assert(std::is_trivially_copyable_v<MoveTuningView>, "a kernel view is trivially copyable");

    // iaus/Core.h EmergencyLevel's body (Catalogue.cpp before G4c2): 0 at or above emergencyHpHigh, 1 at or below emergencyHpLow.
    template <TuningContract TU>
    [[nodiscard]] MFO_HD inline float EmergencyLevelOf(float worst, const TU& t) {
        const float span = t.emergencyHpHigh - t.emergencyHpLow;
        if (!(span > 0.0f)) return worst <= t.emergencyHpLow ? 1.0f : 0.0f;
        return Kernel::Clamp((t.emergencyHpHigh - worst) / span, 0.0f, 1.0f);
    }

}
