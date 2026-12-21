# How the combat sim should be designed for a GPU: an independent assessment

> **RULINGS by marth, 2026-12-21 (AskUserQuestion). They win over anything below or in gpu-native-plan.md, gpu-g6-plan.md, gpu-sim-plan.md.**
> 1. Form: the WHOLE FIGHT ON THE CARD (state on the device, batch stages, one lane an item). Two short device tests first (P1 + enlarged
>    W0), then one build in its final form. Native-plan phase A and N2 are not built. "Yes keep going" stands: the tests steer, they are no stop gate.
> 2. Exact match: DROPPED for the GPU sim. Close match within limits fixed beforehand, and the CPU replays every winning table or claimed gap with
>    the game's own code before it counts. The DLL stays behaviour-identical.
> 3. Oracle ties: early stop ALLOWED in real races (replaces "screening stages only"), once confirmed with oracle_replay.py, action races too.
> 4. "1,000 at once": about 20 options x 32 streams, then the best few to 128; more options only where the first wave leaves the decision open.
> Tuner first, then the oracle, on one engine.
> 5. Gentle card: "we don't want to damage the GPU either. So we probably wont run full bore mining card style". Heat and power guard in the
>    worker (hotspot, memory temperature, power; pause above the limit, stop when the sensors cannot be read).
> 6. Controls: "It will also need pausable and use percentage adjustments". Pause / resume and a GPU use percentage (rest between launches) in the
>    Tuning Lab app, both changeable while a run is going, without a restart and without changing any result; the setting is kept across restarts,
>    and the app shows the real use, temperatures, watts and the time left at the present setting. A paused run may also free the card's memory
>    (state saved to host or disk). CPU worker count gets the same kind of control.
> 7. Slow spots: "isolate each slow spot and figure out how to do it on the GPU properly". The build follows the measured before / after table.
> CORRECTION 2026-12-21 (feat/oracle-race cb82cb07, _agentlogs/mfo/oracle-race.md, 211 new recorded races, 8 classes): the "2.2x fewer
> rollouts" of section 10.2 does NOT hold against today's race. It was measured without the twin and pair cuts that already end most ties cheaply.
> Two-wave: order races 1.2x cheaper but -0.06 U (se 0.04); action races 1.4x MORE expensive (0.71x) and miss real gaps slightly more often.
> The brief's stop rule fired; not built. Speed figures that included the 2.2x drop it (the S5-F check is about 89 / device speed-up days).
> 8. No cloud rental ("Probably not worth it for that price sadly"): one card, wave32, no multi-device work.

2026-12-21, Opus 5.5 (GPU architect), asked for by marth. Part I was written and committed before any of our GPU plans was read.
Part II compares it with them, corrects three of its numbers and holds the final recommendation. **In a hurry: section 0, then sections 10 to 14.**
No production code. Scratch programs: `_tuning/gpu-plan/architect/` (never committed).

**Labels.** MEASURED = run for this document. GIVEN = a number from the brief. CITED = published. ESTIMATE = arithmetic on the others.
The host was shared and busy during my runs, so my one-thread CPU times are probably 1.2 to 1.5 times too high, and every "x one thread"
is flattered by as much. The correction is in section 10.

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
7. **Realistic gain over 16 host threads: 2 to 9 times, most likely 4 to 6**, for both uses, if 2 to 4 are done (Part I first said 4 to 15, likely
   6 to 8: corrected in section 10). With today's structure: under 1. The oracle wins another **2.2 times** from a better race (MEASURED, 10.2), which costs no GPU
   work at all. Together about 9 to 13 times for the oracle.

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

> **Corrected in section 10.1.** The host tick here (18 us) was measured on a loaded machine and is about twice too high, so the ratios below are too kind to the
> card. The final range is 2 to 9, likely 4 to 6. What decides it, and the experiments, stand.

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

# Part II. Against our plans

Read after part I was committed (`5918d5d5`): `gpu-sim-plan.md` (12-15), `gpu-g5-plan.md` (12-20), `gpu-g6-plan.md` (12-21), `gpu-native-plan.md` on
`plan/gpu-native` at `261ca170` (12-21, written beside this one), and the G5c log.

