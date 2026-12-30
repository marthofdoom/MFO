#pragma once
// INTERNAL to native/selftest/ (Runner.cpp, Fixtures.cpp, Record.cpp, Tests.cpp). Never include it
// from another subsystem: use selftest/SelfTest.h. Compiled only with MFO_DEV_SELFTEST.
#ifndef MFO_DEV_SELFTEST
#error "selftest/ is compiled only in a dev build (CMake -DMFO_DEV_SELFTEST=ON)"
#endif

#include "PCH.h"
#include "State.h"
#include "selftest/SelfTest.h"
#include "selftest/FixtureKinds.h"
#include "NavWalk.h"

#include <map>
#include <unordered_set>

namespace MFO::SelfTest {

    // ── THE TEST REGISTRY (data-driven; Docs/SELFTEST.md "Adding a test") ────────────────────────
    // A test is one TestDef, registered by one Register() call in Tests.cpp's RegisterAll(). The
    // runner owns everything else: picking, fixtures, timeout, logging, persistence.

    enum class Verdict : std::uint8_t {
        Running,   // keep calling step()
        Pass,      // COMPLETE: logged, persisted, never run again
        Fail,      // COMPLETE: logged with the reason, persisted, never run again
        Retry,     // NOT complete: the situation ended before the test could judge (combat ended, the
                   // rule never needed to fire). Logged, fixtures removed, the test stays pending.
        Info,      // COMPLETE: a measurement with no pass/fail (the ally-buff strength). Logged INFO, persisted, never run again.
    };

    struct Step {
        Verdict     v = Verdict::Running;
        std::string evidence;
        bool        cannotRun = false;   // Retry only: the test cannot run HERE (magicka unreachable, no qualifying loadout, never fired). Log wording only since
                                         // 1214b: EVERY non-complete end counts toward the runner's attempt budget (Runner.cpp kAttemptCap), this flag or not
        bool        blocked = false;     // Retry only (Step::Blocked): an input of THIS game / load order the runner cannot supply (a Harbinger seat another
                                         // plugin took, an old ESP): the runner retires the test for the load at once ("BLOCKED", not persisted), no re-try
        static Step Continue() { return {}; }
        static Step Pass(std::string e) { return { Verdict::Pass, std::move(e) }; }
        static Step Fail(std::string e) { return { Verdict::Fail, std::move(e) }; }
        static Step Retry(std::string e) { return { Verdict::Retry, std::move(e) }; }
        static Step RetryCant(std::string e) { Step s{ Verdict::Retry, std::move(e) }; s.cannotRun = true; return s; }
        static Step Blocked(std::string e) { Step s{ Verdict::Retry, std::move(e) }; s.cannotRun = true; s.blocked = true; return s; }
        static Step Info(std::string e) { return { Verdict::Info, std::move(e) }; }
    };

    // Per-run scratch a test keeps between steps. Starts zeroed when the test is picked; the
    // precondition call that picks it fills it first (so step() sees what the precondition found).
    struct Scratch {
        double                  n[8]{};      // counters, start values, timestamps (seconds of run time)
        bool                    b[8]{};
        std::vector<RE::FormID> set[4];      // e.g. the heal / offense spells of the follower's rules
        std::string             note;
    };

