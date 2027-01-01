#!/usr/bin/env python3
"""Unit tests of tune_driver.py's pure helpers (no simulator needed). Run: python3 -I tools/iaus_sim/test_tune_driver.py"""
import importlib.util
import json
import random
import re
import os
import shutil
import subprocess
import sys
import tempfile
import types
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tune_driver as T  # noqa: E402
from test_gear_round import GearParts, GearRound  # noqa: E402,F401  (the gear value round, EQ-4)
from test_ship import CostBinary, GuardSettings, RealShapes, ShipBinary, ShipConfig, ShipTable, TauntBinary, TauntOff  # noqa: E402,F401  (the ship table: which game the simulator plays; run with this suite)
L = T.livetab   # tools/iaus_sim/live/table.py (CA-1), the driver's own copy of the module


class LogiMid(unittest.TestCase):
    def test_negative_midpoint_keeps_its_sign(self):   # review F7
        self.assertTrue(all(v < 0 for v in T.logi_mid(-0.1, (0.6, 0.8, 1.25, 1.6), (-0.1, -0.05, 0.05, 0.1, 0.2))))
        self.assertTrue(all(v < 0 for v in T.logi_mid(-0.5, (0.6, 0.8, 1.25, 1.6), (-0.1, 0.1))))

    def test_positive_and_zero_as_before(self):
        self.assertEqual(T.logi_mid(0.1, (0.6,), (-0.1, -0.05, 0.05)), [0.02, 0.05, 0.15000000000000002])
        self.assertTrue(all(v > 0 for v in T.logi_mid(0.0, (0.6,), (-0.1, 0.1))))


class SightGate(unittest.TestCase):   # review F11: the knobs that read sight are a skip list the driver enforces
    def test_the_sight_consideration_and_scalars_are_skipped(self):
        self.assertTrue(T.sight_gated("cast_offense.los")); self.assertTrue(T.sight_gated("attack.los.b")); self.assertTrue(T.sight_gated("t.occClaimRelease")); self.assertTrue(T.sight_gated("t.occHold=4"))
        self.assertFalse(T.sight_gated("attack.threat")); self.assertFalse(T.sight_gated("t.momentum")); self.assertFalse(T.sight_gated("loot.takeThreshold"))

    def test_no_scalar_stage_offers_one_and_the_names_are_real(self):
        # the names on the list are the game's own (iaus/Catalogue.cpp SetTuningScalar, the consideration table): a typo would gate nothing
        cat = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "native", "iaus", "Catalogue.cpp")).read()
        for n in T.SIGHT_GATED_SCALARS:
            self.assertIn('"%s"' % n, cat)
        for n in T.SIGHT_GATED_CONS:
            self.assertIn('"%s"' % n, cat)
        self.assertEqual([n for n, _, _ in T.GLOBALS if not T.sight_gated(n)], [n for n, _, _ in T.GLOBALS if n not in T.SIGHT_GATED_SCALARS])

    def test_the_flag_lifts_it(self):
        T.ALLOW_SIGHT_KNOBS = True
        try:
            self.assertFalse(T.sight_gated("cast_offense.los"))
        finally:
            T.ALLOW_SIGHT_KNOBS = False


class World(unittest.TestCase):   # the driver always names the world (v4 by default since sim v4 batch C; --world v3 and v2 still work)
    def test_world_is_always_first(self):
        self.assertEqual(T.world_flags("v2", ""), ["--ship", "legacy", "--world", "v2"])
        self.assertEqual(T.world_flags("v3", "--ranged-perks --point-blank"), ["--ship", "legacy", "--world", "v3", "--ranged-perks", "--point-blank"])

    def test_sim_flags_may_not_name_the_world(self):
        with self.assertRaises(SystemExit):
            T.world_flags("v2", "--world v3")

    def test_sim_flags_may_not_force_a_behaviour_of_the_foes(self):   # MFO-B1244
        for flags in ("--foe-way pick-weakest", "--ranged-perks --foe-way engine"):
            with self.assertRaises(SystemExit) as e:
                T.world_flags("v4", flags)
            self.assertIn("--foe-way", str(e.exception))

    def test_v4_is_the_train_places_with_field_books_and_sim_flags_come_last(self):   # sim v4 batch C: the tune's world
        self.assertEqual(T.world_flags("v4", ""), ["--ship", "legacy", "--world", "v4", "--env-set", "all", "--env-hold", "train", "--books", "field"])
        self.assertEqual(T.world_flags("v4", "--books lab")[-2:], ["--books", "lab"])   # the simulator takes the last of a repeated switch
        self.assertEqual(T.HOLD_FLAGS, ["--env-hold", "heldout", "--books", "heldout"])
        self.assertEqual(T.DEFAULT_STAGES.split(",")[2:8], ["classes", "edge", "follow", "spells", "worth", "joint"])   # the gap is the score BEFORE the joint gate judges the table


class ChoiceBatch(unittest.TestCase):   # sim v4 batch C (iaus-sim-v4.md 15): the follow stage, the spells stage, their readers
    NAMES = ("all_knobs", "class_knobs", "final_curves", "follow_oracle", "follow_iaus", "judge", "card_potion_gate", "log", "save_summary", "regret_runs", "spell_knobs", "scope", "cells", "gapi_runs")

    def setUp(self):
        self.saved = {k: getattr(T, k) for k in self.NAMES}
        self.cfg, self.a, self.stages = T.CFG, T.A, T.SUMMARY.get("stages")
        T.CFG = dict(T.FULL, follow_seeds=2, gap_max_seeds=2, spell_seeds=2, spell_rounds=3)
        T.A = types.SimpleNamespace(worlds=["builtin"], out=tempfile.mkdtemp(), decisions="auto", classes=None)
        T.SUMMARY["stages"] = {}
        T.SUMMARY["open_decisions"], T.SUMMARY["auto_decisions"] = [], []
        T.log = lambda m: None
        T.save_summary = lambda: None
        # the set checks (choice review R3): the IAUS arm on held-out places, seeds 7601... setgain: curve spec or --set string -> U it adds there
        self.setgain, self.settasks = {}, []

        def gapi(tasks):
            self.settasks += tasks
            return [{(s, j): 50.0 + 0.1 * j + sum(self.setgain.get(k, 0.0) for k in table) + self.setgain.get(sets, 0.0) for j in range(4)} for w, c, table, s, sets, hold in tasks]
        T.gapi_runs = gapi

    def test_the_held_out_set_check(self):
        T.cells = lambda: ["evoker", "knight"]
        self.setgain = {"evoker:9.1.a=2.0": 0.5, "t.x=1": -2.0}
        ho = T.held_out_check([], ["evoker:9.1.a=2.0"], ["evoker", "knight"])
        self.assertTrue(ho["ok"])
        self.assertEqual(ho["pooled"][0], 0.5)
        self.assertEqual(ho["seeds"], [T.HOLD_FINAL0, T.HOLD_FINAL0 + 1])                  # seeds nothing else reads
        self.assertTrue(all(t[5] for t in self.settasks))                                  # every run on the held-out places and books
        self.assertGreater(T.HOLD_FINAL0, T.FOLLOW_FRESH0 + T.FULL["gap_max_seeds"])
        ho = T.held_out_check([], [], ["evoker", "knight"], None, "t.x=1")                 # a shared table alone can fail it
        self.assertFalse(ho["ok"])
        self.assertIn("-2.00", ho["why"])
        self.setgain, good = {}, T.gapi_runs                                               # driver E1: an empty or partial pairing is not a pass
        def drop(pick):
            def runs(tasks):
                return [({} if pick(t) == "all" else {k: v for k, v in x.items() if not (pick(t) and k[1] == 0)}) for t, x in zip(tasks, good(tasks))]
            return runs
        for pick in (lambda t: "all", lambda t: "all" if t[1] == "knight" else False, lambda t: "all" if t[1] == "knight" and t[2] else False, lambda t: t[1] == "knight" and bool(t[2]), lambda t: t[1] == "knight" and not t[2]):
            T.gapi_runs = drop(pick)
            ho = T.held_out_check([], ["evoker:9.1.a=2.0"], ["evoker", "knight"])
            self.assertFalse(ho["ok"])
            self.assertIn("no complete pairing", ho["why"])
            self.assertIn("knight/builtin", ho["why"])
        T.gapi_runs = good
        self.assertTrue(T.held_out_check([], ["evoker:9.1.a=2.0"], ["evoker", "knight"])["ok"])
        self.assertFalse(T.held_out_check([], [], [])["ok"])                               # nothing to check is not a pass
        T.A.worlds = ["builtin", "Tuxborn"]
        T.gapi_runs = lambda tasks: [({} if t[0] == "Tuxborn" else x) for t, x in zip(tasks, good(tasks))]
        self.assertIn("knight/Tuxborn", T.held_out_check([], [], ["knight"])["why"])       # one world of a cell empty

    def test_joint_grades_the_whole_table_and_fails_on_the_held_out_check(self):   # choice review R2, R3
        saved = {k: getattr(T, k) for k in ("jmany", "held_out_check", "final_sets")}
        try:
            reqs = []
            T.cells = lambda: ["knight"]
            T.final_curves = lambda: ["knight:1.1.a=2"]
            T.final_sets = lambda: "t.x=1"
            T.jmany = lambda rs: (reqs.extend(rs), [[(70.0, 0, 0.0)] * len(r[6]) for r in rs])[1]
            gates = []
            T.card_potion_gate = lambda cls, anchor, new, new_sets=None: (gates.append(new_sets), {"ok": True, "fails": []})[1]
            calls = []
            T.held_out_check = lambda a, b, who, a_sets=None, b_sets=None: (calls.append((a, b, who, a_sets, b_sets)), {"ok": False, "why": "the 1-cell mean is -1.00 U (se 0.20)", "pooled": [-1.0, 0.2], "cells": {}, "seeds": [7601, 7606]})[1]
            T.stage_joint()
            jo = T.SUMMARY["stages"]["joint"]
            self.assertEqual({(r[3], r[4]) for r in reqs}, {((), None), (("knight:1.1.a=2",), "t.x=1")})   # shipped: no row, no shared value. final: both
            self.assertEqual(calls, [([], ["knight:1.1.a=2"], ["knight"], None, "t.x=1")])
            self.assertEqual(gates, ["t.x=1"])                                               # the class card reads the table that ships
            self.assertTrue(jo["verdict"].startswith("FAIL") and "held-out" in jo["verdict"], jo["verdict"])
            T.final_curves = lambda: []                                                      # a shared value alone is a table to gate
            T.held_out_check = lambda a, b, who, a_sets=None, b_sets=None: {"ok": True, "why": "", "pooled": [0.0, 0.1], "cells": {}, "seeds": [7601, 7606]}
            T.stage_joint()
            self.assertEqual(T.SUMMARY["stages"]["joint"]["verdict"], "PASS")
        finally:
            for k, v in saved.items():
                setattr(T, k, v)

    def joint_with_gear(self, held_bad, oracle_bad, cell_bad=lambda s: False, card_bad=lambda s: False, gear=("gear.unitHealth=2", "gear.swapMargin=0.05"), worth=("worth.ratioCap=3",)):
        """The real stage_joint and ship_state over stand-in gates that fail by the --set string they are asked with. -> (joint, ship, {gate: the sets it graded})"""
        names, mode = ("jmany", "held_out_check", "oracle_gate_check", "card_potion_gate", "cells", "final_curves"), T.shipcfg.STATE["mode"]
        saved, asked = {k: getattr(T, k) for k in names}, {"cells": set(), "card": set(), "held out": [], "oracle": []}
        try:
            T.shipcfg.STATE["mode"], T.A.oracle_gate = "game", True
            T.SUMMARY["stages"] = {"gear": {"kept": list(gear), "verdict": "PASS"}, "worth": {"kept": list(worth)}}
            T.cells, T.final_curves = lambda: ["melee-off", "warrior"], lambda: []
            T.jmany = lambda rs: (asked["cells"].update(r[4] for r in rs if r[4]), [[(40.0 if r[4] and cell_bad(r[4]) else 50.0, 1, 1, .1, .1, .5)] * len(r[6]) for r in rs])[1]
            T.card_potion_gate = lambda c, a, b, s=None: (asked["card"].add(s), {"fails": ["card"] if card_bad(s) else []})[1]
            T.held_out_check = lambda a, b, who, sa=None, sb=None: (asked["held out"].append(sb), {"ok": not held_bad(sb), "why": "held" if held_bad(sb) else "", "pooled": [0.0, 0.1], "cells": {}, "seeds": [1, 2]})[1]
            T.oracle_gate_check = lambda a, b, who, sa=None, sb=None: (asked["oracle"].append(sb), {"ok": not oracle_bad(sb), "why": "gap rose" if oracle_bad(sb) else ""})[1]
            T.stage_joint()
            return T.SUMMARY["stages"]["joint"], T.ship_state(), asked
        finally:
            T.shipcfg.STATE["mode"] = mode
            for k, v in saved.items():
                setattr(T, k, v)

    def test_bad_potions_do_not_ship_behind_the_gear_table(self):   # review EQ-4 F1
        no = lambda s: False
        alone = lambda s: "gear." not in s                            # the potions fail by themselves, the gear hides it
        for gate in (dict(held_bad=no, oracle_bad=alone), dict(held_bad=alone, oracle_bad=no), dict(held_bad=no, oracle_bad=no, cell_bad=alone), dict(held_bad=no, oracle_bad=no, card_bad=alone)):
            jo, sh, _ = self.joint_with_gear(**gate)
            self.assertTrue(jo["verdict"].startswith("FAIL"), (gate, jo["verdict"]))
            self.assertEqual((sh["table"], sh["sets"]), ([], []))

    def test_the_gear_table_alone_does_not_block_good_potions(self):   # review EQ-4 F1
        no, geared = lambda s: False, lambda s: "gear." in s
        jo, sh, asked = self.joint_with_gear(geared, geared, geared, geared)
        self.assertEqual((jo["verdict"], sh["needs_joint_rerun"], sh["sets"]), ("PASS", "", ["worth.ratioCap=3"]))
        self.assertEqual((asked["cells"], asked["card"], asked["oracle"]), ({"worth.ratioCap=3"}, {"worth.ratioCap=3"}, ["worth.ratioCap=3"]))   # every gate on exactly what ships
        both = "gear.unitHealth=2,gear.swapMargin=0.05,worth.ratioCap=3"
        whole = "worth.ratioCap=3,gearrun.mates=same"                  # MFO-B1156: the last question, a report: the whole party on what ships
        self.assertEqual(asked["held out"], ["worth.ratioCap=3", both, whole])
        self.assertEqual((jo["sets"], jo["with_gear"]["sets"], jo["with_gear"]["ok"]), ("worth.ratioCap=3", both, False))                           # the report says it, nothing else reads it
        self.assertEqual((sh["gear"]["values"], sh["gear"]["in_live_files"]), (["gear.unitHealth=2", "gear.swapMargin=0.05"], False))
        jo, sh, asked = self.joint_with_gear(no, no, gear=())
        self.assertEqual((jo["verdict"], asked["held out"], "with_gear" in jo), ("PASS", ["worth.ratioCap=3", whole], False))
        jo, sh, asked = self.joint_with_gear(no, no, worth=())       # a gear table alone: nothing would ship, so nothing is gated and nothing is spent
        self.assertEqual((jo["verdict"], asked["oracle"], sh["sets"]), ("no accepted value: nothing to gate", [], []))

    def test_the_whole_party_on_the_final_values_is_a_report_and_never_a_gate(self):   # MFO-B1156
        same = lambda s: "gearrun.mates=same" in s
        jo, sh, asked = self.joint_with_gear(same, same, same, same, gear=())
        self.assertEqual((jo["verdict"], sh["sets"], jo["whole_party"]["ok"], jo["whole_party"]["why"]), ("PASS", ["worth.ratioCap=3"], False, "held"))   # it reads worse, and nothing hangs on it
        self.assertFalse(any(same(s) for k in ("cells", "card", "oracle") for s in asked[k]))
        self.assertEqual(T.gear_round.sets_args(jo["whole_party"]["sets"]), ["--set", "worth.ratioCap=3", "--mates", "same"])
        self.assertEqual(T.gear_round.sets_args("gearrun.mates=same"), ["--mates", "same"])   # class values alone

    def test_leave_one_out_plays_the_cells_the_value_can_move(self):   # MFO-B1156: a companion is on the base arm's table, so a T1 value moves its own class
        names, was = ("jmany", "held_out_check", "cells", "final_curves", "final_sets", "card_potion_gate"), T.shipcfg.STATE["mode"]
        saved, sp = {k: getattr(T, k) for k in names}, ["melee:0.9.w=2", "mage:0.9.w=2", "knight:0.9.w=2"]
        try:
            T.cells, T.final_curves, T.final_sets = lambda: ["knight", "melee"], lambda: list(sp), lambda: None
            T.held_out_check = lambda *a, **k: {"ok": True, "why": "", "pooled": [0.0, 0.1], "cells": {}, "seeds": [1, 2]}
            T.card_potion_gate = lambda *a, **k: {"fails": []}
            for mode, cells, spec in (("game", {"melee"}, ["melee:0.9.w=2"]), ("legacy", {"knight", "melee"}, ["melee:0.9.w=2", "mage:0.9.w=2"])):
                T.shipcfg.STATE["mode"], reqs = mode, []
                T.jmany = lambda rs: (reqs.extend(rs), [[(70.0 - 9 * (r[1] == "melee" and len(r[3]) == 3), 0, 0.0)] * len(r[6]) for r in rs])[1]
                T.stage_joint()
                jo = T.SUMMARY["stages"]["joint"]
                self.assertEqual({r[1] for r in reqs if len(r[3]) == 2}, cells, mode)
                self.assertEqual([x["spec"] for x in jo["leave_one_out"]], spec, mode)
                self.assertIn("T1 value melee:0.9.w=2 makes the final table worse", jo["verdict"], mode)
                self.assertEqual("whole_party" in jo, mode == "game")
        finally:
            T.shipcfg.STATE["mode"] = was
            for k, v in saved.items():
                setattr(T, k, v)

    def test_follow_drops_a_set_that_is_worse_held_out(self):
        self.plant({"evoker:9.1.a=2.0": 1.5})
        self.setgain = {"evoker:9.1.a=2.0": -3.0}
        T.stage_follow()
        fo = T.SUMMARY["stages"]["follow"]
        self.assertEqual(fo["kept"]["evoker"], [])
        self.assertEqual(T.final_curves(), [])
        self.assertIn("held-out", fo["cells"]["evoker"]["verdict"])
        self.assertNotIn("gap_after", fo["cells"]["evoker"])
        self.assertFalse(any(r["accepted"] for r in fo["rows"]["evoker"]))
        self.assertEqual([d["kind"] for d in T.SUMMARY["auto_decisions"]], ["held-out set"])

    def test_spells_drops_a_set_that_is_worse_held_out(self):
        self.spell_world({"t.unmeasuredDamage=0.25": 1.0}, {"t.unmeasuredDamage=0.25": 1.0})
        self.setgain = {"t.unmeasuredDamage=0.25": -3.0}
        T.stage_spells()
        sp = T.SUMMARY["stages"]["spells"]
        self.assertEqual(sp["kept"], [])
        self.assertNotIn("report_final", sp)
        self.assertEqual(T.spell_sets(), [])
        self.assertFalse(sp["held_out_set"]["ok"])

    def tearDown(self):
        for k, v in self.saved.items():
            setattr(T, k, v)
        T.CFG, T.A = self.cfg, self.a
        T.SUMMARY["stages"] = self.stages if self.stages is not None else {}

    def test_table_slice_is_the_class_and_its_t1_companions(self):   # cost cuts 3 and 4
        tab = ["mage:9.1.a=2", "evoker:9.2.w=1.5", "healer:11.3.b=0.2", "melee:family.0=1.15"]
        self.assertEqual(T.table_slice("evoker", tab), ["mage:9.1.a=2", "evoker:9.2.w=1.5", "melee:family.0=1.15"])
        self.assertEqual(T.table_slice("knight", tab), ["mage:9.1.a=2", "melee:family.0=1.15"])
        T.CFG = dict(T.SMOKE)
        T.A.bin, T.A.builtin_worth = "/sim", None
        a, b = T.gap_cmd("builtin", "knight", tab, 6001), T.gap_cmd("builtin", "knight", tab[:1] + tab[3:], 6001)
        self.assertEqual(a, b)                                      # a value of another class is not in the command, so not in the cache key
        self.assertIn("--spell-regret", a)                          # every oracle run prints the regret: one cache entry for gap, follow and spells
        i = T.gap_cmd("builtin", "knight", tab, 6001, arm="iaus")
        self.assertTrue("--gap-arm" in i and "--spell-regret" not in i)
        # the race's cost cuts ride on every oracle run and on no IAUS arm, and one switch takes them off (iaus-sim-v4.md 15.7)
        self.assertEqual(a[a.index("--oracle-pair") + 1], "0.10")
        self.assertTrue("--oracle-nmin" in a and a[a.index("--oracle-prune") + 1] == "target" and not any(x.startswith("--oracle-p") or x == "--oracle-nmin" for x in i))
        T.A.oracle_cuts = ""
        self.assertFalse(any(x in T.gap_cmd("builtin", "knight", tab, 6001) for x in ("--oracle-pair", "--oracle-nmin", "--oracle-prune")))
        del T.A.oracle_cuts
        # S5-F review F1: a road-off oracle run carries no order pair (its command and cache key are what they were); on a road the order
        # race gets ORACLE_ORDER_CUTS (cut 4's passing width 0); the LAST --position-road counts; empty cuts take it off too
        self.assertNotIn("--oracle-order-pair", a)
        on = T.oracle_cut_args(["/sim", "--position-road", "strict"])
        self.assertEqual(on[on.index("--oracle-order-pair") + 1], "0")
        self.assertEqual(on[:len(T.ORACLE_CUTS.split())], T.ORACLE_CUTS.split())
        self.assertNotIn("--oracle-order-pair", T.oracle_cut_args(["/sim", "--position-road", "strict", "--position-road", "off"]))
        self.assertEqual(T.oracle_cut_args(["/sim", "--position-road", "strict"], ""), [])
        mine = T.oracle_cut_args(["/sim", "--position-road", "strict"], "--oracle-order-pair 0.2")
        self.assertEqual(mine, ["--oracle-order-pair", "0.2"])     # a hand-given order pair is not doubled
        # review r2 R1: the modes that put the oracle on the strict road themselves, with no --position-road on the line
        for cmd in (["/sim", "--mode-accept", "--mode-cal", "c.txt"], ["/sim", "--mode-test", "--mode-oracle"],
                    ["/sim", "--mode-test", "--mode-oracle", "--position-road", "off"], ["/sim", "--mode-calib", "--mode-accept"]):
            got = T.oracle_cut_args(cmd)
            self.assertEqual(got[got.index("--oracle-order-pair") + 1], "0", cmd)
        for cmd in (["/sim", "--mode-test"], ["/sim", "--mode-accept", "--mode-iaus-only"], ["/sim", "--mode-calib"],
                    ["/sim", "--mode-accept", "--mode-calib"], ["/sim", "--mode-cover", "--mode-test", "--mode-oracle"],
                    ["/sim", "--spot-test", "--position-road", "strict"], ["/sim", "--mode-gen"]):
            self.assertNotIn("--oracle-order-pair", T.oracle_cut_args(cmd), cmd)
        self.assertNotIn("--oracle-order-pair", T.oracle_cut_args(["/sim", "--mode-accept"], ""))

    def plant(self, gain, fresh_gain=None, hold_gain=None, gap_after=None):
        """A class with a gap of 4 U on 8 fights; candidate spec -> what it adds to IAUS's U on the search fights (gain), on fresh fights and
        on the held-out ones; the oracle run again on the new table reads gap_after (default: the gap less the gain)."""
        keys = [(s, j) for s in (6001, 6002) for j in range(4)]
        noise = [0.0, 0.2, -0.2, 0.1, -0.1, 0.3, -0.3, 0.0]
        T.all_knobs = lambda: ([], 0)
        T.class_knobs = lambda c, k: [("cast_offense.damage.a", "{c}:9.1.a={v}", 1.0, [0.5, 2.0])]
        T.final_curves = lambda: list(T.SUMMARY["stages"].get("follow", {}).get("kept", {}).get("evoker", []))
        T.SUMMARY["stages"]["classes"] = {"evoker": {"base": [], "live": [["cast_offense.damage.a", 1.0]], "rows": [{"knob": "cast_offense.damage.a", "sweep": [[0.5, 0.4, 0.1], [2.0, 0.5, 0.1]]}]}}
        fg, hg = fresh_gain if fresh_gain is not None else gain, hold_gain if hold_gain is not None else gain
        add = lambda table, g: sum(g.get(k, 0.0) for k in table)

        def oracle(cls, table, seeds, hold=False):
            off = 0 if seeds[0] == 6001 else 1000
            ga = gap_after if (gap_after is not None and table) else 4.0 - add(table, gain)
            return {"builtin": {"fights": [(s + off, j, "nat", 50.0 + n + add(table, fg if off else gain), 50.0 + n + add(table, fg if off else gain) + ga) for (s, j), n in zip(keys, noise)],
                                "sit": {"cast_offense|cast_offense|ranked|x": (8, 16.0)}, "gen": {}, "dec": 8}}
        T.follow_oracle = oracle
        T.follow_iaus = lambda cls, table, seeds, hold=False: {"builtin": {(s + (0 if seeds[0] == 6001 else 1000), j): 50.0 + n + add(table, hg if hold else (gain if seeds[0] == 6001 else fg)) for (s, j), n in zip(keys, noise)}}
        T.judge = lambda cls, kept, spec, forced=False, fence=False: {"accepted": fence, "why": "FENCE HOLDS" if fence else "strict judge called", "steps": {}}
        T.card_potion_gate = lambda cls, anchor, new, new_sets=None: {"ok": True, "fails": []}
        T.scope = lambda: ["evoker"]

    def test_follow_accepts_a_planted_improvement_and_rejects_a_planted_regression(self):   # design 6.4
        self.plant({"evoker:9.1.a=2.0": 1.5, "evoker:9.1.a=0.5": -1.5})
        T.stage_follow()
        fo = T.SUMMARY["stages"]["follow"]
        self.assertEqual(fo["kept"]["evoker"], ["evoker:9.1.a=2.0"])
        self.assertEqual(fo["cells"]["evoker"]["gap"], 4.0)
        self.assertEqual(fo["cells"]["evoker"]["gap_after"][0], 2.5)
        self.assertEqual(T.final_curves(), ["evoker:9.1.a=2.0"])                       # the one reader of the table sees it
        self.assertEqual(fo["changed"], ["evoker"])

    def test_follow_needs_fresh_fights_held_out_places_and_a_gap_that_really_fell(self):
        for kw, why in (({"fresh_gain": {"evoker:9.1.a=2.0": 0.0}}, "fresh gap fights"), ({"hold_gain": {"evoker:9.1.a=2.0": -3.0}}, "held-out"), ({"gap_after": 6.0}, "the gap ROSE")):
            T.SUMMARY["stages"] = {}
            self.plant({"evoker:9.1.a=2.0": 1.5}, **kw)
            T.stage_follow()
            fo = T.SUMMARY["stages"]["follow"]
            self.assertEqual(fo["kept"]["evoker"], [], why)
            self.assertTrue(any(why in r["why"] for r in fo["rows"]["evoker"]), (why, [r["why"] for r in fo["rows"]["evoker"]]))

    def test_follow_does_not_search_a_class_with_no_gap(self):
        self.plant({"evoker:9.1.a=2.0": 1.5}, gap_after=None)
        orc = T.follow_oracle
        T.follow_oracle = lambda cls, table, seeds, hold=False: {w: dict(m, fights=[(s, j, k, ui, ui + 0.05) for s, j, k, ui, _ in m["fights"]]) for w, m in orc(cls, table, seeds, hold).items()}
        T.stage_follow()
        self.assertIn("not searched", T.SUMMARY["stages"]["follow"]["cells"]["evoker"]["verdict"])

    def test_rerun_and_final_sets(self):
        T.SUMMARY["stages"] = {"follow": {"changed": ["evoker"]}, "spells": {"kept": ["t.unmeasuredDamage=0.35"]}, "worth": {"kept": ["worth.floor=0.1"]}}
        self.assertEqual(T.rerun_after("follow", ["joint", "follow"], ["summary"])[0], ["joint"])   # a custom order: the joint gate graded the older table
        self.assertEqual(T.rerun_after("follow", ["classes", "follow"], ["joint"])[0], [])          # the default order: the joint gate comes after
        self.assertEqual(T.final_sets(), "t.unmeasuredDamage=0.35,worth.floor=0.1")

    def spell_world(self, alt_regret, table_regret, hold_regret=None):
        """Two casters and a blade; base regret 2 U a fight (with a little spread); each alternate spec -> its screened regret; each accepted
        table (--set string) -> its true regret."""
        spread = [0.0, 0.1, -0.1, 0.05]

        def runs(tasks):
            out = []
            for w, c, curves, s, sets, alts, hold in tasks:
                cast = c != "knight"
                base = table_regret.get(sets, 2.0) if sets else 2.0
                out.append({"fights": {(s, j): (5 if cast else 0, (base + spread[j]) if cast else 0.0, [((hold_regret if hold and hold_regret else alt_regret).get(a, 2.0) + spread[j]) if cast else 0.0 for a in alts]) for j in range(4)},
                            "rows": {"cast_offense|cast_offense|fact": [20, 8, 4 * base, 20, 5.0, 6.0, 4.0]} if cast else {}, "dec": [30, 20 if cast else 0, 3]})
            return out
        T.regret_runs = runs
        T.spell_knobs = lambda: [("t.unmeasuredDamage", 0.5, [0.25, 0.8]), ("aw.9", 1.769, [0.9, 3.5])]
        T.final_curves = lambda: []
        T.scope = lambda: ["evoker", "healer", "knight"]
        self.judged = []
        T.judge = lambda cls, kept, spec, forced=False, sets=None, base_sets=None, fence=False: (self.judged.append((cls, sets, base_sets, fence)), {"accepted": True, "why": "FENCE HOLDS", "steps": {}})[1]

    def test_spells_accepts_a_planted_improvement_once_and_reports(self):
        self.spell_world({"t.unmeasuredDamage=0.25": 1.0, "aw.9=3.5": 3.0}, {"t.unmeasuredDamage=0.25": 1.0})
        T.stage_spells()
        sp = T.SUMMARY["stages"]["spells"]
        self.assertEqual(sp["casters"], ["evoker", "healer"])                             # a cell with no cast decision is left out
        self.assertEqual(sp["kept"], ["t.unmeasuredDamage=0.25"])
        self.assertEqual(self.judged[0], ("beta1", "t.unmeasuredDamage=0.25", None, True))   # J is the fence, over every cell
        self.assertEqual(sp["report"]["evoker/builtin"]["cause_pct"]["fact"], 100.0)
        self.assertEqual(sp["report"]["evoker/builtin"]["regret_u"], 2.0)
        self.assertEqual(sp["report_final"]["evoker/builtin"]["regret_u"], 1.0)
        self.assertFalse(sp["rows"][-1]["accepted"])                                      # the next round found nothing more, and says so

    def test_spells_rejects_a_screen_winner_that_fails_as_the_table_or_held_out(self):
        self.spell_world({"t.unmeasuredDamage=0.25": 1.0}, {"t.unmeasuredDamage=0.25": 2.0})          # the screen flattered it
        T.stage_spells()
        self.assertEqual(T.SUMMARY["stages"]["spells"]["kept"], [])
        self.assertIn("fresh fights", T.SUMMARY["stages"]["spells"]["rows"][0]["why"])
        T.SUMMARY["stages"] = {}
        self.spell_world({"t.unmeasuredDamage=0.25": 1.0}, {"t.unmeasuredDamage=0.25": 1.0}, {"t.unmeasuredDamage=0.25": 5.0})
        T.stage_spells()
        self.assertEqual(T.SUMMARY["stages"]["spells"]["kept"], [])
        self.assertIn("held-out", T.SUMMARY["stages"]["spells"]["rows"][0]["why"])

    def test_the_regret_readers(self):
        T.CFG = dict(T.SMOKE)
        txt = "SPELLFIGHT evoker nat 0 3 1.5000 1.0000 2.0000\nSPELLDEC evoker 12 3 40\nSPELLREG evoker cast_offense cast_offense fact 2 1 1.0000 2 0.5000 0.6000 0.2000\nSPELLREG evoker cast_control! cast_offense gate 1 1 0.5000 0 0.0000 0.0000 0.0000\nGAPIAUS evoker nat 0 71.2500\n"
        r = T.regret_parse(txt, "evoker", 6001, 2)
        self.assertEqual(r["fights"][(6001, 0)], (3, 1.5, [1.0, 2.0]))
        t = T.regret_table([r])
        self.assertEqual((t["regret_u"], t["within"], t["cross"], t["any_pct"]), (1.5, 1.0, 0.5, 66.7))
        self.assertEqual((t["cause_pct"]["fact"], t["cause_pct"]["gate"]), (66.7, 33.3))
        self.assertEqual(T.gapi_parse(txt, "evoker", 6001), {(6001, 0): 71.25})
        with self.assertRaises(RuntimeError):
            T.regret_parse(txt, "evoker", 6001, 1)                # another number of alternates than asked: a mixed-up run, never read
        with self.assertRaises(RuntimeError):
            T.regret_parse("", "evoker", 6001)                    # a simulator without --spell-regret is an error, never a regret of 0
        with self.assertRaises(RuntimeError):
            T.gapi_parse("", "evoker", 6001)

    def test_spell_worth_rows_cover_the_native_table(self):   # one knob = one native member (the NewTables rule), searched or listed with its reason
        fields = NewTables.fields(None, "kernel/KSpellWorth.h", "SpellWorth")
        self.assertEqual({n.split(".", 1)[1] for n, _, _ in T.SW_KNOBS} | {n.split(".", 1)[1] for n in T.SW_NOT_SEARCHED}, fields)
        self.assertFalse({n for n, _, _ in T.SW_KNOBS} & set(T.SW_NOT_SEARCHED))
        cpp = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../native/iaus/SpellWorth.cpp")).read()
        self.assertEqual(set(re.findall(r'"sw\.(\w+)"', cpp)), fields)                # Set / Get name every field
        self.assertIn("SetSpellWorthKnob", open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "Tune.h")).read())   # --set sw.* reaches native's names
        self.assertIn("t.unmeasuredDamage", open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "Tune.h")).read())

    def test_the_fence_asks_j_not_to_fall_where_the_rule_asks_it_to_rise(self):
        names = ("jmany", "req", "paired", "cells", "out_of_band")
        saved = {k: getattr(T, k) for k in names}
        try:
            T.req = lambda w, c, g, curves, seeds, sets=None, binary=None: "new" if "evoker:9.1.a=2.0" in curves else "base"
            T.jmany = lambda reqs: list(reqs)
            T.paired = lambda a, b: (0.01, 0.05) if (a, b) == ("base", "new") else (0.0, 0.05)   # J does not move
            T.out_of_band = lambda c, d, se, k=1.0: False
            strict = T.judge("evoker", [], "evoker:9.1.a=2.0")
            fence = T.judge("evoker", [], "evoker:9.1.a=2.0", fence=True)
            T.paired = lambda a, b: (-1.0, 0.05)                                               # J falls
            fallen = T.judge("evoker", [], "evoker:9.1.a=2.0", fence=True)
        finally:
            for k, v in saved.items():
                setattr(T, k, v)
        self.assertEqual((strict["accepted"], strict["why"]), (False, "holdout: not confirmed"))
        self.assertTrue(fence["accepted"])
        self.assertEqual((fallen["accepted"], fallen["why"]), (False, "holdout: worse"))


