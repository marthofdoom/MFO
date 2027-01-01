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
FILES += sorted({c[0] for c in ST.load_rows(ROOT).CONSTS})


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


def list_cache(d):
    """A folder of compiled lists as the driver wants them now: this machine's .sim.json files with a combat mods file of modsSchema 2 (the tests ask which commands are made, no list is played)."""
    src, out = os.path.expanduser("~/.cache/mfo-list-balance"), os.path.join(d, "lists")
    os.makedirs(out, exist_ok=True)
    for w in ("LoreRim", "Tuxborn", "Vanilla"):
        if not os.path.exists(os.path.join(out, w + ".sim.json")):
            os.symlink(os.path.join(src, w + ".sim.json"), os.path.join(out, w + ".sim.json"))
        json.dump({"list": w, "modsSchema": 2, "poise": {"present": False}, "followerScaling": {"present": False}}, open(os.path.join(out, w + ".combatmods.json"), "w"))
        json.dump({"schema": 2}, open(os.path.join(out, w + ".gear.json"), "w"))
    return out


def fake_sim(path, ship_hash, game, legacy=None, ran=None, target=None):
    """A simulator that only answers --print-shipped (any other call is written down in `ran`). The last --ship of a line stands, as in the real one."""
    open(path, "w").write("#!%s\nimport sys\na = sys.argv[1:]\nm = ([y for x, y in zip(a, a[1:]) if x == '--ship'] or ['legacy'])[-1]\n"
                          "if '--print-shipped' in a:\n    print('SHIP mode=%%s hash=%s' %% m)\n    v = {'legacy': %r, 'game': %r, 'target': %r}[m]\n"
                          "    print('\\n'.join('%%s=%%s' %% kv for kv in sorted(v.items())))\n    sys.exit(0)\nopen(%r, 'a').write(' '.join(a) + '\\n')\nsys.exit(9)\n"
                          % (sys.executable, ship_hash, legacy or game, game, target or game, ran or path + ".ran"))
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
        s, n = re.subn(r"(\b%s\s*=\s*)(?:true|false|[\d.]+f?);" % var, r"\g<1>%s;" % v, s)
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
    ("2 a value moved in one INI", set_ini("bTaunt", "1"), "bTaunt"),
    ("3 a compiled default moved", set_default("g_iausFillSwing", "false"), "bIausFillSwing"),
    ("4 a row without its switch", lambda d: edit(d, ROWS, '"fight", sim="groundRoad"', '"fight"'), "bIausGroundRoad"),
    ("5 two layers set apart", set_ini("bIausSpellRange", "0"), "bIausSpellRange"),
    ("6 a chain line it cannot read", lambda d: edit(d, CPP, 'a_key == "bIausFillSwing"', 'std::string_view{ "bIausFillSwing" } == a_key'), "cannot read"),
    ("7 bash ON with casting OFF", bash_without_casting, "bIausFillCasting"),
    ("8 a stale header", lambda d: edit(d, "tools/iaus_sim/ShippedGame.h", '"fillSwing", 1', '"fillSwing", 0'), "fillSwing"),
    ("9 a key the game lost", lambda d: edit(d, ROWS, "OTHER = \"\"\"\n", "OTHER = \"\"\"\nbGoneKey "), "bGoneKey"),
    ("10 an unmodelled row without a note", lambda d: edit(d, ROWS, 'Row("bRapportBias", "unmodelled", note="raises', 'Row("bRapportBias", "unmodelled", target="raises'), "bRapportBias"),
    ("11 a value the lab copied moved", lambda d: edit(d, ROWS, 'lab="200"', 'lab="150"'), "fMeleeReach"),
    ("12 a combination it cannot play", set_default("g_classAttackMix", "false"), "bClassAttackMix"),
    ("13 the commitment window moved", set_ini("fSuppressWindow", "0.5", True), "fSuppressWindow"),
    ("14 the heal walk's radius moved", set_ini("fHealApproachRadius", "600.0", True), "fHealApproachRadius"),
    ("15 a key read through a helper", lambda d: edit(d, CPP, 'else if (a_key == "bIausFillSwing")', 'else if (Is(a_key, "bHelperFight"))  setB(g_iausFillSwing);\n            else if (a_key == "bIausFillSwing")'), "bHelperFight"),
    ("16 a second write in ResetToDefaults", lambda d: edit(d, CPP, "g_suppressWindow     = 1.5f;", "g_suppressWindow     = 1.5f;\n            g_taunt.store(true);"), "writes g_taunt in 2 places"),
    ("17 a second write after the files are read", lambda d: edit(d, CPP, "ReadFile(kClassesMCMPath);", "ReadFile(kClassesMCMPath);\n        g_taunt = true;"), "writes g_taunt in 2 places"),
    ("18 a fight value moved in kMcmDefaults", lambda d: edit(d, CPP, '{ "bEngageOnSight", "0" }', '{ "bEngageOnSight", "1" }'), "bEngageOnSight"),
    ("19 a lab value moved in kMcmDefaults", lambda d: edit(d, CPP, '{ "bJoinPartyFights", "1" }', '{ "bJoinPartyFights", "0" }'), "bJoinPartyFights"),
    ("21 the player's price switched off in one layer", set_ini("bFollowerSpellCostParity", "0"), "bFollowerSpellCostParity"),
    ("22 the reserve moved in one layer", set_ini("fMagickaReserve", "0.25"), "fMagickaReserve"),
    ("23 a rule of the engine moved in the table alone", lambda d: edit(d, ROWS, '("engine", 1,', '("engine", 0,'), "costCurve"),
] + [("24 a mirrored value moved: " + k, set_ini(k, v, True), k) for k, v in (   # SG-4: every number and road the lab mirrors
    ("fLeashMin", "600.0"), ("fLeashMax", "3500.0"), ("fAversionConjurer", "0.3"), ("fAversionHealer", "0.3"),
    ("iAimBudgetArcher", "6"), ("iAimBudgetScout", "5"), ("iAimBudgetWitchhunter", "5"), ("iAimBudgetRanger", "4"), ("iAimBudgetJaqspur", "2"), ("fBlockHoldSeconds", "3.0"), ("fTauntDuration", "12.0"),
    ("bSneakInCombat", "1"), ("bIausFillArmor", "0"), ("bIausFillHit", "0"), ("bIausFillLoss", "0"), ("bIausFillSpells", "0"), ("bIausFillCasting", "1"))] + [("24 a mirrored value moved: " + k, set_default(var, v), k) for k, var, v in (   # the keys no INI ships: the compiled default is the game's value
    ("fChaseMin", "g_chaseMin", "700.0f"), ("fChaseMax", "g_chaseMax", "2500.0f"), ("fClassLeashMult", "g_classLeashMult", "0.6f"), ("bIausHideRoad", "g_iausHideRoad", "true"))] + [
    ("25 a copied constant moved: the fight's share", lambda d: edit(d, "native/Confidence.h", "kFightMultMax  = 0.90f", "kFightMultMax  = 0.95f"), "World.h ConfidenceOf"),
    ("26 a copied constant moved: a shot's flight", lambda d: edit(d, "native/Concealment.cpp", "kBlowFlightMs{ 1500 }", "kBlowFlightMs{ 2500 }"), "Policy.h ServiceBlow"),
    ("27 a copied constant renamed", lambda d: edit(d, "native/apmf/BlockClaims.cpp", "kMaxRenewals = 1", "kMostRenewals = 1"), "cannot be checked"),
    ("28 the attribute split switched off in the game", set_ini("bHmsRedistribute", "0", True), "bHmsRedistribute"),
    ("29 the attribute split's rule changed", lambda d: edit(d, "native/progression/Hms.cpp", "budget * (deficit[p] / D) : budget * eprof[p]", "budget * eprof[p] : budget * eprof[p]"), "Dress.h SplitHms"),
    ("30 the armor bias of the gear pick moved", lambda d: edit(d, "native/logistics/Logistics_internal.h", "kArmorClassBias = 2.0f", "kArmorClassBias = 3.0f"), "kDress.classBias"),
    ("31 the split bound to the wrong value", lambda d: edit(d, "tools/iaus_sim/ShippedGame.h", '"hmsSplit", 1', '"hmsSplit", 0'), "hmsSplit"),
    ("32 the gear judge that ships moved in the table alone", lambda d: edit(d, ROWS, '("shipped", 0,', '("shipped", 1,'), "gearJudge"),
    ("20 the MCM settings.ini missing", lambda d: os.remove(os.path.join(d, "out/MCM/Config/MFO/settings.ini")), "out/MCM/Config/MFO/settings.ini"),
]


