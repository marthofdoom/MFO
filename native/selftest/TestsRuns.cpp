// selftest/TestsRuns.cpp -- the movement runs that ship switched OFF (Docs/research/2026-12/movement-plan.md slice F2; Docs/SELFTEST.md).
// run.backoff / run.flee / run.hide / run.step / run.ground / run.bash. Each opens its own [Debug] road (bIausHideRoad,
// bIausGroundRoad, bIausBashRoad) for THE FOLLOWER UNDER TEST ALONE (DevRoadOpen; the switch itself is never written), makes the need true with a lent kit and the runner's spawned foe, and judges the
// PRODUCTION path: the IAUS picks the move, Concealment / apmf/Disengage / GroundApproach / CombatMove drive it, and tell this file what
// they did through SelfTest::RunNote (dev-only hooks; nothing is copied). The road closes with the watch on EVERY end of the run.
//
// HOW THE IAUS RUNS UNDER EXCLUSIVE MODE: the follower has one inert temp row (= exclusive: own rows, logistics, engage-on-sight gated,
// and the foe gets the runner's finite health lend). For him the IAUS is served anyway (IausFamilyMask), with the posture layer and the
// tested families only; every other action is passed over, so the engine's own combat AI does the fighting.
// QUIET tests: no other test runs beside one. Other followers in that fight do not see the road.
//
// The verdict is selftest/StrictJudge.h JudgeRun (harness-tabled). A speed is always printed with the movement state it was sampled in.
//
// THREADS: step / teardown / RunsTick are WORKER; RunNote and IausFamilyMask are any thread. g_wmx is a LEAF lock (no engine call and no
// other lock under it).

#include "selftest/SelfTest_internal.h"
#include "selftest/StrictJudge.h"
#include "Concealment.h"
#include "APMF_API.h"
#include "Config.h"
#include "EngineOps.h"
#include "Followers.h"
#include "Loadout.h"
#include "Vocabulary.h"
#include "apmf/APMFBridge.h"
#include "classes/Classes.h"
#include "iaus/kernel/KTypes.h"   // Iaus::Family: the family mask's bits

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <format>
#include <mutex>
#include <optional>
#include <unordered_map>

namespace MFO::SelfTest {

    namespace {
        using namespace StrictKit;
        using Iaus::Family;

        // TO RETUNE: here.
        struct Tuning {
            float hurtPct = 80.0f;       // flee / ground: his Health taken for the run (essential / protected followers only)
            float pickWait = 45.0f;      // this long in the fight with no pick = the verdict
            float stepPickWait = 75.0f;  // run.step: its pick waits for the hide run, the hold and a disengage cooldown first
            float aggroEvery = 3.0f;     // before the drive starts, a foe that targets somebody else is started on him again
            float unequipEvery = 3.0f;   // run.backoff: a weapon still in his right hand is asked off again
            float fightWait = 20.0f;     // no fight for this long = RETRY
            float settle = 1.5f;         // after the run's end: the deny release is waited for
            float stepMoved = 10.0f;     // a position this far from the start is the first real step
            float ranTravel = 150.0f;    // a flee that ended "healed past" ran at least this far; a back-off / flee out of time gained this from the foe
            float gaveGround = 100.0f;   // run.ground: the distance gained from where the foe stood at the start
            float facingDeg = 60.0f;     // "facing" = within this of the foe / of his travel
            int   noCoverSearches = 5;   // run.hide / run.step: this many searches and no run = the verdict (no hiding place here, or a broken search)
            int   bashRefusals = 3;      // run.bash: this many refused / failed asks and no bash = FAIL
        };
        inline constexpr Tuning kR{};

        constexpr RE::FormID kFirebolt = 0x00012FD0;   // Skyrim.esm SPEL Firebolt (tools/esp_inspect.py --list SPEL, 2026-12-21)

        constexpr std::uint64_t Bit(Family f) { return 1ull << static_cast<int>(f); }

        using Road = DevRoad;

