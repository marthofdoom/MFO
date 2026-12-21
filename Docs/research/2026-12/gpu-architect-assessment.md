# How the combat sim should be designed for a GPU: an independent assessment

2026-12-21, Opus 5.5 (GPU architect), asked for by marth. Part I was written and committed before any of our GPU plans was read.
Part II compares it with them. No production code. Scratch programs: `_tuning/gpu-plan/architect/` (never committed).

**Labels.** MEASURED = run for this document. GIVEN = a number from the brief. CITED = published. ESTIMATE = arithmetic on the others.
The host was shared and busy during my runs, so my one-thread CPU times are probably 1.2 to 1.5 times too high, and every "x one thread"
is flattered by as much. The speed-up range in section 8 allows for it.

# Part I. The independent view

## 0. The answer in short

1. **The structure is wrong: one whole fight per lane is the known worst way to put a simulator on a GPU.** Madrona measured exactly this
   arrangement: 42 times slower than the batched one, 3 times slower than a 32-thread CPU, 1.9% of the card used [1]. Our 118 us on the
   device against 75 us on one host thread is the same result, not a tuning problem.
2. **Keep the leaf formulas, the memory views, the corpora and the checks. Replace the organisation:** tables per system over all worlds,
   worklists for decisions, movement windows, rays and routes, one lane per ITEM (candidate, pair, ray), never one lane per fight.
3. **Do not port the graph searches. Delete them.** A walk table per place (every triangle to every triangle, 3 to 5 MB) answers a flood
   2,100 times faster than one host thread (MEASURED), and makes the CPU's own flood 16 times faster too.
4. **Batch across fights, not across options.** One fight has 122 to 184 rollouts alive. The card wants 8,000 or more. Run 50 to 100 fights
   side by side and let one pool take rollouts from all of them.
5. **Width goes into luck, not into options.** 99% of the spread in a rollout's score is "the fight was won or lost". A thousand options with
   8 streams each would crown a winner that is 38 U of pure noise. A thousand ROLLOUTS on 20 options is right.
6. **Drop bit identity with the CPU as a requirement. Keep it as a tool where it is free.** The guard that replaces it: no result counts until
   the shipped CPU code has replayed it.
7. **Realistic gain over 16 host threads: 4 to 15 times, most likely 6 to 8**, for both uses, if 2 to 4 are done. With today's structure: under 1.
   The oracle can win another 2 to 5 times from asking fewer questions, which costs no GPU work at all.

## 1. What I measured

| # | What | Result |
|---|---|---|
| M1 | Empty launch, with a wait | 20.6 us |
| M2 | Empty launch, queued behind others | 3.2 us |
| M3 | Heap flood (radius 1500, 363 of 1,312 triangles, synthetic mesh), one CPU thread | 17.2 us |
| M4 | The same heap flood, one per lane, 2,048 at once | 1.5 us each (11x one thread) |
| M5 | All-pairs walk table on the card, 1,312 x 1,312, 16 bit | built in 2.3 ms, 3.4 MB |
| M6 | A flood from any point, read from that table, one per wave | 0.008 us each (2,100x one thread) |
| M7 | The same table read on one CPU thread | 1.09 us (16x the heap flood) |
| M8 | Largest difference between table and heap walk, 92,891 triangles | 0.063 units; the reached set differed by 1 triangle in 10 of 1,024 floods |
| M9 | A 17-body pair pass (threat, nearest, blocked lane): 128 / 1,024 / 8,192 / 32,768 worlds | 10.0 / 11.5 / 31.6 / 113 us a launch, which is 36x / 251x / 754x / 834x one thread (scalar host code) |
| M10 | Sim of origin/main with its profile switch, archer oracle fight | 7,504 rollouts of 219 ticks, 3.8 us a tick |
| M11 | The same, knight | 26,772 rollouts of 393 ticks, 18 us a tick; per tick 4.5 rays, 1.9 walks, 1.7 point lookups, 0.19 routes, 0.24 decisions of 19 us |
| M12 | 142 recorded order decisions, every option on 256 streams | section 5 |