    // ── SELF-SETUP (Docs/SELFTEST.md "Self-driving"): everything a run changes is recorded and put back ──────────
    // A gambit row the runner inserts at the FRONT of one of the follower's tables for the run (highest priority, so the
    // test's own situation wins; the player's rows keep their order below it). Removed by uid when the run ends.
    struct TempRow {
        Table         table = Table::Combat;
        std::string   cond;                // Vocab::kCond*
        std::string   act;                 // Vocab::kAct*
        float         condParam = 0.0f;
        RE::FormID    form = 0;            // the spell / item the action names
        std::uint8_t  subject = 0;         // Vocab::Subject ordinal
        std::uint8_t  summonCount = 1;     // Gambit::summonCount (86e3e89w7). A run row is never written to FLWR (IsRunRow)
    };
    // TEMPORARY CLASS STATE: snapshot = copy the follower's whole MCLS state before the run and restore it exactly at the end.
    // A test applies a class itself with ApplyClass() (Setup.cpp) any time after the snapshot.
    struct ClassSpec { bool snapshot = false; };
    // ONE weak hostile from Skyrim.esm (a list-agnostic base form) placed at a distance from the follower, set on him, deleted
    // at the end (and on any abort). hurtPct > 0 also damages the follower's Health by that percent of his max for the run.
    struct SpawnSpec {
        bool        on = false;
        RE::FormID  baseLocal = 0x000E4010;   // Skyrim.esm NPC_ EncMudcrabMedium (verified in the master, 2026-11-10)
        float       hurtPct = 0.0f;
        // foe.watch (TestsFoeWatch.cpp): count foes of that one base; natural = the runner starts the fight ONCE and never touches it again (no
        // restart, no respawn) and the test sets holdAliveHealth itself; onPlayer = placed around and started on the player.
        int         count = 1;
        bool        natural = false, onPlayer = false;
        // foe.probe (TestsFoeProbe.cpp), set together with natural: the one foe is steered through Harbinger (FoeProbe.cpp), so foe.watch's
        // sampler never sees him.
        bool        steered = false;
        int         respawns = 3;             // re-spawned when the hostile dies while the test still runs
        // exploit.weak (TestsExploit.cpp): the spawned foe's fire / frost resistance is SET to these (a temporary modifier, so the test does not lean on
        // any list's creature records). The foe is deleted at teardown.
        bool        setElements = false;
        float       resistFire = 0.0f, resistFrost = 0.0f;
        float       holdAliveHealth = 0.0f;   // Q2 (12-07): temporary Health modifier lent to the spawned foe so the party cannot end the fight before the verdict; 0 = none. SET BY THE RUNNER (HoldAliveHealthFor) for a run with temp rows, never by a test. The foe is deleted at teardown, so nothing is taken back.
    };
    // THE SUMMON RUN (86e3e89w7 S1, the summon.count_* tests). ONE at a time, globally (the GMST lift is process wide): the fixture
    // closure claims g_summonSlot and refuses (RETRY) while another run holds it. NOTHING here is persisted to any co-save:
    //   * liftTo2: when SummonLimitNow(follower, spell) < 2, GMST iMaxSummonedCreatures is raised IN MEMORY by the missing amount
    //     (main thread, the fixture closure), put back by the cleanup closure and by ClearAll (a load / revert). GMSTs are not in
    //     the save. A restore that did not take logs at ERROR.
    //   * manaKeepFull: the follower's Magicka DAMAGE is restored every step (main thread, posted). It adds nothing to his maximum
    //     itself; the summon tests also ask magickaLendCover (field 1214c), a ledger lend sized on the cost-parity price, taken back.
    //   * substrateOff: bSubstrateCasts switched OFF in memory for the run (never the INI) and put back, so the logistics summon
    //     takes the direct one-shot road under test (with it ON the follower's own AI casts through Harbinger, whose engine bound
    //     refuses a second same-spell summon until slice S2). Process wide, like the probe flags.
    //   * the cleanup closure DISPELS every effect of `spell` on the follower (the test's creatures) in the same closure that
    //     removes the lent spell, so no test creature outlives the run.
    struct SummonSpec {
        bool       on = false;
        RE::FormID spell = 0;
        bool       liftTo2 = false;
        bool       manaKeepFull = false;
        bool       substrateOff = false;
    };
    struct SummonRunSlot {   // g_mx
        std::uint32_t token = 0;          // 0 = free
        RE::FormID    follower = 0, spell = 0;
        bool          limitRead = false;
        int           limitBefore = 0, limitAfter = 0;
        bool          lifted = false;
        std::int32_t  gmstBefore = 0, gmstSet = 0;
    };
    inline SummonRunSlot g_summonSlot;    // g_mx

    // FINITE health lend for the spawned foe (marth 2026-12-07, replaces the 1,000,000 lend). Sized to the test window: the party's damage
    // against him over the whole timeout, with headroom, so he outlives the run but is not immortal. If he still dies, the runner's respawn
    // path (Runner.cpp, SpawnSpec::respawns) brings another. Tunables, one place:
    //   kHoldAliveDpsBudget  400 hp/s: the whole party (player + the other followers fight too; exclusive mode is per follower under test)
    //                        MEASURED 186-257 hp/s on a lone Mudcrab on 2026-12-07 (Deck, three carrier.pairs runs); 400 is the headroom over
    //                        that peak (a burst of spells or a dragonrend-class hit is absorbed by the floor below).
    //   kHoldAliveFloor      5000 hp: a minimum so a short test window still survives a burst.
    // Lent only when the run has temp rows (exclusive mode): a rows-less fight test (t2.block_hands) judges nothing about the foe and keeps
    // its natural foe, which may die and respawn.
    inline constexpr float kHoldAliveDpsBudget = 400.0f;
    inline constexpr float kHoldAliveFloor     = 5000.0f;
    inline float HoldAliveHealthFor(bool a_hasRows, float a_timeoutSec) {
        return a_hasRows ? std::max(kHoldAliveFloor, kHoldAliveDpsBudget * a_timeoutSec) : 0.0f;
    }
    // Log-only probe flags switched on IN MEMORY for the run (never the INI file) and put back.
    enum ProbeBit : unsigned { kProbeAim = 1u << 0, kProbeStorageMove = 1u << 1 };   // kProbeStorageMove: storage.chest_roundtrip (86e3t212u)

    // What a test needs present on the follower for its run. The runner adds only what is MISSING
    // and records exactly that in the fixture ledger (Fixtures.cpp).
    struct FixtureRequest {
        struct Item { RE::FormID form = 0; std::int32_t atLeast = 1; };
        std::vector<Item>       items;    // inventory objects: the runner tops the count up to atLeast
        std::vector<RE::FormID> spells;   // spells: taught only if the follower does not know them
        std::vector<TempRow>    rows;     // temporary gambit rows (inserted on the worker, removed by uid)
        ClassSpec               cls;
        SpawnSpec               spawn;
        unsigned                probes = 0;
        SummonSpec              summon;   // 86e3e89w7 S1
        // MAGICKA LENDS (M-C0; the same ledger kinds as feat/anim-test-carrier2's "lendp" / "lend"). > 0: his magicka is raised by this
        // much for the run, read back, recorded in the ledger, taken back at the end and swept on load. magickaLend is a PERMANENT
        // actor-value modifier (the engine builds a combat item only when GetPermanentActorValue(Magicka) >= the spell's real cost);
        // magickaLendTemp is a TEMPORARY one (he can afford the cast, the engine's item admission does not count it). fillMagicka:
        // his magicka damage is restored once, after the lends. All main thread.
        float                   magickaLend = 0.0f;
        float                   magickaLendTemp = 0.0f;
        bool                    fillMagicka = false;
        // magickaLendCover: spells his PERMANENT magicka must be able to pay. On the MAIN thread the runner reads each real cost
        // (CalculateMagickaCost(him)) and lends permanent magicka up to three casts or cost + max(30, 10%) (the carrier tests' margin),
        // whichever is more, minus what he has; taken back like any lend. For tests that cast a spell he can never afford on his own pool.
        std::vector<RE::FormID> magickaLendCover;
        float                   concLendSec = 0.0f;   // seconds of channel magickaLendCover covers; 0 = the runner's default
    };

