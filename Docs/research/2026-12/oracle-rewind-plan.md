# Oracle rewind tuning: fit IAUS weights on recorded decisions, confirm with fights

Plan only. No code is in this change. Author: Fable (planner), 2026-12-15, against `origin/main` `e4e7b46d`.
A fresh Opus codes each slice, another Opus reviews it (CLAUDE.md "Fable plans, Opus codes").
Everything here is host-only (`tools/iaus_sim`). No native change, no co-save, ABI, address, INI or ESP change.
If a slice seems to need a native change, the coder STOPS and reports.

marth, 2026-12-15, verbatim: "Realistically, if this was real software, and we shoudl treat it as such, quick rewinds of important
decisions with adjusted weights instead of full reruns to find the correct best numbers would occur, im tempted to say gap must close,
because in theory there is a weight config that equals oracle. But I dont want it taking years to do so." Then: "I'd just spot check since
our newest oracle rewind tuning should invalidate any existing runs anyway".

Standing rules this plan keeps: every round is judged against the oracle where one exists. Nothing is compared with an old run made under
other parameters. Gold is today's rate plus the fence. IAUS without the classes add-on comes first (the three tree-OFF cells and the
shared values), the classes later. Principle 13: the target is what a capable, well-informed person in his place would do.

## 0. The short version

1. **What a rewind is.** A fight in the lab is deterministic. The only expensive thing in an oracle fight is the race (the rollouts,
   1,100 to 1,600 a decision with the cuts, iaus-sim-v4.md 15.7). So a record keeps what each race FOUND, and a replay plays the same
   fight again with the race replaced by the record. The replay reaches every decision state exactly, at the price of a plain fight
   (milliseconds, iaus-sim-v4.md 6.3), and at each state any number of candidate tables are asked "what would you pick here" and are
   charged what the oracle measured that pick to cost.
2. **No snapshot is written to disk.** The state is regenerated, never serialized. A serializer of `Snapshot` (472 lines of header,
   vectors and string views) would be a second copy of the layout that silently rots. A fingerprint per decision proves the replay is
   on the same state (section 3).
3. **The fit minimises REGRET in U, not disagreement.** A pick the race could not tell from the best costs 0. A pick the race dropped
   costs the oracle's paired lead over it. So each disagreement is weighted by what it cost, and a coin-flip disagreement weighs nothing.
4. **The states depend on the policy.** Two answers together. (a) The main data is collected with IAUS DRIVING and the oracle only
   watching (shadow mode), so the states are the ones IAUS really reaches. (b) After each fit the fights are collected again under the
   fitted table, at most 3 times a round (the DAgger shape). Each re-collection is also the full-fight confirmation.
5. **Shipping does not change.** The fit is a search engine. Its values go through the joint and CA-1's oracle gate (Holm, min effect,
   pooled no-rise) exactly as a follow-stage value does, and the ratchet record gains two numbers.
6. **"There is a weight config that equals oracle" is true only for the reachable part.** The oracle sees more than IAUS and has actions
   the catalogue lacks. The plan splits every decision's regret into a part weights can reach and a part only code can, fits the first
   to its floor, and writes the second into the gap ledger as code asks. "Gap must close" then means: the reachable part goes to its
   floor by fitting, the rest goes down by code, and both are in the ratchet.
7. **Cost, ESTIMATE:** a `base-off` round by rewind is about 12 h of desktop wall against about 20 h for today's stages with the gate,
   and it moves every live knob together instead of at most 250 knobs one at a time. A re-fit on records that already exist is minutes.
   Nothing here is measured yet. Slice R1 and R2 each end with a measurement that replaces a row of section 7.

## 1. What exists today (verified on `e4e7b46d`, do not trust, re-read before coding)

| Piece | Where | What it is for this plan |
|---|---|---|
| The oracle's decision | `tools/iaus_sim/Oracle.h:774` `OraclePolicy::Serve` | `MakeSnapshot` `:781`, `SimGenerate`, `FillCooldowns`, `Decide(c.mind, actions, c.profile, *iaus.T, in)` `:787`, the option list `:794-806`, `RunRace` `:839`, `Apply` of the winner `:936`. The race is the only cost |
| The race | `Oracle.h:572` `RunRace`, `:565` `Race` | per option the utility on each shared stream. It does NOT keep who retired whom (needed, section 2) |
| The race's seed | `Oracle.h:564` `RaceSeed` | off the strict road it is `F.R.g()`: the race takes ONE draw from the fight's own generator. A replay must take it too (trap T1) |
| Alternate tables | `Oracle.h:441` `AltTable`, `:807-813`, `--regret-alt` (`sim.cpp:950`) | ALREADY a rewind inside one process: another table decides on the same snapshot from a copy of the mind as it stood (`mind0`), and is charged the oracle's lead. Limits: casts only, the tables must be named before the fight runs, `AltTable` carries `--set` values and weight overrides but no curve specs |
| The gap dump | `Oracle.h:869-883`, `--gap-dump`, `classify()` `tune_driver.py:2375` | divergence clusters with kind (retarget, ranked, unranked, posture, ext, idle) and class (a) to (d) |
| The full dump | `Oracle.h:842`, `--oracle-dump`, `oracle_replay.py` | option x stream utilities per decision. Costs about three fights |
| The follow stage | `tune_driver.py:2853` `stage_follow`, `:2891` | today's oracle-guided search: the gap is the score, a candidate is the IAUS arm of the same fights |
| The spells stage | `tune_driver.py:3063` `stage_spells` | the `--regret-alt` screen, then the value measured as the table |
| The one reader of the table | `tune_driver.py:1942` `final_curves`, `:3402` `final_sets`, `:1978` `ship_state`, `:4144` `rerun_after` | where a new stage's values must enter |
| The oracle gate | `tune_driver.py:2784` `oracle_gate_check`, `:2761-2763` | unchanged by this plan |
| The store | `tools/iaus_sim/store.py`, `key_of` `tune_driver.py:403`, `ident` `:306` | records get their own keys (trap T6) |
| Rounds | `tools/iaus_sim/live/run_round.py`, `table.py`, `rounds/*.json` | a rewind round is a manifest plus one stage |
| How a score is made | `native/iaus/Score.cpp:38-123` | `aw x class weight x focus x boost x momentum x school x product of comp(raw ^ w)`, with Dave Mark's compensation. NOT log-linear in the weights, so no convex fit is exact (section 6) |
| The pick | `native/iaus/Decide.cpp:75` `SharpPick`, `:105`, `:322` | the lab plays rapport rank 5 (`Oracle.h:783`). The roll is a pure function of (seed, epoch) |
| Tuning into the world and the policy | `Policy.h:31` `ActiveTuning()`, `:126` `MakeSnapshot(const Fight&, int, Snapshot&, const Tuning&)`, `:547` `IausPolicy::T` | the world reads the global, a policy reads its own pointer. That split is what the knob classes of section 5 rest on |

