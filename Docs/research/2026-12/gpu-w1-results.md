# GPU slice W1: the slow spots, second round (2026-12-21)

Branch `feat/gpu-w1` (from `feat/gpu-w0` 47154307). Benches in `tools/gpu/w1/` (README there). Card RX 7700 XT (gfx1101), ROCm 7.2.4, `-mllvm -disable-lsr`, smemcheck
passed on every binary, every device run under the guard (`tools/gpu/w0/guard.sh` plus `Guard::Ok()` before each launch group). Host timings are CPU time on one thread,
`taskset -c 0-7 nice -n 19`, on a machine loaded by two acceptance runs. Outputs: `_tuning/gpu-plan/w1/out/`.

## CORRECTIONS FROM THE REVIEW (2026-12-21, `_agentlogs/mfo/review-gpu-w0-w1.md`): these win over the text below

- **F1. The dense decision covers neither production workload yet.** The 16,384 boards were recorded without `--consumables on --kits any`, which the tune always passes. On
  boards with the tune's flags the dense form refuses all 6,000; with the refusal lifted 2,468 candidates are missing (buff potions, drinks) and 218 picks differ. On strict boards it
  refuses 5,973 of 6,000 (`moveAsk`); its scores there are right (89,845, 0 wrong), but the move-only heal list and the ranked list of the movement pass are missing. The posture layer is
  absent too. 134 ns stands for the boards it was measured on; complete it is a guess of about 160 ns (134 to 250). It is NOT usable in the CPU sim yet.
- **F2. About 64% of the strict tick's middle (181 of 284 ns) is assumed or scaled:** rest of `StepWorld` 75, window Open / Place / Paths / Asks / Close 64, window rays and floods
  about 16, tallies 16 of 18, snapshot rays 10. The reviewer's strict oracle speed at 75% duty over 16 threads: **1.0 / 2.2 / 3.5** against today's text and 0.6 / 1.3 / 2.1 against an
  improved CPU text. Plan with these, not with section E's 1.7 / 3.1 / 4.8.
- **F3. The 384-candidate cap is the DLL's** (`native/iaus/Core.h:90`, `iIausMaxCandidates`), so the dense form must apply it exactly; the review lists the steps.
- **F4. The snapshot bench is handed part of its work** (running decision id, cooldown masks and slots, potion fields) and leaves out sight, light, estimates and WillWork: complete it is
  about 60 to 170 ns, not 17.7.
- **F5. "Against the improved text" rows are ceilings:** they leave out W0's own CPU gain on the world step and any window gain.

## The answer

- **The decision target is met, and the stretch too.** A decision mix now costs **134 ns** on the card (W0: about 1,650), **200 to 210 ns** for a board with a spell book
  of 16 or more (target 800, stretch 400), **59 to 65 ns** under 16 spells. 0 picks and 0 tries unlike the host's dense text, scores within 8.2e-7 of the sim's own text.
- **The method was not a faster kernel, it was a different shape.** What W0 timed was the sim's Generate and scorer moved to the card: private arrays, a lane a board, memory
  traffic. The dense form is a wave a board over tables built once a fight (the kit), once a profile (resolved curves) and once a snapshot (board and actor rows), with
  considerations as columns, a cheap cut on a bound and the top few by partial selection.
- **The same text on one host thread is 6.6x faster than today's** (4.6 us against 30.3 us a decision). That is usable on the CPU now, with scores equal to 8.2e-7.
- **Snapshot as dense pairs:** 17.7 ns a decision on the card, 406 to 470 ns on one host thread, against 10.2 us in the sim (its sight rays not included in either dense
  form: they are a sight table on the card).
- **Movement window, Generate's points stage as table rows with the real score:** 523 ns a window on the card against 11.5 us on one host thread. 0 of 9,150 units unlike.
- **The re-added tick, middle estimate:** tuner **5.5x** over 16 host threads of today's text at full duty, **4.0x** at 75%. Strict / oracle **4.3x**, 3.1x at 75%. Against
  the host given the improved text, 2.6x and 2.6x (full duty). Section E.