        // One row per test: to add one, add a row (and its class / kit in FixRun / StepRun).
        enum class Which { BackOff, Flee, Hide, Step, Ground, Bash };
        struct Test {
            Which         which;
            const char*   id;
            const char*   road;       // the name RunNote uses for it
            Road          sw;
            std::uint64_t families;   // the posture layer is always served
            const char*   cls;        // temp class slug; nullptr = classes OFF for him
            bool          hurt, deny, needsClass;
            const char*   needs;
            bool          order = false;   // the same run with the run-order road open for him too (bIausRunOrderRoad)
        };
        const std::array<Test, 9> kTests{ {
            { Which::BackOff, "run.backoff", "back-off", Road::Hide, Bit(Family::BackOff) | Bit(Family::CastOffense), "mage", false, false, true,
              "(any follower, any place) Firebolt and the mage class are lent; a melee foe inside the spell's minimum range" },
            { Which::Flee, "run.flee", "flee", Road::Hide, Bit(Family::Disengage), nullptr, true, true, false,
              "(an essential or protected follower, any place) classes OFF; he is hurt and fights a foe: the flee run" },
            { Which::Hide, "run.hide", "hide", Road::Hide, Bit(Family::Disengage), "thief", false, true, true,
              "(any follower, any place with cover) the thief class is lent; a foe has found him: the hide run" },
            { Which::Step, "run.step", "step", Road::Hide, Bit(Family::Disengage) | Bit(Family::Step) | Bit(Family::Sneak), "thief", false, true, true,
              "(any follower, any place with cover) the thief class is lent; hidden after the hide run, he steps toward the foe" },
            { Which::Ground, "run.ground", "ground", Road::Ground, Bit(Family::GiveGround), "archer", true, false, false,
              "(an essential or protected follower, any place) a bow is lent; hurt, a melee foe on him: he gives ground" },
            { Which::Bash, "run.bash", "bash", Road::Bash, Bit(Family::Bash), "warrior", false, false, false,
              "(any follower, any place) a one-hander is lent; a melee foe in reach: a bash" },
            { Which::BackOff, "run.backoff_order", "back-off", Road::Hide, Bit(Family::BackOff) | Bit(Family::CastOffense), "mage", false, false, true,
              "(any follower, any place) run.backoff with the run as a strict order (bIausRunOrderRoad open for him alone)", true },
            { Which::Flee, "run.flee_order", "flee", Road::Hide, Bit(Family::Disengage), nullptr, true, true, false,
              "(an essential or protected follower, any place) run.flee with the run as a strict order (bIausRunOrderRoad open for him alone)", true },
            { Which::Hide, "run.hide_order", "hide", Road::Hide, Bit(Family::Disengage), "thief", false, true, true,
              "(any follower, any place with cover) run.hide with the run as a strict order (bIausRunOrderRoad open for him alone)", true },
        } };

        // What the production path said and what the tick saw. Under g_wmx.
        struct Watch {
            const Test* test = nullptr;
            // told by the roads (RunNote)
            int         offered = 0, picked = 0, refused = 0, picks = 0, noPoint = 0, brokenPicks = 0, bashFails = 0;
            bool        anyStarted = false;   // any road's drive (run.step: the hide before the step): no more re-engaging after it
            int         passing = 0;          // run.bash: refusals that pass by themselves (not counted in bashFails)
            bool        started = false, arrivedEv = false, ended = false, failure = false, denyFiled = false, denyReleased = false;
            std::uint32_t pendingDeny = 0, deny = 0;
            std::string lastRefusal, lastPick, endWhy, denyWhat;
            // the tick's samples (from the start to the end of the run)
            float t = 0.0f, startAt = -1.0f, endAt = -1.0f, arriveAt = -1.0f, denyAt = -1.0f, firstStep = -1.0f;
            bool  have = false, denyLive = false;
            bool  orderSeen = false;   // an _order test: a strict order stood on him during the run
            RE::NiPoint3 startPos{}, endPos{}, arrivePos{}, prev{};
            bool         havePoint = false;   // the drive's point (back-off, flee, hide, step) and how near he came to it (2D)
            RE::NiPoint3 point{};
            float        startD = 0.0f, bestD = 0.0f;
            bool         haveFoeAt = false;
            RE::NiPoint3 foeAt{};   // where the foe stood when the drive started
            struct Gait { float sec = 0.0f, dist = 0.0f; };
            std::map<std::string, Gait> gait;
            float runSec = 0.0f, faceFoeSec = 0.0f, faceTravelSec = 0.0f, travelSec = 0.0f, backSec = 0.0f, sideSec = 0.0f;
            AttackSampler atk;
            int   attacksRun = 0, shotsRun = 0, attacksDeny = 0;
        };

        std::mutex                             g_wmx;
        std::unordered_map<RE::FormID, Watch>  g_watch;      // g_wmx
        std::atomic<int>                       g_watches{ 0 };   // the fast "nobody is watched" answer for the scan
        // WORKER only: the run's own state outside the watch.
        struct RunState {
            float fightT = 0.0f, noFightT = 0.0f, sinceEnd = 0.0f, aggroT = 0.0f, unequipT = kR.unequipEvery;
            RE::FormID foe = 0, stowed = 0;   // stowed: the first weapon run.backoff took out of his right hand (given back at teardown)
            bool classed = false;
            bool bolted = false, boltWasLeft = false;   // run.backoff put Firebolt in his right hand / it was in his left when the run began
            std::string why, hands;
        };
        std::unordered_map<RE::FormID, RunState> g_rstate;