class ShipTable(unittest.TestCase):
    def setUp(self):
        self.saved = dict(C.STATE)

    def tearDown(self):
        C.STATE.update(self.saved)

    def test_this_tree_passes(self):
        """A failure HERE is the game having moved: tools/iaus_sim/shipped/ship_rows.py, then ship_table.py --write, then a new simulator."""
        self.assertEqual(ST.check(), [])

    def test_the_posture_default_is_lorerims(self):
        """Data.h kPostureDefault is a copy of LoreRim's own settings (list data, not in git): compared here where the list was extracted, and by Load.h ApplyPosture in every run that names the file."""
        mine = dict(re.findall(r'\{ "(\w+)", &PoiseRules::\w+, ([0-9.]+)f \}', open(os.path.join(HERE, "Data.h"), encoding="utf-8").read()))
        self.assertEqual(len(mine), 14)
        f = os.path.join(os.environ.get("MFO_LIST_CACHE") or os.path.expanduser("~/.cache/mfo-list-balance"), "LoreRim.combatmods.json")
        if not os.path.exists(f):
            self.skipTest("LoreRim is not extracted on this machine")
        po = json.load(open(f, encoding="utf-8"))["poise"]
        self.assertTrue(po["present"])
        self.assertEqual({k: float(v) for k, v in mine.items() if k in po}, {k: float(po[k]) for k in mine if k in po})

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
            del less["hideRoad"]
            f = "\n".join(ST.check(d, fake_sim(os.path.join(d, "less"), t.hash, less)))
            self.assertIn("the switch hideRoad", f)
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
        self.assertEqual({n: T.CONFIGS[n] for n in T.CONFIGS}, {"shipped": ["--ship", "game"], "target": ["--ship", "target"]})   # the mode says every switch: no stale "shipped"
        self.assertEqual((C.train(), C.gates(), C.pair()), ("shipped", ("target",), ("shipped", "target")))
        with self.assertRaises(SystemExit):
            C.config_flags("g3")                                                # an old name is refused, never a stand-in
        C.use("target")
        self.assertEqual((C.train(), C.gates(), C.pair()), ("target", ("shipped",), ("target", "shipped")))
        C.use("legacy")
        self.assertEqual((C.train(), C.gates(), C.pair()), ("g3", ("off", "shipped"), ("g3", "shipped")))
        for f in ("tune_driver.py", "edge_search.py", "../gpu/dense/rec.py"):   # no driver types a configuration's NAME either
            s = open(os.path.join(HERE, f), encoding="utf-8").read()
            self.assertNotRegex(s, r"CONFIGS\[[\"']|mean/(?:g3|shipped|target)|pooled_(?:g3|off|shipped)|(?:req|key_of|scope_of|j_per_seed)\((?:\"builtin\"|[^\n\",]+), [^\n\",]+, \"(?:g3|off|shipped|target)\"", f)
            self.assertNotRegex(s, r"\"(?:g3|off)\", \"(?:off|shipped)\"|cfg = \"|\btune\([^\n]*\"(?:g3|off|shipped|target)\"", f)
        for f in ("tune_driver.py", "edge_search.py", "proof.sh", "../gpu/dense/rec.py"):
            self.assertNotRegex(open(os.path.join(HERE, f), encoding="utf-8").read(), r"--no-fill-swing[\"', ]+--no-estimates", f)
        r = subprocess.run([sys.executable, "-B", os.path.join(HERE, "ship_config.py"), "--print-config", "off"], capture_output=True, text=True)
        self.assertEqual(r.stdout.strip(), "--ship legacy --stealth off")

    def test_the_recorder_of_proof_boards_plays_the_games_configurations(self):
        """tools/gpu/dense/rec.py --print: every command says the mode, the cells train, the pooled runs are the gates, and the rules no shipped road reaches have a row."""
        for w in ("builtin", "LoreRim", "Tuxborn", "Vanilla"):
            open(os.path.join(self.d, "potworth-%s.txt" % w), "w").close()
        env = dict(os.environ, MFO_LIST_CACHE=list_cache(self.d))
        two = fake_sim(os.path.join(self.d, "two"), self.t.hash, self.t.game, target=self.t.target)
        lines = {}
        for mode in C.MODES:
            r = subprocess.run([sys.executable, "-B", os.path.join(HERE, "../gpu/dense/rec.py"), "--bin", two, "--out", self.d, "--ship", mode, "--print"], capture_output=True, text=True, env=env)
            self.assertEqual(r.returncode, 0, r.stderr[-400:])
            lines[mode] = {l.split()[0]: l.split() for l in r.stdout.splitlines()}
            for name, l in lines[mode].items():
                self.assertEqual(l[l.index("--ship") + 1], mode, name)
                sets = l[l.index("--ship-set") + 1] if "--ship-set" in l else ""
                self.assertEqual(sets, {"extra.taunt": "taunt=on", "extra.taunt-mortal": "taunt=on,fillMortal=on", "extra.legacy-roads": "sneakInCombat=on,hideRoad=on"}.get(name, ""), name)
        last = lambda l: [y for x, y in zip(l, l[1:]) if x == "--ship"][-1]
        for mode, gate in (("game", "target"), ("target", "game")):
            for name, l in lines[mode].items():
                pooled = name in ("tune.LoreRim", "tune.Tuxborn", "tune.Vanilla", "tune.target", "tune.shipped")
                self.assertEqual(last(l), gate if pooled else mode, name)
            self.assertIn("tune." + ("target" if mode == "game" else "shipped"), lines[mode])
        self.assertIn("--follower-death", lines["game"]["extra.taunt-mortal"])
        self.assertIn("--no-estimates", lines["legacy"]["tune.shipped"])            # the old corpus is still there
        old = fake_sim(os.path.join(self.d, "older"), "a" * 16, dict(self.t.game, fillSwing="off"))
        r = subprocess.run([sys.executable, "-B", os.path.join(HERE, "../gpu/dense/rec.py"), "--bin", old, "--out", self.d, "--print"], capture_output=True, text=True, env=env)
        self.assertNotEqual(r.returncode, 0)                                        # a recorder of another game records nothing
        self.assertIn("fillSwing", r.stdout + r.stderr)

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
        key = lambda: T.key_of("builtin", "knight", C.gates()[0], [], None, None)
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
        self.assertIn("bIausRunOrderRoad", [x["key"] for x in rec["unmodelled"]])
        self.assertIn("bIausRunOrderRoad", "\n".join(C.summary_lines(rec)))
        self.assertIn("`shipped` trains", "\n".join(C.summary_lines(rec)))
        stale = fake_sim(os.path.join(self.d, "stale"), "a" * 16, dict(self.t.game, fillSwing="off"))
        with self.assertRaises(SystemExit):
            C.start(stale, "game", "", accept="b" * 16, say=said.append)        # another hash accepts nothing
        rec2 = C.start(stale, "game", "", accept="a" * 16, say=said.append)     # said and recorded
        self.assertTrue(any("fillSwing" in f for f in rec2["accepted"]))
        self.assertIn("fillSwing", "\n".join(C.summary_lines(rec2)))
        with self.assertRaises(SystemExit):
            C.start(self.sim, "game", "", accept="a" * 16, say=said.append)     # an accept nobody needs is a mistake
        dead = fake_sim(os.path.join(self.d, "dead"), self.t.hash, self.t.game)
        s = open(dead).read().replace("sorted(v.items())", "sorted(dict(v, **({'hideRoad': 'unplayable'} if m == 'target' else {})).items())")
        open(dead, "w").write(s)
        with self.assertRaisesRegex(SystemExit, "hideRoad"):
            C.start(dead, "target", "", say=said.append)
        with self.assertRaisesRegex(SystemExit, "gate configuration `target`.*hideRoad"):   # found at the start, not hours in at the first gate
            C.start(dead, "game", "", say=said.append)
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
        self.assertIn("--new-args", r.stderr)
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

    def test_sim_flags_that_move_the_games_switches_stop_the_driver(self):
        out = os.path.join(self.d, "out")
        moves = fake_sim(os.path.join(self.d, "moves"), self.t.hash, self.t.game)
        s = open(moves).read().replace("sorted(v.items())", "sorted(dict(v, **({'fillSwing': 'off'} if '--no-fill-swing' in a else {})).items())")
        open(moves, "w").write(s)
        run = lambda *more: subprocess.run([sys.executable, "-B", os.path.join(HERE, "tune_driver.py"), "--bin", moves, "--out", out, "--world", "v3", "--worlds", "builtin", "--stages", "summary",
                                            "--store", os.path.join(self.d, "s.sqlite"), "--ship", "game"] + list(more), capture_output=True, text=True)
        r = run("--sim-flags=--no-fill-swing")
        self.assertNotEqual(r.returncode, 0, r.stdout)
        self.assertIn("fillSwing on -> off", r.stderr)
        self.assertIn("--ship-set", r.stderr)
        self.assertFalse(os.path.exists(os.path.join(out, "summary.json")))
        self.assertFalse(os.path.exists(moves + ".ran"))
        self.assertEqual(run().returncode, 0)

    def test_configurations_of_one_command_run_once_and_count_for_each_name(self):
        saved = (T.STORE, T.POOL, T.run_chunk, T.REUSER, T.SUMMARY, T.CFG)
        ran = []

        def chunk(k, cmd, seeds):
            ran.append((k, tuple(seeds)))
            T.STORE.put_rows(k, {s: (float(s), 0.0, 0.0) for s in seeds}, storemod.tag_of_key(k))
        try:
            T.A = types.SimpleNamespace(bin=self.sim, world="v3", builtin_worth="", worlds=["builtin"], store_only=False)
            T.run_chunk, T.REUSER, T.SUMMARY = chunk, None, {}
            T.POOL = T.cf.ThreadPoolExecutor(max_workers=2)
            for mode, one, runs in (("legacy", False, 3), ("game", False, 2), ("game", True, 1)):
                C.use(mode, "", "h1", one=one)
                T.STORE = storemod.Store(os.path.join(self.d, "%s%d.sqlite" % (mode, one)))
                del ran[:]
                got = T.jmany([T.req("builtin", "knight", g, [], (1, 2)) for g in T.CONFIGS])
                self.assertEqual(len(ran), runs, mode)
                self.assertEqual(got, [got[0]] * len(T.CONFIGS))
                self.assertEqual([x[0] for x in got[0]], [1.0, 2.0])
            self.assertEqual({T.key_of("builtin", "knight", g, [], None, None) for g in T.CONFIGS}, {T.key_of("builtin", "knight", "shipped", [], None, None)})
            self.assertEqual(C.shared_names(), {"target": "shipped"})
            self.assertEqual(C.start(self.sim, "game", "", say=lambda m: None)["same_run"], {"target": "shipped"})   # a target with nothing more than the game: one run
            two = fake_sim(os.path.join(self.d, "two"), self.t.hash, self.t.game, target=self.t.target)
            self.assertNotIn("same_run", C.start(two, "game", "", say=lambda m: None))
            self.assertNotIn("same_run", C.start(self.sim, "legacy", "", say=lambda m: None))
        finally:
            if T.POOL is not saved[1]:
                T.POOL.shutdown()
            T.STORE, T.POOL, T.run_chunk, T.REUSER, T.SUMMARY, T.CFG = saved


