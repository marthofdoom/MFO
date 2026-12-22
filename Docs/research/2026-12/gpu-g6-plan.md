# GPU sim slice G6: the rollout world in the kernel subset, and G7 / G8 / G10 checked against it (plan)

> **Superseded where they differ by marth's rulings of 2026-12-21, at the top of `gpu-architect-assessment.md`.**

Fable plan, 2026-12-21, on main `c75b3cfb` (G0 to G5a merged, G5b being coded, G5c next). No production code here. A fresh Opus codes each
slice, another Opus reviews. Parent plan: `gpu-sim-plan.md` (its rows G6 to G11 are corrected by this document). Sibling: `gpu-g5-plan.md`.
Work log: `_agentlogs/mfo/plan-gpu-g6.md`.

**CORRECTED 2026-12-21 by `gpu-native-plan.md` (measured).** The form of this plan, one lane a slot running the legacy tick as one
large text, is NOT built: the movement pass in exactly that form gave the whole card the work of 1.4 to 2.7 host threads, against 8 to 90
for the same code cut into items. What stays from this document: the inventory (1), the equality traps (3.4), the request shape (4,
now slice O1 on the legacy text), the measured mix (5.2), routes (6), G6n, probe 1 (changed), G7's content (now first). What is
replaced: the slot (2), sections 5.1, 5.4 and 5.5, the slice table of 7 from G6s on, and G8 and G9 of 8. Every count below was read from the tree at that SHA or measured by a run named beside it.
A number marked ESTIMATE is not measured.

marth 2026-12-21: "all GPU parts completed". marth 2026-12-15: "the progression of time within our sims is sequential, but everything
occuring can be parralellizes, so the 18 fps sim could run in MASSIVE time compression if built right".

Settled and not reopened: rollouts only on the GPU and the CPU keeps the oracle logic. One templated text shared with the DLL. E1 bitwise
until G7, E2 for the numeric switch. HIP on gfx1101 (12.87 GB). Capacities from the job's input with a loud refusal. No learned value for
labels. The tie stop rule only in screening stages. Per-fight checkpoints. Unattended acceptance scripts with one VERDICT line.

## 0. The short version

- **G6 is twelve coder passes and one probe, not two passes.** What one rollout executes in `tools/iaus_sim` is about 4,000 lines, 437 KB and 4,800 statements of
  dense text (section 1). All of G5 was 240 KB and 3,125 statements and took three passes. The parent rows said 1,500 + 1,000 lines.
- **One text, two instantiations, no SoA rewrite.** The world's headers are compiled twice: namespace `Sim` with today's types (the legacy
  sim, untouched in meaning) and namespace `SimK` with bounded lists over one block of memory per rollout (the slot). A slot is one block,
  copied with `memcpy`. Structure of arrays is NOT built in G6. It becomes a G9 lever for the fields G8 measures as hot (section 2).
- **One lane per slot, in the legacy order.** A slot runs the text of `RunFor` as it is: serve when the pump is due, then step the world.
  Nothing is reordered inside a rollout, so the CPU kernel build equals the legacy sim bit for bit by construction. Phase queues, flat
  scoring and a ray queue are G9 work, each one a pure function moved to another kernel (section 3).
- **No engine draw is made in an oracle rollout.** With the per-actor streams on (the default, `World.h:488-497`) every draw is a
  splitmix step keyed by (body, draw site). So the device needs no `std::mt19937_64`, and G7 needs no Philox (section 3.3).
- **One fight cannot fill the pool.** Measured on three oracle jobs of the S5-F shape: a fight is a chain of 45,000 to 470,000 sequential
  ticks with 120 to 180 rollouts alive on average. A pool of 16,000 lanes needs 90 to 130 fights in flight. Fights become host threads
  blocked on the pool, a GPU job becomes a batch of many (scenario, class) units, and a kill loses the fights in flight (section 4).
- **Routes: a shared table for the world's, in the lane for the pass's, and they do not decide the plan.** A route is 4.6 to 8.6 us
  on the device against 21 us on one host thread, so sixteen host threads search routes faster than the whole GPU. But a rollout
  really searches only 64 to 78 short routes (2 to 3% of its time), nine in ten of them inside the movement pass. The world's routes
  are a pure function of (place, door stamp, from triangle, to triangle, walker) and are read from a table the host fills (section 6).
- **Where the time is (measured):** the movement step 32 to 38% of a rollout, the decision 25 to 35%, real rays 13 to 17% after the
  host's memo. A lane has no memo, so without one of its own the rays alone can hold the device near 30 host threads (5.2).
- **The speed is not known yet, and the plan says where it will be.** Speed-up over 16 threads = R / 10, where R is the device's
  throughput in host threads. R is measured for rays (60), points and walks (70) and routes (4.5) only. Two STOP gates: probe 1 (the
  decision code and the movement pass on the device, on recorded boards and windows, before any world code moves) and gate 2 (the real
  rollout on the device, before the pool, the driver and the app are built). Section 5 has the model and the thresholds.
- **CPU threads draw whole rollouts from the same pool** (G8b, G10b). Same kernel text, same bits, so who ran a cell cannot matter. It
  adds about one "16 threads" to whatever the device gives, and it is what makes a small request fast (section 8).

## 1. Inventory: what one rollout executes (measured at `c75b3cfb`)

Counted with `wc -l`, bytes, and `;` as a statement count, because these files hold many 300-column lines and line counts understate them
(154 lines of `World.h` are over 200 characters). For scale: the 13 files of G5 were 3,149 lines, 240,620 bytes, 3,125 statements.
`Generate.cpp` before G4c2 was 1,239 lines, 92,413 bytes, 812 statements, and that was one pass.

| Part | File:lines | Lines | Bytes | Stmts | Kernel text today | Where it goes |
|---|---|---|---|---|---|---|
| admission of a rollout | `Oracle.h:573` `Stream` | 1 | 0.9k | 14 | no | G6f `Admit` |
| the loop | `Oracle.h:508-513` `RunFor`, `:385-390` `RolloutPolicy` (a `std::function first`), `:380` `OracleHeld` | 13 | 1.6k | 25 | no | G6f, the option as data |
| applying the option | `Oracle.h:514-560` `Apply`, `:165` `SeesFrom`, `:178` `Cooled`, `:180` `BlockCooldown` | 52 | 6k | 80 | no | G6f |
| the result | `Oracle.h:100-140` `UtilityTeam`, `UtilityV1`, `DownsOf`, `PotionCost`, `World.h:2051` `TeamWon` | 64 | 5.8k | 53 | no | G6f |
| the decision, sim side | `Policy.h` whole: `FillEstimate` `:35`, `PreparePick` `:67`, `FillSpellEstimate` `:85`, `SimGenerate` `:104`, `MakeSnapshot` `:127-277`, `FillCooldowns` `:278`, the runs `:298-378`, `FireRaw` / `Fire` `:379-538`, `IausPolicy::ServeWith` `:552-616`, `Account` `:617` | 654 | 68.6k | 818 | no | G6e2 |
| the decision, native | `Generate` (KGenerate.h), `Score` (KScore.h), the pick (KPick.h), `Estimate`, `Disengage`, `Reposition` | | | | YES (G3 to G4c2) | called as is |
| | `Decide.cpp` 393 lines: `Decide`'s body over `Mind` and `std::span<const Candidate>`, `SharpPick` `:64`, `TopRanked` `:278`, `:290`, `OnFired` `:362`, `OnPostureFired` `:383`, `EndDecision` `:388`, `NextAskList` (Generate.h), `ReachBook.h` 150 lines (the learner, an `unordered_map`) | 543 | 35.6k | 265+ | no | G6e1 (tier A, the DLL compiles it) |
| the world's types | `World.h:127-211` `Effect`, `Shot`, `Body`, `Area`, `Hazard`, `Commanded`, `Spawn`, `:339-438` `GRow`, `PotWorth`, `Ctl` | 185 | 20.3k | 255 | no | G6a1 |
| the tallies | `World.h:212-338` `Tally` (4,096 bytes, two vectors) | 127 | 17.6k | 123 | no | G6a1 (numbers stay, the two vectors are host only) |
| the world | `World.h:439-2040` `Fight`: state `:455-520`, and every method. `StepWorld` `:1958-2040`, `Brain` `:1674`, `Feet` `:1818`, `Regen` `:1854`, `Physical` `:956`, `SpellHit` `:1004`, `Move` `:1106`, `Resolve` `:1253`, `StartCast` `:1575`, `ReleaseCast` `:1471`, `DetectPass` `:615` | 1,602 | 176.5k | 2,032 | no | G6b1, G6b2 |
| detection | `Detect.h` (calls `Light::DetectLevel`, kernel after G5b) | 86 | 7.7k | 68 | after G5b | G6b1 |
| the environment | `EnvWorld.h` whole: `EnvSees` `:74`, `EnvTryStep` `:155`, `EnvPlan` `:251`, `EnvMove` `:294`, `EnvStep` `:361` | 380 | 38.4k | 457 | no (it calls the G5a queries) | G6c |
| | `Env.h:113-124` `Nav` (384 bytes a body), `:152` `View`, `:164-190` `FindRoute` and the route cache | 80 | 9k | 90 | no | G6c |
| the strict road | `StrictWorld.h` whole: `StrictPublish` `:43`, `StrictRedraw` `:62`, `StrictStep` `:83`, `StrictFeet` `:110` | 172 | 19k | 184 | no | G6c |
| the movement holder | `MoveWorld.h` whole: `MoveFill` `:68`, `MoveOpen` `:110`, `MoveRays` `:131`, `MoveClose` `:195`, `MoveStep` `:237`, `MoveWalk` `:261`, `Move.h` (the tuning tables, `MoveClaim` 536 bytes, `MoveState`, a function pointer `forceRule` `:200`) | 543 | 55.7k | 662 | no | G6d |
| the movement pass, native | `MovePass.cpp`, `Spots.cpp`, `Light.h`, `EnvTrust` | | | | after G5b, G5c | called through `KernelOps` |
| rays and routes, native | `KEnvQuery.h`, `KPath.h` | | | | YES (G5a) | |
| **Sim text a rollout executes** | | **about 4,000** | **about 437k** | **about 4,800** | | |

