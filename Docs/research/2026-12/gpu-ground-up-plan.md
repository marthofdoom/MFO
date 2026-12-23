# The GPU simulator from the ground up: what must be computed, the engine, one source of rules, the build

> **OWNER 2026-12-22, after bench B3: "Processor first, card later".** The first base round runs on the processor. W-a to W-c, T1, M1, M2 and O1 are PARKED until the pilot has measured the real times. R1 and the fit on the dense text go on, processor first with the card as a switch. The window server, E0, Q1, Q2 and C1 are dropped. Numbers: `iaus-sim-v4.md` 33.

> **2026-12-22: the oracle check's question is redesigned in `base-master-rounds-plan.md`** (decision 11). E0 and Q1 go, O1 shrinks to a label server, and its review adds a "window server" for the movement windows. Read that plan's head note with this one's sections 5, 7 and 9.

Plan only. No code is in this change. Author: Fable (planner), 2026-12-21, against `origin/main` `319ab486`.
A fresh Opus codes each slice, another Opus reviews it (CLAUDE.md "Fable plans, Opus codes"). Everything here is host-only
(`tools/`). The shipped DLL's behaviour does not change. Where a slice touches `native/iaus/kernel/` it must prove the DLL
bit for bit with `tools/gpu/dllequiv`, as G3 to G6n did.

**Binding:** marth's rulings 1 to 8 and the correction at the top of `gpu-architect-assessment.md`. Where this plan reads a ruling in a
particular way, section 9 says so and asks.

**Labels.** MEASURED = run for this document or quoted from a results file with its path. ASSUMED = a guess that a named bench replaces.
ESTIMATE = arithmetic on the others.

**Input numbers.** `gpu-w0-results.md` and `gpu-w1-results.md` (on `origin/feat/gpu-w1`) were reviewed while this was written
(`_agentlogs/mfo/review-gpu-w0-w1.md`, Opus, verdict "merge after fixes"). **The review wins over both documents and this plan uses its
numbers:** the strict oracle tick on the card at 75% duty is worth **1.0 / 2.2 / 3.5** times sixteen threads of today's text (W1 said
1.7 / 3.1 / 4.8, and about 64% of its middle was assumed). The dense decision (134 ns) was proven only on boards recorded without the
tune's flags and on no strict board, the reviewer's guess for the complete one is about 160 ns (134 to 250). The complete snapshot is
about 60 to 170 ns, not 17.7. W0's world slice holds at 29 ns.

**In a hurry:** section 0, the table in 7, the benches in 5, the decisions in 9.

> **Coordinator notes, 2026-12-21.** (1) Decision 4 is already answered: marth ruled "Two-way, all 16 rows" for S5-F, so the check stays 17 arms (16 residue rows
> and the default) x 2 classes (archer, knight). The 6-arm lines of section 7 do not apply. "16-class check" in earlier notes was a wrong name for it.
> **marth, 2026-12-21, on which classes: "yes we need classless, and all finished classes. The other classes will be run
> as we finish them."** So the check's class list becomes the three classless cells (`melee-off`, `ranged-off`, `mage-off`) first, then every class `Classes::Choosable`
> allows, read from the binary and never a hand list; `ModeSet.h kModeClasses` has no classless cell today and needs them. Every day figure below is for two classes only
> and scales with the list. **marth, 2026-12-21, on round types: "Lets have it design base rounds, and master rounds. the oracle can do so as well. we can stop at
> diminishing returns. then run a master round from that point."** Base = informed, believable play, big gaps only, ends when the gain an hour falls off. Master = continues from
> the base round's saved end point. Every finished class: the three classless cells, archer and knight get all 17 runs in the base check, the others the default run. The
> design is a follow-up section of this plan (Fable, after bench B1 reports). Slices that write checkpoints or provenance must allow for it. **And: "Right we wouldnt want a base tune to never do certain things that a master round would."** A base round is less precise, never narrower: same options,
> orders and fight kinds; a tie is stored as unresolved, not as worse; a coverage gate fails a base table that never does something the oracle does; rare decisive actions get
> fights made for them; the master round also searches away from the base point. **marth, 2026-12-22: "once master is available both rapport and class level slowly skew towards master in iaus choices vs base".** So the game keeps both tables. **How they mix, marth, 2026-12-22: "I would mix them per choice so we dont need more rounds. the higher the in game estimate of skill the more often master gets to choose".** One whole table decides each choice, master with a chance that grows with rapport and class level (no class: rapport only). The weights are never blended, so no level in between needs a round. The roll is made once per choice and holds through the commitment window, not once per tick. **B2's result: sibling merges cover 1.2% of ticks, lever B is dropped (its rows in section 7
> are 1.0).** **D1's result: the whole CPU tick gains only about 1.1x, so slice C1 is not started and P is about 1.1, not 1.66.** (2) W0 and W1 are merged with the review's fixes (main 2be30210). (3) Started: B1 + B2 and D1. Decisions 1, 2, 3 go to marth with B1's result.

## 0. The answer in short

1. **The hardware gain is modest and does not reach 9 days by itself.** With every stage on the card at the reviewed middle, 75% duty
   and the processor helping, the check takes about **23 days** (range 17 to 38). The card is worth about 2 times sixteen threads on
   the strict tick. So what is computed decides the outcome, not how fast (section 1).
2. **There is real room in what is computed.** Measured today on the recorded races: **40% of the rollouts the race pays for end exactly
   like another option's rollout on the same luck** (section 1.4). And the check's outer loop spends 8 whole oracle fights a cell to
   average away win or lose noise that the races have already averaged (section 1.3).
3. **Three changes to WHAT is computed**, each exact or unbiased, each with a cheap test that proves or kills it:
   (a) the verdict is read from the sum of the races' own measured leads along the oracle's fight plus a cheap IAUS baseline, not from
   the raw end score of a few fights (ASSUMED 3 times fewer oracle fights, bench B1). (b) Sibling rollouts that have become the same
   state are played once (MEASURED 40% duplicates, ASSUMED half of their ticks saved, bench B2). (c) Luck is keyed by event, so paired
   options stay paired longer (ASSUMED 1.15, tested in slice W-a).
   **Measured since (2026-12-22, `iaus-sim-v4.md` 32):** (a) is worth 1.6 in processor time, not 3, and about 2.7 if a mix found after
   the fact holds on a second set (B1). **Corrected after review:** those two are against the paired uO - uI, which the check never
   computes. Against what the check does compute, `call` is 0.92 (worse than no label) and the mix 1.54, both in fights
   (`iaus-sim-v4.md` 32.3). (b) merges 1.2 percent of the rollout ticks and is dropped (B2). (c) is still ASSUMED.
4. **The card is a screen, the processor is the judge.** The real fight stays on the processor in the reference text. The card plays the
   race's rollouts from roots the processor sends. Every option the oracle actually plays in place of IAUS's pick is confirmed on fresh
   luck by the processor first, which is today's `Choose` (`Oracle.h:610`). A wrong card can waste time. It cannot move a verdict.
5. **One engine, tuner first.** Tables per place, kit per fight, profile per weighting, rows per snapshot, one lane an item, about 30
   launches a tick, 32,768 worlds live, 16 KB a world. The tuner's fights need no movement windows and are the first usable speed-up
   on the card: about **5 times** today's sixteen threads in the middle (ESTIMATE, W1's tuner row scaled by the review's correction).
6. **The first speed-up of all is on the processor**, but it is NOT ready: the dense decision misses drinks, buff potions, food, the
   move-only heal list, the ranked list the movement pass reads and the posture layer, and refuses every board of a real tuning run
   (review F1). Slice D1 completes it. Then the dense decision and snapshot in the CPU sim give about 1.7 times a strict tick
   (ESTIMATE from parts), and the check goes from 89 to about 54 days.
7. **Rules stay one text where they change weekly.** Leaf rules (considerations, curves, worth, estimates, reach) are the kernel
   headers, compiled into the DLL, the CPU sim and the card. The dense orchestration is a second text, and a gate that every run checks
   refuses to start when that text has not passed against the DLL's text at the present fingerprint (section 3).