    // Everything a test reads. Built by the runner on the WORKER each call (re-found, #2). Pure reads
    // only inside precondition / step (INVARIANTS #23): engine mutation is the runner's job (fixtures).
    struct Ctx {
        RE::Actor*                            follower = nullptr;
        RE::FormID                            id = 0;
        const FollowerState*                  state = nullptr;
        bool                                  inCombat = false;
        float                                 elapsed = 0.0f;   // unpaused run seconds since the drive began
        float                                 timeout = 0.0f;
        std::chrono::steady_clock::time_point startedAt{};      // wall clock of the drive start
        float                                 seenFor = 0.0f;   // unpaused seconds this follower has been
                                                                //   in the party this session
        Scratch*                              s = nullptr;
        RE::Actor*                            hostile = nullptr;   // the run's spawned hostile while it lives (re-found each call)
        int                                   respawnsLeft = 0;
        bool                                  spawnRun = false;
        bool                                  everInCombat = false;
        std::uint32_t                         token = 0;   // the run's fixture token (a mid-run fixture, PostMagickaLend, rides the run's ledger)
    };

    struct TestDef {
        const char* id = "";        // FROZEN once shipped in a dev build: it is the 'MFST' key (#10)
        const char* ref = "";       // ClickUp task / backlog id the test automates
        const char* needs = "";     // one line for the pending log: when the test can run
        float       timeoutSec = 120.0f;
        // nullptr = the test can start now. Otherwise the missing condition (static text). Called at
        // most once a second per follower while the test is pending.
        const char* (*precondition)(Ctx&) = nullptr;
        // Optional: what must be present for the run (only the missing part is added).
        void (*fixtures)(Ctx&, FixtureRequest&) = nullptr;
        // Called every 0.5 s of run time once the fixtures are in place.
        Step (*step)(Ctx&) = nullptr;
        // Optional: the verdict at timeout. nullptr = RETRY "no verdict within the timeout" (a timer alone is never a FAIL; since 1214b).
        // The timeout itself is REQUIRED: finite, > 0, <= Runner.cpp kMaxTimeoutSec, or Register() refuses the test.
        Step (*onTimeout)(Ctx&) = nullptr;
        // Optional: undo whatever the test changed OUTSIDE the runner's fixture ledger (a runtime config toggle, a stored rank). Called by
        // the runner on EVERY end of a run (PASS, FAIL, INFO, RETRY, ABORT, timeout), before the setup teardown, with the run's Scratch;
        // it must be idempotent and must do nothing for a run that never got as far as changing anything (the Scratch starts zeroed).
        // WORKER. (1207 self-test checks: rapport.bias_abilities, classinfo.hud_line.)
        void (*teardown)(RE::FormID, Scratch&) = nullptr;
        // QUIET WINDOW (substrate.ooc_quiet_window): the test starts only when NO other run exists on any follower, and while it runs
        // no other test starts or spawns (runner-wide hold). While one is pending and eligible, new starts elsewhere are held back
        // (kQuietHoldSec) so the running ones drain; register such a test FIRST so it is judged before the rest of the pass.
        bool quiet = false;
        // NEEDS PEACE (review F4 of 69fd1931): the test judges something that only happens OUT OF COMBAT and RETRYs when combat starts (a
        // logistics row, Storage::Tick's idle branch, an HMS reading). It never starts beside a spawn (fight) run, and no spawn run starts
        // beside it: another follower's spawned foe puts the whole party in combat (field 1214c). DECLARE it on every such test (Peaceful()
        // below); Register() refuses a test whose needs text says "out of combat" without it, and the runner also treats a run with a summon
        // spec or a temp LOGISTICS row as peaceful. A peaceful test that asks for a spawn is BLOCKED at start (a contradiction).
        bool peace = false;
    };
    // Register(Peaceful({ ... })): the TestDef with peace set (keeps the positional brace form of every other registration).
    inline TestDef Peaceful(TestDef a_def) {
        a_def.peace = true;
        return a_def;
    }

    // A test a HUMAN must judge (a look, a feel): listed in the pending log and counted in ALL DONE as MANUAL, never run.
    struct ManualItem {
        const char* id;        // frozen
        const char* ref;       // ClickUp id / backlog id
        const char* why;       // why the DLL cannot judge it
        const char* look;      // the exact thing to look at / the pass condition
    };
    const std::vector<ManualItem>& ManualItems();   // Tests.cpp