The switches. The rollout files read about 70 mutable globals at 395 places (`g_v3` 43, `g_v4` 38, `g_residue` 36, `g_moveFault` 35,
`g_envT` 31, `g_t2` 30, `g_road` 29, `g_moveT` 22, `g_mirror` 11, `g_stealth` 9 and 60 more). Device code cannot read a host global. They
are job constants: G6s puts them in one table reached from the fight.

Other things in these files that are not kernel constructs (counted): 47 `std::vector` members and locals (27 more in `Env.h`, mostly the
loader), one `std::map` (`Ctl::firedAt`), one `std::unordered_map` (`Ctl::occSince`, used only by `find` / `try_emplace` / `erase`, never
iterated), 9 `shared_ptr` uses in `World.h` (the actor spec `:139`, the build, a hazard's spell, the mesh edit), 3 `make_shared<ActorSpec>`
for a summon made inside a fight (`World.h:1443`, `:1449`, `:1534`), 3 `std::function` (`Oracle.h:386`, `:490`, `:653`: only the first is
in a rollout), 52 `fprintf` (the trace, never set in a rollout), 138 reads through `spec->`, 55 through `D->` (two of them a string-keyed game setting), 21 calls of
an inexact math function (`cos` 7, `sin` 8, `atan2` 4, `pow` 1, `acos` 1) and 92 `std::hypot`, some with three arguments. No sort and
no recursion in the world files (checked by grep).

**What stays on the host, unchanged:** `Oracle.h:141-310` (the options and the class filter), `:561-623` minus `Stream` (the race's
statistics, `Choose`), `:624-962` (`Order`, `Serve`, the dumps), `Setup.h`, `Data.h`, `Load.h`, `Scenarios.h`, `ModeSet.h`, `ModeGen.h`
(except the rules behind `forceRule`), `Results.h`, `Tune.h`, `sim.cpp`, the loot and town labs, `RayMemo.h` (the exact memos stay in front
of the host's out-of-line queries, as in G5), the route cache's storage (`Env.h:164-190`), `Arena.h`.

**Out of the pool in its first version** (the job says `backend=cpu reason=<what>`, a documented contract): a fight with a mesh edit
(`Fight::meshEdit`, the S3 trust scenarios), `--oracle-shared-stream` (the rollouts then draw from `std::mt19937_64`), loot in the fight
world, `--world v2 / v3` (no environment), a traced fight.

### 1.1 State size per slot, with the real fields

`sizeof` measured with the sim's own headers (`_tuning/gpu-plan/g6-plan/bin/sizes.cpp`). G0's maxima are quoted as a floor only
(MFO-B976, MFO-B1011).

| Piece | Today (host) | In the slot | Capacity comes from |
|---|---|---|---|
| `Fight` itself | 15,736 bytes: two `Rng` 5,008 (never drawn from in a split rollout), `posHist` 5,888 (`lean` rollouts never write it), `Tally` 4,096, the rest about 750 | about 5 KB (no engines, no history ring) | fixed |
| per-actor streams `xs` | (bodies + 4) x 38 x 8 bytes | the same | bodies |
| a body | `Body` 1,408 (`Combatant` 264, `Nav` 384) + `fx` 32 bytes each, `spellReady` 8, `burst` 16, `lit` 16, `pairLvl` 8, and the combatant's own lists | about 4.5 KB at 32 effects, 32 timers, 64 samples | bodies = party + foes + late spawns + the summon limit of the job. Effects have no structural bound: a budget, loud |
| a follower | `Ctl` 5,568 (`Book` 2,968, `Profile` 328, `Mind` 104, three `Style` 288) + book entries 288 each + their nested lists + `active`, `firedAt`, eleven small lists | 8 KB + 0.5 KB a book entry | followers and book size are the job's input (`v4list` has 132 entries: 75 KB a follower) |
| shots, areas, hazards, commanded, late | 48, 56, 64, 32 bytes each | under 4 KB | budgets, loud (hazards and `lit` were never exercised by G0: MFO-B976) |
| doors | 44 bytes each | the place's count (66 at most in the fixtures) | job input |
| the movement state | `MoveState` 1,720, `PartyPicture` 1,448, `MoveClaim` 536 a follower, `Member` 344, `Foe` 52, `Spot` 56, `PairFact` 48, `PathFact` 384 | pool (64 + P) x 56 = 4 KB. Facts 1,056 x 48 = 51 KB. **Paths: 2 P (64 + P + F) x 384 bytes = 380 KB at P 6, F 8.** The window's work lists and the search scratch: 20 to 300 KB with the triangle count | `CapsFor` of G5b (`gpu-g5-plan.md` section 4). `paths` is the large one, and G5c's shadow run prints its real fill |
| the decision scratch | `Snapshot` 3,568 + lists, `Generated` 272 + 360 a candidate | one snapshot and one candidate list a slot (only one follower is served a tick): about 60 KB at 132 entries | `GenCaps CapsFor` of G5a |
| **a rollout copy today** | **26 to 65 KB** (G0: 15.7 KB + 10.7 to 49.4 KB of heap) | | |
| **a slot at structural capacities** | | **ESTIMATE 110 KB (the mode oracle's small fights) to 1 MB (6 movers, 132 entries, 1,506 triangles)** | G6a2 prints the real figure per job |

So structural capacities cost 4 to 15 times today's copy. That is affordable because the pool does not need 100,000 slots: the device
saturates at some thousands of lanes (section 4). 16,000 slots of 300 KB are 4.8 GB. G6a2's acceptance prints the slot size of every E1
job, and a job whose slot would leave fewer than 4,096 slots in 10 GB is refused by name (then `paths` gets a measured capacity as a job
parameter, as `gpu-g5-plan.md` section 4 already allows).

## 2. The slot, and how the legacy `Fight` becomes one

### 2.1 One text, two instantiations

The world is host-only code, so it is not bound to the DLL's "template over the data type" idiom, only to its rule: one text, never a
copy. The cheapest way to keep that rule over 437 KB of member functions:

- **The world's headers are compiled twice, in two namespaces.** `Sim` is today's world with today's types: `std::vector`, `std::string`,
  `shared_ptr`, the trace. `SimK` is the same text with the kernel's types. A small policy header (`tools/iaus_sim/k/Policy.h`, new)
  names the types the text uses: `List<T>` (`std::vector<T>` in `Sim`, `Kern::SpanVec<T>` in `SimK`), `Map<K, V>` (`std::map` or
  `std::unordered_map` in `Sim`, `Kern::KMap` in `SimK`), `SpecRef` (a `shared_ptr<const ActorSpec>` or an index into the job's table
  that dereferences to `SpecK`), `Name` (a `std::string` or nothing), `SIM_TRACE(...)` (the `fprintf` or nothing). The files that hold
  the world lose their `#pragma once` and are included once per namespace by one wrapper.
- **Why not class templates over a policy `P`**, as G4 and G5 did for native: every one of about 200 functions would become a template,
  `Fight` a 176 KB class template, and each nested dependent type would need `typename`. The text would change everywhere for no gain,
  since nothing outside the sim instantiates it. Two namespaces change the declarations of the lists and nothing else. If hipcc or
  `klint` cannot take the double inclusion, that is a STOP-and-report of G6a1, and class templates are the fallback.
- **The legacy sim is the `Sim` instantiation.** It keeps every host type, so the oracle, the labs, the results and the trace read what
  they read today, and E1 on the E1 jobs is the proof at every pass that the text did not move.
- **A file joins `SimK` when its pass makes it kernel clean.** Until then its functions are fenced (`#if !SIM_KERNEL || SIM_K_STAGE >= n`).
  The order of the passes is the call order from the leaves up, so no pass needs a stub.

What a pass changes in the one text, each provable by E1 because the `Sim` side must not move: a `std::vector` declaration becomes
`List<T>`, a local vector becomes a list carved from the lane's scratch, a string member becomes `Name`, `fprintf(trace, ...)` becomes
`SIM_TRACE`, `std::erase_if` becomes `Kern::EraseIf`, `std::min` becomes `K::Min` (MFO-B1016), a float to int cast becomes `K::ToInt`
where the value can be out of range, `std::` math becomes `K::` (which forwards to `std::` under `MFO_K_STD`, so the legacy numbers stay),
a `std::function` becomes an enum and a `switch`, a global switch becomes `sw->`.

### 2.2 The slot is one block

- **Layout.** `SimK::Fight` at the front, then every list's storage, carved by one `Carver` from capacities `WorldCaps CapsFor(job)`
  (bodies, followers, book entries, doors, triangles, the party and foe counts of the place, the tuning's budgets). All slots of a pool
  have the same capacities, so they have the same size and the same layout. The slot is NOT a structure of arrays. Reason: a
  per-field array layout would need an accessor at every one of about 5,000 member reads, a second text in practice. What it buys
  (neighbouring lanes read neighbouring words) is a memory effect that only G8a can measure. G9 moves the fields that measure hot.
- **Copy.** Root to slot is a `memcpy` of the block followed by `Recarve`: the same carve sequence run on the new block, keeping every
  list's count. So a list keeps its pointer form (`Kern::SpanVec`, `KMap`, the picture's lists of G5b) and no second list type is needed.
  `Recarve` also sets the slot's pointers to the job's constants (the switch table, the spec table, the environment pack).
- **One enumeration of the members.** One function visits every member of every slot type once. `Carve`, `Recarve`, `ToSlot`,
  `FromSlot`, the end-state hash and the round-trip check all run through it, so a member cannot be in one and missing from another.
  A `static_assert` on `sizeof` of each `Sim` type (`Body` 1,408, `Ctl` 5,568, `Fight` 15,736 today) makes "I added a field" a compile
  error until the visit is edited. MAP.md gets the line "to add a field to the world: edit the visit, then the pin".
- **Job constants, never per slot:** the environment pack (`Env::ViewK` and its facts, G5a / G5b), the actor specs and spells as plain
  rows (`SpecK`, `SpellK`, `BuildK`: the strings dropped, the vectors as spans, one row per host OBJECT because `HazardHit` compares spell
  pointers), the rules and the game settings the world reads (resolved from their string keys once), the tuning, the profiles, the class
  gates, the switch table, the route table (section 6). A summon's spec is made inside a fight, so the slot holds its own small spec rows
  (the job's summon limit), and `SpecRef` has one bit for "mine".

### 2.3 `ToSlot` and `FromSlot`

- `ToSlot(const Sim::Fight&, block)`: member by member through the visit. A vector becomes the list (overflow: the request is REFUSED
  by name, the job fails, never a truncation). `Combatant` becomes the view row with its lists carved beside it. `shared_ptr` becomes the
  table index. The movement state uses G5c's own picture conversion (its shadow pass already copies a host picture into a
  `PartyPictureK`).
- **Copy-on-write pictures and memos** (`gpu-g5-plan.md` section 3). The picture's caches (`mesh`, `wallVert`, `still`, `exitMemo`,
  `exitFlood`) change no result, so the slot has none: the mesh facts are read from the pack, the rest is computed fresh into the
  window's scratch. `pic.facts` and `pic.paths` are STATE and are copied. The host's exact memos (`RayMemo.h`) and the route cache stay
  host side. A lane computes a ray. It reads a route from the table.
- `FromSlot` exists for the checks only: the round trip (`FromSlot(ToSlot(F))` equals `F` member by member, at every root and every
  64th step of the E1 jobs, caches excluded) and the end-state comparison of `rollcheck` (section 7, G6f).
- Not converted, by design: `R`, `V` (section 3.3), `posHist`, the trace, `killOrder`, `ctrlTried`, the names. `SimK::Fight` has no
  engine: a direct draw in `SimK` sets the slot's fault and fails the job.

## 3. Phases, queues, order and random numbers

### 3.1 A tick is the legacy tick

```
launch(slots lo..hi, T ticks):  one lane per slot
    while (!over && now < until && ticks < T):
        if (now >= nextPump) { nextPump += pump; Serve(rr); rr = (rr + 1) % followers; }      // RolloutPolicy::Serve, the option on the first lap
        StepWorld();                                                                          // World.h:1958, in its own order
    at the end of the fight or the horizon: answer[cell] = Utility(slot), state = Done
```

That is `RunFor` (`Oracle.h:508`). Rollouts are independent: a slot reads its own block and the job's constants, and writes its own
block and its own answer. So no order between slots can change a number, and inside a slot the order is the text's. The CPU kernel
build (`SimK` under g++ with `MFO_K_STD`) therefore equals the legacy sim bit for bit, and the proof is per rollout (`rollcheck`).

The parent plan's phases P1 to P7 are NOT built in G6. Why: a phase queue suspends a rollout in the middle of a tick, and the world's
calls are deep (`StepWorld` to `Brain` to `Move` to `EnvMove` to `EnvPlan` to a route). Plain function text cannot be suspended there
without being rewritten as a state machine. What the text already offers, and what G9 uses:

| Seam | Why it is safe | Built |
|---|---|---|
| the pump: `Serve` is the first thing in a tick | a tick can be cut in two launches there: decide, then step | G9 (the snapshot, `Generate` and the flat score as their own kernels) |
| the movement pass asks and answers in stages (`Work::Stage`, `RayAsk` / `RayAnswer`, the path units, `Phase1Units(maxUnits)`: "the clock only decides where to pause") | the pass is already resumable between units, and where it pauses changes no result (the E1 jobs are equal at 1 and 8 threads, whose clocks differ) | G9 (ray asks and path units answered by queue kernels between ticks) |
| a route of the world is a pure function of its key | a table lookup anywhere | G6c (the table), G8b (the device side) |
| every ray of sight | pure, cheap (21 ns), asked 10 to 50 times a tick | inline in the lane. A queue only if G8a shows the divergence |

Slots of one root share their clock, so they serve and open movement windows on the same ticks. Slots of different roots do not. A
wave of 64 lanes that mixes roots runs the serve path and the step path in the same tick and pays for both. So G8b admits a root's
cells into contiguous slots (a request is 80 to 260 cells at the median: one to four waves). That is the whole "phase binning by root
clock" of the parent's G9, and it costs nothing.

### 3.2 What a rollout shares, complete list

| Shared thing | Why it cannot change a result |
|---|---|
| the environment pack, the spec / spell / rules tables, the tuning, the switches | read only for the job |
| the route table (section 6) | a value is a pure function of its key. A missing row is computed by the reader |
| the host's exact memos, the route cache, the picture's caches | host side only, each one exact by its own proof (G1, `iaus-sim-v4.md` 2.7, `PartyPicture.h:146`) |
| the answer table | one writer a cell |
| host counters `g_moveNs`, `g_moveWindows`, `g_moveRays` (`Move.h:216`) | "host time, in no metric and no compare". Not in `SimK` |

### 3.3 Random numbers: nothing to port

- With `OracleCfg::split` on (the default. `--oracle-shared-stream` turns it off and is a diagnostic), every draw of a rollout is
  `Fight::Unit(body, site)` (`World.h:488-493`): a splitmix64 step on the stream `xs[body x 38 + site]`, started from
  `Mix64(splitSeed ^ Mix64(c + key)) | 1`. Integer arithmetic only, the same on every compiler and on the device.
- The strict road's own luck is hashes of `avSeed` (`StrictWorld.h:24`, `World.h:1153`, `MoveWorld.h:226`, `:272`). Integer too.
- `Stream` (`Oracle.h:573`) sets, in this order: `trace = null`, `lean`, the seed of `R`, and on the strict road `avHoldWin`, `avHold`,
  `avSeed = Mix64(s0 + 13 k)`, the seed of `V`, `StrictRedraw`. Then `split`, `splitSeed = s0 + 7919 k`, `xs` emptied. `Admit` does the
  same on the slot, minus the two engine seeds.
- `World.h` has 9 direct uses of `R` / `V`. Four are the off branches of `RU` / `RP` / `VU` / `VP` (`:494-497`). The coder lists the
  other five with their guards. `SimK` has no engine: reaching one is the fault `direct draw`, which `rollcheck` would show on the first
  rollout. A reachable one is a STOP-and-report (then, and only then, a `std::mt19937_64` twin with libstdc++'s `generate_canonical`).
- On the plain road (not strict) `RaceSeed` draws `F.R.g()` in the REAL fight (`Oracle.h:570`). That is host code and does not move.
- Time is `now += TM::dt` in double, the same text on both sides. It is not changed to integer ticks (section 8, G7).

### 3.4 The hardest equality traps (each is a line in a coder's brief)

1. **The option is code today.** `RolloutPolicy::first` is a `std::function` that captures `opt[i]`, `ci`, `cfg`, and in an order race
   also writes `claim[ci].pick = given(opt[i])` BEFORE the loop and calls `MoveNoteFront` after `Apply` (`Oracle.h:729-732`, `:844-847`).
   As data: `{ kind, ci, firstUntil = F.now + 1.0, the Opt (ext, target, idx, the candidate's core row), commit, every, the given pick,
   the ranked action to note }`. The action race applies at admission, the order race at his first lap within one second if he is not
   held (`OracleHeld`). Both shapes, and "cannot be applied" as an answer.
2. **Argument evaluation order.** g++ and clang order the arguments of a call differently. Two calls with side effects inside one
   expression (two draws of the same stream, a draw and a state write) give the legacy number under g++ and another under hipcc. E1
   cannot see it (both sides are g++). Rule: one draw a statement, and `klint` gets the rule `unsequenced-draw`. G8a's device comparison
   is the first check that can catch a missed one.
3. **Three-argument `std::hypot`** (`World.h:526` `Dist`, and 3D lengths in `EnvWorld.h`). libstdc++ computes it as
   `m * sqrt((x/m)^2 + (y/m)^2 + (z/m)^2)`, which is its own formula, not a correctly rounded one. `K::Hypot3` must be that formula
   under `MFO_K_STD` and in the portable build, or every distance moves.
4. **Writes in a `const` reader.** `MakeSnapshot` takes a `const Fight&` and still writes state: the `mutable` members of `Ctl`
   (`occSince` `World.h:356`, `pick` `:411`, `trend` and its head and count `:416`, `entryFoe`, `entryEnded` `:436`) and two
   `const_cast`s (the cap tallies `Policy.h:189`, `wwMirror` `:273`). The slot's snapshot fill writes them too, in the same order,
   and the visit of 2.2 lists them as state.
5. **The snapshot's nested lists.** `Combatant::resists` is cleared and refilled per foe, `SpellEntry::activeOn` and `allyRoadOn` per
   entry, `willWork` is searched and appended. The kernel owner of a snapshot (`SnapStore`, G6e2) carves a list per element up front.
   An element moved after its list was carved (`sn.foes.push_back(std::move(k))`) must carry its storage with it.
6. **Pointer identity.** `Unit` finds a body's index by address (`World.h:489`), `HazardHit` compares spell pointers, `&c == &F.ctl[0]`
   marks the subject. All keep their meaning with spans, provided the spec table has one row per host object, not per value.
7. **A body added during a step** (`Add`, a late spawn, a summon) takes the next stream index and can reallocate `b` on the host. The
   slot has room up to its capacity, and past it the slot faults. Any reference held across `Add` is a bug on both sides.
8. **`unordered_map` order.** `occSince` is never iterated (checked). The `ReachBook` learner must be checked the same way before it
   becomes a sorted `KMap`. An iteration found there is a STOP.
9. **Summon specs made in the fight** (`World.h:1443`, `:1449`, `:1534`) are slot state, not table rows.
10. **The exit of the loop.** `until = cfg.H >= F.maxSec ? -1 : F.now + cfg.H` (`Oracle.h:572`) is computed from the ROOT's clock.
11. **`TryCastRay` / `TryFindPath` clear the scratch's overflow flags** (MFO-B1020). Every kernel call goes through the `Try*` entry
    and carries `false` outward to the slot's fault. `klint` rule `try-entry`: no direct `q::CastRay` / `path::FindPath` in `tools/`.
12. **`std::min` on the device** (MFO-B1016): 36 lines in six native kernel headers. Closed in G6n, before anything is compared on the
    device.
13. **Hashing the end state.** By value through the visit, never the block's bytes: padding, the dead tail of a list and `-0.0` would
    make equal states differ, and NaN payloads the reverse.

## 4. `roll` and `FreshOf` as batched requests

### 4.1 The request

```
struct Cell   { std::uint32_t option; std::uint64_t seed; std::int32_t stream; };       // the stream index includes kFreshK and kModeStream
struct Answer { double utility; std::uint8_t status; std::uint32_t steps; };            // status: ran, cannot be applied, fault
RollPool::Run(const Root&, std::span<const Cell>, std::span<Answer>);                   // blocks the calling fight
```

A `Root` is the real fight's state (one `ToSlot`), the follower, the kind (action or order), the horizon, and the options as data
(trap 1). It is uploaded once a race and stays until the race's last request.

The seven places that roll today, and what each becomes:

| Site | Today | As requests |
|---|---|---|
| `RunRace` `Oracle.h:583-587` | for each stream of the look, for each option alive: copy, roll, push | one request a look: the cells (k ascending, then i ascending) of the options alive when the look starts |
| `FreshOf` in `Choose` `:610-618`, `:620` | `fresh(i, k)` one at a time for the winner and a default, up to K = max(8, n) each | one request per default: the cells both options still miss up to K |
| the dump's full and fresh rows `:745-746`, `:864`, `:873` | loops to the ceiling | one request an option, or one for the decision |
| the mode leads `:761` | `play(i, from, n)` | one request a call |

**Why no oracle decision can change.** A stream's seed depends on (s0, k) only, never on which options stand (the property
`oracle_replay.py` is built on). `roll` reads `F`, `opt`, `cfg` and writes nothing outside its copy (checked for both lambdas,
`Oracle.h:729-732` and `:844-847`. `Ok`, which counts refusals, is not called in them). So a cell's answer is the same whenever and
wherever it runs. The host then CONSUMES the answers in the legacy order and applies the legacy rule to each:

- In a look, when the answer of (k, i) is "cannot be applied", option i dies and its later cells of that look are dropped unread.
  Legacy never ran them. The pool ran them for nothing.
- `rollouts` (printed, and part of E1) is counted when an answer is consumed, never when a cell is issued.
- `Choose` stops an option's fresh row at its first "cannot be applied", as the `while` loop does.
- Adaptive stopping is untouched: the look's statistics (`Lead`, `TCrit`, the pair rule, `kTwinMin`) run on the host between requests,
  on the same `U` rows in the same order. Common random numbers are the cell's stream index. The cuts that skip a race (`kCutSkip`),
  cluster places (`kCutCluster`) or prune options run before the first request, as today.

Before the device exists (G6g), `Run` is served by the sim's worker threads running `SimK` rollouts. That already parallelises a
fight's rollouts across cores, which the legacy job shape cannot (review R5 of the S5-F arms: a job plays its fights serially).

### 4.2 Pool fill, measured

Method: a scratch copy of the sim at `c75b3cfb` with counters in `RunRace` and `FreshOf` (`_tuning/gpu-plan/g6-plan/src`, never
committed, `fill.py` beside it), three jobs of the S5-F residue-arm shape, one thread each on cores 8 to 10, 40 minutes:
`--mode-test --mode-source gen --mode-family design --mode-oracle --mode-class <c> --mode-n 1 --mode-fights 2 --move-caps strict
--oracle-prune target --oracle-pair 0.10 --oracle-nmin 4 --oracle-order-pair 0`, `MFO_SIM_ENV_DIR` = the frozen S5-F places. No
`--mode-cal` (the frozen table belongs to another binary), so the arms' residues are the defaults. A request = one look of a race, or
one fresh batch of `Choose`. Mean live cells = the slot-steps of a fight divided by its serial depth (the sum over its requests of the
longest rollout): what one fight keeps busy on a pool that advances every slot together.

| | archer | knight | evoker |
|---|---|---|---|
| fights finished in the sample | 9 | 4 | 2 |
| decisions that raced (one root each) | 253, about 25 a fight | 318, about 70 a fight | 180, about 70 a fight |
| requests: race looks + fresh batches | 1,338 + 82 | 1,565 + 146 | 1,006 + 79 |
| requests a decision | 5.6 | 5.4 | 6.0 |
| rollouts | 215,560 | 299,884 | 255,268 |
| rollouts a fight | 8,200 to 33,400 | 59,600 to 63,700 | 79,400 to 108,600 |
| rollouts a decision | 852 | 943 | 1,418 |
| cells a request: mean / median / p90 / max | 152 / 80 / 384 / 1,088 | 175 / 96 / 416 / 1,536 | 235 / 128 / 576 / 1,408 |
| cells that could not be applied | 1,053 (0.5%) | 1,072 (0.4%) | 776 (0.3%) |
| ticks a rollout: mean / p90 / max | 596 / 876 / 1,790 | 865 / 1,331 / 2,423 | 799 / 1,231 / 2,295 |
| a fight's serial depth in ticks | 45,000 to 172,000 | 295,000 to 379,000 | 344,000 to 466,000 |
| slot-ticks a fight | 5.8M to 19.5M | 45.9M to 57.4M | 52.6M to 89.0M |
| **mean live cells of one fight** | **122** | **158** | **184** |
| fill inside a request (mean rollout / longest) | 0.64 | 0.63 | 0.60 |
| fresh batches: share of the work / of the depth | 8% / 6% | 10% / 10% | 7% / 8% |
| looks 1 to 3 (streams 0 to 15): share of the rollouts / of the depth | 20% / 46% | 19% / 45% | 18% / 45% |

Not in the sample: order races. These units are mode-test arms, which force the order, so all 751 decisions are action races. The
class-oracle jobs race orders too (the parent plan: 84 to 97% of their rollouts sit in races that run to the ceiling, so their
requests are larger). G6g repeats this count on such a job before G8b sizes the pool.

Reading it:

- **A fight is serial in its requests and narrow inside them.** A decision is 5 to 6 requests one after another (each look needs the
  last look's statistics), a request is 80 to 130 cells at the median, and a third of a request's slot time is idle because its
  rollouts end at different ticks. One fight keeps 120 to 180 lanes busy. It cannot fill a pool of thousands.
- **How many fights must run at once.** Lanes wanted divided by mean live cells. The device's useful lane count L is not measured yet
  (G8a measures the throughput curve). For L = 8,000 / 16,000 / 32,000: 45 to 65 / 90 to 130 / 175 to 260 fights in flight.
- **What that does to the job.** Today a job is one (scenario, class) unit on one thread. A GPU job is a BATCH of units in one process
  (one process owns the device: two processes would time-slice it). Each fight in flight is a host thread that sleeps in `Run`: no
  coroutine and no change to the oracle's code. `--threads` splits in two numbers: fights in flight (hundreds) and CPU workers (the
  cores). The arms of a mode-test unit are separate fights and can all be in flight.
- **Memory.** Host: a sleeping fight holds its `Fight` (16 KB + heap), its oracle and a root block: under 2 MB each, so 0.6 GB for 300.
  Device: slots x slot size (section 1.1), the roots (one block each), the tables.
- **Checkpoints.** Per fight, as settled. With hundreds of fights in flight a kill loses, on average, half a fight for each of them.
  A fight's wall time on the pool is its depth times the pool's time per tick: at 16,000 lanes and R = 30 a lane's tick is about
  5 ms (5.1), so an archer fight is 4 to 15 minutes and a knight or evoker fight 25 to 40. With the CPU workers taking the early
  looks (section 8) about half of that. That is at the edge of what a per-fight checkpoint should lose. If G8b measures a median
  fight over 30 minutes, the remedy that keeps the rule (nothing of the GPU is serialized) is an
  answer journal: the cells' answers of a fight in flight, appended as they are consumed, replayed in front of the pool on resume. It is
  NOT in any slice below.
- **Two free ways to need fewer fights, both G9.** (1) The first three looks of a race (streams 0 to 3, 4 to 7, 8 to 15) hold
  18 to 20% of the rollouts and 45% of the depth. Asking for streams 0 to 15 at once and replaying the three looks on
  the host from the answers changes no decision and no `rollouts` count (cells of an option retired at an earlier look are dropped
  unread), and cuts the depth by a third. Its waste is counted on the dumps with `oracle_replay.py` first. (2) CPU workers take the
  small requests whole (section 8): a 16-cell request is 16 rollouts of about 15 ms on a core, and thousands of ticks on a lane.

## 5. The speed model, and where the plan can be stopped

### 5.1 The model

- **Units.** One host thread advances one rollout by one tick in c = 9 to 13 us (measured below, profile build). The parent plan's "16 threads" is
  about 10 thread-equivalents on this machine (G0). Let R be the device's throughput in host threads: R = (slot-ticks a second on the
  device) x c. Then:
  - GPU alone over 16 threads = R / 10.
  - GPU plus the CPU workers of section 8 = (R + 10) / 10.
- **R is a harmonic mean over the mix.** R = 1 / sum(share_i / R_i), with share_i the part's share of a host rollout's time and R_i
  the device's gain on that part. One slow part with a real share caps everything.
- **A lane is slow, the pool is wide.** With L lanes live, one lane advances a tick in c x L / R. For L = 16,000 and R = 30 that is
  about 5 ms a tick: about 500 times slower than a host core. So the device never makes ONE rollout or ONE fight faster. It wins
  only when thousands of rollouts are in flight, which is section 4.2's finding seen from the other side.

### 5.2 The mix, measured after G1

`SIM_PROF=1` build of main `c75b3cfb`, the same three jobs as 4.2, one thread each, 30 minutes (`_tuning/gpu-plan/g6-plan/runs2/prof-*`).
Shares of the `Rollout` scope. Scopes nest, so a row is not a partition, and the profiler's own cost is in every row.

| | archer | knight | evoker |
|---|---|---|---|
| rollouts profiled, ticks a rollout, ms a rollout | 215,560, 596, 5.1 | 221,537, 845, 8.1 | 159,515, 832, 10.8 |
| one slot-tick on one thread (c) | 8.5 us | 9.5 us | 13.0 us |
| serves a tick | 0.24 | 0.24 | 0.23 |
| `StepWorld` | 76% | 74% | 67% |
| `MakeSnapshot` | 10.1% | 10.4% | 12.7% |
| `Generate` | 5.1% | 7.6% | 8.1% |
| `Decide` (the score and the pick) | 7.6% | 11.3% | 13.7% |
| in the step: `CastRay`, real calls after the host's memo | 13.1% (2,020 a rollout) | 17.0% (1,835) | 16.3% (2,408) |
| `WalkLine`, real calls | 2.7% (737) | 5.3% (807) | 5.2% (1,114) |
| `TriAt` | 1.3% | 3.2% | 3.9% |
| `FindPath`, real calls | 2.9% (72 a rollout, 2.0 us each) | 2.0% (64, 2.5 us) | 2.4% (78, 3.4 us) |
| `EnvMove` with `EnvTryStep` and `EnvPlan` (`EnvPlan` alone) | 7.9% (0.3%) | 9.8% (0.4%) | 10.5% (0.5%) |
| `SampleBursts` | 4.1% | 6.8% | 4.6% |

A second run of 9 minutes with three scratch scopes (`runs3/`: `MoveStep`, `Brain`, the rollout's `Serve`. Nested sampled scopes sum
to over 100% on a loaded machine, so these are normalised to `Serve` + `StepWorld`):

| | archer | knight |
|---|---|---|
| the serve (snapshot, `Generate`, `Decide`, `Fire`) | 25% | 27% |
| `MoveStep` (the movement holder and the pass, its rays, walks and paths included) | 38% | 32% |
| `Brain` (the foes' and followers' acts, sight included) | 14% | 18% |
| the rest of the step | 23% | 23% |

Reading it: **the movement step is the largest part of a rollout (a third or more), the decision is a quarter to a third, and no
single geometric query is over a sixth.** The machine was loaded (cores 8 to 15 are the second threads of cores 0 to 7, where other
work ran), so the per-call times are about twice an idle machine's. The shares are what is used below.

What is known about R_i today (G5a, `tools/gpu/accept/g5a.sh`, VERDICT d3cbeee4), against what is not:

| Part | R_i (device over one host thread) | Status |
|---|---|---|
| a ray (`CastRay`) | 60 on a ray the host computes. The host's exact memo answers 60 to 94% of the asks (`RayMemo.h:4`, `:42`: 61% on a J run, 91 to 94% on an archer oracle, 60 to 77% on a healer oracle) for almost nothing, and a lane has no memo, so the EFFECTIVE gain on the ray share is 60 x (1 - repeats) = 4 to 24. With a ray share of 13 to 17% that alone holds R under 30 to 150. A lane-local exact memo (a sight table a slot) is therefore the first G9 lever, and G8a counts the repeats a slot sees | measured (the repeats are G1's dry runs) |
| `NearestTri` / `TriAt`, `WalkLine` | 70, with the same memo remark | measured |
| a route (`FindPath`) | 4.5. One device route costs 4.6 to 8.6 us at full width, and the hardest one holds its lane for about 12 ms | measured. Section 6 takes it off the device |
| the decision (`Generate`, the score, the pick) | unknown | probe 1 |
| the movement pass | unknown | probe 1 (G5c's `movecheck`) |
| the snapshot fill, the world step, the holders | unknown | gate 2 only |

So the honest statement today: **nothing measured so far says what R is.** The parent plan's 2 to 6x for G8 was a guess from peak
throughput and stays a guess. Its 5 to 20x for G9 needs R between 50 and 200, which only the ray and point kernels have reached.

### 5.3 Probe 1: the earliest cheap measurement (before any world code moves)

- **What.** Two timings on REAL inputs, each also a first device equality check of code that has never run on the device:
  - `tools/gpu/decidecheck/` (new, about 600 tool lines): the sim records N = 20,000 decision boards from rollouts of the three jobs
    of 4.2 (the snapshot, the class gate, the tuning and the mind as flat arrays, the way `kcheck`'s `KCheckG4c2::All` and
    `dllequiv/ViewOf.h` already build a view). A kernel runs `GenK::TryGenerate`, the score of every candidate and the pick, one lane a
    board, at 1,024 to 65,536 lanes. Output: 0 differences against the host kernel build, and host ns / device ns a board = R_decide.
  - `movecheck` of G5c already replays the golden windows on the device. It also prints host ns and device ns a window at the same
    lane counts = R_pass. This is one line in G5c's brief (the coordinator adds it. G5c is not started).
- **The bound.** Even if every part not measured were free on the device, R <= R_bound = 1 / (s_decide / R_decide + s_pass / R_pass
  + s_fixed), where s_fixed is the route share at its section 6 cost. With the shares of 5.2 this is one line of arithmetic, printed
  by `tools/gpu/accept/p1.sh` as its VERDICT. The two parts it times are about half of a rollout (`Generate` + `Decide` 13 to 22%,
  the pass inside a movement step of 32 to 38%). Example: R_decide 40 and R_pass 10 give R_bound 26, whatever the rest does.
- **Thresholds, registered now.** R_bound under 15 (the GPU alone under 1.5x of 16 threads, and that as an upper bound): **STOP**.
  The device work ends, G6 ends at G6g (section 7 says why G6 is worth having without a device). R_bound from 15 to 30: marth decides,
  with the numbers. R_bound of 30 or more: go on.
- **When.** After G6n (it needs MFO-B1016 closed and `Decide` in the subset), beside G5c. Nothing of the world is needed.
- **What it cannot show:** that the plan IS worth it. The world step, the snapshot fill and the holders are 4,000 lines that no probe
  can time before they exist in the subset. A proxy kernel would measure the proxy.

### 5.4 Gate 2: the real rollout on the device (G8a, before the pool, the driver and the app)

After G6g and G7 the whole rollout exists as kernel text and runs on the CPU. G8a compiles it for gfx1101 and runs roots recorded
from the three jobs, nothing else: no pool, no concurrent fights, no checkpoints. It reports E3 (the device's answers and end states
against the CPU kernel build, 0 differences) and slot-ticks a second at 1,024 to 32,768 lanes = R, measured.

- R under 15: **STOP.** G8b, G8c, G9, G10's GPU rows and G11 are not built. The record says what the waves spent their time on (the
  per-phase counters of the lane), so a wavefront version can be judged on numbers.
