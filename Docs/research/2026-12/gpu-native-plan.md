# GPU sim: the data-parallel form (items, not one fight a lane), the wide oracle, and the tuner on the device (plan)

> **Superseded where they differ by marth's rulings of 2026-12-21, at the top of `gpu-architect-assessment.md`.**

Fable plan, 2026-12-21, on main `765ee28c`, with `feat/gpu-g5c` at `a62ebde3` and `feat/gpu-g6n` at `c41b83d0` read. No production code here.
A fresh Opus codes each slice, another Opus reviews. Parents: `gpu-sim-plan.md`, `gpu-g6-plan.md` (its rows G6 to G9 are corrected by this
document), `gpu-g5-plan.md`. Work log: `_agentlogs/mfo/plan-gpu-native.md`. Scratch code and its outputs (never committed):
`_tuning/gpu-plan/native-plan/nb/`. A number marked ESTIMATE is not measured. Every other number names its run.

marth 2026-12-21: "Reconfiguring for GPU is the top goal". "id suggets looking at how its being tested and paralellizing it for gpu".
"Theres no reason we can't run things in the appropriatte places by what teh benchmarks say". "Yes keep going. The CPU option is untenable".
"or for example the oracle fight can run up to 1000 options at once. if the whole fight takes an hour but we tested every eventuality thats
much faster". "And youd be able to test hundreds of weightings at once too". 2026-12-15: "its possible our whole structure is wrong ... the
progression of time within our sims is sequential, but everything occuring can be parralellizes".

## 0. The short version

- **One fight a lane is measured dead.** The whole movement pass on the device, one lane a window, launches sorted by stage, 4,096 lanes:
  the card does the work of 1.4 to 1.5 host threads when the lanes of a wave are windows of the same fights, 2.5 to 2.7 when a wave is 64
  copies of ONE window (the ceiling of that form), 0.9 at one lane a wave. Sixteen host threads are worth about 10. So that form makes the
  card 4 to 7 times SLOWER than the CPU on a third of the rollout (section 1.2).
- **One item a lane works.** The same code cut into pure items, one item a lane, sorted by kind, bit for bit the host's answers:
  a spot score 60 to 90 host threads, a ray check 14 to 26, a flood 8 to 13 (section 1.3). Mixed kinds in a wave cost 2.8 times.
- **The card's ceiling for this kind of code is 60 to 90 host threads**, 6 to 9 times the 16 threads, and only pure arithmetic reaches it.
  No structure makes a rollout 100 times faster on this card. The plan is sized to that.
- **Where each part runs (by these numbers):** the short per-fight bookkeeping (sorts, merges, the assignment loop) is 0.1 to 5 host
  threads on the device, so it stays on the host. The items go to the device. The rollout state stays on the host for now. A part
  moves when its measured item gain pays for the hand-off (0.1 to 0.4 ms a batch, whatever its size up to 16,000 items).
- **Speed, honestly (section 4):** host-owned state with the pass's items, the scoring and the ask-ahead rays on the device:
  **1.2 / 1.6 / 2.1 times** the 16 threads (low / mid / high). The world itself as array kernels with the state on the device:
  **2.5 / 4 / 5.5 times**, three to four times the work, and its gain is NOT measured (the probe is slice W0).
- **The tuner is the first consumer** (section 9). Whole IAUS fights with a weight table a group: no nested rollouts, no oracle logic,
  thousands of independent fights at once from the first day, and it needs the same batch worker and the same items as the oracle.
  The oracle is second, on the same parts.
- **The wide oracle (section 8)** spends the width on OPTIONS, not on more streams for losers: one first look of about 1,000 cells
  (60 to 120 options, 8 to 16 streams), then the finalists on FRESH streams. Serial depth of a fight falls 3 to 5 times, the fights
  in flight needed to fill the pool fall from 25 to 35 to 3 to 6, and the label stays honest because it is read from fresh streams.
  It changes what the oracle's numbers mean, so it is marth's decision (section 11).
- **Bit identity costs no speed** that could be measured: contraction on (FMA) gave the same times and wrong floods. Statistical
  equivalence is not recommended (section 7).
- **The math switch (G7) moves to the front.** A device answer can only equal the host's if both build `K::` the portable way.

## 1. What a rollout tick is made of, measured

### 1.1 The clock and the counts

`TM::dt` is 1/30 s (`World.h:53`). The pump serves one follower about every fourth tick (0.24 serves a tick). A movement window is
0.5 s, 15 ticks (`MoveDecisionSec`, `Core.h:233`), and `MoveOpen` runs all of phase 1 in the tick that opens it (`MoveWorld.h:110`).

One knight rollout (`gpu-g6-plan.md` 5.2, `_tuning/gpu-plan/g6-plan/runs2/prof-knight.err`): 845 ticks, 56 windows, 199 serves,
1,835 real rays after the host's memo, 807 walks, 479 point lookups, 64 route searches, 674 `EnvMove`, 212 `SampleBursts`, 8.1 ms.

The movement pass, per window (`nb count`, the kernel text on one host thread, the 2,000 windows G5c recorded from a strict knight
run. These are SMALL fights: party 2.2, one foe, 312 triangles on the average, 768 at most. An S5-F place has up to 1,506
triangles and more movers, so the counts below scale up with party x actions x kinds. Slice N1 repeats the count on S5-F windows):