    void                         Register(const TestDef& a_def);
    const std::vector<TestDef>&  Registry();
    void                         RegisterAll();   // Tests.cpp: one Register() per test
    void                         RegisterDriven();   // TestsDrive.cpp: the self-driving tests (called from RegisterAll, in order)
    // Tests.cpp: the tests' own passive sinks (bound_bow.fires' TESHitEvent sink), posted to the main thread;
    // called every tick, a no-op once live. And the tests' session caches, cleared with ClearAll.
    void                         RegisterSinks();
    void                         ClearTestState();
    void                         ClearDrivenState();   // TestsDrive.cpp: the driven tests' session caches (called by ClearTestState)
    void                         RegisterT2();         // TestsT2.cpp: the T2 tests (called from RegisterAll, last)
    void                         RegisterBuffPotion(); // TestsBuffPotion.cpp: the buff-potion scoring test (feat/buff-potions; called from RegisterAll, after RegisterT2)
    void                         RegisterStorage();    // TestsStorage.cpp: the off-class storage tests (feat/offclass-storage; called from RegisterAll, after RegisterBuffPotion)
    void                         RegisterPerkEffects();// TestsPerkEffects.cpp: the perk-effect table test (1dfcuabd2pk; called from RegisterAll, after RegisterStorage)
    void                         RegisterSummon();     // TestsSummon.cpp: the summon.count_* tests (86e3e89w7 S1; called from RegisterAll, after RegisterPerkEffects)
    void                         RegisterExploit();    // TestsExploit.cpp: exploit.weak (act.exploit; called from RegisterAll, after RegisterTown)
    void                         RegisterTown();       // TestsTown.cpp: the town.* decision tests (town redo T1, 1dfcuabd3m2; called from RegisterAll, after RegisterSummon)
    void                         RegisterSweep();      // TestsSweep.cpp: the 1208 sweep (fix.fortify_health_buff, csty.dual_wield_gate, iaus.follower_toggle); called from RegisterAll, last
    const std::vector<ManualItem>& SweepManualItems();   // TestsSweep.cpp: soulgem.charge, apmf.weapon_admission, runtime.1_7_104 (appended to ManualItems())
    void                         ClearT2State();       // TestsT2.cpp: their main-thread result cache (called by ClearTestState)
    const std::vector<ManualItem>& T2ManualItems();    // TestsT2.cpp: the T2 steps a human must judge (appended to ManualItems())
    void                         ClearRapportRankOverrides();   // TestsChecks.cpp: every DEV rank override (ClearAll)
    void                         ClearIausCombatOverrides();    // TestsSweep.cpp: every DEV IAUS switch override (ClearAll)
    void                         RegisterChecks();     // TestsChecks.cpp: the 1207 checks (substrate.ooc_quiet_window, rapport.bias_abilities, classinfo.hud_line); called FIRST from RegisterAll (its quiet test must be judged before the rest of a pick pass)
    void                         RegisterCarrier();    // TestsCarrier.cpp: M-C0, the Harbinger ABI v50 carrier row driver (called from RegisterAll, after RegisterPerkEffects)
    void                         RegisterCarrierSinks();   // TestsCarrier.cpp: its TESSpellCastEvent sink (MAIN thread, from RegisterSinks' posted closure)
    // TestsCarrier.cpp: casts of a_spell by a_caster seen on the engine's TESSpellCastEvent since a_sinceMs (steady_clock ms, the NowMs() of the tests). Any thread.
    std::uint32_t                CastsSince(RE::FormID a_caster, RE::FormID a_spell, double a_sinceMs);
    // TestsCarrier.cpp: the carrier reader (a copy = another SpellItem with the same base effects in order) and CastsSince widened to the base form OR its copy.
    bool                         IsCopyOfSpell(RE::FormID a_id, RE::FormID a_src);
    std::uint32_t                CastsSinceOrCopy(RE::FormID a_caster, RE::FormID a_spell, double a_sinceMs);
    // The effect on a_actor that reads as a_spell "already up" (any entry of its costliest effect's MGEF, the HasMagicEffect test the cast
    // roads use): nullopt = his effects are not readable yet (asked for), empty = not up, else the source spell, duration and elapsed time.
    std::optional<std::string>   UpEffectNote(RE::Actor* a_actor, RE::SpellItem* a_spell);
    void                         ClearCarrierState();  // TestsCarrier.cpp: its session caches and every dev carrier wish (called by ClearTestState)
    const std::vector<ManualItem>& CarrierManualItems();   // TestsCarrier.cpp: carrier.save (appended to ManualItems())

