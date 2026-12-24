// STRICT MOVEMENT ORDER TESTS, THE ORDER ROWS (DEV BUILDS ONLY): strict.goto / strict.kite / strict.blocked / strict.run_under_order. M-1 slice S3 (movement-plan F1).
// Also strict.reorder (orders-never-start, M1).
// The row specs are Harbinger's (its Docs/STATUS.md "MFO ROW SPECS" and the strict.blocked paragraph above them), their numbers verbatim; the
// plan is Docs/research/2026-12/m1-move-order-adoption-plan.md section 4. Dev claim road: apmf/DevHold.cpp (DevHoldFile / DevOrder ->
// the one sender apmf/MoveOrder.cpp; the six refusals: apmf/DevHold.h). Shared kit: selftest/StrictKit.cpp (roles, the trail, the point pick,
// the shot counter, Harbinger's log tail). Pure verdicts: selftest/StrictJudge.h (harness-tabled).
//   strict.goto    = GoTo legs 1, 2, 3 and 4 -> 4b (a re-point in flight), then radii only, then the leashed Free, then six refusals.
//   strict.kite    = a bow user told to keep his distance: 3 Kite legs, facing the foe, shooting. Measures kiteSpeed / strafeSpeed / shotStop.
//   strict.blocked = a point 1000 above him: Blocked, then Unreachable, never EngineDropped.
//   strict.run_under_order (M-1 S5b / M2) = he stands on the dev order at P0; a run to P1 (the production RequestDisengage, the order road
//     switched on for that one call) rides the SAME claim, arrives, and its release gives the dev order at P0 back.
//   strict.reorder = five rounds: a Stand on a point 1000 above him, released on the first tick that reads him Travelling to it (that path
//     fails about 0.22 s after he sets off: AFTER the release, which is what switched the combat area off, Deck 12-22), then at once a
//     Stand on a walkable point: carried inside 1 s. A round counts only when APMF.log shows the old walk failing after the release
//     (Judge::OldWalkFailed); else no walk was open, it is said and done again on his next walk (kT.reorderRedo per run, then RETRY).
// JUDGING. Every per-order counter is read against the order's gen (OrderView::ackGen, only once !ackGenPending; the filing's implicit order:
// the first gen read while the claim is ours). A part that could not be set up, or whose subject never happened (combat ended, the foe died,
// another owner, the leash, an intruder), is SKIP and ends the run as RETRY (FAIL if a part had already failed): never a PASS, never a FAIL.
// EngineDropped on any part = FAIL at once, no redo (marth 2026-12-14 "Always FAIL"). Harbinger's log clauses are judged only when APMF.log
// is readable AND carries a [move] line for him (else "NOT JUDGED", the state clauses decide).
// NOT SERVED, or the run's first GoTo / Kite answered ModeNotServed: INFO "SKIP: ...".
// To add a part: an At state (or a row of a leg counter), its verdict through Part(), and bump the row's `parts`. To change a number: kT.
// THREADS: run state WORKER-ONLY (StrictOrdersTick = every pump tick, the step = every 0.5 s of run time). Picks, heals and the raw refusal
// sends are MainThread::Posts. Claims end with the part that ends the run and in the run's teardown (every way a run ends, a load too).
#include "selftest/SelfTest_internal.h"
#include "selftest/StrictJudge.h"
#include "selftest/MeasureStats.h"
#include "selftest/Repeat.h"
#include "APMF_API.h"   // the refusals' modes and flags
#include "apmf/APMFBridge.h"
#include "apmf/DevHold.h"
#include "apmf/MoveOrderRules.h"
#include "Config.h"   // the run road's switch
#include "classes/Classes.h"
#include "iaus/Engine.h"   // SourceIsIaus

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_map>

namespace MFO::SelfTest {

    using namespace StrictKit;
    namespace MO = APMFBridge::MoveOrderRules;

    namespace {
        struct Tuning {
            float claimR = 64.0f;                                   // the dev claim's R; also every GoTo / Kite leash
            float legMin = 300.0f, legMax = 900.0f, legPref = 550.0f, repointPref = 750.0f;   // trail points from where he is at the leg's start
            float nearFoe = 600.0f, backpedal = 120.0f;             // judged speed while his foe is this near, else his run speed
            float slack = 1.3f, path = 1.15f, plus = 1.5f;          // the arrival limit (start delay; casting time is excluded)
            float maxStop = 34.0f;                                  // arriveR 24 + 10
            float repointAt = 0.6f, repointDist = 200.0f, repointWait = 3.0f;
            float swingMost = 12.0f;                                // 4b allows the swing he is in at the re-point, at most this long
            float radiiLeash = 96.0f, radiiArrive = 32.0f, radiiSec = 2.0f, standWait = 3.0f;
            float freeSec = 5.0f, freeExtra = 150.0f;               // inside claimR + freeExtra of the point
            float refuseGap = 2.5f, refuseWait = 5.0f;              // Harbinger says one refusal per result per 2 s
            float settle = 1.5f;                                    // its lines are written at its next sweep
            float kiteClose = 300.0f, closeWait = 20.0f, kiteFoeMin = 400.0f, kiteFoeMax = 600.0f, kiteMinD = 350.0f, kiteMaxD = 1200.0f;
            float kiteAway = 450.0f, kiteSec = 20.0f, facingDeg = 45.0f, facingShare = 0.9f, perShot = 4.0f, kiteMinTravel = 1.0f;
            float strafeLo = 45.0f, strafeHi = 135.0f, moving = 25.0f, shotHalf = 0.5f;
            int   kiteRedo = 2;
            // upZ: inside his ch.23 leash (1600..3008 in the field), else the claim ends Leashed; still no floor within 64.
            float upZ = 1000.0f, blockedBy = 3.0f, unreachBy = 15.0f, blockedEnd = Judge::kBlockedWatchSec;
            float pendWait = 2.0f, aggroEvery = 3.0f;               // Pending after a gen; kite: the foe targets somebody else this long
            std::uint32_t blocks = 2;
            float fightWait = 20.0f, roleWait = 25.0f, pickWait = 8.0f, liveWait = 10.0f, ackWait = 5.0f, genWait = 5.0f, roleLost = 2.0f;
            float runR = 96.0f, runMin = 300.0f, runMax = 600.0f, runPref = 450.0f, runStop = 106.0f;   // the run under an order: its R, P1's window, R + 10
            float healEvery = 2.0f, stepMoved = 10.0f, yieldMax = 3.0f;
            float carryWithin = 1.0f;                               // reorder: the next order is carried inside this
            int   reorderRedo = 10;                                 // reorder: rounds that hit no open walk, over the whole run
            float arriveWait = 40.0f;                               // reorder: between rounds he must stand at the walkable point within this (B1142)
            float nextMin = 200.0f, nextMax = 600.0f, nextPref = 350.0f;                            // reorder: the walkable point's window
        };
        constexpr Tuning kT{};

        enum class Row : std::uint8_t { GoTo, Kite, Blocked, RunUnder, Reorder };
        struct RowInfo { Row row; const char* id; const char* needs; Who who; int parts; float timeout; };
        constexpr int kGoToLegs = 4;   // strict.goto's movement legs (goto1..3, 4b); the parts after them are radii, Free, refusals
        constexpr RowInfo kRows[] = {
            { Row::GoTo, "strict.goto", "(any follower, any place) GoTo orders to places he or the player just stood, a re-point, radii, Free, refusals", Who::AsHeld, 7, 240.0f },
            { Row::Kite, "strict.kite", "(any follower, any place) a bow is lent; Kite orders away from a melee foe: faces it and shoots", Who::Bow, 3, 240.0f },
            { Row::Blocked, "strict.blocked", "(any follower, any place) an order on a point nobody can reach ends Unreachable", Who::AsHeld, 1, 100.0f },
            { Row::RunUnder, "strict.run_under_order", "(any follower, any place) a run away while a move order stands, and the order given back after it", Who::AsHeld, 2, 120.0f },
            { Row::Reorder, "strict.reorder", "(any follower, any place) an order released mid-walk; the next one must be carried at once", Who::AsHeld, 5, 300.0f },
        };

        //   File   = claim filed, waiting for the implicit Stand (goto, kite) / watching it (blocked)
        //   Close  = kite: the foe comes to kiteClose. Pick = the main thread picks. Go = a GoTo / Kite order runs.
        //   Run = a disengage run under the standing order; Back = the order given back, he walks home (run_under_order).
        //   Radii / Free / Refuse = goto's last three parts. Settle = Harbinger's lines are written, then the log clauses and the verdict.
        //   Up = reorder: the order on the unreachable point, until it is released. Again = the next order, until it is carried.
        //   Arrive = reorder: he walks that order to its end before the next round (B1142).
        enum class At : std::uint8_t { Start, File, Close, Pick, Go, Radii, Free, Refuse, Run, Back, Up, Again, Arrive, Settle };