        void Note(Watch& w, RunEv ev, std::string_view road, std::string_view text, bool flag, std::uint32_t handle,
                  const RE::NiPoint3* point) {
            // run.step needs him sneaking first, which only a hide run gives: until one starts, the hide's searches are its own.
            const bool mine = road == w.test->road || (w.test->which == Which::Step && ev == RunEv::Pick && road == "hide" && !w.anyStarted);
            const bool drive = road == "drive";
            if (ev == RunEv::Started) w.anyStarted = true;
            switch (ev) {
            case RunEv::DenyFiled: w.pendingDeny = handle; w.denyWhat = std::string(text); return;   // filed just before the run's Started
            case RunEv::DenyReleased:
                if (w.denyFiled && handle == w.deny) w.denyReleased = true;
                return;
            case RunEv::Arrived:
                if (w.started && !w.ended && !w.arrivedEv) { w.arrivedEv = true; w.arriveAt = w.t; }
                return;
            default: break;
            }
            if (!mine && !(drive && ev == RunEv::Ended)) {
                if (ev == RunEv::Started) w.pendingDeny = 0;   // another run's deny
                return;
            }
            switch (ev) {
            case RunEv::Offered: ++w.offered; break;
            case RunEv::Fired:   ++w.picked; break;
            case RunEv::Refused:
                w.lastRefusal = std::string(text);
                // a bash not asked for a passing reason (mid swing, or just after a busy refusal): not a pick that failed to drive
                if (w.test->which == Which::Bash && Judge::BashAskPasses(text)) { ++w.passing; break; }
                ++w.picked;
                ++w.refused;
                break;
            case RunEv::Pick:    ++w.picks; if (handle) ++w.brokenPicks; else if (flag) ++w.noPoint; w.lastPick = std::string(text); break;
            case RunEv::Started:
                if (w.ended) break;   // the first run is the judged one
                w.started = true;
                if (point && !w.havePoint) { w.havePoint = true; w.point = *point; }
                if (w.startAt < 0.0f) w.startAt = w.t;
                if (w.test->deny && w.pendingDeny) { w.denyFiled = true; w.deny = w.pendingDeny; w.denyAt = w.t; }
                w.pendingDeny = 0;
                break;
            case RunEv::Ended:
                if (!w.started || w.ended) break;
                w.ended   = true;
                w.failure = flag && !Judge::EndSaysNothing(text);
                w.endWhy  = std::string(text);
                w.endAt   = w.t;
                break;
            case RunEv::BashOutcome:
                if (!w.started || w.ended) break;
                w.endWhy = std::string(text);
                if (flag) {   // handle = Harbinger's why code
                    if (handle == APMF_API::kCombatMoveWhy_Busy || handle == APMF_API::kCombatMoveWhy_NotAttackReady) ++w.passing;
                    else ++w.bashFails;
                    w.lastRefusal = w.endWhy;
                }
                else { w.ended = true; w.endAt = w.t; }
                break;
            default: break;
            }
        }

        float Gain(const Watch& w) {
            return w.ended && w.haveFoeAt ? w.endPos.GetDistance(w.foeAt) - w.startPos.GetDistance(w.foeAt) : 0.0f;
        }

        Judge::RunVerdict Judged(const Watch& w) {
            Judge::RunFacts f;
            f.picked  = w.picked > 0 || w.started;
            f.started = w.started;
            f.ended   = w.ended;
            f.failure = w.failure;
            const float travel = w.ended ? w.startPos.GetDistance(w.endPos) : 0.0f;
            switch (w.test->which) {
            case Which::Bash:   f.arrived = true; break;
            case Which::Ground: f.arrived = Judge::GroundGave(w.endWhy, Gain(w), kR.gaveGround); break;
            default: {
                const bool loose = w.test->which == Which::BackOff || w.test->which == Which::Flee;
                const bool gave  = Judge::ArrivedLoosely(loose, w.endWhy, Gain(w), kR.ranTravel);
                if (gave) f.failure = false;
                f.arrived = gave || Judge::RunArrived(w.arrivedEv, w.endWhy, w.test->which == Which::Hide, w.test->which == Which::Flee, travel, kR.ranTravel);
                break;
            }
            }
            f.near      = w.havePoint && w.have && Calc::RoughlyThere(w.firstStep >= 0.0f, w.startD, w.bestD);
            f.outOfTime = Judge::OutOfTime(w.endWhy) && Judge::Carried(w.startD, w.bestD);
            f.onlyPassingRefusals = w.test->which == Which::Bash && Judge::BashUnjudged(w.passing, w.bashFails, w.picked, kR.bashRefusals);
            f.denyExpected     = w.test->deny;
            f.denyFiled        = w.denyFiled;
            f.denyLive         = w.denyLive;
            f.denyReleased     = w.denyReleased;
            f.attacksUnderDeny = w.attacksDeny;
            return Judge::JudgeRun(f);
        }

