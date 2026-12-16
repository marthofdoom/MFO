#!/usr/bin/env python3
"""Tests of residue_arms.py (S5-F review F6b): the Wilson bound, the MODESCEN reader (full-fight arms only, per line), the paired compare, the verdict
(marks, the pooled flip rule) and run()'s switches and provenance. Host-only: python3 tools/iaus_sim/test_residue_arms.py"""
import contextlib
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import residue_arms as R  # noqa: E402


def line(s, cls, res, arms, n=32):
    """arms: [(name, mean, fights, standing)]; n = the line's own fight count (MODESCEN `n=`)"""
    return "MODESCEN %d %s n=%d best=Free res=%s | %s\n" % (s, cls, n, res, " ".join("%s=%.4f/%d/%d" % a for a in arms))


class Wilson(unittest.TestCase):
    def test_values(self):
        self.assertEqual(R.wilson_upper(0, 0), 1.0)
        self.assertAlmostEqual(R.wilson_upper(0, 36), 0.09642, places=4)          # z 1.96: (z^2/n) / (1 + z^2/n)
        self.assertAlmostEqual(R.wilson_upper(5, 10), 0.7634, places=3)
        self.assertLess(R.wilson_upper(1, 100), R.FLIP_MAX)
        self.assertGreater(R.wilson_upper(5, 40), R.FLIP_MAX)


class Parse(unittest.TestCase):
    def write(self, d, name, text):
        p = os.path.join(d, name)
        with open(p, "w") as f:
            f.write("MODE-TEST header\n" + text)
        return p

    def test_full_fight_arms_only(self):
        with tempfile.TemporaryDirectory() as d:
            p = self.write(d, "a.txt", line(0, "knight", "Free", [("free", 10.0, 32, 1), ("stand:own", 50.0, 16, 0), ("stand:pass", 4.0, 32, 0)])
                           + line(1, "knight", "open", [("free", 1.0, 16, 0), ("stand:own", 2.0, 32, 1)]))
            got = R.parse(p)
            self.assertEqual(got[(0, "knight")], ("Free", {"Free": 10.0, "Stand": 4.0}))   # the 16-fight Stand arm (50) is not the best Stand
            self.assertEqual(got[(1, "knight")], (None, {"Stand": 2.0}))                    # open = None; Free retired early: no Free entry

    def test_full_is_per_line(self):
        # review r2 R2: a scenario resolved at the first look has n=16 and every arm at 16; it stays in, beside a 32-fight line
        with tempfile.TemporaryDirectory() as d:
            p = self.write(d, "a.txt", line(0, "warrior", "Free", [("free", 9.0, 16, 1), ("stand:own", 3.0, 16, 0)], n=16)
                           + line(1, "warrior", "open", [("free", 1.0, 32, 1), ("stand:own", 7.0, 16, 0), ("stand:pass", 2.0, 32, 1)]))
            got = R.parse(p)
            self.assertEqual(got[(0, "warrior")], ("Free", {"Free": 9.0, "Stand": 3.0}))
            self.assertEqual(got[(1, "warrior")], (None, {"Free": 1.0, "Stand": 2.0}))   # on a 32 line the 16-fight arm still does not count

    def test_compare(self):
        base = {(0, "k"): ("Free", {"Free": 10.0, "Stand": 4.0}), (1, "k"): (None, {"Free": 1.0, "Stand": 1.0}), (2, "k"): ("Stand", {"Stand": 1.0})}
        other = {(0, "k"): ("Stand", {"Free": 10.0, "Stand": 6.0}), (1, "k"): ("Free", {"Free": 1.0, "Stand": 0.0}), (2, "k"): ("Stand", {"Stand": 3.0})}
        c = R.compare(base, other)["k"]
        self.assertEqual((c["n"], c["both"], c["flip"], c["rshift"]), (3, 2, 1, 1))
        self.assertEqual(c["lead"], [2.0, -1.0])   # scenario 2 has no Free arm: not in the lead


