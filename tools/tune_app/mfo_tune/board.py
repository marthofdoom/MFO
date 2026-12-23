"""What the simple window shows, read from real state only (the live table, the round folders on disk, the running processes, the class table),
and the few things it does to a round (start, pause, continue, stop, power). No Qt here, so selftest_home.py proves it on fixture folders.

A line's state: running (a round that covers it is alive) > not ready (the profile says why) > needs a retune / tuned (when it was last tuned,
RulesClock) > not tuned. A finished round of this window's that nobody decided on is a waiting result (results.py)."""
import json
import os
import shlex
import signal
import subprocess
import time

from . import commands, prio, procs as procmod, resume, runreader

GRACE_SEC = 20   # a just-launched round has no process to see for a moment


def _day(text):
    """'2026-12-15 14:29:32' -> '15 Dec'."""
    try:
        return "%d %s" % (int(text[8:10]), ("Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec".split())[int(text[5:7]) - 1])
    except (ValueError, IndexError, TypeError):
        return ""


def write_text(path, text):
    tmp = path + ".tmp"
    with open(tmp, "w") as f:
        f.write(text)
    os.replace(tmp, path)


class RulesClock:
    """Did the files that decide how followers fight (profile.rule_paths) change since a time? Read from git: the last commit before that time
    against the working tree, comments and blank space left out. None = cannot tell (no git, no commit that old): then nothing is claimed."""

    def __init__(self, ttl=120):
        self.ttl, self.cache = ttl, {}

    @staticmethod
    def _git(repo, *args):
        p = subprocess.run(["git", "-C", repo] + list(args), capture_output=True, text=True, timeout=30, errors="replace")
        if p.returncode != 0:
            raise OSError(p.stderr.strip())
        return p.stdout

    @staticmethod
    def _bare(text):
        out = []
        for line in text.splitlines():
            line = line.split("//", 1)[0].strip()
            if line:
                out.append(line)
        return out

    def changed_since(self, repo, paths, when):
        key = (repo, tuple(paths), when)
        hit = self.cache.get(key)
        if hit and time.time() - hit[0] < self.ttl:
            return hit[1]
        try:
            base = self._git(repo, "rev-list", "-1", "--before=" + when, "HEAD").strip()
            res = None
            if base:
                res = False
                for f in self._git(repo, "diff", "--name-only", base, "--", *paths).split():
                    try:
                        old = self._git(repo, "show", "%s:%s" % (base, f))
                    except OSError:
                        old = ""
                    try:
                        with open(os.path.join(repo, f), errors="replace") as fh:
                            new = fh.read()
                    except OSError:
                        new = ""
                    if self._bare(old) != self._bare(new):
                        res = True
                        break
        except (OSError, subprocess.SubprocessError):
            res = None
        self.cache[key] = (time.time(), res)
        return res


def _arg(args, name):
    for i, a in enumerate(args):
        if a == name and i + 1 < len(args):
            return args[i + 1]
        if a.startswith(name + "="):
            return a.split("=", 1)[1]
    return None


def covered(profile, s, args):
    """The lines a round's driver arguments tune. A check of the table (--revalidate) tunes none."""
    if "--revalidate" in args:
        return []
    stages = (_arg(args, "--stages") or "prep,classes,worth,globals,loot").split(",")
    ids = []
    if {"classes", "follow", "edge", "gap"} & set(stages):
        named = _arg(args, "--classes")
        ids += named.split(",") if named else [f.id for f in profile.followers(s) if f.id not in ("shared", "looting", "town", "potions")]
    for stage, i in (("loot", "looting"), ("worth", "potions"), ("globals", "shared")):
        if stage in stages and _arg(args, "--stages"):
            ids.append(i)
    return ids


class Round:
    def __init__(self, profile, s, d, procs):
        self.dir = os.path.abspath(d)
        self.name = os.path.basename(self.dir)
        self.app = prio.read_json(d, "app.json")
        self.rj = prio.read_json(d, "round.json")
        self.rs = prio.read_json(d, "round-status.json")
        self.procs = [p for p in procs if p.get("out") and os.path.abspath(p["out"]) == self.dir and p["kind"] in ("driver", "wrapper")]
        launched = self.app.get("launched", 0)
        self.starting = bool(self.app) and not self.rs and not self.rj and time.time() - launched < GRACE_SEC
        self.alive = bool(self.procs) or prio.lock_held(d) or self.starting
        args = self.rj.get("driver_args_now") or self.rj.get("driver_args")
        if not args:
            drv = next((p for p in self.procs if p["kind"] == "driver"), None)
            args = drv["cmd"].split() if drv else []
        self.args = args
        self.ids = self.app.get("followers") or covered(profile, s, args)
        state = self.rs.get("state") or ""
        stopped_by_user = os.path.exists(os.path.join(d, "stopped_by_user"))
        self.failed = not self.alive and not stopped_by_user and (state == "failed" or bool(self.app and not self.rs and not self.rj))
        # interrupted: it says running and nothing runs (power cut), or a round of this window's was stopped and nobody pressed Stop (a shutdown)
        self.interrupted = not self.alive and not self.failed and not stopped_by_user and bool(self.rj) and (
            state in ("", "running") or (state == "stopped" and bool(self.app)))
        smoke = "--smoke" in args
        self.finished = not self.alive and state in ("done", "refused") and not smoke and "--revalidate" not in args
        self.ended = self.rs.get("updated") or ""

    def decided(self):
        return prio.read_json(self.dir, "decided.json")


