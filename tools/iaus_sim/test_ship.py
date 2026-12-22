#!/usr/bin/env python3
"""Tests of the ship table (shipped/ship_table.py, ship_config.py) and of its three places: this suite, proof.sh's item 0, the drivers' start.
test_tune_driver.py imports these classes, so one command runs them all. MFO_SIM_BIN=<built simulator> adds the tests that need one (proof.sh sets it).
Plan: Docs/research/2026-12/sim-matches-game-plan.md section 6."""
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import types
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ship_config as C  # noqa: E402
import store as storemod  # noqa: E402
import tune_driver as T  # noqa: E402

ST = C.ship_table
ROOT = ST.ROOT
SIM_BIN = os.environ.get("MFO_SIM_BIN")
FILES = ["native/Config.cpp", "native/Config.h", "out/SKSE/Plugins/MFO.ini", "out/MCM/Settings/MFO.ini", "tools/iaus_sim/ShippedGame.h",
         "tools/iaus_sim/shipped/ship_rows.py", "tools/iaus_sim/shipped/ship_table.py", "tools/iaus_sim/ship_config.py", "tools/iaus_sim/proof.sh"]


def tree(d):
    """A copy of what the check reads (and of proof.sh with what it calls)."""
    for rel in FILES + [os.path.relpath(p, ROOT) for p in glob.glob(os.path.join(ROOT, "out/MCM/Config/*/settings.ini"))]:
        os.makedirs(os.path.join(d, os.path.dirname(rel)), exist_ok=True)
        shutil.copy(os.path.join(ROOT, rel), os.path.join(d, rel))
    return d


def edit(d, rel, a, b, n=1):
    p = os.path.join(d, rel)
    s = open(p, encoding="utf-8-sig").read()
    if s.count(a) < 1:
        raise AssertionError("the planted defect found no place: %r in %s" % (a, rel))
    open(p, "w", encoding="utf-8").write(s.replace(a, b, n))


def fake_sim(path, ship_hash, game, legacy=None, ran=None):
    """A simulator that only answers --print-shipped (any other call is written down in `ran`)."""
    open(path, "w").write("#!%s\nimport sys\na = sys.argv[1:]\nm = a[a.index('--ship') + 1] if '--ship' in a else 'legacy'\n"
                          "if '--print-shipped' in a:\n    print('SHIP mode=%%s hash=%s' %% m)\n    v = %r if m != 'legacy' else %r\n"
                          "    print('\\n'.join('%%s=%%s' %% kv for kv in sorted(v.items())))\n    sys.exit(0)\nopen(%r, 'a').write(' '.join(a) + '\\n')\nsys.exit(9)\n"
                          % (sys.executable, ship_hash, game, legacy or game, ran or path + ".ran"))
    os.chmod(path, 0o755)
    return path


INI = "out/SKSE/Plugins/MFO.ini"
CPP = "native/Config.cpp"
ROWS = "tools/iaus_sim/shipped/ship_rows.py"


def set_ini(key, v, every=False):
    def f(d):
        n = 0
        for p in [INI] + ([os.path.relpath(x, d) for x in glob.glob(os.path.join(d, "out/MCM/**/*.ini"), recursive=True)] if every else []):
            s = open(os.path.join(d, p), encoding="utf-8-sig").read()
            s, k = re.subn(r"(?m)^(\s*%s\s*=\s*)\S+" % key, r"\g<1>" + v, s)
            n += k
            open(os.path.join(d, p), "w", encoding="utf-8").write(s)
        if not n:
            raise AssertionError("no layer holds %s" % key)
    return f


def set_default(var, v):
    """ResetToDefaults' literal."""
    def f(d):
        s = open(os.path.join(d, CPP), encoding="utf-8").read()
        s, n = re.subn(r"(\b%s\s*=\s*)(?:true|false);" % var, r"\g<1>%s;" % v, s)
        if n != 1:
            raise AssertionError("%s is reset in %d places" % (var, n))
        open(os.path.join(d, CPP), "w", encoding="utf-8").write(s)
    return f


