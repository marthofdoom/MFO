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
        stats = dict(noEvent=0, noHit=0, noMove=0)
        self.assertEqual(X.join(got, [([0, 99], [0, 99], {'ev': ['Clip']})], {'clip': (0.4, 1.2, 1.3, 1.6, (80.04, -5))}, stats)[0]['at'], [['ev', 4, 0.25, 1.5, 0.5, 35, 2, 1, 0.4, 1.2, -90, 1.3, 1.6, 80, -5]])
        self.assertEqual(stats['noMove'], 0)
        self.assertEqual(X.join(got, [([0, 99], [0, 99], {'ev': ['Clip']})], {'clip': (0.4, 1.2, 1.3, 1.6, None)}, stats)[0]['at'][0][-2:], [None, None]); self.assertEqual(stats['noMove'], 1)   # counted and named, never a 0 that looks read

    def test_a_clips_times(self):   # (hit, may start the next, may no longer, may again), over the clip's own speed
        clip = lambda name, cid, speed, *ev: [name, str(cid), str(speed), '0', '0', str(len(ev)), *ev, '']
        B = ['1', '0', '1', *clip('Win', 1, 2, 'HitFrame:0.4', 'AttackWinStart:0.6', 'AttackWinEnd:1.0', 'attackStop:1.6'), *clip('Open', 2, 1, 'HitFrame:0.4', 'AttackWinStart:0.6', 'attackStop:1.6'),
             *clip('Stop', 3, 1, 'HitFrame:0.4', 'attackStop:1.6'), *clip('Bare', 4, 1, 'HitFrame:0.4'), *clip('Tail', 5, 1, 'HitFrame:0.4', 'AttackWinStart:0.6', 'AttackWinEnd:1.0')]
        M = [x for i in range(1, 6) for x in (str(i), '2.5', '0', '0', '')]
        got = X.read_clips(['1', 'P.txt', str(len(B)), *B, str(len(M)), *M])['p']
        self.assertEqual(got, dict(win=(0.2, 0.3, 0.5, 0.8, None), open=(0.4, 0.6, 1.6, 1.6, None), stop=(0.4, 1.6, 1.6, 1.6, None), bare=(0.4, 2.5, 2.5, 2.5, None), tail=(0.4, 0.6, 1.0, 2.5, None)))

    def moves(self, *clips):   # (name, speed, crop start, motion lines), each with its hit frame at 0.4 s of its event times -> name -> (hit s, movement)
        B = ['1', '0', '1']; M = []
        for i, (name, speed, crop, track) in enumerate(clips): B += [name, str(i), str(speed), str(crop), '0', '2', 'HitFrame:0.4', 'attackStop:1.0', '']; M += [str(i), '2', str(len(track)), *track, '1', '2 0 0 0 1', '']
        got = X.read_clips(['1', 'P.txt', str(len(B)), *B, str(len(M)), *M])['p']; return {k: (v[0], v[4] and tuple(round(x, 6) for x in v[4])) for k, v in got.items()}

    def test_how_far_a_clip_carries_him_until_the_hit(self):   # the file's x is his right, its y his front
        got = self.moves(('Stand', 1, 0, ['2 0 0 0']), ('Run', 1, 0, ['2 0 400 0']), ('Side', 1, 0, ['0.2 -30 0 0', '0.6 -90 10 5', '2 -90 10 0']), ('Early', 1, 0, ['0.1 0 60 0']))
        self.assertEqual(got, dict(stand=(0.4, (0, 0)), run=(0.4, (80, 0)), side=(0.4, (5, -60)), early=(0.4, (60, 0))))   # between two lines; past the last one no farther

    def test_the_playback_speed_changes_the_time_and_not_the_way(self): self.assertEqual(self.moves(('A', 2, 0, ['2 0 400 0']), ('B', 0.5, 0, ['2 0 400 0'])), dict(a=(0.2, (80, 0)), b=(0.8, (80, 0))))
    def test_a_cropped_clip_starts_inside_its_motion(self): self.assertEqual(self.moves(('A', 1, 0.5, ['0.5 0 300 0', '1.5 0 400 0']))['a'], (0.4, (40, 0)))
    def test_a_mirrored_clip_goes_to_the_other_side(self): self.assertEqual(self.moves(('L1', 1, 0, ['0.4 -84 -50 0']), ('L1[Mirrored]', 1, 0, ['0.4 -84 -50 0'])), {'l1': (0.4, (-50, -84)), 'l1[mirrored]': (0.4, (-50, 84))})
    def test_a_line_of_another_mod(self): self.assertEqual(self.moves(('A', 1, 0, ['0.4 animmotion 1 90 2']), ('B', 1, 0, ['0.4 1 90 2 7'])), dict(a=(0.4, (90, 1)), b=(0.4, None)))   # what it cannot read it does not guess

    def test_an_events_first_clip_says_it_and_others_are_named(self):
        d = struct.pack('<ffIIfffIfff', 1, 1, 0, 0, 0, 35, 0.5, 0, 0, 2, 1); stats = dict(noEvent=0, noHit=0, noMove=0)
        at = X.join(X.records([('ATKD', d), ('ATKE', b'ev\0')]), [([0, 99], [0, 99], {'ev': ['One', 'Two']})], {'one': (0.4, 1, 1, 1, (10, 0)), 'two': (0.3, 1, 1, 1, (90, 0))}, stats)[0]['at']
        self.assertEqual((at[0][8], at[0][-2:], stats['others']), (0.4, [10, 0], {'ev (One)'}))


if __name__ == '__main__':
    unittest.main()