        struct Clause { std::string name; std::uint64_t mark = 0; std::string a, b; int lines = 1; };
        struct ORun {
            int           row = -1;
            std::uint32_t token = 0;
            RE::FormID    foe = 0;
            bool          active = false, done = false;
            Step          result{};
            At            at = At::Start;
            float         atT = 0.0f, healT = 0.0f, lostT = 0.0f, leashT = 0.0f, waitT = 0.0f, activeT = 0.0f;
            int           part = 0, passed = 0, failed = 0, notJudged = 0, redo = 0;
            int           waived = 0;                    // goto: parts left "not judged" after every leg passed (LegsStandAlone)
            std::string   summary, hands, skip;
            // the order under judgement
            std::uint32_t seqBefore = 0, gen = 0, implicitGen = 0;
            bool          acked = false;
            float         ackT = 0.0f, genT = 0.0f, pendT = 0.0f;
            int           accepted = 0;
            // the leg
            std::uint32_t ticket = 0;
            std::vector<RE::NiPoint3> used;
            RE::NiPoint3  pt{}, ptB{}, prev{}, startPos{};
            bool          have = false, repointed = false, blockedOrder = false;
            bool          swinging = false;   // 4b: the swing he was in at the re-point has not ended (its time is not travel time)
            float         swingT = 0.0f;
            float         runSpeed = 0.0f, startD = 0.0f, clock = 0.0f, speedT = 0.0f, walked = 0.0f, excluded = 0.0f, yielded = 0.0f, firstStep = -1.0f;
            float         lastDist = -1.0f;
            RE::NiPoint3  goal{};                        // the leg's point (ResetLeg)
            float         bestD = 1.0e9f, tailT = 0.0f;   // nearest he came to it; a stagger's / recoil's tail
            bool          redoRound = false;             // reorder: the round after the arrival is the same one again
            std::uint64_t mark = 0;
            std::uint32_t phases[9]{};
            int           orders = 0, blockedOrders = 0;
            // kite
            AttackSampler atk;
            int           travelTicks = 0, facingTicks = 0, shots = 0, strafeN = 0;
            float         travelSec = 0.0f, travelDist = 0.0f, strafeSec = 0.0f, strafeDist = 0.0f;
            std::vector<Judge::Travel> samples;
            std::vector<float>         travelSpeeds, strafeSpeeds, blockedEach;   // the [residue] spreads
            std::vector<float>         shotAt;
            float         aggroT = 0.0f, rowTravel = 0.0f;
            int           rowShots = 0;
            std::string   gait, strafeGait;
            // goto's radii / free / refusals
            float         heldT = 0.0f;
            bool          sawStanding = false;
            float         freeMax = 0.0f;
            int           refuse = 0;
            std::uint32_t refuseGen = 0;
            std::string   answers;
            bool          refuseBad = false;
            std::shared_ptr<std::atomic<std::int32_t>> raw;
            // run under an order
            RE::NiPoint3  home{};               // P0
            std::uint32_t handle = 0;           // the one claim: it must survive the run and the way back
            std::uint32_t cutMs = 0;            // reorder: how long he had been Travelling when the order was released
            // blocked
            float         phaseClock = -1.0f, blockedAt = -1.0f, unreachAt = -1.0f;
            std::uint32_t maxBlocks = 0, blockWhy = 0;
            // the log
            std::optional<std::uint64_t> logMark;
            std::vector<Clause>          clauses;
        };
        std::unordered_map<RE::FormID, ORun> g_orders;

        void Release(RE::FormID a_id) {
            if (const auto v = APMFBridge::DevHoldRead(a_id); v.stands && v.v.client == APMFBridge::OrderClient::Dev) APMFBridge::DevHoldRelease(a_id);
        }
        std::string Summary(const ORun& r) {
            auto text = r.hands + " | " + r.summary;
            if (text.size() > 900) text.resize(900);   // 'MFST' evidence is bounded
            return text;
        }
        void Finish(RE::FormID a_id, ORun& r, Step a_result) {
            if (kRows[r.row].row == Row::RunUnder) APMFBridge::ReleaseDisengage(a_id, "self-test over");   // the run first: it gives the dev order back
            Release(a_id);
            if (r.ticket) { TakePick(r.ticket); r.ticket = 0; }
            r.done   = true;
            r.result = std::move(a_result);
            Toast(std::format("MFO {}: {} ({} passed, {} failed)", kRows[r.row].id,
                              r.result.v == Verdict::Pass ? "PASS" : r.result.v == Verdict::Fail ? "FAIL" : r.result.v == Verdict::Info ? "INFO" : "RETRY",
                              r.passed, r.failed));
        }

        // One part's verdict line. Invalid does not count: the caller ends the run (Skip).
        void Part(RE::FormID a_id, ORun& r, const char* a_name, Judge::Leg a_v, const std::string& a_numbers) {
            const char* v = a_v == Judge::Leg::Pass ? "PASS" : a_v == Judge::Leg::Fail ? "FAIL" : "SKIP";
            spdlog::info("[strict] RESULT {} leg {}/{} {} {}: {} | {:08X} {}", kRows[r.row].id, r.part + 1, kRows[r.row].parts, a_name, v, a_numbers, a_id, r.hands);
            if (a_v == Judge::Leg::Pass) ++r.passed;
            else if (a_v == Judge::Leg::Fail) ++r.failed;
            // the session's counted legs: a verdict of a leg (goto's radii / Free / refusal parts are not movement)
            if (a_v != Judge::Leg::Invalid && (kRows[r.row].row != Row::GoTo || r.part < kGoToLegs)) Repeat::Leg(kRows[r.row].id, a_v == Judge::Leg::Pass);
            r.summary += std::format("{}{} {}: {}", r.summary.empty() ? "" : "; ", a_name, v, a_numbers.substr(0, 110));
        }

        // The log clauses, then the verdict.
        void Close(RE::FormID a_id, ORun& r, const std::string& a_skip) {
            const auto hex   = std::format("[move] 0x{:08X}", a_id);
            const auto whole = r.logMark ? HarbingerLogFrom(*r.logMark) : std::nullopt;
            const bool alive = whole && Judge::LogLines(*whole, { hex }) > 0;
            for (const auto& c : r.clauses) {
                const auto text = alive ? HarbingerLogFrom(c.mark) : std::nullopt;
                const char* v   = "NOT JUDGED";
                if (text) {
                    const int n = c.b.empty() ? Judge::LogLines(*text, { c.a }) : Judge::LogLines(*text, { c.a, c.b });
                    v = n >= c.lines ? "PASS" : "FAIL";
                    if (n < c.lines) { ++r.failed; r.summary += std::format("; log '{}' FAIL", c.name); }
                } else {
                    ++r.notJudged;
                }
                spdlog::info("[strict] RESULT {} log '{}' {}: '{}'{}{} x{}", kRows[r.row].id, c.name, v, c.a, c.b.empty() ? "" : " + ", c.b, c.lines);
            }
            if (r.notJudged)
                r.summary += std::format("; {} log clause(s) NOT JUDGED ({})", r.notJudged,
                                         whole ? "APMF.log has no [move] line for him" : "APMF.log not readable");
            if (r.orders > 0) Residue("blockedShare", static_cast<float>(r.blockedOrders) / static_cast<float>(r.orders), r.orders, nullptr, &r.blockedEach);
            if (r.failed) return Finish(a_id, r, Step::Fail(Summary(r)));
            if (!a_skip.empty()) return Finish(a_id, r, Step::Retry(a_skip + " | " + Summary(r)));
            if (Judge::PartsShort(r.passed, r.waived, kRows[r.row].parts))
                return Finish(a_id, r, Step::Retry(std::format("{} of {} parts judged | ", r.passed, kRows[r.row].parts) + Summary(r)));
            Finish(a_id, r, Step::Pass(Summary(r)));
        }
        // The part could not be set up, or what it tests never happened.
        void Skip(RE::FormID a_id, ORun& r, const std::string& a_why) {
            Part(a_id, r, "setup", Judge::Leg::Invalid, a_why);
            Close(a_id, r, a_why);
        }
        void FailNow(RE::FormID a_id, ORun& r, const std::string& a_why) {
            Part(a_id, r, "order", Judge::Leg::Fail, a_why);
            Close(a_id, r, {});
        }

        // strict.goto's radii check cannot be judged (an ordinary fight): with every leg passed the run closes on them, the radii and the
        // parts after them "not judged" (field 2026-12-23: five runs thrown away with all four legs passed). Else a Skip, as before.
        void SkipRadii(RE::FormID a_id, ORun& r, const std::string& a_why) {
            if (!Judge::LegsStandAlone(r.passed, r.failed, kGoToLegs)) return Skip(a_id, r, a_why);
            r.waived = kRows[r.row].parts - r.passed;
            spdlog::info("[strict] RESULT {} radii, Free, refusals NOT JUDGED: {} | {:08X} {}", kRows[r.row].id, a_why, a_id, r.hands);
            r.summary += std::format("; radii, Free, refusals not judged: {}", a_why);
            Close(a_id, r, {});
        }

        constexpr const char* kNeverCarried = "Harbinger never began to carry the claim (Waiting)";

        void Enter(ORun& r, At a_at) { r.at = a_at; r.atT = 0.0f; }

