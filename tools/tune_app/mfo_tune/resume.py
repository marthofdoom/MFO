"""Unfinished rounds: the ONE predicate, the round discovery, and the argv that resumes one. Pure functions (no Qt), so selftest.py proves them.

marth 2026-12-15: "An unfinished run should show in the gui and be resumable". After a power cut or reboot a round run by live/run_round.py is simply
gone; its finished results are in the result store and running THE SAME COMMAND again resumes it. Nothing restarts it, so the app shows it and offers
that command.

What the argv is built from: the DRIVER arguments are <out>/round.json `driver_args_now` (else `driver_args`), exactly the ones run_round.py compares a
resume with. run_round.py's OWN arguments (--bin, --round, --table, --dest, --label, --no-generate, ...) come from round.json `runner_args` (written
by run_round.py itself, so a round started from a shell is resumable too), else from <out>/launch-command.txt (the Launch tab writes it for every
round it starts; rounds older than `runner_args`). A round with neither has no recorded runner arguments, so it is NOT resumable from here and the
reason says so: guessing them would silently change what the round ships. With `--round` the driver arguments are `runner_driver_args` (the ones
as given; driver_args also holds the manifest's). `runner_driver_args_now` (else `runner_driver_args`) follows an accepted --new-args. Never --new-args / --new-bin.
A recorded command without --bin resumes without it (run_round.py then uses <out>/bin/sim). `runner_cwd` is the directory the runner was started
from: relative paths in the recorded arguments mean that one (resume_cwd), and the app launches from it.
"""
import os
import shlex

from . import prio

UNFINISHED_STATES = ("running", "stopped")   # round-status.json states of a round that did not end. done / failed / refused are ended.
_DROP_FLAGS = ("--new-args", "--new-bin")    # a resume from here never says "this change is meant"
_DROP_VALUED = ("--priority",)               # the level and cores come from <out>/priority and <out>/cores (remembered), as on every resume


def round_dirs(roots):
    """Directories holding round.json directly under each root, and under <root>/rounds (the tuning machine's rounds folder). No repeats."""
    found = []
    for r in roots:
        if not r:
            continue
        for base in (r, os.path.join(r, "rounds")):
            if not os.path.isdir(base):
                continue
            try:
                names = sorted(os.listdir(base))
            except OSError:
                continue
            for c in [base] + [os.path.join(base, n) for n in names]:
                if os.path.isfile(os.path.join(c, "round.json")) and c not in found:
                    found.append(c)
    return found


def is_unfinished(has_round_json, state, alive):
    """THE predicate. round.json exists AND (no round-status.json, or its state is running / stopped) AND no live round process (alive: a driver or
    run_round.py process, or a held round.lock). state = round-status.json state, or '' / None when that file is missing."""
    return bool(has_round_json) and (not state or state in UNFINISHED_STATES) and not alive


def info(out, alive):
    """-> None when the round is not unfinished, else {"state", "updated", "kind", "stopped_by"} from round-status.json ('(no status)' when there is
    none). kind: 'stopped' (the runner wrote a stop: a deliberate Stop, or an outside kill it noticed) or 'interrupted' (running / no status and no
    process: a power cut, or a kill of run_round.py itself). Both are resumable."""
    if not os.path.isfile(os.path.join(out, "round.json")):
        return None
    rs = prio.read_json(out, "round-status.json")
    state = rs.get("state") or ""
    if not is_unfinished(True, state, alive):
        return None
    return {"state": state or "(no status)", "updated": rs.get("updated") or "?", "kind": "stopped" if state == "stopped" else "interrupted",
            "stopped": rs.get("stopped") or rs.get("updated") or "?", "stopped_by": rs.get("stopped_by") or ""}


def label(inf):
    if inf.get("kind") == "stopped":
        return "stopped (by %s) at %s" % (inf.get("stopped_by") or "a Stop of the round", inf.get("stopped") or inf["updated"])
    return "INTERRUPTED (no process, last seen %s)" % inf["updated"]


def _recorded_command(out):
    try:
        with open(os.path.join(out, "launch-command.txt")) as f:
            return shlex.split(f.read())
    except (OSError, ValueError):
        return None