class Cards(unittest.TestCase):   # review F2 of 5749026a: every band of Playstyles.h is parsed, a two-sided or raw one is never silently dropped
    def test_survival_bands_are_parsed(self):
        T.CARDS.clear()
        cards = T.load_cards()
        for cls in ("mage", "evoker", "conjurer", "warlock", "healer"):
            self.assertIn("downs/f", [b[0] for b in cards[cls]["bands"]], cls)
            self.assertIn("selfHealLow%", [b[0] for b in cards[cls]["bands"]], cls)

    def test_band_regexes(self):
        import re
        line = 'inRange("x%", 25, 75, "why"), atMost("y", 3, "why"), Band{ "z", 1, 2, "raw" }'
        self.assertEqual(len(re.findall(r'\b(?:atLeast|atMost|inRange)\(|\bBand\{', line)), 3)
        self.assertEqual(re.findall(r'inRange\("([^"]+)", ([-0-9.]+), ([-0-9.]+)', line), [("x%", "25", "75")])


class Edge(unittest.TestCase):
    def setUp(self):
        T.KNOB_META.clear()
        T.KNOB_META.update({"a.w": ("mul", -T.INF, T.INF, False), "p.y1": ("add", 0.02, 1.0, False), "p.x1": ("add", 0.0, 1.0, True),
                            "n.a": ("mul", -T.INF, T.INF, False), "lv.lo": ("mul", 0.02, 1.0, False)})

    def test_edge_detection(self):
        self.assertEqual(T.edge_of("a.w", 1.0, [0.5, 0.75, 1.5, 2.0], 0.5), "down")
        self.assertEqual(T.edge_of("a.w", 1.0, [0.5, 0.75, 1.5, 2.0], 2.0), "up")
        self.assertIsNone(T.edge_of("a.w", 1.0, [0.5, 0.75, 1.5, 2.0], 1.5))
        self.assertEqual(T.edge_of("n.a", -8.0, [-4.0, -6.0, -10.64, -16.0], -4.0), "down")   # a negative shared value: by ratio

    def test_widen_mul_is_x4_x025(self):
        self.assertEqual(T.widen("a.w", 1.0, [0.5, 0.75, 1.5, 2.0], "down"), [0.35, 0.25])
        self.assertEqual(T.widen("a.w", 1.0, [0.5, 0.75, 1.5, 2.0], "up"), [3.0, 4.0])
        self.assertEqual(T.widen("n.a", -8.0, [-4.0], "down"), [-2.8, -2.0])

    def test_widen_past_a_tried_x025(self):   # batch 3: the crossover tried down to x0.25 still widens (limit 0.02)
        T.KNOB_META["c.x"] = ("mul", 0.02, 1.0, False)
        self.assertEqual(T.widen("c.x", 0.45, [0.1125, 0.1575, 0.225, 0.3375, 0.5985], "down"), [0.07875, 0.05625])
        self.assertEqual(T.widen("a.w", 1.0, [0.5, 0.75, 1.5, 2.0], "down"), [0.35, 0.25])   # unchanged when x0.35 / x0.25 lie past the edge

    def test_widen_stays_in_range(self):
        self.assertEqual(T.widen("p.y1", 0.9, [0.6, 0.75, 1.0], "up"), [])            # the edge is the valid limit
        self.assertEqual(T.widen("lv.lo", 0.5, [0.25, 0.375, 0.665, 0.835], "up"), [1.0])
        self.assertEqual(T.widen("p.x1", 0.5, [0.375, 0.625], "up"), [0.75])           # strict: 4x the step reaches the neighbour (1.0) and is dropped


class CheckWorld(unittest.TestCase):   # review F8
    def test_missing_companion_files_stop(self):
        d = tempfile.mkdtemp()
        T.CACHE_DIR = d + "/"
        T.A = types.SimpleNamespace(out=d)
        open(os.path.join(d, "L.sim.json"), "w").write("{}")
        with self.assertRaises(SystemExit):
            T.check_world("L")                       # no .combatmods.json
        open(os.path.join(d, "L.combatmods.json"), "w").write("{}")
        with self.assertRaises(SystemExit):
            T.check_world("L")                       # no potion-worth table in --out
        T.check_world("L", need_worth=False)
        open(os.path.join(d, "potworth-L.txt"), "w").write("x")
        T.check_world("L")
        self.assertIn("--list", T.world_args("L"))
        T.check_world("builtin")
        was = T.shipcfg.STATE["mode"]
        self.addCleanup(lambda: T.shipcfg.STATE.update(mode=was))
        T.shipcfg.STATE["mode"] = "game"   # the ship modes dress the fighters: the gear file must be there and of schema 2
        json.dump({"modsSchema": 2}, open(os.path.join(d, "L.combatmods.json"), "w"))
        gear = os.path.join(d, "L.gear.json")
        for text in (None, '{"schema": 1}'):
            if text:
                open(gear, "w").write(text)
            with self.assertRaises(SystemExit) as e:
                T.check_world("L")
            self.assertIn("gear.json", str(e.exception))
        open(gear, "w").write('{"schema": 2}')
        T.check_world("L")

    def test_the_attack_file_is_keyed_and_checked_while_a_foe_rule_reads_it(self):   # review of F2, finding 5
        d = tempfile.mkdtemp(); T.CACHE_DIR = d + "/"; T.A = types.SimpleNamespace(out=d, bin=os.path.join(d, "bin"), loot_places="", world="", followup=False)
        for f, text in (("bin", "b"), ("L.sim.json", "{}"), ("L.combatmods.json", json.dumps({"modsSchema": 2})), ("potworth-L.txt", "x")):
            open(os.path.join(d, f), "w").write(text)
        was = dict(T.shipcfg.STATE); self.addCleanup(lambda: T.shipcfg.STATE.update(was)); C = T.shipcfg
        C.STATE.update(mode="legacy", values={"foeAttack": "lab", "foeAttackPick": "lab", "foeBash": "lab", "foeTarget": "engine"})
        file = os.path.join(d, "L.attacks.json"); plain = T.ident("L"); self.assertNotIn("attacks:", plain)   # no rule reads it: no check, no new key
        with self.assertRaises(SystemExit):
            T.attacks_ident("L", "g3+foeAttack=engine")   # an arm that turns one on
        for rule in C.ATTACK_RULES:
            C.STATE["values"] = {rule: "engine"}
            for text in (None, '{"attacksSchema": 1}', '{"attacksSchema": 2}') + (('{"attacksSchema": 3}',) if rule == "hitRule" else ()):   # the hit rule reads the clips' movement
                if text:
                    open(file, "w").write(text)
                elif os.path.exists(file):
                    os.remove(file)
                for ask in (T.check_world, T.ident):
                    with self.assertRaises(SystemExit) as e:
                        ask("L")
                    self.assertIn("attacks.json", str(e.exception))
        open(file, "w").write('{"attacksSchema": 4}'); T.ident("L"); T.check_world("L")
        C.STATE["values"] = {"foeAttack": "engine"}; open(file, "w").write('{"attacksSchema": 3}'); one = T.ident("L"); T.check_world("L")   # enough for the foe rules
        with self.assertRaises(SystemExit):
            T.attacks_ident("L", "g3+hitRule=engine")   # an arm that turns the hit rule on
        open(file, "w").write('{"attacksSchema": 3, "races": {}}'); two = T.ident("L")
        self.assertIn("attacks:", one); self.assertNotEqual(one, two)
        self.assertEqual(plain, "|".join(p for p in one.split("|") if not p.startswith("attacks:")))


class Gap(unittest.TestCase):
    def test_classify(self):
        self.assertEqual(T.FIDELITY, {})                                                          # 11-17: the oracle's bash and guard run under the game's cooldowns
        self.assertEqual(T.classify("attack", "ext:bash", "ext", {"bash": 5})[0], "b")          # the family exists, its gate did not offer it
        self.assertEqual(T.classify("attack", "ext:bash", "ext", {})[0], "c")
        T.FIDELITY["ext:bash"] = "x"
        try:
            self.assertEqual(T.classify("attack", "ext:bash", "ext", {"bash": 5})[0], "d")      # a FIDELITY row wins
        finally:
            T.FIDELITY.clear()
        self.assertEqual(T.classify("attack", "ext:to_player", "ext", {"regroup": 0})[0], "c")  # a family never offered
        self.assertEqual(T.classify("attack", "ext:hide", "ext", {"disengage": 3})[0], "b")     # offered elsewhere, gated here
        self.assertEqual(T.classify("attack", "ext:get_sight", "ext", {})[0], "c")              # no family at all
        self.assertEqual(T.classify("attack!", "taunt", "ranked", {})[0], "b")                  # IAUS broke a class ruling
        self.assertEqual(T.classify("attack", "drink_health", "unranked", {})[0], "b")
        c, _, fams = T.classify("attack", "taunt", "ranked", {})
        self.assertEqual((c, fams), ("a", ["attack", "taunt"]))
        self.assertEqual(T.classify("power_attack", "idle", "idle", {})[2], ["power_attack"])

    def test_every_extended_action_of_the_oracle_has_a_family_and_a_road(self):
        # the oracle's extended set (Oracle.h Name(Ext)) and the driver's two tables must name the same actions, so no divergence is classified by a missing row
        src = open(os.path.join(os.path.dirname(os.path.abspath(T.__file__)), "Oracle.h")).read()
        names = set(re.findall(r'"(ext:[a-z_]+)"', src[src.index("inline const char* Name(Ext e)"):src.index("struct Opt {")]))
        self.assertGreaterEqual(len(names), 11)
        self.assertEqual(names, set(T.EXT_FAMILY))
        self.assertEqual(names, set(T.EXT_ROAD))
        c, why, _ = T.classify("cast_offense", "ext:clear_line", "ext", {})
        self.assertEqual(c, "c")
        self.assertNotIn("not in the road table", why)

    def test_parse_refuses_a_missing_dump(self):
        T.CFG = dict(T.SMOKE)
        with self.assertRaises(RuntimeError):
            T.gap_parse("CLASS ORACLE GAP\n", "knight", 1)
        r = T.gap_parse("GAPFIGHT knight nat 0 80.0 85.5\nGAPSIT knight attack|idle|idle|hp:hi,near:melee,foes:1 3 9.5\nGAPGEN knight block 4\nGAPDEC knight 50\n", "knight", 7)
        self.assertEqual((r["fights"], r["sit"]["attack|idle|idle|hp:hi,near:melee,foes:1"], r["gen"]["block"], r["dec"]), ([(7, 0, "nat", 80.0, 85.5)], (3, 9.5), 4, 50))

    def test_order_divergences_are_classified(self):   # GAPORD (S5-C review finding 5)
        T.CFG = dict(T.SMOKE)
        r = T.gap_parse("GAPFIGHT knight nat 0 80.0 85.5\nGAPSIT knight attack|idle|idle|x 3 9.5\nGAPORD knight order:free:own|order:stand:firing|unpaired|x 2 4.0\nGAPORD evoker order:free:own|order:stand:hold|ranked|x 1 1.0\nGAPDEC knight 50\n", "knight", 7)
        self.assertEqual(r["sit"], {"attack|idle|idle|x": (3, 9.5), "order:free:own|order:stand:firing|unpaired|x": (2, 4.0)})
        self.assertEqual(T.classify("order:free:own", "order:stand:firing", "unpaired", {})[0], "c")
        self.assertEqual(T.classify("order:stand:refused", "order:free:own", "ranked", {})[0], "b")
        self.assertEqual(T.classify("order:free:own", "order:stand:hold", "ranked", {})[::2], ("a", []))
        fams, a = T.a_families(T.gap_merge([r]))
        self.assertEqual(fams, ["attack"])
        self.assertAlmostEqual(a, 9.5 / 13.5)   # the order's cost is in the total

    def test_the_gap_classes_sum_to_the_gap(self):
        for gap in (5.5, -0.713, 0.0, 1.0 / 3.0):
            for rows in ([("a", 9.5), ("c", 4.0)], [("a", 1.0), ("b", 1.0), ("c", 1.0)], [], [("d", 0.0)]):
                self.assertAlmostEqual(sum(T.class_gap(gap, rows).values()), round(gap, 3), places=6)
        self.assertEqual(T.class_gap(6.0, [("a", 2.0), ("c", 1.0)]), {"a": 4.0, "b": 0.0, "c": 2.0, "d": 0.0, "unseen": 0.0})
        self.assertEqual(T.class_gap(6.0, [])["unseen"], 6.0)


class Logistics(unittest.TestCase):
    def test_logi_class(self):
        self.assertEqual(T.logi_class("sell_run", "base:go_on", "orc:sell_run")[0], "c")
        self.assertEqual(T.logi_class("gold", "base:leave", "orc:take")[0], "c")
        self.assertEqual(T.logi_class("bow", "base:leave", "orc:take")[0], "c")       # gathering gear to sell
        self.assertEqual(T.logi_class("bow", "base:take", "orc:leave")[0], "a")
        self.assertEqual(T.logi_class("potion_h", "base:leave", "orc:take")[0], "a")  # the potion floor / the row param
        self.assertEqual(T.logi_class("ammo", "base:take", "orc:leave")[0], "a")


class CardGateF4F5(unittest.TestCase):   # review F4 / F5 of b59b0a1a
    def test_every_cell_has_a_card_and_parses(self):
        T.CARDS.clear()
        cards = T.load_cards()
        for c in T.CELLS:
            self.assertIn(T.card_alias().get(c, c), cards, c)
        self.assertTrue(all(cards[T.card_alias().get(c, c)]["bands"] for c in ("knight", "mage")))

    def test_one_band_out_with_persona_flat_passes_an_aggregate_drop_fails(self):   # sim batch T2: the bands are informational, the persona is the screen
        saved = T.play_metrics
        try:
            # start has no taunt sample, the new table has one outside the knight's bound: an INFO row, and the persona (100 -> 95) stays inside the screen
            T.play_metrics = lambda cls, curves, sets=None: ({"contact%": (80.0, 0.1)} if curves == ["a"] else {"contact%": (80.0, 0.1), "taunt/min": (0.0, 0.1)})
            g = T.card_potion_gate("knight", ["a"], ["b"])
            self.assertTrue(g["ok"], g["fails"])
            row = [r for r in g["card"] if r["metric"] == "taunt_per_min"][0]
            self.assertEqual((row["verdict"], row["ok"]), ("info", False))              # still reported per band
            self.assertAlmostEqual(g["persona"]["new"][0], 95.0, places=6)
            # start present, new missing: reported, no failure (the persona counts the bands that have a sample)
            T.play_metrics = lambda cls, curves, sets=None: ({"contact%": (80.0, 0.1), "taunt/min": (3.0, 0.1)} if curves == ["a"] else {"contact%": (80.0, 0.1)})
            self.assertTrue(T.card_potion_gate("knight", ["a"], ["b"])["ok"])
            # an aggregate drop past the screen fails: contact 80 -> 0 (credit 1 -> 0) with taunt flat
            T.play_metrics = lambda cls, curves, sets=None: ({"contact%": (80.0, 0.1), "taunt/min": (3.0, 0.1)} if curves == ["a"] else {"contact%": (0.0, 0.1), "taunt/min": (3.0, 0.1)})
            g = T.card_potion_gate("knight", ["a"], ["b"])
            self.assertTrue(any("persona 100.0 -> 50.0" in f for f in g["fails"]), g["fails"])
            # a drop under SHAPE_SCREEN_DROP passes; the start sampled and the new table nothing: fails
            T.play_metrics = lambda cls, curves, sets=None: ({"contact%": (80.0, 0.1), "taunt/min": (3.0, 0.1)} if curves == ["a"] else {"contact%": (55.0, 0.1), "taunt/min": (3.0, 0.1)})
            self.assertTrue(T.card_potion_gate("knight", ["a"], ["b"])["ok"])          # contact 55: credit 1 - 5 / 30, persona 91.7
            T.play_metrics = lambda cls, curves, sets=None: ({"contact%": (80.0, 0.1)} if curves == ["a"] else {})
            g = T.card_potion_gate("knight", ["a"], ["b"])
            self.assertTrue(any("no band sampled" in f for f in g["fails"]), g["fails"])
            # 2 se of the difference widens the screen: the same 50-point drop with very noisy reads passes
            T.play_metrics = lambda cls, curves, sets=None: ({"contact%": (80.0, 40.0)} if curves == ["a"] else {"contact%": (30.0, 40.0)})
            self.assertTrue(T.card_potion_gate("knight", ["a"], ["b"])["ok"])
        finally:
            T.play_metrics = saved

    def test_persona_equals_the_sims_on_a_fixture(self):
        # the knight's (and four more) natural cell of the committed v4 baseline (`--utility v1 --world v4 --classes beta1`, seed 1, 8 fights) and the
        # sim's own `persona` metric of the same run (its results file, sim batch T2): the Python mirror is Playstyles.h Persona
        want = {"knight": 98.0299, "warrior": 87.694, "mercenary": 50.0, "conjurer": 77.4454, "warlock": 61.6268, "healer": 93.1857}
        rows = {}
        for line in open(os.path.join(os.path.dirname(os.path.abspath(T.__file__)), "baseline_v4_builtin.txt")):
            if line.startswith("#"):
                continue
            k, v = line.rstrip("\n").rsplit("=", 1)
            cls, br, metric = k.split("|", 2)
            if br == "natural" and float(v) >= 0:
                rows.setdefault(cls, {})[metric] = (float(v), 0.0)
        for cls, p in want.items():
            self.assertAlmostEqual(T.persona(cls, rows[cls])[0], p, places=3, msg=cls)


class GapSearchG1(unittest.TestCase):   # review G1 / G2 of 7e883a9a
    def test_auto_gate_rejection_keeps_nothing(self):   # review F3 of b59b0a1a: decisions=auto, the card + potion gate rejects every value
        T.CFG = dict(T.SMOKE, force=False)
        T.A = types.SimpleNamespace(worlds=["builtin"], out=tempfile.mkdtemp(), decisions="auto")
        T.SUMMARY["stages"] = {"classes": {"knight": {"live": [["attack.x.w", 1.0]], "base": []}}}
        T.SUMMARY["open_decisions"] = []
        T.SUMMARY["auto_decisions"] = []
        names = ("all_knobs", "class_knobs", "final_curves", "jmany", "req", "paired", "judge", "widen", "log", "save_summary", "stage_joint", "gap_runs", "gap_merge", "card_potion_gate")
        saved = {k: getattr(T, k) for k in names}
        try:
            T.all_knobs = lambda: ([], [])
            T.class_knobs = lambda c, k: [("attack.x.w", "{c}:attack.x.w={v}", 1.0, [0.5, 2.0])]
            T.final_curves = lambda: []
            T.widen = lambda n, sh, tried, side: [4.0] if side == "up" else []
            T.req = lambda w, c, cfg, curves, seeds: tuple(curves)
            T.jmany = lambda reqs: list(reqs)
            gain = {(): 0.0, ("knight:attack.x.w=0.75",): 0.5, ("knight:attack.x.w=1.5",): 0.1, ("knight:attack.x.w=4.0",): 0.9}
            T.paired = lambda a, b: (gain[b] - gain[a], 0.05)
            T.judge = lambda c, base, spec, forced=False: {"accepted": True, "why": "ACCEPTED", "steps": {"holdout": [1, 0.1], "cross_world": {"mean/g3": [1, 0.1]}}}
            T.card_potion_gate = lambda cls, anchor, new: {"ok": False, "fails": ["card test: rejected"], "card": [], "potion": []}
            T.log = lambda m: None
            T.save_summary = lambda: None
            T.stage_joint = lambda: T.SUMMARY["stages"].__setitem__("joint", {"verdict": "PASS"})
            T.gap_runs = lambda tasks: []
            T.gap_merge = lambda parts: {"fights": [(1, 0, "nat", 1.0, 1.0)]}
            st = {"clusters": {"knight": {"rows": [{"class": "a", "families": ["attack"], "dU_per_fight": 1.0}]}}, "search": {}, "kept": {}, "cells": {"knight/builtin": {"seeds": 1}}}
            changed = T.gap_search(st, ["knight"])
        finally:
            for k, v in saved.items():
                setattr(T, k, v)
        self.assertEqual(st["kept"].get("knight", []), [])   # nothing the gate rejected is added to the kept set
        self.assertEqual(changed, [])
        self.assertTrue(all(not r["accepted"] for r in st["search"]["knight"]["rows"]))
        self.assertTrue(any(d["verdict"] == "rejected" for d in T.SUMMARY["auto_decisions"]))

    def test_in_range_judged_even_when_a_far_value_wins(self):
        T.CFG = dict(T.SMOKE, force=False)
        T.A = types.SimpleNamespace(worlds=["builtin"], out=tempfile.mkdtemp(), decisions="ask")
        T.SUMMARY["stages"] = {"classes": {"knight": {"live": [["attack.x.w", 1.0]]}}}
        T.SUMMARY["open_decisions"] = []
        judged = []
        saved = {k: getattr(T, k) for k in ("all_knobs", "class_knobs", "final_curves", "jmany", "req", "paired", "judge", "widen", "log", "save_summary", "stage_joint", "gap_runs", "gap_merge")}
        try:
            T.all_knobs = lambda: ([], [])
            T.class_knobs = lambda c, k: [("attack.x.w", "{c}:attack.x.w={v}", 1.0, [0.5, 2.0])]
            T.final_curves = lambda: []
            T.widen = lambda n, sh, tried, side: [4.0] if side == "up" else []
            T.req = lambda w, c, cfg, curves, seeds: tuple(curves)
            T.jmany = lambda reqs: list(reqs)
            gain = {(): 0.0, ("knight:attack.x.w=0.75",): 0.5, ("knight:attack.x.w=1.5",): 0.1, ("knight:attack.x.w=4.0",): 0.9}
            T.paired = lambda a, b: (gain[b] - gain[a], 0.05)
            T.judge = lambda c, base, spec, forced=False: (judged.append(spec), {"accepted": True, "why": "ACCEPTED", "steps": {"holdout": [1, 0.1], "cross_world": {"mean/g3": [1, 0.1]}}})[1]
            T.log = lambda m: None
            T.save_summary = lambda: None
            T.stage_joint = lambda: T.SUMMARY["stages"].__setitem__("joint", {"verdict": "PASS"})
            T.gap_runs = lambda tasks: []
            T.gap_merge = lambda parts: {"fights": [(1, 0, "nat", 1.0, 1.0)]}
            st = {"clusters": {"knight": {"rows": [{"class": "a", "families": ["attack"], "dU_per_fight": 1.0}]}}, "search": {}, "kept": {}, "cells": {"knight/builtin": {"seeds": 1}}}
            changed = T.gap_search(st, ["knight"])
        finally:
            for k, v in saved.items():
                setattr(T, k, v)
        self.assertEqual(judged, ["knight:attack.x.w=0.75", "knight:attack.x.w=4.0"])   # both groups judged, in-range first
        self.assertEqual(st["kept"], {"knight": ["knight:attack.x.w=0.75"]})            # only the in-range one is written
        self.assertEqual(changed, ["knight"])
        self.assertTrue(any("past the range tried" in d["what"] for d in T.SUMMARY["open_decisions"]))

    def test_gap_runs_before_the_table_readers(self):
        o = T.DEFAULT_STAGES.split(",")
        self.assertTrue(all(o.index("gap") < o.index(x) for x in ("floor", "rating", "recalib", "globals", "consts")))
        f = T.FOR_CLASS_STAGES.split(",")
        self.assertLess(f.index("gap"), f.index("floor"))


class Race(unittest.TestCase):   # tune 2.11.1: racing decides which candidates get the full seeds, never the bar
    def setUp(self):
        self.oldA, self.oldj = T.A, T.jmany
        T.A = types.SimpleNamespace(no_race=False)
        # candidate id in `sets`: J = base + effect + noise(seed); "b" = the base
        eff = {None: 0.0, "c0": 0.0, "c1": 1.0, "c2": -1.0, "c3": 0.9}
        noise = lambda s: ((s * 7919) % 13 - 6) * 0.05
        self.calls = []
        def jm(reqs):
            self.calls.append([(r[4], len(r[6])) for r in reqs])
            return [[(10.0 + eff[r[4]] + noise(s), 0, 1) for s in r[6]] for r in reqs]
        T.jmany = jm

    def tearDown(self):
        T.A, T.jmany = self.oldA, self.oldj

    def mk(self, sets):
        return T.req("builtin", "x", "g3", [], range(1, 65), sets)

    def test_losers_drop_early_winners_run_full(self):
        b, rr = T.race(self.mk(None), [self.mk("c0"), self.mk("c1"), self.mk("c2"), self.mk("c3")], range(1, 65))
        self.assertIsNone(rr[0][0]); self.assertEqual(rr[0][1], 16)       # no effect: under the 0.15 J bar at 3 sigma after 16 seeds
        self.assertIsNone(rr[2][0])                                        # a loss
        self.assertIsNotNone(rr[1][0]); self.assertEqual(len(rr[1][0]), 64)   # the leader is measured on every seed
        self.assertEqual(len(b), 64)

    def test_no_race_measures_everything(self):
        T.A.no_race = True
        b, rr = T.race(self.mk(None), [self.mk("c0"), self.mk("c1")], range(1, 65))
        self.assertTrue(all(r is not None and len(r) == 64 for r, _ in rr))
        self.assertEqual(len(self.calls), 1)


class NewTables(unittest.TestCase):   # tune 2.11.1: one knob = one native member
    def fields(self, path, struct):
        import re
        txt = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../native/iaus/" + path)).read()
        body = txt[txt.index("struct %s {" % struct):]
        body = body[:body.index("\n    };")]
        out = set()
        for m in re.finditer(r"^\s*(float|int)\s+([^;]+);", body, re.M):
            for part in m.group(2).split(","):
                out.add(part.split("=")[0].strip())
        return out

    def test_worth_knobs_cover_worthtable(self):
        names = [n.split(".", 1)[1] for n, _, _ in T.WORTH_KNOBS] + [n.split(".", 1)[1] for n in T.WORTH_NOT_SEARCHED]
        self.assertEqual(len(names), len(set(names)))
        self.assertEqual(set(names), self.fields("kernel/KWorth.h", "WorthTable"))
        for n, sh, _ in T.WORTH_KNOBS:   # every searched worth knob starts from the game's own shipped value (one source of truth)
            self.assertAlmostEqual(sh, T.native_default("kernel/KWorth.h", "WorthTable", n.split(".", 1)[1]), places=4, msg=n)

    def test_loot_knobs_cover_loottuning(self):
        names = {n.split(".", 1)[1] for n, _, _ in T.LOOT_KNOBS + T.LOOT_EPISODE_KNOBS} | {n.split(".", 1)[1] for n in T.LOOT_NOT_SEARCHED}
        self.assertEqual(names, self.fields("LootNeed.h", "LootTuning"))
        self.assertFalse({n for n, _, _ in T.LOOT_KNOBS + T.LOOT_EPISODE_KNOBS} & set(T.LOOT_NOT_SEARCHED))
        self.assertEqual([n for n, _, _ in T.LOOT_EPISODE_KNOBS], ["loot.batchHoldMinSec"])   # review of 9689734b (S2, S6): the guard timers, the bar floor and the gate rows are NOT searched
        for n in ("guardFreshSec", "guardUnreadMaxSec", "guardRepostSec", "guardBarFloorSec", "gateReadmitSec", "gateConeDeg", "gateBeyondU", "gateReadmitMoveU", "gateRepeatU", "gateShortU", "gateNearU", "gatePassU", "gatePassRunU"):
            self.assertIn("loot." + n, T.LOOT_NOT_SEARCHED)
        tune_h = open(os.path.join(os.path.dirname(os.path.abspath(T.__file__)), "Tune.h"), encoding="utf-8").read()
        for n, _, _ in T.LOOT_KNOBS + T.LOOT_EPISODE_KNOBS:
            self.assertIn('"%s"' % n, tune_h, n)   # every searched row is one `--set` reaches (Tune.h kLootKnobsF / kLootKnobsI)

    def test_stale_list_is_refused(self):
        d = tempfile.mkdtemp()
        for name, text, want in (("old", '{"archetype":18,"av":-1}', True), ("new", '{"archetype":18,"summon":[3,4]}', False), ("none", '{"archetype":0}', False)):
            p = os.path.join(d, name)
            open(p, "w").write(text)
            self.assertEqual(T.stale_spawns(p), want, name)

    def test_list_without_placed_rows_is_refused(self):   # placed-spells L1
        d = tempfile.mkdtemp()
        for name, text, want in (("old", '{"archetype":0}', True), ("new", '{"archetype":0,"placedSchema":2}', False), ("schema1", '{"archetype":0,"placedSchema":1}', True), ("none", '{}', False)):
            p = os.path.join(d, name)
            open(p, "w").write(text)
            self.assertEqual(T.stale_placed(p), want, name)

    def test_loot_gate_constants_mirror_native(self):
        # three numbers the lab cannot include (they sit in engine-typed code): Loot.h Rules against native
        here = os.path.dirname(os.path.abspath(T.__file__))
        native = open(os.path.join(here, "..", "..", "native", "logistics", "LootTravel_internal.h"), encoding="utf-8").read()
        lab = open(os.path.join(here, "Loot.h"), encoding="utf-8").read()
        for nat, mine in (("kPassMaxGapSec", "passMaxGapSec"), ("kPassSlackU", "passSlackU"), ("kGateFloorBand", "gateFloorU")):
            a = re.findall(r"constexpr float\s+%s\s*=\s*([0-9.]+)f;" % nat, native)
            b = re.findall(r"\b%s = ([0-9.]+)f" % mine, lab)
            self.assertEqual((len(a), len(b)), (1, 1), nat)
            self.assertEqual(float(a[0]), float(b[0]), nat)

    def test_loot_episode_command_and_key(self):
        saved = (T.A, T.CFG, T.CACHE_DIR, os.environ.get("MFO_ENV_CACHE"), dict(T.TEXT), dict(T._ENV_IDENT))
        try:
            self.loot_episode_command_and_key()
        finally:
            T.A, T.CFG, T.CACHE_DIR = saved[:3]
            os.environ.pop("MFO_ENV_CACHE")
            if saved[3] is not None:
                os.environ["MFO_ENV_CACHE"] = saved[3]
            T.TEXT.clear(); T.TEXT.update(saved[4]); T._ENV_IDENT.clear(); T._ENV_IDENT.update(saved[5])

    def loot_episode_command_and_key(self):
        d = tempfile.mkdtemp()
        T.CACHE_DIR = d + "/"
        os.environ["MFO_ENV_CACHE"] = d
        for f, t in (("index.json", "{}"), ("Tuxborn.loot.json", "one"), ("Vanilla.loot.json", "one")):
            open(os.path.join(d, f), "w").write(t)
        T.A = types.SimpleNamespace(bin=os.path.join(d, "sim"), out=d, builtin_worth=None, loot_places="", world="v3")
        open(T.A.bin, "w").write("#!/bin/sh\necho ran >> %s/runs\necho out\n" % d)
        os.chmod(T.A.bin, 0o755)
        T.CFG = dict(T.FULL)
        self.assertEqual(T.sim_cmd("builtin", "epi:melee,mage", "g3", [], "loot.batchHoldMinSec=6.0", None)[1:],
                         ["--no-json", "--threads", "1", "--loot-report", "6", "--loot-score", "--classes", "melee,mage", "--set", "loot.batchHoldMinSec=6.0"])
        k0, c0 = T.key_of("builtin", "epi:melee", "g3", [], None, None), T.key_of("builtin", "melee", "g3", [], None, None)
        T.A.loot_places = "Tuxborn"
        cmd = T.sim_cmd("builtin", "epi:melee", "g3", [], None, None)
        self.assertEqual(cmd[cmd.index("--env-set") + 1], "Tuxborn")
        self.assertTrue(cmd[cmd.index("--loot-list") + 1].endswith("Tuxborn.loot.json"))
        self.assertEqual(T.loot_world_args(True)[1], "Tuxborn/heldout")
        k1 = T.key_of("builtin", "epi:melee", "g3", [], None, None)
        self.assertNotEqual(k0, k1)   # another set of places is another cache key
        # driver E1: the loot table is part of the key of every loot-world run, and of no other
        runs = lambda: len(open(os.path.join(d, "runs")).read().split()) if os.path.exists(os.path.join(d, "runs")) else 0
        T.text_run("lootrep:x", [T.A.bin], "builtin"); T.text_run("lootrep:x", [T.A.bin], "builtin"); T.text_run("gap:x", [T.A.bin], "builtin")
        self.assertEqual(runs(), 2)
        open(os.path.join(d, "Tuxborn.loot.json"), "w").write("re-extracted")
        self.assertNotEqual(k1, T.key_of("builtin", "epi:melee", "g3", [], None, None))
        self.assertEqual(c0, T.key_of("builtin", "melee", "g3", [], None, None))          # a combat run does not read it
        T.text_run("lootrep:x", [T.A.bin], "builtin"); T.text_run("gap:x", [T.A.bin], "builtin")
        self.assertEqual(runs(), 3)                                                        # the report ran again, the gap run replayed
        k2 = T.key_of("builtin", "epi:melee", "g3", [], None, None)
        open(os.path.join(d, "Vanilla.loot.json"), "w").write("another set's")
        self.assertEqual(k2, T.key_of("builtin", "epi:melee", "g3", [], None, None))
        T._ENV_IDENT.clear()
        open(os.path.join(d, "a.mfoenv"), "w").write("a place")                            # the places are read in every --world
        self.assertNotEqual(k2, T.key_of("builtin", "epi:melee", "g3", [], None, None))
        os.remove(os.path.join(d, "Tuxborn.loot.json"))
        with self.assertRaises(SystemExit):
            T.key_of("builtin", "epi:melee", "g3", [], None, None)                         # a missing table is never an empty hash

    def test_loot_gate_check(self):   # loot review R2: paired per seed, beyond noise, and the "takes less" rows reject
        notes, saved = [], T.open_decision
        T.open_decision = lambda what, why, **kw: notes.append((what, why))
        try:
            def rep(crimes, **rows):   # row -> per-seed values (4 seeds); the gate value is their mean
                rows["crimes"] = crimes
                return {"gate": {k: [sum(v) / len(v), False] for k, v in rows.items()}, "seeds": {k: dict(zip(range(9501, 9505), v)) for k, v in rows.items()}}
            ship = rep([0, 0, 0, 0], **{"leftRR/ep": [1.0, 1.2, 0.8, 1.0], "roadLeft%": [40.0, 41.0, 39.0, 40.0], "restart%": [20.0, 22.0, 18.0, 20.0]})
            why, rows = T.loot_gate_check("train", ship, rep([0, 0, 0, 0], **{"leftRR/ep": [1.3, 0.9, 0.9, 1.0], "roadLeft%": [40.0, 41.0, 39.0, 40.5], "restart%": [20.0, 23.0, 17.5, 20.0]}))
            self.assertIsNone(why)                                           # worse on some seeds, not beyond noise: neither flagged nor rejected
            self.assertEqual(notes, [])
            self.assertEqual(rows["leftRR/ep"][4], "ok")
            why, rows = T.loot_gate_check("train", ship, rep([0, 0, 0, 0], **{"leftRR/ep": [1.0, 1.2, 0.8, 1.0], "roadLeft%": [40.0, 41.0, 39.0, 40.0], "restart%": [25.0, 27.5, 23.0, 25.0]}))
            self.assertIsNone(why)                                           # another row worse beyond noise: a note
            self.assertEqual(len(notes), 1); self.assertIn("restart%", notes[0][1])
            why, rows = T.loot_gate_check("heldout", ship, rep([0, 0, 0, 0], **{"leftRR/ep": [1.0, 1.2, 0.8, 1.0], "roadLeft%": [55.0, 57.0, 54.0, 56.0], "restart%": [20.0, 22.0, 18.0, 20.0]}))
            self.assertIn("roadLeft%", why)                                  # a reject row worse beyond noise, though under its bound: REJECTED
            self.assertEqual(rows["roadLeft%"][4], "REJECT")
            why, _ = T.loot_gate_check("heldout", ship, rep([0, 1, 0, 0], **{"leftRR/ep": [1.0, 1.2, 0.8, 1.0], "roadLeft%": [40.0, 41.0, 39.0, 40.0], "restart%": [20.0, 22.0, 18.0, 20.0]}))
            self.assertIn("crimes", why)                                     # one more crime: rejected, no noise band
            self.assertEqual(set(T.LOOT_REJECT_ROWS), {"leftRR/ep", "goldLeftRR/ep", "roadLeft%", "dibsNear/ep"})
        finally:
            T.open_decision = saved

    def test_values_in_range(self):
        shares = {"dangerSpan", "magickaWinLine", "staminaWinLine", "winNeed", "wealthFrac", "restoreCostScale", "restoreUseWeight", "floor", "foodMinGain",
                  "takeThreshold", "needBase", "needSlope", "roomKnee", "buffScale", "foodScale"}
        for n, sh, vals in T.WORTH_KNOBS + T.LOOT_KNOBS:
            f = n.split(".", 1)[1]
            self.assertNotIn(sh, vals, n)
            for v in vals:
                self.assertGreaterEqual(v, 0, n)
                if f in shares:
                    self.assertLessEqual(v, 1.0, n)

    def test_loot_command_and_key(self):
        d = tempfile.mkdtemp()
        T.A = types.SimpleNamespace(bin="/x/sim", out=d, builtin_worth=None)
        T.CFG = dict(T.FULL)
        open(T.uses_path(), "w").write("melee 0\n")
        open(T.A.bin if os.path.exists(T.A.bin) else os.path.join(d, "sim"), "w").write("x")
        T.A.bin = os.path.join(d, "sim")
        cmd = T.sim_cmd("builtin", "logi:melee,mage", "g3", [], "loot.healthTarget=8", None)
        self.assertEqual(cmd[1:], ["--no-json", "--logistics", "8", "--logi-policy", "iaus", "--logi-score", "--logi-consumables", "--logi-uses", T.uses_path(), "--classes", "melee,mage", "--set", "loot.healthTarget=8"])
        self.assertIn("uses:", T.key_of("builtin", "logi:melee", "g3", [], None, None))
        self.assertNotIn("uses:", T.key_of("builtin", "melee", "g3", [], None, None))


