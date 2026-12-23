#!/usr/bin/env python3
"""The gear rows, end to end on a made-up plugin: extract_world.py over a tiny list folder, then compile_world.gear_table.
usage: python3 tools/list_balance/test_gear.py"""
import contextlib, io, json, os, struct, sys, tempfile, unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compile_world, extract_world

PLUGIN = 'Fixture.esm'
RING, AMULET = 0x40, 0x20


def sub(sig, data): return sig + struct.pack('<H', len(data)) + data
def record(sig, fid, *subs, flags=0): d = b''.join(subs); return sig + struct.pack('<IIIIHH', len(d), flags, fid, 0, 44, 0)[:20] + d
def group(sig, *records): d = b''.join(records); return b'GRUP' + struct.pack('<I', 24 + len(d)) + sig + b'\0' * 12 + d
u = lambda v: struct.pack('<I', v)


def mgef(fid, av, flags=0, school=22):   # every one carries a school field, as enchantment effects do
    d = bytearray(152)
    struct.pack_into('<I', d, 0, flags); struct.pack_into('<i', d, 12, school); struct.pack_into('<i', d, 68, av); struct.pack_into('<i', d, 88, -1)
    return record(b'MGEF', fid, sub(b'DATA', bytes(d)))


def ench(fid, *effects): return record(b'ENCH', fid, *[sub(b'EFID', u(m)) + sub(b'EFIT', struct.pack('<fII', mag, 0, 0)) for m, mag in effects])


def armo(fid, value, enchant=0, slots=RING, flags=0):
    return record(b'ARMO', fid, sub(b'EITM', u(enchant)) if enchant else b'', sub(b'BOD2', struct.pack('<II', slots, 2)),
                  sub(b'DATA', struct.pack('<if', value, 0.25)), sub(b'DNAM', u(0)), flags=flags)


def lvli(fid, *entries): return record(b'LVLI', fid, *[sub(b'LVLO', struct.pack('<HHIHH', lv, 0, ref, 1, 0)) for lv, ref in entries])


def fixture():
    return (record(b'TES4', 0) + group(b'MGEF', mgef(0x10, 24), mgef(0x11, 25), mgef(0x12, 26, flags=4), mgef(0x13, 110)) +
            group(b'ENCH', ench(0x20, (0x10, 30), (0x13, 12)), ench(0x21, (0x11, 40), (0x12, 15)), ench(0x22, (0x10, 10))) +
            group(b'ARMO', armo(0x100, 500), armo(0x101, 90, 0x20), armo(0x102, 80, 0x21, AMULET), armo(0x103, 999),   # 103: in no list
                  armo(0x104, 70, 0x20),                       # 104: opens at 12
                  armo(0x105, 60, 0x22),                       # 105: less Health than 101, cheaper, not earlier -> pruned
                  armo(0x106, 999, flags=4)) +                 # 106: not playable
            group(b'LVLI', lvli(0x200, (1, 0x100), (1, 0x101), (1, 0x105), (1, 0x106), (4, 0x201)),
                  lvli(0x201, (1, 0x102), (12, 0x202)),        # 201 is held by 200 at 4: its level-1 entry opens at 4
                  lvli(0x202, (1, 0x104), (1, 0x201)),         # ... and back to 201: a ring
                  lvli(0x203, (1, 0x204)), lvli(0x204, (1, 0x203), (1, 0x103))))   # a ring nothing enters


def extract():
    with tempfile.TemporaryDirectory() as d:
        os.makedirs(os.path.join(d, 'profiles', 'P')); os.makedirs(os.path.join(d, 'Data'))
        with open(os.path.join(d, 'Data', PLUGIN), 'wb') as f: f.write(fixture())
        open(os.path.join(d, 'profiles', 'P', 'modlist.txt'), 'w').close()
        with open(os.path.join(d, 'profiles', 'P', 'plugins.txt'), 'w') as f: f.write('*%s\n' % PLUGIN)
        out = os.path.join(d, 'w.json'); old = sys.argv
        sys.argv = ['extract_world.py', '--list', d, '--profile', 'P', '--data', 'Data', '--out', out]
        try:
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()): extract_world.main()
        finally: sys.argv = old
        with open(out) as f: return json.load(f)


def key(fid): return '%s:%x' % (PLUGIN.lower(), fid)


def row(fid, level, value, slots, fx):
    return dict(id=key(fid), level=level, rating=0.0, type=2, weight=0.25, value=value, slots=slots, gemHost=not fx, fx=fx)


def offered(slots, level): return [r['id'] for rows in slots for r in rows if r['level'] <= level]


class Gear(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.world = extract(); cls.slots = compile_world.gear_table(cls.world['gear'])

    def test_three_rings(self):
        health = dict(kind='Health', mag=30.0, id=key(0x10))
        cost = dict(kind='SchoolCost', mag=12.0, id=key(0x13), school=20)
        magicka = dict(kind='Magicka', mag=40.0, id=key(0x11))
        drain = dict(kind='Stamina', mag=-15.0, id=key(0x12))
        self.assertEqual(self.slots[4], [row(0x100, 1, 500, RING, []), row(0x101, 1, 90, RING, [health, cost])])
        self.assertEqual(self.slots[5], [row(0x102, 4, 80, AMULET, [magicka, drain])])

    def test_no_list_no_piece(self):
        self.assertFalse({key(0x103), key(0x106)} & {g['id'] for g in self.world['gear']})

    def test_level(self):
        self.assertEqual({g['id']: g['level'] for g in self.world['gear']}[key(0x104)], 12)
        # 104 is beaten by 101 (same facts, dearer, earlier): make it the only one of its effects to see the level gate
        only = compile_world.gear_table([g for g in self.world['gear'] if g['id'] == key(0x104)])
        self.assertEqual(offered(only, 8), []); self.assertEqual(offered(only, 12), [key(0x104)])

    def test_ahead_in_one_field_stays(self):
        base = dict(level=1, ar=0.0, slots=RING, type=2, weight=1.0, value=10, socketable=False, fx=[])
        drain = dict(id='d', mag=5.0, archetype=0, av=26, av2=-1, flags=4, school=-1, kw=[], conds=0)
        odd = dict(drain, id='o', av=57, flags=0)
        ids = lambda *g: sorted(r['id'] for r in compile_world.gear_table(list(g))[4])
        self.assertEqual(ids(dict(base, id='clean'), dict(base, id='drained', fx=[drain])), ['clean'])
        self.assertEqual(ids(dict(base, id='clean'), dict(base, id='drained', fx=[drain], weight=0.5)), ['clean', 'drained'])
        self.assertEqual(ids(dict(base, id='clean', value=11), dict(base, id='odd', fx=[odd])), ['clean', 'odd'])
        self.assertEqual(ids(dict(base, id='clean'), dict(base, id='odd', value=11, fx=[odd])), ['clean', 'odd'])   # odd may be a curse
        self.assertEqual(ids(dict(base, id='b'), dict(base, id='a')), ['a'])


if __name__ == '__main__':
    unittest.main()
