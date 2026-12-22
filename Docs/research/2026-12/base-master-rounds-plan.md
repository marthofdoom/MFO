# Base rounds and master rounds: what the training asks, how the oracle teaches, and the check's new question

> **REVIEWED 2026-12-22 (Opus): GO AFTER CHANGES. Read this before the plan.** Full text: `_agentlogs/mfo/review-rounds-plan.md`, scripts `_tuning/rounds-design/review`.
> - **Labels find and propose, whole fights decide.** Measured: attack x4 costs the knight 28.9 U in whole fights, the labels show 6.3 +- 4.7 (archer 11.9 against 1.6 +- 4.4). So a whole-fight search stage stays after the fit, and P-2 runs ACROSS 20 to 30 registered tables.
> - "19% of decisions hold 76% of regret" does not hold on IAUS's own path (63% open, 99% of the regret). Sample by race lead, set the lines after the pilot. The pilot's P-1 is void.
> - Missing: a scenario generator for most classes and for the classless cells, the worlds by name, errors by fight (at most 4 moments a fight), 230 or more scenarios, coverage without ties and on held-out moments, a last collection after a kept fit, Holm over all tests.
> - Time of a base round, 27 cells, processor only: 3.9 / **7.3** / 17.5 days (13.35 s a moment measured). The 4.6 days below are superseded.
> - A card "window server" (processor plays, card computes the movement windows in batches) is the smallest useful GPU set for labels: 1.8 to 2.6 of the 7.3 days, ESTIMATE. The whole engine about 3.7.
> - Order: L2 can start, L1 after SG-3 and SG-4. The owner's questions wait for the pilot, except the worlds.


Plan only. No code is in this change. Author: Fable (planner), 2026-12-22, against `origin/main` `e93f3b97`.
A fresh Opus codes each slice, another Opus reviews it. Everything here is host-only (`tools/`). The shipped DLL does not change.
This is the follow-up section that `gpu-ground-up-plan.md` announces in its coordinator notes, and it answers that plan's open decision 11.

**Binding:** marth's rulings of 12-15, 12-21 and 12-22 as quoted in the brief and in `gpu-ground-up-plan.md` (base and master rounds, never
narrower, ties are unresolved, coverage, mixing per choice, oracle numbers over numeric rulings, the class list, gentle on the card).

**Labels.** MEASURED = run for this document, or quoted from a results file with its path. ESTIMATE = arithmetic on measured numbers.
ASSUMED = a guess that a named run replaces. Every threshold in this plan is a PLACEHOLDER until the pilot of section 7 has run, and each one
is a row of one table (section 3.1), so changing it is one edit.

**In a hurry:** section 0, the two tables in 1.3 and 1.5, the time tables in 5, the pilot in 7, the questions in 8.

## 0. The answer in short

1. **U is a win counter.** On the 49,152 stored IAUS fights of bench B1, 99.7 percent of the spread of a fight's score inside a scenario is
   "the fight was won or the player died" (MEASURED). A win scores 119 U, a loss -17 U. So 1 U is 0.73 points of win rate. The check's
   margin of 0.25 U is one fight in 550. No player can ever see it, and no affordable run can measure it. The margin was the wrong part.
2. **The present mode check should go.** 163,200 forced-arm oracle fights for two classes, with a verdict that cannot come out as
   "insensitive" at any size, is replaced by three cheaper instruments that ask what a player would notice. Nothing of the owner's
   coverage ruling is dropped: the five key cells still get all 17 runs, the other 22 the default run.
3. **The new question.** At the moments that decide a fight, does he choose what the best play of his class chooses, does he use every tool
   that play uses, and what do his wrong choices cost in fights won? Three answers per class and run: PASS, FAIL, UNRESOLVED. A tie is
   UNRESOLVED and is stored with its interval.
4. **The oracle teaches by labelled moments, not by whole fights.** Cheap IAUS fights reach the states. A cheap screen keeps the moments
   where the outcome is open (19 percent of the decisions hold 76 percent of the regret, MEASURED on 172 dumped decisions). The oracle's
   race labels those. One label costs about 10 processor seconds against 670 to 750 for a whole oracle fight, and every label can be
   re-read for any candidate table without a fight.