class PostureCheck(unittest.TestCase):   # posture-and-chaos-plan.md 1.4: the final table once more with nobody's stagger rules but the engine's
    def setUp(self):
        self.saved, self.was, self.st = dict(T.SUMMARY), {k: getattr(T, k) for k in ("jmany", "guard_report", "cells", "log", "CFG")}, dict(T.shipcfg.STATE)
        self.a = T.A
        T.SUMMARY.clear()
        T.SUMMARY.update({"stages": {"classes": {"knight": {"kept": ["knight:family.7=0.2"]}, "mage": {"kept": ["mage:0.7.a=0.9"]}}}, "open_decisions": [], "auto_decisions": []})
        T.shipcfg.STATE["mode"], T.CFG = "game", {"train": 8, "hold": 8}
        T.A = types.SimpleNamespace(worlds=["builtin", "Vanilla"], decisions="auto", stages="")
        T.cells, T.log = (lambda: ["knight", "mage", "ranged"]), lambda *a, **k: None
        T.guard_report = lambda w, c, s: {"guarded%": 40.0, "blocked_hits/f": 2.0, "stamina_at_hit%": 55.0, "stamina_paid": 3.0, "breaks/f": 0.1, "breaks%": 5.0, "breaks_all/f": 0.2, "refused/f": 0.3, "cells": 3}
        self.asked, self.lose = [], {}

        def jmany(reqs):
            self.asked += reqs
            return [[((self.lose.get((w, c), 0.0) if curves else 0.0) + 0.1 * (s % 3) * (1 if curves else 0.5), 0.0) for s in seeds] for w, c, cfg, curves, sets, b, seeds in reqs]
        T.jmany = jmany
        self.dir, self.cache, self.mine = tempfile.mkdtemp(), T.CACHE_DIR, set()
        T.CACHE_DIR = self.dir + "/"
        for w in ("Vanilla", "LoreRim"):
            json.dump({"list": w, "modsSchema": 2, "poise": {"present": w == "LoreRim"}}, open(T.CACHE_DIR + w + ".combatmods.json", "w"))
            json.dump({"schema": 2}, open(T.CACHE_DIR + w + ".gear.json", "w"))

    def tearDown(self):
        T.CACHE_DIR = self.cache
        shutil.rmtree(self.dir)
        T.SUMMARY.clear()
        T.SUMMARY.update(self.saved)
        for k, v in self.was.items():
            setattr(T, k, v)
        T.shipcfg.STATE.clear()
        T.shipcfg.STATE.update(self.st)
        T.A = self.a

    def test_a_table_made_worse_on_purpose_is_flagged_and_its_cell_held(self):
        """A knight value that loses in one world. The incumbent and the final table, never one of them twice."""
        T.cells = lambda: ["knight", "mage", "ranged"] + ["c%d" % i for i in range(20)]
        self.lose[("Vanilla", "knight")] = -0.5
        T.stage_posturecheck()
        st = T.SUMMARY["stages"]["posturecheck"]
        self.assertTrue(st["verdict"].startswith("FAIL: knight on Vanilla"), st["verdict"])
        self.assertEqual((st["held"], st["withheld"], st["whole"], T.final_curves()), (["knight"], ["knight:family.7=0.2"], [], ["mage:0.7.a=0.9"]))
        self.assertEqual({r[2] for r in self.asked}, {T.TR() + "+posture=off"})
        self.assertEqual({r[3] for r in self.asked}, {(), ("knight:family.7=0.2", "mage:0.7.a=0.9")})
        self.assertIn("POSTURE CHECK FAILED: knight", json.dumps(T.SUMMARY["auto_decisions"]))
        self.assertEqual(T.rerun_after("posturecheck", ["joint", "posturecheck"], ["summary"])[0], ["joint", "posturecheck"])
        self.lose.clear()   # the second pass, on the table without it
        T.stage_posturecheck()
        self.assertEqual((T.SUMMARY["stages"]["posturecheck"]["verdict"], T.final_curves()), ("PASS", ["mage:0.7.a=0.9"]))
        self.assertEqual(T.rerun_after("posturecheck", ["joint", "posturecheck"], ["summary"])[0], [])

    def test_a_cell_that_loses_with_no_value_of_its_own_keeps_its_incumbent_and_the_rest_ships(self):
        T.SUMMARY["stages"]["joint"] = {"verdict": "PASS", "table": T.final_curves(), "sets": T.final_sets()}
        self.assertEqual(T.ship_state()["needs_joint_rerun"], "")
        T.cells = lambda: ["knight", "mage", "ranged"] + ["c%d" % i for i in range(20)]   # one cell of many: its world as a whole does not lose
        self.lose.update({("builtin", "ranged"): -0.5, ("builtin", "knight"): 0.5})
        T.stage_posturecheck()
        st = T.SUMMARY["stages"]["posturecheck"]
        self.assertEqual((st["held"], st["withheld"], st["incumbent"], st["whole"]), ([], [], ["ranged"], []))
        self.assertTrue(st["verdict"].startswith("FAIL: ranged on builtin"))
        self.assertIn("keeps the incumbent", json.dumps(T.SUMMARY["auto_decisions"]))
        self.assertIn("ranged", "\n".join(T.guard_md(st)))
        self.assertEqual((T.ship_state()["needs_joint_rerun"], T.ship_state()["table"]), ("", T.final_curves()))

    def test_a_world_that_loses_as_a_whole_holds_the_table(self):
        """Every cell a little worse, none of them by enough to be flagged alone."""
        T.SUMMARY["stages"]["joint"] = {"verdict": "PASS", "table": T.final_curves(), "sets": T.final_sets()}
        self.lose.update({("Vanilla", c): -0.14 for c in T.cells()})
        T.stage_posturecheck()
        st = T.SUMMARY["stages"]["posturecheck"]
        self.assertEqual((st["held"], st["incumbent"], st["whole"]), ([], [], ["Vanilla"]))
        self.assertIn("Vanilla", T.ship_state()["needs_joint_rerun"])
        self.assertEqual(T.ship_state()["table"], [])

    def test_the_rule_is_holms_and_the_floor(self):
        """60 truly equal cells: one at 2.2 se is no finding, one at 4 se is. A loss under ACCEPT_MIN_J is none however sure it is."""
        even = {("Vanilla", "c%d" % i): (0.0, 0.3) for i in range(60)}
        j = lambda **kw: T.posture_judge({**even, **{("Vanilla", k): v for k, v in kw.items()}}, {"c1"}, {"Vanilla": (0.0, 0.1)})
        self.assertEqual(j(c1=(-0.66, 0.3)), ([], [], [], []))
        self.assertEqual(j(c1=(-1.2, 0.3), c2=(-1.2, 0.3))[1:], (["c1"], ["c2"], []))
        self.assertEqual(j(c1=(-0.14, 0.01)), ([], [], [], []))
        self.assertEqual(T.posture_judge(even, set(), {"Vanilla": (-0.1, 0.04), "builtin": (-0.1, 0.06)})[3], ["Vanilla"])

    def test_a_list_with_its_own_meter_is_left_out_and_the_seeds_are_its_own(self):
        T.A.worlds = ["builtin", "LoreRim"]
        self.lose[("LoreRim", "knight")] = -5.0
        T.stage_posturecheck()
        st = T.SUMMARY["stages"]["posturecheck"]
        self.assertEqual((st["verdict"], st["skipped"], {r[0] for r in self.asked}), ("PASS", ["LoreRim"], {"builtin"}))
        self.assertIn("LoreRim", "\n".join(T.guard_md(st)))
        seeds = {s for r in self.asked for s in r[6]}
        self.assertEqual((min(seeds), len(seeds)), (T.POSTURE0, 16))
        src = open(T.__file__, encoding="utf-8").read()
        self.assertEqual([x for x in re.findall(r"(?:range\(|= )(1[0-9]{4})\b", src) if x not in (str(T.POSTURE0), str(T.FOE0))], [])
        self.assertGreaterEqual(T.FOE0, T.POSTURE0 + 1000)   # stage_foeways' own, behind the posture check's
        starts = [int(x) for x in re.findall(r"(?:range\(|SEEDS0 = |FINAL0 = |GATE0 = )([1-9][0-9]{3})\b", src)]   # the other stages' ranges, each under a thousand seeds long
        self.assertTrue(starts and T.POSTURE0 > max(starts) + 1000, (T.POSTURE0, starts))
        T.A.worlds, self.asked = ["LoreRim"], []
        T.stage_posturecheck()
        self.assertEqual((self.asked, T.SUMMARY["stages"]["posturecheck"]["verdict"][:16]), ([], "nothing to check"))

    def test_nothing_runs_under_legacy_and_the_arm_is_a_switch(self):
        self.assertEqual(T.shipcfg.config_flags("shipped+posture=off")[-2:], ["--ship-set", "posture=off"])
        self.assertNotEqual(T.shipcfg.config_ident("shipped+posture=off"), T.shipcfg.config_ident("shipped"))
        T.shipcfg.STATE["mode"] = "legacy"
        T.stage_posturecheck()
        self.assertEqual((self.asked, T.SUMMARY["stages"]["posturecheck"]["verdict"][:7]), ([], "not run"))

    def test_the_potion_worth_is_measured_with_the_rounds_posture_tables(self):
        """Its command, its stamp, and what potion_worth.py asks the simulator."""
        import potion_worth
        tab, ran = os.path.join(self.dir, "potworth-Vanilla.txt"), []
        open(os.path.join(self.dir, "Vanilla.sim.json"), "w").write("{}")
        T.A = types.SimpleNamespace(bin=__file__, jobs=2)
        T.CFG = {"calib_fights": 5}

        def run(cmd, **kw):
            ran.append(cmd)
            open(cmd[cmd.index("--out") + 1], "w").write("t")
            return types.SimpleNamespace(returncode=0, stdout="", stderr="")
        was = T.subprocess
        T.subprocess = types.SimpleNamespace(run=run)
        try:
            T.measure_worth(tab, "Vanilla", 3)
            T.measure_worth(tab, "Vanilla", 3)
            self.assertEqual(len(ran), 1)
            lore = T.CACHE_DIR + "LoreRim.combatmods.json"
            self.assertEqual(ran[0][ran[0].index("--posture-default") + 1], lore)
            self.assertIn("posture:" + T.sha(lore), json.loads(open(tab + ".inputs").read()))
            json.dump({"list": "LoreRim", "modsSchema": 2, "poise": {"present": True, "toNPC": 1.3}}, open(lore, "w"))
            getattr(T.sha, "cache_clear", lambda: None)()
            T.measure_worth(tab, "Vanilla", 3)   # another table: measured again
            self.assertEqual(len(ran), 2)
            gear = T.CACHE_DIR + "Vanilla.gear.json"
            self.assertIn("gear:" + T.sha(gear), json.loads(open(tab + ".inputs").read()))
            json.dump({"schema": 2, "specs": 5}, open(gear, "w"))
            getattr(T.sha, "cache_clear", lambda: None)()
            T.measure_worth(tab, "Vanilla", 3)   # other clothes: measured again
            self.assertEqual(len(ran), 3)
            T.shipcfg.STATE["mode"] = "legacy"
            T.measure_worth(tab, "Vanilla", 3)
            self.assertNotIn("--posture-default", ran[-1])
            self.assertFalse([x for x in json.loads(open(tab + ".inputs").read()) if str(x).startswith("gear:")])
        finally:
            T.subprocess = was
        seen = []
        was, potion_worth.subprocess = potion_worth.subprocess, types.SimpleNamespace(run=lambda cmd, **kw: seen.append(cmd) or types.SimpleNamespace(stdout="POTCAL knight 0 1 9 0 0 0 1 0 0 0 0\n"))
        try:
            potion_worth.measure(types.SimpleNamespace(bin="sim", jobs=1, seed0=1, seeds=1, fights=1, list=None, classes=None, curves="", set=None, out=tab, reuse_raw=False, posture_default="L.json"))
        finally:
            potion_worth.subprocess = was
        self.assertEqual(seen[0][seen[0].index("--posture-default") + 1], "L.json")

    def test_the_summary_prints_the_guard_and_the_verdict(self):
        T.SUMMARY["stages"] = {"posturecheck": {"guard": {"Vanilla": T.guard_report("", [], None)}, "verdict": "PASS", "withheld": []}}
        self.assertIn("| Vanilla | 40.0% | 2.00 | 55.0% | 3.0 | 0.100 | 5.0% | 0.200 | 0.300 |", "\n".join(T.guard_md(T.SUMMARY["stages"]["posturecheck"])))

    def test_the_guard_table_reads_the_simulators_rows(self):
        T.guard_report = self.was["guard_report"]
        was, T.text_run, T.world_args = (T.text_run, T.world_args), lambda key, cmd, world=None: "".join("%s|natural|%s=%s\n" % (c, k, v) for c, vals in (
            ("knight", (4, 50, 2, 40, 6, 1, 1.5, 3, 0)), ("mage", (0, -1, 0, -1, -1, 0, 0.5, 1, 0))) for k, v in zip(T.GUARD_ROWS, vals)), lambda w: []
        T.A = types.SimpleNamespace(bin="sim", jobs=2)
        try:
            g = T.guard_report("builtin", [], None)
        finally:
            T.text_run, T.world_args = was
        self.assertEqual((g["guarded%"], g["blocked_hits/f"], g["stamina_at_hit%"], g["stamina_paid"], g["breaks%"], g["cells"]), (50.0, 1.0, 40.0, 6.0, 50.0, 2))


class FoeWays(unittest.TestCase):   # MFO-B1240: the final table against each way the foes can behave (FoeMix.h)
    PRINT = "FOEWAYS 1a2b3c4d\nFOEWAY hold hold-engine 0.5 1 engine\nFOEWAY hold hold-none 0.25 0 varied\nFOEWAY pick pick-engine 0.7 0 engine\nFOEWAY pick pick-spread 0.3 0.2 varied\nFOEWAY pick pick-weakest 0 1 heldout\n"

    def setUp(self):
        self.saved, self.was, self.st, self.a = dict(T.SUMMARY), {k: getattr(T, k) for k in ("jmany", "cells", "log", "CFG", "mates_base", "U_SCALE", "STORE")}, dict(T.shipcfg.STATE), T.A
        self.dir = tempfile.mkdtemp()
        T.SUMMARY.clear()
        T.SUMMARY.update({"stages": {"classes": {"knight": {"kept": ["knight:family.7=0.2"]}, "mage": {"kept": ["mage:0.7.a=0.9"]}}}, "open_decisions": [], "auto_decisions": []})
        T.shipcfg.STATE.update(mode="game", set="", values={"foeMix": "on"})
        T.CFG, T.U_SCALE = {"train": 8, "hold": 8}, 1.0
        T.A = types.SimpleNamespace(worlds=["builtin", "Vanilla"], decisions="auto", stages="", bin=self.binary(self.PRINT), revalidate=False)
        self.logged = []
        T.cells, T.log, T.mates_base = (lambda: ["knight", "mage", "ranged"]), self.logged.append, lambda: True
        T.STORE = T.storemod.Store(os.path.join(self.dir, "s.sqlite"))
        self.asked, self.lose, self.on = [], {}, {}   # self.on: {(behaviour, world): J of the final table there}

        def jmany(reqs):
            self.asked += reqs
            return [[(50.0 + ((self.lose.get(c, 0.0) + self.lose.get(cfg.partition("@")[2], 0.0) + self.lose.get((cfg.partition("@")[2], c), 0.0) + self.on.get((cfg.partition("@")[2], w), 0.0)) if curves else 0.0) + 0.1 * (s % 3) * (1 if curves else 0.5) - (0.05 if curves else 0.0), 0.0) for s in seeds]
                    for w, c, cfg, curves, sets, b, seeds in reqs]
        T.jmany = jmany
        self.joint()

    def binary(self, text, rc=0):
        f = os.path.join(self.dir, "sim%d" % len(os.listdir(self.dir)))
        open(f, "w").write("#!/bin/sh\nprintf '%%s' '%s'\nexit %d\n" % (text, rc))
        os.chmod(f, 0o755)
        return f

    def joint(self):
        T.SUMMARY["stages"]["joint"] = {"verdict": "PASS", "table": T.final_curves(), "sets": T.final_sets()}

    def tearDown(self):
        shutil.rmtree(self.dir)
        T.SUMMARY.clear()
        T.SUMMARY.update(self.saved)
        for k, v in self.was.items():
            setattr(T, k, v)
        T.shipcfg.STATE.clear()
        T.shipcfg.STATE.update(self.st)
        T.A = self.a

    def test_the_behaviours_are_the_simulators_own(self):
        self.assertEqual(T.foe_ways(), {"hash": "1a2b3c4d", "played": ["engine", "hold-none", "pick-spread"], "heldout": ["pick-weakest"], "heldrows": [["pick", "pick-weakest", "1"]]})
        for bad in ("", "FOEWAYS 1a2b3c4d\n", self.PRINT.replace(" varied", " sometimes", 1), self.PRINT + "a line of something else\n"):
            T.A.bin = self.binary(bad)
            self.assertRaises(SystemExit, T.foe_ways)
        T.A.bin = self.binary(self.PRINT, rc=2)
        self.assertRaises(SystemExit, T.foe_ways)

    def test_a_table_worse_against_one_behaviour_is_refused_by_its_name(self):
        """Good on the mean of the behaviours, bad against one of them."""
        self.lose.update({"engine": 2.0, "hold-none": 2.0, "pick-spread": -1.0})
        T.stage_foeways()
        st = T.SUMMARY["stages"]["foeways"]
        self.assertGreater(sum(b["diff"][0] for b in st["behaviours"].values()), 0)
        self.assertTrue(st["verdict"].startswith("FAIL: knight against pick-spread -1.00"), st["verdict"])
        self.assertEqual((st["weakest"], st["whole"], st["bad"]), ("pick-spread", ["pick-spread"], [["pick-spread", "knight"], ["pick-spread", "mage"]]))
        d = T.SUMMARY["auto_decisions"][-1]
        self.assertEqual((d["kind"], d["verdict"]), ("behaviours", "rejected"))
        self.assertIn("pick-spread", d["what"])
        self.assertNotIn("hold-none", d["what"])
        sh = T.ship_state()
        self.assertEqual(sh["table"], [])
        self.assertIn("pick-spread", sh["needs_joint_rerun"])
        self.assertNotIn("pick-weakest", {r[2].partition("@")[2] for r in self.asked})   # a refused table never meets the held-out one

    def test_a_table_worse_against_none_ships_and_says_where_it_is_weakest(self):
        self.lose.update({"engine": 2.0, "hold-none": 0.5, "pick-spread": 1.0, "pick-weakest": 1.5})
        T.stage_foeways()
        st = T.SUMMARY["stages"]["foeways"]
        self.assertEqual((st["verdict"], st["weakest"], sorted(st["behaviours"])), ("PASS", "hold-none", ["engine", "hold-none", "pick-spread", "pick-weakest"]))
        self.assertEqual((T.ship_state()["needs_joint_rerun"], T.ship_state()["table"]), ("", T.final_curves()))
        md = "\n".join(T.foeways_md(st))
        self.assertIn("| `hold-none` **(weakest)** | 50.05 | 50.55 | +0.50 (0.01) |", md)
        self.assertIn("| `pick-weakest`, held out |", md)
        # both tables, every behaviour, every world, the classes the table moves, on seeds of its own
        self.assertEqual({r[2] for r in self.asked}, {T.TR() + "@" + y for y in ("engine", "hold-none", "pick-spread", "pick-weakest")})
        self.assertEqual({(r[0], r[1]) for r in self.asked}, {(w, c) for w in ("builtin", "Vanilla") for c in ("knight", "mage")})
        self.assertEqual({r[3] for r in self.asked}, {(), ("knight:family.7=0.2", "mage:0.7.a=0.9")})
        self.assertEqual({tuple(r[6]) for r in self.asked}, {tuple(range(T.FOE0, T.FOE0 + 16))})
        self.assertGreater(T.FOE0, T.POSTURE0 + 128)

    def test_the_held_out_behaviour_gates_like_the_others(self):
        self.lose["pick-weakest"] = -1.0
        T.stage_foeways()
        st = T.SUMMARY["stages"]["foeways"]
        self.assertIn("pick-weakest", st["verdict"])
        self.assertEqual([y for y, b in st["behaviours"].items() if b["held_out"]], ["pick-weakest"])
        self.assertEqual(T.ship_state()["table"], [])

    def test_one_class_that_loses_behind_the_others_gain_is_seen(self):
        self.lose.update({"engine": 1.0, "hold-none": 1.0, "pick-spread": 1.0, ("hold-none", "mage"): -1.5})
        T.stage_foeways()
        st = T.SUMMARY["stages"]["foeways"]
        self.assertEqual((st["bad"], st["whole"]), ([["hold-none", "mage"]], []))

    def test_the_rule_is_holms_and_the_floors(self):
        even = {("w%d" % i, "c%d" % j): (0.0, 0.3) for i in range(6) for j in range(10)}
        j = lambda cell=None, **pool: T.foe_judge({**even, **(cell or {})}, {"w%d" % i: pool.get("w%d" % i, (0.0, 0.1)) for i in range(6)}, {})[:2]
        self.assertEqual(j({("w1", "c1"): (-0.66, 0.3)}), ([], []))    # 2.2 se among 60
        self.assertEqual(j({("w1", "c1"): (-1.2, 0.3)}), ([("w1", "c1")], []))
        self.assertEqual(j({("w1", "c1"): (-0.14, 0.01)}), ([], []))   # sure, but under ACCEPT_MIN_J
        self.assertEqual(j(w2=(-0.22, 0.1)), ([], []))                 # 2.2 se among six
        self.assertEqual(j(w2=(-0.3, 0.1)), ([], ["w2"]))
        self.assertEqual(j(w2=(-0.04, 0.001)), ([], []))               # under worse()'s 0.05 J
        lists = lambda **k: T.foe_judge(even, {}, {("w%d" % i, "L%d" % n): k.get("w%d_%d" % (i, n), (0.0, 0.1)) for i in range(6) for n in range(4)})[2]
        self.assertEqual(lists(w2_1=(-0.28, 0.1)), [])                 # 2.8 se among 24
        self.assertEqual(lists(w2_1=(-0.3, 0.1)), [("w2", "L1")])
        self.assertEqual(lists(w2_1=(-0.04, 0.001)), [])               # under worse()'s 0.05 J

    def test_a_loss_on_one_list_is_refused_with_the_behaviour_and_the_list(self):   # MFO-B1251
        """+1 on one list, -1 on the other, for every class: no class and no behaviour loses over the lists together."""
        for who in ("engine", "pick-weakest"):   # a played behaviour, then the held-out one
            self.on.clear()
            self.on.update({(who, "builtin"): 1.0, (who, "Vanilla"): -1.0})
            T.stage_foeways()
            st = T.SUMMARY["stages"]["foeways"]
            self.assertEqual((st["bad"], st["whole"], st["lists"]), ([], [], [[who, "Vanilla"]]))
            line = "every class together against %s on Vanilla -1.00 (se " % who
            self.assertTrue(st["verdict"].startswith("FAIL: " + line), st["verdict"])
            self.assertTrue(any(x.startswith("foeways: FAIL: " + line) for x in self.logged))
            d = T.SUMMARY["auto_decisions"][-1]
            self.assertIn("%s (on Vanilla)" % who, d["what"])
            self.assertIn(line, d["evidence"])
            md = "\n".join(T.foeways_md(st))
            self.assertIn("Verdict: **FAIL: " + line, md)
            row = [x for x in md.splitlines() if x.startswith("| `%s`" % who)][0]
            self.assertIn("| +1.00 (0.01) | -1.00 (0.01) |", row)   # the column of each list
            self.assertEqual(T.ship_state()["table"], [])
            self.assertEqual("pick-weakest" in {r[2].partition("@")[2] for r in self.asked}, who == "pick-weakest")
            self.asked.clear()

    def test_the_log_the_decision_and_the_report_say_what_a_pass_is_worth(self):   # MFO-B1251
        T.stage_foeways()
        st = T.SUMMARY["stages"]["foeways"]
        self.assertEqual((st["verdict"], st["blind"]), ("PASS", {"together": 0.05, "class": T.ACCEPT_MIN_J, "list": 0.05}))
        sees = ("not flagged does not mean no loss: in half the rounds the check sees a loss against one behaviour of about 0.05 J of all classes and lists together, of about 0.15 J of one class (averaged over the 2 list(s)) "
                "and of about 0.05 J of all classes on one list, at the middle noise of its kind; a smaller one more seldom, and on the noisiest class or list a larger one can go unseen")
        self.assertEqual(T.foe_sees(st["blind"], 2), sees)
        self.assertTrue(any(x.startswith("foeways: PASS;") and x.endswith(sees) for x in self.logged))
        self.assertIn(sees, T.SUMMARY["auto_decisions"][-1]["evidence"])
        self.assertIn(sees[1:], "\n".join(T.foeways_md(st)))

    def test_the_smallest_loss_seen_is_holms_first_step(self):
        self.assertEqual(T.foe_blind([3.0, 1.0, 2.0], 24, 0.1), 5.73)   # 2.865 x the middle se
        self.assertEqual(T.foe_blind([0.001], 24, 0.15), 0.15)          # never under the rule's floor
        self.assertIsNone(T.foe_blind([], 0, 0.15))

    def made_up(self, eff, rounds, seed):
        """The share of `rounds` made-up rounds that the stage's own foe_play + foe_judge refuse: 6 behaviours, 3 classes, 4 lists, 128 seeds, se 0.7 a class and list;
        eff(behaviour number, list) is the final table's true difference. -> (refused, by the class / pooled comparisons alone)."""
        ways, lists = ["b%d" % i for i in range(6)], ["L%d" % i for i in range(4)]
        T.CFG, T.A.worlds, rng = {"train": 64, "hold": 64}, lists, random.Random(seed)
        T.jmany = lambda reqs: [[((eff(ways.index(cfg.partition("@")[2]), lists.index(w)) + rng.gauss(0.0, 0.7 * 128 ** 0.5)) if curves else 0.0, 0.0) for _ in seeds]
                                for w, c, cfg, curves, sets, b, seeds in reqs]
        refused = old = 0
        for _ in range(rounds):
            got = T.foe_play(ways, ["knight", "mage", "ranged"], T.final_curves(), None)
            bad, whole, by_list = T.foe_judge({(y, c): v for y, g in got.items() for c, v in g["cells"].items()}, {y: g["diff"] for y, g in got.items()},
                                              {(y, w): v for y, g in got.items() for w, v in g["worlds"].items()})
            refused, old = refused + bool(bad or whole or by_list), old + bool(bad or whole)
        return refused / rounds, old / rounds

    def test_the_reviews_made_up_rounds(self):   # MFO-B1251: the review's numbers, through the stage's own aggregation and rule
        for name, eff in (("against every behaviour", lambda y, w: -3.0 if w == 1 else 1.0), ("against one behaviour", lambda y, w: -3.0 if (w == 1 and y == 2) else 1.0)):
            with self.subTest(name):
                refused, old = self.made_up(eff, 60, 5)
                self.assertEqual(refused, 1.0)
                self.assertLess(old, 0.3)   # the two comparisons there were before miss it
        with self.subTest("an equal table"):
            refused, _ = self.made_up(lambda y, w: 0.0, 200, 7)
            # The ceiling has room for the seed: these 200 rounds give 0.100, seeds 8 to 12 give 0.105 to 0.145 (MFO-B1259), so any change in the order of the draws moves it. 2000 rounds: 0.134
            self.assertLessEqual(refused, 0.20)

    def test_a_shared_value_plays_every_class(self):
        T.SUMMARY["stages"]["worth"] = {"kept": ["worth.floor=0.1"]}
        self.joint()
        T.stage_foeways()
        self.assertEqual({r[1] for r in self.asked}, {"knight", "mage", "ranged"})
        self.assertEqual({r[4] for r in self.asked}, {None, "worth.floor=0.1"})

    def test_the_verdict_binds_the_table_and_the_behaviours_it_met(self):
        self.assertIn("behaviour check: not run", T.ship_state()["needs_joint_rerun"])   # the joint alone ships nothing
        T.stage_foeways()
        self.assertEqual(T.ship_state()["needs_joint_rerun"], "")
        T.SUMMARY["withheld"] = ["mage:0.7.a=0.9"]
        self.joint()
        self.assertIn("another table", T.ship_state()["needs_joint_rerun"])
        T.SUMMARY["withheld"] = []
        self.joint()
        T.SUMMARY["config"] = {"ship": {"mode": "game", "set": "", "accepted": [], "values": {"foeMix": "on"}}, "foe_ways": "1a2b3c4d"}
        self.assertEqual(T.ship_state()["needs_joint_rerun"], "")
        T.SUMMARY["config"]["foe_ways"] = "ffffffff"
        self.assertIn("met other foes", T.ship_state()["needs_joint_rerun"])

    def test_a_revalidation_fails_with_the_cells_that_lose(self):
        was = T.revalidating, T.final_curves, T.final_sets
        T.revalidating, T.final_curves, T.final_sets = lambda: True, lambda with_withheld=False: ["knight:family.7=0.2", "mage:0.7.a=0.9"], lambda: None
        try:
            self.lose[("hold-none", "mage")] = -1.5
            T.stage_foeways()
            rv = T.ship_state()["revalidate"]
            self.assertEqual((rv["verdict"][:21], rv["failing_cells"]), ("behaviour check: FAIL", ["mage"]))
            self.assertNotIn("whole_table", rv)
            # MFO-B1252: a held-out behaviour names no rows; neither does a comparison of all classes together
            for lose, on in (({("pick-weakest", "mage"): -1.5}, {}), ({"pick-weakest": -1.0}, {}), ({}, {("hold-none", "builtin"): 1.0, ("hold-none", "Vanilla"): -1.0})):
                self.lose.clear()
                self.lose.update(lose)
                self.on.clear()
                self.on.update(on)
                T.stage_foeways()
                rv = T.ship_state()["revalidate"]
                self.assertEqual((rv["verdict"][:21], rv["failing_cells"], rv.get("whole_table")), ("behaviour check: FAIL", [], True), (lose, on))
            self.lose.clear()
            self.on.clear()
            T.stage_foeways()
            self.assertEqual(T.ship_state()["revalidate"], {"verdict": "PASS", "failing_cells": []})
            T.SUMMARY["stages"].pop("foeways")
            self.assertEqual(T.ship_state()["revalidate"]["verdict"], "behaviour check: not run")
        finally:
            T.revalidating, T.final_curves, T.final_sets = was

    def test_every_look_at_the_held_out_behaviours_is_kept_across_rounds(self):   # MFO-B1252
        self.lose["engine"] = -1.0
        T.stage_foeways()   # refused before the held-out ones: no look
        self.assertNotIn("look", T.SUMMARY["stages"]["foeways"])
        self.assertEqual(T.STORE.text_keys(), [])
        self.lose.clear()
        T.stage_foeways()
        a = T.SUMMARY["stages"]["foeways"]["look"]
        self.assertEqual((a["earlier"], a["other_tables"], a["behaviours"], a["verdict"]), (0, 0, "1a2b3c4d", "PASS"))
        T.STORE = T.storemod.Store(os.path.join(self.dir, "s.sqlite"))   # another round, another --out, the same store
        self.lose["pick-weakest"] = -1.0
        T.SUMMARY["stages"]["classes"] = {"mage": {"kept": ["mage:0.7.a=0.8"]}}
        self.joint()
        T.stage_foeways()
        b = T.SUMMARY["stages"]["foeways"]["look"]
        self.assertEqual((b["earlier"], b["other_tables"], b["verdict"][:4]), (1, 1, "FAIL"))
        self.assertNotEqual(a["table"], b["table"])
        self.assertRegex(b["date"], r"^\d{4}-\d\d-\d\d ")
        T.stage_foeways()
        c = T.SUMMARY["stages"]["foeways"]["look"]
        self.assertEqual((c["earlier"], c["other_tables"]), (1, 1))   # MFO-B1258: the same table, base and --out again is no new look
        kept = [json.loads(T.STORE.text(k)) for k in T.STORE.text_keys()]
        self.assertEqual(sorted((x["table"], x["verdict"][:4]) for x in kept), sorted([(a["table"], "PASS"), (b["table"], "FAIL"), (b["table"], "FAIL")]))
        self.assertIn("Earlier looks at these held-out behaviours there: 1, 1 of them at another table or base.", "\n".join(T.foeways_md(T.SUMMARY["stages"]["foeways"])))

    def look(self):
        T.stage_foeways()
        k = T.SUMMARY["stages"]["foeways"]["look"]
        return k["earlier"], k["other_tables"]

    def test_looks_are_matched_on_the_held_out_rows_and_counted_once_per_table_base_and_out(self):   # MFO-B1258
        keep = T.LIVE
        try:
            T.LIVE, T.A.out = None, "round-a"
            self.assertEqual([self.look(), self.look(), self.look()], [(0, 0)] * 3)   # a finished round started again
            T.A.out = "round-b"
            self.assertEqual(self.look(), (1, 0))                                     # another --out, the same table
            T.LIVE = T.livetab.empty()
            self.assertEqual(self.look(), (2, 2))                                     # the same delta on another base is another table
            self.assertEqual(T.SUMMARY["stages"]["foeways"]["look"]["base"], T.livetab.sha(T.LIVE))
            T.A.bin = self.binary(self.PRINT.replace("1a2b3c4d", "99999999").replace("pick-spread 0.3 0.2", "pick-spread 0.3 0.4"))
            T.A.out = "round-c"
            self.assertEqual(self.look(), (3, 2))                                     # another value of a PLAYED behaviour: the held-out one is the same
            T.A.bin = self.binary(self.PRINT.replace("1a2b3c4d", "88888888").replace("pick-weakest 0 1", "pick-weakest 0 2"))
            self.assertEqual(self.look(), (0, 0))                                     # another value of the held-out one
        finally:
            T.LIVE = keep

    def test_one_folder_however_it_is_typed_is_one_look(self):   # MFO-B1273
        seen = []
        for out in ("round-r/a", "round-r/a/", os.path.abspath("round-r/a")):
            T.A.out = out
            seen.append(self.look())
        self.assertEqual(seen, [(0, 0)] * 3)

    def test_a_look_record_in_the_old_form_is_read(self):   # MFO-B1258: no held-out rows, no base
        T.A.out = "round-new"
        for i, (ways, table) in enumerate((("1a2b3c4d", "aaaa"), ("1a2b3c4d", "aaaa"), ("77777777", "bbbb"))):
            T.STORE.put_text("%s%s:%d" % (T.FOE_LOOK, ways, i), json.dumps({"date": "2026-12-31 01:00:00", "table": table, "behaviours": ways, "verdict": "PASS", "out": "round-old"}))
        self.assertEqual(self.look(), (1, 1))   # the two equal records are one look; the other hash cannot be told to hold the same held-out rows

    def test_the_round_it_refuses_is_refused_by_round_delta(self):   # MFO-B1255: the driver's own summary.json through the runner's reader
        spec = importlib.util.spec_from_file_location("mfo_run_round", os.path.join(os.path.dirname(os.path.abspath(__file__)), "live", "run_round.py"))
        R = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(R)
        self.lose.update({"engine": 2.0, "hold-none": 2.0, "pick-spread": -1.0})
        T.stage_foeways()
        S = {"live": {"sha": "a" * 16, "oracle_gate": True}, "config": {"ship": {"mode": "game"}}, "stages": T.SUMMARY["stages"], "ship": T.ship_state()}
        self.assertEqual((S["ship"]["joint"], S["ship"]["table"]), ("PASS", []))
        with self.assertRaises(R.Refused) as e:
            R.round_delta(S, {"name": "x", "ships": [], "driver_args": []}, T.livetab)
        self.assertIn("behaviour check: FAIL: knight against pick-spread", str(e.exception))

    def test_the_keys_carry_the_behaviours_and_only_with_the_switch_on(self):   # MFO-B1253
        T.A = types.SimpleNamespace(bin=T.A.bin, builtin_worth=None, world="")
        parts = lambda: T.ident("builtin").split("|")
        self.assertIn("foeways:1a2b3c4d", parts())
        T.A.bin = self.binary(self.PRINT.replace("1a2b3c4d", "99999999"))
        self.assertIn("foeways:99999999", parts())
        T.shipcfg.STATE["values"] = {"foeMix": "off"}
        self.assertEqual([x for x in parts() if x.startswith("foeways:")], [])

    def test_another_cell_set_drops_the_check_with_the_joint(self):   # MFO-B1253
        old = {"stages": {"joint": {"verdict": "PASS"}, "foeways": {"verdict": "PASS"}, "rating": {}}, "config": {"cells": "all"},
               "open_decisions": [{"stage": "foeways"}], "auto_decisions": [{"stage": "foeways"}, {"stage": "rating"}]}
        T.carry_over(old, "15")
        self.assertEqual((sorted(T.SUMMARY["stages"]), T.SUMMARY["open_decisions"], T.SUMMARY["auto_decisions"]), (["rating"], [], [{"stage": "rating"}]))

    def test_main_adds_the_stage_and_records_the_behaviours(self):   # MFO-B1253: main() itself, in a process of its own
        code = """
import sys
sys.path.insert(0, sys.argv[1])
import tune_driver as T
mix = sys.argv[4]
def start(binary, mode, extra, accept):
    T.shipcfg.STATE.update(mode=mode, set=extra, values={"foeMix": mix})
    return {"mode": mode, "set": extra, "accepted": [], "values": {"foeMix": mix}, "unmodelled": [], "hash": "0"}
T.shipcfg.start = start
T.stage_joint = lambda: print("RAN joint")
T.stage_foeways = lambda: print("RAN foeways")
sys.argv = ["tune_driver.py", "--bin", sys.argv[2], "--out", sys.argv[3], "--stages", "joint,summary", "--worlds", "builtin", "--world", "v3", "--smoke", "--no-reuse"]
T.main()
"""
        for on in ("on", "off"):
            out = os.path.join(self.dir, "out-" + on)
            r = subprocess.run([sys.executable, "-B", "-c", code, os.path.dirname(os.path.abspath(T.__file__)), T.A.bin, out, on], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr[-1500:])
            self.assertEqual([x for x in r.stdout.splitlines() if x.startswith("RAN ")], ["RAN joint"] + (["RAN foeways"] if on == "on" else []))
            self.assertEqual(json.load(open(os.path.join(out, "summary.json")))["config"].get("foe_ways"), "1a2b3c4d" if on == "on" else None)

    def test_an_interrupted_check_passes_nothing(self):
        T.stage_foeways()   # an older PASS on the same table
        T.jmany = lambda reqs: (_ for _ in ()).throw(KeyboardInterrupt())
        self.assertRaises(KeyboardInterrupt, T.stage_foeways)
        self.assertEqual((T.SUMMARY["stages"]["foeways"]["verdict"], T.ship_state()["table"]), ("interrupted", []))

    def test_a_refused_or_empty_table_costs_nothing(self):
        T.SUMMARY["stages"]["joint"]["verdict"] = "FAIL: x"
        T.stage_foeways()
        T.SUMMARY["stages"]["classes"] = {}
        T.stage_foeways()
        self.assertEqual((self.asked, T.SUMMARY["stages"]["foeways"]["verdict"]), ([], "no accepted value: nothing to check"))

    def test_it_is_the_last_stage_and_only_where_a_table_can_ship(self):
        self.assertEqual(T.with_foeways("joint,recalib,posturecheck,summary"), "joint,recalib,posturecheck,foeways,summary")
        self.assertEqual(T.with_foeways("foeways,joint"), "joint,foeways")
        self.assertEqual(T.with_foeways("foeways,summary"), "foeways,summary")
        self.assertEqual(T.with_foeways("prep,rating,summary"), "prep,rating,summary")

    def test_a_forced_run_has_its_command_and_a_key_no_other_binary_is_served_for(self):
        was = T.world_args, T.ident
        T.world_args, T.ident, cfg = lambda w: [], lambda *a, **k: "bin:x|" + (k.get("cfg") or a[-1] or ""), T.TR()
        try:
            cmd = T.sim_cmd("builtin", "knight", cfg + "@hold-none", [], None, None)
            self.assertEqual(cmd[-2:], ["--foe-way", "hold-none"])
            self.assertEqual(cmd[:-2], T.sim_cmd("builtin", "knight", cfg, [], None, None))
            keys = [T.key_of("builtin", "knight", c, [], None, None) for c in (cfg, cfg + "@hold-none", cfg + "@pick-spread")]
        finally:
            T.world_args, T.ident = was
        self.assertEqual(len(set(keys)), 3)
        self.assertEqual(json.loads(keys[1])[2][1:], ["--foe-way", "hold-none"])
        self.assertEqual(json.loads(keys[0])[2], json.loads(keys[1])[2][0])
        self.assertIsNone(T.storemod.tag_of_key(keys[1]))
        self.assertNotIn("@", keys[1])   # the identity is the plain configuration's

    def test_with_the_switch_off_nothing_of_it_is_there(self):
        T.shipcfg.STATE["values"] = {"foeMix": "off"}
        T.A.bin = "/no/such/binary"   # and nobody asks it
        for s in (T.DEFAULT_STAGES, "joint,summary", "prep"):
            self.assertEqual(T.with_foeways(s), s)
        self.assertEqual((T.ship_state()["needs_joint_rerun"], T.ship_state()["table"]), ("", T.final_curves()))
        T.shipcfg.STATE["values"] = {}
        self.assertFalse(T.foe_mix_on())
        self.assertNotIn("foeways", self.saved["rule"])   # the text every round's summary carries
        T.stage_foeways()
        self.assertEqual((self.asked, T.SUMMARY["stages"]["foeways"]["verdict"][:7]), ([], "not run"))


