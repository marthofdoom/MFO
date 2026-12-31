"""Checks of the simple window on FIXTURE folders only: the state of each line, the pause by hand against the game pause (on sleep scopes this test
starts itself), a result put into a COPY of a live table, the runner holding a pause, the keyboard, and a screenshot of every view (--shots dir,
light and dark). Nothing here reads a real round as an input to a write, and no real table is ever written."""
import fcntl
import json
import os
import re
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


def open_rounds(P, yes):
    P.gear_ready = P.loot_ready = P.fights_ready = yes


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

    # the settings of the rounds, and the command of a class round
    for name in ("app-first", "app-other-game"):
        shutil.move(os.path.join(root, "rounds", name), os.path.join(top, "aside-" + name))
    r = st()
    before = sorted(os.listdir(os.path.join(root, "rounds")))
    try:
        b.start(list(P.first_round))
        check("the first round starts nothing while the fighting rounds are held", False)
    except ValueError as e:
        check("the first round starts nothing while the fighting rounds are held", str(e) == P.fights_not_ready
              and sorted(os.listdir(os.path.join(root, "rounds"))) == before, e)
    try:
        b.start(["knight"])
        check("F10: a class round does not start while the fighting rounds are held", False)
    except ValueError as e:
        check("F10: a class round does not start while the fighting rounds are held", str(e) == P.fights_not_ready and b.gate(["looting"]) == P.loot_not_ready)
    open_rounds(P, True)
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
    open_rounds(P, False)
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
    open_rounds(P, True)
    try:
        b.start_command(["knight"])
        check("F2: no new round while results wait", False)
    except ValueError as e:
        check("F2: no new round while results wait", "Decide on them first" in str(e), e)
    open_rounds(P, False)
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
    # MFO-B1255: the joint passed and the behaviour check refused the table (ship_state empties it and says why)
    why = "behaviour check: FAIL: knight against pick-spread -1.00 (se 0.01)"
    for name, fid, specs in (("app-refused", "evoker", ["evoker:family.0=1.1"]), ("app-refused-none", "scout", [])):
        rd = finished_round(root, lt, table, name, [fid], specs)
        S = prio.read_json(rd, "summary.json")
        S["ship"] = {"table": [], "sets": [], "joint": "PASS", "needs_joint_rerun": why}
        dump(os.path.join(rd, "summary.json"), S)
        before = open(table).read()
        res = results.read(P, s, rd, fid, names)
        check("B1255: a refused round did not pass the checks, with its reason (%d values)" % len(specs), res.headline == "Did not pass the checks"
              and why in res.why and not res.passed and not res.can_use and len(res.changes) == len(specs), (res.headline, res.why))
        results.keep(P, s, rd, fid, names)
        check("B1255: keeping the old one records no passed round (%d values)" % len(specs), open(table).read() == before
              and prio.read_json(rd, "decided.json")[fid]["passed"] is False, prio.read_json(rd, "decided.json"))
        shutil.rmtree(rd)
    # MFO-B1272: a loot table its own checks rejected, with and without a combat value beside it
    for name, specs in (("app-loot-alone", []), ("app-loot-mixed", ["scout:family.0=1.1"])):
        rd = finished_round(root, lt, table, name, ["scout"], specs)
        S = prio.read_json(rd, "summary.json")
        S["stages"]["loot_world"] = {"rejected": "train places: crimes 0.000 -> 1.000"}
        dump(os.path.join(rd, "summary.json"), S)
        dump(os.path.join(rd, "manifest.json"), {"name": name, "driver_args": [], "needs": [], "ships": ["scout", "looting"], "gate": "t"})
        before = open(table).read()
        res = results.read(P, s, rd, "looting", names)
        check("B1272: a rejected loot table did not pass the checks, with its reason (%d values beside it)" % len(specs), res.headline == "Did not pass the checks"
              and "crimes 0.000 -> 1.000" in res.why and not res.passed and not res.can_use, (res.headline, res.why))
        results.keep(P, s, rd, "looting", names)
        check("B1272: keeping the old looting records no passed round (%d values beside it)" % len(specs), open(table).read() == before
              and prio.read_json(rd, "decided.json")["looting"]["passed"] is False, prio.read_json(rd, "decided.json"))
        other = results.read(P, s, rd, "scout", names)
        check("B1272: the other line of the round (%d values)" % len(specs), (other.can_use and "looting" not in other.lines) if specs else not other.passed,
              (other.headline, other.lines))
        shutil.rmtree(rd)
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
    open_rounds(P, True)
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
    lt.apply(table, "worth", "worth@old", [], keep, {"verdict": "joint: FAIL: knight/shipped worse"})   # MFO-B1271: a table from before
    try:
        b.start_command(["looting"])
        check("B1271: a failed round in the history does not meet the need", False)
    except ValueError as e:
        check("B1271: a failed round in the history does not meet the need", "Gear value has to be tuned first" in str(e), e)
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
    open_rounds(P, False)

    # a check of the values and somebody's paused test run in another folder, both alive: the check is the one shown, whichever was touched last
    chk, tri = os.path.join(root, "rounds", "revalidate-x"), os.path.join(top, "elsewhere", "worth")
    dump(os.path.join(chk, "round.json"), {"driver_args": ["--revalidate", "--stages", "prep,joint,summary"]})
    dump(os.path.join(chk, "round-status.json"), {"state": "running", "updated": "2026-12-24 10:00:00"})
    dump(os.path.join(tri, "round.json"), {"driver_args": ["--stages", "gear,worth"]})
    dump(os.path.join(tri, "round-status.json"), {"state": "running", "paused_by": "hand", "updated": "2026-12-24 11:00:00"})
    locks = [lock(chk), lock(tri)]
    b3 = board.Board(P, get, clock=Clock(), scan=lambda: [{"kind": "driver", "out": tri, "cmd": "", "pid": 0}])
    b3.refresh()
    check("a running check is shown before a test run in another folder", b3.running().dir == os.path.abspath(chk), b3.running().dir)
    check("a test run in another folder is no line's state", b3.row("potions").state != "running", b3.row("potions").state)
    check("the line on top names the running check", "Gear value can start): running" in b3.summary_line(), b3.summary_line())
    for f in locks:
        f.close()
    b3 = board.Board(P, get, clock=Clock(), scan=lambda: [])
    b3.refresh()
    check("a stopped check can be continued from the app", b3.running() and b3.running().dir == os.path.abspath(chk) and "stopped, can be continued" in b3.summary_line(),
          b3.summary_line())
    b3.stop(b3.running())
    b3.refresh()
    check("a check stopped with the app's own Stop can still be continued", b3.running() and b3.running().dir == os.path.abspath(chk), b3.summary_line())
    b3.set_aside(b3.running())
    b3.refresh()
    check("a check that was set aside is gone from the window", b3.running() is None, b3.summary_line())
    shutil.copy(P.live_table(s), os.path.join(tri, "live-base.json"))
    b3.refresh()
    dead = [x for x in b3.rounds if x.dir == os.path.abspath(tri)]
    if not dead:        # nothing runs in it any more: it is only found through the extra folders
        dead = [board.Round(P, s, tri, [])]
        b3.rounds.append(dead[0])
    check("a dead test run from another folder does not hold back a result", dead[0].interrupted and b3.on_table(tri, missing=False) and not b3.hold_use(),
          (dead[0].interrupted, b3.on_table(tri, missing=False), b3.hold_use()))
    ln = os.path.join(top, "linked-rounds")
    os.symlink(os.path.join(root, "rounds"), ln)
    check("a round is no test run because its folder is reached through a link", not board.Round(P, dict(s, runs_root=ln), chk, []).trial)
    os.remove(ln)
    shutil.rmtree(chk)
    shutil.rmtree(os.path.dirname(tri))

    rules_clock(check, board, top)
    time_left(check)
    gear_card(check, board, games, results, lt, P, s, top)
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