        APMFBridge::OrderSpec Spec(APMFBridge::OrderMode a_mode, const RE::NiPoint3& a_pt, float a_leash, float a_arrive) {
            APMFBridge::OrderSpec o;
            o.mode = a_mode; o.point = a_pt; o.leashR = a_leash; o.arriveR = a_arrive; o.claimR = kT.claimR;
            return o;
        }
        // A new order: its counters are read only from its own gen on. false = not taken (the run ended).
        bool Send(RE::Actor* a, RE::FormID a_id, ORun& r, const APMFBridge::OrderSpec& a_spec) {
            r.seqBefore = APMFBridge::DevHoldRead(a_id).v.sentSeq;
            if (const char* no = APMFBridge::DevOrder(a, a_spec)) { Skip(a_id, r, std::string("the sender did not take the order: ") + no); return false; }
            r.gen = 0;
            r.acked = false;
            r.ackT = r.genT = r.pendT = 0.0f;
            return true;
        }
        void ResetLeg(RE::Actor* a, ORun& r, const RE::NiPoint3& a_to) {
            r.startPos = r.prev = a->GetPosition();
            r.have = false;
            r.startD = r.startPos.GetDistance(a_to);
            r.goal = a_to;
            r.bestD = r.startD;
            r.tailT = 0.0f;
            r.clock = r.speedT = r.walked = r.excluded = r.yielded = 0.0f;
            r.firstStep = -1.0f;
            r.lastDist = -1.0f;
            r.blockedOrder = false;
            r.swinging = false;
            r.swingT = 0.0f;
            std::fill(std::begin(r.phases), std::end(r.phases), 0u);
        }
        void PickLeg(RE::Actor* a, ORun& r) {
            PickSpec s;
            s.follower = a->GetFormID();
            s.foe      = r.foe;
            s.trail    = TrailPoints(a);
            s.avoid    = r.used;
            if (kRows[r.row].row == Row::Kite) {
                s.minD = kT.kiteMinD; s.maxD = kT.kiteMaxD; s.prefD = kT.legPref;
                s.foeMin = kT.kiteFoeMin; s.foeMax = kT.kiteFoeMax;
                s.awayFromFoe = true; s.awayDist = kT.kiteAway;
                s.avoid.clear();   // each leg is away from where the foe is NOW
            } else if (kRows[r.row].row == Row::RunUnder) {
                s.minD = kT.runMin; s.maxD = kT.runMax; s.prefD = kT.runPref;
            } else if (kRows[r.row].row == Row::Reorder) {
                s.minD = kT.nextMin; s.maxD = kT.nextMax; s.prefD = kT.nextPref;
                s.avoid.clear();   // the same ground every round will do
            } else {
                const bool repoint = r.part == 3;
                s.count = repoint ? 2 : 1;
                s.minD = kT.legMin; s.maxD = kT.legMax; s.prefD = repoint ? kT.repointPref : kT.legPref;
            }
            r.ticket = PostPick(std::move(s));
            Enter(r, At::Pick);
        }
        std::uint64_t MarkNow() { return HarbingerLogSize().value_or(0); }
        std::string TookOver(RE::FormID a_id, std::uint32_t a_gen) { return std::format("[move] 0x{:08X} order #{} took over", a_id, a_gen); }

        // The tick's own facts.
        struct Body { bool down = false, busy = false, hit = false; int attack = 0; };
        Body ReadBody(RE::Actor* a) {
            Body b;
            if (auto* as = a->AsActorState()) {
                b.attack = static_cast<int>(as->GetAttackState());
                b.hit    = as->actorState2.staggered != 0 || as->actorState2.recoil != 0;
                b.down   = as->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal || as->actorState2.staggered != 0 || as->IsBleedingOut();
            }
            b.down = b.down || a->IsInKillMove();
            b.busy = b.down || (b.attack >= 1 && b.attack <= 6);   // Harbinger's excuse of a block: a melee attack, a knock, a stagger
            return b;
        }

        // true = the run ended on this tick (or nothing more may be judged this tick).
        bool Guards(RE::Actor* a, RE::FormID a_id, ORun& r, const APMFBridge::DevHoldInfo& h, RE::Actor* foe, float dt) {
            const auto  row = kRows[r.row].row;
            const auto& v   = h.v;
            // A dropped claim first: nothing may turn it into a redo (marth 2026-12-14).
            if (h.dropped) {
                FailNow(a_id, r, std::format("EngineDropped (ch.24: the engine stopped updating the bound for 3 s in combat; last block why {})", v.lastBlockWhy));
                return true;
            }
            if (const char* why = APMFBridge::MoveOrderUnservedWhy()) {   // the sender's per-load "not served" (NotInstalled, or a first 6)
                if (!r.accepted) { Finish(a_id, r, Step::Info(std::string("SKIP: NOT SERVED: ") + why)); return true; }
                FailNow(a_id, r, std::string("not served after an accepted order: ") + why);
                return true;
            }
            // the held heal first here: it ends the order on purpose, and the ended claim below would read as a fault
            if (row == Row::RunUnder && APMFBridge::HealApproachStands(a_id)) { Skip(a_id, r, "a held heal's approach outranks the run and the order"); return true; }
            const bool unreachableIsIt = row == Row::Blocked && std::strcmp(h.state, "Unreachable") == 0;
            if (h.ended && !unreachableIsIt) {
                // MFO's own clear, not Harbinger's: the follower's combat source switched (scheduler/IausSource.cpp StandDown). Redo, never FAIL.
                if (std::strcmp(h.state, "combat source changed") == 0) Skip(a_id, r, "MFO's own clear took the claim (combat source changed)");
                else if (h.combatEnded) Skip(a_id, r, std::format("the combat ended under the order ({})", h.state));
                else if (h.otherOwns && row != Row::RunUnder) Skip(a_id, r, "another ch.24 claim owns him");
                else if (row == Row::Reorder && r.at == At::Up && std::strcmp(h.state, "Unreachable") == 0)
                    Skip(a_id, r, "his walks to the unreachable point were over before a tick saw one (the order ended Unreachable)");
                else FailNow(a_id, r, std::format("the order's claim ended: {}", h.state));
                return true;
            }
            if (unreachableIsIt) return false;   // the expected end
            if (!APMFBridge::InCombat(a)) { Skip(a_id, r, "he left the combat"); return true; }
            if (row != Row::Blocked && (!foe || foe->IsDead())) { Skip(a_id, r, "the foe died"); return true; }
            if (APMFBridge::HealApproachStands(a_id) || (row != Row::RunUnder && APMFBridge::DisengageStands(a_id))) {
                Skip(a_id, r, "a held heal's approach or a disengage run outranks the test");
                return true;
            }
            if (h.leashed && (r.leashT += dt) > 1.0f) { Skip(a_id, r, "the pursuit leash excluded the point (the player moved off)"); return true; }
            if (!h.ours && !h.waiting && h.stands && r.activeT > 1.0f && !h.ended) {
                // also a claim Harbinger is not carrying (Waiting / leashed / outranked): it keeps no move record then
                if ((r.waitT += dt) > 1.0f) {
                    Skip(a_id, r, std::format("Harbinger's ch.24 record does not name the claim: not carried (phase {})", APMFBridge::DevPhaseName(v.phase)));
                    return true;
                }
            } else {
                r.waitT = 0.0f;
            }
            return false;
        }

        // The ack and the gen of the order just sent. false = not yet (nothing of it may be judged).
        bool OrderLive(RE::FormID a_id, ORun& r, const APMFBridge::OrderView& v, float dt) {
            if (!r.acked) {
                if (v.ackSeq > r.seqBefore && v.ackSeq == v.sentSeq) {
                    r.acked = true;
                    if (v.lastResult != static_cast<std::int32_t>(APMF_API::kMoveOrder_Ok)) {
                        if (!r.accepted && v.lastResult == static_cast<std::int32_t>(APMF_API::kMoveOrder_ModeNotServed))
                            Finish(a_id, r, Step::Info("SKIP: NOT SERVED: this Harbinger serves the implicit Stand only"));
                        else FailNow(a_id, r, std::format("SetMoveOrder answered {} to a valid order", v.lastResult));
                        return false;
                    }
                    ++r.accepted;
                } else {
                    if ((r.ackT += dt) > kT.ackWait) Skip(a_id, r, "the order was never sent or answered");
                    return false;
                }
            }
            if (!r.gen && !v.ackGenPending && v.ackGen) r.gen = v.ackGen;
            if (!r.gen && (r.genT += dt) > kT.genWait) { FailNow(a_id, r, "Harbinger never published the accepted order"); return false; }
            if (r.gen && v.gen && v.gen != r.gen) { FailNow(a_id, r, std::format("order {} was replaced by {}", r.gen, v.gen)); return false; }
            return true;
        }

        void NextAfterGo(RE::Actor* a, ORun& r);

        // A hand caster of his is doing something (the states cast/Hands.cpp counts as a cast).
        bool Casting(RE::Actor* a) {
            for (const auto src : { RE::MagicSystem::CastingSource::kLeftHand, RE::MagicSystem::CastingSource::kRightHand }) {
                const auto* mc = a->GetMagicCaster(src);
                if (!mc) continue;
                const auto st = mc->state.get();
                if (st != RE::MagicCaster::State::kNone && st != RE::MagicCaster::State::kUnk08 && st != RE::MagicCaster::State::kUnk09) return true;
            }
            return false;
        }

