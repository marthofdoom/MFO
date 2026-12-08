# Train world: making a specialized tuning round specialized in substance

Fable plan, 2026-12-07. Card 1dfcuabd3kc (Tuning Lab Generalized vs Specialized). No code here. An Opus agent codes it, another Opus reviews.
Inputs: `_agentlogs/mfo/review-tunelab-genspec.md` (review of `feat/tunelab-genspec` @ 871036f0), `tools/iaus_sim/tune_driver.py` (4118 lines,
identical on main and the branch), `tools/iaus_sim/sim.cpp`, the last full round `_tuning/t1t2-1125/summary.json`. Disk log:
`_agentlogs/mfo/fable-plan-train-world.md`.

Standing rules this plan keeps: the oracle is unlimited and class-bound and the tune follows it (marth 11-17). Every number is a sim search, hand
values are labelled placeholders (11-12). No list data in shipped code: a specialized table is a FILE set for one list, scoped by the deploy guard
(12-07). A RULE is written before any result is read (driver convention).

## 0. What is wrong today, in one paragraph

`--worlds LoreRim` only changes the loops over `A.worlds` (follow score, gap, spells regret, cross-world confirm, Knight floor, rating). Every site
that PROPOSES or TRAINS a value says `req("builtin", ...)`. So the class, edge, joint, worth, globals and consts values are trained and gated on
the built-in world and the list acts as a veto. The fix is small in shape because `req`, `world_args`, `ident` and `check_world` already take a
world: the literal becomes a parameter.

## 1. DECISIONS FOR MARTH (not decided here)

Ask these with AskUserQuestion before the coder starts. Each is one row of a small table `SPEC_RULE` in the driver, so a later change of mind is a
one-line edit (principle 12).

