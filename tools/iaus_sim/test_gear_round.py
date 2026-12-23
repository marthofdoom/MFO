#!/usr/bin/env python3
"""The gear value round (gear_round.py, EQ-4) against a planted truth: a small fake simulator whose fights ARE a known function of the outfit. Run with test_tune_driver.py's suite."""
import hashlib
import json
import math
import os
import random
import re
import shutil
import sys
import tempfile
import types
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gear_round as G  # noqa: E402
import tune_driver as T  # noqa: E402

NONE = {r: 0.0 for r in G.COLUMNS}


def rnd(*key):
    return random.Random(hashlib.sha256(repr(key).encode()).hexdigest())


class Lab:
    """The driver's face to gear_round.py, over a fake simulator. truth: J a unit of each column (a function of the cell when callable). judge: the shipped table's weights."""

    def __init__(self, truth, out, sizes=None, noise=1.0, variants=None, gate_cell=None, worlds="builtin,LoreRim", builtin_moves=False):
        self.truth, self.noise, self.variants, self.gate_cell, self.builtin_moves = truth, noise, variants or {}, gate_cell, builtin_moves
        self.A = types.SimpleNamespace(smoke=False, bin="/lab", jobs=4, worlds=worlds, out=out, stages="gear", ship="game")
        self.CONFIGS, self.SUMMARY, self.lines, self.saved = {"g3": [], "off": []}, {"stages": {}}, [], 0
        self.time, self.asked, self.plans = types.SimpleNamespace(time=self.clock), [], []
        self.t = 0.0
        for n in ("mse", "worse", "out_of_band", "party_rows", "holm", "p_rise", "ORACLE_GATE_ALPHA", "U_SCALE", "livetab"):
            setattr(self, n, getattr(T, n))
        # the pieces: each slot has one effect at three strengths, and one mixed piece, so every column is seen alone
        rows = list(G.RANGES)
        self.pieces = []
        for i, s in enumerate(G.SLOTS[:6]):
            for j, r in enumerate(rows[i * 3:i * 3 + 3]):
                for k, size in enumerate((4.0, 10.0, 20.0)):
                    x = dict(NONE)
                    x[r] = size * (0.75 if r in TRUTH else 1.0)     # the default weights take the piece that is worth nothing
                    self.pieces.append({"slot": s, "level": 9, "parts": 1 << i, "x": [x[c] for c in G.COLUMNS], "id": "m.esp:%d%d%d" % (i, j, k)})

    def clock(self):
        self.t += 1.0
        return self.t

    def cells(self):
        return list(G.CELLS) + ["warrior"]

    TR = staticmethod(lambda: "g3")
    hold_bin = staticmethod(lambda: "/hold")
    world_args = staticmethod(lambda w: ["--list", w])

    def log(self, s):
        self.lines.append(s)

    def save_summary(self):
        self.saved += 1

    def text_run(self, key, cmd, world, check=None):
        if "--gear-list" in cmd:
            return "GEARCOLS " + " ".join(G.COLUMNS) + "\n" + "".join("GEARPIECE\t%s\t%s\t%d\t%d\t0\t%s\t%s\n" % (c, p["slot"], p["level"], p["parts"], " ".join(map(str, p["x"])), p["id"]) for c in G.CELLS for p in self.pieces)
        return "".join("GEARFLIP %s %s %d 0 9\n" % (c, m, 3 if m < 0.05 else 0) for c in G.CELLS for m in (0.01, 0.05, 0.1))

    def req(self, world, cls, cfg, curves, seeds, sets=None, binary=None):
        return (world, cls, cfg, list(seeds), sets or "", binary)

    def jmany(self, reqs):
        self.asked += reqs
        n = sum(len(r[3]) for r in reqs)
        st = self.SUMMARY.setdefault("cache_stats", {}).setdefault("gear", {"from_cache": 0})
        st["seed_runs"] = st.get("seed_runs", 0) + n
        return [[self.fight(r, s) for s in r[3]] for r in reqs]

    def outfit(self, sets, world, cls, seed):
        tok = [x.partition("=")[::2] for x in sets.split(",") if x]
        table = dict(G.defaults())
        table.update({k[5:]: float(v) for k, v in tok if k.startswith("gear.")})
        offer = {k.split(".")[2]: v.split("|") for k, v in tok if k.startswith("gearrun.offer.")}
        swap = {k.split(".")[2]: v for k, v in tok if k.startswith("gearrun.swap.")}
        d, worn = G.defaults(), []
        for s in G.SLOTS[:6]:
            can = [p for p in self.pieces if p["slot"] == s]
            can = [p for p in can if p["id"] in offer.get(s, [])] if offer else rnd("offer", world, cls, seed, s).sample(can, min(2, len(can)))
            worth = lambda p: sum(x * (table[c] / d[c] if c in d and d[c] else 0.0) for c, x in zip(G.COLUMNS, p["x"]))   # the columns are in the default table's units
            pick = max(can, key=worth, default=None)
            if s in swap:
                pick = next((p for p in self.pieces if p["id"] == swap[s]), None)
            if pick:
                worn.append(pick)
        return worn

    def row_of(self, r, i):
        return "|".join(map(str, r[:3] + r[4:])), r[3][i]

    def fight(self, r, seed):
        world, cls, cfg, _, sets, binary = r
        bare = world == "builtin"
        worn = [] if bare else self.outfit(sets, world, cls, seed)
        x = [sum(p["x"][k] for p in worn) for k in range(len(G.COLUMNS))]
        truth = dict(self.truth(cls) if callable(self.truth) else self.truth)
        for name, extra in G.BLOCKING.items():
            if extra[0] in sets:
                truth.update(self.variants.get(name, {}))
        if self.gate_cell and cls == self.gate_cell[0] and binary:
            truth = self.gate_cell[1]
        j = 50 + rnd("fight", world, cls, seed).gauss(0, 5) + sum(truth.get(c, 0.0) * q for c, q in zip(G.COLUMNS, x))
        if not bare or self.builtin_moves:
            j += rnd("noise", world, cls, seed, sets).gauss(0, self.noise)
        row = (j, 5.0, 1.0, 0.1, 0.1, 0.5)
        return row + ((0.0,) + tuple(x) if "gearrun.facts=1" in sets else ())