        // One tick of a leg's clock and way: what is excluded, and the speed the time limit is judged with (goto, run_under_order).
        void LegClock(RE::Actor* a, ORun& r, const APMFBridge::OrderView& v, bool cur, const Body& body, float dt) {
            const auto  p   = a->GetPosition();
            const auto  ph  = std::min<std::uint32_t>(v.phase, 8);
            const float step = r.have ? std::hypot(p.x - r.prev.x, p.y - r.prev.y) : 0.0f;
            r.prev = p;
            r.have = true;
            r.bestD = std::min(r.bestD, p.GetDistance(r.goal));
            if (step < 1500.0f * dt) r.walked += step;
            if (r.firstStep < 0.0f && p.GetDistance(r.startPos) > kT.stepMoved) r.firstStep = r.clock;
            if (cur) {
                ++r.phases[ph];
                if (v.blockedCount && !r.blockedOrder) r.blockedOrder = true;
            }
            if (r.swinging) {
                const auto* as = a->AsActorState();
                r.swinging = as && as->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone && (r.swingT += dt) <= kT.swingMost;
            }
            if (body.down || (v.passed & 1u) != 0) r.excluded += dt;   // kMovePass_EssentialDown
            else if (r.swinging) r.excluded += dt;   // 4b: the swing in progress, then the walk
            else if (Casting(a)) r.excluded += dt;   // his own cast passes under an order by design: it is not travel time
            else if (cur && ph == APMF_API::kMovePhase_Yielded) {
                r.excluded += dt;
                r.yielded += dt;
            } else {
                const auto t = a->GetActorRuntimeData().currentCombatTarget.get();
                const bool near = t && !t->IsDead() && t->GetPosition().GetDistance(p) <= kT.nearFoe;
                r.clock += dt;
                r.speedT += dt * (near ? kT.backpedal : r.runSpeed > 0.0f ? r.runSpeed : kT.backpedal);
            }
        }

        // THE OWNER'S PASS RULE for a movement leg (2026-12-23, MeasureStats.h RoughlyThere): the older arrival marks are data.
        Judge::Leg Movement(const ORun& r, Judge::Leg a_marks, bool a_arrived, std::string& a_numbers) {
            if (a_marks == Judge::Leg::Invalid) return a_marks;
            // kite counts its Travelling ticks in travelTicks, the other rows in phases[] (LegClock)
            const bool setOff = Judge::Attempted(r.walked > kT.stepMoved, r.phases[APMF_API::kMovePhase_Travelling] > 0 || r.travelTicks > 0, a_arrived);
            const auto ruled  = Judge::Ruled(a_marks, setOff, r.startD, r.bestD);
            a_numbers = std::format("nearest {:.0f}u{}{}; ", r.bestD, setOff ? "" : " (no attempt)",
                                    a_marks == Judge::Leg::Fail ? " [marks missed]" : "") + a_numbers;
            return ruled;
        }

        // One GoTo leg's samples and verdict.
        void TickGoTo(RE::Actor* a, RE::FormID a_id, ORun& r, const APMFBridge::DevHoldInfo& h, const Body& body, float dt) {
            const auto& v   = h.v;
            const bool  cur = r.gen && !v.ackGenPending && v.gen == r.gen;
            const auto  p   = a->GetPosition();
            const auto  ph  = std::min<std::uint32_t>(v.phase, 8);
            LegClock(a, r, v, cur, body, dt);
            if (r.yielded > kT.yieldMax) return Skip(a_id, r, "something the order never overrides owned his movement (Yielded)");
            const float speed = r.clock > 0.0f ? r.speedT / r.clock : kT.backpedal;
            const float limit = Judge::ArrivalLimit(r.startD, speed, kT.slack, kT.path, kT.plus);
            const auto  nums  = [&](float a_stop) {
                return std::format("dist {:.0f} time {:.2f}s limit {:.2f}s (judged {:.0f} u/s) stop {:.0f} walked {:.0f} excluded {:.1f}s gen {} phases "
                                   "trav {} stand {} ret {} blocked {} yield {} uncarried {}",
                                   r.startD, r.clock, limit, speed, a_stop, r.walked, r.excluded, r.gen, r.phases[2], r.phases[3], r.phases[4], r.phases[5],
                                   r.phases[6], r.phases[7]);
            };
            const char* name = r.part == 0 ? "goto1" : r.part == 1 ? "goto2" : r.part == 2 ? "goto3" : "goto4b (re-point in flight)";

            if (r.part == 3 && !r.repointed) {   // leg 4: 0.6 s after its order, while still far and travelling, send 4b
                if (cur && v.arrivedCount) return Skip(a_id, r, "he arrived at leg 4's point before the re-point");
                if (r.clock < kT.repointAt) return;
                // ... and still far from 4b's point: one lying on his way would be reached at the first pick, with no interrupt
                if (cur && v.phase == APMF_API::kMovePhase_Travelling && v.dist > kT.repointDist && p.GetDistance(r.ptB) > kT.repointDist) {
                    ++r.orders;
                    r.blockedOrders += r.blockedOrder ? 1 : 0;
                    r.blockedEach.push_back(r.blockedOrder ? 1.0f : 0.0f);
                    if (!Send(a, a_id, r, Spec(APMFBridge::OrderMode::GoTo, r.ptB, kT.claimR, MO::kDefaultArriveR))) return;
                    r.repointed = true;
                    r.pt = r.ptB;
                    r.used.push_back(r.ptB);
                    ResetLeg(a, r, r.ptB);
                    const auto* as = a->AsActorState();
                    r.swinging = as && as->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone;
                } else if (r.clock > kT.repointWait) {
                    Skip(a_id, r, std::format("leg 4 was never in flight far enough (phase {}, dist {:.0f}, {:.0f} to 4b's point) for the re-point",
                                              APMFBridge::DevPhaseName(ph), v.dist, p.GetDistance(r.ptB)));
                }
                return;
            }

            if (cur && v.arrivedCount) {
                const float stop = v.stopError > 0.0f ? v.stopError : v.dist;
                const auto  verdict = Judge::GoToArrived(r.clock, limit, stop, kT.maxStop, r.walked, r.startD);
                if (verdict == Judge::Leg::Invalid) return Skip(a_id, r, "he \"arrived\" without the travel: " + nums(stop));
                Residue("arriveSec", r.clock, 1);
                Residue("arriveDist", r.startD, 1);
                if (r.firstStep >= 0.0f) Residue("startDelay", r.firstStep, 1);
                Residue("arriveError", stop / MO::kDefaultArriveR, 1);
                auto text = nums(stop);
                const auto ruled = Movement(r, verdict, true, text);
                Part(a_id, r, name, ruled, text);
                if (r.part == 3) {
                    r.clauses.push_back({ "4b RE-POINT IN FLIGHT", r.mark, std::format("[move] 0x{:08X} RE-POINT IN FLIGHT", a_id), {} });
                    r.clauses.push_back({ "4b took over, the point MOVED", r.mark, TookOver(a_id, r.gen), "the point MOVED" });
                }
                return NextAfterGo(a, r);
            }
            if (r.clock > limit) {
                if (!cur) return Skip(a_id, r, "the order was not live at its time limit: " + nums(v.dist));
                auto text = "not arrived inside the limit: " + nums(v.dist);
                const auto ruled = Movement(r, Judge::Leg::Fail, false, text);
                Part(a_id, r, name, ruled, text);
                return NextAfterGo(a, r);
            }
        }

        void NextAfterGo(RE::Actor* a, ORun& r) {
            ++r.orders;
            r.blockedOrders += r.blockedOrder ? 1 : 0;
            r.blockedEach.push_back(r.blockedOrder ? 1.0f : 0.0f);
            ++r.part;
            if (r.part < kGoToLegs) return PickLeg(a, r);
            r.heldT = 0.0f;
            Enter(r, At::Radii);
        }

        void TickRadii(RE::Actor* a, RE::FormID a_id, ORun& r, const APMFBridge::DevHoldInfo& h, const Body& body, float dt) {
            const auto& v  = h.v;
            const auto  ph = std::min<std::uint32_t>(v.phase, 8);
            if (r.phaseClock < 0.0f) {   // not sent yet (phaseClock reused as the flag)
                if (ph != APMF_API::kMovePhase_Standing || v.gen != r.gen) {
                    if (r.atT > kT.standWait) Skip(a_id, r, std::format("he was not Standing at 4b's point (phase {})", APMFBridge::DevPhaseName(ph)));
                    return;
                }
                r.mark = MarkNow();
                if (Send(a, a_id, r, Spec(APMFBridge::OrderMode::Stand, r.pt, kT.radiiLeash, kT.radiiArrive))) { r.phaseClock = 0.0f; r.atT = 0.0f; }
                return;
            }
            if (!OrderLive(a_id, r, v, dt)) return;
            if (!r.gen || v.ackGenPending || v.gen != r.gen) return;
            if (body.down) return SkipRadii(a_id, r, "he was knocked about during the radii check");
            if (ph == APMF_API::kMovePhase_Pending) r.pendT += dt;
            if (Judge::PendingWaits(ph, r.pendT, kT.pendWait)) return;   // published, not yet picked up by his combat thread
            if (ph != APMF_API::kMovePhase_Standing) {
                if (ph == APMF_API::kMovePhase_Returning && v.displacedCount) return SkipRadii(a_id, r, "his own attack carried him past the leash during the radii check");
                Part(a_id, r, "radii", Judge::Leg::Fail, std::format("phase {} {:.2f}s after the radii-only order (gen {}, dist {:.0f})",
                                                                      APMFBridge::DevPhaseName(ph), r.atT, r.gen, v.dist));
            } else {
                if ((r.heldT += dt) < kT.radiiSec) return;
                Part(a_id, r, "radii", Judge::Leg::Pass, std::format("Standing every tick for {:.1f}s (leash {:.0f} arrive {:.0f}, gen {})", r.heldT,
                                                                      kT.radiiLeash, kT.radiiArrive, r.gen));
                r.clauses.push_back({ "radii keeps standing", r.mark, TookOver(a_id, r.gen), "keeps standing" });
            }
            ++r.part;
            const float d = a->GetPosition().GetDistance(r.pt);
            if (d > kT.claimR + kT.freeExtra) return Skip(a_id, r, std::format("he is {:.0f}u from 4b's point before Free", d));
            r.mark = MarkNow();
            r.heldT = 0.0f;
            r.freeMax = 0.0f;
            r.sawStanding = false;
            if (Send(a, a_id, r, Spec(APMFBridge::OrderMode::Free, RE::NiPoint3{}, 0.0f, 0.0f))) Enter(r, At::Free);
        }