M9 is the shape of the whole argument: 128 worlds cost the card a third of what 8,192 do, 64 times the work. M4 against M6 is the other half:
porting a serial search buys 11 threads, replacing it buys 2,100.

The code's world step is `TM::dt = 1/30` (`tools/iaus_sim/World.h:53`), not 18 a second. The arithmetic below uses ticks as the code counts them.

## 2. Execution model

### 2.1 What the literature says
- **Madrona** (batch game simulator, ECS tables, RTX 4090 against a 32-thread 13900K) [1]: 11x on hide and seek (physics, rays, 5 agents), 33x on
  Overcooked. It keeps over 75% of peak at 8,000 worlds and passes the CPU at 200 to 500. One world per lane: 1.9% compute and memory use.
- **Wavefront path tracing** [2]: splitting one big kernel into stages with queues gave +36%, +79% and +221%, more as materials became more
  different and costly. Structure of arrays gave +80% over array of structures. The big kernel's lane use was 23% in the worst scene.
- **Isaac Gym** [3]: the gain comes from never crossing the bus inside the loop. Brax grows about linearly until about 10,000 worlds [4].

Our sim is nearer to the worst scene of [2] than to a physics engine: branchy, long bodies, few worlds in the same branch at one moment.

### 2.2 The model
**Host-driven stages over tables, one tick for all worlds at a time, with GPU-built worklists. Not one big kernel, not a kernel per fight.**

| Part of a tick | Unit of work (one lane) | Form |
|---|---|---|
| Timers, regeneration, effects, poise | body | dense pass over all worlds |
| Targeting, threat, detection, who is on whom | body, inner loop over at most 20 | dense pass, 17 to 20 wide |
| Actions landing (blows, shots, spells) | event | worklist, one short kernel per event family |
| Decision, only who is served this tick (1 body in 4 to 5 ticks) | **candidate** | worklist of (world, follower), then a list of candidates, then segmented best |
| Snapshot | (viewer, actor) pair | dense over the served, shared by all candidates |
| Movement window (one a party each 0.5 s) | **(member, spot)** pair | worklist; section 4 |
| Rays, walk lines, point lookups | query | shared queues, one kernel each, answers read next stage |
| Routes | none: table reads | section 4 |
| Moving bodies, collisions | body | dense |
| Is the fight over, refill of the slot | world | dense plus one scan |

- **Both uses run on the same engine.** B is N independent worlds. A is the same with worlds copied from a root and an option forced at the start.
  Only the driver differs. Do not build two.
- **Stages: at most about 30 launches a tick.** At 3.2 us a queued launch that is 0.1 ms. It is noise at 8,192 worlds and fatal at 160.
- **Worklists by counting, not by launch size:** write the count on the card, launch for the most possible items in fixed blocks and return at once past
  the count, or read the count back every few ticks. HIP 5.7 has no indirect launch. Vulkan has.
- **Serial code is allowed where it is rare and short** (one lane per event of one family). It is not allowed for decisions, movement windows
  or searches, which are more than half of the time.
- **Decisions are staggered in time.** That thins every worklist. If 8,192 worlds are not enough for a full decision stage, align the serve
  phase of worlds by tick modulo; the order inside a fight does not change.

### 2.3 RDNA3 rules that follow
- Use 32-lane waves. Dual issue exists only for some pairs of operations there and is rarely reached in practice [5]: plan on 17 TFLOPS, not 35.
- **Keep kernels small in registers.** A spilled register is a scratch read per lane. Laine names register use as the second cost of big kernels [2], and
  Madrona gained 35% only by splitting its kernel by register need [1]. Set a rule: **no kernel uses scratch**, read from the compiler's own report.
- 64-bit float is 4 operations a cycle for a whole 2-CU group [5], about 1/32 of 32 bit. `Fight::now` and every `...Until` are doubles. **Make time an integer
  tick.** It is exact, half or a quarter of the size, and free of the problem.
- Scalar loads need 4-byte alignment. The loop-strength bug met this month sits exactly there: keep every table column a naturally aligned array of one type,
  no byte-packed structures in device memory. That removes the class, not only the instance.
- The desktop shares the card: launches of 1 to 5 ms, never 20.

## 3. Data layout

