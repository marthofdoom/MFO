# GPU W0: the device tests before the batch world (2026-12-21)

Bench: `tools/gpu/w0/`. Branch `feat/gpu-w0`. Card RX 7700 XT (gfx1101), host Ryzen 7 5800X. Raw output: `_tuning/gpu-plan/w0/out/`.

## The answer

1. **The world step suits the card, the decision as we have it does not.** The step slice runs at 25 ns a world-tick at 32,768 worlds: 2.3x sixteen host threads running the same improved text,
   3.9x sixteen threads running the CPU's present method. The decision (generate, score, pick) in item form is worth only about **1.15x** sixteen threads, and it is half of the real tick.
2. **Combined, over 16 host threads at full duty: low 1.1x, middle 2.4x, high 5x** (tuner fights). Low is what is measured today plus poor rates for the unmeasured parts. Middle needs
   the decision text rewritten without private memory. The architect's "4 to 6 likely" is now the high end.
3. **Full duty is not usable.** At 100% the bench's guard stopped the card after 89 seconds at 86 C hotspot, at only about 140 W. 75% duty settles at 76 C and gives 73% of the speed.
   At 75% the combined range is 0.8x / 1.7x / 3.6x.
4. **The next bottleneck is the decision, then the snapshot (never measured on the card).** Do those two before the batch world is built. If the decision cannot be brought from
   1,650 to about 800 ns, the whole move is worth less than 2x at a gentle setting.
5. Half of what makes the slice fast also works on the CPU: the same tables and flat rows took the host's slice from 1,508 to 883 ns.

**How "16 host threads" is counted.** The machine was loaded by other runs all day (load 38 to 67), so wall time on 16 threads measures the load. With every hardware thread busy, CPU time a tick is what one
thread costs at full load, and that divided by 16 is what the processor delivers. Every "over 16" here is that. Wall-clock figures would look 3 to 5 times kinder to the card and are wrong.
The host timings were taken twice, about 14 minutes apart, at load 62 and 44, and agreed within 3%. **No quiet-machine run was possible.**

## A. Toolchain