def bash_without_casting(d):
    set_ini("bIausBashRoad", "1", True)(d)
    set_default("g_iausBashRoad", "true")(d)


# (name, what is planted, what the failure must name). TO ADD A DEFECT: one row; it runs at all three places.
DEFECTS = [
    ("1 a new key without a row", lambda d: edit(d, CPP, 'else if (a_key == "bIausFillSwing")', 'else if (a_key == "bFakeFight")  setB(g_iausFillSwing);\n            else if (a_key == "bIausFillSwing")'), "bFakeFight"),
    ("2 a value moved in one INI", set_ini("bIausFillSwing", "0"), "bIausFillSwing"),
    ("3 a compiled default moved", set_default("g_iausFillSwing", "false"), "bIausFillSwing"),
    ("4 a row without its switch", lambda d: edit(d, ROWS, '"fight", sim="groundRoad"', '"fight"'), "bIausGroundRoad"),
    ("5 two layers set apart", set_ini("bIausSpellRange", "0"), "bIausSpellRange"),
    ("6 a chain line it cannot read", lambda d: edit(d, CPP, 'a_key == "bIausFillSwing"', 'std::string_view{ "bIausFillSwing" } == a_key'), "cannot read"),
    ("7 bash ON with casting OFF", bash_without_casting, "bIausFillCasting"),
    ("8 a stale header", lambda d: edit(d, "tools/iaus_sim/ShippedGame.h", '"fillSwing", 1', '"fillSwing", 0'), "fillSwing"),
    ("9 a key the game lost", lambda d: edit(d, ROWS, "OTHER = \"\"\"\n", "OTHER = \"\"\"\nbGoneKey "), "bGoneKey"),
    ("10 an unmodelled row without a note", lambda d: edit(d, ROWS, 'Row("bRapportBias", "unmodelled", note="raises', 'Row("bRapportBias", "unmodelled", target="raises'), "bRapportBias"),
    ("11 a value the lab copied moved", lambda d: edit(d, ROWS, 'lab="3000"', 'lab="2500"'), "fChaseMax"),
    ("12 a combination it cannot play", set_default("g_iausHideRoad", "true"), "bIausHideRoad"),
]


