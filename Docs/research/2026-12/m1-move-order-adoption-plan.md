# M-1: MFO adopts Harbinger's move orders (plan, no code)

Fable plan, 2026-12-13. A fresh Opus codes the tier A slices, Sonnet the tier B rows, another Opus reviews.
Branch `feat/m1-move-orders` (from MFO origin/main 108b8068). Harbinger read at origin/main 2bc84a7.
Agent log: `/mnt/gaming/modlists/Projects/_agentlogs/mfo/fable-plan-m1.md`.

Sources read: Harbinger `Docs/STATUS.md` (H-M1 P-A, P-B, P-C blocks, the MFO row specs), `native/APMF_API.h` (ABI v48 block, lines 4054 to 4215), `Docs/APMF_API-REFERENCE.md` 870 to 874. MFO `CLAUDE.md`, `Docs/research/2026-11/tight-movement-plan.md` (6.5, 6.6, 8), `movement-plan.md` (1, G2, G3, G5), `hm1-seat-brief.md` (8.2, 13.2), `s5-plan.md` 12, the code cited below.

## 0. The short version

- Harbinger serves Stand, GoTo, Kite and Free on a strict ch.24 claim. MFO main files no strict claim at all. M-1 builds the ONE sender, the dev filing, the self-test rows, and the rule for the one ch.24 slot. It ships no player-visible tactic (question Q3). The pass that decides who stands where is M-2 (movement-plan G3).
- `native/APMF_API.h` is already byte-identical to Harbinger's (md5 `4e33117d0817357ab1993a026cb73cd7` on both). No mirror work. Every slice re-checks the md5 and must not touch the file.
- Two things the brief did not know, both verified:
  1. **The earlier strict dev work exists, unmerged.** `origin/feat/anim-test` (38 ahead of main, 112 behind) holds `native/apmf/DevHold.cpp` (257 lines, a strict mode), `native/selftest/TestsStrict.cpp` (691 lines: `strict.stand_bow`, `strict.stand_melee`, `strict.keep`, `strict.free`, `strict.release`), `Who { Bow, Melee, AsHeld }`, the foe `kMelee = 0x0002D1DE`, the shot counter (attack state edge into 11..13), `selftest/NavSpots.cpp` `WalkPoints`. It ran on the Deck on 11-25. M-1 PORTS pieces from it by file. It never merges that branch (it also carries TestsAnim, TestsHold and an older runner).
  2. **The current self-test runner is also unmerged.** Exclusive mode (`SelfTest::ExclusiveActive`), the intruder watch (`selftest/Intruder.cpp`), `RetryCant`, the `teardown` hook and the finite foe health lend live on `origin/feat/mc0-carrier-driver` (36ddbdc6, 26 ahead, 10 behind). Its re-review backlog (MFO-B905..B907) is already on main, so its merge is pending. Slices S2 to S5 need it on main first.
- One real conflict to rule on (Q1): the lab's contract is "Free ENDS the claim" (`s5-plan.md` 12.9, `tools/iaus_sim/StrictWorld.h:14`). Harbinger's Free, by marth's 12-08 ruling, keeps the claim and leashes him at the last order's point.

## 1. What exists today (verified, origin/main 108b8068)

| Piece | Where | Note |
|---|---|---|
| The only strict reader | `native/apmf/CombatMove.cpp:193-198` `StrictOrderMoving`, declared `apmf/APMFBridge.h:1961-1964` | reads the PHASE only (`GetMoveOrderState(fid, nullptr)`). Wrong under Free (S1 fixes it) |
| Its callers | `native/cast/Fire.cpp:596` (power attack), `:676` (bash) | transparent refusals |
| ch.24 filers, ONE claim per follower, the earlier keeps the channel | `apmf/CombatApproach.cpp:203` (held heal), `apmf/OffenseApproach.cpp:266`, `apmf/RangeApproach.cpp:99`, `apmf/GroundApproach.cpp:85`, `apmf/Disengage.cpp:111` | all `kOwnBasis`. Precedence is pairwise: `CombatApproach.cpp:168,198`, `OffenseApproach.cpp:235`, `RangeApproach.cpp:77,94`, `GroundApproach.cpp:67,73`, `Disengage.cpp:99,116-118` |
| Release sites every ch.24 client shares | `scheduler/CombatScan.cpp:806-809` (combat ended), `:1150-1153` (retreating), `scheduler/IausSource.cpp:281-284`, `apmf/Bridge.cpp:1441` `ClearTransientState` (`:1498` the disengage clear) | the sender gets one line at each |
| Movement roads | Retreat: `cast/Fire.cpp:510-523` to `Packages::RetreatFill`. Disengage, BackOff, Step: `cast/Fire.cpp:733-739` to `Concealment.cpp:543` `Begin`, `:575` `RequestDisengage`. Give ground: `cast/Fire.cpp:719-728`. G2 hold row: `scheduler/IausSource.cpp:514` to `apmf/HideClaims.cpp`. Family map: `scheduler/IausSource.cpp:442-453` | section 3 |
| The pure order vocabulary, no DLL caller | `native/iaus/PartyPicture.h:61-69` (`MoveMode`, `MoveOrder`), `native/iaus/MoveOrder.h:16-31` (`kOrderRows`, spot kind to mode), `native/iaus/Core.h:408-412` (`orderLeash 64`, `orderLeashPin 40`, `orderArrive 24`) | the sim uses it. M-2's pass will hand these to the sender |
| The dry run for a serve question | `apmf/CombatMove.cpp:138-140` (`CanServe`, asked once per load), `apmf/AversionClaims.cpp:264` `DevCanServeIntent` | the pattern for `moveCaps` |
| Main thread road | `native/MainThread.h:27` `Post`, `:78` `RunOrPost`. `plugin.cpp:472` kSaveGame drains every post before the save | `SetMoveOrder` is MAIN THREAD ONLY (header 4207) |
| Self-test record | `selftest/Record.cpp` MFST v2 (`Serialization.h:252-253`). A result id the build has no test for is KEPT. Written at `Serialization.cpp:742` | S4 uses it without a layout change |
| Save manager | fork `include/RE/B/BGSSaveLoadManager.h:87-89` `Save(const char*)`, `Load(const char*)`, `:190-191` the `_Impl` pair | whether `Load` runs inline or defers is NOT known (S4 step 0) |

