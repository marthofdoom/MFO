#!/usr/bin/env python3
"""Tests of tools/iaus_sim/live. Run: python3 tools/iaus_sim/live/test_live.py
The stop / resume proof needs a built simulator: SIM_BIN=<sim> python3 tools/iaus_sim/live/test_live.py   (about two minutes; skipped without it)."""
import json
import os
import signal
import subprocess
import sys
import tempfile
import time
import types
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.dirname(HERE))
import gen_class_files as G  # noqa: E402
import priority as P  # noqa: E402
import run_round as R  # noqa: E402
import tune_driver as T  # noqa: E402
L = T.livetab   # tools/iaus_sim/live/table.py (CA-1), the driver's own copy of the module

CELLS38 = T.CELLS15 + T.NEW_CELLS
# a game really running on this machine, or a hand pause, must not freeze the stand-in rounds (playpause.py)
os.environ["MFO_PLAY_DETECT"] = "0"
os.environ["MFO_PAUSE_ALL"] = "/nonexistent/no-pause"
BASE = tempfile.TemporaryDirectory(prefix="mfo-live-test-")   # every directory a test makes lives here and goes with the process


def knob(spec):
    return spec.split(":")[1].split("=")[0]


def summary(cells, kept, recalib_accepted=None, withheld=(), joint="PASS", joint_table=None, incomplete=(), smoke=False, scope=None):
    """A summary.json as the driver writes it: `kept` = {class: [specs]} for every searched class."""
    full = [s for c in kept for s in kept[c]]
    S = {"config": {"cells": "all" if len(cells) > 15 else "15", "cell_list": list(cells), "smoke": smoke, "classes": scope},
         "stages": {"classes": {c: {"kept": list(v), "complete": c not in incomplete,
                                    "rows": [{"knob": knob(s), "spec": s, "best": float(s.split("=")[1]), "accepted": True} for s in v]} for c, v in kept.items()}},
         "open_decisions": [], "auto_decisions": [], "withheld": list(withheld)}
    if recalib_accepted is not None:
        S["stages"]["recalib"] = {"accepted": list(recalib_accepted), "rows": [{"spec": s, "d": 0.1, "se": 0.1, "holds": s not in withheld} for s in recalib_accepted]}
    if joint:
        S["stages"]["joint"] = {"verdict": joint, "table": [s for s in full if s not in withheld] if joint_table is None else joint_table}
    return S


def round_dir(S, log_lines=()):
    d = tempfile.mkdtemp(dir=BASE.name)
    json.dump(S, open(os.path.join(d, "summary.json"), "w"))
    if log_lines is not None:
        open(os.path.join(d, "progress.log"), "w").write("\n".join(log_lines) + "\n")
    return d


def log_for(kept):
    out = ["11-19 10:00:00  START stages=prep,classes"]
    for c, v in kept.items():
        out.append("11-19 10:00:01  classes %s: 40 knobs, 9 live, 31 dead" % c)
        out += ["11-19 10:00:02  classes %s pass 1  %-34s %-8g -> %-8g train %+.2f (se %.2f)  %s" % (c, knob(s), 1.0, float(s.split("=")[1]), 0.5, 0.1, "ACCEPTED: holdout, many-seed gates, cross-world on fresh seeds") for s in v]
    return out


KEPT38 = {c: ["%s:0.8.a=1.%d" % (c, i), "%s:family.0=1.2" % c] for i, c in enumerate(CELLS38)}
KEPT38["thief"] = []   # a searched class whose shipped values were the best found


