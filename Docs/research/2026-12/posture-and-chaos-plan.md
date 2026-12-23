# Posture meter, chaos, heals at an ally: plan for the next simulator slices

2026-12-23, against `main` a868c8ca (SG-4 merged). Plan only, no code. Fable plans, a fresh Opus codes, another Opus reviews.
Owner's rulings: `sim-matches-game-plan.md` "a posture meter in every world" and "as much chaos as a real fight".
Scripts and raw samples: `/mnt/gaming/modlists/Projects/_tuning/chaos/` (not in git). Marks: [R] read from a file, [D] disassembled,
[C] computed here, [A] assumed, [M] a model that must carry its label.

## 0. What the files say that the brief did not expect

1. **The stamina cost of a blocked hit is the ENGINE's, on every list.** [D] 1.6.1170 `0x1404184d0` returns
   `fStaminaBlockBase + fStaminaBlockDmgMult x (HitData+0x5C x HitData+0x54) + fStaminaBlockStaggerMult x HitData+0x68`. Its one caller
   `0x1406b86f9` runs it only when the blocker's stamina (AV 26) is above 0, and damages his stamina by the result. No test for the player
   stands before it. CommonLib names the three fields percentBlocked, physicalDamage, stagger [A: principle 6, the coder checks the fork
   and who writes +0x5C]. **Not yet seen executing (principle 5).** The next Deck run logs it (section 5).
2. **Holding the guard is free for NPCs on LoreRim too.** [R] Requiem's "Exhaustion from Blocking" is `REQ_StaminaConsumption.psc`, a key
   press script on the player (`OnKeyDown`, `Player.AddSpell(BlockCost)`). So the owner's correction matches the files.
3. **Nothing read breaks an NPC's guard at empty stamina.** [D] the engine only stops charging at 0. No enabled DLL does it either.
   The owner's rule says it breaks. That is question 1. The plan builds it as a labelled model.
4. **No timed block for anyone on LoreRim.** [R] `blockOverhaul.ini` and `simple-timed-block.ini` sit in "LoreRim - MCM and INI
   Settings", but none of the 333 DLLs under the mods' `SKSE/Plugins` holds either name (ASCII and UTF-16). `MaxsuBlockOverhaul` is
   animations only. So no timed block is modelled.
5. **Chaos acts only on a follower under a strict order today** (`World.h:930`, `:1272`: `move && x.ctl >= 0 && g_road == Road::Strict`).
   Foes get none. `g_road` is `Off` by default (`Move.h:30`).
6. **`kDrawSites = 37` is in the key of every paired stream** (`World.h:500-506`, `key = bi x (kDrawSites + 1) + site`). Raising it moves
   every legacy draw. New draws must not come from `RP` / `VU` sites above 37 (trap T1).
7. **The Deck's [residue] lines are one line per LEG**: `n` is the samples inside the leg and the value is their mean
   (`native/selftest/StrictKit.cpp:281`, `TestsStrict.cpp:433-439`). The spread inside a leg is not logged.

## 1. Slice A: the posture meter and the price of a blocked hit (before round 1)

### 1.1 The numbers

