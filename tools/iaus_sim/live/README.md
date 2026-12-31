# tools/iaus_sim/live: running a tune round

Host-only. Nothing here is in the DLL. Four small programs around `tools/iaus_sim/tune_driver.py`:

| File | What it does |
|---|---|
| `run_round.py` | starts or resumes one tune round, inside one systemd user scope, and writes the tuning files when it ends. `--round <name>` runs a manifest of `../rounds/` on the live table |
| `table.py` | THE LIVE TABLE (CA-1): the record of what ships and the base every round's delta is applied onto. Seed, show, apply, drop, remove, write the game files |
| `playpause.py` | pause while a game runs, and the pause by hand: held by `run_round.py`, from `<out>/pause_while_play` and `<out>/hand_pause` |
| `priority.py` | the priority level table, and get / set of a round's level, cores and pause while it runs |
| `gen_class_files.py` | a finished round's `summary.json` to per-class `MFO_Tuning/<class>.txt` files |
| `watch.py` | prints what a round is doing. Read-only |
| `test_live.py` | the tests of all four |

These replace the generator, the runner and the watcher of the 11-18 and 11-19 rounds, which lived in `/tmp` and were lost with it.
A round's directory belongs on a disk that survives a reboot. Never under `/tmp`.

## Start, stop, resume

```
tools/iaus_sim/live/run_round.py --out /mnt/.../tune-rounds/r3 -- --cells 15 --worlds builtin,LoreRim,Tuxborn,Vanilla
```

Everything after `--` goes to `tune_driver.py` unchanged. `--bin` and `--out` are the runner's own.

- The simulator is built once into `<out>/bin/sim` (or pass `--bin`). The result store's keys carry the binary's hash, so a round keeps one binary.
- Stop: SIGTERM or Ctrl-C to `run_round.py`, or `systemctl --user stop $(cat <out>/unit)`. Every simulator of the round stops with it.
- Resume: run the same command again. Finished simulator results are in the machine's result store (`tune_driver.py --store`, default `<parent of --out>/store/results.sqlite`) and are not run again. A round made before the store keeps its `<out>/cache.jsonl`: the driver imports it into the store once, with its keys as they were.
  The result is the one an uninterrupted round gives. `test_live.py` proves that on a small round (below).
- One runner per round: `<out>/round.lock` is held for the runner's whole life. A second `run_round.py` on the same `--out` exits with code 3 and changes nothing, with or without systemd.
- A resume with different driver arguments is refused. A round answers one question. Use a new `--out`, or `--new-args` when the change is meant. `<out>/round.json` keeps the ORIGINAL arguments and lists later ones under `history`.
- A resume with another simulator binary is refused (`--new-bin` to mean it). A result of the old binary reaches the new one only through verified reuse (a cell whose behaviour id is equal on both, re-checked on a sample, `iaus-sim-v4.md` 26), and the driver carries an old summary over only when every cell's behaviour id is equal.
- A round stopped from outside (`systemctl --user stop <unit>`, a kill of the driver) is recorded as `stopped`, like a signal to the runner.
- `<out>/round-status.json` holds the state: `running`, `stopped`, `failed`, `done`, `refused`.

## Priority

marth, 2026-11-23: "idle priority should be the default. But there should be a drop down to change the current priority".

The driver and all its simulators run in one systemd user scope, `mfo-tune-<out name>-<6 hex>.scope`. Its name is in `<out>/unit`.
The priority is a level. A level is two cgroup weights of that scope, so a change reaches every process at once, with no restart.
No process gets `nice`, `chrt` or `ionice`.

| Level | CPUWeight | IOWeight | Meaning |
|---|---|---|---|
| `idle` (default) | idle | 1 | runs only on CPU time nothing else wants (`cpu.idle = 1`) |
| `low` | 20 | 20 | a fifth of a normal unit's share under contention |
| `normal` | 100 | 100 | systemd's default |
| `high` | 400 | 400 | four times a normal unit's share |

- At launch: `--priority <level>`. Without it, the level remembered in `<out>/priority`. Without that, `idle`. A resume applies the remembered level again.
- While it runs: `priority.py <out> <level>`. It writes `<out>/priority` and calls `systemctl --user set-property --runtime <unit> CPUWeight=.. IOWeight=..`.
- `priority.py <out>` prints the level, the unit and the weights the unit has now, as one JSON line.
- **To add or change a level, edit `LEVELS` in `priority.py`.** It is the only table. The tune app's drop-down should import it:
  `priority.ORDER` (the names in order), `priority.DEFAULT`, `priority.get(out)`, `priority.set_level(out, level)`.