    // ── M-1 S2: the strict dev rows (TestsStrict.cpp, StrictKit.cpp, ../NavWalk.cpp; plan 2026-12 m1-move-order-adoption-plan.md section 4) ──
    void                         RegisterRayCensus();  // MeasureRays.cpp: dev.ray_census
    // ── the probes of the iaus-five plan (F5-R1 to R3; Docs/SELFTEST.md section 16) ──
    void                         RegisterLight();          // TestsLight.cpp: light.point
    void                         LightWhy(RE::Actor* a_follower);   // WORKER: the [light-why] lines of one follower, now
    void                         LightTick(float a_dt);    // WORKER, every unpaused pump tick: [light-follow] through the session
    void                         ClearLightState();        // ClearTestState
    void                         RegisterArea();           // TestsArea.cpp: area.census, area.live
    void                         ClearAreaState();         // ClearTestState
    [[nodiscard]] bool           AreaCircleUp();           // area.live's helping circle may still stand (TestsArea.cpp)
    void                         RegisterArmSearch();      // TestsArmSearch.cpp: arm.search, arm.follower
    // arm.follower's part of the fixture cleanup (MAIN THREAD). ArmSwordAway: true = this "spawn" row was one of its swords and is now gone.
    bool                         ArmSwordAway(RE::FormID a_ref, RE::FormID a_base, const char* a_why);
    void                         ArmStandInDismiss(RE::Actor* a_actor);   // "no teammate" for the stand-in
    bool                         ArmIsStandIn(RE::FormID a_base);         // is this ledger base the stand-in's (the run's foe has rows too)
    void                         ArmStandInDrop(RE::Actor* a_actor);      // puts down what he carries that is not the test's
    void                         ClearArmState();          // ClearTestState
    void                         RegisterStrict();     // TestsStrict.cpp: strict.stand_bow / stand_melee / keep / release / free (called from RegisterAll, after RegisterCarrier)
    void                         StrictTick(float a_dt);   // TestsStrict.cpp, WORKER, every unpaused pump tick (Runner.cpp Tick): the per-tick sampler of a running strict leg
    void                         ClearStrictState();   // TestsStrict.cpp + StrictKit.cpp: every strict run and plan ticket (ClearTestState)
    // ── M-1 S3: the order rows (TestsStrictOrders.cpp; strict.goto / kite / blocked) ──
    void                         RegisterStrictOrders();        // called from RegisterAll, after RegisterStrict
    void                         StrictOrdersTick(float a_dt);  // WORKER, every unpaused pump tick (Runner.cpp Tick)
    void                         ClearStrictOrdersState();      // every run and the trail ring (ClearStrictState calls it)
    // ── the movement runs' tests (TestsRuns.cpp; movement-plan 2026-12 slice F2) ──
    void                         RegisterRuns();       // run.backoff / flee / hide / step / ground / bash (called from RegisterAll, after RegisterStrict)
    void                         RunsTick(float a_dt); // TestsRuns.cpp, WORKER, every unpaused pump tick: the per-tick sampler of a watched run
    void                         ClearRunsState();     // every watch and run state (ClearTestState)
    // TestsEquip.cpp: strict.deny_staff / strict.bow_quiver (called from RegisterAll, after RegisterRuns); its per-tick sampler (WORKER)
    // and its state (ClearTestState).
    void                         RegisterEquip();
    void                         EquipTick(float a_dt);
    void                         ClearEquipState();
    // TestsFoeWatch.cpp: foe.watch_* (called from RegisterAll, after RegisterEquip); its session caches (ClearTestState). The sampler: FoeWatch.h.
    void                         RegisterFoeWatch();
    void                         ClearFoeWatchState();
    // TestsFoeProbe.cpp: foe.probe_* (called from RegisterAll, after RegisterFoeWatch); its session state (ClearTestState). The sampler: FoeProbe.h.
    void                         RegisterFoeProbe();
    void                         ClearFoeProbeState();
    // TestsMagickaDirect.cpp: magicka.direct (called from RegisterAll, before RegisterFoeWatch); its session state (ClearTestState).
    void                         RegisterMagickaDirect();
    void                         ClearMagickaDirectState();
    bool                         MagickaDirectHolds(RE::FormID a_follower);   // ANY THREAD: hurt (or about to be) by magicka.direct
    // NavWalk.cpp, MAIN THREAD: navmesh points he can walk to (around obstacles), nearest walk first. a_why = the counts / why none.
    using NavWalk::NavPoint;
    using NavWalk::WalkPoints;

    // StrictKit.cpp: what every strict row shares (S3's rows use the same kit: no second copy of the point planner, the roles or the shot counter).
    // Nothing here is persisted: the lent items ride the fixture ledger, the plan answers are session maps cleared by ClearStrictState.
    namespace StrictKit {
        enum class Who : std::uint8_t { Bow, Melee, AsHeld };   // Bow: a bow + arrows are lent and equipped; Melee: a one-hander; AsHeld: what he holds
        // Skyrim.esm LOCAL ids, verified against the master with tools/esp_inspect.py (M-1 S2): NPC_ EncSkeleton01Melee1H / EncSkeleton01Missile,
        // WEAP IronSword / HuntingBow, AMMO IronArrow. Resolved with VanillaForm (load-order agnostic).
        inline constexpr RE::FormID kMelee = 0x0002D1DE, kArcher = 0x0002D1FC, kIronSword = 0x00012EB7, kHuntingBow = 0x00013985, kIronArrow = 0x0001397D;
        // The point planner's window (TO RETUNE: here). The point is 130..320 from him, within playerReach of the player, foeGap off the foe.
        // A CONTACT point (a melee stand leg) is instead contactMin..his reach off the foe, and his own spot counts when the foe is in reach.
        // lanePerFrame: lane reads (three rays each) a main frame makes; retrySec: how long a search with no point is repeated (the foe and the
        // teammates move) before it says why; roundGapSec: the pause between two searches.
        struct PlanTuning {
            float startMin = 130.0f, startMax = 320.0f, foeGap = 130.0f, playerReach = 1200.0f;
            float startNear = 1070.0f;   // the strict / run rows start with him this close to the player (playerReach - 130; field 1222b: 720 stalled 9 min)
            float contactMin = 60.0f;
            int   lanePerFrame = 4;
            float retrySec = 4.0f, roundGapSec = 0.5f;
        };
        inline constexpr PlanTuning kPlan{};