- **The next bottleneck** is what is still unmeasured: the parts of `StepWorld` W0's slice left out other than tallies and bursts (about 3.0 us of host text a tick), and the
  movement window's Open, Place and Close (28.6 us of 50.5 a window on the host).

## A. Slow spots, before and after

| Slow spot | Method before | Method after | ns before | ns after | Difference in answers |
|---|---|---|---|---|---|
| Decision (Generate + score + pick), mix | sim text, a lane a board, private arrays (W0 P1) | dense phases, a wave a board, kit / profile / row tables | 1,625 to 1,650 (card) | **134** (card) | 0 picks, 0 tries unlike the host dense text. Against the sim: 79 of 16,384 picks, all on boards past the sim's 384-candidate cap (the dense form has none) |
| Decision, 16+ spells | as above | as above | about 3,600 (card) | **200 to 210** | as above |
| Decision on the host | sim text, one thread | the same dense text, one thread | 30,300 | **4,600** (6,000 with a book, 490 without) | scores within 8.2e-7 relative, 244,765 compared: 0 wrong, missing or extra |
| Snapshot | `MakeSnapshot`, host | (decider x body) pairs over world columns | 10,239 a call (host) | **17.7** (card), 406 to 470 (host) | 16,381 of 16,384 boards equal Prep's rows (3 are a bench limit, below). Decision on the card's snapshot: 0 picks unlike |
| Movement window: points, kind score, first few | `UnitGenerate` first half, serial | a wave a gen unit over the gather rows, points in registers, rank by counting | 11,483 a window (host), 6,475 (card, a lane a window) | **523** a window (card) | 0 of 9,150 units unlike (digest of the kept list and its count) |
| Tallies (subset) | `StepWorld` end + `PlaystyleTally`, host | a lane a world | 41 a world-tick (host bench) | **1.8** | 0 unlike past 1e-6 relative (4,378 not bit-alike: the card's square root) |
| `SampleBursts` | host loop over vectors | a lane a body, a ring of 32 | 820 a world-pump (host bench) | **20.5** | 0 unlike |

Every bench has a planted defect that the comparison saw: decision (small areas zeroed) 20 and 50 picks unlike, snapshot (sight 2 zeroed) 5,018 boards and 1,162 picks
unlike, window (first gather row skipped) 1,156 of 4,701 units unlike, bursts (0.4 s window) 10,492 reads unlike.

## B. The decision (step 1)

### What W0's time was

P1 with native `pow` and `exp` (np/p1_7) gave 1,612 to 1,631 ns, unchanged, so the arithmetic was not the cost. Private memory and the lane-a-board shape were: a few
hundred candidates of 100+ bytes each in scratch, read back several times, one lane walking a book while 31 lanes wait.

### The dense form

One wave a board, working memory in LDS (5,104 bytes). Phases, cumulative on 16+ spell boards: facts 18 ns, targets 26, swings and singles 36, members and heals 63, the
yard 80, offense 135, the cut, pick and lights to the total of **210**. Kernel: 112 bytes private, 248 VGPRs.

### The leads, tested

| Lead | Result |
|---|---|
| (a) tables built once (kit a fight, profile a weighting, rows a snapshot) | **the main win.** The book becomes a kit row read by every lane, the curves resolved terms (curve plus weight) |
| (b) two passes, a bound then the full score | **works.** The cut on a cheap bound keeps the list short. Trap: the running decision must never be cut (about 100 picks moved when it was) |
| (c) no private arrays, considerations as columns, kinds as phases | **works.** Kinds are phases of one kernel, not separate kernels: separate kernels would re-read the board |
| (d) curves as tables | not needed: native `exp2` / `log2` on resolved terms are cheap. Doubles everywhere (W1_PORT) cost only 4% |
| (e) top-k by partial selection | works (part of the pick) |
| (f) sibling rollouts sharing the board | **not tested** |
| (g) recompute only what an event changed | **not tested** |
| list size | 1,024 gives 196 ns (occupancy), 192 the same as 256. `waves_per_eu` had no effect |

### Wall clock

Kernel time is what the table gives. By the wall clock, 4 s on end, the queued launches (groups of up to 128, each checked under 20 ms) give 205 ns a decision mix at full
duty (card busy 62%, the host loaded). Rerun at the end on the under-16 boards: 88 ns at duty 1, 95 ns at duty 0.75 (kernel 59), card busy 62 to 68%, hotspot at most
78 C, power up to 192 W in bursts. No launch was refused. The earlier 0.75 run that refused a 41 ms launch used the old synchronous loop.

## C. Snapshot and movement window (steps 2 and 3)

### Snapshot

The sim's profile (`MakeSnapshot` scopes added in a private copy under `_tuning/gpu-plan/w1/sim`, not committed. Nested scopes inflate, so these are shares): the body loop
is about 27% of a snapshot and nearly all of it is the pair sight check (`SnapSees`, 3.2 a snapshot, a ray each). The book copy is 8%, light, picks and will 2 to 3% each.

The dense form classifies with the chase cap, orders self, allies and foes by body slot as the sim walks `F.b` and writes the decision's rows straight away. Sight comes in as
a 2-bit column (a sight table on the card, the rays on the host). Card 17.7 ns a decision (61 VGPRs, 128 bytes private). The 3 boards not matched need a 12th body slot for a
summon the snapshot does not list (the bench has 11 free). That is a bench limit, not a snapshot difference.

### Movement window

The reference is slice G5c's tape (`native-plan/windows.bin`, 2,000 strict windows) and its kernel text, brought to the Generate stage on host and card by the same text
(0 states unlike at that stage). Then per gen unit: the serial text (`KMovePass.h` `UnitGenerate` first half, copied verbatim) against the dense one, compared by a digest.

| 2,000 windows, 9,150 units (4.6 a window), 152 gather rows and 39 kept points a unit | ns a window |
|---|---|
| host, serial, one thread | 11,483 |
| card, serial, a lane a window | 6,475 |
| card, dense, a wave a unit (longest launch 0.86 ms) | **523** |

Not dense yet, all host text inside a window: Open 12.3 us, the floods 8.6 (a walk-table row in W0: 62 ns), Generate's ray checks 13.4 a window (sight table or W0's
flat ray, 13 to 24 ns each), Place 8.5, Paths 1.6, Asks 1.4, Close 4.8.

