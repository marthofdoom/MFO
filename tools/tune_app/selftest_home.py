"""Checks of the simple window on FIXTURE folders only: the state of each line, the pause by hand against the game pause (on sleep scopes this test
starts itself), a result put into a COPY of a live table, the runner holding a pause, the keyboard, and a screenshot of every view (--shots dir,
light and dark). Nothing here reads a real round as an input to a write, and no real table is ever written."""
import fcntl
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))


class Clock:
    """A stand-in for board.RulesClock: changed=True for dates before `since`."""

    def __init__(self, since="2026-01-01"):
        self.since = since

    def changed_since(self, repo, paths, when):
        return when < self.since


def dump(path, obj):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        if isinstance(obj, str):
            f.write(obj)
        else:
            json.dump(obj, f, indent=1)


def fixture(root, lt):
    """A runs root with its own live table: one seeded line (melee-off) and one (knight)."""
    table = os.path.join(root, "live", "table.json")
    src = os.path.join(root, "seed-src")
    dump(os.path.join(src, "melee-off.txt"), "melee-off:0.2.py0=0.5\n")
    dump(os.path.join(src, "knight.txt"), "knight:0.2.w=0.5\n")
    lt.seed(table, src, headers="")
    t = lt.load(table)
    for r in t["rows"]:
        r["date"] = "2026-12-15 14:29:32"
    dump(table, t)
    return table


def finished_round(root, lt, table, name, followers, specs, joint="PASS", game="skyrim", ended="2026-12-20 10:00:00"):
    d = os.path.join(root, "rounds", name)
    sha = lt.sha(lt.load(table))
    ok = joint == "PASS"
    classes = {c: {"complete": True, "kept": [s for s in specs if s.startswith(c + ":")],
                   "rows": [{"knob": s.split(":", 1)[1].split("=")[0], "shared": 1.0, "best": float(s.split("=")[1]), "accepted": True}
                            for s in specs if s.startswith(c + ":")]} for c in followers}
    args = ["--followup", "--cells", "15", "--oracle-gate", "--classes", ",".join(followers), "--stages", "prep,classes,joint,summary"]
    dump(os.path.join(d, "app.json"), {"game": game, "followers": followers, "launched": 0})
    dump(os.path.join(d, "manifest.json"), {"name": "app-test", "driver_args": args, "needs": [], "ships": followers, "gate": "test"})
    dump(os.path.join(d, "round.json"), {"driver_args": args})
    dump(os.path.join(d, "round-status.json"), {"state": "done", "updated": ended, "run_seconds": 7200})
    dump(os.path.join(d, "summary.json"), {
        "live": {"sha": sha, "oracle_gate": True}, "config": {"classes": ",".join(followers), "cell_list": followers},
        "ship": {"table": specs if ok else [], "sets": [], "joint": joint},
        "stages": {"classes": classes, "joint": {"verdict": joint, "table": specs, "oracle": {"ok": ok},
                                                 "cells": {c + "/g3": [3.0, 0.5] for c in followers}, "failing_cells": []}}})
    return d


def lock(d):
    """Hold <d>/round.lock the way a running run_round.py does."""
    f = open(os.path.join(d, "round.lock"), "a+")
    fcntl.flock(f, fcntl.LOCK_EX)
    return f


def run(check, shots=None):
    from mfo_tune import board, games, names, prio, results, settings
    top = tempfile.mkdtemp(prefix="mfo-selftest-home-")
    os.environ["MFO_PAUSE_ALL"] = os.path.join(top, "no-such-pause")
    real_pause_all = games.PROFILES[0].pause_all_file
    games.PROFILES[0].pause_all_file = os.environ["MFO_PAUSE_ALL"]
    units = []
    try:
        _run(check, shots, top, units, board, games, names, prio, results, settings)
    finally:
        games.PROFILES[0].pause_all_file = real_pause_all
        for u in units:
            subprocess.run(["systemctl", "--user", "thaw", u], capture_output=True)
            subprocess.run(["systemctl", "--user", "stop", u], capture_output=True)
        shutil.rmtree(top, ignore_errors=True)


