# T2 classes audit (read only), 2026-12-15

Scope: the nine T2 classes (Knight, Warrior, Mercenary, Archer, Thief, Evoker, Conjurer, Healer, Warlock) against what is advertised, what is implemented, and what proves it (sim and DEV self-test). Origin/main at 5cd58499. Nothing was run. All sim numbers are from `tools/iaus_sim/baseline_v4_builtin.txt` (balanced cell unless named). Field evidence is `_deploy/1214b, 1214c, 1215a/evidence.md` (Deck, DEV build).

## Where the advertised text lives (the player-facing sources)

1. Perk descriptions on the Deck: `CLASS_CARRIER_NOTES` in `MFO_GenerateESP.py:2603-2626` (generated into the perk DESC) and the once-per-session log `kMissing` in `native/classes/Carriers.cpp:88-98`.
2. The design promises: `Docs/research/2026-11/class-walkthrough-decisions.md` (marth's rulings per class, lines 10-66) and `class-perks-packages.md:184-298` (package + default gambits).
3. The in-game default gambit rows: `native/classes/ClassTable.cpp:104-166`, laid down by `native/classes/Defaults.cpp`.
4. The sim's own statement of each class: `tools/iaus_sim/Playstyles.h:90-125` (what he does, what he must not do, with numeric checks). This is the best written "advertisement" and is the sim's acceptance list.

Finding: there is no board or README text per T2 class. The board only shows the gambit rows and `bClassInfo` HUD line. The Nexus text (`assets/8-20-26-nexusdesc`) predates classes. So the player reads only the perk DESC and the rows.

## Summary (rows by verdict)

| Class | OK | UNTESTED | BROKEN-SUSPECT | MISSING | rows |
|---|---|---|---|---|---|
| Knight | 3 | 4 | 2 | 0 | 9 |
| Warrior | 3 | 2 | 1 | 0 | 6 |
| Mercenary | 2 | 2 | 2 | 0 | 6 |
| Archer | 1 | 4 | 1 | 0 | 6 |
| Thief | 0 | 6 | 1 | 1 | 8 |
| Evoker | 1 | 3 | 1 | 0 | 5 |
| Conjurer | 1 | 3 | 2 | 1 | 7 |
| Healer | 4 | 1 | 1 | 0 | 6 |
| Warlock | 1 | 3 | 2 | 0 | 6 |
| Total | 16 | 28 | 13 | 2 | 59 |

Read this as follows. "OK" means implemented and a sim metric or a DEV test supports it. "UNTESTED" means implemented with no proof either side, or proof only that the thing exists. "BROKEN-SUSPECT" is mostly sim metrics that miss the class's own Playstyles.h check, plus failed DEV tests. Important caveat: the baseline file is one cell family and I did not run the class report, so a SUSPECT from a sim number means "the stored baseline does not meet the stored check", and the first action is to run the class report and read it, not to assume a code bug. `powShare%` is time weighted (`sim.cpp:149`, body seconds in Power over Swing plus Power), while the ch.18 cap is a count share over the last 8 attacks (`World.h:1134`), so powShare thresholds in Playstyles.h are probably mis-specified rather than the code wrong (a power attack lasts longer than a swing).

## Cross-class findings (read first)

1. **Stale Todo rows that drop real behaviour.** `Todo()` rows are never applied (`Classes.h:113-123`, `Defaults.cpp:69`).
   - Conjurer `kTodoNoSummon` (`ClassTable.cpp:146`, G5): `Vocab::kCondSelfNoSummon` exists (`Vocabulary.h:202`), is on the board (`Board_internal.h:260`) and is evaluated (`Evaluator.cpp:866`). So the "summon when none active" row can be a normal `G(...)` row now. Today the Conjurer's applied default table has NO summon row (only attack spell, magicka potion, dagger). Summoning then depends only on IAUS.
   - Conjurer `kTodoFoeHitsMySummon` (`ClassTable.cpp:147`, G6): `Vocab::kCondFoeAttackingMySummon` exists (`Vocabulary.h:180`, `Evaluator.cpp:48,443,579`). Same fix. Necromancer and Sorcerer carry the same two Todo rows at `:211-213,232` (T3, out of scope but same one-line fix).
   - Thief `kTodoSneak` (`ClassTable.cpp:133`, G1): `Vocab::kActSneak` exists (`Vocabulary.h:266`). This one is harmless today because `Defaults.cpp:369` lays `cond.always -> act.sneak` into the logistics table for any `kSneakAlways` class. The Todo row is dead text and can be deleted. (Master Thief and Nightingale `:197,276,283` the same.)
   - Not stale (action still missing): `kTodoShout` G8, `kTodoMark` H-MARK, `kTodoCorpse` G7 (reanimate has a manual test so check), `kTodoChargeAtMe` G11. All T3 or above.
2. **Stale player-facing text.** The Conjurer and Healer perk DESC tell the player "MISSING: the low chance of being targeted" (`MFO_GenerateESP.py:2609-2610`) and Carriers.cpp:92-93 logs it as missing, but the class aversion claim is built and field-checked (`apmf/AversionClaims.cpp:89 WeightFor`, `Config.h:964`, DEV `t2.aversion_claim` PASS on 1214c). Text fix, S.
3. **Thief passive is not carried.** "Sneaking movement 30% quieter" has no carrier (`Carriers.cpp:91`, no `'thief'` in `CLASS_PASSIVE_FX`, `MFO_GenerateESP.py:2573-2597`). The sim still models it (`RealClasses.cpp:141`, `noiseClass = 0.70`), so the sim overstates the Thief's stealth.
4. **No class-specific in-game proof of any T2 combat ability.** The 17 `t2.manual_*` entries (`selftest/TestsT2.cpp:583-610`) and `ch18.power_floor`, `taunt.pull`, `g10.will_work`, `auto.control_target`, `iaus.exploit_rows`, `retreat.flee_hold`, `g9.cooldown` (`selftest/Tests.cpp:757-770`) are MANUAL stubs (they report MANUAL, they do not run). The automated class tests only prove structure: `class.c6_carriers` (Warrior, Knight, Mercenary, Living Legend carrier ranks and perks live, PASS 1214c), `class.scout_speed`, `classinfo.hud_line`, `storage.class_sets`, `t2.aversion_claim`, `t2.block_hands`, `t2.reposition_rules`, `aim.h5_miss_budget`.
5. **Field fails on T2-relevant DEV tests** (not yet fixed on evidence): `t2.reposition_rules` FAIL 1214c ("concentration: want 800/0, got 800.0/320.0", not in the 1215a fail list, re-run to confirm). `summon.count_one_holds`, `count_two_oneshot`, `count_capped` FAIL 1214c ("the row never cast in 45 to 60 s", Conjure Familiar via a logistics row). `bound_bow.fires` and `bound_bow.held_hand` FAIL on 1214c and 1215a ("bound bow in hand: no"). `aim.h5_miss_budget` never ran to a verdict (RETRY, BLOCKED then RETIRED: "player is already in a fight"). `strict.stand_melee`, `strict.release` FAIL (move orders, not class specific).

## Knight

Advertised in `class-walkthrough-decisions.md:10-18`, perk DESC `MFO_GenerateESP.py:2604`, `Playstyles.h:90`.

| # | Advertised | Implemented | Sim | DEV | Verdict |
|---|---|---|---|---|---|
| K1 | "Blocks a lot": a 2.5 s guard when a foe swings in melee, 4 s between raises | Row `ClassTable.cpp:107`, `cast/Fire.cpp:685`, `iaus/SpellBook.cpp:785`, `Catalogue.cpp:375`, `apmf/BlockClaims.cpp` | `guard%` 3.8, `guard2%` 68 (check >=50 OK), `block/min` 0.62, `a.block` 3.9 | `t2.block_hands` PASS 1214c (hand gate only). `t2.manual_block_fight` MANUAL | UNTESTED in game (sim OK) |
| K2 | Taunts whatever attacks an ally | Row `:106`, `cast/Taunt.cpp` via `Fire.cpp:499` | `taunt/min` 1.87 (check >=0.5 OK) | `taunt.pull` MANUAL, listed as failed on the Deck 2026-10-13 (`Tests.cpp:762`), never re-run | BROKEN-SUSPECT (last field try failed) |
| K3 | Blocking stops 15% more damage (passive) | `MFO_GenerateESP.py:2573`, carrier ranks `Carriers.cpp` | none (not modelled as a number) | `class.c6_carriers` PASS (Knight L3 equipped: perks on base, entries live). Magnitude never read | OK (presence) |
| K4 | Short leash, stays by the player | `kShortLeash` `ClassTable.cpp:357`, `classes/Package.cpp:152` | `pDist` 363 (check <=450 OK) | none | UNTESTED |
| K5 | Bashes, little circling, no flank (CSTY data) | `MFO_GenerateESP.py` CSTY per class | `bash/min` 0 (no bash modelled) | `t2.manual_combat_style` MANUAL | UNTESTED |
| K6 | Power attack share max 0.25 | `powerShareMax 0.25` `ClassTable.cpp:357`, `apmf/AttackMix.cpp` | `powShare%` 32 to 41 vs check <=25 (time weighted, see caveat) | `ch18.power_floor`, `t2.manual_attack_mix` MANUAL | BROKEN-SUSPECT (metric or check wrong, resolve) |
| K7 | Never dodges (Avoid Threat 0) | `CLS_AVOID_THREAT` `MFO_GenerateESP.py:2821`, `RealClasses.cpp:148` | modelled | none | UNTESTED |
| K8 | Shield, 1H and 2H, heavy armor only | `kMelee1H2H or kShield` | none needed | `storage.class_sets` PASS (Knight plan) | OK |
| K9 | Attack what hits the player, drink health below 35%, equip melee | `ClassTable.cpp:108-110` | `a.attack` 77, `a.drink_health` 1.5, `win%` 97.5 | shared evaluator tests | OK |

## Warrior

| # | Advertised | Implemented | Sim | DEV | Verdict |
|---|---|---|---|---|---|
| W1 | Melee weapon damage +15% (passive) | `MFO_GenerateESP.py:2574` | none | `class.c6_carriers` PASS (Warrior L7: 21/21 perks, 243/243 entries live, mastered quarter rank right) | OK |
| W2 | Power attack a blocking or a stronger foe, 10 s cooldown per rule | `ClassTable.cpp:112-113`, `Fire.cpp:478`, `SpellBook.cpp:783`, `G9` per-rule cooldown co-save | `pow/min` 8.9 to 11.7 vs Playstyles check <=6.5 (two rules at 10 s each can reach 12/min, so the check may be the wrong number) | `g9.cooldown` MANUAL | BROKEN-SUSPECT (check vs rule disagree) |
| W3 | Power share floor 40% ("if it works", normal attack still fires when stamina is short) | `powerShareMin 0.40` `:358`, `AttackMix.cpp` | `powShare%` 36 to 43 (check >=40) | `ch18.power_floor`, `t2.manual_attack_mix` MANUAL | UNTESTED |
| W4 | Pushes hard, head on, circles and flanks, never backs off | CSTY, `kPsNoRetreat` | `retreat%` 0, `contact%` 81 (>=55 OK), `a.back_off` 0 | `t2.manual_combat_style` MANUAL | UNTESTED |
| W5 | Stamina potion below 25% | `:114` | `a.drink_stamina` 3.8 | none | OK |
| W6 | Weapons 1H and 2H, no shield | `kMelee1H2H` | n/a | `storage.class_sets` PASS | OK |

## Mercenary

| # | Advertised | Implemented | Sim | DEV | Verdict |
|---|---|---|---|---|---|
| M1 | +40 stamina, +25% stamina regen (ability spell) | `Carriers.cpp` ability, no perk | none | `class.c6_carriers` scenario 4 ("Mercenary L5 must carry the full ability spell") PASS | OK |
| M2 | Casters first, then archers, then lowest HP | `ClassTable.cpp:119-121`, `Evaluator.cpp:32-38,562` | `prio%` 44 balanced, 64 natural, 7 to 33 elsewhere vs check >=60 | none | BROKEN-SUSPECT (sim below its own check on 4 of 5 cells) |
| M3 | Backs away (never flees) when two or more foes press | `SpellBook.cpp:774` `backOffPressed` | `a.back_off` 0.77, `backOffOk%` 70, `retreat%` low | `t2.reposition_rules` covers `PressedBackOffNeed` but FAILED 1214c on another case in the same test. `t2.manual_h4_range` MANUAL | UNTESTED |
| M4 | Power share max 0.15 | `:360` | `powShare%` 32 vs check <=15 | MANUAL | BROKEN-SUSPECT (same metric caveat as K6) |
| M5 | Circles wide, flanks, "dodge" | CSTY plus `avoidThreat 0.35`. A true dodge roll was never built (`class-perks-packages.md:216,218` gap G-H3) | modelled as avoidThreat only | none | UNTESTED (and "dodge" is partial by design, say so in text) |
| M6 | Stamina potion below 25%, else equip melee | `:122-123` | `a.drink_stamina` 2.4 | none | OK |

## Archer

| # | Advertised | Implemented | Sim | DEV | Verdict |
|---|---|---|---|---|---|
| A1 | Bow and crossbow damage +15% (passive) | `MFO_GenerateESP.py:2575` | none | c6 does not equip an Archer for carriers. Archer is equipped by `aim.h5_miss_budget` only | UNTESTED |
| A2 | Shoots casters first, then archers | `ClassTable.cpp:125-126` | `prio%` 31 (natural), 4 to 33 elsewhere vs check >=55 | none | BROKEN-SUSPECT |
| A3 | Loots arrows when out | `:127`, `logistics/LootScan` (`Followers.cpp:50` also lays it for everyone) | none for the class (no arrow metric nonzero, `dl.*` all -1) | none | UNTESTED |
| A4 | One-handed melee only, and only when something is within 150 | `kArcherSet`, `:128` | `melee_share` ok, `drawnMelee%` 1.3, `b.melee` 0.7 (check <=12 OK) | `storage.class_sets` PASS | OK |
| A5 | Miss detection and correction (ch.29 aim claim, miss budget 5 of 10) | `apmf/AimClaims.cpp`, `bAimBudget` | `miss%` 19 (check <=50 OK) but `aimFix%` 0, so the sim has no correction | `aim.h5_miss_budget` RETRY, BLOCKED, RETIRED, no verdict yet | UNTESTED |
| A6 | Line archer, holds long range, strafes | CSTY | `b.shoot` 87, `contact%` 26 (check <=20) | `g0b.shooter_vs_melee` and `shooter_vs_mage` INFO with hold FAIL rows (1214c) | UNTESTED |

## Thief

| # | Advertised | Implemented | Sim | DEV | Verdict |
|---|---|---|---|---|---|
| T1 | Sneaks whatever the player does | `kSneakAlways`, `Defaults.cpp:369` lays `always -> act.sneak` in logistics. Stale Todo row `ClassTable.cpp:133` | `sneak%` 100, `a.sneak` 10.8 | none (`t2.theft_gate` d-leg only notes a sneaking follower) | UNTESTED |
| T2 | Sneaking movement 30% quieter (passive) | none (`Carriers.cpp:91` kMissing). Logged once, perk DESC has no thief entry | sim models it (`noiseClass 0.70`) so the sim is optimistic | none | MISSING |
| T3 | One fight in five opens undetected, the other four roll by his sneak vs foes' senses | `classes/StealthEntry.cpp`, MCLS `thiefFights` counters | `opener%` 97 (check >=20, so the number looks too high, check what it counts), `stealthMiss%` 0.8 | `t2.manual_hidden_step` MANUAL | UNTESTED |
| T4 | Dagger when close and flanking, else an undetected bow on the lowest HP foe | `ClassTable.cpp:134-138` | `b.shoot` 62 (>=30 OK), `contact%` ok, `flank%` 0 (Thief does not flank in the sim, Master Thief does) | none | UNTESTED |
| T5 | Steals needed loose items in the dark (cond.dark) | `logistics/LootScan.cpp:1288`, `LootNeed.cpp:71`, witness pre-check | `StealLab.h` (`--steal-lab`, separate run, no baseline line) | `t2.theft_gate` PASS (a, c, d legs only, the owned-container branch "not exercised"). `t2.manual_steal` MANUAL | UNTESTED |
| T6 | Picks locks | `LootScan.cpp:1289` | `dl.pick/f` 0 in the baseline (never exercised there) | `t2.manual_pick_and_offclass` MANUAL | UNTESTED |
| T7 | Breaks off to where nobody sees him and hides | `iaus/Generate.cpp:273`, `Disengage.h` (`kDisengage + kSneakAlways`) | `hide/min` 0.64, `hideOk%` 100, `a.disengage` 2.1 | `retreat.flee_hold` MANUAL | UNTESTED |
| T8 | Power share max 0.20, avoidThreat 0.25 | `ClassTable.cpp:361`, `CLS_AVOID_THREAT` | `powShare%` 34 to 67 vs check <=20 (same caveat as K6) | MANUAL | BROKEN-SUSPECT |

## Evoker

| # | Advertised | Implemented | Sim | DEV | Verdict |
|---|---|---|---|---|---|
| E1 | Destruction magnitude +15% (passive) | `MFO_GenerateESP.py:2576` | none | none (c6 never equips Evoker) | UNTESTED |
| E2 | Fire spell on a fire-weak foe, else Destruction on the nearest | `ClassTable.cpp:149-150`, `Evaluator` `kCondFoeWeakFire` | `a.cast_offense` 28, `resisted%` 1.6 (check <=15 OK), `immune%` 0 | `iaus.exploit_rows` MANUAL. `b1.heal_left_offense_right` PASS (hands) | UNTESTED |
| E3 | Magicka potion below 20% | `:151` | `a.drink_magicka` 0.08 | none | OK |
| E4 | Holds the furthest spell range, steps out of spells | `kSpellRange`, `iaus/Reposition.h`, `Package.cpp` | `contact%` 18 to 27 vs check <=15 | `t2.reposition_rules` FAIL 1214c (concentration range 800/320 vs 800/0). Rule or test is wrong, unresolved | BROKEN-SUSPECT |
| E5 | Disengages with regular movement | `kDisengage` (`:334`), `Generate.cpp:275` | `a.disengage` 0.27, `a.flee` 1.5 | `retreat.flee_hold` MANUAL | UNTESTED |

## Conjurer

| # | Advertised | Implemented | Sim | DEV | Verdict |
|---|---|---|---|---|---|
| C1 | Conjuration 15% cheaper (passive) | `MFO_GenerateESP.py:2577` | none | none | UNTESTED |
| C2 | Low chance of being targeted (ch.32 aversion) | `apmf/AversionClaims.cpp:89`, weight `fAversionConjurer` 0.25 | `averted/f` 0.18 | `t2.aversion_claim` PASS (claim filed, released when mastered-unequipped). `t2.manual_aversion_foes` MANUAL | OK. The perk DESC still says MISSING, text fix |
| C3 | Summons first, re-summons when it falls, stays behind it | Default row is a Todo and NOT applied (`ClassTable.cpp:146`, stale, see finding 1). Only IAUS summon family can cast it | `summonUp%` 14 to 36 vs check >=60, `a.cast_summon` 4.1, `contact%` 14 | `summon.count_*` FAIL 1214c ("row never cast in 45 to 60 s"), `summon.count_capped` too | BROKEN-SUSPECT |
| C4 | Shoots what attacks its summon | Todo row, NOT applied (`:147`). Condition exists | none specific | none | MISSING (row), fix is S |
| C5 | Casts a bound bow or minor Destruction between summons | `:148` attack row, Bound Bow via the hand road | `a.cast_offense` 21 | `bound_bow.fires` FAIL and `bound_bow.held_hand` FAIL (1214c and 1215a) | BROKEN-SUSPECT (the bound bow part, the plain attack row is fine) |
| C6 | Puts the summon on the ground near the foe | perks doc says the ground target is a TODO | none | none | UNTESTED |
| C7 | Dagger when something is on him, spell range, disengage | `:150`, `kDisSpell` | `a.back_off` 2.2, `backOffOk%` 100 | none | UNTESTED |

(Verdict counts above for Conjurer: C2 OK, C1 C6 C7 UNTESTED, C3 C5 SUSPECT, C4 MISSING.)

## Healer

| # | Advertised | Implemented | Sim | DEV | Verdict |
|---|---|---|---|---|---|
| H1 | Restoration 15% cheaper (passive) | `MFO_GenerateESP.py:2578` | none | none | UNTESTED |
| H2 | Low chance of being targeted | `AversionClaims.cpp`, `fAversionHealer` | `averted/f` 0.33 | `t2.aversion_claim` PASS (equipped Healer files the claim again) | OK. Perk DESC says MISSING, text fix |
| H3 | Heals the player below 50%, an ally below 50%, himself below 50% | `ClassTable.cpp:155-157`, heal timing family | `a.cast_heal` 22, `healLate%` 5.5 (check <=8 OK), `heal/f` 4.4 | `b1.heal_left_offense_right` PASS, `costparity.fireforget` pending, `b1a.weapon_stays_right` PASS | OK |
| H4 | Stays near the player, leashed | `kNearPlayer`, `Package.cpp:152` | `pDist` 438 (check <=600 OK) | none | OK |
| H5 | Behind the party, fights only when nobody needs healing | CSTY, last row attack `:159` | `contact%` 12 to 27 vs check <=15, `a.attack` 69 | none | BROKEN-SUSPECT |
| H6 | Magicka potion below 20% | `:158` | `a.drink_magicka` 0.08 | none | OK |

## Warlock

| # | Advertised | Implemented | Sim | DEV | Verdict |
|---|---|---|---|---|---|
| L1 | Illusion affects foes about 8 levels higher (passive) | `MFO_GenerateESP.py:2579` (ModSpellMagnitude Add) | none | none (c6 never equips Warlock). `class.ally_buff_strength` is INFO, magnitude 0.00 on all three phases (1214c) so it proved nothing | UNTESTED |
| L2 | Paralyze or fear the stronger foe first | `Ctl()` rows `ClassTable.cpp:163-164` | `a.cast_control` 5.2 vs check >=8, `ctlFocus%` -1 | `auto.control_target` MANUAL | BROKEN-SUSPECT |
| L3 | Skips a spell that can never work on that foe (G10) | base rule, `SpellBook`/`Evaluator` | `ctrlFail%` 31 (balanced), 44 to 100 elsewhere vs check <=10 | `g10.will_work` MANUAL | BROKEN-SUSPECT (the one advertised "never" rule has the worst sim number) |
| L4 | Keeps an armor spell up | `:165`, already-active gate `cast/Auto.cpp:250` | `a.cast_buff` 2.3 | none (carrier tests cover armor buffs generically, PASS) | UNTESTED |
| L5 | Magicka potion below 20% | `:166` | `a.drink_magicka` | none | OK |
| L6 | Destruction on the nearest, spell range, disengage | `:167`, `kDisDmg` | `a.cast_offense` 1.1 (low, control and heal dominate) | none | UNTESTED |

## To make T2 work as advertised, ranked

Kinds: DEV = new self-test, SIM = sim check or a read of an existing one, CODE = code fix, TEXT = text fix. Size S, M, L. Self-tests follow `Docs/SELFTEST.md` 8.1 (bounded, any follower, marth only boots and loads).

1. **Conjurer applies its summon rows** (CODE, S). Replace the two Todo rows `ClassTable.cpp:146-147` with real `G()` rows on `kCondSelfNoSummon` and `kCondFoeAttackingMySummon`, same for the Necromancer and Sorcerer copies. Test idea: a DEV self-test (below, item 2) equips Conjurer and asserts a summon row exists in his applied combat table.
2. **`class.conjurer_summons` DEV test** (DEV, M). Equip Conjurer L1 on any follower, teach a summon spell, spawn the standard foe, assert a summon cast within 20 s, a second cast within 30 s of the first summon ending, no more than the list limit, bounded at 60 s then FAIL. This also explains whether the `summon.count_*` FAILs (1214c, row never cast) are a road bug. Re-run those three first, they may already be fixed on main.
3. **Resolve the sim SUSPECTs by running the class report once** (SIM, S). The T2 baseline misses its own Playstyles.h checks on: powShare (Knight, Mercenary, Thief), pow/min (Warrior), prio% (Mercenary, Archer), summonUp% (Conjurer), contact% (Evoker, Healer), ctrlFail% and a.cast_control (Warlock). For each, decide check wrong or behaviour wrong. First fix: make `powShare%` count attacks (not body seconds) so it matches the ch.18 window.
4. **Warlock will-work rule proof** (SIM then DEV, M). The advertised "never casts a spell that cannot work" has `ctrlFail%` 31 to 100. Check what the metric counts, then add a DEV test `g10.will_work` that casts a level-capped Illusion spell at a spawned foe above the cap and asserts the row is skipped (no cast, board verdict "will not work"), and at a foe below the cap asserts a cast.
5. **Stale text** (TEXT, S). Drop "MISSING: the low chance of being targeted" from `CLASS_CARRIER_NOTES` Conjurer and Healer (`MFO_GenerateESP.py:2609-2610`, then regenerate the ESL) and from `Carriers.cpp:92-93`. Delete the dead Thief Todo row (`ClassTable.cpp:133`). Mention that Mercenary "dodge" is avoid-threat plus strafe only.
6. **Thief passive** (CODE, L or a ruling). Either build the carrier (needs ModDetectionMovement proven on NPCs, `Carriers.cpp:91`) or have marth choose different text and make the sim stop assuming `noiseClass 0.70`. Until then the sim overstates the Thief.
7. **Re-run the three blocked or never-resolved DEV tests on the Deck** (DEV, S, no code): `aim.h5_miss_budget` (blocked by "player is already in a fight", needs a calm start), `t2.reposition_rules` (concentration mismatch, decide if the test or `SpellRange` is wrong, a code fix of M if the rule is), `bound_bow.fires` and `held_hand` (FAIL on two builds, affects the Conjurer's bound bow row).
8. **Class carrier test for every T2 passive** (DEV, S). Extend `class.c6_carriers` (`TestsDrive.cpp:480`) scenarios with Archer, Evoker, Conjurer, Healer, Warlock L5, asserting each perk is on the base and entries live. Today only Warrior, Knight and Mercenary are covered. Idea: add scenarios 5 to 9 using `ApplyClass`.
9. **Block and taunt automated proof** (DEV, M each). `class.knight_guard`: Knight equipped with a shield, spawn a melee foe, assert `APMFBridge::BlockHoldLive` goes true at least once in 30 s and the guard is released by 4 s each time (bounded). `taunt.pull` exists as a MANUAL stub that failed on 10-13, rebuild it on the same fixture as the Knight test: an ally (the player is enough) attacked by the foe, assert the foe retargets the follower within 10 s.
10. **Power attack mix per class** (DEV, M). `class.power_mix`: equip Warrior, Knight, Mercenary one after another against the standard foe, read `AttackMix` window share over 20 attacks, assert Warrior >= floor 0.40 and Knight <= 0.25, Mercenary <= 0.15 (each leg bounded at 90 s, RETRY if fewer than 20 attacks). Replaces `ch18.power_floor`, `t2.manual_attack_mix`.
11. **Thief road proofs** (DEV, M). `class.thief_sneak_steal`: equip Thief, assert the logistics table holds `always -> act.sneak`, `dark -> act.steal`, `always -> act.pick_locks` and that he is sneaking within 5 s with the player standing (no fight needed). The steal and lock legs need a world item, so keep `t2.manual_steal` MANUAL but add the structural leg.
12. **Healer, Evoker, Warlock hit-and-heal smoke** (DEV, M). One test per class: equip class, hurt the player or ally (fixtures exist: `hurt`), assert the Healer casts a heal at the player within 6 s. Evoker: assert a Destruction cast at a spawned foe. Warlock: assert a control cast at a stronger foe (Q: `auto.control_target`).
13. **Sim gaps to note, not fix now** (SIM, L): the sim has no bash, no real dodge, no aim correction (`aimFix% 0`), no Thief flank, no arrow loot metric, no pick lock exercise in the baseline. None blocks the T2 beta but each is a place where a green sim says nothing.

## Not verified

I did not run the sim or the class report, build, or read any ESL. Sim values are quotations of the stored baseline. The Deck evidence is from the DEV self-test (the only per-class proof that exists), not from a free play session. `Docs/STATUS.md` has no T2 class field verdict later than the 2026-11-12 T2 session notes, which I did not re-read in full.