## 10. What their numbers change in part I

### 10.1 The speed-up range comes down
- The host's real cost is **8.5 to 13 us** a tick and world (G6 plan 5.2), not my 18. And "16 threads" are worth **about 10 threads**, because 8 cores carry them. So
  speed-up = R / 10, with R the card's worth in host threads.
- With shares of 30% decision, 35% movement, 35% world and launches at 0.15 ms a tick:

| | Poor | Fair | Good |
|---|---|---|---|
| Decision / movement / world, in host threads | 20 / 20 / 25 | 40 / 50 / 60 | 70 / 100 / 120 |
| R | 21 | 45 | 79 |
| Card alone, over 16 threads | **2x** | **4.5x** | **8x** |
| With the host's threads playing fights beside it | 3x | 5.5x | 9x |

  The native plan's phase B says 2.5 / 4 / 5.5. **Two independent estimates agree within their error.** Only "good" differs, because I count on the searches going away.
  None of these rates is measured for decisions or world code.
- The point about ported queries gets stronger. The G6 plan has 0.075 route searches a tick at 4.6 us or more on the device: **2.8 ms a tick at 8,192 worlds, against 7.8 ms for the
  whole tick on 16 threads.** One 2% item, ported, would cap everything at 2.8x.

### 10.2 A better race, measured on the dumps (`tiestop.py`)
| Rule | Rollouts a decision | Waits | Gain over IAUS's pick, on fresh streams | Against today |
|---|---|---|---|---|
| Today's shape (4, 8 .. 128, p 0.001) | 1,842 | up to 6 | 2.18 U | |
| Today, ceiling 64 | 1,042 | up to 5 | 1.91 | -0.27 +- 0.11 |
| Today + stop when nobody can beat the pick by 0.3 U | 1,490 | up to 6 | 2.18 | 0.00 |
| 16 on all, stop rule, best 4 to 128 | 573 | 2 | 2.08 | -0.11 +- 0.05 |
| **32 on all, stop rule at 0.3 U, best 4 and the pick to 128** | **854** | **2** | **2.18** | **-0.01 +- 0.02** |

**2.2 times fewer rollouts and up to a third of the waiting, for the same quality.** This is a gain on the CPU as well, this week. It is also marth's idea in its right form: about 20 options x 32
streams, then 5 x 96, is about 1,000 rollouts in two waves.
Limits: 142 order decisions, one fight a class, and my replay leaves out the pair rule for twins, so today's true cost is somewhat lower. `oracle_replay.py` must confirm it with the real race, on
action races too.

### 10.3 The sight table, measured (`sight.cpp`)
Random triangle pairs up to 3,000 units apart, 24 sampled lines each, on 12 extracted places and 2 fixtures: **"ask" is 14 to 33% of the pairs** outdoors and in
real interiors, 8 to 9% in the fixtures. The table answers the rest: 3 to 7 times fewer rays, with no memo and no contention. (24 samples do not prove "always". A build would test the
corners and widen the margin.)

### 10.4 The walk depth
Their serial depth, 45,000 to 466,000 ticks a fight in 5.6 requests a decision, falls to about 0.4 of that with two waits. At 0.5 to 1 ms a tick a long fight takes two to three minutes. My
"one to three minutes" holds.

## 11. Where I agree

- **Items, not fights, one kind at a time.** The native plan measured what I argued from Madrona: a fight a lane is worth 1.4 to 2.7 host threads, an item a lane 8 to 90. G5c's own table says the same.
  Two roads, one answer: **the G6 plan's 4,000-line world in one lane a slot must not be built.** Dropping it was right.
- The score of a candidate and the checks are the first items. Rays sorted by kind. Spot and exit tables per place.
- **Tuner first, oracle second,** on one engine.
- Many fights in flight, and never fewer than thousands of live rollouts.
- Finalists on fresh streams. The false reject rate measured on null tables. Both are good and rare practice.
- The recorded corpora, the plants, the scalar-load check, the launch limit, the loud refusal at a bound. This is better test work than most GPU projects have. It found a compiler bug.

## 12. Where the plans are wrong