- No systemd user manager: the round runs at `nice 19` in its own process group, `<out>/unit` holds `none`, and both programs say loudly
  that live change is off. The level is still remembered for the next start.

Checked on this machine (systemd 257): the cpu and io controllers are delegated to the user manager, a round starts with `cpu.idle = 1`,
and `priority.py <out> normal` shows `CPUWeight=100 IOWeight=100` on the running unit, then `idle` again.

## Cores and pause

marth, 2026-11-30: "I also need to be able to adjust the number of cores live in the tuner, as well as a pause/resume". Both live in `priority.py`, on the same scope.

- **Cores.** `priority.py <out> --cores N` (1..nproc) or `--cores all`. It writes `<out>/cores` and calls `systemctl --user set-property --runtime <unit> AllowedCPUs=<range>`.
  The CPUs come from the TOP of the list (`cpu_list()` in `priority.py` is the one place that chooses): 8 cores on 16 is `8-15`, 1 core is `15`, so cores 0.. stay free for
  the game and the desktop. `all` sets `AllowedCPUs=` (no limit). A start or resume applies the remembered `<out>/cores`, like the level.
  The driver's `--jobs` is part of the round's frozen arguments and does not change: the same jobs just share fewer cores (a round with `--jobs 16` on 4 cores is slower per job, not
  different). `run_round.py` records the CPU set it was launched with in `<out>/launch_cpus` (a `taskset -c 0-7 run_round.py` shows up there), and the cores setting chooses the top N FROM that
  set: the range is 1..len(set) and N means exactly N cores (a bare AllowedCPUs would intersect with the taskset and give fewer, or replace it when disjoint). A round without the
  file (started by an older run_round) uses all CPUs. The app's drop-down and `priority.py` show that real count.
- **Changes while paused.** A level or cores change made on a frozen round is remembered and reported as `pending_resume` (not `applied`); `--resume` thaws, re-applies the remembered
  level and cores, and checks the cgroup took them (EffectiveCPUs). systemd records a set-property on a frozen unit but the cgroup does not take it, so this is not optional.
- **Pause / resume.** `priority.py <out> --pause` runs `systemctl --user freeze <unit>`: the cgroup freezer stops every process of the round (driver and simulators), memory stays, and
  `--resume` (`thaw`) continues exactly where it was. No driver or simulator call uses a wall-clock timeout, so a pause does not time anything out. A pause leaves `<out>/hand_pause`, which `--resume` removes: a round
  stopped while paused and started again starts paused. `priority.py <out>` shows `paused`, `cores` and the live `AllowedCPUs` / `EffectiveCPUs` / `FreezerState` in its JSON.
- **watch.py** shows `PAUSED` for a frozen round (never `STALLED?`), and the cores.
- **Stopping a paused round.** systemd REFUSES `systemctl stop` on a frozen unit ("Cannot perform operation on frozen unit"), and a SIGTERM to a frozen process waits. So `run_round.py`'s
  stop handler and the tune app's Stop thaw first (`priority.thaw(unit)`). A stop typed by hand on a paused round fails with that message: `priority.py <out> --resume` first.
  A round started by an OLDER run_round.py (no thaw in its stop handler) must be resumed before it is stopped: stopping it while paused leaves the wrapper hanging and the scope frozen.
- Python: `priority.get(out)`, `set_cores(out, n|"all")`, `pause(out)`, `resume(out)`, `thaw(unit)`, `parse_cores`, `cpu_list`, `nproc`.

Checked on this machine (systemd 257, 16 CPUs, cpuset delegated): `AllowedCPUs=8-15` shows `EffectiveCPUs=8-15` on a running scope, `AllowedCPUs=` returns `0-15`, `freeze` gives
`FreezerState=frozen`, `stop` on it is refused, `thaw` then `stop` works. `test_live.py` proves each on a throwaway scope.

## The tuning files

`run_round.py` runs `gen_class_files.py --out <out>` when the driver ends with 0. By hand:

```
tools/iaus_sim/live/gen_class_files.py --out <round dir> [--dest <dir>] [--label <text>]
```

Output: `<dest>/<class>.txt` for every class the round searched, and `<dest>/MANIFEST.json`. Default `<dest>` is `<out>/MFO_Tuning`.
The line syntax is the game's (`native/iaus/TuningFile.h`).

Where a value comes from: `tune_driver.final_curves()` over the round's `summary.json`. That is the accepted values of the classes,
rejudge and gap stages, less what the recalib stage withheld. It is the same function the joint gate and `ship.table` use. Nothing else
is a source.

