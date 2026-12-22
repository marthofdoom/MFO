# tools/gpu/dense: the followers' decision as tables (GPU slice D1)

A second form of the followers' decision (Generate, score, pick, posture, ask list, the rows the movement pass reads), driven by tables, for the card and
for a host thread. **The rules are `native/iaus/kernel/` (`KGenerate.h`, `KScore.h`, `KDecide.h`, `KPick.h`, `KAreaCensus.h`). This text defines nothing.** It is
only allowed to exist while `check` says it answers like them. Nothing here is part of the DLL or of the sim.

| File | What |
|---|---|
| `Tables.h` | the rows the decision reads: `Kit` (his book as columns), `ProfT` (his class's curves), potions, food, `BoardD`, `ActorD`, row words, and `Work` (its working memory), `Out` (its answer) |
| `Dense.h` | the decision itself, phases over a policy `P` (`Each`, `One`, `Max`, `Min`, `Or`, `Take`). One text for card and host |
| `Prep.h` | host: recorded boards to tables. `Stand` = what stands for a whole fight, the rest is what a lap writes |
| `Boards.h` | loads a recorded file and asks the sim's own text for the answer (`Boards::Ask`) |
| `Gen.h` | generated boards (`gen:<seed>:<file>`): recorded ones changed at random, for rules no recording reaches; `Rare` = the one situation in which a rule decides. `wild:<seed>:<spec>` = a random tuning beyond the driver's lists |
| `Knobs.h`, `knobs.py` | `knobs:<file>:<spec>`: a random tuning drawn from `tune_driver.py`'s whole knob table (`k*.txt`), or past its lists where its edge stage looks (`e*.txt`) |
| `Compare.h` | THE ONE COMPARISON of an answer with the sim's own text's, its limits, and what counts as "on an edge" |
| `Outside.h` | boards put outside the text's domain, each must be refused for its own reason (`check --outside N`) |
| `check.cpp` | host proof against the sim's own text, and one host thread's time (`--time`) |
| `cover.cpp` | boards by rule and family. Exit 3 when a rule has no board |
| `Plants.h`, `plants.sh` | planted defects in the tables, host (`check`) or card (`decide`) |
| `defects.py` | planted defects in the text of `Dense.h`, the review's too |
| `shards.sh` | `check` on a list of specs in shards, one table, the edges judged over all shards |
| `decide.cpp`, `decide_dev.hip`, `Decide.h` | the card against the host, and its time held (`--hold 60 --duty 0.75`) |
| `rec.py` | records the boards with the tune's and the oracle's own commands, built from `tune_driver.py` |
| `host.sh`, `build.sh`, `smemcheck.sh` | builds. `build.sh` runs smemcheck and the private memory gate itself |

## Run

```
D=_tuning/gpu-plan/d1            # boards are game data: never in git
export DN=<a build folder of your own> CPUS=0-7 NICE=10      # no default: a build never lands in another slice's folder
SIM_OUT=$D/bin/rec SIM_CXXFLAGS=-DSIM_GPU_REC tools/iaus_sim/run.sh --help
python3 tools/gpu/dense/rec.py --bin $D/bin/rec --out $D/rec
tools/gpu/dense/host.sh check cover
$D/b/cover $D/rec/*.bin gen:1:$D/rec/tune.knight.bin ...
tools/gpu/dense/shards.sh $D/b/check <list file>        # the specs, by blanks
tools/gpu/dense/knobs.py --bin $D/bin/rec --out $D/knobs --seeds 1-30 --edges 6
PRE=knobs:$D/knobs/k1.txt: tools/gpu/dense/shards.sh $D/b/check <list file>      # or PRE=wild:1:
tools/gpu/dense/plants.sh $D/b/check <files> ; python3 tools/gpu/dense/defects.py <list file>
tools/gpu/dense/build.sh && tools/gpu/w0/guard.sh <log> $D/b/decide $D/rec/tune.*.bin --set tune --hold 60
```

## To add a rule or a family

1. The rule goes into `native/iaus/kernel/` first. That is the definition.
2. A new number of a board or a body: a member of `BoardD` / `ActorD` / `Tune` (or a bit), filled in `Prep.h`. A number of a spell: a column of `RowsV`, filled in `KitOf`.
   A new consideration needs nothing: `At(family, consideration)` finds its row in `kSetTable`, and a wrong name does not compile.
3. A new family: its phase in `Dense.h` (or a line in `Singles`), called in `Scores()`; its place in `Order()` and, when it is generated before the casts, one count in
   `w.made`; its form in `FormOf`, its reach in `Move`; its key in `Prep.h IdOf`.
4. A row in `cover.cpp Rules()`. No recorded board: a road in `rec.py EXTRA`, or a line in `Gen.h Mutate`.
5. A row in `Plants.h`.
6. `cover`, `check`, `plants.sh`, `defects.py`, `decide`: all PASS.

## What counts as "on an edge"

A board whose two answers differ is UNLIKE, unless `Compare.h` `OnEdge` proves the difference to be a rounding of the reference itself. Three proofs, nothing else:

| Form | The proof |
|---|---|
| a limit | the reference gives the dense answer, in full, once `tieEps`, `actFloor`, `preemptMargin` or a rank's floor moves by a hair (3 to 10 parts in a million, or a third or a tenth of that, for two pairs of rows may stand within one hair), AND the dense text gives the reference's answer once its own copy moves so: both scores lie on the limit. The first half alone excused some 100 boards of a planted error, and so did a floor of 1 pushed past 1 |
| a light's last unit | the same once ONE light's score moves by one unit of its last place. The kernel orders lights by an exact compare of their scores |
| the reference's own rounding | the dense scores are within the limit of the reference's formula worked out WITHOUT rounding (long double) |

Every such board is printed with its form. A run with more than 3 and one in 100,000 fails (6 on the full set). Seen: 0 of 354,765 as shipped, 0 to 4 under each of 56 random ones (32 of 20.5 million boards). Under a planted
defect the rule stays on in `defects.py`: a defect is caught by boards UNLIKE only.

## What it refuses

`Out::bad`, never answered, counted by reason (`Prep.h` `Why`, one word each in the table of `check`): `Tuning::spellWorth.live > 0`, more than 8 foes or 3 allies, a resist
outside actor values 40 to 45, a body without a health maximum or an id, one form twice in a book, a K outside 3 to 6, a gate curve that does not close at 0, a curve or a tuning
number that is not one (NaN, infinite, negative where the text needs a sign), an `actFloor` under 1e-30 (0 too: the search offers 0.1 to 0.3), a distance, place or price that is not a number, a level of 0, one id twice on a board; and full
working memory (384 rows, 64 in the short list, 768 book rows, 96 far heals). Every `Why` has a plant (`Outside.h`), which must be refused for that reason on every board it changes.

## Traps

- The running decision is never cut by the K-th score. The tail of the ranked list is pruned against the rows scored BEFORE a row, so the tail depends on the generator's order.
- The cap counts candidates that are MADE (vetoed ones too), in the generator's order. A cooled power attack is made.
- Two rows of one key inside a tie keep the order of their scores (the sim's sort is stable).
- `Prod` is KScore.h's own form in the set's own order, `s + (1 - s) * mod * s`. Another form of the same value parted equal lights by a last unit: 186 boards under one tuning.
- A class may part the curve or the weight of ONE family: `Fit<f>()` and every term are read a family (`At(family, consideration)`), never one for all casts.
- One potion of several kinds gives several rows of the RUNNING key. The first K may hold nothing else, the movement pass reads one of them and goes on below (`nRun`).
- Rows before the casts prune one another too: `Order` gives each its place in `GenerateInto`.
- A row with no SHAPE term (an invisibility potion, a hold or a step on his class) is never pruned: KScore.h compares inside its walk over the shapes (`Shapeless`).
- `w.lights` means a light was MADE, vetoed or not (KDecide.h `anyLight`): then no heal and no ward is pruned.
- `1 - u^a` near `u = 1` goes through `Less2`. The plain difference keeps only the last units: a heal at 0.987 of his health was 3 parts in a million off.
- Card: an idle card stands at 0 to 80 MHz of 2226, where one board alone passes the limit of a launch (20 ms). `decide` calls `WarmUp`, a kernel of 16,000 clocks, before every file.
- Card: a launch is timed by its OWN two events. From one record to the next, as `W1::Pieces` does it, a busy processor counts too: 102 ms for a kernel of 0.02 ms.
- Card: every function is `always_inline` (`DN_FN`). One call left and `Work` is reached by flat addresses, and the object goes into private memory. `build.sh` refuses that.
- Card: feed it long lists. Lists of 1,500 boards in pieces of 128 cost four times the time of full ones.