**Target: 16 KB of state a rollout, of which 6 to 8 KB is touched in an ordinary tick.** Today: 26 to 65 KB, 110 KB to 1 MB at worst case (GIVEN).

| Group | Content | Size |
|---|---|---|
| Body, hot (20 slots) | position, facing, health / magicka / stamina, act, act end, target, triangle, flags | 64 B x 20 = 1.3 KB |
| Body, warm | about 15 timers as 16-bit ticks from the fight's start, poise, effect sums, recent damage | 96 B x 20 = 1.9 KB |
| Effects, shots, hazards, areas | fixed pools with a count: 48 / 16 / 8 / 8 rows | 2 KB |
| Follower (5) | cooldown per book row (48 x 16 bit), "active until" per row and recipient, commitment, memory of asks | 1.2 KB x 5 = 6 KB |
| Pair facts (5 x 15) | detection level, last seen, sight bit and its age | 0.6 KB |
| Party movement | five commitments, the pool of the last window only as keys | 1.5 KB |
| Utility tallies, luck counter, ids | | 0.3 KB |
| **Sum** | | **about 14 KB** |

- **Read-only and shared:** place, walk table, spot table, spell and actor records, books, weight tables. A rollout holds indexes. Books are per
  (root, follower), never per rollout.
- **Out of the rollout:** results-only tallies (`lean` already skips most), names, traces, burst histories beyond the window, the sample-by-sample
  position history (keep 4 points).
- **Working memory belongs to the STAGE, not to the rollout.** Candidate lists, spot facts, triples and paths live in a stage buffer sized
  for the worklist (say 4,096 decisions x 128 candidates x 64 B = 32 MB) and are reused every tick. This is what makes today's worst case vanish:
  1 MB x every rollout becomes 1 MB x the few hundred windows alive in that stage.
- **Overflow:** size pools for the 99.9% case, set a flag on the world, replay that world on the CPU. Never size every world for the worst one.
- Layout: arrays by field, world index fastest inside blocks of 32 worlds (AoSoA32), so a wave reads whole cache lines.
- **How many fit:** 10 GB usable / 16 KB = 650,000. Memory stops being the question. Useful numbers are **8,192 to 32,768 live rollouts** (130 to 520 MB). More
  only lengthens a launch. State copies cost 16 KB x 8,192 = 128 MB, under 1 ms on the card, and never cross the bus.

## 4. Replace, do not port

Per tick and world in the knight fight (M11), at 8,192 worlds, using the GIVEN device rates for ported queries:

| Query | A tick, 8,192 worlds | Ported, device ms | Replaced, device ms |
|---|---|---|---|
| Routes (4.2 us on a thread, 4.5x) | 1,590 | **1.5** | 0.03 (table) |
| Rays (0.86 us, 60 to 70x) | 37,000 | **0.5** | 0.1 to 0.25 |
| Walk lines (0.62 us) | 15,700 | 0.15 | 0.1 |
| Point lookups (0.49 us) | 14,100 | 0.1 | 0.02 (start from his last triangle) |
| Sum | | **2.3** | **0.3 to 0.4** |

16 host threads need about 9 ms for the same tick (18 us x 8,192 / 16). So **with ported queries the gain cannot pass 4x whatever else is done.** That is the
strongest number in this document for "do not port".

1. **Floods -> walk table.** `KSpots.h` Flood walks centroid to edge middle to centroid. The distance from any point is therefore
   exactly `min over his 3 edges of (point to middle + middle to neighbour centroid + D[neighbour][t])`. No approximation, only rounding (M8). One table per place, door
   state and walker kind (large, opens doors). At 1,500 triangles: 4.5 MB as 16 bit, 2 to 3 ms to build. Hundreds of variants fit.
   A door opening in one world points it at another table. A changed mesh (trust edits) keeps a small list of closed edges and falls back to a relaxation for that world.
2. **Routes -> the same table.** The next triangle toward t is the neighbour that lowers `w + D[nb][t]`: a descent, no heap, no closed set, no scratch. A
   mover needs the next corner, not the whole path: look ahead 4 to 8 triangles and pull the string there. The route's own cost adds door,
   drop and preferred-floor terms: put them into the edge weights and keep a second table. Paths with an `avoid` set (rare) stay a search,
   as a batched relaxation. Results will not be identical to A* with entry points at edge middles. That is a behaviour change to validate, see section 6.
