# MFO Tuning Lab

A Linux desktop app (PySide6 / Qt 6, follows the KDE light/dark theme) for the IAUS tuning simulator. It never imports the simulator: it drives
`tools/iaus_sim/tune_driver.py` and the sim binary through their command lines and reads their output files. `tools/iaus_sim/` is not touched.

    tools/tune_app/install.sh     # KDE menu entry (~/.local/share/applications/mfo-tuning-lab.desktop) + the venv
    tools/tune_app/run.sh         # or start it directly; first start builds ~/.local/share/mfo-tune-app/venv from requirements.txt (pinned)
    tools/tune_app/selftest.py    # headless: readers on real run dirs, grammar, deploy to a temp dir, offscreen GUI + screenshots
                                  #   MFO_TUNE_CONF=<dir> QT_QPA_PLATFORM=offscreen selftest.py --runs <run dir>... --shot out.png

Priority (marth 2026-11-23: "idle priority should be the default"): `mfo_tune/prio.py` loads `tools/iaus_sim/live/priority.py` by path from the Settings repo, so the app and `run_round.py` share one level table. The old nice field is gone from the Launch tab (the Oracle runs tab and the Settings default still use nice).
The default runs root is `/mnt/gaming/modlists/Projects/_tuning` when it exists (a value saved in settings.json wins). `selftest.py` starts its own `sleep` scope to test the live change; it stops only that scope.

Settings live in `~/.config/mfo-tune-app/settings.json` (`MFO_TUNE_CONF` overrides the directory). Run dirs are found under the "runs root" and any
"extra run roots" (a directory holding `progress.log` or `summary.json`), plus the `--out` of every running driver.

## The simple window

What opens: one list of everything that can be tuned (`ui/home.py`, the approved mock-up of 2026-12-22), from real state only.

- **A line's state** (`mfo_tune/board.py`): Running (a round that covers it is alive, however it was started) > Not ready (an unfinished class of
  `ClassTable.cpp`, Town visits, and Default: the driver's `globals` winners cannot ship yet) > Needs a retune / Tuned > Not tuned. "Last tuned" is
  the newest of its value in the live table and a finished round somebody answered. **Needs a retune** = a file that decides how followers fight
  (`native/iaus/`, the class table) differs from the last commit before that date, comments ignored (git; when git cannot tell, nothing is claimed).
  A seeded value only has the day it was seeded ("in use since"). The rules are compared from the day the round STARTED (its simulator is built
  then). A kept old version counts as tuned only when the round had passed its checks.
- **Start** writes `<runs root>/rounds/app-.../manifest.json` and runs `run_round.py --round <manifest> --no-generate`: nothing reaches the live
  table by itself. A class round also searches Melee, Ranged and Mage class first; the basic followers' round does not. Each KIND of round is held back by its own
  setting in `mfo_tune/games/skyrim.py`, each with its own plain reason: `gear_ready` (Gear value), `loot_ready` (Looting), `fights_ready` (every
  fighting round; the expert Launch tab warns and may still start one), and Default by `shared_ready` beside them. Also refused while a round runs or a result waits for a decision. One window at a time (`rounds/.start.lock`).
- **The Gear value card** (`ui/home.py` `draw_card`, texts and readers in `games/skyrim.py`): the one line with a page of its own. Three parts
  (gear numbers, potions, summary), the driver's own time estimate before the start (`gear_round.estimate_lines`, asked in a process of its
  own), progress from the gear stage's lines and the driver's CPU hours, and the result from `summary.json` in plain words. Gear numbers are
  never used or copied (`gear.txt` "waits for the next game version", `tuningfiles.WAITS`); only potion rules can go into the game. To add a row
  of the gear table, add its name to `gear_rows`; a new reason a row is held goes in `_HELD`.
- **Use this version** (`mfo_tune/results.py`) applies that line's values with `table.apply`, after `run_round.round_delta`'s gates and
  `gen_class_files`' refusals, and rewrites `live/MFO_Tuning`; copying into a game folder is the expert "Tuning files" tab. A delta that holds a
  Melee / Ranged / Mage class value or a shared value was tested as a whole and goes in as a whole (`results.bundle`, the one rule). Refused when
  another result went in since the round measured, and while a round runs or can still be continued. **Undo** takes back the newest use only.