        // 1 = bow / crossbow in the right hand, 0 = melee weapon or fists, -1 = something else (staff, spell)
        int         HeldKind(RE::Actor* a_actor);
        std::string Hands(RE::Actor* a_actor);
        // The runner's own fight start, on the main thread: the foe on him (and him on it). Any thread (posted).
        void        PostAggro(RE::FormID a_foe, RE::FormID a_follower);
        float       Quantile(std::vector<float> a_v, float a_q);
        void        Toast(std::string a_text);      // on-screen notice (posted)
        // One line for the simulator's residue table (tools/iaus_sim/Move.h names where one exists):
        // "[residue] <name>=<value> n=<count> build=<sha> apmf=<abi>"; a_gait (every speed line) is appended as " gait=<state>". After
        // those, the spread of a_samples (" min= med= p90= max="); without samples a line of one value (n = 1) repeats it, and a line of
        // several carries none. The older fields keep their place (the simulator's readers).
        void        Residue(const char* a_name, float a_value, int a_n, const char* a_gait = nullptr, const std::vector<float>* a_samples = nullptr);
        // The movement state a speed is sampled in: "sprint", "run", "walk", "still" (+"+sneak").
        std::string GaitName(RE::Actor* a_actor);
        void        PostHeal(RE::FormID a_follower);// damage on his Health given back (posted): the test must not cost him his life
        // What the runner must lend for a_who: items (a bow + 200 arrows, or an iron sword) and the equip / attack temp rows. Returns whether the run is a bow run.
        // The rows make the run EXCLUSIVE (his IAUS, own rows and logistics gated; the attack row keeps the fight going).
        bool        LendWho(Who a_who, RE::Actor* a_follower, FixtureRequest& a_req);
        // The attack state edges of one actor, one sample per pump tick. A bow SHOT = an edge into a release state (ATTACK_STATE_ENUM kBowReleasing 11,
        // kBowReleased 12, kBowNextAttack 13, plus kFiring 16 / kFired 17 for a crossbow; checked against the fork's ActorState.h). swings = entries into
        // kSwing / kBash (a chained one too); attacks = None -> attack edges (a chain of 8 swings counts 1).
        bool        IsBowRelease(int a_attackState);
        struct AttackSampler {
            int  prev = 0, attacks = 0, swings = 0, shots = 0, chain = 0, chainMax = 0;
            bool have = false;
            struct Edge { bool attackStart = false, swingStart = false, attacking = false; };
            Edge Sample(int a_attackState);
        };
        // The point planner: a main-thread plan (PostPlan), its answer by ticket (TakePlan). WORKER for both calls. A bow run asks for a point with a
        // line to the foe (his own ray, no teammate in the fire line); a_not: a re-point must differ from the point he stands on;
        // a_contactR > 0: a contact point, at most that far from the foe.
        struct Plan { bool ok = false; RE::NiPoint3 pt{}; float walk = 0.0f; std::string why; bool ownSpot = false; };
        std::uint32_t        PostPlan(RE::FormID a_follower, RE::FormID a_foe, bool a_bow, const RE::NiPoint3* a_not = nullptr, float a_contactR = 0.0f);
        std::optional<Plan>  TakePlan(std::uint32_t a_ticket);
        void                 ClearPlans();

        // THE TRAIL (plan S3, "trail"): where each rostered follower and the player stood in the last kTrail.keepSec unpaused seconds,
        // one point per kTrail.everySec. WORKER only. TrailPoints: his own points first, then the player's, only those of the cell
        // (interior) or worldspace he is in now.
        struct TrailTuning { float everySec = 0.5f, keepSec = 60.0f; };
        inline constexpr TrailTuning kTrail{};
        void                      TrailSample(RE::Actor* a_actor, float a_dt);
        std::vector<RE::NiPoint3> TrailPoints(RE::Actor* a_follower);
        void                      TrailClear();

        // THE ORDER ROWS' POINT PICK (MAIN THREAD, posted; TakePick by ticket). A trail point in the window first (dropped when the
        // navmesh says the walk is over maxDetour x the straight line), else a navmesh point. count 2 = a second, different point.
        struct PickSpec {
            RE::FormID follower = 0, foe = 0;
            std::vector<RE::NiPoint3> trail, avoid;   // avoid: not within kPick.apart of these (the points already used)
            int   count = 1;
            float minD = 0.0f, maxD = 0.0f, prefD = 0.0f;   // from him
            float foeMin = 0.0f, foeMax = 0.0f;             // from the foe (foeMax 0 = no foe window)
            bool  awayFromFoe = false;                      // the kite fallback: nearest to awayDist beyond him on the foe-to-him line
            float awayDist = 0.0f;
        };
        struct PickTuning { float apart = 150.0f, onMesh = 80.0f, maxDetour = 1.3f; };
        inline constexpr PickTuning kPick{};
        struct Picked { bool ok = false; std::vector<RE::NiPoint3> pts; std::string why; float runSpeed = 0.0f; };   // runSpeed: his GetRunSpeed(), read on main
        std::uint32_t          PostPick(PickSpec a_spec);
        std::optional<Picked>  TakePick(std::uint32_t a_ticket);

        // Harbinger's log (another DLL's file: read only, shared, the tail only; trap T12). HarbingerLogSize: the mark to read from
        // later; HarbingerLogFrom: all that was written since. nullopt = not readable, or past the cap ("not judged", never FAIL).
        std::optional<std::uint64_t> HarbingerLogSize();
        std::optional<std::string>   HarbingerLogFrom(std::uint64_t a_mark);
        std::optional<std::string>   HarbingerLogHead();   // the first 1 MiB: its install lines
    }

