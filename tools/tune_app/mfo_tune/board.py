"""What the simple window shows, read from real state only (the live table, the round folders on disk, the running processes, the class table),
and the few things it does to a round (start, pause, continue, stop, power). No Qt here, so selftest_home.py proves it on fixture folders.

A round is held back (start_command) while results wait, and a result's use (hold_use) while a round runs or can still go on: each moves the
table the other stands on.

A line's state: running (a round that covers it is alive) > not ready (the profile says why) > needs a retune / tuned (when it was last tuned,
RulesClock) > not tuned. A finished round of this window's that nobody decided on is a waiting result (results.py)."""
import contextlib
import fcntl
import json
import os
import shlex
import signal
import subprocess
import time

from . import commands, prio, procs as procmod, results, resume, runreader

SHARE = 75       # percent of the processor a new round may use (marth 12-22); the running round's slider changes it
GRACE_SEC = 20   # a just-launched round has no process to see for a moment
NEEDS = {"worth": "Gear value has to be tuned first, then this can start.",          # a manifest's "needs", in plain words
         "revalidate": "The whole table has to be checked first. That is done from the expert tools."}
HOLD_USE = "A round is running on the values used today. Use this when it is finished, or stop that round first."


def _day(text):
    """'2026-12-15 14:29:32' -> '15 Dec'."""
    try:
        return "%d %s" % (int(text[8:10]), ("Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec".split())[int(text[5:7]) - 1])
    except (ValueError, IndexError, TypeError):
        return ""


def default_cores():
    """A new round's share of the processor: SHARE percent of the threads."""
    return str(max(1, round((os.cpu_count() or 1) * SHARE / 100)))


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
    for stage, i in (("loot", "looting"), ("gear", "potions"), ("worth", "potions"), ("globals", "shared")):
        if stage in stages and _arg(args, "--stages") and i not in ids:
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
        # interrupted: it says running and nothing runs (power cut), or it was stopped and nobody pressed Stop (a shutdown)
        self.interrupted = not self.alive and not self.failed and not stopped_by_user and bool(self.rj) and state in ("", "running", "stopped")
        smoke = "--smoke" in args
        self.finished = not self.alive and state in ("done", "refused") and not smoke and "--revalidate" not in args
        self.state_done = not self.alive and state in ("done", "refused")   # it ran to its end, a quick trial too
        self.ended = self.rs.get("updated") or ""
        root = os.path.realpath(s["runs_root"])
        self.trial = not self.app and not os.path.realpath(self.dir).startswith(root + os.sep)   # somebody's test run in another folder: never a line's state
        self.started = self.rj.get("started") or ""   # the simulator is built then: a rule change after it was not in the fights
        self.refused = state == "refused"

    def decided(self):
        return prio.read_json(self.dir, "decided.json")


class Row:
    def __init__(self, f):
        self.f, self.id, self.name, self.group = f, f.id, f.name, f.group
        self.state, self.when, self.note = "not", "no round yet", f.note
        self.pending = None      # Round with a waiting result
        self.problem = None      # Round that failed or was interrupted
        self.paused = False


CHECK_NAME = "Value check (must pass before Gear value can start)"
LABEL = {"tuned": "Tuned", "retune": "Needs a retune", "running": "Running", "not": "Not tuned", "notready": "Not ready"}


