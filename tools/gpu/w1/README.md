# tools/gpu/w1: the slow spots, second round (GPU slice W1)

Benches for the card-native forms of what W0 left slow. Results: `Docs/research/2026-12/gpu-w1-results.md`. Nothing here is part of the DLL or of the sim;
the definitions of WHAT is computed stay `native/iaus/kernel/` (slice G6n's tree for the decision, G5c's for the movement pass).

| File | What |
|---|---|
| `Dense.h`, `Prep.h` | the FIRST form of the dense decision and its tables. The decision itself moved to `tools/gpu/dense/` (complete, slice D1); these two stay only because `Snap.h` writes their rows and `snap` runs them. Do not add a rule here |
| `Boards.h` | the recorded boards (W0's `boards.bin`) |
| `Snap.h`, `SnapWorld.h`, `snap.cpp`, `snap_dev.hip`, `SnapDev.h` | the snapshot as (decider x body) pairs over world columns, host and card, then the decision on the card's snapshot rows |
| `Found.h`, `found.cpp`, `found_dev.hip`, `FoundDev.h`, `build_found.sh` | the movement window's points stage (Generate's points, the spot kind's own score, the first few) as one wave a unit, against G5c's serial text |
| `stats.cpp` | what the recorded boards hold (counts that sized the tables) |
| `Dev.h`, `DevCore.hip.h` | card memory, timed launches (queued, each checked under 20 ms, the piece halved past 12 ms), the wave policy |
| `host.sh`, `build.sh` | builds: host only (`stats`), device + host (`snap`); ROCm 7.2.4, `-mllvm -disable-lsr`, then `scratch.sh` |

Run (W = `_tuning/gpu-plan`): `tools/gpu/w1/build.sh snap && tools/gpu/dense/smemcheck.sh $W/w1/b/snap && tools/gpu/w0/guard.sh <log> $W/w1/b/snap $W/w0/boards.bin`;
`tools/gpu/w1/build_found.sh && tools/gpu/w0/guard.sh <log> $W/w1/b/found
$W/native-plan/windows.bin 2000`. Every device run goes under the guard (`tools/gpu/w0/guard.sh`) and asks `Guard::Ok()` before each launch group.

Traps found: the running decision must never be cut by the k-th score (the commitment window reads its place); a recorded body order must be kept within
the party and within the foes (the snapshot orders by body slot as the sim walks `F.b`); a foe on a party member the snapshot does not list (a summon) is
still "on an ally".