- R from 15 to 30: marth decides (options in section 10).
- R of 30 or more: G8b.

What G6 leaves if the device stops at either gate: the batched CPU backend. A fight's rollouts then run on every core (today a job
plays its fights one thread a job: review R5 of the S5-F arms), the kernel world is the first form of the sim's world that a second
backend can run, and the R1 / R2 recorder hooks get one call site.

### 5.5 What the measured route cost and the lane slowness change in the parent plan

- The S5-F estimate of the parent's section 9 ("after G8: 15 to 44 days") stands as an ESTIMATE with no measurement behind it. This
  plan replaces its basis, not its numbers: both gates print R, and R / 10 is the row.
- "150,000 host deep copies a fight become a few hundred root uploads" is confirmed in shape: 25 to 70 racing decisions a fight, one root each.
- "32 to 256 fights in flight" was right for the wrong reason (it was sized to fill VRAM). The measured need is section 4.2's.
- Lockstep is dropped: a slot advances by its own count of ticks a launch, bounded by a WORK budget the lane counts itself (a tick 1,
  a route search by its expanded nodes), so one hard search cannot hold a launch for 12 ms while 16,000 lanes wait.

## 6. Routes

Measured (G5a): a route is 21 to 57 us on one host thread and 4.6 to 8.6 us on the device at full width. Rays, points and walks gain
60 to 70 times, a route 4.5. Sixteen host threads (about 10 thread-equivalents) search about 480,000 routes a second unloaded. The whole
device does 120,000 to 220,000. And the hardest route held its lane for about 12 ms.