class Generator(unittest.TestCase):
    def files(self, d):
        dest = os.path.join(d, "MFO_Tuning")
        return {f[:-4]: G.parse_file(os.path.join(dest, f)) for f in os.listdir(dest) if f.endswith(".txt")} if os.path.isdir(dest) else None

    def test_every_class_of_a_38_cell_round_gets_its_values(self):
        full = [s for v in KEPT38.values() for s in v]
        d = round_dir(summary(CELLS38, KEPT38, recalib_accepted=full), log_for(KEPT38))
        self.assertEqual(G.main(["--out", d]), 0)
        got = self.files(d)
        self.assertEqual(set(got), set(CELLS38))
        for c in CELLS38:
            self.assertEqual(got[c], KEPT38[c], c)
        self.assertEqual(json.load(open(os.path.join(d, "MFO_Tuning", "MANIFEST.json")))["classes_with_values"], 37)

    def test_round_2_recalib_rows_of_15_classes_cannot_empty_the_23_new_ones(self):
        """THE FAILURE OF 11-19: accepted values for 38 classes, a recalib stage (from a seeded 15-cell summary) that covers 15."""
        old15 = [s for c in T.CELLS15 for s in KEPT38[c]]
        d = round_dir(summary(CELLS38, KEPT38, recalib_accepted=old15), log_for(KEPT38))
        self.assertEqual(G.main(["--out", d]), 2)
        self.assertIsNone(self.files(d))                                   # nothing written at all
        with self.assertRaises(G.Refused) as e:
            G.plan(d)
        self.assertIn("ANOTHER table", str(e.exception))
        self.assertIn("arch-mage", str(e.exception))                        # the classes the stale stage never saw are named
        # and no flag turns recalib rows into the value list: with the stale stage removed (re-run), all 38 are written
        S = json.load(open(os.path.join(d, "summary.json")))
        S["stages"]["recalib"]["accepted"] = [s for v in KEPT38.values() for s in v]
        json.dump(S, open(os.path.join(d, "summary.json"), "w"))
        self.assertEqual(G.main(["--out", d]), 0)
        self.assertEqual(self.files(d)["arch-mage"], KEPT38["arch-mage"])

    def test_the_driver_drops_a_seeded_recalib_of_another_cell_set(self):
        old15 = [s for c in T.CELLS15 for s in KEPT38[c]]
        old = summary(T.CELLS15, {c: KEPT38[c] for c in T.CELLS15}, recalib_accepted=old15, withheld=[old15[0]])
        saved = dict(T.SUMMARY)
        try:
            lines = T.carry_over(json.loads(json.dumps(old)), "all")
            self.assertEqual(len(lines), 1)
            self.assertNotIn("recalib", T.SUMMARY["stages"])
            self.assertNotIn("joint", T.SUMMARY["stages"])
            self.assertEqual(T.SUMMARY["withheld"], [])
            self.assertIn("classes", T.SUMMARY["stages"])                  # the searched values themselves are kept
            self.assertEqual(T.carry_over(json.loads(json.dumps(old)), "15"), [])                   # the same cell set: everything carries over
            self.assertIn("recalib", T.SUMMARY["stages"])
        finally:
            T.SUMMARY.clear()
            T.SUMMARY.update(saved)

    def test_the_classless_followers_alone_are_a_round_on_a_live_table(self):
        saved = (T.A, T.LIVE, T.all_knobs, T.search_class, dict(T.SUMMARY))
        ran = []
        try:
            T.A = types.SimpleNamespace(classes="melee-off,ranged-off,mage-off", smoke=False)
            T.all_knobs, T.search_class = lambda: ({}, []), lambda c, k: ran.append(c)
            T.SUMMARY.clear()
            T.SUMMARY["stages"] = {}
            T.LIVE = None
            with self.assertRaises(SystemExit):
                T.stage_classes()
            T.LIVE = {"rows": []}
            T.stage_classes()
            self.assertEqual(sorted(ran), sorted(T.BASE))
        finally:
            T.A, T.LIVE, T.all_knobs, T.search_class = saved[:4]
            T.SUMMARY.clear()
            T.SUMMARY.update(saved[4])

    def test_a_withheld_value_is_left_out_and_named(self):
        full = [s for v in KEPT38.values() for s in v]
        wh = ["knight:0.8.a=1.3"]
        self.assertIn(wh[0], full)
        d = round_dir(summary(CELLS38, KEPT38, recalib_accepted=full, withheld=wh), log_for(KEPT38))
        self.assertEqual(G.main(["--out", d]), 0)
        self.assertEqual(self.files(d)["knight"], ["knight:family.0=1.2"])
        self.assertIn(wh[0], open(os.path.join(d, "MFO_Tuning", "knight.txt")).read())   # in the header, as a comment

    def test_withheld_without_a_recalib_stage_is_refused(self):
        d = round_dir(summary(CELLS38, KEPT38, withheld=["knight:0.8.a=1.3"]), log_for(KEPT38))
        self.assertEqual(G.main(["--out", d]), 2)

    def test_no_joint_pass_no_files_unless_unshipped(self):
        d = round_dir(summary(CELLS38, KEPT38, joint="FAIL: knight/g3 worse"), log_for(KEPT38))
        self.assertEqual(G.main(["--out", d]), 2)
        self.assertIsNone(self.files(d))
        self.assertEqual(G.main(["--out", d, "--unshipped"]), 0)
        self.assertIn("NOT JOINT-GATED", open(os.path.join(d, "MFO_Tuning", "knight.txt")).read())

    def test_one_accepted_value_differs_between_log_and_summary(self):
        """Not only "the summary has none": ONE knob the log accepted with another value, or that the summary lacks, stops the tool."""
        full = [s for v in KEPT38.values() for s in v]
        log = log_for(KEPT38)
        other = dict(KEPT38, knight=["knight:0.8.a=1.9", "knight:family.0=1.2"])          # the summary holds another value for one knob
        d = round_dir(summary(CELLS38, other, recalib_accepted=[s for v in other.values() for s in v]), log)
        self.assertEqual(G.main(["--out", d]), 2)
        with self.assertRaises(G.Refused) as e:
            G.plan(d)
        self.assertIn("knight 0.8.a (the log accepted 1.3, the summary holds 1.9)", str(e.exception))
        less = dict(KEPT38, knight=["knight:family.0=1.2"])                                # the summary lacks one accepted knob of a class that has others
        d = round_dir(summary(CELLS38, less, recalib_accepted=[s for v in less.values() for s in v]), log)
        self.assertEqual(G.main(["--out", d]), 2)
        d = round_dir(summary(CELLS38, KEPT38, recalib_accepted=full), log)                # and the same log with its own summary passes
        self.assertEqual(G.main(["--out", d]), 0)

    def test_a_smoke_round_writes_nothing(self):
        full = [s for v in KEPT38.values() for s in v]
        d = round_dir(summary(CELLS38, KEPT38, recalib_accepted=full, smoke=True), log_for(KEPT38))
        self.assertEqual(G.main(["--out", d]), 2)
        self.assertIsNone(self.files(d))
        self.assertEqual(G.main(["--out", d, "--unshipped"]), 2)                           # --unshipped does not make a smoke round a result
        self.assertEqual(G.main(["--out", d, "--smoke-ok"]), 0)                            # the tests' own switch
        self.assertIn("SMOKE ROUND, NOT RESULTS", open(os.path.join(d, "MFO_Tuning", "knight.txt")).read())

    def test_a_round_whose_joint_never_ran_writes_nothing(self):
        d = round_dir(summary(CELLS38, KEPT38, joint=None), log_for(KEPT38))
        self.assertEqual(G.main(["--out", d]), 2)
        self.assertIsNone(self.files(d))
        nothing = {c: [] for c in CELLS38}                                                 # even when no value was accepted: it is not a finished round
        d = round_dir(summary(CELLS38, nothing, joint=None), log_for(nothing))
        self.assertEqual(G.main(["--out", d]), 2)
        self.assertEqual(G.main(["--out", d, "--unshipped"]), 0)
        self.assertIn("NOT JOINT-GATED (the joint stage never ran)", open(os.path.join(d, "MFO_Tuning", "knight.txt")).read())

    def test_the_mode_is_the_rounds_own_and_not_this_process(self):   # MFO-B1103: the generator runs under the driver's default mode, which is still legacy
        for ship, rc in (({"mode": "game"}, 0), ({"mode": "legacy"}, 2), ({"mode": "target"}, 2), (None, 2)):
            S = summary(CELLS38, KEPT38, recalib_accepted=[s for v in KEPT38.values() for s in v])
            S["config"] = dict(S.get("config") or {}, bin_sha="b" * 16, **({"ship": ship} if ship else {}))
            d = round_dir(S, log_for(KEPT38))
            self.assertEqual(G.main(["--out", d]), rc, ship)
            self.assertEqual(bool(self.files(d)), rc == 0, ship)

    def test_a_partial_round_writes_nothing(self):
        part = {c: KEPT38[c] for c in CELLS38[:30]}                                        # 8 cells of the run's scope never searched
        d = round_dir(summary(CELLS38, part), log_for(part))
        self.assertEqual(G.main(["--out", d]), 2)
        self.assertIsNone(self.files(d))
        with self.assertRaises(G.Refused) as e:
            G.plan(d)
        self.assertIn("PARTIAL", str(e.exception))
        self.assertIn(CELLS38[-1], str(e.exception))
        self.assertEqual(G.main(["--out", d, "--unshipped"]), 0)
        self.assertEqual(set(self.files(d)), set(CELLS38[:30]))
        self.assertIn("NOT JOINT-GATED", open(os.path.join(d, "MFO_Tuning", "knight.txt")).read())

    def test_shared_values_no_file_carries_are_named(self):
        full = [s for v in KEPT38.values() for s in v]
        S = summary(CELLS38, KEPT38, recalib_accepted=full)
        S["stages"]["worth"] = {"kept": ["worth.ratioCap=3.0"], "rows": []}
        S["stages"]["loot"] = {"kept": ["loot.healthTarget=8"], "rows": []}
        S["stages"]["joint"]["sets"] = "worth.ratioCap=3.0"
        S["stages"]["globals"] = [{"set": "t.momentum=1.1", "verdict": "PASSES RULE"}, {"set": "t.powerCd=7", "verdict": "REJECTED: x"}]
        d = round_dir(S, log_for(KEPT38))
        self.assertEqual(G.main(["--out", d]), 0)
        man = json.load(open(os.path.join(d, "MFO_Tuning", "MANIFEST.json")))
        self.assertEqual(man["shared_values_not_written"], ["worth: worth.ratioCap=3.0", "loot: loot.healthTarget=8", "globals: t.momentum=1.1"])
        self.assertTrue(any("SHARED VALUES NOT IN ANY FILE" in n for n in man["notes"]))
        S["stages"]["joint"]["sets"] = None                                 # driver P4: the joint graded the class rows without the worth value
        d = round_dir(S, log_for(KEPT38))
        self.assertEqual(G.main(["--out", d]), 2)
        self.assertEqual(G.main(["--out", d, "--unshipped"]), 0)
        man = json.load(open(os.path.join(d, "MFO_Tuning", "MANIFEST.json")))
        self.assertIn("worth: worth.ratioCap=3.0 (NOT JOINT-GATED", man["shared_values_not_written"][0])
        self.assertEqual(man["shared_values_not_written"][1], "loot: loot.healthTarget=8")

    def test_log_shows_accepted_values_the_summary_lacks(self):
        emptied = dict(KEPT38, **{c: [] for c in T.NEW_CELLS})             # a summary that lost the 23 new classes' values
        d = round_dir(summary(CELLS38, emptied), log_for(KEPT38))           # ... while the log shows them accepted
        self.assertEqual(G.main(["--out", d]), 2)
        self.assertIsNone(self.files(d))
        self.assertEqual(G.main(["--out", d, "--accept-log-mismatch"]), 0)
        self.assertTrue(any("LOG MISMATCH ACCEPTED" in n for n in json.load(open(os.path.join(d, "MFO_Tuning", "MANIFEST.json")))["notes"]))

    def test_unfinished_search_is_refused(self):
        d = round_dir(summary(CELLS38, KEPT38, incomplete=["wizard"]), log_for(KEPT38))
        self.assertEqual(G.main(["--out", d]), 2)

    def test_a_cell_never_searched_gets_no_file_and_a_searched_empty_one_does(self):
        kept = {"thief": [], "knight": ["knight:0.8.a=1.3"]}
        d = round_dir(summary(T.CELLS15, kept, scope="thief,knight"), log_for(kept))        # a round scoped to two classes (--classes)
        self.assertEqual(G.main(["--out", d]), 0)
        got = self.files(d)
        self.assertEqual(set(got), {"thief", "knight"})
        self.assertEqual(got["thief"], [])

    def test_a_cut_off_summary_is_refused(self):
        d = tempfile.mkdtemp(dir=BASE.name)
        open(os.path.join(d, "summary.json"), "w").write('{"stages": {"classes": {"kni')
        self.assertEqual(G.main(["--out", d]), 2)


