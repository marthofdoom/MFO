#!/usr/bin/env python3
"""The gear rows, end to end on a made-up plugin: extract_world.py over a tiny list folder, then compile_world.gear_table.
usage: python3 tools/list_balance/test_gear.py"""
import contextlib, io, json, os, re, struct, sys, tempfile, unittest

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


def row(fid, level, value, slots, fx, listLevel=1):
    return dict(id=key(fid), level=level, listLevel=listLevel, rating=0.0, type=2, weight=0.25, value=value, slots=slots, gemHost=not fx, fx=fx)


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
        small = dict(health, mag=10.0)
        # ring values 60 < 70 < 90 < 500 rank 0, 1/3, 2/3, 1; ring Health 10 < 30 rank 0, 1. 105 stays: it opens long before 101.
        self.assertEqual(self.slots[4], [row(0x105, 1, 60, RING, [small]), row(0x100, 50, 500, RING, []), row(0x101, 50, 90, RING, [health, cost])])
        # the only amulet: every group of it holds one number, so the list level stands (and the drain is not ranked)
        self.assertEqual(self.slots[5], [row(0x102, 4, 80, AMULET, [magicka, drain], listLevel=4)])

    def test_no_list_no_piece(self):
        self.assertFalse({key(0x103), key(0x106)} & {g['id'] for g in self.world['gear']})

    def test_level(self):
        self.assertEqual({g['id']: g['level'] for g in self.world['gear']}[key(0x104)], 12)
        # 104 is beaten by 101 (same facts, dearer, as early): alone, every rank is 0 and the list level is its level
        only = compile_world.gear_table([g for g in self.world['gear'] if g['id'] == key(0x104)])
        self.assertEqual(offered(only, 8), []); self.assertEqual(offered(only, 12), [key(0x104)])

    def test_outside_name_opens_a_held_list(self):
        lists = dict(a=[(20, 'b')], b=[(1, 'x')])
        self.assertEqual(extract_world.reach_levels(lists, set()), dict(x=20))
        self.assertEqual(extract_world.reach_levels(lists, {'b'}), dict(x=1))

    def test_level_model(self):
        fx = lambda av, mag, flags=0: dict(id='e%d' % av, mag=mag, archetype=0, av=av, av2=-1, flags=flags, school=-1, kw=[], conds=0)
        def piece(i, value=10, level=1, slots=RING, type=2, fx=(), ar=0.0):
            return dict(id=i, level=level, ar=ar, slots=slots, type=type, weight=1.0, value=value, socketable=False, fx=list(fx))
        def levels(*g):
            slots = [[dict(listLevel=x['level'], rating=x['ar'], type=x['type'], value=x['value'], id=x['id'], fx=[compile_world.effect_fact(e) for e in x['fx']])
                      for x in g if x['slots'] == m] for m in (RING, AMULET)]
            compile_world.set_levels(slots)
            return {r['id']: r['level'] for rows in slots for r in rows}
        self.assertEqual(levels(piece('lone', fx=[fx(24, 100)])), dict(lone=1))
        self.assertEqual(levels(piece('a'), piece('b', 20), piece('c', 20), piece('d', 30)), dict(a=1, b=26, c=26, d=50))   # ties share
        self.assertEqual(levels(piece('low', level=40), piece('high', 20, level=3)), dict(low=40, high=50))
        self.assertEqual(levels(piece('r', 10), piece('am', 99, slots=AMULET), piece('cloth', 99, type=0)), dict(r=1, am=1, cloth=1))
        self.assertEqual(levels(piece('s', fx=[fx(24, 10)]), piece('b', fx=[fx(24, 40)]), piece('m', fx=[fx(25, 90)])), dict(s=1, b=50, m=1))
        self.assertEqual(levels(piece('drain', fx=[fx(24, 90, 4)]), piece('gain', fx=[fx(24, 5)])), dict(drain=1, gain=1))
        # no price: the rating ranks it, among the priced ones too; a priced piece is never ranked by its rating
        self.assertEqual(levels(piece('free', 0, ar=30.0), piece('weak', 10, ar=10.0), piece('strong', 10, ar=50.0), piece('mid', 20, ar=20.0)), dict(free=34, weak=26, strong=26, mid=50))

    def test_beats_every_clause(self):
        base = dict(level=1, type=2, slots=RING, rating=0.0, weight=1.0, value=10, gemHost=False, _v={})
        beats = compile_world.gear_beats
        self.assertTrue(beats(base, base))
        self.assertFalse(beats(dict(base, level=2), base))
        self.assertFalse(beats(dict(base, slots=RING | AMULET), base))
        self.assertFalse(beats(base, dict(base, gemHost=True)))
        self.assertFalse(beats(base, dict(base, value=11)))

    def test_school_keyword_only_without_a_value(self):
        e = dict(id='k', mag=20.0, archetype=0, av=129, av2=-1, flags=0, school=-1, kw=['MagicRestorationCost'], conds=0)
        self.assertEqual(compile_world.effect_fact(e)['kind'], 'Other')
        self.assertEqual(compile_world.effect_fact(dict(e, av=-1))['kind'], 'SchoolCost')

    def test_ahead_in_one_field_stays(self):
        base = dict(level=50, ar=0.0, slots=RING, type=2, weight=1.0, value=10, socketable=False, fx=[])
        drain = dict(id='d', mag=5.0, archetype=0, av=26, av2=-1, flags=4, school=-1, kw=[], conds=0)
        odd = dict(drain, id='o', av=57, flags=0)
        ids = lambda *g: sorted(r['id'] for r in compile_world.gear_table(list(g))[4])
        self.assertEqual(ids(dict(base, id='clean'), dict(base, id='drained', fx=[drain])), ['clean'])
        self.assertEqual(ids(dict(base, id='clean'), dict(base, id='drained', fx=[drain], weight=0.5)), ['clean', 'drained'])
        self.assertEqual(ids(dict(base, id='clean', value=11), dict(base, id='odd', fx=[odd])), ['clean', 'odd'])
        self.assertEqual(ids(dict(base, id='clean'), dict(base, id='odd', value=11, fx=[odd])), ['clean', 'odd'])   # odd may be a curse
        self.assertEqual(ids(dict(base, id='b'), dict(base, id='a')), ['a'])

    def test_a_rating_far_outside_its_group_is_left_out(self):
        base = dict(level=1, slots=0x4, type=1, weight=1.0, value=10, socketable=False, fx=[])
        body = [dict(base, id='b%d' % i, ar=30.0 + i, value=10 + i) for i in range(20)]
        self.assertEqual(compile_world.outliers(body + [dict(base, id='joke', ar=500.0), dict(base, id='best', ar=90.0)]), {'joke'})   # 2 x the 95th percentile = 96
        self.assertEqual(compile_world.outliers(body + [dict(base, id='s%d' % i, ar=20.0, slots=0x200) for i in range(18)] + [dict(base, id='shield', ar=500.0, slots=0x200)]), set())   # another group, too small to have a normal
        ids = [r['id'] for r in compile_world.gear_table(body + [dict(base, id='joke', ar=500.0)])[1]]
        self.assertNotIn('joke', ids); self.assertIn('b19', ids)

    def test_reader_rows(self):
        e = lambda *conds, **k: dict(dict(type=2, rank=0, ep=38, fn=14, v=110.0, v2=-0.01, conds=list(conds)), **k)
        school = [696, 20, 0, 0, 1.0, 0, 1]
        rows = lambda *entries: compile_world.reader_rows(dict(conds=[], entries=list(entries)))
        self.assertEqual(rows(e(school)), [dict(av=110, ep=38, on=20, per=-0.01)])
        self.assertEqual(rows(e([14, 110, 0, 4, 80.0, 0, 0], school), e([14, 110, 0, 3, 80.0, 0, 0], school, fn=3, v=0.2)),
                         [dict(av=110, ep=38, on=20, per=-0.01, hi=80.0), dict(av=110, ep=38, on=20, times=0.2, lo=80.0)])
        sword = [[560, k, 0, 0, 1.0, 1, 1] for k in ('WeapTypeDagger', 'WeapTypeSword')]
        self.assertEqual(rows(e(*sword, ep=35, v=96.0, v2=0.01)), [dict(av=96, ep=35, on=6, per=0.01)])
        self.assertEqual(rows(e(school, [693, 'NoScaling', 0, 0, 0.0, 0, 1])), [dict(av=110, ep=38, on=20, per=-0.01)])   # leaves out some spells: still played
        self.assertEqual(rows(e(school, [72, 'OneSpell', 0, 0, 1.0, 0, 1])), [dict(av=110, ep=38, on=20, per=-0.01, partial=True)])
        self.assertEqual(rows(e(v=12.0), e(fn=3, v=0.5)), [])   # the skill itself, and a plain multiplier, read no such value
        self.assertEqual(compile_world.reader_rows(None), [])

    def test_the_simulator_reads_this_schema(self):
        dress = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'iaus_sim', 'Dress.h')).read()
        self.assertEqual(re.findall(r'kGearSchema = (\d+);', dress), [str(compile_world.GEAR_SCHEMA)])

    def test_worn_of(self):
        hood = dict(slots=0x2, ar=0.0, id='hood'); helmet = dict(slots=0x2, ar=9.0, id='helmet'); ring = dict(slots=0x40, ar=0.0, id='ring')
        self.assertEqual([p['id'] for p in compile_world.worn_of([hood, ring, helmet])], ['helmet', 'ring'])
        self.assertEqual([p['id'] for p in compile_world.worn_of([helmet, hood])], ['helmet'])