Who asks for a route in a rollout, and how often (5.2's run): `FindPath` really runs 64 to 78 times a rollout at 2.0 to 3.4 us
each (2.0 to 2.9% of the rollout). `EnvPlan` whole, with its walk test, its cache lookup and its own exact searches, is 0.3 to 0.5%.
So at least nine in ten route searches of a rollout come from outside `EnvPlan`: the movement pass's path units and spot code
(`MovePass.cpp:268`). The world's own routes are almost always cache hits already. And a rollout's real routes are ten times shorter
than raycheck's query mix (2 to 3 us against 21), so the gain of 4.5 is a number for long routes. The gain on the pass's short ones
is not measured: `movecheck`'s timing in probe 1 covers them.

In the model of 5.1: a share of 2 to 3% at a gain of 4.5 costs 0.005 to 0.006 of 1 / R. Alone that caps R near 170. At R = 30 it is a
sixth of the whole budget. **Routes do not decide this plan. The movement step as a whole does.**

What that does to the design:

1. **The world's routes are read from a table.** `SimEnv::FindRoute` (`Env.h:164-190`) already rounds a walk to (from triangle, to
   triangle), keys it by (door stamp, walker, plan) and caches it for the job: "a pure function of its key". The device gets that
   cache as a read-only hash table (open addressing, about 400 bytes a row, 100,000 rows are 40 MB), uploaded with the job and
   appended between launches. A lookup is a point query (R about 70).