It refuses, writes nothing and exits 2 when:

1. The recalib stage in the summary judged another table. In round 2 of 11-19 the 23 new classes were written empty although the log
   showed accepted values. The likely cause, not verified because the old generator is gone, was a summary seeded from an earlier round
   whose recalib rows covered 15 classes. Here recalib rows are never values. Recalib may only withhold, and only when it judged exactly
   this summary's accepted values. The driver also drops a carried-over joint and recalib result when `--cells` differs from the summary's
   (`tune_driver.carry_over`).
2. The joint gate did not pass on this table, or never ran in this round. `--unshipped` writes anyway and marks every file `NOT JOINT-GATED`.
3. `progress.log` and the summary disagree on an accepted value. Every knob the log shows accepted in a class's last search is compared, with its value, against the summary's own row for it. One differing knob stops the tool. `--accept-log-mismatch` writes anyway and records it in the manifest.
4. A value names a class outside the run's cells. (Two values for one knob cannot reach the tool: `final_curves()` keeps one, the classes stage's over the rejudged one.)
5. A class's search did not finish. Resume the round first.
6. A smoke round (`tune_driver.py --smoke`). Its numbers are not results. `--smoke-ok` exists for this directory's tests and marks every file SMOKE.
7. A partial round: a cell of the round's scope (`--classes` when it named classes, else every cell of `--cells`) was never searched. `--unshipped` writes the searched ones.

A searched class with no accepted value gets a file with a header and no value. A cell the round never searched gets no file, because
an empty one would drop the values an earlier round shipped for it.

Shared tables (`shared.txt`, `potions.txt`, `looting.txt`) are not written by this tool: a `--round` run writes every file from the live table (next section). The driver reports a shared value as a decision for the
coordinator (`summary.md`), and `MANIFEST.json` names every accepted shared value that no file carries (`shared_values_not_written`).

## The live table and the rounds (CA-1, `Docs/research/2026-12/class-agnostic-rounds-plan.md`)

marth 2026-12-15: "every round is always against oracles unless that thing has no oracle. In the cases with no oracles most things will be
pass fail. looting for example, or a town run. If there are non pass fail, non oracle rounds being run. Measured against in those cases is
against their own tweaking, as those passes are to get improved weights. comparing old runs with different parameters nay not be valid."

So the live table is the RECORD of what ships and the BASE a round starts from and applies its delta onto. It is never a gate and never a
number a round compares with.

```
tools/iaus_sim/live/table.py --table <root>/live/table.json seed --from <MFO_Tuning dir>     # once: the record of what ships today
tools/iaus_sim/live/run_round.py --round revalidate --table <root>/live/table.json --out <root>/rounds/r0   # then worth, loot, ...
tools/iaus_sim/live/table.py --table <root>/live/table.json show | drop --round <id> | remove [--file <cells>] [--knob <knob,...>] --base <sha> --why <text>
```

Pass `--table` explicitly (its default is `<parent of --out>/live/table.json`). Every round gets its OWN `--out`: a `--out` whose
`live-base.json` is no longer the table (another round shipped, rows were removed or dropped, or this round already shipped) is refused
before any work (`table.check_copy`, one rule for run_round and the driver); what the new `--out` shares with the old is served from the store.
`--round` refuses `--decisions ask`, and `round_delta` refuses a summary with open decisions (an open decision is a gate the runner does not take).

The game files (`table.FIXED_FILES`, pinned in a test to `native/iaus/TuningFile.cpp` BuildFileList): `shared`, `potions`, `looting`,
`town`, and every other `<slug>.txt` is a class file. TOWN IS NOT IN THE TABLE (review R1 of bb72865a: no round produces `town.*` values and
main keeps editing `town.txt`, so a held copy would silently revert it): `seed` skips `town.txt` and says so, `load` / `apply` refuse a
`town.*` row, and `write_files` copies the header source's `town.txt` (the repo's `out/SKSE/Plugins/MFO_Tuning`) byte for byte at write time.

- The round's driver gets `--live <table>`. It copies the table to `<out>/live-base.json` once and reads only that copy (a round is one
  question). The table's COMBAT values go into the simulator wrapper, so every base arm of the round is the live table played in THIS round
  with this round's binary, U and seeds. A candidate given later on the command line overrides it (the simulator keeps the last value of a
  repeated `--curve` or `--set`: checked on the real binary). The LOOT-SIDE values (`loot.*` and the eight loot-side `worth.*` rows, ONE
  classifier `table.side_of`) go on the loot command sites only, so shipping a loot value moves no combat key.