## 2. The MFO-side API (slice S1)

### 2.1 One sender: new `native/apmf/MoveOrder.cpp`

A new mechanism, so a new file in `apmf/` (CLAUDE.md). Public block in `apmf/APMFBridge.h` after the `StrictOrderMoving` block (`:1964`). No new header. Nothing saved. Every strict claim MFO ever files goes through this file. `DevHold` (S2) is a caller, never a second filer.

```
namespace MFO::APMFBridge {
    // values = APMF_API MoveMode, static_assert'ed in MoveOrder.cpp against both APMF_API and Iaus::Move::MoveMode
    enum class OrderMode : std::uint8_t { Free = 0, Stand = 1, GoTo = 2, Kite = 3 };
    enum class OrderClient : std::uint8_t { Dev, Run, Pass, Gambit };          // kOrderClients row = name, rank, restoresPrevious
    struct OrderSpec { OrderMode mode; RE::NiPoint3 point; float leashR; float arriveR; OrderClient client; float claimR; };
    struct OrderView {                                                         // one read for every consumer
        bool ours, live; std::uint32_t mode, phase, gen, arrivedCount, blockedCount, lastBlockWhy, displacedCount, sinceMs, passed;
        float dist, stopError; std::uint32_t approachState;                    // GetCombatApproachState for our handle
        std::uint32_t sentSeq, ackSeq; std::int32_t lastResult; std::uint32_t ackGen;   // the SetMoveOrder road
        OrderClient client; const char* ended;                                 // why the claim ended, kept until the next Send
    };
    const char* MoveOrderUnservedWhy();                                        // any thread. nullptr = served
    const char* MoveOrderSend(RE::Actor*, const OrderSpec&);                   // WORKER. nullptr = taken, else why not
    void        MoveOrderService(RE::FormID);                                  // WORKER, every tick of a fighting follower
    OrderView   MoveOrderRead(RE::FormID);                                     // any thread
    void        MoveOrderClear(RE::FormID, const char* why);                   // WORKER. Releases the claim
    bool        MoveOrderStands(RE::FormID);                                   // any thread
    bool        MoveOrderRefusesAttacks(RE::FormID);                           // replaces StrictOrderMoving
    void        MoveOrderClearAll();                                           // ClearTransientState
}
```

Mechanism:

1. **Served.** `MoveOrderUnservedWhy`: ABI under 48, or a `CanServe` dry run of `{kIntent_CombatApproach, ival Strict|Point|Hold, fval 64}` whose `moveCaps` lacks `kMoveCaps_Strict` (asked once per load, cached, the `CombatMove.cpp:138` pattern), or the first `SetMoveOrder` of this load answered NotInstalled (1), or a Stand / GoTo / Kite / Free answered ModeNotServed (6) before any accepted order ("this Harbinger serves the implicit Stand only"). The last two are remembered per load and said once at WARN. An older Harbinger means no orders: a documented degrade, never a plain area claim filed instead.
2. **Filing.** No slot for him: `RequestEx(id, kIntent_CombatApproach, kOwnBasis, {ival = Strict|Point|Hold, pos = spec.point (Free: his own position), fval = spec.claimR})`. `claimR` is the Free leash and the ch.23 test radius, fixed for the claim's life. A spec with a different `claimR` on a live claim is a release and a re-file, logged. `kInvalidHandle` = refused, the why comes from a `CanServe` ask, logged, nothing kept.
3. **Sending.** The slot keeps `want` (the newest spec) and `sent`. `MoveOrderService` sends when the claim is VISIBLE (`GetCombatApproachState(id).ownerHandle == ours`, so a BadHandle (2) is then always a real fault) and `want != sent` and no send is in flight. The send is ONE `MainThread::RunOrPost` closure holding the handle, the 64-byte `APMF_MoveOrder` by value and a sequence number. It calls `SetMoveOrder` and writes `{seq, result}` to the slot under the leaf lock. Newest wins: at most one closure is ever posted per follower, so nothing piles up before a save (#83). The closure re-finds the slot by FormID and drops itself when the handle changed.
4. **Radii are always explicit** for Stand / GoTo / Kite (`leashR`, `arriveR` from the caller, never 0), and always 0 for Free (anything else answers 8). The sender validates the spec before filing with the header's own rules (finite, `arriveR >= kMoveMinArriveR`, `leashR >= arriveR`, point within 4,000,000) and returns the reason. It never fixes a spec up.
5. **Ends.** Each Service reads the ch.24 state for our handle. Unreachable (14), CombatEnded (9), TargetLost (8), ActorGone (11), Released (12), EngineDropped (10, an ERROR line: no strict claim should end so) clear the slot and keep `ended` for the client. No re-file by the sender: the client decides (principle 7).
6. **Results.** Any `SetMoveOrder` answer other than 0 is a WARN with the spec, kept in `lastResult`. 11 (WrongThread) is an ERROR (it means the seat check in `MainThread` is wrong).
7. **`MoveOrderRefusesAttacks`** = `ours && mode != Free && (phase == Travelling || phase == Returning)`, from `GetMoveOrderState(fid, &info)`. The pure predicate lives in a small header (`apmf/MoveOrderRules.h`, `RefusesAttacks(mode, phase)`) so a pure self-test row can table it. `StrictOrderMoving` is deleted, `Fire.cpp:596` and `:676` call the new name. Under Free, Returning means the engine's own return walks him and Harbinger does not refuse attacks, so MFO does not either.
8. **Log lines** (all `[order]`): `FILED h=.. at x,y,z claimR R for <client>`, `SENT #seq <mode> at .. leash L arrive A`, `ACK #seq result N gen G`, `ENDED <state> after T s (<client>)`, `CLEARED (<why>)`, `REFUSED <why>`. One line per event, no per-tick line.

Tunables, ONE table `kOrderTuning` at the top of `MoveOrder.cpp`: `visibleWaitMs 1000` (a filed claim never visible after this = ERROR and clear, sized from Harbinger's 100 ms sweep), `devClaimR 64`, `defaultClaimR 450` (a LABELLED PLACEHOLDER for the leashed Free, the sim derives it, see Q1). Extension points for MAP.md: a new client = one row of `kOrderClients`. A new mode = one enum value plus its row in the validation table. The mapping of spot kinds to modes stays where it is (`iaus/MoveOrder.h` `kOrderRows`).

### 2.2 Threads and locks

| Call | Thread | Lock |
|---|---|---|
| `MoveOrderSend`, `Service`, `Clear` | pump worker (as every other ch.24 client) | `g_orderMx`, a LEAF: no Harbinger call and no other lock under it. Copy out, call, write back |
| the `SetMoveOrder` closure | main (RunOrPost) | takes `g_orderMx` only to write the ack |
| `MoveOrderRead`, `Stands`, `RefusesAttacks`, `UnservedWhy` | any (`GetMoveOrderState` is lock-free in Harbinger) | `g_orderMx` for the slot copy |
| `MoveOrderClearAll` | `ClearTransientState` (`g_mx` then `g_orderMx`, the siblings' order) | |

Combat-thread hooks read nothing of this. A load or revert: `ClearTransientState` clears the table (Harbinger drops every claim itself at kPreLoadGame).

### 2.3 Where IAUS and gambits will call it (M-2, named so the surface is right now)

- **The pass** (movement-plan G3, `native/move/Pass.cpp`, not built): after phase 3, per member, `Iaus::Move::OrderOf(...)` gives a `MoveOrder`. `mode != Free` becomes `MoveOrderSend(f, {mode, p, leashR, arriveR, OrderClient::Pass, claimR})`. An order that is `Same()` as the standing one makes NO call (keep means no call). Free becomes `MoveOrderClear` or a Free send, per Q1. The pass reads `MoveOrderRead` back as facts (arrived, blocked, ended).
- **Gambits**: no new opcode in M-1. A later hold or regroup action would call `MoveOrderSend` with `OrderClient::Gambit` from `cast/Fire.cpp`, beside `kActGiveGround` (`:719`). Opcode strings are frozen once shipped, so none is added before it has a consumer.
- **The disengage drive** (S5): `apmf/Disengage.cpp` calls the sender when an order stands. Section 3.
- `MoveOrderService(id)` is called once per fighting follower per tick from `scheduler/CombatScan.cpp`, beside the existing ch.24 services (`:1351-1356`). The coder re-finds the exact line.

## 3. How the existing movement roads coexist or migrate

ONE ch.24 claim per follower. The strict claim is the sixth client. Rule of M-1: **nothing that ships today changes while no strict order stands.** In M-1 only the dev rows file one, and a follower under a test runs only the test rows, so production is untouched until M-2.

| Road | Reaches the engine by | With a strict order standing | Slice |
|---|---|---|---|
| Retreat (`act.flee`, `Family::Retreat`, auto retreat) | `Packages::RetreatFill`: ch.9 package offer, ch.22, StopCombat. He leaves combat | the order is CLEARED at `CombatScan.cpp:1150-1153` beside the four releases. A claim left standing would wait out of combat and pull him back to the point when he re-enters | S1 |
| Combat ended | | cleared at `CombatScan.cpp:806-809` | S1 |
| Disengage runs (hide run, flee kind, BackOff, Step) | `Concealment::Begin` to `RequestDisengage`: a PLAIN point and hold claim plus a ch.7 deny | cannot own the channel. Routed THROUGH the order (3.1) | S5 |
| Give ground (`act.give_ground`) | `RequestGroundStep`: a plain point claim | refused, transparent: "a strict order stands". It becomes a Kite order in M-2 (movement-plan G5) | S5 |
| Spell range close (H4), offense approach | plain claims on a REFERENCE | not filed while an order stands (they ask the table). A strict claim needs a world point, so they are not routed. In M-2 the pass owns his position instead | S5 |
| Held heal approach | plain claim on the recipient | **the heal wins**, as it wins over a disengage today: the sender clears the order (`CLEARED (a held heal needs the ch.24 approach)`), the heal files. The order's client sees `ended` and decides again | S5 |
| G2 hold row (`Family::Sneak`) | ch.1 MovementBlock plus ch.7. No ch.24 | no slot conflict. NOT PROVEN: whether a ch.1 block over a TRAVELLING order counts as blocks and ends the claim Unreachable (hm1-seat-brief 8.2 has no ch.1 row). M-1 files no order on a hidden holder. M-2 must read Harbinger's block excuses before the pass orders a follower who can hold, and the right end state is one Stand order in place of the ch.1 claim | M-2, trap T7 |
| Ranged kite | none exists in MFO. Give ground and BackOff are the nearest | Kite is proven by `strict.kite` and unused in production until M-2's Kite spot kind | S3 |
| Engine flee / hide of a follower | no MFO road | refused by Harbinger under any order in force (marth 12-08). MFO's own retreat and disengage never use those links, so none is blocked (Harbinger STATUS table, re-verified at the lines above) | none |
| ch.23 pursuit leash | `apmf/PursuitLeash.cpp` | Harbinger clamps the goal and refuses a point outside the leash at filing. The client picks points inside it | none |
| Combat substrate (ch.27) | `apmf/Substrate.cpp` | Harbinger refuses a strict filing on a substrate holder and parks a live order under a new substrate. The sender logs the refusal, no special case | none |
| Power attack, bash | `cast/Fire.cpp:596`, `:676` | refused by MFO only while `MoveOrderRefusesAttacks` (not under Free) | S1 |

### 3.1 A disengage run under a standing order (design)

`RequestDisengage` (`apmf/Disengage.cpp:92`) gains one branch at its top, after the held heal test: `if (MoveOrderStands(id))` the run is an ORDER, else today's code runs unchanged, byte for byte.

- **Begin.** The sender saves the standing spec as `resume` and sends `{GoTo, point, leashR = a_radius, arriveR = orderArrive}` as `OrderClient::Run`. The ch.7 deny of the leg is filed exactly as today (same function, same three denies). GoTo, because `kMove_Disengage` (4) answers ModeNotServed. He travels facing his foe (a backpedal, 60 to 193 u/s in the field), which is also what the plain road's return leaf does. Turn and run is Harbinger H-M3. The run kind to mode choice is one table row (`kRunMode`), so H-M3 is a one line change.
- **Service.** `ServiceDisengage` maps the order: `arrivedCount == 1` on the run's gen, or phase Standing with `dist <= radius` = Arrived. Blocked = Running. Yielded or NotCarried for over 1500 ms = Failed with today's texts. The claim ended Unreachable = Failed "no path to the point (3 counted blocks)", and then the resume order is gone too.
- **Release.** `ReleaseDisengage` releases the ch.7 deny and sends `resume` back (the order he had, same point, so Harbinger walks him back by distance). When the resume client is the pass (M-2) it sends Free instead and the pass decides at its next window. One row of `kOrderClients` says which (`restoresPrevious`).
- **Why not release the strict claim and file the plain one:** the re-file costs up to about 1 s of engine-owned movement in the middle of a flee, and during the run the engine's own Flee and Hide would no longer be refused.

Q3 asks whether runs should ALWAYS be orders (a strict claim filed just for the run). M-1 builds only the branch above.

### 3.2 The precedence table (slice S5a, movement-plan G2 step 1)

Five files hold pairwise rules today and the order adds a sixth party. Before any PRODUCTION strict filer exists (M-2), the rules move into one table, `apmf/MoveClaim.cpp`: a row is `{ client, rank, releases whom when it files, refuses while whom stands }`, with today's rules as its rows and NO behaviour change. Then the strict order is one more row (S5b): above range close, offense approach and give ground. Below the held heal. Disengage rides it (3.1). This is the gate for M-2, not for the field rows of S2 to S4.

## 4. The self-test rows

Common to every `strict.*` row (dev builds only, `selftest/`):

- **Base:** main with `feat/mc0-carrier-driver` merged. Exclusive mode needs a temp row, so every row inserts `always -> act.attack` (and `act.equip_ranged` first for `Who::Bow`). His IAUS, his own rows, logistics and engage on sight are then gated by the runner, and the row's attacks keep going (an order governs movement only). The intruder watch runs as for every spawn run. The coder verifies in `Runner.cpp` that a run with temp rows is what sets `ExclusiveActive`.
- **Fixtures** (S2, all through the existing ledger, nothing new persisted):
  - `DevHold` (ported from `origin/feat/anim-test:native/apmf/DevHold.cpp`, strict part only, rebuilt as a thin caller of `MoveOrderSend` with `OrderClient::Dev`, `claimR 64`): `DevHoldFile(f, point)`, `DevOrder(f, spec)`, `DevRead(f)` = `MoveOrderRead`, `DevRelease(f)`. Worker. Released by the row's `teardown` on every end.
  - `Who::AsHeld` = what he holds. `Who::Bow` = Skyrim.esm Hunting Bow and 60 Iron Arrows lent as items (local ids verified against the master by the coder with the repo's record reader, never guessed), equipped by the `act.equip_ranged` temp row. Not held within 25 s = RetryCant.
  - Foe `kMelee` = Skyrim.esm `0x0002D1DE` (the skeleton warrior the 11-25 rows used), through `SpawnSpec::baseLocal`, at the runner's 700 ahead. The runner's finite health lend keeps it alive.
  - **Shot counter** (the `stand_bow` counter): ported from `TestsStrict.cpp:255-264` of the old branch. One sample per runner tick of his attack state, a shot = an edge into 11..13 (bow release states). The coder checks the three ordinals against the fork's `ATTACK_STATE_ENUM`.
  - **Points**: `TrailPoints(f)`: a dev ring of his own and the player's positions over the last 60 s (sampled on the worker each runner tick, positions they stood on are walkable by construction), then `WalkPoints` (ported `selftest/NavSpots.cpp`, main thread) when the ring is short. Harbinger's spec says trail only and SKIP. A follower who just loaded and stood still has no trail, and marth only boots and loads, so the navmesh search is the fallback and "no walkable points here" is RetryCant, not a SKIP.
- **SKIP** (complete, INFO "SKIP: ..."): `MoveOrderUnservedWhy()` non-null, or the row's FIRST GoTo / Kite answers 6 ("this Harbinger serves the implicit Stand only"). Nothing is set up on a SKIP. `Runner.cpp`'s code-retest stamp lets it run again on a newer Harbinger.
- **FAIL always:** any leg's claim ends EngineDropped (10). Any refusal of a valid order other than the SKIP case. A 6 after an accepted order in the same row.
- Every row needs `[Probe] bMoveProbe=1` in Harbinger's INI for the log half. With it off the log clauses are reported `not judged (bMoveProbe off)` and the state clauses still decide.
- Result line shape, one per leg: `[strict] RESULT <id> leg n/m <name> PASS|FAIL|SKIP: <numbers>`.

| Id | Who, foe | Setup | Legs and PASS | Logs | Slice |
|---|---|---|---|---|---|
| `strict.attack_predicate` | none (pure) | none | `RefusesAttacks(mode, phase)` over all 4 modes x 9 phases: true exactly for Stand / GoTo / Kite with Travelling or Returning | the table on FAIL | S1 |
| `strict.goto` | AsHeld, kMelee | spawn, wait for combat, `DevHoldFile` at his own position, wait for Standing (3) | Harbinger's spec verbatim (STATUS `strict.goto`): 5 GoTo legs to points 300 to 900 away, arrival inside `1.3 x (dist x 1.15) / speed + 0.75 s` (speed 120 while a foe within 600 is his target, else `GetRunSpeed()`), stop error <= 34. Leg 4 re-points in flight after 0.6 s (4b). Leg 5 radii only (`Stand`, same point bit for bit, 96 / 32): Standing every tick for 2 s. Leg 6 Free: mode 0 on a new gen, `arrivedCount` 0, 5 s with phases only in {3, 4, 6, 7}, distance to 4b's point under 64 + 150, seen in phase 3 once. Then the six refusals (6, 6, 8, 7, 8, 9), gen unchanged. Row PASS = all | per leg: dist, time, limit, stop error, gen, phases seen. Log clauses: `RE-POINT IN FLIGHT`, `took over ... the point MOVED`, `keeps standing`, `took over ... FREE`, `SetMoveOrder REFUSED (result N)` | S3 |
| `strict.kite` | Bow, kMelee | as goto, then wait for the foe within 300 | 3 Kite legs to a point 400 to 600 from the foe (trail, else 450 along foe-to-him, via `WalkPoints`). Per leg: arrived within 20 s, facing (`|heading - bearing to foe| <= 45`) on >= 90% of Travelling ticks, >= 1 shot per whole 4 s of Travelling, per leg and over the three legs' summed travel. Row PASS = 3 of 3 | MEASURES for the sim's residue table: `kiteSpeed`, `strafeSpeed`, `shotStop` | S3 |
| `strict.blocked` | AsHeld, kMelee | spawn, combat | one `DevHoldFile` at his position + (0, 0, 1000). PASS = first Blocked (5) within 3.0 s of the first non-Pending phase, ch.24 state Unreachable (14) within 15 s, max `blockedCount` >= 2, never EngineDropped. `DevHold` forgets the claim, no re-file | block count, `lastBlockWhy`, times | S3 |
| `strict.run_under_order` | AsHeld, kMelee | as goto, Standing at P0 | the row calls `RequestDisengage(f, P1, 96, None)` (P1 a trail point 300 to 600 away). PASS = no second ch.24 claim (the handle is unchanged), a new gen with mode GoTo, `ServiceDisengage` reads Running then Arrived inside the goto time rule, then `ReleaseDisengage`: a new gen, the point is P0 again, Standing at P0 inside the time rule. FAIL = "another ch.24 claim owns him", a release of the strict claim, or no return | both gens, both times, the `[disengage]` and `[order]` lines | S5 |
| `strict.save` | AsHeld, kMelee | as goto, one GoTo leg, Standing | SAVE half, section 4.1 | `strict.save SAVE half PASS (N areas restored)` | S4 |
| `strict.save_after` | AsHeld, kMelee (its own fixtures) | precondition: the pending marker came in with this load | AFTER-LOAD half, section 4.1 | `strict.save AFTER-LOAD PASS` | S4 |
| `strict.stand_bow`, `strict.stand_melee`, `strict.keep`, `strict.free`, `strict.release` | as on the old branch | ported from `origin/feat/anim-test:native/selftest/TestsStrict.cpp` with their ids (frozen: they ran in a Deck dev build), legs and `kT` numbers unchanged, moved onto the mc0 runner and the new `DevHold` | as written there. They are the proof that Stand survived P-B, P-C and `fix/strict-1125` | as there | S2 |

- 2026-12-22: `strict.kite` shots are counted per whole 4 s window and over the row's summed travel, because a normal leg is only 2 to 3 s of travel and the row could not be judged.
- 2026-12-22: the `strict.blocked` point is +1000, not +3000, because 3000 is outside the ch.23 leash seen in the field (1984..3008) and the claim ended Leashed.

Register order: `strict.attack_predicate` with the pure rows. The fight rows after the carrier rows. `strict.save` LAST of the whole registry (it reloads the game).

### 4.1 `strict.save`, the split

The runner does not resume a run across a load (a load drops every run, fixtures come back as orphans and are removed). So two tests.

**Pending marker, no MFST layout change.** A reserved result id `strict.save#pending` (not a registered test), verdict `info`, evidence `save=MFO_ST_strict_save fid=<raw hex> gen=<n> t=<game hours>`. It lives in its own variable `g_pendingAfterLoad`, never in `g_results`:
- Written into MFST's result list by `CoSave` ONLY when the save being written is named `MFO_ST_strict_save`. The name comes from the kSaveGame message (`plugin.cpp:472`, sent before any record, so before the co-save callback). A dev-only `SelfTest::NoteSaveName(name)` there, cleared when `CoSave` returns. So no other save ever carries it (gate the source).
- Read by `Record.cpp`: that id goes to `g_pendingAfterLoad` (marked loaded), never to `g_results`.

**SAVE half** (`strict.save`): when Standing after the GoTo leg, the row arms the marker and posts ONE main-thread closure: `BGSSaveLoadManager::Save("MFO_ST_strict_save")`. Nothing else of the row is posted and pending (#83, and kSaveGame drains). PASS, all within 2 s of the save returning: APMF.log has `[ch.24] save: put the engine's own geometry back into N combat area(s) carrying a bound` with N >= 1 (the dev log tap does not see APMF.log, so the row reads the file tail on the worker, read only, and the clause is `not judged` when the file cannot be read), same `gen`, same `ownerHandle`, every tick Standing (3) except NotCarried (7) for at most 1 s in a row, no claim end. On FAIL: FAIL recorded, both files deleted, no load. On PASS: result `pass`, the line above, an on-screen notice, then after 5 s the load (one posted closure, `Load("MFO_ST_strict_save")`).

**AFTER-LOAD half** (`strict.save_after`): pending only while `g_pendingAfterLoad` is loaded. Its precondition, on its first call after the load and BEFORE any fixture, reads `MoveOrderRead(fid)` and `GetCombatApproachState`: phase None (0) and no live claim, else FAIL "a strict phase or ch.24 claim survived the load". Then its own fixtures (spawn, rows), combat, `DevHoldFile` at his position, one GoTo: PASS = a new order number and arrival inside the goto time rule. On every end the marker is dropped and both files are deleted.

**The files.** Exactly `MFO_ST_strict_save.ess` and `MFO_ST_strict_save.skse`, by exact name, in the save folder = `SKSE::log::log_directory()`'s parent joined with the `sLocalSavePath:General` setting. Each is checked to exist and be a regular file before `std::filesystem::remove`. Never a pattern. A leftover from a crash (files present, no marker loaded, no run live) is removed on the first runner tick with one WARN.

**Not judged** (said in the result line): the engine's area geometry after the load. No API reads it. The proxy is N >= 1 plus the after-load half. `[move] kPreLoadGame -- dropped 1 strict order(s)` in APMF.log is a FAIL clause (a correct Harbinger never prints it).

## 5. Slices

Order: S0, S1, S2, S3, then S4 and S5a side by side (two trees), S5b last. One agent per build tree. Every brief carries: the disk log path and the HANDOFF rule, verify every symbol in `_commonlib/mit-3.7-fork/` at the registry's SHA, local MSVC build green on the final SHA, `md5sum native/APMF_API.h` = `4e33117d0817357ab1993a026cb73cd7` before and after, no merge, tag or force-push, the file boundary below, MAP.md and `Docs/SELFTEST.md` updated in the same change, and the extension point named ("to add X, edit Y").

| # | Slice | Tier, author | Size | Needs |
|---|---|---|---|---|
| S0 | `feat/mc0-carrier-driver` merged to main (coordinator), then `feat/m1-move-orders` takes main in | none | 0 | its review closed |
| S1 | The sender `apmf/MoveOrder.cpp`, `apmf/MoveOrderRules.h`, the `APMFBridge.h` block, `StrictOrderMoving` replaced, the clear sites, the Service call, `strict.attack_predicate` | A (threading, ABI consumption). Opus | 450 lines | nothing (can start before S0: the pure row registers on main's runner) |
| S2 | Dev fixtures: `apmf/DevHold.cpp` (new, thin), `selftest/NavSpots.cpp` (ported), `selftest/StrictKit.cpp` (Who pickers, shot counter, trail ring, point pick, the shared judge helpers), `selftest/TestsStrict.cpp` (the five ported Stand rows) | B. Sonnet, Opus one pass | 900 lines, mostly ported | S0, S1 |
| S3 | `selftest/TestsStrictOrders.cpp`: `strict.goto`, `strict.kite`, `strict.blocked` | B. Sonnet, Opus one pass | 550 lines | S2 |
| S4 | `selftest/TestsStrictSave.cpp`, the marker in `Record.cpp`, `NoteSaveName` at `plugin.cpp:472`, the save and load calls, the file removal | A (co-save record content, save and load from code). Opus, tier 3 review | 350 lines | S2. Step 0 below first |
| S5a | `apmf/MoveClaim.cpp`: the five clients ask one table, today's rules as rows, NO behaviour change (movement-plan G2 step 1) | A (claims, lock order). Opus, tier 3 review | 600 lines | nothing in M-1 (own worktree) |
| S5b | The strict row in the table, the run under an order (3.1), the held heal clear, give ground / range / offense refusals, `strict.run_under_order` | A. Opus, tier 3 review | 300 lines | S1, S2, S5a |

After S3: a Deck dev deploy (MFO dev DLL plus Harbinger main, `bMoveProbe=1`), marth boots and loads. S4 and S5 ride the next deploy. Each merge updates `Docs/STATUS.md` and the ClickUp test list.

### Brief outlines

**S1.** Build section 2 exactly. Files owned: `apmf/MoveOrder.cpp` (new), `apmf/MoveOrderRules.h` (new, pure), `apmf/APMFBridge.h` (one block), `apmf/CombatMove.cpp` (delete `StrictOrderMoving` and `kStrictMinAbi` if unused), `cast/Fire.cpp:596,:676` (the two call names), `scheduler/CombatScan.cpp` (two clear lines, one Service line), `scheduler/IausSource.cpp:281-284` (one line), `apmf/Bridge.cpp` `ClearTransientState` (one line), `native/CMakeLists.txt`, `selftest/Tests.cpp` (the pure row), MAP.md, INVARIANTS only if a rule is new. Uncertain spots the author names for the review: the visible test before the first send, the closure against a slot that changed, the ack against a newer want.
Review focus: leaf lock really a leaf (no Harbinger call under `g_orderMx`). At most one posted closure per follower. No send on the worker. Every `reinterpret_cast` to `APMF_API_v48` behind `abiVersion >= 48`. The implicit Stand window: between filing and the first ack he runs `{Stand, spec.point, claimR}`, so a GoTo's point is the filing point and that window does no harm, and a Free first order files at HIS position. No retry that hides a refusal. Diffstat read for files outside the list.

**S2.** Port, do not redesign. `git show origin/feat/anim-test:<path>` for `apmf/DevHold.cpp`, `selftest/TestsStrict.cpp`, `selftest/NavSpots.cpp`, and the `Sightline` bow lane lines the rows use (20 lines, named in the report). `DevHold` loses its own `RequestEx` and its G0b plain mode: it calls the sender. The old `HoldTick` / `StrictTick` worker hooks become the mc0 runner's `step` plus `teardown`. `TestsHold.cpp`, `TestsAnim.cpp`, `LightProbe.cpp` are NOT ported. Ids, legs and `kT` numbers of the five rows unchanged (the review diffs them against the old file).
Review focus: nothing of `DevHold` compiled outside `MFO_DEV_SELFTEST`. Every end of a run releases the claim (PASS, FAIL, RETRY, ABORT, timeout, load). The rows mutate only through `APMFBridge` and the fixture ledger (#23). Strings check of a release DLL: no `strict.` id, no `DevHold`.
**S2 also (S1 review F3, SEV-3): the dismissal clear.** `Followers.cpp` ~531-535 (the dismissal road that releases every other ch.24 client of the follower) gets `APMFBridge::MoveOrderClear(fid, "dismissed")` beside those releases. Without it a follower dismissed while a strict order stands leaks his slot (he is no longer ticked, so `MoveOrderService` never reads the end) and the claim can outlive him as a follower. Reviewer, verbatim: "It must land in S2 (first caller). Put it in the S2 brief by name."
**S2/S3 also (S1 review F1, fixed in the S1 fix round):** `OrderView::ackGen` is the accepted order's gen only once `ackGenPending` is false (Harbinger publishes it at its next ch.24 sweep). A per-order judgement waits for `!ackGenPending` before it reads any counter against `ackGen`.

**S3.** The three rows of the table, Harbinger's spec verbatim for numbers. Shared helpers come from `StrictKit.cpp`, no second copy of the arrival rule. Every threshold in one `kT` table per file.
**S3 also (S2 review F2, SEV-4): RULED by marth 2026-12-14, choice "Always FAIL".** An EngineDropped claim on any strict leg is a FAIL immediately, never an INVALID redo ("never mask a failure"); the sender's ERROR log stays. Reviewer's finding, verbatim: "Plan 'FAIL always: any leg's claim ends EngineDropped' vs the ported redo. TestsStrict.cpp Sample: EngineDropped -> endWhy 'INVALID: Harbinger's [hold] watchdog dropped ...' -> CloseLeg redoes it up to 2 times before `no("EngineDropped")` can fire." Applied to the five S2 rows in the S2 fix round (`TestsStrict.cpp` Sample); every S3 row follows it.
**S3 also (S2 review F3, SEV-4): `TrailPoints` (the 60 s trail ring in `StrictKit.cpp`) must be built in S3.** S2 omitted it by design (the five ported rows use `WalkPoints` + `FindStandPoint`). `strict.goto` needs it ("Harbinger's spec says trail only").

Review focus: `gen` is the key of every per-order judgement (never a wall time alone). The Free leg measures to 4b's point. The six refusals name GoTo where the spec says so. SKIP against FAIL on a 6.

**S4.** Step 0, before any code, a research note saved to `Docs/research/2026-12/` and Linux-Native-Tools: disassemble `BGSSaveLoadManager::Save_Impl` and `Load_Impl` on 1.6.1170 and 1.5.97. Answer: does `Load_Impl` tear the world down inline or set a request the frame loop serves, and is either safe from inside the player Update seat (`MainThread::Post` runs there). If inline and unsafe from the seat: STOP and report, with the engine's own deferred road named (the request the load menu or the console uses). Never a guess, never the alandtse tree. Then section 4.1.
Review focus: the marker can reach no save but the named one (follow `NoteSaveName` through an autosave racing the armed marker). The reserved id never enters `g_results`. No MFST layout or version change, v1 and v2 readers untouched. The two `remove` calls take exact paths. Nothing posted and pending across the save. A release DLL has none of it.

**S5a.** movement-plan G2 step 1 as written there. Proof of no behaviour change: for each ordered pair of clients a pure table row test, plus one recorded fight's `[approach]`, `[disengage]`, `[ground]`, `[range]` lines identical before and after. Lock order written once at the top of the file. No new log text.
**S5b.** Section 3 and 3.1. Review focus: with no order standing every changed function is unchanged in effect (the reviewer reads each early-out). `resume` cannot outlive the claim. The ch.7 deny of a run is released on every path.

**Rank rules to settle before S5b / M-2 (S1 review F4, SEV-3, design, pre-caller).** Ask the coordinator / marth for a ruling and record it in the S5b brief. The reviewer's text, verbatim: "the kOrderClients rank rule (uncertain spot 4) is not consistent with the plan's later slices. The plan asked for a rank column but gave no values. Pass 0 / Gambit 1 / Dev 2 / Run 3 is the author's choice. Problems: (a) MoveOrderClear ignores rank, so any client can end any order (Q1's plain Free is a Clear), and rank is no guarantee. (b) The rank test compares against s.want.client, the client of the NEWEST spec. Under plan 3.1, a Run (3) sends its GoTo and then ReleaseDisengage sends the saved `resume` spec back. That spec carries the original client (Gambit 1 / Dev 2), so the sender REFUSES the resume as outranked by the Run's own want. (c) While a Gambit order stands, the pass (0) can only re-order him by clearing. None of this bites in S1/S2 (Dev only). Ask the coordinator/marth for a ruling before S5b and M-2. Record it in the S5b brief. One option: the rank test applies only between DIFFERENT clients, and a run's restore is sent as Run and then re-stamps the client."

### Traps

- **T1. The implicit Stand.** Filing IS an order (`Stand` at `pos`, leash `fval`). Never file at a placeholder point and correct it after: he starts walking in the first 250 ms.
- **T2. Free's radius is the CLAIM's R**, fixed at filing. Free's `pos` is not read. Its leash centre is the last order's point. A Free send with non-zero radii answers 8.
- **T3. BadHandle for about 100 ms after filing.** Wait for visibility. Do not retry on 2.
- **T4. A re-point costs one stand pick.** Never re-send an order that is the same (compare the whole spec bit for bit), or he stutters every window.
- **T5. Counters restart with `gen`.** Read `arrivedCount`, `blockedCount`, `displacedCount` only against the gen the ack named.
- **T6. Unreachable ends the WHOLE claim** and clears the slot on Harbinger's end tick. Read `blockedCount` before it, and expect `ended`, not a phase 8 that lingers.
- **T7. ch.1 MovementBlock over a travelling order is unproven** (section 3). No order on a follower whose G2 hold row can fire until it is read in Harbinger.
- **T8. Returning under Free is not travel.** Use `MoveOrderRefusesAttacks`, never a bare phase test, anywhere.
- **T9. A strict claim left standing after combat** waits and re-applies at the next fight. Every combat-end and retreat site clears it.
- **T10. Exclusive mode needs a temp row.** A strict row without one leaves his IAUS free to file a disengage against the test's claim.
- **T11. Two selftest lines exist.** Port from `feat/anim-test` by `git show`, never merge it. Its `SelfTest_internal.h` and `Runner.cpp` conflict with mc0's.
- **T12. APMF.log is another process's file.** Read only, shared, tail only, on the worker. A failed read is `not judged`, never a FAIL and never a PASS.
- **T13. The lab's Free has no leash** (Q1). Whoever wires the pass's Free reads `s5-plan.md` 12.9 first.
- **T14. File size.** `apmf/Bridge.cpp` is at 1508 lines: S1 adds one line to it and nothing else.

## 6. Questions for marth

**Q1. What does the pass's "Free" mean in the game?** The tune ran on "Free ends the claim" (no leash, the next order pays the re-file stall). Harbinger's Free, by your 12-08 ruling, keeps the claim and leashes him around the last order's point.
- (a) RECOMMENDED. The pass's Free releases the claim, as the lab has it. Harbinger's leashed Free is a separate, explicit choice: a spot kind may say "go there, then fight free around it" (flank, peel, regroup, where a melee follower pinned at 40 units could not reach his foe). That is one flag in `kOrderRows`, with its radius a sim-derived number, and the sim gains a row for it before it is tuned. Nothing already tuned changes.
- (b) Every Free is the leashed Free. Simpler in the game, but the lab is wrong until it models the leash and the last round's Free numbers are void.
- (c) Never use the leashed Free. Then "kite with a leash" has no cheap form.

**Q2. May the dev self-test save and reload the game by itself, once?** `strict.save` can only be judged by loading a save made while an order was live. Proposed: it runs LAST of all tests, shows a notice, saves as `MFO_ST_strict_save`, reloads it 5 s later, judges, and deletes both files. Dev builds only.
- (a) RECOMMENDED. Yes, as described.
- (b) No reload by code: the row saves, and the after-load half is judged only if you happen to load that save. It would mostly stay pending.
- (c) Leave `strict.save` a MANUAL item.

**Q3. Should the existing runs (hide run, flee, back off, step) become strict orders for everyone in M-1?** As strict orders they gain Blocked / Unreachable instead of a silent 3 s drop, exact arrival, and the engine's own flee and hide refused during the run. It changes a road that works in the field today.
- (a) RECOMMENDED. Not in M-1. M-1 routes a run through an order only when one already stands (dev rows only), and `strict.run_under_order` proves it on the Deck. The switch to "always" is the first M-2 package, default ON, after that row passes.
- (b) In M-1, default ON, with an INI switch back to the plain road for one release.

## 7. Open items for the coordinator (not marth's)

- `feat/anim-test` after S2: its strict rows are superseded. Its `anim.*` rows (batch A release gate) and G0b rows still live only there. Retire or re-port is a separate card.
- `Docs/research/2026-11/tight-movement-plan.md` row M-1 said "the strict row in MoveClaim (G2 step 1 first if not landed)". This plan keeps that as S5a / S5b and lets the field rows go first.
- Harbinger STATUS says the M-1 fixtures do not exist "in MFO native on main". True for main. Add a pointer there to this plan's port sources.
- The sim (S-M) needs a residue row for the leashed Free if Q1 is (a) or (b).

## marth's decisions (2026-12-13)

- Q1 Free: **both, chosen per tactic** (recommended a): plain Free releases the claim as the lab tuned it; the leashed Free ("go there, then fight free around it") is an explicit per-kind flag with a sim-derived radius and a new sim row.
- Q2 strict.save: **yes, the dev self-test may save and reload once, at the end** (recommended a): notice, save to the test file, reload 5 s later, judge, delete both files.
- Q3 runs: **not in M-1** (recommended a): a run goes through an order only when one already stands, proven by strict.run_under_order; "always" is the first M-2 package, default ON.