def _run(check, shots, top, units, board, games, names, prio, results, settings):
    P = games.PROFILES[0]
    root = os.path.join(top, "runs")
    s = dict(settings.DEFAULTS, repo=REPO, runs_root=root, extra_run_roots=[])
    get = lambda: s
    lt = results._mod(P, s, "table")
    table = fixture(root, lt)
    cls = {f.id: f for f in P.classes(s)}
    check("class table: unfinished classes are not ready, tiers above 3 are not listed", cls["ranger"].why_not and cls["wizard"].why_not and
          not cls["knight"].why_not and cls["melee"].name == "Melee class" and "arch-mage" not in cls, len(cls))

    b = board.Board(P, get, clock=Clock(), scan=lambda: [])
    st = lambda: {r.id: r for r in b.refresh()}
    r = st()
    check("state: table values -> tuned; none -> not tuned; unfinished -> not ready; Default cannot be tuned alone",
          r["melee-off"].state == "tuned" and r["knight"].state == "tuned" and r["mage-off"].state == "not" and r["ranger"].state == "notready"
          and r["shared"].state == "notready" and r["melee-off"].when == "in use since 15 Dec", (r["melee-off"].state, r["melee-off"].when))
    b.clock = Clock("2026-12-16")
    r = st()
    check("state: rules changed since -> needs a retune (and only for tuned lines)", r["melee-off"].state == "retune" and r["mage-off"].state == "not")

    win = finished_round(root, lt, table, "app-first", ["ranged-off", "mage-off"], ["ranged-off:family.0=1.33", "mage-off:0.2.py0=0.5"])
    finished_round(root, lt, table, "app-other-game", ["warrior"], ["warrior:family.0=1.33"], game="starfield")
    rv = os.path.join(root, "rounds", "revalidate")
    dump(os.path.join(rv, "round.json"), {"driver_args": ["--revalidate", "--classes", "healer", "--stages", "prep,joint,summary"]})
    dump(os.path.join(rv, "round-status.json"), {"state": "done", "updated": "2026-12-20 11:00:00"})
    r = st()
    check("state: a finished round waits as a new result, the line's state unchanged", r["ranged-off"].pending and r["mage-off"].pending
          and r["ranged-off"].state == "not" and "New result" in r["ranged-off"].note)
    check("state: a check of the table and another game's round tune nothing", r["healer"].state == "not" and not r["warrior"].pending)
    check("measured time comes from a finished round of the same lines", b.measured_seconds(["ranged-off", "mage-off"]) == 7200
          and b.measured_seconds(["mage-off"]) is None)

    cut = os.path.join(root, "rounds", "cli-cut")
    dump(os.path.join(cut, "round.json"), {"driver_args": ["--classes", "conjurer", "--stages", "classes"]})
    dump(os.path.join(cut, "round-status.json"), {"state": "running", "updated": "2026-12-21 08:00:00"})
    bad = os.path.join(root, "rounds", "app-bad")
    dump(os.path.join(bad, "app.json"), {"game": "skyrim", "followers": ["evoker"], "launched": 0})
    dump(os.path.join(bad, "round.json"), {"driver_args": ["--classes", "evoker", "--stages", "classes"]})
    dump(os.path.join(bad, "round-status.json"), {"state": "failed", "updated": "2026-12-21 09:00:00"})
    dump(os.path.join(bad, "driver.out"), "OSError: [Errno 28] No space left on device\n")
    r = st()
    check("state: interrupted (command line) and failed rounds are shown", r["conjurer"].problem and "Stopped before" in r["conjurer"].note
          and r["evoker"].problem and r["evoker"].problem.failed, (r["conjurer"].note, r["evoker"].note))
    check("a full disk is said in plain words", b.failure_text(r["evoker"].problem) == "The computer ran out of free disk space.")
    live = os.path.join(root, "rounds", "cli-live")
    dump(os.path.join(live, "round.json"), {"driver_args": ["--classes", "thief", "--stages", "prep,classes,summary"]})
    dump(os.path.join(live, "round-status.json"), {"state": "running", "updated": "2026-12-21 10:00:00"})
    held = lock(live)
    r = st()
    check("state: a round started elsewhere and still alive is Running", r["thief"].state == "running" and b.running().dir == live)
    try:
        b.start_command(["knight"])
        check("one round at a time", False)
    except ValueError as e:
        check("one round at a time", "running now" in str(e))
    held.close()
    os.remove(os.path.join(live, "round.json"))
    os.remove(os.path.join(cut, "round.json"))

    # the one setting of the rounds, and the command of a class round
    for name in ("app-first", "app-other-game"):
        shutil.move(os.path.join(root, "rounds", name), os.path.join(top, "aside-" + name))
    r = st()
    before = sorted(os.listdir(os.path.join(root, "rounds")))
    try:
        b.start(list(P.first_round))
        check("the first round starts nothing while the simulator is being matched", False)
    except ValueError as e:
        check("the first round starts nothing while the simulator is being matched", str(e) == P.sim_not_ready
              and sorted(os.listdir(os.path.join(root, "rounds"))) == before, e)
    try:
        b.start(["knight"])
        check("F10: no round at all starts while sim_ready is False, class rounds included", False)
    except ValueError as e:
        check("F10: no round at all starts while sim_ready is False, class rounds included", str(e) == P.sim_not_ready and b.gate(["looting"]))
    P.sim_ready = True
    argv, out, man = b.start_command(["knight"], {"priority": "low", "quick": True})
    j = argv.index("--")
    check("class round: run by --round with --no-generate (nothing reaches the table by itself), on the live table", "--no-generate" in argv[:j]
          and argv[argv.index("--round") + 1] == os.path.join(out, "manifest.json") and argv[argv.index("--table") + 1] == table
          and argv[j + 1:] == ["--smoke"] and man["ships"] == ["melee", "ranged", "mage", "knight"] and "--oracle-gate" in man["driver_args"], argv)
    check("a tier 3 class asks for every cell", "all" in b.start_command(["champion"])[2]["driver_args"])
    rr = results._mod(P, s, "run_round")
    mp = os.path.join(top, "m.json")
    dump(mp, man)
    check("run_round.py reads the manifest the app writes", rr.load_manifest(mp)["ships"] == man["ships"])

    basic = P.manifest(s, P.first_ids())
    check("F9: the first round names only what it does, and Default says why not", P.first_ids() == ["ranged-off", "melee-off", "mage-off"]
          and P.first_names() == "Ranged, Melee, Mage" and r["shared"].note and r["shared"].state == "notready" and r["shared"].f.why_not
          and basic["ships"] == P.first_ids() and "melee,ranged,mage" not in " ".join(basic["driver_args"]), basic["ships"])
    P.shared_ready = True
    m = P.manifest(s, P.first_ids())
    check("F9: one setting brings Default into the first round", P.first_names() == "Default, Ranged, Melee, Mage" and "shared" in m["ships"]
          and "globals" in m["driver_args"][m["driver_args"].index("--stages") + 1])
    P.shared_ready = False
    P.sim_ready = False
    for name in ("app-first", "app-other-game"):
        shutil.move(os.path.join(top, "aside-" + name), os.path.join(root, "rounds", name))

    # sentences
    one = results.sentence(P, names, "ranged-off:family.0=1.33", None)
    two = results.sentence(P, names, "knight:0.2.w=0.5", 1.0)
    check("sentences are plain words built from the values", one.startswith("He attacks more readily") and "counts for less (1 to 0.5)" in two,
          (one, two))

    # a result into a COPY of a table
    r = st()
    res = results.read(P, s, win, "ranged-off", names)
    check("result: better, usable", res.verdict == "better" and res.can_use and res.delta == ["ranged-off:family.0=1.33"] and not res.together,
          (res.verdict, res.why))
    P.sim_ready = True
    try:
        b.start_command(["knight"])
        check("F2: no new round while results wait", False)
    except ValueError as e:
        check("F2: no new round while results wait", "Decide on them first" in str(e), e)
    P.sim_ready = False
    other = os.path.join(root, "rounds", "cli-other")
    dump(os.path.join(other, "round.json"), {"driver_args": ["--classes", "thief", "--stages", "classes"]})
    dump(os.path.join(other, "round-status.json"), {"state": "stopped", "updated": "2026-12-21 11:00:00"})
    dump(os.path.join(other, "live-base.json"), lt.load(table))
    r = st()
    check("F16: a command line round stopped from outside is shown as unfinished", r["thief"].problem and not r["thief"].problem.failed,
          r["thief"].note)
    check("F2: no use while a round can still go on from today's values", b.hold_use() == board.HOLD_USE)
    held = lock(other)
    st()
    check("F2: no use while a round runs", b.hold_use() == board.HOLD_USE)
    held.close()
    st()
    n = results.use(P, s, win, "ranged-off", names)
    t = lt.load(table)
    rows = {x["knob"]: x["value"] for x in t["rows"]}
    check("use: only this line's value goes into the table and its game file", n == 1 and rows.get("ranged-off:family.0") == "1.33"
          and "mage-off:0.2.py0" not in rows and "ranged-off:family.0=1.33" in open(os.path.join(root, "live", "MFO_Tuning", "ranged-off.txt")).read())
    r = st()
    check("use: the line is tuned and no longer waiting; the round's other line still waits and is still usable",
          not r["ranged-off"].pending and r["mage-off"].pending and results.read(P, s, win, "mage-off", names).can_use, r["ranged-off"].state)
    check("F2: a round the table has moved past no longer holds anything back", not b.hold_use())
    try:
        b.retry(r["thief"].problem)
        check("F4: Continue of a round the table moved past says why", False)
    except ValueError as e:
        check("F4: Continue of a round the table moved past says why", "cannot go on" in str(e), e)
    shutil.rmtree(other)
    results.use(P, s, win, "mage-off", names)
    check("use: the second line of one round goes in too", {x["knob"] for x in lt.load(table)["rows"]} >= {"mage-off:0.2.py0", "ranged-off:family.0"})

    # F17: undo the newest use
    last = results.last_use(P, s)
    check("F17: Undo says what it takes back", last and "Mage (1 value)" in last["text"], last)
    results.undo(P, s, last)
    r = st()
    check("F17: the value goes and the result waits again; the earlier use stays", r["mage-off"].pending
          and {x["knob"] for x in lt.load(table)["rows"]} >= {"ranged-off:family.0"}
          and "mage-off:0.2.py0" not in {x["knob"] for x in lt.load(table)["rows"]} and not r["ranged-off"].pending)
    results.use(P, s, win, "mage-off", names)

    # F3: the table saved, its files not
    half = finished_round(root, lt, table, "app-half", ["scout"], ["scout:family.0=1.2"])
    write = lt.write_files

    def no_space(t, dest, headers=None):
        if os.path.basename(dest) == "MFO_Tuning":
            raise OSError(28, "No space left on device")
        return write(t, dest, headers)
    lt.write_files = no_space
    mod, results._mod = results._mod, lambda p, x, n: lt if n == "table" else mod(p, x, n)
    try:
        results.use(P, s, half, "scout", names)
        check("F3: a saved table is never reported as nothing changed", False)
    except results.PartlyDone as e:
        check("F3: a saved table is never reported as nothing changed", "result is saved" in str(e)
              and "scout:family.0" in {x["knob"] for x in lt.load(table)["rows"]} and prio.read_json(half, "decided.json") == {"scout": "use"}, e)
    finally:
        lt.write_files, results._mod = write, mod
    lt.rewrite(table, lt.default_dest(table))

    # F1: a delta that moves the companions goes in whole
    both = finished_round(root, lt, table, "app-t1", ["melee", "ranged", "knight"], ["melee:family.0=1.25", "knight:family.0=1.1"])
    res = results.read(P, s, both, "knight", names)
    also = results.read(P, s, both, "ranged", names)
    check("F1: a Melee class value and Knight go in together, on every line of the round", res.together == ["melee", "knight"] == also.together
          and res.delta == ["melee:family.0=1.25", "knight:family.0=1.1"] and "tested together" in res.why
          and res.lines == ["melee", "ranged", "knight"], (res.why, res.lines))
    results.use(P, s, both, "knight", names)
    t = lt.load(table)
    r = st()
    check("F1: one apply, and every line of the round is decided", t["history"][-1]["id"] == "app@app-t1#all"
          and {"melee:family.0", "knight:family.0"} <= {x["knob"] for x in t["rows"]}
          and not any(r[i].pending for i in ("melee", "ranged", "knight")))
    os.remove(os.path.join(both, "decided.json"))
    r = st()
    check("F1: the #all entry alone reads as decided", not any(r[i].pending for i in ("melee", "ranged", "knight")))
    check("F1: a basic line's own values stay its own", results.bundle(P, lt, ["ranged-off:family.0=1", "mage-off:family.0=1"], "mage-off")
          == ["mage-off:family.0=1"])

    stale = finished_round(root, lt, table, "app-stale", ["healer"], ["healer:family.0=1.2"])
    lt.remove(table, ["knight"], lt.sha(lt.load(table)), "test")
    keep = open(table).read()
    res = results.read(P, s, stale, "healer", names)
    try:
        results.use(P, s, stale, "healer", names)
        check("use: refused when another result went in since", False)
    except ValueError:
        check("use: refused when another result went in since", not res.can_use and open(table).read() == keep, res.why)
    worse = finished_round(root, lt, table, "app-worse", ["warlock"], ["warlock:family.0=0.5"], joint="FAIL: warlock/g3 worse (-2.00, se 0.10)")
    res = results.read(P, s, worse, "warlock", names)
    check("F13: a line the joint names is Worse, with no Use button", res.verdict == "worse" and not res.can_use and res.changes, res.headline)
    results.keep(P, s, worse, "warlock", names)
    b.clock = Clock()
    r = st()
    check("F12: keeping the old one after failed checks does not count as tuned", not r["warlock"].pending and r["warlock"].state == "not",
          r["warlock"].state)
    flat = finished_round(root, lt, table, "app-flat", ["evoker"], ["evoker:family.0=1.1"])
    S = prio.read_json(flat, "summary.json")
    S["stages"]["joint"]["cells"]["evoker/g3"] = [0.1, 0.5]
    dump(os.path.join(flat, "summary.json"), S)
    res = results.read(P, s, flat, "evoker", names)
    check("F14: no clear gain is Passed, not Better", res.headline == "Passed" and "As good or a little better" in res.why, res.headline)
    results.keep(P, s, flat, "evoker", names)
    shutil.rmtree(os.path.join(root, "rounds", "app-bad"))
    same = finished_round(root, lt, table, "app-same", ["scout"], [])
    res = results.read(P, s, same, "scout", names)
    check("result: nothing found -> no clear change", res.verdict == "same" and not res.can_use)
    lt.remove(table, ["scout"], lt.sha(lt.load(table)), "test")
    shutil.rmtree(half)
    results.keep(P, s, same, "scout", names)
    r = st()
    check("keep: no longer waiting, and the line counts as tuned on that date", not r["scout"].pending and r["scout"].state == "tuned"
          and r["scout"].when == "20 Dec, basic round", (r["scout"].state, r["scout"].when))

    # F5: the rules are compared from the round's start
    dump(os.path.join(same, "round.json"), {"driver_args": [], "started": "2026-12-18 00:00:00"})
    b.clock = Clock("2026-12-19")
    r = st()
    check("F5: a rule change during a round marks it for a retune", r["scout"].state == "retune" and r["scout"].when == "20 Dec, basic round"
          and r["scout"].note == "The fighting rules may have changed since", (r["scout"].state, r["scout"].note))
    b.clock = Clock()

    # F15: an empty, passed Gear value round is recorded, so Looting can follow
    P.sim_ready = True
    for n in ("app-t1", "app-stale"):
        shutil.rmtree(os.path.join(root, "rounds", n))
    st()
    try:
        b.start_command(["looting"])
        check("F15: what is missing is named", False)
    except ValueError as e:
        check("F15: what is missing is named", "Gear value has to be tuned first" in str(e), e)
    gear = finished_round(root, lt, table, "app-gear", ["potions"], [])
    dump(os.path.join(gear, "manifest.json"), {"name": "worth", "driver_args": [], "needs": [], "ships": ["potions"], "gate": "t"})
    keep = lt.sha(lt.load(table))
    results.keep(P, s, gear, "potions", names)
    st()
    check("F15: keeping a passed round with no change records it", lt.load(table)["history"][-1]["round"] == "worth" and lt.sha(lt.load(table)) == keep
          and b.start_command(["looting"])[2]["name"] == "loot" and results.last_use(P, s) is None)

    # F11: a second window reads the rounds again under the lock
    b2 = board.Board(P, get, clock=Clock(), scan=lambda: [])
    b2.refresh()
    fake = []
    b.launch = b2.launch = lambda argv, out, cwd: fake.append(out)
    b.start(["knight"])
    try:
        b2.start(["healer"])
        check("F11: two windows cannot both start a round", False)
    except ValueError as e:
        check("F11: two windows cannot both start a round", "running now" in str(e) and len(fake) == 1, e)
    del b.launch
    shutil.rmtree(fake[0])

    # F4: a refusal that writes no status is shown
    no = os.path.join(root, "rounds", "app-no")
    dump(os.path.join(no, "app.json"), {"game": "skyrim", "followers": ["knight"], "launched": time.time()})
    b.launch([sys.executable, "-c", "print('run_round: the round is BLOCKED'); raise SystemExit(1)"], no, top).wait()
    r = st()
    rd = r["knight"].problem
    check("F4: what run_round said is kept for the page", rd and rd.failed and b.refusal(rd) == "the round is BLOCKED", rd and b.refusal(rd))
    shutil.rmtree(no)
    P.sim_ready = False

    rules_clock(check, board, top)
    time_left(check)
    have = prio.load(s).have_systemd()
    if have:
        pauses(check, board, games, P, s, top, units)
        runner(check, board, P, s, get, top, units)
    else:
        print("SKIP pause checks: no systemd user manager here")
    screens(check, shots, board, P, s, get, lt, top, units, have)