class Verdict(unittest.TestCase):
    def arms_dir(self, d, rows):
        """rows: {arm file name: [(scenario, class, res, free mean, stand mean)]}"""
        for name, rs in rows.items():
            with open(os.path.join(d, name + ".txt"), "w") as f:
                for s, cls, res, fr, st in rs:
                    f.write(line(s, cls, res, [("free", fr, 32, 1), ("stand:own", st, 32, 1)]))

    def read(self, d):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            R.read([d, "--json"])
        return json.loads(out.getvalue().strip().splitlines()[-1])

    def test_marks_and_labels(self):
        with tempfile.TemporaryDirectory() as d:
            base = [(s, c, "Free", 10.0, 0.0) for s in range(20) for c in ("knight", "thief")]
            # startDelay.hi: knight's lead +5 on every scenario with a spread (se small) = ONE mark; thief unchanged -> SENSITIVE (1 mark)
            one = [(s, c, "Free", 10.0, (5.0 + (0.5 if s % 2 else -0.5)) if c == "knight" else 0.0) for s in range(20) for c in ("knight", "thief")]
            # refileStall.lo: both classes move: 2 marks -> SENSITIVE
            two = [(s, c, "Free", 10.0, 5.0 + (0.5 if s % 2 else -0.5)) for s in range(20) for c in ("knight", "thief")]
            # bridgeLag.hi: identical to the default -> insensitive (lead 0, se 0, no flip)
            same = list(base)
            # arriveError.hi: a noisy lead, mean 0, se large -> not shown either way
            noisy = [(s, c, "Free", 10.0, 3.0 if s % 2 else -3.0) for s in range(20) for c in ("knight", "thief")]
            # standDrift.hi: ONE flip only (of 40 resolved, 2.5 percent) with an unchanged lead -> no flip mark
            flip1 = [(s, c, "Stand" if (s, c) == (0, "knight") else "Free", 10.0, 0.0) for s in range(20) for c in ("knight", "thief")]
            self.arms_dir(d, {"default": base, "startDelay.hi": one, "refileStall.lo": two, "bridgeLag.hi": same, "arriveError.hi": noisy, "standDrift.hi": flip1})
            j = self.read(d)
            v = j["verdict"]
            self.assertEqual(v["startDelay"], "SENSITIVE (1 mark)")
            self.assertEqual(j["marks"]["startDelay"], 1)
            self.assertEqual(v["refileStall"], "SENSITIVE")
            self.assertEqual(j["marks"]["refileStall"], 2)
            self.assertEqual(v["bridgeLag"], "insensitive")
            self.assertEqual(v["arriveError"], "not shown either way")
            self.assertNotIn("SENSITIVE", v["standDrift"])
            self.assertNotIn("lunge", v)   # an arm not run has no verdict

    def test_pooled_flips_need_two(self):
        with tempfile.TemporaryDirectory() as d:
            base = [(s, "knight", "Free", 10.0, 0.0) for s in range(10)]
            flips = [(s, "knight", "Stand" if s < 2 else "Free", 10.0, 0.0) for s in range(10)]   # 2 of 10 = 20 percent, 2 flips
            self.arms_dir(d, {"default": base, "startDelay.hi": flips})
            self.assertEqual(self.read(d)["verdict"]["startDelay"], "SENSITIVE (1 mark)")


class Run(unittest.TestCase):
    def test_unknown_switch_and_missing_value(self):
        with self.assertRaises(SystemExit):
            R.run_opts(["--sim", "x", "--cal", "y", "--out", "z", "--fight", "8"])
        with self.assertRaises(SystemExit):
            R.run_opts(["--sim", "x", "--cal", "y", "--out"])
        with self.assertRaises(SystemExit):
            R.run_opts(["--sim", "x", "--out", "z"])   # --cal is required
        o = R.run_opts(["--sim", "x", "--cal", "y", "--out", "z", "--n", "60"])
        self.assertEqual((o["--n"], o["--fights"]), ("60", "32"))

    def test_reuse_needs_matching_provenance(self):
        with tempfile.TemporaryDirectory() as d:
            sim, cal, out = os.path.join(d, "sim"), os.path.join(d, "cal"), os.path.join(d, "out")
            for p, b in ((sim, b"binary A"), (cal, b"table")):
                with open(p, "wb") as f:
                    f.write(b)
            os.makedirs(out)
            with open(os.path.join(out, "default.txt"), "w") as f:
                f.write(line(0, "knight", "Free", [("free", 1.0, 32, 1)]))
            argv = ["--sim", sim, "--cal", cal, "--out", out, "--arms", "default"]
            with self.assertRaises(SystemExit):   # an output without a provenance record is never reused
                R.run(argv)
            with open(os.path.join(out, "default.meta.json"), "w") as f:
                json.dump(R.provenance(R.run_opts(argv), {}), f)
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(R.run(argv), 0)   # the same simulator, table and settings: reused, nothing run
            with self.assertRaises(SystemExit):   # another --n
                R.run(argv + ["--n", "60"])
            # review r2 R6: the same simulator on other fixtures is another run; the same fixtures from another folder are the same
            env1, env2 = os.path.join(d, "e1"), os.path.join(d, "e2")
            for e, b in ((env1, b"place"), (env2, b"other place")):
                os.makedirs(e)
                with open(os.path.join(e, "a.mfoenv"), "wb") as f:
                    f.write(b)
            with open(os.path.join(out, "default.meta.json"), "w") as f:
                json.dump(R.provenance(R.run_opts(argv + ["--envs", env1]), {}), f)
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(R.run(argv + ["--envs", env1]), 0)
            with self.assertRaises(SystemExit):   # other fixtures
                R.run(argv + ["--envs", env2])
            env3 = os.path.join(d, "e3")
            os.makedirs(env3)
            with open(os.path.join(env3, "a.mfoenv"), "wb") as f:
                f.write(b"place")
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(R.run(argv + ["--envs", env3]), 0)
            with open(sim, "wb") as f:
                f.write(b"binary B")
            with self.assertRaises(SystemExit):   # another simulator
                R.run(argv + ["--envs", env1])

    def test_fixture_hash_is_the_shell_one(self):
        # the shell's `(export LC_ALL=C; sha256sum *.mfoenv | sha256sum)` on the committed fixtures (the C-order form of the pin, iaus-sim-v4.md 30.3)
        envs = os.path.join(os.path.dirname(os.path.abspath(__file__)), "envs")
        sh = subprocess.run(["bash", "-c", "cd \"$1\" && export LC_ALL=C && sha256sum *.mfoenv | sha256sum", "-", envs], capture_output=True, text=True, check=True)
        self.assertEqual(R.fixture_hash(envs), sh.stdout.split()[0])