# ---- the Gear value card ----------------------------------------------------------------------------------------------------------------------

# what a player must never read: internal names, the score's letter, stage names, switches
JARGON = re.compile(r"\bunit[A-Z]\w*|armorWeight|\bJ\b|\bworth\.[a-zA-Z]|\bgear\.[a-su-zA-Z]|\brecalib\b|\bjoint gate\b|\bprep\b|seed runs?|--[a-z]|\b\w+_\w+\b|"
                    r"\bIAUS\b|MFO-B|\bregret\b|\boracle\b|\bstages?\b|\b[Ss]im\b|manifest")


def gear_summary(sha="", goes_on="fitted", gate_ok=True, passed=True, signal=("unitHealth", "unitStamina"), smoke=False):
    """The shape tools/iaus_sim/gear_round.py and ship_state() write, with one row of each kind."""
    row = lambda d, f, v, why: {"default": d, "fitted": f, "verdict": v, "why": why}
    rows = {"unitHealth": row(0.5, 0.8123, "signal", "+3.49 J a unit"), "unitStamina": row(0.5, 0.31, "signal", "+1 J a unit"),
            "unitMagicka": row(0.5, 0.5, "no signal", "+0.147 J a unit, error 0.076 (1.9 errors)"),
            "unitHealRate": row(5.0, 5.0, "no signal", "no measured piece moves it"),
            "unitSkill": row(1.0, 1.0, "held", "measured as harmful, -0.109 J a unit"),
            "unitResistMagic": row(1.0, 1.0, "held", "helps one follower and harms another beyond noise (melee-off +4)"),
            "unitArmorRating": row(0.3, 0.3, "held", "depends on the blocking model (MFO-B1122): no-refusal"),
            "unitResistPoison": row(0.3, 0.3, "held", "its ratio to unitHealth asks for 0.001 and its range starts at 0")}
    if not signal:
        rows = {k: row(v["default"], v["default"], "no signal", "x") for k, v in rows.items()}
    kept = ["worth.ratioCap=1"]
    return {"live": {"sha": sha, "oracle_gate": True}, "config": {"smoke": smoke, "ship": {"mode": "game"}},
            "ship": {"table": [], "sets": kept if passed else [], "joint": "PASS" if passed else "FAIL",
                     "gear": {"values": ["gear.unitHealth=0.8123"], "in_live_files": False, "report_only": ""}},
            "stages": {"gear": {"complete": True, "rows": rows, "signal": list(signal), "goes_on": goes_on,
                                "why_default": "" if goes_on == "fitted" else "unitHealth alone has a signal, and one row has nothing to be compared with",
                                "verdict": "PASS" if signal and gate_ok else "NOTHING SHIPS: x", "gate": {"ok": gate_ok} if signal else None,
                                "mage_dry": {"LoreRim": {"shipped": 5.34, "default weights": 3.91, "fitted": 2.5}}},
                       "worth": {"kept": kept, "complete": True, "rows": [{"knob": "worth.ratioCap", "shipped": 4.0, "best": 1.0}]},
                       "joint": {"verdict": "PASS" if passed else "FAIL: ranged: x", "sets": ",".join(kept), "table": [],
                                 "oracle": {"ok": passed}}}}


