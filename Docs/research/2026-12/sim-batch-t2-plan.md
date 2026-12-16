# Sim batch T2: will-work first sight, class report metrics and the shape gate, unfinished classes out of the sim

PLAN ONLY (Fable 5.2, 2026-12-15). No code was edited. A fresh Opus agent codes this, another Opus reviews it.
Written against origin/main `72e64f7f`. Every `file:line` below was read on that commit. Line numbers drift, so grep the symbol first.

Sources: `_agentlogs/mfo/t2-diagnosis.md` (the Warlock ctrlFail finding and the sim suspects), `Docs/research/2026-12/t2-classes-audit.md`,
`Docs/research/2026-11/iaus-sim-v4.md` 27 and 28, `tools/iaus_sim/live/README.md`, `Docs/research/2026-12/oracle-rewind-plan.md`,
CLAUDE.md principles 12 and 13.

## 0. The short version

| Item | What changes | Where | Baselines |
|---|---|---|---|
| C | A class that is not `Classes::Choosable` is not a cell of any run unless `--unfinished` is given | `Setup.h`, `RealClasses.cpp`, `sim.cpp`, `tune_driver.py` | none move (the three committed baselines are the 15 Beta 1 cells) |
| B | Four metrics are redefined. Class bands stop being pass or fail. The gate is the shape check | `World.h`, `sim.cpp`, `Playstyles.h`, `Results.h`, `tune_driver.py` | the three baselines are rewritten once, only the named metric keys move |
| A | DROPPED (marth 2026-12-15, section 3). Was: a will-work answer that is still being measured holds back a cast whose whole value hangs on it, for that lap only | `native/iaus/Estimate.h`, `native/iaus/Generate.cpp`, `native/iaus/Candidates.cpp`, `native/cast/WillWork.cpp`, `Fire.cpp`, `Auto.cpp`, sim `Policy.h`, `World.h` | the three baselines are rewritten once more (behaviour) |

Commit order is C, then B, then A, one commit each, so every baseline move has one cause. AS BUILT: C, then B. A was dropped by marth's ruling
(section 3); B carries the control-fail split that replaces it. Tier: A's DLL half is tier B by shape
(logic inside an existing mechanism, no new cross-thread state, no seat, no co-save, no ABI). The sim half is Opus work by the standing rule.

## 1. Item C: unfinished classes are not run

marth: "we will grey out any unfinished class and not run it in the sim until its ready".

### 1.1 Facts

- The predicate exists: `Classes::Choosable(const ClassDef&)` at `native/classes/Classes.h:175` (header-only constexpr, `TierChoosable` and `Finished`).
  `tools/iaus_sim/RealClasses.cpp:10` already includes `classes/Classes_internal.h` and walks `C::kTable` at `:110`. It does not call `Choosable` today.
- Not choosable on `72e64f7f`: `ranger` (`ClassTable.cpp:189`, H-MARK), `wizard` (`:199`, G11), the eight T4 classes and `dragonborn` (tier). 11 classes.
  Choosable: 3 T1, 9 T2, 12 T3, plus the 3 tree-OFF base cells. 27 cells.
- Where an excluded class can run today:
  - `sim.cpp:1033` `--classes real` and the default (`only` empty) is every one of the 38 cells (`sim.cpp:1219`, `:1195` rating-only, `:426`, `:522`, `:585` the report loops, `:385`).
  - the scenario lists: `sim.cpp:228`, `:285`, `:391` filter on `s.parked` only. `Scenarios.h` has `nightingale` and `listener` subjects (both parked, both T4).
  - `tune_driver.py:167` `NEW_CELLS` (23 names, hand-written) under `--cells all` (`:4398`, `:4450`). `live/gen_class_files.py:91` falls back to `T.NEW_CELLS`.
- The committed baselines (`baseline_builtin.txt`, `baseline_v3_builtin.txt`, `baseline_v4_builtin.txt`) are the 15 Beta 1 cells (`#meta classes=`). All 15 are choosable.

### 1.2 Mechanism