class OracleArms(unittest.TestCase):
    def test_arm_list_and_command(self):
        names = {n for n, _ in R.arms()}
        self.assertEqual(len(R.ORACLE_ARMS), 16)                 # decision 7 A: every row but arriveZ
        self.assertNotIn("arriveZ", R.ORACLE_ARMS)
        self.assertTrue(set(R.oracle_default_arms()) <= names)
        o = R.run_opts(["--oracle", "--sim", "/s", "--cal", "c", "--out", "o", "--envs", "/e"])
        self.assertTrue(o["--oracle"])
        cmd = R.oracle_cmd(o, {"lungeOut": 120.0}, "archer", [0, 1])
        self.assertIn("--mode-oracle", cmd)
        self.assertEqual(cmd[cmd.index("--mode-scen") + 1], "0,1")
        self.assertEqual(cmd[cmd.index("--oracle-order-pair") + 1], "0")     # tune_driver's reader: the road-on order pair rides along
        self.assertEqual(cmd[cmd.index("--oracle-pair") + 1], "0.10")
        self.assertIn("lungeOut=120", cmd)
        self.assertFalse(R.run_opts(["--sim", "/s", "--cal", "c", "--out", "o"])["--oracle"])

    def test_units_resume_and_join(self):
        with tempfile.TemporaryDirectory() as d:
            sim, cal, out = os.path.join(d, "sim"), os.path.join(d, "cal"), os.path.join(d, "out")
            envs = os.path.join(d, "envs")
            os.makedirs(envs)
            with open(os.path.join(envs, "a.mfoenv"), "wb") as f:
                f.write(b"p")
            with open(cal, "w") as f:
                f.write("t")
            with open(sim, "w") as f:   # a fake simulator: one MODESCEN line a scenario, and a counter of its runs
                f.write("#!/bin/sh\necho x >> %s/runs\nfor a in \"$@\"; do [ \"$p\" = 1 ] && S=$a; p=0; [ \"$a\" = --mode-scen ] && p=1; done\n"
                        "echo MODE-TEST header\nfor k in $(echo $S | tr , ' '); do echo \"MODESCEN $k archer n=8 best=Free res=x | free=1.0000/8/1\"; done\n" % d)
            os.chmod(sim, 0o755)
            argv = ["--oracle", "--sim", sim, "--cal", cal, "--out", out, "--envs", envs, "--n", "4", "--chunk", "2", "--classes", "archer",
                    "--arms", "default,lunge.hi", "--cpus", "0"]
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(R.run(argv), 0)
            runs = lambda: len(open(os.path.join(d, "runs")).read().split())
            self.assertEqual(runs(), 4)                                         # 2 arms x 2 chunks
            self.assertEqual(len(R.parse(os.path.join(out, "default.txt"))), 4)   # joined, and `read`'s parser takes it
            os.remove(os.path.join(out, "default.txt"))                          # a kill before the join: its units are not run again
            os.remove(os.path.join(out, "default.meta.json"))
            os.remove(os.path.join(out, "units", "lunge.hi", "archer.2.txt"))    # a unit lost: only it is run again
            os.remove(os.path.join(out, "lunge.hi.txt"))
            os.remove(os.path.join(out, "lunge.hi.meta.json"))
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(R.run(argv), 0)
            self.assertEqual(runs(), 5)
            with self.assertRaises(SystemExit):                                  # other settings: refused, not mixed
                R.run(argv + ["--lucks", "9"])


if __name__ == "__main__":
    unittest.main()
