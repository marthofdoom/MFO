#pragma once
// selftest/StrictJudge.h -- the PURE judging rules of the movement self-tests (TestsStrict.cpp, TestsRuns.cpp). No engine type, no
// state: tools/iaus_harness/harness.cpp includes it and tables the rules. TO RETUNE: the callers' tuning tables (kT / kR); the numbers
// come in as arguments here.

#include <cstdint>
#include <string_view>

namespace MFO::SelfTest::Judge {

    // A MELEE leg's attack rate counts only the time a living foe was within his reach of the spot (diag-strict-1221 F1: a foe
    // that fights somebody else is never in reach, and "0 attacks" or "kept the point" then say nothing about the order).
    //   Invalid  = too little time in reach: the leg measured nothing (never PASS or FAIL; redone inside the attempt budget)
    //   Unjudged = in reach long enough, but no rate is asked of this leg (a_needPerMin <= 0)
    enum class Rate { Invalid, Unjudged, Fail, Pass };
    [[nodiscard]] constexpr float PerMinute(int a_attacks, float a_reachSec) {
        return a_reachSec > 1.0f ? 60.0f * static_cast<float>(a_attacks) / a_reachSec : 0.0f;
    }
    [[nodiscard]] constexpr Rate MeleeRate(float a_reachSec, float a_minReachSec, int a_attacksInReach, float a_needPerMin) {
        if (a_reachSec < a_minReachSec) return Rate::Invalid;
        if (a_needPerMin <= 0.0f) return Rate::Unjudged;
        return PerMinute(a_attacksInReach, a_reachSec) < a_needPerMin ? Rate::Fail : Rate::Pass;
    }

    // A melee stand leg's CONTAINMENT already failed on enough held time (the same two rules CloseLeg fails it by: a floor on the inside
    // share, else under the melee share with an excursion walked back late). Such a leg is judged even when the foe was too little in reach:
    // a follower who is carried off the point takes the foe with him, so INVALID would hide that defect. Only the rate stays unjudged then.
    [[nodiscard]] constexpr bool ContainmentFailed(float a_heldSec, float a_minHeldSec, float a_inside, float a_floor, float a_need, int a_late) {
        if (a_heldSec < a_minHeldSec) return false;
        if (a_floor > 0.0f && a_inside < a_floor) return true;
        return a_inside < a_need && a_late > 0;
    }

    // The production end reasons the run tests read (Concealment.cpp Service, apmf/GroundApproach.cpp). A changed text reads RETRY, never PASS.
    inline constexpr std::string_view kEndHiddenOnWay   = "hidden on the way";
    inline constexpr std::string_view kEndHealedPast    = "healed past";
    inline constexpr std::string_view kEndStepArrived   = "arrived";
    inline constexpr std::string_view kEndStepTimeUp    = "the step's time is up";

    // Did a disengage-drive run get where it was going? The Arrived event; or (hide) he was hidden before the point; or (flee) healed past
    // the retreat line after really running. Distance run alone proves nothing: many ends that are not an arrival cover ground too.
    [[nodiscard]] constexpr bool RunArrived(bool a_arrivedEv, std::string_view a_endWhy, bool a_hide, bool a_flee, float a_travel, float a_fleeTravel) {
        if (a_arrivedEv) return true;
        if (a_hide) return a_endWhy.starts_with(kEndHiddenOnWay);
        return a_flee && a_endWhy.starts_with(kEndHealedPast) && a_travel >= a_fleeTravel;
    }
    // The give-ground step (ch.24 point) failed unless the area carried the bound and it ended by arrival or by its own time.
    [[nodiscard]] constexpr bool GroundStepFailed(std::uint32_t a_applied, std::string_view a_why) {
        return a_applied == 0 || (a_why != kEndStepArrived && a_why != kEndStepTimeUp);
    }
    // He gave ground: the step ended on its own AND he is farther from where the foe stood when it began. An outside release proves nothing.
    [[nodiscard]] constexpr bool GroundGave(std::string_view a_endWhy, float a_gain, float a_need) {
        return (a_endWhy == kEndStepArrived || a_endWhy == kEndStepTimeUp) && a_gain >= a_need;
    }

    // An IAUS-fired movement run (run.*). picked = the IAUS chose the move and asked for it at least once; started = the production
    // drive was filed; ended / failure = the production end and its own verdict.
    //   Retry = the situation the test needs never existed, or the run ended for a reason that says nothing about the drive.
    enum class Run { Retry, Fail, Pass };
    struct RunFacts {
        bool picked = false, started = false, ended = false, failure = false, arrived = false;
        bool denyExpected = false, denyFiled = false, denyLive = false, denyReleased = false;
        int  attacksUnderDeny = 0;
        bool onlyPassingRefusals = false;   // run.bash: every refusal was a passing one (busy / not attack-ready), and no other failure
    };
    struct RunVerdict { Run v; const char* why; };
    inline constexpr int kDeniedAttacksFail = 2;   // one may be a swing that began before the claim landed (the strict rows' review B2)
    [[nodiscard]] constexpr RunVerdict JudgeRun(const RunFacts& a) {
        if (!a.started)
            return a.picked ? RunVerdict{ Run::Fail, "the IAUS picked the move and no drive ever started" }
                            : RunVerdict{ Run::Retry, "the IAUS never picked the move (need or point never true)" };
        if (!a.ended && a.onlyPassingRefusals) return { Run::Retry, "every refusal was a passing one (an attack in progress / not attack-ready)" };
        if (!a.ended) return { Run::Fail, "the run never ended" };
        if (a.failure) return { Run::Fail, "the run failed" };
        if (a.denyExpected) {
            if (!a.denyFiled) return { Run::Fail, "the ch.7 deny of the leg was not filed" };
            if (!a.denyLive) return { Run::Fail, "the ch.7 deny was filed and Harbinger never showed it live" };
            if (!a.denyReleased) return { Run::Fail, "the ch.7 deny was not released after the run" };
            if (a.attacksUnderDeny >= kDeniedAttacksFail) return { Run::Fail, "attacks began under the ch.7 deny" };
        }
        if (!a.arrived) return { Run::Retry, "the run ended for another reason before he arrived" };
        return { Run::Pass, "" };
    }
}