GEAR_ARGS = ["--followup", "--ship", "game", "--cells", "15", "--oracle-gate", "--stages", "prep,gear,worth,joint,recalib,summary"]


def gear_round(root, name, summary, state="done", ended="2026-12-22 10:00:00"):
    d = os.path.join(root, "rounds", name)
    dump(os.path.join(d, "app.json"), {"game": "skyrim", "followers": ["potions"], "launched": 0})
    dump(os.path.join(d, "manifest.json"), {"name": "worth", "driver_args": GEAR_ARGS, "needs": [], "ships": ["potions"], "gate": "t"})
    dump(os.path.join(d, "round.json"), {"driver_args": GEAR_ARGS})
    dump(os.path.join(d, "round-status.json"), {"state": state, "pause_aware": True, "paused_by": "", "updated": ended})
    if summary is not None:
        dump(os.path.join(d, "summary.json"), summary)
    return d


def gear_log(now, upto="gear"):
    """A progress.log as tune_driver.py writes it: an hour of preparing, then the gear stage at 40 percent (upto "gear"), or the potion part
    two hours in (upto "worth")."""
    t = lambda ago: time.strftime("%m-%d %H:%M:%S", time.localtime(now - ago))
    head = 9 * 3600 if upto == "worth" else 3 * 3600
    lines = ["%s  START stages=prep,gear,worth,joint,recalib,summary worlds=builtin,LoreRim" % t(head),
             "%s  ESTIMATE prep 18.0 CPU hours (from timed samples); 1.5 h on 12 cores, 2.6 h on 7" % t(head),
             "%s  ESTIMATE gear 40.0 CPU hours: marginal 1 7.3; 3.3 h on 12 cores, 5.7 h on 7" % t(head),
             "%s  ESTIMATE worth 24.0 CPU hours (from timed samples); 2.0 h on 12 cores, 3.4 h on 7" % t(head),
             "%s  ESTIMATE joint 84.0 CPU hours (from timed samples); 7.0 h on 12 cores, 12.0 h on 7" % t(head),
             "%s  ESTIMATE total 13.8 h on 12 cores (75%%), 23.7 h on 7 (45%%); about: it differs" % t(head),
             "%s  STAGE prep done (3600 s; seed runs 0, 0 of them served from the cache = 0.0%%)" % t(head - 3600),
             "%s  gear  marginal 1  400/1000 seed runs, 40%% of the stage, about 120 min left" % t(head - 7200 if upto == "gear" else 2 * 3600 + 60)]
    if upto == "worth":
        lines.append("%s  STAGE gear done (100 s; seed runs 10, 0 of them served from the cache = 0.0%%)" % t(2 * 3600))
    return "\n".join(lines) + "\n"