def time_left(check):
    """F18: paused hours are no working hours."""
    from mfo_tune import runreader
    e = lambda t, kind, **kw: dict({"t": t, "kind": kind, "stage": "classes", "cls": "", "msg": "START stages=classes"}, **kw)
    log = [e(0, "start"), e(100, "row", cls="a"), e(100 + 7200 + 600, "row", cls="a"), e(8000, "row", cls="b")]
    slow = runreader.eta(log, 3, now=8000)[0]
    fair = runreader.eta(log, 3, now=8000, paused=[(200, 7400)])[0]
    check("F18: time left leaves the paused hours out", slow > 10000 and abs(fair - 1200) < 1, (slow, fair))


def rules_clock(check, board, top):
    repo = os.path.join(top, "repo")
    env = dict(os.environ, GIT_AUTHOR_NAME="t", GIT_AUTHOR_EMAIL="t@t", GIT_COMMITTER_NAME="t", GIT_COMMITTER_EMAIL="t@t",
               GIT_AUTHOR_DATE="2026-01-10T00:00:00", GIT_COMMITTER_DATE="2026-01-10T00:00:00")
    dump(os.path.join(repo, "rules", "a.h"), "int a = 1;\n")
    for args in (["init", "-q"], ["add", "-A"], ["commit", "-qm", "x"]):
        subprocess.run(["git", "-C", repo] + args, check=True, env=env)
    c = board.RulesClock(ttl=0)
    q = lambda when="2026-02-01 00:00:00": c.changed_since(repo, ["rules"], when)
    check("rules clock: unchanged", q() is False, q())
    dump(os.path.join(repo, "rules", "a.h"), "// a comment\nint a = 1;   // and one here\n")
    check("rules clock: a comment is no change", q() is False)
    dump(os.path.join(repo, "rules", "a.h"), "int a = 2;\n")
    check("rules clock: a changed rule is a change", q() is True)
    check("rules clock: cannot tell before the first commit -> claims nothing", q("2025-01-01 00:00:00") is None)


