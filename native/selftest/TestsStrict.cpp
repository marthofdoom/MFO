// STRICT MOVEMENT ORDER TESTS, THE FIVE STAND ROWS (DEV BUILDS ONLY; hm1-seat-brief.md 13.2, tight-movement-plan.md 10; Harbinger ch.24
// kApproach_Strict, ABI v48, piece P-A: the implicit Stand order). M-1 slice S2: PORTED from origin/feat/anim-test's TestsStrict.cpp (ran on the
// Deck 11-25), ids and legs unchanged (pass numbers retuned since), moved onto the current runner (exclusive mode via the act.attack temp row, the intruder watch,
// RetryCant, the teardown hook) and onto the one strict sender (apmf/DevHold.cpp -> MoveOrderSend). The shared kit is selftest/StrictKit.cpp.
// Tests strict.stand_bow / stand_melee / keep / release / free.
// QUESTION: told to stand on a point, does he stand there (R 64 and R 32), fight from there as often as he fights free, and go back to his own
// fight when the order ends? A test is a list of LEGS (Tests()). One line per leg: [strict] RESULT <test> leg n/m ... PASS|FAIL|MEASURED|SKIP.
//   Free    = no order. The baseline of his attack rate (and, at a test's end, the proof that he fights free again).
//   Stand   = one strict claim (apmf/DevHold.cpp), measured from his arrival, knocked / staggered / down time excluded. Then released.
//   Release = a Stand leg, then the order is released with the foe some way off: how long until he moves or attacks.
// MELEE legs (diag-strict-1221 F1; selftest/StrictJudge.h): the attack rate counts only the time a living foe was within his reach (fMeleeReach) of the
// spot (a free leg: of him). Too little of it in a FREE leg = INVALID: the leg measured nothing, is redone inside the leg's redo budget, and is never PASS or FAIL
// (a drop, a Harbinger end or a missed arrival still FAILs). A STAND leg is not voided by it: a note, and only the rate stays unjudged. A melee stand leg gets contact: the point is planned within reach of the foe, and the
// foe is started on him again (the runner's StartFoeCombat) while it targets somebody else. Nothing keeps the other followers off that foe.
// A Release leg is not held to it: its foe must be far off at the release, and no rate is judged there.
// "[residue] name=value n= build= apmf=" lines carry the numbers the simulator's residue table needs (StrictKit::Residue).
// NOT SERVED (Harbinger absent, under ABI 48, kMoveCaps_Strict off: MoveOrderUnservedWhy): INFO "SKIP: ..." with the reason, nothing is set up.
// Nothing is ever filed as a plain area instead. A refused filing of a served claim is a FAIL of that leg.
// A lunge may carry a melee follower off the point (ruling): a melee leg passes by the inside share OR by every excursion being walked back in time.
// ANY FOLLOWER, ANY PLACE: role = what he holds (stand_bow / stand_melee give theirs), the test lends weapon, arrows, temp class, the temp rows
// (the run is EXCLUSIVE: his IAUS and own rows are off, the attack row fights) and spawns the foe (the runner's 700 ahead, finite health lend).
// The point is searched on the navmesh, then around him, and his own spot is always a legal last answer.
// strict.free's middle leg asks Harbinger's Free through the sender (a MEASUREMENT: judge = false, the answer is printed). That is the LEASHED Free
// (the claim stays); the leg's verdict does not depend on it, and the legs around it prove he fights free with no claim (marth Q1: the pass's plain Free is a release).
// Its two free legs are compared in LANDED HITS pooled over every judged run of the session, never one run's swing count (StrictJudge.h FreeFight).
// NOT MEASURED HERE (Harbinger's own log says it): path restarts, the leaf histogram, the area geometry after the release.
// To add a leg or a test: a row in Tests() (append, bump kCount). To change a pass number: kT.
// THREADS: run state WORKER-ONLY (StrictTick = every pump tick, the step = every 0.5 s of run time). The planner and the health loan are
// MainThread::Posts (StrictKit.cpp). Requests only through APMFBridge. Claims end at leg end and in the run's teardown (every way a run ends, a load too).
#include "selftest/SelfTest_internal.h"
#include "selftest/StrictJudge.h"
#include "selftest/MeasureStats.h"
#include "selftest/Measure.h"    // LandedHits: strict.free's rate
#include "selftest/Repeat.h"
#include "Config.h"      // g_meleeReach: MFO's one melee reach
#include "MainThread.h"
#include "apmf/APMFBridge.h"
#include "classes/Classes.h"
#include "Followers.h"
#include "Sightline.h"   // the bow lane: his own ray to the foe, a teammate in the line
#include "apmf/MoveOrderRules.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>

namespace MFO::SelfTest {

    using namespace StrictKit;
    namespace MO = APMFBridge::MoveOrderRules;

    namespace {
        struct Tuning {
            float insideBow = 0.97f, insideMelee = 0.95f;   // share of held time inside R
            float maxBow = 15.0f;                            // farthest he may stand past R, bow
            float rateBow = 0.7f, rateMelee = 0.8f;          // of his free-fight rate
            float walkBackSpeed = 60.0f, walkBackPlus = 1.0f;   // an excursion of D units must be over in D / speed + plus seconds
            float arriveSpeed = 60.0f, arrivePlus = 3.0f;    // arrival within path / backpedal speed + plus
            float relMoveV = 25.0f;                          // a speed that counts as "he moves again"
            float relIn = Judge::kReleaseInSec;              // seconds (StrictJudge.h, with its reason)
            float relWatch = 4.0f;
            float relFoe = 250.0f, relFoeWait = 8.0f;        // the release waits this long for the foe to be at least this far
            float freeShare = 0.5f;                          // drift and attacks after the order, of those before it
            float minRate = 3.0f;                            // a baseline under this many per minute cannot judge a rate
            float fightWait = 20.0f, planWait = 8.0f, roleWait = 25.0f, roleLost = 2.0f;
            float neverLive = 5.0f;                          // filed, in combat, and no phase after this long
            float healEvery = 2.0f;
            float reachMin = 8.0f;        // a melee leg with less time than this with a living foe in reach: rate unjudged (a free leg: INVALID)
            float aggroEvery = 3.0f;      // a contact leg's foe targets somebody else this long: the runner's fight start again
            float stepMoved = 10.0f;      // a position this far from where he stood is his first real step
            // 11-25 BOW LANE (diag-strict-1125 A2): a bow point needs a line to the foe (his own ray, no teammate within the fire-line pad). Blocked this
            // long = re-point (at most maxRepoints times, the existing Repoint road); a leg whose lane share ends under laneMin is INVALID, not a verdict.
            float laneRepointSec = 3.0f, laneMin = 0.8f;
            int   maxRepoints = 2;
            // The general-use mark (StrictJudge.h HeldLoosely: within looseMax of the point) on a `loose` leg, for anybody but a Knight / Great Knight (they keep insideMelee, the
            // leg's minInside and rateMelee).
            float looseMax = 500.0f, looseRate = 0.6f;
            float swingMost = 12.0f;      // a release leg's clocks wait for the swing that was running, at most this long
            int   baseShots = 3;          // a free bow fight with fewer shots is no baseline rate
        };
        constexpr Tuning kT{};

        enum class Kind : std::uint8_t { Free, Stand, Release };
        struct Leg { const char* what; Kind kind; float radius; float sec; bool askFree = false; bool judge = true; float minInside = 0.0f; bool info = false; bool loose = false; };   // minInside > 0: a floor on the inside share, lunges or not   // Stand: sec = held time after arrival
        struct Test { const char* id; const char* needs; Who who; RE::FormID foe; std::vector<Leg> legs; };   // the foe stands the runner's kSpawnAhead (700) ahead