class ShipTable(unittest.TestCase):
    def setUp(self):
        self.saved = dict(C.STATE)

    def tearDown(self):
        C.STATE.update(self.saved)

    def test_this_tree_passes(self):
        """A failure HERE is the game having moved: tools/iaus_sim/shipped/ship_rows.py, then ship_table.py --write, then a new simulator."""
        self.assertEqual(ST.check(), [])

    def test_every_planted_defect_fails_at_every_place(self):
        for name, plant, names in DEFECTS:
            with self.subTest(name), tempfile.TemporaryDirectory() as d:
                tree(d)
                good = ST.Table(d)
                sim = fake_sim(os.path.join(d, "sim"), good.hash, good.game)
                self.assertEqual(ST.check(d, sim), [])            # clean before the defect
                plant(d)
                self.assertIn(names, "\n".join(ST.check(d)))      # place 1, the suite: no binary needed
                r = subprocess.run([sys.executable, "-B", os.path.join(d, "tools/iaus_sim/shipped/ship_table.py"), "--check"], capture_output=True, text=True)
                self.assertEqual(r.returncode, 1)
                self.assertIn(names, r.stdout)
                r = subprocess.run(["bash", os.path.join(d, "tools/iaus_sim/proof.sh"), "--no-tests"], capture_output=True, text=True,
                                   env=dict(os.environ, SIM_BASE_BIN=sim, SIM_NEW_BIN=sim, PROOF_DIR=os.path.join(d, "proof")))
                self.assertEqual(r.returncode, 1)                 # place 2, proof.sh: item 0 ends it, no job ran
                self.assertIn(names, r.stdout)
                self.assertIn("item 0", r.stdout)
                self.assertFalse(os.path.exists(sim + ".ran"))
                said = []
                with self.assertRaises(SystemExit) as e:          # place 3, the drivers' start
                    C.start(sim, "game", "", say=said.append, root=d)
                self.assertIn("before any work", str(e.exception))
                self.assertIn(names, "\n".join(said))

    def test_a_binary_of_another_game_is_refused_and_names_the_rows(self):
        with tempfile.TemporaryDirectory() as d:
            tree(d)
            t = ST.Table(d)
            stale = fake_sim(os.path.join(d, "stale"), "0" * 16, dict(t.game, fillSwing="off"))
            f = "\n".join(ST.check(d, stale))
            self.assertIn("fillSwing: the simulator plays off under --ship game, the game ships on (bIausFillSwing=on)", f)
            self.assertIn("rebuild it", f)
            less = dict(t.game, extra="on")
            del less["stealth"]
            f = "\n".join(ST.check(d, fake_sim(os.path.join(d, "less"), t.hash, less)))
            self.assertIn("the switch stealth", f)
            self.assertIn("a switch extra with no fight row", f)
            old = os.path.join(d, "old")
            open(old, "w").write("#!/bin/sh\necho usage >&2\nexit 2\n")
            os.chmod(old, 0o755)
            self.assertIn("built before the ship table?", "\n".join(ST.check(d, old)))

    def test_the_hash_moves_with_every_fight_row_and_the_header_is_the_generators(self):
        with tempfile.TemporaryDirectory() as d:
            tree(d)
            h0 = ST.Table(d).hash
            set_ini("bIausFillSwing", "0", True)(d)
            set_default("g_iausFillSwing", "false")(d)   # the whole game moved, no layer disagrees
            self.assertNotEqual(ST.Table(d).hash, h0)
            self.assertIn("fillSwing", "\n".join(ST.check(d)))                    # and the header is stale until --write
            r = subprocess.run([sys.executable, "-B", os.path.join(d, "tools/iaus_sim/shipped/ship_table.py"), "--write", "--check"], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_write_refuses_a_table_that_does_not_fit(self):
        with tempfile.TemporaryDirectory() as d:
            tree(d)
            DEFECTS[0][1](d)
            before = open(os.path.join(d, ST.HEADER)).read()
            r = subprocess.run([sys.executable, "-B", os.path.join(d, "tools/iaus_sim/shipped/ship_table.py"), "--write"], capture_output=True, text=True)
            self.assertNotEqual(r.returncode, 0)
            self.assertEqual(open(os.path.join(d, ST.HEADER)).read(), before)


class ShipConfig(unittest.TestCase):
    def setUp(self):
        self.saved, self.A = dict(C.STATE), T.A
        self.d = tempfile.mkdtemp()
        self.t = ST.Table()
        self.sim = fake_sim(os.path.join(self.d, "sim"), self.t.hash, self.t.game)

    def tearDown(self):
        C.STATE.update(self.saved)
        T.A = self.A
        shutil.rmtree(self.d)

    def test_legacy_is_the_lab_of_today_and_nothing_else_types_a_configuration(self):
        self.assertEqual({n: T.CONFIGS[n] for n in T.CONFIGS}, {"g3": [], "off": ["--stealth", "off"], "shipped": ["--stealth", "off", "--no-fill-swing", "--no-estimates"]})
        C.use("game")
        self.assertEqual([T.CONFIGS[n] for n in T.CONFIGS], [[], [], []])   # the mode says every switch: no stale "shipped"
        for f in ("tune_driver.py", "edge_search.py", "proof.sh", "../gpu/dense/rec.py"):
            self.assertNotRegex(open(os.path.join(HERE, f), encoding="utf-8").read(), r"--no-fill-swing[\"', ]+--no-estimates", f)
        r = subprocess.run([sys.executable, "-B", os.path.join(HERE, "ship_config.py"), "--print-config", "off"], capture_output=True, text=True)
        self.assertEqual(r.stdout.strip(), "--ship legacy --stealth off")

    def test_every_road_to_the_simulator_says_the_mode(self):
        import edge_search as E
        C.use("game", "fillSwing=off", self.t.hash)
        self.assertEqual(T.world_flags("v3", ""), ["--ship", "game", "--ship-set", "fillSwing=off", "--world", "v3"])
        E.ARGS = types.SimpleNamespace(bin=self.sim, list=None, potion_worth=None)
        E.run_sim(["--x"])
        self.assertEqual(open(self.sim + ".ran").read().split()[:4], ["--ship", "game", "--ship-set", "fillSwing=off"])
        for bad in ("--ship game", "--ship-set fillSwing=off"):
            with self.assertRaises(SystemExit):
                T.world_flags("v3", bad)

    def test_a_key_holds_the_mode_the_hash_and_the_expanded_switches(self):
        T.A = types.SimpleNamespace(bin=self.sim, world="v3", builtin_worth="", worlds=["builtin"])
        key = lambda cfg="off": T.key_of("builtin", "knight", cfg, [], None, None)
        C.use("legacy", "", "h1")
        k0 = key()
        self.assertIn("|ship:h1:legacy|cfg:", k0)
        moved = []
        for args in (("game", "", "h1"), ("legacy", "fillSwing=off", "h1"), ("legacy", "", "h2")):
            C.use(*args)
            moved.append(key())
        self.assertEqual(len(set(moved + [k0])), 4)
        C.use("legacy", "", "h1")
        w0 = T.wrapper_texts(self.sim, [], "v3")
        was = C.LEGACY["off"]
        try:   # trap T2: a configuration edited in Python only, the same binary, the same name
            C.LEGACY["off"] = ["--stealth", "g1"]
            self.assertNotEqual(key(), k0)
            self.assertNotEqual(T.wrapper_texts(self.sim, [], "v3"), w0)   # and its behaviour ids are measured again
        finally:
            C.LEGACY["off"] = was
        self.assertEqual(key(), k0)

    def test_a_store_from_before_the_ship_table_serves_no_row(self):
        T.A = types.SimpleNamespace(bin=self.sim, world="v3", builtin_worth="", worlds=["builtin"])
        C.use("legacy", "", "h1")
        st = storemod.Store(os.path.join(self.d, "s.sqlite"))
        b = T.sha(self.sim)
        old = json.dumps(["builtin", "knight", "g3", [], "", "bin:" + b], separators=(",", ":"))   # key_of before SG-1
        st.put_rows(old, {1: (50.0, 0.0, 0.0)}, storemod.tag_of_key(old))
        other = old.replace(b, "f" * 16)                                                         # the same row of an older binary with the same behaviour
        st.put_rows(other, {1: (50.0, 0.0, 0.0)}, storemod.tag_of_key(other))
        now = T.key_of("builtin", "knight", "g3", [], None, None)
        self.assertEqual(st.rows(now, [1]), {})
        cur, cell, level = storemod.tag_of_key(now)
        for x in (cur, "f" * 16):
            st.put_bid(x, cell, level, "same")
        self.assertEqual(T.Reuser(st).rows(now, [1], self.sim), ({}, []))

    def test_start_accept_resume_and_the_unplayable(self):
        said = []
        rec = C.start(self.sim, "game", "", say=said.append)
        self.assertEqual((rec["mode"], rec["hash"], rec["accepted"], C.STATE["mode"]), ("game", self.t.hash, [], "game"))
        self.assertIn("bIausFillCasting", [x["key"] for x in rec["unmodelled"]])
        self.assertIn("bIausFillCasting", "\n".join(C.summary_lines(rec)))
        stale = fake_sim(os.path.join(self.d, "stale"), "a" * 16, dict(self.t.game, fillSwing="off"))
        with self.assertRaises(SystemExit):
            C.start(stale, "game", "", accept="b" * 16, say=said.append)        # another hash accepts nothing
        rec2 = C.start(stale, "game", "", accept="a" * 16, say=said.append)     # said and recorded
        self.assertTrue(any("fillSwing" in f for f in rec2["accepted"]))
        self.assertIn("fillSwing", "\n".join(C.summary_lines(rec2)))
        with self.assertRaises(SystemExit):
            C.start(self.sim, "game", "", accept="a" * 16, say=said.append)     # an accept nobody needs is a mistake
        dead = fake_sim(os.path.join(self.d, "dead"), self.t.hash, self.t.game)
        s = open(dead).read().replace("sorted(v.items())", "sorted(dict(v, **({'stealth': 'unplayable'} if m == 'target' else {})).items())")
        open(dead, "w").write(s)
        with self.assertRaisesRegex(SystemExit, "stealth"):
            C.start(dead, "target", "", say=said.append)
        self.assertEqual(C.same_game(rec, rec), "")
        self.assertIn("--ship legacy", C.same_game(None, rec))                   # a folder from before the table is a legacy one
        self.assertEqual(C.same_game(None, dict(rec, mode="legacy")), "")
        self.assertIn("moved since", C.same_game(dict(rec, hash="x"), rec))

    def test_the_driver_stops_before_any_work(self):
        out = os.path.join(self.d, "out")
        stale = fake_sim(os.path.join(self.d, "stale"), "a" * 16, dict(self.t.game, fillSwing="off"))
        run = lambda b, *more: subprocess.run([sys.executable, "-B", os.path.join(HERE, "tune_driver.py"), "--bin", b, "--out", out, "--world", "v3", "--worlds", "builtin", "--stages", "summary", "--store", os.path.join(self.d, "s.sqlite")] + list(more),
                                              capture_output=True, text=True)
        r = run(stale)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("fillSwing", r.stdout)
        self.assertIn("--ship-accept " + "a" * 16, r.stderr)
        self.assertFalse(os.path.exists(out))
        self.assertFalse(os.path.exists(stale + ".ran"))
        r = run(self.sim, "--ship", "game")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        rec = json.load(open(os.path.join(out, "summary.json")))["config"]["ship"]
        self.assertEqual((rec["mode"], rec["hash"]), ("game", self.t.hash))
        self.assertIn("The game this round played", open(os.path.join(out, "summary.md")).read())
        r = run(self.sim)                                                       # the same folder under another mode
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("give this round its own --out", r.stderr)


@unittest.skipUnless(SIM_BIN, "MFO_SIM_BIN names no simulator")
class ShipBinary(unittest.TestCase):
    """On the built simulator."""
    def sim(self, *a, rc=0):
        r = subprocess.run([SIM_BIN] + list(a), capture_output=True, text=True)
        self.assertEqual(r.returncode, rc, r.stderr[-400:])
        return r

    def test_it_plays_the_game_this_tree_ships(self):
        self.assertEqual(ST.check(ROOT, SIM_BIN), [])

    def test_legacy_is_the_default_and_every_run_says_its_mode(self):
        a = ("--no-json", "--classes", "knight", "--fights", "1", "--seeds", "1,2", "--world", "v3")
        r0, r1, r2 = self.sim(*a), self.sim("--ship", "legacy", *a), self.sim("--ship", "game", *a)
        self.assertEqual(storemod.norm_output(r0.stdout), storemod.norm_output(r1.stdout))   # the measured timings blanked
        self.assertTrue(r0.stderr.startswith("SHIP mode=legacy hash="))
        self.assertTrue(r2.stderr.startswith("SHIP mode=game hash="))
        self.assertIn("+ship=game", r2.stdout)
        self.assertNotIn("+ship=", r0.stdout)

    def test_a_later_flag_and_a_set_stand_on_top_of_the_mode(self):
        v = lambda *a: ST.ask(SIM_BIN, a)["values"]
        self.assertEqual(v("--ship", "game", "--stealth", "g3")["stealth"], "3")
        self.assertEqual(v("--ship-set", "lineOfFire=off", "--world", "v4", "--t2", "on")["lineOfFire"], "off")   # a rebuilt switch struct does not lose it
        self.assertEqual(v("--no-estimates")["estimates"], "off")
        self.sim("--ship", "bogus", rc=2)
        self.sim("--ship-set", "nope=1", rc=2)
        self.sim("--ship", "target", "--print-choosable", rc=2)    # the hide road alone: not playable until slice SG-4, never a silent stand-in


if __name__ == "__main__":
    unittest.main()