        // The searches of a hide (or of the hide a step waits for) while no run ever started: no cover here, or a search that does not work.
        Judge::Search Searches(const Watch& w) {
            if ((w.test->which != Which::Hide && w.test->which != Which::Step) || w.started || w.anyStarted) return Judge::Search::On;
            return Judge::JudgeSearches(w.picks, w.noPoint, w.brokenPicks, kR.noCoverSearches);
        }

        Step Finish(RE::FormID a_id, const Watch& w, RunState& rs) {
            auto        v      = Judged(w);
            if (w.test->order && v.v == Judge::Run::Pass && !w.orderSeen)
                v = { Judge::Run::Retry, "the run passed on the plain claim: no strict order ever stood on him, so the order road is not judged" };
            const auto  search = Searches(w);
            if (search == Judge::Search::Broken) v = { Judge::Run::Fail, "no hide search ever had a point to test: the search is broken" };
            const float ran    = w.started ? (w.ended ? w.endAt : w.t) - w.startAt : 0.0f;
            const float travel = w.ended ? w.startPos.GetDistance(w.endPos) : 0.0f;
            std::string speeds;
            for (const auto& [name, g] : w.gait)
                if (g.sec > 0.3f) speeds += std::format(" {} {:.0f}u/s over {:.1f}s;", name, g.dist / g.sec, g.sec);
            const auto pct = [](float a, float b) { return b > 0.0f ? 100.0f * a / b : 0.0f; };
            const auto ev  = std::format(
                "offered {}, picked {}, refused {}{}; picks {} (no point {}, broken {}){}; {} after {:.1f}s, ran {:.1f}s, {} ({:.0f}u from the start), end: {}; "
                "speed:{}; facing the foe {:.0f}%, facing his travel {:.0f}% of the moving time (moving back {:.0f}%, sideways {:.0f}%); attacks begun {} shots {}; "
                "deny {}{}; {}",
                w.offered, w.picked, w.refused, w.lastRefusal.empty() ? std::string{} : " (last: " + w.lastRefusal + ")", w.picks, w.noPoint, w.brokenPicks,
                w.lastPick.empty() ? std::string{} : " last: " + w.lastPick, w.started ? "STARTED" : "not started", std::max(0.0f, w.startAt), ran,
                w.arrivedEv ? "ARRIVED" : "no arrival line", travel, w.endWhy.empty() ? "none" : w.endWhy, speeds.empty() ? " none" : speeds,
                pct(w.faceFoeSec, w.runSec), pct(w.faceTravelSec, w.travelSec), pct(w.backSec, w.travelSec), pct(w.sideSec, w.travelSec), w.attacksRun, w.shotsRun,
                !w.test->deny ? "none for this run" : std::format("{} ({}), live {}, released {}", w.denyFiled ? "filed" : "NOT filed", w.denyWhat,
                                                                  w.denyLive ? "seen" : "NEVER seen", w.denyReleased ? "yes" : "NO"),
                w.test->deny ? std::format(", attacks begun under it {}", w.attacksDeny) : std::string{}, rs.hands);
            const auto more = w.test->which == Which::Ground ? std::format("; gained {:.0f}u from where the foe stood", Gain(w))
                              : w.test->which == Which::Bash ? std::format("; passing refusals {}, others {}", w.passing, w.bashFails)
                              : w.havePoint && w.have ? std::format("; its point {:.0f}u from where he set off, nearest {:.0f}u (near = {:.0f}u)", w.startD, w.bestD, Calc::kNearU)
                                                      : std::string{};
            if (w.started) {
                if (w.firstStep >= 0.0f) Residue("startDelay", w.firstStep, 1);
                if (w.arrivedEv) {
                    Residue("arriveSec", w.arriveAt - w.startAt, 1);
                    Residue("arriveDist", w.startPos.GetDistance(w.arrivePos), 1);
                }
                for (const auto& [name, g] : w.gait)
                    if (g.sec > 0.3f) Residue(std::format("runSpeed.{}", w.test->road).c_str(), g.dist / g.sec, 1, name.c_str());
            }
            const char* word = v.v == Judge::Run::Pass ? "PASS" : v.v == Judge::Run::Fail ? "FAIL" : "RETRY";
            spdlog::info("[run] RESULT {} {:08X}: {}{}{} | {}{}", w.test->id, a_id, word, v.why[0] ? " -- " : "", v.why, ev, more);
            if (v.v == Judge::Run::Pass) return Step::Pass(ev + more);
            const auto said = std::string(v.why) + " | " + ev + more;
            if (v.v == Judge::Run::Fail) return Step::Fail(said);
            if (search == Judge::Search::NoCover) return Step::Blocked(std::format("no hiding place here ({} searches, none found one) | ", w.noPoint) + said);
            return w.noPoint && !w.started ? Step::RetryCant("no point for the run here: " + said) : Step::Retry(said);
        }