def gear_card(check, board, games, results, lt, P, s, top):
    """One row for each part of the card, each with a planted failure it has to catch."""
    from mfo_tune import names, runreader, tuningfiles
    root = os.path.join(top, "gear")
    s2 = dict(s, runs_root=root)
    table = fixture(root, lt)
    b = board.Board(P, lambda: s2, clock=Clock(), scan=lambda: [])
    b.refresh()
    value = lambda spec, old: results.sentence(P, names, spec, old)

    # readiness per kind of round
    check("gear card: every kind of round is held as delivered, each with its own reason",
          not P.gear_ready and len({P.held(["potions"]), P.held(["looting"]), P.held(["knight"])}) == 3
          and "walls and rocks" in P.held(["ranged-off", "melee-off", "mage-off"]))
    P.gear_ready = True
    check("gear card: the one setting opens Gear value and nothing else", not b.gate(["potions"]) and b.gate(["looting"]) and b.gate(["knight"]))
    check("gear card, planted: opened but the table was never checked -> the card still says why it cannot start",
          "checked first" in b.blocker(["potions"]), b.blocker(["potions"]))
    lt.apply(table, "revalidate", "test-revalidate", [], lt.sha(lt.load(table)), {"verdict": "test"})
    argv, out, man = b.start_command(["potions"])
    check("gear card: the command runs the gear round on the live table and writes nothing into it by itself",
          "--no-generate" in argv and man["ships"] == ["potions"] and "gear" in man["driver_args"][man["driver_args"].index("--stages") + 1]
          and not os.path.exists(out), argv)
    accepted = runner_accepts(P, s2, argv, out, man)
    check("gear card: run_round.py and the driver accept that command (checked up to the build, nothing started)", accepted == ("ok", "ok"), accepted)
    bad = runner_accepts(P, s2, argv, out, dict(man, driver_args=[x if x != "game" else "legacy" for x in man["driver_args"]]))
    check("gear card, planted: a command that plays another game is refused by the same check", bad[0] != "ok", bad)
    shutil.rmtree(os.path.join(root, "rounds"), ignore_errors=True)
    check("gear card: a class round of the app plays the game as it ships", "--ship game" in " ".join(P.manifest(s2, ["knight"])["driver_args"]))

    # the time before the start: the driver's own estimate
    est = P.estimate(s2)
    check("gear card: the time shown is the driver's estimate, at both loads", est and 5 < est["hours75"] < 40 and est["hours45"] > est["hours75"], est)
    check("gear card, planted: a tool that cannot be asked gives no number", P.estimate(dict(s2, repo=os.path.join(top, "no-repo"))) is None)

    # progress of the running round
    now = time.time()
    log = os.path.join(top, "gear-progress.log")
    dump(log, gear_log(now))
    g = P.card_progress(runreader.parse_log(log), {}, 12, now=now)
    part = {x["key"]: x for x in g["parts"]}
    check("gear card: the gear part works, with the stage's own percent and time", part["gear"]["state"] == "Working" and "40%" in part["gear"]["detail"]
          and part["gear"]["left"] == 7200 and part["potions"]["state"] == "Waiting", part)
    check("gear card: the whole time left adds the potion part (108 CPU hours on 12 cores)", abs(g["left"] - (7200 + 9 * 3600)) < 5
          and 0.05 < g["fraction"] < 0.3, (g["left"], g["fraction"]))
    dump(log, gear_log(now, "worth"))
    g = P.card_progress(runreader.parse_log(log), {}, 12, now=now)
    part = {x["key"]: x for x in g["parts"]}
    check("gear card: then the gear part is done and the potion part counts down", part["gear"]["state"] == "Done"
          and part["potions"]["state"] == "Working" and abs(g["left"] - 7 * 3600) < 5, (g["left"], part))
    none = P.card_progress(runreader.parse_log(log), {"stages": {"worth": {"kept": []}}}, 12, now=now)
    check("gear card: no potion rule kept -> the potion part costs nothing more once the trying is over",
          "worth" not in [e["stage"] for e in runreader.parse_log(log) if "secs" in e] and none["left"] == g["left"], none["left"])
    dump(log, "".join(x for x in gear_log(now).splitlines(True) if "ESTIMATE" not in x))
    g = P.card_progress(runreader.parse_log(log), {}, 12, now=now)
    check("gear card, planted: no estimate in the log -> no invented time left", g["left"] is None and g["parts"][0]["left"] == 7200, g["left"])
    dump(log, "12-23 10:00:00  gear  pass 1  armorWeight          1      -> 1      train [+0.00152, 0.00163]  no signal: x\n")
    e = runreader.parse_log(log)
    check("gear card: the gear stage's rows are read", e[0]["kind"] == "row" and e[0]["stage"] == "gear", e)
    check("gear card: a gear round started from a command line belongs to the card's line",
          board.covered(P, s2, ["--stages", "prep,gear,worth,joint,summary"]) == ["potions"]
          and board.covered(P, s2, ["--stages", "prep,gear"]) == ["potions"])

    # the result
    r = P.card_report(gear_summary(), value)
    rows = {x[0]: x for x in r["rows"]}
    check("gear card: a measured number shows before and after", rows["Extra health"][1:3] == ("0.5", "0.812"), rows["Extra health"])
    check("gear card: no signal reads as no clear effect", rows["Extra magicka"][2] == "no clear effect"
          and rows["Health that comes back each second"][3] == "No gear tried here has it.")
    why = [rows[n][3] for n in ("Better fighting and magic skills", "Resisting magic", "Armor added by an enchantment", "Resisting poison")]
    check("gear card: every held number gives its own reason", len(set(why)) == 4 and "Held by a rule of the round." not in why
          and rows["Resisting magic"][2] == "held at 1", why)
    check("gear card: the mage's dry time, before and after", r["mage"] == ["My LoreRim list: 5.3% of a fight before, 2.5% after."], r["mage"])
    check("gear card: the potion rule that passed is said, from the value it replaces", "(4 to 1)" in r["values"][0] and "can go into your game" in r["potions"], r)
    empty = P.card_report({"stages": {"gear": {"complete": True}}}, value)
    check("gear card, planted: a summary with fields missing is read, not guessed at", empty["rows"] == [] and empty["mage"] == []
          and "not part" in empty["potions"], empty)
    broke = gear_summary()
    del broke["stages"]["gear"]["rows"]["unitHealth"]["fitted"]
    check("gear card, planted: a number the round did not write is not made up",
          {x[0]: x for x in P.card_report(broke, value)["rows"]}["Extra health"][2] == "not recorded")

    # gear numbers wait for the next game version; only potion rules can go in
    state = lambda rep: rep["parts"][0]["state"]
    check("gear card: passed gear numbers wait for the next game version", state(r) == "Waits for the next game version" and P.gear_waits in r["gear"])
    check("gear card: failed, empty and default-weight rounds say so", state(P.card_report(gear_summary(gate_ok=False), value)) == "Did not pass the checks"
          and state(P.card_report(gear_summary(signal=()), value)) == "No clear effect found"
          and "starting ones stand" in P.card_report(gear_summary(goes_on="default weights"), value)["gear"])
    trial = P.card_report(gear_summary(smoke=True), value)
    check("gear card, planted: a quick trial that passed everything still reads as a trial", [x["state"] for x in trial["parts"][:2]] == ["Trial only"] * 2
          and "can go into your game" not in trial["potions"] and "passed" not in trial["gear"], trial)
    d = gear_round(root, "app-gear", gear_summary(lt.sha(lt.load(table))))
    b.refresh()
    res = results.read(P, s2, d, "potions", names)
    check("gear card: the potion rule is what can be used", res.can_use and res.delta == ["worth.ratioCap=1"], (res.delta, res.why))
    before = lt.load(table)["rows"]
    results.use(P, s2, d, "potions", names)
    after = lt.load(table)["rows"]
    dest = os.path.join(root, "live", "MFO_Tuning")
    check("gear card: using it puts no gear number anywhere", "gear." not in json.dumps(after) and not os.path.exists(os.path.join(dest, "gear.txt"))
          and {x["knob"]: x["value"] for x in after}["worth.ratioCap"] == "1" and before != after)
    check("gear card, planted: a gear number handed to the tuning files is left out, and a gear.txt is flagged",
          tuningfiles.generate([], ["gear.unitHealth=1"], "t") == {} and tuningfiles.validate_text("gear.txt", "gear.unitHealth=1")[0][1] == tuningfiles.WAITS)
    try:
        lt.check_spec("gear.unitHealth=1")
        check("gear card, planted: the live table refuses a gear number", False)
    except lt.Refused:
        check("gear card, planted: the live table refuses a gear number", True)
    d = gear_round(root, "app-fail", gear_summary(lt.sha(lt.load(table)), passed=False), ended="2026-12-23 10:00:00")
    res = results.read(P, s2, d, "potions", names)
    check("gear card: potion rules that failed the checks cannot be used, and are not called no change", res.verdict == "blocked" and not res.can_use,
          (res.verdict, res.why))

    gear_fixes(check, board, games, results, lt, P, s, top)
    P.gear_ready = True

    # plain words only
    said = [P.card_about, P.card_pause, P.gear_unmeasured, P.gear_waits, P.gear_not_ready, P.loot_not_ready, P.fights_not_ready]
    for summ in (gear_summary(), gear_summary(gate_ok=False, passed=False), gear_summary(signal=(), smoke=True), gear_summary(goes_on="default weights")):
        rep = P.card_report(summ, value)
        said += [rep["gear"], rep["potions"]] + rep["notes"] + rep["values"] + rep["mage"] + [t for x in rep["rows"] for t in x]
        said += [x["state"] for x in rep["parts"]]
    said += [x["detail"] for x in g["parts"]] + list(P.card_doing.values()) + [t for p in P.card_parts for t in (p[1], p[3])]
    hits = [t for t in said if JARGON.search(t)]
    check("gear card: no internal word in what a player reads", not hits, hits[:3])
    check("gear card, planted: the word check catches internal names", all(JARGON.search(t) for t in
          ("unitHealth rose", "+2 J", "the joint gate", "worth.ratioCap", "stage gear", "kept_specs")))
    open_rounds(P, False)


