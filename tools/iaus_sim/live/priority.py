#!/usr/bin/env python3
"""iaus_sim/live/priority.py -- the priority of a tune round, readable and CHANGEABLE WHILE IT RUNS (marth 2026-11-23: "idle priority
should be the default. But there should be a drop down to change the current priority").

usage: priority.py <out>                 print the round's level, cores, paused state, its unit and what the unit has now
       priority.py <out> <level>         set the level: remembered in <out>/priority, applied to the running unit at once
       priority.py <out> --cores N|all   set how many CPU cores the round may use (1..the round's CPU count, or all): remembered in <out>/cores, applied live
       priority.py <out> --pause         freeze every process of the round (cgroup freezer); --resume thaws it
       priority.py <out> --resume
       priority.py --levels              print the level table

A round (run_round.py) runs the driver and every simulator it starts inside ONE systemd user scope. The level is two cgroup weights of
that scope, so a change reaches every process of the round, live, with no restart. Nothing here sets nice, chrt or ionice on a process.

CORES (marth 2026-11-30: "adjust the number of cores live in the tuner, as well as a pause/resume"): the same scope's cpuset (AllowedCPUs), taken
from the TOP of the round's LAUNCH CPU set (cpu_list() below, the one place that chooses; run_round.py records the set it was launched with in <out>/launch_cpus,
so a taskset-launched round has cores 1..len(set) and gets exactly the number chosen, and a round without the file uses all CPUs), so the low cores stay free for the game and the desktop. The
driver's --jobs is part of the round's frozen arguments and does not change: the jobs just share fewer cores. PAUSE is the scope's cgroup
freezer (`systemctl --user freeze`): nothing of the round runs, memory stays. A frozen unit REFUSES `systemctl stop`, so every stop path
here thaws first (thaw()). A pause is not remembered: a restarted round starts running.

TO ADD OR CHANGE A LEVEL, EDIT `LEVELS` BELOW. It is the only table: run_round.py launches with it, the tune app's drop-down lists it
(import this module: LEVELS, DEFAULT, get(out), set_level(out, level)), and this command line reads it.
"""
import json
import os
import shutil
import subprocess
import sys
import time

# level -> (CPUWeight, IOWeight). CPUWeight "idle" is the kernel's SCHED_IDLE for the whole cgroup (cpu.idle = 1): the round runs only on
# CPU time nothing else wants. 100 is systemd's default weight of every other unit; IOWeight 1 is the lowest.
LEVELS = {
    "idle":   ("idle", 1),
    "low":    (20, 20),
    "normal": (100, 100),
    "high":   (400, 400),
}
DEFAULT = "idle"
ORDER = ["idle", "low", "normal", "high"]   # the drop-down's order


def props(level):
    """The systemd properties of a level, as `-p` values: ["CPUWeight=idle", "IOWeight=1"]."""
    if level not in LEVELS:
        raise ValueError("unknown priority level %r (levels: %s)" % (level, ", ".join(ORDER)))
    cpu, io = LEVELS[level]
    return ["CPUWeight=%s" % cpu, "IOWeight=%s" % io]


def have_systemd():
    """True when a systemd user manager answers (the scope road). False: the nice 19 fallback, with NO live change."""
    if not shutil.which("systemd-run") or not shutil.which("systemctl"):
        return False
    try:
        return subprocess.run(["systemctl", "--user", "show-environment"], capture_output=True, timeout=10).returncode == 0
    except (OSError, subprocess.SubprocessError):
        return False


def read_file(out, name):
    try:
        return open(os.path.join(out, name)).read().strip()
    except OSError:
        return ""


def unit_of(out):
    """The round's unit name (<out>/unit), "" when the round never started, "none" when it ran without systemd (nice fallback)."""
    return read_file(out, "unit")


def unit_active(unit):
    if not unit or unit == "none":
        return False
    try:
        r = subprocess.run(["systemctl", "--user", "is-active", unit], capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.SubprocessError):
        return False
    return r.stdout.strip() in ("active", "activating")


def live_weights(unit):
    """What the running unit has now: {"CPUWeight": "idle" | "<n>", "IOWeight": "<n>", "AllowedCPUs": "<range>" | "", "EffectiveCPUs": "<range>",
    "FreezerState": "running" | "freezing" | "frozen" | "thawing"} ({} when it is not running)."""
    if not unit_active(unit):
        return {}
    r = subprocess.run(["systemctl", "--user", "show", unit, "-p", "CPUWeight", "-p", "IOWeight", "-p", "AllowedCPUs", "-p", "EffectiveCPUs", "-p", "FreezerState"],
                       capture_output=True, text=True, timeout=10)
    out = dict(line.split("=", 1) for line in r.stdout.splitlines() if "=" in line)
    if out.get("CPUWeight") == "0":   # systemd prints the idle weight as 0
        out["CPUWeight"] = "idle"
    return out