        const std::vector<Test>& Tests() {
            static const std::vector<Test> k = {
                { "strict.stand_bow", "(any follower, any place) a bow is lent; stands on a point with a melee foe in contact, R 64 and R 32", Who::Bow, kMelee,
                  { { "free fight", Kind::Free, 0, 15 }, { "stand", Kind::Stand, 64, 20 }, { "stand", Kind::Stand, 32, 20 } } },
                { "strict.stand_melee", "(any follower, any place) a one-hander is lent; stands on a point with a melee foe in contact, R 64 and R 32", Who::Melee, kMelee,
                  { { "free fight", Kind::Free, 0, 15 }, { "stand", Kind::Stand, 64, 20, false, true, 0.0f, false, true },
                    { "stand", Kind::Stand, 32, 20, false, true, 0.0f, true, true } } },   // R 32 in melee is a measurement
                { "strict.keep", "(any follower, any place) one Stand order left alone for 30 s: he comes near the point (how far he strays is data)", Who::AsHeld, kMelee,
                  { { "kept", Kind::Stand, 64, 30, false, true, 0.90f, false, true } } },
                { "strict.release", "(any follower, any place) a Stand order released with the foe at a distance: he fights again within 2.5 s", Who::Melee, kArcher,
                  { { "released", Kind::Release, 64, 6, false, true, 0.0f, false, true }, { "released", Kind::Release, 64, 6, false, true, 0.0f, false, true } } },
                { "strict.free", "(any follower, any place) the same free fight before and after a Stand order", Who::AsHeld, kMelee,
                  { { "free before", Kind::Free, 0, 15 }, { "stand between", Kind::Stand, 64, 6, true, false }, { "free after", Kind::Free, 0, 15 } } },
            };
            return k;
        }

        // ── the runs (WORKER ONLY) ───────────────────────────────────────────────────────────────
        enum class Phase : std::uint8_t { Start, Planning, Filing, Active };
        struct Stats {
            float t = 0, heldT = 0, insideT = 0, excludedT = 0, arriveAt = -1, startD = 0, drift = 0, moveT = 0;
            float maxD = 0, worstBack = 0, worstOver = 0, roleLostT = 0, leashT = 0, notCarriedT = 0, phaseT[9]{};
            std::vector<float> dist;               // per sample after the arrival
            std::vector<float> standSpeeds, backSpeeds, backSecs;   // the [residue] spreads: a tick standing, a walk back
            int   excursions = 0, inAttack = 0, late = 0, attacks = 0, shots = 0, attacks0 = 0, shots0 = 0;   // the 0s: at the arrival (copies of atk's counters)
            AttackSampler atk;                     // StrictKit: one sample per pump tick
            std::uint32_t landed0 = 0;             // Measure::LandedHits at the leg's first tick
            int           landed = 0;              // hits he landed in this leg (strict.free's rate)
            // 11-25: attacks counts None -> attack EDGES, so a chain of 8 swings counted 1. swings = entries into a swing or bash state (chained ones too).
            int   swings = 0, swings0 = 0, chain = 0, chainMax = 0, travelStarts = 0, travelSwings = 0;
            float laneT = 0, laneBlockedT = 0, laneUnknownT = 0, laneRun = 0, laneAskT = 0, repointAt = 0;
            bool  repointing = false;
            int   repointsN = 0;
            bool  out = false, outInAttack = false, have = false, everLive = false, dropped = false;
            float outT = 0, outMax = 0;
            RE::NiPoint3 prev{};
            std::uint32_t lastPhase = 99, gen = 0, displaced = 0, passed = 0, genChanges = 0;
            float stopError = 0;
            float maxStopError = 0;
            float bestD = 1.0e9f, fromStart = 0, tailT = 0;   // the owner's pass rule; a stagger's / recoil's tail
            int   hitTicks = 0;
            float lastD = -1.0f;                   // the last held sample (after the arrival); -1 = never held
            float farSec = 0.0f, closing = 0.0f;   // at that sample: time on end beyond kNearU, speed toward the point
            bool  lastAttacking = false;
            // The foe: distance to the spot (a free leg: to him), the time in reach and the swings begun then, whom it targets.
            std::vector<float> foeDist;
            std::map<RE::FormID, float> foeOn;
            float reachT = 0, aggroT = 0;
            int   reachHits = 0, swingsSeen = 0, aggroN = 0;
            // Residue: the first real step, the stop distance, drift while standing, walks back to the point.
            RE::NiPoint3 startPos{};
            float firstStep = -1, arriveErr = -1, standT = 0, standMove = 0, outMaxAt = 0, backDist = 0, backSec = 0;
            int   backN = 0;
            std::string standGait, backGait;
            std::string timeline;
            const char* state = "none";
            // Release
            bool  released = false;
            float relT = 0, relMoved = -1, relAtk = -1, relFoeD = -1, relWait = 0;
            std::uint32_t relPhase = 0;
            // A release leg's clocks start when the swing that was running ends (a running combo is not cut, by design).
            bool  swingAtOrder = true, swingAtRelease = false;
            float relHeld = 0;
            std::int32_t  setFree = -1;   // SetMoveOrder(Free)'s answer (OrderView::lastResult), -1 = none yet
            bool          askedFree = false;
        };
        struct SRun {
            int   test = -1, leg = 0, redo = 0, passed = 0, failed = 0, measured = 0, skipped = 0;
            bool  bow = false;
            bool  knight = false;   // his OWN class is Knight / Great Knight: the firm marks, and no temp class over it
            Phase phase = Phase::Start;
            float phaseT = 0, waitT = 0, healT = 0, pathLen = 0;
            std::uint32_t ticket = 0, repointTicket = 0, token = 0;   // token: the runner's run token (the intruder watch)
            int           repoints = 0;
            RE::FormID    foe = 0;
            RE::NiPoint3  pt{};
            bool          ownSpot = false;   // the planner found no other point: the arrival proves nothing
            bool          ending = false;
            bool          combatEnd = false;   // the order ended with the combat (Harbinger's CombatEnded, or MFO's own "combat ended" clear): the leg measured nothing
            std::string   endWhy, summary, hands;
            Stats st;
            float baseAtk = -1, baseDrift = -1;   // the first Free leg, per minute / units per second
            int   baseHits = 0;                   // the same leg's landed hits and the seconds they are counted over (strict.free)
            float baseSec = 0.0f;
            bool  unjudged = false;               // the fight after the order got no verdict: the run is never a PASS
        };
        std::unordered_map<RE::FormID, SRun> g_sruns;
        Judge::FreePools g_freePools;   // WORKER, this load: strict.free's landed hits, per follower and weapon, over its judged runs

        // A leg that needs the foe on him: a judged melee Free or Stand leg (never Release, never a bow).
        bool Contact(const SRun& r, const Leg& l) { return !r.bow && l.kind != Kind::Release && l.judge; }
        float Reach() { return Config::g_meleeReach.load(std::memory_order_relaxed); }

        std::string FoeLine(const Stats& s, const char* a_from, RE::FormID a_follower) {
            float total = 0.0f;
            for (const auto& [id, t] : s.foeOn) total += t;
            std::string on;
            for (const auto& [id, t] : s.foeOn) {
                auto* a = id ? RE::TESForm::LookupByID<RE::Actor>(id) : nullptr;
                on += std::format("{}{} {:.0f}%", on.empty() ? "" : ", ",
                                  !id ? std::string("nobody") : id == a_follower ? std::string("him") : std::format("'{}' {:08X}", a && a->GetName() ? a->GetName() : "?", id),
                                  total > 0.0f ? 100.0f * t / total : 0.0f);
            }
            return std::format("foe dist p50/p90 {:.0f}/{:.0f} from {}, in reach ({:.0f}u) {:.1f}s of {:.1f}s, foe targets: {}{}",
                               Quantile(s.foeDist, 0.5f), Quantile(s.foeDist, 0.9f), a_from, Reach(), s.reachT, total, on.empty() ? "no living foe read" : on,
                               s.aggroN ? std::format(" (fight started on him again {}x)", s.aggroN) : std::string{});
        }

