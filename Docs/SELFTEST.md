# The dev-build self-test gambit (self-driving)

ClickUp 1dfcuabcqr7. marth 2026-11-09:

> "for dev builds just have a gambit that runs the tests and once a test is complete its not run by that
> gambit so on dev builds i just leave the gambit on and it tests each test when its possible"
>
> "If the follower doesnt have the equipment the gambit spawns it for the test then remove only what it ADDED"
>
> "the test gambit should also log which tests are still pending"

marth 2026-11-10 (v2, this document):

> "I can boot into lorerim and use the debug gambit on someone. It needs to be able to test everything on its own."

## 0. ONE STEP (marth)

1. **Put the dev DLL in.** Download the `MFO-dll-DEV-SELFTEST` artifact of the CI run you want (`MFO.dll`, `MFO.pdb`).
   * **LoreRim on this PC:** replace `MFO.dll` (and `MFO.pdb`) in the MFO mod folder of the LoreRim profile (MO2 `mods/MFO`), keeping the release DLL aside to go back.
   * **The Deck:** same two files into the MFO mod folder of the instance you play (memory `deploy-workflow`: Tuxbornrc1 is a direct `scp`, custom-modlist is syncthing). Quit the game fully first (SKSE loads the DLL at process start).
2. **Make sure the test inputs exist** (nothing else to set): the class add-on `MFO_Classes.esl` enabled with `bClassTree = 1` (the class tests), Harbinger (APMF) installed (the claim-road and H5 tests), `bAimBudget = 1` (default). A test whose input is missing says so in the log and waits; the others still run.
3. **Add ONE rule to ONE follower:** open the board on him, **Combat** page, add a rule, set **DO** to **"DEV: run self-tests"**, keep it enabled. The WHEN cell is not read.
4. **Play normally or just stand around.** Stand somewhere quiet and open (a field, a road): **not in a town, inn or house** (it refuses there), nobody essential or friendly nearby. Each pending test sets itself up, runs, judges, cleans up and logs. Do not open menus for long (a paused game freezes the run).
5. **Read the result:** `grep '\[selftest\]' MFO.log`. The last line when everything is judged is
   `[selftest] ALL DONE: PASS n, FAIL n, MANUAL n (ids), INFO n`. If some test is waiting on an input the runner cannot supply (no class add-on, no second ally, no Harbinger), the same line is printed as `ALL RUNNABLE DONE: ... | BLOCKED n: <id> (needs ...)` once everything else is judged. While a test can still start the runner says `WAITING on <follower>: n test(s): <reason> (count)` instead, once per change of reasons.
   The log also lists, after each load and after each completion, which tests are still pending and why, and one `MANUAL` line per thing a human has to look at, with the exact thing to look at.

To run them again: `Data/SKSE/Plugins/MFO_SelfTest.ini`, section 7.

## 1. Dev builds only

* CMake option `MFO_DEV_SELFTEST` (default **OFF**). ON compiles `native/selftest/*.cpp` in and defines `MFO_DEV_SELFTEST`. OFF compiles none of those files; every `SelfTest::` call in shared code is an empty inline (`SelfTest.h`), and the opcode, the board entry, the `'MFST'` record id and every dev-only accessor listed in section 11 sit inside `#ifdef MFO_DEV_SELFTEST`. A release DLL holds no opcode, no string and no state of the mechanism.
* CI: `.github/workflows/native.yml` job **`build-dev`** builds it on every push and uploads it as **`MFO-dll-DEV-SELFTEST`** (MFO.dll, MFO.pdb, build-info.txt with `dev_selftest=true`). The shipped artifact `MFO-dll` is the normal job and never this DLL. The splitcheck proof dispatches skip the dev job.
* Local: `cmake --preset release -DMFO_DEV_SELFTEST=ON`.
* The dev DLL logs one `[selftest] DEV SELF-TEST BUILD ... Never ship this DLL.` warning on its first pump tick.

## 2. How a run goes

The rule is a STANDING MARKER, not an action: the Evaluator skips it, so it never takes a tick from the follower's real gambits. Several followers can carry it; each runs at most one test at a time and a test runs on one follower at a time.

Per follower, on the AddTask worker (`Scheduler::Tick` -> `SelfTest::Tick`):

| Phase | What happens | Log |
|---|---|---|
| pick | Once a second: the test with the fewest attempts this load (registry order, highest value first, breaks a tie) that is not complete, not retired for this load, not running elsewhere, not backing off for this follower, and whose `precondition()` holds. No test starts while fixtures or class restore points from a load are still being put back. | `[selftest] START <id> (<ref>) on <follower> ...: setup asked: ...` |
| setup (main thread) | Items / spells the follower lacks are added; if the test wants a hostile: the SAFETY check, then the follower is hurt (if asked) and ONE weak hostile is spawned and set on him. Waits up to 10 s. A safety refusal is a RETRY (info level, 120 s backoff), never an error. | `[selftest] fixtures for <id> ...` |
| setup (worker) | Class snapshot, temp rows (front of the table), probe flags. Every step logs at info. | `[selftest] setup <fid>: TEMP ROW uid ...`, `... class snapshot taken`, `... probe ... ON in memory` |
| drive | `step()` every 0.5 s of unpaused run time until it returns a verdict, or the test's timeout fires (`onTimeout()`, default RETRY). A spawn run counts as "in combat" for the first 20 s (the hostile is walking up); a follower never in combat by then is a FIXTURE RETRY (section 8.1); a dead hostile is replaced (bounded, default 3, H5 6). | |
| end | **PASS / FAIL / INFO**: complete, kept in the co-save, never run again. **RETRY**: the situation did not allow a judgement (hostile died, pool too low, safety refusal); stays pending, 30 s backoff on that follower, and counts toward the attempt budget (section 8.1: **RETIRED** / **BLOCKED** for the load when it is spent). **ABORT**: the follower left / died / lost the rule, or setup failed (error level); stays pending. Every end TEARS DOWN first (rows, class state, probes), then removes the fixtures, the spawn and the damage. | `[selftest] PASS\|FAIL\|INFO\|RETRY\|ABORT <id> <follower> t=<s>: <evidence> \| setup: ...` then `teardown (<id>) ...` lines |
| pending | After every load (one line per test, plus one `MANUAL` line per human check) and after every completion (one summary line). When nothing is pending: the ALL DONE line. | `[selftest] pending (3 of 20, after load): ... \| complete 1: PASS 1, FAIL 0, INFO 0 \| 1 follower(s) hold ...` |

Never masked: a fixture that did not land, a removal that did not take, a row still in a table, a class state that did not restore, an unresolvable follower, all log at ERROR and say what was left.

A verdict is never derived from a timer alone. A window that ends without the observation is RETRY (or INFO with the standing numbers), not a pass.

## 3. What a test can ask for (the self-setup)

`fixtures(Ctx&, FixtureRequest&)` fills any of:

| Request | What the runner does | Put back by |
|---|---|---|
| `items` / `spells` | adds only what is missing, records it (section 5) | `PostFixtureCleanup`: `min(added, now - before)`; a taught spell deselected then removed |
| `rows` (`TempRow`) | inserts a gambit row at the FRONT of the follower's combat or logistics table (highest priority; the player's rows keep their order below it), uid from `NextRuleUID`, registered in `g_runRows` BEFORE it exists | `SetupTeardown`: erased by uid from every table; a row still present after is an ERROR |
| `cls.snapshot` | copies the follower's whole MCLS state (equipped, per-class xp and level, mastered, unlocked, stealth counters) into `g_classSnaps` (also written to `'MFST'`). The test then applies classes with `ApplyClass()` (the C5c writers `SetUnlocked / SetProgress / SetMastered / SetEquipped`, EXACT level) | `SetupTeardown`: the same writers write the snapshot back, then READ IT BACK and compare field by field; a difference is an ERROR and the restore point stays (retried every 30 s) |
| `spawn` | after the safety check, `PlaceObjectAtMe` of a Skyrim.esm base (default `EncMudcrabMedium` 000E4010, an NPC_ verified in the master) ~700 units in front of the follower, `StartCombat(hostile, follower)` through the same relocation row as `Probe.cpp` (`Probe.StartCombat`, seat-verified; if the runtime refuses, it fights only if it aggroes on its own). `hurtPct` also damages the follower's Health by that percent for the run | `PostFixtureCleanup`: `StopCombat`, `Disable`, `SetDelete(true)`, logged; the damage is given back (never more than the damage he still has) |
| `probes` | `kProbeAim` flips `Config::g_aimProbe` IN MEMORY (the INI is untouched) | `SetupTeardown` writes the previous value back |
| `magickaLend` / `magickaLendTemp` / `fillMagicka` (M-C0) | raises his PERMANENT (`lendp`) or TEMPORARY (`lend`) magicka modifier by that much, reads it back (a lend that did not land fails the setup, never masked), then restores his magicka damage once. A test may add one more lend mid-run (`PostMagickaLend`, on the run's ledger) | `PostFixtureCleanup`: the exact lend is taken back from the same modifier; an orphan from a save never below his own value from before the lend. Ledger kinds `lend` / `lendp` (the same strings as feat/anim-test-carrier2) |

**Spawn safety (refuses with RETRY, never an error):** only ONE spawn-using run at a time across all followers (a second waits); a test that hurts the follower is refused unless he is essential or protected; the player already in a fight; the player's location (innermost-first) is a lived-in place (`LocationTypes::Classify` kCivilised: city, town, inn, house, farm, shop, temple ...); any living essential or protected non-follower, or any living non-hostile non-teammate actor, within 3500 units. Checked on the main thread inside the same closure that would add anything, so a refusal changes nothing.

## 4. The registry

Pick order is the order below. **Setup** is what the runner puts in place and removes; **PASS / FAIL** are from observed state or the dev counters named in section 11.

| id | ref | setup (restored afterwards) | PASS | FAIL / INFO / RETRY |
|---|---|---|---|---|
| `b1.heal_left_offense_right` | MFO-B1 | Healing + Flames taught; rows: self HP < 95% -> cast Healing, any enemy -> cast Flames, any enemy -> attack; spawn, follower hurt 40% | a sample with the heal spell in the LEFT hand and the offense spell in the RIGHT at once | INFO "not applicable" when the right hand holds a one-hander (b1a covers it). FAIL at timeout after both halves seen but never together. RETRY otherwise |
| `costparity.fireforget` | 1dfcuabcr0c | Healing taught; row: self HP < 95% -> cast Healing; attack row; spawn, hurt 45% | the magicka drop equals the SUM of the player-curve cost P over the `CostParity::DevEvents` bills for the cast(s), within `2 + 10% + regen` | FAIL when the drop equals the ENGINE cost E and P differs by more than twice the tolerance. INFO when parity does not apply (every bill `applies = false`). RETRY: pool too low, or the drop matches neither. The evidence names the road(s): direct / animated-once |
| `costparity.concentration` | 1dfcuabcr0c | Fast Healing taught; same rows; spawn, hurt 45% | the drain rate over a >= 3 s open channel equals P per second (`max(1, 20%) + 1`/s tolerance) | FAIL when the rate equals E per second. INFO when parity does not apply. RETRY when the channel is shorter than 3 s |
| `b1a.weapon_stays_right` | MFO-B1a | Healing + Flames taught; the same rows; spawn, hurt 40%. Needs a one-hander in the right hand at the start | heal in the LEFT in >= 3 samples, the weapon stayed in the RIGHT, no spell ever in the right hand | FAIL when a spell takes the right hand while the heal holds the left. INFO "not applicable" with no one-hander. RETRY if the heal never held the left long enough |
| `buff.animated_claim_road` | bbf90fd | Oakflesh + Lesser Ward taught; rows: always -> cast Oakflesh, always -> cast Lesser Ward (the first becomes "buff already up", transparent, and the scan falls to the second); spawn | per spell: `DevBuffClaimCount` rose (a claim filed) AND (`DevBuffLandedCount` rose OR the effect is active on him); the predicted engine row is printed | FAIL at timeout if either did not complete. INFO when Harbinger is absent / below ABI 19 (the direct road is the documented degrade). The "caster built" half is the effect landing; `[ctcensus]` stays log-only |
| `class.c6_carriers` | C6 84678a5 | class snapshot; five scenarios applied by `ApplyClass`: Warrior L7; Warrior mastered + Knight L3; T4 Living Legend over mastered T3s; Mercenary L5; classes OFF | after each, `DevReadCarriers` (main thread) equals `CarrierRanks()` for every class that has a carrier faction, plus the named expectations (warrior 7; warrior 100 with Knight 3; two T3 parents at 20; Mercenary full ability present; OFF = all ranks 0 and the abilities removed); scenario 0 also checks all carrier perks on his base and every rank-1 entry-point entry live (when he has a process) | FAIL with the per-class diff after 8 s of retries |
| `class.scout_speed` | C6 reviewer SEV-3-field | class snapshot; a mastered Scout is applied (no loot involved) | `SpeedMult` >= 110% of its pre-equip value within 8 s | FAIL otherwise, with the numbers |
| `aim.h5_miss_budget` | H5 | class snapshot; Hunting Bow x1 + Iron Arrow x40 added; rows: foe -> equip ranged, foe -> attack; spawn (6 respawns); `kProbeAim`; the test applies Archer L5 | `APMFBridge::DevReadAim` (APMF `GetProjectileAimState`): >= 10 shots resolved, the claim governing (corrected or would-correct > 0), window misses <= budget | FAIL: window over budget; no claim 45 s after the equip; the seat not installed; 10+ shots with no correction. RETRY: fewer than 10 shots in the window |
| `class.ally_buff_strength` | marth Q58 | class snapshot; Courage taught; row: always -> cast Courage at the nearest ally; spawn. Needs a SECOND ally in the party | **INFO**: the Courage effect magnitude on the ally, each read from a fresh cast (elapsed < 4 s), with no class, mastered Warlock, mastered Nightblade; the evidence says whether they differ (the reviewer's rule: the bonus must not apply to an ally buff) | RETRY if a phase cannot be set |
| `class.conjurer_summons` | fix/summon-rows (T2 diagnosis item 1) | class snapshot; Conjure Familiar taught; permanent magicka lent + kept full; spawn (a fight). The runner equips Conjurer through `Classes::EquipClass` (first-equip DEFAULT table; no temp row, so his own table acts), needs: gambit-table road (IAUS combat off), not already a Conjurer, no remembered Conjurer table. Only the G5 row may summon (the run RETRYs if another enabled summon row sits in his combat or logistics table, and only a summon of the G5 row's spell counts). Teardown (run BEFORE the setup teardown, as the runner now orders every test) hands his prior class / classes-OFF tables back and drops the Conjurer table the run made, then logs an ERROR if his equipped class or live table is not the prior one; on a load / revert it does nothing (no dispel into the new world) | PASS: a summon of his own is live within 20 COMBAT seconds of the summon row being armed, the run dispels it, and a NEW creature is live within 20 combat seconds, the first gone | FAIL: no `cond.self_no_summon -> act.cast_self` row in the default table, the row never got a spell in 20 s, or 20 combat seconds with no summon (evidence = his table, casts, last verdict, magicka); RETRY: the equip refused / handed back a remembered table, or the fight gave no window |
| `skooma.not_drunk_by_ai` | 86e3t1gfq | Skooma x1 (+ 2 minor healing potions if he has no health potion), Flames taught; rows: enemy -> cast Flames, enemy -> attack; spawn, hurt 60% | Skooma count never fell, with drink pressure after >= 20 s of combat (a pool SKOOMA'S RECORD restores under 50%, or a real health potion drunk) | FAIL: the Skooma count fell. RETRY: no pressure |
| `bound_bow.fires` | 86e3t1gfx | Bound Bow (000211ED) taught; rows: enemy -> cast Bound Bow (self), enemy -> attack; spawn; the passive hit sink | a bound bow in a hand, then an ARROW hit by a bound bow from this follower (TESHitEvent sink; bash never counts) | FAIL: the rule fired and no bound bow reached a hand within 15 s; or the bow LEFT a hand MFO owned while it declared the bow and its effect had not run out (an equip authority hole, review F2 of 69fd1931). RETRY: no hit in 30 s of bow; the bow left with no hand owned (the engine's own swap) or its effect ended |
| `bound_bow.held_hand` | 86e3t1gfx (review F2 of 69fd1931) | as `bound_bow.fires`, plus an Iron Sword and an Iron Dagger lent and a FIRST row enemy -> equip melee, so a one-hand hold owns a weapon hand before the bow is cast. Needs the Harbinger equip authority and `bWeaponStyleControl` | as `bound_bow.fires`, and a weapon hand was owned while the bow was in hand (the bow declared with a hand owned: `logistics/EquipAuthority.cpp` rule 1b owns BOTH hands for it) | as `bound_bow.fires`; RETRY when no hand was owned while the bow was in hand (the leg did not exercise the case) |
| `hms.cap_holds` | 86e3d6dnv | none (out of combat, **peaceful**; a captured HMS record, 2 minutes in the party) | held total <= the cap's player sample + 0.5 after two reads 2 s apart agree, every pool's live base within 0.5 of its held value; or every pool at its floor | FAIL: live base off the held value, or above the sample with a pool above its floor |
| `hms.above_parity_gate` | 86e3jw3b4 | none (same record) | a player level-up happened in the window and the held total stayed <= the new sample + 0.5 (or every pool at its floor) | FAIL: above it with a pool above its floor. **INFO "NOT EXERCISED"** at the end of the window if no level-up happened (the DLL cannot cause one), with the standing numbers and whether the gate is armed |
| `strict.attack_predicate` | M-1 S1 (`feat/m1-move-orders`) | none (pure) | `APMFBridge::MoveOrderRules::RefusesAttacks(mode, phase)` (`apmf/MoveOrderRules.h`) over the 4 modes the sender sends x the 9 phases: true exactly for Stand / GoTo / Kite while Travelling or Returning (never Free) | FAIL listing every wrong row |
| `strict.stand_bow` | M-1 S2 (`feat/m1-s2`; ported from `origin/feat/anim-test`, ran on the Deck 11-25) | any follower, a bow lent (Hunting Bow + 200 Iron Arrows) and equipped by a temp row; foe EncSkeleton01Melee1H (Skyrim.esm 0x0002D1DE) 700 ahead; the run is EXCLUSIVE (temp attack row) | legs: free fight 15 s (the baseline), Stand R 64 20 s, Stand R 32 20 s. Stand legs: inside share >= 97%, max <= R + 15, shots >= 70% of the free rate (shots = attack-state edges into 11..13), no EngineDropped, the order never replaced. A free fight with fewer than 3 shots is no baseline (the leg is run again) | per-leg `[strict] RESULT` line (inside %, dist quantiles, shots, timeline). Not served = INFO `SKIP: NOT SERVED: <why>`; bow never held within 25 s = RETRY (can't run here) |
| `strict.stand_melee` | M-1 S2 | as above with a one-hander lent and equipped | free fight, Stand R 64, Stand R 32. General-use marks (marth 2026-12-22): never farther than 500 units, walks back, attacks >= 60% of the free rate; no inside floor; R 32 is INFO. A Knight / Great Knight (his own class, no temp class over it) keeps 95% or every excursion walked back, and 80% of the rate | as above |
| `strict.keep` | M-1 S2 | any follower, what he holds, kMelee foe | one Stand R 64 left alone 30 s: PASSES by the owner's near rule; inside share (80%; a Knight / Great Knight 90%), max distance and walk-back are data (`[marks missed]`). No 500 u cap on the max: on 12-23 his own attack carried him to 518 u and he walked back | as above |
| `strict.release` | M-1 S2 | a one-hander, kArcher foe (0x0002D1FC) | two legs: a Stand R 64 released with the foe >= 250 off: he moves or attacks within 2.5 s (`Judge::kReleaseInSec`), no order left. An order filed or released mid swing: the clocks start when that swing ends (at most 12 s); a running combo is not cut | as above |
| `strict.free` | M-1 S2 | any follower, what he holds, kMelee foe | the same free fight before and after a Stand R 64 (the middle leg, not judged, asks Harbinger's Free once and prints its answer: the LEASHED Free); after the order he fights free again (LANDED hits per minute >= 50% of before, both pooled per follower and weapon over the session's runs, the line says how many; a pool resting on one run or with no baseline is not judged, never a PASS or FAIL, the run ends INFO, the leg is not counted, and a pool with no hit at all logs a WARN; no order stands; a drift under 50% of before is printed as data, never a failure) | as above |
| `strict.goto` | M-1 S3 (movement-plan F1; Harbinger's row spec) | any follower, what he holds; kMelee foe; exclusive | 3 GoTo legs to points 300..900 away that he or the player just stood on; leg 4 re-pointed in flight (4b); then the same point with leashR 96 / arriveR 32; then Free for 5 s; then six invalid `SetMoveOrder` calls. Each leg: `arrivedCount` on its own gen inside 1.3 x (distance x 1.15) / speed + 1.5 s (time a hand caster of his is casting is not travel time), stop error <= 34. With all four legs passed, a radii check that cannot be judged (knocked about, or his own attack carried him past the leash) closes the run PASS: radii, Free and refusals are "not judged". Harbinger's log lines are checked when APMF.log is readable and has a `[move]` line for him, else "NOT JUDGED" | FAIL a late / short leg, a wrong phase, a wrong refusal code, a missing line, EngineDropped (at once). RETRY: a leg that could not be set up or whose travel never happened. INFO `SKIP: NOT SERVED` |
| `strict.kite` | M-1 S3 | any follower, a bow lent and equipped; kMelee foe (waited to within 300); exclusive | 3 Kite legs 400..600 from the foe: facing it within 45 degrees on >= 90% of travelling ticks, >= 1 shot per whole 4 s of travel in the leg and over the three legs' summed travel, arrival within 20 s: all of these are data (`[marks missed]`), each leg PASSES by the owner's near rule (set off toward the point and came within 500 u; the leg still ends at 20 s). The foe is started on him again when it targets somebody else for 3 s | FAIL only for no attempt or never near; an arrived leg with under 1 s of travel is run again (2), then RETRY; no shot seen = noted; no point = RETRY (cannot run here) |
| `strict.blocked` | M-1 S3 | any follower; kMelee foe; exclusive | one order on a point 1000 above him (inside his ch.23 leash): Blocked within 3 s, Unreachable within 15 s, >= 2 counted blocks, never EngineDropped (time his body is busy attacking / knocked / staggered is off the clocks: Harbinger excuses those blocks; the watch ends after 45 s of wall time). The order is filed only after his combat source left the IAUS (exclusive mode switches it, and the switch clears every order); MFO's own clear redoes the leg | FAIL; RETRY when the fight ends first or he is busy the whole watch |
| `strict.run_under_order` | M-1 S5b / M2 | any follower, what he holds; kMelee foe; exclusive | he stands on a dev order at P0; the production `RequestDisengage(P1, R 96, no deny, BackOff)` with the order road switched on in memory for that one call (never the INI); P1 is 300..600 away. Part 1: the SAME claim handle, client Run, the back-off row's mode (`kRunRows`: Kite) on its own gen, `ServiceDisengage` Arrived inside the goto time rule. Part 2: `ReleaseDisengage`, then the dev order is back (same handle, client Dev, mode Stand, a new gen) and he stands at P0 inside the time rule, stop <= 34. Two `took over` log clauses, judged as in `strict.goto` | FAIL: another ch.24 claim owns him, the claim was released or re-filed, wrong client or mode, a refused run, late or not there, EngineDropped. RETRY: the run was blocked (it then ends by contract), something the order never overrides had him, a held heal, combat end, foe dead, leash, intruder, no point (cannot run here). INFO `SKIP: NOT SERVED` |
| `strict.reorder` | orders-never-start (M1) | any follower, what he holds; kMelee foe; exclusive | 5 rounds: a Stand on a point 1000 above him, released on the first tick that reads him Travelling to it (a claim release and a re-file in one step; that path fails about 0.22 s after he sets off, so after the release), then at once a Stand on a walkable point 200..600 away | PASS: five times the old walk was OPEN at the release (APMF.log then has `LEAF TAIL` or `AREA FOUND OFF` for him; the line says which) and the next order is carried (Travelling / Standing) inside 1 s. A release that hit no open walk is `NOT COUNTED` and done again, at most 10 times a run. FAIL: not carried inside 1 s (the line names phase and reason), the order not filed (a "cannot start" bars it), EngineDropped. RETRY: he was never seen on his way to the unreachable point, too many releases hit no open walk, APMF.log not readable, no walkable points, combat ended, foe died, intruder. INFO `SKIP: NOT SERVED` |
| `run.backoff` | movement-plan F2 | any follower; Firebolt, a magicka lend and the mage class | the IAUS back-off under `bIausHideRoad`: started, the Arrived event, not failed; a non-staff right-hand weapon is taken off for the run, Firebolt goes in that hand, and the weapon is given back; out of time short of the point but >= 150 u farther from the foe = arrived. No re-equip while he is casting | RETRY if the IAUS never picked it |
| `run.flee` | movement-plan F2 | an essential or protected follower; classes OFF, hurt 80% | the classless flee (`FleeWanted`) under `bIausHideRoad`: as above (or "healed past" after >= 150 u, or out of time but >= 150 u farther from the foe), plus its ch.7 deny filed, seen live, released, fewer than 2 attacks begun under it | as above |
| `run.hide` | movement-plan F2 | any follower, thief class lent, a place with cover | the hide run under `bIausHideRoad`: as `run.flee`; arrived = the Arrived event or "hidden on the way" | no hiding point here = RETRY (cannot run here) |
| `run.step` | movement-plan F2 | as `run.hide`; the hide must happen first | the hidden step under `bIausHideRoad`: as `run.flee`, arrived = the Arrived event only; 75 s wait for the pick | as `run.hide` |
| `run.ground` | movement-plan F2 | an essential or protected follower; bow lent, archer class, hurt 80% | give-ground under `bIausGroundRoad`: started; failed unless the area carried the bound and it ended by arrival or its own time; PASS = 100 u farther from where the foe stood | never picked = RETRY |
| `run.bash` | movement-plan F2 | any follower; one-hander lent, warrior class | bash under `bIausBashRoad`: a bash STARTED; 3 refused or failed asks and none started = FAIL, as are 3 asks with no answer ("attack in progress" / "not attack-ready" do not count). No bash is asked mid swing (a passing refusal, not a pick) | never picked, or no bash with fewer real refusals than 3 (unless 3 asks went unanswered) = RETRY |
| `run.backoff_order` / `run.flee_order` / `run.hide_order` | deck 12-22 F | as the row without `_order` | the same run with `bIausRunOrderRoad` open for him alone too (the INI switch is never written; the shipped default stays off) | as that row; a pass during which no strict order ever stood = RETRY; BLOCKED when move orders are not served |
| `strict.deny_staff` | deck 12-22 S2 | any follower; a Staff of Firebolt and an iron sword lent; a melee foe; exclusive; needs Harbinger ABI 33 and an enforced ch.17 (else INFO; INFO too if he already carries that staff) | leg A 30 s: sword declared, staff on the deny list. Leg B 30 s: staff declared, denied at second 10. Lines read from APMF.log (`selftest/EquipJudge.h`) | FAIL: 2+ CombatNode refusals, a LOOP line, the staff in hand (leg B: still there 3 s after the deny), the seat ABSENT line, under 5 attack starts with the foe in reach. RETRY (2 redos): no 0x0F NO line, under 15 s of combat |
| `strict.bow_quiver` | deck 12-22 S1 | any follower; hunting bow + 40 iron arrows lent; an archer foe; exclusive; same Harbinger needs | arrows left undeclared 2 s, then declared: leg 40 s; leg 2 (only when he had no iron arrows of his own) takes them down to 1 and gives 20 while worn | FAIL: the equip line has no count or count=1, or 20 s of clear lane with under 4 releases or a gap over 12 s. RETRY: clear lane under 80%, foe dead or closer than 250 half the leg, no equip line |
| `light.point` | F5-R1 (iaus-five plan) | none but two light spells lent (out of combat, **peaceful**); any place | section 16: 95 of 100 comparisons of our light sum with the game's own value for the player within 2 points or 5% | FAIL: under 95 even if another line test is assumed. INFO: only the line test differs, undecided (chance matches), not enough light here, or REFUSED on this game version |
| `area.census` | F5-R2 (iaus-five plan) | none (out of combat, **peaceful**) | **INFO**: section 16.2, counts per kind | no spell record read = RETRY |
| `area.live` | F5-R2, F5-P0 | a one-hander lent and equipped, two light spells and the circle lent (his row casts it at a near foe), a mudcrab; exclusive | a circle cast on him stays where it was cast while he walks 200 units; then it is followed to its end and his casts are counted (section 16.2) | FAIL: it moved with him; not seen, or he did not walk = RETRY; both circles changed by this load order = BLOCKED |
| `arm.search` | F5-R3 (iaus-five plan) | what he holds (+ an iron sword or bow lent), a bandit whose weapons are taken off, one iron sword on the ground; exclusive | **INFO**: section 16.3, up to three trials | no trial counted = RETRY |
| `arm.follower` | F5-P0 (iaus-five plan) | a follower to stand beside; a **stand-in** the test spawns and makes a teammate, without a weapon, two swords (one owned by a stranger), a mudcrab; no row | **INFO**: section 16.4, one `[arm-f]` line | FAIL: the player's bounty rose. RETRY: not run, or the stand-in out of the fight half the time |
| `prog.perk_entries_unique` | 1dfcuabcrqq | none | no entry-point entry live more than once on two reads 2 s apart | FAIL: a duplicate, naming the worst perk |
| `census.shape_ran` | bbf90fd | none | the shape census reached its totals line at load (`DevShapeCensus`: castable total > 0, buckets > 0) | INFO when `bSpellShapeCensus = 0`; FAIL if it is on and never finished |
| `census.hidden_perk_ran` | 92604e0 | none | **INFO** with the counts (summaries, treePerksHeld of tree size, held-in-no-tree) once the census summary is logged: BRING THE LIST TO MARTH before card C2 | FAIL when `treePerksHeld = 0` (an invalid census); RETRY when no summary in 90 s |
| `t2.harbinger_seats` | T2 24a/24g/24m/24q/24t, Movement 2, batch I 1 | none | every road MFO files through is served by this Harbinger: ch.24 range close / ground step / disengage, ch.31 move + block + power attack (`CombatMoveUnservedReason`), ch.32 (CanServe dry run, seat installed), ch.8b corpse target, ch.33 style (CanServe dry run) | INFO naming each road not served (older ABI, or an APMF.ini switch off: the documented degrade); never FAIL; INFO when Harbinger is absent |
| `t2.aversion_claim` | T2 24a/24e/24f (Q94) | class snapshot; the test applies, in turn, Conjurer L1, then a mastered Conjurer with Evoker L1 equipped, then Healer L1 (`ApplyClass`, restored afterwards). Needs the class add-on, Harbinger ABI 41, `bClassAversion` | the pure `CarrierRanks` rule first (equipped = active rank, mastered-unequipped = 100); then the standing ch.32 claim (`DevReadAversion`) is live at the INI weight for Conjurer, is gone for the mastered-unequipped one, and is filed again for Healer | FAIL after 8 s with the weight read; INFO when Harbinger refused the seats |
| `t2.block_hands` | T2 24m/24n | spawn (he draws his weapon) | `BlockHandsReason` on the hands he really holds equals an independent restatement of the 24m/24n rule (shield/torch ok, other left hand refused, dual wield refused, two-hander ok, bow/staff/fists refused); the evidence names the loadout (only the carried loadout is judged per run) | FAIL on a mismatch; RETRY when the weapon is never drawn |
| `t2.theft_gate` | Theft gate 1-4, Batch L 4 | none | `TakeBarred` of a plain player-pack copy is takeable; `TakeBarred` on up to 3 owned references of his cell follows the owner rule (player / PlayerFaction / his base chain are his side); the main-thread `GuardCheck` never answers Pending; `Steal::CheckNow` while he is not sneaking is Refused "not sneaking" | FAIL with the wrong verdict; RETRY when he is sneaking; no owned reference in an open field is noted, not failed |
| `t2.spell_weighing` | T2 batch I 7/8 | none | over every `SpellItem` of the load order: each script-only spell is `WouldWeigh == false`; the control (Healing) weighs | FAIL naming up to 3 spells; INFO when the list has no script-only spell |
| `t2.reposition_rules` | T2 batch I 1/2/3 | none | `iaus/Reposition.h` on fixture spells and foes: `SpellRange` (touch 0.8 x reach, concentration 0.8, aimed 0.9 with minimum 0.4, self blast 0.8 x area, none without a range), `PressedBackOffNeed` (2 foes 0.6, 3 0.8, 4 1.0, Knight/Warrior never), `MageBackOffNeed`, `RangeToHold` | FAIL listing each mismatch |
| `buffpotion.resist_scores` | 1dfcuabd18f (feat/buff-potions) | a Potion of Resist Fire (Skyrim.esm `0003EAE9`) is added to his pack by the runner; no spawn, nothing is drunk | the real SpellBook measure must show it under the Resist Fire kind (catalog row or runtime fallback, the evidence says which), then `Generate` + `ScoreOne` on that book with a synthetic fire mage on him: the `drink_buff` candidate scores above the act floor; the same foe with no element scores 0; the kind already live scores 0 | FAIL naming which of the three broke (or the potion never reaching the book) |
| `buffpotion.type_unlocks` | 1dfcuabd18f (feat/buff-stock, marth 11-30 "above 3 of one type unlocks that type") | 20 Potions of Resist Fire (Skyrim.esm `0003EAE9`) are added to his pack by the runner; no spawn, nothing is drunk | the real SpellBook measure must count them in his Resist Fire type stock (`Kit::buffTypes`, `BuffTypeStock::Of`, potions only); `Generate` on that book with a WEAK fire mage on him (level 2 vs his 30) and the SHIPPED `WorthTable` buff-type rows: at his stock the type is unlocked and the Resist Fire candidate's worth is 1 (the gate open at any price), higher than with the same book at the reserve (3 of the type); with `buffTypeRule` 0 (the rule off) the worth at his stock is exactly the at-reserve worth | FAIL naming which broke (the count, the unlock, the off switch), with the shipped and live rows in the evidence |
| `summon.count_one_holds` | 86e3e89w7 (feat/summon-count S1) | Conjure Familiar (Skyrim.esm `000640B6`) is taught to him, a logistics-table row (always, cast self) with summon count 1 is added, the list's summon limit is lifted to 2 for the run (restored at the end), his Magicka is kept full, the substrate switch is off in memory for the run; the dev cast counters are zeroed when the run claims the summon slot | exactly one familiar appears, exactly one direct one-shot cast is made, and the same creature stays alive for 15 s (want 1 is today's behaviour; the Matron regression class would show as a second cast) | FAIL naming a second cast, a missing or replaced familiar; RETRY on combat, a spawn refusal, a busy summon slot, or the familiar ending early; INFO never. Logs the live familiar ids, the cast count, the limit before / after the lift and the GMST restore |
| `summon.count_two_oneshot` | 86e3e89w7 (feat/summon-count S1, engine fact F2) | as `summon.count_one_holds` but the row's summon count is 2 (limit lifted to 2) | two familiars of the SAME spell alive at once after exactly two casts, never a third. It also OBSERVES F2 (does the engine keep two same-spell summons alive or dismiss the first); the `[selftest] summon F2 ...` lines and the evidence answer that whatever the verdict | FAIL on a third cast or a cast into a full list; INFO / evidence for the F2 outcome when the second dismisses the first; RETRY as above. Logs both ids, the cast count, the last verdict |
| `summon.count_capped` | 86e3e89w7 (feat/summon-count S1) | as above with summon count 2 but the list's own limit (no lift) | with the list's limit at 1: one familiar, a Limit verdict seen, exactly one cast, the first familiar never replaced | FAIL on a second cast into a full list or a replaced familiar; INFO (complete, nothing judged) when the list's own limit is 2 or more; RETRY as above. Logs the limit, the Limit verdict count and the cast count |
| `town.needs_from_stock` | 1dfcuabd3m2 (feat/town-t1, town redo T1) | none: `Town::DevNeeds` (`logistics/Logistics.h`, DEV) runs the REAL town needs reader on his inventory with his health stock read as 0, on two copies of his state, Sentient AI off and on (Peaceful) | IAUS town on for both copies and the two wants identical (town reads no Sentient AI); a health want of exactly the plan's target: the loot `healthTarget` with no usage history (cold start), else the usage rule over his ledger's window (written out in the test, not `TownTarget`); quota = the whole target | FAIL naming the term that is wrong; BLOCKED when MFO.ini has `bIausTown=0` or `bIausAvailable=0`; RETRY when his inventory snapshot never became ready |
| `town.plan_switch_parity` | 1dfcuabd3m2 (feat/town-t1, T1 acceptance a) | none: `Town::DevPlanTown` (DEV) runs the REAL `Trip::Plan` over three synthetic shops (A at 500 u stocks every supply kind, B at 1500 u buys a Skyrim.esm Iron Dagger for 150 g, C at 2500 u an Iron Sword for 60 g; no chest, no vendor, no walk), the needs his real wants with health read as 0 and Sentient AI off, minSell / minPurse at the INI defaults; once with IAUS town forced off, once forced on with the SHIPPED table (both put back) (Peaceful) | the OFF plan is A (every need, health included) then B (its one row), and the ON plan line and stops are identical to it | FAIL naming the difference or the wrong stop; RETRY when his inventory snapshot never became ready |
| `town.plan_reads_table` | 1dfcuabd3m2 (feat/town-t1, T1 acceptance c with `town.table_hot_values`) | the same fixture planned with IAUS town forced on: the shipped table, then `town.sellGoldRef=200`, then `town.sellGoldRef=50` in the run's table (through `SetTownKnob`, the file's own edit surface; put back) (Peaceful) | A then B; A alone (B's 150 g no longer clears the sell reason); A, B, C (C's 60 g now does) | FAIL naming the plan that did not follow the row; RETRY as above |
| `town.table_hot_values` | 1dfcuabd3m2 (feat/town-t1) | none: reads `MFO_Tuning/town.txt` and the live `TownTuning` (Peaceful) | every `TownTuning` row equals the file's value (the shipped value for a row the file leaves out) | FAIL listing the rows that differ after 10 s; BLOCKED when `town.txt` is not installed |
| `exploit.weak` | 1dfcuabcr8k (feat/act-exploit) | Firebolt and Ice Spike lent (with the magicka to cast them), a spawned foe whose fire resistance is SET to -50 and frost to 0, one row "any foe -> act.exploit" | the row's best pick is a fire spell, and over 6 answers with a claim the row has exactly one of its spells claimed, the picked one, and has ranked again at least once after that spell fired, recharging or not (the reason names the pick, the foe's resist, the score and the claim counts) | FAIL: the lent fire spell cleared the floor and another pick won, two of the row's spells were claimed at once, the claimed spell is not the pick, or a fight ran with the row never resolved; RETRY if the fire spell never cleared the floor, the pick was never claimed long enough, the row never looked again after a fire, or the weakness did not take |
| `storage.decide_store` | 86e3t212u (feat/offclass-storage) | none (pure) | `DecideStore` over 16 rows: planned / unplanned, in class, unrestricted, outranked, tie, margin, factors 1.0, two copies, no storage, classes off, armor kinds | FAIL listing every wrong row |
| `storage.decide_retrieve` | 86e3t212u | none (pure) | `DecideRetrieve` over 7 rows (`saleKeeps` = the sale path's own keep verdict); `classChanged` changes only the reason | FAIL listing every wrong row |
| `storage.class_sets` | 86e3t212u | none (pure, the class table) | `PlannedFor`: Knight + mastered Archer plans the bow, Great Knight is ahead, no unrestricted bit, no mage-root or Dragonborn class; Warrior plans the shield; Evoker plans rated armor only with a mastered non-mage class | FAIL naming the wrong plan |
| `storage.record_roundtrip` | 86e3t212u | IronSword, ArmorIronCuirass resolvable | the STOR v1 codec (no homes table, 2026-11-13) on a byte buffer: identical round trip, two 0xFF ids skipped, flags 0xFF -> 0x03, count 7 -> 1, a duplicate base dropped, itemCount 17 aborts keeping what was parsed | FAIL naming the codec break |
| `storage.chest` | 86e3t212u | none | the MFO storage chest (MFO.esp REFR `0x919`) resolves, its base is a CONT without kRespawn, the ref is PERSISTENT, enabled, not deleted; INFO: pieces stored for this follower | FAIL naming the missing property |
| `storage.chest_roundtrip` | 86e3t212u review F1 | one Iron Dagger (`0001397E`) added to his pack; probe bit `kProbeStorageMove` arms `Storage::DevArmRoundTrip`; out of combat | a REAL round trip by the live road: `Storage::Tick` dispatches `Papyrus::DispatchMoveItem` him -> MFO chest (his count falls), then MFO chest -> him (his count rises; the scriptless chest is the receiver, the F1 binding), each hop in 30 s | FAIL naming the hop that did not dispatch or land |
| `storage.material_payment` | D4 2026-12-22 | 3 Iron Ingots lent; out of combat | the smith's off-screen payment road (`Papyrus::DispatchRemoveItem`): his ingot count falls by 3 | FAIL: not dispatched, or the ingots did not leave in 30 s |
| `carrier.served` | M-C0 (hc1-plan 11.2) | none | Harbinger ABI >= 50 and `castSeats` holds `kCastSeat_CarrierRow` (bit 19) and `kCastSeat_Script` | SKIP naming the ABI, the coverage and why (`APMFBridge::DevCarrierUnservedWhy`) |
| `carrier.native_first` | M-C0 | Oakflesh taught, NO carrier bit; rows: always -> cast Oakflesh (self), foe -> attack; spawn; permanent magicka lend for 3 casts | the claim was filed without the bit and the SOURCE fired natively, effect up | FAIL: the claim carried the bit. INFO "NOT FIRED natively" (the 11-30c Oakflesh Armor NO shape; the engine's tally is Harbinger's `[t2a row equip]`) |
| `carrier.pairs` | M-C0 | the shortest native-row (Armor / Cloak / Invisibility / Light) self buff of 5-60 s found at runtime; the same rows; spawn; lend | half 1: no bit, the source fires; it expires; half 2: the bit, the COPY fires (engine cast event of the copy), effect up | FAIL: the carried half refused, never fired (2 attempts of 25 s, MFO's never-fired hold-off cleared between them, said), or the SOURCE cast under the carrier claim. INFO when only the carried half fired (no pair to compare). The comparison itself is Harbinger's two `[carrier P2] start` lines |
| `carrier.mixed_buff` | M-C0 | Lesser Ward + a mixed Armor / Script self buff found at runtime (under 30 s first), BOTH carried; the mixed row first (a ward is never "up"); a spell-casting foe (EncBandit01MagicArgonianM) | every carried spell: the copy fired and the effect is up | FAIL naming each that never fired / was refused / cast the source. Without a mixed buff in the list the ward half runs alone and the evidence says so |
| `carrier.conc_rowless` | M-C0 | Detect Life, NO bit (rowless: Harbinger's `ServeRowless` serves Script), its own window | the source fired, effect up | FAIL: never fired |
| `carrier.conc_self` | M-C0 (S5) | a self concentration non-heal buff with a native row found at runtime (a ward only when none other), carried, its own window | the copy fired, effect up; the longest continuous hold is logged against the plan's 10 s (MFO's own 8-15 s stream cap ends a stream, so it is reported, not judged) | FAIL: never fired / refused / the source cast |
| `carrier.zero_lift` | M-C0 (review F1 of 6433cd5) | a native-row self buff with magnitude whose keyed effect's MGEF `aiScore` is 0, carried | the copy fired, effect up (Harbinger's `[ch.8b zero] ... LIFTED` is the log half) | SKIP when the list has none; FAIL as above |
| `carrier.capacity_neg` | M-C0 (the negative control) | the cheapest native-row self buff costing >= 40 above his PERMANENT magicka (<= 4000), carried; a TEMPORARY lend so his pool affords it; then a mid-run PERMANENT lend | half 1: the carrier claim filed, 15 s with NO cast and no effect; half 2 (permanent lend, MFO's never-fired hold-off cleared): the copy fired, effect up | FAIL: half 1 cast (an item was built below permanent capacity), half 2 never fired, the lend did not land. SKIP: no spell in that cost band |
| `carrier.deny_leftover` | M-C0 | a carried native-row self buff of 5-60 s | after the copy fired and its claim ended (the buff road releases a landed buff): his spell list no longer holds the copy 2 s later (a main-thread read) and no copy cast for 10 s | FAIL: the copy still taught, or cast after the claim ended |
| `carrier.attribution` | M-C0 (APMF-B206 check) | a carried native-row self buff whose effect is not already on him (one that reads as up is logged with its source, duration and elapsed time) | the magicka drop around the copy's cast equals the SOURCE's cost for him (or the parity cost P when a parity bill applies) within 7 + 10% | FAIL: billed under the COPY's id, or the drop equals the copy's cost where it differs from the source's. INFO: the drop matched neither |
| `perk.effects_table` | 1dfcuabd2pk (feat/perk-effects) | none (read-only: nothing is given or changed) | his perk-effect table (`iaus/PerkEffects.h`) arrives from the main-thread build; every group is read and every multiplier is finite and inside 0..100; a multiplier that is not 1.00 has at least one entry of its entry point (35 / 85 / 38 / 29 / 39) in his base perks; the real `Generate` + `ScoreOne` on a synthetic one-spell fight score by the live `spell_perks` curve and an unread spell group changes nothing | FAIL names the group, the orphan multiplier or the score that is off, with his whole `[perk-fx]` table as evidence |

- 2026-12-22 (review F1): the `strict.blocked` point is 1000 above him, not 3000: a point 3000 up is outside the ch.23 leash seen in the field (1984..3008), so Harbinger ended the claim as Leashed and the row never ran.
- 2026-12-22 (review F3): `strict.kite` owes shots per whole 4 s window, per leg and over the summed travel: a normal leg is 2 to 3 s of travel, so the old 4 s minimum ended the row INVALID.

`foe.watch_*` (natural fights of nine foe groups, only measured): section 14.

### Movement rows: `strict.*` legs and `run.*`

**INVALID** (strict legs, `selftest/StrictJudge.h`, harness-tabled) means the leg measured nothing: it is redone inside the leg's redo budget (2), then
counted as skipped, and is never PASS or FAIL. A judged melee FREE leg (`strict.free`, `stand_melee`'s baseline) is INVALID when a living foe was within `fMeleeReach`
of him for under 8 s. A stand leg is not: it is judged by the near rule, the short reach is a note and only the rate stays unjudged. The attack
rate counts only the time in reach. A drop, an end by Harbinger or a replaced order
still FAILs. `release` legs are not held to it (their foe must be far off at the release, and no rate is judged). Every result line prints foe distance
p50 / p90, seconds in reach and whom the foe targets. A contact leg's point is planned within reach of the foe, and the foe is started on him again
when it targets somebody else; nothing keeps the other followers off that foe.

The order rows (`selftest/TestsStrictOrders.cpp`) pick points from the trail: where he, then the player, stood in the last 60 s (`StrictKit::TrailPoints`), navmesh points when the trail has none. Every number is in its `kT` table. A part that could not be judged is `SKIP` and ends the run RETRY (FAIL if a part had failed): never PASS.

**`run.*`** (`selftest/TestsRuns.cpp`) open one `[Debug]` road for the follower under test alone (`SelfTest::DevRoadOpen`; the switch itself is never written). An outside actor breaking into the fight = RETRY. The follower is exclusive (one
inert temp row) AND served by the IAUS with the posture layer and the tested families only (`SelfTest::IausFamilyMask`). The production roads report
through `SelfTest::RunNote`. They are quiet tests. The verdict is `Judge::JudgeRun`. An end by "combat ended", "he left
the point's cell space" or "actor gone" is never a run failure (`Judge::EndSaysNothing`; `run.ground` also when he is out of combat at the step's end).

**The pass rule of a movement leg (marth 2026-12-23; `MeasureStats.h` `RoughlyThere`).** PASS = he set off, came at least 10 u closer to the
point (`kTowardU`) and came within 500 u of it (`kNearU`; no halving is asked of a short order), even if a swing or a stagger throws him off after.
A point within 24 u needs no walk. FAIL = no attempt, he never came near, or (Stand legs) his last held sample is over 500 u off: he left and did not come
back (`Judge::LeftForGood`; a lunge he walks back from passes, and so does a leg that ends in the middle of one, in an attack and beyond
500 u for 4 s at most, or while he is closing on the point at 50 u/s or more and has been beyond 500 u for 10 s at most). In the strict rows "set off" is `Judge::Attempted`: he moved AND
the order was seen Travelling or he arrived under it (drift in a fight is not an attempt), and an order that never answered is a FAIL
(`Judge::OrderFault`). It also decides the `run.*` runs that have a point (back-off, flee,
hide, step): a run that ends near its point passes even when another reason stopped it or it only ran out of time (`Judge::OutOfTime`) after coming 100 u or a quarter of the way closer (`Judge::Carried`); any other
drive failure still FAILs, and a run stopped far from its point for another reason stays RETRY. It decides
the Stand legs (`stand_*`, `keep`, the middle leg of `free`), the arrival of every `goto` and `kite` leg, and each `run_under_order` part; the older marks
(share inside R, max distance, attack rate, arrival time, stop error) are printed as `marks missed` and decide nothing. Unchanged: a dropped, ended or
replaced order still FAILs, `release` keeps its own question (does he fight again), `blocked` and `reorder` keep their verdicts. A blocked line to
the foe no longer voids a bow leg. A stagger or a block recoil, and 0.5 s after it, is left out of the held time and the leg clock.

**Residue lines:** `[residue] <name>=<value> n=<count> build=<sha> apmf=<abi>` (speed lines then `gait=<state>`, then ` min= med= p90= max=` of the
samples; `walkBackSec`, speeds and `shotStop` carry their samples, a one-value line repeats it, a mean without samples carries none): arriveSec, arriveDist, arriveError
(in arrive radii of 24 u), startDelay, blockedShare (orders with a counted block / orders), kiteSpeed and strafeSpeed (u/s backing away / across), shotStop (seconds of travel one shot costs), standDrift, walkBackSpeed, walkBackSec, runSpeed.<road>. `build` is the commit read at CMake configure time.

### MANUAL (listed, counted in ALL DONE, never run)

Each is logged after every load as `[selftest]   MANUAL <id> (<ref>): the DLL cannot judge it (<why>). LOOK AT: <the exact thing>`. The table is `ManualItems()` in `Tests.cpp`:

`retreat.flee_hold` (an engine Flee cannot be provoked without forcing the AI), `visual.animated_casts`, `visual.frame_hitches`, `ch18.power_floor`, `taunt.pull`, `substrate.ooc_timeouts`, `probe.m0_h3_g11_g7_h5miss`, `log.inactive_winner`, `iaus.scroll_probe`, `iaus.exploit_rows`, `g10.will_work`, `auto.control_target`, `g9.cooldown`, `tailor.compat`, `magicka.cost_capture`, `freeze.batch_a`, `play.batch8`, and the T2 field-session steps (`TestsT2.cpp` `T2ManualItems()`, each names its test-list step): `t2.manual_seat_lines`, `t2.manual_aversion_foes`, `t2.manual_reanimate`, `t2.manual_block_fight`, `t2.manual_block_board`, `t2.manual_power_attack`, `t2.manual_attack_mix`, `t2.manual_combat_style`, `t2.manual_movement_batch`, `t2.manual_h4_range`, `t2.manual_hidden_step`, `t2.manual_teach_spells`, `t2.manual_theft_field`, `t2.manual_steal`, `t2.manual_pick_and_offclass`, `t2.manual_probes`, and `carrier.save` (M-C0, `TestsCarrier.cpp` `CarrierManualItems()`: a save and reload with a carrier claim live). Several of these (`g10.will_work`, `auto.control_target`) could be automated with a dev counter on the board outcome; they are listed with that reason rather than faked.

## 5. Fixtures (`Fixtures.cpp`)

* **Add only what is missing.** An item is topped up to the test's `atLeast` (his own copies count). A spell is taught only if he does not know it.
* **Record exactly what was added** in the fixture ledger: follower, item or spell, form, count added, his own count before. The engine call and the ledger entry happen in the SAME `MainThread::Post` closure, and the save callback also runs on the main thread, so a save never sees one without the other.
* **Remove only what was added.** An item comes off as `min(added, now - before)`: never below what he had before the test. A taught spell is deselected from a hand that holds it (`Actor::DeselectSpell`), then removed.
* **Equip:** the runner never equips anything itself; the gambits under test do, through MFO's own roads, which own their release. The only equip state it can leave behind is a taught spell still selected in a hand, which the cleanup deselects.
* **Spawn / hurt** entries ride the same ledger (kinds `spawn`, `hurt`).
* A follower that does not resolve at cleanup keeps its entry (error line, retried every 30 s).

## 6. Mid-run saves (the safety design)

A save can happen at any time (autosave, quicksave). Nothing a run changes may leak into it permanently:

| Change | What a mid-run save carries | What repairs it |
|---|---|---|
| **temp rows** | NOTHING: the FLWR writer (`Serialization.cpp`, `#ifdef MFO_DEV_SELFTEST`) skips every row whose uid is registered in `g_runRows`; the row count written is the count of rows written; the layout and version are unchanged. The registration happens before the row exists, and the save runs on the main thread with the pump paused | not needed |
| **class state (MCLS)** | the TEMPORARY class IS in MCLS (written as it stands), but the restore point is in `'MFST'` v2 | the first tick after the next load restores it through the writers (`RestoreOrphanClassSnaps`, retried every 30 s while it fails) and no test starts until it is applied |
| **fixtures / spawn / damage** | the ledger in `'MFST'` | the first tick after the load removes them (the spawn's raw runtime ref id is looked up and deleted if it still resolves; "already gone" is logged at info) |
| **probe flags** | memory only, never saved | gone with the process |

A **load or revert** during a run: `ClearAll` forgets every run (no engine call, the world is being replaced); the loaded save's own `'MFST'` supplies the ledger and class restore point. A **dismissal / death / losing the rule**: the next tick ABORTs the run and tears it down. A **crash** saved nothing newer than the last save, whose ledger matches its world.

## 7. Re-running tests

`Data/SKSE/Plugins/MFO_SelfTest.ini` (dev builds only; read on the first tick after each load):

```ini
[SelfTest]
; Raise above the value the save holds to clear results ONCE (the applied value is saved in 'MFST').
iResetGeneration=1
; Optional: clear only these ids (comma list). Empty = every result.
sResetOnly=
```

Log: `[selftest] ...MFO_SelfTest.ini: reset generation 0 -> 1: cleared N result(s) (all|sResetOnly)`. A value at or below the saved one does nothing, so the file can stay in place.

## 8. Adding a test

1. Pick a FROZEN id (`area.what_is_checked`), it becomes the `'MFST'` key.
2. In `native/selftest/TestsDrive.cpp` (`TestsT2.cpp` for the T2 field-session tests, or `Tests.cpp`), write the functions:
   * `const char* Pre(Ctx& c)`: `nullptr` when the test can start now, else a short static text of what is missing. Stash what you found in `c.s->set[]` / `c.s->n[]`.
   * `void Fix(Ctx& c, FixtureRequest& r)`: the self-setup (section 3): items, spells, `r.rows.push_back(Row(...))`, `r.cls.snapshot`, `r.spawn`, `r.probes`.
   * `Step St(Ctx& c)`: every 0.5 s. `Step::Continue()`, `Pass(e)`, `Fail(e)`, `Info(e)` (a measurement, complete) or `Retry(why)`. `c.hostile` is the live spawned hostile; `c.inCombat` includes the 10 s grace. A test may call the class writers through `ApplyClass()` after its `cls.snapshot`.
   * optional `Step To(Ctx& c)`: the verdict at timeout (default RETRY "no verdict within the timeout"; since 1214b a timer alone is never a FAIL).
3. Add ONE `Register({ id, ref, needs, timeoutSec, Pre, Fix, St, To });` line. Registry order is the tie-break of the pick order (fewest attempts this load first).
4. Evidence must let a reader judge without the code: names, counts, times. Never judge from a timer alone.
5. Need a number the DLL does not expose? Add the smallest dev-only read accessor inside `#ifdef MFO_DEV_SELFTEST` in the owning subsystem (section 11), or STOP if it would touch release logic.
6. Add the row to section 4 and to MAP.md section 10.

### 8.1 Test-authoring rules (1214b; marth 2026-12-14: "i dont want to run into this again, make sure opus fixes every current and future test")

The 1214b field round started 13 of 56 tests in 15 minutes: eight tests cycled (costparity.concentration x11, summon.count_one_holds x9)
and starved the rest. What the RUNNER now guarantees for every test, with no opt-in (`Runner.cpp`):

* **Bounded attempts.** Every end that is not PASS / FAIL / INFO counts (RETRY of any kind, RetryCant, ABORT, timeout, an intruder hold past the
  timeout): `kAttemptCap` = 3 per test per load, all followers. A t=0 spawn-gate refusal has its own budget instead
  (`MeasureStats.h Refusals`: 40 in a row, cleared by any run of the test that starts, and 200 in the whole load; it uses no run of a repeat's limit). On exhaustion the
  test is **RETIRED** for the load: one `[selftest] RETIRED <id> ...` WARN line naming the last reason; not persisted, the next load tries again.
  `Step::Blocked(why)` retires at once with the word **BLOCKED** (an input of this game / load order the runner cannot supply).
* **No starvation.** The pick takes the test with the FEWEST attempts this load first; a test that has never run always goes before a re-try.
* **A finite timeout.** `Register()` refuses (ERROR, first pump tick) a test whose timeout is not finite, > 0 and <= `kMaxTimeoutSec` (900 s), or
  that has no `ref` / `needs` text.
* **A real fight for every spawn run.** The foe is placed on the follower's walkable navmesh (`NavWalk.cpp WalkPoints`, nearest to the old
  straight-ahead point, walk 0.6-1.5 x 700 u), and the fight is started BOTH ways (the foe on him, him on the foe; exclusive mode gates his own
  engage-on-sight). A follower still never in combat when the walk-up grace ends is a **FIXTURE** RETRY judged by the runner, before `step()`
  could misread it as "the fight ended".
* **Reachable rows.** Any temp row puts him in exclusive mode, and exclusive mode returns from `Logistics::ServiceFollower` before
  the service's own work (loot, errands, storage, potions, equip, economy). The run's OWN logistics rows whose action is a SUMMON CAST still
  run (1214c, `logistics/Service.cpp ServiceRunRowsOnly`, called only from that gate: the same `bLogistics` switch, cadence, can-act gate
  and `Actuation::CastSummonOnce` call as the rule loop; nothing else). A temp LOGISTICS row with any other action is BLOCKED at START
  (`Runner.cpp`, REACHABILITY GUARD), since it could never fire. The guard and `ServiceRunRowsOnly` describe the same set: to run another
  logistics action under a test, extend both together.
* **Peaceful runs never beside a fight** (1214c; a DECLARED property since review F4 of 69fd1931). A test that must stay out of combat
  declares it: `TestDef::peace`, registered as `Register(Peaceful({ ... }))`. `Runner.cpp NeedsPeace(def, req)` reads it, and also counts a
  run with a summon spec or any temp LOGISTICS row as peaceful. A peaceful run does not start while a spawn run is active, and a spawn run
  does not start while a peaceful one is active: another follower's spawned foe puts the whole party in combat (1214c: all nine load-1
  `summon.count_*` RETRYs were "combat started" at t <= 1.3 s, inside another follower's fight). A peaceful test whose fixtures ask for a
  spawn is BLOCKED at START. `Register()` refuses (ERROR) a test whose `needs` text says "out of combat" without declaring peace. Declared
  today: `summon.count_one_holds`, `summon.count_two_oneshot`, `summon.count_capped`, `storage.chest_roundtrip`, `hms.cap_holds`,
  `hms.above_parity_gate`, `substrate.ooc_quiet_window`, `town.needs_from_stock`, `town.plan_switch_parity`, `town.plan_reads_table`,
  `town.table_hot_values`.
* **The fight fixture is kept alive** (1214c). In a spawn run, after the fight began and outside any grace, the follower out of combat with the
  foe alive is held as "in the fight" for `kReengageAfterSec`, then the runner starts the fight again both ways (`kReengageMax` = 3 per run,
  one `[selftest] ... starts it again` line each). Harbinger's held-engagement anomaly ("NO PATH PROGRESS for 20 s") drops the engagement
  with StopCombat; that ended carrier.pairs twice in 1214c.
* **His own standing weapon hold is stood down** when exclusive mode begins (1214c, `Setup.cpp`): a hold his own equip gambit took before the
  run otherwise owns a hand through the whole run (bound_bow.fires 1214c). The same stand-down as the scheduler's combat end: a casting
  class gets `Actuation::StandDownCasterHands` first (review F6 of 69fd1931). The hold is NOT put back at teardown: like after every load
  (FWPN never repopulates a hold), his own equip row re-takes it on its next fire once exclusive mode ends.
* **`magickaLendCover` lends for what the product charges**: the larger of the engine cost and the cost-parity price
  (`CostParity::Price`, main thread). Sized from the engine cost alone it left his maximum under the parity price (1214c).

What the AUTHOR must still do:

1. **Make the tested action reachable by the fixture alone.** Ask for everything the action needs: the spell, the magicka (`magickaLendCover`),
   the wound (`hurtPct`, deep enough for the window you need), the foe KIND (a ward or any "reacts to a spell" action needs a spell-casting foe:
   `r.spawn.baseLocal = 0x000C3C9F`). Never rely on the player, another follower or the place. Never rely on a Skyrim.esm record keeping
   its vanilla shape either: a list may change it (1214c: both Skyrim.esm self heals are concentration spells on Tuxborn); fall back to a
   runtime scan by the property the test needs (`TestsDrive.cpp SelfHealsOfType`).
2. **Read what the product actually did, not what you expect it to pick.** A product selector (NearestAlly, the road a cast takes) decides
   at fire time; read the outcome on every candidate (class.ally_buff_strength 1214b), or the read can never match.
3. **Grade only what the code under test controls.** A list's records, a Harbinger seat another plugin took, an old ESP are `Step::Blocked`,
   not FAIL. Names and other free text are never an oracle on a modded list (fix.fortify_health_buff 1214b).
4. **Guard every derived number.** A sample that was never taken (a zero timestamp) must not reach arithmetic (costparity.concentration read a
   -52540 s channel in 1214b).
5. **Give the timeout a meaning.** An `onTimeout` that says what was and was not observed; FAIL there only when the situation the test needs
   was established and the product did not act. With no `onTimeout` the timeout is a RETRY, so a step that waits forever AFTER its setup is
   armed needs one, or a product that never acts retires silently instead of failing. "Armed" must be the PRODUCT having run, not the
   runner's setup (review F1 of a34533c4, sharpened by the review of 1d9fca2b): `storage.chest_roundtrip` FAILs only when `Storage::Tick`
   stepped the armed trip past every hop deadline and it is still not done (`DevRoundTrip::steps` / `spanSec`), and RETRYs when the
   logistics idle tail was not reached (a Wait / acting row, an errand, a loot walk) or combat came; `class.c6_carriers` FAILs only when a
   scenario was applied >= 8 s before the timeout and no read-back came back (a main-thread pump stall; a dropped read is re-posted after
   3 s); the `summon.count_*` tests FAIL when the row never cast out of combat with the spell still on him (a missing spell is a fixture
   RETRY; every seam skip has its own `[logistics] ... self-test run row` line, reset per run).
6. **Persisted FAILs from a test defect are cleared with a code-retest marker** (`Runner.cpp ApplyCodeRetest*`), or the fixed test never runs.
7. **Declare peace** (review F4 of 69fd1931). A test judged OUT OF COMBAT (it RETRYs when combat starts: a logistics row, `Storage::Tick`'s idle
   branch, an HMS reading) is registered `Register(Peaceful({ ... }))` and says "out of combat" in its `needs` text; `Register()` refuses the
   text without the flag. Undeclared, another follower's fight run burns its attempt budget.
8. **Worker reads only in `precondition` / `step`.** Never `CalculateMagickaCost` (it runs the perk entry point, main thread only) or any other
   main-thread engine evaluation there; read form data (`TestsDrive.cpp RecordCost`), or read it in a main-thread fixture closure (review F3
   of 69fd1931).

## 9. Known limits

* The WHEN cell of the marker rule is not read.
* Results are per SAVE (the co-save), not per machine: a new game starts with every test pending.
* A spawned hostile that never aggroes (the relocation row refused) fights only if it notices; the test then RETRYs.
* The mudcrab dies quickly to a strong follower; the runner respawns it (bounded) and the tests RETRY when the fight ends first.
* `class.ally_buff_strength` needs a second ally; with a lone follower it stays pending with that reason.
* A spell learned for real DURING the run is indistinguishable from the fixture and is removed with it (REVIEW-BACKLOG MFO-B564).
* `bound_bow.fires` registers a passive TESHitEvent sink once; a missed shot makes no hit, so that test never FAILs on "no shot".
* The class restore reads the state back through `Classes::GetFollower`; the per-class stored gambit TABLES (card C12) are not part of the snapshot because no run touches them (C12 is not wired).
* Release compatibility of a dev save: section 10.

## 10. Persistence: `'MFST'` v2 and release compatibility

Layout (`selftest/Record.cpp` header; `Serialization.h` `kRecSelfTest` / `kSelfTestVersion = 2` inside the `#ifdef`): `u32 resetGeneration; u32 resultCount (<=256) {str id, str verdict "pass"|"fail"|"info", u32 follower, lstr evidence (<=1024)}; u32 fixtureCount (<=1024) {u32 follower, str kind "item"|"spell"|"spawn"|"hurt", u32 form, i32 added, i32 before, str testId}`; v2 appends `u32 classSnapCount (<=64) {u32 follower, u8 hadRecord, u8 equipped, u8 n, n x {u32 xp, u8 level}, u64 mastered, u64 unlocked, u16 thief, u16 masterThief}`. A `spawn` fixture's form is the spawned ref's runtime id, kept RAW (no `ResolveFormID`); a `hurt` fixture's `added` is the damage x10. Strings, never ordinals (#10); bounded counts, a short read aborts this record only (#11); every follower and (non-spawn) form through `ResolveFormID`, an unresolvable entry DROPPED with an error line. v1 saves still load (the class block is read only for version >= 2). Written only by a dev build.

**Why a dev save loads cleanly on a release build** (read from the reader code):

1. *The rule.* The FLWR reader stores the action opcode string verbatim with no vocabulary check; only an UNRESOLVABLE `actionParamForm` disables a rule. In the release scan `Actuation::Fire`'s final branch returns a TRANSPARENT `FailedOther` ("unknown action") and the combat scan falls past it. Temp rows are never in the save at all (section 6).
2. *The record.* A release LoadCallback has no `kRecSelfTest` branch: `'MFST'` is skipped as an unknown record type, and no byte of any other record moves. The release DLL's next save drops `'MFST'` (#12).
3. *What is lost going back to release:* the results, the fixture ledger and the class restore point. A dev save made MID-RUN and played on a release DLL keeps the fixture items AND the temporary class (nothing knows to remove them). Play dev saves on dev builds, or let the run finish (or remove the rule) before saving for a release session.

## 11. The dev-only accessors (all inside `#ifdef MFO_DEV_SELFTEST`; a release DLL has none)

| Where | What | Used by |
|---|---|---|
| `cast/CostParity.h/.cpp` | `DevEvents()` (the last 64 billing events: road, applies, P, E, spent) | `costparity.*` |
| `apmf/APMFBridge.h`, `apmf/AversionClaims.cpp` | `DevAbi()`, `DevReadAversion(fid)` (the standing ch.32 claim), `DevCanServeIntent(actor, intent, fval)` (one CanServe dry run) | `t2.harbinger_seats`, `t2.aversion_claim` |
| `cast/Actuation.h`, `cast/BuffRoad.cpp` | `DevBuffClaimCount / DevBuffLandedCount(spell)` | `buff.animated_claim_road` |
| `cast/Actuation.h`, `cast/Archetype.cpp` | `DevShapeCensus()` | `census.shape_ran` |
| `classes/Classes.h`, `classes/Carriers.cpp` | `DevReadCarriers(fid)` (main thread: faction ranks, ability spells, carrier perks on the base, live entries) | `class.c6_carriers`, `class.scout_speed` |
| `apmf/APMFBridge.h`, `apmf/AimClaims.cpp` | `DevReadAim(fid)` (one `GetProjectileAimState`) | `aim.h5_miss_budget` |
| `progression/ProgAllocator.h`, `progression/Inherit.cpp` | `ReadInheritCensusStats()` (atomics set where the census logs its summary) | `census.hidden_perk_ran` |
| `progression/ProgAllocator.h` (existing) | `ReadHmsCapView`, `ReadPerkEntryView` | `hms.*`, `prog.perk_entries_unique` |
| `Serialization.cpp` | the FLWR writer skips run rows (`SelfTest::HasRunRows / IsRunRow`) | section 6 |
- `SelfTest::IausFamilyMask` / `RunNote` (`SelfTest.h`, the run.* tests): read by `CombatScan.cpp` and `IausSource.cpp`; `RunNote` is called by `Concealment.cpp`, `apmf/Disengage.cpp`, `apmf/GroundApproach.cpp`, `apmf/CombatMove.cpp`. `APMFBridge::DevClaimLive` (`apmf/DevHold.cpp`). `Sightline::TeammateInFireLineFrom` reports who and where through optional out arguments (null by default; the whole function is dev-only).

## 12. Dev class equip (card C5c)

The same dev DLL can put a follower into a class by hand: `[Debug] sDevClassEquip` in `MFO.ini` (format, example and warnings in `Docs/INI-REFERENCE.md`). Entries are `<follower>:<class slug>:<level>[:mastered]`, comma separated, follower = `Plugin.esp|HEXLOCAL` or a full hex FormID of the actor ref. It is NOT part of the self-driving flow (the runner snapshots and restores class state by itself) and it WRITES MCLS permanently, so do not set it while running the self-tests.

* Runs on the pump worker from `SelfTest::Tick` (`Runner.cpp`, `DevClassEquipTick`), once per entry per game load, as soon as the follower is a live managed follower and `Classes::Active()`. `ClearAll` (every load) re-arms it.
* It unlocks with `SetUnlocked`, equips through `Classes::EquipClass` (card C12, the road the board card C10 will use, so the class's default or remembered gambit tables are laid down too and `[classes] ... -> <class> -- combat table ...` lines follow), and levels with `ApplyLevel`. Several entries for ONE follower apply in order in the same tick, which walks a class switch (for example `Lydia|...:knight:1,Lydia|...:warrior:1,Lydia|...:knight:1`). Log lines (all WARN): `[classes] DEV equip ...`.
* A release DLL has no `sDevClassEquip`, no `DevClassEquipTick` and no `[classes] DEV equip` string.

## 16. The iaus-five probes (dev builds only)

Measurements before followers are taught to use light, to respect lasting spell areas and to pick up a weapon
(slices F5-R1 to R3 and F5-P0; all but `area.live` and `arm.follower` only watch). Each test runs once, ends by itself in under three minutes, and is picked before everything that repeats (`ProbeList.h`,
`Repeat::Rank`), so one short session has them all. Pure rules in `LightCalc.h`, `AreaCalc.h`, `ArmCalc.h`; their rows and planted faults in
`tools/iaus_harness/probe_rows.cpp` (run by `run.sh`). The numbers in the examples are made up; no Deck session has run yet.

### 16.1 `light.point`, `[light-why]`, `[light-follow]` (`TestsLight.cpp`), up to 2 min 20

**Can the light at a point be read? Yes, by our own sum; the game's function is not called.** READ in the disassembly of both executables:

| What | 1.6.1170 | 1.5.97 |
|---|---|---|
| one light's share: `float (BSLight* rcx, const NiPoint3* rdx, const NiLight* skip r8)`, no hidden argument. **Writes** `BSLight+0x10`, which the renderer shares: that is why it is not called | id 108292, `0x1509E30` | id 101303, `0x131D3D0` |
| the scene's sum: `(ShadowSceneNode*, point*, int* count, float* ambient, float* direct, NiLight* skip, u32 shadowMask)` over `activeLights` (+0x130) and the shadow lights (+0x148; the mask says which reach the point) | id 106362, `0x14A3A60` | id 99725, `0x12BC190` |
| the writer of an actor's level: `100 x (sum + ambient + sunlightScale x direct)` | id 39946, `0x713710` | id 38900, `0x67FE60` |
| the scene object | id 390951, `0x2033060` | id 513211, `0x1E0DED0` |

One light: `(r+g+b) x fade x (1 - min(1, distance/radius)^2) / 3`, no falloff when it is no point light. The level sits in the high process at +0x3A8, the
time of its last refresh at +0x3B0 (the fork names that field `pCapVoiceFailsafeTimer`; the light writer sets it, id 39946). The player is refreshed
twice a second inside `PlayerCharacter::Update` (main thread; the lists are read there without a lock, and so do we), everybody else every 2 s, and
OUTDOORS only after something asked for his level (process +0x328). Everybody but the player: no line test, and the sun always counts, without its fade.
**Self-check:** exactly 1.6.1170 or 1.5.97, the first 16 bytes of the three functions, and the scene object the writer loads. Otherwise one
`[light] REFUSED` error line and nothing is read. It lives in the test and not in `VerifiedAddresses.h`, because a release DLL must not change.

- `[light-cmp]`: at each refresh of the player's level, 100 times (90 s at most). Tolerance: 2 points or 5%, whichever is more. `frame=before`: the sum of
  our frame before the refresh was the nearer one. `otherLineTest=1`: some other answer to "which shadow lights and does the sun reach him" gives the
  game's value, so only our line test (solid world geometry, from the lamp to the point) differs from the game's. It says 1 only when such a match is
  unlikely by chance: the tolerance bands of all those answers cover a third at most of the range from 0 to the brightest of them. Otherwise (and
  with more than 8 shadow lights in reach) `otherLineTest=chance`: the sample is **undecided**. `active` / `shadowLamps`: lamps and points of the
  two light arrays (shadow lamps: the points that reach); `shares`: each shadow lamp as `points:reaches`.
  A sample is **telling** when the lamps give at least twice the tolerance (and 5 points). Under 95 of 100 samples that agree or may agree: FAIL, also in the dark. Else under 20 telling samples of the run: `not enough light here`
  (INFO). PASS needs 95% of all samples AND of the telling ones.
- `[light-grid]`: the light at 9 x 9 points, 150 units apart, half a body above the ground; `-` = no ground there.
- `[light-follow]`: each follower's own level beside our sum, at the test and once per kind of place and three hours of the day through the session
  (looked at every 30 s, 96 lines a load). `age` = seconds since his level was refreshed (against the player's): a large one outdoors is a stale level.
- `[light-why]`: per light spell and recipient, which cause stops it: D1 a Self spell reaches others only through a road that needs a fight, D2 the
  book does not mark it as a light, D3 one answer (the player's) is used for every ally, D4 an aimed light has no road; `other` = refused in a fight
  for another reason. Out of combat from `light.point`, in a fight from `area.live`. `oocRoad=1`: the out-of-combat road would take it.

```
[light-cmp] i=12 game=61.40 ours=60.92 agree=1 otherLineTest=0 active=2(30.0) shadowLamps=2(18.1) shadow=1/2 shares=18.1:1,9.4:0 ambient=12.8 sun=0.0 counted=1 frame=this
[light-grid] y=-150 step=150 | 31 34 40 52 61 - - 18 15
[light-follow] 000A2C94 where=indoors hour=21.4 game=33.0 age=0.8 npcSum=33.4 playerSum=30.1 agree=1 lamps=4 shadow=2 sneak=0
[light-why] 000A2C94 spell=00043324 'Candlelight' to=00000014 player fight=0 delivery=self inBook=1 drop=0 road=0 oocRoad=0 stops=D1+D2
```

### 16.2 `area.census`, `[use-kinds]`, `area.live` (`TestsArea.cpp`), about 20 s and up to 1 min 40

`area.census` reads the records of every spell somebody casts (spells, powers, shouts; not the parts of other spells, items and abilities), 100 a frame,
out of combat. `kind=`: **follows** (a cloak, or a stream round himself), **fixed** (a spawned hazard, a wall, a hazard where the shot lands, a rune),
**instant** (a burst that is over at once), **unknown** with its reason in `why=` (`a-script-decides`, `cloak-without-a-radius`,
`hazard-without-a-radius`, `spawned-hazard-record-missing`, `wall-without-a-ground-hazard`, `rune-without-a-radius`, `both-follows-and-fixed`). `radius` in
units; for a cloak it is the magnitude as feet, the engine's reach (1.6.1170), and the area only without a magnitude. `lasts` in seconds, 0 = no lasting time in the records. All spells are
counted (`count` lines), at most 40 / 60 / 15 / 40 are listed.
`[use-kinds]`: every Alteration effect of those spells by what it is for; what fits no need is `rest:archetype=<number>`. At most 6 spells a line.

`area.live`: Guardian Circle, else Circle of Protection, is cast on the follower (it helps, it harms nobody living), a mudcrab is placed so that he
walks away, and the circle's own reference is watched: the place is judged until he is 200 units off (PASS: it did what its records say), and it is then
**followed until it is gone, at most 90 s**. **No cloak is cast**: the ones of the base game hurt what stands near; the census counts cloaks that harm
nobody, so a later test could take one. `magicka.direct` waits until every circle of his is gone. Every radius in these lines is in units. The fight also
gives the `fight=1` lines of `[light-why]`.

**His own casts.** The circle is taught to him, his magicka is kept full, and a temp row casts it on himself whenever the foe is within 250 units. That row stands above the attack row (an active Attack
hides every row below it). The row and the lent spell are taken back on every end. So the
`end` line says how often the claim road (or the direct road, which has its recast lock) casts it again in one fight. `casts=` = the larger of `events=`
(the engine's spell-cast events of his, from 0.5 s after the test's own cast) and `newCircles=` (further circles of his seen in the world within 4000 units). It is printed as `casts=>=N`, a **lower limit**: a cast that raises no
spell-cast event, or a circle that replaced one before it was seen, is missed. `casts=not-asked`: none counted and at no look was a foe he fought within
250 units, so the row never held and nothing can be said about a second cast.
`gone=`: seconds from the test's cast until the first circle was deleted or disabled (or no longer resolved at the end of its life); `never(watched N)` =
still there after 90 s; `lost@N` = no longer to be seen before its life was over (its cell left, or he went away): **not** a measured end; `not-seen`.
A further cast may itself remove the first circle: read `gone=` with `casts=`.
His row can cast up to the moment it is taken back, so circles of his are looked for **6 s longer after the run**. One that lands then is followed like
the others (`another circle of his` line; the `end` line is already printed and does not count it) and `magicka.direct` waits for it: up to 6 s more
before that test can start, and longer while such a circle stands.

```
[area-census] spell=0005DD5D 'Flame Cloak' kind=follows why=cloak radius=213 lasts=60 shape=Cloak hostile=1
[area-census] count fixed:spawned-hazard=9
[use-kinds] kind=armor spells=6 effects=6 harms=0 lasts=30-120 spell=0005AD5C,0005AD5D
[area-live] 000A2C94 cast=000E0CCF said=fixed why=spawned-hazard radius=320 lasts=60
[area-live] 000A2C94 area=FF00123A seen=0.3 lasts=60 radius=320 fromCaster=4
[area-live] 000A2C94 another circle of his: FF00123B t=21.4 fromFirst=380
[area-live] 000A2C94 end said=fixed casterMoved=412 areaMoved=0 age=8.2 seen=1 verdict=confirmed gone=60.1 casts=>=1 events=1 newCircles=1
```

### 16.3 `arm.search` (`TestsArmSearch.cpp`), up to 2 min 45

What a fighter without a weapon does when one lies near. The game's search and where it keeps its choice: `Docs/research/2026-12/weapon-search-re.md`. The
choice itself sits on the behaviour thread's stack and cannot be read without a new hook, so **there is no line for it**; what is seen is what he does.

The scene: one bandit (Skyrim.esm `0x0003DE72`), set on the follower by the runner, loses his weapons; one iron sword is laid 220 to 480 units of walk from him,
owned by his own base so that no follower takes it. Up to three times, 40 s each. Nothing steers him. The sword is taken away after each trial, wherever it
is (a member of the party who took it loses that very sword again: it carries the name `MFO test sword`, so his own iron sword is never touched). A save made during the test keeps the sword lying there: one iron sword.

`[arm]` = one trial, times in seconds from the moment the sword lay there, `-1` = did not happen. `out=`: `took-it`, `went-but-did-not-take-it` (came
within 160 units), `never-went`, `someone-else-took-it`, `void` (dead, or out of the fight half the time). `setOff` is INFERRED from his feet: the start of the
approach that he did not break off (`turnedBack` counts those he did). `reach` within 120 units, `used` the game's activate event, `took` its container
event, `worn` its equip event, `swing` his first blow after it, `fists` blows before it. `animEvents` = events of his animation graph between reaching it and
having it, without footsteps and sounds; the `events=` line names them: that is how a pick-up animation shows. `[arm-way]` = twice a second.

```
[arm] 000A2C94 foe=FF001240 trial=1 out=took-it way=310 gap=296 foeGap=420 setOff=0.8 (inferred) reach=2.6 used=3.1 took=3.1 worn=3.2 swing=4.9 fists=0 turnedBack=0 nearest=38 animEvents=2 note=-
[arm] 000A2C94 foe=FF001240 trial=1 events=PickUpStart@2.71,PickUpItem@3.08
[arm-way] FF001240 trial=1 t=1.5 gap=214 foeGap=380 speed=310 attack=0 fight=1 armed=0
```

### 16.4 `arm.follower` (`TestsArmSearch.cpp`), up to 1 min 30

Does the game make a **teammate** without a weapon look for one, does he take the unowned sword, would he take the owned one? Once. **No follower of yours
is asked to give anything up**: the test spawns a **stand-in** of its own (Skyrim.esm `0x000510C2`, a farm hand with no faction, weapon, script or package)
beside the follower it was picked on, and no item of a real follower is moved, stored, dropped or changed.

The stand-in is told "dismissed" first (`WaitingForPlayer` -1, `Followers.cpp` `IsEligibleFollower`), and only when that reads back he is made a teammate of
the player with `Actor.SetPlayerTeammate` (nothing in MFO or the other tests makes a teammate). So MFO's roster, classes, storage, loot, equip and outfit
roads do not take him (`roadsOff=1`; if the roster ever does, the run ends). He is made brave and lent health, and the mudcrab is set on him.
The follower it was picked on gets one temp row (foe any: attack), so the run is in exclusive mode: his own rows and potions rest, he only attacks. A
follower with a bow in his hand is not picked, his own arrows would be used up. The row is taken back on every end. For such a run the runner lends the mudcrab 36000 health, so
that the party does not kill it before the 40 s are over.
Then two iron swords are laid 150 to 450 units of walk from him, 200 apart: the nearer one is **owned by a stranger's base** (Skyrim.esm `0x0002D1FC`,
nobody of it is there, no crime faction), the farther one by nobody. Both carry the name `MFO test sword`. 40 s. Nothing steers him.

**A short watch is no answer.** With nothing taken, a watch that ended before its 40 s (someone died, the cell changed) is a RETRY with the reason and
`valid=0`, never a stored `took=none`. So a run in which he takes nothing now lasts the whole 40 s (before, the mudcrab could die after about 15 s).
**Time added** to the session: about 25 s a try with nothing taken (three tries at most), 6 s after `area.live`, and about 30 s of cleanup in the rare case below.

**His end.** At each cleanup he is told "no teammate" (`SetPlayerTeammate` false), whether or not the flag reads true yet. He is deleted only once the
flag reads false and his disabling has been seen. A flag seen true and then false: deleted after about half a second, as before. A flag never seen true
(the run ended while the "teammate" call was still queued): waited for 1800 cleanup passes, about 30 s at 60 frames a second, then deleted if it still
reads false. **At that bound with the flag still true (or him not disabled) he is not deleted**: an `ERROR` line says so, his row stays in the ledger, and
the next load of a save that holds him tries again (while it fails, no test starts). Do not keep playing on such a save.
Before he goes, whatever he carries that is neither a named test sword nor what he came with (a loose weapon that turned up later and that he picked up)
is put down where he stands (`[arm-f] ... put down where he stands`). After a load of a mid-run save what he came with is not known any more: all of it
but the test swords is put down.

**Gone on every end** (verdict, timeout, abort, stand-in or follower gone, cell change, and after a load of a save made during the run): the stand-in, both
swords and the mudcrab are `spawn` rows of the fixture ledger. A sword is removed from a pack only by its name, never by its base form: your own iron
swords stay. A **release** DLL does not read the ledger: do not keep a save made during the run (it would hold the stand-in, the swords and the mudcrab).
Not run (RETRY): a loose weapon within 2500 units, no two places for the swords, the stand-in did not become a teammate or did not fight. Also RETRY, after
the swords lay: the place has an owner (the unowned sword would be somebody's).

**The bounty.** A teammate's theft is charged to **you** when you are seen. Your crime gold (all factions) is logged before and after on every end; a rise
is a **FAIL**. -1 = not read (only 1.6.1170 / 1.6.1179 are verified for it). The bounty is not paid back by the test.

**What this cannot tell:** what one of your own followers would do. His combat style, perks and packages are his; the stand-in has a farm hand's.

One line. `took=` none / unowned / owned / both / unknown (he has a sword and nothing says which); `ownedTaken=` 1 / 0 / -1 (unknown). `setOff` is
INFERRED from his feet (as in 16.3); `reach`, `had`, `swing` in seconds from the moment the swords lay there, `-1` = did not happen. `walk*` = the walk to
each sword, `near*` = how near he came to it, `foeGap` = the foe's distance then. `inFight` = looks in combat of all looks. `ownedCrime=1` = the game
itself calls taking the owned sword a crime. `standIn=1` = a stand-in, not a follower. `spells=1` = he had a spell in a hand (then he may rather cast than
search), `by` = someone else who took a sword (0 = nobody), `note` = why the watch ended.

```
[arm-f] FF001248 foe=FF001250 setOff=1.1 (inferred) took=unowned ownedTaken=0 reach=3.0 had=3.6 swing=5.2 walkUnowned=360 walkOwned=240 nearUnowned=44 nearOwned=190 foeGap=130 watched=5.3 inFight=52/52 roadsOff=1 ownedCrime=1 standIn=1 spells=0 by=00000000 bountyBefore=0 bountyAfter=0 valid=1 note=-
```

## 13. The Deck measuring session (dev builds only)

Load the save and leave it running. The measuring is passive: main-thread reads and log lines, no hook, nothing saved. The one write: once a
follower holds the self-test rule, a player under 40% health is filled up (`[session] player topped up #n`; damage restored, no god mode, no setting;
a single blow from above 40% can still kill).

**On screen.** A message at the start, at each further tenth of the session, when the repeated tests are through, and, repeated once a minute, when
he can quit: "everything is complete" (repeats through and no run for 3 min) or "nothing more is running (N% done)" (no run at all for 10 min).

**Order of play.** `dev.ray_census` once (out of combat), then the five iaus-five probes `light.point`, `area.census`, `area.live`, `arm.search`, `arm.follower` (section 16, about 8 min), then `magicka.direct` (section 15, about 50 s), then the nine `foe.watch_*` tests (section 14, under about 40 min), then the six `foe.probe_*` tests (section 17, under 10 min), then `run.hide`,
`run.hide_order` and `run.step` (they make the hiding searches, so a session stopped early has `[hide-ray]` lines), then the rest of the registry. The ten strict movement tests keep their code and `kRepeat` rows but are not scheduled (their results are final): `kRepeatTuning.movement = true` brings them back, again and again until each has 20 counted legs, ahead of the rest. `selftest/Repeat.cpp` holds the plan's state, `MeasureStats.h` the plan: `kRepeat` (test, legs a run, its own target if not 20), `kRepeatTuning` (
rounds of 10%, a test closes after `MaxRuns` runs, 4 runs in a row with no leg, or 30 min of runs; everything closes at 180 min of runs). The test
furthest behind goes first; followers take turns. Counts are per load (a load starts them again). TO ADD a repeated test: a row of `kRepeat` and a
`Repeat::Leg` call where its leg is judged. **How long:** everything up to and with `foe.probe` is through after about 52 min (under an hour if no intruder holds a test), so
that much of a session already has every one-time measurement; the hiding tests and the rest of the registry follow (the pauses of 10 to 15 s between runs come on top). Lines: `[session] START`, one after every run, one with every test's count every 5 min, and last
`[session] COMPLETE`. Stored results of earlier sessions are counted apart (`this load:` in the totals).

| Tag | One line per | Fields to know |
|---|---|---|
| `[hit]` | weapon hit on a follower or on a follower's current target | 300 ms later: `sp` / `hp` = the last sample before > first after (`gap` ms apart), `stag` / `recoil` then and `after`, `guard` still up, `hd[...]` = HitData (1.6.1170 only; `none` = it did not name this pair) |
| `[own-guard]` | change of blocking state; one summary a fight | `owner=MFO` while a Block hold stands |
| `[push]` | stagger, recoil, knockdown, own attack | `moved`, `dir` (degrees off his heading at the start, + right), `peak`, gap to his target before > after, `also` = other push kinds that ran at the same time (their lines cover the same travel: do not add them up) |
| `[weapon-out]` | weapon leaving a drawn hand | `cause` disarmed / bound-ended / spell-in-hand / other-item-in-hand / hand-empty / swapped, `by` mfo-cast / mfo-block / foe / unknown; `inferred=1`: both are read off the hand's state, not observed |
| `[no-start]` | move order not under way after 3 s, or gone before it was (from 1 s of waiting, `kNoStartLogMs`) | `cause` = Harbinger's `notCarriedWhy` name (`none` = it gave none) |
| `[foe-cover]` | episode of a foe behind something solid; one summary a fight | 3 heights of his standing body (feet, torso, head) from the follower's eye, about twice a second; behind cover needs the torso hidden; `hidden` / `always` = heights hidden at any / every sample; the summary counts samples per height, `low` = hidden without the torso; `by` foe / follower / both / pushed / unknown |
| `[hide-ray]`, `[hide-sum]` | tested hiding place and foe; hiding search | each height: `L<layer>@<fraction> ref base n=<passes>` or `clear`; first 8,000 per game session |
| `[census]` | point pair of `dev.ray_census` | the same three heights |
| `[measure]` | minute | lines written, lines dropped by the budget |

A throw inside the sampler is logged (`[measure] the sampler threw`) and measuring goes on; 10 frames in a row stop it for the load.

**Cost.** Measure lines are capped at 40 a second (160 burst; dropped ones are counted). `[hide-ray]` / `[hide-sum]` and `[census]` are outside that cap
and bounded by 8,000 lines a game session and 1,000 lines once.

## 14. foe.watch: natural fights for the simulator's enemy rules (dev builds only)

What real enemies do, so that the enemy rules read from the game can be checked. Nine groups, early in the session (section 13), round by round, so a
session stopped early has data for every group. A run: foes of ONE base form (allies of each other) are placed 420 to 1050 u away on walkable ground, the fight
is started ONCE, then they are only watched for 30 s from the first blow, shot or cast (from 10 s after the start at the latest), or until none is left. No foe is
steered, no fight is restarted, nobody is spawned again. The follower under test runs the test's attack row alone (exclusive mode); the other followers fight
as always; the player stands there. `FoeWatchCalc.h` holds the plan (`kGroups`, `kPlan`) and the pure rules, `TestsFoeWatch.cpp` the tests, `FoeWatch.cpp`
the lines, `MeasureStats.h` the counts (`kRepeat`).

| Test | Foes | Runs |
|---|---|---|
| `foe.watch_shield` | 3 humanoids with a shield and a one-handed weapon | 5 |
| `foe.watch_twohand` | 3 with a two-handed weapon | 5 |
| `foe.watch_crowd_player` | 4 melee foes placed around and started on the player | 5 |
| `foe.watch_crowd_follower` | 4 melee foes started on the follower | 5 |
| `foe.watch_flee` | 4 melee foes that die (1,000 health lent in the first cycle, 4,000 after it, not 12,000), in turn Brave (3), Foolhardy (4), Cautious or Cowardly (1, 2). Counts only with contact (a blow, shot or cast) | 6 |
| `foe.watch_archer` | 2 archers | 5 |
| `foe.watch_mage_bolt` | 2 mages with fire-and-forget attack spells only | 4 |
| `foe.watch_mage_stream` | 2 mages with stream attack spells only | 4 |
| `foe.watch_draugr` | 3 draugr with melee weapons | 4 |

**How long.** 43 runs of about 35 s and 10 to 15 s between two (clean-up, the fight's end, the next spawn): 32 to 36 min. No new run starts after 30 min of run time
in all (`foeSec`), after twice a test's runs plus 4, or after 4 runs in a row that did not count, so the whole stays under about 40 min. Refusals
of the spawn gate (a town, a person near by) wait 120 s each and come on top.

**Who.** Base forms of Skyrim.esm as the running game holds them, found by trait: respawning, not unique / essential / protected / ghost / summonable, level 1 to 20 and
no player-levelled, aggression 1 or more, no crime faction, no levelled template; the gear is what outfit and container give on EVERY roll. `[foe-scan]` says how many
fit each group. A group nobody fits: `[foe-scan] SKIPPED <test>: ...`, and the test closes. A base whose foes are dead as spawned (a corpse's: dead within 3 s of the
first frame and never hit, `stillborn=1`) voids the run (RETRY) and is not taken again this load; a foe still loading is waited for 3 s.

**Which runs count.** `[foe-run] end ... | counted`. Any other end (`void: ...` for an intruder or a runner's end, `not counted: ...`) is a run whose lines a script must
throw away. Join on `run=`. `[hit]`, `[own-guard]` and `[push]` (section 13) cover every foe of the run too and carry the same clock `t` (ms) but no `run=`: join them by
foe id and time.

### The lines (a script reads these; times in ms, distances in units centre to centre, `-1` = not known or did not happen)

Once a load: `[foe-head]`, `[foe-settings] name=value ...` (every `fCombat*` / `iCombat*` setting but dialogue, cover, weapon pick-up and flying ones, sorted, many lines),
`[foe-mods] a.dll b.dll(not-loaded) ...`, `[foe-scan]`. Once per style and per attack table: `[foe-style]`, `[foe-attacks]`. The examples show the
FORMAT, their numbers are made up (no Deck session has run yet).

```
[foe-head] runtime=1.6.1170.0 exact=1 hz=per-frame clock=ms(same as [hit])
[foe-style] 0003BE1B off=1 def=0.5 group=0.5 avoid=0.2 score[melee=1 magic=1 ranged=1 shout=1 unarmed=1 staff=1] atkStag=1 powStag=1 powBlock=1 bash=1 bashRecoil=1 bashAttack=1 bashPower=1 special=1 circle=0.2 fallback=0.2 flank=0.5 stalk=0.5 strafe=0.5 flags=0x0
[foe-attacks] race=00013746 attackStart:chance=1,flags=0x0,cone=35,angle=0,stam=0 attackPowerStartForward:chance=0.3,flags=0x4,...
[foe-run] begin run=41 test=foe.watch_shield foes=3 aim=follower follower=000A2C94 playerDist=210 lent=12000 natural=1
[foe-spawn] run=41 foe=FF000D12 'Bandit' base=0003DE68 from=0003DEE5 race=00013746 level=1 style=0003BE1B conf=4 aggr=2 weapon=00012EB7 type=1 wspeed=1.00 wreach=1.00 shield=1 reach=189 radius=24 size=1.00 hp=12035 lent=12000 sp=60 mp=50
[foe-blow] run=41 foe=FF000D12 n=7 ev=attackStart kind=melee power=0 target=000A2C94 t=512340 hit=420 end=1310 next=1640 cut=0 d=131 dhit=118 reach=213 in=1 inhit=1 sp=60 crowd=0 att=2 landed=1 blocked=0 other=0 mark=437 gap[wait=250 walk=80 guard=0 stag=0 notarget=0 combo=0 dmin=118 dmax=150]
[foe-cast] run=77 foe=FF000D40 hand=R spell=0001C789 'Firebolt' stream=0 target=000A2C94 t=733100 ready=610 cast=940 end=1010 states=2>3>5>6 d=702 dend=690 mp=130>105
[foe-switch] foe=FF000D12 old=000A2C94 new=00000014 after=5210 kept=0 run=41 t=515900 | old d=420 see=1 recAge=0.3 cone=1 seenAge=0.0 melee=1 hitAge=1.2 dead=0 | new d=150 see=1 recAge=0.1 cone=1 seenAge=0.0 melee=1 hitAge=-1.0 dead=0
[foe-switch] foe=FF000D12 old=000A2C94 new=000A2C8E after=9800 kept=1 run=41 t=520400 dThen=130/610 | old d=128 see=1 recAge=0.2 cone=1 seenAge=0.0 melee=1 hitAge=0.4 dead=0 | new d=590 see=1 recAge=1.4 cone=0 seenAge=0.3 melee=0 hitAge=4.5 dead=0
[foe-flee] run=52 foe=FF000D20 ev=start t=600120 ratio=0.412 conf=3 mod=0.10 fleeing=1 hp=210 share=20 alive=2 running=1 members=2 targets=4 groupFlee=1 d=190 own=512.0 self=180.0 member=180.0 enemy=1240.0
[foe-move] run=41 foe=FF000D12 way=back t=518000 ms=700 d=120>240 arc=12 target=000A2C94 targetSwing=1 facing=8 guard=1
[foe-crowd] run=48 t=560010 count=3 onPlayer=3 inReach=2
[foe-dead] run=52 foe=FF000D20 t=604000 fleeing=1 stillborn=0
[foe-sum] run=41 foe=FF000D12 sec=34.8 blows=14 shots=0 bash=1 power=1 landed=9 casts=0 switches=1 kept=2 share%[inreach=71 attack=52 guard=14 stag=6 still=40 toward=30 aside=18 back=12] n/min/med/p90[hit=14/390/420/610 end=14/1200/1310/1900 gap=13/16/330/900 wait=13/0/250/500] dead=0
[foe-run] end run=41 test=foe.watch_shield t=541000 sec=36.1 contact=5.9 foes=3 dead=0 gone=0 fled=0 crowdMax=1 frame=16.9 frameMax=41 lines=160 dropped=0 | counted
```

- `[foe-blow]`: one blow and the gap after it, written when the next one starts, 6 s after it, or at the end. `hit`, `end`, `next`, `mark` count from `t`. `hit` = first frame in the hit
  state (a bow: the release); `hit=420~` = that state fell between two frames, the first follow-through frame stands in. `end` = first frame with the attack state
  gone or at NextAttack, where the engine's attack leaf lets go. `gap[]` adds up to `next - end`: `stag` thrown (stagger, recoil, knock-down) before `guard` (blocking) before
  `notarget` before `walk` (target out of `reach`), and `wait` = none of these, in reach. `combo` = the part spent in NextAttack. `cut=1` = thrown out of the attack before its hit. `in` / `inhit`
  = target in reach at the start / at the hit. `dmin` / `dmax` = the target's smallest and largest distance in the gap (-1 = no target). `power` and `ev` come from the attack the game has in hand. A `kind=bash` blow has no hit state (`hit=-1`): use `mark`, the
  engine's own stamp of his last hit frame or launch. `landed` / `blocked` / `other` = hit events on his target / of these blocked / on somebody else. `crowd` = the engine's count of
  attackers on the PLAYER (player+0xAC8), `att` = the group's count of attackers on this target. Timing is one frame fine (`frame=` in the run's end line).
- `reach` is nominal: weapon reach x `fCombatDistance` x size (bare hands: the race's) + both radii (half the wider side of the base form's bounds). The engine
  adds the travel until the hit frame, and 0.9 x reach on the move. In `[foe-spawn]` it is without the target's radius.
- The clock runs on while the game is paused or hangs: throw away a blow or cast that spans a jump when `frameMax` is over 250.
- `[foe-switch]` (MFO-B1164): each change of target, at most one line a second and foe. `after` = ms since his last change. `see`, `cone`, `seenAge` (s) = what he knows of that actor;
  `seenAge` counts from the newest detection stamp seen, so it can be short by about a second. `recAge` (s) = the age of the sight record `see` and `cone`
  come from, on the same clock (the engine's scorer ignores one over 2 s old). `melee` = weapon class in the right hand. `hitAge` = s since that actor last hit HIM (weapon or spell).
  `kept=1`: `new` hit him 4.5 s ago and his target is still `old`; `dThen` = both distances at that hit.
- `[foe-flee]`: `ev=ratio` each time the engine works his side's strength ratio out anew (about every 5 s: the non-flee samples), `start` / `end` when fleeing turns on or off. The lent health is part of his strength. `enemy` = the other side's strength
  (`CombatGroup` +0xD0), `self` = his own (`CombatState` +0x74), `member` = the group's value for him (`CombatMember` +0x08), `own` = the engine's sum: `self` plus the
  `member` value of every group member who is not fleeing. `ratio` is `own / enemy` as of the engine's last work-out, the four as of this line.
- `[foe-move]`: `aside` and `back` episodes of 0.4 s or more. `arc` = degrees around the target, `facing` = degrees between his nose and the target at the end, `targetSwing` = the target was attacking at the start.
- Guard: `[own-guard] <foe> start|end foe t= held= ... targetSwing=`.

**Cost.** At most 25 of these lines a second (100 burst), `dropped=` in the run's end line; `[foe-sum]`, `[foe-run]` and the once-a-load lines are outside it.

**Fields without a name in CommonLib** (`CombatState` +0x00 and +0x24, `CombatGroup` +0xD0, `DetectionState` +0x14 / +0x15 / +0x18 / +0x38, player +0xAC8) were read in the 1.6.1170 executable and are read on that
runtime only (`exact=1`); elsewhere the values are `-1`. A crowd count over 64 refuses itself for the load.

**Not logged.** The engine's own chance numbers (they need calls by address), the other members' strength values one by one, Harbinger's list of foreign hooks (its own log).

## 15. magicka.direct: what a direct cast costs (dev builds only; MFO-B1174, MFO-B1192)

Does a direct cast cost the follower the price, once? `CastSpellImmediate` takes nothing inside the call, the engine pays a concentration channel it leaves
casting (E a second), and MFO deducts the rest (`CostParity::DirectOwed`: price P for fire and forget, P - E on a live channel). The test casts through that road
(`Actuation::CastSelfDirect` / `CastTargetDirect`), reads his magicka and **judges** it (`Judge::JudgePaid`, `selftest/StrictJudge.h`).

**Needs.** A follower out of combat, on foot, who knows or can be lent the spells. He is exclusive (one temp attack row, which never fires out of combat). The two
target trials need a SECOND follower in reach, not in combat; without one they are skipped. Nobody is hurt. The test is a quiet window (no other test runs). Picked
right before `foe.watch_*`; about 50 s. It waits while `area.live`'s helping circle may still stand (it would heal him and bill the cast).

**Set-up.** Spells: Healing (concentration, self, else one of his own) and Healing Hands (concentration, on a target). Lent if he does not know them. His magicka
is lent up to the price (`magickaLendCover`, 16 s of channel) and filled before each trial, and regeneration is held off (ledger kind `norate`).
`SelfTest::g_devNoDeduct` (dev builds only; read by `CostParity::Cost`) switches the hand deduction off for him. `SelfTest::g_devHoldFull` (dev builds only; read by
`Actuation::HealStreamDone`) switches the "no heal on a full recipient" rule off for him as the caster, so a held channel does not depend on anybody's health.

| Part | Spell | MFO's deduction | PASS |
|---|---|---|---|
| `b-conc` | concentration, held 4 s | off | drop within 8% of E x billed seconds |
| `c-conc` | concentration, held 4 s | on | drop within 8% of P x billed seconds |
| `d-target` | Healing Hands at the other follower | on | as `c-conc` |
| `d-proxy` | Healing (self) at the other follower, so through the delivery proxy | on | as `c-conc` |
| `e-full` | Healing asked once with the flag off and him full | on | the road says Declined and the drop is under 0.5 |
| `e-cut` | Healing, flag cleared half a second in with him full, so it ends as heal-full | on | drop within 8% of P x 1 s |

Each runs once. Samples: `before`, `right-after`, `hold` and `release-wait` (every 0.5 s), `end` (2 s after the stream's release). Every `hold` sample reads the
instant caster (casting, on the spell or its proxy) and prints `channel=yes/no`. `drop` = before - end - any cost-parity animated top-up. The billed seconds and
`mfo-took` are what the deduct sites recorded (`CostParity::DevEvents`), never price x the test's clock. A trial is **not judged** (never WRONG) when nothing was
cast, the pool ended at 0, a hold sample had no channel, the release reason was not the expected one (`stale`; `heal-full` for `e-cut`), `e-cut` was released after
the first second, or he was not full for `e-full` / `e-cut`.

**Verdict.** FAIL: any judged trial is wrong. RETRY: a trial could not be judged. INFO: all judged trials right, some skipped (no spell or no second follower).
PASS: all six right.

The examples show the FORMAT, their numbers are made up.

```
[magicka] 000A2C94 spells: concentration 00012FCC 'Healing', on a target 0004D3F2 'Healing Hands', other follower 000A2C9E
[magicka] 000A2C94 trial=2 part=c-conc spell=00012FCC 'Healing' charge-time=0.00 recipient=000A2C94 mfo-deduct=on price engine=5.81 parity=13.69 pool=219 (permanent 219)
[costparity] 000A2C94 direct Healing (00012FCC): price 13.69/s, the engine's channel takes 5.81/s -- charged the difference 7.88/s
[magicka] 000A2C94 VERDICT trial=2 part=c-conc mfo-deduct=on ok before=219.00 right-after=211.12 end=130.70 drop=88.30 billed-seconds=6.54 mfo-took=51.54 top-up=0.00 price engine=5.81 parity=13.69 hold-samples=8 channel=yes declined=false engine-pays=yes
```

## 17. foe.probe: a steered foe (dev builds only)

What foes seldom do by themselves, so foe.watch (section 14) cannot show it: a held guard, a power attack that comes for certain, a foe who stays on
one guarding follower, a shooter at a set distance. ONE foe is spawned by the test and steered through Harbinger claims (`apmf/DevFoe.cpp`); its calls
take no actor, they file on that one spawn and ask at each filing whether he still is one. The follower's part goes MFO's own roads: his Block row, his strict stand (`DevHoldFile`). **Steered data never mixes with natural data:** every line
here has its own `[probe-*]` tag and ends in `steered=1`, the measuring lines of section 13 (`[hit]`, `[own-guard]`, `[push]`, ...) get
` steered=1` at their end from the first frame of a probe to 6 s after it, and foe.watch's sampler never sees this foe. A script for natural fights drops every line with
`steered=1`.

| Test | The foe | The follower | Measured |
|---|---|---|---|
| `foe.probe_guard_shield`, `_guard_twohand` | pinned to him, guards 10 s, three times, 3.5 s between; his stamina is filled up before each guard | FREE: his own gear, IAUS on for the run | what he does first and after how long, what each hit on the guard costs both |
| `foe.probe_power` | two-handed, pinned, a power attack asked every 6 s, eight times (within 230 u) | FREE, IAUS on | what he does between the attack's start and its hit frame, blocked against unblocked |
| `foe.probe_pin_guard` | shield, pinned, otherwise by himself | runs two rows of the test: Block above attack. One guard is up to two windows of `fBlockHoldSeconds` (2.5 s each), then 1.5 s or more of fighting; 45 s from the contact | how often the foe attacks, power attacks and bashes while he guards / swings / does neither |
| `foe.probe_range_archer`, `_range_mage` | pinned, sent to a spot 600, 150, 1200, 2000 u from him, 20 s each with the walk | stands where the fight found him, under his own strict order | shots and casts per distance, the gaps between them, the draw time |

A free run has no temp row (so no exclusive mode); `SetIausCombatOverride` switches his IAUS on and is taken back at the end. A follower with a melee weapon goes first; if
none has shown up for 45 s, anyone is taken (`folType=` says what he holds).

**What he decided and why** is in MFO's own lines, by his id and the time between `[probe-run] begin` and `end`: `[iaus]` (the choice), `[power-attack]` and `[combat-move]`
(power attack, bash: asked, started, refused, hit), `[block]` (his guard), `[disengage]` and `[order]` (his steps away). These lines carry no `steered=1`. With `bIausBashRoad=0` and `bIausGroundRoad=0` (both the default) his IAUS cannot
choose a bash or a step back at all: read a missing one that way.

**How long.** Timeouts 70, 70, 65, 65, 95, 95 s and about 13 s between two runs: 9 min at most. `MayStart`: no run starts that could end after 10 min of wall clock, so a
run that did not count is repeated only while there is room. An intruder's hold (section 8) counts toward them; the run it hits can end late by at most its own timeout. One counted run each.

**Refused.** Harbinger refuses for good (not installed, too old, outranked): the test closes as `SKIP: NOT SERVED: SKIPPED, <verb>: <reason>`. Refused for now (`Busy`,
`NotAttackReady`, `NotReady`): asked again every 0.3 s for 4 s, then that cue is given up. Wrong hands or no power attack in his race (`NoBlockItem`, `NoAttackData`) are this one foe's: the run does not count and the next one takes another base form. Nothing is done by a direct engine write instead.

**Every claim ends** with the run, whatever ends it: `exit=` end, timeout, foe-dead, foe-gone, follower-dead, follower-gone, cell-change, combat-over (no fight 15 s after the spawn, or none
for 6 s), saved, loaded, stopped (the runner: an intruder, the follower dismissed). A run ended by `end`, `timeout` or `combat-over` counts if it has enough; the others never do. `Claims` (`FoeProbeCalc.h`) holds what stands and refuses every ask after the release. A save during a probe releases in the co-save
callback, which is after the actor records are written, and voids the run; Harbinger's own pre-save restore covers what it holds, and a saved foe is removed at the load by the fixture ledger. The
follower's stand and guard end in the test's teardown, at the next step (0.5 s).

**Which runs count.** The lines of a run whose test line says `MEASURED`. Join on `run=`. Times in ms on the clock of `[hit]`, distances centre to centre, `-1` = did not happen. The examples show the FORMAT, their
numbers are made up (no Deck session has run yet).

```
[probe-run] begin run=88 test=foe.probe_guard_shield foe=FF000E10 follower=000A2C94 natural=0 steered=1
[probe-foe] run=88 foe=FF000E10 'Bandit' base=0003DE68 level=5 style=0003BE1B off=0.5 def=0.5 powBlock=1 bash=1 bashAttack=1 weapon=00012EB7 type=1 shield=1 sp=90 mp=50 follower=000A2C94 folWeapon=00013989 folType=1 folShield=1 folSp=160 folIaus=1 steered=1
[probe-hit] run=88 t=812300 by=follower melee=1 blocked=1 power=0 bash=0 guard=1>1 d=118 tgt[sp=90>78 spMin=78 hp=12140>12136 stag=0 recoil=0] att[sp=160>160 spMin=160 stag=0 recoil=1] steered=1
[probe-guard] run=88 n=1 holder=foe onHim=1 t=811000 ms=10016 end=HoldExpired sp=90>31 spMin=31 folSp=160>120 hits=5 blocked=5 byOthers=2 | had=swing first=power after=840 n[swing=3 power=2 bash=0 guard=0 away=0 cast=0 shoot=0] steered=1
[probe-blow] run=90 n=4 cue=2 onHim=1 t=870200 kind=power hit=690 end=1500 d=122 folWas=neither folFacing=9 landed=1 blocked=0 | had=none first=away after=310 n[swing=0 power=0 bash=0 guard=0 away=1 cast=0 shoot=0] steered=1
[probe-pin] run=91 follower=guard sec=31.8 onHim=30.2 inReach=29.4 foeAttacks=6 power=0 bash=1 facing=7 steered=1
[probe-shot] run=92 want=1200 t=951200 kind=shot d=1188 draw=1450 gap=2900 walking=0 steered=1
[probe-range] run=92 want=1200 d=1190 there=1 walk=3900 sec=16.1 state=Holding folStands=1 weapon=0003B562 type=7 bow%=100 shots=5 casts=0 melee=0 first=900 gap[n=4 min=2500 med=2900 p90=3300] draw[n=5 min=1300 med=1450 p90=1600] mp=50 end=time steered=1
[probe-range] run=92 want=2000 SKIPPED no spot: 0 at that distance, 0 without a clear line (navmesh: ...) steered=1
[probe-claim] run=90 t=865000 verb=power-attack refused='Busy' forGood=0 steered=1
[probe-claims] steered=1 released=2 why=end
[probe-run] end run=88 test=foe.probe_guard_shield t=850000 sec=48.9 exit=end contact=5.1 cues=3 lost=0 blows=2 stood=0 released=1 skip='' | sampler steered=1
```

- `had` = what he was doing already when the cue came, `first` / `after` = the first thing he began after it and how many ms later, `n[...]` = how often what until the guard ended (`[probe-guard]`) or the
  hit frame came (`[probe-blow]`). `away` = 60 u farther than his nearest since the cue. An attack that ran on is `had`, not `first`.
- `[probe-hit]`: weapon hits between the two only (the rest of the party: `[hit]`, and `byOthers=`). `tgt[]` = who was hit, `att[]` = who hit: `sp=` before > on the first frame after (`att`: 0.4 s after), `spMin`
  = the least in those 0.4 s, `stag` / `recoil` = seen in them. `guard=` before > 0.4 s after.
- `[probe-guard] end=`: `HoldExpired` = he held it out, `HoldBroken` = stamina ran out, sheathed, or died; `lowered` = the follower's own guard came down. Harbinger raises a guard a stagger knocked down again inside the 10 s.
- `onHim`: 1 = the foe was fighting the follower when the guard or the blow began (`[probe-pin]`: seconds of it). A line with 0 says nothing about the follower; `[probe-pin] foeAttacks` leaves those out.
- `[probe-claim] verb=refill`: the foe's stamina was filled before a guard; `verb=heal`: the follower was healed (below half). Values that rise there are the test's doing.
- `[probe-blow]`: EVERY attack of the foe, not only the asked ones; `cue=0` = his own idea. `folWas` = the follower at its start, `folFacing` = degrees between the follower's nose and the foe.
- `[probe-pin]`: three lines at the end. `inReach` = seconds within 230 u; rate = `foeAttacks` / `inReach`. The rule read from the game expects `bash=0` for `follower=guard` with a small `facing`.
- `[probe-range]`: `sec`, `shots`, `gap`, `first` count from his arrival (`there=1`) or from 8 s after the start (`there=0`: use `d`, not `want`). The game's own chance
  numbers are not read: rhythm and share are what shows. `folStands=0`: his order did not stand all the time, use `d`.

**What Harbinger cannot do today** and is therefore missing: a plain attack on cue, a foe's facing, a distance kept from a MOVING target (the follower stands instead).