class ShipState(unittest.TestCase):   # backlog 2026-11-19: needs_joint_rerun stayed set after a passing joint on the reduced table
    def setUp(self):
        self.saved = dict(T.SUMMARY)
        T.SUMMARY.clear()
        T.SUMMARY.update({"stages": {"classes": {"mercenary": {"kept": ["mercenary:0.7.a=0.931", "mercenary:family.0=1.2"]}, "knight": {"kept": ["knight:0.8.a=1.0"]}}}, "open_decisions": [], "auto_decisions": []})
        self.full = ["mercenary:0.7.a=0.931", "mercenary:family.0=1.2", "knight:0.8.a=1.0"]
        self.mode, T.shipcfg.STATE["mode"] = T.shipcfg.STATE["mode"], "game"   # MFO-B1103: only such a round ships

    def tearDown(self):
        T.shipcfg.STATE["mode"] = self.mode
        T.SUMMARY.clear()
        T.SUMMARY.update(self.saved)

    def test_joint_passed_on_the_full_table_ships_it(self):
        T.SUMMARY["stages"]["joint"] = {"verdict": "PASS", "table": T.final_curves()}
        self.assertEqual(T.final_curves(), self.full)
        self.assertEqual(T.ship_state()["needs_joint_rerun"], "")
        self.assertEqual(T.ship_state()["table"], self.full)

    def test_a_round_in_another_mode_ships_nothing_and_a_live_one_does_not_start(self):   # MFO-B1103
        T.SUMMARY["stages"]["joint"] = {"verdict": "PASS", "table": T.final_curves()}
        for mode in ("legacy", "target"):
            T.shipcfg.STATE["mode"] = mode
            sh = T.ship_state()
            self.assertEqual((sh["table"], sh["sets"], sh["needs_joint_rerun"]), ([], [], "played under --ship %s: only a --ship game round ships its values" % mode))
            with self.assertRaises(SystemExit) as e:
                T.check_start(types.SimpleNamespace(stages="prep,joint,summary", live="/x", ship=mode, sim_flags=""))
            self.assertIn("--ship game", str(e.exception))
        T.check_start(types.SimpleNamespace(stages="prep,joint,summary", live="/x", ship="game", sim_flags=""))
        T.check_start(types.SimpleNamespace(stages="prep,joint,summary", live=None, ship="legacy", sim_flags=""))   # a run that ships nowhere may still be the lab's

    def test_a_round_that_moved_a_switch_or_ran_over_a_moved_tree_ships_nothing(self):   # review EQ-4 F4
        T.SUMMARY["stages"]["joint"] = {"verdict": "PASS", "table": T.final_curves()}
        rec = {"mode": "game", "set": "", "accepted": []}
        for ship, why in ((rec, ""), (dict(rec, set="guardBreak=off,blockStamina=off"), "--ship-set guardBreak=off,blockStamina=off"), (dict(rec, accepted=["the table moved"]), "--ship-accept"),
                          (dict(rec, mode="legacy"), "--ship legacy"), (dict(rec, mode="target"), "--ship target"), (None, "--ship legacy")):
            T.SUMMARY["config"] = dict({"bin_sha": "b" * 16}, **({"ship": ship} if ship else {}))
            sh = T.ship_state()
            self.assertEqual(sh["table"], [] if why else self.full, ship)
            self.assertIn(why, sh["needs_joint_rerun"])
        del T.SUMMARY["config"]                                        # the process's own mode, before the summary has a record
        T.shipcfg.STATE["set"] = "guardBreak=off"
        try:
            self.assertEqual(T.ship_state()["table"], [])
        finally:
            T.shipcfg.STATE["set"] = ""

    def test_a_withheld_value_asks_for_the_joint_once_and_a_passing_rerun_clears_it(self):
        T.SUMMARY["stages"]["joint"] = {"verdict": "PASS", "table": list(self.full)}
        T.SUMMARY["withheld"] = ["mercenary:0.7.a=0.931"]              # recalib ran after the joint and withheld one value
        reduced = [k for k in self.full if k != "mercenary:0.7.a=0.931"]
        self.assertEqual(T.final_curves(), reduced)                     # every reader of the final table sees the reduced one
        self.assertEqual(T.final_curves(with_withheld=True), self.full)
        sh = T.ship_state()
        self.assertIn("recalib withheld 1 value(s)", sh["needs_joint_rerun"])
        self.assertEqual(sh["table"], [])
        T.SUMMARY["stages"]["joint"] = {"verdict": "PASS", "table": T.final_curves()}   # the joint stage run again grades final_curves()
        sh = T.ship_state()
        self.assertEqual(sh["needs_joint_rerun"], "")                   # ... and the flag clears, with the value still withheld
        self.assertEqual(sh["table"], reduced)
        self.assertEqual(sh["withheld"], ["mercenary:0.7.a=0.931"])

    def test_a_failed_or_missing_joint_ships_nothing(self):
        self.assertIn("not run", T.ship_state()["needs_joint_rerun"])
        T.SUMMARY["stages"]["joint"] = {"verdict": "FAIL: x", "table": list(self.full)}
        self.assertEqual(T.ship_state()["table"], [])
        T.SUMMARY["stages"]["joint"] = {"verdict": "PASS", "table": self.full[:1]}   # the gap search moved the table after the joint
        self.assertIn("different table", T.ship_state()["needs_joint_rerun"])

    def test_the_joint_verdict_binds_the_shared_values(self):   # driver P4
        T.SUMMARY["stages"]["spells"] = {"kept": ["t.unmeasuredDamage=0.35"]}
        T.SUMMARY["stages"]["joint"] = {"verdict": "PASS", "table": T.final_curves(), "sets": T.final_sets()}
        sh = T.ship_state()
        self.assertEqual((sh["needs_joint_rerun"], sh["table"], sh["sets"]), ("", self.full, ["t.unmeasuredDamage=0.35"]))
        T.SUMMARY["stages"]["worth"] = {"kept": ["worth.floor=0.1"]}    # accepted after the PASS
        sh = T.ship_state()
        self.assertIn("other shared values", sh["needs_joint_rerun"])
        self.assertEqual((sh["table"], sh["sets"]), ([], []))
        T.SUMMARY["stages"]["joint"]["sets"] = T.final_sets()           # graded again
        self.assertEqual(T.ship_state()["sets"], ["t.unmeasuredDamage=0.35", "worth.floor=0.1"])
        T.SUMMARY["stages"]["spells"]["kept"] = []                      # the reverse: the joint graded a set that is no longer accepted
        self.assertEqual((T.ship_state()["table"], T.ship_state()["sets"]), ([], []))
        T.SUMMARY["stages"]["joint"] = {"verdict": "FAIL: x", "table": T.final_curves(), "sets": T.final_sets()}
        sh = T.ship_state()
        self.assertEqual((sh["table"], sh["sets"]), ([], []))           # a failed joint ships no shared value either
        self.assertEqual(T.final_sets(), "worth.floor=0.1")
        T.SUMMARY["stages"].pop("joint")
        self.assertEqual(T.ship_state()["sets"], [])


class StartChecks(unittest.TestCase):   # review E2 of 2d6948a4: what a stage needs is said before any work
    def ns(self, stages, flags="--consumables on", places="Tuxborn", world="episodes"):
        return types.SimpleNamespace(stages=stages, sim_flags=flags, loot_places=places, loot_world=world)

    def setUp(self):
        self.keep = T.loot_table
        self.asked = []
        T.loot_table = lambda p: self.asked.append(p) or "/x/%s.loot.json" % p

    def tearDown(self):
        T.loot_table = self.keep

    def test_worth_and_loot_need_the_consumables_flag(self):
        for st in ("worth", "loot"):
            with self.assertRaises(SystemExit) as e:
                T.check_start(self.ns("prep,classes,%s,summary" % st, flags=""))
            self.assertIn("--consumables on", str(e.exception))
            T.check_start(self.ns("prep,%s,summary" % st))
        T.check_start(self.ns("prep,classes,joint,summary", flags="", places=""))   # neither stage: nothing to say

    def test_the_loot_episodes_need_places_and_their_table(self):
        with self.assertRaises(SystemExit) as e:
            T.check_start(self.ns("loot", places=""))
        self.assertIn("--loot-places", str(e.exception))
        self.assertEqual(self.asked, [])
        T.check_start(self.ns("loot"))
        self.assertEqual(self.asked, ["Tuxborn"])                                    # its .loot.json is looked up now
        T.loot_table = self.keep
        with self.assertRaises(SystemExit) as e:
            T.check_start(self.ns("loot", places="NoSuchSet"))
        self.assertIn("NoSuchSet.loot.json", str(e.exception))
        T.check_start(self.ns("loot", places="", world="stops"))                    # the stops lab has no places
        T.loot_table = lambda p: self.asked.append(p)
        T.check_start(self.ns("worth,summary", places=""))                          # worth alone needs no places

    def test_main_refuses_before_any_work(self):
        out = tempfile.mkdtemp()
        old = sys.argv
        sys.argv = ["tune_driver.py", "--bin", "/nonexistent/sim", "--out", os.path.join(out, "o"), "--stages", "prep,worth"]
        try:
            with self.assertRaises(SystemExit) as e:
                T.main()
        finally:
            sys.argv = old
        self.assertIn("--consumables on", str(e.exception))
        self.assertFalse(os.path.exists(os.path.join(out, "o")))                    # nothing was created, nothing hashed


class LootGates(unittest.TestCase):   # driver P2, P3: the loot stage judges each candidate on the gate rows and its table on held-out places
    NAMES = ("A", "CFG", "log", "save_summary", "jmany", "race", "final_curves", "loot_report", "loot_values", "LOOT_KNOBS", "LOOT_EPISODE_KNOBS", "LOOT_NOT_SEARCHED", "LOOT_PREFIX", "POOL", "text_run", "loot_gate_check")
    ROWS = ("leftRR/ep", "goldLeftRR/ep", "roadLeft%", "dibsNear/ep", "crimes", "guardSeenTakes", "restart%")

    def setUp(self):
        self.saved, self.sum = {k: getattr(T, k) for k in self.NAMES}, dict(T.SUMMARY)
        T.SUMMARY.clear()
        T.SUMMARY.update({"stages": {}, "open_decisions": [], "auto_decisions": []})
        T.A = types.SimpleNamespace(decisions="auto", loot_places="Tuxborn", loot_world="episodes", bin="/sim")
        T.CFG = dict(T.SMOKE, force=False, passes=2)
        self.logged = []
        T.log, T.save_summary, T.final_curves = self.logged.append, lambda: None, lambda: []
        T.LOOT_KNOBS, T.LOOT_EPISODE_KNOBS, T.LOOT_NOT_SEARCHED = [("loot.buffScale", 0.95, [0.475]), ("loot.healthTarget", 6, [8])], [], {}
        self.value = {"loot.buffScale=0.475": 2.0, "loot.healthTarget=8": 1.0}      # what the search's objective adds: the bad step is the better one
        self.bad = {"loot.buffScale=0.475": {"leftRR/ep": 1.5}}                     # ... and leaves more of what is wanted on every seed (train)
        self.held, self.heldrows, self.reports = {}, {}, []
        noise = [0.0, 0.05, -0.05, 0.02]
        parts = lambda sets: (sets or "").split(",") if sets else []
        T.jmany = lambda reqs: [[(50.0 + noise[s % 4] + sum(self.value.get(k, 0.0) * (1.0 + 0.01 * (s % 3)) for k in parts(st)), 0.0, 1.0) for s in seeds] for _, _, _, _, st, _, seeds in reqs]
        T.race = lambda base, cands, seeds: (T.jmany([base])[0], [(T.jmany([c])[0], len(seeds)) for c in cands])

        def report(sets, heldout):
            self.reports.append((sets, heldout))
            add = {}
            for k in parts(sets):
                for row, v in (self.heldrows if heldout else self.bad).get(k, {}).items():
                    add[row] = add.get(row, 0.0) + v
            seeds = {r: {s: (0.0 if r in T.LOOT_HARD_ROWS else 10.0 + noise[s % 4]) + add.get(r, 0.0) for s in range(9501, 9505)} for r in self.ROWS}
            return {"value": 0.0, "gate": {r: [sum(v.values()) / 4, False] for r, v in seeds.items()}, "gate_failing": [], "seeds": seeds, "sets": sets, "held": heldout}
        T.loot_report = report
        self.checks, real = [], T.loot_gate_check
        T.loot_gate_check = lambda name, a, b, note=True: (self.checks.append((name, a.get("sets"), a.get("held"), b.get("sets"), b.get("held"), note)), real(name, a, b, note))[1]
        self.held_ng = None   # the value WITHOUT gold per step (None: the same as with gold)
        T.loot_values = lambda sets, heldout, which="value": {s: 100.0 + noise[s % 4] + sum((self.held if which == "value" or self.held_ng is None else self.held_ng).get(k, 0.5) * (1.0 + 0.1 * (s % 3))
                                                                                         for k in parts(sets)) for s in range(9501, 9505)}

    def tearDown(self):
        for k, v in self.saved.items():
            setattr(T, k, v)
        T.SUMMARY.clear()
        T.SUMMARY.update(self.sum)

    def run_stage(self):
        T.SUMMARY.update({"stages": {}, "open_decisions": [], "auto_decisions": []})
        T.stage_loot()
        return T.SUMMARY["stages"]["loot"], T.SUMMARY["stages"]["loot_world"]

    def rejected(self):
        return [d for d in T.SUMMARY["auto_decisions"] if d["verdict"] == "rejected"]

    def test_a_bad_step_is_refused_as_a_candidate_and_the_good_one_kept(self):   # P2
        L, w = self.run_stage()
        self.assertEqual(L["kept"], ["loot.healthTarget=8"])                       # before: buffScale was carried and the whole table rejected at the end
        row = [r for r in L["rows"] if r["knob"] == "loot.buffScale"][0]
        self.assertFalse(row["accepted"])
        self.assertIn("loot gate: train places: leftRR/ep", row["why"])
        self.assertEqual(row["steps"]["gate_rows"]["leftRR/ep"][4], "REJECT")
        self.assertTrue(any("loot.buffScale" in m and "loot gate" in m for m in self.logged))   # the log says why
        self.assertNotIn("rejected", w)
        self.assertEqual(self.rejected(), [])

    def test_the_candidate_gate_is_the_whole_table_against_the_shipped_one_on_the_train_places(self):   # review E6 of 2d6948a4 (two surviving mutations)
        self.run_stage()
        cand = [c for c in self.checks if not c[5]]
        self.assertTrue(cand)
        for name, a_sets, a_held, b_sets, b_held, note in cand:
            self.assertEqual((name, a_sets, a_held, b_held), ("train", None, False, False))   # NOT against the table before the step (bs), NOT on the held-out places
            self.assertTrue(b_sets)
        self.assertTrue(any(len(c[3].split(",")) > 1 for c in cand))                         # a second candidate is judged as the whole table with the first
        final = [c for c in self.checks if c[5]]
        self.assertEqual([(c[0], c[2], c[4]) for c in final], [("train", False, False), ("heldout", True, True)])   # the final checks: both places, notes filed

    def test_a_refused_candidate_files_no_note(self):   # review E6: the candidate check runs with note=False
        self.bad = {"loot.buffScale=0.475": {"leftRR/ep": 1.5, "restart%": 1.5}}
        L, w = self.run_stage()
        self.assertEqual(L["kept"], ["loot.healthTarget=8"])
        self.assertFalse([d for d in T.SUMMARY["open_decisions"] + T.SUMMARY["auto_decisions"] if "makes gate rows worse" in d["what"]])

    def test_the_summary_neither_keeps_nor_completes_the_table_before_the_final_checks(self):   # review E5
        seen = []
        real = T.loot_report
        def spy(sets, held):
            if held:
                seen.append({k: v for k, v in T.SUMMARY["stages"]["loot"].items() if k in ("kept", "complete", "final_check", "searched")})
            return real(sets, held)
        T.loot_report = spy
        saved = []   # what a kill right now would leave on disk: summary.json is written when the search ends, before the checks
        T.save_summary = lambda: saved.append(dict(T.SUMMARY["stages"].get("loot", {})))
        L, w = self.run_stage()
        self.assertTrue([x for x in saved if x.get("final_check") == "pending" and x["kept"] == [] and x["complete"] is False])
        self.assertFalse([x for x in saved if x.get("complete") and x.get("final_check")])
        self.assertTrue(seen)
        for x in seen:
            self.assertEqual((x["kept"], x["complete"], x["final_check"], x["searched"]), ([], False, "pending", ["loot.healthTarget=8"]))
        self.assertEqual((L["kept"], L["complete"], "final_check" in L), (["loot.healthTarget=8"], True, False))
        self.held = {"loot.healthTarget=8": -3.0}                                  # rejected at the end: complete, nothing kept, what was searched is named
        L, w = self.run_stage()
        self.assertEqual((L["kept"], L["complete"], L["kept_before_reject"]), ([], True, ["loot.healthTarget=8"]))

    def test_each_reject_and_hard_row_refuses_a_candidate_and_another_row_does_not(self):
        for r in T.LOOT_REJECT_ROWS + T.LOOT_HARD_ROWS:
            self.bad = {"loot.buffScale=0.475": {r: 1.5}}
            self.assertEqual(self.run_stage()[0]["kept"], ["loot.healthTarget=8"], r)
        self.bad = {"loot.buffScale=0.475": {"restart%": 1.5}}
        self.assertEqual(self.run_stage()[0]["kept"], ["loot.buffScale=0.475", "loot.healthTarget=8"])

    def test_the_final_check_still_rejects_the_whole_table(self):
        self.heldrows = {"loot.healthTarget=8": {"roadLeft%": 5.0}}                # held out only
        L, w = self.run_stage()
        self.assertEqual(L["kept"], [])
        self.assertIn("heldout places: roadLeft%", L["rejected"])
        self.assertFalse(any(r["accepted"] for r in L["rows"]))

    def test_a_held_out_value_loss_rejects_under_auto(self):   # P3
        self.held = {"loot.healthTarget=8": -3.0}
        L, w = self.run_stage()
        self.assertEqual((L["kept"], L["kept_before_reject"]), ([], ["loot.healthTarget=8"]))
        self.assertIn("heldout places: value per episode -3", L["rejected"])
        self.assertEqual([d["kind"] for d in self.rejected()], ["loot gate"])
        self.assertIn("DROPPED", [r for r in L["rows"] if r["knob"] == "loot.healthTarget"][0]["why"])
        T.A.decisions = "ask"                                                      # ask: still marth's to decide, and filed as one
        L, w = self.run_stage()
        self.assertEqual(L["kept"], ["loot.healthTarget=8"])
        self.assertTrue(any("loses value" in d["what"] for d in T.SUMMARY["open_decisions"]))

    def test_the_gold_fence_rejects_a_table_that_wins_only_with_gold(self):   # CA-1, marth 12-15 "Gold: today's rate + fence"
        self.held_ng = {"loot.healthTarget=8": -3.0}                               # wins with gold, loses with gold left out
        L, w = self.run_stage()
        self.assertEqual((L["kept"], L["kept_before_reject"]), ([], ["loot.healthTarget=8"]))
        self.assertIn("gold fence (gold left out): heldout places: value per episode -3", L["rejected"])
        self.assertGreater(w["heldout_value"][0], 0)
        self.assertLess(w["heldout_value_no_gold"][0], 0)
        self.held_ng = {"loot.healthTarget=8": 0.4}                                # not worse without gold: kept
        L, w = self.run_stage()
        self.assertEqual(L["kept"], ["loot.healthTarget=8"])
        T.A.decisions = "ask"
        self.held_ng = {"loot.healthTarget=8": -3.0}
        L, w = self.run_stage()
        self.assertEqual(L["kept"], ["loot.healthTarget=8"])
        self.assertTrue(any("gold left out" in d["what"] for d in T.SUMMARY["open_decisions"]))

    def test_the_held_out_value_check_is_paired_and_fails_closed(self):
        ship = {1: 10.0, 2: 90.0, 3: 50.0}
        self.assertIsNone(T.loot_value_check(ship, {1: 10.2, 2: 89.8, 3: 50.0})[0])          # within noise
        self.assertIsNone(T.loot_value_check(ship, dict(ship))[0])                             # the same table
        self.assertIn("-1.0", T.loot_value_check(ship, {1: 9.0, 2: 89.1, 3: 48.9})[0])        # a small loss on every seed, far under the spread of the seeds
        self.assertIsNone(T.loot_value_check({1: 0.0, 2: 0.0}, {1: -2.0, 2: -0.2})[0])        # -1.1 at se 0.9: 1.22 se
        self.assertIsNotNone(T.loot_value_check({1: 0.0, 2: 0.0}, {1: -2.0, 2: -0.5})[0])     # -1.25 at se 0.75: 1.67 se
        for a, b in (({}, {}), (ship, {1: 1.0, 2: 1.0}), (ship, {})):
            with self.assertRaises(RuntimeError):
                T.loot_value_check(a, b)

    def test_no_held_out_places_no_table(self):   # P3
        T.A.loot_places = ""
        L, w = self.run_stage()
        self.assertEqual(L["kept"], [])
        self.assertIn("no --loot-places", L["rejected"])
        self.assertTrue(any("no table is kept" in m or "no --loot-places" in m for m in self.logged))
        T.A.loot_world = "stops"
        T.A.out = tempfile.mkdtemp(); T.A.builtin_worth = None
        T.POOL = types.SimpleNamespace(map=lambda f, xs: [f(x) for x in xs])
        T.text_run = lambda key, cmd, world=None, check=None: "CONSUSE 1 48 1 2"
        T.SUMMARY.update({"stages": {}})
        T.stage_loot()
        L = T.SUMMARY["stages"]["loot"]
        self.assertEqual((L["kept"], bool(L["kept_before_reject"])), ([], True))
        self.assertIn("stops lab", L["rejected"])

    @staticmethod
    def text(seeds=(9501, 9502), drop=None, value="12.500"):
        rows = LootGates.ROWS
        out = ["LOOTGATE %-22s %-20s %9.3f  <= %-7.2f %s" % ("ALL", r, 1.0, 2.0, "ok") for r in rows if r != drop]
        out += ["LOOTSEED %d %.6f %s" % (s, 1.0, r) for s in seeds for r in rows]
        return "\n".join(out + ["LOOT-REPORT 8 episodes, 1 places, 1 classes: value/ep with gold %s, without 1.0 (fights 1 + x); gate rows failing: ALL 0, per class 0; wall 1 s" % value]) + "\n"

    def test_the_report_reader_fails_closed(self):
        asked = [9501, 9502]
        self.assertEqual(T.loot_report_parse(self.text(), asked)["value"], 12.5)
        cut = lambda t, bad: "\n".join(x for x in t.splitlines() if not bad(x)) + "\n"
        for t in (cut(self.text(), lambda x: x.startswith("LOOTSEED") and x.endswith("restart%")),           # a row with no LOOTSEED line
                  cut(self.text(), lambda x: x == "LOOTSEED 9502 1.000000 leftRR/ep"),                       # ... with none for one seed
                  cut(self.text(), lambda x: x.startswith("LOOTSEED")), self.text(drop="crimes"), self.text(drop="roadLeft%"), self.text(seeds=(9501, 9503)),
                  cut(self.text(), lambda x: x.startswith("LOOT-REPORT")), self.text(value="nan"), ""):
            with self.assertRaises(RuntimeError):
                T.loot_report_parse(t, asked)

    def test_the_gate_check_refuses_rows_and_seeds_that_do_not_pair(self):
        rep = lambda: T.loot_report_parse(self.text(), [9501, 9502])
        self.assertIsNone(T.loot_gate_check("train", rep(), rep())[0])
        for side in (0, 1):
            for spoil in (lambda x: x["seeds"].pop("leftRR/ep"), lambda x: x["seeds"]["restart%"].pop(9501), lambda x: x["gate"].pop("crimes")):
                two = [rep(), rep()]
                spoil(two[side])
                with self.assertRaises(RuntimeError):
                    T.loot_gate_check("train", *two)
        two = [rep(), rep()]
        two[0]["seeds"]["leftRR/ep"] = {}; two[1]["seeds"]["leftRR/ep"] = {}
        with self.assertRaises(RuntimeError):
            T.loot_gate_check("train", *two)

    def test_the_reports_check_their_text_before_it_is_cached(self):
        seen = []
        T.text_run = lambda key, cmd, world=None, check=None: (seen.append((key, cmd)), check(self.text()), self.text())[2]
        T.loot_report = self.saved["loot_report"]
        T.CFG = dict(T.SMOKE)
        keep, T.loot_table = T.loot_table, lambda s: "/x/%s.loot.json" % s
        try:
            T.loot_report("loot.gold=0.5", True)
            T.POOL = types.SimpleNamespace(map=lambda f, xs: [f(x) for x in xs])
            T.text_run = lambda key, cmd, world=None, check=None: (seen.append((key, cmd)), check(self.text(seeds=(int(cmd[cmd.index("--seeds") + 1]),))), self.text(seeds=(int(cmd[cmd.index("--seeds") + 1]),)))[2]
            self.assertEqual(self.saved["loot_values"]("loot.gold=0.5", True), {9501: 12.5, 9502: 12.5})
            n = len(seen)
            self.assertEqual(self.saved["loot_values"]("loot.gold=0.5", True, "value_no_gold"), {9501: 1.0, 9502: 1.0})   # the gold fence: the same runs' value without gold
            self.assertEqual([k for k, _ in seen[n:]], [k for k, _ in seen[n - 2:n]])                                     # ... the same keys, no new run
        finally:
            T.loot_table = keep
        self.assertTrue(all(k.startswith("lootrep:") and "Tuxborn/heldout" in c and "loot.gold=0.5" in c for k, c in seen))   # one key family, the held-out places