        void ReleaseClaim(RE::FormID a_id) { APMFBridge::DevHoldRelease(a_id); }
        // The Stand the rows file (same shape as DevHoldFile: leash = claim R = the leg's radius, arrive R the default 24).
        APMFBridge::OrderSpec StandSpec(const RE::NiPoint3& a_pt, float a_radius) {
            APMFBridge::OrderSpec o;
            o.mode = APMFBridge::OrderMode::Stand; o.point = a_pt; o.leashR = a_radius; o.arriveR = MO::kDefaultArriveR; o.claimR = a_radius;
            return o;
        }
        // A bow leg's lane re-point: the same claim, a new Stand point (a SetMoveOrder through the sender; one stand pick, trap T4). true = taken.
        bool RepointTo(RE::Actor* a, const RE::NiPoint3& a_pt, float a_radius) { return APMFBridge::DevOrder(a, StandSpec(a_pt, a_radius)) == nullptr; }
        // strict.free's middle leg: ask Harbinger's Free (the LEASHED Free: the claim stays; radii 0, claimR = the filing's, so it is no re-file).
        // A measurement only (the leg is not judged); a refusal is logged by the sender and the answer printed in the leg's line.
        void AskFree(RE::Actor* a, const RE::NiPoint3& a_pt, float a_radius) {
            APMFBridge::OrderSpec o;
            o.mode = APMFBridge::OrderMode::Free; o.point = a_pt; o.claimR = a_radius;
            if (const char* no = APMFBridge::DevOrder(a, o)) spdlog::info("[strict] {:08X} the Free ask was not taken: {}", a->GetFormID(), no);
        }

        float MayBeOut(const Stats& s) { return s.outMax / kT.walkBackSpeed + kT.walkBackPlus; }
        void  CloseExcursion(Stats& s) {
            const float may = MayBeOut(s);
            s.worstBack = std::max(s.worstBack, s.outT);
            s.worstOver = std::max(s.worstOver, s.outT - may);
            if (s.outT > may) ++s.late;
            s.out = false;
        }