        void TickFree(RE::Actor* a, RE::FormID a_id, ORun& r, const APMFBridge::DevHoldInfo& h, const Body& body, float dt) {
            const auto& v = h.v;
            if (!OrderLive(a_id, r, v, dt)) return;
            if (!r.gen || v.ackGenPending || v.gen != r.gen) return;
            const auto  ph = std::min<std::uint32_t>(v.phase, 8);
            if (ph == APMF_API::kMovePhase_Pending) r.pendT += dt;
            if (Judge::PendingWaits(ph, r.pendT, kT.pendWait)) return;   // as in the radii part
            const float d  = a->GetPosition().GetDistance(r.pt);
            if (!body.down) r.freeMax = std::max(r.freeMax, d);
            r.sawStanding = r.sawStanding || ph == APMF_API::kMovePhase_Standing;
            std::string bad;
            if (v.mode != APMF_API::kMove_Free) bad = std::format("mode {} under the Free order", v.mode);
            else if (v.arrivedCount) bad = "arrivedCount went up under Free";
            else if (!Judge::FreePhaseOk(ph)) bad = std::format("phase {}", APMFBridge::DevPhaseName(ph));
            else if (r.freeMax >= kT.claimR + kT.freeExtra) bad = std::format("{:.0f}u from 4b's point", r.freeMax);
            if (bad.empty()) {
                if ((r.heldT += dt) < kT.freeSec) return;
                if (!r.sawStanding) bad = "never seen inside R (Standing)";
            }
            Part(a_id, r, "free", bad.empty() ? Judge::Leg::Pass : Judge::Leg::Fail,
                 std::format("{}{:.1f}s under Free, max {:.0f}u from 4b's point (limit {:.0f}), gen {}", bad.empty() ? "" : bad + " after ", r.heldT,
                             r.freeMax, kT.claimR + kT.freeExtra, r.gen));
            if (bad.empty()) r.clauses.push_back({ "free took over", r.mark, TookOver(a_id, r.gen), "FREE" });
            ++r.part;
            r.refuse = 0;
            r.refuseGen = v.gen;
            r.refuseBad = false;
            r.raw.reset();
            r.mark = MarkNow();
            Enter(r, At::Refuse);
        }

        // The six refusals: what is sent, what Harbinger must answer.
        struct Refusal { const char* what; std::uint32_t mode, flags, waypoints; float leash, arrive; bool zeroPos, nanX; std::int32_t want; };
        constexpr Refusal kRefusals[] = {
            { "mode Disengage", APMF_API::kMove_Disengage, 0, 0, 64.0f, 24.0f, false, false, APMF_API::kMoveOrder_ModeNotServed },
            { "mode Path, 2 waypoints", APMF_API::kMove_Path, 0, 2, 64.0f, 24.0f, false, false, APMF_API::kMoveOrder_ModeNotServed },
            { "Free with leashR 100", APMF_API::kMove_Free, 0, 0, 100.0f, 0.0f, true, false, APMF_API::kMoveOrder_BadRadii },
            { "GoTo NoDodge", APMF_API::kMove_GoTo, APMF_API::kMove_NoDodge, 0, 64.0f, 24.0f, false, false, APMF_API::kMoveOrder_BadFlags },
            { "GoTo arriveR 4", APMF_API::kMove_GoTo, 0, 0, 64.0f, 4.0f, false, false, APMF_API::kMoveOrder_BadRadii },
            { "GoTo point NaN", APMF_API::kMove_GoTo, 0, 0, 64.0f, 24.0f, false, true, APMF_API::kMoveOrder_BadPoint },
        };

        void TickRefuse(RE::FormID a_id, ORun& r, const APMFBridge::DevHoldInfo& h) {
            if (r.refuse < static_cast<int>(std::size(kRefusals))) {
                const auto& f = kRefusals[r.refuse];
                if (!r.raw) {
                    if (r.atT < (r.refuse ? kT.refuseGap : 0.0f)) return;
                    APMFBridge::DevRawOrder o;
                    o.mode = f.mode; o.flags = f.flags; o.waypointCount = f.waypoints; o.leashR = f.leash; o.arriveR = f.arrive;
                    if (!f.zeroPos) { o.pos[0] = f.nanX ? std::numeric_limits<float>::quiet_NaN() : r.pt.x; o.pos[1] = r.pt.y; o.pos[2] = r.pt.z; }
                    r.raw = APMFBridge::DevRawSetMoveOrder(a_id, o);
                    r.atT = 0.0f;
                    return;
                }
                const auto got = r.raw->load();
                if (got == APMFBridge::kDevRawPending) {
                    if (r.atT > kT.refuseWait) Skip(a_id, r, "a refusal send never ran on the main thread");
                    return;
                }
                if (got == APMFBridge::kDevRawNotOurs) return Skip(a_id, r, "the claim was not ours at a refusal send");
                r.answers += std::format("{}{} -> {} (want {})", r.answers.empty() ? "" : ", ", f.what, got, f.want);
                r.refuseBad = r.refuseBad || got != f.want;
                r.raw.reset();
                ++r.refuse;
                r.atT = 0.0f;
                return;
            }
            if (r.atT < 0.5f) return;
            const bool same = h.v.gen == r.refuseGen;
            Part(a_id, r, "refusals", !r.refuseBad && same ? Judge::Leg::Pass : Judge::Leg::Fail,
                 std::format("{}; gen {} -> {}", r.answers, r.refuseGen, h.v.gen));
            // the lines per result code (two refusals answer 6, two answer 8)
            for (const std::int32_t code : { 6, 7, 8, 9 }) {
                int n = 0;
                for (const auto& f : kRefusals) n += f.want == code ? 1 : 0;
                r.clauses.push_back({ std::format("REFUSED (result {})", code), r.mark, std::format("SetMoveOrder REFUSED (result {})", code), {}, n });
            }
            ++r.part;
            Enter(r, At::Settle);
        }

        constexpr auto kRunKind = APMFBridge::RunKind::BackOff;   // the run strict.run_under_order asks for (no deny)

        // strict.run_under_order, part 1: the production run to P1 on the claim that already stands. The order road is switched on for this ONE
        // call (a drive remembers its road) and put back at once; the INI file is never touched.
        void BeginRun(RE::Actor* a, RE::FormID a_id, ORun& r) {
            const auto v = APMFBridge::DevHoldRead(a_id).v;
            r.handle    = v.handle;
            r.seqBefore = v.sentSeq;
            r.gen       = 0;
            r.acked     = false;
            r.ackT = r.genT = r.pendT = 0.0f;
            const bool  was = Config::g_runOrderRoad.exchange(true);
            const char* no  = APMFBridge::RequestDisengage(a, r.pt, kT.runR, APMFBridge::DisengageDeny::None, kRunKind);
            Config::g_runOrderRoad.store(was);
            if (no) return FailNow(a_id, r, std::string("the run was refused under the standing order: ") + no);
            Enter(r, At::Run);
        }