**D1. Where are the class cards and the potion limits measured in a specialized round?**
(Today: "the natural bracket of the built-in world". Probed 12-07: a list world prints the same natural-bracket metrics, 227 for knight on
LoreRim, so the bands can be measured there. The gate is relative: no band may end further outside its bound than the class's start table had it.)
- A. "On the list only": the bands and the potion limits are measured in the list's own world, where the table will be played.
- B. "On the built-in world only" (as today): class identity is list-independent, the card is always read in the reference world.
- C. "On both": a value must hold the card and the potion limits on the list AND on the built-in world.
- D. "On the list, built-in reported": gate on the list, measure the built-in world too and print it in the summary, never a refusal.
Recommendation: **D**. The potion-spam and identity rules matter where he actually plays, and the gate being relative makes it valid on any world.
C lets a built-in-world reading block a list table, which is the thing a specialized round exists to stop. D costs one extra card read per class
(3 seeds of 48 fights, minutes).

**D2. What is the in-round acceptance rule of a specialized round?**
(Today's cross-world line: "the equal-weight mean of the worlds' d is > 2 se, no world is worse ... a value that is best on one list only is
never accepted". A specialized round is exactly a value that is best on one list.)
- A. "List only": train, holdout, many-seed gates, the fresh-seed confirm (4001.., d > 2 se), the Knight floor, card and potions are all on the
  list. No other world is played. What protects shipping is the compare against the generalized table (D3).
- B. "List plus a built-in fence": as A, and the built-in world is also played on the fresh seeds as a fence: the value may not be WORSE there
  beyond noise (d < -2 se), default and as shipped. It never has to improve there.
- C. "List plus every world as a fence": as B, with the other lists as fences too.
- D. "Leave the rule as it is": only the follow, gap and spells stages stay list-scored. The mode is then relabelled "list-leaning", not
  specialized.
Recommendation: **A**. B and C refuse a value because it is bad somewhere the table will never be deployed (a Requiem-sized damage answer is
expected to lose on Vanilla), and the deploy guard already keeps the files off other lists. A is also the cheapest (one world). If you want a
guard against a list-extract modelling artefact, B is the mild one. The Tuning Lab's "also keep the builtin world" checkbox maps to B.

**D3. What must the specialized table show in the compare to ship on its list?**
- A. "Beat it": on the list's fresh seeds the specialized table beats the generalized one beyond noise pooled over the classes (d > 2.5 se), no
  class is worse beyond noise, the player's deaths do not rise, and its oracle gap is not larger beyond noise. Otherwise the generalized table ships.
- B. "Not worse is enough": a tie ships the specialized table.
- C. "Per class": each class takes the row set that won for it. The mixed table is then a new table that must pass the joint gate first.
Recommendation: **A**. A tie means the extra table bought nothing and costs a second set to maintain. C makes a table nobody trained as a whole.

**D4. Which places does a specialized round fight in (v4)?**
(The library today: LoreRim 15 places = 9 train + 6 held out by the hash split, plus 10 disjoint held-out places from envextract. Tuxborn 15 =
11 + 4, plus 10. All sets together 75 = 56 + 19.)
- A. "The list's own places": train on the list's train places, check on its hash-held-out places, and keep its 10 disjoint places untouched for
  the compare.
- B. "All places, the list's actors": as today (`--env-set all`), only the actors, spells and potion table are the list's.
- C. "The list's own places, after a bigger extract": first run envextract for more of the list's places (LoreRim has 7,781 clean candidates and
  15 picked), then A.
Recommendation: **A now, C before the first full round**. 9 train places is thin and invites fitting the rooms, so the held-out check and the
compare on places nothing read carry real weight. B trains on rooms the list does not have. C is a tools/envextract run, no sim change.

Books need no decision: the field and held-out books are drawn from the WORLD's own spell records (`Load.h:320-331`, split by `BookHalf`), so
they are the list's as soon as the fight is a `--list` fight.

## 2. Slices

| Slice | What | Ships alone | Tier |
|---|---|---|---|
| S1 | Driver `--train-world`, every site of section 3, the per-world potion table and recalib, the list's places, the specialized RULE text, start refusals, tests, Tuning Lab passes the flag and tells the truth | yes | sim tooling: Fable plan (this), Opus codes, Opus reviews |
| S2 | The honest compare as an opt-in driver stage `compare`, plus a Tuning Lab button that launches it and shows the verdict | yes, after S1 | same |
| S3 | D2 option B or C only: fence worlds (`--worlds builtin,<list>` with the list as train world) | only if marth picks B or C | same |
| S4 | Loot in a specialized round: the loot episodes fight as the list (`epi:` runs get the list's `--list` and potion table) | later | same |
| S5 | Optional: more places per list (envextract), D4 option C | later | tools/envextract, tier B |

S1 without S2 is usable: the README by-hand compare (after the review's fix round) still works. S1 without S3 refuses
`--worlds builtin,<list> --train-world <list>` loudly.

## 3. S1: the train-world parameter, site by site

New argument `--train-world <name>`, default `builtin`. One accessor `TW()` returns it. "Specialized" means `TW() != "builtin"`.
Every row below is byte-identical for `TW() == "builtin"`. Line numbers are main @ fe5c89cf.

### 3.1 Sites that CHANGE (`"builtin"` becomes `TW()`)

| Line | Site | Change |
|---|---|---|
| 1552 | rejudge train | both `req("builtin", ...)` |
| 1622 | classes sweep and race | base and candidate reqs |
| 1741, 1744 | liveness screen | probe reqs |
| 1712 | `liveness_scope` | `scope_of(cls, TW(), "g3")`. TRAP: left as is, a list screen is keyed in the built-in scope and the reuse layer can serve a built-in screen for a list |
| 1718 | `liveness_ctx` | `ident(TW())` |
| 1422 | judge holdout | both reqs |
| 1434 | judge many-seed gates | the req list |
| 1889 | joint | the req list |
| 2016 | edge | the req list |
| 2980 | gap_search train | the req list |
| 3198, 3215 | `shared_search` (worth) | `w = "builtin" if pooled.startswith(("epi:", "logi:")) else TW()` and use `w`. The loot prefixes stay built-in in S1 (3.2) |
| 3503 | globals | the req list |
| 3531 | globals list confirm | `for w in A.worlds if w != TW()` (same set when TW is builtin) |
| 3578 | consts | the req list |
| 3643-3659 | recalib | section 3.3 |
| 1111, 1116 | `play_metrics` (card and potion gates) | takes a `world` argument, default built-in. `card_potion_gate` calls it per `SPEC_RULE["card"]` (D1). The text_run key gains the world ONLY when it is not built-in, so old keys stand |
| 1671-1677 | `metrics1` informational read | the card world of D1 |
| 1527-1534 | prep | the train world's table is measured with `CFG["calib_seeds"]` (24), not `list_calib_seeds` (12): everything is priced with it |
| 385 | `world_flags` | new argument `env_set="all"`. Specialized and D4 = A: `--env-set <list>`. `HOLD_FLAGS` unchanged (the same set's hash-held-out places, held-out books) |
| 4080, 3667 | summary config and summary.md header | add `train_world` and `rule_specialized` ONLY when specialized (3.4) |

Sites that already follow `A.worlds` need no change under D2 = A, because a specialized round is then `--worlds <list>` alone: the cross-world
confirm (1458, the mean over one world is that world's d), the Knight floor (1486, 3543, 3604), follow (2571-2602), gap (2466-2472), spells
(2866), rating (3616).

### 3.2 Sites that STAY `"builtin"`, and why

| Line | Site | Why |
|---|---|---|
| 260, 308, 338 | `ident`, `check_world`, `world_args` branches | They describe what the built-in world IS, not where to train. Only the table path lookup changes (3.3) |
| 609 | `witness_cmds` `world or "builtin"` | A bare scope is a store row from before scopes existed and it was a built-in run. Changing it re-reads old rows as list runs |
| 2469, 2486 | gap `all_followers_gap` | A report on the built-in world, skipped when built-in is not in the run. Moving it costs 12 oracle seeds per class for a number nothing reads |
| 3101, 3114 | logistics stage | The stops lab. `sim.cpp:1099` refuses `--logistics` with `--list`. Specialized: the stage is left out and refused if named |
| 3274-3296, 3317, 3325, 3351, 3378 | `loot_judge`, uses, loot reports | For `epi:` and `logi:` runs the world argument is only a key label: `sim_cmd` (413-420) gives those runs no `--list`. Relabelling them would call a built-in fight a list fight. S4 changes the fight and the label together |
| 3904 | `--replay` default | Reads old summaries |
| 3986-3988, 4005 | `--followup` built-in table, `--builtin-worth` | Built-in world plumbing. Unused when built-in is not in the run |
| 63-65 docstring | the cross-world RULE line | TRAP, see 3.4 |

### 3.3 The potion table (review item 2)

Today the list's table path is hard-wired in three places (`ident` 265, `check_world` 325, `world_args` 340) and only the built-in one can be
swapped (`A.builtin_worth`). Add ONE reader `worth_path(world)`: built-in returns `A.builtin_worth` (may be None), a list returns
`WORTH_FINAL.get(world)` or `<out>/potworth-<world>.txt`. The three places call it.

Recalib, specialized: `tab = <out>/potworth-<TW>-final.txt`, `measure_worth(tab, TW(), CFG["calib_seeds"], curves)`, set `WORTH_FINAL[TW()] = tab`
for the confirm runs (9001.., on `TW()`), restore after. Built-in: the existing lines, untouched (`potworth-builtin-final.txt`, the
`A.builtin_worth` swap). `ident` hashes the table, so the confirm runs are keyed on the new table with no extra work.
`measure_worth` already takes `--list` and `--curves`. Its stamp names the wrapper, so a table measured in other places is never reused.

Not in scope: a generalized round still re-measures only the built-in table (the lists' tables stay measured under the shipped curves). That is
a real gap of the generalized round. Changing it changes generalized results, so it is a backlog note, not part of this work.

### 3.4 The specialized RULE and the byte-identity trap

`SUMMARY["rule"]` is cut out of the module docstring from `"RULE ("` (line 224). Any edit inside that block changes every generalized
`summary.json`. So: do NOT touch the docstring's RULE block. Add a constant `SPEC_RULE_TEXT` next to `SPEC_RULE`, written from marth's D1, D2 and
D4 answers before any specialized result exists, and store it as `SUMMARY["rule_specialized"]` only when specialized. The usage lines above
`"RULE ("` may gain `--train-world`. Draft text for D2 = A, D1 = D, D4 = A:

    SPECIALIZED RULE (train world L; fixed before any specialized result was read). Every line of RULE holds with "built-in world" read as L:
    train, holdout, gates, joint, edge, worth, globals, consts and recalib are fought in L, on L's train places and field books, priced with
    L's own potion table. cross-world is the fresh-seed confirm on L alone (4001.., d > 2 se, as shipped not worse and inside the band); the
    sentence "a value that is best on one list only is never accepted" does not apply: this table is for L only and ships only to L.
    card and potions are measured on L's natural bracket; the built-in reading is reported. The table ships on L only if the compare stage
    says so (its RULE is its docstring). The fixed J sizes (0.15 J, the 0.5 / 0.25 J band, the party floors) were sized on the built-in
    world and are PLACEHOLDERS on L until a round measures L's own J spread.

### 3.5 Start refusals (all before any work)

- `--train-world` not in `--worlds`.
- Specialized with any world besides the list (until S3). The message names S3.
- Specialized with `logistics` or `loot` in `--stages`, or `--loot-world stops` (until S4). With no `--stages` given the default becomes
  `SPEC_STAGES` = the default list without `logistics` and `loot`, and the START line says so.
- Resume: `summary.json` `config.train_world` (absent = builtin) differs from this run's. Never carry a built-in-trained value into a list round.
- `--world v4` and D4 = A: the set has no train place or no hash-held-out place (count them from `index.json` with the sim's hash, `Env.h:342`).

### 3.6 Tuning Lab (on top of the branch's own fix round, not instead of it)

- `commands.driver_argv` (commands.py:11-35): specialized adds `--train-world <list>`.
- `launch_tab.py:60`: the "also keep the builtin world" checkbox is disabled with a tooltip until S3 exists.
- `specset.describe` (specset.py:54): "specialized for L" only when the run's `summary.json` has `config.train_world == L`. A list-only round
  of the old kind reads "list-scored (follow, gap, spells), trained on the built-in world". This is the review's SEV-3 label finding and its
  "trust summary.json, not the manifest" finding, answered with the driver's own record.
- README section "Specialized rounds": what is and is not specialized after S1 (loot and logistics are not, until S4).

## 4. S2: the honest compare (stage `compare`, opt-in, never a default stage)

Run on the specialized round's out dir: `--stages compare --compare-with <generalized out>/summary.json`. It lives in the driver because it
needs `req`, `jmany`, `paired`, the store, the wrappers and the table readers. (File size: `tune_driver.py` is 4118 lines. The cap is relaxed
until the next major release and a split is its own brief. The coder does not split it.)

RULE of the stage (its docstring, written before a result is read):
- arms: G = the generalized round's final table, S = this round's, each read by the SAME reader the driver ships with (`final_curves()` and
  `final_sets()` factored to take a summary dict). Refused unless both summaries name the same `bin_sha`, `sim_flags`, `world` and cell list,
  G's `train_world` is built-in, and neither is a smoke.
- world: the list L. `--world v4`, the rounds' `--sim-flags`, `--env-set <L>/heldout` (the 10 disjoint places, read by no combat stage of
  either round), `--books heldout`. Its own wrapper, so its own keys.
- potion table: its own, `potworth-<L>-compare.txt`, measured by the compare wrapper under the SHIPPED curves with `calib_seeds`. Both arms are
  priced with it. Never either round's final table (that would price one arm with its own curves).
- seeds: 20001.. No stage uses a seed of 10000 or more. Used today: 1.. (train, card, calibration), 1001.. (holdout), 3001.., 4001.. (confirm),
  5001.. (globals, consts), 6001.. and 6501.. in steps of 100 (gap and its refresh blocks), 7001.. (follow fresh, loot train, potion_worth.py),
  7601.. (held-out set check), 8001.. (rejudge, loot holdout), 9001.. (recalib, loot fresh), 9501.. (loot gate).
- J part (the verdict): per cell and config (g3, off, shipped), 128 seeds of 48 fights, IAUS arm only, paired per seed, d = J(S) - J(G).
  Pooled = the equal-weight mean over the cells. If a cell's se is over 0.5 J the sample is doubled ONCE to 256. That decision reads the se only,
  never d, so it is not a peek.
- gap part (the guide marth named, reported and used as a fence): the class oracle on both tables, 12 seeds from 20001.., `--oracle-cuts` as the
  rounds had them. Paired per fight.
- verdict under D3 = A: SHIP SPECIALIZED when pooled d at g3 > 2.5 se, pooled as shipped is not worse, no cell is worse at the many-cells bar
  (d < -2.5 se), the party gate holds (player deaths, ally downs, as `PARTY_GATE`), and the pooled gap of S is not above G's by more than 2 se.
  Anything else: GENERALIZED SHIPS. Written to `<out>/compare.json` and `compare.md` with every number.
- Tuning Lab: a "Compare with generalized" button on the specialized run (launches the stage detached), the verdict line on the Tuning files
  tab, and the deploy guard refuses a specialized set whose compare is missing or says generalized ships (an override checkbox that is recorded).

Noise, from `_tuning/t1t2-1125/summary.json` on LoreRim: the paired J difference of ONE value has a per-seed sd of 1.23 J (median of 166
confirm rows, p90 2.6). A whole table moves more, so plan for 3 to 5 J. At 128 seeds that is 0.27 to 0.44 J se per cell and about 0.07 to
0.11 J pooled over 15 cells: a pooled gain of 0.3 J is seen at 2.5 se, a single class needs about 1 J. The paired gap difference has a per-seed sd
of 11 U (median of the 15 cells, max 17.6), so 12 seeds give 3.2 U se per cell and 0.8 U pooled: enough for a fence, not for a per-class
gap verdict. That is why J decides and the gap fences.

## 5. S4 (later): the list in the loot world

Two different things are called "logistics":
- The stops lab (`--logistics`, Logistics.h). `sim.cpp:1099` refuses it with `--list` because the stops model wants vendor chests, vendor gold and
  carry weights that no extract has. It stays built-in only. Lifting it means new extract fields and a Logistics.h reader. Not planned: the
  episodes replaced it.
- The loot episodes (`epi:`, Loot.h, the default `--loot-world`). They already play in the list's places with the list's loot table
  (`--loot-places`, `<set>.loot.json` holds items, containers, leveled lists, flora and bodies). What is missing is only that the FIGHTERS are
  the built-in world's: `sim_cmd` (413-415) gives an `epi:` run no `--list`. Probed 12-07 on the 11-25 binary: the same episode command with
  `--list LoreRim.sim.json --potion-worth <table>` exits 0 and scores 205.06 against 217.83 without, so the sim accepts it today.
S4 is therefore a driver slice: `epi:` runs get `world_args(world)`, `loot_judge` and the loot searches pass `TW()`, specialized requires
`--loot-places == <list>`, and the S1 refusal of `loot` is lifted. Before building on it the coder must OBSERVE that the episode's foes are the
list's (a loot-report line naming a list actor), on the current binary. The exit code alone proves a path, not the behaviour.

## 6. Acceptance checks for the Opus coder

1. Symbols verified in the file before use. No refactor outside the rows of section 3. Disk log, WIP pushes, a HANDOFF at the end.
2. `python3 -I tools/iaus_sim/test_tune_driver.py`: all 128 existing tests pass unchanged. New tests: `world_flags("v4", "")` is unchanged and
   `world_flags("v4", "", "LoreRim")` names the set, `worth_path` for built-in, a list and an override, `liveness_scope` under a list train
   world, each refusal of 3.5, `sim_cmd` with `TW()` a list carries `--list` and the potion table, and a grep test that pins the remaining
   `"builtin"` literals to the list of 3.2 (a new train site added later with a literal then fails a test).
3. GENERALIZED BYTE-IDENTITY, proven, not asserted (the S1a replay pattern):
   a. With the driver of main and a fixed sim binary, run a smoke into a fresh store: `--smoke --classes knight,mage --worlds builtin,LoreRim`.
   b. With the NEW driver, the same command, a copy of that store, a fresh out dir, `--store-only`. It must finish with 100% of the seed runs
      served and no simulator start. Every key is a hash of the argv and the world identity, so this proves every argv is unchanged.
   c. `summary.json` and `summary.md` of a and b are equal apart from `wall_s` and paths. `progress.log` is equal apart from the timestamps.
      The wrapper files `sim-*.sh` have the same names (the name is a hash of the text).
   d. The docstring from `"RULE ("` to its end is byte-equal to main's.
4. SPECIALIZED SMOKE: `--smoke --classes knight,mage --worlds LoreRim --train-world LoreRim`. It finishes. The log shows no run without
   `--list` (grep the store's commands for the wrapper and count rows whose argv lacks `--list`: 0). The wrapper names `--env-set LoreRim`.
   `potworth-LoreRim-final.txt` exists with a stamp that names the accepted curves. `summary.json` has `config.train_world` and
   `rule_specialized`. The card gate numbers are non-empty for the list (fail closed: a specialized card read with no band sampled is an error,
   never a pass).
5. S2: a compare smoke of two smoke rounds is refused ("neither is a smoke") unless `--smoke` is given to the compare too. Then it writes both
   files, and running the compare of a table against itself gives d = 0 exactly on every cell (the paired plumbing is right).
6. Tuning Lab: `selftest.py` passes, a generalized launch argv is unchanged (the existing selftest assertion), a specialized one carries
   `--train-world`.
7. The Opus review gets this plan as the brief. Tier: full review (new mechanism in the tuning rule).

## 7. Traps

- The docstring RULE block (3.4).
- `liveness_scope` and `liveness_ctx` (3.1): the only place where a missed literal gives a WRONG result, not just a built-in one.
- `shared_search` serves worth AND loot: the loot prefixes must keep the built-in label until S4.
- recalib swaps a table and restores it. An exception between the two leaves the wrong table live for a resumed process: keep the restore in a
  `finally`, for the new map only (the built-in lines stay as they are).
- New `summary.json` keys only when specialized, or check 3c fails.
- The fixed J sizes were sized on the built-in world. S1 does not retune them. It records each cell's J spread on the list so a later round can.
- Nine train places (D4). The held-out check has six. A specialized smoke on Tuxborn has four: the place-count refusal must not fire at 4, and
  must fire at 0.
- A specialized round starts from the SHIPPED table like every round, not from the generalized round's table. The compare is then a comparison
  of two independent tunes. Starting from the generalized table (cheaper, and S could never be worse on train) is a possible later mode, not
  this plan.

## 8. Cost

Unit: thread-hours on the desktop (5800X, 16 threads), from `t1t2-1125` (104.5 wall hours = about 1670 thread-hours for 4 worlds and 15 cells:
gap 61.8 h, classes 14.8, follow 14.3, spells 4.9, worth 2.1, joint 1.5, globals 1.3, prep 1.2, recalib 1.05). These are from before the S1a
and S1b cost cuts, so they are upper figures. The VM's per-thread speed is not measured: acceptance check 4 run there once gives the factor.

| Item | Thread-hours | Wall on the desktop |
|---|---|---|
| Acceptance: generalized smoke + replay + specialized smoke + compare smoke | 12 to 15 | about 1.5 h at 8 threads |
| Full specialized round, 15 cells, one list, all stages but logistics and loot | about 690 (41% of a generalized round: one world, not four) | about 43 h |
| Lean first round: prep, classes, follow, spells, worth, joint, recalib | about 400 | about 25 h |
| Compare, J part (128 seeds, 15 cells, 3 configs, 2 arms = 11,520 seed runs) | 5 to 15 | under 1 h |
| Compare, gap part (12 seeds, 15 cells, 2 tables at 0.26 thread-hours per cell, seed and table) | about 95 | about 6 h |

Cut cost first, in this order: (1) the lean stage set: the gap stage is 59% of a round and the compare already reports the gap of the final
table. (2) a class subset per round (`--classes`), T1 rows first, in the delineated-runs style of 11-30. (3) the compare's gap part at 6 seeds
when only the fence is wanted. A full specialized round is not a job for a 2-core arm64 container: there it is a run of small per-class
rounds, or it runs on the desktop at idle priority.

## 9. File list

- `tools/iaus_sim/tune_driver.py`: the lines of 3.1 to 3.5, new `TW`, `worth_path`, `WORTH_FINAL`, `SPEC_RULE`, `SPEC_RULE_TEXT`, `SPEC_STAGES`,
  `stage_compare` (S2), arguments `--train-world`, `--compare-with` (near 4001).
- `tools/iaus_sim/test_tune_driver.py`: the tests of section 6.
- `tools/iaus_sim/sim.cpp`: NO change in S1 to S4 (`:1099` and `:1109` stay as they are).
- `tools/tune_app/mfo_tune/commands.py:11-35`, `ui/launch_tab.py:56-68, 240-250, 343-346`, `specset.py:27, 54, 60`, `ui/files_tab.py`
  (verdict line and guard, S2), `selftest.py`, `README.md` (the specialized section and the compare steps).
- `Docs/research/2026-11/iaus-sim-v2.md` section 33 (the runbook): one paragraph pointing here.

## marth's decisions (2026-12-07)
- D1 cards and potion limits: **D, "On the list, built-in reported"** (gate on the list; measure built-in and print it in the summary, never a refusal).
- D2 acceptance rule: **A, "List only"** (all gates on the list; the D3 compare protects shipping).
- D3 ship bar: **A, "Beat it"** (d > 2.5 se pooled, no class worse beyond noise, player deaths not up, oracle gap not larger beyond noise; else the generalized table ships).
- D4 places: **A now, C before the first full round** (list train places / hash held-out / 10 disjoint kept for the compare; bigger envextract before the first full round).
- D4 detail (marth 2026-12-07, verbatim): "the idea is we pull about a hundred seemingly random places from each list, throwaway really invalid ones and get about two hundred unique battle locations". So the S5 extract: ~100 seemingly random places sampled per list (LoreRim, Tuxborn) through envextract, discard the invalid ones (no navmesh / unreachable / degenerate, by the extractor's existing validity checks), target ~200 unique battle locations in total across the lists. Keep the train / hash-held-out / disjoint-compare split per list. Runs before the first full specialized round.