        std::optional<Watch> Copy(RE::FormID a_id) {
            std::lock_guard lk(g_wmx);
            const auto it = g_watch.find(a_id);
            return it == g_watch.end() ? std::nullopt : std::optional<Watch>(it->second);
        }

        const char* Unserved(Which a_w) {
            switch (a_w) {
            case Which::Ground: return APMFBridge::GroundStepSupported() ? nullptr : "Harbinger is absent or older than ABI 39 (no give-ground road)";
            case Which::Bash:   return APMFBridge::CombatMoveSupported() ? nullptr : "Harbinger is absent or older than ABI 38 (no bash road)";
            default:            return APMFBridge::DisengageSupported() ? nullptr : "Harbinger is absent or older than ABI 39 (no disengage run)";
            }
        }

        // His own hand casters are doing something (the states cast/Hands.cpp counts as a cast).
        bool Casting(RE::Actor* a_actor) {
            for (const auto src : { RE::MagicSystem::CastingSource::kLeftHand, RE::MagicSystem::CastingSource::kRightHand }) {
                const auto* mc = a_actor->GetMagicCaster(src);
                if (!mc) continue;
                const auto st = mc->state.get();
                if (st != RE::MagicCaster::State::kNone && st != RE::MagicCaster::State::kUnk08 && st != RE::MagicCaster::State::kUnk09) return true;
            }
            return false;
        }

        // The first step call of a run: the class and the watch (which opens the road for him alone, DevRoadOpen).
        std::optional<Step> Begin(Ctx& c, const Test& t, RunState& rs) {
            if (const char* why = Unserved(t.which)) return Step::Blocked(why);
            if (t.order)
                if (const char* unserved = APMFBridge::MoveOrderUnservedWhy()) return Step::Blocked(unserved);
            std::string why;
            if (t.cls) {
                if ((!rs.classed || !ApplyClass(c.id, t.cls, 5, false, why)) && t.needsClass)
                    return Step::RetryCant(std::format("the test needs the {} class and it could not be applied ({})", t.cls,
                                                       why.empty() ? "the class add-on is absent or read-only" : why));
            } else if (Classes::GetEquipped(c.id) != Classes::kNoClass) {
                if (!Classes::ClearEquipped(c.id)) return Step::RetryCant("classes could not be switched OFF for him (read-only class record)");
                Followers::RepublishActiveMirror();
            }
            if (t.which == Which::BackOff) {
                auto* bolt     = RE::TESForm::LookupByID<RE::SpellItem>(VanillaForm(kFirebolt));
                rs.boltWasLeft = bolt && c.follower->GetEquippedObject(true) == bolt;
            }
            c.s->b[0] = true;
            {
                std::lock_guard lk(g_wmx);
                auto& w = g_watch[c.id];
                w       = Watch{};
                w.test  = &t;
                g_watches.store(static_cast<int>(g_watch.size()));
            }
            spdlog::info("[run] {} {:08X} '{}': road open for him alone, {}", t.id, c.id, c.follower->GetName() ? c.follower->GetName() : "?",
                         t.cls ? t.cls : "classes OFF");
            return std::nullopt;
        }

        // The non-staff weapon in his right hand, or nullptr (fists and staves do not stop the back-off).
        RE::TESObjectWEAP* RightWeapon(RE::Actor* a_actor) {
            auto* o = a_actor->GetEquippedObject(false);
            auto* w = o ? o->As<RE::TESObjectWEAP>() : nullptr;
            return w && !w->IsStaff() && !w->IsHandToHandMelee() ? w : nullptr;
        }