class OneValuePerKnob(unittest.TestCase):   # Opus review of 1874f81e: the default rejudge spec (warrior:6.32.b) is also a classes knob
    def setUp(self):
        self.saved = dict(T.SUMMARY)

    def tearDown(self):
        T.SUMMARY.clear()
        T.SUMMARY.update(self.saved)

    def test_the_classes_value_replaces_the_rejudged_one(self):
        T.SUMMARY.clear()
        T.SUMMARY.update({"stages": {"rejudge": [{"spec": "warrior:6.32.b=0.15", "accepted": True}, {"spec": "knight:0.8.a=1.1", "accepted": True}, {"spec": "mage:1.2.a=3", "accepted": False}],
                                     "classes": {"warrior": {"kept": ["warrior:6.32.b=0.2", "warrior:family.0=1.33"]}},
                                     "gap": {"kept": {"warrior": ["warrior:family.0=1.5", "warrior:0.9.floor=0.6"]}}}})
        self.assertEqual(T.final_curves(), ["warrior:6.32.b=0.2", "warrior:family.0=1.33", "knight:0.8.a=1.1", "warrior:0.9.floor=0.6"])
        self.assertEqual(len({k.split("=")[0] for k in T.final_curves()}), len(T.final_curves()))


class RerunAfter(unittest.TestCase):   # the joint gate runs again, in the same run, when recalib withheld a value after it
    def setUp(self):
        self.saved = dict(T.SUMMARY)
        T.SUMMARY.clear()
        T.SUMMARY.update({"stages": {}, "withheld": []})

    def tearDown(self):
        T.SUMMARY.clear()
        T.SUMMARY.update(self.saved)

    def test_joint_again_after_a_withheld_value(self):
        self.assertEqual(T.rerun_after("recalib", ["classes", "joint", "recalib"], ["logistics", "summary"])[0], [])   # nothing withheld
        T.SUMMARY["withheld"] = ["mercenary:0.7.a=0.931"]
        self.assertEqual(T.rerun_after("recalib", ["classes", "joint", "recalib"], ["logistics", "summary"])[0], ["joint"])
        self.assertEqual(T.rerun_after("recalib", ["classes", "recalib"], ["joint", "summary"])[0], [])                # joint is still to come
        self.assertEqual(T.rerun_after("recalib", ["classes", "recalib"], ["summary"])[0], [])                         # a run without the joint stage
        self.assertEqual(T.rerun_after("joint", ["classes", "joint", "recalib", "joint"], ["summary"])[0], [])          # and it does not loop

    def test_joint_again_after_moved_shared_values(self):   # driver P4
        for stage, kept in (("worth", "worth.floor=0.1"), ("spells", "t.unmeasuredDamage=0.35")):
            T.SUMMARY["stages"] = {"joint": {"verdict": "PASS", "table": [], "sets": None}, stage: {"kept": []}}
            self.assertEqual(T.rerun_after(stage, ["joint", stage], ["summary"])[0], [])            # nothing moved
            T.SUMMARY["stages"][stage]["kept"] = [kept]
            again, why = T.rerun_after(stage, ["joint", stage], ["summary"])
            self.assertEqual(again, ["joint"]); self.assertIn(stage, why)
            self.assertEqual(T.rerun_after(stage, ["joint", stage], ["joint", "summary"])[0], [])   # still to come
            self.assertEqual(T.rerun_after(stage, [stage], ["summary"])[0], [])                     # a run without the joint stage
            T.SUMMARY["stages"]["joint"]["sets"] = kept
            self.assertEqual(T.rerun_after(stage, ["joint", stage, "joint"], ["summary"])[0], [])   # it does not loop
            T.SUMMARY["stages"][stage]["kept"] = []                                                 # a re-run that DROPPED what was graded
            self.assertEqual(T.rerun_after(stage, ["joint", stage], ["summary"])[0], ["joint"])

    def test_gap_rule_unchanged(self):
        T.SUMMARY["stages"]["gap"] = {"search_changed": True}
        self.assertEqual(T.rerun_after("gap", ["floor", "rating", "gap"], ["summary"])[0], ["floor", "rating"])

    def test_the_gap_search_reruns_joint_first(self):   # review E1 of 2d6948a4: the default order is joint -> gap, so ship.table stayed empty at the end
        T.SUMMARY["stages"]["gap"] = {"search_changed": True}
        dflt = T.DEFAULT_STAGES.split(",")
        done = dflt[:dflt.index("gap") + 1]
        self.assertIn("joint", done)
        self.assertEqual(T.rerun_after("gap", done, dflt[dflt.index("gap") + 1:])[0], ["joint"])                      # floor / rating / recalib are still to come
        self.assertEqual(T.rerun_after("gap", ["joint", "floor", "rating", "recalib", "gap"], ["summary"])[0], ["joint", "floor", "rating", "recalib"])
        self.assertEqual(T.rerun_after("gap", ["joint", "gap"], ["joint", "summary"])[0], [])                         # joint still to come
        T.SUMMARY["stages"]["gap"] = {"search_changed": False}
        self.assertEqual(T.rerun_after("gap", done, ["summary"])[0], [])

    def test_the_default_order_ends_with_a_joint_verdict_on_the_final_table(self):   # the whole loop, as main() runs it
        T.SUMMARY["stages"] = {"joint": {"verdict": "PASS", "table": []}, "gap": {"search_changed": True}}
        order, done, i = T.DEFAULT_STAGES.split(","), [], 0
        ran = []
        while i < len(order):
            n = order[i]; i += 1
            ran.append(n); done.append(n)
            again, _ = T.rerun_after(n, done, order[i:])
            order[i:i] = again
        self.assertEqual(ran[ran.index("gap") + 1], "joint")
        self.assertEqual(ran.count("joint"), 2)


class CarryOverBinary(unittest.TestCase):   # a summary made by another simulator binary is not carried over
    def setUp(self):
        self.saved = dict(T.SUMMARY)

    def tearDown(self):
        T.SUMMARY.clear()
        T.SUMMARY.update(self.saved)

    def old(self, sha):
        cfg = {"cells": "15"}
        if sha:
            cfg["bin_sha"] = sha
        return {"config": cfg, "stages": {"classes": {"knight": {"kept": ["knight:0.8.a=1.1"]}}, "joint": {"verdict": "PASS", "table": ["knight:0.8.a=1.1"]}}, "withheld": []}

    def test_another_binary_carries_nothing(self):
        T.SUMMARY.clear()
        T.SUMMARY.update({"stages": {}, "open_decisions": [], "auto_decisions": []})
        lines = T.carry_over(self.old("aaaaaaaaaaaaaaaa"), "15", "bbbbbbbbbbbbbbbb")
        self.assertEqual(len(lines), 1)
        self.assertIn("another simulator binary", lines[0])
        self.assertEqual(T.SUMMARY["stages"], {})

    def test_the_same_binary_carries_everything_and_an_unrecorded_one_warns(self):
        T.SUMMARY.clear()
        T.SUMMARY.update({"stages": {}, "open_decisions": [], "auto_decisions": []})
        self.assertEqual(T.carry_over(self.old("aaaaaaaaaaaaaaaa"), "15", "aaaaaaaaaaaaaaaa"), [])
        self.assertIn("joint", T.SUMMARY["stages"])
        lines = T.carry_over(self.old(None), "15", "aaaaaaaaaaaaaaaa")
        self.assertEqual(len(lines), 1)
        self.assertIn("UNCHECKED", lines[0])
        self.assertIn("classes", T.SUMMARY["stages"])


class FieldHits(unittest.TestCase):   # calib_damage.py HITS: the line's own counts are read, a window is classified by what it holds
    def test_line_counts_and_kinds(self):
        import calib_damage as C
        d = tempfile.mkdtemp()
        L = ("[19:44:%s] [info] [iaus-fill] hit %s (%s) -> Cicero (0009BCB0) source %s projectile 00000000 power=%s bash=false blocked=false sneak=false | health before %s at-event nan "
             "after %s: took %s in 0.13 s, %d other hit(s) on him in it | estimate 10.0 (hit 20.0 for weapon 00013841, armor 0.500, magic resist 0) ratio 1.0 | attacker attack state 0 | sink thread 1 | lines skipped %d hits aged out 0 overflow 0")
        rows = ["[19:44:00.000] [info] [sense] 0009BCB0: own=1 foes=2 load=1.0 hpLoss=0.0%/s",
                L % ("01.000", "Archer", "00091447", "00013841", "false", "400.0", "380.0", "20.0", 0, 0),      # plain: 20 over an estimate of 10
                L % ("01.000", "Archer", "00091447", "00013841", "false", "400.0", "380.0", "20.0", 0, 3),      # the engine's second event of the same blow
                L % ("02.000", "Archer", "00091447", "00013841", "false", "380.0", "340.0", "40.0", 0, 0),      # plain: 40 over 10
                L % ("03.000", "Archer", "00091447", "00013841", "true", "340.0", "300.0", "40.0", 0, 0),       # a power attack
                L % ("04.000", "Archer", "00091447", "00013841", "false", "300.0", "250.0", "50.0", 1, 0),      # a blow ...
                L % ("04.000", "Archer", "00091447", "FE000841", "false", "300.0", "250.0", "50.0", 1, 0),      # ... with a rider
                L % ("05.000", "Archer", "00091447", "00013841", "false", "250.0", "249.0", "1.0", 4, 0)]       # late: 1 is under a quarter of 10
        open(os.path.join(d, "MFO.log"), "w").write("\n".join(rows) + "\n")
        evs, fol, key = C.parse_hits(os.path.join(d, "MFO.log"))
        self.assertEqual(len(evs), 6)                                           # the duplicate is one event
        self.assertEqual(sum(e["skipped"] for e in evs), 3)                     # the duplicate line's "lines skipped" still counts
        self.assertEqual(sorted(e["other"] for e in evs), [0, 0, 0, 1, 1, 4])
        kinds = []
        by = {}
        for e in evs:
            by.setdefault((e["before"], e["after"]), []).append(e)
        for es in by.values():
            kinds.append(C.classify_window(es, es[0]["took"])[0])
        self.assertEqual(sorted(kinds), ["late", "plain", "plain", "power", "rider"])
        import io
        import contextlib
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            C.hits_report([d])
        out = buf.getvalue()
        self.assertIn("kFieldHit[2] = { 0.67f, 1.33f };", out)                   # 2.0 and 4.0 times the estimate, over their mean 3.0
        self.assertIn("FIELD HIT KIND multi     n=0", out)
        self.assertIn("FIELD HIT KIND rider     n=1", out)
        self.assertIn("1 window(s) say they hold more events than the log has lines for", out)   # the late one: 4 others, one line (the rider window: 1 other, two lines)


class CellsText(unittest.TestCase):   # review of f26dac4a: "15 cells" text under --cells all
    def test_the_rule_does_not_say_15_cells(self):
        self.assertIsNone(re.search(r"15 cells|15-cell|15-at-once", T.SUMMARY["rule"]))
        self.assertIn("all 38 under\n          --cells all --unfinished", T.__doc__)


class UnfinishedCells(unittest.TestCase):   # sim batch T2 item C: --cells all runs the Choosable classes, --unfinished all 23
    def setUp(self):
        self.d = tempfile.mkdtemp()
        self.bin = os.path.join(self.d, "sim")
        ok = [c for c in T.NEW_CELLS if c not in ("ranger", "arch-mage")]
        with open(self.bin, "w") as f:
            f.write("#!/bin/sh\n[ \"$1\" = --print-choosable ] && echo %s && exit 0\nexit 3\n" % ",".join(T.CELLS15 + ok))
        os.chmod(self.bin, 0o755)
        self.keep = (list(T.CELLS), dict(T.POOLED))

    def tearDown(self):
        T.CELLS, T.POOLED = self.keep[0], self.keep[1]

    def ns(self, cells, unfinished, flags=""):
        return types.SimpleNamespace(bin=self.bin, cells=cells, unfinished=unfinished, sim_flags=flags)

    def test_all_runs_the_choosable_cells_only(self):
        a = self.ns("all", False)
        T.apply_cells(a)
        self.assertNotIn("ranger", T.CELLS)
        self.assertNotIn("arch-mage", T.CELLS)
        self.assertEqual(len(T.CELLS), 15 + len(T.NEW_CELLS) - 2)
        self.assertEqual(T.CELLS[15:], [c for c in T.NEW_CELLS if c not in ("ranger", "arch-mage")])   # the hand list's order is kept
        self.assertEqual(T.POOLED["beta1"], ",".join(T.CELLS))
        self.assertEqual(a.sim_flags.split(), ["--parked"])

    def test_unfinished_runs_all_and_tells_the_sim(self):
        a = self.ns("all", True, "--x")
        T.apply_cells(a)
        self.assertEqual(T.CELLS, T.CELLS15 + list(T.NEW_CELLS))
        self.assertEqual(a.sim_flags.split(), ["--x", "--parked", "--unfinished"])

    def test_unfinished_needs_cells_all_and_a_broken_binary_stops(self):
        with self.assertRaises(SystemExit):
            T.apply_cells(self.ns("15", True))
        b = self.ns("all", False)
        b.bin = os.path.join(self.d, "missing")
        with self.assertRaises(SystemExit):
            T.apply_cells(b)
        a = self.ns("15", False)
        T.apply_cells(a)
        self.assertEqual(T.CELLS, self.keep[0])
        self.assertEqual(a.sim_flags, "")


class FollowUp(unittest.TestCase):   # the tune's follow-up round (iaus-sim-v4.md 25); review F1-F3 of cd978c55 (fix/tune-followup)
    # a cached tuple: (J, switches, minutes, allyDn/f, pdead/f, teamWin/f)
    def setUp(self):
        self.A0 = T.A

    def tearDown(self):
        T.A = self.A0

    def test_party_gate_refuses_a_rise_beyond_noise_and_floor(self):
        a = [(50.0, 0, 1, 0.10, 0.02, 0.5)] * 4 + [(50.0, 0, 1, 0.12, 0.02, 0.5)] * 4
        b = [(50.0, 0, 1, 0.20, 0.02, 0.5)] * 4 + [(50.0, 0, 1, 0.22, 0.02, 0.5)] * 4
        r = T.party_rows(a, b)
        self.assertTrue(r["allyDn/f"][2])
        self.assertFalse(r["pdead/f"][2])
        self.assertFalse(r["teamWin/f"][2])

    def test_party_gate_passes_noise_and_an_ally_rise_under_its_floor(self):
        a = [(50.0, 0, 1, 0.10, 0.02, 0.5)] * 8
        b = [(50.0, 0, 1, 0.115, 0.02, 0.5)] * 8   # se 0: an ally-downs rise beyond noise, but under its floor (0.02)
        self.assertFalse(any(x[2] for x in T.party_rows(a, b).values()))
        c = [(50.0, 0, 1, 0.10 + (0.3 if i % 2 else -0.3), 0.02 + (0.3 if i % 2 else -0.3), 0.5) for i in range(8)]   # both inside their noise
        r = T.party_rows(a, c)
        self.assertFalse(r["allyDn/f"][2] or r["pdead/f"][2])

    def test_player_deaths_have_no_floor(self):   # G1 (review of c7da0250), marth 11-30: "Noise only, no floor"
        self.assertEqual(T.PARTY_GATE["pdead/f"][1], 0.0)
        self.assertEqual(T.PARTY_GATE["allyDn/f"][1], 0.02)                       # the ally-downs floor stays
        a = [(50.0, 0, 1, 0.10, 0.02, 0.5)] * 8
        b = [(50.0, 0, 1, 0.10, 0.025, 0.5)] * 8                                  # se 0: half a point of deaths per hundred fights, beyond noise
        self.assertTrue(T.party_rows(a, b)["pdead/f"][2])
        n = [(50.0, 0, 1, 0.10, 0.025 + (0.01 if i % 2 else -0.01), 0.5) for i in range(8)]   # the same mean rise inside its noise
        self.assertFalse(T.party_rows(a, n)["pdead/f"][2])
        self.assertFalse(T.party_rows(a, a)["pdead/f"][2])                          # no rise, nothing refused

    def test_ally_rise_is_excused_only_when_something_better_came_of_it(self):   # marth 11-30 on F2: "Only when nothing better"
        a = [(50.0, 0, 1, 0.10, 0.10, 0.50 + 0.01 * (i % 2)) for i in range(8)]
        up = [(50.0, 0, 1, 0.30, 0.10, 0.60 + 0.01 * (i % 2)) for i in range(8)]       # more ally downs, the team wins more beyond noise
        self.assertFalse(T.party_rows(a, up)["allyDn/f"][2])
        fewer = [(50.0, 0, 1, 0.30, 0.05, 0.50 + 0.01 * (i % 2)) for i in range(8)]    # more ally downs, the player dies less beyond noise
        self.assertFalse(T.party_rows(a, fewer)["allyDn/f"][2])
        flat = [(50.0, 0, 1, 0.30, 0.10, 0.50 + 0.01 * (i % 2)) for i in range(8)]     # more ally downs, nothing better
        self.assertTrue(T.party_rows(a, flat)["allyDn/f"][2])
        noisy = [(50.0, 0, 1, 0.30, 0.10, 0.50 + (0.4 if i % 2 else -0.3)) for i in range(8)]   # a win "rise" inside its noise excuses nothing
        self.assertTrue(T.party_rows(a, noisy)["allyDn/f"][2])
        worse = [(50.0, 0, 1, 0.30, 0.10, 0.45 + 0.01 * (i % 2)) for i in range(8)]    # fewer wins: refused
        self.assertTrue(T.party_rows(a, worse)["allyDn/f"][2])

    def test_a_rise_in_player_deaths_is_always_refused(self):
        a = [(50.0, 0, 1, 0.10, 0.10, 0.50 + 0.01 * (i % 2)) for i in range(8)]
        b = [(50.0, 0, 1, 0.10, 0.20, 0.70 + 0.01 * (i % 2)) for i in range(8)]       # the team wins far more, the player dies more: refused
        r = T.party_rows(a, b)
        self.assertTrue(r["pdead/f"][2])
        self.assertFalse(r["allyDn/f"][2])

    def test_party_gate_needs_party_values_on_both_sides(self):
        T.A = types.SimpleNamespace(followup=False)
        self.assertEqual(T.party_rows([(50.0, 0, 1)] * 4, [(50.0, 0, 1, 0.2, 0.1, 0.5)] * 4), {})
        self.assertEqual(T.party_rows([(50.0, 0, 1, 0.2, 0.1)] * 4, [(50.0, 0, 1, 0.2, 0.1, 0.5)] * 4), {})   # no win rate (the merged branch's cache shape)

    def test_missing_party_values_under_followup_are_fatal(self):
        T.A = types.SimpleNamespace(followup=True)
        for a, b in (([(50.0, 0, 1)] * 4, [(50.0, 0, 1, 0.2, 0.1, 0.5)] * 4), ([(50.0, 0, 1, 0.2, 0.1)] * 4, [(50.0, 0, 1, 0.2, 0.1)] * 4), ([], [])):
            with self.assertRaises(SystemExit):
                T.party_rows(a, b)

    def test_the_party_line_is_read_with_its_win_rate(self):
        d = tempfile.mkdtemp()
        T.A = types.SimpleNamespace(no_worker=True, out=d)
        out = "SEED 3  J=55.10 (scenarios 1, natural 2)\nSWITCH 3 4 1.500\nPARTY 3 0.0500 0.2800 0.6100 96\n"
        saved = T.subprocess.run
        try:
            T.subprocess.run = lambda cmd, **kw: types.SimpleNamespace(returncode=0, stdout=out, stderr="")
            T.run_chunk("k1", ["sim"], [3])
        finally:
            T.subprocess.run = saved
        self.assertEqual(T.CACHE[("k1", 3)], (55.1, 4.0, 1.5, 0.05, 0.28, 0.61))
        T.CACHE.pop(("k1", 3))

    def test_followup_args(self):
        d = tempfile.mkdtemp()
        a = types.SimpleNamespace(sim_flags="--consumables on", stages=T.DEFAULT_STAGES, out=d, builtin_worth=None)
        T.followup_args(a, T.DEFAULT_STAGES)
        self.assertEqual(a.stages, T.FOLLOWUP_STAGES)
        self.assertNotIn("logistics", a.stages.split(","))
        for st in ("prep", "rejudge", "classes", "edge", "follow", "spells", "worth", "joint", "gap", "globals", "consts", "floor", "recalib", "loot"):
            self.assertIn(st, a.stages.split(","))
        f = a.sim_flags.split()
        self.assertEqual(f.count("--consumables"), 1)
        self.assertEqual(f[f.index("--utility") + 1], "team")
        self.assertEqual(f[f.index("--kits") + 1], "any")
        self.assertEqual(a.builtin_worth, os.path.join(os.path.abspath(d), "potworth-builtin.txt"))   # review F1: the round's own built-in table
        b = types.SimpleNamespace(sim_flags="--utility v1", stages=T.DEFAULT_STAGES, out=d, builtin_worth=None)
        with self.assertRaises(SystemExit):
            T.followup_args(b, T.DEFAULT_STAGES)
        c = types.SimpleNamespace(sim_flags="", stages="prep,gap", out=d, builtin_worth=None)
        T.followup_args(c, T.DEFAULT_STAGES)
        self.assertEqual(c.stages, "prep,gap")
        e = types.SimpleNamespace(sim_flags="", stages=T.DEFAULT_STAGES, out=d, builtin_worth="/x/potworth.txt")   # a hand-named table: any units
        with self.assertRaises(SystemExit):
            T.followup_args(e, T.DEFAULT_STAGES)
        # review N4: the mixed-stock kits (1..20 per type) are added by name, an equal --set is kept once, a contrary one refused, other --set left alone
        sets = [f[i + 1] for i in range(len(f) - 1) if f[i] == "--set"]
        self.assertIn("kit.countLo=1", sets); self.assertIn("kit.countHi=20", sets)
        g = types.SimpleNamespace(sim_flags="--set kit.countHi=20 --set t.foo=1", stages=T.DEFAULT_STAGES, out=d, builtin_worth=None)
        T.followup_args(g, T.DEFAULT_STAGES)
        gf = g.sim_flags.split()
        self.assertEqual(gf.count("kit.countHi=20"), 1); self.assertIn("t.foo=1", gf); self.assertIn("kit.countLo=1", gf)
        h = types.SimpleNamespace(sim_flags="--set kit.countHi=2", stages=T.DEFAULT_STAGES, out=d, builtin_worth=None)
        with self.assertRaises(SystemExit):
            T.followup_args(h, T.DEFAULT_STAGES)

    def test_prep_measures_the_builtin_worth_under_followup(self):   # review F1 of cd978c55 (24.7 item 3)
        d = tempfile.mkdtemp()
        tab = os.path.join(d, "potworth-builtin.txt")
        T.CFG = dict(T.SMOKE)
        calls = []
        saved = (T.measure_worth, T.text_run, T.SUMMARY.get("stages"))
        try:
            def mw(t, w, seeds, curves=()):
                calls.append((t, w, seeds))
                open(t, "w").write("x\n")
                open(t + ".inputs", "w").write(json.dumps(["bin:" + T.sha(T.A.bin), seeds]))   # measure_worth's stamp (G2 reads its first item)
            T.measure_worth = mw
            T.text_run = lambda key, cmd, world=None, check=None: "T2 mercenary x light\nT2 warrior x heavy\nT2 archer x light\nT2 thief x light\n"
            T.SUMMARY["stages"] = {}
            T.A = types.SimpleNamespace(followup=True, worlds=["builtin"], builtin_worth=tab, bin="/bin/true", out=d, world="v3", loot_places="")
            with self.assertRaises(SystemExit):   # before prep: nothing may be keyed on the missing table, and no run gets PotionWorth.h instead
                T.world_args("builtin")
            T.stage_prep()
            self.assertEqual(calls, [(tab, "builtin", T.CFG["calib_seeds"])])
            self.assertEqual(T.SUMMARY["stages"]["prep"]["worlds"]["builtin"], tab)
            self.assertEqual(T.world_args("builtin"), ["--potion-worth", tab])
            self.assertIn("worth:", T.ident("builtin"))
            calls.clear()
            T.A.followup = False
            T.A.builtin_worth = None
            T.stage_prep()
            self.assertEqual(calls, [])   # without --followup: PotionWorth.h, as before
            self.assertEqual(T.world_args("builtin"), [])
        finally:
            T.measure_worth, T.text_run = saved[0], saved[1]
            T.SUMMARY["stages"] = saved[2] if saved[2] is not None else {}

    def test_the_worth_stamp_keys_on_the_wrapper(self):   # the round's flags live in the wrapper's text, the stamp hashes A.bin (the wrapper)
        d = tempfile.mkdtemp()
        w1, w2 = os.path.join(d, "w1.sh"), os.path.join(d, "w2.sh")
        open(w1, "w").write("#!/bin/sh\nexec sim --utility team\n")
        open(w2, "w").write("#!/bin/sh\nexec sim --utility v1\n")
        self.assertNotEqual(T.sha(w1), T.sha(w2))

    def test_builtin_worth_stamp_must_name_this_binary(self):   # G2 (review of c7da0250)
        d = tempfile.mkdtemp()
        tab = os.path.join(d, "potworth-builtin.txt")
        w1, w2 = os.path.join(d, "w1.sh"), os.path.join(d, "w2.sh")
        open(w1, "w").write("#!/bin/sh\nexec sim --utility team\n")
        open(w2, "w").write("#!/bin/sh\nexec sim2 --utility team\n")
        T.A = types.SimpleNamespace(followup=True, builtin_worth=tab, bin=w1, out=d)
        open(tab, "w").write("x\n")
        with self.assertRaises(SystemExit):   # no stamp
            T.check_world("builtin")
        open(tab + ".inputs", "w").write(json.dumps(["bin:" + T.sha(w2), 4]))
        with self.assertRaises(SystemExit):   # measured by another binary / other flags
            T.check_world("builtin")
        open(tab + ".inputs", "w").write("not json")
        with self.assertRaises(SystemExit):
            T.check_world("builtin")
        open(tab + ".inputs", "w").write(json.dumps(["bin:" + T.sha(w1), 4]))
        T.check_world("builtin")              # this binary: fine
        self.assertEqual(T.world_args("builtin"), ["--potion-worth", tab])
        T.check_world("builtin", need_worth=False)   # prep itself measures it
        T.A = types.SimpleNamespace(followup=False, builtin_worth=None, bin=w1, out=d)
        T.check_world("builtin")              # without --followup: PotionWorth.h, no stamp needed

    def test_u_scale_follows_the_util_table(self):   # F7 (review of cd978c55), marth 11-30: "Rescale to new range"
        w = T.util_weights()
        self.assertAlmostEqual(T.u_scale(""), sum(w[k] for k in T.U_TERMS) / T.V1_U_MAX)
        self.assertAlmostEqual(T.u_scale("--utility team"), 1.4)                     # at the defaults: 140 / 100
        self.assertEqual(T.u_scale("--consumables on --utility v1"), 1.0)            # v1: unchanged
        self.assertAlmostEqual(T.u_scale("--utility team --set util.winFlat=60,util.removed=40"), 1.5)   # a --set util.* in --sim-flags moves it
        self.assertNotIn("deadCap", T.U_TERMS)
        saved = T.U_SCALE
        try:
            T.U_SCALE = 1.0
            self.assertTrue(T.worse(-0.06, 0.0)); self.assertAlmostEqual(T.band("knight"), 0.5)
            self.assertTrue(T.out_of_band("knight", -0.6, 0.0))
            T.U_SCALE = 1.4
            self.assertFalse(T.worse(-0.06, 0.0)); self.assertTrue(T.worse(-0.071, 0.0))
            self.assertAlmostEqual(T.band("knight"), 0.7); self.assertAlmostEqual(T.band(next(iter(T.TIGHT))), 0.35)
            self.assertFalse(T.out_of_band("knight", -0.6, 0.0)); self.assertTrue(T.out_of_band("knight", -0.71, 0.0))
        finally:
            T.U_SCALE = saved

    # ── the buff-potion gate by type (marth 11-30: "above 3 of one type unlocks that type") ──
    def test_type_threshold_is_the_games(self):   # one source of truth: the gate's reserve IS native WorthTable::buffTypeReserve; marth's rows are never searched
        self.assertEqual(T.BUFF_STOCK["reserve"], int(T.native_default("kernel/KWorth.h", "WorthTable", "buffTypeReserve")))
        self.assertEqual(T.BUFF_STOCK["reserve"], 3)
        searched = [n for n, _, _ in T.WORTH_KNOBS]
        for n in ("worth.buffTypeReserve", "worth.buffTypeBuyBelow", "worth.buffTypeAim", "worth.buffTypeRule", "worth.buffTypeWeightShare"):
            self.assertIn(n, T.WORTH_NOT_SEARCHED)
            self.assertNotIn(n, searched)
        self.assertFalse(any("buffStock" in n for n in searched + list(T.WORTH_NOT_SEARCHED)))   # the total-stock ramp is gone
        with self.assertRaises(RuntimeError):
            T.native_default("kernel/KWorth.h", "WorthTable", "noSuchMember")

    def test_type_reader_splits_locked_and_unlocked(self):
        r = T.buff_stock_shares({"btype.act": 20.0, "btype.lo": 0.2, "btype.hi": 3.0, "bstk.3.act": 10.0, "bstk.3.buff": 9.0, "a.drink_buff": 5.0})
        self.assertAlmostEqual(r["buffLo%"], 1.0)
        self.assertAlmostEqual(r["buffHi%"], 15.0)
        self.assertEqual(T.buff_stock_shares({"a.drink_buff": 5.0, "bstk.3.act": 10.0, "bstk.3.buff": 1.0}), {})   # no split: v1, consumables off, rule off, an older binary
        self.assertEqual(T.buff_stock_shares({"btype.act": 0.0, "btype.lo": 0.0, "btype.hi": 0.0}), {})
        self.assertTrue(set(T.BUFF_STOCK) == {"low_cap", "reserve", "high_cap"} and T.BUFF_STOCK["low_cap"] == T.BUFF_SHARE_CAP)

    def gate(self, start, new):
        saved = T.play_metrics
        try:
            T.play_metrics = lambda cls, curves, sets=None: dict(start if curves == ["a"] else new)
            return T.card_potion_gate("knight", ["a"], ["b"])
        finally:
            T.play_metrics = saved

    def test_locked_types_may_not_rise_unlocked_may_rise_to_the_cap(self):
        T.A = types.SimpleNamespace(followup=True)
        base = {"contact%": (80.0, 0.1), "buffLo%": (0.5, 0.01), "buffHi%": (2.0, 0.01), "btype.open%": (40.0, 1.0)}
        lo_up = dict(base, **{"buffLo%": (0.9, 0.01)})
        g = self.gate(base, lo_up)
        self.assertTrue(any("a locked type" in f for f in g["fails"]), g["fails"])       # a locked type: emergency only, may not rise
        hi_up = dict(base, **{"buffHi%": (T.BUFF_STOCK["high_cap"] - 1.0, 0.01)})
        g = self.gate(base, hi_up)
        self.assertFalse(any("type" in f for f in g["fails"]), g["fails"])                 # an unlocked type: may rise, under the cap
        hi_over = dict(base, **{"buffHi%": (T.BUFF_STOCK["high_cap"] + 1.0, 0.01)})
        g = self.gate(base, hi_over)
        self.assertTrue(any("an unlocked type" in f for f in g["fails"]), g["fails"])    # ... to the cap
        self.assertFalse(any(r.get("metric", "").startswith("non-restore potions, %") for r in g["potion"]))   # the split replaces the one row

    def test_followup_refuses_a_run_with_no_unlocked_type(self):   # review N4: the type gate is never graded vacuously
        T.A = types.SimpleNamespace(followup=True)
        base = {"contact%": (80.0, 0.1), "buffLo%": (0.5, 0.01), "buffHi%": (0.0, 0.0), "btype.open%": (0.0, 0.0)}
        with self.assertRaises(RuntimeError):
            self.gate(base, base)
        nob = {k: v for k, v in base.items() if k != "btype.open%"}   # an older binary: no btype.open%
        with self.assertRaises(RuntimeError):
            self.gate(nob, nob)
        ok = dict(base, **{"btype.open%": (12.0, 1.0)})
        self.gate(ok, ok)   # some fight had one: graded as usual
        T.A = types.SimpleNamespace(followup=False)
        self.gate(base, base)   # without --followup: no such refusal

    def test_no_type_split_under_followup_is_fatal_else_the_old_row(self):
        base = {"contact%": (80.0, 0.1), "a.drink_buff": (0.5, 0.01)}
        T.A = types.SimpleNamespace(followup=True)
        with self.assertRaises(RuntimeError):
            self.gate(base, base)
        T.A = types.SimpleNamespace(followup=False)
        g = self.gate(base, dict(base, **{"a.drink_buff": (0.9, 0.01)}))
        self.assertTrue(any("emergency only" in f and "may not rise" in f for f in g["fails"]), g["fails"])   # today's gate, unchanged