        // WORKER, every unpaused tick.
        void Sample(RE::Actor* a, RE::FormID a_id, SRun& r, float dt) {
            auto&       s   = r.st;
            const auto& leg = Tests()[r.test].legs[r.leg];
            if (s.t == 0.0f) { s.startPos = a->GetPosition(); s.landed0 = Measure::LandedHits(a_id); }
            s.landed = static_cast<int>(Measure::LandedHits(a_id) - s.landed0);
            s.t += dt;
            r.healT += dt;
            if (r.healT >= kT.healEvery) { r.healT = 0.0f; PostHeal(a_id); }
            const auto end = [&](std::string why) { r.ending = true; r.endWhy = std::move(why); };
            const auto p   = a->GetPosition();
            float      v   = 0.0f;
            float      step = 0.0f;
            if (s.have && dt > 0.0f) {
                step = std::hypot(p.x - s.prev.x, p.y - s.prev.y);
                v = step / dt;
                if (v < 1500.0f) { s.drift += step; s.moveT += dt; }
            }
            bool attackStart = false, busy = false, attacking = false;
            // Travelling or Returning under OUR order (not after the release): Harbinger refuses new attacks then (11-25 fix 2).
            // A START counts only 500 to 2500 ms into the phase (review B2): earlier the swing may predate it (133 ms samples), later Harbinger's stall / leg
            // rest may allow attacks again.
            // ONE read of the order per tick (MoveOrderRead). "Refusing" is the shared predicate (plan trap T8), never a bare phase test: under the
            // leashed Free (strict.free's middle leg) Returning is the engine's own walk and nothing is refused.
            const auto mv = leg.kind != Kind::Free && !s.released ? APMFBridge::DevHoldRead(a_id) : APMFBridge::DevHoldInfo{};
            const bool travelling  = mv.ours && MO::RefusesAttacks(mv.v.mode, mv.v.phase);
            const bool startCounts = travelling && mv.v.sinceMs >= 500 && mv.v.sinceMs <= 2500;
            if (auto* as = a->AsActorState()) {
                const int at = static_cast<int>(as->GetAttackState());
                const auto e = s.atk.Sample(at);   // shots: an edge into 11..13 (and 16 / 17), StrictKit::IsBowRelease
                attacking = e.attacking;
                attackStart = e.attackStart;
                if (e.attackStart) { ++s.attacks; if (startCounts) ++s.travelStarts; }
                if (e.swingStart && travelling) ++s.travelSwings;
                s.swings = s.atk.swings; s.shots = s.atk.shots; s.chain = s.atk.chain; s.chainMax = s.atk.chainMax;
                busy = as->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal || as->IsBleedingOut();
                if (as->actorState2.staggered != 0 || as->actorState2.recoil != 0) { s.tailT = Calc::kHitTailSec; ++s.hitTicks; }
                else if (s.tailT > 0.0f) s.tailT -= dt;
                busy = busy || s.tailT > 0.0f;
            }
            if (leg.kind != Kind::Free) {
                s.bestD = std::min(s.bestD, std::hypot(p.x - r.pt.x, p.y - r.pt.y));
                s.fromStart = std::max(s.fromStart, p.GetDistance(s.startPos));
            }
            busy = busy || a->IsInKillMove();
            s.prev = p;
            s.have = true;
            if (HeldKind(a) != (r.bow ? 1 : 0)) s.roleLostT += dt; else s.roleLostT = 0.0f;
            if (s.roleLostT > kT.roleLost) return end(std::format("INVALID: the {} left his right hand ({})", r.bow ? "bow" : "melee weapon", Hands(a)));
            const int newSwings = s.swings - s.swingsSeen;
            s.swingsSeen = s.swings;
            auto* foe = r.foe ? RE::TESForm::LookupByID<RE::Actor>(r.foe) : nullptr;
            if (foe && foe->IsDead()) foe = nullptr;
            RE::FormID foeOn = 0;
            if (foe) {
                const auto t = foe->GetActorRuntimeData().currentCombatTarget.get();
                foeOn = t ? t->GetFormID() : 0;
                if (Contact(r, leg) && foeOn != a_id && (s.aggroT += dt) >= kT.aggroEvery) {
                    s.aggroT = 0.0f;
                    ++s.aggroN;
                    PostAggro(r.foe, a_id);
                }
                if (foeOn == a_id) s.aggroT = 0.0f;
            }
            const auto foeSample = [&](const RE::NiPoint3& a_ref) {
                if (!foe) return;
                const float d = foe->GetPosition().GetDistance(a_ref);
                s.foeDist.push_back(d);
                s.foeOn[foeOn] += dt;
                if (d <= Reach()) { s.reachT += dt; s.reachHits += newSwings; }
            };
            if (leg.kind == Kind::Free) {
                foeSample(p);
                if (s.t >= leg.sec) end("leg time up");
                return;
            }
            if (!s.released && s.firstStep < 0.0f && p.GetDistance(s.startPos) > kT.stepMoved) s.firstStep = s.t;
            if (s.released) {   // Release: after the order
                if (s.swingAtRelease && attacking && (s.relHeld += dt) < kT.swingMost) return;   // the running swing is not his answer to the release
                s.swingAtRelease = false;
                s.relT += dt;
                s.relPhase = APMFBridge::DevHoldRead(a_id).v.phase;
                if (s.relMoved < 0 && v >= kT.relMoveV && s.relT > dt) s.relMoved = s.relT;
                if (s.relAtk < 0 && attackStart) s.relAtk = s.relT;
                if (s.relT >= kT.relWatch) end("leg time up");
                return;
            }
            // ── under the order ──
            if (APMFBridge::HealApproachStands(a_id) || APMFBridge::DisengageStands(a_id)) return end("INVALID: a held heal's approach or a disengage run outranks the test");
            const auto& hold = mv;       // the tick's one read
            const auto& st   = mv.v;
            s.state = hold.state;
            if (hold.otherOwns) return end("INVALID: another ch.24 claim owns him");   // Service read it (MoveOrder.cpp ends 2.)
            if (hold.ended) {
                s.dropped = hold.dropped;
                // marth 2026-12-14 (S2 review F2): an EngineDropped claim is ALWAYS a FAIL, never a redo ("never mask a failure"); CloseLeg's `s.dropped`
                // check grades it. The sender logs its own ERROR. Not "INVALID": that would run the leg again.
                if (hold.dropped)   // Harbinger's own reason: kApproachState_EngineDropped's text in APMF_API.h, not the [hold] watchdog
                    return end(std::format("EngineDropped (ch.24: the engine stopped updating the bound for 3 s in combat: its own path back failed and it deactivated "
                                           "the area, or its combat update stopped; last block why {}; APMF.log [order] SUMMARY of this claim)", st.lastBlockWhy));
                if (hold.combatEnded) { r.combatEnd = true; return end(std::format("INVALID: the combat ended under the order ({})", hold.state)); }
                return end(std::format("Harbinger ended it: {}", hold.state));
            }
            // A re-point (a SetMoveOrder through the sender, sent once the claim is visible) is read with a 1 s grace (review B1 of the old rows).
            const bool justRepointed = s.repointsN > 0 && s.t - s.repointAt < 1.0f;
            // The leash first: a leashed claim also reads as not ours, and it is the true reason (field 1222b).
            if (hold.leashed) {
                if ((s.leashT += dt) > 1.0f) return end("INVALID: the pursuit leash excluded the point (the player moved off)");
            } else if (!hold.ours && s.t > 1.0f && !hold.waiting && !justRepointed)
                return end("INVALID: another ch.24 claim owns him");
            const auto ph = std::min<std::uint32_t>(st.phase, 8);
            s.phaseT[ph] += dt;
            if (ph != s.lastPhase) {
                if (s.timeline.size() < 380)
                    s.timeline += std::format("{}{:.1f}s {}", s.timeline.empty() ? "" : ", ", s.t, APMFBridge::DevPhaseName(ph));
                else if (!s.timeline.ends_with("...")) s.timeline += " ...";
                s.lastPhase = ph;
            }
            if (hold.ours) {
                s.everLive = s.everLive || st.phase >= 2;
                if (s.gen != 0 && st.gen != s.gen) ++s.genChanges;
                s.gen = st.gen;
                // Counters belong to the order's gen, which Harbinger publishes at its NEXT ch.24 sweep after an accepted SetMoveOrder (S1 review F1):
                // read them only while no accepted order's gen is pending.
                if (!st.ackGenPending) {
                    s.displaced = st.displacedCount;
                    s.passed |= st.passed;
                    s.stopError = st.stopError;
                    s.maxStopError = std::max(s.maxStopError, st.stopError);
                }
                if (st.lastResult >= 0 && s.askedFree) s.setFree = st.lastResult;
            }
            if (!s.everLive && s.t > kT.neverLive) return end(std::format("the order never answered (ch.24 {}, phase {})", hold.state, APMFBridge::DevPhaseName(ph)));
            const float d = p.GetDistance(r.pt);
            if (s.dist.empty() && s.arriveAt < 0 && s.startD == 0.0f) s.startD = d;
            const bool down = busy || (st.passed & 1u) != 0;   // kMovePass_EssentialDown
            if (s.arriveAt < 0) {
                if (leg.kind == Kind::Release && s.swingAtOrder) {   // ordered mid swing: the arrival clock and distance start at its end
                    if (attacking && s.excludedT < kT.swingMost) { s.excludedT += dt; return; }
                    s.swingAtOrder = false;
                    s.startD = d;
                }
                if (d <= leg.radius && (ph == 3 || d <= 24.0f)) { s.arriveAt = s.t; s.attacks0 = s.attacks; s.shots0 = s.shots; s.swings0 = s.swings; }
                else if (s.t - s.excludedT > std::max(r.pathLen, s.startD) / kT.arriveSpeed + kT.arrivePlus) return end("never arrived in time");
                if (down) s.excludedT += dt;
                if (s.arriveAt < 0) return;
            }
            if (down) { s.excludedT += dt; return; }
            if (s.repointing) {   // walking to the spot he was re-pointed to: not held time
                if (d <= leg.radius && (ph == 3 || d <= 24.0f)) s.repointing = false;
                else {
                    s.excludedT += dt;
                    if (s.t - s.repointAt > r.pathLen / kT.arriveSpeed + kT.arrivePlus) return end("never arrived at the spot he was re-pointed to");
                    return;
                }
            }
            if (r.bow && leg.kind == Kind::Stand) {   // the lane: his own ray to the foe and no teammate in the line
                if (r.foe && (s.laneAskT += dt) >= 0.5f) { s.laneAskT = 0.0f; Sightline::Want(a_id, { r.foe }, Sightline::Basis::Own); }
                const auto sight   = r.foe ? Sightline::Check(a_id, r.foe, Sightline::Basis::Own) : Sightline::Verdict::Unknown;
                const bool blocked = r.foe && (Sightline::TeammateInFireLine(a_id, r.foe) || sight == Sightline::Verdict::Occluded);
                if (blocked || sight != Sightline::Verdict::Unknown) s.laneT += dt;   // laneT = measured time only (review B3)
                else s.laneUnknownT += dt;
                if (blocked) { s.laneBlockedT += dt; s.laneRun += dt; } else s.laneRun = 0.0f;
                if (s.laneRun >= kT.laneRepointSec && !r.repointTicket && r.repoints < kT.maxRepoints) { r.repointTicket = PostPlan(a_id, r.foe, true, &r.pt); s.laneRun = 0.0f; }
            }
            if (r.repointTicket) {
                if (auto p = TakePlan(r.repointTicket)) {
                    r.repointTicket = 0;
                    if (p->ok && RepointTo(a, p->pt, leg.radius)) {
                        spdlog::info("[strict] {:08X} lane blocked {:.1f}s: re-pointed {:.0f},{:.0f},{:.0f} -> {:.0f},{:.0f},{:.0f} ({}/{})", a_id, kT.laneRepointSec, r.pt.x, r.pt.y, r.pt.z,
                                     p->pt.x, p->pt.y, p->pt.z, r.repoints + 1, kT.maxRepoints);
                        ++r.repoints;
                        ++s.repointsN;
                        r.pt = p->pt;
                        r.pathLen = p->walk;
                        s.repointing = true;
                        s.repointAt = s.t;
                        if (s.out) { s.out = false; --s.excursions; if (s.outInAttack) --s.inAttack; }   // the old point's excursion is not the order's
                        return;
                    }
                    spdlog::info("[strict] {:08X} lane blocked: no re-point ({})", a_id, p->ok ? "the repoint call failed" : p->why);
                }
            }
            s.heldT += dt;
            foeSample(r.pt);
            if (ph == 3) {
                if (s.arriveErr < 0.0f) s.arriveErr = d / MO::kDefaultArriveR;
                s.standT += dt;
                s.standMove += step;
                if (step > 0.0f) s.standGait = GaitName(a);
                if (dt > 0.0f) s.standSpeeds.push_back(step / dt);
            }
            s.dist.push_back(d);
            s.maxD = std::max(s.maxD, d);
            s.closing       = s.lastD >= 0.0f && dt > 0.0f ? (s.lastD - d) / dt : 0.0f;
            s.farSec        = d > Calc::kNearU ? s.farSec + dt : 0.0f;
            s.lastAttacking = attacking;
            s.lastD = d;
            if (d <= leg.radius) s.insideT += dt;
            if (!s.out && d > leg.radius) { s.out = true; s.outT = 0; s.outMaxAt = 0; s.outMax = d; ++s.excursions; s.outInAttack = attacking; if (attacking) ++s.inAttack; }
            if (s.out) {
                s.outT += dt;
                if (d > s.outMax) { s.outMax = d; s.outMaxAt = s.outT; }
                const bool back = d <= 24.0f || (ph == 3 && d <= leg.radius);
                if (ph == 4 && step > 0.0f) s.backGait = GaitName(a);
                if (back && s.outT > s.outMaxAt) {
                    ++s.backN;
                    s.backDist += s.outMax - d;
                    s.backSec += s.outT - s.outMaxAt;
                    s.backSpeeds.push_back((s.outMax - d) / (s.outT - s.outMaxAt));
                    s.backSecs.push_back(s.outT - s.outMaxAt);
                }
                if (back || s.outT > MayBeOut(s) + 3.0f) CloseExcursion(s);
            }
            if (leg.askFree && !s.askedFree && s.heldT > 2.0f) { s.askedFree = true; AskFree(a, r.pt, leg.radius); }
            if (s.heldT < leg.sec) return;
            if (leg.kind == Kind::Stand) return end("leg time up");
            // Release: with the foe some way off (bounded wait, then as it is)
            s.relFoeD = foe ? foe->GetPosition().GetDistance(p) : -1.0f;
            s.relWait += dt;
            if ((s.relFoeD < kT.relFoe || d > 24.0f + leg.radius || attacking || v >= kT.relMoveV) && s.relWait < kT.relFoeWait) return;
            ReleaseClaim(a_id);
            s.released = true;
            s.swingAtRelease = attacking;
        }