- **Pause**: the runner holds it (`tools/iaus_sim/live/playpause.py`), so it works with the app closed. `<out>/hand_pause` = by hand (a game that
  ends never lifts it); `<out>/pause_while_play` = `off` to run during a game. The computer-wide `game-pause` hand pause is honoured and never
  touched. A round started by an older `run_round.py` can be paused but does not pause itself. Paused time is left out of the time-left estimate
  (`<out>/pauses.jsonl`).
- Nothing restarts a round after a reboot: the window shows it and offers Continue.
- **Another game** = a module in `mfo_tune/games/` and its line in `PROFILES`. No game text belongs in `ui/` or `board.py`.
- Keys: Up / Down walk, Enter presses, Escape goes back. No gamepad support.
- Checks: `selftest.py` (all), `selftest.py --home-only --shots <dir>` (this window on fixtures, every view light and dark). `MFO_TUNE_THEME` forces a theme.

## Expert tools (the former window; "Expert tools" on the list, or "Advanced" in the Tune sheet)

| Tab | What it does |
|---|---|
| Launch run | Every driver option as a control (classes, stages, worlds, `--knobs`, `--no-race` when the chosen driver has it, `--rejudge`, `--sim-flags`, `--jobs`, taskset cores, priority (drop-down, default idle), `--smoke`, `--for-class`, out dir, extra args). The exact command is shown before launch; rounds start through `tools/iaus_sim/live/run_round.py` (one systemd user scope per round, tuning files written at the end), detached (`setsid`), so closing the app never stops it. The drop-down follows the out dir: a new dir is always idle, a resumed dir shows its remembered level, and `--priority` is sent only when you pick a level for that dir. "New arguments" / "New binary" tick run_round's `--new-args` / `--new-bin`; a resume that changes the arguments or the binary is refused in the app (with the reason) unless ticked; a launched run that exits 1/2/3 shows what it printed; a `--smoke` run adds `--no-generate`. A round counts as running while its run_round.py wrapper or its `round.lock` is alive (building, hashing, writing files). A warning shows for an out dir under `/tmp`. Resuming an existing out dir is flagged. "Build…" runs `tools/iaus_sim/run.sh` into the chosen binary path. |
| Current runs | Every known run and running driver: stage, class, pass, cores in use, elapsed, ETA, last line age. Selected run: stage timings, `phases.txt`, live `progress.log` (filters: accepted only / class / text), **Priority drop-down** (levels from `live/priority.py` ORDER, the one table; edit `LEVELS` there): shows the run's level and changes it live through `priority.set_level` (cgroup weights of the round's scope, no restart); shows the unit's LIVE level (with the remembered one beside it when they differ) and enables only when `<out>/unit` equals `run_round.unit_name(out)` and the unit runs; otherwise disabled with the reason (no unit, no systemd, another scope's unit, not running); systemctl runs off the GUI thread; errors are shown. **Cores drop-down** (All, 1..nproc) and **Pause / Resume button** sit beside it (marth 2026-11-30): they call `priority.set_cores` / `pause` / `resume` live on the round's scope, behind the same unit guard, off the GUI thread, errors in a box; cores use the TOP CPUs and the driver's `--jobs` does not change (the jobs share fewer cores); a paused run shows PAUSED in the table, header and note, and Stop thaws it first (systemd refuses to stop a frozen unit). The header shows `round-status.json` (state, exit codes). Stop (SIGTERM to the process group, after a confirm; a stopped run resumes by launching the same command). The ETA is rough: finished classes of this round give the per-class mean, other stages use their longest earlier timing. |
| Tunings | Per run and class: knob table (shipped, new, pass, d, se, d/se, verdict and why), the kept list, a diff of two runs' kept tables, open decisions, per-class overview. |
| Vs oracle | `gap-run.json`: J headline, per-class gap bar chart (1 se bars), compare two runs, metrics per class, divergence ledger, the driver's gap stage (shipped vs tuned), J over runs. |
| Oracle / scenario runs | Builds a sim command (world, classes, scenarios, `--oracle`, K / horizon, seeds, fights, `--curve` / `--set`, class-oracle, gap scenarios, rating, decline, flags), launches it detached into `<runs root>/simruns/<name>/` (`command.txt`, `out.txt`, `result.json`) and shows earlier results. |
| Tuning files | Generates `<class>.txt`, `shared.txt`, `potions.txt` (`worth.*`), `looting.txt` (`loot.*`) from a run's kept values, edits them with line validation, backs up and deploys to LoreRim (local copy) and/or the Deck (ssh + scp; an asleep Deck is reported and a retry offered), then reads `[tuning]` lines from both MFO.log files. Backups are `name.bak-<time>` next to the file. |
| Settings | Paths. |