| What | LoreRim | Tuxborn | Vanilla | Source |
|---|---|---|---|---|
| `fStaminaBlockBase` | 10 (no plugin sets it) | 10 (set) | 10 | [R] winning GMSTs by `extract.py` with a wider name filter, else the exe default in `gmst_defaults.json` |
| `fStaminaBlockDmgMult` | 0.10 (`Requiem.esp`) | 0.25 | 0.25 | [R] |
| `fStaminaBlockStaggerMult` | 5 | 5 | 5 | [R] |
| a 40 damage blow, 60% blocked, stagger 0.25 | 13.65 | 17.25 | 17.25 | [C] from the formula of 0.1 |
| `fStaminaBashBase` / `fStaminaPowerBashBase` | 20 / 40 | 39.99 / 59.99 | 5 / 10 | [R]. The lab types `20.0f` (`Policy.h:468`) |
| `fCombatStaminaRegenRateMult`, `fDamagedStaminaRegenDelay` | 1.0, 0.25 | 0.5, 0.5 | 0.35, 0.5 | [R] cached, already `Rules::combatSp`, `delaySp` |
| `fBlockMax`, `fBlockWeaponBase`, `fBlockPowerAttackMult` | 1.0, 0.5, 0.7 | 90, 0.2, 0.5 | exe 0.75, 0.05, 0.75 | [R]. The block SHARE in the lab is a model (`World.h:1008-1011`): backlog, section 7 |
| Posture meter | Chocolate Poise: base 25, armor 0.02, regen 5% a second, bash 1.0, bow 0.5, creature 2.0, melee 1.0, unarmed 2.5, to player 0.8, to NPC 1.2, weight 1.4, race and weapon tables | none | none | [R] `LoreRim.combatmods.json`, same as the list's `ChocolatePoise.ini`. Already `PoiseRules` (`Data.h:358`, `Load.h:19`) |
| Posture lost on a blocked hit | the blow's poise damage x (1 - blocked share) | | | already `PoiseDamage` (`World.h:936`), from the mod's source |
| Empty posture | one stagger, the meter is full again, no posture damage while staggered (StaggerMode 1 [R]) | | | `PoiseHit` (`World.h:950`). Stagger length 0.5 s + 1.0 s x share is [M] |
| Stagger lock limit | Break Stagger: NPC immunity 2000 ms, base 4000, reduction 1000, reset 10000 | none | none | [R] `StaggerBreak.json`. The logic is in `BreakStagger.dll`: settings only. [M] proposed below |
| Attack against attack | Parrying RPG (score table [R], logic in the DLL) | none | none | NOT modelled. Backlog row |
| Poise perks | `ChocolatePoise - Perks.esp`, `Chocolate Poise Plus.esp` + its KID file | | | records NOT read [A: none]. Backlog row |

Who pays: both sides, player and NPC, for stamina [D] and for posture [R]. Skill and perks change the cost only through the blocked share.

### 1.2 The model, behind three switches (rows in `shipped/ship_rows.py` MODEL, one line each in `Ship.h` `kSwitches`)