**A. "State on the host, items on the card" (native plan, phase A) is a detour.** Its own table gives 1.2 / 1.6 / 2.1x with the card 85 to 95% idle. The host's share decides it, not the card: at 48% on
the host the limit is 2.1x whatever is done. It needs G7a, N1, N2, N3, N4, G7b and N6, about seven reviewed slices, and phase B then throws most of it away (cohorts, feeder, answer
table, inline fallback). The race rule (10.2) plus tables on the CPU gives more than phase A in days. **Skip phase A. Go to state on the card.**

**B. W0 is last and should be first.** The array form of the world is the only road to 4x and up, and the plan calls it unmeasured. It must be the next thing measured, with P1, before N2.

**C. N2 changes the DLL's movement pass for the simulator's sake.** Plan / Item / Fold with "pending", units entered twice, and answers looked up by all arguments is a coroutine written by hand inside shipped
code. It serves only phase A with bit identity. Leave the DLL's pass alone. The card gets its own staged pass that calls the same score and rule functions.

**D. "Bit identity costs no speed" measured the wrong price.** Contraction is free here, I agree, and I drop my "10 to 20%". The price is structural: identity is the reason the gather flood stays a heap search (8 to 13 threads), routes stay
on the host, the state stays on the host and budgets run in rounds. Phase A against phase B IS the price: 1.6x against 4x.

**E. "Gather floods depend on the member's exact position, so they are shared only by exact key" is wrong.** Only the first step does. The rest is a lookup in the all-pairs table: three
additions and a minimum a triangle, within 0.063 units of the heap (M8). That is 2,100 host threads instead of 8 to 13, and it also removes the exit floods and most routes.

**F. The wide oracle spends its width on options. The noise says streams.** 60 to 120 options on 8 to 16 streams: in the quarter of decisions that matter (paired spread 35 U) one option's standard error at 12
streams is 10 U. The best of 100 equal options then looks 25 U better than it is, so the eight finalists are mostly luck. Fresh streams make the label honest. They do not bring back the good
option that was dropped. And it costs 2.4 times the rollouts. **Order: first the narrow two-wave race (half the cost). Then widen (action x place, two steps), only in decisions the first wave
shows to be open, and with 32 or more streams.**

**G. Nobody aims at the biggest waste.** The first plan found that 84 to 97% of the order rollouts sit in races that end tied, and offered a stop rule. It was limited to screening stages. On the same dumps the
stop at 0.3 U loses nothing (10.2). This is not "fewer tries for the oracle": it stops only when no option can still be shown better than IAUS's pick by a tie's width.

**H. "The card's ceiling is 60 to 90 host threads" is the ceiling of that code, not of the card.** Those items read a 4.6 KB picture through views. A dense 17-body pair pass reached 750 scalar threads here (M9; perhaps 150
to 250 against good vector code). So do not size the plan to 6 to 9x as a law. I also do not promise more: real decision code is not a pair pass.

**I. Memory a lane.** 0.67 MB a lane (native plan) and 110 KB to 1 MB a slot (G6 plan) come from keeping each lane's work lists for ever. Work lists belong to the stage (section 3). G5c saw that 32 copies of the SAME window reach only 2x, so
divergence is not the main cost: memory traffic and serial reading are.

**J. Toolchain.** The plans stay on hipcc 5.7 with a workaround and a detector. Good as a bridge. One day to try ROCm 7.2 is overdue.

## 13. What to change now

| Work | Do |
|---|---|
| G5c | **finish and merge.** It is nearly done, and it leaves the corpora and the checker. Add nothing to it |
| G6n | merge: the decision as kernel text is what P1 cuts |
| G7a (math study) | keep, now cheap. The shared leaf functions should be the portable ones on both sides |
| N1 recorder, P1 | keep. Record S5-F-sized windows and boards |
| N2, N3, N4, N6 | **do not start** |
| W0 | **start next,** larger: timers, target choice, movement step, and one event family |
| New: race rule | replay with `oracle_replay.py` on action races, then the ruling below |
| New: walk, exit and sight tables | in the CPU sim first |
| O2 | after the two-wave race, options widened only where a decision is open |