1. `Setup.h:18` area: `SimClass` gets `bool choosable = true;`.
2. `RealClasses.cpp:111` loop: `c.choosable = C::Choosable(d);`. The three tree-OFF cells (`:197`) set `c.choosable = true` (they copy a T1 row, say so in a comment).
3. `sim.cpp`: one global `g_unfinished` (next to `g_parked`, `Playstyles.h:216`, or in `sim.cpp`), one flag `--unfinished` parsed next to `--parked` (`sim.cpp:991`).
   ONE helper `RunsAsCell(const SimClass&)` = `c.choosable || g_unfinished`. Every loop that builds a list of cells calls it and nothing else tests `choosable`.
   - `--classes real` and the empty default: the cells are the classes with `RunsAsCell`.
   - A slug NAMED in `--classes` or `--opt-class` that fails `RunsAsCell`: exit 2 with `class <slug> is not finished (Classes::Choosable): pass --unfinished to run it`.
     Put it in the B711 block (`sim.cpp:1160-1164`). Never a silent drop.
   - Scenarios: the three filters skip a scenario whose subject class fails `RunsAsCell`. `fs.cls` is known only after `make`, so add a `const char* subject` to
     `Scenario` only if the coder finds no cheaper read. The cheap read: both T4 scenarios are already `parked`, so make `--parked` without `--unfinished` skip them
     through the same helper at `sim.cpp:391` where `fs.cls` is in hand, and at `:228` / `:285` by slug.
4. `allClasses` keeps all 38 rows. Exclusion is a filter on which cells RUN. Companions (`ClassBySlug`), `Mastered()`, the curve table rows and the
   class indices all read the full table.
5. `--print-choosable`: prints one line, the comma list of the cells with `choosable` (the 27). `--print-classes` output is NOT changed
   (`tune_driver.py:1645`, `:1924`, `tools/tune_app/mfo_tune/catalog.py:27` and `live/run_round.py:132` read it).
6. `tune_driver.py`: `--cells all` means the choosable cells. At start, when `A.cells == "all"`, read `--print-choosable` from `A.bin` once and set
   `NEW_CELLS` to the names of the hand list that are in it (order kept). New driver flag `--unfinished`: keeps all 23 and adds `--unfinished` to `A.sim_flags`
   (the place `--parked` is added, `:4454`). `summary.json config` records `unfinished` beside `cells`. `gen_class_files.cells_of` needs no edit
   (it reads `cell_list`. Its fallback at `:91` is for old summaries only).

### 1.3 Traps

- The class report seeds a cell's fights with the cell's INDEX in the narrowed list (`sim.cpp:1237`). A `real` run therefore plays different fights for every class
  after the first excluded one. No committed number is a `real` run. Say it in the doc section. Do not "fix" the seeding in this batch.
- The rating battery is seeded by tier and cell only (`Rating.h:42`), so a tier's fights do not depend on who else runs. Nothing to do. CLI check 102 proves it.
- `--cells all` rounds made before this batch name 38 cells in their summary. `carry_over` already refuses another binary's summary unless every behaviour id is equal.
  Do not add a migration.
- T3 choosable classes have PARKED playstyles (first drafts, `Playstyles.h:120`). C does not change that. They run in `real`, their bands stay off without `--parked`.

### 1.4 Acceptance

- `run.sh --compare` on each of the three baselines: `0 metric(s) changed` (C alone moves nothing).
- New `SIM_CLITEST` checks in `run.sh`: `--print-choosable` lists `knight` and not `ranger`, `wizard`, `arch-mage`, `dragonborn`. `--classes ranger --seeds 1` exits non-zero
  with "not finished". `--classes ranger --unfinished --seeds 1` prints a HEADLINE. `--classes real --seeds 1` covers no excluded slug.
- `test_tune_driver.py`: `--cells all` on a fake binary whose `--print-choosable` omits two names gives a `cell_list` without them, and with `--unfinished` gives all.
- `test_live.py` passes unchanged.

## 2. Item B: the class report's metrics, and the shape gate

### 2.1 The four metrics

Rule for all four: the OLD reading stays under a new name, so old tables stay readable. The band's metric name gets the new meaning.
New tally fields go into the `S(...)` aggregation list (`sim.cpp:70-89`) or they silently read 0.

| Metric | Today | New definition | Old reading kept as |
|---|---|---|---|
| `powShare%` | `sim.cpp:149`: seconds in `Act::Power` over seconds in Swing + Power (a power body is 1.55 x longer) | STARTED power attacks over started swings + power attacks of the subject. The unit of the ch.18 window (`World.h:1205` counts the same event). `-1` under 8 started attacks in the cell | `powTime%` |
| `pow/min` | `sim.cpp:196`: every power attack he starts (`World.h:1202`), the engine's own draws included | only the power attacks his ROW or his IAUS pick fired (`StartSwing`'s `fromIaus`, `World.h:1198`). That is what the 10 s per-rule cooldown bounds | `powAll/min` |
| `prio%` | `sim.cpp:92` / `:125`: the PARTY's kill order (anyone's kill) | his own choice: of the hostile acts the subject STARTS (swing, power, shot, hostile cast) while at least one priority foe (tag healer, caster, archer) AND at least one other foe are up, the share aimed at a priority foe. `-1` with no such act | `killOrd%` |
| `contact%` | `World.h:1861`: any up foe within 260 u, no cause | unchanged total, plus the split below | (same name) |

