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
| `Gen.h` | generated boards (`gen:<seed>:<file>`): recorded ones changed at random, for rules no recording reaches |
| `check.cpp` | host proof against the sim's own text, and one host thread's time (`--time`) |
| `cover.cpp` | boards by rule and family. Exit 3 when a rule has no board |
| `Plants.h`, `plants.sh` | planted defects in the tables, host (`check`) or card (`decide`) |
| `defects.py` | planted defects in the text of `Dense.h` |
| `decide.cpp`, `decide_dev.hip`, `Decide.h` | the card against the host, and its time held (`--hold 60 --duty 0.75`) |
| `rec.py` | records the boards with the tune's and the oracle's own commands, built from `tune_driver.py` |
| `host.sh`, `build.sh`, `smemcheck.sh` | builds. `build.sh` runs smemcheck and the private memory gate itself |

## Run

```
D=_tuning/gpu-plan/d1            # boards are game data: never in git
SIM_OUT=$D/bin/rec SIM_CXXFLAGS=-DSIM_GPU_REC tools/iaus_sim/run.sh --help
python3 tools/gpu/dense/rec.py --bin $D/bin/rec --out $D/rec
tools/gpu/dense/host.sh check cover
$D/b/cover $D/rec/*.bin gen:1:$D/rec/tune.knight.bin ...
$D/b/check $D/rec/*.bin gen:1:$D/rec/tune.knight.bin ...
tools/gpu/dense/plants.sh $D/b/check <files> ; python3 tools/gpu/dense/defects.py <files>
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

## What it refuses

`Out::bad`, counted by reason, never answered: `Tuning::spellWorth.live > 0`, more than 8 foes or 3 allies, a resist outside actor values 40 to 45, a body without a
health maximum, one form twice in a book, a K over six, and full working memory (384 rows, 64 in the short list, 768 book rows, 96 far heals).

## Traps

- The running decision is never cut by the K-th score. The tail of the ranked list is pruned against the rows scored BEFORE a row, so the tail depends on the generator's order.
- The cap counts candidates that are MADE (vetoed ones too), in the generator's order. A cooled power attack is made.
- Two rows of one key inside a tie keep the order of their scores (the sim's sort is stable).
- Card: every function is `always_inline` (`DN_FN`). One call left and `Work` is reached by flat addresses, and the object goes into private memory. `build.sh` refuses that.
- Card: feed it long lists. Lists of 1,500 boards in pieces of 128 cost four times the time of full ones.
