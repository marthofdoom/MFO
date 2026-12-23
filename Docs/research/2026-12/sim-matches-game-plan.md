# Plan: the fight simulator matches the game as it ships

Status: PLAN COMPLETE, 2026-12-22. SG-1 and SG-2 are merged (`iaus-sim-v4.md` 31), SG-4 is built on `feat/sim-ship-rest` (`iaus-sim-v4.md` 35), SG-3 is merged (`iaus-sim-v4.md` 34; it found that foes paid the WHOLE record cost, not the 0.750 of row M6). No code was written with the plan. Read against MFO `origin/main` 3b4681f6.
Author: Fable (plan). An Opus agent codes each slice, another Opus reviews it.
Every file:line below was read in `origin/main` on that SHA. Tags: [R] read in the source, [C] computed here from read values, [I] inferred, [?] not established.
Slice names of this plan are SG-1 to SG-5 (other plans already use S, G, K, R, M, F). "GPU-R1" is the drift gate of `gpu-ground-up-plan.md`. "R1" alone is the movement plan's research note.

## 0. The short version

1. The round's TRAINING arm is the driver's `g3` config, which is the simulator's default (`tune_driver.py:164`, `:1649`, `:1783`, `:1853`). That default is not the game. It plays four roads the game ships OFF behind one switch, a taunt the game ships OFF, a spell cost the game does not charge, and a leash the game does not use.
2. The driver's `shipped` config is not the game either. It is the game of before 11-17b: it passes `--no-fill-swing --no-estimates` while the game ships both inputs ON. Every accepted value is vetoed against a follower who cannot see hit sizes, armor, loss or spell sizes and can never block. With both stale flags gone, `shipped` and `off` are the same command.
3. A finding the brief did not have: the simulator's spell cost curve has the WRONG SHAPE, for followers and for foes. The engine's curve, as disassembled in `native/cast/CostParity.cpp:24-28`, is `(1 - (Base*skill)^Scale) * Mult`. The simulator computes `1 - Mult * (Base*skill)^Scale` (`Data.h:400-402`, which itself says "The SHAPE is UNPROVEN"). On vanilla numbers an NPC at skill 50 pays 0.25 of the base cost in the engine and 0.75 in the simulator.
4. The mechanism: one generated header, `tools/iaus_sim/ShippedGame.h`, built by a small script from `native/Config.cpp` and the shipped INI files through ONE hand-kept table with a row per key. The simulator's switches read it. A check fails the test suite, the proof and the driver's start when a key of the game has no row, when a value moved, or when the binary was built from an older state. To add a switch is one row.
5. No fix of this batch changes `native/iaus/kernel` text. All of them change what a recorded board or world CONTAINS. So the GPU corpus is recorded again once, after this batch and after K1, and before GPU-R1 writes its first fingerprint.
6. Five slices, about 1,350 lines, all in the sim tree, serial. One 15-line move inside `native/cast/CostParity.*` so the cost curve has one text.

## 1. The audit

Game side: `ResetToDefaults` (`native/Config.cpp:425-630`), the key chain (`Config.cpp:140-390`, 208 keys [C]), `out/SKSE/Plugins/MFO.ini`, `out/MCM/Settings/MFO.ini`, `out/MCM/Config/{MFO,MFO_Classes,MFO_Progression}/settings.ini`. The INI layers agree with each other today on every key they share (compared by script, 0 differences [C]). They differ from the compiled default on `bCastSelf` (compiled 0 `Config.cpp:475`, INI 1 `MFO.ini:144`) and the gait keys, none of which an IAUS fight decision reads. 27 keys of the chain are in no shipped INI (so the compiled default IS the shipped value), `bIausHideRoad`, `fChaseMin`, `fChaseMax`, `fClassLeashMult` and `fMeleeReach` among them. 12 INI keys are read by another reader than this chain (the progression keys, two migration marks).

Sim side: the switches of `sim.cpp:882-1102`, `T2` (`Data.h:35-52`), `V3` (`Data.h:57-75`), `V4` (`Env.h:82-97`), `g_stealth` (`World.h:115`), the snapshot builder `MakeSnapshot` (`Policy.h:127-262`).

The configurations the driver runs (`tune_driver.py:164`, same text in `edge_search.py:43` and `proof.sh:48`), each on top of `--world v4`, the train places, and under `--followup` also `--utility team --kits any --protector-fights on --consumables on` (`tune_driver.py:127`). Every round manifest under `tools/iaus_sim/rounds/` is a `--followup` round:

| Name | Flags | Used for |
|---|---|---|
| `g3` | none (the binary's defaults) | every search, train, holdout, confirm (`:1649`, `:1783`, `:1853`, `:1978`, `:3444`, `:3689`) |
| `off` | `--stealth off` | a "loses nothing" gate (`:1660`) |
| `shipped` | `--stealth off --no-fill-swing --no-estimates` | a "loses nothing" gate and the band check (`:1704`), the Knight floor (`:1611`) |
| oracle arm | `gap_cmd`, the same flags plus the oracle switches | the gap, the follow stage, the oracle gate |
| GPU boards | `tools/gpu/dense/rec.py:38-42`: every cell at `g3`, pooled `off` and `shipped`, the strict oracle run, and the EXTRA roads | D1's proof corpus |

### 1.1 Mismatches

Direction is the simulator against the game. "over" = the simulator's follower can do more or pays less than the real one.

| # | Switch or rule | The game as shipped | The simulator | Verdict by config | Bias, size | Fix |
|---|---|---|---|---|---|---|
| M1 | Hide run, flee, back-off (mage and Mercenary), the hidden step. `bIausHideRoad` | OFF. `Config.cpp:508`, no key in `MFO.ini`. One gate `Concealment.cpp:502-505`, read at `Candidates.cpp:609`, `:630-631`. The classless flee sits behind it too | `concealRoad = g_stealth >= 3`, `backOffRoad`, `stepRoad` inside `if (g_stealth > 0)` (`Policy.h:244-262`). Default 3 (`World.h:115`). The three base-off cells get `g.disengage = true` (`RealClasses.cpp:203`) | `g3` MISMATCH. `off`, `shipped` match. Oracle follows the config. GPU `tune.*` boards are `g3` | over. Every disengage class, every caster (back-off), the three base-off cells. The largest: it is in every training fight. Already row A1 of `movement-plan.md` 4.1 | SG-4 splits the switch, SG-1 binds it. F2 and F2b (movement plan) decide the game's value |
| M2 | Sneak held through a fight (card G1). `bSneakInCombat` | OFF. `Config.cpp:571`, `MFO.ini:477`. Read `Candidates.cpp:234` | `g_stealth > 0`: a sneak class holds the stance all fight (`Setup.h:214`), the G2 hold row at 2 (`Policy.h:245`), the flank bonus (`World.h:966`), stealth scenarios in the objective (`sim.cpp:245`, `:304`) | `g3` MISMATCH. `off`, `shipped` match | over. The thief line. Large for those cells: the engine's sneak-attack multiplier and the hold row do not exist for them in the game | as M1 |
| M3 | Taunt. `bTaunt` | OFF. `Config.cpp:455`, `MFO.ini:651`. Read `Candidates.cpp:307`, `Taunt.cpp:440` | `sn.tauntEnabled = c.gate.taunt` (`Policy.h:234`), the table row (`Table.h:130`), the row library (`sim.cpp:742`), base-off gate `g.taunt = true` (`RealClasses.cpp:203`) | MISMATCH in ALL configs, no switch exists. `--taunt-hidden` only hides the facts (`Policy.h:166-167`) | over. Knight, great-knight, templar, ebony-warrior, saint, and melee-off. Decisive for the tank cells: taunt is their first row, and the block's guard-line boost reads own-taunted foes (`KGenerate.h:586`, `KScore.h:265`) | SG-2 |
| M4 | Taunt reach, cap, and the rest of `diag-taunt.md` Q5 rows 2 to 10 | reach 1024 (`Config.cpp:623`), 4 foes (`:624`) | reach 600 (`Policy.h:234`, `:412`, `World.h:71`), no cap (`World.h:1311`) | inert while M3 is off | under and over, see the diagnosis | SG-2 binds reach and cap. The behaviour rows wait for the taunt's return (S-T2, S-T4 of the diagnosis) |
| M5 | Follower spell cost, the pick and the charge. `bFollowerSpellCostParity`, `fMagickaReserve` | ON (`Config.cpp:462`, `MFO.ini:369`), reserve 0 (`:468`). Charge = the player's curve where it is the costlier one (`CostParity.h:9-12`). Pick = the same price capped at his full pool less the reserve (`CostParity.h:17-22`, `CostParity.cpp:307-312`, written into the book at `iaus/SpellBook.cpp:411`) | pick and charge by one NPC-curve cost (`Load.h:306-310`, `:365`, `Policy.h:522`, `World.h:1485`). No player curve is read at all (`Data.h:295`, `:610`) | MISMATCH in ALL configs | by list, pre-perk [C], sim cost over game cost: vanilla values 0.98 to 1.09, Tuxborn 1.01 to 1.28, LoreRim 0.29 to 0.73 (skill 15 to 100). So on LoreRim the simulator's casters pay a third to three quarters of the real price. The cross-world confirm mixes three different errors | SG-3 |
| M6 | The cost curve's shape, every caster, foes included | `(1 - (Base*skill)^Scale) * Mult`, no clamp (`CostParity.cpp:24-28`, disassembled id 26505) | `max(0, 1 - Mult*(Base*skill)^Scale)` (`Data.h:400-402`) | MISMATCH in ALL configs | foes: vanilla values, skill 50: engine 0.250, simulator 0.750 [C]. Enemy casters run dry about three times too soon in the simulator. under (the fight is easier than the game's against casters) | SG-3, own sub-switch |
| M7 | `bIausFillSwing` | ON (`Config.cpp:498`, `MFO.ini:251`, `Fills.cpp:590`) | default ON (`Data.h:156`). `shipped` passes `--no-fill-swing` | `g3`, `off` match. `shipped` MISMATCH: no Block candidate can exist (`KGenerate.h:525`, `:589`) | the `shipped` veto and the Knight floor's "as shipped" column are measured on a follower who never blocks | SG-1 (the flag leaves the config) |
| M8 | `bIausFillArmor`, `Hit`, `Loss`, `Spells` | all ON (`Config.cpp:495-497`, `:500`, `MFO.ini:248-250`, `:253`) | one switch for all (`F.estimates`, `Policy.h:131`, `:179`, `:183`, `:208`), default ON. `shipped` passes `--no-estimates` | `g3`, `off` match. `shipped` MISMATCH | the `shipped` veto is measured on a follower to whom "no spell has a measured size and every choice ties" (the game's own comment, `Config.cpp:495`) | SG-1 |
| M9 | `bIausFillCasting` | OFF (`Config.cpp:499`, `MFO.ini:252`, `Fills.cpp:591`) | always filled, not even behind `estimates` (`Policy.h:165`) | MISMATCH in all configs, but INERT: the only reader is the Bash candidate (`KGenerate.h:606`, `KScore.h:369`) and the bash road is off on both sides | none today. It becomes real the day `bIausBashRoad` is on: then the game's bash never sees a casting foe and the simulator's always does | SG-4 gives it its own switch. Section 5 pairs the two flips |
| M10 | The leash. `fLeashMin`, `fLeashMax`, `fClassLeashMult` | `512 + Of * (4000 - 512)`, where `Of` is his confidence of the moment (`Confidence.h:199-203`), class factor 0.5 (`Scheduler.cpp:428-431`) | a constant 2256, the middle (`Setup.h:51`, `:178`), marked MODEL | MISMATCH in all configs | a hurt or mobbed follower holds near the player in the game (down to 512) and ranges 2256 in the simulator. A healthy one reaches about 3650 in the game. Medium, all cells. The simulator already computes the same `Of` for the chase (`World.h:719-736`) | SG-4 |
| M11 | Hand-mirrored numbers: chase 600 / 3000, class leash 0.5, aversion 0.25, aim budgets 5/4/4/3/1, guard hold 2.5 s, taunt 15 s | `Config.cpp:625-626`, `:567`, `:563-564`, `:558-562`, `:628`, `MFO.ini:457-461`, `:469-470`, `:185`, `:658` | `World.h:736`, `Setup.h:51`, `RealClasses.cpp:150`, `:152`, `Policy.h:427-432`, `World.h:71`, each with a "hand-mirrored" comment | match today | none today. Each is a copy that nothing checks | SG-4 binds them |

Ranked by effect on training [I, no run was made]: M1+M2 (every fight of the training arm), M3 (the tank cells and melee-off), M5+M6 (every caster cell and every caster foe, and differently on each list), M7+M8 (every veto of the `shipped` gate), M10, then M4, M9, M11 (inert today).

### 1.2 Matches, checked

| Switch | Game | Simulator | |
|---|---|---|---|
| `bIausBashRoad`, `bIausGroundRoad` | OFF (`Config.cpp:505-506`, `MFO.ini:270`, `:274`), `Candidates.cpp:323`, `:332` | `g_bashRoad`, `g_groundRoad` false (`World.h:107`, `Policy.h:230`) | match in all three configs. The oracle still offers a bash and a step back as extended actions, by design (`Oracle.h:192-200`, `:258`). See question Q2 |
| `bIausFillMortal` | OFF (`Config.cpp:501`, `Fills.cpp:604`) | `sn.mortal = g_followerDeath && g_mortalKnown` (`Policy.h:230`), `g_followerDeath` false (`World.h:102`) | match, by two defaults that happen to agree. SG-1 binds it |
| regroup, scroll, decast roads, the movement pass | no production caller (`Snapshot.h:320`, `:343`, `:366`, `movement-plan.md` 0.1) | off by default (`World.h:105`, `Env.h:102`, `Move.h:30`) | match. No config key exists yet |
| `bEngageOnSight` OFF, `bJoinPartyFights` ON | `Config.cpp:602-603` | `g_engageOnSight` false (`Data.h:134`), followers always join | match |
| The held guard | no config key: Harbinger serves it and his hands can (`Candidates.cpp:327-330`), the class row decides | `g_t2.block` and a blade drawn (`Policy.h:233`) | match in `g3`, `off` |
| `bIausSpellRange` ON (`Config.cpp:507`) | the range close | `g_t2.range` | match for the close. Its back-off half is M1 |
| `bClassAversion`, `bAimBudget`, `bClassStyles`, `bClassAttackMix` ON | `Config.cpp:557-566` | `g_t2.aversion`, `aim`, `c8`, `dodge` ON | match |
| `bIausReachLearn` ON | `Config.cpp:502` | `g_learnReach = 2` (`World.h:82`) | match (the warm book is a MODEL) |
| `bFriendlyFireHold` ON | `Config.cpp:518` | `g_v3.lof` | match |
| `bAreaSummonsBlock` OFF | `Config.cpp:489`, `Candidates.cpp:476` | the simulator never fills the bystander picture at all | inert, not a match: no bystanders exist in the lab |
| Which classes run | `Classes::Choosable` | `--print-choosable`, read by the driver (`tune_driver.py:4645`) | match, already one reader. The pattern this plan copies |
| The shipped tuning files | `out/SKSE/Plugins/MFO_Tuning` | checked against the DLL's own list by `test_tune_driver.py:2546-2562` | match. The second precedent this plan copies |

### 1.3 Not a fight decision (classified so the check knows them)

Rapport rates and ranks, UI and hotkeys, every probe and log key, loot and economy and errand keys, wardrobe keys, progression keys, `bSubstrateCasts` (out of combat only, `Auto.cpp:998`), `fCastCooldown`, `fDotRecastBurstRatio`, `fBeneficialRecast*`, `iCastControl`, `bCasterHook`, `iCasterMode`, `bCommandCast`, `bDriveCaster` (the gambit path and the engine's own AI, which the tables do not steer), `bWeighWeapons` (parked), `bAutoRetreat` (the old automatic retreat, OFF, `Config.cpp:601`).

### 1.4 What I could not establish

- [?] Whether the lab gives a self-delivery heal or buff an ally road. The game asks Harbinger's proxy each lap (`Candidates.cpp:269`, `:286`). The simulator sets `allyRoadOn` for light spells only (`Policy.h:207`). If the lab never serves a self spell at an ally, healers are under-valued there. Needs a read of `Load.h` and `KGenerate.h:950-970` by the SG-4 coder. **Answered in SG-4 [R]: NO.** `Load.h` has no ally road, only lights get one, and `KGenerate.h` `HealCastableOn` refuses the heal for anyone but the caster. Not built here: MFO-B1100.
- [?] Whether `g_t2.range` moves a mage back in the WORLD step outside the snapshot roads when `--stealth off`. I read the snapshot side only.
- [?] The engine's own Confidence and Assistance values, which `bRapportBias` raises (`RapportBias.cpp:136`). I found no engine-flee model in the lab to compare.
- [?] `iCastControl` and the consent hook against the lab's `engineCasts = true` (`World.h:504`, `:1730`): what a follower's own AI casts beside IAUS was not compared.
- [?] The class add-on's passive numbers (`fPriestSunPerSec`, `fSaintHealPerSec`, `fSaintUndeadPerSec`, `Auras.cpp:37-39`) against the lab's parked T3+ rows.
- [?] Progression (`bHmsRedistribute`, `fHmsSkewMax`, `bHmsCapToPlayerTotal`): how a follower's pools are built in the game against the lab's builds.
- [?] Size of M1 to M3 and M10 in J. No run was made, by the rules of this task. SG-5 measures each alone.
- [C] The cost ratios of M5 and M6 were computed from the GMST values in the three compiled list files of `~/.cache/mfo-list-balance` to SIZE the bias. No logic may be built on them. They are pre-perk.
- [?] Harbinger's side was not read (`df2d4345` per the taunt diagnosis). Facets enter this plan only through the `...Supported()` calls MFO makes.
- [?] The taunt diagnosis's own lines (`sim.cpp:177` guardAll%, `Taunt.cpp:143-168`) were taken from it, not re-read.

## 2. The mechanism

### 2.1 What it is

Three parts, all under `tools/iaus_sim/shipped/` plus one generated header.

**The table, `ship_rows.py`** (hand-kept, the one place a person edits). One row per INI key of the game:

```
Row(key="bTaunt",            kind="fight", sim="taunt",       map=onoff)
Row(key="fTauntRadius",      kind="fight", sim="tauntReach",  map=number)
Row(key="bIausHideRoad",     kind="fight", sim="hideRoad",    map=onoff, target="on", needs="F2b")
Row(key="bIausBashRoad",     kind="fight", sim="bashRoad",    map=onoff, requires=("bIausFillCasting",))
Row(key="bRapportBias",      kind="unmodelled", note="engine confidence, no lab model", since="2026-12-22")
OTHER = "fRapportRate fRapportKill ... iOverlayY"      # every key no fight reads, by name
```

`kind` is `fight` (a fight decision or its outcome reads it, and the simulator has a switch for it), `unmodelled` (it reads it, the simulator has no model: a note and a date are required, and the list is printed in every round's summary), or `other`. `target` is the value the tuning TARGET plays when that differs from the shipped value. `requires` names keys that must be ON whenever this one is. Expected size: about 40 `fight` rows, under 10 `unmodelled`, the rest of the 208 as names in `OTHER`.

**The generator and checker, `ship_table.py`.** It parses, with no engine and no build:
1. `native/Config.cpp`: the key chain (`a_key == "<key>"` followed by `setB|setF|setI|setU(g_<var>`) and `ResetToDefaults` (`g_<var> = <literal>;`). That gives key, variable, compiled default.
2. `out/SKSE/Plugins/MFO.ini`, then `out/MCM/Settings/MFO.ini`, then `out/MCM/Config/*/settings.ini`, last wins, as `Config.h:6-9` states.
It writes `tools/iaus_sim/ShippedGame.h` (committed): one `constexpr` member per `fight` row, the `target` set, and `kShipHash`, the hash of the parsed (key, value) pairs of all `fight` rows.

**The reader in the simulator.** Every bound switch takes its start value from that header through one function, `Ship::Apply(Mode)`, with three modes on one new argument:
- `--ship game`: every bound switch at the game's value.
- `--ship target`: the game's values, then each row's `target`.
- `--ship legacy`: every bound switch at the value the binary has today. This is the default of the binary in SG-1 to SG-4, so every committed baseline stays byte for byte. SG-5 flips the default to `game`.
A later flag on the command line still overrides one switch (`--ship-set taunt=on`), and the run's first line prints the mode, the hash and every override. `sim --print-shipped` prints `name=value` for every bound switch under the given mode, and the hash.

### 2.2 The check (`ship_table.py --check [--root <tree>] [--bin <sim>]`)

It fails, each with the key's name and both values:
1. a key of `Config.cpp`'s chain has no row (a new switch was added to the game),
2. a row names a key the game no longer has,
3. the INI layers disagree on a `fight` key,
4. `ShippedGame.h` is not what the generator writes now (a value moved in the game),
5. a `fight` row's `sim` name is not printed by `sim --print-shipped`, or the binary prints a name with no row,
6. the binary's values under `--ship game` differ from the table's,
7. a `requires` pair is broken (the row is ON, its partner OFF),
8. an `unmodelled` row has no note or no date.

Where it runs:
- **The test suite**: a new class in `test_tune_driver.py` beside `dll_files` (`:2546`), checks 1 to 4, 7, 8. Seconds, no binary. This is the "fails the build" part: recommended as a CI step too (question Q6).
- **`proof.sh`** step 0: all eight, on the binary it just built.
- **The driver's start** (`tune_driver.py main`, beside `worth_stamp_names_bin`): the binary's `kShipHash` against the hash computed from the tree the driver runs in. Not equal: it prints the rows that moved and stops before prep. A resume of a running round continues only with `--ship-accept <hash>`, and the summary records it. Never silent.
- **`rec.py`**: it builds its commands from the driver's functions already, so it inherits the mode. It writes the hash beside each recorded file.

### 2.3 Why this shape

- One row to add a switch (principle 12). MAP.md gets the line: "to add a fight switch: a row in `tools/iaus_sim/shipped/ship_rows.py`, then `ship_table.py --write`".
- The game's files are the only source. Nothing is typed twice. No mod-list data: the parser reads this repo's `native/` and `out/` only.
- It cannot pass by not being tested: an unclassified key fails, the same idea as the coverage rule of GPU-R1 (`gpu-ground-up-plan.md` 3.3 item 2).
- A parse of C++ by regex is fragile. The guard: the parser must account for every `a_key ==` line (208 unique keys today, two named twice) and fails on a chain line it cannot read, with the line number. Never a skip.
- It does not catch a RULE that differs (M6, M10). Those are model errors, found by reading. The table's `unmodelled` list and section 1.4 are where they are kept in view.

## 3. The fixes

### 3.1 M3, M4: taunt (SG-2)

- New bound switch `taunt` (`g_taunt`), `tauntReach`, `tauntMaxFoes`.
- `Policy.h:234`: `sn.tauntEnabled = g_taunt && c.gate.taunt`, `sn.tauntReach = g_tauntReach`. `Policy.h:412`: the same reach.
- `Table.h:130`: the row is skipped when off. `sim.cpp:742`: no taunt rows in the library when off.
- `World.h:1311`: the same reach, and at most `tauntMaxFoes` foes (the game's order is in `Taunt.cpp:143-168`, to be read by the coder before writing it).
- `Oracle.h` needs no change: the taunt is a catalogue candidate (`Oracle.h:269`). The coder confirms that by a run, not by reading.
- Driver, taunt off: `knight_floor` (`tune_driver.py:1611-1636`) returns a row marked `measured: false, why: "taunt off"` and the summary prints guardAll% instead. The `raise` at `:1631` STAYS for a run with taunt on. The bands of `Playstyles.h:94-95`, `:130`, `:163`, `:189` that name `taunt_per_min` or `guard2%` are reported "not measured: taunt off" and do not count for or against the card. Knobs of the families Taunt, TauntSurvive, MortalTaunt, TauntChance, FoeTaunted and BoostGuardLine are left out of every search and kept at the live table's values (`edge_search.py:69` `t.tauntCd` too).
- Bit-equal: under `--ship legacy` (taunt on, reach 600, no cap) every baseline and every `proof.sh` hash is unchanged.

### 3.2 M5, M6: spell cost (SG-3)

- **One text for the curve.** Move `Curve` and `Factor` from `CostParity.cpp:19-28` into the pure part of `CostParity.h` (above `#ifndef MFO_COSTPARITY_PURE_ONLY`, beside `RatioPrice` and `CapToPool`). Same code, same callers. This is the ONLY change to the DLL in this batch, and it is asked for here by name. The simulator and `tools/iaus_harness` include the pure part.
- `Data.h:295`: `Rules` gains the player curve (`fMagicCasterPCSkillCostBase`, `fMagicCasterPCSkillCostMult`, `fMagicPCSkillCostScale`), read at `Data.h:610` from the world's own GMSTs at run time, defaults = Skyrim.esm's. The skill is truncated to an int and floored at 0, as the engine does (`CostParity.cpp:25`).
- `Load.h:306-310`: the engine cost `E = cost0 * Factor(npc, skill) * perk`. The price `P = cost0 * Factor(pc, skill) * perk`. The lab's perk is a plain factor, so the game's affine form (`CostParity.h:36-38`) reduces to this. `SimSpell` keeps both.
- A follower (a body with a controller): charge = `RatioPrice(E, P / E)`. Pick cost = `CapToPool(E, charge, mpMax * (1 - reserve))`, written to `SpellEntry::cost` in `MakeSnapshot` from his pool of the moment (the game reads `VitalMax` each time, `CostParity.cpp:310`).
- `Policy.h:522` passes the CHARGE to `StartCast`, not the capped pick cost. `World.h:1485` already clamps the pool at 0. The stream's per-second cost (`World.h:1372`) the same. `Policy.h:42` (the caster's own hit estimate) reads the pick cost.
- The player model pays the player curve. A foe pays `E`.
- Two bound switches: `costParity` (the game's `bFollowerSpellCostParity`) and `costCurve` = `engine` or `lab`. `costCurve` has no INI key: it is a model fix with a legacy value, kept as a switch so SG-5 can measure M6 apart from M5. `fMagickaReserve` binds `reserve`.
- The build step "what he could plausibly have learnt (... affordable)" (`Load.h:305`) reads a cost. It must read the same cost on both settings, or the cost fix silently changes which spells a follower knows. Trap T4.
- Bit-equal: `--ship legacy` = `costCurve lab`, parity off: the old lambda, unchanged.

### 3.3 M7, M8, M9: the fills (SG-1 and SG-4)

- SG-1: `CONFIGS["shipped"]` loses `--no-fill-swing --no-estimates`. The three copies (`tune_driver.py:164`, `edge_search.py:43`, `proof.sh:48`) become ONE function of the driver that `edge_search.py` imports and `proof.sh` asks (`tune_driver.py --print-config <name>`).
- SG-4: `estimates` splits into `fillArmor`, `fillHit`, `fillLoss`, `fillSpells`, and `fillCasting` gets its own switch (`Policy.h:165`), each bound to its key. `--no-estimates` stays as "all four off" for old command lines. `fillMortal` binds `g_mortalKnown`.
- Bit-equal: legacy = all on, casting on.

### 3.4 M1, M2: the roads (SG-4, values by the movement plan)

- `g_stealth` becomes two bound switches: `sneakInCombat` (levels 1 and 2 of today: the held stance, the hold row, the flank bonus, the stealth scenarios) and `hideRoad` (level 3 of today: hide run, flee, back-off, step). `--stealth off|g1|hide|g3` stays as an alias for the four old combinations, bit for bit.
- The new combination, hide road ON and sneak OFF, is what the game will be after F2b if G1 stays off. Today's code cannot play it: everything sits inside `if (g_stealth > 0)` (`Policy.h:244`). SG-4 moves the three roads out of that block. A sneak class's hide run then starts from standing, as in the game, where the run takes the stance through its own claim (`apmf/HideClaims.cpp:231`).
- This plan does not decide the game's value. F2 proves the roads, F2b flips them. The table follows the flip on its own: `ShippedGame.h` goes stale, the check fails, one regenerate.
- `bashRoad`, `groundRoad`: bound, with `requires=("bIausFillCasting",)` on bash.

### 3.5 M10, M11: leash and the mirrored numbers (SG-4)

- `World.h:719-736`: split into `ConfidenceOf(x, c)` and the two lerps. `Setup.h:178` no longer fixes a leash: the leash is read where it is used (`World.h:1177`, `:1784`, `:1848`) as `leashMin + Of * (leashMax - leashMin)`, times the class factor, never under `leashMin`, as `Scheduler.cpp:428-431`. The game's melee-reach HOLD (radius `fLeashMin` while a melee-only follower has no reachable foe, `Scheduler.cpp:427-428`) is checked by the coder against what the lab already does and reported, not built blind.
- Switch `leash` = `confidence` or `lab` (legacy = the constant 2256). Like `costCurve` it has no INI key of its own. Its numbers do.
- Every number of M11 reads the header. Legacy values equal today's, so this part is bit-equal in every mode.

### 3.6 The driver's configurations afterwards (SG-4)

| Name | Command | Role |
|---|---|---|
| `shipped` | `--ship game` | TRAIN, holdout, confirm, the band check, the floor. The table that ships is tuned on the game that ships |
| `target` | `--ship target` | a "loses nothing" gate and a reported column: the roads marked `target` in the table (today: hide road, later sidestep and the rest) |

`g3` and `off` go. `off` is `shipped`. `g3` is `target` plus taunt, which no plan has ON. Which of the two arms TRAINS is question Q1.

### 3.7 What becomes invalid

- **The store.** `key_of` (`tune_driver.py:410-417`) holds the config's NAME, and `ident` (`:313-331`) the binary's hash. The flags are in neither. So a Python-only edit of `CONFIGS` would serve old rows under the same key. SG-1 puts `ship:<kShipHash>:<mode>` and the hash of the config's expanded flags into `ident`. Old keys lack the field, so no old row matches, and verified reuse (`:680-700`) cannot alias across it either. Every stored combat result is measured again. Loot and logistics rows (`epi:`, `logi:`) do not read a fight switch: the coder decides with the reviewer whether `ident(loot=True)` keeps its old text for them.
- **The potion worth tables** (`potworth-*.txt`): stamped with the binary (`worth_stamp_names_bin`, `:388-395`). Prep measures them again by itself. `uses.txt` the same.
- **The live table's record.** Its `revalidate` entry (`rounds/revalidate.json`) is a record of one binary. Run `revalidate` first on the new binary. Its rows were found in a world with taunt, the four roads and the old cost. Cells may fail. That is the expected, honest result, and `table.py remove` is the manifest's own answer.
- **Committed baselines** (`baseline_builtin.txt`, `_v3`, `_v4`, the pins in `run.sh`, e.g. `:125`): unchanged under `--ship legacy` until SG-5, which re-pins them for `game` and keeps one legacy pin as the proof of the old world.
- **`tools/iaus_sim/defaults/*.json`** (the table-mode default rows, tuned with taunt rows): not touched. They are not what this round trains. Named so nobody reads their evidence as current.
- **GPU**: section 4.

## 4. The GPU side

What this batch changes, by the layers of `gpu-ground-up-plan.md` 3.2:

| Layer | Changed by this batch? |
|---|---|
| kernel text (`native/iaus/kernel`) | NO. Taunt on or off, the reach, the roads, the fills and the cost are all values of the snapshot or the book. The coder must stop and report if a slice seems to need a kernel edit |
| the dense text (`tools/gpu/dense/Dense.h`) | NO |
| board contents | YES, all of them: `tauntEnabled`, `tauntReach`, the three road bits, `casting`, every spell's cost, which candidates exist |
| world contents (`tools/gpu/w0/WorldFile.h`) | YES, and one LAYOUT change: `SpellR.cost` serves both the affordability test and the charge (`w0/World.h:154`, `:213`). After SG-3 a follower has two numbers. `SpellR` gains the charge, and `w0/World.h:154` reads it. That is a card copy of world rule text that must follow |
| the recording command | YES: `rec.py:38-42` names `g3`, `off`, `shipped` |

What must be done again, once:
1. `rec.py`: the `tune` group records every cell at `shipped` and the pooled runs at `target`. New EXTRA rows `taunt` (`--ship-set taunt=on`, the tank cells and melee-off) and `legacy-roads`, so the rules `cover.cpp` lists (`:24-31`: "foe taunted", "taunt busy", "mortal taunt", "disengage: hide run", "disengage: flee") still have boards. Without them `cover` exits 3, which is the gate doing its job.
2. D1's proofs on the new corpus: `cover`, `check` by shards, `plants.sh`, `defects.py`, `decide`. No text changed, so this is a re-run, not a re-review.
3. W0's fight starts (1,618) and the worlds file, because of the `SpellR` field.
4. Anything a later slice accepts against: C1's roots (172 dumped plus 2,000 new), G5c's movement tape for M1, the windows of bench B3.

Order, so nothing is accepted twice:

```
sim tree:  D1 (merged) -> SG-1 -> SG-2 -> SG-3 -> SG-4 -> K1 (movement plan) -> SG-5 (the ONE re-record) -> GPU-R1 (first fingerprint) -> C1 -> E0 -> W-a ...
```

- GPU-R1's fingerprint hashes the kernel headers, the dense text, the corpus and the recording command. If it is written before SG-5, it is written again after. So SG-5 before GPU-R1. This is the same place the movement plan asks for K1 ("directly after D1 merges and before R1 writes its first fingerprint"), and K1 changes the board LAYOUT, so K1 lands before SG-5's recording too.
- C1 edits `Policy.h` and `sim.cpp`, which SG-2 to SG-4 edit. C1's level F and R are measured against the reference. So this batch before C1.
- T1 edits `key_of` (backend and fingerprint). SG-1 edits `ident` beside it. T1's brief must start from SG-1's shape. Its store rows then carry both.
- W-b writes the mechanics W0 left out from `World.h`: taunt's execution and the cost charge are among them. It must be written from the post-batch `World.h`.
- E0, B1, Q1 edit `Oracle.h`. This batch must not. If a coder finds it needs to, it stops and reports.
- M1, M2 (GPU) take their residue rows and tape after K2. Nothing of this batch touches them beyond the re-record.

Touch points with K2 (not re-planned here): K2 changes how a run and a melee blow play in `World.h`, and adds roads (`--roads sidestep`, runs as orders, the leashed Free). SG-4 changes which roads a snapshot offers and where the leash radius comes from. They meet in `World.h:1177`, `:1784`, `:1848` (the leash) and in `Policy.h:244-262` (the roads block). Order: SG-4 first, then K2. K2's new switches then arrive as rows of the table from their first commit, and K2's "500 units of drift" split sits on the confidence leash, not on the constant. K2 forces one more recording of the corpus later. That one is K2's own and is already in the movement plan's section 7.

## 5. Would a real person do this: switches that ship OFF

A recommendation list. Nothing here is built by this batch.

| Switch | A capable person would | What is needed before it ships ON |
|---|---|---|
| `bTaunt` | bang his shield to pull a foe off the player or a friend | the taunt diagnosis's S-T1 (Harbinger confirms an idle by its clip's triggers), S-T2, the `taunt.pull` self-test passing on the Deck, then S-T4 with the table row flipped in the same commit, then a delta round for the tank cells |
| `bIausHideRoad` | step back as a mage when a blade closes, back off when two press him, run when badly hurt, hide as a thief | F2's `run.*` rows passing, then F2b. For the flee to be a flee and not a backwards walk: Harbinger H-M3 (movement plan decision 2) |
| `bIausBashRoad` | bash a foe who is charging a spell | F2's `run.bash`, and `bIausFillCasting` ON in the same flip: the bash's main input is "the foe is casting" (`KScore.h:369`) and that input ships OFF. Flipping bash alone gives a bash that never sees its best moment. The table's `requires` row enforces the pair |
| `bIausGroundRoad` | give a step of ground under pressure | F2's `run.ground` |
| `bSneakInCombat` | stay in the shadows or return to them, if he is a thief | a field proof of card G1. Not planned in any slice I read |
| `bIausFillMortal` | fight more carefully when death is for good | one field look at the probe line (`Fills.cpp:612-614`) on a follower-death list, then ON. Until then the mortal weights are never exercised in the game |
| `bIausFillCasting` | notice that a foe is charging a spell | with the bash road, and later for the sidestep and a ward |
| no key yet: scrolls | read a scroll he carries | card S3 (`Snapshot.h:320`) |
| no key yet: regroup, the movement pass, the sidestep | close on the party, hold a doorway, step out of a swing | M3, M4, G1 to G3b of the movement plan |
| the per-follower IAUS bit | (it defaults OFF, `Config.cpp:488`) | the base release this round is for |

OFF and right to be OFF: `bEngageOnSight` (a person does not start fights uninvited), `bAreaSummonsBlock` (marth's ruling of 11-24), `bWeighWeapons` (parked).

## 6. Slices

One tree (sim), one agent at a time, in this order. Each brief carries the standing rules: disk log under `_agentlogs/mfo/` with a HANDOFF, WIP pushes, every symbol verified in the source, `proof.sh` on the final SHA, no merge or tag by the coder, the file boundary, MAP.md in the same change, named folders only with a timeout for any search, long runs named `mfo-*`.

| # | Slice | Files | Tier, author | Size | Needs |
|---|---|---|---|---|---|
| SG-1 | The table, the generator, the check, `--ship`, `--print-shipped`. Bindings for switches that exist today. The one config function. `ident` gains the ship field | new `tools/iaus_sim/shipped/{ship_rows.py,ship_table.py}`, generated `ShippedGame.h`, `sim.cpp` (args), `Data.h`, `World.h`, `Env.h` (start values only), `tune_driver.py`, `edge_search.py`, `proof.sh`, `test_tune_driver.py`, MAP.md | sim rule: Opus codes, Opus full review (it guards every later round) | 450 | nothing |
| SG-2 | Taunt off: 3.1 | `Policy.h`, `Table.h`, `sim.cpp`, `World.h`, `tune_driver.py`, `edge_search.py`, tests. `RealClasses.cpp` is NOT edited: the gate stays, the switch decides | Opus codes, Opus one pass | 220 | SG-1 |
| SG-3 | Spell cost: 3.2 | `native/cast/CostParity.h`, `CostParity.cpp` (the move), `Data.h`, `Load.h`, `Policy.h`, `World.h`, `UtilTest.h` (rows), `tools/iaus_harness` (include only) | Opus codes, Opus full review. The DLL part is tier B by shape, proven by the harness rows, a local MSVC build and the comment-stripped diff | 200 + 15 | SG-1 |
| SG-4 | The rest: the stealth split, the fills, the leash, the mirrored numbers, configs `shipped` and `target`, `rec.py` rows, `w0` `SpellR` | `Policy.h`, `World.h`, `Setup.h`, `RealClasses.cpp`, `sim.cpp`, `tune_driver.py`, `tools/gpu/dense/rec.py`, `tools/gpu/w0/{WorldFile.h,World.h}`, `GpuRec.h`, tests | Opus codes, Opus full review | 400 | SG-2, SG-3 |
| SG-5 | Default flips to `--ship game`. Baselines re-pinned. One measuring run: each mismatch alone against legacy. The GPU corpus and worlds recorded again, D1's proofs re-run. Then the `revalidate` round | `sim.cpp` (one default), `run.sh`, `proof.sh`, `baseline_*.txt`, the report | C for the flip and pins (proven by the hashes), a `sonnet-chore` runs and gathers, the coordinator reads | 60 + runs | SG-4, K1 |

About 1,350 lines of code and tests. SG-2 and SG-3 touch different functions and could swap order. They may not run at once: one agent a tree. If the round cannot wait for the whole batch, SG-1 + SG-2 alone already give a taunt-off round on a checked table. The cost and road errors then stay in it and are named in its summary.

### Acceptance, per slice

**SG-1**
- `proof.sh`: every existing hash unchanged (the binary's default is `legacy`).
- `sim --ship game --print-shipped` lists every `fight` row. `--ship legacy` reproduces today's values.
- The driver refuses a binary whose hash is not the tree's, and says which rows moved.
- Planted defects, each run by a test on a temp copy of the tree (`--root`), each must fail with its key named: (1) a new `a_key == "bFakeFight"` line in `Config.cpp`, (2) `bTaunt = 1` in `MFO.ini`, (3) `g_iausFillSwing = false` in `ResetToDefaults`, (4) a row's `sim` name removed, (5) the two INI layers set apart, (6) a chain line the regex cannot read, (7) bash ON with casting OFF, (8) a stale `ShippedGame.h`.
- A store made before SG-1 serves no combat row (a test with one planted old key).

**SG-2**
- Legacy: all hashes unchanged.
- Taunt off, every cell: `taunt/min` 0, no Taunt in the action histogram, `--print-rows` shows no taunt row, the oracle's dump has no taunt option.
- `knight_floor` returns `measured: false` and does not raise. With taunt ON and an empty tally it still raises (the loud failure is kept).
- Planted: (1) `Policy.h:234` reading the gate alone, (2) the `Table.h` row left in, (3) the floor returning a number when nothing was measured, (4) a taunt knob left in the search list. Each caught by a named test.

**SG-3**
- New rows in `--util-test`: `Factor` at skill 0, 25, 50, 75, 100 for three curves (Skyrim.esm's two and one synthetic) equals the header's function, exactly. Charge = the larger of the two. The cases of `harness.cpp:4911-4919` for the cap. A follower whose price is above his pool casts at a full pool and ends at 0. A foe pays the engine cost. The player model pays the player curve.
- The books of every cell (which spells he knows) are identical under `costCurve lab` and `engine` (trap T4).
- Legacy: all hashes unchanged. `tools/iaus_harness` green. Local MSVC build green. The comment-stripped diff of `CostParity.cpp` shows a pure move.
- Planted: (1) the charge reads the capped cost, (2) the pick reads the engine cost, (3) a foe gets parity, (4) the old curve shape under `engine`, (5) the reserve ignored.

**SG-4**
- Each `--stealth` alias reproduces its baseline. Legacy hashes unchanged.
- The new combination runs: a non-sneak class flees, a mage backs off, nobody holds a sneak stance.
- The leash rows: at full health with no foe load the radius is near the top of the range, at 20% health near `leashMin`, a short-leash class at half, never under `leashMin`.
- `ship_table.py --check --bin` green: every bound number equals the table's.
- `rec.py --print` shows `--ship game` or `--ship target` on every tune line and the new EXTRA rows.
- Planted: (1) chase min and max swapped, (2) an aim budget off by one, (3) `fillCasting` reading `estimates`, (4) the leash reading the constant under `confidence`, (5) `rec.py` typing a config by hand.

**SG-5**
- A table: J per cell for legacy, then with each of M1+M2, M3, M5, M6, M7+M8, M10 turned to the game's value alone, then all. This is the size the audit could not give. Fixed seeds, same fights.
- New baselines committed for `--ship game`. One legacy pin kept.
- `cover` exit 0 on the new corpus, `check` and `decide` PASS, all plants seen, refused share under 1%.
- `revalidate` has run. Its failing cells are listed for the coordinator. Nothing is removed from the live table by the agent.

### Traps

- **T1. The default.** Until SG-5 a hand-typed run is the OLD world. Every run prints its mode on the first line, and the driver, `rec.py`, `edge_search.py` and `proof.sh` take the mode from the one function. W1's review F1 (6,000 of 6,000 boards refused) was this mistake.
- **T2. The store key.** Section 3.7. A config edit in Python with the same binary must change the key.
- **T3. Coverage after taunt off.** The tune's boards no longer reach the taunt rules. Without the EXTRA rows `cover` fails. Do not "fix" that by deleting the rules from `cover.cpp`.
- **T4. The book build reads a cost** (`Load.h:305`). Keep it on one cost in both settings, and prove the books equal.
- **T5. Two costs in a snapshot.** The pick cost depends on his full pool of the moment. A Fortify Magicka potion changes it. Compute it in `MakeSnapshot`, not at setup.
- **T6. `--taunt-hidden` is not the off switch.** It stays what it is. The diagnosis already tripped on the name.
- **T7. The Knight floor's `raise` must survive** for a taunt-on run. Principle 7: never mask a failure.
- **T8. Parsing `Config.cpp`.** The class add-on keys are sequential `if`s (`Config.cpp:141-175`), the rest an `else if` chain. Both forms. The dev-only key under `#ifdef MFO_DEV_SELFTEST` (`:129-135`) is skipped by name. 12 INI keys are read by another reader than this chain (progression, two migration marks): they are rows of kind `other` with their reader named, or check 2 fires on them.
- **T9. The harness includes `CostParity.h` pure.** The move must not pull `PCH.h` above the guard.
- **T10. Frozen weights.** A knob left out of a search still ships its live value. The summary must list them as "not trained this round: taunt off", or a later reader takes them for tuned.
- **T11. The oracle's extended set** offers bash and step back whatever the roads say (`Oracle.h:192-200`). This batch leaves it alone. Question Q2 decides the reading, and the answer is a change in the driver's report, not in `Oracle.h`.
- **T12. Name clash.** GPU-R1 and the movement plan's R1 are different things. Briefs say which.
- **T13. Follower death.** `fillMortal` binds what IAUS is TOLD. Whether followers die is the list's setting, not ours (`World.h:99-102`). Keep `--follower-death` a world switch outside the table.
- **T14. Foes and the player model.** The cost curve fix reaches every caster in a fight. Parity reaches followers only. Two different switches, two different sets of bodies.

## 7. Questions only marth can decide

Each with a recommended answer. Per the standing rule they go to him as an interactive question, not prose.

1. **Which arm trains the base round: the game as it ships on the day the round starts, or the roads planned ON?** Recommended: as shipped on that day. So F2 and F2b come first and flip what passes. A road that has not passed stays out of the base and is trained later as a delta. `target` is a gate ("loses nothing") and a reported column. This keeps "a base round is rougher, never narrower" by making the GAME wider first, never by tuning for a game nobody has.
2. **The oracle may do things the shipped game cannot (bash, step and sprint back, scrolls). Should the gap count them?** Recommended: the oracle keeps its full set, it is the real-person benchmark. The report splits every gap into "reachable with the shipped roads" and "behind an OFF road or no road", and the oracle GATE and the follow stage's score read the reachable part only. Otherwise a table is graded against moves its follower cannot make, and a road's absence reads as a bad table.
3. **Taunt off: the tank classes (Knight line, Templar, Saint) are tuned without their first row, and their guard floor and taunt bands cannot be measured.** Recommended: accept that for the base round, report guardAll%, freeze the taunt weights, and give those cells a delta round when the taunt returns (S-T4). Already your default. The question is only whether the tank cells ship from this round or wait.
4. **The cost curve's shape is wrong for FOES too. Fix it in the same round?** Recommended: yes. The disassembly is the engine and the CPU is the reference. Enemy casters will last about three times longer on vanilla numbers, so caster-heavy fights get harder in the lab. SG-5 shows the size alone before the round starts.
5. **`bIausFillMortal`: turn it ON in the game before the round?** Recommended: no, not for the base. One field look at the probe line, then its own small delta. On a follower-death list followers fight as if they could not die until then.
6. **Should the check also be a CI step of the DLL's workflow, so a commit that adds an INI key without a row fails?** Recommended: yes. It is a Python test of seconds, and it is the only place that catches the game moving while nobody is tuning.
7. **Flip `bIausBashRoad` and `bIausFillCasting` together in F2b?** Recommended: yes, and the table refuses one without the other.

## 8. Risks

1. **`revalidate` fails many cells.** The live table was found in the old world. Likely for the tank cells and for casters on LoreRim. It is information, not a defect of this batch. Cost: those rows leave the live table and the base round starts from the compiled values there.
2. **The cost fix moves the lab's difficulty.** The lab's cadence and downs are calibrated against field logs (`World.h:68`, `:70`). Foe magicka was never calibrated. If SG-5's table shows the caster fights far off the field's down rate, a calibration card is owed before the round, not a rollback of the curve.
3. **The parser.** If `Config.cpp` is restructured, the check fails closed and stops a round. A stopped round costs a day. A drifted one costs a round.
4. **Scope creep into K2.** The leash and the roads block are next to K2's work. SG-4 changes where values come from, never how a run moves.

## HANDOFF

- State: plan only. Nothing was changed in any repository. No build, no run of the simulator, no GPU, no Deck, nothing under `_tuning/rounds`. No process left behind. The only file written is this one. The read-only export of `origin/main` files in the session scratchpad was deleted.
- For the coordinator: commit this file to `Docs/research/2026-12/sim-matches-game-plan.md`. Put the seven questions to marth as interactive questions. Dispatch SG-1 to a fresh Opus in the sim tree once D1's merges are in. SG-5 waits for K1.
- For the SG-1 coder: start at section 2, then 3.3 and 3.7. Read `test_tune_driver.py:2546-2562` first, it is the pattern.
- Open items a coder must close by reading, listed in 1.4: the ally road of self spells in the lab, the world-side back-off under `--stealth off`, the game's melee-reach hold against the lab.
- Not read: Harbinger's source, `tools/gpu/w1` beyond a grep, the loot and logistics worlds (no fight switch was seen to reach them).

## Log

- start: `origin/main` = 3b4681f6. Read-only export of the read trees to the session scratchpad.
- step 1, inventory: game side = `Config.cpp` ResetToDefaults and key chain, the INI layers. Sim side = `sim.cpp:882-1102`, T2, V3, V4, `g_stealth`, `CONFIGS`.
- step 2, roads: the game's hide run, flee, back-off and step all sit behind `bIausHideRoad` (`Config.cpp:508`, `Concealment.cpp:502`, `Candidates.cpp:609`, `:630-631`). Already row A1 of the movement plan. This plan ties it to the table.
- step 3, fills: `casting` is read by the Bash candidate only (`KGenerate.h:606`), so brief item (c) is inert today. `--no-estimates` and `--no-fill-swing` are both stale against `Config.cpp:495-500`.
- step 4, cost: the curve shape differs (`CostParity.cpp:24-28` against `Data.h:400-402`). Ratios computed from the cached GMSTs of three lists, for sizing only.
- step 5, leash and mirrored numbers: `Setup.h:51` constant against `Confidence.h:199-203`.
- step 6, driver: `key_of` and `ident` do not hold a config's flags. Rounds are manifests under `rounds/`, all `--followup`.
- step 7, GPU: `rec.py` builds its commands from the driver. `cover.cpp` has taunt and disengage rules that need boards. `w0/World.h:154`, `:213` read one cost for two purposes.
- step 8, INI layers compared by script: 0 differences, 208 chain keys, 27 in no INI, 12 INI keys read elsewhere.
- step 9, plan written. HANDOFF above.

## Owner's ruling 2026-12-22: a posture meter in every world

"Id implement the same system lorerim uses in the sim for EVERY game. Which is essentially a posture meter, it takes stamina and posture to block."
Clarified right after: "Sorry not to blovck, to take a hit while blocking": the cost falls due per blocked HIT. Holding the guard up costs nothing.
- Under `--ship game` every world runs `PoiseRules` (Data.h, World.h `PoiseHit`): a list with its own poise config keeps its numbers, the others use LoreRim's as a labelled default. Legacy stays as it is.
- Missing today and added with it: a blocked blow costs stamina (amount read from the mods LoreRim really runs, with its source), and empty stamina or posture breaks the guard. Foes and followers alike.
- Why: without a poise mod a blocked power attack never staggers the blocker (World.h:1000), so a raised shield looks free.
- Check: the final tables of a round are played once more under vanilla stagger rules; nothing may be clearly worse there.
- Slice SG-4, before round 1.

## Owner's ruling 2026-12-22: as much chaos as a real fight

"And the sim needs to have as much chaos as a real fight in that manner."
- `Move.h` `Residue` / `kResidue` names most of it, but the rows are placeholders and mostly one fixed value. They become SPREADS drawn per event, fitted to the Deck logs ([residue] lines and the P4 attack lines): attack lunge (118 u median, 325 u p90, today's upper end is 120), start delay, stop error, walk back, stagger and recoil, pushes, a blocked line of fire.
- Rare bad cases stay in, at their measured rate: an order that is never carried (about 7 s), a stall and a swing that throws him back, a weapon taken out of his hand. A bug that gets fixed in the game leaves the table again.
- Foes get the same treatment. Comparisons stay paired (same luck on both sides). Legacy unchanged.
- Acceptance: the strict tests played in the simulator show the Deck's spread (median and p90), not only its average.
- Slice SG-4, before round 2.