## Unfinished rounds and Resume (marth 2026-12-15)

After a power cut or reboot a round stops and nothing restarts it; its finished results survive in the result store, and running the same command resumes it. The app shows such rounds and resumes them with one button.

- **UNFINISHED** is one predicate (`mfo_tune/resume.py` `is_unfinished`, the only reader): `<out>/round.json` exists AND (`round-status.json` is missing, or its state is `running` / `stopped`) AND no live round process (driver or run_round.py) and `round.lock` not held. `done` / `failed` / `refused` are ended, never unfinished.
- Current runs: the State column reads UNFINISHED (bold, listed right after the running rounds), the header says "UNFINISHED: interrupted at <round-status updated>", a banner counts them, and the tab title shows the count. Rounds are found under the run roots and under `<root>/rounds/` (e.g. `_tuning/rounds/`), also when the app did not launch them.
- **Resume...** (selected unfinished round): re-launches `run_round.py` detached, with the DRIVER arguments from `round.json` (`driver_args_now`, else `driver_args`) and run_round.py's OWN arguments (`--out`, `--bin`, `--round`, `--table`, `--dest`, ...) from `round.json` `runner_args` (written by run_round.py itself, so a round started from a shell resumes too; with `--round` the driver arguments are `runner_driver_args`), else from `<out>/launch-command.txt` (written by the Launch tab). `--priority`, `--new-args` and `--new-bin` are dropped: the level and cores are the remembered ones (`<out>/priority`, `<out>/cores`), run_round.py opens the same systemd scope, and the button never changes arguments or binary. A recorded command without `--bin` resumes without it (the check hashes `<out>/bin/sim`); `runner_cwd` is the launch directory and what relative paths mean. A `--round` round compares its user driver arguments with `runner_driver_args_now` (else `runner_driver_args`). `resume.conflicts()` (`prio.resume_conflicts()`, which compares `driver_args_now` else `driver_args`) runs first; the rows say STOPPED (a Stop of the round) or INTERRUPTED (no process, last seen ...: power cut or kill), both resumable, and only INTERRUPTED ones raise the banner. A conflict (or a missing `--bin` binary) refuses with the reason and starts nothing.
- A round with neither `runner_args` in `round.json` nor a `launch-command.txt` (started from a shell before run_round.py recorded them) is NOT resumable from the app: the refusal says so, and guessing the arguments would change what the round ships. Resume it with the command it was started with; once run_round.py has been restarted on it, it records them.

## Specialized rounds (generalized vs one list)