    // ── shared read helpers (Runner.cpp) ─────────────────────────────────────────────────────────
    // Count of a_form in a_actor's own inventory (any thread the codebase already walks inventories
    // on: the worker, as Logistics::CountPotions does, or main). 0 for a null actor / form.
    std::int32_t CountItem(RE::Actor* a_actor, RE::FormID a_form);
    // A Skyrim.esm form by its LOCAL id (load-order agnostic). 0 when the master does not hold it.
    RE::FormID   VanillaForm(RE::FormID a_localID);
    std::string  FormName(RE::FormID a_form);

    // ── the persisted state (Record.cpp writes / reads it) ───────────────────────────────────────
    // Guarded by g_mx. g_mx is a LEAF lock: no engine call and no other lock is ever taken under it,
    // so the worker, a main-thread fixture closure and the save callback can never deadlock on it.
    struct Result {
        bool        pass = false;     // Pass; Info is pass == true && info == true
        RE::FormID  follower = 0;
        std::string evidence;
        bool        info = false;
    };

    // A magicka lend (M-C0): "lendp" = a PERMANENT modifier, "lend" = a TEMPORARY one (the 'MFST' kind strings feat/anim-test-carrier2
    // uses, same meaning). `added` = the magicka the lend raised that modifier by, x10; `before` = that modifier BEFORE the lend, x10,
    // plus this bias (the ledger's `before` must stay >= 0). An orphan's take-back never lowers the modifier below that value.
    inline constexpr std::int32_t kLendBeforeBias = 500000;
    // "norate" (magicka.direct): MagickaRate held off by a TEMPORARY modifier; `added` = the rate taken off, x100, `form` 0.
    struct Fixture {
        std::uint32_t token = 0;      // the run that added it; 0 = loaded from a save (an orphan)
        std::string   testId;
        RE::FormID    follower = 0;
        FixtureKind   kind = FixtureKind::Item;
        RE::FormID    form = 0;
        std::int32_t  added = 0;      // how many the runner ADDED (item) / 1 (spell taught) / 1 (spawn) / damage x10 (hurt)
        std::int32_t  before = 0;     // the follower's own count before the add (item)
        // Spawn: `form` is the spawned REF's FormID (a runtime 0xFF id: kept RAW in 'MFST', never ResolveFormID'd).
    };
    // A class-state restore point (MCLS snapshot) for a run, in the co-save so a mid-run save is repaired on the next load.
    struct ClassSnap {
        std::uint32_t token = 0;      // 0 = loaded from a save (an orphan)
        RE::FormID    follower = 0;
        bool          hadRecord = false;
        std::uint8_t  equipped = 0xFF;
        std::uint32_t xp[35]{};
        std::uint8_t  level[35]{};
        std::uint64_t mastered = 0, unlocked = 0;
        std::uint16_t thief = 0, masterThief = 0;
    };

    inline std::mutex                     g_mx;
    inline std::map<std::string, Result>  g_results;       // completed tests, by id
    inline std::vector<Fixture>           g_ledger;        // every fixture still on a follower
    inline std::uint32_t                  g_resetGeneration = 0;
    // Fixture add acks, by run token (Fixtures.cpp writes on main, the runner polls on the worker).
    struct FixtureAck { bool ok = false; std::string note; bool refuse = false; };   // refuse: a SAFETY refusal (RETRY, info level)
    inline std::vector<ClassSnap>         g_classSnaps;    // g_mx
    inline std::unordered_map<std::uint32_t, RE::FormID> g_spawnRef;   // run token -> the live spawned ref (g_mx)
    inline std::unordered_map<std::uint32_t, std::vector<RE::FormID>> g_spawnMore;   // run token -> the further foes of a run with SpawnSpec::count > 1 (g_mx)
    inline std::atomic<bool>              g_classOrphans{ false };
    inline std::unordered_map<std::uint32_t, FixtureAck> g_acks;
    inline bool                           g_orphanCleanupInFlight = false;
    inline bool                           g_afterLoad = true;   // first Tick after a load / revert:
                                                                //   reset INI + pending log

    // Fixtures.cpp. Both POST to the main thread (MainThread::Post) and do the engine work there; the
    // ledger change happens in the SAME main-thread closure as the engine change, so a save (also on
    // the main thread) always sees the two agree.
    void PostFixtureAdd(std::uint32_t a_token, const std::string& a_testId, RE::FormID a_follower,
                        FixtureRequest a_req);
    // Removes every ledger entry of a_token (0 = the orphans a load brought in).
    void PostFixtureCleanup(std::uint32_t a_token, const char* a_why);
    // Main thread, from the closure that spawned the first one: another hostile for the same run (the first died).
    void PostRespawn(std::uint32_t a_token, const std::string& a_testId, RE::FormID a_follower, const SpawnSpec& a_spec);
    // 86e3e89w7 S1: restore the follower's Magicka damage (a summon run's manaKeepFull, posted every step). Main-thread closure.
    void PostManaTopUp(RE::FormID a_follower);
    // class.conjurer_summons: dispel every effect of a_spell on the follower (his summon, the run's own cast; the same dispel the summon runs'
    // cleanup uses, UndoSummonSlot). Main-thread closure; logged. Not a ledger fixture: the creature is a product result, not a fixture.
    void PostDispelSummons(RE::FormID a_follower, RE::FormID a_spell, const char* a_why);
    // 86e3e89w7 S1: put a summon run's GMST lift back and free the slot (ClearAll: MAIN thread, pump stopped).
    void RestoreSummonSlotNow(const char* a_why);
    // M-C0: a MID-RUN magicka lend on the run's ledger (a_permanent: kPermanent, else kTemporary), main thread, read back; the
    // outcome lands in g_lendAcks[a_token] (ok + what landed). Removed with the run's other fixtures.
    void PostMagickaLend(std::uint32_t a_token, const std::string& a_testId, RE::FormID a_follower, float a_amount, bool a_permanent);
    struct LendAck { bool done = false, ok = false; std::string note; };
    inline std::unordered_map<std::uint32_t, LendAck> g_lendAcks;   // g_mx