def run(truth, sizes=None, **kw):
    """The stage over a lab. -> (lab, stage record)"""
    out = tempfile.mkdtemp(prefix="gear-", dir=os.environ.get("TMPDIR"))
    was, G.SIZES[False] = G.SIZES[False], dict(G.SIZES[False], **dict(dict(seeds=24, pieces=9, bands=1, regret=24, report=4, gate=24, gate_own=24, passes=1, same=2), **(sizes or {})))
    try:
        lab = Lab(truth, out, **kw)
        G.stage(lab)
        lab.file = open(os.path.join(out, "gear.txt")).read() if os.path.exists(os.path.join(out, "gear.txt")) else None
        lab.path = out
        return lab, lab.SUMMARY["stages"]["gear"]
    finally:
        G.SIZES[False] = was
        lab_rm(out)


def lab_rm(out):
    if os.path.basename(out).startswith("gear-"):
        shutil.rmtree(out)


# health is worth much more than the shipped judge says, stamina rate a little, resist magic nothing, everything else nothing
TRUTH = {"unitHealth": 0.30, "unitStaminaRate": 0.05, "unitArmorRating": 0.10}


class GearRound(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lab, cls.st = run(TRUTH, noise=0.5)

    def test_the_fit_finds_what_was_planted_and_leaves_the_rest_alone(self):
        rows = self.st["rows"]
        self.assertEqual(sorted(self.st["signal"]), sorted(TRUTH))
        for r, b in TRUTH.items():
            self.assertAlmostEqual(rows[r]["slope"][0], b, delta=0.03, msg=r)
        for r, x in rows.items():
            if r not in TRUTH:
                self.assertEqual((x["verdict"], x["fitted"]), ("no signal", x["default"]), r)     # never read as worth 0
        self.assertGreater(rows["unitHealth"]["fitted"] / rows["unitHealth"]["default"], rows["unitStaminaRate"]["fitted"] / rows["unitStaminaRate"]["default"])

    def test_the_switches_and_the_margin_ride_with_the_table(self):
        for want in G.SWITCHES + ("gear.swapMargin=0.05",):
            self.assertIn(want, self.st["kept"])
        self.assertEqual(self.st["margin"], 0.05)

    def test_the_fitted_table_is_closer_to_the_oracle_than_both_others(self):
        g = self.st["passes"][-1]["regret"]["judges"]
        self.assertLess(g["fitted"]["regret"][0], g["shipped"]["regret"][0])
        self.assertLess(g["fitted"]["regret"][0], g["default weights"]["regret"][0])
        self.assertLess(abs(g["fitted"]["regret"][0]), 1.0)
        self.assertGreater(g["default weights"]["regret"][0], 3 * g["default weights"]["regret"][1])     # a judge that takes the worthless pieces is seen beyond noise
        self.assertEqual(self.st["verdict"], "PASS")

    def test_a_fit_that_returns_the_defaults_is_caught_by_the_regret(self):   # the planted failure of the two rows above
        lab, st = run({}, noise=0.5)
        self.assertEqual((st["signal"], st["kept"], lab.file), ([], [], None))
        self.assertIn("NOTHING SHIPS", st["verdict"])

    def test_a_second_pass_that_changes_nothing_leaves_the_first_table(self):
        lab, st = run(TRUTH, sizes={"passes": 2}, noise=0.5)
        self.assertEqual([p["kept"] for p in st["passes"]], [True, False])
        self.assertEqual({r: x["fitted"] for r, x in st["rows"].items()}, {r: x["fitted"] for r, x in st["passes"][0]["rows"].items()})
        self.assertGreater(st["passes"][1]["arms"], st["passes"][0]["arms"])                               # fitted on both passes together
        self.assertEqual(st["verdict"], "PASS")

    def test_fitted_weights_that_do_not_beat_the_default_weights_do_not_go_on(self):   # review EQ-4 F3: the switches alone win over the shipped judge and carried a bad table through
        fight, make = Lab.fight, G.make_table

        def switched(self, r, seed):      # the ruled switches are worth 1.5 J, whatever the weights
            row = fight(self, r, seed)
            return (row[0] + (1.5 if r[0] != "builtin" and "gear.wholeOutfit=1" in r[4] else 0.0),) + row[1:]

        def bad(f, v, c):                 # a real signal, and a table that takes the pieces worth nothing instead: a loss of about 0.1 J, inside the gate's "not worse"
            t, *rest = make(f, v, c)
            t.update(unitMagicka=4.0)
            return (t,) + tuple(rest)
        try:
            Lab.fight, G.make_table = switched, bad
            lab, st = run({"unitStamina": 0.006}, sizes=dict(seeds=64, regret=96, gate=24, gate_own=40), noise=0.6)
        finally:
            Lab.fight, G.make_table = fight, make
        self.assertEqual(st["signal"], ["unitStamina"])
        self.assertTrue(st["gate"]["ok"], st["verdict"])                                     # the switches do win ...
        self.assertEqual(st["kept"], list(G.SWITCHES) + ["gear.swapMargin=0.05"])            # ... and they go on at the default weights
        self.assertEqual(st["goes_on"], "default weights")
        self.assertIn("the table is the DEFAULT WEIGHTS with the ruled switches: on the regret seeds the fitted weights change J by", st["verdict"])
        self.assertEqual(self.st["goes_on"], "fitted")                                       # the good table of the planted truth does go on
        self.assertNotIn("DEFAULT WEIGHTS", self.st["verdict"])

    def test_the_bar_of_the_default_weights(self):
        self.assertEqual(G.beats_default(["a", "b"], False, (0.3, 0.1)), (True, ""))
        for signal, same, over, why in (([], True, (0.0, 0.0), "no effect stands out"), (["a"], True, (0.0, 0.0), "a alone has a signal"), (["a", "b"], False, (0.1, 0.1), "no gain above the error"),
                                        (["a", "b"], False, (-0.2, 0.1), "no gain above the error")):
            ok, said = G.beats_default(signal, same, over)
            self.assertFalse(ok)
            self.assertIn(why, said)

    def test_a_signal_first_seen_in_the_second_pass_is_not_lost(self):   # review EQ-4 F6
        lab, st = run({"unitHealth": 0.016}, sizes=dict(seeds=12, regret=12, passes=2, gate=6, gate_own=12), noise=0.6)
        self.assertEqual([p["signal"] for p in st["passes"]], [[], ["unitHealth"]])           # the case this test needs
        self.assertEqual((st["signal"], st["rows"]["unitHealth"]["verdict"]), (["unitHealth"], "signal"))
        self.assertNotIn("no effect stands out", st["verdict"])
        self.assertIn("unitHealth alone has a signal", st["why_default"])
        self.assertIn("gate", st)                                                              # judged, not dropped

    def test_a_damaged_row_of_the_store_is_named(self):   # review EQ-4 F7
        fight = Lab.fight
        for cut in (8, 6):
            def damaged(self, r, seed):
                row = fight(self, r, seed)
                return row[:cut] if "gearrun.swap.ring" in r[4] and seed == G.SEED0["marginal"] + 5 else row
            try:
                Lab.fight = damaged
                with self.assertRaises(RuntimeError) as e:
                    run(TRUTH, noise=0.5)
            finally:
                Lab.fight = fight
            self.assertIn("holds %d numbers, not %d" % (cut, 7 + len(G.COLUMNS)), str(e.exception))
            self.assertIn("Seed %d of the key LoreRim|melee-off|g3|" % (G.SEED0["marginal"] + 5), str(e.exception))
            self.assertIn("gearrun.swap.ring=", str(e.exception))

    def test_too_much_noise_ships_nothing(self):
        lab, st = run({"unitHealth": 0.002}, noise=6.0)
        self.assertEqual(st["kept"], [])
        self.assertIn("NOTHING SHIPS", st["verdict"])

    def test_the_gate_refuses_a_table_that_helps_one_and_hurts_another(self):
        lab, st = run(TRUTH, noise=0.5, gate_cell=("melee-off", {"unitHealth": -0.3}))
        self.assertFalse(st["gate"]["ok"])
        self.assertIn("melee-off", st["gate"]["why"])
        self.assertEqual((st["kept"], lab.file), ([], None))

    def test_a_built_in_world_that_moves_is_refused(self):
        lab, st = run(TRUTH, noise=0.5, builtin_moves=True)
        self.assertIn("the built-in world has no gear and still moved", st["gate"]["why"])
        self.assertEqual(st["kept"], [])

    def test_opposite_followers_hold_the_row(self):
        lab, st = run(lambda c: {"unitHealth": 0.3, "unitMagicka": 0.3 if c == "mage-off" else -0.1}, noise=0.5)
        self.assertEqual(st["rows"]["unitMagicka"]["verdict"], "held")
        self.assertEqual(st["rows"]["unitMagicka"]["fitted"], st["rows"]["unitMagicka"]["default"])

    def test_a_value_that_turns_with_the_blocking_model_is_held_by_name(self):   # MFO-B1122
        lab, st = run(TRUTH, noise=0.5, variants={"no-refusal": {"unitStaminaRate": -0.05}})
        self.assertIn("no-refusal: its sign turns", st["held"]["unitStaminaRate"])
        self.assertEqual(st["rows"]["unitStaminaRate"]["fitted"], st["rows"]["unitStaminaRate"]["default"])
        self.assertEqual(st["rows"]["unitArmorRating"]["verdict"], "signal")
        self.assertIn("HELD at its default: unitStaminaRate", "\n".join(lab.lines))
        lab, st = run(TRUTH, noise=0.5, variants={"hold4-ask1": {"unitStaminaRate": 0.3}})      # its place against armor turns
        self.assertIn("its order against", st["held"]["unitStaminaRate"])

    def test_every_comparison_is_paired_and_the_gate_reads_its_own_seeds_and_places(self):
        use = {}
        for w, c, g, seeds, sets, binary in self.lab.asked:
            if w != "builtin":
                use.setdefault("gate" if binary else "other", set()).update(seeds)
        self.assertFalse(use["gate"] & use["other"])
        self.assertTrue(all(s >= G.SEED0["gate"] for s in use["gate"]))
        self.assertEqual(len({tuple(r[3]) for r in self.lab.asked if r[5]}), 1)

    def test_the_seeds_of_two_uses_never_meet(self):
        for z in G.SIZES.values():
            spans = {"marginal": z["seeds"] * z["passes"], "regret": z["regret"], "report": z["report"], "gate": max(z["gate"], z["gate_own"])}
            at = sorted((G.SEED0[u], G.SEED0[u] + n) for u, n in spans.items())
            self.assertTrue(all(a[1] <= b[0] for a, b in zip(at, at[1:])))

    def test_the_progress_line_is_what_the_tuner_reads(self):
        bars = [l for l in self.lab.lines if " seed runs, " in l]
        self.assertGreater(len(bars), 5)
        for l in bars:
            self.assertRegex(l, r"^gear  .+  \d+/\d+ seed runs, \d+% of the stage, (about \d+ min left|all from the store so far)$")
        self.assertIn("100% of the stage", bars[-1])
        done = [int(re.search(r"(\d+)/", l).group(1)) for l in bars]
        self.assertEqual(done, sorted(done))

    def test_the_rows_have_the_shape_of_the_other_shared_stages(self):   # tools/tune_app runreader.py SHARED_ROW_RE with this stage's name in it
        rows = [m for m in (re.match(r"^(worth|loot|gear)\s+pass\s+(\d+)\s+(\S+)\s+(\S+)\s+->\s+(\S+)\s+train\s+(?:\[([+-]?[\d.]+),\s*([\d.]+)\]|None)\s+(.*)$", l) for l in self.lab.lines) if m]
        self.assertEqual([m.group(3) for m in rows], list(G.RANGES))
        self.assertEqual(sorted(m.group(3) for m in rows if m.group(8).startswith("ACCEPTED")), sorted(TRUTH))

    def test_a_finished_table_is_written_and_read_back_and_stays_out_of_the_live_files(self):
        self.assertIn("# " + G.NOT_SHIPPED, self.lab.file)
        d = tempfile.mkdtemp(prefix="gear-", dir=os.environ.get("TMPDIR"))
        try:
            p = os.path.join(d, "gear.txt")
            open(p, "w").write(self.lab.file)
            self.assertEqual(G.read_file(T.livetab, p), self.st["kept"])
            open(p, "a").write("gear.unitHaelth=1\n")
            with self.assertRaises(ValueError):
                G.read_file(T.livetab, p)
        finally:
            lab_rm(d)
        for e in self.st["kept"]:
            with self.assertRaises(T.livetab.Refused) as err:      # the live table takes none of it
                T.livetab.file_of(e.split("=")[0])
            self.assertIn("EQ-5", str(err.exception))
        self.assertNotIn("gear", "".join(json.load(open(os.path.join(HERE, "rounds", "worth.json")))["ships"]))

    def test_ship_state_keeps_the_table_out_of_what_ships_and_says_why(self):
        saved, mode, a = dict(T.SUMMARY), T.shipcfg.STATE["mode"], T.A
        try:
            T.SUMMARY.clear()
            T.SUMMARY.update({"stages": {"gear": {"kept": ["gear.unitHealth=2"], "verdict": "PASS"}, "worth": {"kept": ["worth.ratioCap=3"]}}, "open_decisions": [], "auto_decisions": []})
            T.shipcfg.STATE["mode"], T.A = "game", types.SimpleNamespace(out="/r")
            self.assertEqual((T.final_sets(), T.gear_sets()), ("worth.ratioCap=3", ["gear.unitHealth=2"]))       # what every gate plays is what ships
            seen, search, cfg = [], T.shared_search, T.CFG                                                                   # and what the potion search plays (review-eq4-2 R1)
            T.shared_search, T.A.sim_flags = lambda *a, **k: (seen.append(k["base_sets"]), ([], []))[1], "--consumables on"
            try:
                T.CFG = {"train": 1}
                T.stage_worth()
            finally:
                T.shared_search, T.CFG = search, cfg
            self.assertEqual(seen, [None])
            T.SUMMARY["stages"]["joint"] = {"verdict": "PASS", "table": T.final_curves(), "sets": T.final_sets()}
            sh = T.ship_state()
            self.assertEqual((sh["needs_joint_rerun"], sh["sets"]), ("", ["worth.ratioCap=3"]))
            self.assertEqual((sh["gear"]["values"], sh["gear"]["in_live_files"], sh["gear"]["why_not"]), (["gear.unitHealth=2"], False, G.NOT_SHIPPED))
        finally:
            T.SUMMARY.clear()
            T.SUMMARY.update(saved)
            T.shipcfg.STATE["mode"], T.A = mode, a


class GearParts(unittest.TestCase):
    def test_the_value_string_becomes_switches(self):
        self.assertEqual(G.sets_args("worth.a=1,gear.unitHealth=2,gear.goldTie=1,gearrun.facts=1,gearrun.levels=23:33,gearrun.offer.ring=a b|c,gearrun.swap.ring=a b,gearrun.swap.body=none,gearrun.ship.ownGuardHold=4"),
                         ["--set", "worth.a=1", "--ship-set", "gearJudge=fitted", "--gear-set", "unitHealth=2,goldTie=1", "--gear-facts", "--levels", "23:33", "--ship-set", "ownGuardHold=4",
                          "--gear-swap", "ring=a b,body=none", "--gear-offer", "ring=a b|c"])
        self.assertEqual(G.sets_args("kit.a=1,kit.b=2"), ["--set", "kit.a=1,kit.b=2"])     # a round without gear asks what it always asked: every old store key stays
        self.assertEqual(G.sets_args(None), [])
        with self.assertRaises(RuntimeError):
            G.sets_args("gearrun.nonsense=1")

    def test_the_columns_are_the_simulators_and_the_rows_the_kernels(self):
        with open(os.path.join(HERE, "GearFacts.h")) as f:
            txt = f.read()
        body = txt[txt.index("kGearColumns"):]
        names = re.findall(r'"(\w+)"', body[:body.index("};")])
        self.assertEqual([n for n in names if n in G.COLUMNS], list(G.COLUMNS[:-1]))
        d = G.defaults()
        for r in list(G.RANGES) + list(G.FIXED) + [s.split("=")[0][5:] for s in G.SWITCHES] + ["swapMargin"]:
            self.assertIn(r, d)
        for r, (lo, hi) in G.RANGES.items():
            self.assertTrue(lo <= d[r] <= hi, r)

    def test_two_effects_always_together_are_not_told_apart(self):
        rng, cl = random.Random(1), []
        for i in range(40):
            c = []
            for a in (0.0, 1.0, 3.0):
                x = [0.0] * len(G.COLUMNS)
                x[0], x[1], x[2] = a, 2 * a, rng.random()
                c.append((x, 5 * x[0] + 2 * x[2] + rng.gauss(0, 0.1)))
            cl.append(c)
        f = G.fit(cl)
        self.assertIn("cannot be told apart", " ".join(f["blind"].values()))
        self.assertAlmostEqual(f["rows"]["unitMagicka"]["b"], 2.0, delta=0.2)

    def test_the_oracle_takes_no_two_pieces_on_one_part(self):
        chosen = {"head": [{"id": "hood", "parts": 3}], "body": [{"id": "robe", "parts": 6}, {"id": "plain", "parts": 4}], "ring": [{"id": "band", "parts": 64}]}
        gain = {"head": {None: -1.0, "hood": 5.0}, "body": {None: -4.0, "robe": 6.0, "plain": 4.0}, "ring": {None: 0.5, "band": 0.1}}
        self.assertEqual(G.best_outfit(gain, chosen), {"head": "hood", "body": "plain", "ring": None})

    def test_a_lucky_piece_does_not_become_the_oracles(self):
        said = {"ring": {None: 0.0, "good": 3.0, "lucky": 0.0, "third": 0.0}}
        got = G.steadied({"ring": {None: (0.1, 2.0), "good": (2.5, 2.0), "lucky": (3.4, 2.0), "third": (-1.0, 2.0)}}, said)["ring"]
        self.assertEqual(max(got, key=got.get), "good")                 # the measured mean alone would take the lucky one
        got = G.steadied({"ring": {None: (0.0, 0.1), "good": (2.9, 0.1), "lucky": (9.0, 0.1), "third": (0.0, 0.1)}}, said)["ring"]
        self.assertEqual(max(got, key=got.get), "lucky")                # a sure measurement stands, whatever the columns say
        self.assertAlmostEqual(got["lucky"], 9.0, delta=0.2)

    @staticmethod
    def table_of(b, spread, n=40):
        """make_table on planted slopes b {row: J a unit} with outfits whose columns spread as `spread` says."""
        rng, cl = random.Random(3), []
        for i in range(n):
            cl.append([([rng.gauss(0, spread[c]) if c in spread else 0.0 for c in G.COLUMNS], 0.0) for _ in range(6)])
        return G.make_table({"rows": {r: {"b": x} for r, x in b.items()}}, {r: ("signal" if r in b else "no signal", "") for r in G.RANGES}, cl)

    def test_the_measured_ratios_survive_the_common_factor(self):   # review EQ-4 F2: the pilot's slopes and spreads; armor carried the spread and skill was cut from 16.5 to 8
        b = {"armorWeight": 0.00274, "unitSkill": 0.04995, "unitArmorRating": 0.00197, "unitMagicka": 0.02152}
        spread = {"armorWeight": 64.0, "unitSkill": 1.66, "unitArmorRating": 40.0, "unitMagicka": 4.57}
        for rows in (("armorWeight", "unitSkill"), ("armorWeight", "unitMagicka"), tuple(b)):
            t, scale, held = self.table_of({r: b[r] for r in rows}, spread)
            top = "unitSkill" if "unitSkill" in rows else "unitMagicka"
            self.assertEqual((held, t[top]), ({}, G.RANGES[top][1]))                         # the largest sits at its end, nothing is cut below it
            for r in rows:
                self.assertAlmostEqual(t[top] / t[r] / (b[top] / b[r]), 1.0, delta=0.002, msg=r)
                self.assertTrue(G.RANGES[r][0] <= t[r] <= G.RANGES[r][1], r)
            self.assertLess(scale["used"], scale["wanted"])
            self.assertIn("%s would be" % top, scale["why"])
        t, scale, held = self.table_of({"unitSkill": 0.05, "unitMagicka": 0.0215}, spread)   # where everything fits, the factor is what it was
        self.assertEqual((scale["used"], scale["why"], held), (scale["wanted"], "", {}))
        self.assertAlmostEqual(t["unitSkill"] / t["unitMagicka"], 0.05 / 0.0215, delta=0.005)

    def test_a_row_under_its_lower_end_is_held_and_named(self):   # skill 40 times armor: 8 to 0.2, and armor's range starts at 0.25
        t, scale, held = self.table_of({"armorWeight": 0.001, "unitSkill": 0.04}, {"armorWeight": 64.0, "unitSkill": 1.66})
        self.assertEqual((t["unitSkill"], t["armorWeight"]), (8.0, G.defaults()["armorWeight"]))
        self.assertEqual(list(held), ["armorWeight"])
        self.assertIn("asks for 0.2 and its range starts at 0.25", held["armorWeight"])

    @staticmethod
    def hood_case():
        """A mage's pilot case (review EQ-4 F5): his own robe is a mix over the fights, one in five of them hooded, and only the hooded ones come off under a hood."""
        v = lambda **q: [q.get(c, 0.0) for c in G.COLUMNS]
        row = lambda j, x: (j, 5.0, 1.0, 0.1, 0.1, 0.5, 0.0) + tuple(x)
        add = lambda a, b, s=1.0: [p + s * q for p, q in zip(a, b)]
        hooded, plain, hood = v(unitMagickaRateMult=100.0), v(unitMagickaRateMult=100.0, unitSchoolCost=4.0, unitResistElement=3.0), v(unitMagicka=20.0)
        worn = add([0.2 * q for q in hooded], plain, 0.8)
        base, bare = [row(50.0 + i, worn) for i in range(6)], [row(40.0 + i, v()) for i in range(6)]     # what he wears there is worth 10
        both = [row(50.0 + i + 3.0 - 2.0, add(add(hood, worn), hooded, -0.2)) for i in range(6)]          # the hood does 3, and loses him the hooded robes: a fifth of the 10
        return base, bare, both, hood

    def test_a_hood_over_a_hooded_robe_does_not_pay_for_the_robe(self):
        base, bare, both, hood = self.hood_case()
        off = G.taken_off(base, {"head": base, "body": bare}, "head", both, hood, ["body"])
        self.assertEqual({c: round(q, 6) for c, q in zip(G.COLUMNS, off) if abs(q) > 1e-9}, {"unitMagickaRateMult": 20.0})      # the other columns of the mix lost nothing
        self.assertFalse(any(G.taken_off(base, {"head": base, "body": bare}, "head", both, hood, [])))
        got = {("LoreRim", "mage-off", (23, 33)): [(None, None, base), ("head", None, base), ("body", None, bare), ("head", "hood", both)]}
        R = types.SimpleNamespace(arms={}, gain={}, said={}, st={}, chosen={at: {"head": [{"id": "hood", "x": hood, "parts": 3}], "body": []} for at in got}, cover={at: {"head": 1, "body": 6} for at in got})
        G.Round.note_gain(R, got)
        G.Round.settle(R, {"rows": {"unitMagickaRateMult": {"b": 0.1}, "unitMagicka": {"b": 0.15}}})
        at = next(iter(got))
        self.assertAlmostEqual(sum(R.gain[at]["head"]["hood"]) / 6, 3.0)                      # 1 as played, and the fit's price of the missing columns, 20 x 0.1
        self.assertAlmostEqual(R.said[at]["head"]["hood"], 3.0)                               # the fit says the same of the hood alone
        self.assertAlmostEqual(R.said[at]["body"][None], -10.0)
        self.assertEqual(R.st["takes_off_too"], {"LoreRim/mage-off/23-33 head hood": {"unitMagickaRateMult": 20.0, "J": 2.0}})

    def test_the_fit_speaks_of_what_he_got_and_not_of_what_is_listed(self):   # review EQ-4 F5: a fighter's armor is capped, 220 listed and 10 received
        v = lambda q: [q if c == "armorWeight" else 0.0 for c in G.COLUMNS]
        row = lambda j, x: (j, 5.0, 1.0, 0.1, 0.1, 0.5, 0.0) + tuple(x)
        base, bare, plate = [row(50.0, v(300.0))] * 4, [row(49.0, v(280.0))] * 4, [row(50.0, v(310.0))] * 4
        at = ("LoreRim", "melee-off", (23, 33))
        R = types.SimpleNamespace(arms={}, gain={}, said={}, st={}, chosen={at: {"body": [{"id": "plate", "x": v(220.0), "parts": 4}]}}, cover={at: {"body": 4}})
        G.Round.note_gain(R, {at: [(None, None, base), ("body", None, bare), ("body", "plate", plate)]})
        G.Round.settle(R, {"rows": {"armorWeight": {"b": 0.01}}})
        self.assertAlmostEqual(R.said[at]["body"]["plate"], 0.1)                              # 10 more than his own outfit, not 200
        self.assertAlmostEqual(R.said[at]["body"][None], -0.2)

    def test_the_measured_pieces_are_his_and_no_two_the_same(self):
        x = lambda c, q: [q if n == c else 0.0 for n in G.COLUMNS]
        ps = [{"slot": "ring", "level": l, "parts": 64, "x": x(c, q), "id": i} for i, l, c, q in
              (("a", 5, "unitHealth", 10), ("b", 5, "unitHealth", 10), ("c", 5, "unitHealth", 30), ("d", 40, "unitHealth", 90), ("e", 5, "unitStamina", 5), ("f,g", 5, "unitMagicka", 5), ("h", 5, "unitHealth", 0))]
        got = [p["id"] for p in G.choose(ps, (12, 22), 8)["ring"]]
        self.assertEqual(sorted(got), ["a", "c", "e"])
        self.assertEqual(sorted(p["id"] for p in G.choose(ps, (12, 22), 2)["ring"]), ["c", "e"])     # the strongest of each effect first

    def test_fewer_pieces_are_a_part_of_more(self):
        ch = {"ring": [{"id": str(i)} for i in range(8)]}
        ids = [{p["id"] for p in G.fewer(ch, k, "x")["ring"]} for k in (2, 4, 8)]
        self.assertTrue(ids[0] < ids[1] < ids[2])

    def test_the_cost_is_said_for_12_and_for_7_cores(self):
        T1 = types.SimpleNamespace(A=types.SimpleNamespace(smoke=False, worlds="builtin,LoreRim,Tuxborn,Vanilla"), CONFIGS={"a": [], "b": []}, cells=lambda: list(G.CELLS) + ["c%d" % i for i in range(12)])
        got = G.estimate_lines(T1, "prep,gear,worth,joint,recalib,summary".split(","))
        self.assertEqual([l.split()[1] for l in got], ["prep", "gear", "worth", "joint", "total"])
        hours = [float(re.search(r" ([\d.]+) CPU hours", l).group(1)) for l in got[:-1]]
        m = re.match(r"ESTIMATE total ([\d.]+) h on 12 cores \(75%\), ([\d.]+) h on 7 \(45%\)", got[-1])
        self.assertAlmostEqual(float(m.group(1)), sum(hours) / 12, delta=0.1)
        self.assertAlmostEqual(float(m.group(2)), sum(hours) / 7, delta=0.1)
        self.assertLess(float(m.group(1)), 24)                          # the brief's ceiling: above it something has to go

    def test_what_the_stage_needs_is_said_at_the_start(self):
        ok = dict(ship="game", worlds="builtin,LoreRim", sim_flags="--utility team")
        G.check(types.SimpleNamespace(**ok))
        for bad in (dict(ship="legacy"), dict(worlds="builtin"), dict(sim_flags="")):
            with self.assertRaises(SystemExit):
                G.check(types.SimpleNamespace(**dict(ok, **bad)))


if __name__ == "__main__":
    unittest.main()