class Board:
    def __init__(self, profile, get_settings, clock=None, scan=procmod.scan):
        self.profile, self.get_settings, self.clock, self.scan = profile, get_settings, clock or RulesClock(), scan
        self.rows, self.rounds = [], []
        self.launched = {}   # round dir -> (Popen, driver.out size, round-status.json mtime) of what this window started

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
        for r in rounds:
            if r.starting and self.refusal(r):
                r.starting, r.alive, r.failed = False, False, True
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
                    if seed and f.id == self.profile.card_id:
                        continue    # the card's line is tuned by its own round only: the table's starting potion values are not one
                    out = (r.get("evidence") or {}).get("out")
                    when = prio.read_json(out, "round-status.json").get("updated") if out else None
                    started = prio.read_json(out, "round.json").get("started") if out else None
                    last.append((when or r.get("date", ""), "seed" if seed else "round", started or when or r.get("date", "")))
            for r in rounds:
                if r.finished and f.id in r.ids:
                    d = r.decided().get(f.id)   # keeping the old one counts only when the new one had passed its checks
                    if d == "use" or (isinstance(d, dict) and d.get("passed")):
                        last.append((r.ended, "round", r.started or r.ended))
            if f.why_not:
                row.state = "notready"
            elif last:
                when, kind, rules_when = max(last)
                changed = self.clock.changed_since(s["repo"], self.profile.rule_paths, rules_when)
                row.state = "retune" if changed else "tuned"
                row.when = ("in use since %s" if kind == "seed" else "%s, basic round") % _day(when)
                if changed:
                    row.note = "The fighting rules may have changed since"
            for r in rounds:            # oldest first: the newest wins
                if f.id not in r.ids or r.trial:
                    continue
                if r.alive:
                    row.state, row.paused = "running", bool(r.rs.get("paused_by"))
                    row.problem = None
                elif r.failed or r.interrupted:
                    row.problem, row.pending = r, None
                elif r.finished and r.app and r.dir not in applied:
                    row.problem = None
                    row.pending = None if (f.id in r.decided() or "app@%s#%s" % (r.name, f.id) in ended or "app@%s#all" % r.name in ended) else r
                elif r.finished and r.refused and r.dir not in applied:
                    row.problem = None
                    row.note = "The last round from the command line was refused, nothing of it is used"
            if row.pending:
                row.note = "New result, not decided yet"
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
            return ([r for r in alive if not r.trial] or alive)[-1]   # a real round before a test run, paused or not
        waiting = [row.problem for row in self.rows if row.problem]
        # a check of the values has no line of its own: a stopped one is offered here, or nobody could continue it
        waiting += [r for r in self.rounds if not r.ids and not r.trial and (r.failed or r.interrupted) and "--revalidate" in r.args]
        return max(waiting, key=lambda r: r.ended or r.name) if waiting else None

    def names(self, ids):
        by = {r.id: r.name for r in self.rows}
        got = [by.get(i, i) for i in ids]
        return ", ".join(got) if got else CHECK_NAME

    def summary_line(self):
        usable = [r for r in self.rows if r.state != "notready"]
        n = lambda st: sum(1 for r in self.rows if r.state == st)
        waiting = sum(1 for r in self.rows if r.pending)
        text = "%d of %d tuned" % (n("tuned"), len(usable))
        if n("running"):
            text += ", %d running" % n("running")
        r = self.running()
        if r and not r.ids:
            text += ". %s: %s" % (CHECK_NAME, "stopped, can be continued" if not r.alive
                                  else "paused" if self.paused_why(r) in ("hand", "all", "game") else "running")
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
        left, why = runreader.eta(entries, len(classes) if classes[0] else 0, paused=runreader.pauses(r.dir))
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
        """Why a start of these lines is held back by the profile's setting for that kind of round, or ''."""
        return self.profile.held(ids)

    def extra_gate(self, args, extra):
        """Why the extra options turn a round with the driver arguments `args` into one that is held back, or ''. Only the options that change
        the stages, classes or cells count, written in full, shortened or with "=" (the driver takes all three)."""
        hit = lambda x, *full: x.startswith("--") and len(x) > 2 and any(f.startswith(x.split("=", 1)[0]) for f in full)
        kinds = []
        for i, x in enumerate(extra):
            if hit(x, "--classes", "--for-class", "--cells", "--unfinished"):
                kinds.append("shared")      # class fights: held with the fighting rounds
            elif hit(x, "--stages"):
                value = x.split("=", 1)[1] if "=" in x else "".join(extra[i + 1:i + 2])
                for stage in set(value.split(",")) - set((_arg(args, "--stages") or "").split(",")) - {"prep", "summary", ""}:
                    kinds.append(self.profile.card_id if stage in ("gear", "worth") else "looting" if stage == "loot" else "shared")
        held = next((h for h in (self.profile.held([k]) for k in kinds) if h), "")
        return "More options would turn this into a round that is held back. %s" % held if held else ""

    def blocker(self, ids, opts=None):
        """Why a start of these lines would be refused right now, or ''. Nothing is made or changed."""
        try:
            self.start_command(ids, opts)
        except (ValueError, OSError) as e:
            return str(e)
        return ""

    # ---- the card -------------------------------------------------------------------------------------------------------------------------------

    def is_card(self, r):
        return r.ids == [self.profile.card_id]

    def card_progress(self, r):
        try:
            pm = self.pm()
            cores = pm.read_cores(r.dir)
            cores = pm.nproc(r.dir) if cores == "all" else int(cores)
        except (OSError, ImportError, ValueError):
            cores = int(default_cores())
        entries = runreader.parse_log(os.path.join(r.dir, "progress.log"))
        return self.profile.card_progress(entries, runreader.summary(r.dir), cores, paused=runreader.pauses(r.dir),
                                          now=None if r.alive or not entries else entries[-1]["t"],   # a cut off round stopped counting then
                                          ran_secs=r.rs.get("run_seconds") or 0)

    def last_card_round(self):
        """The newest finished round of the card's line that left its gear numbers, or None."""
        return next((r for r in reversed(self.rounds) if r.state_done and self.profile.card_id in r.ids
                     and "gear" in (runreader.summary(r.dir).get("stages") or {})), None)

    def start_command(self, ids, opts=None):
        """-> (argv, out, manifest) of a new round, or raises ValueError with a plain reason. Nothing is written."""
        o = opts or {}
        s = self.s
        if any(r.alive for r in self.rounds):
            raise ValueError("A round is running now. Start this one when it is finished, or stop the other first.")
        if held := self.gate(ids):
            raise ValueError(held)
        if any(r.pending for r in self.rows):
            raise ValueError("New results are waiting. Decide on them first, the next round builds on them.")
        table = self.table()
        if not os.path.isfile(self.profile.live_table(s)):
            raise ValueError("The table of tuned values does not exist yet. It has to be made first (expert tools).")
        man = self.profile.manifest(s, ids, o.get("world", ""), o.get("quick", False))
        have = results._mod(self.profile, self.s, "table").ran_rounds(table)
        missing = [n for n in man.get("needs", []) if n not in have]
        if missing:
            raise ValueError(" ".join(NEEDS.get(n, "Something else has to be tuned or checked first (%s)." % n) for n in missing))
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
        if held := self.extra_gate(man["driver_args"], extra):
            raise ValueError(held)
        return argv + ["--"] + extra, out, man

    @contextlib.contextmanager
    def start_lock(self):
        """One window at a time starts or continues a round: the rounds are read again under it."""
        base = self.profile.rounds_dir(self.s)
        os.makedirs(base, exist_ok=True)
        with open(os.path.join(base, ".start.lock"), "a+") as f:
            fcntl.flock(f, fcntl.LOCK_EX)
            self.refresh()
            yield

    def launch(self, argv, out, cwd):
        log = os.path.join(out, "driver.out")
        size = os.path.getsize(log) if os.path.exists(log) else 0
        stamp = self._stamp(out)
        proc = commands.launch_detached_proc(argv, log, cwd=cwd)
        self.launched[os.path.abspath(out)] = (proc, size, stamp)
        return proc

    @staticmethod
    def _stamp(out):
        try:
            return os.stat(os.path.join(out, "round-status.json")).st_mtime_ns
        except OSError:
            return 0

    def refusal(self, r):
        """What run_round.py said when what this window started ended before it took the round up (it wrote no status), or ''."""
        hit = self.launched.get(r.dir)
        if not hit or hit[0].poll() in (None, 0) or self._stamp(r.dir) != hit[2]:
            return ""
        try:
            with open(os.path.join(r.dir, "driver.out"), errors="replace") as f:
                f.seek(hit[1])
                said = [x[len("run_round:"):].strip() for x in f.read().splitlines() if x.startswith("run_round:")]
        except OSError:
            said = []
        return said[-1] if said else "it ended at once (the expert tools show what it printed)"

    def start(self, ids, opts=None):
        if held := self.gate(ids):
            raise ValueError(held)      # before anything is made on disk
        with self.start_lock():
            return self._start(ids, opts)

    def _start(self, ids, opts):
        o = opts or {}
        argv, out, man = self.start_command(ids, o)
        os.makedirs(out, exist_ok=True)
        write_text(os.path.join(out, "manifest.json"), json.dumps(man, indent=1))
        write_text(os.path.join(out, "app.json"), json.dumps({"game": self.profile.key, "followers": list(man["ships"]) or ids, "asked": ids,
                                                             "launched": time.time()}, indent=1))
        write_text(os.path.join(out, "launch-command.txt"), commands.shell(argv) + "\n")
        cores = o.get("cores", default_cores())      # "" = all, chosen under Advanced
        if cores:
            write_text(os.path.join(out, "cores"), "%s\n" % cores)
        self.launch(argv, out, self.s["repo"])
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
        """The user's Stop: finished work is kept. A check has no line with a Start button, so it stays offered for Continue (Set aside ends that)."""
        if r.ids:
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
        if not self.on_table(r.dir, missing=True):
            raise ValueError("Another result went into use since this round began, so it cannot go on. Tune again: finished work is reused.")
        if r.ids and (held := self.gate(r.ids)):    # a check of the table tunes no line and is never held
            raise ValueError(held)
        argv, why = resume.resume_argv(s, r.dir) if r.rj else (resume._recorded_command(r.dir), "")
        if not argv:
            raise ValueError(why or "The command of this round was not recorded, so it cannot be continued from here.")
        cwd = resume.resume_cwd(s, r.dir)
        with self.start_lock():
            if any(x.alive for x in self.rounds):
                raise ValueError("A round is running now. Continue this one when it is finished, or stop the other first.")
            try:
                os.remove(os.path.join(r.dir, "stopped_by_user"))
            except FileNotFoundError:
                pass
            proc = self.launch(argv, r.dir, cwd)
            end = time.time() + 5        # keep the lock until the runner holds the round, so a second window sees it
            while time.time() < end and proc.poll() is None and not prio.lock_held(r.dir):
                time.sleep(0.05)

    def on_table(self, d, missing):
        """Was the round in d measured on the live table's values of today (run_round.py's own rule, table.check_copy)? missing: the answer
        for a round that holds no copy of a table (it was not begun on one, or not yet)."""
        copy, table = os.path.join(d, "live-base.json"), self.profile.live_table(self.s)
        if not os.path.exists(copy) or not os.path.isfile(table):
            return missing
        lt = results._mod(self.profile, self.s, "table")
        try:
            lt.check_copy(table, copy)
        except lt.Refused:
            return False
        return True

    def hold_use(self):
        """Why no result may be used (or a use undone) now, or ''."""
        busy = any(r.alive or (r.interrupted and not r.trial and self.on_table(r.dir, missing=False)) for r in self.rounds)
        return HOLD_USE if busy else ""

    def failure_text(self, r):
        tail = runreader.read_text(os.path.join(r.dir, "driver.out"), 6000)
        for needle, text in (("No space left", "The computer ran out of free disk space."),
                             ("did not build", "The practice-fight program could not be built."),
                             ("BLOCKED", "This round is held back until something else is finished."),
                             ("round needs", "Something else has to be tuned or checked first.")):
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
        """'' | 'hand' | 'game' | 'all' (the computer-wide pause) | 'asked' (that pause is on, this round runs on regardless)."""
        if os.path.exists(os.path.join(r.dir, "hand_pause")):
            return "hand"
        pm = self.pm()
        unit = pm.unit_of(r.dir)
        frozen = pm.unit_active(unit) and pm.freezer_state(unit) in ("frozen", "freezing")
        if os.path.exists(self.profile.pause_all_file):
            return "all" if frozen else "asked"
        if frozen:
            return r.rs.get("paused_by") or "hand"
        return ""