3. **Exits (OpenOctants) -> a table.** It is a function of (triangle, sub point, walker kind) alone. 4 x 1,500 bytes per place, computed once.
4. **Spots -> a static table.** Candidate points are a fixed set: (triangle, sub 0..3), about 6,000 a place. Light, exits, doorway, corner, height and the
   distance to a wall are properties of the place: compute once. A window then is: for each member, one pass over the spots inside the leash (M6 speed),
   keep the best k by a cheap score, ask sight only for those. No generator walks the mesh.
5. **Sight -> three-state table between triangles** (always, never, ask), 1,500 x 1,500 x 2 bits = 0.6 MB a place and door state. Only "ask" pairs cast a ray. The host's
   memo shows 61 to 94% of rays repeat (`RayMemo.h`), which says the question space is small. The share of "ask" pairs is the open
   number (experiment E3).
   Bodies in the line of fire stay a pair test.
6. **Sorting -> selection.** Nothing in a decision needs a sorted list. It needs a best, a top 3 or a top 24. Segmented max with a total order key
   (score, then id) is order free and needs no sort.
7. **Hash maps and memos -> direct arrays.** Cooldowns by book row, active effects by (row, recipient), asked pairs by bit matrix, forms by dense index. Memos go
   away: they exist to save a serial machine from repeating, and cost a GPU a contended random write.
8. **The serial party assignment** (members choose in turn, each reads the earlier plans): keep the order of members, make each member's choice
   parallel over his pairs. Five short dependent steps, not one long serial loop.

Items 1 and 3 also make the CPU sim faster now, before any GPU work (M7).

## 5. The search

### 5.1 What a decision looks like (MEASURED, 142 recorded order decisions, `race_stats.py`, `race2.py`, `cap.py`)
- 20 options on average, 40 at most.
- Spread of one option's score over streams: median 8.7 U, upper quarter over 41 U. **99% of that variance is two clusters: fight won, fight lost.**
- Paired differences under shared luck: median spread 1.2 U, upper quarter over 35 U. Shared luck cuts the variance to 0.3 of independent luck
  in the median decision, but to only 0.55 to 0.7 in the hard ones.
- **Judged on streams the race did not see, 10% of the decisions hold nearly all of the oracle's lead, and 73% of the decisions are worth under 0.3 U.** One fight a
  class, so read it as a strong hint. It says the oracle mostly buys certainty about choices that do not matter.

Regret against the best of 256 streams (lower is better, the floor of the method is not zero):

| Rule | Rollouts a decision | Waits | Regret |
|---|---|---|---|
| 8 streams, all options | 161 | 1 | 1.69 |
| 16, all | 322 | 1 | 1.30 |
| **50, all (about 1,000)** | 1,007 | 1 | 0.88 |
| 16, then best 4 on 112 more | 770 | 2 | 0.85 |
| **32, then best 4 on 96 more** | 1,029 | 2 | **0.77** |
| 16, 8 on 32, 3 on 80 | 806 | 3 | 0.80 |
| 128, all | 2,578 | 1 | 0.64 |

(Standard error about 0.11; neighbours in the table are not told apart, the trend is.)

### 5.2 marth's idea: about 1,000 at once
**Right about the width, wrong about what to fill it with.** 1,000 ROLLOUTS a decision, in two waits, is a good size, better than today's chain of
doublings from 4 or 8. A thousand OPTIONS is not "every eventuality":
- The best of N options that are all equal looks better by about `z(N) x sd / sqrt(n)`. At sd 35 with 8 streams that is 21 U for 20 options and **38 U for 1,000**.
- To tell a 2 U gap at that spread, a pair needs about 1,200 streams. A thousand options at that depth is 1.2 million rollouts a decision.
- What an oracle misses is not more single options, it is **sequences**: this action then that place, held for 1, 2.5 or 5 s. If width is spent on options, spend it there, as a
  screen: about 200 (action x order x hold) x 8 streams, keep 16 x 64, keep 4 x 256. That is about 3,600 rollouts in three waits. Do it only for the decisions that matter.