class EmitBound(unittest.TestCase):   # sim-plan-1130 S1a item 1: the dashboard renders are bounded and never hold DONE
    class Proc:
        def __init__(self, gate):
            self.gate, self.killed = gate, False

        def wait(self):
            self.gate.wait(30)
            return 0 if not self.killed else -15

        def terminate(self):
            self.killed = True
            self.gate.set()

    def setUp(self):
        import threading
        self.threading = threading
        self.marks, self.started, self.gates = [], [], {}

    def fake_run(self, cmd):
        g = self.threading.Event()
        self.gates[cmd[0]] = g
        self.started.append(cmd[0])
        return self.Proc(g)

    def wait_for(self, cond):
        import time
        for _ in range(300):
            if cond():
                return
            time.sleep(0.01)
        self.fail("timed out")

    def test_at_most_cap_wait_and_a_new_one_replaces_the_oldest_waiting(self):
        e = T.Emitter(lambda l, s: self.marks.append((l, s)), cap=2, run=self.fake_run)
        e.submit("a", ["a"])
        self.wait_for(lambda: self.started == ["a"])          # a renders, the queue is empty
        for l in "bcd":
            e.submit(l, [l])
        self.assertEqual(self.marks, [("b", "dropped")])        # b was the oldest waiting: replaced by d
        self.gates["a"].set()
        self.wait_for(lambda: self.started == ["a", "c"])
        self.assertIn(("a", "done"), self.marks)                # the record is written when the render FINISHES
        self.assertEqual(e.close(), 2)                         # c rendering (stopped) + d waiting
        self.assertIn(("c", "dropped"), self.marks)
        self.assertIn(("d", "dropped"), self.marks)
        self.assertNotIn(("c", "done"), self.marks)

    def test_done_is_logged_with_a_blocked_render_pending(self):
        import time
        saved = (T.EMIT, T.A, T.log)
        lines = []
        try:
            T.A = types.SimpleNamespace(out=tempfile.mkdtemp())
            T.log = lines.append
            T.EMIT = T.Emitter(lambda l, s: self.marks.append((l, s)), run=self.fake_run)
            T.EMIT.submit("blocked", ["blocked"])
            T.EMIT.submit("waiting", ["waiting"])
            self.wait_for(lambda: self.started == ["blocked"])
            t0 = time.time()
            self.assertEqual(T.finish_emits(), 2)
            self.assertLess(time.time() - t0, 1.0)              # never waits for the render (its fake blocks 30 s)
            self.assertTrue(lines and lines[0].startswith("stages done, draining 2 dashboard run(s)"), lines)
            self.assertEqual(sorted(self.marks), [("blocked", "dropped"), ("waiting", "dropped")])
        finally:
            T.EMIT, T.A, T.log = saved

    def test_a_resumed_run_renders_a_dropped_sweep_again_only_if_asked(self):
        saved = (T.EMIT, T.A, dict(T.EMIT_STATES))
        subs = []
        try:
            T.EMIT = types.SimpleNamespace(submit=lambda l, c: subs.append(l))
            T.A = types.SimpleNamespace(emit_runs=True, smoke=False, bin="sim", emit_redo=False)
            T.EMIT_STATES.clear()
            T.EMIT_STATES.update({"x done": "done", "x dropped": "dropped", "x old": "submitted"})
            for l in ("x done", "x dropped", "x old", "x new"):
                T.emit_run("knight", l)
            self.assertEqual(subs, ["x new"])
            T.A.emit_redo = True
            del subs[:]
            for l in ("x done", "x dropped", "x old", "x new"):
                T.emit_run("knight", l)
            self.assertEqual(subs, ["x dropped", "x old", "x new"])   # a rendered sweep is never rendered twice
        finally:
            T.EMIT, T.A = saved[0], saved[1]
            T.EMIT_STATES.clear(); T.EMIT_STATES.update(saved[2])

    def test_a_legacy_emit_key_reads_as_submitted(self):
        saved = (T.A, dict(T.EMIT_STATES), dict(T.TEXT))
        try:
            d = tempfile.mkdtemp()
            T.A = types.SimpleNamespace(out=d)
            with open(os.path.join(d, "cache.jsonl"), "w") as f:
                f.write(json.dumps({"t": "emit:old sweep", "v": ""}) + "\n" + json.dumps({"e": "new sweep", "v": "done"}) + "\n")
            T.load_cache()
            self.assertEqual((T.EMIT_STATES["old sweep"], T.EMIT_STATES["new sweep"]), ("submitted", "done"))
            self.assertNotIn("emit:old sweep", T.TEXT)
        finally:
            T.A = saved[0]
            T.EMIT_STATES.clear(); T.EMIT_STATES.update(saved[1]); T.TEXT.clear(); T.TEXT.update(saved[2])


class ResultStore(unittest.TestCase):   # sim-plan-1130 S1a item 2: one SQLite store replaces cache.jsonl, the import of an old round is exact
    def setUp(self):
        import store as S
        self.S = S
        self.d = tempfile.mkdtemp()
        self.st = S.Store(os.path.join(self.d, "store", "results.sqlite"))

    def key(self, cls="knight", b="0123456789abcdef"):
        return json.dumps(["builtin", cls, "g3", ["knight:family.0=1.25"], "", "bin:%s|env:9d9c94b6aa000000" % b], separators=(",", ":"))

    def test_round_trip_is_exact(self):
        k = self.key()
        v = (106.93, 1146.0, 74.159, 0.0179, 0.2798, 0.7202, 1 / 3.0, 1e-17)
        self.st.put_rows(k, {1: v, 2: (1.0, 2, 3)})
        self.assertEqual(self.st.rows(k), {1: v, 2: (1.0, 2, 3)})          # float bits AND int-vs-float as written
        self.assertEqual(self.st.rows(k, [2, 9]), {2: (1.0, 2, 3)})
        t = "SEED 1 x\n" * 1000 + "é"
        self.st.put_text("card:knight:1:48:#bin:0123456789abcdef", t)
        st2 = self.S.Store(self.st.path)                                     # another connection (a resumed driver) reads it
        self.assertEqual(st2.text("card:knight:1:48:#bin:0123456789abcdef"), t)
        self.assertEqual(st2.rows(k)[1], v)
        self.assertIsNone(st2.text("card:knight:2:48:#bin:0123456789abcdef"))

    def test_the_default_path_is_beside_the_rounds(self):
        saved = os.environ.pop("MFO_TUNE_STORE", None)
        try:
            self.assertEqual(self.S.default_path("/x/_tuning/t1t2-1125"), "/x/_tuning/store/results.sqlite")
            os.environ["MFO_TUNE_STORE"] = "/y/s.sqlite"
            self.assertEqual(self.S.default_path("/x/_tuning/t1t2-1125"), "/y/s.sqlite")
        finally:
            os.environ.pop("MFO_TUNE_STORE", None)
            if saved is not None:
                os.environ["MFO_TUNE_STORE"] = saved

    def test_import_of_an_old_round_is_exact_and_once(self):
        out = os.path.join(self.d, "round")
        os.makedirs(out)
        k1, k2 = self.key(), self.key("archer")
        lines = [{"k": k1, "s": 1, "v": [1.5, 2.0, 3.25]}, {"k": k1, "s": 2, "v": [4.0, 5.0, 6.0, 0.1, 0.2, 0.3]},
                 {"t": "gap:[\"--classes\", \"mage\"]#bin:0123456789abcdef|env:x", "v": "GAPFIGHT mage nat 0 1 2\n"},
                 {"t": "emit:tune knight x", "v": ""}, {"k": k1, "s": 1, "v": [9.5, 2.0, 3.25]}, {"k": k2, "s": 7, "v": [7.0, 0.0, 0.0]}]
        with open(os.path.join(out, "cache.jsonl"), "w") as f:
            f.write("".join(json.dumps(r) + "\n" for r in lines) + '{"k": "cut off')
        open(os.path.join(out, "sim-0123456789ab.sh"), "w").write("#!/bin/sh\n")
        n = self.st.import_jsonl(out, say=lambda m: None)
        self.assertEqual((n["rows"], n["texts"], n["emits"], n["bad_lines"]), (4, 1, 1, 1))
        self.assertEqual(self.st.rows(k1), {1: (9.5, 2.0, 3.25), 2: (4.0, 5.0, 6.0, 0.1, 0.2, 0.3)})   # the later line wins, as load_cache did
        self.assertEqual(self.st.emit_states(out), {"tune knight x": "submitted"})
        self.assertEqual(self.st.verify_jsonl(out), (4, []))
        self.assertIsNone(self.st.import_jsonl(out, say=lambda m: None))      # once per file version
        self.assertEqual(self.st.sources("mage@builtin/g3", "oracle", "x"), ["0123456789abcdef"])   # counted for the reuse sources
        self.assertEqual(self.st.sources("knight@builtin/g3", "j", "x"), ["0123456789abcdef"])
        self.assertTrue(os.path.exists(os.path.join(out, "cache.jsonl")))   # never deleted

    def test_the_measured_timings_are_blanked_for_comparing_only(self):
        S = self.S
        a = "x\n\nDECISIONS\nclass|bracket idle hold sw/m heal.s heal% noHC% holdL iC% iR% inv dec.us tnt/m tR% decisions\nknight|natural 0.0 0.0 28.8 -1.00 -1.0 -1 -1.0 0.0 0.0 0 7.4 3.3 0 attack=71\n\nGAPDEC knight 16 7.4\n"
        b = a.replace(" 7.4 3.3", " 9.1 3.3")
        self.assertNotEqual(a, b)
        self.assertEqual(S.norm_output(a), S.norm_output(b))
        self.assertNotEqual(S.norm_output(a), S.norm_output(a.replace("28.8", "28.9")))   # every other column still counts
        self.assertIn("GAPDEC knight 16 7.4", S.norm_output(a))                              # outside the section: untouched

    def test_tags(self):
        S = self.S
        self.assertEqual(S.tag_of_key(self.key()), ("0123456789abcdef", "knight@builtin/g3", "j"))   # review-s1a F2: the world and config are in the scope
        self.assertEqual(S.tag_of_key(json.dumps(["LoreRim", "knight", "off", [], "", "bin:0123456789abcdef"])), ("0123456789abcdef", "knight@LoreRim/off", "j"))
        self.assertEqual(S.parse_scope("a,b@LoreRim/shipped"), ("a,b", "LoreRim", "shipped"))
        self.assertEqual(S.tag_of_text('gap:["--seed", "1", "--classes", "mage", "--list", "<lists>/LoreRim.sim.json"]#bin:0123456789abcdef|sim:x'), ("0123456789abcdef", "mage@LoreRim/g3", "oracle"))
        self.assertIsNone(S.tag_of_key(json.dumps(["builtin", "epi:knight", "g3", [], "", "bin:0123456789abcdef"])))   # the loot world: no cell
        self.assertEqual(S.tag_of_text('gap:["--seed", "6001", "--classes", "mage", "--fights", "1"]#bin:0123456789abcdef|env:x'), ("0123456789abcdef", "mage@builtin/g3", "oracle"))
        self.assertEqual(S.tag_of_text("card:thief:3:48:#bin:0123456789abcdef"), ("0123456789abcdef", "thief@builtin/g3", "j"))
        self.assertIsNone(S.tag_of_text("floor:knight#bin:0123456789abcdef"))     # not in REUSE_KINDS: never reused
        self.assertEqual(S.swap_bin(self.key(), "0123456789abcdef", "fedcba9876543210"), self.key(b="fedcba9876543210"))
        self.assertIsNone(S.swap_bin(self.key(), "1111111111111111", "fedcba9876543210"))

    def test_the_driver_reads_and_writes_only_the_store(self):
        saved = (T.STORE, T.A)
        try:
            sim = os.path.join(self.d, "sim")
            open(sim, "w").write("#!/bin/sh\n")
            T.STORE, T.A = self.st, types.SimpleNamespace(no_worker=True, out=self.d, bin=sim, builtin_worth=None)
            out = "SEED 3  J=55.10 (scenarios 1, natural 2)\nSWITCH 3 4 1.500\n"
            sr = T.subprocess.run
            try:
                T.subprocess.run = lambda cmd, **kw: types.SimpleNamespace(returncode=0, stdout=out, stderr="")
                T.run_chunk(self.key(), [sim], [3])
                self.assertEqual(T.text_run("card:knight:1", [sim], "builtin"), out)
            finally:
                T.subprocess.run = sr
            self.assertEqual(self.st.rows(self.key()), {3: (55.1, 4.0, 1.5)})
            self.assertEqual(self.st.text("card:knight:1#" + T.ident("builtin", sim)), out)
            self.assertFalse(os.path.exists(os.path.join(self.d, "cache.jsonl")))
        finally:
            T.STORE, T.A = saved


FAKE_SIM = """#!/usr/bin/env python3
# variant %(tag)s
import sys
a = sys.argv[1:]
BUMP, FROM = %(bump)r, %(frm)r
cur = 1.0 if "--curve" in a else 0.0
if "--seeds" in a:
    for s in [int(x) for x in a[a.index("--seeds") + 1].split(",")]:
        j = 50.0 + 0.5 * s + cur + (BUMP if s >= FROM else 0.0)
        print("SEED %%d  J=%%.2f (scenarios 0, natural 0)" %% (s, j))
        print("SWITCH %%d 4 1.500" %% s)
else:
    print("TEXT " + " ".join(x for x in a if not x.startswith("/")) + (" bumped" if BUMP and "--seed" in a and int(a[a.index("--seed") + 1]) >= FROM else ""))
"""


class VerifiedReuse(unittest.TestCase):   # sim-plan-1130 S1a item 3: equal behaviour id -> reuse, re-checked, a mismatch poisons and stops
    def setUp(self):
        import store as S
        import concurrent.futures as cf
        self.S = S
        self.d = tempfile.mkdtemp()
        self.saved = (T.STORE, T.REUSER, T.A, T.POOL, T.CFG, T.log)
        T.STORE = S.Store(os.path.join(self.d, "s.sqlite"))
        T.POOL = cf.ThreadPoolExecutor(4)
        T.CFG = dict(T.FULL)
        self.logs = []
        T.log = self.logs.append
        T.SUMMARY.pop("cache_stats", None)
        self.y = self.fake("y", 0.0, 10 ** 9)

    def tearDown(self):
        T.STORE, T.REUSER, T.A, T.POOL, T.CFG, T.log = self.saved

    def fake(self, tag, bump, frm):
        p = os.path.join(self.d, "sim-" + tag)
        open(p, "w").write(FAKE_SIM % {"tag": tag, "bump": bump, "frm": frm})
        os.chmod(p, 0o755)
        return p

    def use(self, binary):
        T.A = types.SimpleNamespace(bin=binary, world="v2", builtin_worth=None, no_worker=True, out=self.d, store_only=False, worlds=["builtin"])
        T.REUSER = T.Reuser(T.STORE, T.log)

    def measure(self, binary, seeds, cls="knight"):
        self.use(binary)
        return T.jmany([T.req("builtin", cls, "g3", [], seeds)])[0]

    def test_behaviour_id_equal_for_a_no_op_rebuild_and_not_after_a_change(self):
        a, b, c = self.fake("a", 0.0, 10 ** 9), self.fake("b", 0.0, 10 ** 9), self.fake("c", 0.25, 3)
        self.use(a)   # the witness plays the scope's world (world_args reads A)
        self.assertNotEqual(T.sha(a), T.sha(b))                               # two different files ...
        self.assertEqual(T.behaviour_id(a, "knight", "j"), T.behaviour_id(b, "knight", "j"))   # ... one behaviour
        self.assertNotEqual(T.behaviour_id(a, "knight", "j"), T.behaviour_id(c, "knight", "j"))  # a change the witness seeds see
        self.assertNotEqual(T.behaviour_id(a, "knight", "j"), T.behaviour_id(a, "knight", "oracle"))
        self.assertEqual(len(T.witness_cmds(a, "knight", "oracle")), 3)

    def test_an_equal_behaviour_reads_the_old_rows_and_checks_8_then_2_percent(self):
        seeds = list(range(1, 65))
        old = self.measure(self.y, seeds)
        x = self.fake("x", 0.0, 10 ** 9)                                       # a rebuild that changed nothing this cell does
        ran = []
        rc = T.run_chunk
        T.run_chunk = lambda k, cmd, s: (ran.extend(s), rc(k, cmd, s))[1]
        try:
            new = self.measure(x, seeds)
        finally:
            T.run_chunk = rc
        self.assertEqual(new, old)
        n_sample = sum(1 for s in seeds if int(__import__("hashlib").sha256(("%s|%s" % (T.key_of("builtin", "knight", "g3", (), None, x), s)).encode()).hexdigest()[:8], 16) % 50 == 0)
        self.assertEqual(len(ran), max(8, n_sample))   # the 2% sample, topped up to the first 8 of the pair
        bx, by = T.sha(x), T.sha(self.y)
        self.assertEqual(T.STORE.reuse_row(bx, by, "knight@builtin/g3", "j")["checked"], len(ran))
        self.assertEqual(T.STORE.reuse_row(bx, by, "knight@builtin/g3", "j")["state"], "ok")
        cs = T.SUMMARY["cache_stats"]["-"]
        self.assertEqual(cs["reused"] + cs["reuse_checked"], 64)
        ran2 = []
        T.run_chunk = lambda k, cmd, s: (ran2.extend(s), rc(k, cmd, s))[1]
        try:
            self.measure(x, list(range(101, 201)))                              # unseen seeds: measured on x itself, nothing to reuse
            self.measure(self.y, list(range(201, 301)))
            self.measure(x, list(range(201, 301)))                              # after 8 checks: only the 2% sample is re-run
        finally:
            T.run_chunk = rc
        self.assertLess(len([s for s in ran2 if s > 200 and s <= 300]), 100 + 20)
        self.assertGreater(sum(1 for s in ran2 if 200 < s <= 300), 100)          # y's own 100 ...
        self.assertLess(sum(1 for s in ran2 if 200 < s <= 300) - 100, 12)        # ... and only the sample of x's

    def test_a_mismatch_poisons_the_pair_and_stops_the_run(self):
        seeds = list(range(10, 30))
        self.measure(self.y, seeds)
        z = self.fake("z", 0.25, 10)                                           # equal on the witness seeds 1..4, different from seed 10 on
        self.assertEqual(T.behaviour_id(z, "knight", "j"), T.behaviour_id(self.y, "knight", "j"))
        T.STORE.put_carry("knight", T.behaviour_id(z, "knight", "j"), "ctx", {"live": [], "dead": ["k1"]})   # a carry made under this id (as from y's rows)
        T.STORE.put_carry("mage", "other", "ctx", {"live": [], "dead": []})
        with self.assertRaises(RuntimeError) as e:
            self.measure(z, seeds)
        self.assertIn("REUSE POISONED", str(e.exception))
        self.assertTrue(any("REUSE POISONED" in m for m in self.logs))
        self.assertEqual(T.STORE.reuse_row(T.sha(z), T.sha(self.y), "knight@builtin/g3", "j")["state"], "poisoned")
        self.assertEqual(T.STORE.carry("knight"), [])                           # review-s1a F3: the carry its rows may have fed is gone
        self.assertEqual(T.STORE.carry("mage")[0][0], "other")                   # another class's carry stays
        got = self.measure(z, seeds)                                           # the resume: y is closed, z measures the cell itself
        self.assertEqual(got[0][0], 50.0 + 0.5 * 10 + 0.25)
        self.assertEqual(self.measure(z, seeds), got)                           # and its own rows are what it reads

    def world(self, name):
        """A list world for the fakes: its compiled files in a temp CACHE_DIR, its potion-worth table in --out."""
        self.saved_cache = getattr(self, "saved_cache", T.CACHE_DIR)
        T.CACHE_DIR = self.d + "/lists/"
        os.makedirs(T.CACHE_DIR, exist_ok=True)
        for f in (name + ".sim.json", name + ".combatmods.json"):
            open(T.CACHE_DIR + f, "w").write("{}")
        open(os.path.join(self.d, "potworth-%s.txt" % name), "w").write("x 1\n")
        self.addCleanup(lambda: setattr(T, "CACHE_DIR", self.saved_cache))

    def test_reuse_is_per_world_and_config_with_its_own_witness_and_checks(self):   # review-s1a F2
        self.world("W")
        seeds = list(range(1, 41))
        for w, cfg in (("builtin", "g3"), ("W", "g3"), ("builtin", "off")):
            self.use(self.y)
            T.jmany([T.req(w, "knight", cfg, [], seeds)])
        p = os.path.join(self.d, "sim-x")                                       # a change that only shows on a LIST world
        open(p, "w").write((FAKE_SIM % {"tag": "x", "bump": 0.0, "frm": 10 ** 9}).replace('cur = 1.0 if "--curve" in a else 0.0', 'cur = (1.0 if "--curve" in a else 0.0) + (0.5 if "--list" in a else 0.0)'))
        os.chmod(p, 0o755)
        self.use(p)
        self.assertEqual(T.behaviour_id(p, "knight@builtin/g3", "j"), T.behaviour_id(self.y, "knight@builtin/g3", "j"))
        self.assertNotEqual(T.behaviour_id(p, "knight@W/g3", "j"), T.behaviour_id(self.y, "knight@W/g3", "j"))   # the witness plays the list
        self.assertIn("--list", T.witness_cmds(p, "knight@W/g3", "oracle")[2])
        self.assertIn("off", T.witness_cmds(p, "knight@builtin/off", "j")[0])
        bx, by = T.sha(p), T.sha(self.y)
        got = {}
        for w, cfg in (("builtin", "g3"), ("W", "g3"), ("builtin", "off")):
            got[(w, cfg)] = T.jmany([T.req(w, "knight", cfg, [], seeds)])[0]      # no poison: W is never served from y
        self.assertEqual(got[("W", "g3")][0][0], 50.0 + 0.5 + 0.5)                # measured on x itself
        self.assertEqual(T.STORE.reuse_row(bx, by, "knight@W/g3", "j")["checked"], 0)
        for sc in ("knight@builtin/g3", "knight@builtin/off"):                      # every (world, config) pays its own first 8 checks
            self.assertGreaterEqual(T.STORE.reuse_row(bx, by, sc, "j")["checked"], 8)
            self.assertEqual(T.STORE.reuse_row(bx, by, sc, "j")["state"], "ok")

    def test_a_source_rebuilt_in_place_is_never_measured_for_its_old_rows(self):
        self.measure(self.y, [1, 2, 3])
        by = T.sha(self.y)
        open(self.y, "a").write("# rebuilt in place\n")                         # the path now holds another binary
        self.assertFalse(T.bin_live(self.y, by))
        x = self.fake("x", 0.0, 10 ** 9)
        self.use(x)
        T.STORE.db.execute("DELETE FROM behaviour WHERE bin=?", (by,))            # as if it had never been recorded
        self.assertEqual(T.REUSER.sources(T.sha(x), x, "knight@builtin/g3", "j"), [])
        w = os.path.join(self.d, "sim-wrap.sh")                                   # a wrapper whose binary changed under it
        open(w, "w").write("#!/bin/sh\n# tune_driver --sim-flags wrapper: binary sha256 %s\nexec %s --x \"$@\"\n" % (by, self.y))
        self.assertFalse(T.bin_live(w, T.sha(w)))

    def test_a_text_run_is_reused_and_checked(self):
        self.use(self.y)
        cmd = [self.y, "--seed", "6001", "--classes", "mage"]
        t = T.text_run("gap:" + json.dumps(cmd[1:]), cmd, "builtin")
        x = self.fake("x", 0.0, 10 ** 9)
        self.use(x)
        cmd = [x, "--seed", "6001", "--classes", "mage"]
        self.assertEqual(T.text_run("gap:" + json.dumps(cmd[1:]), cmd, "builtin"), t)   # the first ones are re-run and compared
        self.assertEqual(T.STORE.reuse_row(T.sha(x), T.sha(self.y), "mage@builtin/g3", "oracle")["checked"], 1)
        z = self.fake("z", 0.25, 6000)
        self.use(z)
        T.STORE.put_bid(T.sha(z), "mage@builtin/g3", "oracle", T.STORE.bid(T.sha(self.y), "mage@builtin/g3", "oracle"))   # a planted equal id
        cmd = [z, "--seed", "6001", "--classes", "mage"]
        with self.assertRaises(RuntimeError):
            T.text_run("gap:" + json.dumps(cmd[1:]), cmd, "builtin")

    def test_carry_over_needs_every_cell_equal(self):
        self.use(self.y)
        for c in ("knight", "thief"):
            T.REUSER.bid(T.sha(self.y), self.y, c + "@builtin/g3", "j")
        old = {"config": {"bin_sha": "aaaa", "bin": self.y, "cell_list": ["knight", "thief"]}, "stages": {"classes": {"knight": {}}}}
        x = self.fake("x", 0.0, 10 ** 9)
        self.use(x)
        lines = T.carry_over(old, "15", "bbbb", T.same_behaviour)
        self.assertIn("carried over", lines[0])
        self.assertEqual(T.SUMMARY["stages"], {"classes": {"knight": {}}})
        z = self.fake("z", 0.25, 2)
        self.use(z)
        T.SUMMARY["stages"] = {}
        lines = T.carry_over(old, "15", "cccc", T.same_behaviour)
        self.assertIn("NOTHING is carried over", lines[0])
        self.assertIn("knight@builtin/g3/j differs", lines[0])
        self.assertEqual(T.SUMMARY["stages"], {})


class GapSampleRule(unittest.TestCase):   # sim-plan-1130 S1a item 4; marth 11-30 on Q2: "Yes, cap. But if its looking bad get a map seed refresh"
    def setUp(self):
        self.saved = (T.CFG, T.log, dict(T.GAP_SAMPLE))
        T.CFG = dict(T.FULL)
        self.logs = []
        T.log = self.logs.append

    def tearDown(self):
        T.CFG, T.log = self.saved[:2]
        T.GAP_SAMPLE.clear(); T.GAP_SAMPLE.update(self.saved[2])

    @staticmethod
    def part(seed, gaps, fam="taunt"):
        return {"fights": [(seed, j, "nat", 50.0, 50.0 + g) for j, g in enumerate(gaps)], "sit": {"attack|%s|ranked|x" % fam: (1, 1.0)}, "gen": {}, "dec": 1}

    def test_the_three_readers(self):
        P = self.part
        one = T.gap_merge([P(1, [1.0])])
        self.assertTrue(any(w.startswith("(iii)") for w in T.gap_settled(one, one)))
        many = T.gap_merge([P(s, [1.0, 2.0, 3.0]) for s in range(6)])
        self.assertEqual(T.gap_settled(many, many), [])
        self.assertTrue(T.GAP_SAMPLE["tune_reader"])                               # marth 12-01 "Keep it precise" (review-s1a F7): reader (i) ON
        self.assertEqual(T.gap_settled(many, many, (3.0, 1.0)), [])               # clearly non-zero
        self.assertEqual(T.gap_settled(many, many, (0.9, 0.6)), [])               # inside +-1 U
        self.assertTrue(T.gap_settled(many, many, (1.5, 0.9))[0].startswith("(i)"))   # neither
        T.GAP_SAMPLE["tune_reader"] = False
        self.assertEqual(T.gap_settled(many, many, (1.5, 0.9)), [])               # the switch: decisions only
        other = T.gap_merge([P(s, [1.0, 2.0], "flee") for s in range(6)])
        self.assertTrue(T.gap_settled(many, other)[0].startswith("(ii)"))          # the top (a) families moved

    def test_looking_bad(self):
        P = self.part
        flat = T.gap_merge([P(s, [1.0, 2.0, 3.0, 2.0, 1.5]) for s in range(12)])
        spike = T.gap_merge([P(s, [1.0, 2.0, 3.0, 2.0, 1.5]) for s in range(11)] + [P(99, [400.0, 300.0, 1.0, 2.0, 1.0])])
        self.assertIsNone(T.gap_looks_bad(flat, ["(ii) x"], False))
        self.assertIn("high variance", T.gap_looks_bad(spike, ["(ii) x"], False))
        self.assertIsNone(T.gap_looks_bad(spike, [], False))                      # settled: never bad
        self.assertEqual(T.gap_looks_bad(flat, ["(i) x"], True), "still unsettled at the cap")

    def run_rule(self, per_cell):
        """per_cell: cell -> fn(seed) -> (final gaps, shipped gaps, family)."""
        asked = []

        def measure(tasks):
            asked.extend(tasks)
            out = {}
            for c, sd in tasks:
                fg, sg, fam = per_cell[c](sd)
                out[(c, sd)] = {"final": self.part(sd, fg, fam), "shipped": self.part(sd, sg, fam)}
            return out

        def tune_of(c, seeds, dat):
            df = [uo - ui for sd in seeds for _, _, _, ui, uo in dat[(c, sd)]["final"]["fights"]]
            ds = [uo - ui for sd in seeds for _, _, _, ui, uo in dat[(c, sd)]["shipped"]["fights"]]
            return T.mse([a - b for a, b in zip(df, ds)])
        res, _ = T.gap_sample(list(per_cell), measure, tune_of)
        return res, asked

    def test_a_settled_cell_stops_at_the_first_look_and_an_unsettled_one_never_passes_the_cap(self):
        import random
        T.GAP_SAMPLE["tune_reader"], T.GAP_SAMPLE["bad_sd_u"] = True, 1e9   # the machinery, driven by reader (i); no variance refresh
        settled = lambda sd: ([2.0, 3.0, 4.0, 3.0], [1.0, 2.0, 3.0, 2.0], "taunt")              # change +1.0 exactly: se 0, clearly non-zero
        rng = {}

        def noisy(sd):   # the tuning change is noise around +1.5: never clearly non-zero nor inside +-1 U
            r = rng.setdefault(sd, random.Random(sd))
            f = [10.0 + r.gauss(0, 3) for _ in range(4)]
            return f, [x - 1.5 + (40.0 if (sd + j) % 2 else -40.0) for j, x in enumerate(f)], "taunt"   # +1.5 with an se of ~3 U at 48 seeds: never settled
        res, asked = self.run_rule({("builtin", "knight"): settled, ("builtin", "mage"): noisy})
        k, m = res[("builtin", "knight")], res[("builtin", "mage")]
        self.assertEqual((len(k["seeds"]), k["settled"], k["refreshed"]), (12, True, []))
        self.assertEqual([lk["seeds"] for lk in m["looks"]], [12, 24, 36, 48, 60])      # grown to the cap, then ONE fresh block on top
        self.assertFalse(m["settled"])
        self.assertEqual(len(m["refreshed"]), T.GAP_SAMPLE["refreshes"])                  # unsettled at the cap: a refresh, then stop
        self.assertEqual(m["refreshed"][0], {"block": 6501, "seeds": 12, "after": 48, "why": "still unsettled at the cap"})
        self.assertEqual(m["seeds"], list(range(6001, 6049)) + list(range(6501, 6513)))   # marth 12-01: ADDED on top, nothing replaced (60)
        self.assertEqual(sorted(sd for c, sd in asked if c == ("builtin", "mage")), m["seeds"])   # every seed run is in the result
        self.assertTrue(any("UNSETTLED after the cap" in ln for ln in self.logs))

    def test_a_few_bad_places_get_a_refresh_before_the_cap(self):
        T.GAP_SAMPLE["tune_reader"] = True
        def spiky(sd):   # one map in the first block rules the variance; the fresh block is calm and settles
            if sd < 6500:
                g = [400.0, 1.0, 2.0, 1.0] if sd == 6003 else [1.0, 2.0, 1.5, 1.0]
                return g, [x - 1.3 + (5.0 if (sd + j) % 2 else -5.0) for j, x in enumerate(g)], "taunt"   # the change: +1.3, se ~0.7 at 12 seeds: unsettled
            return [2.0, 3.0, 2.5, 2.0], [1.0, 2.0, 1.5, 1.0], "taunt"
        res, asked = self.run_rule({("LoreRim", "archer"): spiky})
        a = res[("LoreRim", "archer")]
        self.assertEqual(len(a["refreshed"]), 1)
        self.assertIn("high variance", a["refreshed"][0]["why"])
        self.assertEqual(a["refreshed"][0]["after"], 12)                                  # refreshed at the first look, not grown
        self.assertTrue(a["settled"])
        self.assertEqual(a["seeds"], list(range(6001, 6013)) + list(range(6501, 6513)))   # the first 12 are KEPT and read with the fresh 12
        self.assertEqual(len(asked), 24)

    def test_a_fresh_block_never_settles_a_cell_on_its_own(self):   # marth 12-01 "Add fresh maps on top" (review-s1a F1)
        T.GAP_SAMPLE["tune_reader"] = True
        def first_bad(sd):   # the first block: change +1.5 under heavy noise (unsettled, high variance); the fresh block alone: +1.5 exactly (se 0: settled ALONE)
            if sd < 6500:
                g = [10.0 + (60.0 if (sd + j) % 2 else -60.0) for j in range(4)]
                return g, [x - 1.5 + (40.0 if (sd + j) % 3 else -80.0) for j, x in enumerate(g)], "taunt"
            return [3.0, 3.0, 3.0, 3.0], [1.5, 1.5, 1.5, 1.5], "taunt"
        res, asked = self.run_rule({("builtin", "mage"): first_bad})
        m = res[("builtin", "mage")]
        self.assertIn("high variance", m["refreshed"][0]["why"])
        self.assertEqual(m["refreshed"][0]["after"], 12)
        self.assertEqual([lk["seeds"] for lk in m["looks"]], [12, 24, 36, 48])           # read pooled: not settled at 24, grown to the cap
        self.assertFalse(m["settled"])
        self.assertEqual(m["seeds"], list(range(6001, 6037)) + list(range(6501, 6513)))   # the cap counts every seed run (refresh included until 60)
        self.assertEqual(len(asked), 48)

    def test_the_follow_stage_reads_the_same_rule(self):
        saved = (T.follow_oracle, T.final_curves, T.A)
        seen = []
        try:
            T.CFG = dict(T.FULL, follow_seeds=2, gap_max_seeds=4)
            T.A = types.SimpleNamespace(worlds=["builtin"], decisions="auto")
            T.final_curves = lambda *a, **k: []

            def orc(cls, base, seeds, hold=False):   # a gap of +0.5 +- 40 on the first block (on the search bar: unsettled), a calm +3 on the fresh one
                seen.append(list(seeds))
                return {"builtin": T.gap_merge([self.part(sd, [0.5 + (40.0 if (sd + j) % 2 else -40.0) for j in range(4)] if sd < 6500 else [3.0, 3.1, 2.9, 3.0]) for sd in seeds])}
            T.follow_oracle = orc
            st = {"cells": {}, "rows": {}, "kept": {}, "changed": []}
            T.follow_class("knight", [], st)
            cell = st["cells"]["knight"]
            self.assertEqual((cell["seed_list"], cell["seeds"], cell["settled"]), ([6001, 6002, 6501, 6502], 4, False))   # the fresh block ADDED, read pooled
            self.assertIn("high variance", cell["refreshed"][0]["why"])            # refreshed at the first look
            self.assertEqual((cell["refreshed"][0]["block"], cell["refreshed"][0]["after"]), (6501, 2))
            T.GAP_SAMPLE["bad_sd_u"] = 1e9                                          # without the variance test: grown to the cap, then refreshed
            del seen[:]
            st = {"cells": {}, "rows": {}, "kept": {}, "changed": []}
            T.follow_class("knight", [], st)
            cell = st["cells"]["knight"]
            self.assertEqual(cell["refreshed"][0], {"block": 6501, "seeds": 2, "after": 4, "why": "still unsettled at the cap", "gap": cell["refreshed"][0]["gap"]})
            self.assertEqual(cell["seed_list"], [6001, 6002, 6003, 6004, 6501, 6502])   # on top of the cap: 4 + 2
            self.assertEqual(max(len(x) for x in seen), 6)
        finally:
            T.follow_oracle, T.final_curves, T.A = saved