def is_paused(live):
    """True when a live_weights() dict says the unit is frozen or freezing."""
    return (live or {}).get("FreezerState") in ("frozen", "freezing")


# ---- cores -------------------------------------------------------------------------------------------------------------------------------------

def nproc(out=None):
    """The number of CPUs the cores setting chooses from: the round's launch set (<out>/launch_cpus) when `out` has one, else every CPU of the machine."""
    return len(launch_cpus(out)) if out else (os.cpu_count() or 1)


def parse_ranges(rng):
    """A systemd CPU range ("0-7", "0,2-3") -> sorted list of ints. ValueError when malformed."""
    cpus = set()
    for part in str(rng).replace(" ", ",").split(","):   # `systemctl show` separates the ranges of EffectiveCPUs with spaces
        a, _, b = part.strip().partition("-")
        lo, hi = int(a), int(b or a)
        if lo > hi or lo < 0:
            raise ValueError("bad CPU range %r" % rng)
        cpus.update(range(lo, hi + 1))
    return sorted(cpus)


def fmt_ranges(cpus):
    """Sorted list of ints -> systemd range text ("8-15", "2,4-5", "15")."""
    cpus, parts, i = sorted(cpus), [], 0
    while i < len(cpus):
        j = i
        while j + 1 < len(cpus) and cpus[j + 1] == cpus[j] + 1:
            j += 1
        parts.append(str(cpus[i]) if i == j else "%d-%d" % (cpus[i], cpus[j]))
        i = j + 1
    return ",".join(parts)


def record_launch_cpus(out):
    """Called by run_round.py at launch: remember the CPU set this process (so the round) was started with (a taskset shows up here)."""
    _atomic_write(out, "launch_cpus", fmt_ranges(sorted(os.sched_getaffinity(0))))


def launch_cpus(out=None):
    """The CPUs the round may be given, sorted: <out>/launch_cpus when it exists and is readable, else every CPU of the machine (a round without the file,
    e.g. started by an older run_round)."""
    allc = list(range(os.cpu_count() or 1))
    v = read_file(out, "launch_cpus") if out else ""
    if not v:
        return allc
    try:
        cpus = parse_ranges(v)
    except ValueError:
        return allc
    return cpus or allc


def cpu_list(n, cpus=None):
    """THE ONE PLACE THAT CHOOSES which CPUs a round of `n` cores gets: the top n of `cpus` (a list of CPU numbers, or an int total = 0..total-1; default every
    CPU), as a systemd AllowedCPUs range ("8-15" for 8 of 16, "15" for 1), so the low cores stay free for the game and the desktop. "all" (or n >= len) = "" = no
    limit. Change the policy here only."""
    if cpus is None:
        cpus = os.cpu_count() or 1
    if isinstance(cpus, int):
        cpus = list(range(cpus))
    cpus = sorted(cpus)
    if n == "all" or n >= len(cpus):
        return ""
    return fmt_ranges(cpus[-n:])


def parse_cores(v, total=None):
    """"all" -> "all"; "1".."total" -> that int (total = nproc(), the whole machine, unless the caller passes the round's count). ValueError otherwise."""
    total = total or nproc()
    if str(v).strip().lower() == "all":
        return "all"
    try:
        n = int(str(v).strip())
    except ValueError:
        raise ValueError("cores must be a number 1..%d or 'all', not %r" % (total, v))
    if not 1 <= n <= total:
        raise ValueError("cores must be 1..%d or 'all', not %d" % (total, n))
    return n


def count_cpus(rng, total=None):
    """How many CPUs a systemd range ("8-15", "0,2-3", "") names. "" = no limit = `total` (default nproc())."""
    if not rng:
        return total or nproc()
    return len(parse_ranges(rng))


def cores_props(cores, out=None):
    """The systemd properties of a cores setting, as `-p` values: ["AllowedCPUs=8-15"] (empty value = no limit). `out` = the round dir whose launch set is chosen from."""
    cpus = launch_cpus(out)
    return ["AllowedCPUs=%s" % cpu_list(parse_cores(cores, len(cpus)), cpus)]