## D. StepWorld beyond W0's slice (step 4)

Profile of the v4 world (tuner) and the strict road, ns a world-tick, shares only (nested scopes inflate absolute numbers):

| Part | tuner | strict | In W0's slice? |
|---|---|---|---|
| Brains (engine brain: route, step, plan, rays) | 4,039 | 3,804 | mostly yes |
| Movement step (windows, `MoveStep`) | 4 | 3,549 | no (section C) |
| Tallies (time-integrated + `PlaystyleTally`) | 415 | 415 | **no, timed** |
| `SampleBursts` | 255 | 258 | **no, timed** |
| Body loop (downs, timers, claims, releases) | 229 | 132 | partly |
| Env step | 49 | 0 | no |
| Commands, detection, streams, late spawns | 21, 15, 10, 7 | 0 | no |
| Shots, areas, hazards, strict feet | 0 to 2 | 0 | no |

The two largest left-out parts were timed (section A). The tally bench covers the tallies W0's slice could hold (positions, contact, target distance, pressure, health and
resources), which is about a tenth of the real text (41 ns against 415). The burst bench is the real text on rings drawn by a stated rule (Poisson 6 samples over 8 s),
and its host time (820 ns a pump, about 205 a tick) matches the sim's 255.

## E. The re-added tick (step 5)

Card at 32,768 worlds, ns a world-tick. 0.235 decisions and 0.067 movement windows a tick (W0).