        std::string StatLine(const Stats& s, float a_minutesT) {
            const float in = s.heldT > 0.2f ? 100.0f * s.insideT / s.heldT : -1.0f;
            return std::format("arrived {:.1f}s (start {:.0f}u), inside {:.1f}% of {:.1f}s held (excluded {:.1f}s), dist p50/p90/p99/max {:.0f}/{:.0f}/{:.0f}/{:.0f}, "
                               "displacedCount {}, stopError {:.0f} (max {:.0f}), excursions {} (in an attack {}, walked back late {}, worst {:.1f}s), swings {} (longest chain {}, began travelling {}, swings travelling {}), lane clear {:.0f}% of {:.1f}s measured, unknown {:.1f}s ({} re-point), "
                               "standing {:.1f}s travelling {:.1f}s returning {:.1f}s not carried {:.1f}s yielded {:.1f}s pending {:.1f}s, attacks {} shots {} in {:.0f}s, "
                               "EngineDropped {}, order changes {}, passed 0x{:X}, ch.24 {} | timeline: {}",
                               s.arriveAt, s.startD, in, s.heldT, s.excludedT, Quantile(s.dist, 0.5f), Quantile(s.dist, 0.9f), Quantile(s.dist, 0.99f), s.maxD,
                               s.displaced, s.stopError, s.maxStopError, s.excursions, s.inAttack, s.late, s.worstBack, s.swings, s.chainMax, s.travelStarts, s.travelSwings,
                               s.laneT > 0.5f ? 100.0f * (1.0f - s.laneBlockedT / s.laneT) : -1.0f, s.laneT, s.laneUnknownT, s.repointsN, s.phaseT[3], s.phaseT[2], s.phaseT[4], s.phaseT[7],
                               s.phaseT[6], s.phaseT[1], s.attacks, s.shots, a_minutesT, s.dropped ? 1 : 0, s.genChanges, s.passed, s.state, s.timeline);
        }

        // What the leg saw of the numbers the simulator's residue table holds (only where the leg produced one).
        void LegResidue(const SRun& r) {
            const auto& s = r.st;
            if (s.arriveAt >= 0.0f && !r.ownSpot) {
                Residue("arriveSec", s.arriveAt, 1);
                Residue("arriveDist", s.startD, 1);   // the straight distance arriveSec covered
                if (s.firstStep >= 0.0f && s.startD > MO::kDefaultArriveR + kT.stepMoved) Residue("startDelay", s.firstStep, 1);
            }
            if (s.arriveErr >= 0.0f && !r.ownSpot) Residue("arriveError", s.arriveErr, 1);
            if (s.standT > 2.0f) Residue("standDrift", s.standMove / s.standT, static_cast<int>(s.dist.size()), s.standGait.empty() ? "still" : s.standGait.c_str(), &s.standSpeeds);
            if (s.backN && s.backSec > 0.0f) {
                Residue("walkBackSpeed", s.backDist / s.backSec, s.backN, s.backGait.empty() ? "?" : s.backGait.c_str(), &s.backSpeeds);
                Residue("walkBackSec", s.backSec / static_cast<float>(s.backN), s.backN, nullptr, &s.backSecs);
            }
        }

