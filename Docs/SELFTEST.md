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
   `[selftest] ALL DONE: PASS n, FAIL n, MANUAL n (ids), INFO n`. If some test is waiting on an input the runner cannot supply (no class add-on, no second ally, no Harbinger), the same line is printed as `ALL RUNNABLE DONE: ... | BLOCKED n: <id> (needs ...)` once everything else is judged.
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
| pick | Once a second: the first test in registry order (highest value first) that is not complete, not running elsewhere, not backing off for this follower, and whose `precondition()` holds. No test starts while fixtures or class restore points from a load are still being put back. | `[selftest] START <id> (<ref>) on <follower> ...: setup asked: ...` |
| setup (main thread) | Items / spells the follower lacks are added; if the test wants a hostile: the SAFETY check, then the follower is hurt (if asked) and ONE weak hostile is spawned and set on him. Waits up to 10 s. A safety refusal is a RETRY (info level, 120 s backoff), never an error. | `[selftest] fixtures for <id> ...` |
| setup (worker) | Class snapshot, temp rows (front of the table), probe flags. Every step logs at info. | `[selftest] setup <fid>: TEMP ROW uid ...`, `... class snapshot taken`, `... probe ... ON in memory` |
| drive | `step()` every 0.5 s of unpaused run time until it returns a verdict, or the test's timeout fires (`onTimeout()`, default FAIL). A spawn run counts as "in combat" for the first 10 s (the hostile is walking up); a dead hostile is replaced (bounded, default 3, H5 6). | |
| end | **PASS / FAIL / INFO**: complete, kept in the co-save, never run again. **RETRY**: the situation did not allow a judgement (hostile died, pool too low, safety refusal); stays pending, 30 s backoff on that follower. **ABORT**: the follower left / died / lost the rule, or setup failed (error level); stays pending. Every end TEARS DOWN first (rows, class state, probes), then removes the fixtures, the spawn and the damage. | `[selftest] PASS\|FAIL\|INFO\|RETRY\|ABORT <id> <follower> t=<s>: <evidence> \| setup: ...` then `teardown (<id>) ...` lines |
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

**Exclusive tests (`TestDef::exclusive`, the `g0b.*` tests):** start only when no run is live on any follower and the last run's hostile is gone; nothing else starts while one runs, while one waits for the others to drain, or within 45 s of a load or of an exclusive test completing (so they run first, back to back).

