#!/usr/bin/env python3
"""Whose attack records an actor has (extract_attacks.py own_records), and what a row holds. No list, no game file.   python3 tools/list_balance/test_attacks.py"""
import os, struct, sys, unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extract_attacks as X


def rec(event, chance): return (event, dict(dmg=1, chance=chance, flags=0, angle=0, strike=35, stagger=0, recovery=0, sta=1))
def npc(race='R', tpl=None, atkr=None, flags=0, atk=()): return dict(edid='x', race=race, tpl=tpl, atkr=atkr, flags=flags, atk=list(atk))


RACES = {'R': dict(atk=[rec('a', 1), rec('b', 1)]), 'S': dict(atk=[rec('b', 2), rec('c', 2)])}


class Whose(unittest.TestCase):
    def of(self, npcs, k='n', lists=None):
        race, own = X.own_records(npcs, lists or {}, RACES)[k]
        return race, None if own is None else {e: d['chance'] for e, d in own}

    def test_none_of_his_own_is_his_races(self): self.assertEqual(self.of({'n': npc()}), ('R', None))
    def test_his_own_alone(self): self.assertEqual(self.of({'n': npc(atk=[rec('a', 5)])}), ('R', {'a': 5}))
    def test_an_attack_race_fills_what_he_lacks_and_drops_what_it_lacks(self): self.assertEqual(self.of({'n': npc(atkr='S', atk=[rec('a', 5), rec('B', 5)])}), ('R', {'B': 5, 'c': 2}))

    def test_a_template_goes_before_his_own_only_with_the_flag_and_records(self):
        t = npc(race='S', atk=[rec('c', 7)])
        self.assertEqual(self.of({'n': npc(tpl='t', flags=0x800, atk=[rec('a', 5)]), 't': t}), ('R', {'c': 7}))
        self.assertEqual(self.of({'n': npc(tpl='t', flags=0x1, atk=[rec('a', 5)]), 't': t}), ('S', {'a': 5}))
        self.assertEqual(self.of({'n': npc(tpl='t', flags=0x800, atk=[rec('a', 5)]), 't': npc()}), ('R', {'a': 5}))

    def test_a_leveled_template_is_its_first_actor(self):
        self.assertEqual(self.of({'n': npc(tpl='l', flags=0x800), 't': npc(atk=[rec('c', 7)])}, lists={'l': ['gone', 't']}), ('R', {'c': 7}))


class Row(unittest.TestCase):
    def test_the_record_and_the_row(self):
        d = struct.pack('<ffIIfffIfff', 1.5, 0.25, 0, 4, -90, 35, 0.5, 0, 0, 2, 1)
        got = X.records([('ATKD', d), ('ATKE', b'ev\0')]); self.assertEqual(got[0][1]['angle'], -90)
        stats = dict(noEvent=0, noHit=0)
        self.assertEqual(X.join(got, [([0, 99], [0, 99], {'ev': ['Clip']})], {'clip': (0.4, 1.2)}, stats)[0]['at'], [['ev', 4, 0.25, 1.5, 0.5, 35, 2, 1, 0.4, 1.2, -90]])


if __name__ == '__main__':
    unittest.main()
