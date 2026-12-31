# Movement in the game as IAUS decides it, with the archer's sidestep: the build plan

Fable plan, 2026-12-21. No code. Fresh Opus agents code the tier A slices, Sonnet the tier B ones, another Opus reviews.
Read at MFO origin/main `34363cd4` and Harbinger origin/main `c55df2e`. Agent log: `/mnt/gaming/modlists/Projects/_agentlogs/mfo/movement-plan.md`.

This plan does not replace the earlier ones. It says what of them landed, what did not, and what is added. The earlier ones:
`Docs/research/2026-11/movement-plan.md` (packages S1 to S5, G0 to G7), `Docs/research/2026-11/tight-movement-plan.md` (the strict order, H-M1 to H-M3),
`Docs/research/2026-12/m1-move-order-adoption-plan.md` (M-1, slices S0 to S5b). Where this plan names G1, G3, S5a and so on, those are their slices.

Marks used throughout. **[M]** measured (a field log or a sim run, with its source). **[R]** read in code or in a repo document at the SHAs above.
**[A]** assumed, not checked by anything. A number with no mark is a size estimate.

The owner's direction, 2026-12-21: everything that alters training data is done beside the GPU work and before the first big round, and
"Surely we'll have movement finished before GPU is ready at this rate". So movement and the sidestep are one package, now.

## Coordinator notes, 2026-12-21 (read before a slice is briefed)

- **F0 has already run.** The Deck dev build was played on 12-14, 12-15 and 12-21, and the strict rows are in its logs. They do not all pass: `strict.stand_melee` held the spot and made
  0 attacks a minute (43.8 free), `strict.keep` left the circle on one run, `strict.stand_bow` mostly found no point. An Opus diagnosis is running
  (log `diag-strict-1221.md`). F1, F3, M1 to M4 wait for it. R1, F2 and G1 do not depend on it.
- **Checked by the coordinator in the code:** the hide, flee, back-off and step roads are on in the simulator (`World.h:115`) and off in the game (`Config.cpp:508`), and the classless flee sits
  behind the same switch (`Candidates.cpp:609`). So the 12-15 note "classless flee is fixed" is true of the code only: a default install does not do it.
- **Decisions of section 8:** 1 and 4 are engineering, taken as recommended. 2 (turn and run before the base round) follows from marth's ruling of 12-21, "we wouldnt want a base tune to
  never do certain things that a master round would": before. 3 (when "dodge now" is asked for) as recommended.
- **marth, 2026-12-21, on melee drift:** "500u is not a lot. Unless there's a tactical reason to be in exactly one spot, I don't see that as an issue." So the tight leash
  (`t.orderLeashPin`, `t.orderLeash`) is for spots with such a reason (doorway, cover, hiding, out of an area spell, a clear bow line). Every other spot is loose: drift of about 500 units and
  walking back is normal fighting, not a defect. Serving `kMove_AttackInPlace` and stopping running attack chains are NOT planned until a tactical spot is shown to need them. K2 must model the
  same split, or the simulator trains on tighter holding than the game asks for. "He never arrives" is a separate question and stays open.
- **marth, 2026-12-22, on the Deck results** (hold one spot: 88% of the time inside 64 units, farthest 213; the same in close combat: 45%): "I woudl say both of the
  movement ones are close enough for general use. One spot in close combat isnt even really possibel for a player, its likely only a defending knight would succeed. Thus its
  strength". So no engine work to tighten melee holding for everybody. The self-tests `strict.keep` and `strict.stand_melee` get marks for general use (drift of about 500
  units). In the simulator an ordinary melee fighter must not hold a spot perfectly. Holding firm belongs to the knight line
  while guarding, and a Great Knight does it at least as well as a Knight ("probably better", marth).
- **Trailer of the plan's commit** names Fable, its author.

## 0. The short version

1. The brief's claim "no sender in the game DLL" is half wrong. The ONE strict sender exists on main (`native/apmf/MoveOrder.cpp`, 632 lines) and Harbinger serves
   Stand, GoTo, Kite and Free on four runtimes. What is missing is every PRODUCTION client: only the dev rows call the sender. The pass that decides who stands
   where (`native/iaus/MovePass.cpp`) has no caller, and the two things it needs in the game (a navmesh view, a filler and executor) were never built.
2. A second gap the brief did not name, and it touches every tuned table today. The simulator's default models the hide run, the flee, the back-off and the
   hidden step as ON (`tools/iaus_sim/World.h:115`, `g_stealth = 3`). The game ships all four OFF behind one switch (`native/Config.cpp:508`,
   `native/Concealment.cpp:494`, `native/iaus/Candidates.cpp:631-632`). None of them has a self-test. So a default install moves by IAUS only when it retreats to the player.
3. A third gap. In the simulator those runs travel at the run speed (`World.h:1110`). In the game a run under a ch.24 claim keeps the aim on the foe and
   walks backwards at 60 to 193 units a second [M, Deck 11-25]. A flee at that speed with a runner behind him is not a flee. Turn and run is Harbinger H-M3, not built.