**The shortest road, replacing section 9:**
1. *This week, CPU:* two-wave race with the stop rule (oracle 2.2x). Walk and exit tables behind a switch, fight statistics compared.
2. *Same week, card:* ROCm 7.2 check. **P1** (score, a candidate a lane) and **W0**. *These two numbers replace every estimate above.* If the blend of both is under 20 host threads, tell marth the card gives 2x at best.
3. The batch world on tables, state on the card, host build first: three to five weeks.
4. **T1: tuner fights on it.** Checked against the CPU sim by statistics. First real speed-up.
5. The oracle on the same engine: copy the root, force the option, the two-wave race on the host, 50 or more fights in flight.
6. Finalists and claimed gaps replayed by the CPU with the DLL's code. Always.

**The S5-F check** (34,000 CPU hours, 89 days on this machine by the first plan): the race rule alone: about 40 days. With the card at 4.5x as well: **about 9 days, range 5 to 20.**

## 14. Decisions that are marth's

1. **Form.** (a, recommended) Fight state lives on the card, a new batch world, measured by P1 and W0 first. (b) The native plan's phase A first: sooner by some weeks, 1.6x, mostly thrown away later. (c) Stay on the CPU
   with the new race and tables: about 2 to 3x for the oracle, nearly free.
2. **Bit identity between card and CPU sim.** (a, recommended) Drop it for the simulator. Shared rule functions stay bit-tested, fights are compared by statistics with limits fixed beforehand, and the CPU with the DLL's code has the last
   word on every accepted table or gap. The DLL is untouched. (b) Keep it: simplest proof, but it holds the design at about 1.6x.
3. **Stop rule in the oracle's own races** (today allowed in screening only). (a, recommended) Allow it: stop when no option can still be shown 0.3 U better than IAUS's pick. No measurable loss on 142 decisions,
   half the cost. (b) Keep every race to 128 streams.
4. **What 1,000 at once is spent on.** (a, recommended) About 20 options x 32 streams, then the best few to 128, and more options only where the first wave leaves the decision open. (b) 60 to 120 options at once on 8 to 16 streams:
   2.4 times the cost, and mostly luck in the decisions that matter.

## 15. Not verified
- No decision, movement or world code was run in table form on the card. P1 and W0 decide the range. Sections 8 and 10.1 are estimates.
- The race results rest on 142 order decisions from four fights.
- The walk table was tested on a made-up mesh with no doors. Doors, large walkers and preferred-floor costs are argued, not run.
- ROCm 7.2 on this machine, and whether it fixes the loop-strength bug.
- M3, M4 and M9 compare with a busy host.

# Sources
[1] Shacklett et al., *An Extensible, Data-Oriented Architecture for High-Performance, Many-World Simulation*, SIGGRAPH 2023, tables 1 and 2, sections 6.2 to 6.4. https://madrona-engine.github.io/shacklett_siggraph23.pdf
[2] Laine, Karras, Aila, *Megakernels Considered Harmful*, HPG 2013, table 1, section 4. https://research.nvidia.com/sites/default/files/publications/laine2013hpg_paper.pdf
[3] Makoviychuk et al., *Isaac Gym*, NeurIPS 2021 datasets track. https://arxiv.org/abs/2108.10470 (read through a search summary)
[4] Brax's scaling as reported in search summaries of https://www.research.google/blog/speeding-up-reinforcement-learning-with-a-new-physics-simulation-engine/ and https://arxiv.org/pdf/2211.13742 (not read in full)
[5] Chips and Cheese, *Microbenchmarking AMD's RDNA 3 Graphics Architecture*. https://old.chipsandcheese.com/2023/01/07/microbenchmarking-amds-rdna-3-graphics-architecture/
[6] Koyamada, Nishimori, Ishii, *A Batch Sequential Halving Algorithm without Performance Degradation*, 2024. https://arxiv.org/html/2406.00424v1
[7] AMD ROCm on Linux, system requirements. https://rocm.docs.amd.com/projects/install-on-linux/en/docs-6.4.2/reference/system-requirements.html and the 7.2.1 Radeon release notes, https://www.amd.com/en/resources/support-articles/release-notes/RN-AMDGPU-LINUX-ROCM-7-2-1.html (through a search summary)