def read_cores(out):
    """The cores setting remembered in <out>/cores: "all" or an int ("all" when none, or unreadable / out of range for the round's CPU set)."""
    v = read_file(out, "cores")
    try:
        return parse_cores(v, nproc(out))
    except ValueError:
        return "all"


def get(out):
    """{"level", "cores", "nproc" (the round's CPU count: its launch set), "paused", "unit", "active", "live", "can_change"}: the remembered level (DEFAULT when none was ever set), the
    remembered cores ("all" or n), whether the unit is frozen, and the unit's state."""
    level = read_file(out, "priority")
    unit = unit_of(out)
    active = unit_active(unit)
    live = live_weights(unit) if active else {}
    return {"level": level if level in LEVELS else DEFAULT, "cores": read_cores(out), "nproc": nproc(out), "paused": is_paused(live), "unit": unit, "active": active,
            "live": live, "can_change": unit != "none"}


def set_level(out, level):
    """Remember the level in <out>/priority (the next start or resume uses it) and apply it to the running unit. -> get(out) plus
    "applied": True when a running unit took it. Raises ValueError on an unknown level, RuntimeError when systemd refuses."""
    p = props(level)
    os.makedirs(out, exist_ok=True)
    tmp = os.path.join(out, "priority.tmp")
    with open(tmp, "w") as f:
        f.write(level + "\n")
    os.replace(tmp, os.path.join(out, "priority"))
    unit, applied, pending = unit_of(out), False, False
    if unit_active(unit):
        if freezer_state(unit) in ("frozen", "freezing"):
            pending = True      # systemd records a set-property on a frozen unit but the cgroup does not take it: resume() applies it after the thaw
        else:
            r = subprocess.run(["systemctl", "--user", "set-property", "--runtime", unit] + p, capture_output=True, text=True, timeout=20)
            if r.returncode != 0:
                raise RuntimeError("systemctl set-property %s %s failed: %s" % (unit, " ".join(p), (r.stderr or r.stdout).strip()))
            applied = True
    st = get(out)
    st["applied"], st["pending_resume"] = applied, pending
    return st


def _atomic_write(out, name, text):
    os.makedirs(out, exist_ok=True)
    tmp = os.path.join(out, name + ".tmp")
    with open(tmp, "w") as f:
        f.write(text + "\n")
    os.replace(tmp, os.path.join(out, name))


def _systemctl(args, what):
    r = subprocess.run(["systemctl", "--user"] + args, capture_output=True, text=True, timeout=30)
    if r.returncode != 0:
        raise RuntimeError("systemctl --user %s failed (%s): %s" % (" ".join(args), what, (r.stderr or r.stdout).strip()))


def set_cores(out, cores):
    """Remember the core count in <out>/cores (the next start or resume uses it) and apply it to the running unit (AllowedCPUs). cores = "all" or 1..nproc.
    -> get(out) plus "applied" (and "pending_resume": True while the round is paused: remembered, applied on resume). ValueError on a bad value, RuntimeError when systemd refuses. The driver's --jobs is unchanged."""
    c = parse_cores(cores, nproc(out))
    p = cores_props(c, out)
    _atomic_write(out, "cores", str(c))
    unit, applied, pending = unit_of(out), False, False
    if unit_active(unit):
        if freezer_state(unit) in ("frozen", "freezing"):
            pending = True      # see set_level: a frozen cgroup does not take it; resume() applies it after the thaw
        else:
            _systemctl(["set-property", "--runtime", unit] + p, "cores")
            applied = True
    st = get(out)
    st["applied"], st["pending_resume"] = applied, pending
    return st


def freezer_state(unit):
    r = subprocess.run(["systemctl", "--user", "show", unit, "-p", "FreezerState", "--value"], capture_output=True, text=True, timeout=10)
    return r.stdout.strip()


def pause(out):
    """Freeze the running round (every process of its scope) and leave <out>/hand_pause: THE ONE ROAD of a pause by hand, so the round's runner
    (playpause.py) never lifts it. RuntimeError when there is no running systemd unit or systemd refuses. -> get(out)."""
    unit = unit_of(out)
    if not unit or unit == "none":
        raise RuntimeError("this round has no systemd unit (it was not started by run_round.py, or ran without systemd): it cannot be paused")
    if not unit_active(unit):
        raise RuntimeError("the round is not running (unit %s)" % unit)
    had = os.path.exists(os.path.join(out, "hand_pause"))
    _atomic_write(out, "hand_pause", "paused by hand")   # before the freeze: the runner must never see a frozen unit without the claim
    try:
        _systemctl(["freeze", unit], "pause")
    except RuntimeError:
        if not had:
            os.remove(os.path.join(out, "hand_pause"))
        raise
    for _ in range(50):                      # the freeze completes at once on a healthy cgroup; give a slow one 5 s, then report what it says
        if freezer_state(unit) == "frozen":
            break
        time.sleep(0.1)
    return get(out)