        void CloseLeg(RE::FormID a_id, SRun& r) {
            const auto& t   = Tests()[r.test];
            const auto& leg = t.legs[r.leg];
            auto&       s   = r.st;
            ReleaseClaim(a_id);
            if (r.repointTicket) { TakePlan(r.repointTicket); r.repointTicket = 0; }
            const float laneShare = s.laneT > 0.5f ? 1.0f - s.laneBlockedT / s.laneT : -1.0f;
            const bool order   = leg.kind != Kind::Free;   // under an order only the held time counts
            const bool hardFail = order && (s.dropped || r.endWhy.starts_with("Harbinger ended") || r.endWhy.starts_with("the order never") ||
                                            r.endWhy.starts_with("never arrived") || s.genChanges > static_cast<std::uint32_t>(s.repointsN));
            const bool loose    = leg.loose && !r.bow && !r.knight;
            if (!hardFail && !r.endWhy.starts_with("INVALID") && !r.combatEnd && !r.endWhy.starts_with("the foe died") &&
                Judge::VoidsForReach(Contact(r, leg), leg.kind == Kind::Stand, s.reachT, kT.reachMin))
                r.endWhy = std::format("INVALID: a living foe was within reach ({:.0f}u) for only {:.1f}s (needs {:.0f}s): nothing about the order could be judged", Reach(),
                                       s.reachT, kT.reachMin);
            if (r.bow && leg.kind == Kind::Free && r.leg == 0 && s.shots < kT.baseShots && !r.endWhy.starts_with("INVALID"))
                r.endWhy = std::format("INVALID: {} shot(s) in the free fight, a baseline rate needs {}", s.shots, kT.baseShots);
            const bool invalid = r.endWhy.starts_with("INVALID") || r.combatEnd || r.endWhy.starts_with("the foe died");
            // THE OWNER'S PASS RULE for a movement leg (2026-12-23, MeasureStats.h RoughlyThere)
            const bool tried = Judge::Attempted(s.fromStart > kT.stepMoved, s.phaseT[APMF_API::kMovePhase_Travelling] > 0.0f, s.arriveAt >= 0.0f);
            const bool there = order && Calc::RoughlyThere(tried, std::hypot(s.startPos.x - r.pt.x, s.startPos.y - r.pt.y), s.bestD);
            if (order) LegResidue(r);
            if (invalid && r.redo < 2) {   // it measured the wrong thing: again (bounded)
                ++r.redo;
                spdlog::info("[strict] {:08X} {} leg {}: {}, run again ({}/2) | {}", a_id, t.id, r.leg + 1, r.endWhy, r.redo,
                             FoeLine(s, order ? "the spot" : "him", a_id));
                r.phase = Phase::Start;
                return;
            }
            if (s.out && s.outT > MayBeOut(s)) CloseExcursion(s);   // still out at the leg's end and already late
            // melee: swings (a chain of 8 is 8) over the time a foe was in reach; bow: shots over the leg (order legs: the held time)
            const float over  = !r.bow ? s.reachT : order ? s.heldT : s.t;
            const int   hits  = !r.bow ? s.reachHits : s.shots - (order ? s.shots0 : 0);
            const float rate  = Judge::PerMinute(hits, over);
            const float drift = s.moveT > 1.0f ? s.drift / s.moveT : 0.0f;
            std::string fail, extra, note;   // note: in the RESULT and in the evidence
            if (r.bow && leg.kind == Kind::Stand && s.laneT >= 3.0f && laneShare < kT.laneMin)
                note += std::format(" [line to the foe clear {:.0f}% of the held time: data]", 100 * laneShare);
            if (order && r.ownSpot) note += " [HIS OWN SPOT, the arrival proves nothing]";
            if (leg.kind == Kind::Stand && Contact(r, leg) && Judge::ShortReach(s.reachT, kT.reachMin))
                note += std::format(" [a foe in reach only {:.1f}s: data]", s.reachT);
            const auto  no = [&](std::string x) { fail += (fail.empty() ? "" : "; ") + std::move(x); };
            bool judged = leg.judge;
            bool primed = false;
            if (leg.kind == Kind::Free) {
                if (r.leg == 0) {
                    if (!invalid) { r.baseAtk = rate; r.baseDrift = drift; r.baseHits = s.landed; r.baseSec = over; }
                    judged = false;
                } else {   // the free fight after the order
                    if (r.baseAtk < 0) { judged = false; note += " [NO BASELINE: the free fight before was not judged]"; }
                    if (r.baseDrift > 20.0f && drift < kT.freeShare * r.baseDrift) note += std::format(" [moves {:.0f} u/s, {:.0f} before the order: data]", drift, r.baseDrift);
                    if (!invalid && r.baseAtk >= 0) {   // landed hits, pooled over the session's runs (StrictJudge.h FreeFight)
                        auto& pool = Judge::PoolOf(g_freePools, a_id, r.bow);
                        Judge::AddFreeRun(pool, r.baseHits, r.baseSec, s.landed, over);
                        const auto pooled = Judge::FreeFight(pool, kT.minRate, kT.freeShare);
                        const auto said   = std::format("his landed hits pooled over {} run(s): {} in {:.0f}s ({:.1f}/min) after, {} in {:.0f}s ({:.1f}/min) before",
                                                        pool.runs, pool.after, pool.afterSec, Judge::PerMinute(pool.after, pool.afterSec), pool.before,
                                                        pool.beforeSec, Judge::PerMinute(pool.before, pool.beforeSec));
                        if (Judge::NoHits(pool))
                            spdlog::warn("[strict] {:08X} {} NOT JUDGED: no landed hit was counted before or after the order over {} run(s): the hit counter delivers "
                                         "nothing", a_id, t.id, pool.runs);
                        primed = Judge::FirstOfPool(pool);
                        if (pooled == Judge::Rate::Fail) no(said);
                        else {
                            if (pooled == Judge::Rate::Unjudged) judged = false;
                            note += std::format(" [{}{}]", pooled == Judge::Rate::Unjudged ? "HITS NOT JUDGED, " : "", said);
                        }
                    }
                    if (APMFBridge::DevHoldRead(a_id).v.phase != 0) no("an order still stands on him");
                }
                extra = std::format("{:.1f} {}/min, {} hit(s) landed, drift {:.0f} u/s over {:.0f}s", rate, r.bow ? "shots" : "attacks", s.landed, drift, s.t);
            } else {
                const float inside = s.heldT > 0.2f ? s.insideT / s.heldT : 0.0f;
                if (s.dropped) no("EngineDropped");
                if (r.endWhy.starts_with("Harbinger ended")) no(r.endWhy);
                if (r.endWhy.starts_with("the order never") || r.endWhy.starts_with("never arrived")) no(r.endWhy);
                if (s.genChanges > static_cast<std::uint32_t>(s.repointsN)) no(std::format("the order was replaced {} time(s)", s.genChanges));
                if (s.arriveAt >= 0 && fail.empty()) {
                    if (r.bow) {
                        if (inside < kT.insideBow) no(std::format("inside {:.1f}% < {:.0f}%", 100 * inside, 100 * kT.insideBow));
                        if (s.maxD > leg.radius + kT.maxBow) no(std::format("max {:.0f} > R + {:.0f}", s.maxD, kT.maxBow));
                    } else if (loose) {
                        if (!Judge::HeldLoosely(s.maxD, kT.looseMax))
                            no(std::format("max {:.0f} from the point (limit {:.0f}; inside {:.1f}%)", s.maxD, kT.looseMax, 100 * inside));
                    } else if (leg.minInside > 0.0f && inside < leg.minInside) {   // a floor lunges do not excuse (strict.keep: 11-25 it read PASS at 70%)
                        no(std::format("inside {:.1f}% < the {:.0f}% floor", 100 * inside, 100 * leg.minInside));
                    } else if (inside < kT.insideMelee && s.late > 0) {   // lunges are allowed: either inside, or every excursion walked back in time
                        no(std::format("inside {:.1f}% < {:.0f}% and {} of {} excursions walked back late (worst {:.1f}s over)", 100 * inside, 100 * kT.insideMelee, s.late,
                                       s.excursions, s.worstOver));
                    }
                    // Harbinger refuses new attacks while he travels or returns (11-25 fix 2): a melee leg sees none begin there (two or more = FAIL, a single one
                    // is data, review B2). A swing that was already
                    // under way continues and a chained follow-up is the combo seat's (fix 7), so those are data only.
                    if (!r.bow && s.travelStarts >= 2)
                        no(std::format("{} attack(s) BEGAN while travelling or returning ({} swing(s) in those phases, longest chain {})", s.travelStarts, s.travelSwings, s.chainMax));
                    // the rate: only a whole leg against a baseline of the same test
                    if (leg.kind == Kind::Stand && leg.judge && t.legs.front().kind == Kind::Free) {   // the stand_* rows
                        const float need = (r.bow ? kT.rateBow : loose ? kT.looseRate : kT.rateMelee) * r.baseAtk;
                        if (r.baseAtk < kT.minRate) {
                            judged = false;
                            note += std::format(" [RATE NOT JUDGED, free {:.1f}/min]", r.baseAtk);
                        } else if (r.bow ? rate < need : Judge::MeleeRate(s.reachT, kT.reachMin, hits, need) == Judge::Rate::Fail) no(std::format("{:.1f} {}/min < {:.1f} ({:.1f} free)", rate, r.bow ? "shots" : "attacks", need, r.baseAtk));
                    }
                    if (leg.kind == Kind::Release && s.released) {
                        const float first = s.relMoved < 0 ? s.relAtk : s.relAtk < 0 ? s.relMoved : std::min(s.relMoved, s.relAtk);
                        if (s.relWait >= kT.relFoeWait) {   // let go as it was, perhaps mid-attack or mid-move: the time says nothing
                            judged = false;
                            note += " [RELEASE TIME NOT JUDGED, the foe never came off]";
                        } else if (!Judge::ReleasedInTime(first, kT.relIn)) no(std::format("after the release he moved or attacked at {:.1f}s (> {:.1f}s)", first, kT.relIn));
                        if (s.relPhase != 0) no("an order still stands on him");
                    }
                }
                if (leg.info) judged = false;
                // THE VERDICT IS THE OWNER'S RULE: the older marks (inside share, max, rate, arrival time) are data. A release leg's own
                // question (does he fight again, is the order gone) and the order's own faults stay as they were.
                const bool faults = Judge::OrderFault(s.dropped, r.endWhy, s.genChanges > static_cast<std::uint32_t>(s.repointsN));
                if (leg.kind == Kind::Stand && !faults) {
                    if (!fail.empty()) note += " [marks missed: " + fail + "]";
                    fail = !there ? std::format("{} (nearest {:.0f}u, moved {:.0f}u)", tried ? "he never came near" : "no attempt",
                                                s.bestD, s.fromStart)
                           : Judge::LeftForGood(s.lastD, s.lastAttacking, s.farSec, s.closing) ? std::format("he left the point and did not come back (last {:.0f}u off)", s.lastD)
                                                         : std::string{};
                    judged = true;
                } else if ((!leg.judge || leg.info) && !s.dropped && !fail.empty()) {
                    r.summary += (r.summary.empty() ? "(" : "; (") + fail + ") ";
                    fail.clear();
                }
                extra = std::format("nearest {:.0f}u, staggered or recoiling {} tick(s) | ", s.bestD, s.hitTicks) + StatLine(s, s.t) + std::format(" | {:.1f} {}/min ({:.1f} free), drift {:.0f} u/s", rate, r.bow ? "shots" : "attacks", r.baseAtk, drift);
                if (leg.kind == Kind::Release)
                    extra += std::format(" | released with the foe at {:.0f}u: moved {:.2f}s, attacked {:.2f}s, phase now {}", s.relFoeD, s.relMoved, s.relAtk,
                                         APMFBridge::DevPhaseName(s.relPhase));
                if (leg.askFree) extra += std::format(" | SetMoveOrder(Free) answered {} (0 = Ok, 6 = mode not served yet, -1 = no answer)", s.setFree);
            }
            const char* v = invalid ? "SKIP" : !fail.empty() ? "FAIL" : judged ? "PASS" : "MEASURED";
            if (invalid) ++r.skipped;
            else if (!fail.empty()) ++r.failed;
            else if (judged) ++r.passed;
            else ++r.measured;
            // the session's counted legs, JUDGED ones only: a movement leg with its own point, and strict.free's fight after the order
            if (Judge::CountsLeg(invalid, leg.askFree, order ? !r.ownSpot : r.leg > 0, judged, !fail.empty())) Repeat::Leg(t.id, fail.empty());
            else if (primed) Repeat::Priming(t.id);
            if (!order && r.leg > 0 && !invalid && !judged && fail.empty()) r.unjudged = true;
            spdlog::info("[strict] RESULT {} leg {}/{} '{}' R={:.0f}: {}{}{} | {:08X} {} {} | {} | {} | end: {}", t.id, r.leg + 1, t.legs.size(), leg.what, leg.radius, v,
                         fail.empty() ? std::string{} : " (" + fail + ")", note, a_id, r.bow ? "bow" : "melee", r.hands, FoeLine(s, order ? "the spot" : "him", a_id),
                         extra, r.endWhy);
            const float in = s.heldT > 0.2f ? 100.0f * s.insideT / s.heldT : 0.0f;
            Toast(leg.kind == Kind::Free ? std::format("MFO {} {}/{} {}: {} ({:.1f}/min)", t.id, r.leg + 1, t.legs.size(), leg.what, v, rate)
                                         : std::format("MFO {} {}/{} {} R{:.0f}: {} ({:.0f}% inside, max {:.0f}, {:.1f}/min)", t.id, r.leg + 1, t.legs.size(), leg.what,
                                                       leg.radius, v, in, s.maxD, rate));
            r.summary += std::format("{}{} R{:.0f} {}{}{} in {:.0f}% max {:.0f} p90 {:.0f} arr {:.1f}s disp {} err {:.0f} {:.1f}/min", r.summary.empty() ? "" : "; ", leg.what, leg.radius,
                                     v, fail.empty() ? std::string{} : " (" + fail + ")", note, in, s.maxD, Quantile(s.dist, 0.9f), s.arriveAt, s.displaced, s.maxStopError, rate);
            ++r.leg;
            r.redo  = 0;
            r.phase = Phase::Start;
        }
        void SkipLeg(RE::FormID a_id, SRun& r, const std::string& a_why) {
            const auto& t = Tests()[r.test];
            ReleaseClaim(a_id);
            auto* f   = RE::TESForm::LookupByID<RE::Actor>(a_id);
            auto* foe = r.foe ? RE::TESForm::LookupByID<RE::Actor>(r.foe) : nullptr;
            const auto on = foe ? foe->GetActorRuntimeData().currentCombatTarget.get() : RE::NiPointer<RE::Actor>{};
            spdlog::info("[strict] RESULT {} leg {}/{} '{}': SKIP | {:08X} | {} | foe {:.0f}u from him, targets {:08X}, nothing sampled", t.id, r.leg + 1, t.legs.size(),
                         t.legs[r.leg].what, a_id, a_why, f && foe ? f->GetPosition().GetDistance(foe->GetPosition()) : -1.0f, on ? on->GetFormID() : 0u);
            r.summary += std::format("{}{} SKIP ({})", r.summary.empty() ? "" : "; ", t.legs[r.leg].what, a_why.substr(0, 80));
            ++r.skipped;
            ++r.leg;
            r.redo  = 0;
            r.phase = Phase::Start;
        }
        Step VerdictOf(SRun& r) {
            auto text = r.hands + " | " + r.summary;
            if (text.size() > 900) text.resize(900);   // 'MFST' evidence is bounded
            const int  unrun = static_cast<int>(Tests()[r.test].legs.size()) - r.leg;
            const auto end   = Judge::EndOfRow(r.failed, r.passed, unrun, r.skipped, r.unjudged);
            if (end == Judge::RowEnd::Fail) return Step::Fail(std::move(text));
            if (end == Judge::RowEnd::Retry) return Step::Retry("no leg could be judged: " + text);
            if (end == Judge::RowEnd::Pass) return Step::Pass(std::move(text));
            if (unrun > 0) return Step::Info(std::format("{} passed, {} skipped, {} legs not run: ", r.passed, r.skipped, unrun) + text);
            if (r.skipped) return Step::Info(std::format("{} passed, {} skipped: ", r.passed, r.skipped) + text);
            return Step::Info("NOT JUDGED: the fight after the order got no verdict: " + text);
        }