@unittest.skipUnless(SIM_BIN, "MFO_SIM_BIN names no simulator")
class GuardSettings(unittest.TestCase):
    def test_a_list_without_the_guard_settings_is_refused_under_game_and_plays_under_legacy(self):
        """Load.h: how a fighter guards himself is the list's own (fCombatBlock*), never a default played in silence."""
        with tempfile.TemporaryDirectory() as d:
            f = os.path.join(list_cache(d), "Vanilla.sim.json")
            b = json.load(open(f))
            os.remove(f)   # the link, not this machine's file
            del b["gmst"]["fCombatBlockChanceMax"]
            json.dump(b, open(f, "w"))
            run = lambda ship: subprocess.run([SIM_BIN, "--ship", ship, "--list", f, "--potion-worth", "legacy", "--classes", "knight", "--seeds", "1", "--fights", "1", "--no-json"], capture_output=True, text=True)
            r = run("game")
            self.assertEqual((r.returncode, "does not hold fCombatBlockChanceMax" in r.stderr), (2, True), r.stderr[-300:])
            self.assertEqual(run("legacy").returncode, 0)

    def test_a_list_without_the_selector_settings_is_refused_while_the_foes_choose_by_them(self):
        """FoeAi.h FoeMissing: a rule of the foes in force names the settings it reads; the lab's needs none."""
        with tempfile.TemporaryDirectory() as d:
            f = os.path.join(list_cache(d), "Vanilla.sim.json")
            b = json.load(open(f))
            os.remove(f)
            del b["gmst"]["fCombatSelectTargetSwitchUpdateTime"]
            json.dump(b, open(f, "w"))
            run = lambda v: subprocess.run([SIM_BIN, "--ship", "legacy", "--ship-set", "foeTarget=" + v, "--list", f, "--potion-worth", "legacy", "--classes", "knight", "--seeds", "1", "--fights", "1", "--no-json"], capture_output=True, text=True)
            r = run("engine")
            self.assertEqual((r.returncode, "does not hold fCombatSelectTargetSwitchUpdateTime" in r.stderr), (2, True), r.stderr[-300:])
            r = run("lab")
            self.assertEqual((r.returncode, "foes=" in r.stderr), (0, False), r.stderr[-300:])

    def test_a_list_without_its_attacks_is_refused_while_the_foes_strike_by_them(self):
        """Load.h AttackBook: <list>.attacks.json (extract_attacks.py) says which blows a race has and how long they take. A made-up default is never played in silence."""
        with tempfile.TemporaryDirectory() as d:
            f = os.path.join(list_cache(d), "Vanilla.sim.json"); side = os.path.join(os.path.dirname(f), "Vanilla.attacks.json")
            if os.path.lexists(side): os.remove(side)
            run = lambda sw: subprocess.run([SIM_BIN, "--ship", "legacy", "--ship-set", sw, "--list", f, "--potion-worth", "legacy", "--classes", "knight", "--seeds", "1", "--fights", "1", "--no-json"], capture_output=True, text=True)
            for sw in ("foeAttack=engine", "foeAttackPick=engine", "foeBash=engine"):
                r = run(sw)
                self.assertEqual((r.returncode, "Vanilla.attacks.json is missing" in r.stderr), (2, True), r.stderr[-300:])
            for sw in ("foeAttack=lab", "foeGroup=engine"): self.assertEqual(run(sw).returncode, 0, sw)
            for old in (1, 2):   # 1: written before the attack angle and the actors' own records; 2: before the attack window's end
                json.dump({"attacksSchema": old, "races": {}, "actors": {}, "tables": []}, open(side, "w")); r = run("foeAttack=engine")
                self.assertEqual((r.returncode, "older than attacksSchema 3" in r.stderr), (2, True), r.stderr[-300:])
            json.dump({"attacksSchema": 3, "races": {}, "actors": {}, "tables": []}, open(side, "w"))
            self.assertEqual(run("foeAttack=engine").returncode, 0)
            r = run("hitRule=engine"); self.assertEqual((r.returncode, "older than attacksSchema 4" in r.stderr), (2, True), r.stderr[-300:])   # 3: before the clips' movement
            json.dump({"attacksSchema": 4, "races": {}, "actors": {}, "tables": []}, open(side, "w")); self.assertEqual(run("hitRule=engine").returncode, 0)

    def test_the_mode_line_names_the_foe_rules_in_force(self):
        r = subprocess.run([SIM_BIN, "--ship-set", "foeTarget=engine,foeAttack=engine,foeAttackPick=engine,foeGroup=engine,foeBash=engine,foeRanged=engine,foeCast=engine,foeFlee=engine", "--classes", "knight", "--seeds", "1", "--fights", "1", "--no-json"], capture_output=True, text=True)
        self.assertIn(" foes=" + ",".join(n + ":engine(unfitted)" for n in ("foeTarget", "foeAttack", "foeAttackPick", "foeGroup", "foeBash", "foeRanged", "foeCast", "foeFlee")), r.stderr)