class Priority(unittest.TestCase):
    def test_the_table(self):
        self.assertEqual(set(P.ORDER), set(P.LEVELS))
        self.assertEqual(P.DEFAULT, "idle")
        self.assertEqual(P.props("idle"), ["CPUWeight=idle", "IOWeight=1"])
        self.assertEqual(P.props("low"), ["CPUWeight=20", "IOWeight=20"])
        self.assertEqual(P.props("normal"), ["CPUWeight=100", "IOWeight=100"])
        self.assertEqual(P.props("high"), ["CPUWeight=400", "IOWeight=400"])
        with self.assertRaises(ValueError):
            P.props("realtime")

    def test_remembered_without_a_running_round(self):
        d = tempfile.mkdtemp(dir=BASE.name)
        self.assertEqual(P.get(d)["level"], "idle")                         # never set: the default
        st = P.set_level(d, "low")
        self.assertEqual((st["level"], st["applied"], st["active"]), ("low", False, False))
        self.assertEqual(open(os.path.join(d, "priority")).read().strip(), "low")
        with self.assertRaises(ValueError):
            P.set_level(d, "fastest")
        self.assertEqual(P.get(d)["level"], "low")                          # a refused level changes nothing

    def test_the_runner_never_sets_nice_chrt_or_ionice_on_the_scope_road(self):
        src = open(os.path.join(HERE, "run_round.py")).read()
        self.assertNotIn('"chrt"', src)
        self.assertNotIn('"ionice"', src)
        self.assertEqual(src.count("os.nice(19)"), 1)                       # the no-systemd fallback only