def scope(units, tag):
    u = "mfo-tune-selftest-%s-%d.scope" % (tag, os.getpid())
    subprocess.Popen(["systemd-run", "--user", "--scope", "--quiet", "--collect", "--unit=" + u, "sleep", "600"])
    units.append(u)
    for _ in range(100):
        if subprocess.run(["systemctl", "--user", "is-active", u], capture_output=True).returncode == 0:
            break
        time.sleep(0.05)
    return u


def pauses(check, board, games, P, s, top, units):
    """The pause by hand against the pause for a game, on a sleep scope of our own, with a pretend game."""
    b = board.Board(P, lambda: s, scan=lambda: [])
    pm, pp = b.pm(), b.pp()
    d = os.path.join(top, "pause-round")
    u = scope(units, "pause")
    dump(os.path.join(d, "unit"), u + "\n")
    pm.record_launch_cpus(d)     # as run_round.py does
    game, now = [None], [1000.0]
    k = pp.Keeper(d, u, find_game=lambda: game[0], clock=lambda: now[0], gone=60)
    frozen = lambda: pm.freezer_state(u) == "frozen"
    k.step()
    check("no game, no pause: runs", not frozen())
    game[0] = "Skyrim"
    check("a game pauses it", k.step() == "game" and frozen())
    game[0] = None
    now[0] += 30
    check("still held shortly after the game closed", k.step() == "game" and frozen())
    now[0] += 60
    check("goes on by itself once the game is gone", k.step() == "" and not frozen())
    dump(os.path.join(d, "hand_pause"), "x")
    check("hand pause holds it", k.step() == "hand" and frozen())
    game[0] = "Skyrim"
    k.step()
    game[0] = None
    now[0] += 3600
    check("a game that ends never undoes a pause by hand", k.step() == "hand" and frozen())
    os.remove(os.path.join(d, "hand_pause"))
    check("lifting the hand pause lets it go on", k.step() == "" and not frozen())
    dump(os.path.join(d, "pause_while_play"), "off\n")
    game[0] = "Skyrim"
    check('"Pause while I play" off: a game does not stop it', k.step() == "" and not frozen())
    game[0] = None
    pm.pause(d)
    k2 = pp.Keeper(d, u, find_game=lambda: None, clock=lambda: now[0])
    k2.step()
    check("a pause made elsewhere (priority.py --pause) is left alone", frozen())
    pm.resume(d)
    flag = os.path.join(d, "hand_pause")
    os.remove(os.path.join(d, "pause_while_play"))
    game[0] = "Skyrim"
    k.step()
    pm.pause(d)
    game[0] = None
    now[0] += 3600
    check("F6: priority.py --pause during a game is not lifted by the game's end", os.path.exists(flag) and k.step() == "hand" and frozen())
    pm.resume(d)
    check("F6: priority.py --resume lifts a pause, and the runner does not freeze it again", not os.path.exists(flag) and k.step() == "" and not frozen())
    game[0] = "Skyrim"
    k3 = pp.Keeper(d, u, find_game=lambda: game[0], clock=lambda: now[0])
    subprocess.run(["systemctl", "--user", "freeze", u], check=True)
    k3.step()          # frozen already and a game running: the runner takes it over
    game[0] = None
    now[0] += 3600
    check("F6: a unit found frozen during a game goes on after it", k3.step() == "" and not frozen())
    dump(os.environ["MFO_PAUSE_ALL"], "")
    pb = board.Round(P, s, d, [])
    check("F7: a computer-wide pause this round has not taken is not called a pause", b.paused_why(pb) == "asked", b.paused_why(pb))
    os.remove(os.environ["MFO_PAUSE_ALL"])
    dump(os.environ["MFO_PAUSE_ALL"], "")
    pp.PAUSE_ALL = os.environ["MFO_PAUSE_ALL"]
    check("the computer-wide hand pause holds it too", k.step() == "hand" and frozen())
    os.remove(os.environ["MFO_PAUSE_ALL"])
    k.step()
    check("and lifts with it", not frozen())