@unittest.skipUnless(SIM_BIN, "MFO_SIM_BIN names no simulator")
class FoeMix(unittest.TestCase):
    """FoeMix.h: how the foes of a fight behave. The draw, the readers and the sums are rows of --ship-test; here is what a run says and refuses."""
    RULES = "foeTarget=engine,foeAttack=engine,foeAttackPick=engine,foeGroup=engine,foeBash=engine,foeRanged=engine,foeCast=engine,foeFlee=engine"

    def play(self, ship, *a):
        return subprocess.run([SIM_BIN, "--ship-set", ship, "--classes", "knight", "--fights", "2", "--threads", "4"] + list(a), capture_output=True, text=True)

    @staticmethod
    def ways(out):
        """[[seed, behaviour, scenario fights, their U, natural fights, their U, party wins, player dead]]"""
        return [ln.split()[1:] for ln in out.splitlines() if ln.startswith("WAY ")]

    def test_it_is_refused_without_the_rules_it_varies(self):
        for drop, word in (("foeTarget", "lab"), ("foeAttack", "lab"), ("foeGroup", "off")):
            r = self.play(self.RULES.replace(drop + "=engine", drop + "=" + word) + ",foeMix=on", "--seeds", "1", "--no-json")
            self.assertEqual((r.returncode, "REFUSED: foeMix" in r.stderr, "HEADLINE" in r.stdout), (2, True, False), r.stderr[-300:])
        r = self.play(self.RULES, "--seeds", "1", "--no-json", "--foe-way", "hold-none")   # named, but the switch is off
        self.assertEqual((r.returncode, "REFUSED: " in r.stderr), (2, True), r.stderr[-300:])
        r = self.play(self.RULES + ",foeMix=on", "--seeds", "1", "--no-json", "--foe-way", "hold-some")
        self.assertEqual((r.returncode, "hold-some" in r.stderr), (2, True), r.stderr[-300:])

    def test_a_run_says_what_it_drew_and_how_each_went(self):
        r = self.play(self.RULES + ",foeMix=on", "--seeds", "1,2", "--no-json")
        self.assertEqual(r.returncode, 0, r.stderr[-300:])
        self.assertIn("foeMix:drawn", r.stderr)
        w = self.ways(r.stdout)
        self.assertEqual({x[0] for x in w}, {"1", "2"})
        self.assertNotIn("pick-weakest", r.stdout)
        for seed in ("1", "2"):
            n = {x[1]: int(x[2]) + int(x[4]) for x in w if x[0] == seed}
            self.assertGreater(n["all"], 0)
            for axis in ("hold-", "pick-", "eager-"): self.assertEqual(sum(v for k, v in n.items() if k.startswith(axis)), n["all"], axis)
        self.assertIn("HOW THE FOES FOUGHT (foeMix:drawn", r.stdout)
        # every fight of the headline is in the table: its J is the headline's
        head = [float(ln.split("J=")[1].split()[0]) for ln in r.stdout.splitlines() if ln.startswith("SEED ")]
        mine = [0.5 * float(x[3]) + 0.5 * float(x[5]) for x in w if x[1] == "all"]
        self.assertEqual(len(head), 2)
        self.assertTrue(all(abs(a - b) < 0.011 for a, b in zip(head, mine)), (head, mine))

    def test_an_empty_half_is_a_dash_and_both_are_counted(self):   # MFO-B1245: it read 0.00, a value a fight can have
        w = self.ways(self.play(self.RULES + ",foeMix=on", "--seeds", "1,2,3,4", "--no-json").stdout)   # two natural fights a seed: some behaviour meets none
        self.assertTrue([x for x in w if x[4] == "0"], w)
        for x in w:
            self.assertEqual((x[3] == "-", x[5] == "-"), (x[2] == "0", x[4] == "0"), x)

    def test_the_table_says_itself_and_its_hash_names_the_run(self):   # MFO-B1243, MFO-B1240: one reader (tune_driver.py foe_ways)
        r = subprocess.run([SIM_BIN, "--print-foe-ways"], capture_output=True, text=True)
        rows = [ln.split() for ln in r.stdout.splitlines()]
        self.assertEqual((r.returncode, rows[0][0], len(rows[0][1])), (0, "FOEWAYS", 8))
        self.assertTrue(all(len(x) == 6 and x[0] == "FOEWAY" and x[5] in ("engine", "varied", "heldout") for x in rows[1:]), rows)
        self.assertEqual({x[2]: x[5] for x in rows[1:]}, {"hold-engine": "engine", "hold-none": "varied", "hold-all": "varied", "pick-engine": "engine", "pick-spread": "varied", "pick-weakest": "heldout",
                                                          "eager-engine": "engine", "eager-low": "varied", "eager-high": "varied"})
        mark = "+foe-ways=" + rows[0][1]
        self.assertIn(mark, self.play(self.RULES + ",foeMix=on", "--seeds", "1", "--no-json").stdout)
        self.assertNotIn("foe-ways", self.play(self.RULES, "--seeds", "1", "--no-json").stdout)

    def test_the_held_out_one_comes_only_by_its_name(self):
        r = self.play(self.RULES + ",foeMix=on", "--seeds", "1", "--no-json", "--foe-way", "pick-weakest")
        self.assertEqual(r.returncode, 0, r.stderr[-300:])
        self.assertIn("foeMix:pick-weakest", r.stderr)
        self.assertEqual({x[1] for x in self.ways(r.stdout)}, {"all", "hold-engine", "pick-weakest", "eager-engine"})
        self.assertIn("+foe-way=pick-weakest", r.stdout)

    def test_the_engines_behaviour_by_name_is_the_engines_rules(self):
        """Fight for fight: the metrics of both runs."""
        with tempfile.TemporaryDirectory() as d:
            a, b = os.path.join(d, "a"), os.path.join(d, "b")
            self.assertEqual(self.play(self.RULES, "--seed", "3", "--no-json", "--baseline", a).returncode, 0)
            r = self.play(self.RULES + ",foeMix=on", "--seed", "3", "--no-json", "--foe-way", "engine", "--baseline", b)
            self.assertEqual(r.returncode, 0, r.stderr[-300:])
            va, vb = ([ln for ln in open(f).read().splitlines() if not ln.startswith("#meta")] for f in (a, b))   # the first line names the run
            self.assertGreater(len(va), 1000)
            self.assertEqual(va, vb)

    def test_the_results_file_carries_them_only_when_drawn(self):
        with tempfile.TemporaryDirectory() as d:
            for on in (False, True):
                f = os.path.join(d, "r%d.json" % on)
                r = self.play(self.RULES + (",foeMix=on" if on else ""), "--seed", "1", "--json", f)
                self.assertEqual(r.returncode, 0, r.stderr[-300:])
                j = json.load(open(f))
                self.assertEqual("foe_ways" in j, on)
            w = {x["name"]: x for x in j["foe_ways"]}
            self.assertEqual(sum(w[n]["fights"] for n in w if n.startswith("pick-")), w["all"]["fights"])
            self.assertTrue(all(set(x) == {"axis", "name", "share", "fights", "scenarios", "naturals", "j", "j_se", "team_win", "team_win_se", "player_dead", "player_dead_se"} for x in w.values()))
            self.assertTrue(all(x["scenarios"] + x["naturals"] == x["fights"] for x in w.values()))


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
        x = v("--ship", "game", "--stealth", "g3")
        self.assertEqual((x["hideRoad"], x["sneakInCombat"]), ("on", "on"))
        self.assertEqual(v("--ship-set", "lineOfFire=off", "--world", "v4", "--t2", "on")["lineOfFire"], "off")   # a rebuilt switch struct does not lose it
        x = v("--no-estimates")
        self.assertEqual({x[k] for k in ("fillArmor", "fillHit", "fillLoss", "fillSpells")}, {"off"})
        x = v("--ship", "game", "--ship-set", "chaseMax=2500", "--ship", "target")   # the gate configuration of a round with --ship-set
        self.assertEqual((x["chaseMax"], x["hideRoad"]), ("2500", "on"))
        self.sim("--ship", "bogus", rc=2)
        self.sim("--ship-set", "nope=1", rc=2)
        for bad in ("chaseMax=1.5", "chaseMax=-1", "aimScout=2.5", "taunt=maybe"):
            self.sim("--ship-set", bad, rc=2)
        self.sim("--ship", "target", "--print-choosable")

    def test_the_split_roads_the_numbers_and_the_charges(self):
        """--ship-test (ShipTest.h): one row per part of SG-4, on the binary itself."""
        for mode in ("legacy", "game"):
            r = self.sim("--no-json", "--ship", mode, "--ship-test")
            self.assertRegex(r.stdout, r"SHIP-TEST \d{2,} rows, failed 0")

    def test_the_clothes_and_the_attribute_split(self):
        """--gear-test (GearTest.h), and what the command line refuses. The built-in world has no gear data: gear on is gear off there."""
        for mode in ("legacy", "game"):
            self.assertRegex(self.sim("--no-json", "--ship", mode, "--gear-test").stdout, r"GEAR-TEST \d{2,} rows, failed 0")
        for bad in (("--gear-swap", "nose=none"), ("--gear-swap", "ring"), ("--gear-set", "nope=1"), ("--gear-k", "-1"), ("--gear-swap", "ring=none"), ("--ship-set", "gear=on,gearJudge=fitted"),
                    ("--ship-set", "gear=on", "--gear-set", "goldTie=1"), ("--ship-set", "gear=on,gearJudge=fitted", "--gear-set", "fromWearer=1"), ("--ship-set", "gear=on", "--gear-file", "/nonexistent.gear.json")):
            self.sim(*bad, "--classes", "mage", "--seeds", "1", "--fights", "1", "--no-json", rc=2)
        a = ("--no-json", "--classes", "mage-off", "--fights", "6", "--seeds", "1,2")
        body = lambda *x: [l for l in self.sim(*(a + x)).stdout.splitlines() if l.startswith("SEED")]
        self.assertEqual(body("--ship-set", "gear=on"), body())
        self.assertNotEqual(body("--ship-set", "hmsSplit=on"), body())

    def test_the_base_arms_table_is_what_stands_before_the_marker(self):
        """MFO-B1156, the command line: --set, --curve and --rows before --base-ends are everybody's, what follows is the subject's alone. The knight's mates and the player are T1 cells."""
        a = ("--no-json", "--ship", "game", "--classes", "knight", "--fights", "12", "--seeds", "1,2")
        body = lambda *x: [l for l in self.sim(*(a + x)).stdout.splitlines() if l.startswith("SEED")]
        rows = ("--rows", "melee=" + self.sim("--print-rows", "melee").stdout.strip().split(";")[0])
        plain, S, C2 = body(), ("--set", "aw.0=0.3,w.0.3=3"), ("--curve", "melee:family.0=0.3", "--curve", "ranged:family.0=0.3", "--curve", "mage:family.4=0.3")
        self.assertEqual(body("--base-ends"), plain)                                             # both arms the same: nothing moves
        self.assertEqual(body("--ship-set", "matesBase=off"), plain)                             # and on the compiled table it is the game of before
        for v in (S, C2):
            alone, everybody = body(*v), body(*v, "--base-ends")
            self.assertEqual(body("--base-ends", *v), alone)                                     # no marker = the compiled base
            self.assertEqual(body(*v, "--mates", "same"), everybody)
            self.assertEqual(body("--base-ends", *v, "--base-ends"), everybody)                  # the last marker stands
            self.assertNotEqual(everybody, alone)
        self.assertNotEqual(body(*S), plain)                                                     # the subject reads a shared value ...
        self.assertEqual(body(*C2), plain)                                                       # ... and no row of another class, whoever stands beside him
        self.assertEqual(body(*rows), plain)
        two = ("--ship-set", "playerFollower=off") + S + ("--base-ends",)                         # both arms on one table: without the player's change the game of before
        self.assertEqual(body(*two), body(*two, "--ship-set", "matesBase=off"))
        self.assertNotEqual(body(*S, "--base-ends"), body(*S, "--base-ends", "--ship-set", "matesBase=off"))   # the player left the compiled table
        t = ("--mode", "table") + rows                                                           # the gambit rows of a mate
        self.assertNotEqual(body(*t, "--base-ends"), body(*t))
        self.assertEqual(body(*t), body("--mode", "table"))
        self.sim("--mates", "nope", rc=2)

    def test_two_switches_say_what_one_stealth_level_said(self):
        a = ("--no-json", "--classes", "thief", "--fights", "6", "--seeds", "1,2", "--world", "v3")
        out = lambda *x: storemod.norm_output(self.sim(*(a + x)).stdout)
        body = lambda s: [l for l in s.splitlines() if l.startswith("SEED")]
        for level, sets in (("off", "hideRoad=off,sneakInCombat=off"), ("hide", "hideRoad=off,sneakInCombat=on"), ("g3", "hideRoad=on,sneakInCombat=on")):
            x, y = body(out("--stealth", level)), body(out("--ship-set", sets))
            self.assertEqual(len(x), 2)
            self.assertEqual(x, y, level)