### 5.3 The rule I would use
1. **Screen:** every option on 16 shared streams.
2. **Stop at once** when no paired difference reaches 0.3 U plus its error. My data: at least 44% of the decisions have every paired spread under 1 U.
3. **Second wait:** best 4 plus IAUS's own pick on 96 to 112 more. Batched halving loses nothing against the one-by-one kind once there are about 4 log2(N) batches, and
   little below that [6].
4. **Judge on fresh streams** (as `Choose` does today; keep it): leave IAUS's pick only on a lead that stands on streams the race did not see. Report that fresh lead, never the race's.
5. **Spend the saved budget on the hard decisions,** up to 1,000 or 2,000 streams a pair, not evenly.
6. **Cut the noise at its source.** The variance is win or lose, so a smoother score decides sooner. Try a control variate (party and foe health share at a fixed horizon, fitted from the
   rollouts already made). Cheap to test on the dumps. A cut horizon with a value guess is faster still, but it is a bias, so it may screen and never judge.

Speculating on the next decision is **not worth it**: other fights fill the card at no waste. Only the last fights of a run would gain.

### 5.4 Depth of the chain
A fight is a chain: its next decision waits for this one. About 400 ticks a rollout at 0.5 to 1 ms a tick is 0.2 to 0.4 s a wait, two to three waits a
decision, 50 to 150 decisions: **one to three minutes a fight, whatever the card's speed**, with 50 to 100 fights in flight. That suits marth's "if the whole fight takes an hour but we
tested every eventuality".

### 5.5 Tuning with hundreds of tables
- A weight table is read-only data: a rollout carries its number. **256 to 512 tables at once cost nothing extra in structure.** Say 20 KB each, 10 MB.
- All tables play the SAME fights with the same luck. Halve: 512 tables x 32 fights, 128 x 128, 32 x 512, 8 x 4,096: 16,000 to 33,000 fights a rung.
- Use the scores to make the next generation (CMA-ES or a similar population method). Hundreds at once suit it; the present coordinate walk cannot use the width.
- **Win or lose noise rules here too:** 0.3 U at sd 35 needs about 54,000 paired fights. So accept no table on less, use a smoother secondary score to steer, and never let the
  selection's own numbers stand as the result. A held-out set judges.
- Selecting among 500 tables on the same 32 fights overfits those fights. New luck every rung.

## 6. Bit identity, one text, and what to validate

**Is it worth its price? No, not between CPU and GPU.** The arithmetic price is small: contraction off and own transcendental functions, perhaps 10 to 20%.
The structural price is the whole project: bit identity forbids the table instead of the heap, the segmented best instead of the sorted list, the event queue instead of
the loop in body order, integer time instead of accumulated doubles. **It forces the design that is slower than one CPU thread.** And it buys less than it seems: a sim
that differs from the game by its model gains nothing from equality in the last bit.
Fixed point is not needed. Use it only for the final compare key (the code already quantises).

**Keep, because they are cheap and catch real bugs:**
- the card agrees **with itself**: same seeds, same answer at any batch size and in any slot. Needs luck as a pure function of (seed, stream, tick, body, purpose), which also makes shared luck better:
  today two options' luck drifts apart after the first extra draw unless `split` is on;
- bit equality for shared leaf functions on the corpora, contraction off, as a test and not as a law.

**Validate instead, in this order:**
1. *Decision agreement:* one snapshot corpus, GPU stage against the DLL's code: the same pick in at least 99.9%, every miss a score tie within 1e-4 or explained.
2. *Mechanism tests:* one scene a mechanism (a blow, a shot, a heal, a door), equal within rounding.
3. *Fight statistics:* the same 10,000 or more fights on both. Compare win share, downs, time, action shares, distance walked, with an equivalence bound fixed beforehand (for
   example 1 point of win share), not "no significant difference".
4. *Decisions of the instrument:* does the GPU rank 30 known tables as the CPU does, and does it find the oracle divergences the CPU found?
5. **The last word stays with the CPU.** A tuned table or a claimed gap counts only after the CPU sim with the DLL's own code has replayed the finalists. This removes the drift risk from the
   product: a wrong GPU wastes time, it cannot ship a wrong table.