        // Parts 1 (Run) and 2 (Back): the same claim, the right client and mode on the order's own gen, there inside the goto time rule.
        void TickRunUnder(RE::Actor* a, RE::FormID a_id, ORun& r, const APMFBridge::DevHoldInfo& h, const Body& body, float dt) {
            const auto& v    = h.v;
            const bool  back = r.at == At::Back;
            const auto  want = back ? APMFBridge::OrderClient::Dev : APMFBridge::OrderClient::Run;
            if (v.handle != r.handle)
                return FailNow(a_id, r, std::format("the strict claim did not survive {} (h={}, was {})", back ? "the way back" : "the run", v.handle, r.handle));
            if (v.client != want) return FailNow(a_id, r, std::format("client {} holds the order, want {}", static_cast<int>(v.client), static_cast<int>(want)));
            const bool cur = r.gen && !v.ackGenPending && v.gen == r.gen;
            LegClock(a, r, v, cur, body, dt);
            if (r.yielded > kT.yieldMax) return Skip(a_id, r, "something the order never overrides owned his movement (Yielded)");
            const float speed = r.clock > 0.0f ? r.speedT / r.clock : kT.backpedal;
            const float limit = Judge::ArrivalLimit(r.startD, speed, kT.slack, kT.path, kT.plus);
            const auto  nums  = std::format("dist {:.0f} time {:.2f}s limit {:.2f}s (judged {:.0f} u/s) at {:.0f} walked {:.0f} excluded {:.1f}s gen {} blocks {} h={}",
                                            r.startD, r.clock, limit, speed, v.dist, r.walked, r.excluded, r.gen, v.blockedCount, v.handle);
            const auto  mode  = back ? MO::kModeStand : MO::RunRowOf(kRunKind).mode;
            if (cur && v.mode != mode) return FailNow(a_id, r, std::format("mode {} in force, want {}: {}", v.mode, mode, nums));
            bool there = false;
            if (!back) {
                std::string why;
                const auto  st = APMFBridge::ServiceDisengage(a_id, why);   // no concealment run stands: this row is its one reader
                if (st == APMFBridge::DisengageState::Failed) {
                    // a counted block ends a run by contract, and says nothing about the road under test
                    if (cur && v.blockedCount) return Skip(a_id, r, "the run was blocked and ended, as it must: " + why + "; " + nums);
                    if (v.phase == APMF_API::kMovePhase_Yielded || v.phase == APMF_API::kMovePhase_NotCarried || v.approachState == APMF_API::kApproachState_Yielded ||
                        v.approachState == APMF_API::kApproachState_Disabled)
                        return Skip(a_id, r, "something the order never overrides had him: " + why + "; " + nums);
                    return FailNow(a_id, r, "the run failed: " + why + "; " + nums);
                }
                if (st == APMFBridge::DisengageState::None) return FailNow(a_id, r, "the drive is gone; " + nums);
                there = st == APMFBridge::DisengageState::Arrived && cur;   // judged only on the run's own gen, as every counter
            } else {
                there = cur && v.phase == APMF_API::kMovePhase_Standing && v.dist >= 0.0f;
            }
            if (there) {
                const auto verdict = Judge::GoToArrived(r.clock, limit, a->GetPosition().GetDistance(back ? r.home : r.pt), back ? kT.maxStop : kT.runStop,
                                                        r.walked, r.startD);
                if (verdict == Judge::Leg::Invalid) return Skip(a_id, r, "there without the travel: " + nums);
                auto text = nums;
                const auto ruled = Movement(r, verdict, true, text);
                Part(a_id, r, back ? "given back" : "run", ruled, text);
                r.clauses.push_back({ back ? "back took over" : "run took over", r.mark, TookOver(a_id, r.gen), {} });
                ++r.orders;
                r.blockedOrders += r.blockedOrder ? 1 : 0;
                r.blockedEach.push_back(r.blockedOrder ? 1.0f : 0.0f);
                ++r.part;
                if (back) return Enter(r, At::Settle);
                r.mark      = MarkNow();
                r.seqBefore = v.sentSeq;
                r.gen       = 0;
                r.acked     = false;
                r.ackT = r.genT = r.pendT = 0.0f;
                ResetLeg(a, r, r.home);
                APMFBridge::ReleaseDisengage(a_id, "self-test: the run is over");
                return Enter(r, At::Back);
            }
            if (r.clock <= limit) return;
            if (!cur) return Skip(a_id, r, "the order was not live at its time limit: " + nums);
            auto text = "not there inside the limit: " + nums;
            const auto ruled = Movement(r, Judge::Leg::Fail, false, text);
            Part(a_id, r, back ? "given back" : "run", ruled, text);
            Close(a_id, r, {});
        }

        void TickKite(RE::Actor* a, RE::FormID a_id, ORun& r, const APMFBridge::DevHoldInfo& h, RE::Actor* foe, const Body& body, float dt) {
            const auto& v   = h.v;
            const bool  cur = r.gen && !v.ackGenPending && v.gen == r.gen;
            if (HeldKind(a) != 1) r.lostT += dt; else r.lostT = 0.0f;
            if (r.lostT > kT.roleLost) return Skip(a_id, r, std::format("the bow left his right hand ({})", Hands(a)));
            const auto  p    = a->GetPosition();
            const float dx   = r.have ? p.x - r.prev.x : 0.0f, dy = r.have ? p.y - r.prev.y : 0.0f;
            const float step = std::hypot(dx, dy);
            r.prev = p;
            r.have = true;
            r.bestD = std::min(r.bestD, p.GetDistance(r.goal));   // the owner's near rule reads both (Movement)
            if (step < 1500.0f * dt) r.walked += step;
            const int  shotsBefore = r.atk.shots;
            r.atk.Sample(body.attack);
            if (cur && v.blockedCount) r.blockedOrder = true;
            if (body.down || (v.passed & 1u) != 0) r.excluded += dt;
            else if (cur && v.phase == APMF_API::kMovePhase_Yielded) {
                r.excluded += dt;
                r.yielded += dt;
            } else r.clock += dt;
            if (r.yielded > kT.yieldMax) return Skip(a_id, r, "something the order never overrides owned his movement (Yielded)");
            if (cur && v.phase == APMF_API::kMovePhase_Travelling && !body.down && foe) {
                r.samples.push_back({ r.clock, dt, step });
                ++r.travelTicks;
                r.travelSec += dt;
                const auto  fp   = foe->GetPosition();
                if (Judge::AngleOff(a->GetAngleZ(), fp.x - p.x, fp.y - p.y) <= kT.facingDeg) ++r.facingTicks;
                if (step < 1500.0f * dt) {
                    r.travelDist += step;
                    if (dt > 0.0f) r.travelSpeeds.push_back(step / dt);
                    r.gait = GaitName(a);
                    const float off = Judge::AngleOff(a->GetAngleZ(), dx, dy);
                    if (step > kT.moving * dt && off >= kT.strafeLo && off <= kT.strafeHi) {
                        r.strafeSec += dt;
                        r.strafeDist += step;
                        if (dt > 0.0f) r.strafeSpeeds.push_back(step / dt);
                        ++r.strafeN;
                        r.strafeGait = r.gait;
                    }
                }
                if (r.atk.shots > shotsBefore) { ++r.shots; r.shotAt.push_back(r.clock); }
            }
            const bool arrived = cur && v.arrivedCount;
            if (!arrived && r.clock <= kT.kiteSec) return;
            if (!arrived && !cur) return Skip(a_id, r, "the order was not live at its time limit");
            const auto verdict = Judge::KiteArrived(arrived ? r.clock : kT.kiteSec + 1.0f, kT.kiteSec, r.travelSec, kT.kiteMinTravel, r.facingTicks,
                                                    r.travelTicks, kT.facingShare, r.shots, kT.perShot);
            const auto nums = std::format("{} {:.1f}s from {:.0f}u (dist {:.0f}), travelling {:.1f}s, facing the foe {}/{} ticks, {} shot(s), gen {}",
                                          arrived ? "arrived" : "NOT arrived in", r.clock, r.startD, v.dist, r.travelSec, r.facingTicks, r.travelTicks,
                                          r.shots, r.gen);
            if (verdict == Judge::Leg::Invalid) {   // too short a way to say anything: the same leg again, from here
                if (r.redo >= kT.kiteRedo) return Skip(a_id, r, "the travel was too short to judge: " + nums);
                ++r.redo;
                spdlog::info("[strict] {:08X} strict.kite leg {}: travel too short to judge ({}), run again ({}/{})", a_id, r.part + 1, nums, r.redo, kT.kiteRedo);
                return PickLeg(a, r);
            }
            if (r.travelSec > 0.5f) Residue("kiteSpeed", r.travelDist / r.travelSec, r.travelTicks, r.gait.empty() ? "?" : r.gait.c_str(), &r.travelSpeeds);
            if (r.strafeSec > 0.3f) Residue("strafeSpeed", r.strafeDist / r.strafeSec, r.strafeN, r.strafeGait.c_str(), &r.strafeSpeeds);
            std::vector<float> stops;
            if (const float lost = Judge::ShotStop(r.samples, r.shotAt, kT.shotHalf, &stops); lost >= 0.0f) Residue("shotStop", lost, r.shots, nullptr, &stops);
            r.rowTravel += r.travelSec;
            r.rowShots += r.shots;
            std::string rate;
            if (r.part + 1 == kRows[r.row].parts) {   // the row's rate over all three legs' travel: data, as the leg's facing and shots are
                rate = std::format("; row {} shot(s) in {:.1f}s of travel{}", r.rowShots, r.rowTravel,
                                   Judge::KiteRowShort(r.rowShots, r.rowTravel, kT.perShot)      ? " [marks missed: shot rate]"
                                   : Judge::KiteRowUntested(r.rowShots, r.rowTravel, kT.perShot) ? " [shooting not seen]"
                                                                                                 : "");
            }
            auto       text  = nums + rate;
            const auto ruled = Movement(r, verdict, arrived, text);
            Part(a_id, r, "kite", ruled, text);
            if (!rate.empty()) r.summary += rate;   // Part keeps only the head of the numbers
            ++r.orders;
            r.blockedOrders += r.blockedOrder ? 1 : 0;
            r.blockedEach.push_back(r.blockedOrder ? 1.0f : 0.0f);
            ++r.part;
            r.redo = 0;
            if (r.part < kRows[r.row].parts) return PickLeg(a, r);
            Enter(r, At::Settle);
        }