def uses_text():
    """A --list-uses text with every shape all_knobs reads, the taunt's among them."""
    L = ["", "USE 0 attack 1 range Lin 0.8 0.2 0 1", "USE 2 taunt 26 self_hp Logi 10 0.45 0 1", "USE 2 taunt 25 taunted Bin 0 1 0 1", "USE 2 taunt 62 survive Lin 1 0.1 0 1.995",
         "USE 2 taunt 69 taunt_chance Lin 0.8 0.2 0 1", "USE 2 taunt 75 mortal Lin 0.9 0.3 0 1", "USE 19 block 88 guard_line Bin 1 2 0 1", "USE 19 block 4 on_me Lin 0.8 0.2 0 1"]
    L += ["USE 1 power_attack %d x%d Lin 0.8 0.2 0 1" % (100 + i, i) for i in range(50)]
    return "\n".join(L + ["FAMILY 0 attack 1", "FAMILY 2 taunt 0.75", "FAMILY 19 block 1", ""])


class TauntOff(unittest.TestCase):
    """Slice SG-2, the driver's part: a round of a game without the taunt."""
    def setUp(self):
        self.saved = (dict(C.STATE), T.A, T.CFG, T.POOL, T.text_run, dict(T.NOT_TRAINED), T.LIVE)
        T.A = types.SimpleNamespace(bin="/x/sim", world="v3", builtin_worth="", worlds=["builtin"], knobs=None)
        T.CFG = dict(T.CFG or T.FULL, floor_seeds=2)
        T.POOL = T.cf.ThreadPoolExecutor(max_workers=2)
        T.LIVE = None
        T.NOT_TRAINED.clear()

    def tearDown(self):
        T.POOL.shutdown()
        st, T.A, T.CFG, T.POOL, T.text_run, nt, T.LIVE = self.saved
        C.STATE.clear()
        C.STATE.update(st)
        T.NOT_TRAINED.clear()
        T.NOT_TRAINED.update(nt)

    def taunt(self, on):
        C.use("legacy", "" if on else "taunt=off", "h", [] if on else ["taunt"])

    def test_the_floor_is_not_measured_and_no_number_stands_in_for_it(self):
        ran = []
        T.text_run = lambda key, cmd, world=None, check=None: ran.append(cmd) or "knight|natural|guard2%=0\nknight|natural|inc2/f=0\nknight|natural|guardAll%=40\nknight|natural|inc/f=3\nknight|strong1|guardAll%=60\nknight|strong1|inc/f=1\n"
        self.taunt(False)
        self.assertEqual(T.knight_floor("builtin", "knight", []), {"measured": False, "why": "taunt off"})
        self.assertEqual(ran, [])                                  # a gate does not pay for a run nobody reads
        fl = T.knight_floor("builtin", "knight", [], report=True)
        self.assertEqual(fl, {"measured": False, "why": "taunt off", "guardAll": {"g3": 45.0, "shipped": 45.0}})
        row = {}
        self.assertEqual(T.floor_fails(fl, fl, row, "knight/builtin", lambda *a: "FAIL"), [])
        self.assertEqual(row, {"knight/builtin": "not measured: taunt off"})
        self.taunt(True)
        with self.assertRaisesRegex(RuntimeError, "the tally is empty"):   # trap T7: a round with the taunt and nothing measured still stops
            T.knight_floor("builtin", "knight", [])
        T.text_run = lambda key, cmd, world=None, check=None: "knight|natural|guard2%=55\nknight|natural|inc2/f=2\n"
        fl = T.knight_floor("builtin", "knight", [])
        self.assertEqual((fl["g3"], fl["shipped"]), (55.0, 55.0))
        self.assertEqual(T.floor_fails(dict(fl, g3=70.0), fl, {}, "k", lambda g, a, b: "%s %.0f %.0f" % (g, a, b)), ["g3 70 55"])

    def test_no_taunt_weight_is_in_any_search(self):
        T.text_run = lambda key, cmd, world=None, check=None: uses_text()
        mine = lambda names: sorted(n for n in names if n.startswith("taunt.") or n in ("family.taunt", "t.tauntCd") or "guard_line" in n)
        self.taunt(True)
        on = {k[0] for k in T.all_knobs()[0]}
        self.assertGreater(len(mine(on)), 8)
        self.taunt(False)
        off = {k[0] for k in T.all_knobs()[0]}
        self.assertEqual(mine(off), [])
        self.assertEqual(on - off, set(mine(on)))                  # and nothing else left the search
        self.assertIn("block.on_me.a", off)
        frozen = T.NOT_TRAINED["taunt off"]
        for n in ("taunt.self_hp", "taunt.survive", "taunt.mortal", "taunt.taunt_chance", "taunt.taunted", "family.taunt", "block.guard_line"):
            self.assertIn(n, frozen)
        self.assertTrue(T.not_searched("t.tauntCd"))
        import edge_search as E
        self.assertEqual([p for p in E.class_params("knight") if p[0].startswith("guardLine")], [])
        E.run_sim, was = (lambda extra: uses_text()), E.run_sim
        try:
            self.assertEqual([k[0] for k in E.all_knobs()[0] if k[0].startswith("taunt.") or "guard_line" in k[0]], [])
        finally:
            E.run_sim = was
        self.taunt(True)
        self.assertEqual(len([p for p in E.class_params("knight") if p[0].startswith("guardLine")]), 1)

    def test_his_taunts_bands_count_neither_for_nor_against_the_card(self):
        self.assertEqual(set(T.taunt_bands()), {"taunt_per_min", "guard2%"})
        named = {b[0] for c in T.load_cards().values() for b in c["bands"] if "taunt" in b[0] or b[0].startswith("guard")}
        self.assertEqual(named, set(T.taunt_bands()))              # a new band on his taunt must be listed in Playstyles.h kTauntBands
        good = {"contact%": (70.0, 1.0), "pDist": (300.0, 5.0), "b.melee": (50.0, 1.0), "powShare%": (10.0, 1.0), "retreat%": (0.0, 0.0), "taunt/min": (0.0, 0.0), "guard2%": (0.0, 0.0)}
        self.taunt(False)
        self.assertEqual(T.persona("knight", good)[0], 100.0)
        rows = {x["metric"]: x["verdict"] for x in T.card_potion_read("knight", good, good)["card"]}
        self.assertEqual({m for m, v in rows.items() if v == "not measured: taunt off"}, set(T.taunt_bands()))
        self.taunt(True)
        self.assertLess(T.persona("knight", good)[0], 100.0)

    def test_the_summary_names_what_was_not_trained(self):
        with tempfile.TemporaryDirectory() as d:
            was, T.SUMMARY = T.SUMMARY, {"stages": {"floor": {"knight/builtin": {"measured": False, "why": "taunt off", "guardAll": {"g3": 45.0, "shipped": 44.0}}}}, "open_decisions": [], "auto_decisions": []}
            T.A = types.SimpleNamespace(out=d, worlds=["builtin"], decisions="auto", train_world="builtin")
            try:
                self.taunt(False)
                T.not_searched("taunt.range")
                T.save_summary()
                S, md = json.load(open(os.path.join(d, "summary.json"))), open(os.path.join(d, "summary.md")).read()
                self.assertEqual((S["not_trained"], S["bands_not_measured"]), ({"taunt off": ["taunt.range"]}, {"taunt off": ["guard2%", "taunt_per_min"]}))
                self.assertIn("Not trained this round: taunt off", md)
                self.assertIn("not measured (taunt off)", md)
                self.assertIn("| knight/builtin | 45.0 | 44.0 |", md)
            finally:
                T.SUMMARY = was