class OrderCarry(unittest.TestCase):   # sim-plan-1130 S1a item 5: the liveness screen is carried as ORDER only
    def setUp(self):
        import store as S
        self.d = tempfile.mkdtemp()
        self.saved = (T.STORE, T.REUSER, T.A, T.CFG, T.jmany)
        sim = os.path.join(self.d, "sim")
        open(sim, "w").write("x")
        T.A = types.SimpleNamespace(bin=sim, world="v2", builtin_worth=None)
        T.STORE = S.Store(":memory:")
        T.CFG = dict(T.FULL)
        self.bid = "b1"
        T.REUSER = types.SimpleNamespace(bid=lambda b, p, c, lv: self.bid)
        self.alive = {"k0", "k1"}   # knobs that move J
        self.probed = []

        self.fed = False

        def jmany(reqs):
            if self.fed and getattr(T.REUSE_SEEN, "srcs", None) is not None:
                T.REUSE_SEEN.srcs.add("ysrc")   # as the real jmany does for a row served by alias
            out = []
            for w, c, g, curves, sets, b, seeds in reqs:
                names = [cv.split(":")[1].split("=")[0] for cv in curves]
                self.probed += names
                out.append([(50.0 + sum(1.0 for n in names if n in self.alive), 0, 0)] * len(seeds))
            return out
        T.jmany = jmany
        self.kn = [("k%d" % i, "{c}:k%d={v}" % i, 1.0, [0.5, 2.0]) for i in range(40)]

    def tearDown(self):
        T.STORE, T.REUSER, T.A, T.CFG, T.jmany = self.saved

    def run_(self, base=()):
        del self.probed[:]
        live, dead, note = T.liveness("knight", self.kn, list(base), range(1, 7))
        return [n for _, n, *_ in live], [n for _, n, *_ in dead], note, set(self.probed)

    def test_first_round_probes_all_and_a_same_behaviour_round_skips_the_dead(self):
        live, dead, note, pr = self.run_()
        self.assertEqual((sorted(live), len(dead), len(pr)), (["k0", "k1"], 38, 40))
        live2, dead2, note2, pr2 = self.run_()
        self.assertEqual((live2, dead2), (live, dead))
        self.assertEqual(pr2, {"k0", "k1"})                       # the 38 dead knobs are not probed again
        self.assertIn("38 dead knob(s) carried", note2)
        live3, _, _, pr3 = self.run_(base=["melee:x=1"])            # another context (base table): every knob probed (CARRY sample 1.0)
        self.assertEqual(len(pr3 - {"x"}), 40)                 # (the base curve's own name is in every request)
        self.assertEqual(sorted(live3), ["k0", "k1"])

    def test_another_behaviour_probes_every_carried_dead_knob(self):   # coordinator 12-01 on review-s1a F5
        self.run_()
        self.bid = "b2"
        self.alive.add("k17")                                       # the change woke one knob of its mechanic
        live, dead, note, pr = self.run_()
        self.assertEqual(len(pr), 40)
        self.assertIn("k17", live)

    def test_a_knob_whose_definition_changed_is_probed_again(self):   # review-s1a F4: same id, same base, another range
        self.run_()
        self.alive.add("k5")                                         # alive only at its new outer value
        self.kn[5] = ("k5", "{c}:k5={v}", 1.0, [0.1, 9.0])
        live, dead, note, pr = self.run_()
        self.assertEqual(len(pr), 40)
        self.assertIn("k5", live)

    def test_a_carry_fed_by_another_binary_is_never_same(self):     # review-s1a F3
        self.fed = True
        self.run_()
        self.assertEqual(T.STORE.carry("knight")[0][2]["fed_by"], ["ysrc"])
        self.fed = False
        live, dead, note, pr = self.run_()
        self.assertEqual(len(pr), 40)                               # not trusted as "same": every knob probed, on this binary's own rows
        live, dead, note, pr = self.run_()
        self.assertEqual(pr, {"k0", "k1"})                           # now carried from its own measurement


FAKE_SERVE = """#!/usr/bin/env python3
import sys
def job(args):   # what the simulator prints for one run: a stderr line first (sim.cpp ENV SKIPPED), then the text
    return ("ENV SKIPPED 1 anomalous place(s): /x/a.mfoenv (largest walk component under 250000 square units)\\n",
            "RUN %%s\\nROW 1 2 3\\n" %% " ".join(args), 3 if "--fail" in args else 0)
if len(sys.argv) > 1 and sys.argv[1] == "--serve":
    for line in sys.stdin:
        err, out, rc = job(line.rstrip("\\n").split("\\t"))
        sys.stdout.write(err + out + "@@END %%d\\n" %% rc); sys.stdout.flush()
else:
    err, out, rc = job(sys.argv[1:])
    sys.stderr.write(err); sys.stdout.write(out); sys.exit(rc)
"""


class TextOnWorkers(unittest.TestCase):   # sim-plan-1130 S1a item 6: a text run on a `sim --serve` worker stores what the direct run stores
    def setUp(self):
        import store as S
        self.S = S
        self.d = tempfile.mkdtemp()
        self.saved = (T.STORE, T.REUSER, T.A, T.WORKERS.copy())
        T.REUSER = None
        self.sim = os.path.join(self.d, "sim")
        open(self.sim, "w").write(FAKE_SERVE % {})
        os.chmod(self.sim, 0o755)

    def tearDown(self):
        for q in T.WORKERS.values():
            while not q.empty():
                w = q.get_nowait()
                w.stdin.close()
                w.stdout.close()
                w.wait()
        T.WORKERS.clear()
        T.WORKERS.update(self.saved[3])
        T.STORE, T.REUSER, T.A = self.saved[:3]

    def run_text(self, no_worker, args):
        T.A = types.SimpleNamespace(bin=self.sim, world="v2", builtin_worth=None, no_worker=no_worker, out=self.d, store_only=False, worlds=["builtin"])
        T.STORE = self.S.Store(":memory:")
        return T.text_run("card:x", [self.sim, "--no-json"] + args)

    def test_worker_text_equals_the_direct_runs_stdout(self):
        direct = self.run_text(True, ["--seed", "1"])
        worker = self.run_text(False, ["--seed", "1"])
        self.assertEqual(worker, direct)
        self.assertNotIn("ENV SKIPPED", worker)
        self.assertEqual(len(T.WORKERS[self.sim].queue), 1)   # the worker went back to its queue for the next job

    def test_a_failed_worker_job_raises_and_is_never_stored(self):
        with self.assertRaises(RuntimeError) as e:
            self.run_text(False, ["--fail"])
        self.assertIn("exit 3", str(e.exception))
        self.assertEqual(T.STORE.text(self.S.norm_text_key("card:x") + "#" + T.ident(None, self.sim)), None)

    def test_only_a_whole_listed_line_is_dropped(self):
        self.assertEqual(T.worker_stdout("A\nENV SKIPPED 2 anomalous place(s): p (q)\nB\n"), "A\nB\n")
        self.assertEqual(T.worker_stdout("A ENV SKIPPED 2 anomalous place(s): p\n"), "A ENV SKIPPED 2 anomalous place(s): p\n")


def fnv_held(i):   # the simulator's own split (Env.h EnvHeldOut), for building an index with a known number of held-out places
    h = 2166136261
    for ch in i.encode():
        h = ((h ^ ch) * 16777619) & 0xFFFFFFFF
    return (h >> 5) % 4 == 0


class TrainWorld(unittest.TestCase):   # train-world plan S1 (card 1dfcuabd3kc): --train-world <list> makes a specialized round
    def setUp(self):
        self.saved = (T.A, T.CFG, T.CACHE_DIR, os.environ.get("MFO_ENV_CACHE"), dict(T.WORTH_FINAL), T.play_metrics, T.measure_worth, T.jmany, T.text_run,
                      T.final_curves, T.final_sets, dict(T.SUMMARY["stages"]))
        d = self.d = tempfile.mkdtemp()
        T.CACHE_DIR = d + "/"
        os.environ["MFO_ENV_CACHE"] = d
        open(os.path.join(d, "LoreRim.sim.json"), "w").write('{"spells":[{"archetype":3,"placedSchema":2}]}')
        open(os.path.join(d, "LoreRim.combatmods.json"), "w").write("{}")
        open(os.path.join(d, "potworth-LoreRim.txt"), "w").write("table")
        ids = ["place%d" % i for i in range(40)]
        held, train = [i for i in ids if fnv_held(i)], [i for i in ids if not fnv_held(i)]
        self.index({"LoreRim": train[:9] + held[:6], "Tuxborn": train[:11] + held[:4], "OnlyTrain": train[:5], "OnlyHeld": held[:3]})
        T.A = types.SimpleNamespace(bin=os.path.join(d, "sim"), out=d, builtin_worth=None, loot_places="", world="v4", train_world="LoreRim", worlds=["LoreRim"],
                                    stages=T.SPEC_STAGES, loot_world="episodes", followup=False, jobs=1, decisions="auto")
        open(T.A.bin, "w").write("#!/bin/sh\necho out\n")
        os.chmod(T.A.bin, 0o755)
        T.CFG = dict(T.SMOKE)
        T.WORTH_FINAL.clear()

    def tearDown(self):
        (T.A, T.CFG, T.CACHE_DIR, env, wf, T.play_metrics, T.measure_worth, T.jmany, T.text_run, T.final_curves, T.final_sets, st) = self.saved
        os.environ.pop("MFO_ENV_CACHE")
        if env is not None:
            os.environ["MFO_ENV_CACHE"] = env
        T.WORTH_FINAL.clear(); T.WORTH_FINAL.update(wf)
        T.SUMMARY["stages"].clear(); T.SUMMARY["stages"].update(st)
        T._ENV_IDENT.clear()

    def index(self, sets):
        json.dump({"formatVersion": 1, "sets": {k: {"envs": [{"id": i, "file": "%s/%s.mfoenv" % (k, i), "class": "x"} for i in v], "heldout": []} for k, v in sets.items()}},
                  open(os.path.join(self.d, "index.json"), "w"))

    def test_the_default_is_builtin_and_the_world_flags_are_unchanged(self):
        self.assertEqual(T.TW(), "LoreRim")
        T.A = types.SimpleNamespace()
        self.assertEqual(T.TW(), "builtin")                      # an A without the argument (an older caller, every older test) is generalized
        self.assertEqual(T.world_flags("v4", ""), ["--ship", "legacy", "--world", "v4"] + T.V4_TRAIN)
        self.assertEqual(T.world_flags("v4", "", "all"), T.world_flags("v4", ""))
        self.assertEqual(T.world_flags("v4", "--books lab", "LoreRim"), ["--ship", "legacy", "--world", "v4", "--env-set", "LoreRim", "--env-hold", "train", "--books", "field", "--books", "lab"])
        self.assertEqual(T.world_flags("v3", "", "LoreRim"), ["--ship", "legacy", "--world", "v3"])   # the plane has no places
        self.assertEqual(T.SPEC_STAGES.split(","), [x for x in T.DEFAULT_STAGES.split(",") if x not in ("logistics", "loot")])
        self.assertEqual(set(T.FOLLOWUP_STAGES.split(",")) - set(T.SPEC_STAGES.split(",")), {"loot"})   # the follow-up round's default is covered too

    def test_worth_path_builtin_list_and_the_recalib_override(self):
        T.A.builtin_worth = None
        self.assertIsNone(T.worth_path("builtin"))
        T.A.builtin_worth = "/x/potworth-builtin.txt"
        self.assertEqual(T.worth_path("builtin"), "/x/potworth-builtin.txt")
        self.assertEqual(T.worth_path("LoreRim"), os.path.join(self.d, "potworth-LoreRim.txt"))
        T.WORTH_FINAL["LoreRim"] = os.path.join(self.d, "potworth-LoreRim-final.txt")
        self.assertEqual(T.worth_path("LoreRim"), os.path.join(self.d, "potworth-LoreRim-final.txt"))
        self.assertEqual(T.worth_path("Tuxborn"), os.path.join(self.d, "potworth-Tuxborn.txt"))

    def test_sim_cmd_of_the_train_world_carries_the_list_and_its_table(self):
        cmd = T.sim_cmd(T.TW(), "knight", "g3", [], None, None)
        self.assertEqual(cmd[cmd.index("--list") + 1], os.path.join(self.d, "LoreRim.sim.json"))
        self.assertEqual(cmd[cmd.index("--potion-worth") + 1], os.path.join(self.d, "potworth-LoreRim.txt"))
        k0 = T.key_of(T.TW(), "knight", "g3", [], None, None)
        fin = os.path.join(self.d, "potworth-LoreRim-final.txt")
        open(fin, "w").write("another table")
        T.WORTH_FINAL["LoreRim"] = fin
        cmd = T.sim_cmd(T.TW(), "knight", "g3", [], None, None)
        self.assertEqual(cmd[cmd.index("--potion-worth") + 1], fin)
        self.assertNotEqual(T.key_of(T.TW(), "knight", "g3", [], None, None), k0)   # ident hashes the table: the confirm runs have their own keys
        self.assertNotIn("--list", T.sim_cmd("builtin", "epi:knight", "g3", [], None, None))   # the loot world stays built-in until S4

    def test_liveness_is_keyed_in_the_train_worlds_scope(self):   # plan trap 3.1: a list screen keyed in the built-in scope could be served a built-in one
        self.assertEqual(T.liveness_scope("knight"), "knight@LoreRim/g3")
        c_list = T.liveness_ctx("knight", [], range(1, 3))
        T.A.train_world = "builtin"
        self.assertEqual(T.liveness_scope("knight"), "knight@builtin/g3")
        self.assertNotEqual(T.liveness_ctx("knight", [], range(1, 3)), c_list)

    def refused(self, why, **kw):
        a = types.SimpleNamespace(**dict(vars(T.A), **kw))
        with self.assertRaises(SystemExit) as e:
            T.check_train_world(a)
        self.assertIn(why, str(e.exception))

    def test_the_start_refusals(self):
        T.check_train_world(T.A)                                                       # LoreRim alone, the specialized stages, v4 with 9 + 6 places: runs
        T.check_train_world(types.SimpleNamespace(**dict(vars(T.A), train_world="Tuxborn", worlds=["Tuxborn"])))   # 4 held-out places are enough
        self.refused("is not in --worlds", worlds=["Tuxborn"])
        self.refused("slice S3", worlds=["builtin", "LoreRim"])
        self.refused("slice S3", worlds=["LoreRim", "Tuxborn"])
        for st in ("logistics", "loot"):
            self.refused("slice S4", stages="prep,classes,%s,summary" % st)
        self.refused("--loot-world stops", loot_world="stops")
        self.refused("0 hash-held-out", train_world="OnlyTrain", worlds=["OnlyTrain"])
        self.refused("0 train place", train_world="OnlyHeld", worlds=["OnlyHeld"])
        self.refused("not in the library", train_world="NoSet", worlds=["NoSet"])
        T.check_train_world(types.SimpleNamespace(**dict(vars(T.A), train_world="NoSet", worlds=["NoSet"], world="v3")))   # the plane reads no places
        T.check_train_world(types.SimpleNamespace(**dict(vars(T.A), train_world="builtin", worlds=["builtin", "LoreRim"], stages=T.DEFAULT_STAGES, loot_world="stops")))   # generalized: nothing
        keep = dict(T.SPEC_RULE)
        try:
            T.SPEC_RULE["accept"] = "fence"
            self.refused("slice S3")
        finally:
            T.SPEC_RULE.clear(); T.SPEC_RULE.update(keep)

    def test_a_resume_across_a_train_world_change_is_refused(self):
        p = os.path.join(self.d, "summary.json")
        json.dump({"config": {"worlds": ["builtin", "LoreRim"]}}, open(p, "w"))       # an older summary: no train_world = built-in
        self.refused("trained on builtin")
        T.check_train_world(types.SimpleNamespace(**dict(vars(T.A), train_world="builtin", worlds=["builtin", "LoreRim"])))   # same world: resumes
        json.dump({"config": {"train_world": "LoreRim"}}, open(p, "w"))
        T.check_train_world(T.A)
        self.refused("trained on LoreRim", train_world="builtin", worlds=["builtin", "LoreRim"])   # nor the other way
        self.refused("trained on LoreRim", train_world="Tuxborn", worlds=["Tuxborn"])
        open(p, "w").write('{"config": {"train_wo')                                    # cut off by a kill: nothing to carry, no refusal
        T.check_train_world(T.A)

    def bands(self, v):   # a play_metrics read in which every band of the knight's card has value v
        return {T.SCHEMA_RAW.get(m, m): (v, 0.0) for m, lo, hi, ln in T.load_cards()["knight"]["bands"]}

    def test_the_card_gates_on_the_list_and_reports_the_builtin_world(self):   # marth D1 = D
        seen = []
        def pm(cls, curves, sets=None, world="builtin"):
            seen.append(world)
            return self.bands(1.0) if world == "LoreRim" else self.bands(-1e9 if curves == ["b"] else 1.0)   # the built-in world: far out of every band
        T.play_metrics = pm
        g = T.card_potion_gate("knight", ["a"], ["b"])
        self.assertEqual(sorted(set(seen)), ["LoreRim", "builtin"])
        self.assertTrue(g["ok"])                                                       # the gate is the list's ...
        self.assertEqual(g["world"], "LoreRim")
        self.assertFalse(g["builtin_report"]["holds"])                                 # ... the built-in reading fails and is only reported
        split = {"buffLo%": (0.0, 0.0), "buffHi%": (0.0, 0.0), "btype.open%": (50.0, 0.0)}   # --followup reads need the per-type buff split
        T.play_metrics = lambda cls, curves, sets=None, world="builtin": dict(self.bands(1.0), **split)
        T.A.followup = True                                                            # --followup: the built-in world needs the round's own table
        T.A.builtin_worth = os.path.join(self.d, "potworth-builtin.txt")
        g = T.card_potion_gate("knight", ["a"], ["b"])                                 # missing: reported, never a refusal
        self.assertTrue(g["ok"] and "missing" in g["builtin_report"]["error"] and "holds" not in g["builtin_report"])
        open(T.A.builtin_worth, "w").write("table")                                    # present, but no .inputs stamp naming this binary: stale
        g = T.card_potion_gate("knight", ["a"], ["b"])
        self.assertTrue(g["ok"] and "another binary" in g["builtin_report"]["error"])
        json.dump(["bin:" + T.sha(T.A.bin)], open(T.A.builtin_worth + ".inputs", "w"))   # stamped: measured
        self.assertIn("holds", T.card_potion_gate("knight", ["a"], ["b"])["builtin_report"])
        def boom(cls, curves, sets=None, world="builtin"):                             # review F1 of d6a8cef2: a read's own failure is never swallowed
            if world == "builtin":
                raise RuntimeError("REUSE POISONED: this run STOPS")
            return dict(self.bands(1.0), **split)
        T.play_metrics = boom
        with self.assertRaises(RuntimeError) as e:
            T.card_potion_gate("knight", ["a"], ["b"])
        self.assertIn("REUSE POISONED", str(e.exception))
        def crash(cls, curves, sets=None, world="builtin"):                            # nor a SystemExit raised past check_world
            if world == "builtin":
                raise SystemExit("simulator crashed")
            return dict(self.bands(1.0), **split)
        T.play_metrics = crash
        with self.assertRaises(SystemExit):
            T.card_potion_gate("knight", ["a"], ["b"])

    def test_a_list_card_read_with_no_sample_fails_closed(self):
        T.play_metrics = lambda cls, curves, sets=None, world="builtin": {}
        with self.assertRaises(RuntimeError) as e:
            T.card_potion_gate("knight", ["a"], ["b"])
        self.assertIn("never a pass", str(e.exception))
        T.A.train_world = "builtin"
        T.play_metrics = lambda cls, curves, sets=None: {}
        self.assertIn("card", T.card_potion_gate("knight", ["a"], ["b"]))           # generalized: as before (no sample = no verdict, no error)

    def test_prep_prices_the_train_world_with_the_built_in_seed_count(self):
        got = []
        T.measure_worth = lambda tab, world, seeds, curves=(): got.append((os.path.basename(tab), world, seeds))
        T.text_run = lambda *a, **k: "T2 mercenary x light\nT2 warrior x heavy\nT2 archer x light\nT2 thief x light\n"
        T.A.worlds = ["LoreRim", "Tuxborn"]   # (a two-list specialized round is refused at start; here only the seed count per world is read)
        open(os.path.join(self.d, "Tuxborn.sim.json"), "w").write('{"placedSchema":2}')
        open(os.path.join(self.d, "Tuxborn.combatmods.json"), "w").write("{}")
        open(os.path.join(self.d, "potworth-Tuxborn.txt"), "w").write("t")
        T.A.builtin_worth = "/x/pw.txt"   # PotionWorth.h need not be calibrated for this read
        T.stage_prep()
        self.assertEqual(got, [("potworth-LoreRim.txt", "LoreRim", T.CFG["calib_seeds"]), ("potworth-Tuxborn.txt", "Tuxborn", T.CFG["list_calib_seeds"])])

    def test_recalib_swaps_the_list_table_in_and_always_out(self):
        T.final_curves = lambda with_withheld=False: ["knight:x.y.w=2"]
        T.final_sets = lambda: None
        measured, during = [], []
        T.measure_worth = lambda tab, world, seeds, curves=(): measured.append((os.path.basename(tab), world, seeds, list(curves)))
        def jm(reqs):
            during.append((T.worth_path("LoreRim"), [r[0] for r in reqs]))
            return [[(1.0, 0, 0)] * T.CFG["confirm"], [(1.0, 0, 0)] * T.CFG["confirm"]]
        T.jmany = jm
        T.stage_recalib()
        fin = os.path.join(self.d, "potworth-LoreRim-final.txt")
        self.assertEqual(measured, [("potworth-LoreRim-final.txt", "LoreRim", T.CFG["calib_seeds"], ["knight:x.y.w=2"])])
        self.assertEqual(during, [(fin, ["LoreRim", "LoreRim"])])                     # the confirm runs play the list with the new table
        self.assertEqual(T.SUMMARY["stages"]["recalib"]["table"], fin)
        self.assertEqual(T.WORTH_FINAL, {})                                            # ... and it is out again
        T.jmany = lambda reqs: (_ for _ in ()).throw(RuntimeError("the simulator failed"))
        with self.assertRaises(RuntimeError):
            T.stage_recalib()
        self.assertEqual(T.WORTH_FINAL, {})                                            # even when a confirm run fails (plan trap: the restore is in a finally)

    def test_the_remaining_builtin_literals_are_pinned(self):
        """Every "builtin" literal of tune_driver.py, per top-level function (train-world plan 3.2). A train site added later with a literal
        "builtin" (instead of TW()) fails here: move it to TW(), or add it below with the reason it is not a train site."""
        import ast
        import collections
        tree = ast.parse(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "tune_driver.py")).read())
        got = collections.Counter()
        for top in tree.body:
            for n in ast.walk(top):
                if isinstance(n, ast.Constant) and n.value == "builtin":
                    got[top.name if isinstance(top, (ast.FunctionDef, ast.ClassDef)) else "<module>"] += 1
        self.assertEqual(dict(got), {
            "<module>": 1,            # SPEC_RULE card_report: the built-in reading of D1 = D
            "TW": 1, "card_world": 1, "card_potion_gate": 1, "check_train_world": 3, "render_md": 1, "main": 5,   # the default / "is it generalized?" tests
            "worth_path": 1, "ident": 1, "check_world": 1, "world_args": 1, "run_worker": 1, "measure_worth": 1,   # what the built-in world IS (3.2)
            "witness_cmds": 1,        # a bare scope is a store row from before scopes: a built-in run (3.2)
            "play_metrics": 2,        # its default world and the old text key (the card world is passed in)
            "search_class": 1,        # the informational metrics1 read keeps its old key on the built-in card world
            "stage_prep": 5,          # the built-in table branch, and the built-in table the card report needs under --followup
            "stage_gap": 3,           # all_followers_gap: a built-in report, skipped when builtin is not a world (3.2)
            "stage_spells": 2,        # the lists, else builtin
            "stage_logistics": 2, "loot_judge": 5, "stage_loot": 2, "loot_report": 1, "loot_values": 1, "shared_search": 1,   # the loot world, built-in until S4 (3.2)
            "stage_recalib": 3,       # the built-in branch, untouched (3.3)
            "own_meter": 1,           # the built-in world has no combatmods.json (stage_posturecheck)
            "same_behaviour": 1,      # reads old summaries (3.2)
        })

class LiveTable(unittest.TestCase):   # CA-1: live/table.py, the record of what ships and the base a delta is applied onto
    def setUp(self):
        self.d = tempfile.mkdtemp()
        self.src = os.path.join(self.d, "MFO_Tuning")
        os.makedirs(self.src)
        files = {"melee.txt": "# MFO tuning: melee\nmelee:0.9.w=0.35\n0.3.w=0.5\n", "mage-off.txt": "# header only\n",
                 "potions.txt": "# THIS FILE: worth\n# values: generated by the coordinator\nworth.ratioCap=4.0\nworth.pressureFull=2.0\n",
                 "shared.txt": "# shared\n", "looting.txt": "# looting\n"}
        for n, t in files.items():
            open(os.path.join(self.src, n), "w").write(t)
        self.path = os.path.join(self.d, "live", "table.json")

    def test_seed_apply_drop_round_trip(self):
        t = L.seed(self.path, self.src)
        self.assertEqual(L.specs(t), ["melee:0.3.w=0.5", "melee:0.9.w=0.35", "worth.pressureFull=2.0", "worth.ratioCap=4.0"])
        s0 = L.sha(t)
        self.assertEqual(L.combat_args(t), (["melee:0.3.w=0.5", "melee:0.9.w=0.35"], "worth.pressureFull=2.0,worth.ratioCap=4.0"))
        t1 = L.apply(self.path, "worth", "worth@r1", ["worth.ratioCap=3.0", "worth.hurtWeight=1.33"], s0, {"out": "r1"})
        self.assertEqual(L.combat_args(t1)[1], "worth.hurtWeight=1.33,worth.pressureFull=2.0,worth.ratioCap=3.0")
        self.assertNotEqual(L.sha(t1), s0)
        self.assertEqual(t1["history"][-1]["replaced"], [{"knob": "worth.ratioCap", "old": [r for r in t["rows"] if r["knob"] == "worth.ratioCap"][0]},
                                                        {"knob": "worth.hurtWeight", "old": None}])
        with self.assertRaises(L.Refused):
            L.drop(self.path, "seed")                                   # only the newest, and never the seed
        t2 = L.drop(self.path, "worth@r1")
        self.assertEqual((L.sha(t2), L.specs(t2)), (s0, L.specs(t)))
        t3 = L.apply(self.path, "revalidate", "revalidate@r0", [], s0, {})   # an empty delta is recorded, the values do not move
        self.assertEqual((L.sha(t3), t3["history"][-1]["round"]), (s0, "revalidate"))
        with self.assertRaises(L.Refused):
            L.apply(self.path, "revalidate", "revalidate@r0", [], s0, {})   # one id once
        with self.assertRaises(L.Refused):
            L.seed(self.path, self.src)                                     # a seed never silently replaces the record

    def test_a_stale_base_is_refused_and_nothing_written(self):
        s0 = L.sha(L.seed(self.path, self.src))
        L.apply(self.path, "worth", "worth@a", ["worth.ratioCap=3.0"], s0, {})
        before = open(self.path).read()
        with self.assertRaises(L.Refused) as e:
            L.apply(self.path, "loot", "loot@b", ["loot.gold=0.5"], s0, {})   # gated on the table before worth@a shipped
        self.assertIn("another round shipped meanwhile", str(e.exception))
        self.assertEqual(open(self.path).read(), before)

    def test_specs_with_shell_metacharacters_or_no_game_file_are_refused(self):
        s0 = L.sha(L.seed(self.path, self.src))
        for bad in ("worth.ratioCap=4;rm -rf x", "worth.ratioCap=$(x)", "melee:0.9.w=0.3 --list y", "worth.ratioCap=abc", "util.removed=2", "kit.countLo=1",
                    "Melee:0.9.w=0.3", "worth.ratioCap=1`x`", "worth.ratio$(x)Cap=4", "t.mo;mentum=1", "t.momentum =1"):
            with self.assertRaises(L.Refused, msg=bad):
                L.apply(self.path, "x", "x@" + bad, [bad], s0, {})
        with self.assertRaises(L.Refused):
            L.apply(self.path, "x", "x@dup", ["worth.ratioCap=1", "worth.ratioCap=2"], s0, {})

    def test_the_seed_refuses_what_the_game_would_not_apply_as_written(self):
        for name, text in (("melee.txt", "mage:0.9.w=0.3\n"), ("potions.txt", "loot.gold=1\n"), ("shared.txt", "t.momentum=1,t.momentum=2\n")):
            d = tempfile.mkdtemp()
            open(os.path.join(d, name), "w").write(text)
            with self.assertRaises(L.Refused, msg=name):
                L.parse_dir(d)
        d = tempfile.mkdtemp()
        open(os.path.join(d, "shared.txt"), "w").write("--set t.momentum = 1.1, sw.live=0.5  # a comment\n")
        self.assertEqual(L.parse_dir(d), {"t.momentum": "1.1", "sw.live": "0.5"})

    def test_one_classifier_of_the_loot_side(self):
        self.assertTrue(all(L.is_loot_side(k) for k in ("loot.gold", "worth.buffTypeWeightShare", "worth.buffRankResist")))
        self.assertFalse(any(L.is_loot_side(k) for k in ("worth.ratioCap", "t.momentum", "melee:0.9.w")))
        self.assertEqual(set(L.LOOT_WORTH), {k for k in T.WORTH_NOT_SEARCHED if "no fight reads it" in T.WORTH_NOT_SEARCHED[k]})   # the same 8 rows the driver names
        t = L.empty()
        t["rows"] = [{"knob": k, "value": v, "file": L.file_of(k)} for k, v in (("loot.gold", "0.5"), ("worth.buffRankResist", "2"), ("worth.ratioCap", "3"), ("melee:0.9.w", "0.4"))]
        self.assertEqual(L.combat_args(t), (["melee:0.9.w=0.4"], "worth.ratioCap=3"))
        self.assertEqual(L.loot_sets(t), "loot.gold=0.5,worth.buffRankResist=2")

    def test_write_files_every_file_headers_and_read_back(self):
        t = L.seed(self.path, self.src)
        dest = os.path.join(self.d, "out")
        man = L.write_files(t, dest, self.src)
        self.assertEqual(sorted(man["files"]), ["looting", "mage-off", "melee", "potions", "shared"])   # no town.txt in this header source: none written
        self.assertEqual(man["files"]["mage-off"], [])                     # a header-only file: an older one never survives
        pot = open(os.path.join(dest, "potions.txt")).read()
        self.assertTrue(pot.startswith("# THIS FILE: worth\n"))
        self.assertNotIn("generated by the coordinator", pot)
        self.assertIn("from the live table %s" % L.sha(t), pot)
        self.assertEqual(L.parse_dir(dest), {r["knob"]: r["value"] for r in t["rows"]})   # what is written seeds back to the same table

    REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
    SHIPPED = os.path.join(REPO, "out", "SKSE", "Plugins", "MFO_Tuning")

    def dll_files(self):
        """{file name: kind} of the DLL's own list: native/iaus/TuningFile.cpp BuildFileList (its fixed push_backs, the class rows from
        native/classes/ClassTable.cpp's slugs, kOff) -- read from the source, never restated (review F1 of 49baf7d5)."""
        src = open(os.path.join(self.REPO, "native", "iaus", "TuningFile.cpp")).read()
        body = src[src.index("void BuildFileList()"):]
        body = body[:body.index("\n        }\n")]
        out = {n: k for n, k in re.findall(r'push_back\(\{ "([a-z-]+)", Kind::(\w+)', body)}
        off = re.search(r"kOff\[\] = \{([^}]*)\}", body).group(1)
        self.assertIn("Classes::Get", body)
        for n in re.findall(r'"([a-z-]+)"', off):
            out[n] = "Class"
        slugs = re.findall(r'Mk\(Id::\w+,\s*"([a-z-]+)"', open(os.path.join(self.REPO, "native", "classes", "ClassTable.cpp")).read())
        rows = int(re.search(r"kClassRows = (\d+)", open(os.path.join(self.REPO, "native", "iaus", "ClassCurves.h")).read()).group(1))
        self.assertEqual(len(slugs), rows)
        for n in slugs:
            out[n] = "Class"
        return out

    def test_the_file_kinds_are_the_dlls_and_the_real_shipped_folder_round_trips(self):   # review F1 + F13(b)
        dll = self.dll_files()
        self.assertEqual({n: k for n, k in dll.items() if k != "Class"}, L.FIXED_FILES)   # every non-class kind, by name, is the DLL's
        self.assertTrue(all(L.SLUG_RE.match(n) and n not in L.FIXED_FILES for n, k in dll.items() if k == "Class"))
        shipped = sorted(f[:-4] for f in os.listdir(self.SHIPPED) if f.endswith(".txt"))
        self.assertEqual(shipped, sorted(dll))                                              # main ships exactly the DLL's files
        t = L.seed(self.path, self.SHIPPED)
        for r in t["rows"]:
            self.assertEqual(r["file"], L.file_of(r["knob"]))
            self.assertEqual(dll[r["file"]] == "Class", ":" in r["knob"], r["knob"])
        self.assertEqual([r for r in t["rows"] if r["file"] == "town"], [])               # review R1 of bb72865a: town is never held
        self.assertEqual(L.sha(t), L.sha(L.load(self.path)))
        self.assertIn("town", t["history"][0]["evidence"]["not_held"])
        curves, sets = L.combat_args(t)
        self.assertFalse([c for c in curves if c.startswith("town")] or "town." in (sets or "") or "town." in (L.loot_sets(t) or ""))   # never in the sim
        dest = os.path.join(self.d, "written")
        man = L.write_files(t, dest, self.SHIPPED)
        self.assertEqual(sorted(man["files"]), sorted(dll))
        for n in dll:   # every DLL file's value lines come back as the game reads them
            self.assertEqual(sorted(x[:2] for x in L.parse_file(os.path.join(dest, n + ".txt"), n)),
                             sorted(x[:2] for x in L.parse_file(os.path.join(self.SHIPPED, n + ".txt"), n)), n)
        self.assertEqual(open(os.path.join(dest, "town.txt")).read(), open(os.path.join(self.SHIPPED, "town.txt")).read())   # byte for byte

    def test_town_is_never_held_and_the_written_town_txt_is_the_shipped_one_verbatim(self):   # review R1 of bb72865a
        town = "# town header\r\n# values: shipped\n\n# -- section --\ntown.crowdPenalty=1.5\ntown.sellCap=4.0       # T3\n"
        open(os.path.join(self.src, "town.txt"), "wb").write(town.encode())
        t = L.seed(self.path, self.src)
        self.assertEqual([r for r in t["rows"] if r["file"] == "town" or r["knob"].startswith("town.")], [])
        dest = os.path.join(self.d, "w")
        L.write_files(t, dest, self.src)
        self.assertEqual(open(os.path.join(dest, "town.txt"), "rb").read(), town.encode())
        newer = town.replace("1.5", "2.0") + "town.maxStops=3\n"                        # main edits town.txt later: the next write carries it
        open(os.path.join(self.src, "town.txt"), "wb").write(newer.encode())
        t = L.apply(self.path, "x", "x@1", ["worth.ratioCap=3"], L.sha(t), {})
        L.write_files(t, dest, self.src)
        self.assertEqual(open(os.path.join(dest, "town.txt"), "rb").read(), newer.encode())
        self.assertNotIn("town.", open(os.path.join(dest, "potions.txt")).read())
        with self.assertRaises(L.Refused):
            L.apply(self.path, "y", "y@1", ["town.sellCap=3.5"], L.sha(t), {})          # no round owns a town value
        bad = L.load(self.path)
        bad["rows"].append({"knob": "town.sellCap", "value": "3", "file": "town"})
        L._write(self.path, bad)
        with self.assertRaises(L.Refused):                                              # an older table that holds town rows is refused, not reverted
            L.load(self.path)

    def test_the_real_shipped_town_txt_is_copied_even_after_it_changes(self):
        shipped = os.path.join(self.d, "shipped")
        shutil.copytree(self.SHIPPED, shipped)
        t = L.seed(self.path, shipped)
        self.assertEqual([r for r in t["rows"] if r["file"] == "town"], [])
        open(os.path.join(shipped, "town.txt"), "a").write("town.newRow=7   # a later slice\n")
        dest = os.path.join(self.d, "w2")
        L.write_files(t, dest, shipped)
        self.assertEqual(open(os.path.join(dest, "town.txt"), "rb").read(), open(os.path.join(shipped, "town.txt"), "rb").read())
        self.assertIn("town.newRow=7", open(os.path.join(dest, "town.txt")).read())

    def test_files_are_verified_before_the_table_is_saved_and_a_late_write_failure_says_so(self):   # review R2 of bb72865a
        t = L.seed(self.path, self.src)
        before = open(self.path).read()
        dest = os.path.join(self.d, "dest")
        orig = L.write_files
        def boom_first(t_, d, h=None):
            raise L.Refused("a template line that is not one spec")
        L.write_files = boom_first
        try:
            with self.assertRaises(L.Refused):
                L.apply(self.path, "x", "x@1", ["worth.ratioCap=3"], L.sha(t), {}, dest=dest, headers=self.src)
        finally:
            L.write_files = orig
        self.assertEqual(open(self.path).read(), before)                               # the table did not move
        calls = []
        def boom_second(t_, d, h=None):
            calls.append(d)
            if len(calls) == 2:
                raise OSError("disk full")
            return orig(t_, d, h)
        L.write_files = boom_second
        try:
            with self.assertRaises(L.FilesNotWritten) as cm:
                L.apply(self.path, "x", "x@1", ["worth.ratioCap=3"], L.sha(t), {}, dest=dest, headers=self.src)
        finally:
            L.write_files = orig
        self.assertNotIsInstance(cm.exception, L.Refused)
        self.assertIn("table applied", str(cm.exception))
        self.assertIn("NOT written", str(cm.exception))
        self.assertEqual([h["id"] for h in L.load(self.path)["history"]], ["seed", "x@1"])   # the table did move
        self.assertEqual([f for f in os.listdir(os.path.dirname(self.path)) if f.startswith(".stage-")], [])

    def _dir(self, files):
        d = tempfile.mkdtemp(dir=self.d)
        for n, txt in files.items():
            open(os.path.join(d, n), "w").write(txt)
        return d

    def test_stale_files_are_removed_and_drop_and_remove_rewrite_the_folder(self):   # review F10
        t = L.seed(self.path, self.src)
        dest = os.path.join(self.d, "dest")
        os.makedirs(dest)
        open(os.path.join(dest, "notes.txt"), "w").write("x\n")
        t0 = L.apply(self.path, "old", "old@1", ["old-class:0.9.w=1"], L.sha(t), {}, dest=dest, headers=self.src)   # a class the headers lack
        self.assertIn("old-class:0.9.w=1", open(os.path.join(dest, "old-class.txt")).read())
        L.drop(self.path, "old@1", dest=dest, headers=self.src)
        man = json.load(open(os.path.join(dest, "MANIFEST.json")))
        self.assertEqual((man["removed"], man["not_written_but_present"]), (["old-class.txt"], ["notes.txt"]))   # ours went; a stranger's is named
        self.assertFalse(os.path.exists(os.path.join(dest, "old-class.txt")))
        self.assertNotEqual(L.sha(t0), L.sha(t))
        t1 = L.apply(self.path, "worth", "worth@1", ["worth.ratioCap=3.0"], L.sha(t), {}, dest=dest, headers=self.src)
        self.assertEqual(json.load(open(os.path.join(dest, "MANIFEST.json")))["live_sha"], L.sha(t1))
        self.assertIn("worth.ratioCap=3.0", open(os.path.join(dest, "potions.txt")).read())
        L.drop(self.path, "worth@1", dest=dest, headers=self.src)
        self.assertIn("worth.ratioCap=4.0", open(os.path.join(dest, "potions.txt")).read())    # the dropped round no longer ships
        L.remove(self.path, ["melee"], L.sha(t), "test", dest=dest, headers=self.src)
        self.assertEqual(L.parse_file(os.path.join(dest, "melee.txt"), "melee"), [])
        self.assertEqual(L.main(["--table", self.path, "drop", "--round", "remove-1"]), 0)    # the CLI rewrites <table dir>/MFO_Tuning by default
        self.assertTrue(os.path.exists(os.path.join(L.default_dest(self.path), "melee.txt")))

    def test_a_round_directory_whose_copy_is_not_the_table_is_refused(self):   # review F2
        t = L.seed(self.path, self.src)
        copy = os.path.join(self.d, "live-base.json")
        L.check_copy(self.path, copy)                                 # no copy yet: a first start
        L._write(copy, t)
        L.check_copy(self.path, copy)                                 # a resume on the same base
        L.apply(self.path, "worth", "worth@1", ["worth.ratioCap=3.0"], L.sha(t), {})
        with self.assertRaises(L.Refused) as e:
            L.check_copy(self.path, copy)
        self.assertIn("NEW --out", str(e.exception))

    def test_remove_takes_single_rows(self):   # marth 12-21: two melee rows leave the table, the class's other rows stay
        L.seed(self.path, self.src)
        t = L.load(self.path)
        base, rows = L.sha(t), {r["knob"] for r in t["rows"]}
        one = sorted(k for k in rows if k.startswith("melee:"))[0]
        with self.assertRaises(L.Refused):   # a name that is not there removes nothing, not even the good one beside it
            L.remove(self.path, [], base, "test", knobs=[one, "melee:99.99.w"])
        self.assertEqual(L.sha(L.load(self.path)), base)
        after = L.remove(self.path, [], base, "test", knobs=[one])
        self.assertEqual({r["knob"] for r in after["rows"]}, rows - {one})
        self.assertEqual(L.sha(L.drop(self.path, after["history"][-1]["id"])), base)