### 1.1 S5-F's replay: does it generalise from move orders to action choice?

Not as the thing this plan needs. Read `origin/feat/s5-f` (`c2f4e9c0` code, `6b7bdc7d` head, unmerged, log
`_agentlogs/mfo/s5-f.md`). `oracle_replay.py` there replays the ORACLE'S OWN RACE RULE (and, since S5-F, `Choose` and the order races)
over a dumped option x stream table. Its "0 differences on 142 order decisions" proves the Python mirror of the race equals the C++
race. It never re-scores IAUS: a dump line holds no snapshot, no candidate facts, no consideration inputs, only labels, the spell's
numbers and the utilities. And it already covers action races on main, so there is nothing to generalise in that direction.

What this plan takes from it:

- the property it rests on: a stream's seed does not depend on which options stand, so a decision's utilities are one fixed table
  (`Oracle.h:436-439`). That is why a race result can be recorded once and read by any table later,
- the `--check` discipline: a replay must reproduce the record's own answer with 0 differences, and planted mutants must fail it,
- the dump's extra fields for the strict road (`pick`, `di` / `dl`, `f`, `gd`, `g`) and the order tables, which slice R7 needs.

The closer prior art is `--regret-alt` (table above): it is the re-score. This plan turns it from "tables named before the fight, casts
only, gone when the process ends" into "any table, any time later, every option, on recorded fights".

## 2. The record (answer 1, first half)

One record file per gap run (one `sim` process: one class, one world, one seed, `--threads 1`, as `gap_cmd` `tune_driver.py:2239`
builds it). New file `tools/iaus_sim/Rewind.h` owns the layout, the writer, the reader and the fingerprints (a new mechanism is a new
file). Line-oriented JSON, compressed by the driver, written under the round's `--out` on `/mnt/gaming` (never `/tmp`).