5. **A base round** is at most three passes of collect, fit, confirm, with a fourth only while it still gains (marth's ruling of 12-15).
   It stops when two passes in a row, one of them a deliberate kick away from the current point, both gain less than 2 U. It fails a class
   whose table never does something the oracle does. It saves everything a master round needs.
6. **A master round** starts from the base round's saved point at no cost, also searches from four far starts, uses five times the labels,
   finer lines and all 17 runs. It is accepted when it beats base on held-out fights and when a short mixing check shows no dithering.
7. **Time.** The whole new check for all 27 cells: about 1.3 days on the processor alone (ESTIMATE), against 89 days for two classes today.
   A base round for all 27 cells: about 4.6 days on the processor, about 1.5 days with every card slice at its assumed middle. A master
   round for one class: 2.0 to 2.4 days on the processor, about 0.7 day on the card at the assumed middle.
8. **The card is no longer on the path of the first big round.** The 9 day must is met on the processor by changing the question. The card
   earns its place in the master rounds. Three slices of the GPU plan can go (E0, Q1, O1 in its present form).
9. **Measured for this document in 1.1 processor hours:** pairing two arms on the same fights removes 37 to 98 percent of the variance of
   an IAUS comparison. The row the old check found clearest (`lunge`) moves IAUS's own score by -0.01 +- 0.23 U for the archer and
   +1.34 +- 0.29 U for the knight. That took 11 processor minutes an arm.

## 1. What a base round must answer

### 1.1 The scale of U, from stored fights

Source: `_tuning/gpu-plan/ground-up/b1/iaus.txt`, 49,152 IAUS fights, archer and knight, 6 generated scenarios, 4,096 lucks each, strict
movement, team utility. Script `_tuning/rounds-design/a1.py`. MEASURED.

| | value |
|---|---|
| mean score of a won fight | 119.2 U (spread inside wins 7.2) |
| mean score of a lost fight (the player died) | -17.3 U (spread inside losses 3.0) |
| a win less a loss | 136.4 U |
| share of the within-scenario variance that is win or lose | 99.7 percent |
| spread of one fight's score inside a scenario | 66.7 U |
| win rate of IAUS on these scenarios | 35 to 73 percent by scenario |

So on fights that are in doubt, **1 U = 0.73 points of win rate.** The other terms of U (health left, downs, resources, time) only matter
between two wins, and there they are worth at most a few U.

And the oracle's lead, from the 192 oracle fights of B1 (`b1/f/*.out`), MEASURED: IAUS wins 41.7 percent of them, the oracle 76.0 percent.
97 percent of the oracle's 49.7 U lead is fights it turned from lost to won (76 fights turned, 10 turned the other way). In the 106 fights
with the same outcome the two differ by 3.0 U.

What a size looks like in play:

| Size | In fights | What it is like | Where this size has been seen |
|---|---|---|---|
| 0.25 U | one more fight won in 550 | nothing. The old check's margin | never measured: needs about 497,000 oracle fights per arm, mode and class |
| 1 U | one more in 136 | nothing a player can see. Also: 2 percent of the foes' health, or a fifteenth of the player's health at the end | the smallest single values the 11-25 round accepted (+0.2 to +1) |
| 5 U | one more in 27 | invisible in an evening, visible in a table over a whole playthrough | one good knob of the 11-25 round (+1 to +3.4 on its train seeds). The harsh corner of all movement rows moves the archer by 3.1 U |
| 10 U | one more in 14 | a careful player may feel it over some hundred hard fights | the whole 11-25 round against the shipped table (+10.3 over 15 cells). The oracle gap that round left (3 to 15 U) |
| 20 U | one more in 7 | plain within one session of hard fights | the shipped table's gap before that round (14 to 25 U on the built-in world). One wrong family weight today: attack x4 costs the knight 28.9 U (MEASURED below) |
| 50 U | one more in 3 | "he loses fights a good player wins" | today's gap to the oracle on the strict generated set (49.7 +- 5.5) |

The 11-25 round used the older utility and the road-off world, so its sizes are a rough guide only.

**How large must a difference be before a player can see it?** A player who compares "before" and "after" over n fights each sees a change
of win rate only when it is over about two standard errors, 2 x sqrt(0.5 / n). That is 20 points over 50 fights, 10 points over 200 and
5 points over 800. Behaviour is different: "he never raises his shield" is seen in the first fight. So the lines below are coarse for
outcomes and strict for behaviour.

### 1.2 The instruments, and what each can and cannot do

**Paired starts.** Two tables, or two movement rows, play the same scenarios on the same luck. MEASURED for this document on 24,576 fights a
class (`_tuning/rounds-design/a3.py`, the B1 binary, the baseline is B1's own file, 384 of 384 smoke fights equal it):

| Pair against the default | Class | Difference, U | Paired spread of one fight | Variance left by pairing | Fights that are the very same |
|---|---|---|---|---|---|
| row `walkBackSpeed` low | archer / knight | +0.06 +- 0.10 / +0.10 +- 0.11 | 15.2 / 17.6 | 2 / 3 percent | 92 / 90 percent |
| row `lunge` high | archer / knight | -0.01 +- 0.23 / +1.34 +- 0.29 | 35.8 / 45.2 | 14 / 22 percent | 68 / 56 percent |
| every row at its harsh end | archer / knight | -3.08 +- 0.49 / +0.61 +- 0.36 | 77.4 / 56.9 | 63 / 35 percent | 12 / 35 percent |
| table: attack finish weight 0.7 to 0.35 | archer / knight | -2.23 +- 0.38 / +3.76 +- 0.43 | 59.7 / 67.9 | 38 / 50 percent | 33 / 27 percent |
| table: attack family x4 | archer / knight | -11.94 +- 0.45 / -28.93 +- 0.50 | 70.8 / 79.0 | 54 / 79 percent | 17 / 1 percent |

An IAUS fight costs 13.3 ms of one thread here (MEASURED, 655 s for 49,152 fights). So for IAUS against IAUS, whole fights are cheap and
sharp: a 5 U difference at 2.5 standard errors takes 60 to 1,500 paired fights (2 to 40 processor seconds), a 1 U difference 1,400 to
37,500 (under 17 minutes). `gpu-ground-up-plan.md` 1.3 notes that pairing between arms was never measured and would have to remove 99.8 percent of the
variance to reach 0.25 U. For IAUS arms it is now measured: 37 to 98 percent, and the smallest row reads to 0.10 U directly.

A sixth pair, the buff-potion family weight at 0.75, changed no fight at all: 24,576 of 24,576 fights a class are the same. These
scenarios hand him no such potion. A knob or an action that the fights never call for cannot be judged by them, which is the reason for
the made fights of 3.5.

Two more things this table shows. The single knob with the worst effect cost 12 to 29 U, so a base round's first job is to catch that
size. And the finish weight helped the knight by 29.1 U in one scenario and hurt him by 1.0 to 3.7 in four others. A value is judged on
many scenarios or it is judged wrong. Six is far too few.

**Whole oracle fights.** One oracle fight against its paired IAUS fight has a spread of 79 U (MEASURED, 192 fights). With the `call`
label and the IAUS baseline mixed half and half it is 44 U, if a second set confirms the mix (`iaus-sim-v4.md` 32.3). A fight costs 670
processor seconds with labels (35.7 hours for 192). This instrument is honest and dear. It stays as a RECORD on a small number of fights,
never as the gate of every table.

**Regret per decision at labelled moments.** At a state, the race gives every option's value: "take this, then everybody plays IAUS to
the end". His regret is the best option's value less his pick's, on streams the race did not see. MEASURED on the 172 dumped decisions
(`_tuning/rounds-design/a2.py`, the best taken on the race's streams and judged on the fresh ones):

| | all 172 | the 32 where the outcome is open | the other 140 |
|---|---|---|---|
| share of decisions | 100 percent | 18.6 percent | 81.4 percent |
| mean regret a decision | 1.89 U | 7.74 U | 0.55 U |
| share of all regret | 100 percent | 76 percent | 24 percent |
| his pick costs 14 U or more, shown at 2 standard errors | 5.8 percent | 25 percent | 1.4 percent |
| error of one label at 128 fresh streams | 1.8 U | 4.0 U | 0.5 U |

"Open" means: with his own pick, he wins on fewer than 90 percent of the streams. That is a screen of 16 cheap rollouts. Decisions in the
first 5 seconds carry a mean regret of 3.4 U against 0.6 later, so the opening is always labelled. One fight a class stands behind these
numbers: a strong hint, and the pilot's first line.

What regret at his own states is: the gain of ONE better choice, the rest of the fight played as he plays. If it is zero everywhere,
no single change of choice helps, and that is the condition for best play. What it is not: the gain of a whole better fight. Its sum
over a fight is a first-order figure and is never printed as "the gap".

**Agreement with the oracle's choice.** Plain agreement is not valid: 61 to 73 percent of the decisions are ties, and a table would be
marked down for losing coin flips. Agreement weighted by what the mistake costs is the regret above. That is the fit's objective
(`oracle-rewind-plan.md` 6.1) and the gate's second number.

**Blunder rate.** The share of open moments where his pick costs 14 U or more (ten fights in a hundred) at 2 standard errors of the
label. A share is robust against a few huge leads, a person can read it, and its error is known: with n moments at most 50 / sqrt(n)
points.

**Behaviour gates.** Does he guard, flee, kite, drink, shout, ward where the oracle does. A share per kind of moment, compared with the
oracle's share at the same moments. This is the coverage gate of 3.5.

**Sequential tests.** Every comparison is read at three sizes fixed beforehand (n, 2n, 4n) with a bound of 2.4 standard errors at each
look (three looks at 5 percent two-sided need 2.29, so 2.4 is on the safe side). It stops at the first look that is clear. The measured
rows above would have stopped at 500 pairs or fewer for a 5 U question in place of 24,576.

**Best-arm search in place of proofs of equality.** "These two are equal within 0.25 U" is the dearest statement there is. The rounds never
need it. They need "which is best" (the oracle's race, the tuner's halving), "is the loss under the line" (a one-sided bound) and "it could
not be told" (UNRESOLVED, kept).

### 1.3 The decisions of a base round, per class

Sizes are for one class. "Moments" are labelled open moments. The lines are rows of `RoundLines` (3.1), PLACEHOLDERS until the pilot.

| # | What the round must answer | Instrument | Smallest difference that matters | Why that size | What it takes at the measured variance |
|---|---|---|---|---|---|
| 1 | Is the new table better in fights than the one it replaces | paired IAUS fights, held-out scenarios, fresh luck, three looks | 2 U a pass (1.5 fights in 100). The round as a whole aims at 14 U | under 1.5 points nobody sees it in 2,000 fights, and it is still 10 times the tuner's cheap resolution | 9,400 pairs at the widest measured spread (77 U), 4 minutes of processor |
| 2 | Does he blunder at the moments that decide a fight | blunder rate on labelled moments | 5 points of the rate | at about 24 open moments a fight, 5 points is one costly mistake a fight more or less | 1,500 held-out moments give +- 1.3 points |
| 3 | Does he use every tool the oracle uses | coverage gate (3.5) | present or absent. A FAIL is "never", or under a quarter of the oracle's share | marth: a base table that never does it is a FAIL | 30 or more oracle uses in a stratum, and 200 made moments for each rare action |
| 4 | Does he pick the right mode (free, stand, give ground, kite, disengage) when it matters | regret on ORDER moments where one mode leads by 5 U or more | 5 points of costly disagreement | the same reasoning as 2. This replaces the old check's training side | about 1,500 order moments |
| 5 | Knight line: does he guard when swung at | share of swung-at moments he guards, against the oracle's share, and the card's floor | 10 points of the share | seen in every fight | 400 swung-at moments give +- 2.5 points. Made fights supply them |
| 6 | Rare decisive actions: potion at low health, shout, ward, retreat, weapon pick-up when he has none | made fights, his use where the oracle's lead for it is 5 U or more | uses it in half of those moments (base), four fifths (master) | "sometimes" is believable, "never" is not | 200 made moments an action give +- 3.5 points |
| 7 | Does he still play like his class | the persona and shape gates as they are (`Playstyles.h`) | as today | marth: the shape must hold | 3 seeds x 48 fights as today |
| 8 | Would the answers change if the simulator's movement numbers are off | the mode runs of 1.5 | 5 U of IAUS's score, a flip of the best mode in 10 percent of order moments, 5 points of blunder rate | a row smaller than that hides inside one good knob. Rows add up, so the line is under the round's own | 500 to 1,500 paired IAUS fights a row. 1,500 order moments a row for the five key cells |
| 9 | How far is he from best play in whole fights | whole oracle fights with the `call` label. A RECORD, not a gate | 14 U (base), 4 U (master) | it is the only unbiased figure of the gap, so it is kept honest and small | 96 fights give +- 8 U (+- 4.5 with the mix). 17.9 processor hours a class |
| 10 | Party safety, potions, gold | the party gate, the potion gates, the fence, as they are | as today | rulings of 11-13 and 11-30 | inside the confirm fights |

Rows 1, 7 and 10 exist today. Rows 2 to 6 and 8 are new readings of one new kind of data, the labelled moment.

### 1.4 Which instrument replaces the present mode check, and what is lost

The present check (`residue_arms.py --oracle`, `ModeSet.h`): for each of 16 movement rows and the default, the oracle plays 120 scenarios
under 5 forced modes on 8 lucks, for archer and knight. It reads the lead of the best Stand arm over Free and asks whether a row moves
that lead by 0.25 U.

Its purpose (`s5-plan.md` 9) was narrow and still matters: which of the simulator's movement numbers must be measured in the game before
the tune may trust them. That purpose is served better as follows.

1. **A row the Deck has measured needs no arm.** `calib_move.py` and `residue.field.json` (movement plan K3) give its value and its
   field error. The run then plays the measured value, and an arm is only the two ends of the field error.
2. **IAUS-only paired arms, every row, every class.** 25 arms x 27 cells x 24,576 fights is 61 processor hours. Verdict per row and class
   at the 5 U line. Measured today: the smallest row reads to +- 0.10 U, the largest to +- 0.49.
3. **The oracle's part, on labelled moments.** For the five key cells and each of the 16 rows: the SAME 1,500 order moments, the rollouts
   played under the row, the same streams. Two numbers: how often the oracle's best mode flips, and how far his blunder rate moves.
   About 43 processor hours a class.

This is a valid replacement for the question "does this row change what should be done". What is lost, plainly:

- **The whole fight under a forced mode.** "Stand for the whole fight against Free for the whole fight" is no longer played by the
  oracle. No person fights that way, so I count this as no loss for training. It is a loss of one cross-check.
- **Compounding under the changed row.** A labelled moment sees one choice in the changed world. If a row made the best play a wholly
  different fight plan, moments reached under the default world would miss part of it. Guard: a quarter of each row's moments are drawn
  from fights played under that row.
- **INSENSITIVE at 0.25 U.** Never reachable, so nothing is lost. The new INSENSITIVE is "the upper bound is under 5 U and under 10
  percent flips", and it is reachable.

**So: the mode check in its present form goes.** The switches stay in the code. The 163,200 fight run is not started. The bench that
would measure the spread of one forced-arm oracle fight (about 100 processor hours with a small print, `iaus-sim-v4.md` 32.3) is **not
worth running**: it measures an instrument that is leaving. The pairing it asked about is answered for IAUS arms by the table in 1.2,
and for labelled moments by pilot line P-4.

### 1.5 The new check, in one table

Per class and run. A run is the default world or one movement row. Key cells: melee-off, ranged-off, mage-off, archer, knight (17 runs
each). The other 22 finished classes: the default run, and a row's run only where the IAUS-only arm of that row and class is SENSITIVE.

| Number | PASS | FAIL | UNRESOLVED |
|---|---|---|---|
| coverage (3.5) | every tool the oracle uses is used | one is never used, or under a quarter of the oracle's share | too few oracle uses to say. More made fights are drawn once, then it is stored |
| blunder rate on held-out moments | upper bound under the line (base: the start table's rate less 5 points, and never over 25 percent. Master: half of base's rate) | lower bound over the line | the interval holds the line at the third look |
| IAUS wins on held-out fights against the start table | lower bound over 0 | upper bound under 0 | holds 0 at the third look |
| a movement row (key cells) | flips under 10 percent, blunder shift under 5 points, IAUS shift under 5 U, all as upper bounds: INSENSITIVE | any lower bound over its line: SENSITIVE, the tune waits for that row's field value | NOT SHOWN, listed with its interval |
| whole-fight gap (key cells in base, all in master) | a record with its interval, no verdict | | |

UNRESOLVED never counts as worse and never blocks a ship by itself. It is a line in the report and the first item of the master round.

## 2. How the oracle teaches

### 2.1 Labels per decision against whole fights

A whole oracle fight is a chain: each decision waits for the one before, 125 decisions a fight on average, 61 to 73 percent of them ties.
Its end score is one draw of win or lose. So most of its 670 to 750 processor seconds prove that IAUS's pick was fine.

A labelled moment is one race at one state. The states come from IAUS fights under the table being judged (13 ms each), so they are the
states he really reaches. This is the "shadow mode" of `oracle-rewind-plan.md` 4. Added here:

- **The screen.** From each candidate state, 16 rollouts of his own pick. A state is OPEN when he wins on fewer than 90 percent of them.
  Every open state is labelled. So is every state of the first 5 seconds, every state with a rare-action tag (2.3), and one in ten of the
  rest, with its weight, so every total stays unbiased.
- **Fresh streams.** The race picks, then the best option and his pick get 128 streams the race never saw (512 in a master round). The
  regret is read there. This is today's `Choose`, kept.
- **No chain.** The moments of a pass are known before the first race starts. They are independent. On the processor they fill every
  thread. On the card they fill the pool without "fights in flight", and a race becomes three waves over all moments at once.

Cost of one labelled open moment (ESTIMATE from MEASURED parts: 12.6 ms a strict rollout, 117 to 572 rollouts a race, middle 420):
screen 5 states x 16 rollouts to find one open state, 1.0 s. Race 5.3 s. Fresh streams 2 x 128, 3.2 s. **About 10 processor seconds**,
about 20 in a master round. A labelled moment under another movement row reuses the state and plays 4 options x 128 streams: 6.5 s.

### 2.2 What a record holds

One line a moment: the key that regenerates the state (scenario, luck, tick, the table's hash, as `oracle-rewind-plan.md` 2: the state is
replayed, never stored), the options with mean, error and stream count each, who retired whom, his pick, the fresh-stream values, the
sampling weight, the tags, the movement row, and the provenance of 2.5.

Tags are what the coverage gate and the report read: health band, foes on him, an ally down, a foe casting, a blow coming at him, a blow
coming at the player, no weapon in hand, the time in the fight, the open or safe mark. One reader makes them (`LabelTags`, one table, a new
tag is a row).

### 2.3 How much

| Use | Moments a class | Why |
|---|---|---|
| base, one pass of the fit | 3,000 open + 1,000 from made fights + about 1,300 of the weighted rest | 150 to 300 live knobs a class at 10 or more open moments a knob. A tool used at 2 percent of the open moments then shows 60 times. ASSUMED, pilot line P-6 |
| base, held-out judgement | 1,500 open + 600 | blunder rate to +- 1.3 points |
| base, a movement row (key cells) | 1,500 order moments | zero flips then bounds the flip share under 0.2 percent |
| master, one pass | 20,000 open + 5,000 made + the rest | five times base: lines at half the size need four times the data |
| master, held-out | 6,000 | blunder rate to +- 0.65 points |
| whole oracle fights, key cells in base | 96 | the gap to +- 8 U |
| whole oracle fights, every class in master | 484 with the mix, 1,560 without | the gap to +- 2 U |

### 2.4 What can be reused

- **Between candidate tables of one pass: everything.** That is the point. "What would table w pick here" is one decision, tens of
  microseconds on the processor (ASSUMED, rewind R2 measures it) and 128 to 140 ns on the card (MEASURED, D2).
- **Between passes of one round: the last two collections** (`oracle-rewind-plan.md` 4). Older labels were made with an older
  continuation and are dropped.
- **From a base round to its master round: the last collection, whole.** It was made on the table that base saved. It is the master
  round's pass 0 at no cost, if every fingerprint of 2.5 still matches.
- **Between movement rows: the states,** not the labels.
- **Between classes: nothing,** with one exception. The three T1 rows are the companions in every class's fights, so shared values are
  fitted on the pooled records of all cells (rewind R5).
- **Between rounds of different rules: nothing.**

### 2.5 When a record is stale

A label says "from here, this option, then IAUS as it was". It is stale when any of these moved, and each is a field of the record:

| Changed | Why the label dies | Field |
|---|---|---|
| the decision rules (kernel headers, and so the DLL's decision) | the continuation plays differently, and the option list may differ | rules fingerprint, the one `dense.pass` uses |
| the table, beyond the trust region | the continuation is another policy | table hash. Kept for the last two collections only |
| the game's switches (a road turned on, the taunt) | options appear or vanish | `kShipHash` and mode (`Ship.h`) |
| the simulator's mechanics (hit model, cost curve, a movement row, the field file) | the same choice ends differently | world fingerprint: the sim binary's hash, `residue.field.json`, the place hashes |
| the utility table | the value itself | hash of `util.*` |
| the scenario generator or the kits | other states | generator version, kit flags |
| the oracle's settings (cuts, commitment, stream counts) | another label | the oracle's flag text |

Not stale: another backend (processor or card, once level R of the GPU plan passes), duty, pause, thread count, a new knob at its neutral
value. The fit REFUSES a record whose fields do not match. It never mixes.

This is why the new choices (weapon looting in mid-fight, the knight's guard floor with `blockBase`, turn and run, the roads that pass
their self-tests) land BEFORE the first big round: each of them makes every earlier label stale.

## 3. The base round

### 3.1 One table of lines

`tools/iaus_sim/rounds/lines.json` (new, read by the driver and the judge, hashed into every report): two columns, `base` and `master`.
Rows: pass gain floor (2.0 / 0.7 U), blunder size (14 / 4 U), blunder rate step (5 / 2 points), coverage share (0.25 / 0.75), coverage
minimum uses (30), rare-action use (0.5 / 0.8), the open-state bound (0.9), screen rollouts (16), fresh streams (128 / 512), looks
(3 at 2.4 standard errors), row lines (5 U, 10 percent, 5 points), the pass cap (3, a 4th if gaining), the kick's width. **To change a
line: edit one row.** A round records the hash of the table it ran under, and no result is compared across two hashes.

### 3.2 Stages

| Stage | What | Who works |
|---|---|---|
| 0 preflight | the ship check, the rules fingerprint, the simulator's own tests, the seed families written into the manifest (design, train, held-out, made), the lines table's hash | minutes |
| 1 collect | IAUS fights under the current table on the TRAIN scenarios: generated, natural, and made fights. Screen. Label the open moments. Key cells also play 96 whole oracle fights with the `call` label and record their decisions | the oracle |
| 2 fit | the regret fit over every live knob on the records (`oracle-rewind-plan.md` 6), with the coverage term of 3.5 and the trust region. Nothing is searched one knob at a time | the tuner, no fights |
| 3 confirm | the fitted table against the pass's start table: paired IAUS fights on fresh luck, three looks. Then the party, potion and persona gates. A worse table steps back half way once (rewind plan 4) | the tuner |
| 4 next pass | collect again under the new table on fresh seeds. This collection is also the proof of the last fit | the oracle |
| 5 stop | the rule of 3.3 | |
| 6 judge | held-out scenarios, places and books, fresh luck: rows 1 to 7 of 1.3, with the three-way verdicts | both |
| 7 mode runs | 1.4: IAUS-only arms for all cells, the labelled rows for the key cells | both |
| 8 save and report | 3.6, 3.7 | |

Passes are the rewind plan's iterations. Its ruling stands: three, a fourth only while still gaining, never a fifth.

### 3.3 The stop rule for diminishing returns (registered here, before any round)

After each confirm, g = the pass's confirmed gain in U on fresh luck, with its 90 percent upper bound.

1. If the upper bound of g is under the floor (2 U), the next pass is a KICK: the fit starts from four points away from the current
   table (each unresolved or coverage-thin knob drawn across its valid range, the trust region doubled to 40 percent of picks), and the
   best of the four on the records is confirmed in fights.
2. **Stop: diminishing returns** when a pass and the kick after it are both under the floor.
3. **Stop: capped, still gaining** when the pass cap is reached and the last pass was over the floor. This is the normal hand-over to a
   master round.
4. A pass that is worse beyond 2 standard errors is not kept, and counts as under the floor.

Why this is safe against a flat stretch: one flat pass never stops the round. It forces a search away from the point first. And the gain
is always measured on fights with fresh luck, never on the labels the fit used, so a fit that only learned its own labels reads as flat
and is kicked.

"Gain an hour" is printed beside it (U per machine hour of the pass). It is not the rule, because a pass's hours depend on what else the
machine did.

### 3.4 Held-out fights

Three families, as `s5-plan.md` 5.3 already keeps them: DESIGN seeds (used while building), TRAIN seeds (collect and fit), HELD-OUT seeds
(stage 6 only, drawn once, after the generator and the lines are frozen). Held-out places and books as today (`HOLD_FLAGS`). The made
fights have their own held-out half. A master round draws NEW held-out seeds: base's were looked at when base was judged.

At least 120 generated scenarios a class in each family. The finish weight's row in 1.2 is the reason: one scenario said +29, four said
the opposite.

### 3.5 The coverage gate (marth: rougher, never narrower)

For each class, over the last collection and the made fights, by stratum (the tags of 2.2):

- **Uses.** For every action family and every movement mode: the oracle's share of open moments where its best pick is of that kind, and
  the table's share at the same moments.
- **FAIL** when the oracle's share is 2 percent or more on 30 or more moments and the table's share is zero, or under a quarter of the
  oracle's. In a master round: under three quarters.
- **Rare decisive actions get fights made for them.** A fixed list, one row each in the generator's table (as `kModeAgainst` is for
  modes): a potion at low health, a shout, a ward against a caster, a retreat when outnumbered and hurt, the guard when swung at (knight
  line), a bash on a casting foe, a weapon pick-up with no weapon in hand, a heal on a falling ally. 200 moments each. The table must use
  the action in half of the moments where the oracle's lead for it is 5 U or more.
- **Why he does not.** Each FAIL is classified as the gap stage classifies today: (a) weights, so the fit runs once more with that
  stratum's weight raised, (b) a missing input or gate, (c) no road in the game, (d) a suspect model. (b) to (d) go to the gap ledger
  with the count and the cost. An action behind a road that ships OFF is listed as "not reachable today" and is not a FAIL of the table
  (`sim-matches-game-plan.md` question 2).
- **Never narrower in the search itself.** A base round has the same options, orders, fight kinds and knobs as a master round. No knob is
  dropped for being quiet on a few seeds: a knob the records never saw acting is stored as "not seen", and the made fights exist to make
  such knobs act.

A class with a coverage FAIL of kind (a) after the kick does not ship from that round. The other classes do.

### 3.6 What it saves

Into the round's folder and the store, under the fingerprints of 2.5: the final table. The start table. Every knob's verdict with its
interval: moved, UNRESOLVED (the interval holds zero, kept at its start value), not seen. The last two collections. The fit's state
(the population's mean and spread). Per pass: gain, bound, hours, the stop reason. The seeds used in each family. The coverage table. The
gap ledger rows. The lines table. The master round reads all of it and refuses to start on a mismatch of any fingerprint.

### 3.7 The report a person can read

One page a class, plain words first, numbers second:

1. One line: "Knight: PASS. Wins 9 more fights in 100 than before. Still makes a costly mistake in 14 of 100 deciding moments
   (before: 31)."
2. What he now does that he did not, and what he still never does, as sentences from the coverage table.
3. The five costliest kinds of mistake left, each as "when X, he does Y, the best play does Z, cost about N fights in 100".
4. UNRESOLVED items, each with its interval, and "the master round will look here first".
5. The movement rows: which are SENSITIVE, which field number each waits for.
6. Believability: every oracle preference that rests on something no person could do goes on a review list (`oracle-rewind-plan.md`
   13.1): holding a spot more firmly than the Deck measured (88 percent of the time inside 64 units when standing, 45 percent in close
   combat), reacting faster than an animation allows.
7. The whole-fight gap for the key cells, with its interval, marked as a record.
8. How the round ended and what it cost in machine hours, oracle and tuner apart.

## 4. The master round

- **Start.** Base's saved table, records and fit state. Pass 0 is base's last collection, at no cost.
- **It also searches away from the base point.** Pass 1 fits from the base point and from four far starts (the kick's rule, with every
  UNRESOLVED and "not seen" knob drawn across its range). All five are scored on the records, the best two are confirmed in fights, the
  better one goes on. On the card this costs minutes (25,000 moments x 512 tables x 200 steps x 5 starts at 140 ns is 30 minutes).
- **Finer lines:** the `master` column of 3.1. Five times the moments, 512 fresh streams, coverage at three quarters of the oracle's
  share, rare actions at four fifths, the whole-fight gap to +- 2 U.
- **All runs:** every class gets all 17 mode runs in its master round.
- **Passes:** three, a fourth while gaining, the same stop rule with the master floor (0.7 U).
- **One more term in the fit.** At moments the oracle calls a tie (every lead under 0.3 U), a master table pays a small price
  (PLACEHOLDER 0.1 U) for picking another option than the base table. It costs nothing in fights by definition, and it removes the
  cause of dithering before the check below looks for it.

**Acceptance of a master table.**

1. Better than base: on new held-out fights, paired, the lower bound of the gain is over zero and the blunder rate on new held-out
   moments is lower. Coverage passes at the master line. The persona does not fall.
2. **Mixing per choice does not make him dither.** One short check, not a round. The simulator plays a mixed follower: at each choice one
   whole table decides, master with chance p, the roll made once a choice and held through the commitment window (the rule of the
   coordinator's note of 12-22). p = 0.25, 0.5, 0.75, on the held-out fights, paired with pure base and pure master on the same luck.
   - His score at each p is not under the straight line between base and master by more than 2 U (lower bound).
   - Reversals a minute (an order or target changed and changed back within 3 seconds) are not over the larger of the two pure tables by
     more than a quarter.
   - Actions broken off before they finish are not over the larger of the two by more than a quarter.
   - The persona at each p is not under the lower of the two.
   Cost: 3 x 20,000 fights at 13 ms, about 15 processor minutes a class. It needs one small switch in the simulator (`--mix-table`,
   `--mix-p`). A table that fails goes back into one fit with the tie price raised. It is not shipped as master.

Rapport and class level only set p in the game. No table is made for a level in between.

## 5. Time

Units: processor hours, and wall time on sixteen threads at 16 processor hours an hour, the GPU plan's convention. Costs are MEASURED,
counts are this plan's sizes (ASSUMED until the pilot), so every total is an ESTIMATE. Card columns use the GPU plan's reviewed factors.

**Inputs.** Labelled open moment 10 s (base), 20 s (master). A moment under a row 6.5 s. Weighted rest 5.3 s. Whole oracle fight with
labels 670 s. IAUS fight 13.3 ms. One fit pass on the processor 1 hour for 5,300 moments (ASSUMED, rewind R2). Gates of one confirm 0.9
hour a cell (ESTIMATE: the 11-25 joint, 13 hours for 15 cells). Rollouts are 95 percent of the oracle's work.

**Card factors.** Measured parts only: the decision kernel (128 to 140 ns), so only the FIT moves to the card. Assumed slices: rollouts
at 2.0 / **3.2** / 4.5 times sixteen threads with the processor beside it (S 1.0 / 2.2 / 3.5 plus P 1.0), tuner fights at 3 / **5** / 6.5.

### 5.1 The base round, all 27 finished cells, three passes

| Work | Processor hours | Basis |
|---|---|---|
| oracle: three collections, 27 x 3 x 13 | 1,053 | 3,000 + 1,000 moments at 10 s, 1,300 at 5.3 s |
| oracle: held-out moments, 27 x 5 | 135 | 1,500 + 600 |
| oracle: whole fights, 5 key cells x 96 | 89 | 670 s each |
| oracle: labelled rows, 5 key cells x 16 x 1,500 | 217 | 6.5 s each |
| **oracle, sum** | **1,494** | |
| tuner: fits, 27 x 3 | 81 | ASSUMED |
| tuner: confirm fights and gates, 27 x 4 | 102 | |
| tuner: IAUS-only arms, 25 x 27 | 61 | MEASURED per arm |
| tuner: prep and the potion worth again | 36 | 11-25 round: 1.2 h and 1.05 h wall |
| **tuner, sum** | **280** | |
| **round** | **1,774** | |

| | Oracle | Tuner | Round |
|---|---|---|---|
| processor today, sixteen threads | 93 h, 3.9 days | 17.5 h | **4.6 days** (5.7 with a fourth pass) |
| card, measured parts only (the fit on the card) | 93 h | 12.5 h | 4.4 days |
| card, assumed slices, low / **middle** / high | 49 / **32** / 24 h | 4 / **2.5** / 2 h | 2.2 / **1.5** / 1.1 days |

Per class: an ordinary class 55 processor hours, 3.4 hours wall. A key cell 116 processor hours, 7.3 hours wall. The five key cells as a
first round of their own: 580 processor hours, 1.5 days. The other 22 after them: 1,210 processor hours, 3.2 days.

For comparison, MEASURED: the 11-25 round took 105 hours wall for 15 cells on the road-off world, and 77 percent of that was the three
oracle stages (gap 61.8 h, follow 14.3 h, spells 4.9 h, from its `progress.log`). Scaled to 27 cells that shape is about 7.9 days, and on
the strict road, where an oracle fight costs 750 s in place of 40 to 140, it is 20 to 70 days. Today's driver cannot run this round.

### 5.2 The check alone (what replaces the 89 days)

| | Processor hours | Wall |
|---|---|---|
| held-out moments, 27 cells | 135 | |
| labelled rows, 5 key cells x 16 | 217 | |
| whole fights, 5 key cells | 89 | |
| IAUS-only arms, all rows, all cells | 61 | |
| **the new check** | **502** | **1.3 days on the processor. Card, assumed, low / middle / high: 0.7 / 0.45 / 0.35 day** |
| the present check, 2 classes | 34,000 | 89 days. Card, assumed: 25 days |
| the present check at the coverage marth ruled (107 class runs) | 107,000 | 279 days |

The target of 1 day is within reach of the processor plus any part of the card. The must of 9 days is met without the card.

### 5.3 The master round, one class

| Work | Processor hours |
|---|---|
| oracle: three collections of 20,000 + 5,000 moments at 20 s, the rest at 5.3 s | 445 (594 with a fourth pass) |
| oracle: held-out, 6,000 at 20 s | 33 |
| oracle: whole fights to +- 2 U | 90 with the mix, 290 without |
| oracle: 16 rows x 5,000 order moments | 144 |
| **oracle, sum** | **712** (861 with a fourth pass) |
| tuner: fits with five starts | 40 on the processor, under 1 on the card |
| tuner: confirm, gates, the mixing check, arms | 10 |
| **round** | **about 760 to 910** |

| | One class | All 27, one after another |
|---|---|---|
| processor today | 2.0 to 2.4 days | 54 to 64 days |
| card, measured parts only | 1.9 to 2.3 days | 51 to 61 days |
| card, assumed slices, low / **middle** / high | 1.0 to 1.2 / **0.65 to 0.8** / 0.5 to 0.6 day | 27 to 32 / **18 to 21** / 13 to 16 days |

The master round is where the card pays: three weeks against two months for all classes. It is run one class at a time, as each class is
"really nailed", so no single wait is longer than two and a half days on the processor.

## 6. What this changes in the GPU plan

The oracle's work becomes "many independent rollouts from known states". That is the tuner's kind of work started from a root. The chain
of a whole oracle fight, which bounded the card at one to three minutes a fight whatever its speed (`gpu-architect-assessment.md` 5.4),
is gone from the rounds.

| Slice of `gpu-ground-up-plan.md` | Verdict | Why |
|---|---|---|
| B1's label switch (merged) | keep as it is | it is the whole-fight record of row 9. Its second set (the mix) comes free with the pilot's whole fights |
| D1, D2 dense decision (done) | keep | the fit on the card, and every later stage |
| C1 | stays dropped | |
| **E0**, the race's seam and fights in flight (tier A, threading) | **can go** | labelled moments need no fight in flight. Whole oracle fights are 89 processor hours a base round and stay on the processor |
| **Q1**, lever A in the judge | **goes** | the check no longer reads forced-arm whole fights. Decision 2 of that plan is closed by this one |
| Q2 | stays dropped | |
| R1, the drift gate | needed before any card number counts. Not needed for a processor-only base round | |
| W-a, W-b, W-c | needed for rollouts on the card: master | luck keyed by event (lever C) matters MORE now, because labels pair options and rows on shared streams. It stays in W-a |
| T1 | needed, and widened by one input: a fight may start from an imported ROOT, not only from a scenario's start | then the same slice serves tuner fights and labels on the road-off world |
| M1, M2, movement windows | master only | a strict-road label needs them. Bench B3 decides whether they go to the card or stay as processor work fed in batches |
| **O1** | **shrinks to a label server:** roots in, utilities out, three waves, refusals back to the processor | no race in flight, no pool of fights, no record written per decision inside a fight |
| OP1, the panel | needed with the first card run | pause, duty, the game pause. The processor path already has `priority.py` and the `game-pause` unit |
| R2 family table, Z, G9 | as planned, after T1 | |

**New slices, all processor, none needs the card.**

| Slice | What | Tree | Tier | Needs |
|---|---|---|---|---|
| **L1** | the shadow observer, the record, the screen, fresh label streams, a movement row for the rollouts only. This is rewind R1 with shadow mode first, plus the screen and the row | sim (`Rewind.h` new, `Oracle.h`, `Policy.h`, `sim.cpp`) | A by the sim rule: full review | nothing. **Can be coded now** |
| **L2** | the judge: `label_judge.py` reads records and IAUS-only arms and prints 1.5's table. The lines table. The three looks. The tags' reader. Tests on a synthetic record and on B1's stored files | driver (Python, new file) | B | the record's layout from this plan's 2.2. **Can be coded now**, beside L1 |
| MF | made fights: the rare-action rows in the generator, with their held-out half | sim | B | L1 |
| R2', R3', R4' | the rewind plan's serve, fit and loop, with this plan's stop rule, coverage term, kick and saves | sim, then driver | as that plan says | L1, L2 |
| MX | `--mix-table`, `--mix-p`, the reversal and broken-action counters | sim | B | nothing. Needed only before the first master acceptance |

**Order.** Sim tree: L1, MF, R2', then MX, then the card line R1, W-a, W-b, W-c, T1 with roots, then M1 and M2 as B3 says, then the label
server. Driver tree: L2, R3', R4', OP1. The sim tree also carries SG-3 to SG-5 and K1, K2 of the other two plans, which must land before
the first big round anyway. L1 edits `Oracle.h`, so it takes its turn among them. The coordinator orders them.

**Which measurement first.** The pilot of section 7, right after L1 and L2. It is the only measurement the base round waits for. Bench B3
(the card on the window stages) stays the first CARD measurement, and its weight falls: it now decides the speed of master rounds only.
The 100 hour bench of the forced arms is dropped (1.4).

## 7. Risks, what would prove this wrong, and the pilot

### 7.1 Risks, largest first

1. **A labelled moment sees one choice.** A plan of several steps (retreat, drink, return) is credited only as far as one held option
   and IAUS afterwards reach. Guards: the oracle's options include held orders (2.5 s commitment), the key cells' whole oracle fights
   feed their decisions into the fit, and the whole-fight gap is kept as the honest record. Pilot line P-2 tests it.
2. **The numbers behind the screen come from 172 decisions,** one fight a class. If open moments do not hold most of the regret, labels
   cost about twice as much. Line P-1.
3. **Every line is a placeholder.** 14 U, 5 points, a quarter of the oracle's share. They are set from one page of reasoning (1.1) and
   one table. The pilot shows where the start tables sit against them. Question 1 asks marth for the sizes.
4. **Hard scenarios only.** The generated set aims at a 43 percent win rate. A table fitted there could waste potions in easy fights.
   The natural fights stay in every collection, and the potion and persona gates stay.
5. **A coverage FAIL may be the oracle's fault:** an exploit, or a model artefact. Kind (d) of the classification, and the believability
   list of the report.
6. **Mixing two tables per choice** can make him change his mind. The tie price removes the cause where it costs nothing. The check of
   section 4 measures the rest.
7. **The simulator holds a spot better than the game.** A label learned in too kind a world teaches Stand too often. The movement rows
   at their field values, the ordinary fighter's drift as marth ruled on 12-22, and the SENSITIVE verdicts guard it.
8. **The sim tree is one queue.** L1 competes with SG-3 to SG-5, K1 and K2.
9. **Many verdicts at once** (27 cells x several gates). Holm over the cells, as the oracle gate does today, and three-way verdicts in
   place of forced yes or no.

### 7.2 What would prove the design wrong

- Regret at his own states does not follow the whole-fight gap (P-2 fails). Then the fit would be optimising the wrong thing.
- The first real pass gains nothing in fights although the labels say it should (the rewind plan's calibration ratio near zero).
- The coverage gate fails tables a person would call fine, or passes one that never does something plain (P-5).
- The mixing check fails for most classes even with the tie price.

In the first two cases the round falls back to whole oracle fights with the `call` label for the fit and the gate. The cost table of
`gpu-ground-up-plan.md` 7 then applies again, with the 14 U and 4 U lines in place of 0.25 U.

### 7.3 The pilot (after L1 and L2, about 60 to 90 processor hours, under 6 hours wall)

Knight, archer and melee-off, the live table, the generated design family and its calibration, strict movement. Run as `gu-rounds-*`
units at `nice -n 10`, no wall-clock limit inside.

| Step | What | Processor hours |
|---|---|---|
| a | 2,000 screened open moments and 700 of the weighted rest, a class | 20 |
| b | the order moments of (a) again under `lunge` high and under the harsh corner | 11 |
| c | 96 whole oracle fights with the `call` label for melee-off. For knight and archer B1's 192 fights serve if the fingerprints match, else 96 each | 18 to 54 |
| d | planted tables: one that can never guard (knight), one that never drinks, one forced to the worst option at a tenth of the open moments | 2 |
| e | the moments of (a) labelled a second time with other label seeds, 500 a class | 4 |

Lines, written now. Each failure has its consequence beside it.

| Line | PASS when | If it fails |
|---|---|---|
| P-1 the screen | open moments are at most 30 percent of all and hold at least 60 percent of the regret (seen: 19 and 76) | label without the screen. Collections cost about 2.2 times. Section 5 is rescaled that day |
| P-2 the label follows the gap | over the scenario cells of the three classes (18 or more), the rank correlation of a cell's shadow regret a fight with its whole-fight gap is 0.5 or more, and the ratio of the two sums is between 0.3 and 3 | **the design's main claim is wrong.** Fall back as in 7.2 |
| P-3 label noise | the error of one label on an open moment at 128 fresh streams is 6 U or less (seen: 4.0) | 256 streams, a moment costs 13 s |
| P-4 rows pair on moments | the variance of (lead under the row less lead under the default) on shared streams is at most half of the unpaired one | rows draw their own moments, 2 to 4 times as many |
| P-5 plants | each planted table is FAILED by the gate it was planted for, and the planted 10 points of blunders read as 10 +- 2 | the gate is not accepted, the judge is fixed first |
| P-6 enough moments | on 2,000 moments the blunder rate's interval is +- 2 points or less and every tool the oracle uses at 2 percent shows 30 or more times | the moment counts of 2.3 scale up by the measured ratio |
| P-7 cost | an open labelled moment costs 20 processor seconds or less (planned 10) | section 5 is rescaled by the ratio that day |
| P-8 repeat | the two labellings agree on "costs 14 U or more" for 90 percent of the moments | more fresh streams, as P-3 |

## 8. Questions only marth can decide

1. **How small a difference still matters.** Proposed: a base round works to 14 U (10 fights in 100) and counts a single choice as a
   blunder at that size. A master round works to 4 U (3 in 100). A movement row counts at 5 U. Halving the base line to 7 U takes about
   four times the labels: the base round goes from 4.6 to about 13 days on the processor. Recommended: as proposed. Default: as proposed.
2. **Drop the present mode check for the labelled one.** The present one is 89 days for two classes (279 days at the coverage you ruled)
   and cannot call a row insensitive at any size. The new one is 1.3 days for all 27 cells with the same 17 runs for the five key cells.
   Lost: the oracle no longer plays whole fights under a forced mode. Recommended: drop it. Default: dropped, and the 100 hour bench of
   the forced arms is not run.
3. **When is "he never does it" a FAIL.** Proposed: when the oracle does it at 2 percent or more of the deciding moments of some
   situation (30 or more moments), and for each action of the rare list (potion at low health, shout, ward, retreat, guard when swung at,
   bash a caster, weapon pick-up, heal a falling ally) when he uses it in under half of the made moments where it is clearly best.
   A stricter 1 percent doubles the made fights and adds about a day to the base round. Recommended: as proposed. Default: as proposed.
4. **Where and in what order the first big round runs.** (a) On the processor as soon as L1 to R4' and the pending game slices are in:
   the five key cells first (1.5 days), then the 22 (3.2 days). The card's slices then serve the master rounds. (b) Wait for the card
   through T1 and the movement stages: 1.5 days for all at the assumed middle, but several more slices before the first result.
   Recommended: (a). Default: (a).

## 9. Not verified, and where I am least sure

- **That regret at his own states tracks the whole-fight gap.** It is standard theory, and B1's review proved the label's bookkeeping
  exact. Its size across fights here is not measured. Line P-2.
- **Every moment count in 2.3** is ASSUMED. So is the fit's hour a pass.
- **The cost of a labelled moment** is arithmetic on measured parts. Nobody has run a shadow race.
- **That a state reached under the default movement rows can be played on under another row** without a stale timer. I read the row
  list, not every reader of it. L1's coder checks first and reports.
- **The paired table arms of 1.2** were run with a scratch copy of B1's calibration table whose header hash I rewrote, so that the
  scenarios stayed the baseline's. The simulator refuses that pairing by design. It is right for this measurement and for nothing else.
- **The scale of U** was measured on six hard generated scenarios and two classes. In easy fights nearly every fight is won and a U is
  health, time and resources. The lines of 3.1 are meant for the fights in doubt.
- **The 11-25 round's sizes** are in the older utility on the road-off world.
- I did not read `class-agnostic-rounds-plan.md` or `train-world-plan.md` in full. Where this plan names a manifest it follows
  `iaus-sim-v4.md` 27.

## Appendix: what was run for this document

Processor only, cores 8 to 15, `nice -n 10`, as user units `gu-rounds-pilot` and `gu-rounds-pilot2`, both finished. About 1.1 processor
hours. Scripts and outputs in `_tuning/rounds-design/` (not committed). Nothing under `_tuning/rounds` or `_tuning/live` was written.

- `a1.py`: the scale of U and the oracle's win flips, from `gpu-plan/ground-up/b1/iaus.txt` and `b1/f/*.out` (read only).
- `a2.py`: regret a decision, the open-state split, from `gpu-plan/oracle-race/dumps/*.jsonl` (read only).
- `pilot.sh`, `pilot2.sh`, `a3.py`: IAUS-only fights of B1's frozen binary on B1's scenarios and lucks 16 to 4111 under three movement
  arms and three table arms, paired with B1's stored baseline. 384 smoke fights equal the stored baseline, 384 of 384.
- Stage times of the 11-25 round: `_tuning/t1t2-1125/progress.log` (read only).