| Stage | Units a window | Host ns a window | Share | What is in it |
|---|---|---|---|---|
| Open (Freeze, with the replay's unpack and digest) | 1 | 12,300 | 24% | sorts, erases, `Locate` (P + F points), `OwnExits` (an octant flood a threatened member) |
| Flood | 3.2 | 8,600 | 17% | 0.7 gather floods (9,400 ns each, 150 rows), a route per top foe |
| Generate | 5.6 | 12,000 | 24% | 4.6 units. Points of 105 triangles, the filter and the partial sort: 7,400 ns. 13.4 ray checks at 340 ns: 4,600 ns |
| Merge, Select, Queue | 3 | 320 | 0.6% | sorts and merges of 2 to 7 rows |
| Place | 2.7 | 8,500 | 17% | 1.7 `SpotExits`, each an octant flood of up to 96 triangles: 4,900 ns |
| Offer | 2.9 | 1,000 | 2% | 3.5 offers |
| Paths | 2.7 | 1,600 | 3% | 1.05 route searches (2,300 ns), 1.8 exposure rays |
| Asks | 1 | 1,400 | 3% | 3.5 triples scored, sorts, 1.3 asks |
| Close (answers, phase 3, adopt, orders, with the digest) | 1 | 4,800 | 9% | 3.5 triples, the assignment loop |
| **a window** | 23 | **50,500** | | Exit checks: none in this recording |

The legacy host pass has caches the kernel text does not (`exitMemo`, `exitFlood`, `still`, the ray memo), so its window is
cheaper than this table: 30 to 40 us by the profile. Gains below are against the kernel text on the host unless a line says otherwise.

### 1.2 One fight a lane (the form of G6 and G8a), measured on the pass

`nb P`: whole windows, one lane a window, a launch = the lanes of one stage, 4,096 lanes (2.7 GB of lane memory, 0.67 MB a lane),
every window's digests equal to the host's (0 differences), longest launch 11 ms.

| Lanes of a wave | Width | Device ns a window | Host threads the card is worth |
|---|---|---|---|
| 64 copies of one window (the form's ceiling) | 32 / 64 | 23,900 / 27,200 | 2.7 / 2.5 |
| consecutive windows of the same fights (what sibling rollouts look like) | 32 / 64 | 57,500 / 62,400 | 1.45 / 1.36 |
| the same, one lane a wave | 1 | 119,900 | 0.9 |
| unrelated windows, 1,024 lanes | 32 | 297,000 | 0.3 |

The host was loaded (load 18), so its 64 to 105 us a window is up to twice the idle figure and these gains are, if anything, high.
G5c's own `movecheck` found the same from the other side: 118 us a window against 75 us at 1,024 lanes and one lane a wave.

Why: one lane runs branchy, pointer-following scalar code about 50 to 100 times slower than a host core, and a wave of 32 only
wins that back when all 32 lanes take the same path over the same amount of data. The card runs about 100 to 200 waves at once
(times rise 2.6 to 2.7 times from 64 to 256 waves), and it holds 17,000 such lanes at most.

**Consequence.** The megakernel world of `gpu-g6-plan.md` (4,000 lines of the same kind of code, one lane a slot) has no measurement
in its favour and one against. It would need a gain of 30 to matter and the only large per-fight text on the device reaches 1.5.
The decision megakernel is the one cheap check left (probe P1, section 6).

### 1.3 One item a lane, sorted by kind, measured

`nb G` and `nb D`: 192 windows brought to the stage on both sides (state digests equal), then every item of that stage as its own
lane. Answers compared item by item: **0 differences in every row.** The flood item also equals the pass's own flood of that
member (0 of 133 differ). Device ns an item is the slope between 2,048 and 8,192 (or 16,384) items a launch.

| Item | Host ns | Device ns an item, width 32 / 64 | Gain over one host thread | Launch of 8,192 items |
|---|---|---|---|---|
| score of one (member, action, spot) triple (`MakeTriple`) | 130 | 2.1 / 1.5 | **60 to 90** | 0.03 to 0.04 ms |
| a generation check, Sight or Cover (rays), kinds sorted | 340 in the pass, 660 as a lone item | 24 / 13 | **14 to 26** (27 to 50 against the lone item) | 0.17 to 0.24 ms |
| the same, Sight and Cover shuffled in a wave | | 80 | 4 | 0.65 ms |
| a gather flood (Dijkstra, up to 2,048 triangles, 150 rows on the average) | 9,400 to 14,100 | 1,175 / 850 | **8 to 13** | 8.5 to 11.5 ms |
| (G5a) a ray, a point, a walk on the larger query mix | | | 60 to 70 | |
| (G5a) a route | 21,000 | 4,600 to 8,600 | 4.5 | |

Other facts the plan uses:

- **Hand-off.** A launch has a floor of 0.02 to 0.09 ms. Sending 2,000 to 16,000 items takes 0.02 to 0.3 ms, reading the answers
  0.02 to 0.04 ms. So a batch round trip is 0.1 to 0.4 ms at any size measured. A batch of under about 500 cheap items is slower
  than the host doing them.
- **Speculation.** The serial text tests 2.3 candidates a Generate unit (it stops at three kept). "Test the first 64" is 16.1 a
  unit: seven times the items. Checks are therefore asked in rounds (8, then 24, then 32 more), sizes in one table.
- **Launch length.** A launch of 8,192 floods is 8.5 to 11.5 ms. One launch of 2,048 floods at one lane a wave took 24.7 ms, over
  the 20 ms rule, once, in the scratch run. Flood launches are capped at 8,192 items and width 32 or more.
- **Not measured:** the points-filter-sort item (the largest piece left, 7,400 ns a window), the octant flood as an item (it is a
  shorter flood, so 8 to 13 is the expectation), the decision's score a candidate (the same kind of code as the triple), exit
  checks (none recorded), everything of the world step.

### 1.4 Every part of a tick: items, counts, dependence, divergence

Counts a rollout are the knight's. "Fold" means short per-fight bookkeeping whose order is the result.

| Part | Independent items | A tick / a window / a rollout | Depends on | Divergence | Where (section 3) |
|---|---|---|---|---|---|
| world step: timers, effects, regen, bursts | (fight, body) | 12 bodies a tick | own body | low (masks) | host now, array kernel later (W) |
| world step: brains, swings, casts, hits, deaths | (fight, body), then events | 12 a tick | targets, random draws | HIGH | host now, W later |
| world step: feet (`EnvMove`, `EnvTryStep`) | (fight, mover) | 0.8 a tick, each 1 to 2 walks and a point | the mesh, a route | medium | host, its walks ask-ahead |
| sight between bodies (`EnvSees`) | (fight, viewer, target) ray | 2.2 real a tick, 5 to 15 asked | positions at tick start | low once sorted | ask-ahead ray batch |
| decision: snapshot fill | (fight, follower) | 0.24 a tick | the whole fight | HIGH (4,200 ns of reads) | host |
| decision: Generate | (serve, catalogue row) | up to 47 actions a serve | the snapshot | HIGH (branchy list building) | host until P1 says otherwise |
| decision: score | (serve, candidate) | up to 47 a serve, 199 serves | candidate facts only | low | device item |
| decision: pick, hold, tie rule | fold a serve | 199 | all scores | fold | host |
| pass Open: `Locate` | (window, body) point | 3 a window | positions | low | host (30 ns each) |
| pass Open and Place: octant floods | (window, member or spot) | 2 to 3 a window | mesh, doors, the point | medium (length) | device item, cached by spot key (2.3) |
| pass Flood: gather floods | (window, member or foe) | 0.7 a window, more with more movers | mesh, doors, his position | medium | device item, shared by key |
| pass Flood and Paths: routes | (window, member, to) | 1 to 2 a window, 64 a rollout | mesh, the avoid prices | HIGH (search) | host (gain 4.5) |
| pass Generate: points, filter, rank | (window, unit) over 400 points | 4.6 a window | his flood, the foes | medium | device item if N2's bench says so |
| pass Generate, Offer: checks | (window, unit, candidate) | 13.4 a window (serial), rounds of 8 | target, mesh, foe floods | low by kind | device item |
| pass Paths: exposure | (pair, sample, threat) ray | 1.8 a window | the route's points | low | device item with the checks |
| pass Asks, Phase 3: triples | (window, member, action, spot) | 3.5 a window, twice | pool, pairs, facts | low | device item (or host: 130 ns each) |
| pass Merge, Select, Queue, the assignment loop, Adopt, Orders | folds | 1 each a window | everything before | fold | host |
| pass rays of the window (`MoveRays`) | (ask, height) ray | 4 a window, spread over its ticks | positions at that tick | low | with the sight batch |
| world routes (`FindRoute`) | (place, stamp, from, to, walker) | under 6 a rollout after the cache | the key only | HIGH | host table, as `gpu-g6-plan.md` 6 |

## 2. The data-parallel form

### 2.1 Three functions a part, one text

Every part that has items is written as three functions in the ONE templated text the DLL also runs:

- **Plan**: lists the part's asks. Pure in the fight's state. An ask is a row of plain values (kind, the arguments, where its
  answer goes).
- **Item**: one ask to one answer. Pure. Reads the frozen picture, the place and the ask. This is the device kernel's body and
  the body the DLL calls in a loop. One text, compiled for both.
- **Fold**: takes the answers in ask order and does what the serial text did with them, in its order.

The serial side (the DLL, the legacy sim) composes them through the side object the pass already has (`HostSide`, the parameter `o`
of every function in `kernel/KMovePass.h`): an ask is answered at once, inline. So the DLL makes the calls it makes today and its
behaviour is proven the usual way (dllequiv fuzz base against new, the golden file, 197 plants of G5c).

The batch side is a third side object, **`QueueSide`**: an ask is looked up in the cohort's answer table by its exact arguments.
A miss files the ask and the unit ends as PENDING. When the answers are in, the unit is entered again and now finds them.
G5c already built this for one case (`KernelSide::Pause` and `Resume` cut a Generate unit between two checks, and probe 5c cuts
at random places and must get the same picture). Three rules make it general:

1. **An answer that is only stored** (`m.exits`, `s.exits`) is a fix-up: `o.Later(where, ask)`. No re-entry.
2. **An answer that is branched on** (a check, a route's "reachable", a flood read by the next lines) ends the unit:
   `if (o.Pending()) return;` after the asks. On the host `Pending()` is the constant false and the line compiles to nothing.
3. **A unit may not write state before its last pending ask**, or the write must be the same when done twice. Each unit is
   reviewed for this and the fuzz cuts every unit at every ask (the 5c probe's idiom). `PathTo` is the known case: the path row is
   inserted after the route is answered, and `counts.paths` must count a search once.

Because an ask is keyed by its exact arguments, the answer table IS an exact memo. That is how the host's memos are replaced:
identical asks of different fights, options and streams of one root, and of later windows, are computed once a batch
(sort the asks by key, keep the first of each run, scatter the answer to all). Exact by construction: a pure function of its key.

Order: an item's answer goes to the index its ask had. Folds read by index. So no result depends on which lane, wave or batch an
item ran in, and budgets that depend on order (the 80 route searches a window, `factsPerWindow`) are counted in the Fold, in the
serial order, over the miss flags.

### 2.2 Per part: can the text stay, what is split

| Part | The item body is today's text? | What changes in the one text |
|---|---|---|
| ray, point, walk | yes (`Env::q::TryCastRay`, `TriAt`, `TryWalkLine`, G5a) | nothing |
| generation checks | yes (`spots::TryCheck`) | `UnitGenerate` is cut: Plan = the ranked candidates (kept in the work lists, so a re-entry does not rank again), checks asked in rounds, Fold = the kept and tested loop. `Pause` and `Resume` become the general `Pending` |
| `UnitOffer` checks | yes | the per-target sight memo (`sight.try_emplace`) becomes the answer table's own lookup |
| gather flood, octant flood | yes (`spots::TryFlood`, `TryOpenOctants`) | `UnitFlood` asks the flood and the routes of that member in one round. `Freeze` and `UnitPlace` use `Later` |
| points, filter, rank | new item over today's lines (`KMovePass.h:483-509`) | the lines move into `GenPrepare(unit)`. The DLL calls it where the lines stood |
| triples | yes (`MakeTriple`, `ScoreTriple`) | none needed. They are cheap enough to stay on the host (section 3) |
| the decision's score | yes (`Kernel::Score` a candidate, `KScore.h:454`) | `DecideInto` (`KDecide.h:211`) is cut at its first loop: Plan = the candidates, Item = `Score`, Fold = the rest (momentum, light order, hold, tie rule) |
| Generate | no item form (one branchy text a serve) | unchanged, on the host. P1 times it as a lane |
| sight between bodies | yes | the world asks its pair rays for the tick BEFORE the brains run (a Plan over positions at tick start), then reads them. Host-only text (`EnvWorld.h`), proven by E1 |
| folds, routes, snapshot | stay as they are | nothing |

### 2.3 Floods and shortest walks

- **A flood stays one lane.** It is a heap search whose length depends on the place. A frontier form inside one flood (relaxing
  all triangles each sweep) would do 20 times the work for 150 rows. Measured as it is: 8 to 13.
- **The cost is cut by asking for fewer.** Three exact sharings, all by key:
  1. **Octant floods of pooled spots** depend on (place, door stamp, spot key, walker class, `spotExitU`). Not on the fight.
     One byte a spot point, kept for the job in a table beside the route table. `SpotExits` is then a lookup and `ExitsOf`.
     That removes most of Place (17% of a window) after the first fights in a place.
  2. **Exit floods** (`CheckExit`, up to 256 triangles from each candidate, up to 64 candidates a unit) depend on (place, stamp,
     spot key, walker, radius). The same table, 2 KB a row, filled by flood items on first use. The check itself becomes reads
     of that row and of the foes' floods. This is the "one flood, cached across the checks" form.
  3. **Gather floods** depend on the member's exact position, so they are shared only by exact key: sibling rollouts of one
     root open their first window on the same picture, and a member who stands still asks the same flood every window.
     How often that hits is NOT measured (bench M1).
- **Walks answered from the flood** (`WalkTo`, `fl.At(tri)`) are reads of the flood's rows by the host's folds, so a gather flood's
  rows come back to the host (1.2 KB on the average, 16 KB at most).
- **Routes** stay host work behind the job's route table (`gpu-g6-plan.md` 6): gain 4.5 does not pay for a hand-off.

### 2.4 Who owns the state: the batch worker

Phase A keeps every fight's state on the host, in today's `Fight`. A worker thread owns a COHORT of live fights (rollouts of the
oracle, or whole fights of the tuner) and steps them stage by stage, not fight by fight:

```
for each stage of the tick (pump, serve, world part 1, window open rounds, world part 2):
    for each fight of my cohort that is at this stage: run it to its next pending point   (Plan and Fold, host)
    hand the cohort's asks to the feeder                                                  (one batch a kind)
    work on my other cohort while the device answers                                      (two cohorts a worker)
```

- No fiber and no coroutine: the text is cut at statement boundaries it already has (the pump is the first thing in a tick,
  `MoveStep` is one call in `StepWorld`, the pass is units).
- The feeder merges the asks of all workers, sorts by kind and key, drops repeats, launches, scatters the answers.
- The device holds no fight state in phase A: the place packs, the job's tables, and the frozen pictures of the open windows
  (4.6 KB a window on the average in the recording).
- Phase B (section 5, W) moves state to the device only for the world parts that are rewritten as array kernels.

## 3. Placement by benchmark, and the scheduler

The rule, from the measurements: speed-up over 16 threads = min( 1 / host share , device capacity ). With H the share of a
rollout's host time that stays on the host, and each device part i with share s_i and gain R_i:

- the host limit: the 16 threads (10 thread-equivalents) do only H, so the whole is at most 1 / H times today,
- the device limit: sum(s_i / R_i) must stay under 1 / (10 x speed-up).

| Part | Share of a rollout | Gain as items | Hand-off | Placement |
|---|---|---|---|---|
| pass: floods, octant and exit floods, checks, exposure rays | 0.30 x 0.45 = 13% | 8 to 26, the octant and exit floods near free once cached | one batch a round, 3 to 5 rounds a window | **device** |
| pass: points, filter, rank | 0.30 x 0.15 = 4.5% | not measured | with the checks' round | device if N2 measures 10 or more, else host |
| pass: folds, Freeze, phase 3 | 0.30 x 0.30 = 9% | 0.1 to 5 as lanes | | **host** |
| pass: routes | 0.30 x 0.05 = 1.5% (2 to 3% of the rollout in all) | 4.5 | | **host** |
| pass: triples | under 0.5% | 60 to 90 | a round of their own | host (too small to send) |
| decision: score | 8 to 14% x about 0.7 = 6 to 10% | 60 to 90 expected, P1 measures | one batch a pump | **device** |
| decision: Generate | 5 to 8% | lane form not measured | | host, P1 decides |
| decision: snapshot | 10 to 13% | none | | host |
| world: real rays, walks, points | 17 to 26% | 14 to 70 | only as a per-tick ask-ahead batch. One ray at a time costs more than it saves (a host ray is 0.3 to 0.7 us, a suspension about 1 us) | **device** for the sight pairs and the window's rays, host for the rest |
| world: brains, feet, resolution, timers, bursts | 25 to 30% | megakernel 1.5 to 2.7 measured on the pass, array form not measured | | host in phase A |

**The scheduler** is one table, read at job start and printed in the job's header: per item kind the measured host ns, device ns
at width, the minimum batch that pays (hand-off divided by the saving an item), and the device's load so far. A kind goes to the
device when its batch is over the minimum and the device has room. Otherwise the worker answers it inline with the same Item
function. The numbers come from `tools/gpu/accept/bench.sh` on this machine (slice N1), never from this document. To add a kind:
a row in the table and its Item.

A fight never waits for the device when the host is free: an ask not picked up within the batch window is computed inline. Same
function, same bits, so who answered cannot matter (the property `gpu-g6-plan.md` 8 wanted for whole rollouts, at item size).

## 4. The speed model

Per-item numbers are section 1.3's. Shares are `gpu-g6-plan.md` 5.2's. "x" is against the 16 threads of today on the same jobs.

| | Low | Mid | High |
|---|---|---|---|
| **Phase A, host-owned state** | | | |
| what is on the device | the pass's floods and checks | + the decision's score, + 60% of the world's rays as ask-ahead | + points-filter-rank, + 80% of the rays and walks, spot tables warm |
| host share H | 0.82 | 0.62 | 0.48 |
| device load at that speed | 4% | 9% | 15% |
| **speed-up** | **1.2x** | **1.6x** | **2.1x** |
| **Phase B, the world as array kernels, state on the device** | | | |
| blended device gain (ESTIMATE: the world's items are not measured) | 15 | 30 | 45 |
| with the host's threads running whole fights beside it: (R + 10) / 10 | **2.5x** | **4x** | **5.5x** |
| the card's ceiling: everything at the best measured item gain | | | 6 to 9x |

Honest limits:

- Phase A's numbers are bounded by the host share and nearly independent of the card. The card would be idle 85% of the time.
- Phase B's row rests on no measurement of world code. The megakernel form of such code measured 1.5 to 2.7. The array form is
  what W0 measures before more of it is built.
- The recording is small fights. More movers raise the pass's item share (good for the device) and its fold share alike.
- The host was loaded during every run. Shares are used, absolute host times are not.

**The micro-benchmarks that settle the biggest unknowns** (each a few hours, tools only):

| | Settles | Where |
|---|---|---|
| M1 | how many asks repeat exactly across sibling rollouts and across windows (floods, checks, rays): the dedupe rate | N1's recorder, counted on the host, no device |
| M2 | points-filter-rank and the octant flood as items, width 32 | N1 |
| M3 | the decision: `Score` a candidate as an item, and Generate + score + pick as one lane (the megakernel check) | P1 (`decidecheck`) |
| M4 | one world phase as an array kernel: timers, effects and regen over (fight, body), and one branchy one (target choice) | W0 |
| M5 | how many sight rays of a tick the ask-ahead Plan predicts, and how many are asked that it missed | N3, counted on the host |

Already run for this plan (`_tuning/gpu-plan/native-plan/nb/*.txt`): generation checks, floods, triple scoring, the whole pass
as lanes at three coherences, contraction on against off.

## 5. What stays, changes, is dropped, moves

| Work | Verdict | Why |
|---|---|---|
| G0 to G5b (merged) | stay | the kernel subset is the Item text |
| **G5c** (`feat/gpu-g5c`) | finish and merge as planned | `KMovePass.h`, `MoveTwin.h`, probe 5c, the plants and `movecheck` are the base of every pass item. `movecheck`'s lane replay stays as an equality check, not as a speed path |
| **G6n** (`feat/gpu-g6n`) | merge | `KDecide.h` is where the score item is cut |
| **P1** probe 1 | keep, changed | no STOP. It times `Score` as an item and the decision as one lane, and records boards for the bench |
| **G7** the math switch | **moves to the front** (G7a now, G7b before the first device answer is used) | the legacy sim builds `K::` on glibc (`MFO_K_STD`). The device cannot. An item answered on the device equals the host's only when both use the portable `K::` |
| **G6g** batched requests | **moves up**, on the LEGACY rollout text | the oracle's seven sites become requests, served by the batch worker. It no longer waits for the kernel world |
| G6s the switch table | later, with W | only device world code needs it. Phase A's device parts read job constants only |
| G6a1, G6a2, G6b1 to b3, G6c, G6d, G6e, G6f (the world as one lane a slot) | **not built in that form** | section 1.2. Their inventory (`gpu-g6-plan.md` 1), the traps of 3.4 and the option-as-data design of G6f are reused by W |
| G8a gate 2 (the megakernel rollout) | dropped | answered for the pass. P1 answers it for the decision |
| G8b the pool | becomes the batch worker and the feeder (N4) | no slots, no lockstep. Fights in flight are host state |
| G8c `gpucheck` | stays, at item size | every item kind has its standing check: the device's answers against the inline Item on 1% of the batches |
| G9 levers | most are now the main line | "the decision as its own kernels", "ray asks answered between ticks", "sorted by next phase" are sections 2 and 3. The route ask-ahead and float timers stay levers. "Streams 0 to 15 in one request" is section 8 |
| G10, G11 | stay | G10a's batch job is needed by the tuner first |
| the route table (`gpu-g6-plan.md` 6) | stays, host side | plus the spot tables of 2.3 |

**Order that pays soonest:** G7a, then N1 to N4 and T1 (the tuner on the batch worker: the first real speed-up), then O1 (the
oracle on the same worker), then N5 and N6 raise both, then W0 decides how much of the world follows.

## 6. Slices, one Opus pass each

Common to all, as in `gpu-g6-plan.md` 7: own worktree and branch, a disk log under `_agentlogs/mfo/` ending in a HANDOFF, no merge,
tag or force-push, every symbol verified in the tree, `tools/gpu/accept/<slice>.sh` with one VERDICT line, E1 on the 23 jobs x
{1, 8} threads where the sim is touched, harness 0 failed, `klint` 0, `kcheck` on g++ / hipcc gfx1101 (MSVC and a green CI run on
the final SHA where native is touched). Every device build has `-mllvm -disable-lsr` and passes `smemcheck.sh`. Every launch under
20 ms. Capacities from the job's input, a loud refusal. CPU work `taskset -c 0-7 nice -n 19`. No search rooted at `/`, `/mnt` or
`/home`. Common STOP: a difference that is not a typo, a construct hipcc refuses, a file over 2,500 lines, a file outside the list.

| Slice | Scope | Files | Acceptance | STOP if | Waits for |
|---|---|---|---|---|---|
| **G7a** the math study | as `gpu-g6-plan.md` 8: the sim built with and without `MFO_K_STD`, the E2 protocol, margins printed | `tools/gpu/accept/g7.sh`, no source | rows over a margin listed for marth | | nothing |
| **N1** the item bench and the recorder | `tools/gpu/itembench/`: the scratch `nb` made a tool (flood, octant flood, checks by kind, triples, points-filter-rank, the pass as lanes). A sim flag that records windows and decision boards from S5-F shaped jobs. M1 and M2. `accept/bench.sh` writes the scheduler's table | `tools/gpu/itembench/` (new), `tools/iaus_sim/` one recorder flag, `ShadowPass.h` | 0 differences an item kind. The table printed with host ns, device ns at width 1 / 8 / 32 / 64, the minimum batch, the dedupe rates. A planted wrong item is caught | an item's answer differs from the pass's own (a finding about G5c, reported first) | G5c merged |
| **P1** the decision bench | `tools/gpu/decidecheck/`: `Score` a candidate as an item, Generate + score + pick as one lane, on 20,000 recorded boards | new tool, `accept/p1.sh` | 0 differences. M3 printed, added to the table | a difference (a finding about G4 or G6n) | G6n merged, N1's recorder |
| **N2** the pass in Plan / Item / Fold form (TIER A: the DLL's movement pass) | 2.1 and 2.2: `QueueSide`, `Later`, `Pending`, `UnitGenerate` and `UnitOffer` in rounds, `GenPrepare`, the answer table keyed by arguments. The DLL's behaviour unchanged | `native/iaus/kernel/KMovePass.h`, `KMoveTypes.h`, `MovePass.cpp`, `tools/gpu/dllequiv/MoveProbe.inc`, `MoveTwin.h`, plants | dllequiv base against new bit for bit on the DLL's compiler. Probe 5c cuts every unit at every ask and at random, same picture. Golden file. Every plant caught. `movecheck` still 0 differences | a unit that cannot be entered twice without a second text. `KMovePass.h` over 1,500 lines: propose the split, do not do it | G5c merged |
| **N3** the world's cut points (sim only) | `StepWorld` cut at `MoveStep`, `ServeWith` cut after the snapshot, the sight pairs of a tick as a Plan before the brains. No behaviour change. M5 counted | `tools/iaus_sim/World.h`, `Policy.h`, `EnvWorld.h`, `MoveWorld.h` | E1 0 differences. The Plan's predicted rays against the asked ones printed | a ray whose arguments depend on a ray answered in the same tick more than once deep (report the chain) | nothing. Beside N2 (no shared file) |
| **N4** the batch worker and the feeder | 2.4 and 3: cohorts, the stage loop, the feeder (sort by kind and key, drop repeats, launch, scatter), the scheduler's table, inline fallback, the job's spot tables. Backend `--batch host` (every item inline) and `--batch device` | `tools/iaus_sim/batch/` (new), `sim.cpp`, `tools/gpu/` device side | E1 with `--batch host` at 1 and 8 workers. With `--batch device` after G7b: the same lines, bit for bit, with the device answering and with every ask forced inline. Kill and resume. Fights a second printed against today | a result that depends on the cohort size or the batch boundaries | N2, N3, G7b |
| **G7b** the switch | the sim's `K::` is the portable one. marth signs off any systematic row | build flags, baselines | E2 as registered | a row over its margin | G7a, marth |
| **T1** the tuner's fights on the batch worker | section 9: the weight table as a group index, `sim --serve` takes many (table, seed) cells in one process, the driver sends a step's cells as one batch | `tools/iaus_sim/sim.cpp`, `Tune.h`, `tune_driver.py`, `live/run_round.py`, `store.py` keys | the store's values for a recorded stage equal today's, cell by cell, at 1 and 100 tables a process. `test_tune_driver.py`. **Fights a second against 16 threads on a real stage, printed** | a table value read from a global a fight can see changing | N4 |
| **O1** the oracle on the batch worker | G6g's request shape (`gpu-g6-plan.md` 4.1) on the legacy text: `RunRace`, `FreshOf`, the dumps and the mode leads issue requests. The option stays code (a `std::function` on the host is fine here). Answers consumed in the legacy order | `tools/iaus_sim/Oracle.h`, `batch/` | every oracle job's output byte for byte, `rollouts` included. Speed against 16 threads on the S5-F archer and knight units, printed | a request whose answer depends on when it ran | N4 |
| **N5** the decision's score on the device | `DecideInto` in Plan / Item / Fold form (TIER A), the score batch at the pump | `native/iaus/kernel/KDecide.h`, `Decide.cpp`, dllequiv `DecideProbe.inc`, `batch/` | dllequiv bit for bit, plants. E1. Speed printed | P1 measured the item under 20: leave it on the host and say so | P1, N4 |
| **N6** the ask-ahead rays | the sight pairs and the window's rays as a per-tick batch, a per-fight exact pair memo | `EnvWorld.h`, `MoveWorld.h`, `batch/` | E1. Speed printed. Rays predicted, used and missed printed | M5 found under half the rays predictable: report, do not build | N3, N4 |
| **O2** the wide oracle (only after marth's ruling, section 11) | section 8: the wide first look, finalists on fresh streams, the E2 comparison against today's oracle | `Oracle.h`, `oracle_replay.py`, `accept/o2.sh` | the registered comparison of section 8.3, reported | | O1, the ruling |
| **T2** the tuner's population search (only after marth's ruling) | section 9.2 | `tune_driver.py` | the false reject rate of the final check measured on null tables, under its target | | T1, the ruling |
| **W0** the world's array probe | M4: timers, effects and regen, and target choice, as array kernels over (fight, body) on recorded states, with the host running the same text over the same arrays | `tools/gpu/worldprobe/` (new), a recorder flag | 0 differences against the legacy fields. Gain printed. **The plan for W1 onward is written from this number, by Fable** | | N1 |

In parallel (never more than the two agents): G7a now. N1 with P1's recorder after G5c. N2 beside N3. N4 after both.
T1 and O1 one after the other (both edit `batch/`). N5 beside N6. W0 any time after N1.

**The first slice that gives a real speed-up is T1** (through N1, N2, N3, N4): whole fights of the tuner, thousands at once.
O1 follows on the same code.

## 7. Bit identity or statistical equivalence

Measured: the item kernels built with contraction on (`-ffp-contract=fast`, FMA) run at the same speed as with it off
(triples 0.045 ms and checks 0.174 ms for the same launches), and the floods then differ from the host's in 1,173 of 8,192 items.
So the one thing identity forbids the compiler costs nothing here, and a build that breaks identity is seen at once.

Where identity could cost: (1) doubles in hot loops (`QDist` and `Quant` floor a double a candidate, and fp64 is about 1/24 of
fp32 on this card): inside the unmeasured points-filter-rank item, M2 shows it. (2) Serial budgets force rounds (2.1): the measured
cost is one extra round for a few units. (3) Exact keys dedupe less than rounded ones would: M1 measures what exact keys give.

Options for marth:

- **(A, recommended) Bit identity everywhere**, as settled (E1, E3). The whole proof chain of this project is "0 differences", it
  is what found the compiler bug in G5c, and nothing measured says identity is slow.
- (B) Statistical equivalence for the sim only, per item kind, under E2: only if M1 or M2 shows one kind at least twice as fast
  with it (rays keyed by rounded positions would be the candidate). Each such kind is its own decision with its own numbers.

The DLL stays behaviour-identical in both.

## 8. The wide oracle

marth: "the oracle fight can run up to 1000 options at once. if the whole fight takes an hour but we tested every eventuality
thats much faster". This reopens a settled rule ("the batching changes no oracle decision"), so it ends in options (section 11).

### 8.1 Width per decision today

From the G6 sample (`_tuning/gpu-plan/g6-plan/runs2`, 751 raced decisions, S5-F shaped mode-test arms, action races):

- **Options after the class filter and the prune: 17.4 on the average, 39 at most** (87 decisions under 8, 335 with 8 to 15,
  109 with 16 to 23, 220 with 24 to 39).
- Streams grow 4, 8, 16, 32, 64, 128 in looks. Of the knight's 318 decisions 196 (62%) run to the ceiling of 128, 13 stop at 4.
  So a decision is 5 to 6 requests of 80 to 130 cells, one after the other: 852 to 1,418 rollouts a decision.
- What is never tried or cut early: catalogue rows the class refuses, offense spells another spell dominates on the same foe
  (`--oracle-prune target`), places within 128 units in one triangle (`kCutCluster`), a race whose inputs did not change
  (`kCutSkip`), twins (the same utility on 16 streams), and every option a look's t-test retires.
- The option lists are separate: an action race (catalogue rows and 11 extended moves) and an order race (mode x place over the
  pool, up to 28 spots, 4 modes). They are never crossed.

### 8.2 The wide form

One decision submits one FIRST LOOK of about 1,000 cells and at most two more requests:

| Step | Cells | What |
|---|---|---|
| look 1 (screen) | 60 to 120 options x 8 to 16 streams, common random numbers | every option, crossed lists included |
| look 2 (settle) | the 8 best x the streams up to the ceiling | the adaptive rule as today, on few options |
| the label | the winner and the default on FRESH streams (`FreshOf` does this today for two options) | the number that is recorded |

Where 60 to 120 options come from, with what each adds:

- **action x place** (the two lists crossed): 17 x up to 28 is about 480 before filters. The first thing to add: "cast this FROM
  there" is exactly what the movement pass is asked to learn, and today the two races cannot see it.
- **two steps**: the best 8 actions followed by each of 8: 64. It finds set-ups (a buff, a step back, then the cast).
- **timing**: act now, or hold 0.5 s or 1 s first: x 3 on the leading options.
- **what the prunes drop**: with width to spare the dominance prune and the cluster cut can be turned off and CHECKED, which
  measures what they cost in label quality (today that is argued, not measured).

Depth, where work can run ahead:

| Lever | Serial depth saved | Work wasted | Verdict |
|---|---|---|---|
| looks merged into two (above) | 5.6 requests a decision become 2 to 3: a fight's 45,000 to 466,000 ticks of depth become 15,000 to 160,000 | look 1 runs options a 4-stream look would have retired: +20 to 60% rollouts at 17 options | **yes** |
| everything at the ceiling at once | to 1 request | 17 x 128 = 2,200 cells against 852 to 1,418 today: 1.6 to 2.6 times the rollouts | no: the width is better spent on options |
| the next decision started for the 2 leading options before this one settles | up to half | half of the speculated work at 2 branches, two thirds at 3. Each branch needs the real fight played forward to its next decision | later, only if depth still binds |
| several decisions of one fight ahead | | the tree grows by the option count a level | no |

### 8.3 The trade

- **Throughput.** With the pool full, wall time follows total rollouts. Today a decision is about 1,000 rollouts. The wide
  form at 100 options x 12 streams + 8 x 116 + fresh rows is about 2,400: **2.4 times the work a decision.** So for the full
  16-class check the wide oracle is slower than the adaptive one at any device speed, unless the pool cannot be filled.
  It "wins" only in what a decision learns.
- **When the pool is not full** (few fights left, a small request, a paused round's tail) wall time follows depth, and the wide
  form is 2 to 3 times faster a fight. That is also marth's "if the whole fight takes an hour": at 4,096 rollouts in flight and
  phase A's speed, a knight fight of 70 wide decisions is 170,000 rollouts, about 10 to 25 minutes.
- **Fights in flight.** A wide decision keeps 700 to 1,200 cells alive (against 122 to 184). 4,096 live rollouts need 3 to 6
  fights in flight, not 25 to 35. Memory is host memory in phase A: 4,096 rollouts x 26 to 65 KB is 0.1 to 0.3 GB. A kill
  loses 3 to 6 half fights, and pause is a handful of sleeping fights.
- **What the width buys.** Regret is measured against a larger set, so "IAUS chose as well as the oracle" means more. Ties
  drop when look 2 spends its streams on 8 options. False cards (an option that only looked better) drop only if the label is
  honest, next point.
- **Selection bias.** The best of M noisy means is too high by about sqrt(2 ln M) standard errors: 2.4 at 17 options, 3.0 at
  100, 3.7 at 1,000. So: (1) screening streams choose, they never label, (2) the winner, the default and IAUS's own pick are
  re-run on fresh streams and only those numbers are recorded, (3) a win under the fresh pair's own t-test at the registered p
  is a tie and is recorded as one, (4) the dumps keep the screen rows so `oracle_replay.py` can replay any rule.
- **E2 for the change.** Pre-registered, on the 16 classes: the gap to the oracle per class under both oracles on the same
  fights, the share of decisions whose winner changes, the share where the new winner is an added option, ties, and the
  rollouts spent. Reported before any tuning follows the wide oracle.

### 8.4 What "every eventuality" means

Every option AT ONE decision: about a thousand (action, place, timing, second step) choices, each played out to the end by
the IAUS. Not every sequence of a fight: 25 to 70 decisions of even 17 options are more sequences than could ever be played.
The oracle stays a one-decision look-ahead with the IAUS as its continuation, wider. Two-step options are the only depth it gains.

## 9. The tuner on the device

marth: "And youd be able to test hundreds of weightings at once too".

### 9.1 The shape

A tuning cell is one whole IAUS fight: (weight table, scenario, seed). No oracle, no nested rollouts, every cell independent.
A step of the search is (tables) x (classes or cells) x (seeds): hundreds of thousands of fights with nothing to wait for. It
fills any pool without speculation and it is the batch worker's simplest client.

What holds the weights today, and what must move:

| Holder | Today | Becomes |
|---|---|---|
| `Tune()` (`TuneState`: the `Tuning` and the weights) and `ActiveTuning()` (`sim.cpp:1113`) | one a process, set by `--set` | a table of them. A fight carries its index. `--regret-alt` already keeps several (`AltTable`, `sim.cpp:1123`) |
| `ProfileHook` / `ApplyWeights`, `--curve` (per-class curves into `ScoreProfile`) | one set a process | profiles a table index. The Item functions already take the profile and the tuning as arguments (`Kernel::Score`, `MakeTriple`) |
| `simknobs.h` (`run.sh:57`, values compiled in) | per binary | stays per binary: a knob searched this way must first become a `--set` name |
| the mutable globals of `gpu-g6-plan.md` 1 (about 70, read at 395 places: `g_v3`, `g_v4`, `g_residue`, `g_moveFault`, `g_envT`, `g_moveT` ...) | per process | those a searched table can set are listed by T1 and read through the fight (the first part of G6s). The rest stay globals: equal for every table of the job |
| the driver: `sim_cmd` (`tune_driver.py:527`) one process a (table, seed chunk), `--threads 1`, 48 fights, `sim --serve` workers | a process a table | one process, cells sent as (table index, class, seed). The store's key (`key_of`, `:410`) is unchanged, so old results still replay |

The device side needs nothing new: a batch's items carry the table index, and tables are job constants.

### 9.2 The search

Today (`tune_driver.py`, stage `classes`): a liveness screen, then coordinate descent over the live knobs, most sensitive first,
an accepted value carried into the next sweep, then holdout, many-seed gates, a fresh-seed cross-world confirmatory. One knob,
a few values, at a time.

With a few hundred tables a step:

- **Population steps**: all values of all live knobs of a sweep at once (the same coordinate descent, its inner loop flattened),
  then recombination of the accepted moves. Exact same acceptance rules a move, so a step's result can be compared with today's.
- **Common random numbers**: every table of a step plays the same (scenario, seed) cells. The paired test (`paired`, `:913`) then
  sees table differences, not fight differences. The driver already pairs. The batch makes it free.
- **Early drop**: after a first block of seeds a table whose paired loss is clear leaves the step (a sequential test with its
  error rate fixed in advance). Its cells are not sent.
- **Honest finals**: the best of M tables looks better than it is (section 8.3's bias), and the present final check already
  rejects a harmless table about 28% of the time (`diag-ranged-contact.md`, fix 1). So: finalists are re-scored on FRESH
  seeds no search step saw, the final test is corrected for the number of gates it applies (one error rate for the family,
  not one a gate), and its false reject rate is MEASURED on null tables (copies of the base) before it judges a round.
  That measurement is itself a few thousand fights, which is what this makes cheap.

The search rule and the final test decide what a round accepts, so they are marth's (section 11).

### 9.3 The same kernel? And first?

Yes to both. A tuner fight and an oracle rollout are the same thing to the batch worker: a `Fight` stepped to its end by the
IAUS. The tuner needs less: no requests, no roots, no option, no consumption order. So **T1 is the first slice that delivers,
and O1 is second** on the same code. What T1 proves (cohorts, the feeder, identity at any batch size) is what O1 needs.

### 9.4 Throughput

A tuner fight costs what a rollout costs: 5 to 11 ms on one thread (600 to 850 ticks at 8.5 to 13 us). Sixteen threads
(10 thread-equivalents) play about **900 to 2,000 fights a second** when every core is busy. A descent step today is often not
that wide, so part of the machine idles between its small batches.

| | Low | Mid | High |
|---|---|---|---|
| phase A (1.2 / 1.6 / 2.1x) | 1,100 to 2,400 | 1,450 to 3,200 | 1,900 to 4,200 |
| phase B (2.5 / 4 / 5.5x, ESTIMATE) | 2,250 to 5,000 | 3,600 to 8,000 | 5,000 to 11,000 |

Fights a second. One sweep of 300 tables x 48 fights x 20 seeds is 288,000 fights: 2.4 to 5.3 minutes today if the cores stay
full, 1.1 to 4.4 minutes in phase A. The larger gain for the tuner is not the card. It is that a step becomes one full batch
(no idle cores, no process a table) and that paired tables with early drop need fewer fights for the same decision.

## 10. Traps (each a line in a brief)

1. **A unit entered twice** must leave the picture it would have left once (2.1 rule 3). The fuzz cuts at every ask.
2. **The answer table is keyed by ALL arguments**, the place's door stamp and the tuning rows included. A key that leaves one
   out answers another fight's question. A planted short key must be caught.
3. **Budgets are counted in the Fold**, never by which item finished first.
4. **`-mllvm -disable-lsr` and `smemcheck.sh` on every device build** (hipcc 5.7 miscompiles a scalar load, the G5c log).
5. **Launch length**: floods at most 8,192 a launch, never one lane a wave over 512 items. The card drives the desktop.
6. **The device is shared**: a tool checks free memory first and refuses under 3 GB spare. The scratch bench held 0.3 to 2.8 GB.
7. **glibc against portable math**: no device answer is compared with a `MFO_K_STD` host before G7b.
8. **Speculative items never count**: `rollouts`, `counts.paths` and every tally are counted when an answer is consumed.
9. **A fight that waits is not a fight that is slow**: the inline fallback keeps the host busy, and the 1% check compares both.
10. **The recording is small fights.** Sizes and shares are re-read from N1's S5-F recording before a brief quotes them.
11. **Selection bias** in the wide oracle and the population tuner: screen rows never label.

## 11. Decisions that are marth's

1. **The form.** (A, recommended) Items on the device, folds and state on the host, by the scheduler's table (phase A), then
   the world as array kernels if W0 measures it worth it. (B) Finish the megakernel world of `gpu-g6-plan.md` anyway: measured
   1.5 to 2.7 host threads on the pass, so the card would be slower than the CPU.
2. **Who is first.** (A, recommended) The tuner (T1), then the oracle (O1). (B) The oracle first: the same slices before it,
   one more after, and the first speed-up arrives one slice later.
3. **The wide oracle.** (A, recommended) Build O1 exact first. Then O2 as an added mode: wide screen, 8 finalists, labels on
   fresh streams, with the E2 report of 8.3 before any tuning follows it. (B) Replace the adaptive oracle outright. (C) Keep
   the adaptive oracle and only cross action x place. It costs 2.4 times the rollouts a decision in A and B.
4. **The tuner's search.** (A, recommended) T1 exact first (today's descent, flattened, same acceptance). Then T2: population
   steps with early drop, finalists on fresh seeds, a family-wise final test whose false reject rate is measured on null tables.
   (B) Keep today's final check and only widen the steps.
5. **Identity.** (A, recommended) Bit identity. (B) Statistical equivalence per item kind under E2 (section 7).
6. **The math switch early.** G7b is needed before the first device answer is used. Recommended: accept, with G7a's report first.

## 12. Not verified

- Every count of section 1.1's table on S5-F shaped fights (N1).
- The decision's score as an item, Generate as a lane (P1). Points-filter-rank and octant floods as items (M2).
- The dedupe rates (M1) and how many world rays an ask-ahead predicts (M5).
- Any world code as array kernels (W0). Phase B's row in section 4 is an estimate.
- The card's behaviour past 512 waves in flight, and with the G5c acceptance run on it at the same time.
- That every pass unit can be entered twice with `Pending` lines only (N2's STOP).
- The 28% false reject figure is quoted from `diag-ranged-contact.md`, not re-measured here.
- The tuner's idle share between its small batches today (T1 prints it).