ROBE_FX = dict(id='m.esm:1', mag=50.0, archetype=34, av=156, av2=-1, flags=0, school=-1, kw=[], conds=0)
RING_FX = dict(id='m.esm:2', mag=20.0, archetype=34, av=110, av2=-1, flags=0, school=-1, kw=[], conds=0)


def small_world(enchanted):
    """The least a world.json can hold: two foes of one race, a robed one with a ring and a bare one, met in one place. Only the first holds the reading perk."""
    race = dict(edid='R', playable=True, hp=50, mp=50, sp=50, hpRegen=0.7, mpRegen=3.0, spRegen=5.0, unarmedDmg=4, unarmedReach=96, run=370, mass=1, flags=0)
    clas = dict(edid='CombatWarrior1H', hW=1, mW=1, sW=1, skillW=[1] * 18)
    def armor(slots, fx): return dict(edid='A', ar=0.0, slots=slots, type=2, weight=1.0, value=5, shield=False, ench=bool(fx), playable=True, kw=[], **({'enchFx': fx} if fx else {}))
    def npc(name, outfit, perks):
        return dict(edid=name, race=0, clas=0, level=10, cmin=0, cmax=0, pcMult=False, autocalc=True, hpOff=0, mpOff=0, spOff=0, speed=100, skills=None, skillOff=None, hpD=0, mpD=0, spD=0,
                    spells=[], perks=perks, aggr=1, conf=2, csty=-1, flags=0, items=[], outfit=outfit, kw=[], tpl=None, tflags=0)
    entry = dict(type=2, rank=0, ep=38, fn=14, v=110.0, v2=-0.01, conds=[[696, 20, 0, 0, 1.0, 0, 1]])
    return dict(list='small', gmst={}, races=[race], classes=[clas], cstyles=[], weapons=[], ammo=[], lvli=[], lvln=[], spells=[], potions=[], spellPlaced={'x': 0}, plugins=1,
                armors=[armor(0x4, [ROBE_FX] if enchanted else []), armor(0x40, [RING_FX] if enchanted else [])],
                perks=[dict(edid='P', playable=True, conds=[], ranks=1, entries=[entry])],
                npcs=[npc('Robed', [['a', 0], ['a', 1]], [0]), npc('Bare', [], [])],
                encounters=[dict(cell='c', interior=True, zone=None, m=[['n', 0, 0, 0], ['n', 1, 50, 0]])], gear=[])