Launch run > **Mode**. *Generalized* is the unchanged default (the Worlds checklist, out dir as named). *Specialized (list-trained)* + a list picked
from the drop-down (the Worlds checklist's own entries, minus builtin) runs the driver with `--worlds <list> --train-world <list>`, into
`<runs root>/<name>-spec-<list>`. The "also keep the builtin world" box is greyed: the driver refuses other worlds next to the train world until the
fence worlds exist (train-world plan slice S3; marth's D2 = A is the list alone). Launch writes `spec-manifest.json` into the out dir: mode, list, the
generalized round it is "Compared against" (type its name, optional), the worlds used, the train world and a note.

### Specialized rounds (train-world plan S1, `Docs/research/2026-12/train-world-plan.md`)

What `--train-world <list>` makes specialized: every value the driver proposes, trains or gates (rejudge, classes and their liveness screen, holdout,
many-seed gates, joint, edge, gap search, worth, globals, consts, recalib) is fought in the list's world: its actors and spells (`--list`), its own
potion-worth table (prep measures it with the built-in world's seed count; recalib re-measures it under the accepted values as
`potworth-<list>-final.txt`), and in v4 its own places (`--env-set <list>`: the hash-split train places for every search, the hash-held-out places
and held-out books for the held-out checks; the list's 10 disjoint places are read by no stage, they are kept for the compare). The class card and
the potion limits gate on the list; the built-in world's reading is written beside it in summary.json (`builtin_report`) and never refuses. The
rule is in summary.json `rule_specialized` and `config.train_world` names the list.

What is NOT specialized yet: the logistics stage (the stops lab refuses a list) and the loot stage (its episodes still fight as the built-in world).
The driver leaves both out of a specialized round's default stages and refuses them if named (slice S4). The fixed J sizes (0.15 J, the bands, the
party floors) were sized on the built-in world and are placeholders on the list until a round measures its own spread.

How a set is labelled (Tuning files tab): from the run's `summary.json`, never from the manifest. `config.train_world == <list>` reads "specialized for
<list> (list-trained)". A list-only round without it (a round launched before S1, `--worlds <list>` alone) reads "list-scored for <list> (follow, gap,
spells), trained on the built-in world": only the follow, gap and spells stages were scored on the list there; the other values were trained and gated
on the built-in world and the list only vetoed them.

Deploy guard (Tuning files tab): "Generate from run's kept values" reads the run's manifest and cross-checks it against the run's `summary.json`
`config.worlds` and `config.train_world` (the driver's own record). A single non-builtin world counts as a round for that list even if the manifest
says generalized, a manifest that disagrees with the summary is refused with a message on every target, and so is a summary trained on another list
than the set. A set with no manifest and no summary worlds is shown as "unknown", never "generalized". A specialized set (list-trained or list-scored)
deploys only to a target marked as that list: Settings has "LoreRim target is list" and "Deck target is list" (defaults LoreRim and Tuxborn, the
names of the existing targets). Any other target is refused with the reason and nothing is written; a generalized or unknown set deploys as before
(unknown is recorded as unknown). The tab shows the working set's mode and what this app last deployed to each target
(`~/.config/mfo-tune-app/deployed.json`, never inside the game's MFO_Tuning). "Load deployed" carries the deployed.json entry for LoreRim (a set recorded
as specialized for X stays guarded for X, with its list-trained or list-scored label; no entry = unknown, not guarded).

Compare by hand (generalized vs specialized, on that list), after both rounds have finished. Both arms must use the same table and flags:

1. Oracle / scenario runs tab, world = the list (the `--list` path of the list's `.sim.json`), classes = the classes you care about. A `--list` run is
   refused without a potion-worth table, so put in Other sim flags: `--potion-worth <round out>/potworth-<list>.txt` (the SAME file for both arms: take
   one of the two rounds' tables and say which), `--world v4 --env-set <list>/heldout --books heldout` (the list's disjoint places, which neither round read), and the rounds' `--sim-flags` (both rounds must have used the same ones, for example
   `--point-blank --buff-dur real --consumables on`), plus `--oracle-cuts` if the rounds used it. The sim's own default world is v3, not the one
   the tables were tuned in. Per-class gaps come by default (`--class-oracle`); `--oracle on` is optional. Use fresh seeds no stage names, e.g.
   `20001..20012` (the driver uses 4001.. and 9001..).
2. Run it once per arm, with that arm's tuning applied through `--curve` / `--set` from its `<class>.txt` / `shared.txt` lines. `shared.txt` has one spec
   per line; the sets box is comma-separated, so join them with commas. `potions.txt` (`worth.*`) and `looting.txt` (`loot.*`) are separate files: `worth.*`
   only matters with `--consumables on`, so include it then, otherwise state it is excluded. Label the runs `gen` and `spec`. Same fights, rating and decline.
3. Compare the two results (`simruns/<name>/result.json`) per class: the oracle gap and the J headline. The specialized set earns its place on that list
   only if it beats the generalized one by more than the combined se on those fresh seeds; otherwise deploy the generalized set.
4. Deploy the winner from the Tuning files tab (a specialized set only to the target marked as its list).

## Assumptions to check

- The hot-swap file grammar is the one in the brief (lines are the sim's `--curve` / `--set` specs, one per line, `#` comments). The in-game loader is
  not in this repository, so the app can only validate against the sim's grammar (`mfo_tune/tuningfiles.py`).
- Which `summary.json` entries become `shared.txt` lines: `stages.globals|worth|loot|logistics` items with a `set` and a verdict starting with `ACCEPT`.
- A driver older than the one the running tunings used may lack options (`--no-race`): controls are greyed from `tune_driver.py --help`.