8. **Honest reach.** Middle column, everything built: **about 6 days.** Low column: 38 days, the 9 day must is NOT met. High column:
   about 1 day. 9 days rests on lever (a) giving at least 2 times (or on marth's open ruling about 17 or 6 arms). Without lever (a) the
   middle ends near 17 days. 1 day rests on the high column of every factor, or on the middle plus the 6-arm ruling (about 2 days).

   **Measured since (section 7):** the middle column is now **about 25 days** with what is measured, about 18 if the mix holds.
   The figures above are the planned ones. (An earlier version of this note said 16 and 9.4. Those are superseded: the saving of
   lever A was taken against the wrong denominator, see 1.3.) The check also cannot reach an INSENSITIVE verdict at its present
   margin, so its question has to be redesigned before it runs (decision 11).

## 1. The question, and the least computation that answers it

### 1.1 What the check computes today

The figure "34,000 CPU hours, 89 days" is `review-s5-f-oracle-arms.md` R2 (`_agentlogs/mfo/`): **17 arms x 2 classes x 120 scenarios x
5 forced modes x 8 lucks = 163,200 oracle fights at 750 CPU s**. (The brief calls it the 16-class check. The arithmetic behind 89 days is
the 17-arm, 2-class run. If another run is meant, the method below is the same and the table in 7 scales with its fight count. Decision 4.)

What it is asked: for each movement residue row, does the oracle's lead of the best Stand arm over Free move against the default arm
(`s5-plan.md` 9, 9.1)? The answer is a handful of numbers a row: a lead shift in U with its error, and a flip count.

What it costs, top down (MEASURED unless marked):

| Level | Count | Source |
|---|---|---|
| oracle fights | 163,200 | R2 |
| decisions a fight | about 125 (ESTIMATE: 51,600 rollouts a pilot fight / about 420 a decision). Archer 385, knight 28, warrior 38, thief 32 in the 12 timed list-world fights | `_tuning/s5-f/timing/on-blades.out` ORCSTOP + ORCORDER |
| decisions in the check | about 20 million (ESTIMATE) | |
| rollouts a decision | 117 to 572 by class and race kind | the same lines |
| rollouts in the check | about 9.7 billion, 12.6 ms of CPU each | `gpu-sim-plan.md` 1 |
| world ticks | about 6.3e12 (19.4 us a strict tick on one thread) | W0 |

And where the information is (MEASURED for this document, `_tuning/gpu-plan/ground-up/q1.py`, 172 dumped decisions of
`_tuning/gpu-plan/oracle-race/dumps`, 12 classes x roads, every fourth decision, 160 + 160 streams an option):

- A confirmed gap (the best option beats IAUS's pick by over 0.3 U and over 2 standard errors on fresh streams) exists in **18% of the
  order decisions and 27% of the action decisions**. The best tenth of the decisions holds **81% / 69%** of all the fresh gain.
- So about 4 million of the 20 million decisions carry the answer. The other 16 million end with "keep IAUS's pick", and most of the
  rollouts are spent proving that (ceiling bound 44 to 60% of races, ORCSTOP).

### 1.2 The structure of the cost

An oracle fight is a nested loop: fights x decisions x options x streams x ticks to the fight's end. The card attacks the last three by
width, and the review says that is worth about 2 times. Nothing so far attacks the first two, and the outer loop is where the noise is
worst: one oracle fight's end score against the same fight under IAUS has a standard deviation of **73 U** (MEASURED, 48 pilot fights,
`uO - uI` of the ACCEPTFIGHT lines in `_tuning/s5-f/pilot/`), while the quantity judged has a margin of 0.25 U. That is why
`s5-plan.md` 9.1 found that no row can ever be called INSENSITIVE at an affordable size.

### 1.3 Lever A: read the verdict from the races, not from the end score (own idea, the largest)

**The identity.** Let pi be IAUS and pi' the oracle. For any start state,

`V(pi') - V(pi) = E over pi' fights [ sum over its decisions of A(s, a) ]`, with `A(s, a) = Q_pi(s, a) - Q_pi(s, IAUS's pick)`.

This is the performance difference identity. `Q_pi(s, a)` is exactly what a rollout measures: hold option a, then IAUS for everyone to
the end. So `A(s, a)` is the paired lead of the played option over IAUS's pick on shared luck, which the race and `Choose` already
compute (`Oracle.h:574` `Lead`, `:610`). It is zero by definition at every decision where the oracle plays IAUS's pick.

**The estimator.** For a cell (arm, class, scenario, mode):

- `V(pi)`: plain IAUS fights on many lucks. One costs 12.6 ms of CPU, and the card plays them at tuner speed. Thousands of lucks a cell
  are affordable, so this term's error can be pushed under 0.1 U.
- the gain: the sum, over the decisions of a FEW oracle fights, of the played option's lead over IAUS's pick, measured on LABEL streams
  that neither the race nor the confirmation saw (the confirmed lead `Pick::won` reads high, `Oracle.h:608`, so it may not be reused).
  Label streams are drawn only where the played option is not IAUS's pick.
- **the outer loop becomes sequential too.** Oracle fights are added to a cell two at a time until the lead shift's interval is inside
  or outside the margin. Today every cell pays 8 fights an arm before anything is read (`mode_accept.py` `MIN_LUCK`, line 14).

The raw end score carries the full win or lose noise of ONE path. The sum carries only the noise of which states the path visited, plus
label noise that falls with the label stream count. The races paid for that averaging already. Today it is thrown away.

- **Expected saving:** ASSUMED 3 times fewer oracle fights for the same error of the lead (low 1, high 8). Not measured: the per-decision
  fresh leads were never recorded per fight.
- **How it could bias a verdict:** (1) if the real fight re-decides in a way the rollout's model does not hold (the commitment, a held
  option taken up later through `RolloutPolicy::first`, `Oracle.h:385`), the identity is only approximate. (2) If a label reuses streams
  that chose the option, it reads high. (3) The incumbent rule of `Choose` plays "what he is on" at times: its lead over IAUS's pick must
  be labelled too, or the sum is short.
- **Cheap test that proves or kills it (bench B1, section 5):** on about 100 pilot-shaped oracle fights with the label switch on, the
  mean of the sums must equal the mean of `uO - uI` within 2 standard errors (the identity holds or it does not), and the ratio of the
  two variances is the saving. Under 1.5: drop it.
- It also repairs the instrument: a lead error of 0.1 U makes INSENSITIVE reachable, which the present design cannot do at any size.
  **SUPERSEDED 2026-12-22, wrong at the measured spread.** The mix has a standard deviation of 44 U a fight. A lead shift is a
  difference of four means, so 960 fights an arm and mode give a standard error of about 2.8 U (3.5 without labels). The 0.125 U
  that the 0.25 U margin needs takes about 497,000 fights per arm, mode and class. INSENSITIVE is out of reach with or without
  this lever. The arithmetic takes the arms as independent: pairing between them is not measured. It would have to remove more
  than 99.8 percent of the variance to close the gap. Decision 11.
- **The saving has to be read against the check's own denominator** (2026-12-22). The check's lead is the mean oracle score of the
  Stand arm less the mean oracle score of the Free arm (`residue_arms.py`). No IAUS fight is subtracted, so the variance to beat is
  var(uO), not var(uO - uI). `iaus-sim-v4.md` 32.3.
- It changes how the judge reads a cell. That is marth's decision 2.
- It needs no card at all. If B1 passes, it is worth its factor on today's sixteen threads next week.

### 1.4 Lever B: sibling rollouts that are the same state are played once (exact)

Luck in the engine is a pure function of keys (section 2.6). So two rollouts of one race on the same stream that reach the same state
are the same for ever, and one can stop and take the other's result. No bias: the answer is the one the rollout would have given.