def cut_log(now, *attempts):
    """A progress.log of a continued round. Each attempt: [(hours ago, message), ...], its START first."""
    t = lambda h: time.strftime("%m-%d %H:%M:%S", time.localtime(now - h * 3600))
    return "".join("%s  %s\n" % (t(h), m) for a in attempts for h, m in a)


def gear_fixes(check, board, games, results, lt, P, s, top):
    """One row for each thing the review of the card found, each failing on the card as it was."""
    from mfo_tune import names, runreader

    def row(name, fn):
        try:
            got = fn()
        except Exception as e:     # noqa: BLE001 - a row that cannot run has failed
            got = (False, repr(e))
        check(name, *(got if isinstance(got, tuple) else (got,)))

    now = time.time()
    path = os.path.join(top, "cut.log")
    head = lambda h: [(h, "START stages=prep,gear,worth,joint,recalib,summary worlds=builtin,LoreRim")] + [(h, m) for m in (
        "ESTIMATE prep 18.0 CPU hours (x)", "ESTIMATE gear 40.0 CPU hours: m", "ESTIMATE worth 24.0 CPU hours (x)", "ESTIMATE joint 84.0 CPU hours (x)")]
    done = lambda h, stage, secs=100: (h, "STAGE %s done (%d s; seed runs 1, 0 of them served from the cache = 0.0%%)" % (stage, secs))
    bar = lambda h, pct, left: (h, "gear  marginal 1  %d/1000 seed runs, %d%% of the stage, %s" % (10 * pct, pct, left))
    worth = lambda h, knob: (h, "worth pass 1  worth.%-20s 1        -> 2        train [0.1, 0.05]  train: does not beat noise" % knob)
    # 16 h ago started; prep 1.5 h, gear 3.5 h, potion rules 2 h, then 8 h of last checks that log nothing; stopped
    first = head(16) + [done(14.5, "prep"), bar(13, 40, "about 120 min left"), done(11, "gear"), worth(10, "floor"), worth(9, "winNeed"), done(9, "worth")]
    again = head(.05) + [done(.049, "prep"), bar(.045, 100, "all from the store so far"), done(.04, "gear"), worth(.035, "floor"), worth(.035, "winNeed"),
                         done(.03, "worth")]
    ran = 15 * 3600 + 3 * 60    # what the runner counted: 15 h before the stop, 3 minutes since

    def progress(*attempts, **kw):
        dump(path, cut_log(now, *attempts))
        return P.card_progress(runreader.parse_log(path), {}, 12, now=kw.pop("now", now), **kw)

    def working(g):
        return next(p for p in g["parts"] if p["state"] == "Working")

    def replaying():
        g = progress(first, again, ran_secs=ran)
        return g["left"] is None and g.get("why") == "redo" and "finished work" in working(g)["detail"], (g["left"], working(g)["detail"])
    row("fix 1: a continued round going over finished work shows no time left and says so", replaying)

    def replaying_gear():
        g = progress(first, again[:7], ran_secs=ran)
        return g["left"] is None and "finished work" in working(g)["detail"], (g["left"], working(g)["detail"])
    row("fix 1: the same while it goes over the gear fights", replaying_gear)

    def percent():
        before = progress(first, now=now - 3600, ran_secs=ran - 180)["fraction"]
        after = progress(first, again, ran_secs=ran)["fraction"]
        return after > before - 0.02, (before, after)
    row("fix 1: the part done does not fall back after Stop and Continue", percent)

    def new_work():
        cut = head(16) + [done(14.5, "prep"), done(11, "gear"), worth(10, "floor"), worth(6, "winNeed")]     # 5 h of potion rules, then stopped
        more = head(.05) + [done(.049, "prep"), done(.04, "gear"), worth(.035, "floor"), worth(.035, "winNeed"), worth(.01, "costWeight")]
        g = progress(cut, more)
        # the potion part is 108 CPU hours = 9 h on 12 cores; 5 h were done, and a few minutes since
        return g.get("why") == "" and g["left"] is not None and 3.8 * 3600 < g["left"] < 4.1 * 3600, (g["left"], g.get("why"))
    row("fix 1: new work brings the time back, counting the hours before the stop", new_work)

    def stale_pause():
        d = os.path.join(top, "cut-pause")
        dump(os.path.join(d, "pauses.jsonl"), '{"start": 100}\n{"start": 5000}\n{"end": 5100}\n')
        return runreader.pauses(d) == [(5000, 5100)], runreader.pauses(d)
    row("fix 2: a newer pause replaces one a power cut left open", stale_pause)

    def open_pause():
        one = head(8) + [done(6.5, "prep"), done(3, "gear"), worth(2.5, "floor")]
        clean, stale = progress(one), progress(one, paused=[(now - 20 * 3600, float("inf"))])
        return clean["left"] is not None and stale["left"] == clean["left"] and stale["fraction"] == clean["fraction"], (clean["left"], stale["left"])
    row("fix 2: a pause left open from before the last start does not count the round as paused", open_pause)

    def open_pause_eta():
        dump(path, cut_log(now, [(3, "START stages=classes"), (2, "classes a pass 1  x 1 -> 2 train +1 (se 0.1) ACCEPTED"),
                                 (1, "classes a pass 1  y 1 -> 2 train +1 (se 0.1) ACCEPTED"), (.5, "classes b pass 1  x 1 -> 2 train +1 (se 0.1) ACCEPTED")]))
        e = runreader.parse_log(path)
        a, b = runreader.eta(e, 3, now=now)[0], runreader.eta(e, 3, now=now, paused=[(now - 9 * 3600, float("inf"))])[0]
        return a == b, (a, b)
    row("fix 2: the same for the time left of the other rounds", open_pause_eta)

    def used_up():
        g = progress(head(30) + [done(28.5, "prep"), done(25, "gear")])
        return g["left"] is None and g.get("why") == "over", (g["left"], g.get("why"))
    row("gear card: a used-up estimate is called longer than estimated, not unmeasured", used_up)

    # 3: the table's starting potion values are not a round of the card's line
    root = os.path.join(top, "fixes")
    s2 = dict(s, runs_root=root)
    table = fixture(root, lt)
    t = lt.load(table)
    t["rows"].append(dict(next(r for r in t["rows"] if r["round"] == "seed"), file="potions", knob="worth.floor", value="0.3"))
    dump(table, t)
    b = board.Board(P, lambda: s2, clock=Clock(), scan=lambda: [])
    b.refresh()

    def never_ran():
        r = b.row("potions")
        return r.state == "not" and r.when == "no round yet" and b.row("knight").state == "tuned", (r.state, r.when)
    row("fix 3: seeded potion values do not say the Gear value round was run", never_ran)

    # 4: more options
    P.gear_ready = True
    lt.apply(table, "revalidate", "test-revalidate", [], lt.sha(lt.load(table)), {"verdict": "test"})

    def why(extra):
        return b.blocker(["potions"], {"extra": extra})

    def refused():
        bad = ("--stages prep,classes,joint,summary --classes knight", "--classes knight", "--class=knight", "--cells all", "--unfinished",
               "--for-class knight", "--stages=prep,loot,summary", "--stag prep,globals,summary")
        got = {x: why(x) for x in bad}
        return all("held back" in v for v in got.values()) and P.fights_not_ready in got[bad[0]] and P.loot_not_ready in got[bad[6]], got
    row("fix 4: options that make a held round of the Gear value round are refused, with the reason", refused)

    def allowed():
        got = [why(x) for x in ("", "--jobs 4", "--stages prep,gear,summary", "--store-only")]
        return got == [""] * 4 and b.gate(["potions"]) == "", got
    row("fix 4: options that change neither stages, classes nor cells pass", allowed)

    def open_allows():
        P.fights_ready = True
        try:
            return why("--classes knight") == "", why("--classes knight")
        finally:
            P.fights_ready = False
    row("fix 4: once the fighting rounds are open the same options pass", open_allows)

    # 5: Continue obeys the holds
    d = gear_round(root, "app-gear-cut", None, state="running")
    b.refresh()
    P.gear_ready = False

    def held_retry():
        real, b.launch = b.launch, lambda *a: (_ for _ in ()).throw(AssertionError("started"))
        try:
            b.retry(next(r for r in b.rounds if r.dir == d))
            return False, "not refused"
        except ValueError as e:
            return str(e) == P.gear_not_ready, str(e)
        finally:
            b.launch = real
    row("fix 5: a held round cannot be continued", held_retry)
    shutil.rmtree(d)

    # 6, 7, 8: the result page
    value = lambda spec, old: results.sentence(P, names, spec, old)

    def unrecorded(summ):
        rep = P.card_report(summ, value)
        return rep["parts"][0]["state"] == "Not recorded" and "passed their" not in rep["gear"] and "not recorded" in rep["gear"], (rep["parts"][0]["state"], rep["gear"])
    bare = gear_summary()
    del bare["stages"]["gear"]["gate"]
    row("fix 6: fitted numbers without a recorded check do not read as passed", lambda: unrecorded(bare))
    row("fix 6: an almost empty gear record reads as not recorded", lambda: unrecorded({"stages": {"gear": {"complete": True}}}))

    def mage():
        got = P.card_report(gear_summary(gate_ok=False), value)["mage"]
        return bool(got) and "before" not in got[0] and "after" not in got[0] and "not used" in got[0], got
    row("fix 7: under numbers that failed, the mage's figures are not a before and after", mage)

    def apart():
        summ = gear_summary()
        summ["stages"]["gear"]["rows"]["unitMagicka"]["why"] = "always together with another effect: the two cannot be told apart"
        got = next(x for x in P.card_report(summ, value)["rows"] if x[0] == "Extra magicka")
        return got[2] != "no clear effect" and "could not be separated" in got[3], got
    row("fix 8: two bonuses that could not be separated are not called no clear effect", apart)

    def rule_names():
        with open(os.path.join(REPO, "tools", "iaus_sim", "tune_driver.py"), encoding="utf-8") as f:
            text = f.read()
        block = text[text.index("WORTH_KNOBS = ["):text.index("# WorthTable members the search leaves alone")]
        knobs = re.findall(r'\("worth\.(\w+)"', block)
        said = [results.sentence(P, names, "worth.%s=1" % k, 2.0) for k in knobs]
        hits = [t for t in said if JARGON.search(t) or t.startswith("A rule for")]
        return len(knobs) > 10 and len(set(said)) == len(knobs) and not hits, (len(knobs), hits[:3])
    row("fix 9: every potion rule a round searches has its own plain name", rule_names)