@unittest.skipUnless(SIM_BIN, "MFO_SIM_BIN names no simulator")
class CostBinary(unittest.TestCase):
    """Slice SG-3 on the built simulator. The numbers themselves: --cost-test (CostTest.h)."""

    def test_the_rows(self):
        r = subprocess.run([SIM_BIN, "--no-json", "--cost-test"], capture_output=True, text=True)
        self.assertEqual((r.returncode, r.stdout.count("FAIL")), (0, 0), r.stdout)

    def test_the_switches_by_word_and_by_share(self):
        ask = lambda *a: ST.ask(SIM_BIN, a)["values"]
        old, new = ask("--ship", "legacy"), ask("--ship", "game")
        self.assertEqual([old[k] for k in ("costCurve", "costParity", "novicePerk", "reserve")], ["lab", "off", "off", "0"])
        self.assertEqual([new[k] for k in ("costCurve", "costParity", "novicePerk", "reserve")], ["engine", "on", "on", "0"])
        v = ask("--ship", "game", "--ship-set", "costCurve=lab,reserve=0.25")
        self.assertEqual((v["costCurve"], v["costParity"], v["reserve"]), ("lab", "on", "0.25"))
        for bad in ("costCurve=other", "reserve=0.95", "reserve=x", "tauntMaxFoes=1.5"):
            self.assertEqual(subprocess.run([SIM_BIN, "--ship-set", bad, "--print-shipped"], capture_output=True).returncode, 2, bad)


