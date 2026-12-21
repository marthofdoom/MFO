# tools/gpu/w1: the slow spots, second round (GPU slice W1)

Benches for the card-native forms of what W0 left slow. Results: `Docs/research/2026-12/gpu-w1-results.md`. Nothing here is part of the DLL or of the sim;
the definitions of WHAT is computed stay `native/iaus/kernel/` (slice G6n's tree for the decision, G5c's for the movement pass).

| File | What |
|---|---|
| `Dense.h` | the decision (Generate + score + pick) as phases over dense tables, one text for card and host (policy `P`: `Each`, `One`, `Max`, `Min`, `Take`, `Or`) |
| `Boards.h`, `Prep.h` | the recorded boards (W0's `boards.bin`) and their dense tables: kits (a fight's book as columns), profiles (resolved curves), BoardD / ActorD rows, row masks |
| `check.cpp` | host: every score, the pick and the tries of the dense text against the sim's own text (`Boards::Full`); host one-thread time |
| `decide.cpp`, `decide_dev.hip`, `Decide.h` | card: the dense decision, one wave a board; `--parts` the breakdown by phase, `--plant` a planted defect, `--wall <duty>` 4 s on end |
| `Snap.h`, `SnapWorld.h`, `snap.cpp`, `snap_dev.hip`, `SnapDev.h` | the snapshot as (decider x body) pairs over world columns, host and card, then the decision on the card's snapshot rows |
| `Found.h`, `found.cpp`, `found_dev.hip`, `FoundDev.h`, `build_found.sh` | the movement window's points stage (Generate's points, the spot kind's own score, the first few) as one wave a unit, against G5c's serial text |
| `stats.cpp` | what the recorded boards hold (counts that sized the tables) |
| `Dev.h`, `DevCore.hip.h` | card memory, timed launches (queued, each checked under 20 ms, the piece halved past 12 ms), the wave policy |
| `host.sh`, `build.sh` | builds: host only (`check`, `stats`), device + host (`decide`, `snap`); ROCm 7.2.4, `-mllvm -disable-lsr`, then `scratch.sh` |

Run (W = `_tuning/gpu-plan`): `tools/gpu/w1/host.sh check && $W/w1/b/check $W/w0/boards.bin`; `tools/gpu/w1/build.sh decide && $W/w0/g5c/tools/gpu/smemcheck.sh $W/w1/b/decide &&
tools/gpu/w0/guard.sh <log> $W/w1/b/decide $W/w0/boards.bin --parts`; the same for `snap`; `tools/gpu/w1/build_found.sh && tools/gpu/w0/guard.sh <log> $W/w1/b/found
$W/native-plan/windows.bin 2000`. Every device run goes under the guard (`tools/gpu/w0/guard.sh`) and asks `Guard::Ok()` before each launch group.

Traps found: the running decision must never be cut by the k-th score (the commitment window reads its place); a recorded body order must be kept within
the party and within the foes (the snapshot orders by body slot as the sim walks `F.b`); a foe on a party member the snapshot does not list (a summon) is
still "on an ally".