def runner_accepts(P, s, argv, out, man):
    """-> (run_round.py's answer, the driver's) to the start command: "ok" or the refusal. Both are stopped where the first real work would
    begin (the simulator's build; the simulator's first question), so no round starts."""
    from mfo_tune import results
    rr = results._mod(P, s, "run_round")

    class Reached(Exception):
        pass

    def stop(*a):
        raise Reached()
    dump(os.path.join(out, "manifest.json"), man)
    seen = []
    real, rr.ensure_bin = rr.ensure_bin, stop
    try:
        rr.main(argv[1:])
        first = "started"
    except Reached:
        first = "ok"
    except SystemExit as e:
        first = str(e)
    finally:
        rr.ensure_bin = real
    drv = list(man["driver_args"]) + ["--live", s["runs_root"] + "/live/table.json"] + argv[argv.index("--") + 1:] + ["--bin", "/bin/false", "--out", out]
    code = ("import sys\nsys.path.insert(0, sys.argv[1])\nimport tune_driver as T\n"
            "def stop(*a):\n    print('REACHED')\n    raise SystemExit(0)\n"
            "T.shipcfg.start = stop\nsys.argv = ['tune_driver.py'] + sys.argv[2:]\nsys.exit(T.main())\n")
    p = subprocess.run([sys.executable, "-c", code, os.path.join(s["repo"], "tools", "iaus_sim")] + drv, capture_output=True, text=True, timeout=60,
                       env=dict(os.environ, PYTHONDONTWRITEBYTECODE="1"))
    second = "ok" if p.returncode == 0 and "REACHED" in p.stdout else (p.stderr or p.stdout).strip()[-200:]
    return first, second