MEASURED today (`q2.py`, the same dumps, the race's own stream counts `n0`):

| Road, class | raced rollouts | end with the same utility (4 decimals) as an earlier raced option on that stream |
|---|---|---|
| strict: healer / mage / archer / conjurer | 15,584 / 14,008 / 18,060 / 17,928 | 59% / 48% / 48% / 45% |
| strict: knight / evoker / thief / warrior | 10,316 / 17,692 / 10,256 / 5,068 | 41% / 41% / 29% / 26% |
| road off, seven classes | 25,596 | 10 to 36% |
| **all** | **134,508** | **40.4%** (56% inside the first look of 4 streams) |

37% of the options are full twins of an earlier option over 128 streams. Today's twin rule (`kTwinMin` 16, `Oracle.h:434`) retires them
only after 16 streams each, and only whole options, never one stream.

- **Expected saving:** up to 1 / (1 - 0.40) = 1.67 if they merge early. ASSUMED 1.25 (half of the duplicate ticks saved), low 1.0.
  The same utility does not prove the same state: two fights may differ in a field that never mattered. So the 40% is an upper bound.
- **How it could bias:** only through a state digest that leaves out a field which later matters. So the digest covers every column of
  the schema by construction (section 2.2), and a merge is confirmed by comparing the columns, not the digest alone.
- **Cheap test (bench B2):** in the CPU sim, digest each rollout's state at ticks 0, 15, 30, 60, 150, 300 and the end for the dumped
  decisions, and report the share of rollout TICKS that lie after a merge point. Under 10%: do not build the merge stage, keep only the
  free part (options equal at tick 0 are raced once).
- The part "equal at tick 0 or shortly after is raced once" also needs no card and can go into today's race.

### 1.5 Lever C: luck keyed by event, not by draw order (unbiased)

Paired luck stops pairing two options once one of them draws a number the other does not. The architect measured that shared luck cuts
the variance of a paired difference to 0.3 in the median decision and only to 0.55 to 0.7 in the hard ones. Keying a roll by
(race seed, stream, body, purpose, that body's n-th event of that purpose) keeps the third swing of a foe the same in both options even
when one option made it land a tick later.

- **Expected saving:** ASSUMED 1.15 on the rollouts of open races (low 1.0, high 1.5). Each rollout is still a fair sample, so no bias.
- **Test:** slice W-a builds both keyings behind one switch. The paired spread of the dumped decisions' option pairs is compared on the
  host build. The better one stays. It costs four 16-bit counters a body.

### 1.6 The levers that were asked about, with the verdict

| Lever | Saving | Bias | Test on recorded data | Verdict |
|---|---|---|---|---|
| Cheap screen, exact confirmation | it is the architecture: the card races, the processor confirms (section 4.3) | only a missed gap, bounded by the race agreement limit | level R, section 4 | **built in** |
| Sibling options sharing state and answers | B above, up to 1.67 | none | B2 | **bench, then build** |
| Sibling rays and boards shared before they differ | 99% of a tick's rays repeat a sibling's in the first 2 s (W0 E4), but rays are a few percent of the tick. Boards: untested (W1 lead f) | none | G9 loop, on the timing table | later, small |
| Common random numbers across weightings | the tuner plays every table on the same fights and luck. Added: tables that still pick the same share ONE world until their first different pick (a tree of fights) | none | bench B4: on recorded boards, the index of the first board where a round's candidate tables pick unlike the base | **tuner design, section 1.7** |
| Shorter horizon with a value guess | as a correction term only: many short rollouts + few full ones on the residual. Cost x variance falls to (sqrt(c(1-rho)) + sqrt(rho))^2 of today, with c the short rollout's cost share and rho the share of paired variance the guess leaves. rho 0.3, c 0.25 gives 0.93: nothing. It needs rho under 0.1 | none in this form, for any guess. A guess used INSTEAD of the end score would bias, and that stays forbidden | fit a guess on the logged rollouts of B1, measure rho on held-out pairs | **expect a kill** (99% of the variance is win or lose, decided late) |
| Fewer, better chosen decision points | 82 / 73% of decisions are ties. Skipping races predicted tied: ASSUMED 1.3 to 2.5 | a missed gap weakens the oracle, so the gap to IAUS reads low. The loss can be measured by racing a random share of the skipped ones, not removed | P(gap after a gap) 0.26 against 0.10 after a tie, on every-fourth sampling (`q1.py`): a weak signal. Needs a dump of every decision of about 12 fights | **not in the base plan.** Decision 6 |
| Reuse across the S5-F arms | MEASURED small: whole scenario lines equal to the default arm's in 0 to 2% of cases for 8 of 11 arms, `lunge` 10%, `walkBackSpeed` 17%, `arriveZ` 100% (`q3.py` on `_tuning/s5-f/arms`) | none | done | arms become data rows of one batch. An arm whose row was never read differently (a touched bit a world) reuses the default's result: about 1/17 |
| Reuse across tuning rounds | the races' results are the rewind record (`oracle-rewind-plan.md` R1). A re-fit on existing records is minutes | stale labels after the table moved: the rewind plan's re-collection handles it | its own slices | the engine writes the record (section 8) |
| Two-wave race | tested on 211 decisions, not cheaper than today's race | | done (`oracle-race.md`) | **not counted** |
| Gradient or population search for the tuner | section 1.7 | | | **yes** |

### 1.7 The tuner's question

Asked: which table makes IAUS play closest to the oracle (the regret in U, `oracle-rewind-plan.md` 0.3), and does it hold in fights.
Least computation, in three layers:

1. **Fit on recorded decisions, no fights.** "What would table w pick on board b" is one dense decision: about 160 ns on the card when
   complete. A million labelled boards x 512 tables is about 80 s of kernel time. This is where "hundreds of weightings at once"
   belongs. A population method (CMA-ES or the coordinate walk, both fit) reads regret per table and proposes the next 512. The score is
   not smooth in the weights (`Score.cpp:38-123`, compensation and a hard pick), so a gradient exists only for a softened pick: use the
   population.
2. **Fights for the finalists only,** on the engine: every finalist on the same fights and luck, tables sharing a world until their
   first different pick (bench B4 says how much that saves), fresh luck each rung, a held-out set judges.
3. **The processor replays the winner** on paired fights in the reference text and the oracle gate (`tune_driver.py:3018`) decides as
   today. An IAUS fight is 12.6 ms, so this is minutes.

Layer 1 needs the rewind record (R1) and the complete dense decision only. It does not need the batch world.

## 2. The engine

### 2.1 Shape

One process owns the card. State lives on the card for a rollout's whole life. A tick is a fixed list of STAGES, each one launch over
all live worlds or over a worklist built on the card. One lane is one ITEM (a body, a pair, a candidate, a ray, a spot), never a fight.
The processor owns the real fights, the race statistics, the confirmation and the store.

```
processor: real fight (reference text) -> at a decision: options applied to copies -> ROOTS (one an option)
                                           race asks cells (root, stream)            -> card
card:      slot <- copy of its root + stream id ; tick stages until the fight ends   -> utility
processor: race statistics (RunRace's rule) -> next look or -> Choose on fresh luck IN THE REFERENCE TEXT -> play
```

A cell's result is a pure function of (root, stream, engine fingerprint). So it does not depend on the slot, the batch size, the duty
setting, a pause, or which other fights share the pool.

### 2.2 State layout

**One schema table generates everything.** `tools/gpu/engine/Schema.h` is one X-macro list. A row: name, type, owner (world / body /
follower / pair / pool), count, "in digest", and the expression that fills it from the reference `Fight`. From it are generated: the
device columns, the host mirror's arrays, the import, the state digest (lever B), the checkpoint of a slot, and the difference printer.
To add a field, add one row. A field that is in no row cannot exist on the card, and a row without a fill expression does not compile.

Columns are plain arrays of one naturally aligned type, world index fastest (blocks of 32 worlds), no byte-packed structures in device
memory (the scalar-load miscompile, W0 A: `-mllvm -disable-lsr` and `smemcheck.sh` stay as gates, and `smemcheck` goes INTO the build
scripts, review F8).

Budget a world (ESTIMATE from the architect's table and G0's measured maxima: bodies 12, followers 3, effects 22 a body, shots 7):

| Group | Rows | Bytes |
|---|---|---|
| body hot: position, facing, health / magicka / stamina, act, act end, target, triangle, flags | 20 | 1,280 |
| body warm: timers as 16-bit ticks, poise, effect sums, recent damage, luck ordinals | 20 | 2,100 |
| effects / shots / areas / hazards pools with counts | 48 / 16 / 8 / 8 | 2,000 |
| follower: cooldown a book row, hard and soft cooldown rows, active until, commitment, memory, the running id, the pending option | 5 | 6,000 |
| pair facts: detection, last seen, sight bits | 5 x 15 | 600 |
| party movement: commitments, the last window's keys, strict executor state | | 1,800 |
| lean tallies (only what `Utility` reads), ids, table indexes, arm id, refusal code | | 400 |
| **a world** | | **about 14 KB, budget 16 KB** |

W0's slice measured 4 KB a world and found neither size nor bandwidth binding. Time is an integer tick (30 a second,
`World.h:53`), never a double.

### 2.3 What lives where

| Lives | What | Built | Size |
|---|---|---|---|
| per place and door state, once | walk table, next-edge table (2 bits a pair), sight table (2 bits a pair), exit table (16 directions a triangle), spot table, flat triangle and wall rows | once a place, cached on disk by the place's hash | 216 MB for 11 places MEASURED (W0) |
| per rules + tuning, once a weighting | the profile: resolved curves and weights (`Term` rows) | by the same reader the DLL uses, section 3 | about 20 KB a table, 512 tables 10 MB |
| per real fight | the kit (each follower's book as columns, drinks, potions, food), actor records, the scenario's arm id | at fight start, on the processor (22 us a kit, review) | KB |
| per root (one decision, one option) | a full world state after the option was applied | by the processor, sent once, kept for every look of that race | 16 KB x up to 40 |
| per world (rollout) | the columns of 2.2 | copy of its root on the card | 16 KB |
| per tick, per stage | worklists, candidate rows, spot facts, triples | stage buffers, reused every tick | sized for the worklist, 64 to 256 MB in all |

**Worlds live: 32,768**, never under 16,384 (W0: 24.7 ns a world-tick at 32,768 best of six and 29 held, 31 at 16,384, 85 at 4,096).
Memory: 0.5 GB of state, under 2 GB with tables and buffers, so the desktop keeps most of the card. At about 150 live rollouts a race
look, 32,768 worlds are about 220 real fights in flight. The check has 163,200 fights to draw from, so the pool is full until the last
minutes.

### 2.4 Stages of a tick

Order is the semantic order. Each stage is a row in ONE stage table (`tools/gpu/engine/Stages.h`): name, item kind, kernel, its host
form, its form on the card (several may exist), its worklist, its timing slot. **To add a mechanism, add a row and its columns.**

| # | Stage | Item | Form | Measured |
|---|---|---|---|---|
| 0 | retire and refill (ended worlds out, slots take pending cells) every 8th tick, lists of the living | world | scan | in W0's slice |
| 1 | upkeep: timers, regeneration, effects, poise | body | dense | yes |
| 2 | sense: detection, threat, who is on whom, sight from the table | pair | dense, 17 to 20 wide | yes |
| 3 | rays: the "ask" pairs, shots, window checks | ray | queue, flat ray | 4.8 to 20 ns a ray |
| 4 | serve: who decides this tick, snapshot rows, with the running id, cooldown masks, light, estimates and will-work answers | (decider, body) | dense pairs | 17.7 ns for the pair part only. Complete: ASSUMED 60 to 170 (review F4) |
| 5 | decision: generate, score, cap, pick, the ranked list for the window, the move-only heal list | board, one WAVE a board | dense phases (section 3) | 134 ns on base boards. Complete: ASSUMED 160 (134 to 250, review F1) |
| 6 | act start: the pick, a pending option, the posture layer | follower | dense | ASSUMED |
| 7a | window open: locate, own exits from the exit table | window | worklist | ASSUMED (12.3 us host) |
| 7b | gather: the walk table's row for a member | member | worklist | 62 ns a member |
| 7c | points, kind score, first few | gen unit, one wave a unit | worklist | 523 ns a window |
| 7d | checks: sight table, else a ray into stage 3's queue | (unit, candidate) | worklist | 13 to 24 ns each |
| 7e | place, offer, paths (next corner from the next-edge table), asks, triples | spot / member / triple | worklists | ASSUMED (8.5 + 1.0 + 1.6 + 1.4 us host) |
| 7f | close: five dependent member steps, each parallel over his pairs, then orders | window x 5 | worklist | ASSUMED (4.8 us host) |
| 8 | foe brains, by kind (melee, bow, caster) | body | dense, one launch a kind | 2.8 ns an item |
| 9 | step: feet, slide, next corner, the strict executor's residue rows | mover | dense + rare queue | 5 ns |
| 10 | events: hits due, landings, spells. An event is a row in the attacker. Victims collect in slot order | event | worklist a family | 34 ns |
| 11 | downs, deaths, claims, late spawns, commands | body | dense | ASSUMED |
| 12 | lean tallies, end check | world | dense | 1.8 ns on a tenth of the text |

The review's warning applies to every ASSUMED row: measured irregular items reached 1.5 to 22 times one thread, not 30 (F2). So 7a, 7e
and 7f are the first things to measure (bench B3), then the rest of `StepWorld`.

About 30 launches a tick, queued without reading back, about 3 us each (W0). Counts stay on the card and are read every 8th tick.

**Divergent work.** Rare and long work goes to a queue of its own kind (rays, away picks, decisions, windows, events). Frequent work
stays dense under a mask. A queue is filled by counting on the card (flag, prefix sum, scatter). Each stage has a "scattered" and a
"packed" form in the stage table, because W0 E3 measured that packing loses while items are few. The timing table picks.

**Decisions are staggered** by the pump (one follower about every fourth tick, `World.h:54`), so about 7,700 boards a tick at 32,768
worlds: enough for full waves.

**Movement windows as items** (0.067 a world-tick, about 2,200 a tick at 32,768 worlds): the window (7a, 7f), the member (7b), the gen
unit (7c: 4.6 a window, 152 gather rows and 39 kept points each, W1), the (unit, candidate) check (7d: 13.4 a window), the spot and the
(member, action, spot) triple (7e: 3.5 a window). The serial assignment keeps the members' order and is five short steps.
Reference for every one of them: `KMovePass.h` of slice G5c and its tape of 2,000 windows.

### 2.5 The 384-candidate cap, exactly

The cap is the DLL's: `kMaxCandidates` (`KTypes.h:429`, `iIausMaxCandidates`), 2048 since 2026-12-21 and 384 when this was written, read as tuning (`KDecide.h:43`). It keeps the FIRST
`min(count, maxCandidates)` candidates and sets `overCap` (`KDecide.h:125`, `:216-217`). W1's dense form had no cap, which is the whole
of its 79 unlike picks (and 25 later tries) on the 141 boards past the cap. W1's line "it is the sim's cap" is wrong (review F3).

Four steps, as the review lists them:

1. **Count what the DLL counts:** candidates MADE, vetoed ones included, not only those that score.
2. **In the DLL's push order:** Swings, Holds, Regroups, Guards, Decasts, Drinks, BuffPotions, then the casts in BOOK order, each over
   its top foes or party members in their order. The dense form's kit may be laid out otherwise (by cost, by kind), so each lane
   carries its book position.
3. **An ordinal by prefix count:** each lane computes "made" from the same gates, and an exclusive prefix count over the order of step
   2 is the candidate's ordinal.
4. **Cut before anything else reads the list:** lanes with an ordinal at or past `maxCandidates` are not ranked, before the cut on a
   bound and before the pick. `generated` and `overCap` are written as the kernel text writes them.

Acceptance: the 141 boards past the cap give the kernel text's pick and tries, 0 unlike, and a plant that uses 385 is caught.

The review also saw that the cap costs the DLL quality (board 2114: a 0.32 option taken while a 1.64 spell sat past the cap). That is
a matter for the DLL and its own ruling. The simulator follows the DLL as shipped, whatever the cap does.

**Slice D2 (12-22): the size of a board.** D1 took 8 foes and 3 allies. The oracle check's generated fights go past that on 17.6% of their boards (`draw.design.iaus`, up to 17 foes), the played ones never do. D2 takes 32 foes and 4 allies:
of 331.9 million recorded boards none is larger (`_tuning/gpu-plan/d2/n/shares.txt`). The card keeps two sizes of working memory: small lists for every board, full ones for those that overflow them. Card time a decision, both texts measured
in turn on the same boards (`d2/n/cost.txt`): 182 to 185 ns before and 139 to 140 after on the tune's, 177 to 178 before and 128 to 129 after on the strict oracle's. The two scores the kernel orders by an exact compare (lights, heals to
walk for) come to the last bit, so nothing about them is excused as a rounding. How: `tools/gpu/dense/README.md`.

### 2.6 Randomness

Philox 4x32-10 (in `KCore.h` since G2, known answers on host and card). A roll is `Philox(key = race seed, stream)(counter = body,
purpose, ordinal)`. The ordinal is that body's count of events of that purpose (lever C), kept in the body's warm row. No generator
state is carried, so a slot's luck does not depend on any other slot. Two purposes may never share a key: the purpose list is one enum
and a debug build asserts that no (key, counter) is used twice in a world.

The processor's fresh confirmation uses the reference text's own streams (`Stream`, `Oracle.h:573`). It needs no pairing with the card.

### 2.7 Refusal and overflow

Pools are sized for the 99.9% case from recorded maxima. A world that would pass a bound, meets a decision road the dense text does not
cover yet, or an option kind with no device form sets a refusal code and stops. Its cell is played by the processor from the same root
in the reference text, which is exact, because the processor holds the root. Refusals are counted by reason in every result file. A run
whose refused share passes 1% (registered, section 4) stops with the table printed. Nothing is dropped or clamped silently.

The option kinds are the branches of `OraclePolicy::Apply` (`Oracle.h:515-563`). The processor applies the option to a copy of the fight
and sends the result as the root, so the card needs no copy of `Apply`. The one exception is an option that must wait until the body
is free (`RolloutPolicy::first`, `Oracle.h:385-389`): the root then carries a pending-option record that stage 6 starts. The coder
lists every branch and marks it "applied on the root" or "pending record". A branch with neither is a refusal reason, not a guess.

## 3. One source of rules

This is the largest long-term risk: the DLL's decision rules change every week, and a simulator that has drifted tunes the wrong game
while every number looks fine. The W1 review is the first proof of it: the dense text agreed on every board it was shown and refused
6,000 of 6,000 boards of a real tuning run, because the boards were recorded without the tune's flags.

### 3.1 What exists

- **The kernel text** (`native/iaus/kernel/`, G2 to G6n, merged): the decision as the DLL ships it, one text for MSVC, g++ and hipcc.
  No drift by construction. On the card it costs 1,650 ns a decision (W0), about 10 times the dense form. With it the card would be
  worth less than sixteen threads on the strict tick.
- **The dense form** (`tools/gpu/w1/Dense.h`, 451 lines): 134 ns on the boards it covers. It already includes the kernel headers for
  the leaves (`KCatalogue.h`, `KDecide.h`, `KWorth.h`, `KReach.h`, `KReposition.h`, `KTuning.h`), but the enumeration of candidates,
  the product and the pick are written again. Its scoring is sound where tested, strict boards included (89,845 scores, 0 wrong).
  **Missing** (review F1): drinks, buff potions, food, the move-only heal list, the ranked list the movement pass reads, the posture
  layer, the cap, and it refuses every board with `moveAsk` (every strict board, `Policy.h:199`), give-ground, bash, regroup, decast,
  the bystander picture, scrolls and live effects. The recorded boards never exercise `gate.damage`, mortal, `touchSpent`, silver,
  `spotAction` or scrolls, and hold 7 classes.

### 3.2 The rule: split by how often a thing changes

| Layer | Changes | Text | Drift |
|---|---|---|---|
| numbers: weights, curves, tunables | daily in a round | DATA. The profile is built by the same reader as the DLL's (`KTuning.h`, `KCatalogue.h`) | none |
| leaf rules: a consideration's input, a curve's shape, worth, estimate, reach, the spot kind score | weekly | ONE text, the kernel headers, called by the DLL, the reference sim and the dense form | none |
| enumeration: which candidates exist, gates, order, the cap, the pick | monthly (a new family or gate) | TWO texts today: `KGenerate.h` / `KDecide.h` and the dense phases | **guarded by 3.3, removed by 3.4** |
| the world's mechanics | with each class round | ONE text, the batch world, compiled for host and card (section 6, slices W and Z) | none after slice Z |

Rule for the dense text, checked by `klint`: it may not contain a number or a formula of its own. Every arithmetic expression on game
values is a call into a kernel header. A leaf that the dense form needs in another shape (the spell's part once a row, the foe's part
once a foe) is split INSIDE the kernel header into two functions that the DLL's text also calls, proven bit for bit by `dllequiv`.

### 3.3 The gate that catches drift

`tools/gpu/accept/dense.sh`, one verdict file, run before any merge that touches `native/iaus/kernel/`, `native/iaus/*.cpp` of the
decision, or the dense text:

1. **Differential.** The dense text against the kernel text (the DLL's) on (a) boards recorded **with the tune's own flags** (the
   command line is read from `tune_driver.py:127`, never typed again), road off and strict, every class the sim has, (b) the 2,000
   recorded windows, (c) 50,000 random boards from `dllequiv`'s fuzz generator. Limits in section 4.1.
2. **Coverage, or it is not a pass.** Both texts count which family, gate branch, consideration and cap path each board exercised. A
   rule the corpus never reached FAILS the gate with its name, so a rule cannot pass by not being tested. This is the check that would
   have caught F1. New rule, new board: the fuzz generator's fill table gets a row.
3. **Planted defects** (section 4.5): every plant must be seen.
4. **The fingerprint.** The gate writes `dense.pass` = hash of the kernel headers + the dense text + the corpus + the recording command.
   The engine computes the same hash from its own build inputs at start and **refuses to run** if no pass file matches. So a rule change
   in the DLL's text makes every GPU run stop until the dense text has been brought along and proven. A stopped run costs a day. A
   drifted run costs a round.
5. **Refusal instead of a guess.** A board the dense text does not cover is refused (2.7) and played in the kernel text. The refused
   share is printed in the gate's verdict and in every run, by reason. A gate run with more than 1% refused on the tune's boards FAILS.

Behind the gate stands ruling 2: the processor confirms every played option and replays every winning table in the reference text.

### 3.4 Removing the second text of the enumeration (slice R2, tier A)

A family table in the kernel headers: one row a family with its gate, its target set, its facts function and its place in the order.
`KGenerate.h` walks the rows serially (the DLL, bit for bit as today, proven by `dllequiv` and the 23-job E1). The dense form walks
the same rows as phases. "To add a family, add a row" then holds for the DLL and the card at once, and the enumeration cannot drift.
It touches the DLL's text, so it is tier A and comes after the tuner runs (decision 7). Until then 3.3 holds the line.

## 4. Correctness

Exact match with the CPU is dropped (ruling 2). What replaces it is four levels of limits fixed here, before any run, and the
processor's last word.

### 4.1 The limits

| Level | Compared | Quantity | Limit | Why this number |
|---|---|---|---|---|
| D decision | dense text against the kernel text, same board | score | 2e-6 relative | 2.5 times the largest measured (8.2e-7, W1) |
| | | pick and the tries list | equal on every board whose first two scores differ by more than 1e-5 relative. Inside that band a different pick is a tie and is counted | a band 5 times the score limit |
| | | candidate count, `overCap`, the ranked list for the window, the move-only list | equal, 0 tolerance | integers and ids |
| | | refused boards on the tune's corpus | at most 1% | 3.3 |
| S stage | card against the host build of the SAME texts, same keys | every integer and state column | 0 worlds unlike, first unlike tick printed | W0 reached it on 11,626 fights |
| | | float columns of stages listed "float-open" (tallies) | 1e-6 relative | W1's square root case |
| | the card against itself | a cell in another slot, batch size, duty, after a pause | bit equal | 2.1 |
| F fights | card against the reference sim, per class, own luck each | mean utility | +-0.3 U | the oracle's own tie width (`kTieU`, `Oracle.h:564`) |
| | | win share | +-1.0 point | the architect's registered example |
| | | fight length, damage dealt and taken | +-2% | |
| | | downs a fight | +-0.02 | |
| | | share of each action family | +-1 point each | |
| R race | card race against the reference race on the same roots | the played option is 0.3 U or more under the 128-stream best | at most 1.0% of decisions | today's race: 0.3 to 0.6% (`judge.txt`, feat/oracle-race) |
| | | real gaps missed | at most today's rate + 2 points (15.0% orders, 25.5% actions) | the same file |
| | | mean utility of an option, card less reference | within +-0.3 U | tie width |
| run | refused worlds | share | at most 1% | 2.7 |

### 4.2 The statistical test

Level F and R are equivalence tests, not "no significant difference": two one-sided tests at 5% each against the margin, per class and
per quantity, Holm over the quantities of a class. A fight's utility has a standard deviation near 35 U, so +-0.3 U with 90% power needs
about 300,000 fights a class and side. That is about one CPU hour a class in the reference sim and seconds on the card. A quantity that
is neither shown inside nor outside its margin is reported OPEN and the sample doubles. It is never rounded to a pass.

### 4.3 The processor's last word (ruling 2)

- **Every played option.** The card's race proposes. `Choose` and `FreshOf` (`Oracle.h:610`, `:620`) run in the reference text on the
  processor, from the processor's own root, as today. An option replaces IAUS's pick only on a lead that stands there. So the oracle's
  fight never contains a move the game's own code did not confirm, and every state it visits is a reference state.
- **Every number in a verdict.** The lead labels of lever A are reference-text rollouts. The IAUS baseline is confirmed by the level F
  test, and a sample of it is replayed in the reference text with the registered margin.
- **Every winning table.** Paired fights in the reference text and the unchanged oracle gate (`tune_driver.py:3018`).
- What a wrong card can still do: fail to propose a real gap. Level R bounds that at today's race's own miss rate plus 2 points.

### 4.4 Until the batch world is the reference

Today's reference sim is `World.h`. The batch world is a new text of the same mechanics, with tables where the old one searches. Until
slice Z makes the batch world's host build the reference, level F also carries the world's difference, and a root is IMPORTED from a
`World.h` fight into columns of another model. That import is the least exact step of the design. Level R measures it directly.

### 4.5 Planted defects (each must be caught by its level, or the level is not accepted)

| Level | Plants |
|---|---|
| D | small areas zeroed (W1's). One consideration dropped. The cap at 385. Two families swapped in order past the cap. A curve's floor off by 0.01. The running decision cut by the bound (W1's trap). The drink rows left out (what F1 found) |
| S | the list of the living stale after a refill, a dead man's arrow landing (both real W0 mistakes). First gather row skipped (W1's). A luck key shared by two purposes |
| F | damage x 1.02. A cast one tick longer. The sight table all "always". Regeneration skipped every 8th tick |
| R | +0.5 U added to one family's utilities. The streams of two options swapped |
| gate | a kernel header edited without the dense text: the engine must refuse to start. A corpus recorded without the tune's flags: the coverage step must fail |
| guard | sensors unreadable: the worker must stop. A 30 ms launch: it must be cut or refused (review F7: W0's and W1's single launches had no such check) |

## 5. Measure first

Three assumptions decide between 1 day, 9 days and neither. Each is one agent pass. No result stops the work (marth's ruling). Each
steers it as written. With the card worth about 2 times, **B1 and B2 matter more than any device bench, and neither needs the card.**

**B1. The verdict from the races (lever A). Processor only.** Add to `Oracle.h`, behind `--oracle-label N` (default off, the off path
proven unchanged by E1 on the 23 jobs): at each decision where the played option is not IAUS's pick, N label streams for both, and one
`ORCLABEL` line a fight with the sum and its error. Run the pilot's shape (`_tuning/s5-f/pilot`, archer and knight, generated set,
6 scenarios) at 16 lucks, about 100 fights, about 20 CPU hours detached at nice 19. Report: mean of the sums against mean of `uO - uI`
(must agree within 2 standard errors), the variance ratio, and the share of rollouts spent on confirmation and labels.
- ratio 4 or more: lever A is the main road, 9 days is safe in the middle column and the judge's luck count goes to marth.
- 1.5 to 4: build it. 9 days then holds in the middle only with levers B and C beside it.
- under 1.5, or the means disagree: drop it. Then 9 days is out of reach on one card without the arm ruling (decision 4). Say so
  that day.

**B1's outcome (2026-12-22, `iaus-sim-v4.md` 32.3).** 192 fights. The label described above (the plan's, printed as `held`) is biased
by +42.1 +- 8.4 and is rejected. The repaired label (`call`: the whole call, not the option, `iaus-sim-v4.md` 32.1) agrees with uO - uI
within -0.1 +- 6.5. At N = 32 it needs 1.80 times fewer fights and 1.64 times less processor time. That is the "1.5 to 4" line above,
without lever B beside it. A half-and-half mix with the cheap IAUS baseline read about 3.0 times fewer fights (about 2.7 in processor
time), chosen after the data was seen: it needs a second set (32.3 says how it must be run).

**Those ratios are superseded as savings on the check** (review, 2026-12-22). They are against the paired uO - uI, which has 1.95 times
the variance of uO, and the check reads uO. Against uO, in fights: `call` 0.92, the mix 1.54 (archer 1.67, knight 1.45). Less the
labels' time: about 0.84 and 1.40. `call` alone is worse than what the check does today, and the mix is under the 1.5 line in processor
time.

**B2. Sibling merges (lever B). Processor only.** A diagnostic digest of the rollout's `Fight` at fixed ticks, on about 200 decisions
with the race's own cuts. Report the share of rollout ticks after a merge point, by road and class, and the share already equal at
tick 0.
- 25% or more of ticks: the merge stage is slice Q2 right after O1, and the "equal at the start" part goes into today's race at once.
- 10 to 25%: build only "equal at tick 0 or 15 is raced once" on the processor side of the race.
- under 10%: nothing is built, the time table's merge row is 1.0.

**B2's outcome (2026-12-22, `iaus-sim-v4.md` 32.4).** 1.2 +- 0.1 percent of the rollout ticks lie after a merge (273 races, 246,440
rollouts). This is the "under 10%" line: nothing is built and the merge row is 1.0.

**B3. The unmeasured half of the strict tick. Card.** In the reviewer's order: first the window's Open and Place (with Paths, Asks and
Close: 28.6 of 50.5 us of host text a window), then the 3.0 us of `StepWorld` outside W0's slice. Bench both on the recorded tapes
(`native-plan/windows.bin`, W0's 1,618 fight starts) in the stage forms of section 2.4, HELD rates over 60 s, not best-of.
- both at 20 times one thread or better: the strict tick's middle (2.2) stands or improves.
- the window parts at 5 to 20 times: keep Open and Place as processor work fed in batches (W1's fallback). The card is then worth
  about 1.5 times on the oracle, and it is the tuner that justifies the engine.
- either under 5 times: that part gets a redesign round before slice M2, and the report says which table would remove it.

**B3 RAN, 2026-12-22 (`Docs/research/2026-11/iaus-sim-v4.md` 33):** both halves are about 15 times one thread at batches of 4,096, transfers included, so the middle rule
above applies. A window server would give 1.2 to 1.8 times on a labelled moment at the very most. Not worth building.

Smaller, run inside slices: B4 (the tree of fights for the tuner, on recorded boards), the two luck keyings (W-a), the value guess as a
correction (after B1, on its logged rollouts, expect a kill).

## 6. Build order

Two trees, so two agents at most: the sim tree (C++, `tools/iaus_sim` + `tools/gpu` + `native/iaus/kernel`) and the driver tree
(Python, `tools/tune_app`, `tools/iaus_sim/live`). One agent a tree, serial inside it. Every slice: disk log, WIP pushes, symbols
verified against source, local build green on the final SHA, no merge or tag by the coder.

**From the first slice on, every stage is timed and swappable.** `Stages.h` rows carry a timing slot. Every run writes
`stages.tsv`: stage, form, items, ns an item, ns a world-tick (held, not best-of), share, launch count, longest launch. `--stage
NAME=FORM` selects a form. `--tape-stage NAME` records one stage's inputs and outputs from the host build, and `stagebench NAME`
replays that tape alone on the card against the host form. **G9 is then a loop, not a slice:** read `stages.tsv`, take the largest
share, write a new form as a new row, replay its tape, compare answers, compare time, keep the faster. That is marth's "isolate each
slow spot" as a standing tool.

| Slice | What | Files | Tier | Acceptance | Needs |
|---|---|---|---|---|---|
| **B1, B2** | the two processor benches of section 5 | `Oracle.h` (switches, default off), scripts under `_tuning/gpu-plan/ground-up/` | B | E1: 23 jobs unchanged with the switches off. The reports | nothing. **Start now**. **DONE 2026-12-22** (`iaus-sim-v4.md` 32): B1 1.64 at N = 32, B2 nothing to build |
| **D1** | the dense decision made complete: drinks, buff potions, food, the move-only heal list, the ranked list for the window, the posture layer, `moveAsk` and the other refused roads, the cap of 2.5. Moved to `tools/gpu/dense/`. Boards re-recorded with the tune's flags, strict included | `tools/gpu/dense/*`, the recorder | A | level D on the tune's boards with at most 1% refused. Time a decision printed, card and one host thread | W0 + W1 merged with the review's fixes |
| **R1** | the drift gate of 3.3 around it. `klint` rule "no formula in the dense text" | `tools/gpu/accept/dense.sh`, `tools/gpu/klint.py`, `dllequiv` fill table | A (it guards the DLL's rules) | coverage complete, all D and gate plants caught | D1 (may be one pass with it if D1 is small) |
| **C1** | **the first usable speed-up:** dense decision and complete dense snapshot in the CPU sim behind `--decide dense`, used for ROLLOUTS only. The real fight, `Choose` and `FreshOf` stay on the kernel text. Refused boards fall to the kernel text | `Policy.h`, `Oracle.h` (which text a rollout uses), `sim.cpp` | B | level F on 8 classes, level R on the 172 dumped roots + 2,000 new ones, time printed against base | R1 |
| **E0** | the race's seam: `RunRace`'s cell loop (`Oracle.h:583-587`) becomes "ask a look of cells, get utilities". Processor backend = today's loop. A thread a fight in flight | `Oracle.h`, `sim.cpp`, `ModeSet.h` (a job plays its fights in flight, not serially: review R5 of the arms) | A (threading) | E1: outputs bit equal at 1 and 16 threads on the 23 jobs | B1 merged |
| **Q1** | lever A in the judge: labels, the IAUS baseline, the sequential cell, `mode_accept.py` reading. **Processor only, so it can run before any device slice** | `Oracle.h`, `ModeSet.h`, `mode_accept.py`, `residue_arms.py` | B | B1's identity again on a second set. Old and new reading side by side on one arm | B1's result, decision 2. **After B1:** the reading is the mix of the `call` label and the IAUS baseline, weight fixed at 0.5 beforehand, N = 32 or 64, used only after a second set confirms it (`iaus-sim-v4.md` 32.3). **Before Q1 is built:** decision 11 and the list under this table |
| **W-a** | the batch world's frame: `Schema.h`, the import from `Fight`, the digest, Philox keys (both keyings), `Stages.h`, the timed launch layer with the guard and duty of section 8 and a hard 20 ms check on every launch, `stages.tsv`, tapes. W0's stages moved in | `tools/gpu/engine/*` (new), from `tools/gpu/w0`, `w1/Dev.h` | A | level S on W0's 1,618 fight starts. Cells bit equal across slot, batch, duty, pause. Guard plants | B3's report |
| **W-b** | the mechanics W0 left out: effects, spells and areas, shots, hazards, summons and late spawns, potions, downs and claims, commands, detection, the env step. One mechanism scene each against `World.h` | `tools/gpu/engine/stages/*` | A | level S. Each scene inside its registered bound. S and F plants | W-a |
| **W-c** | the complete snapshot, the dense decision, act start and postures as stages 4 to 6. Lean tallies, `Utility`, end, retire and refill | the same | A | level D inside the engine, level F on 8 classes road off | W-b, R1 |
| **T1** | **the first speed-up on the card: tuner fights.** Many tables a batch (profile index a world), same fights and luck, the tree of fights if B4 says so, results into the store with the backend in the key | `tools/gpu/engine/tuner.cpp`, `tune_driver.py` (`key_of` `:410` gains the backend and fingerprint), `store.py` | B | level F, 30 known tables ranked as the reference ranks them, the winner replayed in the reference text | W-c |
| **OP1** | the app's panel and the control and status files (section 8) | `tools/tune_app/mfo_tune/*`, `tools/iaus_sim/live/priority.py` | B | pause, duty and worker changes during a run change no result line (compared) | W-a's file formats. Driver tree, runs beside the sim tree |
| **M1** | movement stages 7a to 7d on tables, the strict executor's residue rows as data (arm id a world) | `tools/gpu/engine/stages/move*` | A | G5c's tape: windows equal at each stage or inside the registered band. Level S | W-c, B3 |
| **M2** | stages 7e, 7f, orders | the same | A | the same, then level F strict on 8 classes | M1 |
| **O1** | **the oracle on the engine:** roots (options applied by the processor), cells, pending options, refusals back to the processor, fights in flight, the race record written a decision | `tools/gpu/engine/oracle.cpp`, `Oracle.h` (device backend of E0's seam) | A | level R. The pool over 80% full on a 240-fight run. One arm of the check against the processor's on 5% of its scenarios inside level F | M2, E0 |
| **Q2** | lever B: the merge stage (digest every 15 ticks, compare columns, alias) | `tools/gpu/engine/stages/merge*` | A | merged and unmerged runs give bit-equal utilities on 10,000 cells | B2's result, O1. **DROPPED (B2: 1.2 percent)** |
| **R2** | the family table of 3.4 | `native/iaus/kernel/KGenerate.h`, `KCatalogue.h`, the dense text | A | `dllequiv` bit for bit, 23 jobs E1, R1's gate | T1, decision 7 |
| **Z** | the batch world's host build becomes the reference world. `World.h`'s step retires | `tools/iaus_sim/*` | A | level F on all classes both roads, the round's oracle gate numbers side by side on one finished round | O1, decision 5 |
| **G9** | the loop above, as long as `stages.tsv` shows a stage over 15% | new rows in `Stages.h` | B each | the stage's tape | any time after W-a |

**What Q1 has to build that the switches of B1 do not** (review, 2026-12-22):
- Every arm and mode needs its own IAUS mean. One mean for a cell is not enough.
- `--mode-refuse` leaves the IAUS arm unrefused (`ModeAccept.h`, `arm(I, 0)`), while side A of the label is played refused. `dU` and
  `call` are then different quantities.
- `--mode-iaus-only` ignores the refusal, so it cannot give that mean today.
- `--mode-test`, which the check runs (`ModeSet.h`), prints no label at all.

**Which slice first gives a usable speed-up.** On the processor: Q1 if B1 passes (ASSUMED 3 times on the check, no card), and C1 (1.7
times a strict tick, 2.1 a tuner tick, ESTIMATE). Together they would take the check from 89 to about 20 days on sixteen threads
before the card plays a single fight. On the card: T1, about 5 times on tuner fights with the processor beside it.

(Measured since: Q1 is worth about 1.4 in processor time and only if the mix holds, `call` alone costs more than it saves. The
figures 1.6 and 2.7 that stood here are superseded, see 1.3. C1 is not started because D1 found about 1.1 for the whole tick. The
processor figures in the paragraph above are the planned ones.)

**Reused:** G2 (`KCore.h`, K:: math, Philox), G3 to G4c2 and G6n (the kernel text of score, generate, snapshot, decide: the reference
and the leaves), G5a (`KEnv.h`, `KPath.h`: exact rays and routes of the reference), G5b (`KSpots.h` and the other leaves of the window),
**G5c** (`KMovePass.h`: the reference of the window, its tape, `movecheck`), `dllequiv` with its fuzz and plants, `klint`, `kcheck`,
`smemcheck.sh`, **W0** (the world slice's stages, every table builder, the recorder, `guard.sh`, `Sensors.h`, `scratch.sh`, ROCm 7.2.4
with `-mllvm -disable-lsr`), **W1** (`Dense.h` as D1's start, `Snap.h`, `Found.h`, `Dev.h`'s timed launches).

**Dropped:** G6's world in one lane a slot and its sub-slices G6s to G6f. G8a and G8b (the megakernel pool). G10 and G11 in their bit
for bit form (OP1, T1 and O1 replace them). The native plan's N2, N3, N4, N6 (never started). Gate E3 "the card equals the CPU bit for
bit" and "1% re-run, stop on one mismatch" (replaced by section 4). The two-wave race. The wide oracle waits until the check has run.

**Conflicts and traps.**
- `feat/gpu-w1` and `feat/gpu-g5c` are not merged. D1 and M1 start from them: merge them first, or the slice's base is their head
  and its diffstat will show their files.
- `Oracle.h` is edited by B1, C1, E0, Q1 and O1, and by the rewind plan's R1. One at a time in the sim tree, in that order. The race
  record O1 writes IS the rewind record: one layout, agreed with `oracle-rewind-plan.md` 2 before O1 starts.
- Off the strict road the race's seed is one draw from the fight's own generator (`RaceSeed`, `Oracle.h:570`). E0 must take that
  draw exactly as today or E1 fails.
- A corpus is recorded with the command the tune itself uses (`tune_driver.py:127`: `--consumables on --kits any` and the rest), read
  from there by the recorder's script. A hand-typed command is how F1 happened.
- A kernel may hold no array and no pointer to a local (W0 E3: three times slower). `scratch.sh` must print 0 private bytes for every
  kernel but the ray's. It is a gate, not a note.
- A launch over 20 ms is refused by the launch layer for EVERY launch, single ones included (review F7).
- Speeds are quoted held over at least 60 s at the duty in use, never best-of (review F2: 15% apart).
- The dense decision may never cut the running decision by the bound (W1).
- A recorded body order is kept inside the party and inside the foes (W1).
- `key_of` (`tune_driver.py:410`) must separate backends and fingerprints, or card and processor results mix in the store.
- No slice may make the dense or the card path the one the real fight, `Choose` or a winner's replay uses.

## 7. Time for the full check

Unit: days for 163,200 oracle fights, today 89 on sixteen threads. Card at 75% duty, the processor working beside it.

`T = (R + C) / (S + P)`, with R the race rollouts left, C the processor-only work, both in today's sixteen-thread days.
`R = 84.6 / (F_out x F_in)`. `C = 89 x k / F_out`, k = 0.06 without labels and 0.11 with them. (C stays under the processor's share.)

| Factor | Low | Middle | High | Basis |
|---|---|---|---|---|
| S, the card on the strict tick at 75% duty, against today's text | 1.0 | 2.2 | 3.5 | the review's F2. MEASURED parts: W0's slice (29 ns held), window points, the decision on base boards. ASSUMED: the complete decision and snapshot, the rest of `StepWorld`, the window's Open, Place, Close, the loss when the parts run together. Bench B3 |
| P, the processor on the dense text | 1.4 | 1.66 | 1.7 | ESTIMATE from parts timed on recorded boards, not inside the sim, and only once D1 is done. The review notes it may be higher (W0's own world-step gain is not in it, F5). Slice C1 measures it. **Measured since (D1): about 1.1 for the whole tick** |
| rollout share that the card can take | 0.95 | 0.95 | 0.95 | MEASURED: `RunRace` 90.5% and `Choose` / `FreshOf` 9.5% of the time (`gpu-sim-plan.md` 1), 2.5 to 7% of the rollouts (`judge.txt`) |
| F_in: merges (lever B) | 1.0 | 1.25 | 1.67 | 40% duplicates MEASURED, how early they merge ASSUMED. Bench B2. **Planned. B2 measured 1.0, lever dropped** |
| F_in: luck by event (lever C) | 1.0 | 1.15 | 1.5 | ASSUMED |
| F_out: the verdict from the races (lever A) | 1.0 | 3.0 | 8.0 | ASSUMED. Bench B1. **Planned. B1 measured: 0.84 for `call` alone, 1.40 for the mix if a second set confirms it (processor time, against var(uO)). The 1.6 and 2.7 first written here are superseded** |

In build order of the device road:

**The planned table** (every factor as assumed on 2026-12-21, kept for comparison. The new one follows it):

| After slice | Low | **Middle** | High | What the row rests on |
|---|---|---|---|---|
| today | 89 | 89 | 89 | |
| D1 + C1 (dense text on the processor) | 64 | **54** | 52 | P |
| T1 (tuner on the card) | 64 | **54** | 52 | the check does not move. A tuner round: about 3 / **5** / 6.5 times today (ESTIMATE: W1's tuner row scaled by the review's correction of the strict row, plus P) |
| O1 (oracle rollouts on the card) | 38 | **23** | 17 | S + P |
| Q2 (merges) | 38 | **19** | 11 | F_in |
| Q1 (verdict from the races) | 38 | **6.7** | 1.5 | F_out |
| luck by event, and the G9 loop | 38 | **5.9** | 1.0 | lever C. G9's own gain is NOT counted: nobody can promise it |
| the same with 6 arms in place of 17 (decision 4) | 13 | **2.1** | 0.4 | scope, marth's |

**SUPERSEDED (kept for comparison): recomputed 2026-12-22 with F_out against the wrong denominator.** The 1.6 and 2.7 below are ratios
against the paired uO - uI. The check never subtracts uI (1.3). This block also used P = 1.1, which needs slice C1 (not started), and
counted the labels twice. The corrected table follows it.

**The first recomputation, superseded:** (B1, B2: `iaus-sim-v4.md` 32. D1: the coordinator's note at the top).

`T = (R + C) / (S + P)`, `R = 84.6 / (F_out x F_in)`, `C = 89 x k / F_out`, k = 0.11 with labels, 0.06 without.
F_in of merges = 1.0 (measured). F_out = 1.6 (measured), or 2.7 (the mix, post hoc, not confirmed). P = 1.1 (measured) in all three
columns. S stays 1.0 / 2.2 / 3.5 and luck by event stays 1.0 / 1.15 / 1.5 (both still not measured).
Middle after the last row at 1.6: (84.6 / (1.6 x 1.15) + 89 x 0.11 / 1.6) / (2.2 + 1.1) = (45.98 + 6.12) / 3.3 = 15.8 days.

| After slice | F_out 1.6: Low | **Middle** | High | F_out 2.7 (if confirmed): Low | **Middle** | High |
|---|---|---|---|---|---|---|
| today | 89 | 89 | 89 | 89 | 89 | 89 |
| D1 + C1 (C1 not started) | 82 | **82** | 82 | 82 | **82** | 82 |
| T1 (tuner on the card) | 82 | **82** | 82 | 82 | **82** | 82 |
| O1 (oracle rollouts on the card) | 43 | **27** | 20 | 43 | **27** | 20 |
| Q2 (merges, dropped) | 43 | **27** | 20 | 43 | **27** | 20 |
| Q1 (verdict from the races) | 28 | **18** | 13 | 17 | **11** | 7.6 |
| luck by event | 28 | **16** | 9.0 | 17 | **9.4** | 5.3 |

- The 6-arm row does not apply (the check stays 17 arms, note at the top). All figures are for two classes (same note).
- Until C1 is built the processor runs today's text (P = 1.0) and the rows from O1 on are a few percent longer.
- k = 0.11 already charges the labels and 1.6 is a ratio that includes their cost, so the labels are counted twice. This is the
  cautious reading. With the fight ratios (1.8 and 3.0) the middle after the last row would be 14.0 and 8.4.
- Without the card (sixteen threads, lever A alone): (84.6 + 89 x 0.11) / F_out / 1.1, about **54 days** at 1.6 and **32 days** at 2.7.
  The planned figure was 17.
- **9 days is not reached in the middle** on either reading: 16 days measured, 9.4 with the mix. The high column reaches it (9.0, 5.3).

**Corrected 2026-12-22 (after review). This is the table to use.**

- F_out = 1.39 if the mix holds (post hoc, not confirmed), 0.835 for `call` alone, 1.0 without labels. These are processor ratios
  against var(uO): the fight ratios 1.54 and 0.92 less the labels' time.
- P = 1.0 in all columns (C1 is not started). k = 0.06, because F_out already holds the labels' cost.
- S = 1.0 / **2.2** / 3.5 (ASSUMED, not measured). Luck by event = 1.0 / 1.15 / 1.5 (ASSUMED). Merges = 1.0 (measured).
- Middle after the last row without labels: (84.6 / 1.15 + 89 x 0.06) / (2.2 + 1.0) = 24.7 days.

| After slice | no labels: Low | **Middle** | High | mix, if confirmed: Low | **Middle** | High | `call` alone: Low | **Middle** | High |
|---|---|---|---|---|---|---|---|---|---|
| today, D1, T1 | 89 | **89** | 89 | 89 | **89** | 89 | 89 | **89** | 89 |
| O1 (oracle rollouts on the card) | 45 | **28** | 20 | 45 | **28** | 20 | 45 | **28** | 20 |
| Q1 (verdict from the races) | 45 | **28** | 20 | 32 | **20** | 14 | 54 | **34** | 24 |
| luck by event | 45 | **25** | 14 | 32 | **18** | 9.9 | 54 | **30** | 16 |

- **9 days is not reached in any column.** The nearest is the high column with the mix, 9.9.
- `call` alone is worse than no labels at all. Without a confirmed mix, lever A is not used.
- Without the card (sixteen threads, lever A alone): about **65 days** with the mix, against 89 today.

The three paragraphs and the list below were written with the planned factors. Read them with the corrected table above.

The same levers without the card at all (sixteen threads, dense text, levers A and B's processor part): (84.6 / (3 x 1.1) + 3.3) / 1.66, about
**17 days** in the middle. So the card's own share of the middle outcome is the step from about 17 to about 6 days.

Reading it honestly:
- **1 day** is reached only when every factor lands in its high column. It is not the expected outcome. marth's "designed for GPU from
  the ground up it would probably take around 1 day" would need the card to be worth about 90 times sixteen threads on this work. The
  reviewed parts say about 2. The work is branchy game logic on 17 bodies with rare long items, not dense arithmetic.
- **9 days** is reached in the middle only with lever A. Without it the middle ends near 17 days, and 9 then needs the arm ruling
  (6 arms: about 6 days) or a second factor found by the G9 loop.
- **In the low column nothing reaches 9 days** short of the arm ruling. Low means: B3 finds the assumed stages at the poor rate AND B1
  and B2 both fail. B1 and B2 are two processor passes and are known within days.
- The G9 loop may well find more, as marth expects. It is left out because a plan may not count what it cannot name.

## 8. Operation

**marth 2026-12-21, on idling while a game runs: "Could be built into the tuner".** Part of the app slice, for every game profile: a switch "Pause while I play" (default on), and
the first screen says "Paused, <game> is running". The working prototype is the user unit `game-pause` (`_tools/game-pause/game_pause.py`, outside the repo): it sees a Steam launch or a
known game program, continues 60 s after the game is gone, and holds the card lock meanwhile. The watching belongs to the round runner, not the window, so it works with the app closed. It uses
the same pause as the button, and a pause by hand is never undone by it. Rule it rests on: no wall-clock limit inside a run that can be paused (a limit keeps counting and
gives a false result, as `plant.sh` did on 12-21), so a round's limits are CPU time.

> **marth, 2026-12-21: "next time you work on the MFO tuner, simplify the interface to make it easy for a human to know whats tuned, and how to tune whats not tuned.
> Also we'll be using it for Starfield-MFO tuning in a few weeks as well."** So the app slice starts with one plain list of everything tunable and its state (tuned, needs a
> retune, running, not tuned, not ready), one button a line that does the right next step, and expert switches out of sight. The game becomes a profile (binary, world data,
> class list, rounds, deploy target); the engine, driver, store and app keep nothing Skyrim-specific outside it, and results of two games never share a store.

- **The worker.** One process owns the card. It polls `control.json` between launch groups and writes `status.json` once a second.
- **Heat guard (ruling 5).** Before each launch group: hotspot, memory temperature and power from the card's sensors (W0's `Sensors.h`).
  Hotspot over 85 C: no launch until it is under 75 C, with a line in the log. Sensors unreadable: the worker stops with that reason. It
  never runs blind, table builds included (W0's first sight-table build ran unguarded). The limits are rows of one table
  (`tools/gpu/engine/Limits.h`) with the 20 ms launch rule and the 1% refusal rule.
- **Use percentage (ruling 6).** A rest after each launch group sized to the duty asked (default 0.75, W0: 76 C, 106 W, 73% of the
  speed). Changed live through `control.json`. A launch is timed, a piece that passes 12 ms is halved, and one that would pass 20 ms
  is refused.
- **Pause and resume.** Pause: the current tick ends, nothing more is launched. "Pause and free the card" drops the device state. No
  device state is ever written to disk: every cell is a pure function of its root and stream, the processor holds the roots, and the
  cells in flight are simply asked again. The loss is at most one look, a few seconds of card time. Results do not change (level S).
- **Checkpoints.** Each finished decision appends its race record to the fight's record file (the rewind record). A killed run replays
  each unfinished fight from its record at the price of a plain fight and continues. Finished fights are in the store as today.
- **The processor's workers** get the same live control (count and pause), through the existing `priority.py` scope.
- **The app** (`tools/tune_app`): a card panel with pause / resume, the duty slider, the worker count, and live use, hotspot, memory
  temperature, watts, worlds live, fights in flight, refusals by reason, the slowest stage, and the time left at the present setting.
  Settings are kept across restarts (`settings.py`). The app writes `control.json` and reads `status.json`. It touches no result.
- **Provenance.** Every result line and store key carries: the git SHA, the rules fingerprint and the id of the `dense.pass` it ran
  under, the toolchain and flags, the hash of each place's tables, the tuning hash, the backend, the recording command of the corpus.
  Duty, pause and pool size are logged but are not part of the key, because they cannot change a result.

## 9. Decisions that are marth's

1. **Where the real fight is played.** Recommended: on the processor, in the reference text, with the card playing all rollouts (95% of
   the work). Then every state the oracle visits and every move it plays is confirmed by the game's own code, and a paused or refused
   card loses nothing. Ruling 1 says "the whole fight on the card": this plan reads that as the rollout fights. The other reading (the
   real fight on the card too) gains under 1% of time and needs a way to carry card state back to the processor for every confirmation.
2. **Reading a cell from the races' leads and a cheap IAUS baseline, with fewer oracle lucks** (lever A), if bench B1 proves the
   identity. Recommended: yes. It is the difference between about 17 and about 6 days, it works on the processor alone, and it is the
   only way a row can ever be called insensitive. It changes the judge's minimum of 8 lucks.
   **B1's result (2026-12-22):** the identity holds for the repaired `call` label, not for the label as first planned, and the gain is
   1.6 (about 2.7 if the mix holds), not 3.
   **Superseded after review (2026-12-22):** 1.6 and 2.7 are against the paired uO - uI. The check reads the oracle score alone, and
   against that `call` is 0.92 and the mix 1.54 in fights (about 0.84 and 1.40 in processor time). The difference it buys in the
   middle is about 25 days against about 18, not 17 against 6, and it does not make a row callable as insensitive (decision 11).
   So the recommendation is now: not for the check as it is. Decide 11 first.
3. **How much the processor confirms.** (a, recommended) Every option the oracle plays in place of IAUS's pick, as today. (b) A fixed
   random share, with the card's numbers corrected by the difference measured on that share (still unbiased). It only matters near
   1 day, where the confirmation becomes the larger half of the work.
4. **Which run "the full check" is.** The 89 days are 17 arms x 2 classes. `s5-plan.md` decision 7 (two-way or three-way verdict) is
   still open and would make it 6 arms: 2.8 times less work, the largest single factor on this page, and free. Recommended: answer it
   before O1 runs. If a 16-class run of another shape is meant, give its fight count and section 7 is rescaled.
5. **The batch world becomes the only world of the simulator** once its statistics hold (slice Z). Recommended: yes. Otherwise every
   new mechanic of a class round is written twice for ever, and that is the drift risk that does not go away.
6. **Skipping races that are predicted to end tied.** Not recommended now: it makes the oracle a little weaker in a way that can be
   measured but not removed. Offered again after B1 with its measured loss.
7. **The family table in the DLL's kernel text** (slice R2, behaviour bit-identical, tier A). Recommended: yes, after T1.
8. **A value guess as a correction term** (many short rollouts, few full ones on the residual). It cannot bias a label whatever the
   guess is. Recommended: allow the test, build only if it shows 1.5 times. I expect it to fail.
9. **Is the device road worth its slices, given about 2 times?** For the tuner yes (about 5 times, and hundreds of tables at once on
   the decision kernel). For the oracle check the card takes the middle from about 17 to about 6 days at the price of slices W-a to
   O1. Recommended: run B1, B2 and Q1 first whatever is decided, build the engine up to T1, and decide M1 to O1 on B3's result.
10. **The cap in the DLL.** Not part of this plan: the simulator follows the DLL. The review saw it drop the best spell on boards past
    384 candidates. Whether the DLL should change is a separate question for marth, with its own field evidence.

11. **The check's question and its margin must be redesigned before it runs** (open, added 2026-12-22). At the measured spread an
    INSENSITIVE verdict at the margin (standard error 0.125 U) is out of reach: about 497,000 fights per arm, mode and class. 960
    fights give a standard error of about 2.8 U. A run at the present design can only say "sensitive" for a very large shift, or
    "not shown either way". No redesign is proposed here. Decision 4 (6 arms) does not solve it.

## 10. Not verified, and where I am least sure

- **Lever A's size.** The identity is standard. Whether the commitment, the pending option and the incumbent rule keep it exact here,
  and how noisy the sum is across fights, is not measured. It carries the middle column. B1 first. (Measured since: `iaus-sim-v4.md` 32.3.)
- **How early twins merge.** 40% is the share of equal END scores. The saving is in ticks after the states became equal. (Measured since: 1.2 percent, 32.4.)
- **S.** About two thirds of the strict tick on the card is still assumed, and the review already took a third off W1's figure.
- **The complete dense decision's time** (160 ns is the reviewer's guess) and whether D1 reaches 1% refusals.
- **The import of a `World.h` fight into another world model** before slice Z. If level R fails there, O1 waits for Z.
- **That every branch of `Apply` can be applied on the root.** I read the function's shape, not each branch.
- **Decisions a fight in the check** (about 125) is an estimate from the pilot's cost. The timed fights range from 28 to 385.
- **The tuner's "about 5 times"** is W1's tuner row scaled by the review's correction of the strict row. The review gave no tuner row.
- **"16-class".** I could verify only the 17-arm, 2-class origin of the 89 days.
- The persistence signal for decision 6 comes from every-fourth sampling and is weak evidence either way.

## Appendix: what was run for this document

Processor only, `taskset -c 0-7 nice -n 19`, scripts and outputs in `_tuning/gpu-plan/ground-up/` (not committed):
`q1.py` (gap concentration, persistence), `q2.py` (duplicate rollouts inside the race's own stream counts), `q3.py` (S5-F arms against
the default arm). Inputs: `_tuning/gpu-plan/oracle-race/dumps/*.jsonl` (172 usable decisions), `_tuning/s5-f/arms/*.txt`,
`_tuning/s5-f/pilot/*.txt`, `_tuning/s5-f/timing/*.out`. No device run. Nothing under `_tuning/rounds` was read or written.