@unittest.skipUnless(SIM_BIN, "MFO_SIM_BIN names no simulator")
class TauntBinary(unittest.TestCase):
    """Slice SG-2 on the built simulator: with the taunt off no follower ever taunts, on any road. Every check is also shown to see a taunt when it is on."""
    OFF = ("--ship", "game")
    TANKS = "knight,great-knight,templar,ebony-warrior,saint"

    def out(self, *a):
        r = subprocess.run([SIM_BIN, "--no-json", "--threads", "8"] + list(a), capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr[-400:])
        return r.stdout

    def cells(self, *a):
        m = {}
        for c, b, k, v in re.findall(r"^([a-z0-9-]+)\|([a-z0-9]+)\|([^=\n]+)=([-0-9.e+]+)$", self.out("--rating", "0", "--world", "v3", "--baseline", "/dev/stdout", *a), re.M):
            m.setdefault((c, b), {})[k] = float(v)
        return m

    def test_no_cell_taunts_in_iaus_or_table_mode(self):
        for more in (("--classes", "beta1", "--fights", "2"), ("--classes", self.TANKS, "--parked", "--unfinished", "--fights", "3"), ("--classes", "knight,melee-off", "--mode", "table", "--fights", "3")):
            with self.subTest(more):
                off, on = self.cells(*self.OFF, *more), self.cells(*more)
                self.assertEqual({k: v["taunt/min"] for k, v in off.items() if v["taunt/min"] != 0.0}, {})
                self.assertEqual([k for k, v in off.items() if v.get("a.taunt", 0.0) != 0.0], [])
                self.assertGreater(sum(v["taunt/min"] for v in on.values()), 0.0)
        a = ("--rating", "0", "--world", "v3", "--classes", "beta1", "--fights", "2")
        self.assertNotRegex(self.out(*self.OFF, *a), r"\btaunt=\d")          # the action histogram
        self.assertRegex(self.out(*a), r"\btaunt=\d")

    def test_no_row_and_no_library_row(self):
        for c in self.TANKS.split(","):
            self.assertNotIn("act.taunt", self.out(*self.OFF, "--unfinished", "--parked", "--print-rows", c))
        self.assertIn("act.taunt", self.out("--print-rows", "knight"))

    def test_the_oracle_is_offered_none(self):
        a = ("--classes", "knight", "--seed", "6001", "--fights", "1", "--rating", "0", "--class-oracle", "1", "--gap-scenarios", "0", "--oracle-subject-only", "--oracle-ceiling", "4", "--oracle-h", "4", "--world", "v3", "--oracle-dump")
        with tempfile.TemporaryDirectory() as d:
            for args, sees in ((self.OFF, False), ((), True)):
                p = os.path.join(d, "dump%d" % sees)
                self.out(*args, *a, p)
                t = open(p).read()
                self.assertGreater(len(t), 1000)
                self.assertEqual("taunt" in t, sees)

    def test_the_card_agrees_with_the_drivers(self):
        """The simulator's persona with the taunt off = the driver's reading of the same card."""
        saved = dict(C.STATE)
        try:
            for args, off in ((self.OFF, ["taunt"]), ((), [])):
                C.use("legacy", "", "h", off)
                t = self.out(*args, "--world", "v3", "--classes", "knight", "--fights", "8", "--rating", "0", "--class-oracle", "1", "--gap-scenarios", "0", "--oracle-ceiling", "4", "--oracle-h", "4", "--baseline", "/dev/stdout")
                m = {k: (float(v), 0.0) for k, v in re.findall(r"^knight\|natural\|([^=\n]+)=([-0-9.e+]+)$", t, re.M) if float(v) >= 0}
                self.assertAlmostEqual(T.persona("knight", m)[0], float(re.search(r"^SHAPE knight .*pers\.I ([-0-9.]+)", t, re.M).group(1)), delta=0.06)
                self.assertEqual(len(re.findall(r"^SHAPEBAND knight .*not measured: taunt off$", t, re.M)), 2 if off else 0)
        finally:
            C.STATE.clear()
            C.STATE.update(saved)

    def test_the_reach_and_the_cap_are_the_games(self):
        n = lambda sets, k: sum(v[k] for v in self.cells("--ship-set", sets, "--classes", "knight", "--fights", "12").values())
        self.assertGreater(n("taunt=on,tauntReach=1024,tauntMaxFoes=4", "inc2/f"), 0.0)
        self.assertGreater(n("tauntMaxFoes=1", "taunt/min"), 0.0)
        self.assertEqual(n("tauntMaxFoes=1", "inc2/f"), 0.0)       # one foe a taunt, and no second taunt while one is pinned: never two on him
        self.assertEqual(n("tauntReach=0", "taunt/min"), 0.0)