class Row:
    def __init__(self, f):
        self.f, self.id, self.name, self.group = f, f.id, f.name, f.group
        self.state, self.when, self.note = "not", "no round yet", f.note
        self.pending = None      # Round with a waiting result
        self.problem = None      # Round that failed or was interrupted
        self.paused = False


LABEL = {"tuned": "Tuned", "retune": "Needs a retune", "running": "Running", "not": "Not tuned", "notready": "Not ready"}


class Board:
    def __init__(self, profile, get_settings, clock=None, scan=procmod.scan):
        self.profile, self.get_settings, self.clock, self.scan = profile, get_settings, clock or RulesClock(), scan
        self.rows, self.rounds = [], []

    @property
    def s(self):
        return self.get_settings()

    def table(self):
        t = runreader.read_json(self.profile.live_table(self.s))
        return t if isinstance(t, dict) else {"rows": [], "history": []}

    def round_dirs(self, procs):
        dirs = []
        base = self.profile.rounds_dir(self.s)
        if os.path.isdir(base):
            for n in sorted(os.listdir(base)):
                d = os.path.join(base, n)
                if os.path.isfile(os.path.join(d, "round.json")) or os.path.isfile(os.path.join(d, "app.json")):
                    dirs.append(d)
        dirs += resume.round_dirs([self.s["runs_root"]] + list(self.s.get("extra_run_roots", [])))
        dirs += [p["out"] for p in procs if p.get("out") and p["kind"] in ("driver", "wrapper") and os.path.isdir(p["out"])]
        seen, out = set(), []
        for d in dirs:
            a = os.path.abspath(d)
            if a not in seen:
                seen.add(a)
                out.append(a)
        return out

    def refresh(self):
        s = self.s
        procs = self.scan()
        rounds = [Round(self.profile, s, d, procs) for d in self.round_dirs(procs)]
        rounds = [r for r in rounds if r.app.get("game", self.profile.key) == self.profile.key]   # never another game's results
        rounds.sort(key=lambda r: r.ended or r.name)
        self.rounds = rounds
        table = self.table()
        # rounds whose values went in by their own command (run_round --round without this window)
        applied = {(h.get("evidence") or {}).get("out") for h in table.get("history", []) if not str(h.get("id", "")).startswith("app@")}
        ended = {h.get("id"): h for h in table.get("history", [])}
        rows = []
        for f in self.profile.followers(s):
            row = Row(f)
            # when was it last tuned: its newest value in the table, or a finished round somebody decided on
            last = []
            for r in table.get("rows", []):
                if r.get("file") == f.id:
                    seed = r.get("round") == "seed"
                    out = (r.get("evidence") or {}).get("out")
                    when = prio.read_json(out, "round-status.json").get("updated") if out else None
                    last.append((when or r.get("date", ""), "seed" if seed else "round"))
            for r in rounds:
                if r.finished and f.id in r.ids and f.id in r.decided():
                    last.append((r.ended, "round"))
            if f.why_not:
                row.state = "notready"
            elif last:
                when, kind = max(last)
                changed = self.clock.changed_since(s["repo"], self.profile.rule_paths, when)
                row.state = "retune" if changed else "tuned"
                row.when = ("in use since %s" if kind == "seed" else "%s, basic round") % _day(when)
                if changed:
                    row.note = "fighting rules changed since"
            for r in rounds:            # oldest first: the newest wins
                if f.id not in r.ids:
                    continue
                if r.alive:
                    row.state, row.paused = "running", bool(r.rs.get("paused_by"))
                    row.problem = None
                elif r.failed or r.interrupted:
                    row.problem, row.pending = r, None
                elif r.finished and r.app and r.dir not in applied:
                    row.problem = None
                    row.pending = None if (f.id in r.decided() or "app@%s#%s" % (r.name, f.id) in ended) else r
            if row.pending:
                row.note = "New result, not in the game yet"
            elif row.problem:
                row.note = "Last try stopped with a problem" if row.problem.failed else "Stopped before it finished"
            rows.append(row)
        self.rows = rows
        return rows

    def row(self, fid):
        return next((r for r in self.rows if r.id == fid), None)

    def running(self):
        """The round to show on the running view: the alive one, else the newest one that failed or was interrupted and still waits."""
        alive = [r for r in self.rounds if r.alive]
        if alive:
            return alive[-1]
        waiting = [row.problem for row in self.rows if row.problem]
        return max(waiting, key=lambda r: r.ended or r.name) if waiting else None

    def names(self, ids):
        by = {r.id: r.name for r in self.rows}
        got = [by.get(i, i) for i in ids]
        return ", ".join(got) if got else "a check of the tuned values"

    def summary_line(self):
        usable = [r for r in self.rows if r.state != "notready"]
        n = lambda st: sum(1 for r in self.rows if r.state == st)
        waiting = sum(1 for r in self.rows if r.pending)
        text = "%d of %d tuned" % (n("tuned"), len(usable))
        if n("running"):
            text += ", %d running" % n("running")
        if waiting:
            text += ", %d new result%s waiting" % (waiting, "s" if waiting > 1 else "")
        return text

    # ---- progress: only what was measured --------------------------------------------------------------------------------------------------

    def progress(self, r):
        """-> {done, total, fraction, step, left (seconds or None)} from the round's progress.log."""
        entries = runreader.parse_log(os.path.join(r.dir, "progress.log"))
        planned = runreader.start_stages(runreader.last_start(entries)) or (_arg(r.args, "--stages") or "").split(",")
        planned = [x for x in planned if x]
        start = runreader.last_start(entries)
        since = start["t"] if start else 0
        done = [x for x in planned if any(e["t"] >= since and e["kind"] == "stage" and e.get("stage") == x and "secs" in e for e in entries)]
        now = next((x for x in planned if x not in done), "")
        step = self.profile.steps.get(now, "Getting the practice fights ready" if not done else "Working")
        classes = (_arg(r.args, "--classes") or "").split(",")
        frac = float(len(done))
        if now == "classes" and classes[0]:
            spans = list(runreader.class_spans(entries, since))
            if spans:
                frac += max(0, len(spans) - 1) / float(len(classes))
                who = self.names([spans[-1]])
                step = "%s: %s" % (who, step[0].lower() + step[1:])
        left, why = runreader.eta(entries, len(classes) if classes[0] else 0)
        if "no timing" in why or "no finished class" in why:
            left = None
        return {"done": len(done), "total": len(planned), "fraction": frac / len(planned) if planned else 0.0, "step": step, "left": left}

    def measured_seconds(self, ids):
        """How long a finished round for exactly these lines really ran, or None."""
        for r in reversed(self.rounds):
            if r.finished and r.app and sorted(r.app.get("followers", [])) == sorted(ids) and r.rs.get("run_seconds"):
                return r.rs["run_seconds"]
        return None

    # ---- actions ------------------------------------------------------------------------------------------------------------------------------

    def pp(self):
        return prio._load_path(os.path.join(self.profile.live_dir(self.s), "playpause.py"), "mfo_live_playpause")

    def pm(self):
        pm = prio.load(self.s)
        import sys
        if self.profile.live_dir(self.s) not in sys.path:
            sys.path.insert(0, self.profile.live_dir(self.s))   # playpause.py does `import priority`
        return pm

    def gate(self, ids):
        """Why a start of these lines is held back by the profile's one setting, or ''."""
        basic = {f.id for f in self.profile.basics}
        return "" if self.profile.sim_ready or not (basic & set(ids)) else self.profile.sim_not_ready

    def start_command(self, ids, opts=None):
        """-> (argv, out, manifest) of a new round, or raises ValueError with a plain reason. Nothing is written."""
        o = opts or {}
        s = self.s
        if any(r.alive for r in self.rounds):
            raise ValueError("A round is running now. Start this one when it is finished, or stop the other first.")
        if held := self.gate(ids):
            raise ValueError(held)
        table = self.table()
        if not os.path.isfile(self.profile.live_table(s)):
            raise ValueError("The table of tuned values does not exist yet. It has to be made first (expert tools).")
        man = self.profile.manifest(s, ids, o.get("world", ""), o.get("quick", False))
        have = {h.get("round") for h in table.get("history", [])}
        if [n for n in man.get("needs", []) if n not in have]:
            raise ValueError("The whole table has to be checked first. That is done from the expert tools.")
        out = os.path.join(self.profile.rounds_dir(s), "app-%s-%s" % (ids[0] if len(ids) == 1 else "first", time.strftime("%m%d-%H%M%S")))
        argv = ["python3", prio.run_round_path(s), "--out", out, "--round", os.path.join(out, "manifest.json"), "--table", self.profile.live_table(s),
                "--no-generate"]
        if o.get("priority"):
            argv += ["--priority", o["priority"]]
        extra = []
        if o.get("quick"):
            extra.append("--smoke")
        if o.get("scratch"):
            extra += ["--store", os.path.join(out, "store", "results.sqlite"), "--no-reuse"]
        if o.get("extra"):
            extra += shlex.split(o["extra"])
        return argv + ["--"] + extra, out, man

    def start(self, ids, opts=None):
        o = opts or {}
        argv, out, man = self.start_command(ids, o)
        os.makedirs(out, exist_ok=True)
        write_text(os.path.join(out, "manifest.json"), json.dumps(man, indent=1))
        write_text(os.path.join(out, "app.json"), json.dumps({"game": self.profile.key, "followers": list(man["ships"]) or ids, "asked": ids,
                                                             "launched": time.time()}, indent=1))
        write_text(os.path.join(out, "launch-command.txt"), commands.shell(argv) + "\n")
        if o.get("cores"):
            write_text(os.path.join(out, "cores"), "%s\n" % o["cores"])
        commands.launch_detached_proc(argv, os.path.join(out, "driver.out"), cwd=self.s["repo"])
        return out

    def pause(self, r):
        write_text(os.path.join(r.dir, "hand_pause"), "paused by hand\n")
        pm = self.pm()
        if pm.unit_active(pm.unit_of(r.dir)):
            pm.pause(r.dir)

    def cont(self, r):
        """Lifts the pause by hand only. A running game still holds the round (the runner thaws it when the game is gone)."""
        try:
            os.remove(os.path.join(r.dir, "hand_pause"))
        except FileNotFoundError:
            pass
        pm, pp = self.pm(), self.pp()
        held = os.path.exists(self.profile.pause_all_file) or (pp.while_play(r.dir) and r.rs.get("pause_aware") and pp.game())
        if not held and pm.unit_active(pm.unit_of(r.dir)):
            pm.resume(r.dir)

    def stop(self, r):
        """The user's Stop: finished work is kept."""
        write_text(os.path.join(r.dir, "stopped_by_user"), "stopped from the tune app\n")
        try:
            os.remove(os.path.join(r.dir, "hand_pause"))
        except FileNotFoundError:
            pass
        runner = [p for p in r.procs if p["kind"] == "wrapper"]
        if runner:
            os.kill(runner[0]["pid"], signal.SIGTERM)    # run_round.py thaws and stops its own unit
            return
        for p in r.procs:
            procmod.stop_group(p["pgid"])

    def set_aside(self, r):
        """A failed or unfinished round the user does not want to see again (its files stay; the expert tools still list it)."""
        write_text(os.path.join(r.dir, "stopped_by_user"), "set aside in the tune app\n")

    def retry(self, r):
        """Run the same command again: a failed or interrupted round goes on where it was."""
        s = self.s
        argv, why = resume.resume_argv(s, r.dir) if r.rj else (resume._recorded_command(r.dir), "")
        if not argv:
            raise ValueError(why or "The command of this round was not recorded, so it cannot be continued from here.")
        cwd = resume.resume_cwd(s, r.dir)
        try:
            os.remove(os.path.join(r.dir, "stopped_by_user"))
        except FileNotFoundError:
            pass
        commands.launch_detached_proc(argv, os.path.join(r.dir, "driver.out"), cwd=cwd)

    def failure_text(self, r):
        tail = runreader.read_text(os.path.join(r.dir, "driver.out"), 6000)
        for needle, text in (("No space left", "The computer ran out of free disk space."),
                             ("did not build", "The practice-fight program could not be built."),
                             ("BLOCKED", "This round is held back until something else is finished."),
                             ("needs", "Something else has to be tuned or checked first.")):
            if needle in tail:
                return text
        return "The round ended with an error. The expert tools show what it printed."

    def set_power(self, r, percent):
        pm = self.pm()
        n = pm.nproc(r.dir)
        pm.set_cores(r.dir, "all" if percent >= 100 else max(1, int(round(n * percent / 100.0))))

    def power_of(self, r):
        pm = self.pm()
        c, n = pm.read_cores(r.dir), pm.nproc(r.dir)
        return 100 if c == "all" else int(round(100.0 * c / n))

    def set_while_play(self, r, on):
        write_text(os.path.join(r.dir, "pause_while_play"), "on\n" if on else "off\n")

    def paused_why(self, r):
        """'' | 'hand' | 'game' | 'all' (the computer-wide pause)."""
        if os.path.exists(os.path.join(r.dir, "hand_pause")):
            return "hand"
        if os.path.exists(self.profile.pause_all_file):
            return "all"
        pm = self.pm()
        unit = pm.unit_of(r.dir)
        if pm.unit_active(unit) and pm.freezer_state(unit) in ("frozen", "freezing"):
            return r.rs.get("paused_by") or "hand"
        return ""