2. **A miss is computed where it is found, and paid once.** The lane runs `TryFindPath` (so the answer does not depend on the
   table's fill: the equality argument needs nothing else), writes (key, route) into the launch's miss buffer, and the host inserts
   it into its cache and the table. The same miss in a hundred slots of one root in one launch is paid a hundred times, once. The
   launch's work budget (5.5) bounds what a miss costs the others.
3. **Sharing per decision and across the rollouts of one root** is the table: the rollouts of a root start from one state, so their
   first route keys are the same keys, and the real fight's own walk has usually put them in the host's cache already. The cache
   lives for the job and is keyed by the place, so later fights in the same place start warm. Nothing per root is built.
4. **CPU-side precompute:** at a root's upload a CPU worker asks `FindRoute` for (each body's triangle, each of its foes' triangles
   and its leader's). Those are host cache hits or 21 us each, and they go up with the root. This is a hint: a wrong guess costs a
   miss (point 2), never a result.
5. **Exact routes from a point to a point** (`EnvPlan` after STUCK or on the engine-true road `EnvWorld.h:259`, and the pass's own
   path units `MovePass.cpp:268`) cannot be keyed by triangles. They are computed in the lane. The pass's are STATE (`pic.paths`), so
   each is searched once a window and pair, and its units are already resumable.
6. **A separate route queue is a G9 lever, not a G6 or G8 structure.** Its form, if gate 2's counters show route searches as a real
   share of lane time: at the end of a tick the lane lists the keys the next tick will ask (the same arithmetic `EnvPlan` does), the
   slot sits out until the host's workers have answered, and the tick then finds them in the table. Exact for the same reason as
   point 4. It trades slot occupancy for work the CPU does 2 to 4 times cheaper.
7. **Never:** a route answered from a neighbour's key, a search budget that returns "no route" where the full search finds one, or a
   table row that differs from the search. `rollcheck` and `gpucheck` run with the table empty, full and half full, and must agree.

## 7. G6 in slices

**Superseded from G6s on by `gpu-native-plan.md` 5 and 6.** G6n and P1 stand (P1 without its STOP, timing the score as an item and the
decision as a lane). G6g's request design is slice O1 there, on the legacy rollout text. G6s and G6a1 to G6f are not built as lanes: they
wait for the world probe W0 and return as array kernels or not at all. The rows below are kept as the record and for their file lists.

Each slice is ONE Opus pass, sized against the G5 passes (80 KB and about 1,000 statements of moved text a pass, section 1). Common to
all: own worktree and branch `feat/gpu-g6<x>`, a disk log under `_agentlogs/mfo/`, no merge / tag / force-push, every symbol verified
in the tree, `tools/gpu/accept/g6<x>.sh` with one VERDICT line, and in it: E1 on the 23 jobs x {1, 8} threads against the base (0
value differences, 0 missing, 0 order-only), harness 0 failed, `klint` 0 findings, `kcheck` on g++ / hipcc gfx1101 (and MSVC where
native is touched). Native touched: local MSVC DLL green on the final SHA and a green CI run on that SHA. Common STOP-and-report: an
E1 difference that is not a typo, a construct hipcc refuses, a file over 2,500 lines, anything outside the listed files.

| Slice | Scope | Text it moves (measured) | Files | Its own acceptance | STOP if | Waits for |
|---|---|---|---|---|---|---|
| **G6n** native: `Decide` and the learner (TIER A: the DLL's decision path) | `Decide`'s body, `SharpPick`, `TopRanked`, `OnFired`, `OnPostureFired`, `EndDecision` as templates over the candidate list and the mind (`kernel/KDecide.h`), `NextAskList`, the `ReachBook` learner over a `Map` policy. MFO-B1016 (`std::min` to `K::Min`, 36 lines in `KGenerate.h` 5, `KPick.h` 2, `KReposition.h` 2, `KScore.h` 10, `KSpellWorth.h` 15, `KWorth.h` 2, and the `klint` rule that refuses `std::min` under `native/iaus/kernel/`. `std::max` agrees on every compiler and stays). The split proposal for `KGenerate.h` (1,504 lines) is written, not done | 543 lines, 35.6 KB, 265+ stmts | `native/iaus/Decide.cpp`, `Decide.h`, `ReachBook.h`, `Generate.h`, `kernel/KDecide.h` (new), the six headers, `tools/gpu/dllequiv/`, `kcheck.sh` | dllequiv fuzz on the DLL's compiler, base against branch, bit for bit, with `Decide` and the learner in the fuzz. Plant self-test. A NaN and a tie board for B1016 | the learner iterates its map anywhere. A `std::min` whose two arguments can differ in sign of zero and reach a result | nothing. Beside G5b / G5c (no shared file. Check `git diff --name-only` against the G5 branch first) |
| **P1** probe 1 | 5.3 | 600 tool lines, new | `tools/gpu/decidecheck/`, `tools/iaus_sim/` one recorder flag, `accept/p1.sh` | 0 differences device against host on 20,000 boards. R_decide, R_pass, R_bound printed | a difference (it is a finding about G4 / G6n, reported before anything else) | G6n, G5c's `movecheck` timing |
| **G6s** the switches | every mutable global the rollout files read becomes a member of ONE `Switches` table (tools/iaus_sim/Switches.h, new) reached through the fight (`sw->`), or a parameter of the free functions. The host's flag parser writes the one instance. A global that a fight WRITES is listed, not moved | 395 reads of about 70 names | `World.h`, `Policy.h`, `Oracle.h`, `Move.h`, `MoveWorld.h`, `EnvWorld.h`, `StrictWorld.h`, `Detect.h`, `Env.h`, `Data.h`, `Setup.h`, `sim.cpp` and whoever sets them | E1. A grep in the script: no `g_` read left in the rollout files outside the allow-list | a switch that changes during a job (a mode-test arm that flips one between fights is fine: the table is per fight. Inside a fight is a STOP) | G5c merged (it edits `MoveWorld.h`). It can start during G5b if G5b's file list has no sim file |
| **G6a1** the frame and the types | 2.1: `k/Policy.h`, the wrapper that includes the world twice, the fight-read types of `Data.h` (`ActorSpec` 520 B, `SimSpell` 528 B, the build, the rules) and `World.h:127-520` (the types, `Tally`, `Ctl`, the fight's state) and `Nav`, `MoveClaim`, `MoveState` in both namespaces. Strings to `Name`, vectors to `List`, the two maps to `Map`, the trace to `SIM_TRACE`. No method body moves | 394 lines, 47 KB, 463 stmts, plus `Data.h`'s types | `tools/iaus_sim/k/` (new), `Data.h`, `World.h`, `Env.h`, `Move.h`, `kcheck.sh` | `SimK`'s types compile under hipcc and are trivially copyable (`static_assert`). E1 | hipcc or `klint` cannot take the double inclusion (fallback: class templates, a re-plan) | G6s |
| **G6a2** the slot | 2.2 and 2.3: the visit, `WorldCaps CapsFor(job)`, `Carve`, `Recarve`, `ToSlot`, `FromSlot`, the job's tables (specs, spells, rules, settings, switches), the size pins, `--slot-check` (round trip at every root and every 64th step) | new, ESTIMATE 900 lines | `tools/iaus_sim/k/Slot.h`, `k/Tables.h` (new), `sim.cpp` one flag, `accept/g6a.sh` | round trip 0 differences on the E1 jobs. The slot size of every job printed. A planted missing member, a planted wrong capacity and a planted stale pointer are each caught | a slot over 2.5 MB on an E1 job. A member that cannot be visited | G6a1, G5c (the picture's twin) |
| **G6b1** the world: what happens to a body | `World.h:521-1105`: `Dist`, `Sees`, `DetectPass`, the bursts, `Hurt`, `Physical`, `SpellHit`, the hazards. `Detect.h` | 671 lines, 68.3 KB, 755 stmts | `World.h`, `Detect.h`, `k/` | E1. `kcheck` builds the functions for gfx1101. `klint` rule `unsequenced-draw` added with its plant | a direct `R` / `V` draw that a split rollout reaches | G6a2 |
| **G6b2** the world: movement, resolution, casts | `World.h:1106-1673`: `Move`, `Mix64`, `Resolve`, `ReleaseCast`, `Land`, `StartCast`, the summon's spec rows | 568 lines, 63.6 KB, 764 stmts | `World.h`, `k/` | as G6b1 | a reference held across `Add` | G6b1 |
| **G6b3** the world: the brains and the step | `World.h:1674-2063`: `Brain`, `Feet`, `Regen`, `StepWorld`, `TeamWon` | 390 lines, 45 KB, 510 stmts | `World.h`, `k/` | as G6b1 | | G6b2. Beside G6c or G6d if the calls allow (the coder says) |
| **G6c** the environment and the strict road | `EnvWorld.h`, `StrictWorld.h`, `Nav`, the route table's reader and miss buffer (section 6), `K::Hypot3` (trap 3) | 632 lines, 66.4 KB, 731 stmts | `EnvWorld.h`, `StrictWorld.h`, `Env.h`, `k/Routes.h` (new) | E1. The route table empty / full / half full gives the same rollouts (through `--slot-check`'s fights) | a route whose answer depends on the cache's state. A mesh edit reaching `SimK` | G6b2 |
| **G6d** the movement holder | `MoveWorld.h`, `Move.h`'s state and claims over G5c's `KernelOps` and picture twin. `forceRule` (a function pointer, `Move.h:200`) becomes an enum and a `switch` over the rules `ModeSet.h` and `SpotTest.h:255` set. MFO-B1020's rule | 543 lines, 55.7 KB, 662 stmts | `MoveWorld.h`, `Move.h`, `ModeSet.h`, `SpotTest.h`, `k/` | E1. G5c's shadow pass still 0 differences | a pass entry called outside a `Try*` | G6c, G5c |
| **G6e** the decision in the slot | `Policy.h` whole: `SnapStore` (the snapshot's kernel owner, trap 5), `FillEstimate`, `MakeSnapshot` with its state writes (trap 4), the cooldowns and runs, `FireRaw` / `Fire`, `IausPolicy::ServeWith`, `Account`, over `KDecide.h` and `GenK::TryGenerate` | 654 lines, 68.6 KB, 818 stmts | `Policy.h`, `k/Snap.h` (new) | E1. A check that the kernel snapshot equals the host one field by field at every serve of the E1 jobs (dllequiv's comparer) | the pass would exceed one context: cut at `Policy.h:379` (`FireRaw`) and report | G6n, G6d |
| **G6f** the rollout | `Admit` (= `Stream`), the option as data (trap 1), `RunFor`, `Apply`, `Utility`, `SimK::Rollout(block) -> Answer`. `rollcheck`: with `--roll-check N` every Nth rollout of an oracle job also runs in `SimK` on the host, and utility, status, step count and the end state (by `FromSlot`) must be equal | 130 lines, 14.3 KB, 172 stmts, plus the check | `Oracle.h`, `k/Rollout.h`, `tools/gpu/rollcheck/` (new) | `rollcheck` 0 differences over at least 200,000 rollouts across the three classes, both race kinds, the mode leads and the dumps. Self-test: a planted defect in each of the eight passes' areas is caught | a rollout that faults for capacity on an E1 job (the capacity rule is wrong, not the job) | G6e, G6b3 |
| **G6g** batched requests | 4.1: `RollPool` and its CPU backend (the sim's worker threads run `SimK::Rollout`), the seven sites through requests, `--roll-backend legacy / kernel`, consumption in the legacy order | new, ESTIMATE 700 lines | `Oracle.h`, `k/Pool.h` (new), `sim.cpp`, `accept/g6g.sh` | E1 with `--roll-backend kernel`: every oracle job's output byte for byte, the `rollouts` counts included, at 1 and 8 workers. TIMING: kernel rollouts a second against legacy on one thread | the kernel rollout under 0.7x the legacy one on the host (the two-namespace text made the host slower: report before G8) | G6f |

**G6n as built (2026-12-21, `feat/gpu-g6n`), against the row above:**

- The decision is done: `kernel/KDecide.h`, 609 lines, comments, contracts and carvers included (279 base code lines, 193 of them the same after a list of 21 spellings). `Decide.cpp` went from
  393 lines to 71. There is no `Decide.h`: the declarations are in `Core.h`, whose plain types (`Key`, `Mind`, `TickIn`, `Verdict`, `Step`) are in `KTypes.h` now.
- The learner is done too: `kernel/KReachBook.h`, 198 lines (the estimator's 43 code lines unchanged but for 4 spellings). `Book::ComboEdge` iterates `w->seq`, this row's STOP: WAIVED for that one loop by
  the coordinator (2026-12-21), because it is a max over finite values above 0. The condition is in the acceptance: ComboEdge equal under shuffled insertion orders, and two plants that make the loop
  order-dependent, caught by that check (MFO-B1022, closed). The kernel's book is two flat maps, so G6b's slot copies it with a memcpy and two pointers.
- MFO-B1016 was closed by G5b, not here. `TopSpellPairs` (12 lines, not in the row) stays host text until G6e (MFO-B1024).
- Bounds: `CapsFor(candidates, tuning)`: ranked min(candidates, maxCandidates), order min(ranked, max(1, maxTries)), work lists one a candidate or one a ranked row.
- Measured (callgrind, base dbe53704 against the branch; v4 / mode test / strict movement): the whole job -0.2% each, `Decide` -0.6 / -1.0 / -1.1%, the learner's `Observe` +0.4% each (0.1 to 0.6% of a job). 590,000 sim decisions, 1,115 with more than 16 ranked rows, 0 with equal score and key among them.
  The host's `std::sort` and the kernel's stable sort may also differ where the cluster sort ties two rows of one key whose scores are less than `tieEps` apart (review F1): P1 and `rollcheck` leave such
  boards open as `DecideProbe.inc` `OpenBoard` does, or MFO-B1031 (a total order, changes DLL output past 32 rows) lands first.
- The `KGenerate.h` split proposal is MFO-B1030.
- Bounds of the learner: `ReachBook::CapsFor(weapons)`: one row a (follower, weapon) pair, 15 sequences each.
- The verdict's numbers: `_tuning/gpu-plan/g6n/<sha>/VERDICT`.

Twelve passes and the probe. In moved text: 4,000 lines, 437 KB, about 4,800 statements, plus about 2,900 new lines (slot, tables,
pool, checks). The parent's rows said 2,500 lines in two passes.

**What runs beside what** (never more than the coordinator's two agents):

- Now, beside G5b: **G6n**. After it, beside G5c: **P1**, and **G7a** (section 8), which needs no slice.
- G6s after G5c merges, then G6a1, G6a2, G6b1 in a row (each builds on the last). From G6b2 on, two lanes: {G6b2, G6b3} and
  {G6c, G6d} overlap only in `k/`'s carve list, so the second lane may start when G6b2's types are in.
- **G10a** (the driver's `--roll-backend`, the batch job, provenance, the app's control) can start on G6g's CPU backend, as the
  parent plan already said of G6b.
- **G8a's harness** (launch, upload, compare, time) can be written beside G6e / G6f against `decidecheck`'s kernel, so gate 2 is a
  day after G7b, not a slice after.

## 8. G7 to G11, checked against this

### G7: only the math switches

**Order changed by `gpu-native-plan.md` 5:** G7a now, G7b before the first device answer is used. Content unchanged.

| The parent's G7 | Finding | Now |
|---|---|---|
| Philox | not needed: a split rollout draws from per (body, site) splitmix streams, integers on every side (3.3) | dropped. `K::Philox` stays in `KCore.h`, unused |
| integer ticks | `now += dt` in double is the same text on both sides, one add a tick. Changing it moves every time comparison of the world for nothing | dropped |
| float hot loops | the world already computes in float. Double is `now`, the timers and the tallies. fp64 is 1/24 of fp32 on this device, but whether the timers are hot is gate 2's counter | a G9 lever with its own E2, if measured |
| capacities from G0's maxima | settled since: from the job's input, loud | done in G5a / G6a2 |
| (not in the row) the math itself | the legacy sim builds `K::` with `MFO_K_STD` (glibc). The device cannot. 21 inexact calls in the world, `K::Pow` in the scorer, `K::Hypot` everywhere | **this is G7** |

- **G7a, the study, can start now** (no world code needed): build main's sim twice, `MFO_K_STD` on and off, run the E2 protocol of the
  parent's section 6 on the legacy sim (the scorer, the estimates and the queries already call `K::`). It builds `accept/g7.sh` and
  shows early whether the switch moves any margin. `K::Hypot` equals glibc's `hypotf` on this host (G2) and `K::Pow`, `Sin`, `Cos`,
  `Atan2` are within 1 to 2 ulp, so the expected result is rows that move in the last digit and none over a margin. If that is
  wrong, it is known four weeks earlier.
- **G7b, the switch** (after G6g, small): the world's 21 sites and `Hypot3` are `K::` since G6b / G6c. G7b turns `MFO_K_STD` off for the
  sim's kernel backend, reruns the study on `--roll-backend kernel`, and marth signs off any systematic row. From here the reference
  for E3 is the CPU kernel build with portable math. The legacy build stays as it is, for the record of old rounds.
- The DLL is not changed by G7: which math the game's build uses is the parent plan's question and is not reopened.

### G8: three passes, the first one is gate 2

**Superseded by `gpu-native-plan.md` 5.** Gate 2 is dropped (the megakernel form is measured). The pool is the batch worker and feeder
(N4): fights in flight are host state. `gpucheck` stays at item size.

| Slice | Scope | Acceptance | Waits for |
|---|---|---|---|
| **G8a** the device rollout, **gate 2** | `SimK::Rollout` built for gfx1101. A harness: upload the job's tables and recorded roots, admit N cells, launch with a work budget, read the answers. The lane's per-phase counters (ticks, serves, windows, rays, route misses, searches) | E3: answers and end states equal the CPU kernel build on at least 200,000 rollouts, 0 differences, the route table empty and full. Launch time p50 / p99 with the desktop running (under 20 ms at the chosen budget). R at 1,024 to 32,768 lanes. **VERDICT carries R and the 5.4 threshold** | G7b |
| **G8b** the pool | slot allocation with a root's cells contiguous, the answer table, retirement, concurrent fights as host threads blocked in `Run`, the batch job (many units in one process, section 4.2), per-fight checkpoints with fights in flight, the route table's device side and miss path, the root's route hints. **CPU workers** (below) | E1-shaped: a batch job's per-fight lines equal the CPU kernel backend's, byte for byte, at three pool sizes and with the CPU workers on and off. Kill at a random time and resume: the same lines. Pool occupancy and fights in flight printed | G8a passed |
| **G8c** `gpucheck` | the standing check and its self-test (every planted defect class caught), the 1% live cross-check, `accept/g8.sh`, the measured speed-up on the S5-F archer + knight units against 16 threads of the CPU kernel backend and against legacy | as the parent's G8 row | G8b |

**CPU threads draw whole rollouts from the same pool (G8b).** The pool's queue holds cells. A device launch takes them by the
thousand. A host worker takes them too and runs `SimK::Rollout` on a host block: the same text, and after G7b the same bits (E3), so
an answer does not say who made it and the oracle cannot tell. Rules:

- The workers take **whole small requests first**: a request of up to `cpuCells` cells (start at 64, a tunable in the pool's one
  table) goes to the CPU if a worker is free. A core runs one rollout about 500 times faster than a lane, so a 48-cell first look is
  done in about 40 ms on the workers and in seconds on the device. The first three looks of a race are 18 to 20% of the rollouts and
  45% of a fight's depth (4.2), and a fifth of the work is about what ten thread-equivalents are worth beside an R of 30 to 50. So
  the CPU's share of the work removes almost half of the latency, and with it a third of the fights that must be in flight.
- Then **the tail of a large request**: when a request's last cells are still running on the device and a worker is idle, the
  worker runs the same cell from its root and the first answer wins (they are equal). Counted, so the waste is visible.
- Every answer a worker produces for a cell the device also ran is a free cross-check: the pool compares them. That is the 1% live
  check at no extra cost, and a mismatch stops the job loudly.
- The fights' own threads sleep in `Run` and cost nothing. The oracle's host logic is under 1% of a fight.

### G9: the levers, in the order gate 2's counters rank them

**Mostly absorbed by `gpu-native-plan.md` 2 and 3** (decision kernels, rays between ticks, sorting by kind are the main line). The wide
oracle and the tuner's population search are new slices there (O2, T2), each after marth's ruling.

Each is one change, E3 unchanged, its speed-up measured alone: (0) a lane-local exact ray memo (5.2: likely first), (1) asking
for streams 0 to 15 in one request (4.2. Its waste is counted on dumps first), (2) the decision as its own kernels at the pump (snapshot, `Generate`, the flat score: the parent's P3),
(3) the pass's ray asks and path units answered by queue kernels between ticks (P4 / P5), (4) the route ask-ahead (section 6.6),
(5) the hot fields as arrays (the parent's SoA), (6) waves sorted by what the slot will do next tick, (7) float timers with their
own E2. The parent's "phase binning by root clock" is G8b's contiguous admission and is not a lever any more.

### G10 and G11

- **G10a** (can start after G6g): `--roll-backend`, the batch job in `run_round.py` / the tune driver (a GPU job is a batch of units,
  one process), provenance, `priority.py`'s row. **G10b** (after G8b): the app's Backend control, the GPU column, the cross-check
  counter, fights in flight and pool occupancy, **the CPU workers' share**, kill-and-resume. Pause holds the process with the pool
  idle (the fights sleep). A resume after a kill restarts the fights that were in flight.
- **G11** unchanged, except that its unit is the batch and its comparison run uses the CPU kernel backend (bit for bit), not legacy.

## 9. Backlog entries and where they close

| Entry | Closes in |
|---|---|
| MFO-B1020 (`TryCastRay` / `TryFindPath` clear the overflow flags) | a RULE in G5b, G5c, G6c, G6d and G6e's briefs (`KernelOps` only through `Try*`, `false` carried outward to the slot's fault). CLOSED by G6f's `klint` rule `try-entry` with its plant, when the last caller is in |
| MFO-B1016 (`std::min` on the device) | G6n, before P1 compares anything on the device |
| MFO-B993 (`Decide`'s hold step) | already CLOSED (`feat/gog-1179`, 2.11.10). G6n moves the guard with the text and keeps its harness row |
| MFO-B1002 (two copies of the snapshot defaults) | G5b (its first item). G6e must find it closed: a STOP if not |
| MFO-B1011, B1012 | closed by G5a. G6e is the first caller and uses the `[[nodiscard]]` entry |
| MFO-B976 (G0's maxima are a floor: hazards, `lit`, late spawns never exercised) | G6a2: every capacity is a rule over the job's input or a named budget that refuses loudly. G6f's `rollcheck` prints the fill of every list |
| MFO-B1017, B1018, B1019, B1021 (G5a review leftovers) | with the file they name, in the first G6 pass that opens it (G6c for the query side). The brief quotes them |
| the `KGenerate.h` split (1,504 lines) | proposed in G6n's report, done as its own round with `splitcheck` |
| `World.h` (2,063 lines) | not split inside G6 (scope rule 1). The two-namespace wrapper makes a later split by concern cheap. Proposed after G6g |
| the Necromancer / corpse rows and other class backlog | not GPU work |

## 10. Decisions that are marth's

1. **The gates' thresholds** (5.3, 5.4). Recommended: STOP under R 15, marth decides from 15 to 30, go at 30 or more. Alternative:
   no STOP, build to G8c whatever R is ("all GPU parts completed" read literally). The gates cost nothing extra either way: they
   are measurements the slices make anyway.
2. **Where G6 starts.** (A, recommended) G6n now beside G5b, P1 beside G5c, the world passes after P1's verdict. Cost of waiting:
   none, P1 lands before G5c merges. (B) Start the world passes without P1. Saves nothing unless G5c slips.
3. **Fights in flight and the kill.** (A, recommended) per-fight checkpoints as settled. A kill loses the fights in flight
   (on average half a fight's wall time of the whole pool's work: 5 to 20 minutes at 5.1's figures). (B) An answer journal (a fight in flight writes the answers it consumed, a resume replays them in front of the
   pool. No GPU state is saved). One more pass in G10. Take B only if G8b measures a median fight over 30 minutes.
4. **GPU jobs are batches.** One process owns the device, so a round's GPU work is one job of many units, not many jobs. This
   changes how `run_round.py` hands out work (G10a). No alternative that fills the pool was found. For the record.
5. **G7 loses Philox and integer ticks** (section 8). This narrows a settled row ("E2 for the numeric switch" stands, the switch is
   only the math). Recommended: accept. Alternative: keep integer ticks for a cleaner clock, at the price of an E2 study over every
   timer of the world.

**Rulings by marth, 2026-12-21 (they replace the recommendations above where they differ):**
- Gates: "Yes keep going. The CPU option is untenable". No STOP gate. Probe 1 and gate 2 still measure, and their numbers steer the work.
  The world passes do not wait for probe 1.
- Placement: "Theres no reason we can't run things in the appropriatte places by what teh benchmarks say". Each part of a rollout
  (decision, movement pass, rays, routes, world) runs on the CPU or the GPU by its measured cost at pool width, not by plan. So probe 1 and G8a
  print host and device ns for every part at 1,024 to 65,536 lanes, and the round-trip time of one hand-off (upload, launch, read back,
  with resizable BAR on). A part leaves the device only if the hand-off is paid for. Bound to check first: a part that is 35% of a
  rollout and stays on the 16 host threads caps the whole at about 1 / 0.35 = 2.9x, however fast the rest is. So for a big part the first
  answer is to restructure it for the device, and the host is the fallback.

## 11. Not verified

- hipcc 5.7 taking one translation unit of this size (437 KB of world plus the native kernel headers) and its compile time. G6a1's
  and G6b1's `kcheck` units show it early.
- The double inclusion under `klint` and MSVC (MSVC never compiles the sim, so only `klint` matters).
- That no `unordered_map` of the learner is iterated (G6n checks, trap 8).
- The five direct `R` / `V` sites of `World.h` being unreachable in a split rollout (G6b1 lists them).
- The slot sizes of 1.1 (ESTIMATE until G6a2 prints them).
- Stack depth of the rollout's call chain on the device (no recursion, but large locals: the coder moves any local over 1 KB into
  the lane's scratch).
- The pool-fill numbers are from three units without the calibration table, 2 fights an arm. The S5-F units with their residues can
  differ. G6g's timing run repeats `fill.py`'s counts on the real batch.