@unittest.skipUnless(SIM_BIN, "MFO_SIM_BIN=<a built simulator>")
class RealShapes(unittest.TestCase):
    """The switch `solids` (real-cover plan RC-S4) on a small place written here: a floor, a wall with a doorway, a quarter turned door in it, a hill of terrain. What the game
    would say is written as a [census] log, and --ray-replay asks every ray through the fights' own look (Env.h EnvLook): a miss of one ray fails the mark."""
    @classmethod
    def setUpClass(cls):
        sys.path.insert(0, os.path.join(ROOT, "tools", "envextract"))
        import fmt
        import refs
        cls.fmt, cls.refs = fmt, refs
        cls.tmp = tempfile.TemporaryDirectory()

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def place(self, name="p", solids=True, mesh_z=0.0, hill=False, meta=None, bad=None):
        """1000 x 1000 u, the wall at y 490 to 510 from side to side, open from x 400 to 500, where the door hangs on its hinge at (400, 500)"""
        fmt, n, cell = self.fmt, 4, 250.0
        verts = [(x * cell, y * cell, mesh_z) for y in range(n + 1) for x in range(n + 1)]
        at = lambda x, y: y * (n + 1) + x  # noqa: E731
        corners = [t for y in range(n) for x in range(n) for t in ((at(x, y), at(x + 1, y), at(x + 1, y + 1)), (at(x, y), at(x + 1, y + 1), at(x, y + 1)))]
        side = {}
        for i, t in enumerate(corners):
            for k in range(3):
                side.setdefault(frozenset((t[k], t[(k + 1) % 3])), []).append(i)
        nb = [[next((j for j in side[frozenset((t[k], t[(k + 1) % 3]))] if j != i), -1) for k in range(3)] for i, t in enumerate(corners)]
        tris = [(*t, *nb[i], 0, 0) for i, t in enumerate(corners)]
        st, extra, land = fmt.Strings(), [], []
        turn = 3.14159265 / 2.0    # the leaf runs along the model's +y: turned a quarter clockwise, as the game does, it closes x 400 to 500
        lo, hi = self.refs.world_bounds((-5, 0, 0, 5, 100, 200), (400.0, 500.0, 0.0), (0.0, 0.0, turn), 1.0)   # what the exporter writes: turned the other way, x 300 to 400
        door = (0x99, 0x100, 1, 0, 1, 0, 400.0, 500.0, 0.0, 0.0, 0.0, turn, 1.0, *lo, *hi, 0, 0, 0, 0, 0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0, st.add("Door"), 0, 0)
        if solids:
            def box(a, b):
                c = [(x, y, z) for z in (a[2], b[2]) for y in (a[1], b[1]) for x in (a[0], b[0])]
                return c, [(0, 1, 3), (0, 3, 2), (4, 5, 7), (4, 7, 6), (0, 1, 5), (0, 5, 4), (2, 3, 7), (2, 7, 6), (0, 2, 6), (0, 6, 4), (1, 3, 7), (1, 7, 5)]
            pool, sv, sm, stri, si = fmt.Strings(), [], [], [], []
            for m, (a, b) in enumerate((((0, 0, -10), (1000, 1000, 0)), ((0, 490, 0), (400, 510, 300)), ((500, 490, 0), (1000, 510, 300)))):
                v, t = box(a, b)
                sm.append(fmt.SOLM.pack(pool.add("box%d.nif" % m), len(sv), len(v), len(stri), len(t), 0, 0, 0))
                sv += [fmt.SOLV.pack(*(float(q) if bad is None else bad for q in p)) for p in v]
                stri += [fmt.SOLT.pack(*q, 1, 0, 0) for q in t]
                si.append(fmt.SOLI.pack(0x10 + m, 0x20 + m, m, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, *map(float, a), *map(float, b)))
            name_at = pool.add("skyrim.esm")
            extra = [(b"SOLM", b"".join(sm), 32, len(sm)), (b"SOLV", b"".join(sv), 12, len(sv)), (b"SOLT", b"".join(stri), 16, len(stri)), (b"SOLI", b"".join(si), 64, len(si)),
                     (b"SOLS", bytes(pool.buf), 1, len(pool.buf)), (b"SOLP", fmt.SOLP.pack(name_at), 4, 1)]
        if hill:   # x 640 to 896, y 128 to 384: 250 u over the floor, the rest far below it
            land = [(0, 0, *(250.0 if 5 <= x <= 7 and 1 <= y <= 3 else -500.0 for y in range(33) for x in range(33)))]
        path = os.path.join(self.tmp.name, name + ".mfoenv")
        z = mesh_z
        fmt.write(path, dict(dict(name=name, set="T", interior=False, pool=True, **{"class": "exterior_other"}), **(meta or {})), [st.add("skyrim.esm")], st,
                  [(1, 1, 1, 0, 0, 0, len(verts), 0, len(tris), 0, 0, 0, 0, 0.0, 0.0, z, 1000.0, 1000.0, z)], verts, tris, [], [], [door], land=land, extra=extra)
        return path

    def log(self, *pairs):
        """pairs: (from, to, where): where = the share of the way at which the game's ray stops, None = clear"""
        path = os.path.join(self.tmp.name, "MFO.log")
        with open(path, "w") as f:
            f.write("[00:00:00.000] [info] [census] START cell=1 worldspace=1 grid=0,0 scale=0.0142875 build=test points=9 pairs=%d\n" % len(pairs))
            for i, (a, b, t) in enumerate(pairs):
                hit = "clear n=1" if t is None else "L1@%.2f ref=00000099 base=00000100 n=1" % t
                f.write("[00:00:00.000] [info] [census] i=%d from=%d,%d,0 to=%d,%d,0 d=1%s\n" % (i, *a, *b, "".join(" h%d[%s]" % (h, hit) for h in range(3))))
        return path

    def replay(self, place, pairs, *more, rc=0):
        r = subprocess.run([SIM_BIN, "--ship", "game", *more, "--env", place, "--ray-replay", self.log(*pairs)], capture_output=True, text=True)
        self.assertEqual(r.returncode, rc, r.stdout[-3000:] + r.stderr[-600:])
        return r.stdout + r.stderr

    WALL = ((200, 300), (200, 700), 0.475)
    DOOR = ((450, 300), (450, 700), 0.5)
    ROOM = ((100, 100), (900, 400), None)
    NEAR = ((200, 482), (200, 518), 0.22)       # the look at the chest is 47 u long: shorter than the end margin of the mesh's rays (48 u), and a wall stands in it
    HILL = ((600, 250), (950, 250), 0.11)

    def test_the_wall_the_doorway_and_a_look_at_arms_length(self):
        s = self.replay(self.place(), [self.WALL, self.DOOR, self.ROOM, self.NEAR])
        self.assertIn("RAY-REPLAY PASS", s)
        self.assertIn("looks by the real shapes", s)
        self.assertIn("stopped by a closed door of ours 3\n", s)                      # MFO-B1213: the leaf stands in its doorway, not one width beside it
        self.assertRegex(s, r"the mesh alone 50.00 % \(blocked rays 33.33 %, clear")    # the same rays, asked by the mesh one after the other: the memo keeps the two apart

    def test_the_switch_off_is_the_meshs_borders_and_fails_the_mark(self):
        s = self.replay(self.place(), [self.WALL, self.DOOR, self.ROOM], "--ship-set", "solids=off", rc=1)
        self.assertIn("NAVMESH'S BORDERS", s)

    def test_terrain_its_parents_land_and_a_hidden_quarter(self):
        cells = lambda q: [dict(gridX=0, gridY=0, quadHide=q)]  # noqa: E731
        clear = (*self.HILL[:2], None)
        self.replay(self.place(hill=True), [self.HILL, self.WALL])
        self.replay(self.place(hill=True, meta=dict(cells=cells(14))), [self.HILL, self.WALL])           # the other three quarters are hidden
        self.replay(self.place(hill=True, meta=dict(cells=cells(1))), [clear, self.WALL])
        self.replay(self.place(hill=True, meta=dict(worlds=[dict(useParentLand=True)])), [clear, self.WALL])   # MFO-B1215
        self.replay(self.place(hill=True, meta=dict(worlds=[dict(useParentLand=False)])), [self.HILL, self.WALL])

    def test_a_real_place_without_its_shapes_is_refused_by_name(self):
        for kw, why in ((dict(solids=False), "it has no solid sections"), (dict(mesh_z=200.0), "its navmesh does not lie on the world: 0.0 %"), (dict(bad=2.0e7), "cannot be trusted"), (dict(bad=float("nan")), "not finite")):
            p = self.place(name="refused", **kw)
            s = self.replay(p, [self.ROOM], rc=2)
            self.assertIn(p, s)
            self.assertIn(why, s)
            d = os.path.join(self.tmp.name, "lib")                                       # and a set of places does not go on without the one it cannot play
            shutil.rmtree(d, ignore_errors=True)
            os.makedirs(os.path.join(d, "T"))
            shutil.copy(self.place(name="good"), os.path.join(d, "T"))
            shutil.copy(p, os.path.join(d, "T"))
            a = [SIM_BIN, "--no-json", "--world", "v4", "--env-set", "T", "--classes", "melee-off", "--fights", "1", "--seeds", "1", "--rating", "0"]
            with open(os.path.join(d, "index.json"), "w") as f:
                json.dump({"sets": {"T": {"envs": [dict(file="T/%s.mfoenv" % n, **{"class": "exterior_other"}) for n in ("good", "refused")]}}}, f)
            r = subprocess.run(a + ["--ship", "game"], capture_output=True, text=True, env=dict(os.environ, MFO_ENV_CACHE=d))
            self.assertEqual(r.returncode, 2, r.stderr[-600:])
            self.assertIn("refused.mfoenv: ", r.stderr)
            self.assertNotIn("HEADLINE", r.stdout)

    def test_a_log_from_elsewhere_is_no_measurement(self):
        r = self.replay(self.place(), [((5000, 5000), (5100, 5000), None)], rc=2)
        self.assertIn("not recorded here", r)


if __name__ == "__main__":
    unittest.main()