        // strict.reorder: the claim is released and filed again in one call (the filing IS a Stand on a_pt), so no tick has no order.
        bool Refile(RE::Actor* a, RE::FormID a_id, ORun& r, const RE::NiPoint3& a_pt, const char* a_which) {
            Release(a_id);
            if (const char* no = APMFBridge::DevHoldFile(a, a_pt, kT.claimR)) {
                FailNow(a_id, r, std::format("the order on the {} point was not filed: {}", a_which, no));
                return false;
            }
            r.activeT = r.waitT = 0.0f;
            return true;
        }
        void BeginReorder(RE::Actor* a, RE::FormID a_id, ORun& r) {
            auto up = a->GetPosition();
            up.z += kT.upZ;   // nobody can walk there (strict.blocked's point)
            if (!Refile(a, a_id, r, up, "unreachable")) return;
            Enter(r, At::Up);
        }
        void TickReorder(RE::Actor* a, RE::FormID a_id, ORun& r, const APMFBridge::DevHoldInfo& h) {
            const auto& v = h.v;
            // B1142: the next round starts only once he STANDS at the walkable point: a release made while he still walks there would
            // hit that walk, not the walk to the unreachable point.
            if (r.at == At::Arrive) {
                if (h.ours && v.phase == APMF_API::kMovePhase_Standing) return PickLeg(a, r);
                if (r.atT > kT.arriveWait)
                    Skip(a_id, r, std::format("he never stood at the walkable point within {:.0f}s (phase {})", kT.arriveWait, APMFBridge::DevPhaseName(v.phase)));
                return;
            }
            if (r.at == At::Up) {
                // Blocked: that path is already over and he stands about 1 s: his next walk, not this one
                if (!h.ours || v.phase != APMF_API::kMovePhase_Travelling) {
                    if (r.atT > kT.liveWait)
                        Skip(a_id, r, std::format("he was never seen on his way to the unreachable point (phase {})", APMFBridge::DevPhaseName(v.phase)));
                    return;
                }
                const auto mark = HarbingerLogSize();
                if (!mark) return Skip(a_id, r, "APMF.log is not readable: whether the walk was open could not be proven");
                r.mark  = *mark;
                r.cutMs = v.sinceMs;
                spdlog::info("[strict] {:08X} strict.reorder round {}: released {} ms into his walk (phase {}, h={}), ordering the walkable point", a_id,
                             r.part + 1, r.cutMs, APMFBridge::DevPhaseName(v.phase), v.handle);
                if (Refile(a, a_id, r, r.pt, "walkable")) Enter(r, At::Again);
                return;
            }
            const bool carried = h.ours && (v.phase == APMF_API::kMovePhase_Travelling || v.phase == APMF_API::kMovePhase_Standing ||
                                            v.phase == APMF_API::kMovePhase_Returning);
            if (!carried && r.atT <= kT.carryWithin) return;
            const auto  log  = HarbingerLogFrom(r.mark);
            const char* open = log ? Judge::OldWalkFailed(*log, std::format("{:08X}", a_id)) : nullptr;
            const auto  verdict = Judge::ReorderRound(carried, r.atT, kT.carryWithin, open != nullptr);
            // the walk first: the row's summary keeps only the head of this line
            const auto nums = std::format("old walk {} (cut at {} ms); next order {} after {:.2f}s (limit {:.1f}s): phase {}, not-carried reason {}, h={}",
                                          open ? std::format("OPEN at the release ({})", open) : std::string(log ? "NOT PROVEN open" : "not judged, no APMF.log"),
                                          r.cutMs, carried ? "carried" : "NOT carried", r.atT, kT.carryWithin, APMFBridge::DevPhaseName(v.phase),
                                          v.notCarriedWhy, v.handle);
            if (verdict == Judge::Reorder::NotCounted) {
                if (!log) return Skip(a_id, r, "APMF.log is not readable: whether the walk was open could not be proven");
                if (r.redo >= kT.reorderRedo) return Skip(a_id, r, std::format("{} releases hit no open walk: {}", r.redo + 1, nums));
                ++r.redo;
                spdlog::info("[strict] {:08X} strict.reorder round {}: NOT COUNTED, no open walk was hit ({}), run again ({}/{})", a_id, r.part + 1, nums,
                             r.redo, kT.reorderRedo);
                return Enter(r, At::Arrive);
            }
            const bool ok = verdict == Judge::Reorder::Pass;
            Part(a_id, r, "reorder", ok ? Judge::Leg::Pass : Judge::Leg::Fail, nums);
            ++r.part;
            if (!ok) return Close(a_id, r, {});   // the area is not to be trusted after this: no further round
            if (r.part < kRows[r.row].parts) return Enter(r, At::Arrive);
            Enter(r, At::Settle);
        }

        void TickBlocked(RE::FormID a_id, ORun& r, const APMFBridge::DevHoldInfo& h, const Body& body, float dt) {
            const auto& v = h.v;
            const bool unreachable = std::strcmp(h.state, "Unreachable") == 0;
            if (h.ours) {
                if (!r.implicitGen) r.implicitGen = v.gen;
                if (r.implicitGen && v.gen == r.implicitGen && v.blockedCount) {
                    r.maxBlocks = std::max(r.maxBlocks, v.blockedCount);
                    r.blockWhy  = v.lastBlockWhy;
                }
                if (r.phaseClock < 0.0f && v.phase > APMF_API::kMovePhase_Pending) r.phaseClock = 0.0f;
            }
            if (r.phaseClock < 0.0f && !unreachable) {
                if (r.atT > kT.liveWait) {
                    if (Judge::LiveTimeout(h.waiting, v.phase) == Judge::Unanswered::Waiting) Skip(a_id, r, kNeverCarried);
                    else FailNow(a_id, r, std::format("the order never answered (ch.24 {}, phase {})", h.state, APMFBridge::DevPhaseName(v.phase)));
                }
                return;
            }
            if (r.blockedAt < 0.0f && v.phase == APMF_API::kMovePhase_Blocked) r.blockedAt = std::max(0.0f, r.phaseClock);
            if (unreachable) r.unreachAt = std::max(0.0f, r.phaseClock);
            // his own melee attack, a knock or a stagger excuses a block in Harbinger: that time is not on the clocks
            if (!body.busy) r.phaseClock += dt;
            else r.excluded += dt;
            const auto watch = Judge::BlockedWatch(unreachable, r.phaseClock, kT.unreachBy, r.atT, kT.blockedEnd);
            if (watch == Judge::Watch::On) return;
            if (watch == Judge::Watch::TooBusy)
                return Skip(a_id, r, std::format("his body was busy {:.1f}s of the watch: the block times cannot be judged", r.excluded));
            const auto verdict = Judge::Blocked(false, r.blockedAt, kT.blockedBy, r.unreachAt, kT.unreachBy, r.maxBlocks, kT.blocks);
            Part(a_id, r, "blocked", verdict,
                 std::format("first Blocked at {:.2f}s (limit {:.0f}), Unreachable at {:.2f}s (limit {:.0f}), blocks {} (need {}), lastBlockWhy {}, "
                             "busy {:.1f}s not counted, gen {}, ch.24 {} (< 0 = never)",
                             r.blockedAt, kT.blockedBy, r.unreachAt, kT.unreachBy, r.maxBlocks, kT.blocks, r.blockWhy, r.excluded, r.implicitGen, h.state));
            Close(a_id, r, {});
        }

        void Tick(RE::Actor* a, RE::FormID a_id, ORun& r, float dt) {
            const auto row = kRows[r.row].row;
            r.atT += dt;
            r.activeT += dt;
            if ((r.healT += dt) >= kT.healEvery) { r.healT = 0.0f; PostHeal(a_id); }
            auto* foe = r.foe ? RE::TESForm::LookupByID<RE::Actor>(r.foe) : nullptr;
            const auto h = APMFBridge::DevHoldRead(a_id);
            if (r.at == At::Settle) {
                if (h.dropped) return FailNow(a_id, r, "EngineDropped after the last part");
                if (r.atT >= kT.settle) Close(a_id, r, {});
                return;
            }
            if (Guards(a, a_id, r, h, foe, dt)) return;
            if (row == Row::Kite && foe && !foe->IsDead()) {   // the kite legs are judged against a foe that presses HIM
                const auto t = foe->GetActorRuntimeData().currentCombatTarget.get();
                if (t && t->GetFormID() == a_id) r.aggroT = 0.0f;
                else if ((r.aggroT += dt) >= kT.aggroEvery) { r.aggroT = 0.0f; PostAggro(r.foe, a_id); }
            }
            auto body = ReadBody(a);
            if (body.hit) r.tailT = Calc::kHitTailSec;   // a stagger or block recoil, and 0.5 s after it, is not the leg's time
            else if (r.tailT > 0.0f) r.tailT -= dt;
            if (body.hit || r.tailT > 0.0f) body.down = true;
            const auto& v    = h.v;
            if (row == Row::Blocked) return TickBlocked(a_id, r, h, body, dt);
            switch (r.at) {
            case At::File: {
                if (h.ours && !r.implicitGen) r.implicitGen = v.gen;
                if (h.ours && r.implicitGen && v.gen == r.implicitGen && v.phase == APMF_API::kMovePhase_Standing) {
                    if (row == Row::Kite) Enter(r, At::Close);
                    else PickLeg(a, r);
                    return;
                }
                if (r.atT > kT.liveWait) {
                    const auto why = Judge::LiveTimeout(h.waiting, v.phase);
                    if (why == Judge::Unanswered::Waiting) Skip(a_id, r, kNeverCarried);
                    else if (why == Judge::Unanswered::NoAnswer) FailNow(a_id, r, std::format("the order never answered (ch.24 {})", h.state));
                    else Skip(a_id, r, std::format("he never stood on his own spot (phase {})", APMFBridge::DevPhaseName(v.phase)));
                }
                return;
            }
            case At::Close:
                if (foe && foe->GetPosition().GetDistance(a->GetPosition()) <= kT.kiteClose) return PickLeg(a, r);
                if (r.atT > kT.closeWait) Skip(a_id, r, "the foe never came within 300 of him");
                return;
            case At::Pick: {
                auto p = TakePick(r.ticket);
                if (!p) {
                    if (r.atT > kT.pickWait) Skip(a_id, r, "the main-thread pick did not answer");
                    return;
                }
                r.ticket = 0;
                if (!p->ok) {
                    Part(a_id, r, "setup", Judge::Leg::Invalid, "no walkable points here: " + p->why);
                    const bool first = !r.passed && !r.failed;
                    Close(a_id, r, "no walkable points here");
                    if (first) r.result = Step::RetryCant("no walkable points here: " + p->why);
                    return;
                }
                r.pt       = p->pts[0];
                r.ptB      = p->pts.size() > 1 ? p->pts[1] : p->pts[0];
                r.runSpeed = p->runSpeed;
                r.repointed = false;
                r.used.push_back(r.pt);
                r.mark = MarkNow();
                ResetLeg(a, r, r.pt);
                r.atk = AttackSampler{};
                r.travelTicks = r.facingTicks = r.shots = r.strafeN = 0;
                r.travelSec = r.travelDist = r.strafeSec = r.strafeDist = 0.0f;
                r.samples.clear();
                r.travelSpeeds.clear();
                r.strafeSpeeds.clear();
                r.shotAt.clear();
                spdlog::info("[strict] {:08X} {} leg {}: point {:.0f},{:.0f},{:.0f}, {:.0f}u ({})", a_id, kRows[r.row].id, r.part + 1, r.pt.x, r.pt.y,
                             r.pt.z, r.startD, p->why);
                if (row == Row::RunUnder) return BeginRun(a, a_id, r);
                if (row == Row::Reorder) return BeginReorder(a, a_id, r);
                const auto mode = row == Row::Kite ? APMFBridge::OrderMode::Kite : APMFBridge::OrderMode::GoTo;
                if (Send(a, a_id, r, Spec(mode, r.pt, kT.claimR, MO::kDefaultArriveR))) Enter(r, At::Go);
                return;
            }
            case At::Go:
                if (!OrderLive(a_id, r, v, dt)) return;
                if (row == Row::Kite) return TickKite(a, a_id, r, h, foe, body, dt);
                return TickGoTo(a, a_id, r, h, body, dt);
            case At::Run:
            case At::Back:
                if (OrderLive(a_id, r, v, dt)) TickRunUnder(a, a_id, r, h, body, dt);
                return;
            case At::Up:
            case At::Again:
            case At::Arrive: return TickReorder(a, a_id, r, h);
            case At::Radii: return TickRadii(a, a_id, r, h, body, dt);
            case At::Free: return TickFree(a, a_id, r, h, body, dt);
            case At::Refuse: return TickRefuse(a_id, r, h);
            default: return;
            }
        }

