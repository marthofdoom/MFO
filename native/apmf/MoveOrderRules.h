#pragma once
// apmf/MoveOrderRules.h -- the PURE rules of the strict move-order sender (apmf/MoveOrder.cpp, M-1 slice S1). No engine type,
// no Harbinger call, no state: the self-test row strict.attack_predicate tables RefusesAttacks, and the sender and its clients
// read the one tuning table from here. Every Harbinger value below is a copy of APMF_API.h's, static_assert'ed in MoveOrder.cpp.
// Plan: Docs/research/2026-12/m1-move-order-adoption-plan.md section 2.1.
// TO ADD A MODE: its value here, the OrderMode value in APMFBridge.h, and its row in SpecInvalid. TO RETUNE: a kOrderTuning field.

#include <cmath>
#include <cstdint>

namespace MFO::APMFBridge::MoveOrderRules {

    // APMF_API::MoveMode (the modes the sender sends) and APMF_API::MovePhase.
    inline constexpr std::uint32_t kModeFree = 0, kModeStand = 1, kModeGoTo = 2, kModeKite = 3;
    inline constexpr std::uint32_t kModeCount = 4;   // Free..Kite: the modes OrderMode carries
    inline constexpr std::uint32_t kPhaseTravelling = 2, kPhaseReturning = 4;
    inline constexpr std::uint32_t kPhaseCount = 9;  // None..Unreachable
    // APMF_API kMoveMinArriveR / kMoveDefaultArriveR and SetMoveOrder's point bound.
    inline constexpr float kMinArriveR = 8.0f;
    inline constexpr float kDefaultArriveR = 24.0f;
    inline constexpr float kMaxCoord = 4000000.0f;

    // THE TUNING TABLE (one place). visibleWaitMs + visibleWaitLaps: a filed claim that Harbinger's ch.24 record still does not
    // name after BOTH (wall time and that many not-visible Service laps, so a pause or a menu never counts) is an ERROR and is
    // released. Harbinger finds a claim at its first sweep, about 100 ms after filing; a lap is 133 ms x party size.
    // devClaimR: the dev rows' claim R (S2 DevHold). defaultClaimR: a LABELLED PLACEHOLDER for the leashed Free of a pass tactic
    // (marth 2026-12-13 Q1: the sim derives it before any production caller uses it).
    // stuckWaitMs + stuckWaitLaps: a SetMoveOrder closure still not run after BOTH (wall time and that many Service laps while it
    // is in flight) is said ONCE as an ERROR (a lost post: MainThread not live, or the closure threw). A detector only: nothing is
    // retried or cleared (principle 7). A post runs at the player's next Update (one frame, 16-33 ms); a lap is 133 ms x party
    // size, and neither a lap nor that Update runs under a pause, so the laps keep a menu from counting.
    struct OrderTuning {
        std::uint32_t visibleWaitMs   = 1000;
        std::uint32_t visibleWaitLaps = 4;
        std::uint32_t stuckWaitMs     = 5000;
        std::uint32_t stuckWaitLaps   = 8;
        float         devClaimR       = 64.0f;
        float         defaultClaimR   = 450.0f;   // PLACEHOLDER (sim-derived later)
    };
    inline constexpr OrderTuning kOrderTuning{};

    // Harbinger refuses attacks while a strict order (Stand, GoTo, Kite; never Free) is Travelling or Returning. Under Free,
    // Returning means the engine's own return walk and nothing is refused (APMF_API-REFERENCE "kMove_Free", trap T8).
    constexpr bool RefusesAttacks(std::uint32_t a_mode, std::uint32_t a_phase) {
        const bool strict = a_mode == kModeStand || a_mode == kModeGoTo || a_mode == kModeKite;
        return strict && (a_phase == kPhaseTravelling || a_phase == kPhaseReturning);
    }

    inline bool PointOk(float a_x, float a_y, float a_z) {
        return std::isfinite(a_x) && std::isfinite(a_y) && std::isfinite(a_z) && std::fabs(a_x) <= kMaxCoord &&
               std::fabs(a_y) <= kMaxCoord && std::fabs(a_z) <= kMaxCoord;
    }

    // The sender's validation, by the header's own rules (APMF_API.h "ABI v48" block and the reference's kMove_Free paragraph).
    // nullptr = valid, else why not (a string literal). The sender never fixes a spec up.
    inline const char* SpecInvalid(std::uint32_t a_mode, float a_x, float a_y, float a_z, float a_leashR, float a_arriveR,
                                   float a_claimR) {
        if (a_mode >= kModeCount) return "unknown mode";
        if (!std::isfinite(a_claimR) || a_claimR < kDefaultArriveR) return "claimR not finite or under 24 (Harbinger refuses the filing)";
        if (a_mode == kModeFree) {
            if (a_leashR != 0.0f || a_arriveR != 0.0f) return "Free carries leashR 0 and arriveR 0 (the claim's R is its leash)";
            return nullptr;   // Free's point is not read
        }
        if (!PointOk(a_x, a_y, a_z)) return "point not finite or beyond 4,000,000 units";
        if (!std::isfinite(a_leashR) || !std::isfinite(a_arriveR)) return "radii not finite";
        if (a_arriveR < kMinArriveR) return "arriveR under 8 (radii are always explicit, never 0)";
        if (a_leashR < a_arriveR) return "leashR under arriveR";
        return nullptr;
    }
}