**Hostile removal is staged:** the end of the run stops and disables it (the ledger entry stays); a later pass (1.5 s) deletes it once no actor's fight points at it. `SpawnSpec::clearSpot` places it on standable ground the follower sees, or refuses (RETRY).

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
| `skooma.not_drunk_by_ai` | 86e3t1gfq | Skooma x1 (+ 2 minor healing potions if he has no health potion), Flames taught; rows: enemy -> cast Flames, enemy -> attack; spawn, hurt 60% | Skooma count never fell, with drink pressure after >= 20 s of combat (a pool SKOOMA'S RECORD restores under 50%, or a real health potion drunk) | FAIL: the Skooma count fell. RETRY: no pressure |
| `bound_bow.fires` | 86e3t1gfx | Bound Bow (000211ED) taught; rows: enemy -> cast Bound Bow (self), enemy -> attack; spawn; the passive hit sink | a bound bow in a hand, then an ARROW hit by a bound bow from this follower (TESHitEvent sink; bash never counts) | FAIL: the rule fired and no bound bow reached a hand within 15 s. RETRY: no hit in 30 s of bow |
| `hms.cap_holds` | 86e3d6dnv | none (out of combat; a captured HMS record, 2 minutes in the party) | held total <= the cap's player sample + 0.5 after two reads 2 s apart agree, every pool's live base within 0.5 of its held value; or every pool at its floor | FAIL: live base off the held value, or above the sample with a pool above its floor |
| `hms.above_parity_gate` | 86e3jw3b4 | none (same record) | a player level-up happened in the window and the held total stayed <= the new sample + 0.5 (or every pool at its floor) | FAIL: above it with a pool above its floor. **INFO "NOT EXERCISED"** at the end of the window if no level-up happened (the DLL cannot cause one), with the standing numbers and whether the gate is armed |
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
| `storage.decide_store` | 86e3t212u (feat/offclass-storage) | none (pure) | `DecideStore` over 16 rows: planned / unplanned, in class, unrestricted, outranked, tie, margin, factors 1.0, two copies, no storage, classes off, armor kinds | FAIL listing every wrong row |
| `storage.decide_retrieve` | 86e3t212u | none (pure) | `DecideRetrieve` over 7 rows (`saleKeeps` = the sale path's own keep verdict); `classChanged` changes only the reason | FAIL listing every wrong row |
| `storage.class_sets` | 86e3t212u | none (pure, the class table) | `PlannedFor`: Knight + mastered Archer plans the bow, Great Knight is ahead, no unrestricted bit, no mage-root or Dragonborn class; Warrior plans the shield; Evoker plans rated armor only with a mastered non-mage class | FAIL naming the wrong plan |
| `storage.record_roundtrip` | 86e3t212u | IronSword, ArmorIronCuirass resolvable | the STOR v1 codec (no homes table, 2026-11-13) on a byte buffer: identical round trip, two 0xFF ids skipped, flags 0xFF -> 0x03, count 7 -> 1, a duplicate base dropped, itemCount 17 aborts keeping what was parsed | FAIL naming the codec break |
| `storage.chest` | 86e3t212u | none | the MFO storage chest (MFO.esp REFR `0x919`) resolves, its base is a CONT without kRespawn, the ref is PERSISTENT, enabled, not deleted; INFO: pieces stored for this follower | FAIL naming the missing property |
| `storage.chest_roundtrip` | 86e3t212u review F1 | one Iron Dagger (`0001397E`) added to his pack; probe bit `kProbeStorageMove` arms `Storage::DevArmRoundTrip`; out of combat | a REAL round trip by the live road: `Storage::Tick` dispatches `Papyrus::DispatchMoveItem` him -> MFO chest (his count falls), then MFO chest -> him (his count rises; the scriptless chest is the receiver, the F1 binding), each hop in 30 s | FAIL naming the hop that did not dispatch or land |
| `perk.effects_table` | 1dfcuabd2pk (feat/perk-effects) | none (read-only: nothing is given or changed) | his perk-effect table (`iaus/PerkEffects.h`) arrives from the main-thread build; every group is read and every multiplier is finite and inside 0..100; a multiplier that is not 1.00 has at least one entry of its entry point (35 / 85 / 38 / 29 / 39) in his base perks; the real `Generate` + `ScoreOne` on a synthetic one-spell fight score by the live `spell_perks` curve and an unread spell group changes nothing | FAIL names the group, the orphan multiplier or the score that is off, with his whole `[perk-fx]` table as evidence |

### MANUAL (listed, counted in ALL DONE, never run)

Each is logged after every load as `[selftest]   MANUAL <id> (<ref>): the DLL cannot judge it (<why>). LOOK AT: <the exact thing>`. The table is `ManualItems()` in `Tests.cpp`:

`retreat.flee_hold` (an engine Flee cannot be provoked without forcing the AI), `visual.animated_casts`, `visual.frame_hitches`, `ch18.power_floor`, `taunt.pull`, `substrate.ooc_timeouts`, `probe.m0_h3_g11_g7_h5miss`, `log.inactive_winner`, `iaus.scroll_probe`, `iaus.exploit_rows`, `g10.will_work`, `auto.control_target`, `g9.cooldown`, `tailor.compat`, `magicka.cost_capture`, `freeze.batch_a`, `play.batch8`, and the T2 field-session steps (`TestsT2.cpp` `T2ManualItems()`, each names its test-list step): `t2.manual_seat_lines`, `t2.manual_aversion_foes`, `t2.manual_reanimate`, `t2.manual_block_fight`, `t2.manual_block_board`, `t2.manual_power_attack`, `t2.manual_attack_mix`, `t2.manual_combat_style`, `t2.manual_movement_batch`, `t2.manual_h4_range`, `t2.manual_hidden_step`, `t2.manual_teach_spells`, `t2.manual_theft_field`, `t2.manual_steal`, `t2.manual_pick_and_offclass`, `t2.manual_probes`. Several of these (`g10.will_work`, `auto.control_target`) could be automated with a dev counter on the board outcome; they are listed with that reason rather than faked.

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

**Code retest (no INI edit).** `kRetestIds` in `native/selftest/Runner.cpp` (`ApplyCodeRetest`) lists tests whose stored result a fix has made stale. On the first load whose save lacks the marker result `_retest.<tag>` the listed ids are cleared once and the marker is stored (a bookkeeping result with a leading underscore, never counted). To retest a test after a later fix, add its id and bump the tag. Log: `[selftest] code retest _retest.1124c: cleared N stale result(s)`.

**Strict movement order (`strict.*`, `selftest/TestsStrict.cpp`, needs Harbinger ABI 48 `feat/hm1-pa` or later).** Any follower, any place. The player only has to stand near him out of combat; the test lends the weapon, arrows, a temp class and health, and spawns the foe.
`strict.stand_bow` (R 64, R 32: inside >= 97%, max <= R + 15, shots/min >= 0.7 of his free fight in the same test), `strict.stand_melee` (R 64, R 32, foe in contact: inside >= 95% OR every excursion walked back in its distance / 60 u/s + 1 s, attacks/min >= 0.8), `strict.keep` (30 s alone, no second order),
`strict.release` (moves or attacks within 1 s of the release, foe some way off), `strict.free` (free fight before and after; `SetMoveOrder(Free)` is asked and its answer printed, 6 = not served before P-C). Every row: EngineDropped ends the leg as FAIL, arrival within path / 60 u/s + 3 s. One line per leg: `[strict] RESULT`.
Not judged here, read in Harbinger's log (`[move]`, `[moveprobe]`): path restarts, the leaf histogram, the area geometry after the release.
**11-25 (deck-strict-1125 diagnosis, fix list 5).** Bow legs need a LANE: the planner takes only a point whose line to the foe is clear (the foe's own ray to the point, `Sightline::PointSeenNow`, and no teammate within the fire-line pad, `Sightline::TeammateInFireLineFrom`); none = the leg is SKIP with that reason. While held, the lane is read (his own ray + `TeammateInFireLine`); blocked 3 s = re-pointed through `DevHoldRepoint` (at most 2 per leg, the held time stops until he stands on the new point); time with no sight verdict is printed apart as `unknown` and is not in the share; a leg whose lane share ends under 80% is INVALID (runs again, bounded), never a verdict. A hold Harbinger's own `[hold]` watchdog dropped (EngineDropped) is INVALID too: the foe was given up, the leg runs again. Melee rates count SWINGS (entries into a swing or bash state, so a chain of 8 is 8; the line prints `swings`, `longest chain`); a melee leg FAILS when two or more attacks BEGAN (None to attack) 0.5 to 2.5 s into Travelling or Returning, a single one is data (swings already under way and chained follow-ups are data: `swings travelling`). `strict.keep` FAILS under 90% inside whatever the lunge rule says. The release criterion is 1.5 s. Code retest tag `_retest.1125` (`kRetestIds2`) clears only the changed ids: the five `strict.*`, `bound_bow.fires` (a 20000-health foe on clear ground, not the default crab that died in 10 s), `costparity.concentration` (a channel never seen open is a RETRY, not a negative time), `buff.animated_claim_road` (a lasting foe) and `anim.fire_once`.

**Row order.** `r.rows` is the table order: the first row listed for a table is its top row (it used to be reversed). `g0b.*` legs score a spot inside R and inside R + 25 u (both are printed; the verdict is STRICT, inside R only, the R + 25 u number never counts toward PASS).

## 8. Adding a test

1. Pick a FROZEN id (`area.what_is_checked`), it becomes the `'MFST'` key.
2. In `native/selftest/TestsDrive.cpp` (`TestsT2.cpp` for the T2 field-session tests, or `Tests.cpp`), write the functions:
   * `const char* Pre(Ctx& c)`: `nullptr` when the test can start now, else a short static text of what is missing. Stash what you found in `c.s->set[]` / `c.s->n[]`.
   * `void Fix(Ctx& c, FixtureRequest& r)`: the self-setup (section 3): items, spells, `r.rows.push_back(Row(...))`, `r.cls.snapshot`, `r.spawn`, `r.probes`.
   * `Step St(Ctx& c)`: every 0.5 s. `Step::Continue()`, `Pass(e)`, `Fail(e)`, `Info(e)` (a measurement, complete) or `Retry(why)`. `c.hostile` is the live spawned hostile; `c.inCombat` includes the 10 s grace. A test may call the class writers through `ApplyClass()` after its `cls.snapshot`.
   * optional `Step To(Ctx& c)`: the verdict at timeout (default FAIL).
3. Add ONE `Register({ id, ref, needs, timeoutSec, Pre, Fix, St, To });` line. Registry order is pick order.
4. Evidence must let a reader judge without the code: names, counts, times. Never judge from a timer alone.
5. Need a number the DLL does not expose? Add the smallest dev-only read accessor inside `#ifdef MFO_DEV_SELFTEST` in the owning subsystem (section 11), or STOP if it would touch release logic.
6. Add the row to section 4 and to MAP.md section 10.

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

## 12. Dev class equip (card C5c)

The same dev DLL can put a follower into a class by hand: `[Debug] sDevClassEquip` in `MFO.ini` (format, example and warnings in `Docs/INI-REFERENCE.md`). Entries are `<follower>:<class slug>:<level>[:mastered]`, comma separated, follower = `Plugin.esp|HEXLOCAL` or a full hex FormID of the actor ref. It is NOT part of the self-driving flow (the runner snapshots and restores class state by itself) and it WRITES MCLS permanently, so do not set it while running the self-tests.

* Runs on the pump worker from `SelfTest::Tick` (`Runner.cpp`, `DevClassEquipTick`), once per entry per game load, as soon as the follower is a live managed follower and `Classes::Active()`. `ClearAll` (every load) re-arms it.
* It unlocks with `SetUnlocked`, equips through `Classes::EquipClass` (card C12, the road the board card C10 will use, so the class's default or remembered gambit tables are laid down too and `[classes] ... -> <class> -- combat table ...` lines follow), and levels with `ApplyLevel`. Several entries for ONE follower apply in order in the same tick, which walks a class switch (for example `Lydia|...:knight:1,Lydia|...:warrior:1,Lydia|...:knight:1`). Log lines (all WARN): `[classes] DEV equip ...`.
* A release DLL has no `sDevClassEquip`, no `DevClassEquipTick` and no `[classes] DEV equip` string.

## Animation tests and runner bounds (2026-11-24)
* `selftest/TestsAnim.cpp`: `anim.summon_iaus`, `anim.fire_once`, `anim.party_gap`, `anim.party_gap_conc`, `anim.blocked_blast`, `anim.self_blast`, `anim.carrier_pairs`, `anim.ritual_dual`, `anim.census_spells`, `anim.summon_gambit`, `anim.session` (last). Line: `[anim] RESULT <id>: PASS|FAIL|SKIP|INFO`. They read MFO's own log lines through a dev log tap installed in `SetupLog`.
* M4 (self blasts, 11-25): `anim.blocked_blast` now judges the HAZARD arm only (Prune::IsSelfHazardBlock: Blizzard, a damage circle; a taught spell whose static drop is `SelfBlast`, picked at runtime, never by name); it SKIPs when the load order teaches none. Its result was cleared once by the code retest `_retest.1125m4` (`Runner.cpp`, `kRetestIds3`); the other retest lists are unchanged.
* `anim.self_blast` (M4): picks at runtime a taught Self, fire-and-forget, Offense-kind spell with a hostile effect of its own area and no hazard (the smallest guard first), lends it, his magicka (3 casts) and a foe INSIDE its radius (the foe is placed half the radius away). It needs the party OUTSIDE the blast's guard + party pad (the Pre text says how far; it waits up to 150 s for you to walk away, then SKIPs; refused in an inhabited place like every spawn test). LEG 1: a `[buff] ... SELF BLAST ... CLAIM` line, no more casts than claims, the foe hit (his effect or his health), no UNANIMATED. LEG 2: when someone stands in the ring between the blast's reach (+96 units, so a failed guard cannot hurt him) and the party pad for 8 s: no cast after a 2 s grace for a charge already in flight, and `StandingSelfBlast` empty (the claim released). LEG 3: once clear again with the foe alive: a cast within 40 s. A leg nobody stands in is reported as not judged, never forced; the test never moves or hurts the player. It SKIPs with `BlastClaimUnservedWhy` when this Harbinger serves no such blast, and with the reason when Harbinger / the claim road is off. Result line `[anim] RESULT anim.self_blast: ...`.
* `anim.carrier_pairs` (11-30, the driver for Harbinger's `[Probe] bCarrierProbe` P2, double-proxy-plan 2.3 / 8): picks at runtime, by the shape readers and never by name, two Self buffs a tome teaches that share ONE start shape (delivery, casting type, equip slot, ward effect) but run on DIFFERENT engine caster types (`ClassifyArchetype` row; a rowless spell counts as Script, the row Harbinger serves it), a pair with the Script row first. It lends both (and the +50 ability when the two do not fit his pool), puts each on its own Always cast-self row with a 12 s cooldown so they take turns, and spawns a foe. PASS = both cast through their own claims, no UNANIMATED line; INFO = one was cast outside MFO's claim; FAIL = an UNANIMATED line, or not both cast in 60 s of combat; SKIP = no such pair in the load order (or none he can pay for). The comparison itself is in the Harbinger log: the two `[carrier P2] start` lines (caster type, start tag); run with `[Probe] bCarrierProbe=1`.
  * 11-30 rework: the scan keeps EVERY member of every row of a start-shape group (Script groups first). The test picks the pair at run time: no member already up on him, a Script member lasting at least GMST `fCombatMagicTacticalDuration` first (its item lands in list 4), then the cheapest pair. Cost is never a refusal: his magicka is LENT, sized exactly like `anim.ritual_dual` (both costs + max(30, 10%), a PERMANENT modifier, applied before the fight; refused only above the 9000 cap, with that number in the note); the +50 ability is no longer pushed. The SKIP note names each candidate passed over (name, FormID, row, cost, why: up / over the lend cap); the chosen pair line carries both rows, costs, durations and the lend. Code retest `_retest.1201cp` (also for `anim.ritual_dual`).
* `anim.ritual_dual` (11-30, the driver for P3): a both-hands spell a tome teaches (`IsTwoHanded`), the claim road serving it, a self area blast left to `anim.self_blast`, buffs first, then summons, then offense (cast-self row, or a cast-at-foe row for an offense spell), a foe. Its magicka is LENT for a dual cast: his cost of it x the GMST `fMagicDualCastingCostMult` + 10% (at least 30) over his pool, as a PERMANENT actor-value modifier (the engine builds a combat item only when his permanent magicka >= the spell cost) (`FixtureRequest::magickaLend`, `EngineOps::ModActorValueModifier` on the main thread, read back, ledger kind `lendp` (an old `lend` orphan, lent as a temporary modifier, is given back from there)), taken back at the end and on the next load if a save lands mid-test (never below his own modifier from before the lend; a shortfall is an ERROR line). The spell's cost is never changed. INFO only: `dual road entered k time(s) in N s of combat` (his LEFT caster's dual bit rising, sampled every 0.5 s), how often both hands held it, claims, casts, the lend; RETRY when the fight lasts under 10 s. Read Harbinger's `[carrier P3]` lines beside it.
  * 11-30: the pick prefers a ritual he meets the skill for (per effect, `data.minimumSkill` against his `associatedSkill` value, the same read as Harbinger `SkillGateRefuses`); only if none is clean is the first taken, and the note says `skill-gated (AV n need x has y)` (`skill clean` otherwise). The old INFO "the fight ended first; dual road entered 0" masked a missing combat item: now claims > 0 with 0 casts is a FAIL ("claimed N time(s), never cast: no combat item reached the AI ..."); INFO stays only when it cast at least once.
* `anim.census_spells` (11-30, the MFO step of the double-proxy plan package P): lends the five census spells by Skyrim.esm local id (`VanillaForm`: Oakflesh 0005AD5C, Muffle 0008F3EB, Flames 00012FCD, Lesser Ward 00013018, Detect Life 000211EE; any absent or already up is named in the note and skipped) with a magicka lend for two casts of each, each on its own cast row (Flames a cast-at-foe row) with an 8 s cooldown, a spawned foe (the spell-casting bandit mage of Skyrim.esm, so Lesser Ward has a reason to cast; with no such foe in the load order the ward is left out and named in the note). The lend is sized against his PERMANENT magicka too (what the engine admits an item on), and the census note logs each spell cost and his permanent magicka. PASS = all lent spells cast; INFO = some not cast in 45 s of combat (named); FAIL = an UNANIMATED line; RETRY when the fight lasts under 10 s. The table is in the Harbinger log (`[ctcensus]`, `[carrier P2] start`).
* Code retest `_retest.1130cp` (`Runner.cpp`, `kRetestIds4`) clears these two ids once; the other retest lists are unchanged.
* A test that RETRYs 3 times in a session is closed as SKIP (kept as INFO). Town and already-fighting refusals never count. Spawned foe health on try 1 / 2 / 3: 1500 / 6000 / 20000.
* A run with temp rows switches the follower's Sentient AI OFF for the run (an IAUS follower reads no row); a mid-run save writes his own value (`SavedIaus`).
* A hostile that cannot be deleted for 30 s (100 s after a load): one ERROR, a corner message, no new test until a load. Never force-deleted.
* `selftest/NavSpots.cpp` `WalkPoints`: navmesh points by walked distance (main thread), for the cover and flank legs.