        Step StepRun(Ctx& c, int a_test) {
            const auto& t  = kTests[a_test];
            auto&       rs = g_rstate[c.id];
            if (!c.s->b[0]) {
                if (auto done = Begin(c, t, rs)) return *done;
            }
            if (IntruderSeen(c.id, c.token)) {   // an outside actor broke into the fight: nothing this run saw is the test's own
                const auto why = "an outside actor broke into the fight: " + IntruderNote(c.id);
                spdlog::info("[run] RESULT {} {:08X}: RETRY -- {}", t.id, c.id, why);
                return Step::Retry(why);
            }
            rs.foe   = c.hostile ? c.hostile->GetFormID() : 0;
            rs.hands = Hands(c.follower);
            const auto w = Copy(c.id);
            if (!w) return Step::Retry("the run's watch is gone");
            if (w->ended) {
                rs.sinceEnd += 0.5f;
                return rs.sinceEnd >= kR.settle ? Finish(c.id, *w, rs) : Step::Continue();
            }
            if (t.which == Which::Bash && w->bashFails >= kR.bashRefusals) {
                Watch done   = *w;
                done.ended   = true;
                done.failure = true;
                done.endAt   = done.t;
                return Finish(c.id, done, rs);
            }
            // Until a drive starts, the foe is kept on him (in a party it often goes to somebody else). Never after: a hide must be able to lose it.
            if (!w->anyStarted && c.hostile) {
                const auto target = c.hostile->GetActorRuntimeData().currentCombatTarget.get();
                if (target && target->GetFormID() == c.id) rs.aggroT = 0.0f;
                else if ((rs.aggroT += 0.5f) >= kR.aggroEvery) { rs.aggroT = 0.0f; PostAggro(rs.foe, c.id); }
            }
            if (!c.hostile || !APMFBridge::InCombat(c.follower)) {
                rs.noFightT += 0.5f;
                if (rs.noFightT <= kR.fightWait) return Step::Continue();
                return w->started ? Finish(c.id, *w, rs) : Step::Retry("no fight (the foe is blocked, dead, or never engaged him)");
            }
            rs.noFightT = 0.0f;
            if (Searches(*w) != Judge::Search::On) return Finish(c.id, *w, rs);
            // run.bash: "started" is only the request filed, so its wait runs until an outcome ends it.
            const float pickWait = t.which == Which::Step ? kR.stepPickWait : kR.pickWait;
            auto* held = t.which == Which::BackOff && !w->started ? RightWeapon(c.follower) : nullptr;
            if ((!w->started || t.which == Which::Bash) && (rs.fightT += 0.5f) > pickWait) {
                if (held && !w->picked) {
                    const auto why = std::format("a weapon stays in his right hand ('{}'): no back-off is generated with it", held->GetName() ? held->GetName() : "?");
                    spdlog::info("[run] RESULT {} {:08X}: RETRY -- {} | {}", t.id, c.id, why, rs.hands);
                    return Step::RetryCant(why);
                }
                return Finish(c.id, *w, rs);
            }
            // A weapon in the right hand reads as the melee / bow posture (no back-off candidate) and sends the lent cast LEFT, so nothing
            // else ever takes it out. Asked off (posted by EngineOps), rate limited, within pickWait; teardown gives the first one back.
            // With the weapon off his hands are empty and give no spell range (no back-off need), so Firebolt goes in the right one behind it.
            auto* bolt = t.which == Which::BackOff && !w->started ? RE::TESForm::LookupByID<RE::SpellItem>(VanillaForm(kFirebolt)) : nullptr;
            const bool boltDue = bolt && rs.stowed && c.follower->GetEquippedObject(false) != bolt;
            // never while he is casting: a re-equip interrupts his own cast (field 12-22, Firebolt cut in state Casting)
            if ((held || boltDue) && (rs.unequipT += 0.5f) >= kR.unequipEvery && !Casting(c.follower)) {
                rs.unequipT = 0.0f;
                if (held) {
                    if (!rs.stowed) rs.stowed = held->GetFormID();
                    spdlog::info("[run] {} {:08X}: taking '{}' out of his right hand for the run", t.id, c.id, held->GetName() ? held->GetName() : "?");
                    EngineOps::Unequip(c.follower, held);
                }
                if (bolt) {
                    rs.bolted = true;
                    spdlog::info("[run] {} {:08X}: putting Firebolt in his right hand for the run", t.id, c.id);
                    EngineOps::EquipSpell(c.follower, bolt, Loadout::RightHandSlot());
                }
            }
            c.s->note = std::format("offered {}, picked {}, started {}", w->offered, w->picked, w->started);
            return Step::Continue();
        }

        Step TimeoutRun(Ctx& c, int) {
            const auto w  = Copy(c.id);
            const auto it = g_rstate.find(c.id);
            if (!w || it == g_rstate.end()) return Step::Retry("timeout before it began");
            return Finish(c.id, *w, it->second);
        }