def runner(check, board, P, s, get, top, units):
    """A real run_round.py with a stand-in driver that only sleeps: the pause by hand and Stop, end to end."""
    d = os.path.join(top, "runner-round")
    binary, drv = os.path.join(top, "fake-sim"), os.path.join(top, "fake-driver.py")
    dump(binary, "#!/bin/sh\nexit 0\n")
    os.chmod(binary, 0o755)
    dump(drv, "import time\ntime.sleep(120)\n")
    dump(os.path.join(d, "hand_pause"), "x")
    dump(os.path.join(d, "pause_while_play"), "off\n")   # a game really running on this PC must not decide this test
    env = dict(os.environ, MFO_LIVE_TEST_DRIVER=drv, MFO_PLAY_DETECT="0")
    cmd = [sys.executable, os.path.join(P.live_dir(s), "run_round.py"), "--out", d, "--bin", binary, "--no-generate", "--", "--classes", "knight"]
    proc = subprocess.Popen(cmd, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT, start_new_session=True)
    b = board.Board(P, get)
    pm = b.pm()

    def until(cond, secs=20):
        end = time.time() + secs
        while time.time() < end:
            if cond():
                return True
            time.sleep(0.2)
        return False
    status = lambda: prio_read(d, "round-status.json")
    try:
        ok = until(lambda: status().get("paused_by") == "hand" and pm.freezer_state(pm.unit_of(d)) == "frozen")
        units.append(pm.unit_of(d))
        check("runner: a pause made before the start (a restart) holds", ok and pm.freezer_state(pm.unit_of(d)) == "frozen" and status().get("pause_aware"))
        b.rounds = [board.Round(P, s, d, [{"out": d, "kind": "wrapper", "pid": proc.pid, "pgid": proc.pid, "cmd": " ".join(cmd)}])]
        r = b.rounds[0]
        r.rs = status()
        r.rs = dict(r.rs, pause_aware=False)
        b.cont(r)
        check("runner: Continue lifts it", until(lambda: status().get("paused_by") == "") and pm.freezer_state(pm.unit_of(d)) != "frozen", status().get("paused_by"))
        from mfo_tune import runreader
        got = runreader.pauses(d)
        check("F18: the runner notes the pause's start and end", len(got) == 1 and got[0][0] <= got[0][1] < float("inf"), got)
        b.pause(r)
        check("runner: Pause holds it", pm.freezer_state(pm.unit_of(d)) == "frozen" and b.paused_why(r) == "hand")
        b.stop(r)
        check("runner: Stop ends a paused round, keeps the record", until(lambda: proc.poll() is not None) and status().get("state") == "stopped"
              and not os.path.exists(os.path.join(d, "hand_pause")), status().get("state"))
        r = board.Round(P, s, d, [])
        check("a round stopped with Stop is not offered again", not r.interrupted and not r.failed)
        # the app's own command shape: --round <manifest> --no-generate leaves the live table alone
        out = os.path.join(top, "runner-manifest")
        table = os.path.join(s["runs_root"], "live", "table.json")
        keep = open(table).read()
        dump(os.path.join(out, "manifest.json"), {"name": "app-t", "driver_args": ["--classes", "knight"], "needs": [], "ships": ["knight"], "gate": "t"})
        dump(drv, "pass\n")
        rc = subprocess.run([sys.executable, os.path.join(P.live_dir(s), "run_round.py"), "--out", out, "--bin", binary, "--round",
                             os.path.join(out, "manifest.json"), "--table", table, "--no-generate"], env=env, capture_output=True, text=True, timeout=60)
        units.append(pm.unit_of(out))
        check("runner: a round of the app's manifest ends without touching the live table", rc.returncode == 0 and open(table).read() == keep
              and prio_read(out, "round-status.json").get("state") == "done", rc.stdout[-600:])
    finally:
        if proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=30)