The contact split (memory "contact card needs a cause": rushed, hallway, chosen). In `PlaystyleTally` (`World.h:1859`), per step in contact:

- `contact.corner%`: he is cornered this step. Use the reader that feeds `pathCorneredSec` (`World.h:309`, `sim.cpp:182`). One reader, do not write a second test.
- `contact.rush%`: not cornered, and this contact episode was opened by the foe. Decide once at the episode's first step and latch it until contact ends:
  over the last 1.0 s the foe closed more of the gap than he did (projected displacement along the line between them). Keep a 1 s position history per subject for this.
- `contact.chosen%`: the rest. He walked in, or he stays with room to leave.

The three sum to `contact%`. Bands of the classes that must keep their distance (`ranged`, `mage`, `archer`, `evoker`, `conjurer`, `healer`, `warlock`, and the parked
rows that say `atMost("contact%"...)`) switch to `contact.chosen%` with the same number. Bands that ask for presence (`knight`, `warrior`, `mercenary` `atLeast`) keep `contact%`.
`thief` keeps `contact%` (dagger when close is his card).

All new keys go into `Results.h` (`SchemaMetrics` `:141`, the direction table `:160-170`) and the driver's schema map (`tune_driver.py:1092`).

NOT in this batch (named so nobody adds them): the `MixGate` window fix (`World.h:1135`, the gate is inert under 8 attacks), the `--class-kit` default for
`summonUp%`, a class target lean for IAUS, the Thief noise carrier. Each is its own card.

### 2.2 marth's ruling, and what it changes

marth 2026-12-15, verbatim: "Right the oracle is teaching each class how to play its class the best. So if its numbers differ from whatever ruling I have, thats
probably ok as long as teh overall shape of actions represents what that class is supposed to be".

So a band's number is the CARD's description of the class. It is no longer a pass or fail line. What is gated is the SHAPE: does the class oracle play
like the class, and does IAUS play it the way the oracle does.

What stays hard, unchanged: the oracle's `forbid` bits and `ClassRefuses` (they are abilities and rulings, not numbers, `Oracle.h:290`), and the five
correctness rulings of `Results.h:31` (`R-NO-SPLASH`, `R-BAD-FACTS`, `R-INVALID`, `R-BUDGET`, and see open question 2 for the two mage-melee rows).

### 2.3 Who reads the bands today (all of them, checked)