| Part | low | middle | high | Basis |
|---|---|---|---|---|
| World step: W0's slice | 25 | 25 | 25 | measured (W0) |
| Tallies | 18 | 18 | 10 | 1.8 measured on a tenth of the text, **scaled** |
| Bursts | 5 | 5 | 5 | measured (20.5 a pump) |
| The rest left out of the slice (3.0 us host) | 150 (20x) | 75 (40x) | 38 (80x) | **assumed** |
| Decision | 48 | 31 | 21 | low: wall clock (205 ns), middle: kernel (134 ns) **measured**, high **assumes** leads (f) and (g) give 1.5x |
| Snapshot | 22 | 14 | 5 | 17.7 measured, plus 3.2 rays at 24 / 13 ns (low / middle), a sight-table read (high) |
| **Tuner tick** | **268** | **168** | **104** | |
| Movement windows | 248 | 116 | 79 | points 523 **measured**, ray checks from single items, Open / Place / Paths / Asks / Close (28.6 us host) at 10x / 30x / 60x **assumed** |
| **Strict tick** | **516** | **284** | **183** | |

The host side, both ways (16 threads, W0's tick times divided by 16):

| Host, a tick | one thread | 16 threads |
|---|---|---|
| Tuner, today's text | 14.7 us | 919 ns |
| Tuner, improved text (dense decision and dense snapshot, sight still rays) | 7.0 us | 435 ns |
| Strict, today's text | 19.4 us | 1,213 ns |
| Strict, improved text | 11.7 us | 729 ns |

| Speed of the card over 16 host threads | low | middle | high |
|---|---|---|---|
| **Tuner, full duty, against today's text** | 3.4 | **5.5** | 8.8 |
| Tuner, 75% duty, against today's text | 2.5 | **4.0** | 6.4 |
| Tuner, full duty, against the improved text | 1.6 | **2.6** | 4.2 |
| Tuner, 75% duty, against the improved text | 1.2 | **1.9** | 3.1 |
| **Oracle (strict), pooled, full duty, against today's text** | 2.4 | **4.3** | 6.6 |
| Oracle, 75% duty, against today's text | 1.7 | **3.1** | 4.8 |
| Oracle, full duty, against the improved text | 1.4 | **2.6** | 4.0 |
| Oracle, 75% duty, against the improved text | 1.0 | **1.9** | 2.9 |

75% duty is W0's measured factor (20.3 / 27.8 M world-ticks a second). The oracle uses the strict tick, as in W0. The CPU working at the same time as the card adds one
(in the units of each row), less what it spends feeding the card, which these benches put at well under a thread.

**Unmeasured:** the rest of `StepWorld` left out of the slice, the real tally text, the window's Open, Place, Paths, Asks and Close as card stages, the snapshot's sight read
from a table, how the parts behave together in one tick, leads (f) and (g), and the host on a quiet machine. The improved host text is an estimate from its parts: the
dense decision and snapshot were timed on recorded boards, not inside the sim.

### The CPU gains available today

| Method | Gain on its part | Gain on the tick |
|---|---|---|
| Dense decision (kit, profile and row tables, cut on a bound, partial top-k) | 6.6x (30.3 us to 4.6) | tuner 14.7 us to 8.6 |
| Dense snapshot (pairs, no book copy, rows written once) | about 3.3x with its rays (10.2 us to about 3.1), 25x without | to about 7.0 us |
| Both | | **about 2.1x** tuner, 1.7x strict |

Both keep scores to 8.2e-7 relative, not bit identity. marth's ruling (close match, the CPU confirms) allows that for the tune. Picks differ only where the sim's own
384-candidate cap cuts the list. That cap is the DLL's own (`native/iaus/Core.h:90`), so the dense text has to apply it before it is used (correction F3).

### Which split is fastest if the card falls short

Not needed for the decision: it reached the target. If the unmeasured parts come in at the low column, the fastest whole is everything on the card but the window's Open and
Place, which stay host work queued to the card in batches (they are rare, 0.067 a tick, and the host gives 50 us each), with the 16 threads running their own fights on the
improved text at the same time.

### The next bottleneck

In the middle column of the tuner tick, 75 of 168 ns is the assumed part of `StepWorld` left out of W0's slice. In the strict tick, the window's Open, Place and Close
are the largest single item. Those two are where the next measurement goes.

## Rule breaks

None. One removal line in a build script was refused by the safety check and dropped (not run). The sim's profile copy is outside git, under `_tuning/gpu-plan/w1/sim`.