    // ── Setup.cpp: rows / class state / probes / the safety check (WORKER unless noted) ─────────────────
    struct RunSetup {
        std::vector<std::uint32_t> rowUids;
        bool                       haveSnap = false;
        ClassSnap                  snap;
        unsigned                   probes = 0;
        bool                       probePrev[8]{};
        bool                       substrateOff = false;    // 86e3e89w7 S1: bSubstrateCasts switched off in memory for the run
        bool                       substratePrev = false;
        bool                       manaKeepFull = false;    // 86e3e89w7 S1: the runner posts PostManaTopUp every step
    };
    // Insert the rows (front of their tables), snapshot the class state, switch the probes on. Logs every step at info.
    void SetupApply(RE::FormID a_follower, FollowerState& a_st, std::uint32_t a_token, const FixtureRequest& a_req, RunSetup& a_out);
    // Put all of it back; every failure to restore logs at ERROR. a_st may be null (the follower's record is gone: rows moot).
    void SetupTeardown(RE::FormID a_follower, FollowerState* a_st, std::uint32_t a_token, RunSetup& a_setup, const char* a_why);
    // Restore every class snapshot a load brought in (token 0). WORKER (the writers are mutex-guarded).
    void RestoreOrphanClassSnaps();
    // Apply a class to the follower via the C5c writers (SetUnlocked / SetMastered / SetProgress / SetEquipped), EXACT level.
    // false + a_why when refused. Call only after the run's ClassSpec snapshot. WORKER.
    bool ApplyClass(RE::FormID a_follower, const char* a_slug, std::uint8_t a_level, bool a_mastered, std::string& a_why);
    // The IDEAL spawn point: kSpawnAhead units ahead of the follower, on his own heading. SpawnHostile places the foe on the walkable navmesh
    // point nearest to it (NavWalk.cpp WalkPoints, 1214b), this point itself only when no navmesh is read. MAIN THREAD.
    inline constexpr float kSpawnAhead = 700.0f;
    RE::NiPoint3 SpawnPointFor(RE::Actor* a_follower);
    // true = the situation is safe for a spawned hostile; else a short reason. MAIN THREAD.
    const char* SpawnUnsafeReason(RE::Actor* a_follower);
    // Shared by the bystander gate (Setup.cpp) and the intruder watch (Intruder.cpp). MAIN THREAD.
    bool  IsPartyAligned(RE::Actor* a_follower, RE::Actor* x);
    bool  IsPersonActor(RE::Actor* x);
    // The runner's own fight start (Fixtures.cpp StartCombatOn: the seat-verified Probe.StartCombat call), BOTH ways since 1214b: the foe on
    // a_target and a_target (the follower) on the foe. Returns whether the foe's side was issued. MAIN THREAD.
    bool  StartFoeCombat(RE::Actor* a_foe, RE::Actor* a_target);
    // Runner.cpp: true while ClearAll (load / revert) runs the teardowns: the world is being replaced, a teardown makes no engine write.
    bool  WorldReplacing();
    // INTRUDER WATCH (Intruder.cpp; marth 2026-12-08 ruling in that file's header).
    // WORKER: once per tick of a spawn run whose fixtures are in; rate-limited, the work posts to the main thread.
    void IntruderTick(RE::FormID a_follower, std::uint32_t a_token, RE::FormID a_foe, const char* a_testId);
    // WORKER: true while the run is held; a_heldSec = seconds held so far.
    bool IntruderHeld(RE::FormID a_follower, std::uint32_t a_token, float& a_heldSec);
    // WORKER: true ONCE when a hold has just cleared (the foe was re-engaged on the main thread).
    bool IntruderTakeResumed(RE::FormID a_follower, std::uint32_t a_token);
    // WORKER: an intruder has held this run at least once.
    bool IntruderSeen(RE::FormID a_follower, std::uint32_t a_token);
    // WORKER: the held intruder's description for the RetryCant reason.
    std::string IntruderNote(RE::FormID a_follower);
    // WORKER: the run ended (Finish) / the world was replaced (ClearAll: a_follower 0 = all).
    void IntruderForget(RE::FormID a_follower);
    // The run-row registry the FLWR writer consults (SelfTest.h HasRunRows / IsRunRow).
    inline std::unordered_map<RE::FormID, std::vector<std::uint32_t>> g_runRows;   // g_mx
    // Exclusive mode (SelfTest.h ExclusiveActive): "<follower hex>/<source>" keys already logged this episode. g_mx. Cleared per follower
    // when his last run row goes (SetupTeardown) and by ClearAll.
    inline std::unordered_set<std::string> g_gatedNoted;

}