ROCm 7.2.4 (AMD's own packages, signature and hashes checked) runs from `_tools/rocm-7.2.4` with no sudo, no driver or system change, and sees gfx1101.

| movecheck of slice G5c, 2,042 windows | hipcc 5.7 | 7.2.4 |
|---|---|---|
| compile, CPU seconds (`-disable-lsr`) | 90.1 | 48.3 |
| ns a window at 1,024 lanes | 152,000 | 103,300 |
| windows unlike the host's, with `-disable-lsr` | 0 | 0 |
| windows unlike the host's, default flags | **1,432** | **1,432** |
| misaligned scalar load in the code, default flags | yes | yes |

**The miscompile is still there. Keep `-mllvm -disable-lsr` and the `smemcheck.sh` gate.** Use 7.2.4: compiles in half the time, big kernels run 1.5x faster. On P1 it was slightly slower (1,647 against 1,523 ns).
64-wide waves are worse for this work: W0 37 against 25 ns, P1 8% slower.

## B. A decision as items

16,384 decisions recorded from the sim (7 classes, 3 seeds). The host text gives the sim's recorded answer on all of them. 44 candidates each on average. Two populations: 58% have no spell book (5 candidates), the rest about 100.

| Boards | card, ns a decision | x one host thread | no-book boards, ns | x one thread |
|---|---|---|---|---|
| 1,024 | 4,464 | 6.8 | 805 | 5.3 |
| 4,096 | 2,179 | 13.9 | 253 | 17 |
| 16,384 | 1,647 | 18.4 | 189 | 22.7 |
| 32,768 | 1,625 | 18.6 | 185 | 23.2 |
| 65,536 | 1,625 | 18.6 | 182 | 23.5 |

One host thread: 26 to 31 us (loaded). A sixteenth of 30.3 us is 1.9 us, so the card is worth 1.15x the processor here. One board a lane (the megakernel) takes 26 to 48 us: slower than one host thread.

Differences: 6 of 16,384 picks, all on boards above the candidate cap of about 400, where the item form's gaps move the cut. Scores differ by at most 9.5e-7. The number of ranked rows differs by design (top-k cut before the sort).
Not in P1: the snapshot, posture choice, the move-only and blocked-area lists, the movement pass.

## C. The world as stages

1,618 recorded fight starts, 11 places (52 to 4,783 triangles), 4.8 bodies a fight. State is on the card for the whole run. **Host and card agree bit for bit: 4,096 worlds x 2,400 ticks, 11,626 fights, no world differs.**
(They did not at first. The comparison found two real mistakes: the list of the living was stale after a world was refilled, and a dead man's arrow landed on one side only.)

| Worlds | CPU's methods on the card, ns a world-tick | card's own forms, ns | over 16 threads, same text (56 ns) | over 16 threads, CPU's methods (97 ns) |
|---|---|---|---|---|
| 1,024 | 469 | 247 | 0.23 | 0.39 |
| 4,096 | 151 | 85 | 0.66 | 1.1 |
| 8,192 | 85 | 50 | 1.1 | 1.9 |
| 16,384 | 55 | 31 | 1.8 | 3.1 |
| **32,768** | 46.5 | **24.7** | **2.3** | **3.9** |
| 65,536 | 40.9 | 21.6 | 2.6 | 4.5 |

One host thread, CPU time: 1,508 ns (CPU's methods), 883 ns (improved forms). 4,000 bytes a world, 12.2 launches a tick, 0.81 ms a tick at 32,768 worlds.

**How much of the real tick this is** (profile of the same workload, CPU time a tick from two run lengths, load 63):

| Part of the real tick | tuner run, us | strict positions, us | measured on the card? |
|---|---|---|---|
| `StepWorld` without movement windows | 5.2 (35%) | 5.2 (27%) | **same kinds of work, about 1.5 us worth.** The other 3.7 us are parts left out (README) and lookups that tables remove |
| snapshot | 2.35 (16%) | 2.5 (13%) | **no** |
| generate, score, pick | 7.2 (49%) | 7.3 (37%) | yes (B), minus the lists named above |
| movement windows | none | 4.5 (23%) | only single items (native plan 1.3) and the spot scan below |
| **sum** | **14.7** | **19.4** | |

So the slice stands for about a tenth of the real tick's host time directly and a third by kind. Followers use the engine's brain in it, so its fights (50% won, 21 s) are not the sim's fights: the slice is compared with its own host text, not with the sim.

## E. The slow spots, one by one

### E1. Ranking on the card (32,768 worlds, sum of stages 27.4 ns)

| Rank | Stage | ns a world-tick | Share | Items a tick | ns an item | What holds it back |
|---|---|---|---|---|---|---|
| 1 | sight rays | 4.8 | 18% | 7,700 | 20 (4.8 when 65,536 come at once) | too few items and the longest lane: the launch takes 0.12 ms at 1,024 worlds and 0.19 ms at 32,768 |
| 2 | step | 3.6 | 13% | 23,200 | 5 | divergence: slide, circle and yield are rare branches |
| 3 | away pick | 3.6 | 13% | 1,200 | 100 | too few items |
| 4 | brain | 3.4 | 12% | 38,600 | 2.8 | divergence (melee, bow and caster in one wave) |
| 5 | hits due, landing shots | 2.9 | 11% | 2,600 | 34 | a few lanes with a ray inside a cheap kernel |
| 6 | upkeep | 2.6 | 10% | every row | 0.8 | memory: it touches the most columns |
| 7 | sense | 2.5 | 9% | 39,000 | 2.1 | pair loop over the fight's bodies |
| 8 | gather | 1.2 | 4% | 9,300 | 4 | |
| 9 | next corner | 1.1 | 4% | 2,500 | 15 | too few items |
| 10 | commit, end, clears | 1.6 | 6% | | | launches |

Below 8,192 worlds one thing binds everything: a launch lasts as long as its longest lane, whatever the number of worlds.

### E2. Slow spot, CPU method, card method

Single items (65,536 real pairs from the recorded fights, all at once):

| Spot | CPU's method | Card's method | card ns before | after | Host one thread before / after | Answers |
|---|---|---|---|---|---|---|
| Route | A* with heap and funnel | walk table, pull the string through the next edges | 2,163 | **2.1** (next corner), 13 (whole route) | 3,346 / 177 (854 whole) | length 0.998 of the search on average, p99 1.20, always found |
| Sight | three rays, one after the other | one walk over the cells for all three, rows laid side by side | 9.3 | **4.8** | 1,030 / 800 | identical |
| Straight walk | mesh rows through indexes | one flat row a triangle | 0.9 | **0.6** | 237 / 163 | identical |
| Spots a member can reach | gather flood (1,175 ns, native plan) + filter and sort (7,400 ns host) | one pass over the walk table's row, best eight kept | 1,175 + | **62** | 16,800 / 2,107 | a stand-in score: shows the cost, not the final choice |

Inside the tick (32,768 worlds):

| Slow spot | CPU's method today | Card's method | before | after | share after | Answer against the host | What the real sim needs |
|---|---|---|---|---|---|---|---|
| Sight in the brain (with sense) | rays for every fighter every tick | 3-state table, last ray kept while nobody moved, queue, flat ray | 14.8 | 7.6 | 28% | table wrong on 0.34% of the pairs it decides | a sight table a place and door state (2 bits a pair: 20 MB for the 11 places) |
| Away pick | nine walks and their rays in one lane | exit table: 16 directions a triangle, read not walked | 12.6 | 3.6 | 13% | another choice of spot at times. Fights: won 49.96 against 49.81%, 21.28 against 21.19 s, damage within 0.3% | exit table (64 bytes a triangle) |
| Step | walk line over the mesh | stays in one triangle: height only. Otherwise the flat walk | 4.6 | 3.6 | 13% | identical | flat rows |
| Hits and landings | rays and walks | flat ray, flat walk, sight table | 3.7 | 2.9 | 11% | as sight | the same tables |
| Gather | every attacker of every victim | a mask of who did something, a world | 2.9 | 1.2 | 4% | identical | event rows in the attacker |
| Next corner | descent, three distances a hop | two bits a pair: which edge next | 2.2 | 1.1 | 4% | 2 of 65,536 differ | 2-bit table beside the walk table |
| Upkeep, brain, sense, rest | | lists of the living | 8.3 | 7.3 | 27% | identical | |
| **Tick** | | | **49.1** | **27.4** | | | |
| Decision: pick | full sort, then cut | the k-th score first, then sort | 670 a decision | 224 | | picks as in B | |
| Decision: spells of the yardstick | loop in the board's lane | one item a (spell, foe) | 597 | 323 + 340 | | no gain | leave it out |

Building the sight tables with the flat ray took 80 s on the card against 197 s before (same tables, once a place). The walk tables take 3 s on 8 host threads.

### E3. Two traps worth more than any algorithm

- **An array or a pointer to a local inside a kernel lives in memory, not in registers.** One such line in the walk made brain and step three times slower (3.7 to 11 ns). `scratch.sh` prints it for every kernel. In W0 only the kernels that cast rays still have any (ray and away 400 bytes, hits and landings 1,568: that one should lose its rays to the queue). **P1's kernels carry 2,000 to 4,300 bytes and 184 registers a lane.** That is the best explanation we have for the decision's poor rate, and it is not yet proven: a compiler switch did not remove it, so it takes a rewrite.
- **Packing the work into full waves is slower while there are few items.** At 1,024 to 16,384 worlds the ray queue lost to rays scattered over all lanes. The card has room for about 1,700 waves, so with few items give each its own: one item in every four lanes gained 10 to 13% up to 8,192 worlds and nothing at 65,536.

### E4. Rays shared between sibling rollouts

640 siblings of one root, five roots. In the first two seconds after the fork, 99% of the rays of a tick repeat another sibling's question. After four to eight seconds that is 0 to 99%, by fight. **But the triangle pairs stay few: 3 to 86 a tick for up to 1,290 rays.** So a finer table for the "ask" pairs of one root beats sorting rays for duplicates.

### E5. What belongs on the CPU

| Spot | Why | Hand-off |
|---|---|---|
| Path search with avoid sets | card 2,163 ns, a sixteenth of the host's 3,346 is 209 | 0.04 ms there and back for up to 64 KB, 0.11 ms for 1 MB: 5 to 14% of a tick at 32,768 worlds. Only for rare questions, answered a tick late |
| Mesh floods | 8 to 13x one thread (native plan), less than the processor | the same. Use the walk table's row instead |
| Walk tables | 3 s once | 22 to 190 MB once: 2 to 7 ms a 64 MB |
| A whole decision or window in one lane | slower than one thread | never |
| Worlds that overflow a fixed list | rare, irregular | replay on the CPU, as ruling 2 wants anyway |

### E6. The next bottleneck

With the slice's best forms the real tick on the card would be about (a) decision 380 to 450 ns, (b) snapshot 40 to 200 ns, unmeasured, (c) the step 50 to 210 ns, (d) windows 75 to 450 ns under strict positions. **The decision is half or more of it in every case but the high one.**

**Left for the next agent, in this order:** (1) one card-native Generate for the spell candidates: a lane reads only the fields it needs, no local lists, no 232-byte context copy, target 800 ns a decision; (2) the snapshot as dense (viewer, actor) pairs over the tables, never timed; (3) the movement window on table rows with the real scores; (4) splitting brain and step by kind; (5) state packing, which nothing here asked for: 4 KB a world, and neither size nor bandwidth was the limit.

## D. The combined answer

Per real tick, tuner workload (one thread 14.7 us, so 16 threads deliver a tick every 919 ns) and strict positions (19.4 us, 1,213 ns). Card at 32,768 worlds, about 7,700 decisions a tick.

| Part, ns a tick on the card | low | middle | high | Basis |
|---|---|---|---|---|
| World step: the slice | 25 | 25 | 25 | measured |
| World step: the parts not in the slice (3.7 us host) | 185 (20x) | 93 (40x) | 25 (80x, half of it gone by tables) | **assumed**. The slice itself gets 32 to 36x one thread |
| Decision, 0.235 a tick | 447 | 190 | 95 | low **measured** (1,900 ns at this batch, between two measured sizes). Middle and high **assume** the rewrite gives 2x and 4x |
| Snapshot | 196 (12x) | 78 (30x) | 40 (60x) | **assumed, never measured** |
| **Tuner tick** | **853** | **386** | **185** | |
| Movement windows (strict only) | 450 (10x) | 150 (30x) | 75 (60x) | **assumed** from single items |
| **Strict tick** | **1,303** | **536** | **260** | |

| Over 16 host threads | low | middle | high |
|---|---|---|---|
| **Tuner, full duty** | 1.1 | **2.4** | 5.0 |
| Tuner, 75% duty | 0.8 | **1.7** | 3.6 |
| Tuner, 50% duty | 0.5 | 1.2 | 2.4 |
| **Oracle rollouts, pooled to 16,000 worlds or more, full duty** | 0.9 | **2.3** | 4.7 |
| Oracle, 75% duty | 0.7 | 1.7 | 3.4 |
| Oracle, 50% duty | 0.4 | 1.1 | 2.2 |
| Oracle, one decision at a time (640 worlds) | under 0.3 | | |

The oracle rows use the strict tick, because its fights are strict. Its own savings (tallies skipped in rollouts) are not counted, and neither is the early stop, which helps card and CPU alike. The processor stays free: card and 16 threads together are these numbers plus one.

**Unmeasured:** snapshot, the left-out parts of `StepWorld`, movement windows as a stage, the decision's rewrite, the results tallies, how the parts behave together in one tick, and the host on a quiet machine.

### Duty cycle (16,384 worlds, launches of 0.5 ms a tick, rest every 4 ms, 150 s each)

| Duty | World-ticks a second | Watts | Hotspot | Memory | World-ticks a joule |
|---|---|---|---|---|---|
| 50% | 13.4 M | 74 | 69 C | 70 C | 183,000 |
| **75%** | **20.3 M** | **106** | **76 C** | **76 C** | **192,000** |
| 100% | 27.8 M | about 141 | **stopped at 86 C after 89 s** | 80 C | about 197,000 |

The held rate at 100% (36 ns a world-tick) is about 15% below the best-of-six in C (31 ns): short launches with a wait every 8 ticks.

**Setting to use: 75%.** Work a joule is nearly the same everywhere, so resting costs time and not energy. The power cap is no help: its lowest setting is 189 W and this work draws 141 W at most when held. So there is no command to run for it.
The heat at 141 W suggests a quiet fan curve. That is marth's to look at, and we changed nothing.

### Copies and launches (resizable BAR on)

| | |
|---|---|
| Launch, queued one after another / with a wait | 3 us / 20 us |
| 1 MB up, launch, 1 MB back | 0.11 ms |
| One batch: 16,384 worlds x 4 KB up | 2.4 ms (27 GB/s) |
| 256 MB up / down | 9.6 / 9.7 ms pinned, 10.9 / 11.2 ms pageable |

A tuner batch lives for seconds on the card, so copying is well under 1%.

## How to build the batch world

- **32,768 worlds, never under 16,384.** Fill it with fights of any class and place. The oracle must pool about 50 roots (640 worlds each).
- **State:** one column a field, world fastest, body slot next. A body writes its own row only. A blow is an event in the attacker's row and victims collect them in slot order. This gave bit-equal answers on host and card for free.
- **Luck:** a hash of (fight, tick, body, purpose). No stream to carry, and paired comparisons come free.
- **About 12 stages, one launch each,** queued without reading back. Queue lengths stay on the card. Lists of the living every eighth tick, and a world is refilled only on the tick before. Queues for what is rare and long (rays, away picks, decisions).
- **Per place, once:** walk table, next-edge table, sight table, exit table, flat triangle and wall rows (216 MB for 11 places with the largest at 4,783 triangles).
- **Gates:** private memory 0 in every kernel but the ray's, `-disable-lsr` with `smemcheck`, and the host/card comparison down to the first differing tick. Both sides from one text: it found every mistake in minutes.
- **Order of work:** the decision rewrite and the snapshot first, as single benches on recorded boards. Go on only if the decision reaches 800 ns.

## Faults in the runs, for the record

- The first sight-table build ran 197 s on the card **without the temperature guard**. The guard now stands before every launch. The rebuild (80 s, guarded) ended at 67 C.
- About 160 megakernel launches took 27 to 31 ms, and stage launches at 65,536 boards once took 45 to 58 ms, over the 20 ms rule. Both are now cut into pieces.
- Single stage timings of 7 to 24 ms appear now and then in the logs, mostly on a stage that takes 0.1 ms. Another program used the card at times. The tables use the best of several runs.
- The duty table's heat may include that other program.

**The recorder changes nothing in the sim.** Built with the default flags from main (`ef4aae0f`) and from this branch: the same 584,493 instructions once addresses are removed, and the
same output on seven classes and two seeds, legacy and strict positions. The only difference between the files is a folder name inside a string.