def compiled(world):
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, 'W.world.json'), 'w') as f: json.dump(world, f)
        old = sys.argv; sys.argv = ['compile_world.py', '--name', 'W', '--cache', d]
        try:
            with contextlib.redirect_stdout(io.StringIO()): compile_world.main()
        finally: sys.argv = old
        with open(os.path.join(d, 'W.sim.json')) as f, open(os.path.join(d, 'W.gear.json')) as g: return f.read(), json.load(g)


class Worn(unittest.TestCase):
    def test_what_a_foe_wears(self):
        sim, gear = compiled(small_world(True)); plain, none = compiled(small_world(False))
        self.assertEqual(sim, plain)   # the world file does not know of it
        self.assertEqual((none['schema'], none['worn'], none['specs']), (compile_world.GEAR_SCHEMA, [], 2))
        self.assertEqual(gear['worn'], [dict(spec=0, name='Robed', level=10, reads=[0], fx=[dict(kind='MagickaRateMult', mag=50.0, id='m.esm:1'),
                                                                                         dict(kind='SchoolCost', mag=20.0, id='m.esm:2', school=20)])])
        self.assertEqual(json.loads(sim)['specs'][0]['name'], 'Robed')
        self.assertEqual(gear['av'], {'m.esm:1': [34, 156, -1], 'm.esm:2': [34, 110, -1]})
        self.assertEqual(gear['readers'], [dict(av=110, ep=38, on=20, per=-0.01)])
        self.assertEqual(gear['followerReads'], [0])   # one of the two people of a playable race holds it: exactly half

    def test_a_perk_few_people_hold_is_no_followers(self):
        w = small_world(True); w['npcs'].append(dict(w['npcs'][1], edid='Third'))
        self.assertEqual(compiled(w)[1]['followerReads'], [])


if __name__ == '__main__':
    unittest.main()