def prio_read(d, name):
    from mfo_tune import prio
    return prio.read_json(d, name)


def expert_warning(check, window, P):
    """F10: the expert Launch tab may start a round while sim_ready is False, after a warning whose default answer is No."""
    from PySide6.QtWidgets import QMessageBox
    from mfo_tune.ui.launch_tab import LaunchTab
    tab = window.findChild(LaunchTab)
    asked, real = [], (QMessageBox.question, QMessageBox.critical)
    QMessageBox.question = staticmethod(lambda *a: asked.append(a) or QMessageBox.No)
    QMessageBox.critical = staticmethod(lambda *a: asked.append(a))
    try:
        tab.launch()
    finally:
        QMessageBox.question, QMessageBox.critical = real
    check("F10: the expert Launch tab warns first", asked and asked[0][2].startswith("WARNING. " + P.sim_not_ready) and asked[0][-1] == QMessageBox.No,
          asked and asked[0][2][:120])


def screens(check, shots, board, P, s, get, lt, top, units, have):
    from PySide6.QtCore import QEvent, Qt
    from PySide6.QtGui import QKeyEvent
    from PySide6.QtWidgets import QApplication, QCheckBox, QLabel, QPushButton, QSlider
    from mfo_tune.ui.home import HomeWindow
    from mfo_tune import results
    app = QApplication.instance() or QApplication([])

    def settle():
        for _ in range(5):
            app.processEvents()

    for theme in ("light", "dark"):
        os.environ["MFO_TUNE_THEME"] = theme
        root = os.path.join(top, "shots-" + theme)
        s2 = dict(s, runs_root=root)
        table = fixture(root, lt)
        w = HomeWindow(lambda: s2, clock=Clock("2026-12-16"), scan=lambda: [])
        pp = w.board.pp()
        real_game, pp.game = pp.game, lambda: None       # whatever really runs on this PC, the screens start with no game
        w.resize(900, 900)
        w.show()
        settle()

        def shot(name, widget=None):
            settle()
            if shots:
                os.makedirs(shots, exist_ok=True)
                (widget or w).grab().save(os.path.join(shots, "%s-%s.png" % (name, theme)))

        text = lambda: " | ".join(x.text() for x in w.scroll.widget().findChildren(QLabel))
        btn = lambda name: w.scroll.widget().findChild(QPushButton, name)
        w.show_view("list")
        shot("01-list")
        check("%s list: first round button (only what it does); classes folded" % theme, btn("first") and btn("first").text() ==
              "Start the first round: Ranged, Melee, Mage" and btn("fold") and not btn("tune:healer"))
        btn("fold").click()
        settle()
        shot("02-list-classes")
        check("%s list: unfolded classes" % theme, btn("tune:healer") and btn("why:wizard"))

        for name, fid in (("03-sheet-first", "first"), ("05-sheet-why", "wizard"), ("06-sheet-class", "knight")):
            w.open_sheet(fid)
            settle()
            sh = w.sheet
            if fid == "first":
                check("%s sheet: Advanced closed by default" % theme, sh.adv.isHidden() and sh.message.isHidden())
                shot(name, sh)
                sh.start.click()
                settle()
                check("%s sheet: Start says it is not ready yet, and starts nothing" % theme, sh.message.text() == P.sim_not_ready
                      and not os.path.isdir(os.path.join(root, "rounds")))
                shot("04-sheet-first-not-ready", sh)
                sh.toggle.click()
                shot("04-sheet-advanced", sh)
            else:
                shot(name, sh)
            if fid != "wizard":
                said = " ".join(x.text() for x in sh.findChildren(QLabel))
                check("%s F8 sheet: names what else the round searches, and only when it does (%s)" % (theme, fid),
                      ("Melee class, Ranged class and Mage class are searched first" in said) == (fid == "knight"), said[:300])
            sh.reject()
            settle()

        # keyboard: Down walks, Enter presses, Escape goes back
        w.show_view("list")
        w.activateWindow()
        settle()

        def key(k):
            t = app.focusWidget() or w
            app.sendEvent(t, QKeyEvent(QEvent.KeyPress, k, Qt.NoModifier))
            settle()
        btn("first").setFocus()
        start = app.focusWidget()
        key(Qt.Key_Down)
        moved = app.focusWidget() is not start and app.focusWidget() is not None
        key(Qt.Key_Up)
        key(Qt.Key_Return)
        check("%s keyboard: Down moves, Up returns, Enter opens the sheet" % theme, moved and w.sheet is not None)
        if w.sheet:
            w.sheet.reject()
        settle()

        d = finished_round(root, lt, table, "app-first", ["ranged-off", "mage-off"], ["ranged-off:family.0=1.33", "ranged-off:0.2.w=0.5",
                                                                                     "mage-off:0.2.py0=0.5"])
        w.show_view("list")
        shot("07-list-results")
        btn("result:ranged-off").click()
        shot("08-result-better")
        check("%s result: verdict, sentences, both buttons" % theme, "Better" in text() and "He attacks more readily" in text()
              and btn("use").text() == "Use this version" and btn("keep") and results.USED in text())
        key(Qt.Key_Escape)
        check("%s keyboard: Escape goes back to the list" % theme, w.view == "list")
        finished_round(root, lt, table, "app-worse", ["mage-off"], ["mage-off:family.0=0.5"], joint="FAIL: mage-off/g3 worse (-2.00, se 0.10)",
                       ended="2026-12-21 10:00:00")
        w.show_view("result", "mage-off")
        shot("09-result-worse")
        check("%s result: a failed round cannot be used" % theme, not btn("use").isEnabled())
        btn("keep").click()
        settle()
        check("%s result: Keep removes it" % theme, not w.board.row("mage-off").pending)
        shutil.rmtree(d)
        d = finished_round(root, lt, table, "app-pair", ["melee", "ranged", "knight"], ["melee:family.0=1.25", "knight:family.0=1.1"],
                           ended="2026-12-22 10:00:00")
        w.show_view("result", "knight")
        shot("09b-result-together")
        check("%s F1 page: says what goes in together" % theme, "tested together" in text() and btn("use").text() == "Use all of them"
              and btn("keep").text() == "Keep the old ones")
        btn("use").click()
        settle()
        w.show_view("list")
        settle()
        shot("09c-list-undo")
        check("%s F17 list: the newest use can be taken back" % theme, btn("undo") and "takes back the last use" in text())
        btn("undo").click()
        settle()
        check("%s F17 list: Undo asks once more" % theme, btn("undo").text() == "Press again to undo")
        btn("undo").click()
        settle()
        check("%s F17 list: taken back" % theme, not btn("undo") and w.board.row("knight").pending)
        shutil.rmtree(d)

        live = os.path.join(root, "rounds", "app-live")
        args = ["--classes", "melee,ranged,mage", "--stages", "prep,classes,edge,follow,joint,recalib,summary"]
        dump(os.path.join(live, "app.json"), {"game": "skyrim", "followers": ["melee", "ranged", "mage"], "launched": 0})
        dump(os.path.join(live, "round.json"), {"driver_args": args})
        dump(os.path.join(live, "round-status.json"), {"state": "running", "pause_aware": True, "paused_by": ""})
        now = lambda ago: time.strftime("%m-%d %H:%M:%S", time.localtime(time.time() - ago))
        dump(os.path.join(live, "progress.log"), "\n".join([
            "%s  START stages=prep,classes,edge,follow,joint,recalib,summary" % now(9000),
            "%s  STAGE prep done (600 s)" % now(8400),
            "%s  classes melee pass 1  8.35.b  0.2 -> 0.27     train +0.41 (se 0.10)  ACCEPTED" % now(8000),
            "%s  classes melee pass 1  8.36.b  0.2 -> 0.27     train +0.41 (se 0.10)  ACCEPTED" % now(4000),
            "%s  classes ranged pass 1  8.35.b  0.2 -> 0.27     train +0.41 (se 0.10)  ACCEPTED" % now(3000)]) + "\n")
        u = ""
        if have:
            u = scope(units, "shot-" + theme)
            dump(os.path.join(live, "unit"), u + "\n")
            w.board.pm().record_launch_cpus(live)
        held = lock(live)
        w.show_view("run")
        shot("10-running")
        check("%s running: steps, plain step, no invented time" % theme, "Step 2 of 7" in text() and "Ranged class" in text()
              and "not measured yet" in text(), text()[:400])
        if have:
            sl = w.scroll.widget().findChild(QSlider, "power")
            check("%s running: the power slider and Pause while I play (on)" % theme, sl is not None and sl.value() == 100
                  and w.scroll.widget().findChild(QCheckBox, "whileplay").isChecked())
            sl.setValue(50)
            settle()
            time.sleep(0.3)
            settle()
            check("%s running: the slider sets the cores" % theme, open(os.path.join(live, "cores")).read().strip() == str(max(1, round(w.board.pm().nproc(live) / 2))))
            btn("pause").click()
            time.sleep(0.3)
            w.show_view("run")
            shot("11-paused-by-you")
            check("%s running: Pause -> paused by you" % theme, "Paused by you" in text() and btn("pause").text() == "Continue")
            btn("pause").click()
            time.sleep(0.3)
            pp.game = lambda: "a game"
            subprocess.run(["systemctl", "--user", "freeze", u], check=True)
            dump(os.path.join(live, "round-status.json"), {"state": "running", "pause_aware": True, "paused_by": "game"})
            w.show_view("run")
            shot("12-paused-by-game")
            check("%s running: paused while you play" % theme, "Paused while you play" in text())
            pp.game = lambda: None
            subprocess.run(["systemctl", "--user", "thaw", u], check=True)
        held.close()
        dump(os.path.join(live, "round-status.json"), {"state": "failed", "pause_aware": True})
        dump(os.path.join(live, "driver.out"), "No space left on device\n")
        w.show_view("run")
        shot("13-failed")
        check("%s failed: says why and offers Try again" % theme, "free disk space" in text() and btn("retry").text() == "Try again" and btn("aside"))
        dump(os.path.join(live, "round-status.json"), {"state": "running"})
        w.show_view("run")
        shot("14-interrupted")
        check("%s interrupted: continues where it was" % theme, "continues where it was" in text() and btn("retry").text() == "Continue")
        btn("aside").click()
        settle()
        check("%s a problem can be set aside" % theme, w.view == "list" and not w.board.row("melee").problem)
        if theme == "light":
            w.expert()
            settle()
            check("the expert tools still open, with their seven tabs", w._expert.tabs.count() == 7)
            expert_warning(check, w._expert, P)
            w._expert.timer.stop()
            w._expert.close()
        w.pick_game("starfield")
        shot("15-starfield")
        check("%s Starfield: not set up, nothing of the other game" % theme, "not set up yet" in text() and "Ranged" not in text())
        pp.game = real_game
        w.close()
        w.timer.stop()
        w.meter_timer.stop()
        app.removeEventFilter(w)
    os.environ.pop("MFO_TUNE_THEME", None)