**Header (one line):** `v` (record version), `mode` (`oracle` or `shadow`, section 4), the simulator's sha256, the world ident
(`ident()`'s parts: `.sim.json`, `.combatmods.json`, potion table, env index), the full argument list that made the fights (class,
seed, `--curve` list, `--set` list, the oracle's cuts, utility mode and `util.*` values), and the fights in it.

**Per decision of the subject (one line):**

| Field | Why |
|---|---|
| `fight`, `t` (`F.now`), `ci`, `k` (the decision's index in the fight) | the address |
| `s0` | the race's seed. Off the strict road it is the draw taken from the fight's generator: a free witness that the replay's generator is in step |
| `wfp` | WORLD fingerprint: FNV-1a over `F.now`, and per body its id, role, alive, x, y, hp, mp, sp, `actEnd`, `staggerUntil` (the float BITS). Says "the same fight state" |
| `dfp` | DECISION fingerprint: FNV-1a over the candidates in the generator's order: `KeyOf`, veto flag and `vetoBy`, every `Term`'s `cons`, `x` bits and `comp` bits, the final score bits, then the ranked order. Says "IAUS read and scored the same things". `Term::x` IS the consideration input (`Score.cpp:71-110`), so this covers what a hand-written snapshot hash would, without knowing the snapshot's layout |
| `mfp` | fingerprint of `Mind` BEFORE the base table decided (`running`, `epoch`, `firedAt`, `recent`, `posture`): alternates decide from it |
| `opts[]` | per option: `label` (`Opt::Label()`), `key` (family, posture, form, target), `ext`, `idx`. The order is `Serve`'s |
| `ip` | index of IAUS's own pick among the options (the last, idle, when it has none, and `found` 0 when its pick is not an option: `Oracle.h:869`, `:875`) |
| `play` | index of the option that was APPLIED (oracle mode: the winner after `Choose` / the 0.3 keep rule. shadow mode: `ip`), and whether `Apply` succeeded (`Oracle.h:936` returns on a failed apply) |
| `race[]` | per option: `n` (streams it ran), `lead` and `sd` (the best's paired lead over it on the streams both ran, `Lead` `Oracle.h:568`), `st` (state) and `by` |
| `best`, `streams`, `ceil`, `live` | the race's own summary |

`st` is one of: `best`, `standing` (alive at the end: not told apart from the best), `dropped` (the best's lead beat the bound),
`pair` and `twin` (retired by pairwise indifference to option `by`), `dom` (never raced: option `by` dominates it, `Dominates`
`Oracle.h:473`), `failed` (`roll` returned false: it could not be applied), `refused` is not an option at all (the class filter) and is
not listed. `by` is NEW: `RunRace` and the prune loop today drop the retirer's index, and a later table may pick a retired option,
whose cost is then its retirer's (section 6.1). The utilities per stream are NOT kept: `lead`, `sd`, `n` are enough for the regret and
its error, and the file stays near 10 KB a decision instead of 100.

**What the record deliberately does not hold:** the snapshot, the candidates, the facts, the profile, the tuning. All of them are
regenerated by the replay from the header's arguments. That is the whole point: there is one copy of the state's layout, the code's.

## 3. The replay and the proof of exactness (answer 1, second half)

**Mechanism.** `OraclePolicy` gains a race SOURCE. Recording: after `RunRace` the result is also written. Replaying
(`--rewind-replay <file>`): at the line where `RunRace` is called (`Oracle.h:839`) the result is READ from the record instead, after
the same `RaceSeed` call has been made (so the generator advances as it did). Every other line of `Serve` is the same code: the held
test, the snapshot, generate, decide, the option list, the prune (its result is checked against the record, not trusted), `Choose`,
`Apply`, the tallies. Nothing is mirrored in a second implementation. In shadow mode (section 4) the replay is simply the IAUS arm
played again, and the record is read at each of the subject's decisions.

**The proof, all four must hold before any fit is believed (slice R1's acceptance):**

- **P1, replay check (`--rewind-check`).** Replaying under the recording arguments reproduces, for EVERY decision of every record:
  `t`, `ci`, `s0`, `wfp`, `dfp`, `mfp`, the option list, `ip`, `play`. Then the fight's end line (`GAPFIGHT` / `GAPIAUS` U) is equal.
  0 differences, as S5-F's check. Any difference names the first decision that differs and which field, and stops (never "mostly").
- **P2, re-score check.** The re-score path of section 5, given the RECORDING table as its candidate, returns `ip` at every decision,
  bit for bit: 0 differences. This is the "a re-score under the recording weights reproduces IAUS's original pick" requirement.
- **P3, mutants.** Three planted defects must each FAIL P1 or P2 (the check is only worth what it catches): one curve point of the
  recording table moved by the smallest step (`dfp` differs), the replay skipping the `RaceSeed` draw (`s0` and `wfp` differ on the
  next decision), and the shadow observer drawing from `F.R` (the shadow fight's end line differs from the plain IAUS arm's).
- **P4, the recorder is passive.** With no `--rewind-*` flag the binary's output is byte-identical to main's on the S1a witness
  shapes (`store.norm_output`), so no behaviour id moves and no stored result is orphaned. With `--rewind-record` in oracle mode the
  fight's printed lines are byte-identical to the same run without it. A shadow run's `GAPIAUS` lines are byte-identical to the plain
  `--gap-arm iaus` run of the same fights.

**After a binary change.** Records are bound to the simulator's hash. Replaying them under another binary is allowed only as a
measured thing: if every `wfp` and `s0` still reproduces, the world did not move, the states are valid, and the `dfp` differences are
exactly what the code change did to IAUS's reading. That gives a cheap developer report ("what does this change to Generate or a
consideration do on N thousand recorded decisions, in U") with no oracle fight. If any `wfp` differs the records are refused and
collected again. This is marth's "should invalidate any existing runs anyway": nothing old is trusted, it is re-proven or dropped.

## 4. The states depend on the policy: two collection modes and re-collection

The oracle's race at a state answers: "from HERE, taking option a, then the base policy to the fight's end, what is U". Summed
over a policy's own states, the leads of another policy's picks are the first-order estimate of how much better that other policy
plays (the performance-difference identity. It is exact when the states are the NEW policy's, and first order when they are the old
one's and the two policies are close). Two consequences decide the design.

**Shadow mode (new, the main data).** IAUS drives the subject exactly as the IAUS arm of a gap fight does (`IausPolicy`). At each of
his decisions an OBSERVER builds the oracle's option list and runs the race on copies of the fight, records it, and touches nothing:
its seed comes from the strict road's formula (`Mix64` of the fight's race seed, time, option count, `Oracle.h:564`), never from
`F.R`, and it has its own statistics objects. So the states are the ones IAUS really reaches under the current table, and a table
that picks the race's best at those states is a one-step improvement of the current policy. Price: one oracle fight.

**Oracle mode (free by-product).** Every gap measurement already plays the oracle arm. Recording it costs only the write. Its
states are the ones the ORACLE reaches: states IAUS should be getting to. They are useful for the first fit (DAgger's first round is
the expert's states) and suspect later (IAUS is taught about places it does not go).

**The mix.** The fit minimises `shadow regret + lambda x oracle-arm regret`, both per fight. `lambda` is a LABELLED PLACEHOLDER 0.5.
The first real round fits three times (0, 0.5, 1), confirms each on the same fresh fights, records which won, and the number is then
set from that record (sim-derives-the-numbers rule).

**Re-collection (the DAgger loop), per round:**

1. Iteration 0: on the base table T0 (the live table), gap fights with the oracle arm recorded, and the shadow pass. Fit, get T1.
2. Iteration i: on Ti, the same on FRESH seeds. The gap of Ti against the gap of T(i-1) on these fresh fights, paired per fight
   against T(i-1)'s IAUS arm on the same seeds, IS the full-fight confirmation of fit i. Then fit on the last TWO collections
   (older labels were made with an older continuation policy and are dropped. Two is a LABELLED PLACEHOLDER).
3. Stop when: the confirmed gain of the last fit is under `ACCEPT_MIN_J` (one constant, the search's and the gate's), or the fit
   found no accepted move, or 3 iterations ran (a hard cap, so a round is bounded: marth's "not years", and the selftest-never-loops
   spirit). A fit whose confirmation is WORSE beyond 2 se is not kept: the round steps back to the midpoint of its delta once (each
   moved knob half way back), confirms that, and if still worse keeps T(i-1) and stops. Reported loudly, never retried silently.

**Trust region.** First-order validity needs the new table near the old one. One fit may flip the pick on at most a share of the
fit set's decisions (LABELLED PLACEHOLDER 20 %), and a knob never leaves `KNOB_META`'s valid range (`tune_driver.py:1469`).
The first round reports the realized gain over the predicted gain per iteration (the CALIBRATION RATIO). That ratio is the method's
own health number and goes into the ratchet record: near 1 the rewind signal can be trusted further, near 0 the placeholder shrinks.

## 5. Which knobs a re-score can fit, and which need fights (answer 2)

Decided per knob by ONE classifier (`rewind_fit.knob_class`, one reader, principle 12), from two sources: a pinned list of the world's
read sites and a probe on the records.

| Class | Meaning | How it is known | Fitted by |
|---|---|---|---|
| **S** score-only | read only inside `Decide` / `Score`: a class row's curve points, a consideration's exponent, a family multiplier, a shared curve, `actionWeight` | probe: under two probe values the generator's output fingerprint is unchanged on every record | re-score, fast path (the kept `Served` object, `Decide` only) |
| **G** generator-read | read by `MakeSnapshot`, `SimGenerate`, `FillCooldowns` or the facts (the heal scalars `t.*`, spell worth `sw.*`, thresholds, a row scalar the gate carries) | probe: generator fingerprint changes, world fingerprint does not | re-score, full path (`MakeSnapshot(F, ci, sn, T')` then generate and decide) |
| **W** world-read | read through `ActiveTuning()` by the world or the executor, so it changes what an action DOES or which states occur (`World.h` 3 sites, `MoveWorld.h` 7, `Oracle.h` 4 incl. `BlockCooldown` `:180` and the bash cooldown `:536`, `Policy.h:456`, `:503`, `Setup.h` 2) | a PINNED table `WORLD_READ` in the driver with a test that greps those sites and fails when one appears that the table lacks (the `FIXED_FILES` pin's pattern). The probe (world on T', policies on T0, replay with forced picks: `wfp` differs) confirms it | fights only: the existing stages |
| **D** dynamics | read by `Decide` but its worth is in how long a choice is held, not in one pick: `t.momentum`, `t.postureMomentum`, `spotActionMomentum`, the commit window, hard cooldowns (`t.powerCd`) | a named table `REWIND_NOT_FITTED` with a reason per row (the house pattern: `SW_NOT_SEARCHED`, `LOOT_NOT_SEARCHED`) | fights only (`stage_globals`). A one-step label holds the option 2.5 s (`OracleCfg::commit`) and cannot price dithering |
| never | `util.*`, `kit.*` (the objective and the fight's setup: `--opt` already refuses them), 0 / 1 gates (rules, `all_knobs` skips them), the sight-gated knobs (`SIGHT_GATED_CONS`, unchanged), loot, town, worth | existing rules | not this method. Loot and town have no oracle: pass / fail as ruled |

Even for S and G the LABELS depend on the table (the rollouts continue with the base policy, and the states are the base policy's).
A re-score alone is therefore a search step, never a result: section 4's re-collection is what makes it one.

TO ADD a knob to the method: it needs no row. It is classified by the probe. To EXCLUDE one: a `REWIND_NOT_FITTED` row with its
reason. To add a world read site: a `WORLD_READ` row (the pin test fails first).

## 6. The objective, the reachable target, the optimizer (answers 3 and 4)

### 6.1 The cost of a pick

For a decision d and a table T, `pick_T(d)` is the option T's `Decide` puts first, made from the recorded mind (`mfp`'s mind, the
`--regret-alt` rule: one deviation at a recorded state, which is exactly what the race measured). Its cost `r(d, i)`:

- `best` or `standing`: 0. The race could not tell it from the best at p 0.001. This is what stops the fit chasing noise.
- `dropped`: the recorded `lead` (with its `sd` and `n` for the error).
- `pair` / `twin`: the cost of `by` (it is within the pair width of it. The width is reported as the bound).
- `dom`: the cost of `by`, marked a LOWER bound (the dominator is at least as good).
- T's pick is not among the options (the class filter, a hard cooldown) or `failed`: he idles, so idle's cost (review R4's rule
  for alternates, `Oracle.h:893`).

`Regret(T)` = the mean over fights of the sum over the fight's decisions of `r(d, pick_T(d))`, in U per fight, with its standard
error over fights (decisions inside a fight are correlated, so every error and every split is BY FIGHT, never by decision).

**Important decisions** (marth's word, and CA-1 8.1's open question) get a definition: a decision is in the FIT SET when at least one
reachable option is not `standing`. All others cost 0 under every table and are skipped by the fit (they stay in the record for P1).
MEASURED in R1: the fit set's share of all decisions per cell. Iaus-sim-v3 14.2 says most options of a decision differ by less than a
fight's luck, so the share should be small. That is an expectation, not a measurement.

### 6.2 Where IAUS cannot match the oracle by design, and how the fit avoids chasing it

The oracle sees the true world (hidden resists, what is behind a wall, the foe's real cooldowns), plays actions the catalogue lacks
(`Ext`), and is not bound by IAUS's gates where a ruling does not forbid it. Four guards, each mechanical:

1. **The reachable set.** An option is REACHABLE at d when it is a catalogue candidate the generator offered at d (not `ext`), no
   0 / 1 gate vetoed it (`vetoBy` is a `Role::Gate` consideration or a zero family weight: rules stay rules), and its label is not a
   `FIDELITY` row (`tune_driver.py:2226`: the lab's version is known to be kinder than the game's). The fit's target at d is the
   cheapest REACHABLE option, and `floor(d)` is its cost. `Regret(T) - Floor` is what weights can still close. `Floor` is what they
   cannot.
2. **The floor is a code list, not a loss.** Per round the floor is clustered with the existing `classify()` (b) missing gate or
   input, (c) missing behaviour, (d) fidelity, by `Situation()`, and written to the gap ledger with U per fight. Those are asks for
   IAUS code or Harbinger (principle 13: "a missing engine action is a Harbinger ask, not a limit"), never something to tune around.
3. **Regret, not agreement.** Two states IAUS cannot tell apart (the same inputs, a different hidden truth) can have different
   oracle picks. No table satisfies both. Minimising summed regret gives the pick that is best on average over what IAUS can see,
   which is what a capable person with the same information would do. A fit that maximised agreement would bend other weights to
   win one of them. The fit never counts agreement.
4. **The facts are not weights.** The spell regret's cause split (`Oracle.h:905-907`: gate, sight, hand, fact, weight) is kept per
   fit-set decision. A decision whose cause is `fact` (the estimate orders two spells opposite to the world) or `sight` is REPORTED
   with its cost and left OUT of the fit set: bending a weight to cancel a wrong input would be a workaround (principle 10) and
   the fix is the reader.

Overfit to the recorded fights: train and validation fights by seed, the held-out places and books check (`held_out_check`,
unchanged), the class card and potion gates and the J fence (`judge(fence=True)`, unchanged), then the gate. Overfit to the LAB
is not solved here: it is the calibration work's job (`calib_*.py`) and the field's.

### 6.3 The optimizer

Exact re-scoring is the judge: the real `Decide` on the regenerated state, never a model of it. The search over it is greedy and
readable, in the house style of the follow stage:

- candidates per knob: its live value, the compiled value, and a grid inside `KNOB_META`'s range (16 values, PLACEHOLDER, the same
  multiplicative / additive shape `all_knobs` uses, wider: the edge stage's x4 / x0.25),
- a knob is LIVE for the fit when its consideration appears as a `Term` (or its family as a candidate) in at least one fit-set
  decision. That replaces the liveness probes for S knobs at no cost,
- each step: every live knob's whole grid is priced in batched serve passes (section 7), the best (knob, value) by TRAIN regret is
  taken, and it is accepted when the VALIDATION regret falls by more than 2 se paired per fight. Then again from the new table,
- stop: no accepted step, the trust region's flip share is reached, or a step cap per cell (PLACEHOLDER 40),
- every accepted step keeps its evidence: decisions flipped to cheaper and to dearer picks, U per fight train and validation, and
  its three largest `Situation()` clusters with the old and new pick's labels. A reviewer reads "at hp:lo, near:melee, he now
  drinks where he swung" and judges it against principle 13. A step whose story is not what a person would do is an open
  decision, never auto-shipped (the driver's `open_decision`).

Why not a gradient or a convex fit: the pick is an argmax, and `Score.cpp:97-104`'s compensation makes the score non-linear in
the exponents. A joint engine (CMA-ES over the knobs the greedy pass moved plus its near misses, judged by the same exact
re-score) is slice R6, built ONLY if R4's first round measures a stall: reachable regret left above its floor with no single-knob
step that validates.

### 6.4 The oracle gate still decides shipping

The fitted values land in the stage's `kept` (per class) and reach `final_curves()` as the follow stage's do. The round's manifest
then runs `joint` with `--oracle-gate` and `recalib` unchanged. `oracle_gate_check` plays gap fights on its own seeds
(`ORACLE_GATE0` 7801..) with the oracle re-planned on each table, on all 15 cells (the tree-OFF and T1 rows are everyone's
companions). The fit's own regret numbers and its confirmations are evidence and a search score. They are never the shipping
verdict, and no number of a rewind round is compared with an older round's. The ratchet (`run_round.round_record`, the live
table's history `oracle_gap`) gains per round: `rewind.regret` and `rewind.floor` per cell (base and after), the calibration
ratio per iteration, and `lambda`'s ablation in the first round.

## 7. Cost (answer 3). Every figure is an ESTIMATE until the slice named replaces it

Inputs taken from the repo's own records: an oracle fight with the cuts costs about 140 CPU s for a caster and about 40 for the
others, a gap run is 5 fights (4 natural + 1 scenario), the gated joint on 15 cells and 4 worlds is about 80 CPU h, about 5 h wall
on 16 threads, prep is 1.2 h (class-agnostic-rounds-plan.md 3). A plain IAUS fight is milliseconds (iaus-sim-v4.md 6.3).

`base-off` (melee-off, ranged-off, mage-off: one caster), 4 worlds:

| Item | CPU | Wall, 16 threads | Basis |
|---|---|---|---|
| one collection arm, 12 seeds (8 train + 4 validation, PLACEHOLDER) | 12 x 4 worlds x 5 fights x (40 + 40 + 140) s = about 14.7 CPU h | about 0.9 h | ESTIMATE from the per-fight figures |
| iteration = oracle arm + shadow arm | about 29 CPU h | about 1.8 h | the shadow observer is assumed to cost one oracle fight. R1 MEASURES it |
| three iterations | about 88 CPU h | about 5.5 h | hard cap of section 4 |
| the fits | under 1 CPU h each | minutes | ESTIMATE: fit set under 100k decisions a cell, `Decide` on a kept state tens of microseconds, 250 knobs x 16 values x up to 40 steps with batching. R2 MEASURES microseconds per decision and the fit set's size and REPLACES this row. If the measured figure is over 5 CPU h a fit, R3 stops and reports before building the search |
| prep + joint with the oracle gate + recalib | as today | about 6.5 h | unchanged stages |
| **round total** | | **about 12 h** | |
| today's `base-off` (classes, edge, follow, joint, recalib) with the gate | | about 20 h (15 + 5) | class-agnostic-rounds-plan.md 3, itself an estimate |

What the hours buy is larger than the 8 h: today's search moves at most `max_knobs` 250 values one at a time on whole-fight U with
6 to 48 seeds of signal per value, and the rewind fit moves every live knob against some hundred labelled decisions per fight.
And the second kind of saving is the one marth named: once records exist, another fit (a new grid, another `lambda`, a changed
exclusion, a developer's "what does my code change do") is minutes, with no fight. The last collection of round N (made on the
table that shipped) is round N + 1's iteration 0 when the binary and world are unchanged (the store serves it).

Disk: about 10 KB a decision before compression. ESTIMATE 0.5 to 4 GB a collection uncompressed. R1 MEASURES it and states the cap.

## 8. How it slots into CA-1's rounds

- **A stage, `rewind`,** in `tune_driver.py`, beside `follow` (it is a search engine for existing rounds, not a new kind of round).
  Glue only in the driver (collection through `jmany` / the store, the stage's summary, the readers). The fit's logic lives in a new
  file `tools/iaus_sim/rewind_fit.py` (pure functions over records and serve results, unit-tested with a synthetic record). The
  driver is 4,547 lines: nothing but glue goes into it.
- **Readers.** `final_curves()` gains one loop for `stages.rewind.kept` after `follow`'s (one value per knob, the same `have`
  rule). `rerun_after` gains "rewind moved the table after the joint graded it: joint". Shared (G-class) values wait for R5 and
  enter through `final_sets()` AND `rerun_after` together (MAP "DRIVER GATES" names this exact trap).
- **Manifest** `rounds/base-off-rewind.json`: `--classes melee-off,ranged-off,mage-off --stages prep,rewind,joint,recalib,summary
  --oracle-gate`, `ships` the three cells, `needs` worth, the same `blocked` text as `base-off` until CA-3 lands, plus review
  F6's fidelity item (a `-off` subject must fight beside `-off` companions) which blocks both. `base-off` stays as it is: the
  first real round runs BOTH manifests from the same live base into two `--out` folders, and the gate's numbers of the two
  (same round, same binary, same seeds) say which engine found the better table. That comparison is inside one round's
  parameters, so it is allowed by the standing rule. Only one of them is applied (`table.py apply` refuses a second on a moved base).
- **`run_round.py`:** no new path. `round_delta` reads `ship_state()` as before. `round_record` adds the `rewind` block of 6.4.
- **The live table** is the base (T0) through `--live` / `live_wrapper_args` exactly as for any round. The DAgger iterations'
  tables T1.. exist only inside the round's `--out`. Nothing is applied until the gate passed.
- **Spot checks** (marth: "I'd just spot check"): no old run is re-validated wholesale. `revalidate` stays a record. After the
  first rewind round ships, older rounds' numbers are history only.

## 9. Traps (each one is a line in the coder's brief)

- **T1. The race draws from the fight's generator** (`Oracle.h:564`, off the strict road). A replay that skips the race must still
  make that draw, in the same place, and compare it with `s0`. A shadow observer must NOT make it. Mutants in P3 pin both.
- **T2. Order of side effects in `Serve`.** `Decide` mutates `c.mind` (`:787`), `MoveNoteRanked` and `IausPolicy::Account` run
  before the race, `Apply` can fail and return (`:936`). The replay keeps every line and replaces only the race call. Do not
  write a second, shorter `Serve`.
- **T3. `Served` holds string views into its snapshot** (`Policy.h:24`). The serve loop keeps whole `Served` objects alive per
  decision, never a copied candidate list.
- **T4. Threads.** S5-F's log records that the oracle's output at 1 thread differs from 8 on main already ("orc_off 1!=8
  pre-existing"). Records are made and replayed at `--threads 1` per process (as `gap_cmd` does), parallel across processes. R1
  states whether a record made in one process replays in another on the same host with 0 differences, and stops if not.
- **T5. `AltTable` carries no class row.** Today an alternate is a `--set` list plus weight overrides. A candidate table for a
  class knob needs its `Profile` (curve overrides, weights, family weights), its `ClassGate` when a row scalar feeds the gate,
  and the posture curves, built by the SAME functions the header's `--curve` arguments go through (`ApplyCurveSpecs`,
  `g_curveTable`, `Setup.h` / `RealClasses.cpp`). One builder, called for the base and for every candidate, or P2 cannot hold.
- **T6. Store keys.** A record run needs its own key part (`rewind:<v>:<mode>`), and a cache hit whose record file is missing
  or whose header does not match is a loud stop, never an empty data set (principle 7). `key_of` / `ident` / `norm_text_key`
  are every stored key: do not change them for existing results (MAP "cost cuts": a change orphans every round).
- **T7. Output stability.** A new stderr line of a normal run must be a `STDERR_LINES` row. A new stdout column must be in
  `store.norm_output` / `TIMING_COLUMNS` handling, or one binary's behaviour id differs from itself.
- **T8. `gen_class_files.py:12-27`** compares shipped values with the summary's per-class rows. A value whose source is the
  `rewind` stage must pass those checks (read them before adding the reader), and values still come ONLY from `final_curves()`.
- **T9. The mind.** Alternates decide from the RECORDED mind, copied before the base table decided (`mind0`, `Oracle.h:784`).
  A chained per-table mind looks more faithful and is wrong for these labels (the race measured one deviation from the
  recorded history) and makes decisions dependent on each other, which would kill batching.
- **T10. Rank.** The lab decides at rapport rank 5, whose compiled sharpness row is pool 1, tau 0: always the best
  (`native/iaus/Catalogue.cpp:536-537`, read for this plan. That `RankRow(5)` selects that row was not read). So the fit is of
  the best-pick behaviour and the lower ranks' softness stays a design layer on top. If a table ever changes that row, the
  re-score still reproduces the roll (a pure function of seed and epoch) and the fit's report must say so.
- **T11. The oracle arm under `--oracle-subject-only`.** Records are of the SUBJECT only (ci 0), as the gap is. Companions play
  IAUS under the base table in both arms.
- **T12. Open backlog on this ground:** `Docs/REVIEW-BACKLOG.md` MFO-B937..B947 (reuse across tables, the fixed gate seeds,
  `stage_joint`'s gate wiring untested, `liveness_ctx`, `U_SCALE`), "S1A-DRIVER" F8-F12, "TUNE-FOLLOWUP" F5-F8. Read before
  touching the driver. The fixed gate seeds (B94x) matter more once a fit is confirmed many times: the confirmation seeds of
  section 4 must never be the gate's.
- **T13. Do not fit on the gate's or the confirmation's seeds.** Seed blocks are named constants in one table (`REWIND_SEEDS`:
  train, validation, per-iteration fresh), disjoint from `GAP_SEEDS0` 6001.., `FOLLOW_FRESH0` 7001.., `ORACLE_GATE0` 7801.. by
  a test.

## 10. Slices (answer 5)

Author Opus, review Opus, for every slice (the `tools/iaus_sim` rule). R1 and R2 are new mechanisms: full adversarial review.
R3 to R5 are logic inside the driver's existing shape: one review pass, the author's fix round, the coordinator's diff read.
Each slice: its own branch off main, disk log under `_agentlogs/mfo/`, local build green, `tools/iaus_sim/run.sh` CLI checks,
`test_tune_driver.py`, `live/test_live.py`, `tools/iaus_harness/run.sh` all green on the final SHA, MAP.md entry in the same change.

| Slice | What | Size (ESTIMATE) | Files | Waits for |
|---|---|---|---|---|
| **R1** record + replay + proof | `Rewind.h` (layout, writer, reader, fingerprints). `Race` keeps `by`. Recorder and race source in `OraclePolicy::Serve`. Shadow observer for the subject. Flags `--rewind-record <file>`, `--rewind-mode oracle|shadow`, `--rewind-replay <file>`, `--rewind-check` | 600 to 800 lines C++, 150 of checks | NEW `tools/iaus_sim/Rewind.h`. `Oracle.h`, `Policy.h` (the observer's call site), `sim.cpp` (flags, dispatch), `run.sh` (CLI checks), docs, MAP | **S5-F's merge** (it rewrites the same dump block and `Choose` call sites of `Oracle.h`, 66 lines) |
| **R2** re-score serve + knob classes | `--rewind-serve`: replay the records once, keep the decision states, then read candidate tables from stdin (curve specs and sets, batched) and print per table and fight the regret, the floor, the flips. The one table builder of T5. The S / G / W probe. MEASURES microseconds per decision, the fit set's share, the record size | 500 to 700 lines C++ | `Rewind.h`, `Oracle.h` (`AltTable`), `Setup.h` (the builder, if it must be factored: report first), `sim.cpp`, `run.sh`, docs, MAP | R1 |
| **R3** the fit and the stage | NEW `rewind_fit.py` (cost rule 6.1, reachable set and floor 6.2, greedy search 6.3, evidence rows, `knob_class`, `WORLD_READ` pin, `REWIND_NOT_FITTED`, `REWIND_SEEDS`). Driver glue: `stage_rewind`, the `final_curves()` loop, `rerun_after`, store keys, the ledger's floor section. Runs ONE iteration | 700 lines Python, 400 of tests | NEW `tools/iaus_sim/rewind_fit.py`. `tune_driver.py`, `test_tune_driver.py`, `store.py` (only if a record blob needs a table: report first), docs, MAP | R2. The pure fit logic and its tests can start on a synthetic record before R2 lands |
| **R4** the loop, the manifest, the first round | iterations and confirmation (section 4), the step-back rule, the calibration ratio, `lambda`'s ablation, `rounds/base-off-rewind.json`, `round_record`'s `rewind` block, a `--smoke` round end to end, then the first real round beside `base-off` and the measured cost table | 300 lines Python, docs | `tune_driver.py`, `rewind_fit.py`, `live/run_round.py`, `rounds/base-off-rewind.json`, `live/test_live.py`, docs, MAP | R3. The REAL round also waits for CA-3 and the F6 fidelity item (they block `base-off` itself) |
| **R5** shared values | G-class shared knobs through the fit, on records of all 15 cells, into `final_sets()` and `rerun_after`. Manifest `globals-rewind` | 250 lines Python | `tune_driver.py`, `rewind_fit.py`, `rounds/globals-rewind.json`, tests, docs | R4, and the `globals` manifest's own blocker (its winners are not in `final_sets()` yet) |
| **R6** joint engine, ONLY on a measured stall | CMA-ES (or pair moves) over the moved knobs and near misses, judged by the same serve | 300 lines Python | `rewind_fit.py`, tests | R4's first real round saying it is needed |
| **R7** orders (places and modes) | records of the ORDER race (`Oracle.h:645-770`), S5-F's order tables, the movement pass's spot and hold weights as knobs | 500 lines | `Rewind.h`, `Oracle.h`, `rewind_fit.py` | S5-F merged, AND the rounds going road-on (CA-1 8: "road-off now") |
| **R8** classes | the same stage for the class cells (`--for-class`, the T1 rows first as today's order) | manifests and a run, little code | `rounds/*.json` | marth's order: IAUS without classes first |

### Acceptance checks

**R1** (all in the report, pasted):
1. P1 on a smoke set: 3 cells x built-in world x 2 seeds, both modes: 0 differences, with the count of decisions checked.
2. P3: each of the three mutants fails the check, with the first differing field named.
3. P4: with no rewind flag, the S1a witness battery's behaviour ids equal main's for every scope, and the CLI pins are unchanged.
   Oracle-mode recording leaves the run's stdout byte-identical. A shadow run's `GAPIAUS` lines equal the plain IAUS arm's.
4. T4 answered with a measurement (record in one process, replay in another, 1 thread each: 0 differences).
5. MEASURED: the shadow pass's CPU against the oracle arm's on the same fights. Record bytes per decision. Decisions per fight
   per cell. Replay CPU per fight.
6. A record whose header does not match the replaying binary, world or arguments is refused with the field named.

**R2:**
1. P2: the recording table as the candidate returns `ip` at every decision of R1's smoke set: 0 differences. Through BOTH paths
   (the S fast path and the full G path) for a table that is the recording table.
2. Agreement with the existing screen: on fights run with `--regret-alt "<sets>"`, the serve's regret for the same `<sets>` equals
   `SPELLFIGHT`'s alternate column restricted to cast decisions, to the printed precision (the old screen is the oracle of the new one).
3. A candidate table priced in a batch of 64 gives the same numbers as priced alone.
4. The probe classifies a known S knob (a class row's `.w`), a known G knob (one `t.*` heal scalar) and a known W knob
   (`blockCooldownSec` or the bash cooldown) correctly, and the `WORLD_READ` pin test fails when a site is added.
5. MEASURED microseconds per decision per path, and the fit set's share. Section 7's fit row is replaced.

**R3:**
1. Synthetic record tests: the cost rule for every `st`, the reachable filter, by-fight errors, the seed-disjoint test (T13),
   a planted knob whose better value is known is found, a planted noise knob is NOT accepted on validation.
2. A `--smoke` run of `prep,rewind,joint,summary` on one cell ends with `ship_state()` naming the stage's values, and
   `gen_class_files.py` writes them (T8).
3. Without the `rewind` stage in `--stages`, a smoke round's store keys and `summary.json` are byte-identical to main's.
4. The ledger shows `Regret`, `Floor`, and the floor's (b) (c) (d) clusters with U per fight.

**R4:**
1. The loop stops by each of its three rules in tests (gain under the bar, no move, the cap), and the step-back rule fires
   on a planted bad fit.
2. A `--smoke` `base-off-rewind` round through `run_round.py --round` applies to a scratch live table and writes the `rewind`
   record block.
3. The first REAL round: both manifests from one base. The report holds the gate's verdict and gap per cell for each, the
   calibration ratio per iteration, `lambda`'s ablation, the measured wall and CPU per item of section 7. marth reads the
   accepted steps' stories (6.3) before anything is applied.

### What must wait for S5-F's merge

- **R1** (and so the C++ chain R2): it edits the same region of `Oracle.h` S5-F rewrites (the dump block after the race, the
  `Choose` call sites, the order race's dump) and S5-F is a freeze candidate for the simulator binary. R1 after S5-F means one
  rebase fewer and one binary change fewer. If S5-F stalls, R1 can go first ONLY with the coordinator's say, and then S5-F
  rebases over a hook that is two calls in `Serve`.
- **R7** entirely (order records are S5-F's tables).
- Does NOT wait: this document, `rewind_fit.py`'s pure logic with synthetic records (the front half of R3), the manifest drafts.

## 11. Actor-generic (the end goal is every NPC)

- The record's core has no follower-only field. A decision is (an actor's state, his candidates, what each option was measured to
  be worth). Rapport rank is one input of `TickIn`, the class is the gate and the profile, orders and gambits are not in it. A
  bandit's or a guard's decisions record the same way once the lab plays them with IAUS.
- The LABEL source is pluggable: today the rollout oracle under the party's utility. For other NPCs the utility is the actor's own
  (needs, morality, aggression, confidence), and the same record, replay, re-score and fit apply with another `Utility`. The
  objective is in the header so a record can never be fitted against a utility it was not made with.
- What does NOT generalise yet, said plainly: the oracle's utility is the PARTY's (`UtilityTeam`: the player alive, the team's
  win), the cells are follower classes, and the reachable set leans on the class filter. Those are the follower layer on top.
- The same replay is the natural reader of FIELD decisions later (the game's own decision dumps, with no oracle label): "what
  would the new table have picked at the 5,000 decisions of last night's session" needs the state, which the game cannot
  regenerate by replay. That road needs a real snapshot writer in the DLL and is NOT this plan. Named so nobody assumes it.

## 12. Not verified (the coder checks these first and reports before building on them)

- That a fight replayed in a second process reaches bit-equal float state (P1 is the test. If it fails on main's own
  non-determinism the method stops at R1 and the finding goes to the reviewer).
- That nothing inside the native pure layers reads a global tuning instead of its `Tuning&` parameter (the S / G / W split
  assumes the world reads `ActiveTuning()` and a policy reads its own). The 17 `ActiveTuning()` sites were counted by grep, not read.
- That `detail::RankRow(5)` selects the pool-1 row of `Tuning::sharp` (T10: the row itself was read, the index mapping was not).
- The shadow observer's price (assumed one oracle fight), microseconds per decision, the fit set's share, record size: all of
  section 7 below the per-fight figures.
- The per-fight oracle figures themselves are the CA-1 plan's estimate from iaus-sim-v4's measurements, not re-measured here.
- That `ApplyCurveSpecs` can build a second class row beside the active one without a refactor (T5). If it cannot, that is a
  report, not a silent refactor (scope rule 1).
- S5-F's final shape: read at `6b7bdc7d`, still marked WIP, its docs not written.

## 13. Decisions for marth (to be asked interactively by the coordinator, none blocks R1)

1. The step cap of 3 iterations a round, and whether a round that hits it with gain still coming may run a 4th.
2. Whether the first real round runs BOTH engines (about 20 h + 12 h, one comparison inside one round) or the rewind engine only.
3. A fit step whose story fails "would a real person do this" but lowers regret: held as an open decision (this plan's
   default) or dropped outright.

### 13.1 marth's answers (2026-12-15)

1. Iteration cap: "Allow a 4th if gaining". A 4th iteration runs only when the 3rd still cut regret beyond noise. Never a 5th.
2. First real round: "Rewind only, we would have no need to compare to a current style fitting since we know oracle is best and have the distance to it". No head-to-head with today's search. The oracle gate and the gap record are the measure.
3. A fit step that fails "would a real person do this": "I need an example, but if there are exploits teh oracle uses, we need to alter teh goal to avoid them". So an exploit is fixed at the GOAL (the oracle's objective or its allowed actions), never by holding or dropping single fit steps. R1/R3 must log every regret label whose oracle pick looks exploit-shaped (see the coordinator's examples to marth: cheese positions where a foe cannot reach him, leaning on a known enemy AI pathing fault, knowledge the follower could not have) into a review list for an objective change.
4. marth on the exploit examples (2026-12-15, verbatim): "Cheese positions are allowedm the oracle can know, but iaus can guess just like a human, timing is limited organically by animations anyway". So: cheese positions (a spot a foe cannot path to) are legitimate play and stay in the oracle's goal. The oracle keeps its full knowledge; IAUS closes that part of the gap by guessing like a person would (inference from what it sees), never by being handed hidden facts. Timing needs no cap: animations limit it. No objective change is needed for these examples; the exploit review list stays for anything else that looks unlike a person.