        const char* PreRun(Ctx& c, const Test& t) {
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (c.seenFor < 5.0f) return "5 s in the party";
            if (!c.follower->Is3DLoaded()) return "the follower loaded";
            if (c.inCombat || !pc || pc->IsInCombat()) return "out of combat";
            if (c.follower->IsOnMount()) return "the follower on foot";
            if (pc->GetPosition().GetDistance(c.follower->GetPosition()) > kPlan.startNear) return "the player near the follower";
            if (!Config::g_iausAvailable.load()) return "the IAUS available (bIausAvailable)";
            if (t.hurt && !c.follower->IsEssential() && !c.follower->IsProtected()) return "an essential or protected follower (the test hurts him)";
            return nullptr;
        }

        void FixRun(Ctx& c, FixtureRequest& q, int a_test) {
            const auto& t  = kTests[a_test];
            auto&       rs = g_rstate[c.id];
            rs             = RunState{};
            TempRow inert;   // never read (the IAUS serves him); it is what makes the run exclusive
            inert.cond = Vocab::kCondFoeAny;
            inert.act  = Vocab::kActWait;
            q.rows.push_back(inert);
            switch (t.which) {
            case Which::BackOff:
                q.spells.push_back(VanillaForm(kFirebolt));
                q.magickaLendCover.push_back(VanillaForm(kFirebolt));
                q.fillMagicka = true;
                break;
            case Which::Hide:
            case Which::Step:
            case Which::Bash:
            case Which::Flee:
            case Which::Ground: {
                FixtureRequest kit;   // the strict rows' kit: the items only (their rows are never read here)
                LendWho(t.which == Which::Ground ? Who::Bow : Who::Melee, c.follower, kit);
                q.items = kit.items;
                break;
            }
            }
            rs.classed        = Classes::Writable();
            q.cls.snapshot    = rs.classed;
            q.spawn.on        = true;
            q.spawn.baseLocal = kMelee;
            q.spawn.hurtPct   = t.hurt ? kR.hurtPct : 0.0f;
            q.spawn.respawns  = 1;
        }

        // EVERY end of a run: the road back, the drives released, the watch forgotten. Idempotent.
        void TeardownRun(RE::FormID a_id, Scratch& s, int a_test) {
            const auto& t = kTests[a_test];
            {
                std::lock_guard lk(g_wmx);
                g_watch.erase(a_id);
                g_watches.store(static_cast<int>(g_watch.size()));
            }
            if (const auto it = g_rstate.find(a_id); it != g_rstate.end() && it->second.stowed && !WorldReplacing()) {
                auto* actor  = RE::TESForm::LookupByID<RE::Actor>(a_id);
                auto* weapon = RE::TESForm::LookupByID<RE::TESObjectWEAP>(it->second.stowed);
                if (actor && it->second.bolted) {   // the run's own Firebolt first; a deselect names a spell, not a hand, so his left one goes back
                    if (auto* bolt = RE::TESForm::LookupByID<RE::SpellItem>(VanillaForm(kFirebolt))) {
                        EngineOps::DeselectSpell(actor, bolt);
                        if (it->second.boltWasLeft) EngineOps::EquipSpell(actor, bolt, Loadout::LeftHandSlot());
                    }
                }
                if (actor && weapon) EngineOps::Equip(actor, weapon);   // never on the load path: the save being loaded has its own equipment
            }
            g_rstate.erase(a_id);
            if (!s.b[0]) return;
            s.b[0] = false;   // the road closed with the watch above
            Concealment::Release(a_id, "self-test over");
            APMFBridge::ReleaseGroundStep(a_id, "self-test over");
        }

        template <int I> const char* Pre(Ctx& c) { return PreRun(c, kTests[I]); }
        template <int I> void Fix(Ctx& c, FixtureRequest& q) { FixRun(c, q, I); }
        template <int I> Step Stp(Ctx& c) { return StepRun(c, I); }
        template <int I> Step Tmo(Ctx& c) { return TimeoutRun(c, I); }
        template <int I> void Down(RE::FormID a_id, Scratch& s) { TeardownRun(a_id, s, I); }
        template <int... I> void RegisterEach(std::integer_sequence<int, I...>) {
            (Register({ kTests[I].id, "movement-plan F2", kTests[I].needs, 120.0f, &Pre<I>, &Fix<I>, &Stp<I>, &Tmo<I>, &Down<I>, /*quiet=*/true }), ...);
        }
    }

    bool DevRoadOpen(RE::FormID a_follower, DevRoad a_road) {
        if (g_watches.load(std::memory_order_relaxed) == 0) return false;
        std::lock_guard lk(g_wmx);
        const auto it = g_watch.find(a_follower);
        return it != g_watch.end() && (it->second.test->sw == a_road || (a_road == DevRoad::RunOrder && it->second.test->order));
    }