        Step StepStrict(Ctx& c, int a_test) {
            const auto& t = Tests()[a_test];
            if (c.s->b[3]) {   // not served when the test began: nothing was set up (FixStrict)
                const char* why = APMFBridge::MoveOrderUnservedWhy();
                return Step::Info(std::string("SKIP: NOT SERVED: ") + (why ? why : "refused when the test began"));
            }
            auto& r = g_sruns[c.id];
            if (r.test != a_test || !c.s->b[0]) {
                r         = SRun{};
                r.test    = a_test;
                r.bow     = c.s->b[2];
                r.hands   = Hands(c.follower);
                r.token   = c.token;
                c.s->b[0] = true;
                if (const char* why = APMFBridge::MoveOrderUnservedWhy()) return Step::Info(std::string("SKIP: NOT SERVED: ") + why);
                std::string why;
                const char* slug = r.bow ? "archer" : "warrior";
                const auto  own  = Classes::GetEquipped(c.id);
                r.knight = own == static_cast<std::uint8_t>(Classes::Id::Knight) || own == static_cast<std::uint8_t>(Classes::Id::GreatKnight);
                if (c.s->b[1] && !(r.knight && !r.bow) && !ApplyClass(c.id, slug, 5, false, why)) spdlog::warn("[strict] {:08X} {}: temp class {} refused: {}", c.id, t.id, slug, why);
            }
            c.s->note = std::format("leg {} of {}; {}", r.leg + 1, t.legs.size(), r.summary.substr(0, 300));
            r.phaseT += 0.5f;
            r.foe = c.hostile ? c.hostile->GetFormID() : 0;
            if (r.phase == Phase::Active) {
                if (!r.foe && !r.ending) { r.ending = true; r.endWhy = "the foe died"; }
                if (r.ending) CloseLeg(c.id, r);
                if (r.phase == Phase::Active) return Step::Continue();
            }
            if (r.leg >= static_cast<int>(t.legs.size())) return VerdictOf(r);
            const auto& leg = t.legs[r.leg];
            if (!c.hostile || !APMFBridge::InCombat(c.follower)) {
                r.waitT += 0.5f;
                if (r.waitT > kT.fightWait) {
                    ReleaseClaim(c.id);
                    return r.passed || r.failed ? VerdictOf(r) : Step::Retry("no fight began (is the foe blocked, or did others kill it)");
                }
                return Step::Continue();
            }
            r.waitT = 0.0f;
            if (r.phase == Phase::Start) {
                r.phaseT = 0.0f;
                r.ending = false;
                r.combatEnd = false;
                r.endWhy.clear();
                r.repointTicket = 0;
                r.repoints      = 0;
                r.ticket = leg.kind == Kind::Free ? 0 : PostPlan(c.id, r.foe, r.bow, nullptr, Contact(r, leg) ? Reach() : 0.0f);
                r.phase  = leg.kind == Kind::Free ? Phase::Filing : Phase::Planning;
                return Step::Continue();
            }
            if (r.phase == Phase::Planning) {
                auto p = TakePlan(r.ticket);
                if (!p) {
                    if (r.phaseT > kT.planWait) SkipLeg(c.id, r, "the main-thread planner did not answer");
                    return Step::Continue();
                }
                if (!p->ok) { SkipLeg(c.id, r, p->why); return Step::Continue(); }
                r.pt      = p->pt;
                r.pathLen = p->walk;
                r.ownSpot = p->ownSpot;
                spdlog::info("[strict] {:08X} '{}' {} leg {}/{} '{}': point {:.0f},{:.0f},{:.0f} R {:.0f} ({})", c.id, c.follower->GetName() ? c.follower->GetName() : "?", t.id,
                             r.leg + 1, t.legs.size(), leg.what, r.pt.x, r.pt.y, r.pt.z, leg.radius, p->why);
                r.phase  = Phase::Filing;
                r.phaseT = 0.0f;
            }
            if (r.phase == Phase::Filing) {
                if (HeldKind(c.follower) != (r.bow ? 1 : 0)) {
                    if (r.phaseT > kT.roleWait) {
                        const auto why = std::format("the {} never came to his right hand ({})", r.bow ? "bow" : "melee weapon", Hands(c.follower));
                        if (!r.passed && !r.failed) { ReleaseClaim(c.id); return Step::RetryCant(why); }   // nothing judged yet: this follower cannot run it here
                        SkipLeg(c.id, r, why);
                    }
                    return Step::Continue();
                }
                r.hands = Hands(c.follower);
                if (leg.kind != Kind::Free) {
                    if (APMFBridge::HealApproachStands(c.id) || APMFBridge::DisengageStands(c.id)) {
                        if (r.phaseT > kT.roleWait) SkipLeg(c.id, r, "a held heal's approach or a disengage run stood");
                        return Step::Continue();
                    }
                    if (const char* no = APMFBridge::DevHoldFile(c.follower, r.pt, leg.radius)) {
                        spdlog::error("[strict] {:08X} {} leg {}: served, but NOT FILED: {}", c.id, t.id, r.leg + 1, no);
                        ++r.failed;
                        SkipLeg(c.id, r, std::string("not filed: ") + no);
                        return Step::Continue();
                    }
                }
                r.st    = Stats{};
                if (Contact(r, leg) && r.foe) PostAggro(r.foe, c.id);
                r.healT = 0.0f;
                r.phase = Phase::Active;
            }
            return Step::Continue();
        }