- `blockStamina` = `off` | `engine`. `engine`: in `Physical` (`World.h:1006-1012`), when `blocked`, and only if `d.c.sp > 0`:
  `d.c.sp -= base + dmgMult x blockedFrac x (the physical damage before the block) + staggerMult x s`, floor 0, and
  `d.regenAt[2] = now + delaySp` [A: the engine's damage call restarts the delay]. `s` is the blow's stagger figure: 0 until the Deck
  row prints it, a labelled row `blockStaggerTerm` [M]. New `Rules` fields `staBlockBase`, `staBlockDmg`, `staBlockStagger`, `staBash`,
  loaded at `Data.h:697` like `blockPowMult`. `Policy.h:468` reads `staBash` under the switch. Raising or holding a guard charges nothing.
- `posture` = `off` | `list` | `all`. `list` is today. `all`: a world without its own poise config gets LoreRim's, labelled
  `posture=default(LoreRim)` in the mode line (`Ship.h:126`). The twelve scalars are a named constant row set in `Data.h`. The race and
  weapon tables are NOT put in git: the driver passes `--posture-default <LoreRim.combatmods.json>`, and without the file a race falls
  back to its mass (the mod's own fallback, `World.h:842`) and the label says `default(LoreRim, no race table)`.
- `guardBreak` = `off` | `model` [M]. `model`: a blocked hit that takes stamina to 0 drops the guard (`blockUntil = now`,
  `c.blocking = false`), and no guard is raised while stamina is under the cost of one plain blocked blow of the foe he faces:
  `Policy.h` Family::Block returns `Declined` and counts it (`t.blockRefusedSp`, the pattern of `powRefused` at `:428`), and the foe's
  raise at `World.h:1276` is skipped. Why a model and not "free at 0": question 1.
- `staggerImmuneSec` [M], a `PoiseRules` field from the extract (`npcImmunityTimeMs`, player value for the player body), 0 without the
  mod: no new stagger for that long after one ends. If a body field is needed it goes into `Digest.h`'s bindings in order.
- `--ship game` binds `blockStamina=engine`, `posture=all`, `guardBreak=model`. Legacy binds all three `off` and stays bit-identical.
- Foes and followers run the same code: nothing in it reads `role`, except the existing `toPC` / `toNPC`.

### 1.3 What the decision sees

- Stamina: yes, in the game and in the lab. `f.selfStamina` is a fact on every candidate (`KTypes.h:280`, filled `KGenerate.h:348`) and
  `Cons::SelfStamina` reads it (`KScore.h:246`). Whether the Block, Bash and BackOff rows may carry that consideration is table data if
  `KCatalogue.h` `kBlock` / `kBash` list it. If they do not, adding it is kernel text: it rides in K1's one kernel change, switched off.
  **Slice A changes no kernel text.**
- Posture: never a fact. The game cannot read Chocolate Poise's meter (no binding), and a list without the mod has none. So the table
  cannot need it, by construction. A person does feel his own balance, so this departs from principle 13. To close it: a Harbinger ask,
  an actor-generic "stagger meter" fact that is Unknown without a mod. Not before round 2.
- What the table can learn without it: a guard under many blows drains stamina, so SelfStamina, foes on him and the foe's swing already
  carry the signal. That is what a man without a meter on his screen goes by.

### 1.4 The final check under vanilla stagger rules

A driver step `posturecheck` after a round's last stage: every final table and the incumbent are played on the same paired seeds with
`--ship-set posture=off` (the vanilla stagger model, `World.h:1027`). Fail when a cell's J under `posture=off` is below the incumbent's
by more than 2 standard errors of the paired difference. A fail holds the round's tables for that cell and is printed, never dropped.

### 1.5 Files, size, tier

`tools/list_balance/extract.py` (the name filter gains `StaminaBlock|StaminaBash|StaminaPowerBash|fBlock`, tier C, the three caches are
rebuilt by the coordinator: 4.4 s for LoreRim), `extract_combat_mods.py` (Break Stagger), `tools/iaus_sim/{Data,Load,World,Policy,
Ship,ShipTest,GpuRec,Digest}.h`, `shipped/ship_rows.py`, `tune_driver.py` (the check step), `compile_world.py` if the worlds carry
rules. About 350 lines and 150 of tests. Sim rule work: Opus codes, Opus reviews in full. GpuRec gains the fields, so the `WorldHead`
magic (`tools/gpu/w0/WorldFile.h:27`) is bumped once here, w0 itself is not taught the cost (bench only, backlog).

### 1.6 Acceptance, each with a planted defect

| Check | Planted defect that must fail it |
|---|---|
| `proof.sh` on the final SHA: legacy 0 differences | any charge that runs with the switch `off` |
| `--ship-test`: one blocked blow costs the table's [C] value on each of the three rule sets | `staBlockDmg` set to 0, and base charged twice |
| a guard held 10 s with no blow costs 0 stamina | the cost moved to the raise |
| an unblocked blow, a blow outside the arc, an arrow: no charge | `blocked` replaced by `guardUp` |
| stamina at 0: no charge, guard drops under `model`, stays under `off`, no raise until he can pay | the floor test removed |
| a foe that blocks pays as a follower does | the charge put behind `d.ctl >= 0` |
| a Vanilla world under `posture=all`: `poiseMax > 0`, and the mode line carries the default label | the label dropped, or the default applied to LoreRim's own config |
| check 10 of `ship_rows.py`: every copied number matches its source | one mirrored key changed |
| `posturecheck` flags a table made worse on purpose (the incumbent with its Block row removed on a knight cell) | the check comparing a table with itself |
| report, no gate: guarded share, stamina at the hit, guard breaks per fight, J per classless cell and knight, switch on against off | |

## 2. Slice B: chaos as measured spreads (before round 2)

### 2.1 The spreads, extracted here

`_tuning/chaos/extract_spreads.py <run dirs>`, sessions 1222, 1222b, 1222c pooled (Tuxborn on the Deck). Full table:
`_tuning/chaos/spreads-1222.txt`. Samples: `samples-1222.json`. THIN = under 20.

| Quantity | n | median | p90 | worst | Lab today | Shape proposed |
|---|---|---|---|---|---|---|
| attack begun STANDING under an order: carried (u) | 137 | 89 | 311 | 423 | `lungeOut` 60, share 0.5 | mixture: in place (8 u or less) 28% (38 of 137), else the empirical quantile table, split by the foe's distance |
| ... foe within 200 u | 48 | 60 | 127 | 132 | | its own quantile table |
| ... foe beyond 200 u | 89 | 124 | 334 | 423 | | its own quantile table, never past the foe (carried / distance: median 0.45, p90 0.83) |
| ... over 64 u away from the point | 85 of 137 | | | | | follows from the two above, checked |
| attack begun TRAVELLING: carried (u) | 79 | 34 | 183 | 432 | none | empirical table |
| attack begun RETURNING: carried (u) | 56 | 13.5 | 98 | 133 | none | empirical table |
| attack length standing (ms), swings in a row | 137, 284 | 1354, 2 | 2475, 6 | 3028, 11 | by weapon | report only, K2 owns swing timing |
| `startDelay` (s), per leg | 59 | 0.39 | 0.79 | 2.94 | 0.0 | empirical table |
| order accepted to first step (ms, probe P6) | 67 | 690 | 1394 | 4612 | | cross-check of the row above, same table family |
| engine sent on the way (ms, P6) | 72 | 380 | 549 | 636 | `refileStall` 1.1 s | empirical table |
| carried away from the point before the first step (u) | 85 | 1 | 113 | 613 | 0 | 28% over 32 u (24 of 85), then the empirical tail |
| `arriveError` (x arrive radius), per leg | 49 | 0.68 | 1.44 | 1.96 | uniform 0 to 1.0 | empirical table, still capped at the leash (`StrictStop`) |
| `standDrift` (u/s), per leg mean | 39 | 14.3 | 68 | 132 | 0 | empirical table by gait (walk n 26: 13 / 55, run n 12 THIN: 43 / 103) |
| `walkBackSpeed` (u/s), per leg mean | 29 | 73 | 118 | 170 | 150 | empirical table. Today the lab is twice as fast as the Deck |
| `kiteSpeed`, `strafeSpeed` (u/s) | 3, 3 THIN | 98 | 107 | 109 | 150 | fixed at the median, labelled THIN |
| run speeds by kind (1 to 3 each, THIN), path length over straight line (166: 0.99, p90 1.00) | | | | | | no row |
| hit reaction before the first step (ms) | 4 of 85 THIN | 1594 | 2485 | 2738 | | with the stagger row below |
| stagger push (u), from the diagnosis | about 7 THIN | 19 to 118 | | | `displaceU` 0 | uniform 19 to 118, labelled THIN, not logged per event yet |
| `blockedShare`, per leg | 6 THIN | 0 | 0 | 0 | 0.05 | keep, labelled |
| strict Stand R64: time inside, farthest (u) | 13 legs THIN | 48%, 62 | 100%, 120 | 213 | | acceptance target, see 2.3 |
| strict GoTo: stop distance (u), time over limit | 10 THIN | 19, 0.39 | 62, 0.76 | 62, 0.91 | | acceptance target |

Rare cases, as counts:
- an order that ends before any step: 6 of 85 (P6 "ENDED before a step", lived 6.2 s at the median, 8.3 s worst. 2 in 1222, 1 in 1222b,
  3 of 41 in 1222c). The diagnosis counts the known bug as 2 of 83. So `notCarriedShare` becomes TWO rows: `notCarriedBug` (the known
  defect, removed when its fix is in the game) and `notCarriedOther`. Which of the 6 are the bug is not separable from these logs.
- travel refused by the path search 23, lost after following 5, still open at the end 14, against 192 followed (P5).
- the weapon taken out of his hand (the bound bow, diagnosis section 2): 2 sessions, no per-event count. A row at 0 with a label until logged.
- a stall and a swing that throws him back (diagnosis section 3): 1 seen. Same.
- per-leg rows (T9) get their table per LEG: one draw when the order is filed, not one per event.

### 2.2 Mechanism

- `Move.h`: each spread is a named quantile table (11 points, linear between) in ONE table `kChaos[]` next to `kResidue`, with its
  source, n and a THIN flag. To add a spread: a row and its reader (principle 12, written into the "TO ADD" comment and MAP.md).
  A scalar `Residue` row stays as the table's off value, so `--residue name=v` and `residue_arms.py` keep working.
- Switch `chaos` = `off` | `deck` (MODEL row). `off` is today bit for bit. `--ship game` binds `deck`.
- Draws: a stateless hash like `StrictHash` (`StrictWorld.h:24`): `ChaosUnit(F, body, quantity, k)` with `k` a per-body, per-quantity
  EVENT COUNTER, never `F.now` (today's lunge hashes the clock at `StrictWorld.h:151`: two arms whose clocks part lose their pairing).
  The k-th lunge of a man gets the same luck on both sides of a comparison.
- Readers: `StrictWorld.h` (`:42` stop, `:54` start, `:55` not carried, `:114` drift, `:151-152` lunge, `:167` push), `MoveWorld.h`.
- Foes and the free fight: the stagger and recoil push and the hit reaction time apply to every body on every road (`World.h` `Stagger`).
  A lunge matters only where a point or a leash is held, so it stays on the order roads and K2 inherits it for runs on every road. Armed
  humanoid foes use the follower's standing table [A: same attack animations]. Creatures get none until the probe logs a foe (section 5).
- Nothing tidier than the Deck: a table may be replaced only by one with a median and p90 at or above the Deck's lower bound.

### 2.3 Acceptance, each with a planted defect

Tolerance: a simulator figure passes inside the 90% bootstrap interval of the Deck's figure or within 15% of it, whichever is wider.
For every quantity where more is worse, the simulator's median and p90 may never be under the interval's lower bound.
New script `_tuning/chaos/fit_check.py` (reads `samples-*.json` and the simulator's strict test output), 200 legs a test.

| Check | Planted defect that must fail it |
|---|---|
| legacy `proof.sh` 0 differences, and `chaos=off` under strict equals today's strict output byte for byte | a table read with the switch off |
| per quantity with n of 20 or more: median and p90 inside tolerance | the table replaced by its median |
| in-place share of standing attacks 28% inside tolerance | `lungeShare` 1.0 |
| the ceiling rule | every table halved |
| the strict tests replayed (Stand R64 and R32, GoTo, keep, release): time inside, farthest, stop distance, time over limit, median and p90 | lunges off: R64 time inside rises to 100% |
| pairing: two arms that differ in one table knob print the same k-th draw per body and quantity | the draw keyed by the clock |
| the bug row zeroed leaves exactly the other row's rate | one merged row |
| a foe's stagger moves him, and a follower's on the free road | the push left behind `g_road == Road::Strict` |

THIN targets (strict legs: 13, 4 and 10) are reported, not gated, until the Deck session of question 2 exists.

### 2.4 Files, size, tier

`tools/iaus_sim/{Move,StrictWorld,MoveWorld,World,SpotTest,Ship,ShipTest}.h`, `shipped/ship_rows.py`, `residue_arms.py` and its test,
MAP.md. About 400 lines. Opus codes, Opus full review. The game-side logging of section 5 is a separate small MFO + Harbinger task
(selftest and passive probe text, tier B), dispatched first so the Deck run can happen while B is coded.

## 3. Slice C: a self-delivery heal at an ally (before round 2, MFO-B1100, finding F2)

- The game's rule, read: `native/iaus/Candidates.cpp:262-270` asks `Actuation::HealServedAtAlly` ONCE per spell, with the player as the
  probe. `native/cast/HealRoad.cpp:893-908` answers: yes on the heal claim road (`ComposedCast::HealClaimRoadOpen`), yes for a
  concentration heal when the main thread seat is installed, NO for a fire-and-forget heal off the claim road (himself only).
- Lab: `Policy.h` `MakeSnapshot` (lights only at `:216`): a kept self-delivery heal gets `allyRoadOn` = the party when the game's rule
  says yes, `e.reach` = Heal Other's reach (`native/cast/CanAct.cpp:218`). `World.h:1432` and `:1568` land it on the target. Buffs the
  same (`BuffServedAtAlly`, `Candidates.cpp:286`).
- The coder's first step is reading, not code: (1) what `HealClaimRoadOpen` depends on (config key, Harbinger version), so the switch
  `healAtAlly` = `off` | `claim` | `conc-only` is bound to the game's value by a ship row, not typed. (2) The flipped cast's real cost:
  the proxy's magicka cost, charge time and both-hands rule in the claim road and in `ConcProxy`, each a SHIP_NUM or CONSTS row. If a
  cost cannot be read from native, it is a labelled [M] row and a line for the next Deck run, never a silent 1.0. (3) Line of sight and
  the moving target: what the game needs for the proxy to land.
- Files: `tools/iaus_sim/{Policy,World,Ship,ShipTest}.h`, `shipped/ship_rows.py`. About 120 lines. No kernel text (`HealCastableOn`
  at `KGenerate.h:958` already reads `allyRoadOn`). Opus codes, Opus one full pass.

| Check | Planted defect that must fail it |
|---|---|
| switch `off`: `proof.sh` 0 differences | the road filled with the switch off |
| an ally in Heal Other's reach is healed, one outside is not offered | reach left at the self spell's 0, and reach unlimited |
| the pool falls by the flipped cost | cost of the self cast charged |
| the heal lands on the ally, not on the caster | `World.h:1432` left as it is |
| a fire-and-forget heal with the claim road closed heals himself only | every self heal served |
| F2's probe again: healer cells stay above 0 and at or under the probe's upper bound (+4.24 builtin, +4.40 LoreRim, +17.86 Tuxborn, +3.26 Vanilla) | |

## 4. Order, sizes, what waits for what

**A** now (one Opus, the sim tree). **C** next, same tree, a fresh Opus. The game logging task (section 5) beside A, other tree.
**B** after the Deck session, a fresh Opus. A and B are NOT one coder's work: A gates round 1, B waits for data, both edit `World.h`
and the ship table, and a tree takes one agent.
- **Round 1 (gear value) may start after A + EQ-1 to EQ-4 + the small part of SG-5 that closes MFO-B1103** (the manifest names
  `--ship game`, the round runner refuses combat values from another mode). It does not wait for B, C, K1 or the cover slices.
- **Full SG-5** (default flip, baselines, the one re-record) waits for A, C, K1 and RC-S3 (its own plan says so). A and C change the
  ship table, so `kShipHash` moves: SG-5 pins after them.
- **B after SG-5** moves the hash and the baselines once more. B pins its own CPU baselines. The GPU corpus is recorded after B, and
  GPU-R1's fingerprint is written after B (the card work is parked for the master rounds, so nothing waits on this).
- **K1**: no conflict, A, B and C change no kernel text. One rider for K1: SelfStamina on the Block and Bash rows if the catalogue
  lacks it (1.3).
- **K2**: same files as B (`StrictWorld.h`, `MoveWorld.h`). B first, K2 then sends its runs through B's readers. Never in parallel.
- **RC-S4 to RC-S6**: touch `World.h`, `MoveWorld.h`, `Ship.h`. Sequence them with B on the one tree. RC-S5's pose time and B's start
  delay are different rows, do not merge them.
- **Equipment**: EQ-3 edits `Load.h`, `Data.h`, `World.h` and the ship table. A lands before EQ-3 or after it, not beside it. The
  owner's mage ruling (costs covered by gear) meets A at one point: stamina gear now has a price signal, so EQ-4's marginal table must
  be fitted with `blockStamina=engine` on, which the mode gives.
- **Tuner card**: three new switches and the check step show as rows of the mode line. No layout change is planned here.

## 5. What the next Deck run must log (dev gambit rows, boot and load only)

- per blocked hit on a follower and on a foe: stamina before and after, the three HitData fields, recoil and stagger state, guard still
  up or not. This is the observation that 0.1 and question 1 wait for.
- every stagger and recoil: start, end, push distance, who. The attack displacement line (P4) for the foe as well.
- [residue] lines with min, median, p90 of the leg, not only the mean. Each strict test about 20 legs, kite and strafe included.
- the weapon leaving the hand, and an order that never starts, each with its cause tag.

## 6. Traps
- T1 never raise `kDrawSites` and never add an `RP` / `VU` site: legacy moves. The sites up to 37 are in use.
- T2 the stamina charge uses the damage BEFORE the block and before armor only if the Deck row confirms what +0x54 holds. Until then the
  row is labelled, and the [C] test values are computed from the same reading.
- T3 `Stagger` clears `blockUntil` (`World.h:929`). A guard break must not also count as a stagger, or `staggerImmuneSec` hides it.
- T4 the held guard's rest (`blockRestUntil`, `Policy.h:455-458`) and the new "cannot pay" refusal are two reasons. `--guard-why`
  (`World.h:1002`) gets a new code, at the end, so old tallies keep their meaning.
- T5 a foe's raise at `World.h:1276` ends 0.15 s after the hit: its charge must fall on that hit, not be lost to the timer.
- T6 tests go in `ShipTest.h`, never `--util-test` (proof compares that text). T8 the cache is rebuilt by the coordinator: the coder
  writes extract output to scratch, never to `~/.cache`.
- T7 `posture=all` must not touch a list that has its own config, and the default must never be written into a world file.
- T9 per-leg means are not per-event samples (`standDrift`, `walkBackSpeed`). T10 the three sessions are three builds, and the
  swing-chain seat changed between them: a fit says which sessions it used.
- T11 C: the native answer is per SPELL, not per ally. Do not add an ally test the game does not make.

## 7. Backlog rows to file with the merge
The block share from the list's GMSTs. Parrying RPG. Poise perks and the KID file. The posture fact through Harbinger. w0's copy of the
block cost. Chocolate Poise's stagger length. `fCombatBlock*` (LoreRim guards 1.25 / 2.5 / 5 s, the lab draws at `World.h:1276`).

## 8. Questions for the owner (the plan does not wait)
1. **Empty stamina.** The files show no guard break for an NPC on LoreRim: the engine simply stops charging at 0, and Requiem's drain
   while holding is a player script. Your rule says an empty meter breaks the guard. Recommended and planned: keep the break as a
   labelled model in every world (otherwise a drained man blocks for nothing and the tuner will learn exactly that), print its share
   in every round summary, and let the Deck row decide later.
2. **One Deck session for the chaos fit.** Boot and load with the dev gambit repeating each strict test about 20 times plus the new
   block and stagger lines. Recommended: yes, queued on the test list now. Until then B is fitted to the three sessions of 12-22 and
   its thin targets are reported, not gated.

## HANDOFF
- State: plan only. Nothing committed, no repository file changed except this one. No build, no simulator run.
- Outside git, in `_tuning/chaos/`: `extract_spreads.py`, `spreads-1222.txt`, `samples-1222.json`, and the one-off readers
  `gmst_block.py`, `gmst_xref.py`, `gmst_site.py`, `callers.py` (a list's GMSTs to a path you name, engine references of a setting).
- Not read: the poise perk plugins, Parrying RPG and Break Stagger beyond their settings, the proxy cast's cost, `KCatalogue.h`'s
  consideration lists, the 1.5.97 and 1.7 binaries. Next: A to a fresh Opus (sections 0, 1, 6), the Deck logging task, the two questions.

## Owner's rulings 2026-12-23 (they answer section 8)
Question 2: yes, one long Deck session with each strict test about 20 times. Question 1 stays as built: the guard breaks at empty stamina, a labelled model, from his rule of 12-22.
