# tools/gpu/dense: the followers' decision as tables (GPU slices D1, D2)

A second form of the followers' decision (Generate, score, pick, posture, ask list, the rows the movement pass reads), driven by tables, for the card and
for a host thread. **The rules are `native/iaus/kernel/` (`KGenerate.h`, `KScore.h`, `KDecide.h`, `KPick.h`, `KAreaCensus.h`). This text defines nothing.** It is
only allowed to exist while `check` says it answers like them. Nothing here is part of the DLL or of the sim.

**NEEDS A PORT BEFORE THE NEXT USE (2026-12-23, MFO-B1165).** The kernel renamed what these replicas read when the player became one companion
(`targetIsAlly`, `playerTargetId`, `foeOnPlayer`, `playerTarget`, `onAlly`) and changed the focus, the top-five cut and the taunt's `playerTtl`.
Nothing here, or in `tools/gpu/w1` and `tools/gpu/dllequiv`, answers like the kernel until it is ported.

| File | What |
|---|---|
| `Tables.h` | the rows the decision reads: `Kit` (his book as columns), `ProfT` (his class's curves), potions, food, `BoardD`, `ActorD`, row words, and `Work` (its working memory), `Out` (its answer) |
| `Dense.h` | the decision itself, phases over a policy `P` (`Each`, `One`, `Max`, `Min`, `Or`, `Take`). One text for card and host |
| `Prep.h` | host: recorded boards to tables. `Stand` = what stands for a whole fight, the rest is what a lap writes |
| `Boards.h` | loads a recorded file and asks the sim's own text for the answer (`Boards::Ask`) |
| `Gen.h` | generated boards (`gen:<seed>:<file>`): recorded ones changed at random, for rules no recording reaches; `Rare` = the one situation in which a rule decides, `Exact` = numbers equal to the bit and the other edges of a rule. `wild:<seed>:<spec>` = a random tuning beyond the driver's lists |
| `Knobs.h`, `knobs.py` | `knobs:<file>:<spec>`: a random tuning drawn from `tune_driver.py`'s whole knob table (`k*.txt`), or past its lists where its edge stage looks (`e*.txt`) |
| `knobs/*.txt` | tunings kept because a mistake shows under them alone (`defects.py` runs them): `prod`, `less2`, `classfit`, `spot`, `light`, `bash` (the last for `gen:` seeds with bit 8) |
| `Compare.h` | THE ONE COMPARISON of an answer with the sim's own text's, its limits, what counts as "on an edge", and the named boards |
| `Outside.h` | boards put outside the text's domain or past one of its capacities, each must be refused for its own reason (`check` or `decide --outside N`) |
| `check.cpp` | host proof against the sim's own text, and one host thread's time (`--time`) |
| `bits.cpp` | every light's score and every score of a heal to walk for: equal to the reference's TO THE BIT, or exit 3 |
| `cover.cpp` | boards by rule and family. Exit 3 when a rule has no board |
| `Plants.h`, `plants.sh` | planted defects in the tables, host (`check`) or card (`decide`) |
| `defects.py` | planted defects in the text of `Dense.h` and `Tables.h`, the reviews' too. A row is judged by `check`, or by `bits` where the row says so |
| `shards.sh` | `check` on a list of specs in shards, one table, the edges judged over all shards AND, by `check` itself, in each one (3 and one in 100,000 of its own boards): stricter than one run |
| `decide.cpp`, `decide_dev.hip`, `Decide.h` | the card against the host, and its time held (`--hold 60 --duty 0.75`) |
| `rec.py` | records the boards with the tune's and the oracle's own commands, built from `tune_driver.py`, and the oracle check's generated set (`--groups draw`). `--ship game` by default: every cell as the game ships, the pooled runs at `target`, and `extra.taunt*` / `extra.legacy-roads` for the rules of roads that ship OFF. `--ship legacy` is the old corpus |
| `host.sh`, `build.sh`, `smemcheck.sh` | builds. `build.sh` runs smemcheck and the private memory gate itself |

## Run

```
D=_tuning/gpu-plan/d2            # boards are game data: never in git
export DN=<a build folder of your own> CPUS=0-7 NICE=10      # no default: a build never lands in another slice's folder
SIM_OUT=$D/bin/rec SIM_CXXFLAGS=-DSIM_GPU_REC tools/iaus_sim/run.sh --help
python3 tools/gpu/dense/rec.py --bin $D/bin/rec --out $D/rec
tools/gpu/dense/host.sh check cover bits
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
6. If the kernel orders two rows of the family by an EXACT compare of their scores (`==`, `<`, no tie width), the score must come from `ProdX` like `LightX` and `FarX`, factor by factor in the kernel's order, and `bits.cpp` must see it.
7. `cover`, `check`, `bits`, `plants.sh`, `defects.py`, `decide`: all PASS.

## What counts as "on an edge"

A board whose two answers differ is UNLIKE, unless `Compare.h` `OnEdge` proves the difference to be a rounding of the reference itself. Two proofs, nothing else:

| Form | The proof |
|---|---|
| a limit | the reference gives the dense answer, in full, once `tieEps`, `actFloor`, `preemptMargin` or a rank's floor moves by a hair (3 to 10 parts in a million, or a third or a tenth of that, for two pairs of rows may stand within one hair), AND the dense text gives the reference's answer once its own copy moves so: both scores lie on the limit. The first half alone excused some 100 boards of a planted error, and so did a floor of 1 pushed past 1 |
| the reference's own rounding | the dense scores are within the limit of the reference's formula worked out WITHOUT rounding (long double) |

Every such board is printed with its form. A run with more than 3 and one in 100,000 fails. Seen by D2: 0 of 740,043 as shipped, 0 to 6 under each of 56 random ones (46 of 41.4 million boards). Under a planted defect the rule stays on in `defects.py`: a defect is caught by boards UNLIKE only.

**Two scores have no edge at all.** The kernel orders its lights (`OrderLights`) and its heals to walk for (`TopRankedFarInto`) by an exact compare, so one unit of the last place there is another answer. D1 excused a light that was one unit off,
and under random tunings five boards came up that no proof covered (lights two units apart, two far heals one unit apart). They are not excused now: `LightX` and `FarX` work those two scores out with the kernel's own powers in the kernel's own
order, and the edge form for lights is gone. `bits.cpp` holds them to it: a wrong power or another order
of the factors moves a last unit in 0.3 to 23% of the scores, and 20 million boards under 27 random tunings had none that decided by the powers, so `defects.py` lets `bits` and not `check` judge those three rows.

**Named boards** (`Compare.h kNamed`). One board is unlike and stays so, by name and by board number: a ROLL between two actions that falls within the last unit of its score from the line between them. The two actions are both in the lottery, and the
roll picks the other one of them. It costs what any other roll of the same lottery costs. `RollOnBorder` proves it each time: a width of the lottery moved by at most one part in 100,000 makes each text give the other's answer. `check` fails if a named board is unlike in
any other way, and if it stops being unlike (then take its name out). A new unlike board is never added here without its numbers.

**Boards a defect needs.** Three rows of `defects.py` ("the rows before the casts have no order", "a light counts only when it is wanted", "a row without a shape term is pruned") decide once in some hundred thousand boards: give them a million, many
`gen:` seeds of the `tune` and `extra` recordings. The `gen:` seeds with bit 8 hold heals of a scratch, where the reference's own rounding is seen far more often than on played boards: their list must be 0 unlike, its edges do not fit the allowance and are only counted.

## What it refuses

`Out::bad`, never answered, counted by reason (`Prep.h` `Why`, one word each in the table of `check`): `Tuning::spellWorth.live > 0`, more than 32 foes or 4 allies, a resist
outside actor values 40 to 45, a body without a health maximum or an id, one form twice in a book, a K outside 3 to 6, a gate curve that does not close at 0, a curve or a tuning
number that is not one (NaN, infinite, negative where the text needs a sign), an `actFloor` under 1e-30 (0 too: the search offers 0.1 to 0.3, and 0.05 is the lowest `check` was run at. Under 0.01 the gate fails: scores that small have more rounding than one in 100,000 boards on edges), a distance, place or price that is not a number, a level of 0, one id twice on a board; and full
working memory (`Tables.h kList`: 640 rows over the floor, 96 in the short list, 768 book rows once the cap is counted, 96 far heals; `check` prints how much of it the fullest board used). Every `Why` and every capacity has a plant (`Outside.h`), which must be refused for that reason on every board it changes.

## What no board shows

- The hair under the floor of the pool (`- 1e-6f`, twice in `Pick`) and `<` against `<=` at `tieEps`, the floor and the bar of the window. A board parts them only when two scores are a few parts in ten million apart, and
  there the reference itself hangs on its rounding: `a limit` excuses it by design. Two scores that are equal to the bit pass both forms.
- A light made PAST THE CAP is no light (`Buffs`: the cap is asked first). Counting it would only keep a ward that `K` better rows beat, which nothing reads but a chain of ties it might part.

## Traps

- A foe is a bit of a `u32` in the row words, but a PLACE among the five kept ones (`Out::top`) in the pair words.
- `rel`, `cnt`, `d` and the short list share one piece of `Work` (a union), each alive in its own phase: the relevances until `Facts` ends, the counts inside `CapLimit`, the distances from `Areas` to the last cast, then `Fars`.
- The list may be over-full (`w.n > kList`) until `Cuts`: whoever walks it before clamps (`Fars`).

- The running decision is never cut by the K-th score. The tail of the ranked list is pruned against the rows scored BEFORE a row, so the tail depends on the generator's order.
- The cap counts candidates that are MADE (vetoed ones too), in the generator's order. A cooled power attack is made.
- Two rows of one key inside a tie keep the order of their scores (the sim's sort is stable).
- `Prod` is KScore.h's own form in the set's own order, `s + (1 - s) * mod * s`. Another form of the same value parts equal lights by a last unit (`defects.py` "the exact product in a form of its own"). `ProdX` is the same form for the exact scores.
- A class may part the curve or the weight of ONE family: `Fit<f>()` and every term are read a family (`At(family, consideration)`), never one for all casts.
- One potion of several kinds gives several rows of the RUNNING key. The first K may hold nothing else, the movement pass reads one of them and goes on below (`nRun`).
- Rows before the casts prune one another too: `Order` gives each its place in `GenerateInto`.
- A row with no SHAPE term (an invisibility potion, a hold or a step on his class) is never pruned: KScore.h compares inside its walk over the shapes (`Shapeless`).
- `w.lights` means a light was MADE, vetoed or not (KDecide.h `anyLight`): then no heal and no ward is pruned.
- `1 - u^a` near `u = 1` goes through `Less2`. The plain difference keeps only the last units: a heal at 0.987 of his health was 3 parts in a million off.
- Card: an idle card stands at 0 to 80 MHz of 2226, where one board alone passes the limit of a launch (20 ms). `decide` calls `WarmUp`, a kernel of 16,000 clocks, before every file.
- Card: a launch is timed by its OWN two events. From one record to the next, as `W1::Pieces` does it, a busy processor counts too: 102 ms for a kernel of 0.02 ms.
- The two scores to the bit are ONE loop over the considerations out of a switch (`ProdX`). Written out as a product like the others, sixteen copies of the kernel's pow cost the card 204 spilled registers. The inliner also stops at 1,100 blocks, with
  "conflicting attributes" as its only word: hence `-amdgpu-inline-max-bb=0` in `build.sh`.
- Card: now and then ONE launch takes 3 to 14 ms among neighbours of 0.1 ms, in the middle or at the end of a group: none of the ten seen (`d2/n/slow.txt`, `card-*.txt`) was the first after `WarmUp`. D1's build has them too. That is not a clock ramp and not this text: something else had the card for that
  moment (which other user it is was not measured). Two of 36 and 52 ms were refused before this was printed, so where they stood is not known. `DN_SLOW=3` prints each with its neighbours, a refusal always does. The limit stays: run a refused list again.
- Card: every function is `always_inline` (`DN_FN`). One call left and `Work` is reached by flat addresses, and the object goes into private memory. `build.sh` refuses that.
- Card: the size of `Work` is speed: how many boards stand on the card at once hangs on it. The full lists (11 KB) cost every board 30% more than the 7.6 KB of D1. So `RunDecide` runs all boards with small lists
  (`kListS`, `kShortS`), and those that overflow them (about 2% on the lists with the largest books, none elsewhere) again with the full ones. What the full ones cannot hold is refused.
- Card: feed it long lists. Lists of 1,500 boards in pieces of 128 cost four times the time of full ones.