4. The sidestep is built as an ACTION FAMILY that fires a short run, carried as a Kite order to a point beside him. No new Harbinger seat is needed for the first
   form. Whether it is worth anything is not known: his sideways speed with a drawn bow, the delay from decision to first step, and whether a sideways step
   makes a swing miss are all unmeasured. The plan measures them first with dev rows, and names the Harbinger ask (a "dodge now" on the engine's own dodge leaf) if they fail.
5. All shared rule text (the kernel headers the GPU copy follows) changes ONCE, in slice K1, early, with every new road switched off so no existing board moves.
   After K1 the numbers are data.
6. Eighteen slices. Twelve must land before the first base round. Three more belong before its road-on part (ruling 11-24: control is fixed before the tune). Three follow.

## 1. The state today

### 1.1 What is decided

| Decision | Where | In the game today |
|---|---|---|
| The action a follower takes each lap, including the movement families Retreat, Regroup, GiveGround, Disengage, BackOff, Step | `native/iaus/kernel/KTypes.h:26-62` (Family), `kernel/KGenerate.h`, `kernel/KReposition.h:311-378` (the needs), `kernel/KDisengage.h:56` (`FleeWanted`) [R] | runs every lap. Which families are generated depends on road flags in the snapshot |
| Where each party member stands, once a window of 0.5 s or more, as an order (Free, Stand, GoTo, Kite, Disengage) | `native/iaus/MovePass.cpp` (920 lines), `kernel/KSpots.h:41-55` (14 spot kinds, Kite, Regroup, RetreatExit, Cover and Hold among them), `kernel/KMoveTypes.h` (`kOrderRows`: which mode a kind asks for), `iaus/MoveOrder.h` [R] | **no caller** (MAP.md 9831, and a grep for `MovePass` outside `native/iaus` finds only the CMake line and Harbinger's unrelated enum) [R] |
| A hiding, flee, back-off or step POINT | `native/Concealment.cpp:230` `PickStep`: 12 bearings on two rings, straight rays from him (`FindEmptySpace`), a ray from each foe's eye. Points round a second corner are not found (stated limit, file head) [R] | runs only with the hide road open |

### 1.2 What is sent

| Road | Sender | Default | Evidence it runs |
|---|---|---|---|
| Retreat to the player (`Family::Retreat`, `act.flee`) | `scheduler/IausSource.cpp:454` to `cast/Fire.cpp:510-523` to `Packages::RetreatFill`: ch.9 package offer, ch.22 re-entry deny, one StopCombat. He LEAVES combat [R, and Harbinger STATUS.md lines 76-83 list the same] | on | field use since before 2.11 [A, I did not pull a log] |
| Hide run, flee, back-off, hidden step | `IausSource.cpp:448-452` to `cast/Fire.cpp:733-739` to `Concealment::Begin` (`Concealment.cpp:543`) to `APMFBridge::RequestDisengage` (`apmf/Disengage.cpp:92`): a PLAIN ch.24 point and hold claim plus a ch.7 deny by kind (`Concealment.cpp:572-574`) [R] | **OFF**: `[Debug] bIausHideRoad`, `Config.h:619`, `Config.cpp:508`. Back-off and step read the same switch (`Candidates.cpp:631-632`) [R] | none. No self-test row exists for any of the four (the id list of `Docs/SELFTEST.md` has no run row) [R] |
| Give ground | `IausSource.cpp:447` to `cast/Fire.cpp:719-728` to `apmf/GroundApproach.cpp` | **OFF**: `bIausGroundRoad`, `Config.h:613`, `Config.cpp:506` [R] | none |
| Bash | Harbinger ch.31 | **OFF**: `bIausBashRoad`, `Config.h:609`, `Config.cpp:505` [R] | none |
| Regroup | generated only behind `Snapshot::regroupRoad` (`iaus/Snapshot.h:343`). **Nothing sets it and no executor exists** (`IausSource.cpp:495`) [R] | never | none |
| Hide hold (G2 layer 1) | `IausSource.cpp:514` to `apmf/HideClaims.cpp`: ch.1 MovementBlock plus ch.7 | class rows only | not checked here |
| A strict order (Stand, GoTo, Kite, Free) | `apmf/MoveOrder.cpp` `MoveOrderSend` (public block `apmf/APMFBridge.h:2008-2015`). One `MainThread::RunOrPost` closure a follower, newest wins. Serviced each combat lap at `scheduler/CombatScan.cpp:1409`. Cleared at combat end (`:824`), retreat (`:1197`), stand down (`IausSource.cpp:285`), dismissal (`Followers.cpp:535`), a held heal (`apmf/CombatApproach.cpp:201`) [R] | **dev builds only**: the one caller is `apmf/DevHold.cpp:54,59`, used by `selftest/TestsStrict.cpp` | five Stand rows on main (merge `bd3ece5c`). MAP.md 9538 says "NOT field-run". Their older form ran on the Deck 11-25 [M]. I found no Deck result for the merged rows |

Corrections to the brief:

- "No sender": wrong for the strict order, right for the pass. See above.
- "Roads off by default at `Config.h:609, :613, :619`": right. Add that `:619` also switches off back-off and the hidden step, and the classless flee that
  landed 12-15 (`5cd58499`) is inside it too: `Candidates.cpp:609` reads `Concealment::RoadOpen()` before `FleeWanted` is asked. A classless follower still does not flee in a default install.
- "`regroupRoad` never set": right, and it also has no executor.
- Card `86e3g6dv4` (cover during retreat): the cover and retreat-with-exit kinds exist only in the pass (`KSpots.h:44, :53`). The retreat kind asks for the
  Disengage mode (`KMoveTypes.h` `kOrderRows`), which Harbinger refuses (below). So it needs both the pass in the game and H-M3.
- M-1 is not finished. Landed: S1 (the sender), S2 (dev fixtures, five Stand rows). Not built: S3 (`strict.goto`, `strict.kite`, `strict.blocked`), S4
  (`strict.save`), S5a (`apmf/MoveClaim.cpp`, the one owner of ch.24), S5b (a run under an order) [R: the files do not exist on main].
- Of the November game line, G0b's probes exist (`native/probes/`, MAP 9122, "NOT field-run"). G1 (`native/env/`), G2, G3 (`native/move/`) do not exist [R].

### 1.3 What the engine does with it

Harbinger main (0.21.0, ABI 48 block of `native/APMF_API.h:4069-4215`, byte-identical in both repos per the M-1 plan) [R]:

- A ch.24 claim with `Strict | Point | Hold` carries an order. Harbinger answers the engine's Movement Selector pick for that actor four times a second:
  the wait leaf to stand, the return leaf to travel (`core/MoveOrder.cpp`, seven vtable seats). `SetMoveOrder` changes Free, Stand, GoTo, Kite in place.
  `kMove_Disengage` and `kMove_Path` answer ModeNotServed. `kMove_NoDodge` and `kMove_HoldAttacks` are reserved and refused.
- Under Stand and GoTo, attacks are refused while he travels or returns. Under Kite only melee entries are refused, "a bow shoots" (Harbinger STATUS.md
  line 49-50) [R, **never field-run**: `strict.kite` is not built].
- The engine's own Flee and Hide are refused on every pick of an order in force, every mode, Free included (ruling 12-08, `fix/free-flee-hole` is merged) [R].
- Dodge Threat is a sibling of the selector. It still runs under an order and is cut at the leash (tight-movement-plan 1.3 row 15) [R, disassembly].
- Runtimes: refused on VR and off exactly 1.6.1170, 1.6.1179, 1.5.97, 1.7.104. Every seat self-checks (`core/MoveOrder.cpp:838-907`) [R].
  Field proof exists on Steam 1.6.1170 only. The other three are proven from the binaries, never run (Harbinger MAP.md 45, memory `no-1597-list-installed`).

Measured, all Deck 1.6.1170:

- A plain point and hold claim (what the hide run uses): he arrives 19 to 67 units from the point, keeps stepping inside R, and one re-point in three
  failed or never applied (Harbinger `Docs/FACETS.md:3667-3677`, 11-17) [M]. Inside R the gait probe saw strafe at 50 and 62 units a second, 2 samples [M].
- Returning under a claim with a foe on him he walks backwards, facing the foe, at 60 to 193 units a second, and the foe follows (tight-movement-plan 3) [M, 11-25].
- A plain claim was dropped by the engine in 6 of 27 legs, and a melee follower arrived 0 of 6 times with a foe near [M, 11-24]. Those two findings are why the
  strict order was built. Whether the strict order cured them in the field is NOT measured since the P-B and P-C merges.

### 1.4 What is missing, in one list

1. A field result for the merged strict rows, and the rows for GoTo, Kite and Blocked (M-1 S3).
2. Any self-test of the four runs, give ground and bash. Then their defaults.
3. One owner for the ch.24 slot (S5a) and runs carried as orders (S5b). Without them a production strict order and a run cannot share a follower.
4. A regroup executor.
5. A sidestep: no family, no point, no executor, no model.
6. Turn and run (H-M3). Without it flee, hide and retreat-with-cover move at walking-backwards speed.
7. The pass in the game: the navmesh view (G1), the filler and executor (G3).
8. Field numbers for the simulator's residue table. Every row but the disassembly ones is a placeholder (`tools/iaus_sim/Move.h:90-104`) [R].

## 2. The mechanism for each kind of movement

One rule for all six: every movement MFO asks for is a strict order through the one sender. A plain claim is kept only as the old road behind its switch
until its kind has moved (ruling M-1 Q3: "always" is the first M-2 package, default ON, after `strict.run_under_order` passes).

| Kind | Carried by | Exists | New |
|---|---|---|---|
| Take a spot and hold it, melee included | Stand order at the spot. Pin kinds (cover, chokepoint, flank) at `t.orderLeashPin` 40, others at `t.orderLeash` 64 (`iaus/Core.h:208-210`) | Harbinger Stand, the sender, the pure pass with `SpotKind::Hold` scored per fight (so IAUS decides pin or free fight, as the 11-24 ruling asks) | G1, G3a, G3b. Lunges out of the leash stay allowed and he is walked back (ruling 11-24). Travel refuses attacks, and the simulator already charges it (ruling 11-25) |
| Keep distance | Kite order to a `SpotKind::Kite` place (`KSpots.h:50`, generator `GenKite`, which floods the foe's own walk, budget `foeFloods 8`) | Harbinger Kite (unproven), the pure kind | S3's `strict.kite`, then G3b. Bow and spell users only. Melee kite is out of this tune (ruling 11-25) and stays out |
| Sidestep while shooting | Kite order to a point beside him, 1 to 2 body widths off the foe's line, fired by a new action family as a run (client `Run` of the sender) | Harbinger Kite, the sender, the ring picker's machinery | K1 (rule text), K2 (model), F3 (measurement), M3 (game). Section 3 |
| Retreat to the player | today: `RetreatFill`, he leaves combat. Kept as it is | yes, on | nothing. It is the answer when the fight is lost. The order is cleared first (`CombatScan.cpp:1197`) |
| Fall back and keep fighting, with cover | GoTo or Disengage order to a `RetreatExit` or `Cover` place, then a Stand there | the pure kinds | G3b, and H-M3 for the Disengage mode. Until H-M3 the retreat kind is not offered (`AllowedKinds`, `KSpots.h:375-385`, needs the disengage cap) |
| Hide | today: plain claim to the picker's point, ch.7 deny of attacks and casts, the sneak stance claim, then the G2 hold (ch.1). Becomes: GoTo (later Disengage) order to the point, same ch.7 deny, same stance | the whole road, OFF and unproven | F2 (prove), M2 (carry as an order), H-M3 (turn and run). Trap T7 of the M-1 plan stands: a ch.1 block over a TRAVELLING order is unread. M2 reads Harbinger's block excuses before it orders a follower whose hold row can fire |
| Regroup | GoTo order to a stand point at the anchor (the player, or a healer), then the LEASHED Free around it with a sim-derived radius (ruling 12-13 Q1: "go there, then fight free around it" is a per-kind flag) | Harbinger GoTo and leashed Free (`strict.free` prints it) | M4 (executor, the flag's reader), K1 (the flag in `kOrderRows`), K2 (the sim row). Today's sim model is "3 s toward the anchor, no blows" (`World.h:103-105`), which is harsher than the game and must go |

### 2.1 The deny table for a strict order

The full table is tight-movement-plan 1.3 (24 writers, disassembly). What matters for this package, facet by facet:

| Facet the claim switches on | Competing source | Deny | Hole |
|---|---|---|---|
| Where the body goes | the selector's own children 2 to 9 (Flee, Hide, Search, Ranged, Flanking, Close movement) | complete: Harbinger answers the pick itself, so none is entered | the first 100 ms after combat starts, before ch.24's first publication. One pick is the engine's [R, Harbinger STATUS line 71-72] |
| The engine's Flee and Hide | confidence and morale | complete on every pick, every mode, from filing (rulings 12-08) | passes while a package's higher-priority hold area is current, by ruling |
| Attack displacement (lunge, power attack step) | the Action half | the engine's own end-point test sees the leash. Allowed out by default and walked back. `kMove_AttackInPlace` refuses them (cap bit, "not armed" in the residue table) | root motion of an attack already begun. Physical, re-picked |
| Dodge | the Dodge Threat tree, gated by the style's Avoid Threat chance | none, by ruling 11-24 (allowed inside the circle). `kMove_NoDodge` is reserved | not a hole while the ruling stands |
| Facing | the aim controllers of the Action half | none. Stand, GoTo and Kite all keep the engine's aim | this is why a flee walks backwards. H-M3 |
| Stagger, shove, ragdoll, a platform | physics | not denied. He walks back at the next pick | by design |
| Flight, Exit Water, Essential Down | the selector's children 0, 1, 5 | pass, reported in `passedThrough` | by design |
| A package's hold-position area, a ch.23 leash, the ranking in `APMF_Sources.ini` | other sources | the order waits (Yielded, NotCarried). The user's sliders decide | by design (memory `harbinger-priority-is-user-config`) |
| MFO's own other ch.24 clients (held heal, offense approach, range close, give ground, disengage) | MFO | pairwise rules in five files today. **This is the hole on our side** until S5a and S5b | M1, M2 |

For a run fired by IAUS (flee, hide, back-off, sidestep, regroup) the claim also carries a ch.7 deny by kind. Sidestep and back-off deny nothing: he fights while he moves.

### 2.2 Candidates until something shows them running

| Path | Status | What shows it |
|---|---|---|
| Stand holds a bow user and a melee user inside the leash | ran 11-25 on an older Harbinger [M]. Merged rows not run | F0: the five rows on the Deck dev build |
| GoTo arrives, a re-point in flight works, Free leashes | host test only (`tools/move_order`, 4,869 checks) [R] | F1: `strict.goto` |
| Kite keeps the face on the foe and the bow shoots while he travels | read only | F1: `strict.kite` (facing on 90% of travel ticks, a shot each 4 s) |
| A failed path ends Blocked then Unreachable, never EngineDropped | host test only | F1: `strict.blocked` |
| A sideways Kite of 100 to 200 units starts inside a useful delay and moves at a useful speed | unknown. The only field numbers are 2 strafe samples at 50 and 62 units a second inside a plain hold | F3: `strict.sidestep` |
| The hide run, flee, back-off, step, give ground and bash roads | built, never observed | F2: the `run.*` rows. Harbinger's `[probe-point]` lines already wrap `RequestDisengage` (MAP 9129) |
| A sideways step makes a melee swing miss | unknown in the engine | R1 (the hit test read from the binary), then F3 counts hits |
| The engine's Dodge Threat fires for a follower | read from disassembly (`Docs/research/melee-moves-re.md` in Harbinger, DODGE). MFO's class styles carry the chance, a classless follower has his own NPC's style | F3 logs Harbinger's move-probe dodge count beside its own numbers. No new probe |

### 2.3 Per runtime

- Stand, GoTo, Kite, Free, the flee and hide deny: nothing new on any of the four. The seats are verified and self-checked on each. Only Steam 1.6.1170 has a field run.
  A GOG, 1.7.104 or 1.5.97 user gets the facet with the same checks. State that plainly in the release notes (it is disassembly-proven there, not played).
- Everything MFO adds in this package (families, pickers, executors, self-tests) reads positions, headings and attack state the DLL already reads. No new address.
  The coder verifies each symbol in `_commonlib/mit-3.7-fork/` as always. Exception: G1.
- G1 (the navmesh view) reads `navMeshes` and `BSNavmesh` members. `logistics/LootReach.cpp:59-66` already walks them on the main thread through the fork's types [R].
  G1 needs one layout row per member per runtime, each verified in the binary and self-checked: 1.6.1170 and 1.5.97 in
  `/mnt/gaming/modlists/Projects/marth-follower-overhaul/binaries/<ver>/SkyrimSE.unpacked.exe`, 1.7.104 from its plain executable, 1.6.1179 as a `kRows_1_6_1179`
  row proven the way `tools/verified_addresses/prove_1179.py` proves the others. A runtime whose rows fail gets no view and says so once. Then the pass offers
  "stay" only, which is today's behaviour. That is a documented degrade, not a mask.
- H-M3 and H-M4 (if built) are new Harbinger seats: rows for all four, each from its own binary, per principle 11. Never one construct spanning the layouts.

## 3. The sidestep as a decision

### 3.1 When a real archer does it

A person with a bow and a man running at him has five answers. Which is right depends on facts the snapshot can hold.

| Answer | Right when | Wrong when |
|---|---|---|
| Keep shooting | the foe is not on him (it fights the player or a friend: the diagnosis measured that stepping away from every near foe costs the player, +1.0 point of player deaths, `diag-ranged-contact.md` section 2 [M]). Or the foe dies to the next arrow or two. Or it is still far | the foe is on him, close, and healthy |
| Sidestep and keep shooting | ONE foe is on him and about to be in reach, there is room to a side, and the foe commits to its line: a charge, a power attack, a slow or heavy weapon, a large creature that turns slowly. Also against an archer or a mage aiming at him, since a moving target is missed more | two or more on him (a step from one is a step into the other), no room, a fast light weapon that tracks him, or he is slower sideways than the foe turns |
| Move away (back-off, kite to a spot, behind a friend or through a doorway) | the foe is slower than he is, or a friend or a narrow place will take it off him | open ground and a runner behind him. Backwards he makes 60 to 193 units a second [M] against a run of about 370 |
| Draw a blade | cornered, the foe is on him and stays on him, and his blade skill is real | as a habit. That is the ranged-off failure: blade out 53% of the time against the oracle's 25%, dealing less (same document) [M] |
| Bash with the bow, then shoot | the foe is in reach and winding up or casting | the bash road is off, or no stamina |

So the sidestep is narrow and it is a reaction to ONE committed attacker. It must lose to shooting whenever the foe is somebody else's problem.

### 3.2 Its shape in the rules

A new action family, `Family::Sidestep`, appended as the last family before `kCount` (`kernel/KTypes.h:26-62`). The family index is written into tuning files
as `family.N` (the live table has `family.24`, `family.0`), so the list is append-only [R]. It fires like back-off does: one decision starts a run, the next laps
shoot while the run stands (`Concealment.cpp:572`: "A BackOff denies nothing (he fights while he moves)") [R]. That pattern is why it is a family and not a spot kind:
the pass decides at 0.5 s or slower for the whole party, and a sidestep is one man's reaction.

- **Generated when** all hold: the sidestep road is open and a point is known (`Snapshot::sidestepRoad`, `sidestepPoint`, as `backOffRoad` and `backOffPoint`),
  he holds a bow, a crossbow, a staff or a ranged spell (`ClassGate` already says which), and at least one foe targets him that is not paralysed, fleeing or downed.
  It is actor-generic: nothing reads "is a follower" or a class. Classes tint through their curves, and a class row may refuse it.
- **Considerations** (curves in `Catalogue.cpp`, weights searched by the simulator, every default a labelled placeholder):
  time until the nearest foe on him can strike (from its distance, its closing speed and its reach). Whether its swing is in the air (`Combatant::swinging` exists).
  How many foes are on him. Room at the chosen side. A friend near enough to take the foe. His own health. The foe's health against his next shot.
  Whether the last sidestep from this foe made it miss (a small per-fight memory, the shape of `ReachBook`).
- **New snapshot facts** per foe: closing speed toward him, reach, facing. The pass's `Foe` row already has reach, speed and facing for the hold
  (`KMoveTypes.h`, S5-A), filled in the simulator only. K1 gives `Combatant` the same three and one reader fills both (principle 12). The filler reads position
  and heading on the worker as `Gather` does today.
- **The point**: beside him, across the foe's line, at a tunable step length (placeholder 150 units), on the side with more room and farther from the other foes,
  inside his leash, not in a hostile area. In the game the ring picker's machinery (`Concealment::PrepareKind`, straight rays, per-frame cap) gets a new kind with
  two to four bearings square to the foe's line. In the simulator `PreparePickKind` gets the same kind.
- **Cooldown and veto**: its own cooldown stamped at the fire (as back-off), a veto while a hide run or a flee stands or is wanted, and a veto while he is the
  holder of a pin kind that the pass marked as held (the pass's hold considerations decide whether leaving is worth it, through `kMarkOrder`).
- **Against the blade**: nothing new. With a real alternative in the list, the posture layer's pull toward the blade is what the base-off round re-searches.
  The three ranged-off values are already being removed (`fix/live-table-ranged-off`).

### 3.3 How it is carried out

`MoveOrderSend({Kite, point, leashR = step + 24, arriveR = 24, client Run, claimR})`. When he arrives, is blocked, or `t.sidestepMaxSec` passes, the run ends and
the order he had comes back (`restoresPrevious`, M-1 plan 3.1). A follower with no order has the claim released.

The delay, link by link. The sum is the number that decides whether this is a reaction or only an anticipation:

| Link | Size | Source |
|---|---|---|
| IAUS lap that sees the fact | up to 133 ms, the pump (`Diagnostics.cpp:80`) plus the per-follower cadence | [R], the cadence is not re-read here |
| Worker to main (`RunOrPost`) | 0 to 270 ms (`bridgeLag`) | placeholder, "any session" |
| No claim yet: filing, then visible at the next sweep | about 100 ms, and filing IS an implicit Stand at the point, under which the bow does not shoot until the Kite is accepted | [R] header, trap T1 |
| The selector's next pick | up to 250 ms | disassembly |
| A re-point while travelling | one stand pick, 250 ms | disassembly |
| Path build and first motion | unknown | F3 |

With a claim already standing (the pass holds him at a firing spot) the order is changed in place and the filing link is gone. That is one more reason the pass
belongs in the game: the sidestep is faster from a held spot. Worst case without one is near 0.75 s, best near 0.2 s [A, sums of the rows above].

A one-handed swing lands in roughly 0.3 to 0.6 s and a two-handed power attack later [A, not measured here]. So through an order the sidestep is mostly an
ANTICIPATION: he starts as the foe comes into reach, so that the first committed attack misses. A true reaction to a swing already in the air needs engine speed.
The engine has that: Dodge Threat, with its own animation and with dodge frameworks where installed. It is gated by a chance, not by a client. A "dodge now"
facet (Harbinger H-M4) would let IAUS ask for it. Harbinger's research found the leaf and its gate and built no facet (`melee-moves-re.md`, DODGE) [R].
H-M4 is a candidate only. It is asked for when F3's numbers say the order road cannot do the job (decision 3).

Animation: a Kite travel is the engine's own return leaf with the engine's own aim, so he strafes and shoots with the game's animations. No marker, no teleport.

### 3.4 How the simulator models it

- The family, its facts and its point are the kernel text, compiled in. Nothing is restated.
- The run is carried by the strict executor (`tools/iaus_sim/StrictWorld.h`) even when `--position-road off`: a run is an order with no pass behind it. Today the
  executor exists only on the strict road. K2 makes it serve runs on every road. It already moves him across the foe's line at `strafeSpeed` and away at
  `kiteSpeed` (`StrictWorld.h:133`) and already waits `selectorLag`, `bridgeLag`, `repointStall` [R].
- New residue rows, all placeholders until F3: `sidestepStart` (decision to first motion with and without a standing claim), `strafeDrawn` (sideways speed
  with the bow drawn, separate from `strafeSpeed`), `shotStrafe` (shot rate while stepping against standing), `aimStrafe` (his hit chance while stepping).
- **The hit model must change or a sidestep can never pay.** Today a melee blow misses only by distance: `Dist > Reach x 1.2` at the hit moment (`World.h:1258`) [R].
  A sideways step barely changes distance. K2 adds the attacker's facing and arc: a blow lands when the target is inside reach AND inside the arc around the
  attacker's facing at the hit moment, and the attacker turns toward its target during the wind-up at a turn rate by foe kind. The SHAPE of that rule comes from
  R1 (the engine's own hit test, read from the binary), the numbers from F3. Rows: `hitArcDeg`, `swingTurnDegSec` by foe kind, `commitShare` (attacks that stop turning).
- Missiles: the simulator already has a dodge of a non-area projectile by the style's chance (`World.h:1196-1204`). A sidestep run gets a miss chance from his
  sideways speed and the flight time, one more residue row (`missileLead`), measured against the archer foe of `strict.release` (`0x0002D1FC`).
- The oracle needs nothing special. The sidestep is a candidate of his class, so the action race tries it like any other ("every candidate", ruling 11-17).
  If the oracle never picks it with measured numbers, the family stays generated and scores low, and that is the finding. No hand floor is added.

### 3.5 Numbers that must be measured in the game, never assumed

| Number | Row that measures it | Feeds |
|---|---|---|
| backwards and sideways speed under Kite, mean stop around a shot | `strict.kite` (F1): `kiteSpeed`, `strafeSpeed`, `shotStop` | residue |
| sideways speed with the bow drawn over 100, 150, 200 units, and time from Send to first motion, with a claim standing and without | `strict.sidestep` (F3) | `strafeDrawn`, `sidestepStart` |
| shots a second while stepping against standing | F3 | `shotStrafe` |
| share of the foe's swings that land on a stepping follower against a standing one, for a one-handed skeleton, a two-handed draugr and one large creature | F3 (the runner's finite health lend keeps both alive) | `hitArcDeg`, `swingTurnDegSec`, `commitShare` |
| share of an archer foe's arrows that land on him stepping against standing | F3 | `missileLead` |
| how often the engine's own dodge fired in those legs | F3, from Harbinger's move-probe count | tells the two effects apart |
| arrival time against straight distance, stop error, drift while standing, blocked share | F0, F1 | `arriveError`, `standDrift`, `blockedShare`, `startDelay` |
| speed, facing and shots of the back-off, flee, hide run and step | F2 | the road-off run model of K2 |

## 4. Agreement of simulator and game

### 4.1 Assumptions of `tools/iaus_sim` that must change

| # | Today in the simulator | The game | Change |
|---|---|---|---|
| A1 | hide run, flee, back-off, step ON by default (`World.h:115`). The tune's `g3` config is that default (`tune_driver.py:164`) | all OFF, unproven | F2 proves them, F2b turns them on by default. Until F2b lands a round that ships to a default install plays config `off`. Never tune `g3` for a game that ships `off` |
| A2 | a run moves at his run speed (`World.h:1110`) | he walks backwards at 60 to 193 [M] | K2: runs go through the strict executor and its speeds. The disengage cap (full run) opens only when H-M3 is in the game |
| A3 | a melee blow misses only by distance | unknown, R1 | K2, section 3.4 |
| A4 | regroup is 3 s of walking with no blows | GoTo (no attacks while travelling), then the leashed Free | K2 |
| A5 | Free ends the claim. No leashed Free exists | both exist, chosen per kind (ruling 12-13) | K1 (flag), K2 (the row and its radius as a searched number) |
| A6 | residue rows are placeholders, several named for an "H-M2 session" that never ran | measurable now | F0, F1, F3, then K3 |
| A7 | `--move-caps` defaults to strict,kite by hand (`Move.h:106-108`) | the game reports `moveCaps` and learns Kite from the first accepted order | K3: the caps of a round come from the same field file as the residue, never typed |
| A8 | give ground and bash are modelled only under `--roads` | built, OFF | F2 proves them. They join the default only after F2b |
| A9 | the pass's sight budget is 32 facts a window (`KMoveTypes.h` `kMoveBudget`) | the cost of an engine ray is not in hand (`[probe-ray]` exists, not field-run) | F0's session turns `bProbeRayCost` on. The budget is kernel text: if it must change, it changes in K1 or as a named follow-up before the round |
| A10 | a sidestep does not exist | does not exist | K1, K2, M3 |

### 4.2 How a gap is found later

1. **One field file.** Every movement self-test prints `[residue] <name>=<value> n=<count> build=<mfo sha> apmf=<abi>` lines. A new script `tools/field/calib_move.py`
   turns a Deck log into `tools/iaus_sim/defaults/residue.field.json` (a few numbers, no game data). The driver reads it. A round whose residue row is still a
   placeholder, or whose file names an older Harbinger ABI or MFO movement fingerprint than the binary under test, prints the rows and stops outside prep.
   That is the existing fail-closed habit of the driver (`worth_stamp_names_bin`).
2. **A standing parity line in production.** Every order the sender ends prints one `[order] ENDED` line already (M-1 plan 2.1). G3b adds the leg's mode, straight
   distance, time and stop error to it. `calib_move.py --parity` compares the distribution with what the executor predicts from the residue file, per mode.
   Registered limits: median time ratio inside 0.8 to 1.3, EngineDropped 0, Unreachable share under the `blockedShare` row plus 5 points. Outside means
   a card is filed and the spots stage is owed again (movement-plan 7, "the re-check").
3. **The pass's decisions cannot drift between compilers**: the golden vectors (`tools/iaus_harness/golden_move.txt`) are replayed under MSVC today. G3a adds a
   dev row that replays one golden picture inside the game DLL and compares the assignments.
4. **The rule text cannot drift to the card**: section 5.
5. **Each default flip is tied to a row.** A road is ON by default only while its `run.*` or `move.*` row has a PASS on record for the current Harbinger ABI.
   The retest stamp of `selftest/Runner.cpp` already re-runs a row on a newer Harbinger.

## 5. What changes in `native/iaus` and its kernel

The GPU work keeps a second text of the candidate enumeration (the dense form, `tools/gpu/dense/` on `feat/gpu-d1`) and will refuse to run when the kernel headers
change without it (`gpu-ground-up-plan.md` 3.3, slice R1). So the rule: **one slice, K1, carries every change to shared rule text of this package, with every new
road off. After K1, this package changes numbers and host code only.**

| File | K1's change | Why nothing moves with the roads off |
|---|---|---|
| `kernel/KTypes.h` | `Family::Sidestep` appended. `Cons` rows for its considerations appended in one run. Three fields on the foe facts | appended ids. Profiles are sized by `kFamilies` and pick the new row up |
| `kernel/KSnap.h`, `iaus/Snapshot.h` | `sidestepRoad`, `sidestepPoint`, the foe's closing speed, reach, facing in the contract | default false and "not read" |
| new `kernel/KSidestep.h` | the need, the gate and the facts of the family, templated over the snapshot like `KReposition.h` | new file. `KGenerate.h` is 1,511 lines, past the plan-a-split line, and MFO-B1030 already proposes its split. So the family's body does NOT go into it. `KGenerate.h` gets the call only, about 10 lines |
| `kernel/KCatalogue.h`, `iaus/Catalogue.cpp` | the family's consideration set, the curves, `t.sidestep*` scalars (`KTuning.h`) | generated only behind the road flag |
| `kernel/KMoveTypes.h` | `OrderRow` gains `leashFree` (go there, then the leashed Free). Set on Regroup only | `MovePass::Orders` reads it only under the strict cap. The golden file's version goes up once (`MoveDump.h`) |
| `kernel/KSpots.h` | `Family::Sidestep` added to no spot rule. The pass never pairs it | none |
| `tools/gpu/dense/*`, the `dllequiv` fill table | the family as a phase, boards that reach it | part of K1, or K1 does not merge |
| `tools/tune_app/mfo_tune/names.py`, `tuningfiles.py` | the new names | lists |

Proof K1 must paste: `dllequiv` base against new, bit for bit, on the fuzz with the road off. The 23 jobs of gate E1 unchanged. The three sim baselines
unchanged. Golden move file rewritten only for the version line and the flag. With the road on: plant rows for the new header caught, coverage of every new
branch (the R1 habit, "a rule the corpus never reached fails").

**As built (K1, 2026-12-30).** Two facts more than the table: `Snapshot::sidestepRoom` and `Combatant::sidestepMissed` (3.2 asks for both considerations). `scheduler/IausSource.cpp` got the family's
case (an exhaustive switch). `tools/gpu/dense` was not ported: it did not compile before K1 (MFO-B1165). The strike time is "not known" for a foe that shoots.

**As built (K1 fix round, 2026-12-31, after the review: MFO-B1284 to B1293).** This replaces 3.2 where they differ.

- **The reason is what is coming.** 3.2 generated the step when a foe targets him. Now that foe must also be about to hurt him: a blade whose strike time is known, or that stands
  within striking distance when nobody read its time; a shooter that aims a shot at him (`Combatant::aimSec`, new) or, when that was not read, that is casting. No step from a
  shooter whose line is known to be blocked. `Combatant::sight` is HIS eye to the foe, the only ray on the board; no host holds the foe's own ray.
- **`aimSec` is a time, not a yes or no** ("seconds until its shot leaves for him"), because the foe is now chosen by who can hurt him soonest, blade or shot.
  Not read (+inf) and not casting = no candidate. A neutral consideration would have kept the full score, and a curve's veto can be searched away.
- **The shot has its own consideration** (`sidestep_aim`), beside the blade's (`sidestep_strike`). Only the case that decided is filled.
- **The movement pass is never handed a sidestep** (`KDecide.h ForPass`, where the rows of `Member::top` are built). The refusal in `HoldOffered` is gone with it.
- **A run on its cooldown no longer keeps him from a step**: `Snapshot::concealReady` (default true = as before). Then a run and a step can stand on one lap: guards = K + 5.
- More foes on him make a step less attractive (placeholder 1 -> 1.0, 3 -> 0.5). A foe's swing is judged by its own reach when that was read.

**As built (K1 fix round 2, 2026-12-31, after the second review: MFO-B1294 to B1302).** This replaces the round above where they differ.

- **`aimSec` is now `shotHitSec`: until the shot HITS him, not until it leaves.** Its curve has a too late and a too early. For a blade 0 stays the moment to go: 3.3 starts the step 0.2 to
  0.75 s ahead, and a foe that reaches him where he stands has not struck yet.
- **A shot he can no longer step from does not hide the blade he can** (`t.sidestepLateSec`, a placeholder): an order among harms, never a refusal.
- **A swing in the air from just past its reach has no known time**: the blow carries it, not the pace of that moment. `handReach` does not hold the lunge.
- **`followDeg`, a new fact with its own consideration** (`sidestep_follow`): 3.1's "a slow or heavy weapon, a large creature" against "a fast light weapon that tracks him". It is what the foe can
  still turn before the blow lands plus the half angle the blow covers, because real blows cover 35 to 65 degrees to each side and one step takes him 47 round a blade's reach.
- **`sidestep_foes` counts who is about to hurt him**, not who targets him. `closeSpeed` is the foe's own movement.

**As built (K1 fix round 3, 2026-12-31, after the third review: MFO-B1303 to B1310).** This replaces the rounds above where they differ.

- **`blowHitSec`, a new fact: when the blow in the air lands.** Without it a blow about to land looked like the best moment to step, and `followDeg` made it worse. `sidestep_swing` is now its
  curve (too late, in time), not a yes or no, and it orders the harms as a shot's time does: a blow he can no longer step from does not hide the blade he can. Of two
  foes that both reach him, the one whose blow is in the air goes first.
- **Only a blow that can land where he stands counts** (`BlowAtHim`): he is in front of the foe and inside the band, which is the larger of his strike distance and the foe's own (a giant's), and the
  foe is not walking away from past its reach.
- **`shotHitSec` is until the shot CAN hit him**: the time a foe holds a drawn bow or a charged spell is not in it.
- **`followDeg` is measured from the middle of the blow** (the attack's own angle says where that is), and with no blow in the air it is the average over the blows that may come next.

**As built (K1 fix round 4, 2026-12-31, after the fourth review: MFO-B1311 to B1319).**

- **Every harm is ordered by when it is expected to land** (`KSidestep.h Order`). Before, a shot counted by its landing and a blade by when it could strike, so a foe that only stood in reach went before every
  arrow. A blow not begun now lands one blow (`t.sidestepBlowSec`, a placeholder) after it can strike. The curves are the same.
- **`noticed`, a new fact: does he notice the blow or the shot in time.** `sight` is only a clear line. What he does not notice is no harm to him: no step from it, and it is not counted. The host answers it from
  his view cone (or his ears, for a foe close behind; Blademaster and Living Legend need neither) and one roll on his level and rapport for each blow or shot; the owner's chances are in MFO-B1261 (MFO-B1319).

**Frozen from here** (kernel text and snapshot contract). K2 and M3 fill what MFO-B1261 lists.

What the later slices touch in `native/iaus`: K2 nothing (host world only). M3 `Candidates.cpp` (the fill), nothing in the kernel. G3a `Candidates.cpp` and
`scheduler/IausSource.cpp` (`moveAsk`, the cached ranking, `spotAction`). Those fields exist in the kernel text already [R, MAP 9835]. If F3 or R1 shows the family
needs a fact K1 did not foresee, that is ONE named follow-up to K1, taken before the base round's boards are recorded, never a trickle.

On the card side this package adds to the GPU plan: the batch world's mechanics (slice W-b) must carry the arc hit rule and runs as orders, and its movement
stages (M1, M2) the `leashFree` row. Both read the same `World.h` and kernel text K1 and K2 leave behind, so they follow by construction if K1 and K2 land first.

## 6. Slices

Trees: **sim** (C++ of `tools/iaus_sim`, `tools/gpu`, `native/iaus/kernel`, shared with the GPU line, one agent at a time), **mfo** (the game DLL),
**harb** (Harbinger). At most two agents at once, reviews included. Every brief carries the standing rules: disk log with a HANDOFF, verify every symbol in the
fork, local MSVC build green on the final SHA, `md5sum native/APMF_API.h` before and after, no merge or tag by the coder, the file boundary, MAP.md and
`Docs/SELFTEST.md` in the same change, "would a real person do this" and "does he animate it" asked in the brief, the extension point named.
Every self-test follows `Docs/SELFTEST.md` 8.1: bounded, exclusive, any follower anywhere, the test lends and spawns what it needs. The owner boots and loads.

**Before** = needed before the first base round. **Road-on** = needed before the round's road-on arms. **After** = may follow.

| # | Slice | Tree | Tier, author | Size | Needs | When |
|---|---|---|---|---|---|---|
| F0 | Deck dev deploy of main as it is. The five Stand rows, `bMoveProbe=1`, `bProbeRayCost=1`, `bProbePoint=1`. Evidence file, then an Opus read if a row fails | none | no code. Coordinator gathers, Opus concludes | 0 | nothing | Before |
| R1 | Research note: the engine's melee hit test (reach, arc, facing at the hit moment, how the attacker turns in the wind-up) on 1.6.1170, shape confirmed on 1.5.97 and 1.7.104. Also what holds the aim while a path runs (the old probe P3 question), for H-M3 | none | Opus research, saved to `Docs/research/2026-12/` and Linux-Native-Tools | note | nothing | Before |
| F1 | M-1 S3 as planned: `selftest/TestsStrictOrders.cpp` (`strict.goto`, `strict.kite`, `strict.blocked`), `TrailPoints` in `StrictKit.cpp`, the `[residue]` lines | mfo | B, Sonnet, one Opus pass | 600 | F0 read | Before |
| F2 | `selftest/TestsRuns.cpp`: `run.backoff`, `run.flee`, `run.hide`, `run.step`, `run.ground`, `run.bash`. Each opens its road for its own run only, makes the need true with a lent kit and a spawned foe, and judges the drive: started, arrived or failed loudly, speed, facing, shots, the ch.7 deny seen and released | mfo | B, Sonnet, one Opus pass | 650 | nothing | Before |
| F3 | `selftest/TestsSidestep.cpp`: `strict.sidestep`, dev only, driven through `DevHold` (no production code). Legs: stand and be swung at, step and be swung at, three foe kinds, an archer foe, with and without a standing claim. Prints section 3.5's numbers | mfo | B, Sonnet, one Opus pass | 500 | F1 | Before |
| K1 | The shared rule text, section 5 | sim | A, Opus codes, Opus tier 3 review | 550 | `feat/gpu-g5c`, `feat/gpu-d1`, `fix/iaus-candidate-cap` merged | Before |
| K2 | The model: runs as orders on every road, the arc hit rule from R1, the missile row, regroup as GoTo then leashed Free, the new residue rows, `--roads sidestep`, scenario rows for a sidestep in the mode set (a slow heavy foe, a fast light one, two on him, no room, a foe on the player) | sim | A (sim rule: Fable plan = this document, Opus codes) | 800 | K1, R1 | Before |
| K3 | `tools/field/calib_move.py`, `residue.field.json`, the driver's reader and its refusal, caps from the field file, tests | sim (Python) | B, Sonnet | 300 | F1's line format | Before |
| F2b | Defaults: `bIausHideRoad`, `bIausGroundRoad`, `bIausBashRoad` ON, each only if its rows passed. INI reference, STATUS | mfo | C | 20 | F2 on the Deck | Before |
| M1 | M-1 S5a as planned: `apmf/MoveClaim.cpp`, today's pairwise rules as rows, no behaviour change | mfo | A, Opus, tier 3 | 600 | nothing (own worktree) | Before |
| M2 | M-1 S5b: the strict row, a run under an order, the rank rule of decision 4, `strict.run_under_order`. Then runs ALWAYS go as orders, default ON (ruling Q3), the plain road behind its switch for one release | mfo | A, Opus, tier 3 | 450 | M1, F1 | Before |
| M3 | The sidestep in the game: new `native/move/Sidestep.cpp` (the fill of the three foe facts, the point kind, the executor as a `Run` client), `IausSource.cpp` family map, `[Debug] bIausSidestepRoad` OFF until `move.sidestep` passes, that row (production path, judged against F3's numbers) | mfo | B by shape (logic inside existing mechanisms, new file), Sonnet, one Opus pass. A if the reviewer finds a threading surface | 450 | K1, M2 | Before |
| M4 | Regroup: the executor (GoTo, then leashed Free at the kind's radius), the `regroupRoad` setter, `move.regroup` | mfo | B, Sonnet | 300 | M2, K1 | Before |
| H3 | Harbinger H-M3: `kMove_Disengage` served (the aim released while he travels, so he turns and runs). Fable seat brief from R1, Opus codes, four runtimes. MFO: `kRunMode` one row, the cap. Sim: the disengage cap on | harb, then mfo, sim | A | 300 to 500 plus 60 | R1, M2 | Before, by recommendation (decision 2) |
| G1 | The navmesh view, movement-plan G1, four runtimes | mfo | A, Opus, tier 3 | 1,600 | nothing | Road-on |
| G3a | The native pass, filler half: freeze the picture from snapshots and cached rankings, phase 1 in slices under `sliceMs`, the ray batch on main, the golden replay row | mfo | A | 1,200 | G1, K1 | Road-on |
| G3b | Executor half: assignments to orders through `MoveClaim`'s spot row, keep means no call, the marks read back from `OrderView`, `bIausMovePass`, rows `move.pass_hold`, `move.pass_kite`, `move.pass_keep`, the parity line of 4.2 | mfo | A | 900 | G3a, M2 | Road-on |
| G5 | The old rules moved onto spot kinds one at a time (movement-plan G5). S4 `strict.save`. H-M4 if decision 3 says so. Light (G6), traversal (G7) | mixed | B each, H-M4 A | 250 each | G3b | After |

Order. Now, side by side: F0 and R1 (no trees), F2 (mfo), and the sim tree finishes its GPU merges. Then F1, F3 (mfo) beside K1 (sim). Then M1, M2 (mfo) beside
K2, K3 (sim). Then M3, M4 (mfo) and H3 (harb). G1 can start in a second mfo worktree as soon as a slot is free, since it shares no file with M1 to M4.
One Deck deploy after F1+F2, one after F3, one after M3+M4, one after G3b (memory `stack-tests-reduce-reboot-churn`).

Why each "Before" is before: F0 to F3 produce the numbers the model runs on. K1 changes what a board contains. K2 changes how a fight plays. K3 stops a round
on a placeholder. F2b, M1 to M4 and H3 make the game do what the round will have tuned for the roads a default install has, and their rows are the proof that
lets the roads be on in the round's config. Why "Road-on" can trail: the road-off cells (base-off first, by ruling 12-15) do not read the pass. The road-on arms
may not start before G3b's rows pass, by the 11-24 ruling. Why "After" is safe: G5 replaces rules by spots only when the lab shows the spot form at least as
good, S4 guards a save path the round does not touch, light and traversal sit behind their own switches.

### Traps

- **T1. The implicit Stand refuses the bow.** Filing a claim at the sidestep point is a Stand until the Kite is accepted. M3 files and sends in the same lap and
  F3 measures the gap. If the gap costs a shot, the ask to Harbinger is a filing that names its first mode (an ABI append, its own card), never a retry loop.
- **T2. Never re-send an identical order** (M-1 T4). A sidestep whose point equals the standing order's point is no order.
- **T3. A run's restore carries the old client.** Decision 4 settles it before M2. Without it the sender refuses the restore.
- **T4. `family.N` is positional.** Sidestep is appended. A family inserted in the middle silently re-aims every tuned family weight.
- **T5. `KGenerate.h` is past 1,500 lines.** K1 adds a call, not a body. Crossing further is a stop and report.
- **T6. The dense text.** K1 without the dense phase and its boards lets the card and the DLL part ways before R1 exists to catch it.
- **T7. A hidden holder.** No order on a follower whose G2 hold row (ch.1) can fire until M2 has read Harbinger's block excuses.
- **T8. The picker's limit.** The ring picker walks straight rays. A sidestep point is short and straight, so it fits. A regroup point at the player is not
  always in a straight line: M4 takes the player's own position through `FindStandPoint` and lets the engine path, and reads Blocked as the failure.
- **T9. Do not measure with the engine's dodge mixed in.** F3 logs the dodge count per leg and reports legs with a dodge apart.
- **T10. F2 opens roads from a test.** It sets the atomics for its run and restores them in `teardown` on every end. A release DLL has none of it.
- **T11. A foe that dies ends the leg.** F3 and F2 use the runner's finite health lend (as the strict rows do).
- **T12. Speeds are quoted per gait.** The engine walks, runs and sprints. Every `[residue]` speed line says the movement state it was sampled in.

### Acceptance, per slice

- F0: a result line for each of the five rows, the `[probe-ray]` summary, no EngineDropped under a strict order.
- F1: Harbinger's row specs verbatim (STATUS.md 108-131). SKIP only on "serves the implicit Stand only".
- F2: each run row PASS or a named FAIL with its `[probe-point]` summary. A FAIL goes to an Opus diagnosis with the evidence file, never to a theory.
- F3: every number of 3.5 with its count, at least 20 swings a leg.
- K1: the proofs of section 5.
- K2: with every new switch off, baselines unchanged, key by key. With them on: the scenario rows show the sidestep chosen against a slow heavy foe on him and
  NOT chosen when the foe is on the player (the diagnosis' lesson), under both a placeholder residue and its low and high bounds.
- K3: a round on a placeholder row stops and names it. Tests in `test_tune_driver.py`.
- M1: movement-plan G2's proof (pair rows, one fight's claim lines identical before and after).
- M2: `strict.run_under_order` as specified in the M-1 plan, then one `run.*` row each on the order road.
- M3: `move.sidestep` on the production path. His delay and speed inside F3's measured band. He shoots during the step. The order he had is back after it.
- M4: `move.regroup`: arrives at the anchor inside the goto time rule, then fights inside the kind's radius for 10 s.
- H3: Harbinger's host test extended, a row `strict.disengage` (he faces away while travelling, speed at least 0.9 of his run, no attack started), four runtimes verified in the binaries.
- G1, G3a, G3b: as in movement-plan (G1, G3, section 7 gates P1 to P7), plus the parity line.

## 7. Conflicts with work in flight

| Branch | What it touches | Conflict | Rule |
|---|---|---|---|
| `feat/gpu-g5c` (16 ahead, 46 behind. The unit `mfo-gpu-g5c-1e286bd3` runs on its head) | moves the body of `iaus/MovePass.cpp` into new `kernel/KMovePass.h` (920 lines out, 1,108 in), edits `KMoveTypes.h`, `KTypes.h`, `KList.h`, `KTrust.h`, `PartyPicture.h`, `tools/iaus_sim/MoveWorld.h`, `Oracle.h`, adds `ShadowPass.h` | direct, with K1 (`KMoveTypes.h`, `KTypes.h`) and K2 (`MoveWorld.h`) | K1 starts only after it merges. Nobody rebases or touches it while the unit runs. G3a reads the pass through `MovePass.h`'s entry points, which the move keeps |
| `feat/gpu-d1` (13 ahead) | `tools/gpu/dense/*`, one MAP line | K1 must add the new family to the dense text and its boards | K1 after it merges. If D1 slips, K1 still lands and D1 takes the family in its own closing round, named in both briefs |
| `feat/gpu-b3` (1 ahead) | a bench of the movement window on recorded strict windows, under `tools/gpu` | none in files. Its recorded windows are from before K1 | re-record after K2 before any timing is quoted as current |
| `fix/iaus-candidate-cap` (2 ahead, 0 behind) | `Core.h`, `KDecide.h`, `KTypes.h` (5 lines), harness | a textual neighbour of K1 in `KTypes.h`. The cap becomes a safety stop at 2,048, so a new family cannot be cut by it | merge it first |
| `fix/live-table-ranged-off` (1 ahead, 0 behind) | two tuning files, `live/table.py` single-row removal, a test | none in files. Same subject: it removes the values that push a ranged follower to his blade | merge it first. base-off re-searches ranged-off after K2, with the sidestep as an option |
| The running unit `gu-b1` (bench B1, switches in `Oracle.h`) | `Oracle.h` | K2 must not need `Oracle.h`. A sidestep is an action candidate, the action race already tries it | if a K2 coder finds it needs `Oracle.h`, stop and report. That file has a queue: B1, C1, E0, Q1, O1 |
| The sim tree's queue (D1, R1, C1 ...) | one agent at a time | K1 and K2 take two places in it | recommended place: K1 directly after D1 merges and before R1 writes its first fingerprint. K2 before C1's level F runs, so they are not measured twice |
| `_tuning/rounds` | live round state | none | no slice here writes it |

## 8. Open decisions for the owner

Only what the rulings do not answer. Each is asked through the usual interactive question, never in prose.

1. **Does the 500 ms floor bind a sidestep?** The floor ("no movement decision faster than 500 ms") was ruled for the pass's party-wide window. A sidestep is fired by
   the action decision, as back-off and the hidden step already are. Recommended: the floor stays the pass's. A run fired by an action is bound by its family's own
   cooldown. At 500 ms a sidestep would be decided after most swings have landed.
2. **Turn and run (H-M3) before the base round, or as a delta after it?** Recommended: before. A flee that walks backwards with a runner behind it is not what a person
   does, the flee and hide roads are about to be on by default, and a base round may not lack an option a master round has. Cost: one Harbinger tier A slice
   whose size is not known until R1 is read. If R1 shows it is deep, I will say so in one line and you decide.
3. **What decides whether Harbinger gets a "dodge now" (H-M4)?** Recommended: a registered rule, set now. If F3 shows that a stepping follower avoids fewer than one
   in four of a slow heavy foe's swings at the measured delay, the order road cannot be a reaction, and H-M4's RE note starts at once as its own card. The base round
   runs on what is measured and H-M4 comes as a delta. If F3 shows one in four or more, H-M4 is not built now.
4. **The rank rule between order clients** (open since the S1 review, F4). Recommended, the reviewer's own option: rank is tested only between DIFFERENT clients.
   A run takes over from any client, and its restore re-stamps the order with the client it had. `MoveOrderClear` by a lower client is refused except at the
   lifecycle sites (combat end, retreat, dismissal, load, the held heal). Order: held heal, then Run, then Gambit, then Pass, with Dev above all in dev builds.

Not asked, because a ruling answers it: roads default ON once proven (memory `no-xedit-ship-features-on`). The pass in the game before the road-on tune (11-24).
Melee kite and melee sidestep out of this round (11-25). Lunges allowed, dodging allowed (11-24). Free both ways, per kind (12-13). Runs always as orders (12-13 Q3).
The engine's flee and hide refused under every order (12-08). The oracle's numbers over hand rules (12-15).

## 9. Risks, largest first

1. **The engine may not give a sidestep that matters.** The only field samples of a sideways step are 50 and 62 units a second, and the delay may reach 0.75 s.
   Then the family exists, the oracle never picks it, and the real answer is H-M4, a new seat on four runtimes. The plan finds this out at F3, before K2's numbers
   and before any round, at the cost of one Sonnet slice.
2. **G1 is the long pole of the pass.** 1,600 lines of tier A with per-runtime layout rows. It blocks only the road-on arms, and it has a clean degrade.
3. **F0 may fail.** The merged strict rows have no field result. If Stand does not hold under P-B and P-C, everything from F1 on waits for a Harbinger fix round.
   That is why F0 is first and costs nothing.
4. **The run rows may show the plain-claim drive is as leaky as the 11-17 and 11-24 logs suggest** (one re-point in three lost, 6 of 27 dropped). Then F2b does not
   flip on the plain road and the default waits for M2 (runs as orders). The order of slices already allows that.
5. **K1 misses a fact.** R1 and F3 report after K1 may have started. Mitigation: K1's brief is written after R1's note exists, and the one named follow-up of section 5.

## 10. Not verified

- No ClickUp card text was read. The cards are cited from `backlog-triage-1221.md` only.
- Whether `Family::Retreat` fires in a default install was read from the family map and Harbinger's table, not from a log.
- The per-follower IAUS decision cadence was not re-read. Section 3.3's lap figure is the pump period.
- Swing wind-up times and the foe run speed in 3.3 are assumptions. R1 and F3 replace them.
- Harbinger's probe P3 result (what holds the aim) was not found in STATUS.md. R1 takes the question.
- `strict.*` field results after the merges: I searched `_agentlogs/mfo` by file name and found none. A result may exist in a Deck evidence folder I did not open.

## Owner's ruling 2026-12-22: the Deck numbers are the ceiling

"as far as the moving to target, and holding position its very likely what you are seeing in game testing is the absolute best one can do in combat." No further work to hold or reach a spot more tightly. Pass marks follow the Deck; the simulator takes the measured numbers (an attack moves him 118 u at the median, 325 u at p90) so that training never expects more than the game allows.