def thaw(unit):
    """Thaw the unit when it is frozen. -> True when it was frozen (and is now thawed), False when it was running or is not up. Raises RuntimeError
    when systemd refuses. EVERY stop path calls this first: systemd refuses `stop` on a frozen unit ("Cannot perform operation on frozen unit")."""
    if not unit_active(unit) or freezer_state(unit) not in ("frozen", "freezing"):
        return False
    _systemctl(["thaw", unit], "resume")
    return True


def resume(out):
    """Lift the pause by hand (<out>/hand_pause) and thaw a paused round. RuntimeError when there is no running unit. -> get(out). A round that
    is not paused is left as it is."""
    unit = unit_of(out)
    if not unit or unit == "none":
        raise RuntimeError("this round has no systemd unit: it cannot be paused or resumed")
    if not unit_active(unit):
        raise RuntimeError("the round is not running (unit %s)" % unit)
    try:
        os.remove(os.path.join(out, "hand_pause"))
    except FileNotFoundError:
        pass
    _thaw_apply(out)
    return get(out)


def _thaw_apply(out):
    """resume() without touching hand_pause: the runner's own thaw."""
    unit = unit_of(out)
    if thaw(unit):
        _reapply(out, unit)      # a set-property made while frozen is recorded by systemd but never reaches the cgroup: apply the remembered level + cores now


def _reapply(out, unit):
    """After a thaw: set-property the remembered level and cores, then check the cgroup took the cores (EffectiveCPUs). RuntimeError when it did not."""
    level = read_file(out, "priority")
    cores = read_cores(out)
    want = cores_props(cores, out)
    _systemctl(["set-property", "--runtime", unit] + props(level if level in LEVELS else DEFAULT) + want, "re-apply after resume")
    allowed = want[0].split("=", 1)[1]
    need = set(parse_ranges(allowed)) if allowed else set(launch_cpus(out))
    eff = ""
    for _ in range(30):
        eff = live_weights(unit).get("EffectiveCPUs", "")
        try:
            got = set(parse_ranges(eff)) if eff else set()
        except ValueError:
            got = set()
        if (got == need) if allowed else (need <= got):
            return
        time.sleep(0.1)
    raise RuntimeError("resumed, but the cgroup did not take AllowedCPUs=%s (EffectiveCPUs=%s)" % (allowed, eff))


def main(argv):
    if len(argv) == 2 and argv[1] == "--levels":
        for name in ORDER:
            print("%-7s CPUWeight=%s IOWeight=%s%s" % (name, LEVELS[name][0], LEVELS[name][1], "   (default)" if name == DEFAULT else ""))
        return 0
    args = [a for a in argv[1:] if not a.startswith("--")]
    flags = [a for a in argv[1:] if a.startswith("--")]
    cores = None
    if "--cores" in argv:
        i = argv.index("--cores")
        if i + 1 >= len(argv) or argv[i + 1].startswith("--"):
            print(__doc__)
            return 2
        cores = argv[i + 1]
        del args[args.index(cores)]
    do_pause, do_resume = "--pause" in flags, "--resume" in flags
    if (len(args) not in (1, 2) or set(flags) - {"--cores", "--pause", "--resume"} or (do_pause and do_resume)
            or (len(args) == 2 and (cores is not None or do_pause or do_resume))):
        print(__doc__)
        return 2
    out = args[0]
    try:
        if len(args) == 2:
            st = set_level(out, args[1])
        else:
            st = get(out)
            if cores is not None:
                st = set_cores(out, cores)
            if do_pause:
                st = pause(out)
            if do_resume:
                st = resume(out)
    except (ValueError, RuntimeError, subprocess.SubprocessError, OSError) as e:
        print("priority: %s" % e, file=sys.stderr)
        return 2
    if st["unit"] == "none":
        print("priority: LIVE CHANGE IS OFF for this round: it runs without systemd (nice 19). The level and cores are remembered for the next start.", file=sys.stderr)
    print(json.dumps(st))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