        Step StepOrders(Ctx& c, int a_row) {
            const auto& t = kRows[a_row];
            if (c.s->b[3]) {   // not served when the test began: nothing was set up (FixOrders)
                const char* why = APMFBridge::MoveOrderUnservedWhy();
                return Step::Info(std::string("SKIP: NOT SERVED: ") + (why ? why : "refused when the test began"));
            }
            auto& r = g_orders[c.id];
            if (r.row != a_row || !c.s->b[0]) {
                r         = ORun{};
                r.row     = a_row;
                r.token   = c.token;
                r.hands   = Hands(c.follower);
                c.s->b[0] = true;
                if (const char* why = APMFBridge::MoveOrderUnservedWhy()) return Step::Info(std::string("SKIP: NOT SERVED: ") + why);
                std::string why;
                const char* slug = c.s->b[2] ? "archer" : "warrior";
                if (c.s->b[1] && !ApplyClass(c.id, slug, 5, false, why)) spdlog::warn("[strict] {:08X} {}: temp class {} refused: {}", c.id, t.id, slug, why);
            }
            if (r.done) return r.result;
            r.foe = c.hostile ? c.hostile->GetFormID() : 0;
            c.s->note = std::format("part {} of {}; {}", r.part + 1, t.parts, r.summary.substr(0, 300));
            if (r.active) return Step::Continue();
            r.atT += 0.5f;
            if (!c.hostile || !APMFBridge::InCombat(c.follower))
                return r.atT > kT.fightWait ? Step::Retry("no fight began (is the foe blocked, or did others kill it)") : Step::Continue();
            if (t.who == Who::Bow && HeldKind(c.follower) != 1)
                return (r.waitT += 0.5f) > kT.roleWait ? Step::RetryCant("the bow never came to his right hand (" + Hands(c.follower) + ")") : Step::Continue();
            r.hands = Hands(c.follower);
            // an earlier ch.24 claim keeps the channel at equal basis: do not file behind one
            if (APMFBridge::HealApproachStands(c.id) || APMFBridge::DisengageStands(c.id) || APMFBridge::OffenseApproachStands(c.id))
                return (r.lostT += 0.5f) > kT.roleWait ? Step::Retry("a held heal's approach, a disengage run or an offense approach stood")
                                                       : Step::Continue();
            // Exclusive mode switches an IAUS follower to the gambit table on his next combat lap, and that switch clears every order: file after it.
            if (Iaus::Engine::SourceIsIaus(c.id))
                return (r.lostT += 0.5f) > kT.roleWait ? Step::Retry("his combat source never left IAUS under the test's exclusive mode")
                                                       : Step::Continue();
            auto point = c.follower->GetPosition();
            if (t.row == Row::Blocked) point.z += kT.upZ;
            r.logMark = HarbingerLogSize();
            if (const char* no = APMFBridge::DevHoldFile(c.follower, point, kT.claimR)) {
                spdlog::error("[strict] {:08X} {}: served, but NOT FILED: {}", c.id, t.id, no);
                return Step::Fail(std::string("served, but the strict claim was not filed: ") + no);
            }
            if (t.row == Row::Kite) PostAggro(r.foe, c.id);
            r.pt = r.home = point;
            r.active = true;
            r.waitT = r.lostT = r.healT = r.activeT = 0.0f;
            r.phaseClock = -1.0f;
            Enter(r, At::File);
            return Step::Continue();
        }

        // Copy of TestsStrict.cpp PreStrict's conditions (the same situation is needed).
        const char* PreOrders(Ctx& c) {
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (c.seenFor < 5.0f) return "5 s in the party";
            if (!c.follower->Is3DLoaded()) return "the follower loaded";
            if (c.inCombat || !pc || pc->IsInCombat()) return "out of combat";
            if (c.follower->IsOnMount()) return "the follower on foot";
            if (pc->GetPosition().GetDistance(c.follower->GetPosition()) > kPlan.startNear) return "the player near the follower";
            return nullptr;
        }
        void FixOrders(Ctx& c, FixtureRequest& q, int a_row) {
            c.s->b[3] = APMFBridge::MoveOrderUnservedWhy() != nullptr;
            if (c.s->b[3]) return;   // nothing to set up: the step closes it as SKIP
            c.s->b[2] = LendWho(kRows[a_row].who, c.follower, q);   // items + the attack temp row (= exclusive mode); true = a bow run
            c.s->b[1] = Classes::Writable();
            q.cls.snapshot    = c.s->b[1];
            q.spawn.on        = true;
            q.spawn.baseLocal = kMelee;
            q.spawn.respawns  = 2;
        }
        Step TimeoutOrders(Ctx& c, int a_row) {
            const auto it = g_orders.find(c.id);
            if (it == g_orders.end() || it->second.row != a_row) return Step::Retry("timeout before it began");
            auto& r = it->second;
            if (r.done) return r.result;
            return r.failed ? Step::Fail(Summary(r)) : Step::Retry("timeout: " + c.s->note);
        }
        // EVERY end of a run: the dev claim released, the run forgotten. Idempotent.
        void TeardownOrders(RE::FormID a_id, Scratch&) {
            const auto it = g_orders.find(a_id);
            if (it != g_orders.end() && it->second.active && kRows[it->second.row].row == Row::RunUnder) APMFBridge::ReleaseDisengage(a_id, "self-test over");
            Release(a_id);
            if (it != g_orders.end()) {
                if (it->second.ticket) TakePick(it->second.ticket);
                g_orders.erase(it);
            }
        }

        template <int I> void Fix(Ctx& c, FixtureRequest& q) { FixOrders(c, q, I); }
        template <int I> Step Stp(Ctx& c) { return StepOrders(c, I); }
        template <int I> Step Tmo(Ctx& c) { return TimeoutOrders(c, I); }
        template <int... I> void RegisterEach(std::integer_sequence<int, I...>) {
            (Register({ kRows[I].id, "M-1 S3 (Harbinger row spec)", kRows[I].needs, kRows[I].timeout, &PreOrders, &Fix<I>, &Stp<I>, &Tmo<I>,
                        &TeardownOrders }),
             ...);
        }
    }

    void RegisterStrictOrders() { RegisterEach(std::make_integer_sequence<int, static_cast<int>(std::size(kRows))>{}); }

    void StrictOrdersTick(float a_dt) {
        for (auto& [id, r] : g_orders) {
            if (!r.active || r.done) continue;
            const bool dropped  = r.at != At::Start && APMFBridge::DevHoldRead(id).dropped;
            float      held     = 0.0f;
            const bool intruder = r.token && IntruderHeld(id, r.token, held);
            auto*      a        = RE::TESForm::LookupByID<RE::Actor>(id);
            switch (Judge::OrderGate(dropped, intruder, !a || a->IsDead() || !a->Is3DLoaded())) {
            case Judge::Gate::Dropped: FailNow(id, r, "EngineDropped"); break;
            case Judge::Gate::Intruder: Skip(id, r, "an intruder stopped the fight"); break;   // the watch ends the combat: nothing more to judge
            case Judge::Gate::Gone: Skip(id, r, "the follower died or unloaded"); break;
            case Judge::Gate::Tick: Tick(a, id, r, a_dt); break;
            }
        }
    }

    void ClearStrictOrdersState() {
        g_orders.clear();
        StrictKit::TrailClear();
    }
}