class CoresAndPause(unittest.TestCase):
    """Cores (AllowedCPUs from the top) and pause (cgroup freezer). The unit is a throwaway scope of this test (a sleep), never a real round's."""

    def test_cpu_list_takes_the_top_cores(self):
        self.assertEqual(P.cpu_list(8, 16), "8-15")
        self.assertEqual(P.cpu_list(1, 16), "15")
        self.assertEqual(P.cpu_list(2, 16), "14-15")
        self.assertEqual(P.cpu_list(16, 16), "")
        self.assertEqual(P.cpu_list("all", 16), "")
        self.assertEqual(P.cores_props("all"), ["AllowedCPUs="])

    def test_parse_cores(self):
        self.assertEqual(P.parse_cores("all"), "all")
        self.assertEqual(P.parse_cores("3"), 3)
        for bad in ("0", "-1", str(P.nproc() + 1), "x", ""):
            with self.assertRaises(ValueError):
                P.parse_cores(bad)

    def test_remembered_without_a_running_round(self):
        d = tempfile.mkdtemp(dir=BASE.name)
        self.assertEqual(P.get(d)["cores"], "all")
        st = P.set_cores(d, "1")
        self.assertEqual((st["cores"], st["applied"], st["paused"]), (1, False, False))
        self.assertEqual(open(os.path.join(d, "cores")).read().strip(), "1")
        with self.assertRaises(ValueError):
            P.set_cores(d, "0")
        self.assertEqual(P.get(d)["cores"], 1)                              # a refused value changes nothing
        P.set_cores(d, "all")
        self.assertEqual(P.get(d)["cores"], "all")
        for fn in (P.pause, P.resume):
            with self.assertRaises(RuntimeError):                           # no unit: said plainly, not swallowed
                fn(d)

    def test_cli(self):
        d = tempfile.mkdtemp(dir=BASE.name)
        cli = [sys.executable, os.path.join(HERE, "priority.py"), d]
        r = subprocess.run(cli + ["--cores", "1"], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(json.loads(r.stdout)["cores"], 1)
        self.assertEqual(subprocess.run(cli + ["--cores", "99999"], capture_output=True, text=True).returncode, 2)
        self.assertEqual(subprocess.run(cli + ["--pause"], capture_output=True, text=True).returncode, 2)      # no unit
        self.assertEqual(subprocess.run(cli + ["--pause", "--resume"], capture_output=True, text=True).returncode, 2)
        self.assertEqual(subprocess.run(cli + ["low"], capture_output=True, text=True).returncode, 0)          # the old form still works
        self.assertEqual(subprocess.run(cli + ["low", "--cores", "2"], capture_output=True, text=True).returncode, 2)

    @unittest.skipUnless(P.have_systemd(), "no systemd user manager")
    def test_live_cores_pause_and_stop_of_a_paused_unit(self):
        d = tempfile.mkdtemp(dir=BASE.name)
        unit = "tunerctl-test-%d-%d.scope" % (os.getpid(), int(time.time()))
        p = subprocess.Popen(["systemd-run", "--user", "--scope", "--quiet", "--unit=" + unit, "sleep", "600"])
        try:
            for _ in range(50):
                if P.unit_active(unit):
                    break
                time.sleep(0.1)
            open(os.path.join(d, "unit"), "w").write(unit + "\n")
            n = P.nproc()
            st = P.set_cores(d, "1")
            self.assertTrue(st["applied"])
            self.assertEqual(st["live"]["AllowedCPUs"], str(n - 1))
            self.assertEqual(st["live"]["EffectiveCPUs"], str(n - 1))
            st = P.set_cores(d, "all")
            self.assertEqual(st["live"]["AllowedCPUs"], "")
            st = P.pause(d)
            self.assertTrue(st["paused"])
            self.assertEqual(P.freezer_state(unit), "frozen")
            r = subprocess.run(["systemctl", "--user", "stop", unit], capture_output=True, text=True, timeout=30)
            self.assertNotEqual(r.returncode, 0)                            # systemd refuses to stop a frozen unit: that is why thaw() exists
            self.assertTrue(P.thaw(unit))
            self.assertFalse(P.thaw(unit))                                  # already running: nothing to do
            self.assertFalse(P.get(d)["paused"])
            P.pause(d)
            self.assertFalse(P.resume(d)["paused"])
        finally:
            subprocess.run(["systemctl", "--user", "thaw", unit], capture_output=True)
            subprocess.run(["systemctl", "--user", "stop", unit], capture_output=True)
            p.wait(timeout=20)

    def test_cpu_list_from_a_launch_set(self):
        self.assertEqual(P.cpu_list(2, [0, 1, 2, 3, 4, 5, 6, 7]), "6-7")
        self.assertEqual(P.cpu_list(3, [0, 2, 3, 6, 7]), "3,6-7")
        self.assertEqual(P.cpu_list(8, list(range(8))), "")
        self.assertEqual(P.parse_ranges("0,2-3"), [0, 2, 3])
        self.assertEqual(P.fmt_ranges([0, 2, 3]), "0,2-3")
        d = tempfile.mkdtemp(dir=BASE.name)
        self.assertEqual(P.nproc(d), os.cpu_count())                        # no launch_cpus file: every CPU
        open(os.path.join(d, "launch_cpus"), "w").write("0-3\n")
        self.assertEqual((P.nproc(d), P.cores_props(2, d), P.get(d)["nproc"]), (4, ["AllowedCPUs=2-3"], 4))
        with self.assertRaises(ValueError):
            P.set_cores(d, "5")
        P.record_launch_cpus(d)
        self.assertEqual(P.launch_cpus(d), sorted(os.sched_getaffinity(0)))

    def test_cli_cores_without_a_value_prints_usage(self):
        d = tempfile.mkdtemp(dir=BASE.name)
        r = subprocess.run([sys.executable, os.path.join(HERE, "priority.py"), d, "--cores", "--pause"], capture_output=True, text=True)
        self.assertEqual(r.returncode, 2)
        self.assertNotIn("Traceback", r.stderr)
        self.assertIn("usage", r.stdout)

    @unittest.skipUnless(P.have_systemd() and (os.cpu_count() or 1) >= 4, "no systemd user manager / fewer than 4 CPUs")
    def test_live_changes_while_paused_apply_on_resume_and_taskset_launch(self):
        d = tempfile.mkdtemp(dir=BASE.name)
        unit = "tunerctl-test2-%d-%d.scope" % (os.getpid(), int(time.time()))
        open(os.path.join(d, "launch_cpus"), "w").write("0-3\n")
        p = subprocess.Popen(["taskset", "-c", "0-3", "systemd-run", "--user", "--scope", "--quiet", "--unit=" + unit, "sleep", "600"])
        try:
            for _ in range(50):
                if P.unit_active(unit):
                    break
                time.sleep(0.1)
            open(os.path.join(d, "unit"), "w").write(unit + "\n")
            st = P.set_cores(d, "2")                                         # F2: top 2 OF the launch set, exactly 2 cores
            self.assertEqual(st["live"]["AllowedCPUs"], "2-3")
            self.assertEqual(os.sched_getaffinity(p.pid), {2, 3})
            self.assertEqual(st["nproc"], 4)
            P.set_cores(d, "all")
            self.assertEqual(os.sched_getaffinity(p.pid), {0, 1, 2, 3})
            P.pause(d)                                                       # F1: a change while frozen is remembered, reported as pending, applied on resume
            st = P.set_cores(d, "1")
            self.assertEqual((st["applied"], st["pending_resume"]), (False, True))
            st = P.set_level(d, "low")
            self.assertEqual((st["applied"], st["pending_resume"]), (False, True))
            st = P.resume(d)
            self.assertFalse(st["paused"])
            self.assertEqual(st["live"]["EffectiveCPUs"], "3")
            self.assertEqual(st["live"]["CPUWeight"], "20")
            self.assertEqual(os.sched_getaffinity(p.pid), {3})
        finally:
            subprocess.run(["systemctl", "--user", "thaw", unit], capture_output=True)
            subprocess.run(["systemctl", "--user", "stop", unit], capture_output=True)
            p.wait(timeout=20)

    def test_watch_shows_paused_never_stalled(self):
        import watch as W
        d = tempfile.mkdtemp(dir=BASE.name)
        open(os.path.join(d, "progress.log"), "w").write("2026-01-01 00:00:00  START\n")
        os.utime(os.path.join(d, "progress.log"), (1, 1))
        json.dump({"state": "running"}, open(os.path.join(d, "round-status.json"), "w"))
        fake = {"level": "idle", "cores": 4, "nproc": 16, "paused": True, "unit": "u.scope", "active": True,
                "live": {"CPUWeight": "idle", "IOWeight": "1", "FreezerState": "frozen", "EffectiveCPUs": "12-15"}, "can_change": True}
        real = W.P.get
        W.P.get = lambda out: fake
        try:
            text, _ = W.look(d, 45)
            self.assertIn("PAUSED", text)
            self.assertNotIn("STALLED", text)
            fake["paused"] = False
            text, _ = W.look(d, 45)
            self.assertIn("STALLED", text)
        finally:
            W.P.get = real

    def test_the_runner_applies_the_remembered_cores_and_thaws_before_stopping(self):
        src = open(os.path.join(HERE, "run_round.py")).read()
        self.assertIn("P.cores_props(P.read_cores(out), out)", src)
        self.assertLess(src.index("P.thaw(unit)"), src.index('["systemctl", "--user", "stop", unit]'))


class Runner(unittest.TestCase):
    def test_split_args(self):
        self.assertEqual(R.split_args(["--out", "x", "--priority", "low", "--", "--cells", "all"]), (["--out", "x", "--priority", "low"], ["--cells", "all"]))
        self.assertEqual(R.split_args(["--out", "x", "--smoke", "--classes", "thief"]), (["--out", "x"], ["--smoke", "--classes", "thief"]))

    def test_unit_name_is_safe_and_per_path(self):
        a, b = R.unit_name("/x/round 3 (new)"), R.unit_name("/y/round 3 (new)")
        self.assertRegex(a, r"^mfo-tune-[A-Za-z0-9_.-]+-[0-9a-f]{6}\.scope$")
        self.assertNotEqual(a, b)

    def test_cache_tail(self):
        d = tempfile.mkdtemp(dir=BASE.name)
        p = os.path.join(d, "cache.jsonl")
        open(p, "w").write('{"k": "a", "s": 1, "v": [1, 0, 0]}\n{"k": "a", "s": 2, "v": [1')
        R.fix_cache_tail(d)
        self.assertTrue(open(p).read().endswith("[1\n"))
        R.fix_cache_tail(d)
        self.assertEqual(open(p).read().count("\n"), 2)

    def fake_round(self, body="import time\ntime.sleep(60)\n"):
        """A round directory and a stand-in simulator binary. The driver is replaced by a script through MFO_LIVE_TEST_DRIVER."""
        out = tempfile.mkdtemp(dir=BASE.name)
        binary = os.path.join(out, "fake-sim")
        open(binary, "w").write("#!/bin/sh\nexit 0\n")
        os.chmod(binary, 0o755)
        drv = os.path.join(out, "fake-driver.py")
        open(drv, "w").write(body)
        env = dict(os.environ, MFO_LIVE_TEST_DRIVER=drv)
        cmd = [sys.executable, os.path.join(HERE, "run_round.py"), "--out", out, "--bin", binary, "--no-generate", "--", "--cells", "all"]
        return out, binary, env, cmd

    def wait_state(self, out, state, secs=30):
        end = time.time() + secs
        while time.time() < end:
            try:
                if json.load(open(os.path.join(out, "round-status.json"))).get("state") == state:
                    return True
            except (OSError, ValueError):
                pass
            time.sleep(0.2)
        return False

    def test_a_second_runner_changes_nothing_and_cannot_stop_the_first(self):
        out, binary, env, cmd = self.fake_round()
        first = subprocess.Popen(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        try:
            self.assertTrue(self.wait_state(out, "running"))
            before = {f: open(os.path.join(out, f)).read() for f in ("round-status.json", "round.json", "unit", "priority")}
            second = subprocess.run(cmd[:-2] + ["--cells", "15", "--new-args"], env=env, capture_output=True, text=True)   # other arguments, and it says it means them
            self.assertEqual(second.returncode, 3)
            self.assertIn("another run_round.py holds this round", second.stderr)
            self.assertEqual(before, {f: open(os.path.join(out, f)).read() for f in before})   # the loser wrote nothing
            self.assertIsNone(first.poll())                                                    # ... and stopped nobody
            self.assertEqual(json.load(open(os.path.join(out, "round.json")))["driver_args"], ["--cells", "all"])
        finally:
            first.send_signal(signal.SIGTERM)
            self.assertEqual(first.wait(timeout=30), 128 + signal.SIGTERM)
        self.assertEqual(json.load(open(os.path.join(out, "round-status.json")))["state"], "stopped")

    def test_a_stop_from_outside_is_recorded_as_stopped(self):
        out, binary, env, cmd = self.fake_round()
        p = subprocess.Popen(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.assertTrue(self.wait_state(out, "running"))
        unit = P.unit_of(out)
        if unit and unit != "none":
            self.assertEqual(subprocess.run(["systemctl", "--user", "stop", unit], capture_output=True).returncode, 0)
        else:   # no systemd user manager: a kill of the driver is the outside stop
            os.kill(json.load(open(os.path.join(out, "round-status.json")))["pid"], signal.SIGTERM)
        self.assertEqual(p.wait(timeout=30), 128 + signal.SIGTERM)
        st = json.load(open(os.path.join(out, "round-status.json")))
        self.assertEqual(st["state"], "stopped")
        self.assertIn("outside", st["stopped_by"])

    @unittest.skipUnless(P.have_systemd(), "no systemd user manager")
    def test_a_paused_round_can_be_stopped_and_resumed_with_its_cores(self):
        out, binary, env, cmd = self.fake_round()
        open(os.path.join(out, "cores"), "w").write("2\n")
        p = subprocess.Popen(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        try:
            self.assertTrue(self.wait_state(out, "running"))
            unit = P.unit_of(out)
            for _ in range(50):
                if P.unit_active(unit):
                    break
                time.sleep(0.1)
            self.assertEqual(P.get(out)["live"]["AllowedCPUs"], P.cpu_list(2))            # the remembered cores were applied at start
            self.assertTrue(P.pause(out)["paused"])
            p.send_signal(signal.SIGTERM)                                                  # stop while paused
            self.assertEqual(p.wait(timeout=30), 128 + signal.SIGTERM)
        finally:
            if p.poll() is None:
                P.thaw(P.unit_of(out))
                p.kill()
        self.assertEqual(json.load(open(os.path.join(out, "round-status.json")))["state"], "stopped")
        self.assertFalse(P.unit_active(P.unit_of(out)))

    def test_the_original_arguments_and_the_binary_are_kept_and_compared(self):
        out, binary, env, cmd = self.fake_round("import sys\nsys.exit(0)\n")
        self.assertEqual(subprocess.run(cmd, env=env, capture_output=True).returncode, 0)
        rec = json.load(open(os.path.join(out, "round.json")))
        self.assertEqual(rec["driver_args"], ["--cells", "all"])
        sha0 = rec["bin_sha"]
        r = subprocess.run(cmd[:-2] + ["--cells", "15"], env=env, capture_output=True, text=True)            # other arguments: refused
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("other driver arguments", r.stderr)
        self.assertEqual(subprocess.run(cmd[:-3] + ["--new-args", "--", "--cells", "15"], env=env, capture_output=True).returncode, 0)
        rec = json.load(open(os.path.join(out, "round.json")))
        self.assertEqual(rec["driver_args"], ["--cells", "all"])                                             # the ORIGINAL arguments stay
        self.assertEqual(rec["history"][-1]["driver_args"], ["--cells", "15"])
        # backlog (sim v4 slice 1, SEV-4): the accepted arguments are the ones in force. The same command resumes WITHOUT --new-args (it was refused,
        # because the comparison was against the original for ever), adds no history row, and the original command now needs the flag.
        n_hist = len(rec["history"])
        self.assertEqual(subprocess.run(cmd[:-2] + ["--cells", "15"], env=env, capture_output=True).returncode, 0)
        rec = json.load(open(os.path.join(out, "round.json")))
        self.assertEqual((rec["driver_args"], rec["driver_args_now"], len(rec["history"])), (["--cells", "all"], ["--cells", "15"], n_hist))
        r = subprocess.run(cmd, env=env, capture_output=True, text=True)                                     # back to the original: another change, refused
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("other driver arguments", r.stderr)
        self.assertEqual(subprocess.run(cmd[:-3] + ["--new-args", "--", "--cells", "all"], env=env, capture_output=True).returncode, 0)
        open(binary, "a").write("# rebuilt\n")                                                              # another simulator binary
        r = subprocess.run(cmd, env=env, capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("another simulator binary", r.stderr)
        self.assertEqual(subprocess.run(cmd[:-3] + ["--new-bin", "--", "--cells", "all"], env=env, capture_output=True).returncode, 0)
        rec = json.load(open(os.path.join(out, "round.json")))
        self.assertEqual(rec["bin_sha"], sha0)
        self.assertNotEqual(rec["bin_sha_now"], sha0)

    def test_runner_args_are_recorded_and_survive_a_resume(self):
        out, binary, env, cmd = self.fake_round("import sys\nsys.exit(0)\n")
        self.assertEqual(subprocess.run(cmd[:-3] + ["--priority", "low", "--", "--cells", "all"], env=env, capture_output=True).returncode, 0)
        rec = json.load(open(os.path.join(out, "round.json")))
        want = ["--out", out, "--bin", binary, "--no-generate"]
        self.assertEqual((rec["runner_args"], rec["runner_driver_args"]), (want, ["--cells", "all"]))      # --priority is one-shot: not recorded
        r = subprocess.run(cmd[:-3] + ["--label", "other", "--", "--cells", "all"], env=env, capture_output=True, text=True)
        self.assertEqual(r.returncode, 0)
        self.assertEqual(json.load(open(os.path.join(out, "round.json")))["runner_args"], want)             # first-recorded kept
        self.assertIn("runner arguments differ", r.stdout + r.stderr)
        rec = json.load(open(os.path.join(out, "round.json")))                                              # an older round.json gets only those keys
        del rec["runner_args"], rec["runner_driver_args"]
        json.dump(rec, open(os.path.join(out, "round.json"), "w"))
        self.assertEqual(subprocess.run(cmd, env=env, capture_output=True).returncode, 0)
        rec2 = json.load(open(os.path.join(out, "round.json")))
        self.assertEqual(rec2["runner_args"], want)
        self.assertEqual(rec2["driver_args"], ["--cells", "all"])
        self.assertEqual(rec2["runner_cwd"], os.getcwd())

    def test_new_args_updates_the_recorded_user_driver_args(self):
        out, binary, env, cmd = self.fake_round("import sys\nsys.exit(0)\n")
        self.assertEqual(subprocess.run(cmd, env=env, capture_output=True).returncode, 0)
        rec = json.load(open(os.path.join(out, "round.json")))
        self.assertEqual(rec["runner_cwd"], os.getcwd())
        self.assertEqual(rec["runner_driver_args"], ["--cells", "all"])
        r = subprocess.run(cmd[:-2] + ["--cells", "one"], env=env, capture_output=True)        # other arguments, no --new-args: refused
        self.assertNotEqual(r.returncode, 0)
        self.assertEqual(subprocess.run(cmd[:-3] + ["--new-args", "--", "--cells", "one"], env=env, capture_output=True).returncode, 0)
        rec = json.load(open(os.path.join(out, "round.json")))
        self.assertEqual((rec["driver_args_now"], rec["runner_driver_args_now"], rec["runner_driver_args"]), (["--cells", "one"], ["--cells", "one"], ["--cells", "all"]))
        self.assertEqual(subprocess.run(cmd[:-3] + ["--", "--cells", "one"], env=env, capture_output=True).returncode, 0)   # resumes without the flag

    @unittest.skipUnless(os.environ.get("SIM_BIN"), "set SIM_BIN=<built simulator> for the stop / resume proof")
    def test_stop_and_resume_equals_an_uninterrupted_round(self):
        args = ["--", "--smoke", "--worlds", "builtin", "--stages", "prep,classes,joint,recalib,summary", "--classes", "thief", "--jobs", str(min(8, os.cpu_count() or 2)), "--no-emit-runs"]
        run = lambda out: [sys.executable, os.path.join(HERE, "run_round.py"), "--out", out, "--bin", os.environ["SIM_BIN"], "--smoke-ok"] + args + ["--store", out + ".sqlite"]   # a store of its own: b may not be served from a's
        a, b = tempfile.mkdtemp(dir=BASE.name), tempfile.mkdtemp(dir=BASE.name)
        self.assertEqual(subprocess.run(run(a), capture_output=True).returncode, 0)
        p = subprocess.Popen(run(b), stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        deadline = time.time() + 120
        sys.path.insert(0, os.path.dirname(HERE))
        import store as S

        def lines():
            try:
                return S.Store(b + ".sqlite").counts()["rows"] if os.path.exists(b + ".sqlite") else 0
            except Exception:   # the driver holds a write: read again next time
                return 0
        while time.time() < deadline and lines() < 300:
            time.sleep(0.5)                                                  # stop it INSIDE the classes stage, with results on disk
        p.send_signal(signal.SIGTERM)
        self.assertEqual(p.wait(timeout=60), 128 + signal.SIGTERM)
        self.assertEqual(json.load(open(os.path.join(b, "round-status.json")))["state"], "stopped")
        self.assertFalse(P.unit_active(P.unit_of(b)))                       # no simulator of the round is left running
        n_stop = lines()
        self.assertEqual(subprocess.run(run(b), capture_output=True).returncode, 0)   # THE SAME COMMAND
        self.assertEqual(P.get(b)["level"], "idle")

        def norm(d):
            s = json.load(open(os.path.join(d, "summary.json")))
            s.pop("cache_stats", None)                                       # this invocation's cache hits and wall time
            s["config"].pop("bin", None)                                     # the wrapper's path is inside --out
            s["config"].pop("store", None)                                   # each run has a store of its own here
            return s
        self.assertEqual(norm(a), norm(b))
        self.assertGreater(n_stop, 100)
        self.assertEqual(G.parse_file(os.path.join(a, "MFO_Tuning", "thief.txt")), G.parse_file(os.path.join(b, "MFO_Tuning", "thief.txt")))
        last = [ln for ln in open(os.path.join(b, "progress.log")) if "STAGE classes done" in ln][-1]
        self.assertNotIn(" 0 of them served from the cache", last)           # the resume reused what the stopped run finished


class LiveRound(unittest.TestCase):   # CA-1: run_round.py --round <manifest>: the delta onto the live table, gated in THIS round (marth 12-15)
    def setUp(self):
        self.lt = R.livetab()
        self.man = R.load_manifest("worth")

    def S(self, sets=("worth.ratioCap=3.0",), table=(), joint="PASS", oracle=True, live=True, loot=None, revalidate=None, smoke=False):
        S = {"config": {"smoke": smoke, "bin_sha": "b" * 16, "ship": {"mode": "game", "set": "", "hash": "h"}}, "stages": {"joint": {"verdict": joint, "oracle": {"ok": bool(oracle)}}}, "ship": {"table": list(table), "sets": list(sets), "joint": joint}}
        if live:
            S["live"] = {"sha": "a" * 16, "oracle_gate": oracle, "revalidate": revalidate is not None}
        if revalidate is not None:
            S["ship"]["revalidate"] = {"verdict": revalidate, "failing_cells": ["mage"] if revalidate != "PASS" else []}
        if loot is not None:
            S["stages"]["loot"] = {"kept": loot[0], "complete": True}
            S["stages"]["loot_world"] = {"rejected": loot[1]} if loot[1] else {}
        return S

    def test_every_manifest_is_well_formed_and_combat_rounds_carry_the_oracle_gate(self):
        names = sorted(f[:-5] for f in os.listdir(R.ROUNDS_DIR) if f.endswith(".json"))
        self.assertEqual(names, ["base-off", "globals", "loot", "revalidate", "worth"])
        for n in names:
            m = R.load_manifest(n)
            self.assertEqual(m["name"], n)
            for need in m["needs"]:
                self.assertIn(need, names)
            if set(m["ships"]) - {"looting"} or n == "revalidate":   # a combat file (or the whole table): the oracle gate, marth 12-15
                self.assertIn("--oracle-gate", m["driver_args"], n)
            self.assertIn("--followup", m["driver_args"])
            self.assertEqual(R.ship_mode(m["driver_args"]), "game", n)   # MFO-B1103
        self.assertIn("--revalidate", R.load_manifest("revalidate")["driver_args"])
        self.assertTrue(R.load_manifest("base-off").get("blocked") and R.load_manifest("globals").get("blocked"))

    def test_the_delta_is_what_the_joint_passed_plus_a_kept_loot_table(self):
        self.assertEqual(R.round_delta(self.S(), self.man, self.lt), (["worth.ratioCap=3.0"], "joint: PASS"))
        loot = R.load_manifest("loot")
        self.assertEqual(R.round_delta(self.S(sets=(), loot=(["loot.gold=0.5"], None)), loot, self.lt)[0], ["loot.gold=0.5"])
        self.assertEqual(R.round_delta(self.S(loot=(["loot.gold=0.5"], "gold fence")), self.man, self.lt)[0], ["worth.ratioCap=3.0"])   # a rejected loot table never ships; the combat value does
        self.assertEqual(R.round_delta(self.S(), self.man, self.lt), R.round_delta(self.S(), self.man, self.lt))   # deterministic

    def test_what_may_not_ship_is_refused(self):
        no_line = self.S()
        no_line["stages"]["joint"].pop("oracle")
        for S, why in ((self.S(live=False), "without --live"), (self.S(oracle=False), "without --oracle-gate"), (no_line, "no passing oracle line"),
                       (self.S(sets=("t.momentum=1.1",)), "shared.txt"), (self.S(table=("mage:0.9.w=0.4",)), "mage.txt"),
                       (self.S(sets=(), loot=(["loot.gold=0.5"], None)), "looting.txt")):   # the worth round ships potions.txt only
            with self.assertRaises(R.Refused) as e:
                R.round_delta(S, self.man, self.lt)
            self.assertIn(why, str(e.exception))
        with self.assertRaises(self.lt.Refused):
            R.round_delta(self.S(sets=("worth.ratioCap=3;x",)), self.man, self.lt)

    def test_a_manifest_names_its_mode_and_only_that_mode_ships(self):   # MFO-B1103
        src = json.load(open(os.path.join(R.ROUNDS_DIR, "worth.json")))
        d, keep = tempfile.mkdtemp(dir=BASE.name), R.ROUNDS_DIR
        try:
            R.ROUNDS_DIR = d
            for args, ok in ((src["driver_args"], True), ([x for x in src["driver_args"] if x not in ("--ship", "game")], False),
                             (["legacy" if x == "game" else x for x in src["driver_args"]], False), (src["driver_args"] + ["--ship=target"], False)):
                json.dump(dict(src, driver_args=args), open(os.path.join(d, "x.json"), "w"))
                if ok:
                    self.assertEqual(R.load_manifest("x")["name"], "worth")
                else:
                    with self.assertRaises(SystemExit) as e:
                        R.load_manifest("x")
                    self.assertIn("B1103", str(e.exception))
        finally:
            R.ROUNDS_DIR = keep
        for ship, why in (({"mode": "legacy"}, "legacy"), ({"mode": "target"}, "target"), (None, "legacy")):   # None: a summary from before the ship table
            S = self.S()
            S["config"]["ship"] = ship
            with self.assertRaises(R.Refused) as e:
                R.round_delta(S, self.man, self.lt)
            self.assertIn("--ship " + why, str(e.exception))

    def test_a_round_that_moved_a_switch_or_ran_over_a_moved_tree_is_a_report(self):   # review EQ-4 F4
        rec = {"mode": "game", "set": "", "hash": "h", "accepted": []}
        rv = R.load_manifest("revalidate")
        for ship, why in ((dict(rec, set="guardBreak=off"), "--ship-set guardBreak=off"), (dict(rec, accepted=["posture moved"]), "--ship-accept; posture moved")):
            for S, man in ((self.S(), self.man), (self.S(sets=(), revalidate="PASS"), rv)):   # a revalidation of another game records nothing either
                S["config"]["ship"] = rec
                R.round_delta(S, man, self.lt)
                S["config"]["ship"] = ship
                with self.assertRaises(R.Refused) as e:
                    R.round_delta(S, man, self.lt)
                self.assertIn(why, str(e.exception))

    def test_planted_rounds_of_another_game_leave_the_live_table_alone(self):   # MFO-B1103 and review EQ-4 F4, through the whole of run_round.py
        d = tempfile.mkdtemp(dir=BASE.name)
        table = os.path.join(d, "live", "table.json")
        os.makedirs(os.path.dirname(table))
        self.lt._write(table, self.lt.empty())
        was = open(table, "rb").read()
        for ship, args, rc, why in (({"mode": "legacy"}, [], 2, "--ship legacy"), ({"mode": "target"}, [], 2, "--ship target"), ({"mode": "game", "set": "guardBreak=off"}, ["--ship-set", "guardBreak=off"], 2, "--ship-set guardBreak=off"),
                                    ({"mode": "game", "set": "", "accepted": ["x moved"]}, ["--ship-accept", "h"], 2, "--ship-accept"), ({"mode": "game"}, ["--ship", "legacy"], 1, "--ship legacy after the manifest's"),
                                    ({"mode": "game", "set": "", "accepted": []}, [], 0, "SHIPPED 1 value")):   # the last one is the same round of the shipped game: it does ship
            out, cmd, env = self.fake(table, ["worth.ratioCap=3.0"], ship)
            r = subprocess.run(cmd + ["--ignore-needs"] + (["--"] + args if args else []), env=env, capture_output=True, text=True)
            self.assertEqual(r.returncode, rc, r.stdout + r.stderr)
            self.assertIn(why, r.stdout + r.stderr)
            self.assertEqual(open(table, "rb").read() == was, rc != 0, ship)
            self.assertEqual("A REPORT ONLY" in r.stdout, bool(args) and rc == 2)

    def test_a_refusal_that_no_row_may_be_picked_by_says_so(self):   # MFO-B1252
        rv = R.load_manifest("revalidate")
        S = self.S(sets=(), revalidate="behaviour check: FAIL: mage against pick-weakest -1.50 (se 0.01)")
        S["ship"]["revalidate"].update(failing_cells=[], whole_table=True)
        with self.assertRaises(R.Refused) as e:
            R.round_delta(S, rv, self.lt)
        why = str(e.exception)
        self.assertTrue(why.startswith("REVALIDATION FAILED ("), why)   # ship_round's exit code reads it
        self.assertIn("The WHOLE live table is refused", why)
        self.assertIn("Pick NO rows", why)
        self.assertNotIn("Take their rows out", why)
        with self.assertRaises(R.Refused) as e:
            R.round_delta(self.S(sets=(), revalidate="FAIL"), rv, self.lt)
        self.assertIn("Failing cells: mage. Take their rows out", str(e.exception))

    def test_a_passed_joint_that_a_later_check_refused_is_refused(self):   # MFO-B1255
        why = "behaviour check: FAIL: knight against pick-spread -1.00 (se 0.01)"
        rv = R.load_manifest("revalidate")
        for S, man in ((self.S(sets=()), self.man), (self.S(sets=(), revalidate="PASS"), rv)):
            S["ship"]["needs_joint_rerun"] = why
            with self.assertRaises(R.Refused) as e:
                R.round_delta(S, man, self.lt)
            self.assertIn("did not pass its checks (%s)" % why, str(e.exception))
        S = self.S(sets=(), joint="no accepted value: nothing to gate")   # an honest round that found nothing: needs_joint_rerun says the joint gated nothing
        S["ship"]["needs_joint_rerun"] = "joint gate: no accepted value: nothing to gate"
        self.assertEqual(R.round_delta(S, self.man, self.lt), ([], "joint: no accepted value: nothing to gate"))
        S = self.S(sets=())
        S["ship"]["needs_joint_rerun"] = ""
        self.assertEqual(R.round_delta(S, self.man, self.lt), ([], "joint: PASS"))

    def test_a_refused_round_leaves_no_history_and_is_marked_refused(self):   # MFO-B1255, through the whole of run_round.py
        d = tempfile.mkdtemp(dir=BASE.name)
        table = os.path.join(d, "live", "table.json")
        os.makedirs(os.path.dirname(table))
        self.lt._write(table, self.lt.empty())
        was = open(table, "rb").read()
        out, cmd, env = self.fake(table, [], need="behaviour check: FAIL: x")
        r = subprocess.run(cmd + ["--ignore-needs"], env=env, capture_output=True, text=True)
        self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
        self.assertIn("NOTHING SHIPPED: the joint gate passed but the round did not pass its checks (behaviour check: FAIL: x)", r.stdout)
        self.assertEqual(open(table, "rb").read(), was)
        self.assertEqual(json.load(open(os.path.join(out, "round-status.json")))["state"], "refused")

    def blank_table(self):
        d = tempfile.mkdtemp(dir=BASE.name)
        table = os.path.join(d, "live", "table.json")
        os.makedirs(os.path.dirname(table))
        self.lt._write(table, self.lt.empty())
        return table

    def ran(self, out_cmd_env, *extra):
        out, cmd, env = out_cmd_env
        r = subprocess.run(cmd + list(extra), env=env, capture_output=True, text=True)
        return r, json.load(open(os.path.join(out, "round-status.json")))["state"] if os.path.exists(os.path.join(out, "round-status.json")) else ""

    def test_a_failed_joint_and_a_rejected_loot_table_are_not_recorded(self):   # MFO-B1271, MFO-B1272
        for kw, why in ((dict(joint="FAIL: knight/shipped worse"), "the joint gate failed (FAIL: knight/shipped worse)"),
                        (dict(joint="not run", loot="crime", name="loot"), "the looting table was rejected by its final checks (crime)")):
            table = self.blank_table()
            was = open(table, "rb").read()
            r, state = self.ran(self.fake(table, [], **kw), "--ignore-needs")
            self.assertEqual((r.returncode, state), (2, "refused"), r.stdout + r.stderr)
            self.assertIn("NOTHING SHIPPED: " + why, r.stdout)
            self.assertEqual(open(table, "rb").read(), was)

    def test_an_empty_round_and_a_looting_round_without_a_joint_are_recorded(self):
        for kw, name in ((dict(joint="no accepted value: nothing to gate", need="joint gate: no accepted value: nothing to gate"), "worth"),
                         (dict(joint="not run", need="joint gate: not run", name="loot"), "loot")):
            table = self.blank_table()
            r, state = self.ran(self.fake(table, [], **kw), "--ignore-needs")
            self.assertEqual((r.returncode, state), (0, "done"), r.stdout + r.stderr)
            self.assertEqual(self.lt.ran_rounds(self.lt.load(table)), {name})

    def test_a_history_entry_of_a_failed_round_does_not_meet_needs(self):   # MFO-B1271: a table from before
        table = self.blank_table()
        sha = self.lt.sha(self.lt.load(table))
        self.lt.apply(table, "revalidate", "revalidate@old", [], sha, {"verdict": "joint: FAIL: knight/shipped worse"})
        r, _ = self.ran(self.fake(table, []))
        self.assertIn("needs revalidate", r.stderr)
        self.assertNotEqual(r.returncode, 0)
        self.lt.apply(table, "revalidate", "revalidate@new", [], sha, {"verdict": "revalidate PASS"})
        r, state = self.ran(self.fake(table, []))
        self.assertEqual((r.returncode, state), (0, "done"), r.stdout + r.stderr)

    def test_a_revalidation_with_no_named_cell_says_pick_no_rows(self):   # MFO-B1270
        S = self.S(sets=(), revalidate="behaviour check: not run")
        S["ship"]["revalidate"]["failing_cells"] = []
        with self.assertRaises(R.Refused) as e:
            R.round_delta(S, R.load_manifest("revalidate"), self.lt)
        why = str(e.exception)
        self.assertTrue(why.startswith("REVALIDATION FAILED (behaviour check: not run)"), why)
        self.assertIn("pick NO rows", why)
        self.assertNotIn("Take their rows out", why)

    def test_a_revalidation_records_only_a_pass(self):
        rv = R.load_manifest("revalidate")
        self.assertEqual(R.round_delta(self.S(sets=(), revalidate="PASS"), rv, self.lt), ([], "revalidate PASS"))
        with self.assertRaises(R.Refused) as e:
            R.round_delta(self.S(sets=(), revalidate="FAIL: mage/g3 worse"), rv, self.lt)
        self.assertIn("mage", str(e.exception))
        self.assertIn("table.py remove", str(e.exception))
        self.assertIn("NEW --out", str(e.exception))
        for S in (self.S(sets=(), revalidate="PASS", oracle=False), self.S(sets=(), revalidate="PASS")):   # review F7: a PASS needs the oracle line
            if S["live"]["oracle_gate"]:
                S["stages"]["joint"]["oracle"]["ok"] = False
            with self.assertRaises(R.Refused) as e:
                R.round_delta(S, rv, self.lt)
            self.assertIn("oracle line", str(e.exception))

    def test_a_round_with_open_decisions_never_ships(self):   # review F3 (+ F13 c)
        S = self.S()
        S["open_decisions"] = [{"what": "loot table loses value with gold left out", "evidence": "gold fence"}]
        with self.assertRaises(R.Refused) as e:
            R.round_delta(S, self.man, self.lt)
        self.assertIn("OPEN DECISION", str(e.exception))
        S["open_decisions"] = []
        self.assertEqual(R.round_delta(S, self.man, self.lt)[0], ["worth.ratioCap=3.0"])

    def test_the_oracle_gate_reaches_ship_state_round_delta_and_the_history_end_to_end(self):   # review F13 (a), F5 ratchet
        keep = {k: getattr(T, k) for k in ("A", "CFG", "gap_runs", "LIVE", "LIVE_LOOT")}
        ksum = json.loads(json.dumps(T.SUMMARY))
        d = tempfile.mkdtemp(dir=BASE.name)
        table = os.path.join(d, "live", "table.json")
        src = os.path.join(d, "src")
        os.makedirs(src)
        open(os.path.join(src, "potions.txt"), "w").write("worth.ratioCap=4.0\n")
        t0 = self.lt.seed(table, src)
        rise = {}

        def runs(tasks):
            out = []
            for w, c, t, sd, so, hold, ts in tasks:
                b = bool(t) or bool(ts)
                out.append({"fights": [(sd, j, "nat", 50.0 + j, 55.0 + j + 0.3 * (sd % 3) + (rise.get(c, 0.0) * (1 + 0.1 * j) if b else 0.0)) for j in range(4)],
                            "sit": {}, "gen": {}, "dec": 0, "shape": (80.0, 80.0, 90.0, "OK")})   # sim batch T2: gap_parse's SHAPE line (the oracle gate reads it)
            return out
        try:
            for mage_rise, ships in ((0.0, True), (1.0, False)):
                rise["mage"] = mage_rise
                T.gap_runs, T.CFG = runs, dict(T.FULL, follow_seeds=4)
                T.A = types.SimpleNamespace(worlds=["builtin", "Vanilla"], out=tempfile.mkdtemp(dir=d), live=table, revalidate=False, oracle_gate=True, loot_places="", world="v4")
                T.load_live(T.A)
                T.shipcfg.STATE["mode"] = "game"
                T.SUMMARY.clear()
                T.SUMMARY.update({"open_decisions": [], "auto_decisions": [], "withheld": [], "stages": {"worth": {"kept": ["worth.ratioCap=3.0"]}}})
                og = T.oracle_gate_check([], [], ["melee", "mage"], None, "worth.ratioCap=3.0")   # what stage_joint calls, the base = the live table (the wrapper)
                fails = [] if og["ok"] else ["oracle gate: " + og["why"]]
                T.SUMMARY["stages"]["joint"] = {"table": T.final_curves(), "sets": T.final_sets(), "oracle": og, "verdict": "PASS" if not fails else "FAIL: " + "; ".join(fails)}
                T.SUMMARY["ship"] = T.ship_state()
                T.SUMMARY["live"] = {"identity": T.live_identity(), "sha": self.lt.sha(T.LIVE), "revalidate": False, "oracle_gate": True}
                T.SUMMARY["config"] = {"ship": {"mode": T.shipcfg.STATE["mode"]}}
                S = json.loads(json.dumps(T.SUMMARY))                    # the summary.json shape
                self.assertEqual(S["live"]["identity"], self.lt.sha(self.lt.load(table)) + ":oracle-gate")
                if not ships:   # MFO-B1271: the failed joint is refused, so its oracle line is read off the summary only
                    with self.assertRaises(R.Refused) as e:
                        R.round_delta(S, self.man, self.lt)
                    self.assertIn("the joint gate failed (FAIL: oracle gate", str(e.exception))
                delta, verdict = R.round_delta(S, self.man, self.lt) if ships else ([], None)
                rec = R.round_record(S, delta)
                if ships:
                    self.assertEqual((delta, verdict), (["worth.ratioCap=3.0"], "joint: PASS"))
                    self.assertEqual(rec["after_arm"], "table")
                    t1 = self.lt.apply(table, "worth", "worth@e2e", delta, S["live"]["sha"], {}, oracle_gap=rec)
                    h = t1["history"][-1]
                    self.assertEqual(h["oracle_gap"]["after"]["pooled"][0], 5.3)   # the fake's gap level, pooled over the cells (a record)
                    self.assertEqual(sorted(h["oracle_gap"]["after"]["cells"]), ["mage", "melee"])
                    self.assertEqual((h["oracle_gap"]["shape"]["mage"]["table"]["verdict"], h["oracle_gap"]["shape"]["mage"]["table"]["shape_i"], h["oracle_gap"]["shape_bad"]),
                                     ("OK", 90.0, []))   # review F8: the shape verdicts ride the round's history entry
                else:
                    self.assertEqual((S["ship"]["sets"], delta), ([], []))    # a widened gap: ship_state empties the delta
                    self.assertIn("mage", S["stages"]["joint"]["verdict"])
                    self.assertEqual(rec["after_arm"], "base")
        finally:
            T.shipcfg.STATE["mode"] = "legacy"
            for k, v in keep.items():
                setattr(T, k, v)
            T.SUMMARY.clear()
            T.SUMMARY.update(ksum)

    def fake(self, table, sets, ship=None, need="", joint="PASS", loot="", name="worth"):
        """A round directory and a stand-in driver that writes the summary a --live worth round would: its live sha read from the table it was given."""
        out = tempfile.mkdtemp(dir=BASE.name)
        binary = os.path.join(out, "fake-sim")
        open(binary, "w").write("#!/bin/sh\nexit 0\n")
        os.chmod(binary, 0o755)
        drv = os.path.join(out, "fake-driver.py")
        open(drv, "w").write("""import json, os, sys, importlib.util
a = sys.argv
spec = importlib.util.spec_from_file_location("t", %r); t = importlib.util.module_from_spec(spec); spec.loader.exec_module(t)
out, live = a[a.index("--out") + 1], a[a.index("--live") + 1]
if not os.path.exists(os.path.join(out, "live-base.json")):
    t._write(os.path.join(out, "live-base.json"), t.load(live))
S = {"config": {"smoke": False, "bin_sha": "b" * 16, "ship": %r}, "stages": {}, "live": {"sha": t.sha(t.load(live)), "oracle_gate": "--oracle-gate" in a, "revalidate": "--revalidate" in a},
     "ship": {"table": [], "sets": %r, "joint": %r, "needs_joint_rerun": %r}}
S["stages"]["joint"] = {"verdict": %r, "oracle": {"ok": "--oracle-gate" in a}}
if %r:
    S["stages"]["loot_world"] = {"rejected": %r}
json.dump(S, open(os.path.join(out, "summary.json"), "w"))
""" % (os.path.join(HERE, "table.py"), ship or {"mode": "game"}, list(sets), joint, need, joint, loot, loot))
        env = dict(os.environ, MFO_LIVE_TEST_DRIVER=drv)
        return out, [sys.executable, os.path.join(HERE, "run_round.py"), "--out", out, "--bin", binary, "--round", name, "--table", table], env

    def test_a_round_ships_onto_its_base_and_a_stale_one_is_refused(self):
        d = tempfile.mkdtemp(dir=BASE.name)
        src = os.path.join(d, "src")
        os.makedirs(src)
        open(os.path.join(src, "potions.txt"), "w").write("worth.ratioCap=4.0\n")
        table = os.path.join(d, "live", "table.json")
        t0 = self.lt.seed(table, src)
        out, cmd, env = self.fake(table, ["worth.ratioCap=3.0"])
        r = subprocess.run(cmd, env=env, capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("needs revalidate", r.stderr)                                       # the order of the manifests
        self.lt.apply(table, "revalidate", "revalidate@x", [], self.lt.sha(t0), {})
        r = subprocess.run(cmd, env=env, capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        t1 = self.lt.load(table)
        self.assertEqual(self.lt.specs(t1), ["worth.ratioCap=3.0"])
        self.assertEqual(t1["history"][-1]["id"], "worth@" + os.path.basename(out))
        self.assertIn("worth.ratioCap=3.0", open(os.path.join(d, "live", "MFO_Tuning", "potions.txt")).read())
        self.assertIn("--live", json.load(open(os.path.join(out, "round.json")))["driver_args"])
        # two rounds side by side: both measured on t1; the first ships, the second was gated on a base that no longer exists
        a, ca, ea = self.fake(table, ["worth.ratioCap=2.5"])
        b, cb, eb = self.fake(table, ["worth.ratioCap=1.5"])
        keep = open(table).read()
        self.assertEqual(subprocess.run(ca, env=ea, capture_output=True).returncode, 0)
        # b's driver reads the table AFTER a shipped, so make b's summary claim t1's sha (it ran before a shipped)
        open(eb["MFO_LIVE_TEST_DRIVER"], "a").write("S['live']['sha'] = %r\njson.dump(S, open(os.path.join(out, 'summary.json'), 'w'))\n" % self.lt.sha(t1))
        r = subprocess.run(cb, env=eb, capture_output=True, text=True)
        self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
        self.assertIn("another round shipped meanwhile", r.stdout)
        self.assertEqual(self.lt.specs(self.lt.load(table)), ["worth.ratioCap=2.5"])
        self.assertNotEqual(open(table).read(), keep)
        # review F2 (+ F13 c): the same --out again (b was refused, a shipped): its copy is not the table any more, refused before any work
        for c, e in ((ca, ea),):   # a shipped (b's fake claims an old base after its copy was made: refused at apply above)
            r = subprocess.run(c, env=e, capture_output=True, text=True)
            self.assertNotEqual(r.returncode, 0)
            self.assertIn("NEW --out", r.stderr, r.stdout)
        # review F3: --decisions ask never runs under --round
        o, c, e = self.fake(table, [])
        r = subprocess.run(c + ["--", "--decisions", "ask"], env=e, capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("--decisions ask", r.stderr)

    def test_files_that_cannot_be_written_after_the_table_moved_are_reported_as_applied_not_nothing_shipped(self):   # review R2 of bb72865a
        d = tempfile.mkdtemp(dir=BASE.name)
        src = os.path.join(d, "src")
        os.makedirs(src)
        open(os.path.join(src, "potions.txt"), "w").write("worth.ratioCap=4.0\n")
        table = os.path.join(d, "live", "table.json")
        t0 = self.lt.seed(table, src)
        self.lt.apply(table, "revalidate", "revalidate@x", [], self.lt.sha(t0), {})
        blocker = os.path.join(d, "dest-is-a-file")
        open(blocker, "w").write("x")
        out, cmd, env = self.fake(table, ["worth.ratioCap=3.0"])
        r = subprocess.run(cmd + ["--dest", blocker], env=env, capture_output=True, text=True)
        self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
        self.assertIn("TABLE APPLIED, GAME FILES NOT WRITTEN", r.stdout)
        self.assertNotIn("NOTHING SHIPPED", r.stdout)
        self.assertEqual(self.lt.specs(self.lt.load(table)), ["worth.ratioCap=3.0"])      # the table did move

    def test_a_blocked_manifest_is_refused_before_any_work(self):
        d = tempfile.mkdtemp(dir=BASE.name)
        table = os.path.join(d, "live", "table.json")
        os.makedirs(os.path.dirname(table))
        self.lt._write(table, self.lt.empty())
        out, cmd, env = self.fake(table, [])
        cmd[cmd.index("worth")] = "globals"
        r = subprocess.run(cmd + ["--ignore-needs"], env=env, capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("BLOCKED", r.stderr)
        self.assertFalse(os.path.exists(os.path.join(out, "round.json")))


if __name__ == "__main__":
    unittest.main()