def prio_read(d, name):
    from mfo_tune import prio
    return prio.read_json(d, name)


def expert_warning(check, window, P):
    """F10: the expert Launch tab may start a round while the fighting rounds are held, after a warning whose default answer is No."""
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
    check("F10: the expert Launch tab warns first", asked and asked[0][2].startswith("WARNING. " + P.fights_not_ready) and asked[0][-1] == QMessageBox.No,
          asked and asked[0][2][:120])


def card_screens(check, shot, w, board, lt, P, table, root, units, have, theme, text, btn, settle, pp):
    """The Gear value card: before the start (held, then open), running, paused, finished; every word on it is checked."""
    from PySide6.QtWidgets import QComboBox, QLabel, QPushButton
    words = []

    def read(name, widget=None):
        shot(name, widget)
        at = widget or w.scroll.widget()
        words.extend(x.text() for x in at.findChildren(QLabel) + at.findChildren(QPushButton) if not x.isHidden())

    w.show_view("list")
    settle()
    btn("tune:potions").click()
    settle()
    read("20-gear-card-held")
    check("%s gear card: held, says why, Start is off, shows the time and the pause rule" % theme, w.view == "card" and not btn("start").isEnabled()
          and P.gear_not_ready in text() and "at full load" in text() and P.card_pause in text() and "Not started" in text(), text()[:300])
    btn("options").click()
    settle()
    shot("20b-gear-card-held-options", w.sheet)
    check("%s gear card: under More options, Start is off too while held, with the reason" % theme, not w.sheet.start.isEnabled()
          and w.sheet.message.text() == P.gear_not_ready and not w.sheet.message.isHidden())
    w.sheet.reject()
    settle()
    P.gear_ready = True
    lt.apply(table, "revalidate", "test-revalidate", [], lt.sha(lt.load(table)), {"verdict": "test"})
    w.show_view("card")
    read("21-gear-card-open")
    check("%s gear card: opened by the one setting, Start is on" % theme, btn("start").isEnabled() and P.gear_not_ready not in text())
    btn("options").click()
    settle()
    w.sheet.toggle.click()
    settle()
    read("22-gear-card-options", w.sheet)
    check("%s gear card: more options offers no choice of world, which this round would ignore" % theme,
          all(x.isHidden() or x is not w.sheet.world for x in w.sheet.findChildren(QComboBox)) and w.sheet.world.isHidden())
    was = w.sheet.start.isEnabled()
    w.sheet.extra.setText("--classes knight")
    settle()
    read("22b-gear-card-options-refused", w.sheet)
    refused = not w.sheet.start.isEnabled() and P.fights_not_ready in w.sheet.message.text()
    w.sheet.extra.setText("")
    settle()
    check("%s gear card: typing an option that makes a held round turns Start off, taking it out turns it on" % theme,
          was and refused and w.sheet.start.isEnabled() and w.sheet.message.isHidden())
    w.sheet.reject()
    settle()

    d = gear_round(root, "app-gear-live", None, state="running")
    dump(os.path.join(d, "progress.log"), gear_log(time.time()))
    u = ""
    if have:
        u = scope(units, "gear-" + theme)
        dump(os.path.join(d, "unit"), u + "\n")
        w.board.pm().record_launch_cpus(d)
        dump(os.path.join(d, "cores"), "12\n")
    held = lock(d)
    w.show_view("run")
    read("23-gear-running")
    check("%s gear card running: parts, percent, time left" % theme, "Gear numbers" in text() and "40% of this part" in text() and "done" in text()
          and "left" in text() and "not measured" not in text(), text()[:400])
    dump(os.path.join(d, "progress.log"), gear_log(time.time(), "worth"))
    w.show_view("run")
    read("24-gear-running-potions")
    check("%s gear card running: the potion part" % theme, "Trying other potion rules" in text())
    once = gear_log(time.time() - 1800, "worth")
    stamp = time.strftime("%m-%d %H:%M:%S", time.localtime(time.time() - 60))   # the same lines again: what a replay logs
    again = "".join(stamp + re.sub(r"about \d+ min left", "all from the store so far", x[14:]) for x in once.splitlines(True))
    dump(os.path.join(d, "progress.log"), once + again)
    w.show_view("run")
    read("24b-gear-continued")
    check("%s gear card continued after a stop: says it goes over finished work, no time left" % theme,
          "Going over finished work" in text() and "not shown while it goes over finished work" in text(), text()[:500])
    dump(os.path.join(d, "progress.log"), gear_log(time.time(), "worth"))
    w.show_view("run")
    if have:
        btn("pause").click()
        time.sleep(0.3)
        w.show_view("run")
        read("25-gear-paused")
        check("%s gear card: paused, by part too" % theme, "Paused by you" in text() and w.scroll.widget().findChild(QLabel, "part:potions").text() == "Paused")
        btn("pause").click()
        time.sleep(0.3)
    held.close()
    shutil.rmtree(d)

    d = gear_round(root, "app-gear-done", gear_summary(lt.sha(lt.load(table))))
    w.show_view("list")
    settle()
    btn("result:potions").click()
    settle()
    read("26-gear-finished")
    check("%s gear card finished: numbers, potions, both buttons" % theme, "Extra health" in text() and "no clear effect" in text()
          and "ran out of magicka" in text() and w.scroll.widget().findChild(QLabel, "part:gear").text() == "Waits for the next game version"
          and w.scroll.widget().findChild(QLabel, "part:summary").text() == "Written" and btn("use").text() == "Use the potion rules" and btn("use").isEnabled() and btn("keep"))
    btn("keep").click()
    settle()
    w.show_view("card")
    read("27-gear-card-last")
    check("%s gear card: the last result stays readable after the decision" % theme, "The last round" in text() and "Extra health" in text())
    dump(os.path.join(d, "summary.json"), gear_summary(lt.sha(lt.load(table)), smoke=True))
    os.remove(os.path.join(d, "decided.json"))
    w.show_view("result", "potions")
    read("28-gear-trial")
    check("%s gear card: a quick trial says so and cannot be used" % theme, "quick trial" in text() and not btn("use").isEnabled())
    hits = [t for t in words if JARGON.search(t)]
    check("%s gear card: no internal word on any of its screens" % theme, not hits, hits[:3])
    shutil.rmtree(d)
    P.gear_ready = False
    w.show_view("list")
    settle()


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
                check("%s sheet: Start says it is not ready yet, and starts nothing" % theme, sh.message.text() == P.fights_not_ready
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

        card_screens(check, shot, w, board, lt, P, table, root, units, have, theme, text, btn, settle, pp)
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