**One text or two?**

| | One text everywhere (today) | Separate GPU sim | **Recommended: split by layer** |
|---|---|---|---|
| Speed | under 1x of 16 threads | 4 to 15x | 4 to 15x |
| Work | high, and has to go on for every slice | high once, twice for each later rule | in between |
| Drift | none | large in the scoring rules, which change weekly | small: rules are one text |

- **Rules are one text:** each consideration, curve, worth, estimate and reach as a pure function over plain values (`KScore`, `KWorth`, `KEstimate`, `KReach`, `KSpellWorth`, `KSpots`' score). They
  are already kernel-safe. The DLL and the GPU both call them. This is where drift would hurt and where identity is cheap.
- **Orchestration is two texts:** loops, lists, floods, spot gathering, snapshot filling, the pass. The DLL's is serial with budgets a tick, the GPU's is staged. Agreement check 1 guards it.
- **The world is not in the DLL at all.** `World.h`, `EnvWorld.h`, `MoveWorld.h`, `Policy.h` never ship. No reason of use C applies to them. Write the GPU world as system functions that also compile
  for the host as plain loops. That becomes the only world once it passes 2 to 4, and the old one goes. **Two worlds for ever would be the real drift risk.**

## 7. Toolchain

- **HIP is the right choice, 5.7 is not.** The code is templated C++20 and shares text with the DLL. Vulkan compute would mean a second language for the shared rules, or an unusual
  C++ to SPIR-V path. It has a good AMD compiler (ACO, Mesa 26.1 is on this machine), indirect launches and a stable driver, but the sharing is worth more.
- hipcc 5.7 with clang 17 is over two years old and gfx1101 was not on its list of supported cards. AMD lists the RX 7700 XT / 7800 XT for ROCm 6.4 and 7.x on Linux [7]. A compiler that has already cost a
  miscompile must be left. Install ROCm 7.2 beside the system (container or own prefix, the kernel driver stays), rebuild the existing checks, measure the same kernels.
  I found no public report that matches the loop-strength bug, so a newer version is **not known** to fix it: rerun the reduced case first, keep `-disable-lsr` until it passes.
- Keep ROCm behind a thin layer (launch, copy, count), about 200 lines. Then a change of road later touches one file.
- Keep a sanitiser road: the same stages compiled for the host with address checks. It catches most of what a GPU hides.

## 8. Speed-up, and what decides it

**Where a tick's time goes at 8,192 worlds (ESTIMATE, knight fight, one CPU thread 18 us a tick and world; the movement window at the GIVEN 75 us, 1 in 15 ticks):**

| Part | One CPU thread, ms | Device at a poor / fair / good rate | ms |
|---|---|---|---|
| Decisions (snapshot, generate, score) | 37 | 20x / 40x / 80x | 1.8 / 0.9 / 0.5 |
| Movement windows | 41 | 25x / 60x / 120x | 1.6 / 0.7 / 0.35 |
| World step, bodies, events | 40 | 40x / 100x / 200x | 1.0 / 0.4 / 0.2 |
| Rays, walks, lookups, routes (replaced) | 30 | | 0.5 / 0.35 / 0.25 |
| Launches | | | 0.15 / 0.1 / 0.1 |
| **Sum** | **148** | | **5.0 / 2.5 / 1.4** |

16 threads: 148 / 16 = 9.2 ms if threads scaled fully, about 14 ms with 8 real cores. **So 2 to 3x if it goes poorly, 4 to 6x fair, 7 to 10x good.** The cross-check from outside: Madrona's 11x on hide and seek is
a 4090 against 32 threads. This card is about 0.25 to 0.4 of a 4090 (bandwidth 432 against 1,008 GB/s) and this CPU about 0.45 of that one: 11 x 0.3 / 0.45 = 7x.

| Use | Over 16 host threads | Condition |
|---|---|---|
| Today's structure | 0.1 to 0.5x | |
| B, tuner | **4 to 15x, likely 6 to 8** | 8,192 or more fights alive: always true |
| A, oracle, one fight at a time | 0.5 to 2x | 160 live rollouts, launches eat it |
| A, oracle, pooled over 50 or more fights | **4 to 15x, likely 6 to 8** | the pool |
| A, plus the search rule of 5.3 | another **2 to 5x** | also on the CPU, today |
| A, plus tables on the CPU sim | see E1 | also on the CPU |

34,000 CPU hours are about 2,100 hours on 16 threads. At 7x: 300 hours. With the search rule as well: **60 to 150 hours, three to six days.** Nobody should promise 100x.

**What decides it, in order:** (1) live rollouts, 8,000 or more; (2) lanes doing the same thing inside decisions and movement windows: 53% of the CPU's time; (3) routes and rays replaced; (4) no scratch.

**The cheapest experiments that settle it:**
- **E1, two days, no GPU:** walk and exit tables in the CPU sim. Tells how much of the movement pass was searching, and is a gain in itself. Compare fight statistics.
- **E2, three to five days:** the decision stage alone, flattened: the recorded snapshot corpus, one lane per candidate, the existing score functions. **At least 40x one thread: go on. Under 15x: the good end of the range is gone.**
- **E3, two days:** the movement window flattened on the 2,042 recorded windows, with tables, and the share of "ask" pairs in the sight table over the extracted places. Same bars: 60x and 20x. **These two are
  half of the tick. Nothing else needs to be known before the world is written.**

## 9. Build order

Starting from what exists: corpora, device views, launch layer, checkers, leaf headers. Estimates are for agent work with review.
1. **Stop** the present slice where it is. Its check binaries and corpora stay. Do not make the serial window faster.
2. **Search rule and tables on the CPU** (E1, and 5.3 replayed on the dumps). Useful whatever the GPU does. *Two to four days.*
3. **ROCm 7.2 beside 5.7**, reduced miscompile case, same kernels timed. *One day.*
4. **E2 and E3.** *One to two weeks.* These become real stages.
5. **The batch world:** tables, integer time, keyed luck, about 10 systems, host build first, then the card. Mechanisms in the order the class cells need them. *Three to five weeks; the bulk.*
6. **B first:** whole fights, IAUS tables, no nesting. Validate (section 6, 2 to 4). **First real use: the tune.** *One to two weeks.*
7. **A on top:** copy root to slot, forced option, the pool over many fights, the race on the host. *One to two weeks, because the engine is B's.*
8. Retire the old world when the statistics hold.

B before A: same engine, no nesting, and its width is always there.

# Sources
[1] Shacklett et al., *An Extensible, Data-Oriented Architecture for High-Performance, Many-World Simulation*, SIGGRAPH 2023, tables 1 and 2, sections 6.2 to 6.4. https://madrona-engine.github.io/shacklett_siggraph23.pdf
[2] Laine, Karras, Aila, *Megakernels Considered Harmful*, HPG 2013, table 1, section 4. https://research.nvidia.com/sites/default/files/publications/laine2013hpg_paper.pdf
[3] Makoviychuk et al., *Isaac Gym*, NeurIPS 2021 datasets track. https://arxiv.org/abs/2108.10470 (read through a search summary)
[4] Brax's scaling as reported in search summaries of https://www.research.google/blog/speeding-up-reinforcement-learning-with-a-new-physics-simulation-engine/ and https://arxiv.org/pdf/2211.13742 (not read in full)
[5] Chips and Cheese, *Microbenchmarking AMD's RDNA 3 Graphics Architecture*. https://old.chipsandcheese.com/2023/01/07/microbenchmarking-amds-rdna-3-graphics-architecture/
[6] Koyamada, Nishimori, Ishii, *A Batch Sequential Halving Algorithm without Performance Degradation*, 2024. https://arxiv.org/html/2406.00424v1
[7] AMD ROCm on Linux, system requirements. https://rocm.docs.amd.com/projects/install-on-linux/en/docs-6.4.2/reference/system-requirements.html and the 7.2.1 Radeon release notes, https://www.amd.com/en/resources/support-articles/release-notes/RN-AMDGPU-LINUX-ROCM-7-2-1.html (through a search summary)