- How each kind of round is gated:
  - an area with an oracle (worth, the tree-OFF rows, globals): its own search against its own base as before, then the joint on the whole
    table against the live one AND the oracle gate (`--oracle-gate`, `tune_driver.oracle_gate_check`), the oracle gap run on both tables in
    this round. RULE (marth 12-15, option 1): a CELL fails when its gap rose by at least `ORACLE_GATE_MIN_EFFECT` (= `ACCEPT_MIN_J`, the
    search's own 0.15 J acceptance bar) AND Holm's step-down over the cells tested rejects "no rise" at family-wise `ORACLE_GATE_ALPHA` 0.05
    (one-sided); the POOLED gap fails on any rise beyond noise (d > 2 se). `round_delta` refuses a combat value from a round without it.
    THE RATCHET: every round with an oracle line writes the oracle gap itself (pooled and per cell, of the table after and of its base) into
    its history entry (`oracle_gap`, `run_round.round_record`), so the trend toward the oracle shows across rounds. A record, never a gate.
  - an area without an oracle (loot; town later): pass / fail rows first (one more crime or guard-seen take rejects), then the value
    against its own base in this round, gold at today's rate and the GOLD FENCE (marth 12-15: not worse with gold left out either).
  - nothing is ever compared with an older round's numbers: a summary made on another live table is not carried over (`carry_over`).
- `revalidate` re-measures the seed's tweaks against what they tweaked (the compiled table), in one round, under today's binary and U,
  oracle gate on. A PASS (it needs the oracle line too) is recorded in the history (with an empty delta). A FAIL records nothing, names the
  failing cells and exits 4: `table.py remove --file <cells>` and run it again in a NEW `--out` (most of it is served from the store).
  A refusal of the WHOLE table (or one that names no cell) names no rows: take none out.
- A round whose joint FAILED records nothing, and neither does one whose loot table was rejected and that ships no combat value: exit 2,
  state `refused`. A history entry from before with a failed joint does not meet a `needs` (`table.ran_rounds`).
- After the driver ends with 0: `round_delta` (ship.table + ship.sets, plus a loot table the final checks kept; every value must be in a
  file the manifest ships), `gen_class_files.plan()` when class rows are in it (its refusals stand), `table.apply` under a lock, REFUSED
  when the table is no longer the base the round measured on, and under the same lock every game file written from the table to
  `<table dir>/MFO_Tuning` (shared, potions, looting, every class file, and the shipped `town.txt` copied verbatim; headers from `out/SKSE/Plugins/MFO_Tuning`;
  read back the game's way; a file only table.py's own earlier MANIFEST listed and that is not written now is removed, listed in
  MANIFEST.json `removed`; any other file is kept and named). The files are built and verified in a scratch folder BEFORE the table is
  saved; a failure after that is reported as "TABLE APPLIED, GAME FILES NOT WRITTEN" (`table.py write` redoes them). `table.py drop` and `remove` rewrite
  the folder too. Deploying that folder is the existing step.
- Manifests (`tools/iaus_sim/rounds/*.json`): `name`, `area`, `driver_args`, `needs`, `ships`, `oracle`, `gate`, `knobs`, and `blocked`
  when the round cannot ship yet (`base-off`: CA-3; `globals`: the globals stage's winners are not in `final_sets()`). To add a round: a
  manifest. Town is not here: the town redo (`Docs/research/2026-12/town-redo-plan.md`) owns it.

## Watching

```
tools/iaus_sim/live/watch.py <round dir> [--interval 30] [--once]
```

State (`PAUSED` when frozen), unit, level, cores and live weights, the stage, per class the knobs judged and values accepted, the last log lines, and how long ago the
log moved. It prints `STALLED?` when the unit runs and the log has been quiet for 45 minutes (`--stall-min`). A long oracle pass at idle
priority on a busy machine can be that quiet, so it is a prompt to look. It exits when the round is done (0), failed (1), refused (2) or stopped (3).

## Tests

```
python3 tools/iaus_sim/live/test_live.py                      # 42 tests, a few seconds (some start a stand-in round)
SIM_BIN=<built sim> python3 tools/iaus_sim/live/test_live.py   # + the stop / resume proof, about two minutes
```

The proof runs one small round to the end, runs it again with a SIGTERM inside the classes stage, resumes with the same command, and
compares the two `summary.json` files (less the cache statistics and the wrapper path) and the tuning files. It also checks that no
process of the stopped round is left and that the resume reused the cache.
