#pragma once
// selftest/StrictJudge.h -- the PURE judging rules of the movement self-tests (TestsStrict.cpp, TestsRuns.cpp). No engine type, no
// state: tools/iaus_harness/harness.cpp includes it and tables the rules. TO RETUNE: the callers' tuning tables (kT / kR); the numbers
// come in as arguments here.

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

    // An IAUS-fired movement run (run.*). offered = the IAUS generated the family at least once (the need was true and, for a run,
    // a point was known); started = the production drive was filed; ended / failure = the production end and its own verdict.
    //   Retry = the situation the test needs never existed, or the run ended for a reason that says nothing about the drive.
    enum class Run { Retry, Fail, Pass };
    struct RunFacts {
        bool offered = false, started = false, ended = false, failure = false, arrived = false;
        bool denyExpected = false, denyFiled = false, denyLive = false, denyReleased = false;
        int  attacksUnderDeny = 0;
    };
    struct RunVerdict { Run v; const char* why; };
    inline constexpr int kDeniedAttacksFail = 2;   // one may be a swing that began before the claim landed (the strict rows' review B2)
    [[nodiscard]] constexpr RunVerdict JudgeRun(const RunFacts& a) {
        if (!a.started)
            return a.offered ? RunVerdict{ Run::Fail, "the IAUS generated the move and no drive ever started" }
                             : RunVerdict{ Run::Retry, "the IAUS never generated the move (need or point never true)" };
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