| Reader | Where | Today | After |
|---|---|---|---|
| `ClassRulings()` | `Results.h:43-50`, written at `:212-217` | every band is a ruling `P-<class>-<n>` with `pass` | same rows, plus `"informational":true`. `pass` stays (it now means "inside the card"). Schema fields only added |
| `Persona()` / `BandCredit()` | `Playstyles.h:222-237` | mean credit against the card, 0..100 | unchanged. It IS the card-shape score (`pers.I`, `pers.O`) |
| the gap pass | `sim.cpp:1296-1310` | prints `pers.I` (from the class report's natural cell) and `pers.O` (from the gap fights) | unchanged row, plus the `SHAPE` line of 2.4 |
| `load_cards()` | `tune_driver.py:1140-1166` | parses the bands | unchanged |
| the card gate | `tune_driver.py:1236` `card_potion_gate`, `:1266` `card_potion_read`, `:1334` `final_card_check` | PER BAND: no band may end further outside its bound than on the start table (tolerance `CARD_SLACK`, `:1093`) | aggregate, 2.5 |
| the class card read | `tune_driver.py:4079-4119` | per band, same rule | aggregate, 2.5 |
| the oracle gate | `tune_driver.py:2784` `oracle_gate_check` | the gap only | plus the shape verdicts, 2.5 |
| dashboards | `tools/iaus_dash/dash.py:245`, `:363`, `:418`. `tools/tune_app` reads no ruling | display of `pass` counts | no code change. A relabel ("inside the card") is a tier C follow-up |
| docs strings | `tune_driver.py:78-80`, `:1125` | "no band may end further outside" | rewritten to the new rule |

### 2.4 The shape gate in the sim

One table, in `Playstyles.h` after `Persona` (principle 12: "to change a shape threshold, edit `kShapeGate`"):

```
struct ShapeGate { double oracleMin, iausMin; };
inline constexpr ShapeGate kShapeGate{ 60.0, 70.0 };   // BOTH PLACEHOLDERS, derived by the run of 2.6
```

One new function beside `Persona`:

```
// How much of the class's shape IAUS shows, 0..100 (-1 = no sample). Per band of the card: full credit when IAUS is inside the card's bound
// OR where the oracle is. credit = max(BandCredit(band, I), 1 - |I - O| / max(5, 0.5 * |bound|)), clamped to 0..1.
// A band whose metric has no sample on either side is skipped. Fewer than half the bands sampled = -1.
double ShapeMatch(const std::string& cls, const std::map<std::string,double>& iaus, const std::map<std::string,double>& oracle);
```

The scale is `BandCredit`'s own (one definition, call it from both). A two-sided band uses the nearer bound.

In the gap pass (`sim.cpp:1298-1310`), per class, from the SAME gap fights (`r.iaus` and `r.orc`, the pair `ORCSURV` already reads):

```
SHAPE <class> pers.O <x> pers.I <y> shape.I <z> => OK | ORACLE-OUT | IAUS-OUT | NO-SAMPLE
SHAPEBAND <class> <metric> card [lo,hi] iaus <v> oracle <v> credit <c>      (one per band: the sheet marth reads)
```

- `ORACLE-OUT`: `pers.O < kShapeGate.oracleMin`. The teacher is out of character. That is a finding about the card or the oracle's constraint set, for marth. It is
  never an IAUS failure and never something to tune toward.
- `IAUS-OUT`: the oracle is in character and `shape.I < kShapeGate.iausMin`.
- Do not change the existing table row (`:1310`). The driver and old logs read it. New line kinds are safe (the `ORCSURV` pattern).
- `ClassGapRow` (`Results.h`) gets `persO`, `shapeI`, `shapeVerdict`. The results file gets them under `gaps` (fields only added).
- The sim's `CHECKS:` line (`sim.cpp:1349`) is NOT changed and the exit code does not read the shape. `CHECKS` is the binary's own correctness
  (bad facts, invalid picks). The shape is a gate of a ROUND, read by the driver. A 4-fight gap pass is too noisy to fail a run on.

### 2.5 The driver

1. `card_potion_read` (`:1266`): the per-band rows are still computed and written (`verdict` becomes `"info"` plus the old distance numbers), but `fails` no longer
   gets a band row. The class identity test is ONE aggregate: persona of `new` against persona of the start table, both computed in Python from the two
   `play_metrics` reads with `band_viol` / `band_scale` (already the mirror of `BandCredit`, `:1168-1175`. Add a `persona()` beside them and a test that it equals
   the sim's `persona` metric on a fixture). FAIL when `persona(new) < persona(start) - max(SHAPE_SCREEN_DROP, 2 se)`.
   `SHAPE_SCREEN_DROP = 10.0` PLACEHOLDER (points of persona). se: propagate the per-metric se of both reads through the credit
   (`sqrt(sum((se_m / scale_m)^2)) * 100 / n` for the bands outside or within one scale of a bound, both tables, in quadrature).
   This is a cheap SCREEN during the search (no oracle). It must be loose, because a move toward the oracle can leave a card number.
   The fail-closed "no band had a sample" error (`:1247`) stays. The potion half of the function is untouched.
2. `oracle_gate_check` (`:2784`): its gap runs already play IAUS and the oracle on each table. Parse the `SHAPE` lines of those same texts (a parser next to
   the gap reader). A CELL fails when its verdict on table `b` is `IAUS-OUT` and on `a` it is not. `NO-SAMPLE` on `b` fails closed. `ORACLE-OUT` on `b` never fails
   the round: it becomes an `open_decision("the class oracle is out of character for <cls>", ...)` with the `SHAPEBAND` sheet, so marth rules on it.
   The verdicts go into the gate's result dict and the history entry (`oracle_gap` gets a sibling `shape`).
3. The class card read (`:4079-4119`): same aggregate as 1, same constant.
4. `CARD_SLACK` stays only as the info rows' tolerance. Rewrite the rule text at `:78-80` and `:1125`. Round manifests' `gate` strings
   (`tools/iaus_sim/rounds/*.json`) that say "oracle gate" gain "and the shape gate".

### 2.6 Placeholders, and how each is derived (not in this batch)

| Constant | Placeholder | Derivation |
|---|---|---|
| `kShapeGate.iausMin` | 70 | the measure's own noise ceiling: `ShapeMatch` of the ORACLE on seeds A against the oracle on seeds B (same class, same world), per class. Threshold = the lowest class's self-match minus 2 se, rounded down |
| `kShapeGate.oracleMin` | 60 | marth reads the `SHAPEBAND` sheet of each Beta 1 class once. The threshold is the lowest `pers.O` of a class he accepts as in character, minus 2 se. Old numbers for scale (`iaus-classes.md` 4.1, an older world and oracle): 50 to 100, Thief 35 to 50 with stealth off |
| `SHAPE_SCREEN_DROP` | 10 | twice the largest seed-to-seed spread of persona on an unchanged table (the driver's own base arm, `card_seeds`) |

The derivation run: `run.sh --world v4 --classes beta1-tree --class-oracle 24 --gap-scenarios 2 --rating 0`, seeds 1 to 3, built-in world. An ESTIMATE of its cost is
not given here on purpose: the oracle's price moved with S5-F (`s5-plan.md` 8). Price it from one class first.

### 2.7 Traps

- `pers.I` is read from the class report's natural cell (`sim.cpp:1303`), other fights than the oracle's. Leave it. `shape.I` is the paired number.
- The rename of bands to `contact.chosen%` changes `P-<class>-<n>` rows' metric, not their ids. Dash trend lines of `rulings_pass_pct` will step. Say so in the doc section.
- `tune_driver.py:1161` refuses a `Band{` the parser cannot read. Keep using `atLeast` / `atMost` / `inRange`.
- `test_tune_driver.py` has card gate tests written for the per-band rule. They must be rewritten, not deleted: one band out with persona flat now passes,
  an aggregate drop past the tolerance fails, no sample still raises.
- The store's keys carry the binary hash, so every stored result is re-run on the new binary. Expected. Verified reuse will refuse cells whose behaviour id moved (all of them after A).
- The oracle-relative bands of `Playstyles.h` (downs/f, selfHealLow%, healLate%, dwh/f) are stale since v4 slice 1 (`Playstyles.h:36-40`). Informational now, so no re-measure is forced.

### 2.8 Acceptance

- Baselines: rewrite the three once. Proof to paste: with the lines of `powShare%`, `pow/min`, `prio%` and the new keys (`powTime%`, `powAll/min`, `killOrd%`,
  `contact.corner%`, `contact.rush%`, `contact.chosen%`) removed from both files, old and new are identical. `powTime%`, `powAll/min`, `killOrd%` equal the old
  `powShare%`, `pow/min`, `prio%` line for line. `contact%` is unchanged and equals the sum of its three parts (to rounding) on every cell.
- `SIM_CLITEST`: a class report with `--class-oracle 1 --oracle-k 1 --oracle-h 5` prints one `SHAPE` line per class and the json holds `shapeVerdict` (extend check 103).
- A unit check in the sim's `--util-test` (or `EnvTest.h`): `ShapeMatch` is 100 when IAUS equals the oracle outside the card, 100 inside the card whatever the oracle,
  falls with distance from both, and is -1 under half the bands sampled.
- `CHECKS: ... => PASS` on a class report of `--classes beta1`.
- `test_tune_driver.py` and `test_live.py` pass. `tools/iaus_dash/test.sh` passes (its schema check accepts added fields, `dash.py:92-127`).

## 3. Item A: an untested control spell on an unknown foe

> **RULING (marth 2026-12-15): ITEM A IS DROPPED.** Asked what a Warlock does with an untested control spell on a new foe, marth: "What woudl a real
> human do? He would try it." So nothing below is built: no `UnknownDefers`, no `WillWorkResult::pending` / `defer`, no `--ww-defer`, no DLL change.
> The first cast at a new (spell, foe) pair stays a try, as the game does today. INSTEAD (in B's metrics commit): the control-fail metric is split at
> the hit (`World.h`, the subject's control cast landing): `ctrlFail.first%` = a failed FIRST try at the pair this fight (expected, informational),
> `ctrlFail.repeat%` = a failed retry the will-work mirror answers No for (a DEFECT of the WillWork path: must be 0, and a nonzero count is a
> STOP-and-report to find why in the sim / DLL WillWork path), `ctrlFail.rider%` = a failed retry the mirror answers Yes for because the spell's damage
> still lands (by design). The three sum to `ctrlFail%`. Measured on the branch: `ctrlFail.repeat%` and `ctrlFail.rider%` are 0 in every cell
> (`iaus-sim-v4.md` 29.3). **SUPERSEDED for `ctrlFail.repeat%` (marth 2026-12-15, fix round, review F4: "soft, it shouldnt happen. But its not a
> problem if its rare")**: not a defect line and not a gate; the soft ruling `W-CTRL-REPEAT` (`Results.h`, `<= 2 %` placeholder) prints a WARN and
> flags the dashboard when it is not rare (`iaus-sim-v4.md` 29.3). The text below is the plan as written, kept as the record of what was considered.

### 3.1 The finding

`cast/Fire.cpp:481-487`: only a `No` verdict skips the cast. `WillWork` (`cast/WillWork.cpp:321`) answers `Unknown` for a pair it has not measured, and the first call
is itself the request ("the first lap per triple fires unchecked", `WillWork.cpp:37`). So the first cast at every new (spell, target) pair goes out blind.
The sim mirrors it at `Policy.h:505-509`. Warlock `ctrlFail%` 62.5 on the natural bracket. The scratch experiment (ask before the first fire) took it to 0 and J 83.56 to 95.63.

The IAUS road has the same hole one step earlier: `iaus/Generate.cpp:928-932` keeps a pair the book's level cap would bar while WillWork has not answered
("kept this lap, asked for the next").

### 3.2 Principle 13: what a capable mage does

He looks before he spends. An unknown foe and a spell that either lands whole or does nothing: he takes the beat to read the foe (how big is it, is it undead) and
does the next useful thing meanwhile (his armor spell, a bolt). He does not freeze, and he does not hold the spell back forever because he cannot tell.
A spell that still hurts when its rider fails (a fire bolt with a fear rider) he just casts.

So:

- The beat is the measurement. It is already posted by the first ask and arrives within a frame or two (`WillWork.cpp:62-65`).
- Only a spell whose answer can be `No` waits for it. A spell with unconditional health damage never waits.
- The wait is bounded by the machinery's own retry constant (`kAskRetrySec` 1.5 s, `WillWork.cpp:68`). No new number. When no answer can come
  (VR has no pump, or the post was lost) the old contract stands: Unknown fires, with the one loud log line. That is the documented degrade, not a mask.
- The row is passed over transparently, like the `No` case beside it. `Outcome`'s own taxonomy says so (`Actuation.h:23-35`: "provably cannot run this tick. A window, not a wall").

The old comment's objection ("a hold would invert priority across every CTDA-carrying spell", `WillWork.cpp:36`) is met: it is one lap per NEW pair, only for
spells that can be refused, and never a standing hold.

### 3.3 ONE predicate

`native/iaus/Estimate.h`, beside `LevelCapBars` (`:208`). Pure, compiled by the DLL and by the sim (run.sh copies `native/iaus`):

```
// G10 first sight (marth 2026-12-15, sim batch T2). An unanswered will-work ask holds a cast back for this lap when the answer can be No
// (the whole cast is wasted then) AND the answer is on its way. Never when no answer can come (VR, a lost post): then Unknown fires, as before.
// TO CHANGE the rule, edit this function. Which spells "can be No": Actuation::CanBeNo (cast/WillWork.cpp), the sim's SimCanBeNo (World.h).
[[nodiscard]] constexpr bool UnknownDefers(bool a_canBeNo, bool a_answerPending) { return a_canBeNo && a_answerPending; }
```

The two inputs have one reader per world, named in that comment:

| Input | DLL | Sim |
|---|---|---|
| can be No | `CanBeNo(spell)` in `WillWork.cpp`, FORM DATA ONLY (worker-safe): `Gated(spell)` (`:138`) and no hostile health value-modifier effect that is not level-capped and carries no condition on the effect or its MGEF (the form-only half of `HasWorkingHealthDamage`, `:151`) | `SimCanBeNo(const SimSpell&)` next to `WillWorkFor` (`World.h:1025`): exactly the spells for which `WillWorkFor` can return `No` |
| answer pending | `WillWorkResult::pending` | the pair is not in `c.wwMirror` yet (the lap of the first ask. In the lab the answer is there the next lap) |

### 3.4 DLL changes

1. `cast/Actuation.h:575`: `struct WillWorkResult { verdict; reason; bool pending = false; bool defer = false; }`. Update the contract comment at `:562-574`.
2. `cast/WillWork.cpp:321-365` `WillWork()`: inside the existing `g_mx` block, after the ask is stamped: `pending = !fresh && Set(e.asked) && Age(e.asked, now) < kAskRetrySec`.
   After the block: `out.pending = pending; out.defer = verdict == Unknown && Iaus::Estimate::UnknownDefers(CanBeNo(a_spell), pending)`.
   The early returns keep `pending = false` (null args, `!Gated` is Yes, no pump). No new shared state, no new lock, no new post. Rewrite the header comment `:33-39`.
3. `cast/Fire.cpp:484-488`: after the `No` branch: `if (ww.defer) return { Result::NoOp, "will-work: reading the target (no answer yet)", true };`.
   Rewrite the comment at `:481-482`.
4. `cast/Auto.cpp:326`: skip the foe when `No` or `defer` (one `WillWork` call, read both). Rewrite the comment at `:323-325`.
5. `iaus/Candidates.cpp:548-552`: when the verdict is `Unknown` AND `pending`, push NO note for the pair. When `Unknown` and not pending, push the `Unknown` note as today.
   So in the snapshot: no note = not answered yet and the answer is coming. An `Unknown` note = no answer can come.
6. `iaus/Generate.cpp:928-932`: a cap-barred pair (`LevelCapBars`) with NO note is dropped for this lap (`++x.out.droppedTarget`) and still pushed to `capQueued`.
   With an `Unknown` note it is kept, as today. With `No` dropped, as today. Use `Estimate::UnknownDefers(true, !hasNote)`. `Note()` (`:32`) cannot tell
   "absent" from "Unknown", so add a second small reader (`HasNote`) in the same anonymous namespace. Rewrite the comment block `:924-927`
   ("The spell is never vetoed" stays true: it is one lap, and never without an answer on the way).
   This is the same code in the game and the sim.
7. `cast/Corpse.cpp:156` is NOT touched (it already skips anything but `Yes`).

Verify before coding, report if false: a transparent `NoOp` starts no per-rule cooldown (card G9, `Scheduler.cpp`), takes no hand claim and no firing-spell lock,
and `scheduler/IausSource.cpp:693` returns early on a transparent outcome without latching variety or a soft cooldown for the pick.

### 3.5 Sim changes

1. `World.h` near `:1025`: `SimCanBeNo`. `EnvTest.h` near `:163`: for every fixture spell and foe, `WillWorkFor == No` implies `SimCanBeNo`.
2. `Policy.h:505-509`:
   ```
   if (!known) { c.wwMirror.push_back(pr); if (g_wwDefer && MFO::Iaus::Estimate::UnknownDefers(F.SimCanBeNo(s), true)) { if (subj) ++t.wwDeferred; return Fired::Declined; } }
   else if (F.WillWorkFor(c, s, *tg) == Tri::No) { ... }
   ```
   `Declined` already "costs the turn" for an IAUS pick and falls through in table mode. That is the game's transparent NoOp.
3. `Policy.h:270-272` (the snapshot fill) needs no edit: the lab's answers are `Yes` / `No`, never `Unknown`, and a pair not asked has no note.
4. Switch `--ww-defer on|off` (default on. off = the game before this batch). With off, the Generate change must be off too: `Generate` reads a `Tuning`
   or sim-knob bool for it. Prefer a field in the snapshot the sim sets (`Snapshot::wwDeferOff`, default false, the DLL never sets it) over a global in native code.
   If the coder finds a cleaner existing pattern for a sim-only switch inside `native/iaus` (the `MFO_SIM_KNOBS` references of run.sh), use that and say which.
5. New metric `wwDefer/min` beside `wwDecl/min` (`sim.cpp:130`), tally field in the `S(...)` list, `Results.h` schema.

### 3.6 Traps

- VR and a lost post must still fire. The harness case below pins it.
- The defer must not become a second reader of "will it work". The verdict stays `WillWork`'s. `defer` rides on the same result.
- `NoEffect.cpp:205` relies on the picker asking `WillWork` again. It does (the row is asked every lap).
- With ten followers a lap is about 1.3 s, under `kAskRetrySec` 1.5 s. So a pair can be passed over on two laps at most (the ask lap and one more) before the lost-post path fires it. Do not shorten the constant.
- `a.cast_control` will fall (the fixture's Fear caps at level 9, `Load.h:174`). Under B that band is informational. Do not retune it here.
- The DEV stub `g10.will_work` (`selftest/Tests.cpp:768`) stays MANUAL in this batch. Follow-up card (Sonnet, tier B): automate it with a first-sight leg
  (a capped spell at a foe above the cap: no cast on the first lap, "will not work" after. A foe under the cap: a cast within two laps). Principle 5 wants that field proof before a release note claims it.
- The oracle uses the truth (`Fight::WillWork`), unchanged.

### 3.7 Acceptance

- `tools/iaus_harness/harness.cpp`: `UnknownDefers` truth table. `Generate` with a cap-barred pair: no note = not a candidate and in `capQueued`. `Unknown` note = a candidate.
  `No` note = not a candidate. A pair the cap does not bar with no note = a candidate. `tools/iaus_harness/run.sh` green.
- Sim, built-in world, `--world v4 --seed 1 --fights 8 --classes beta1 --class-oracle 0 --rating 0`:
  - `--ww-defer off --compare <the baseline written by B>`: `0 metric(s) changed`, on all three world versions. This proves the switch isolates the change.
  - default: `warlock|natural|ctrlFail%` at or under 10 (62.5 before, 0 in the experiment). `wwDefer/min` above 0 for warlock and 0 for knight.
    No class's `U` on any bracket falls by more than 1.0. Report every class whose natural `U` moved by more than 0.5.
  - `CHECKS: ... => PASS`.
- Then rewrite the three baselines and paste the list of moved classes.
- Local MSVC build of the DLL green on the final SHA (the merge gate). CommonLib symbols used are the ones `WillWork.cpp` already uses. No new one.
- `test_live.py`, `test_tune_driver.py` pass.

## 4. Conflicts

- **CA-1 live table (`tools/iaus_sim/live/table.py`, `rounds/`).** `table.py` is not edited. A changes what a fight does, so every combat row of the live table was
  measured on other behaviour: the next combat round must be preceded by a `revalidate` round on the new binary (`iaus-sim-v4.md` 27.3). B adds the shape verdict to
  the oracle gate every combat manifest already sets. C changes what `--cells all` means. All shipped manifests use `--cells 15` and are unaffected.
- **S5-F (`feat/s5-f` `598b7d02`, not merged).** It edits `Oracle.h`, `ModeSet.h`, `oracle_replay.py`, a new `residue_arms.py`, and `sim.cpp` at the oracle
  description (`:205`) and two argument lines (`:884`, `:1064`). This batch does not touch `Oracle.h` or `ModeSet.h`. Put the new `sim.cpp` flags next to `--parked` (`:991`)
  and `--classes` (`:1033`), away from those lines. S5-F's measured tables were made before A: its numbers reproduce with `--ww-defer off`. Its doc adds a section 28 to
  `iaus-sim-v4.md`, and main already has a 28. This batch writes section 29. Whoever merges second renumbers.
- **Oracle rewind (`oracle-rewind-plan.md`).** Recorded decisions depend on the policy (its section 4). Records collected before A are stale for control casts and must be
  collected again. The record must keep the will-work NOTE state per pair including "absent", because `Generate` now reads absence. Its shipping gate (6.4) is the
  oracle gate, which now carries the shape verdict.
- **MAP.md.** Update the WILL WORK entry (`MAP.md:9342`), the class report / sim entries near `:9695`, and add "to change which classes the sim runs: `Classes::Choosable`".
  `Docs/research/2026-11/iaus-sim-v4.md` gets section 29 (as built, the baseline proofs).

## 5. Actor-generic notes (the end goal is every NPC)

- A is generic: `WillWork` takes any caster and target, and `UnknownDefers` knows nothing of followers. The limit is the mirror's size (`kMaxEntries` 256,
  keyed by caster, spell, target). For every NPC it needs sizing by live casters, not a bigger constant.
- B: `ShapeMatch` works for any signature (a list of bands) and any reference player. The signatures are keyed by class slug today. For NPCs the key would be an
  archetype read from the actor (combat style, class record), which is a new table, not a change of the function. `prio%` reads foe tags, generic.
- C: `Choosable` is a player-pick idea (the tier cap). Only its `Finished` half would carry over to NPCs.

## 6. Open questions for marth (none blocks the coder)

1. **The shape thresholds.** (a, recommended) Ship the placeholders 60 / 70 / 10, labelled, and run the derivation of 2.6 next. You read one sheet per class.
   (b) No threshold until the derivation is done: the verdicts print but gate nothing.
2. **Which numeric rulings stay hard.** (a, recommended) Only correctness: no party splash, bad facts, invalid picks, the decide budget. The two mage-melee numbers
   (`R-MAGE-MELEE-T1` 5 %, `T2+` 3 %) become informational like the bands, because the oracle is already forbidden melee (`kPsNoMelee`). (b) Keep the mage-melee numbers hard.
3. **What he does while he reads the foe.** (a, recommended) The row is passed over and the next row may fire (armor up, a bolt). (b) He waits that lap and does nothing,
   so "control first" is kept to the letter at the price of up to two idle laps per new foe.