class LiveDriver(unittest.TestCase):   # CA-1: --live in the driver (the wrapper, the loot sites, the candidates, --revalidate, carry_over)
    NAMES = ("A", "LIVE", "LIVE_LOOT", "CFG")

    def setUp(self):
        self.saved = {k: getattr(T, k) for k in self.NAMES}
        self.sum = dict(T.SUMMARY)
        self.d = tempfile.mkdtemp()
        self.bin = os.path.join(self.d, "sim")
        open(self.bin, "w").write("#!/bin/sh\n")
        T.CFG = dict(T.SMOKE)

    def tearDown(self):
        for k, v in self.saved.items():
            setattr(T, k, v)
        T.SUMMARY.clear()
        T.SUMMARY.update(self.sum)

    def table(self, rows):
        t = L.empty()
        t["rows"] = [{"knob": k.split("=")[0], "value": k.split("=")[1], "file": L.file_of(k.split("=")[0])} for k in rows]
        return t

    def live(self, rows, revalidate=False):
        p = os.path.join(tempfile.mkdtemp(dir=self.d), "table.json")
        L._write(p, self.table(rows))
        T.A = types.SimpleNamespace(out=tempfile.mkdtemp(dir=self.d), live=p, revalidate=revalidate, loot_places="", world="v4")
        T.load_live(T.A)
        return T.wrapper_texts(self.bin, ["--world", "v4"], "v4")

    def none(self):
        T.LIVE, T.LIVE_LOOT = None, None
        T.A = types.SimpleNamespace(out=self.d, live=None, revalidate=False, loot_places="", world="v4")
        return T.wrapper_texts(self.bin, ["--world", "v4"], "v4")

    def test_no_live_and_an_empty_table_change_no_byte(self):   # acceptance 1 and 2 at the wrapper (every combat key is sha(wrapper))
        base = self.none()
        self.assertEqual(T.live_wrapper_args(), [])
        self.assertEqual(self.live([]), base)
        self.assertEqual(T.live_loot_args(), [])

    def test_a_loot_ship_moves_no_combat_key_and_a_combat_ship_moves_every_one(self):
        base = self.live(["worth.ratioCap=4.0", "melee:0.9.w=0.35"])
        self.assertEqual(self.live(["worth.ratioCap=4.0", "melee:0.9.w=0.35", "loot.gold=0.5", "worth.buffRankResist=2"]), base)   # loot side: the wrapper is the same
        self.assertEqual(T.live_loot_args(), ["--set", "loot.gold=0.5,worth.buffRankResist=2"])
        for combat in (["worth.ratioCap=3.0", "melee:0.9.w=0.35"], ["worth.ratioCap=4.0", "melee:0.9.w=0.35", "t.momentum=1.1"], ["worth.ratioCap=4.0", "melee:0.9.w=0.4"]):
            b, h = self.live(combat)
            self.assertNotEqual(b, base[0])
            self.assertNotEqual(h, base[1])
        b, h = self.live(["worth.ratioCap=4.0", "melee:0.9.w=0.35"])
        self.assertIn("--curve melee:0.9.w=0.35 --set worth.ratioCap=4.0 \"$@\"", b)     # after the round's switches, before every command's own
        self.assertIn("--set worth.ratioCap=4.0 --env-hold heldout --books heldout \"$@\"", h)

    def test_the_loot_sites_take_the_live_loot_values_before_their_own_and_the_epi_key_moves(self):
        self.none()
        T.A.bin, T.A.builtin_worth = self.bin, None
        k0 = T.key_of("builtin", "epi:melee", "g3", [], "loot.gold=0.75", self.bin)
        c0 = T.sim_cmd("builtin", "epi:melee", "g3", [], "loot.gold=0.75", self.bin)
        self.live(["loot.gold=0.5"])
        T.A.bin, T.A.builtin_worth = self.bin, None
        c1 = T.sim_cmd("builtin", "epi:melee", "g3", [], "loot.gold=0.75", self.bin)
        self.assertEqual(c1[-4:], ["--set", "loot.gold=0.5", "--set", "loot.gold=0.75"])   # the candidate comes LAST: it stands
        self.assertEqual(c1[:-4], c0[:-2])
        self.assertNotEqual(T.key_of("builtin", "epi:melee", "g3", [], "loot.gold=0.75", self.bin), k0)
        self.assertEqual(T.key_of("builtin", "melee", "g3", [], None, self.bin), json.dumps(["builtin", "melee", "g3", [], "", T.ident("builtin", self.bin)], separators=(",", ":")))
        self.assertNotIn("loot.gold", T.sim_cmd("builtin", "melee", "g3", [], None, self.bin))   # a fight's command never takes them

    def test_the_base_arms_table_enters_in_one_place_and_is_in_every_key(self):   # MFO-B1156
        def wrapped(rows, **kw):   # as main() does: the wrapper's text in a file, the driver's binary
            texts = self.live(rows, **kw)
            T.A.world, T.A.builtin_worth, T.A.bin, T.A.bin_hold = "v3", None, os.path.join(T.A.out, "w.sh"), os.path.join(T.A.out, "h.sh")
            for p, t in zip((T.A.bin, T.A.bin_hold), texts):
                open(p, "w").write(t)
            return texts
        base = lambda key: re.search(r"\|base:([0-9a-z]+)", key).group(1)
        key = lambda curves=(), sets=None, b=None: T.key_of("builtin", "melee", T.TR(), list(curves), sets, b)
        st = dict(T.shipcfg.STATE)
        try:
            T.shipcfg.STATE["mode"] = "game"
            seen = {}
            for name, rows in (("a", ["worth.ratioCap=4.0", "melee:0.9.w=0.35"]), ("b", ["worth.ratioCap=3.0", "melee:0.9.w=0.35"]), ("c", ["worth.ratioCap=4.0", "melee:0.9.w=0.4"]), ("none", [])):
                for t in wrapped(rows + ["loot.gold=0.5"]):
                    self.assertTrue(t.endswith(' --base-ends "$@"\n') and t.count(T.BASE_ENDS) == 1, t)   # the base closes the wrapper, what a command adds is the candidate
                seen[name] = base(key())
                self.assertEqual({base(key(["melee:0.9.w=9"])), base(key((), "worth.ratioCap=9")), base(key(b=T.A.bin_hold)), base(T.ident("builtin", T.A.bin))}, {seen[name]})   # a candidate is no base
                for cmd in (T.sim_cmd("builtin", "epi:melee", T.TR(), [], "loot.gold=0.75", None), T.sim_cmd("builtin", "melee", T.TR(), ["melee:0.9.w=9"], "worth.ratioCap=9", None), T.gap_cmd("builtin", "melee", ["melee:0.9.w=9"], 1)):
                    self.assertNotIn(T.BASE_ENDS, cmd)                                              # one place
            self.assertEqual(len(set(seen.values())), 4, seen)                                      # two bases, two keys ...
            self.assertEqual(seen["none"], "compiled")
            wrapped(["worth.ratioCap=4.0"], revalidate=True)
            self.assertEqual(base(key()), "compiled")                                               # --revalidate: the live table is the candidate, the compiled one the base
            # ... even where two binaries play a cell the same, so that one may read the other's rows (Reuser)
            stale, rows = T.storemod.Store(os.path.join(self.d, "s.sqlite")), {}
            for rc in ("4.0", "3.0"):
                wrapped(["worth.ratioCap=" + rc])
                rows[rc] = (key(), T.A.bin)
                stale.put_bid(T.sha(T.A.bin), *T.storemod.tag_of_key(rows[rc][0])[1:], "same")
            stale.put_rows(rows["4.0"][0], {1: (50.0, 0.0, 0.0)}, T.storemod.tag_of_key(rows["4.0"][0]))
            self.assertEqual(T.Reuser(stale).rows(rows["3.0"][0], [1], rows["3.0"][1]), ({}, []))
            twin = rows["4.0"][0].replace(T.sha(rows["4.0"][1]), "f" * 16)                          # the same base under another binary: served
            stale.put_bid("f" * 16, *T.storemod.tag_of_key(twin)[1:], "same")
            self.assertEqual(sorted(T.Reuser(stale).rows(twin, [1], rows["4.0"][1])[0]), [1])
            T.shipcfg.STATE["mode"] = "legacy"
            self.assertNotIn(T.BASE_ENDS, "".join(wrapped(["worth.ratioCap=4.0"])))
            self.assertNotIn("|base:", key())
        finally:
            T.shipcfg.STATE.clear()
            T.shipcfg.STATE.update(st)

    def test_a_candidate_equal_to_the_live_value_is_never_raced_and_the_compiled_default_is_offered(self):
        self.none()
        self.assertEqual(T.knob_candidates("worth.ratioCap", 2.0, [1.0, 1.5, 3.0, 4.0]), (2.0, [1.0, 1.5, 3.0, 4.0]))   # no --live: as before
        self.live(["worth.ratioCap=4.0"])
        self.assertEqual(T.knob_candidates("worth.ratioCap", 2.0, [1.0, 1.5, 3.0, 4.0]), (4.0, [1.0, 1.5, 3.0, 2.0]))
        self.assertEqual(T.knob_candidates("worth.floor", 0.2, [0.1, 0.4]), (0.2, [0.1, 0.4]))                       # no live row: the compiled start
        raced = []
        keep = {k: getattr(T, k) for k in ("jmany", "race", "log", "save_summary", "final_curves")}
        try:
            T.jmany = lambda reqs: [[(50.0 + (1.0 if r[4] and "worth.ratioCap" in r[4] else 0.0), 0, 1) for s in r[6]] for r in reqs]
            T.race = lambda b, cands, seeds: (raced.append([c[4] for c in cands]), (T.jmany([b])[0], [(T.jmany([c])[0], len(seeds)) for c in cands]))[1]
            T.log, T.save_summary, T.final_curves = (lambda m: None), (lambda: None), (lambda: [])
            T.CFG = dict(T.SMOKE, force=False, passes=1)
            T.shared_search("worth", [("worth.ratioCap", 2.0, [1.0, 1.5, 3.0, 4.0])], "beta1", range(1, 5), lambda bs, ns, f: {"steps": {}, "why": "x", "accepted": False})
        finally:
            for k, v in keep.items():
                setattr(T, k, v)
        self.assertEqual(raced, [["worth.ratioCap=1.0", "worth.ratioCap=1.5", "worth.ratioCap=3.0", "worth.ratioCap=2.0"]])
        self.assertEqual(T.SUMMARY["stages"]["worth"]["rows"][0]["shipped"], 4.0)   # the row says where the search started

    def test_revalidate_refuses_a_search_stage_and_needs_live(self):
        for st in T.REVALIDATE_REFUSES:
            with self.assertRaises(SystemExit, msg=st):
                T.check_start(types.SimpleNamespace(stages="prep,%s,joint,summary" % st, revalidate=True, live="/x", ship="game", sim_flags="--consumables on", loot_places="Tuxborn", loot_world="episodes"))
        with self.assertRaises(SystemExit):
            T.check_start(types.SimpleNamespace(stages="prep,joint,summary", revalidate=True, live=None, sim_flags="", loot_places="", loot_world="episodes"))
        T.check_start(types.SimpleNamespace(stages="prep,joint,floor,rating,summary", revalidate=True, live="/x", ship="game", sim_flags="", loot_places="", loot_world="episodes"))

    def test_revalidate_grades_the_live_table_against_the_compiled_one(self):
        base = self.none()
        b, h = self.live(["worth.ratioCap=4.0", "melee:0.9.w=0.35", "loot.gold=0.5"], revalidate=True)
        self.assertEqual((b, h), base)                                    # the wrapper carries no live value: [] is the compiled table
        self.assertEqual(T.LIVE_LOOT, None)
        T.SUMMARY.clear()
        T.SUMMARY.update({"stages": {"joint": {"verdict": "PASS", "table": ["melee:0.9.w=0.35"], "sets": "worth.ratioCap=4.0"}}, "withheld": []})
        self.assertEqual((T.final_curves(), T.final_sets()), (["melee:0.9.w=0.35"], "worth.ratioCap=4.0"))
        s = T.ship_state()
        self.assertEqual((s["table"], s["sets"], s["revalidate"]["verdict"], s["live_base"]), ([], [], "PASS", L.sha(T.LIVE)))   # a verdict, never a delta

    def test_a_summary_of_another_live_table_or_mode_is_not_carried(self):
        old = {"config": {"cells": "15", "bin_sha": "a" * 16}, "stages": {"worth": {"kept": ["worth.ratioCap=3"]}}, "withheld": [], "live": {"identity": "1111"}}
        for now in ("2222", "1111:revalidate", None):
            T.SUMMARY.clear()
            T.SUMMARY.update({"stages": {}, "open_decisions": [], "auto_decisions": []})
            lines = T.carry_over(old, "15", "a" * 16, None, now)
            self.assertIn("another live table", lines[0])
            self.assertEqual(T.SUMMARY["stages"], {})
        self.assertEqual(T.carry_over(old, "15", "a" * 16, None, "1111"), [])
        self.assertIn("worth", T.SUMMARY["stages"])
        del old["live"]
        self.assertEqual(T.carry_over(old, "15", "a" * 16, None, None), [])   # no --live on either side: as before

    def test_load_live_reads_its_copy_only_and_refuses_a_bad_row(self):
        self.live(["worth.ratioCap=4.0"])
        copy = os.path.join(T.A.out, "live-base.json")
        self.assertEqual(T.load_live(T.A), L.sha(T.LIVE))                # a resume on the same base reads its copy
        L._write(T.A.live, self.table(["worth.ratioCap=1.0"]))          # another round shipped meanwhile
        with self.assertRaises(SystemExit) as e:                          # review F2: this --out can only re-measure the old base
            T.load_live(T.A)
        self.assertIn("NEW --out", str(e.exception))
        bad = self.table(["worth.ratioCap=4.0"])
        bad["rows"][0]["value"] = "4;touch x"
        L._write(copy, bad)
        L._write(T.A.live, bad)
        with self.assertRaises(SystemExit):
            T.load_live(T.A)

    def test_class_candidates_start_from_a_live_class_row_and_offer_the_compiled_value_back(self):   # review F6
        self.none()
        T.A.knobs = None
        kn = [("0.9.w", "{c}:0.9.w={v}", 0.35, [0.2, 0.5, 0.7])]
        self.assertEqual(T.class_knobs("melee", kn), kn)                 # no --live: as before
        self.live(["melee:0.9.w=0.5"])
        T.A.knobs = None
        self.assertEqual(T.class_knobs("melee", kn), [("0.9.w", "{c}:0.9.w={v}", 0.5, [0.2, 0.7, 0.35])])
        self.assertEqual(T.class_knobs("mage", kn), kn)                  # another class's row is not this one's start

    def test_the_identity_and_the_liveness_context_carry_the_live_table_and_the_oracle_gate(self):   # review F6, F7
        self.live(["worth.ratioCap=4.0"])
        T.A.oracle_gate = False
        i0 = T.live_identity()
        T.A.oracle_gate = True
        self.assertEqual(T.live_identity(), i0 + ":oracle-gate")
        keep = T.ident
        try:
            T.ident = lambda *a, **k: "bin:x|world"
            T.A.oracle_gate = False
            c1 = T.liveness_ctx("melee", [], range(1, 3))
            T.A.oracle_gate = True
            self.assertNotEqual(T.liveness_ctx("melee", [], range(1, 3)), c1)
            T.LIVE = None
            c0 = T.liveness_ctx("melee", [], range(1, 3))
            self.assertEqual(c0, __import__("hashlib").sha256(json.dumps(["melee", [], [1, 2], T.CFG["min_probe"], "world", []]).encode()).hexdigest()[:16])   # no --live: unchanged
        finally:
            T.ident = keep


class OracleGate(unittest.TestCase):   # CA-1: --oracle-gate, the joint's oracle line (marth 12-15: every round is against the oracle where there is one)
    NAMES = ("A", "CFG", "gap_runs")

    def setUp(self):
        self.saved = {k: getattr(T, k) for k in self.NAMES}
        self.summary = {k: (list(v) if isinstance(v, list) else v) for k, v in T.SUMMARY.items()}
        T.A = types.SimpleNamespace(worlds=["builtin", "Vanilla"], decisions="auto", out=tempfile.mkdtemp())
        T.CFG = dict(T.FULL, follow_seeds=4)
        self.rise, self.drop = {}, set()   # cell -> how much table b widens the gap; fights table b does not play

        def runs(tasks):
            out = []
            for w, c, t, s, so, hold, ts in tasks:
                b = bool(t) or bool(ts)
                fights = []
                for j in range(4):
                    if b and (c, j) in self.drop:
                        continue
                    ui = 50.0 + j + 0.3 * (s % 3)
                    uo = ui + 5.0 + (self.rise.get(c, 0.0) * (1.0 + 0.1 * ((s + j) % 3)) if b else 0.0)
                    fights.append((s, j, "nat", ui, uo))
                sh = self.shape.get((c, b), (80.0, 80.0, 90.0, "OK"))   # sim batch T2: the SHAPE line of the run (pers.O, pers.I, shape.I, verdict)
                sh = sh(s, w) if callable(sh) else sh                        # fix round F2: a per-run SHAPE (the noise the gate's se reads)
                out.append({"fights": fights, "sit": {}, "gen": {}, "dec": 0, "shape": sh, "shape_bands": [("contact%", "[60,-]", 70.0, 75.0)]})
            return out
        T.gap_runs = runs
        self.shape = {}   # (cell, table b?) -> the SHAPE tuple of its runs

    def tearDown(self):
        for k, v in self.saved.items():
            setattr(T, k, v)
        T.SUMMARY.clear()
        T.SUMMARY.update(self.summary)

    def test_the_shape_gate(self):   # sim batch T2 + its fix round (review F1-F3 of 709a7a4e): shape_fail, cell by cell
        g = T.shape_gate()
        self.assertEqual((g["oracle_min"], g["iaus_min"], g["drop_se"]), (60.0, 70.0, 2.0))   # read from Playstyles.h kShapeGate (the placeholders)
        r = T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])
        self.assertTrue(r["ok"], r["why"])
        self.assertEqual(r["shape"]["mage"]["table"]["verdict"], "OK")
        self.shape = {("mage", True): (80.0, 80.0, 50.0, "IAUS-OUT")}                  # IAUS left the shape on the table only
        r = T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])
        self.assertEqual((r["ok"], r["shape_bad"]), (False, ["mage"]))
        self.assertIn("SHAPE", r["why"])
        self.shape = {("mage", True): (80.0, 80.0, 50.0, "IAUS-OUT"), ("mage", False): (80.0, 80.0, 50.0, "IAUS-OUT")}   # out on the base too, no drop: passes
        self.assertTrue(T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])["ok"])
        self.shape = {("mage", True): (80.0, 80.0, 40.0, "IAUS-OUT"), ("mage", False): (80.0, 80.0, 55.0, "IAUS-OUT")}   # F1: out on the base, and fell beyond noise: fails
        r = T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])
        self.assertEqual((r["ok"], r["shape_bad"]), (False, ["mage"]))
        # F2 + F-B (086fc039): the noise is of the PAIRED per-run differences. A cell near the line whose per-run differences swing (+-10) around a 1.5 drop passes; the same swing around a 16 drop fails
        tab = lambda d: (lambda s, w: (80.0, 80.0, (65.0 if s % 2 else 75.0) - d, "OK"))
        base = lambda d: (lambda s, w: (80.0, 80.0, (75.0 if s % 2 else 65.0) + d, "OK"))
        self.shape = {("mage", True): tab(0.5), ("mage", False): base(1.0)}
        r = T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])
        self.assertEqual(r["shape"]["mage"]["table"]["verdict"], "IAUS-OUT")
        self.assertTrue(r["ok"], r["why"])
        self.assertGreater(r["shape"]["mage"]["table"]["shape_i_se"], 0.0)
        self.shape = {("mage", True): tab(15.0), ("mage", False): base(1.0)}
        self.assertEqual(T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])["shape_bad"], ["mage"])
        # F-B: a steady drop with no per-run swing is a paired difference of se 0, so it fails (the unpaired se of the spread would have let it pass)
        self.shape = {("mage", True): lambda s, w: (80.0, 80.0, (60.0 if s % 2 else 80.0) - 5.0, "IAUS-OUT"), ("mage", False): lambda s, w: (80.0, 80.0, 60.0 if s % 2 else 80.0, "OK")}
        self.assertEqual(T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])["shape_bad"], ["mage"])
        # F-B: runs that cannot be paired fail closed
        a, b = {"po_runs": [80.0, 80.0], "si_runs": [80.0, 80.0]}, {"po_runs": [80.0], "si_runs": [60.0]}
        self.assertIsNone(T.paired_drop(a["si_runs"], b["si_runs"]))
        self.assertIsNone(T.paired_drop([None], [80.0]))
        sa = dict(a, verdict="OK", shape_i=80.0, shape_i_se=0.0, pers_o=80.0)
        self.assertIn("cannot be paired", T.shape_fail("mage", sa, dict(b, verdict="IAUS-OUT", shape_i=60.0, shape_i_se=0.0, pers_o=80.0)))
        self.assertIn("cannot be paired", T.shape_fail("mage", sa, dict(b, verdict="ORACLE-OUT", shape_i=60.0, shape_i_se=0.0, pers_o=50.0)))
        # F-A (086fc039): ORACLE-OUT on the table only. Per-run pers.O swinging +-10 around a 1.5 drop across the line (base 60.5ish, table 59ish) is noise: no oracle failure, an open decision; a 25 drop fails
        otab = lambda d: (lambda s, w: ((50.0 if s % 2 else 70.0) - d, 80.0, 90.0, "ORACLE-OUT"))
        obase = lambda d: (lambda s, w: ((70.0 if s % 2 else 50.0) + d, 80.0, 90.0, "OK"))
        self.shape = {("mage", True): otab(1.0), ("mage", False): obase(2.0)}
        n0 = len(T.SUMMARY.get("auto_decisions", []))
        r = T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])
        self.assertEqual(r["shape"]["mage"]["table"]["verdict"], "ORACLE-OUT")
        self.assertTrue(r["ok"], r["why"])
        self.assertTrue(any("out of character for mage" in d["what"] for d in T.SUMMARY["auto_decisions"][n0:]))
        self.shape = {("mage", True): otab(25.0), ("mage", False): obase(2.0)}
        r = T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])
        self.assertEqual((r["ok"], r["shape_bad"]), (False, ["mage"]))
        self.assertIn("dragged the class oracle out of character", r["why"])
        # F1: the table dragged the rollout oracle out of character (ORACLE-OUT on the table, not on its base): FAILS closed, whatever shape.I does
        self.shape = {("mage", True): (40.0, 80.0, 50.0, "ORACLE-OUT")}
        r = T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])
        self.assertEqual((r["ok"], r["shape_bad"]), (False, ["mage"]))
        self.assertIn("dragged the class oracle out of character", r["why"])
        # an ORACLE-OUT shared by both tables: a decision for marth with the sheet, and no failure while shape.I holds
        self.shape = {("mage", True): (40.0, 80.0, 50.0, "ORACLE-OUT"), ("mage", False): (45.0, 80.0, 50.0, "ORACLE-OUT")}
        n0 = len(T.SUMMARY.get("auto_decisions", []))
        r = T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])
        self.assertTrue(r["ok"], r["why"])
        new = T.SUMMARY["auto_decisions"][n0:]
        self.assertTrue(any("out of character for mage" in d["what"] and "contact%" in d["evidence"] for d in new), new)
        self.shape = {("mage", True): (40.0, 80.0, 30.0, "ORACLE-OUT"), ("mage", False): (45.0, 80.0, 50.0, "ORACLE-OUT")}   # ... unless shape.I falls beyond noise
        self.assertEqual(T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])["shape_bad"], ["mage"])
        self.shape = {("melee", True): None}                                            # a run with no SHAPE line on the table: fails closed
        r = T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])
        self.assertEqual((r["ok"], r["shape_bad"]), (False, ["melee"]))
        nc = (-1.0, -1.0, -1.0, "NO-CARD")
        self.shape = {("nightingale", True): nc, ("nightingale", False): nc}                # no card in force (a parked row, no --parked): never gates
        self.assertTrue(T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "nightingale"])["ok"])
        self.shape = {("melee", True): nc, ("melee", False): nc}                            # F3: NO-CARD on a cell that has a card in force: fails closed
        self.assertEqual(T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])["shape_bad"], ["melee"])
        self.shape = {("ranged-off", True): nc, ("ranged-off", False): nc}                  # ... a tree-OFF cell plays its alias card (Playstyles.h kCardAlias)
        self.assertEqual(T.oracle_gate_check([], ["x:0.9.w=1"], ["ranged-off"])["shape_bad"], ["ranged-off"])
        self.assertEqual(T.card_alias(), {"melee-off": "melee", "ranged-off": "ranged", "mage-off": "mage"})
        self.assertEqual([T.shape_verdict(-1, 90), T.shape_verdict(59.9, 99), T.shape_verdict(60, 69.9), T.shape_verdict(60, 70)], ["NO-SAMPLE", "ORACLE-OUT", "IAUS-OUT", "OK"])
        txt = "GAPFIGHT mage nat 0 50 55\nSHAPE mage pers.O 81.0 pers.I 77.5 shape.I 92.3 => OK\nSHAPEBAND mage contact.chosen% card [-,15] iaus 9.00 oracle 4.00 credit 1.00\n"
        T.CFG = dict(T.CFG, gap_nat=1)
        got = T.gap_parse(txt, "mage", 1)
        self.assertEqual((got["shape"], got["shape_bands"]), ((81.0, 77.5, 92.3, "OK"), [("contact.chosen%", "[-,15]", 9.0, 4.0)]))
        self.assertIsNone(T.gap_parse("GAPFIGHT mage nat 0 50 55\n", "mage", 1)["shape"])

    def test_a_table_that_widens_the_oracle_gap_fails_and_one_that_does_not_passes(self):
        ok = T.oracle_gate_check([], ["melee:0.9.w=0.4"], ["melee", "mage"], None, "worth.ratioCap=3")
        self.assertTrue(ok["ok"], ok["why"])
        self.rise = {"mage": 1.0}
        bad = T.oracle_gate_check([], ["melee:0.9.w=0.4"], ["melee", "mage"], None, "worth.ratioCap=3")
        self.assertFalse(bad["ok"])
        self.assertEqual(bad["bad"], ["mage"])
        self.assertIn("ROSE", bad["why"])
        self.rise = {"mage": -1.0}                                       # the gap closed: a pass
        self.assertTrue(T.oracle_gate_check([], ["melee:0.9.w=0.4"], ["melee", "mage"])["ok"])

    def test_a_cell_fails_only_beyond_the_minimum_effect_and_holms_bar_and_the_pooled_gap_on_noise(self):   # review F5, marth 12-15 option 1
        self.rise = {"mage": 0.10, "melee": -0.10}                      # mage: consistent but under ACCEPT_MIN_J; pooled: flat
        r = T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])
        self.assertTrue(r["ok"], r["why"])
        self.assertLess(r["p"]["mage"], 0.001)                           # significant, and still not a failure: under the minimum effect
        self.rise = {"mage": 0.30, "melee": -0.30}
        r = T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])
        self.assertEqual((r["ok"], r["bad"]), (False, ["mage"]))
        self.assertIn("Holm", r["why"])
        self.rise = {"mage": 0.10, "melee": 0.10}                        # every cell under the floor, the POOLED gap rose beyond noise: fails
        r = T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])
        self.assertEqual((r["ok"], r["bad"]), (False, []))
        self.assertIn("2-cell oracle gap ROSE", r["why"])
        self.assertEqual(r["rising"], ["mage", "melee"])                   # review R3: a pooled-only failure names the cells that rose
        self.assertIn("cells with a rise: mage +", r["why"])
        self.rise = {"mage": 0.30, "melee": -0.30}
        self.assertEqual(T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])["rising"], [])   # the pooled gap flat: nothing to name
        self.assertEqual(r["rule"]["min_effect"], T.ACCEPT_MIN_J)
        self.assertEqual(T.ORACLE_GATE_MIN_EFFECT, T.ACCEPT_MIN_J)

    def test_holm(self):
        self.assertEqual(T.holm({"a": 0.001, "b": 0.004, "c": 0.02, "d": 0.5}, 0.05), {"a", "b", "c"})
        many = {"c%d" % i: 0.5 for i in range(14)}
        many["x"] = 0.0047                                              # 2.6 se: the old 2.5 se per-cell bar failed it; 15 cells: 0.05 / 15 = 0.0033
        self.assertEqual(T.holm(many, 0.05), set())
        self.assertEqual(T.holm({}, 0.05), set())
        self.assertAlmostEqual(T.p_rise(2.6, 1.0), 0.00466, places=4)
        self.assertEqual((T.p_rise(1.0, 0.0), T.p_rise(0.0, 0.0)), (0.0, 1.0))

    def test_the_ratchet_level_is_the_gap_on_each_table(self):
        self.rise = {"mage": 1.0}
        r = T.oracle_gate_check([], ["x:0.9.w=1"], ["melee", "mage"])
        self.assertEqual(r["level"]["base"]["cells"]["mage"][0], 5.0)    # the fake's gap on the base table
        self.assertAlmostEqual(r["level"]["table"]["cells"]["mage"][0], 5.0 + r["cells"]["mage"][0], places=2)
        self.assertAlmostEqual(r["level"]["table"]["pooled"][0], (5.0 + 5.0 + r["cells"]["mage"][0]) / 2, places=2)

    def test_it_fails_closed_on_a_fight_only_one_table_played(self):
        self.drop = {("melee", 2)}
        r = T.oracle_gate_check([], ["melee:0.9.w=0.4"], ["melee", "mage"])
        self.assertFalse(r["ok"])
        self.assertIn("no complete pairing", r["why"])

    def test_its_seeds_are_read_by_nothing_else(self):
        self.assertGreaterEqual(T.ORACLE_GATE0, T.HOLD_FINAL0 + max(T.FULL["follow_seeds"], T.FULL["spell_seeds"]))
        self.assertGreaterEqual(T.ORACLE_GATE0, 7001 + T.FULL["gap_max_seeds"] + T.FULL["follow_seeds"])
        self.assertLess(T.ORACLE_GATE0 + T.FULL["follow_seeds"], 8001)   # the loot holdout's first seed


if __name__ == "__main__":
    unittest.main()
