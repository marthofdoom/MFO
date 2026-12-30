#pragma once
// selftest/StrictJudge.h -- the PURE judging rules of the movement self-tests (TestsStrict.cpp, TestsStrictOrders.cpp, TestsRuns.cpp). No engine type, no
// state: tools/iaus_harness/harness.cpp includes it and tables the rules. TO RETUNE: the callers' tuning tables (kT / kR); the numbers
// come in as arguments here.

#include "selftest/MeasureStats.h"   // RoughlyThere (pure too)

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string_view>
#include <utility>
#include <vector>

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

    // Too little time in reach VOIDS a leg whose question is the attack rate (the free fight), never a stand leg: there the rate is data, he
    // arrived and stood or he did not (the owner's pass rule, MeasureStats.h RoughlyThere), and the short reach is a note.
    [[nodiscard]] constexpr bool ShortReach(float a_reachSec, float a_minReachSec) { return MeleeRate(a_reachSec, a_minReachSec, 0, 0.0f) == Rate::Invalid; }
    [[nodiscard]] constexpr bool VoidsForReach(bool a_contact, bool a_stand, float a_reachSec, float a_minReachSec) {
        return a_contact && !a_stand && ShortReach(a_reachSec, a_minReachSec);
    }

    // strict.free (field 2026-12-23): the fight after the order against the one before, in LANDED HITS POOLED over the session's runs
    // (the swing count misses combos: it said 7 to 3 where the hits were 13 to 19; one 15 s window alone swings widely, 5 to 2 hits).
    // One pool per follower AND weapon kind (review F3): another's hits never hide one who stopped hitting.
    // Unjudged = fewer than kFreeMinRuns runs (one run alone never passes or fails), or no baseline (under a_minPerMin before).
    inline constexpr int kFreeMinRuns = 2;
    struct FreePool { int runs = 0, before = 0, after = 0; float beforeSec = 0.0f, afterSec = 0.0f; };
    constexpr void AddFreeRun(FreePool& a_p, int a_before, float a_beforeSec, int a_after, float a_afterSec) {
        ++a_p.runs;
        a_p.before += a_before;
        a_p.beforeSec += a_beforeSec;
        a_p.after += a_after;
        a_p.afterSec += a_afterSec;
    }
    [[nodiscard]] constexpr Rate FreeFight(const FreePool& a_p, float a_minPerMin, float a_share) {
        const float before = PerMinute(a_p.before, a_p.beforeSec);
        if (a_p.runs < kFreeMinRuns || before < a_minPerMin) return Rate::Unjudged;
        return PerMinute(a_p.after, a_p.afterSec) >= a_share * before ? Rate::Pass : Rate::Fail;
    }
    using FreePools = std::map<std::pair<std::uint32_t, bool>, FreePool>;   // (follower, bow)
    [[nodiscard]] inline FreePool& PoolOf(FreePools& a_pools, std::uint32_t a_follower, bool a_bow) { return a_pools[{ a_follower, a_bow }]; }
    // The hit counter delivered nothing for this pool, before or after: the loud "not judged" line.
    [[nodiscard]] constexpr bool NoHits(const FreePool& a_p) { return a_p.before == 0 && a_p.after == 0; }
    // A first run that did deliver a baseline: not judged yet, and not an empty run either (once per pool; MeasureStats.h Priming).
    [[nodiscard]] constexpr bool FirstOfPool(const FreePool& a_p) { return a_p.runs == 1 && a_p.before > 0; }

    // The session's tally takes JUDGED legs only (review F5): a measured-but-unjudged leg is neither a pass nor a fail.
    [[nodiscard]] constexpr bool CountsLeg(bool a_invalid, bool a_askFree, bool a_ownPoint, bool a_judged, bool a_failed) {
        return !a_invalid && !a_askFree && a_ownPoint && (a_judged || a_failed);
    }
    // A strict row's run from its legs. a_unjudged: the row's own question (strict.free's fight after the order) got no verdict: never a PASS.
    enum class RowEnd { Fail, Retry, Info, Pass };
    [[nodiscard]] constexpr RowEnd EndOfRow(int a_failed, int a_passed, int a_unrun, int a_skipped, bool a_unjudged) {
        if (a_failed) return RowEnd::Fail;
        if (a_passed == 0) return RowEnd::Retry;
        return a_unrun > 0 || a_skipped || a_unjudged ? RowEnd::Info : RowEnd::Pass;
    }

    // THE ATTEMPT of an ordered leg (review F2): he moved, AND the order was seen carrying him (a Travelling tick) or he arrived under it.
    // 10 u of drift in a fight is not an order that started.
    [[nodiscard]] constexpr bool Attempted(bool a_moved, bool a_travelled, bool a_arrived) { return a_moved && (a_travelled || a_arrived); }
    // The order's own faults: the near rule never forgives these.
    [[nodiscard]] constexpr bool OrderFault(bool a_dropped, std::string_view a_endWhy, bool a_replaced) {
        return a_dropped || a_replaced || a_endWhy.starts_with("Harbinger ended") || a_endWhy.starts_with("the order never");
    }

    // strict.release: he moves or attacks within this long of the release (field 2026-12-23: 19 of 20 took 0.25 to 1.08 s, one 1.60 s with
    // the foe far off). a_first < 0 = he never did.
    inline constexpr float kReleaseInSec = 2.5f;
    [[nodiscard]] constexpr bool ReleasedInTime(float a_first, float a_limit) { return a_first >= 0.0f && a_first <= a_limit; }

    // strict.goto: every GoTo leg passed, so a radii check that cannot be judged (an ordinary fight: knocked down, or his own attack
    // carried him past the leash) does not throw the run away: it closes on the legs, the parts after them "not judged".
    [[nodiscard]] constexpr bool LegsStandAlone(int a_passed, int a_failed, int a_legs) { return a_failed == 0 && a_passed == a_legs; }
    [[nodiscard]] constexpr bool PartsShort(int a_passed, int a_waived, int a_parts) { return a_passed + a_waived != a_parts; }

    // The GENERAL-USE holding mark (marth 2026-12-22: "close enough for general use"; holding one spot firmly in melee is the guarding knight
    // line's strength): drift of up to a_maxAllowed from the point is fine. No inside share and no walk-back clock.
    [[nodiscard]] constexpr bool HeldLoosely(float a_max, float a_maxAllowed) { return a_max <= a_maxAllowed; }

    // The production end reasons the run tests read (Concealment.cpp Service, apmf/GroundApproach.cpp). A changed text reads RETRY, never PASS.
    inline constexpr std::string_view kEndHiddenOnWay   = "hidden on the way";
    inline constexpr std::string_view kEndHealedPast    = "healed past";
    inline constexpr std::string_view kEndStepArrived   = "arrived";
    inline constexpr std::string_view kEndStepTimeUp    = "the step's time is up";
    inline constexpr std::string_view kEndPointTimeUp   = "he did not reach the point in";   // Concealment.cpp; the seconds follow
    inline constexpr std::string_view kEndStepTimeOut   = "he did not reach the step's point in";   // Concealment.cpp; the seconds follow
    // A drive that only ran out of time short of its point: the one production failure the owner's near rule forgives.
    [[nodiscard]] constexpr bool OutOfTime(std::string_view w) { return w.starts_with(kEndPointTimeUp) || w.starts_with(kEndStepTimeOut); }

    // The near rule forgives OutOfTime only for a drive that really carried him (MFO-B1159): melee drift of 12 u is not a back-off.
    inline constexpr float kCarriedU = 100.0f, kCarriedShare = 0.25f;
    [[nodiscard]] constexpr bool Carried(float a_startD, float a_bestD) {
        return a_startD - a_bestD >= (std::min)(kCarriedU, kCarriedShare * a_startD);
    }
    // A Stand leg he arrived on and left for good (MFO-B1160): its LAST held sample is over kNearU. No failure when the leg ended in the
    // middle of an own attack lunge (in an attack, and beyond kNearU no longer than kLungeSec) or while he was on his way back (closing on
    // the point at kBackSpeed or more, and beyond kNearU no longer than kBackSec: closing is one tick's speed, so a man circling far off
    // would pass on an inward step): the owner, "anything remotely close counts". a_lastHeldD < 0 = never held: the nearest decides.
    inline constexpr float kLungeSec = 4.0f, kBackSpeed = 50.0f, kBackSec = 10.0f;   // seconds; units a second; seconds
    [[nodiscard]] constexpr bool LeftForGood(float a_lastHeldD, bool a_attacking = false, float a_farSec = 0.0f, float a_closing = 0.0f) {
        if (!(a_lastHeldD > Calc::kNearU)) return false;
        if (a_attacking && a_farSec <= kLungeSec) return false;
        return a_closing < kBackSpeed || a_farSec > kBackSec;
    }

    // magicka.direct (MFO-B1174): did the ENGINE take magicka for the cast? a_drop = what left his pool, a_mfo = what MFO's own road was
    // due to take (0 = its hand deduction was off), a_price = the spell's price (one cast, or one second). Over a quarter of the price (2
    // points at least) beyond MFO's charge = yes.
    inline constexpr float kPaidU = 2.0f, kPaidShare = 0.25f;
    [[nodiscard]] constexpr bool EnginePays(float a_drop, float a_mfo, float a_price) {
        return a_drop - a_mfo > (std::max)(kPaidU, kPaidShare * a_price);
    }

    // magicka.direct (MFO-B1192): was the TOTAL the price? a_drop = what left his pool (cost parity's animated top-up taken off),
    // a_sec = the seconds MFO's deduct sites billed (0 = nothing was cast), a_price / a_engine = P and E (one cast, or one second),
    // a_end = the pool at the end (0 = the drop is only a floor). A concentration with MFO's deduction on owes P x seconds in total
    // (engine + MFO), with it off the engine alone takes E x seconds; a fire and forget takes P, with it off nothing.
    enum class Paid { Retry, Fail, Pass };
    inline constexpr float kPaidBand = 0.08f, kPaidExactU = 2.0f;   // concentration: share of the expected drop; fire and forget: points
    [[nodiscard]] constexpr Paid JudgePaid(bool a_conc, bool a_deduct, float a_drop, float a_sec, float a_price, float a_engine, float a_end) {
        if (!(a_sec > 0.0f) || !(a_end > 0.0f)) return Paid::Retry;
        if (!a_conc && !a_deduct) return a_drop < kPaidExactU ? Paid::Pass : Paid::Fail;
        const float want = a_conc ? (a_deduct ? a_price : a_engine) * a_sec : a_price;
        const float off  = a_drop > want ? a_drop - want : want - a_drop;
        return off <= (a_conc ? kPaidBand * want : kPaidExactU) ? Paid::Pass : Paid::Fail;
    }

    // magicka.direct: a heal stream asked for on a full recipient is refused and costs nothing.
    inline constexpr float kNoCastU = 0.5f;
    [[nodiscard]] constexpr Paid JudgeNoCast(bool a_declined, float a_drop) {
        return a_declined && a_drop < kNoCastU ? Paid::Pass : Paid::Fail;
    }

    // The fight or the place ended, not the drive: such an end is never held against it.
    [[nodiscard]] constexpr bool EndSaysNothing(std::string_view w) {
        return w == "combat ended" || w == "he left the point's cell space" || w == "actor gone";
    }

    // Did a disengage-drive run get where it was going? The Arrived event; or (hide) he was hidden before the point; or (flee) healed past
    // the retreat line after really running. Distance run alone proves nothing: many ends that are not an arrival cover ground too.
    [[nodiscard]] constexpr bool RunArrived(bool a_arrivedEv, std::string_view a_endWhy, bool a_hide, bool a_flee, float a_travel, float a_fleeTravel) {
        if (a_arrivedEv) return true;
        if (a_hide) return a_endWhy.starts_with(kEndHiddenOnWay);
        return a_flee && a_endWhy.starts_with(kEndHealedPast) && a_travel >= a_fleeTravel;
    }
    // Back-off / flee only (loose): "farther away", not one spot. Out of time short of the point, but a_gain >= a_need farther from the foe.
    [[nodiscard]] constexpr bool ArrivedLoosely(bool a_loose, std::string_view a_endWhy, float a_gain, float a_need) {
        return a_loose && a_endWhy.starts_with(kEndPointTimeUp) && a_gain >= a_need;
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
        bool onlyPassingRefusals = false;   // run.bash: no bash and too few real refusals to judge the road (BashUnjudged)
        // The owner's near rule (MeasureStats.h RoughlyThere) for a run with a point: near = he set off and came roughly to it,
        // outOfTime = the failure is only that the drive ran out of time short of it (OutOfTime).
        bool near = false, outOfTime = false;
    };
    // A bash not asked, for a reason that passes by itself (cast/Fire.cpp's two texts).
    [[nodiscard]] constexpr bool BashAskPasses(std::string_view a_why) {
        return a_why.find("attack is in progress") != std::string_view::npos || a_why.find("waiting after a refusal") != std::string_view::npos;
    }
    // run.bash without an outcome says nothing: under a_limit real refusals, and a passing one, a real one or under a_limit asks. a_limit asks
    // with no answer at all stay a failure.
    [[nodiscard]] constexpr bool BashUnjudged(int a_passing, int a_fails, int a_asks, int a_limit) {
        return a_fails < a_limit && (a_passing + a_fails > 0 || a_asks < a_limit);
    }
    struct RunVerdict { Run v; const char* why; };

    // The searches behind a hide that never started. a_noPoint: searches that had points to test and found none; a_broken: searches that
    // read nothing or were dropped. NoCover = the place has none (trying again from the same spot says nothing new). Broken = the search itself.
    enum class Search { On, NoCover, Broken };
    [[nodiscard]] constexpr Search JudgeSearches(int a_picks, int a_noPoint, int a_broken, int a_min) {
        if (a_broken >= a_min && a_broken == a_picks) return Search::Broken;
        return a_noPoint >= a_min && a_noPoint + a_broken == a_picks ? Search::NoCover : Search::On;
    }
    inline constexpr int kDeniedAttacksFail = 2;   // one may be a swing that began before the claim landed (the strict rows' review B2)
    [[nodiscard]] constexpr RunVerdict JudgeRun(const RunFacts& a) {
        if (!a.started)
            return a.picked ? RunVerdict{ Run::Fail, "the IAUS picked the move and no drive ever started" }
                            : RunVerdict{ Run::Retry, "the IAUS never picked the move (need or point never true)" };
        if (!a.ended && a.onlyPassingRefusals) return { Run::Retry, "no bash started, and too few real refusals to judge the road" };
        if (!a.ended) return { Run::Fail, "the run never ended" };
        if (a.failure && !(a.near && a.outOfTime)) return { Run::Fail, "the run failed" };
        if (a.denyExpected) {
            if (!a.denyFiled) return { Run::Fail, "the ch.7 deny of the leg was not filed" };
            if (!a.denyLive) return { Run::Fail, "the ch.7 deny was filed and Harbinger never showed it live" };
            if (!a.denyReleased) return { Run::Fail, "the ch.7 deny was not released after the run" };
            if (a.attacksUnderDeny >= kDeniedAttacksFail) return { Run::Fail, "attacks began under the ch.7 deny" };
        }
        if (!a.arrived && !a.near) return { Run::Retry, "the run ended for another reason before he arrived" };
        return { Run::Pass, "" };
    }

    // ── the order rows (TestsStrictOrders.cpp; strict.goto / kite / blocked, Harbinger's row specs). One leg's verdict: ──
    //   Invalid = the leg measured nothing (could not be set up, or the thing under test never happened): never a PASS or a FAIL.
    enum class Leg { Pass, Fail, Invalid };

    // GoTo arrival limit: a_slack x (straight distance x a_path) / judged speed + a_plus.
    [[nodiscard]] constexpr float ArrivalLimit(float a_dist, float a_speed, float a_slack, float a_path, float a_plus) {
        return a_speed > 0.0f ? a_slack * (a_dist * a_path) / a_speed + a_plus : 0.0f;
    }
    // An arrived GoTo leg: the travel must have happened (a_walked of a_startDist), the stop error inside a_maxStop, the time inside the limit.
    [[nodiscard]] constexpr Leg GoToArrived(float a_sec, float a_limit, float a_stopErr, float a_maxStop, float a_walked, float a_startDist) {
        if (a_walked < 0.5f * a_startDist) return Leg::Invalid;
        return a_sec <= a_limit && a_stopErr <= a_maxStop ? Leg::Pass : Leg::Fail;
    }
    // THE OWNER'S PASS RULE over a movement leg's older marks: they are data, near decides. A leg that measured nothing stays that.
    [[nodiscard]] constexpr Leg Ruled(Leg a_marks, bool a_setOff, float a_startD, float a_bestD) {
        if (a_marks == Leg::Invalid) return a_marks;
        return Calc::RoughlyThere(a_setOff, a_startD, a_bestD) ? Leg::Pass : Leg::Fail;
    }
    // Kite: arrived inside a_maxSec, travelled long enough to say anything, the face on the foe, one shot per whole a_perShot s of travel.
    [[nodiscard]] constexpr Leg KiteArrived(float a_sec, float a_maxSec, float a_travelSec, float a_minTravelSec, int a_facingTicks, int a_travelTicks,
                                           float a_minFacing, int a_shots, float a_perShot) {
        if (a_sec > a_maxSec) return Leg::Fail;
        if (a_travelTicks <= 0 || a_travelSec < a_minTravelSec) return Leg::Invalid;
        if (static_cast<float>(a_facingTicks) < a_minFacing * static_cast<float>(a_travelTicks)) return Leg::Fail;
        return a_shots >= static_cast<int>(a_travelSec / a_perShot) ? Leg::Pass : Leg::Fail;   // only whole windows owe a shot
    }
    // The row's shot rate over the summed travel of its judged legs: true = too few (a leg's part window is not forgiven three times).
    [[nodiscard]] constexpr bool KiteRowShort(int a_shots, float a_travelSec, float a_perShot) {
        return a_shots < static_cast<int>(a_travelSec / a_perShot);
    }
    // Not one whole window over the whole row and no shot seen: "he shoots while he travels" was never tested. RETRY, never PASS.
    [[nodiscard]] constexpr bool KiteRowUntested(int a_shots, float a_travelSec, float a_perShot) { return a_shots == 0 && a_travelSec < a_perShot; }
    // An accepted order's gen is published before his combat thread's next pick: Pending (1) says nothing for up to a_waitSec.
    [[nodiscard]] constexpr bool PendingWaits(std::uint32_t a_phase, float a_pendSec, float a_waitSec) { return a_phase == 1 && a_pendSec <= a_waitSec; }
    // strict.reorder: one round. A round counts only when the release really hit an OPEN walk (OldWalkFailed); an order that is not
    // carried in time is a FAIL either way.
    enum class Reorder { Fail, NotCounted, Pass };
    [[nodiscard]] constexpr Reorder ReorderRound(bool a_carried, float a_sec, float a_within, bool a_walkWasOpen) {
        if (!a_carried || a_sec > a_within) return Reorder::Fail;
        return a_walkWasOpen ? Reorder::Pass : Reorder::NotCounted;
    }
    // The claim's first answer ran out of time. Waiting = Harbinger never began to carry it (RETRY); NoAnswer = FAIL.
    enum class Unanswered { Waiting, NoAnswer, NeverStood };
    [[nodiscard]] constexpr Unanswered LiveTimeout(bool a_waiting, std::uint32_t a_phase) {
        if (a_waiting) return Unanswered::Waiting;
        return a_phase <= 1 ? Unanswered::NoAnswer : Unanswered::NeverStood;
    }
    // What an order run does this tick. EngineDropped comes first: it is ALWAYS a FAIL (marth 2026-12-14), whatever else is true.
    enum class Gate { Tick, Dropped, Intruder, Gone };
    [[nodiscard]] constexpr Gate OrderGate(bool a_dropped, bool a_intruder, bool a_gone) {
        return a_dropped ? Gate::Dropped : a_intruder ? Gate::Intruder : a_gone ? Gate::Gone : Gate::Tick;
    }
    // strict.blocked's watch. a_clock = seconds his body was free, a_wall = all seconds. TooBusy = the wall limit ran out first.
    // The wall limit leaves room for a fighter's attacks on top of the 15 s: a real "never Unreachable" must reach the verdict.
    inline constexpr float kBlockedWatchSec = 45.0f;
    enum class Watch { On, TooBusy, Over };
    [[nodiscard]] constexpr Watch BlockedWatch(bool a_unreachable, float a_clock, float a_unreachBy, float a_wall, float a_wallEnd) {
        if (a_unreachable || a_clock > a_unreachBy) return Watch::Over;
        return a_wall > a_wallEnd ? Watch::TooBusy : Watch::On;
    }
    // Blocked: the first Blocked a_blockedAt s and the Unreachable a_unreachAt s after the first non-Pending phase (< 0 = never).
    [[nodiscard]] constexpr Leg Blocked(bool a_dropped, float a_blockedAt, float a_maxBlockedAt, float a_unreachAt, float a_maxUnreachAt,
                                        std::uint32_t a_blocks, std::uint32_t a_minBlocks) {
        if (a_dropped) return Leg::Fail;
        const bool ok = a_blockedAt >= 0.0f && a_blockedAt <= a_maxBlockedAt && a_unreachAt >= 0.0f && a_unreachAt <= a_maxUnreachAt && a_blocks >= a_minBlocks;
        return ok ? Leg::Pass : Leg::Fail;
    }
    // Free (leashed): the phases it may show (Standing 3, Returning 4, Yielded 6, NotCarried 7); never Travelling 2 or Blocked 5.
    [[nodiscard]] constexpr bool FreePhaseOk(std::uint32_t a_phase) { return a_phase == 3 || a_phase == 4 || a_phase == 6 || a_phase == 7; }

    // The angle between his heading (Skyrim: 0 = +y, clockwise) and the direction (a_dx, a_dy), degrees 0..180.
    [[nodiscard]] inline float AngleOff(float a_heading, float a_dx, float a_dy) {
        constexpr float kPi = 3.14159265f;
        float d = std::fmod(std::atan2(a_dx, a_dy) - a_heading, 2.0f * kPi);
        if (d > kPi) d -= 2.0f * kPi;
        if (d < -kPi) d += 2.0f * kPi;
        return std::fabs(d) * 180.0f / kPi;
    }

    // shotStop (the simulator's residue: seconds of travel one shot costs). Samples of the travel ticks (end time, length, distance) and the
    // shot times: the reference speed is that of the samples farther than a_half from every shot, a shot's loss the time in its window
    // minus what that speed needs for the distance made. Mean over the shots; < 0 = nothing to say.
    struct Travel { float t = 0.0f, dt = 0.0f, dist = 0.0f; };
    // a_each (optional): each shot's own loss, for the spread.
    [[nodiscard]] inline float ShotStop(const std::vector<Travel>& a_s, const std::vector<float>& a_shots, float a_half,
                                        std::vector<float>* a_each = nullptr) {
        const auto near = [&](float t, float shot) { return std::fabs(t - shot) <= a_half; };
        float refT = 0.0f, refD = 0.0f;
        for (const auto& s : a_s) {
            bool shot = false;
            for (const float at : a_shots) shot = shot || near(s.t, at);
            if (!shot) { refT += s.dt; refD += s.dist; }
        }
        if (refT <= 0.0f || refD <= 0.0f) return -1.0f;
        const float ref = refD / refT;
        float sum = 0.0f;
        int   n   = 0;
        for (const float at : a_shots) {
            float t = 0.0f, d = 0.0f;
            for (const auto& s : a_s)
                if (near(s.t, at)) { t += s.dt; d += s.dist; }
            if (t <= 0.0f) continue;
            const float lost = t - d / ref;
            sum += lost > 0.0f ? lost : 0.0f;
            if (a_each) a_each->push_back(lost > 0.0f ? lost : 0.0f);
            ++n;
        }
        return n ? sum / static_cast<float>(n) : -1.0f;
    }

    // Everything written since a_mark can be read: the file still reaches the mark and no more than a_cap was added. Else NOT JUDGED.
    [[nodiscard]] constexpr bool LogWhole(std::uint64_t a_size, std::uint64_t a_mark, std::uint64_t a_cap) {
        return a_size >= a_mark && a_size - a_mark <= a_cap;
    }

    // A log clause: one line of a_text holds every one of a_parts. a_count = how many lines do.
    [[nodiscard]] inline int LogLines(std::string_view a_text, std::initializer_list<std::string_view> a_parts) {
        int n = 0;
        for (std::size_t from = 0; from < a_text.size();) {
            auto end = a_text.find('\n', from);
            if (end == std::string_view::npos) end = a_text.size();
            const auto line = a_text.substr(from, end - from);
            bool all = true;
            for (const auto p : a_parts) all = all && line.find(p) != std::string_view::npos;
            if (all) ++n;
            from = end + 1;
        }
        return n;
    }

    // strict.reorder: APMF.log since the release. The walk to the released point failed AFTER its claim was over: Harbinger caught it
    // ("LEAF TAIL"), or found his area switched off when the next claim began ("AREA FOUND OFF"). He was on that walk at the release,
    // with the area on, so either line proves the walk was open then. nullptr = neither. a_him: 8 hex digits, upper case.
    [[nodiscard]] inline const char* OldWalkFailed(std::string_view a_log, std::string_view a_him) {
        const std::string who = "[ch.24] 0x" + std::string(a_him) + " ";
        if (LogLines(a_log, { who, "LEAF TAIL:" }) > 0) return "LEAF TAIL";
        return LogLines(a_log, { who, "AREA FOUND OFF" }) > 0 ? "AREA FOUND OFF" : nullptr;
    }
}
