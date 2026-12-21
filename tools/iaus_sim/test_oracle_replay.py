#!/usr/bin/env python3
"""The two-wave race as oracle_replay.py replays it (Oracle.h OraclePolicy::TwoWave is the race itself; its own planted rows are in `sim --mode-unit`,
and `run.sh` SIM_CLITEST replays a real dump through both). Host-only, no simulator needed."""
import os
import random
import sys
import unittest

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import oracle_replay as R


def decision(N, lead, noise, seed, order=False, T=128, luck=40.0):
    """N options on shared win / lose luck; lead[i] = what option i is truly better by; noise = its own spread. IAUS's pick is option 0."""
    rng = random.Random(seed)
    lk = [luck * (rng.random() < 0.5) for _ in range(2 * T)]
    opts = []
    for i in range(N):
        v = [lk[k] + lead.get(i, 0.0) + noise * (rng.random() - 0.5) for k in range(2 * T)]
        opts.append({"u": v[:T], "f": v[T:], "iaus": int(i == 0), "g": i})
    d = {"opts": opts, "lead": 1, "last": 0}
    d.update({"order": 1} if order else {"di": 0, "dl": -1})
    return d


class TwoWave(unittest.TestCase):
    def test_a_planted_gap_is_found(self):
        for s in range(40):
            b, used, fresh, op = R.play_two_wave(decision(20, {13: 2.0}, 3.0, s, order=s % 2 == 1), {})
            self.assertEqual((b, op), (13, True))
            self.assertLessEqual(used, 20 * 32 + 5 * 96)
            self.assertEqual(fresh, 256)

    def test_pure_ties_stop_after_the_first_wave(self):
        for s in range(40):
            b, used, fresh, op = R.play_two_wave(decision(20, {}, 0.2, s, order=s % 2 == 1), {})
            self.assertEqual((b, used, fresh, op), (0, 20 * 32, 0, False))

    def test_a_worse_field_stops_too(self):   # every other option is far worse: nothing can be shown better than the pick
        self.assertFalse(R.play_two_wave(decision(12, {i: -20.0 for i in range(1, 12)}, 3.0, 1), {})[3])

    def test_the_correction_grows_with_the_options(self):   # the same spread stays open among more options
        n = sum(R.play_two_wave(decision(20, {}, 1.0, s), {})[3] for s in range(60))
        m = sum(R.play_two_wave(decision(20, {}, 1.0, s), {"nocorr": 1})[3] for s in range(60))
        self.assertGreater(n, m)

    def test_a_twin_of_a_finalist_takes_no_place(self):
        d = decision(8, {2: 2.0}, 1.0, 3)
        d["opts"][5] = dict(d["opts"][2], g=5)
        g = list(range(8))
        ran = R.two_wave(d["opts"], g, 0, -1, {})[2]
        self.assertEqual((ran[2], ran[5]), (128, 32))

    def test_the_picks_own_order_keeps_nothing_open(self):
        d = decision(4, {1: 3.0}, 0.2, 4, order=True)
        self.assertTrue(R.play_two_wave(d, {})[3])
        d["opts"][1]["g"] = 0
        self.assertFalse(R.play_two_wave(d, {})[3])


if __name__ == "__main__":
    unittest.main()