        const char* PreStrict(Ctx& c) {
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (c.seenFor < 5.0f) return "5 s in the party";
            if (!c.follower->Is3DLoaded()) return "the follower loaded";
            if (c.inCombat || !pc || pc->IsInCombat()) return "out of combat";
            if (c.follower->IsOnMount()) return "the follower on foot";
            if (pc->GetPosition().GetDistance(c.follower->GetPosition()) > kPlan.startNear) return "the player near the follower";
            return nullptr;
        }
        void FixStrict(Ctx& c, FixtureRequest& q, int a_test) {
            const auto& t = Tests()[a_test];
            c.s->b[3] = APMFBridge::MoveOrderUnservedWhy() != nullptr;
            if (c.s->b[3]) return;   // nothing to set up: the step closes it as SKIP
            c.s->b[2] = LendWho(t.who, c.follower, q);   // items + the equip / attack temp rows (= exclusive mode); true = a bow run
            c.s->b[1] = Classes::Writable();
            q.cls.snapshot    = c.s->b[1];
            q.spawn.on        = true;
            q.spawn.baseLocal = t.foe;   // the runner places him kSpawnAhead (700) ahead and lends the finite health (holdAliveHealth)
            q.spawn.respawns  = 2;
        }
        Step TimeoutStrict(Ctx& c, int a_test) {
            const auto it = g_sruns.find(c.id);
            if (it == g_sruns.end() || it->second.test != a_test) return Step::Retry("timeout before it began");
            auto& r = it->second;
            return r.passed || r.failed ? VerdictOf(r) : Step::Retry("timeout with nothing judged: " + c.s->note);
        }

        // EVERY end of a run (PASS, FAIL, INFO, RETRY, ABORT, timeout, a load): the dev claim is released and the run state forgotten. Idempotent; only a
        // claim of the Dev client is touched (a later client's order is not ours to clear).
        void TeardownStrict(RE::FormID a_id, Scratch&) {
            if (const auto v = APMFBridge::DevHoldRead(a_id); v.stands && v.v.client == APMFBridge::OrderClient::Dev) ReleaseClaim(a_id);
            g_sruns.erase(a_id);
        }

        constexpr std::size_t kCount = 5;   // = Tests().size() (checked in RegisterStrict)
        template <int I> void Fix(Ctx& c, FixtureRequest& q) { FixStrict(c, q, I); }
        template <int I> Step Stp(Ctx& c) { return StepStrict(c, I); }
        template <int I> Step Tmo(Ctx& c) { return TimeoutStrict(c, I); }
        template <int... I> void RegisterEach(std::integer_sequence<int, I...>) {
            const auto one = [](int i, auto fix, auto stp, auto tmo) {
                const auto& t   = Tests()[i];
                float       sec = 45.0f;
                for (const auto& l : t.legs) sec += 1.5f * l.sec + 30.0f;
                Register({ t.id, "M-1 S2 (hm1-seat-brief 13.2)", t.needs, sec, &PreStrict, fix, stp, tmo, &TeardownStrict });
            };
            (one(I, &Fix<I>, &Stp<I>, &Tmo<I>), ...);
        }
    }

    void RegisterStrict() {
        if (Tests().size() != kCount) {
            spdlog::error("[strict] {} tests in the table, {} expected -- none registered", Tests().size(), kCount);
            return;
        }
        RegisterEach(std::make_integer_sequence<int, static_cast<int>(kCount)>{});
    }

    void StrictTick(float a_dt) {
        for (auto& [id, r] : g_sruns) {
            if (r.phase != Phase::Active || r.ending) continue;
            if (float held = 0.0f; r.token && IntruderHeld(id, r.token, held)) {   // the runner's clock is paused: so is the sampler
                // The intruder watch ends the follower's combat, and MFO's own "combat ended" clear takes the claim meanwhile: an order leg not yet released
                // measured nothing (it redoes after the resume, bounded by r.redo).
                if (!r.ending && Tests()[r.test].legs[r.leg].kind != Kind::Free && !r.st.released) {
                    r.ending = true;
                    r.combatEnd = true;
                    r.endWhy = "INVALID: an intruder stopped the fight";
                }
                continue;
            }
            auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!a || a->IsDead() || !a->Is3DLoaded()) {
                APMFBridge::DevHoldRelease(id);
                r.ending = true;
                r.endWhy = "INVALID: the follower died or unloaded";
                continue;
            }
            Sample(a, id, r, a_dt);
        }
    }

    void ClearStrictState() {
        g_sruns.clear();
        g_freePools.clear();
        StrictKit::ClearPlans();
        ClearStrictOrdersState();   // S3's rows and the trail ring
    }
}