    std::uint64_t IausFamilyMask(RE::FormID a_follower) {
        if (g_watches.load(std::memory_order_relaxed) == 0) return 0;
        std::lock_guard lk(g_wmx);
        const auto it = g_watch.find(a_follower);
        return it == g_watch.end() ? 0 : it->second.test->families | Bit(Family::Posture);
    }

    void RunNote(RE::FormID a_follower, RunEv a_ev, const char* a_road, std::string_view a_text, bool a_flag, std::uint32_t a_handle,
                 const RE::NiPoint3* a_point) {
        if (g_watches.load(std::memory_order_relaxed) == 0) return;
        std::lock_guard lk(g_wmx);
        const auto it = g_watch.find(a_follower);
        if (it != g_watch.end()) Note(it->second, a_ev, a_road, a_text, a_flag, a_handle, a_point);
    }

    void RegisterRuns() { RegisterEach(std::make_integer_sequence<int, static_cast<int>(kTests.size())>{}); }

    void RunsTick(float a_dt) {
        for (const auto& [id, rs] : g_rstate) {
            auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
            const auto* as = a ? a->AsActorState() : nullptr;
            if (!as || !a->Is3DLoaded()) continue;
            auto* foe = rs.foe ? RE::TESForm::LookupByID<RE::Actor>(rs.foe) : nullptr;
            std::uint32_t deny = 0;
            {
                std::lock_guard lk(g_wmx);
                if (const auto it = g_watch.find(id); it != g_watch.end() && !it->second.denyReleased) deny = it->second.deny;
            }
            const bool  live = deny && APMFBridge::DevClaimLive(deny);   // no lock held across a Harbinger call
            const bool  ordered = APMFBridge::MoveOrderStands(id);
            const auto  p    = a->GetPosition();
            const auto  gait = GaitName(a);
            const int   at   = static_cast<int>(as->GetAttackState());
            const auto& st   = as->actorState1;
            std::lock_guard lk(g_wmx);
            const auto it = g_watch.find(id);
            if (it == g_watch.end()) continue;
            auto& w = it->second;
            w.t += a_dt;
            w.denyLive = w.denyLive || live;
            w.orderSeen = w.orderSeen || (ordered && w.started && !w.ended);
            const int shots0 = w.atk.shots;
            const auto e     = w.atk.Sample(at);
            if (!w.started) { w.prev = p; continue; }
            if (!w.have) {
                w.have = true;
                w.startPos = w.endPos = w.prev = p;
                if (foe) { w.haveFoeAt = true; w.foeAt = foe->GetPosition(); }
                if (w.havePoint) w.startD = w.bestD = std::hypot(p.x - w.point.x, p.y - w.point.y);
            }
            if (w.denyFiled && !w.denyReleased && w.t - w.denyAt > 0.5f && e.attackStart) ++w.attacksDeny;
            if (w.ended) continue;
            w.endPos = p;
            if (w.havePoint) w.bestD = std::min(w.bestD, std::hypot(p.x - w.point.x, p.y - w.point.y));
            if (w.arrivedEv && w.arrivePos == RE::NiPoint3{}) w.arrivePos = p;
            if (e.attackStart) ++w.attacksRun;
            w.shotsRun += w.atk.shots - shots0;
            if (w.firstStep < 0.0f && p.GetDistance(w.startPos) > kR.stepMoved) w.firstStep = w.t - w.startAt;
            const float dx = p.x - w.prev.x, dy = p.y - w.prev.y;
            const float step = std::hypot(dx, dy);
            w.prev = p;
            w.runSec += a_dt;
            const float hx = std::sin(a->GetAngleZ()), hy = std::cos(a->GetAngleZ());
            const float want = std::cos(kR.facingDeg * 0.01745329f);
            if (foe) {
                const float fx = foe->GetPosition().x - p.x, fy = foe->GetPosition().y - p.y, n = std::hypot(fx, fy);
                if (n > 1.0f && (hx * fx + hy * fy) / n >= want) w.faceFoeSec += a_dt;
            }
            if (a_dt > 0.0f && step / a_dt > 20.0f) {   // moving
                auto& g = w.gait[gait];
                g.sec += a_dt;
                g.dist += step;
                w.travelSec += a_dt;
                if ((hx * dx + hy * dy) / step >= want) w.faceTravelSec += a_dt;
                if (st.movingBack) w.backSec += a_dt;
                if (st.movingLeft || st.movingRight) w.sideSec += a_dt;
            }
        }
    }

    void ClearRunsState() {
        g_rstate.clear();
        std::lock_guard lk(g_wmx);
        g_watch.clear();
        g_watches.store(0);
    }
}