def resume_cwd(settings, out):
    """The directory a resume launches from: round.json runner_cwd (where run_round.py was started) when it still exists, else the checkout."""
    cwd = prio.read_json(out, "round.json").get("runner_cwd")
    return cwd if isinstance(cwd, str) and os.path.isdir(cwd) else settings["repo"]


def resume_argv(settings, out):
    """-> (argv, '') for the command that resumes the round in `out`, or (None, plain reason). Driver arguments from round.json, runner arguments from
    launch-command.txt (see the module note). The rest of the check (a conflict with round.json, the binary) is the caller's, with prio.resume_conflicts."""
    out = os.path.abspath(out)
    rec = prio.read_json(out, "round.json")
    drv = rec.get("driver_args_now", rec.get("driver_args"))
    if not isinstance(drv, list) or not drv:
        return None, "round.json records no driver arguments"
    ra = rec.get("runner_args")
    if isinstance(ra, list) and ra:
        cmd = ["run_round.py"] + [str(x) for x in ra] + ["--"]
        if "--round" in ra:
            rd = rec.get("runner_driver_args_now", rec.get("runner_driver_args"))
            drv = rd if isinstance(rd, list) else []
    else:
        cmd = _recorded_command(out)
    if not cmd or "--" not in cmd:
        why = "this round has no runner_args in round.json (it was started before they were recorded) and no launch-command.txt (it was not started from this app)"
        if os.path.exists(os.path.join(out, "live-base.json")):
            why += ", and it is a --round round whose --round / --table are not recorded"
        return None, why + ": run_round.py's own arguments (--bin, --round, --dest, ...) are not recorded, so the app will not guess them. Resume it with the same command you started it with."
    own = cmd[:cmd.index("--")]
    i = next((k for k, a in enumerate(own) if a.endswith("run_round.py")), None)
    if i is None:
        return None, "the recorded launch command does not name run_round.py"
    rest, kept, k = own[i + 1:], [], 0
    while k < len(rest):
        a = rest[k]
        if a in _DROP_VALUED:
            k += 2
        elif a in _DROP_FLAGS or any(a.startswith(v + "=") for v in _DROP_VALUED):
            k += 1
        else:
            kept.append(a)
            k += 1
    outs = [kept[j + 1] for j, a in enumerate(kept[:-1]) if a == "--out"]
    if not outs or os.path.abspath(os.path.join(resume_cwd(settings, out), outs[0])) != out:
        return None, "the recorded runner arguments name another --out than this round"
    # the code the round began with, while that folder is there: another checkout may build another simulator, and that resume is refused
    own_code = os.path.join(resume_cwd(settings, out), "tools", "iaus_sim", "live", "run_round.py")
    return ["python3", own_code if os.path.isfile(own_code) else prio.run_round_path(settings)] + kept + ["--"] + list(drv), ""


def bin_of(argv):
    """The --bin of a resume argv (before the `--`)."""
    own = argv[:argv.index("--")] if "--" in argv else argv
    return next((own[j + 1] for j, a in enumerate(own[:-1]) if a == "--bin"), "")


def binary_of(settings, out, argv):
    """-> (binary path the resume will hash, given). The --bin of the argv (against the resume cwd), else <out>/bin/sim (run_round.py's own default;
    given False: a missing one is not an error, run_round.py rebuilds it and its bin_sha check decides)."""
    b = bin_of(argv)
    if b:
        return os.path.join(resume_cwd(settings, out), b), True
    return os.path.join(os.path.abspath(out), "bin", "sim"), False


def conflicts(settings, out, argv, binary):
    """prio.resume_conflicts for a resume argv. A --round round compares the user part (the argv after `--`) with `runner_driver_args_now` else
    `runner_driver_args`, because round.json driver_args also holds the manifest's arguments + --live that run_round.py rebuilds itself; whether
    the manifest / table still give the same ones is run_round.py's own refusal (it refuses before starting anything: the caller shows its text)."""
    drv = argv[argv.index("--") + 1:] if "--" in argv else []
    own = argv[:argv.index("--")] if "--" in argv else argv
    if "--round" in own:
        return prio.resume_conflicts(out, drv, binary, keys=("runner_driver_args_now", "runner_driver_args"))
    return prio.resume_conflicts(out, drv, binary)
