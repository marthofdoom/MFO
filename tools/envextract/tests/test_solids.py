"""The solid sections (solids.py, README "Solid collision") from synthetic records and model bytes; no game data."""
import json, math, os, shutil, struct, subprocess, sys, tempfile, unittest
from unittest import mock
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, '..')); sys.path.insert(0, HERE)
import fmt, refs as R

try:
    import numpy as np
    import bsa, nifcol, solids
    import nifsynth as N
except ImportError:
    np = None

H = 1.0 / 0.0142875          # Havok -> game units, the number nifcol uses (restated here on purpose)
ORDER = ['skyrim.esm', 'mod.esp']
WORLD, CELL0, CELL1, CELLR = 60, 100, 101, 102


def box_nif(lo, hi, layer=1, motion=5):
    """a body with one box from lo to hi, game units"""
    half = [(h - l) / 2 / H for l, h in zip(lo, hi)]; mid = [(h + l) / 2 / H for l, h in zip(lo, hi)]
    return N.simple([('bhkConvexTransformShape', N.transform(4, t=mid)), ('bhkBoxShape', N.box(half))], layer=layer, motion=motion)


MODELS = {
    'wall.nif': box_nif((0, -10, 0), (200, 10, 300)),      # reaches +x only: the rotation shows
    'odd.nif': box_nif((5, 10, 20), (200, 90, 300)),       # symmetric in no axis: a transposed matrix moves its box
    'rock.nif': box_nif((-50, -50, 0), (50, 50, 100)),
    'pebble.nif': box_nif((-10, -10, 0), (10, 10, 20)),     # 20 u: under the limit
    'step.nif': box_nif((-15, -15, 0), (15, 15, 30)),       # 30 u: over it
    'thin.nif': box_nif((-10, -10, 0), (10, 10, 300)),      # high, but no horizontal side of 24
    'gate.nif': box_nif((-60, -10, 0), (60, 10, 200), layer=1, motion=4),
    'bridge.nif': box_nif((-60, -60, 0), (60, 60, 40), layer=2),
    'clutter.nif': box_nif((-50, -50, 0), (50, 50, 100), layer=4),
    'slab.nif': box_nif((-128, -128, 0), (128, 128, 8)),   # a floor: large and thin
    'plank.nif': box_nif((-128, -10, 0), (128, 10, 8)),    # thin and narrow: small in two directions
}


def world(extra_refs=(), more_bases=()):
    """a fake scan: an exterior world with the centre cell, its eastern neighbour and a far one"""
    cells = {CELL0: dict(world=WORLD, flags=2, grid=(0, 0), persist=False), CELL1: dict(world=WORLD, flags=2, grid=(1, 0), persist=False),
             CELLR: dict(world=0, flags=1, grid=None, persist=False)}
    names = ['wall', 'rock', 'pebble', 'step', 'thin', 'gate', 'bridge', 'clutter', 'slab', 'plank']
    bases = {200 + i: ('STAT', n, None, n + '.nif') for i, n in enumerate(names)}
    bases.update({300: ('DOOR', 'door', None, 'rock.nif'), 301: ('MISC', 'item', None, 'rock.nif'), 302: ('NPC_', 'actor', None, 'rock.nif'),
                  303: ('STAT', 'bare', None, None), 304: ('STAT', 'gone', None, 'gone.nif')})
    bases.update(more_bases)
    refs = {}
    sc = dict(order=list(ORDER), cells=cells, bases=bases, refs=refs, states={}, want={CELL0, CELL1, CELLR})
    for rk, ref in enumerate(extra_refs, 0x1000): put(sc, rk, **ref)
    return sc


def put(sc, rk, base, pos=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0), scale=1.0, cell=CELL0, flags=0, actor=False, ep=None):
    base = {'wall': 200, 'rock': 201, 'pebble': 202, 'step': 203, 'thin': 204, 'gate': 205, 'bridge': 206, 'clutter': 207, 'slab': 208, 'plank': 209}.get(base, base)
    sc['refs'][rk] = (cell, flags, actor, base, tuple(pos), tuple(rot), scale, ep, None, None, 1, 0, 0)


@unittest.skipIf(np is None, 'numpy / scipy')
class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(); self.addCleanup(self.tmp.cleanup)
        os.makedirs(os.path.join(self.tmp.name, 'meshes'))
        for n, data in MODELS.items():
            with open(os.path.join(self.tmp.name, 'meshes', n), 'wb') as f: f.write(data)

    def source(self): return bsa.Source([self.tmp.name], [])

    def build(self, sc, unit=('x', WORLD, 0, 0), win=0, min_solid=None, lo=None, hi=None):
        s = solids.Solids(sc, 'T', min_solid, source=self.source())
        extra, add = s.build(unit, win, ['skyrim.esm'], lo, hi)
        p = os.path.join(self.tmp.name, 's.mfoenv')
        fmt.write(p, dict(name='t', **add), [], fmt.Strings(), [], [], [], [], [], [], None, [], [], [], extra=extra)
        e = fmt.read(p); e['path'] = p
        e['inst'] = {}
        for r in e['soli']: e['inst'][r[0] & 0xFFFFFF] = dict(row=r, path=e['sstr'](e['solm'][r[2]][0]), min=r[10:13], max=r[13:16])
        return e


class Placement(Base):
    def assertBox(self, inst, lo, hi):
        for a, b in zip(tuple(inst['min']) + tuple(inst['max']), tuple(lo) + tuple(hi)): self.assertAlmostEqual(a, b, delta=0.6)

    def test_rotation_about_z_turns_clockwise(self):
        e = self.build(world([dict(base='wall', pos=(1000, 1000, 0), rot=(0, 0, math.pi / 2))]))
        self.assertBox(e['inst'][0x1000], (990, 800, 0), (1010, 1000, 300))        # the +x arm now points to -y

    def test_rotation_order(self):
        rot = (0.3, 0.5, 1.1)

        def about(axis, a):
            c, s = math.cos(a), math.sin(a)
            return np.array([[[1, 0, 0], [0, c, -s], [0, s, c]], [[c, 0, s], [0, 1, 0], [-s, 0, c]], [[c, -s, 0], [s, c, 0], [0, 0, 1]]][axis])
        m = about(0, -rot[0]) @ about(1, -rot[1]) @ about(2, -rot[2])            # Z first, then Y, then X, all clockwise
        corners = np.array([(x, y, z) for x in (0, 200) for y in (-10, 10) for z in (0, 300)]) @ m.T
        e = self.build(world([dict(base='wall', rot=rot)]))
        self.assertBox(e['inst'][0x1000], corners.min(axis=0), corners.max(axis=0))

    def test_ref_scale(self):
        e = self.build(world([dict(base='wall', pos=(1000, 1000, 5), scale=2.0)]))
        self.assertBox(e['inst'][0x1000], (1000, 980, 5), (1400, 1020, 605))
        self.assertAlmostEqual(e['soli'][0][9], 2.0)

    def test_each_instance_names_its_own_model_and_models_are_stored_once(self):
        e = self.build(world([dict(base='wall', pos=(100, 100, 0)), dict(base='rock', pos=(600, 600, 0)), dict(base='wall', pos=(900, 900, 0))]))
        self.assertEqual([len(e['solm']), len(e['soli'])], [2, 3])
        for i in e['soli']:
            m = e['solm'][i[2]]; v = np.array(e['solv'][m[1]:m[1] + m[2]])
            w = solids.placed(v, i[3:6], i[6:9], i[9])
            self.assertBox(dict(min=i[10:13], max=i[13:16]), w.min(axis=0), w.max(axis=0))
        self.assertEqual([e['inst'][k]['path'] for k in (0x1000, 0x1001, 0x1002)], ['meshes\\wall.nif', 'meshes\\rock.nif', 'meshes\\wall.nif'])
        self.assertEqual(e['meta']['solids']['tris'], len(e['solt']))


class Selection(Base):
    def test_only_enabled_solid_kinds(self):
        sc = world([dict(base='rock', pos=(500, 500, 0)), dict(base='rock', flags=0x800), dict(base=300), dict(base=301),
                    dict(base=302, actor=True), dict(base=303), dict(base=304)])
        e = self.build(sc)
        self.assertEqual(sorted(e['inst']), [0x1000])
        c = e['meta']['solids']
        self.assertEqual((c['noModel'], c['missingRefs'], c['missingModels']), (1, 1, 1))

    def test_enable_parent(self):
        sc = world([dict(base='rock', flags=0x800, pos=(3000, 0, 0)), dict(base='rock', ep=(0x1000, 0)), dict(base='rock', ep=(0x1000, 1))])
        self.assertEqual(sorted(self.build(sc)['inst']), [0x1002])

    def test_ring(self):
        sc = world([dict(base='rock', pos=(100, 100, 0)), dict(base='rock', pos=(7000, 100, 0), cell=CELL1),     # 2904 u outside the window
                    dict(base='rock', pos=(9000, 100, 0), cell=CELL1),                                              # past the ring
                    dict(base='wall', pos=(8100, 100, 0), rot=(0, 0, math.pi), cell=CELL1)])                        # origin outside, shape reaches in
        self.assertEqual(sorted(self.build(sc)['inst']), [0x1000, 0x1001, 0x1003])

    def test_ring_follows_the_navmesh_bounds(self):
        sc = world([dict(base='rock', pos=(9000, 100, 0), cell=CELL1)])
        self.assertEqual(len(self.build(sc)['soli']), 0)
        self.assertEqual(len(self.build(sc, lo=(0, 0, 0), hi=(6000, 100, 0))['soli']), 1)

    def test_interior_is_the_cell_alone(self):
        sc = world([dict(base='rock', cell=CELLR, pos=(99999, 0, 0)), dict(base='rock', cell=CELL0)])
        self.assertEqual(sorted(self.build(sc, unit=('i', CELLR))['inst']), [0x1000])

    def test_min_solid(self):
        sc = world([dict(base='rock', pos=(100, 100, 0)), dict(base='pebble', pos=(300, 100, 0)), dict(base='step', pos=(500, 100, 0)),
                    dict(base='thin', pos=(700, 100, 0)), dict(base='pebble', pos=(900, 100, 0), scale=2.0)])
        e = self.build(sc)
        self.assertEqual(sorted(e['inst']), [0x1000, 0x1002, 0x1004])
        self.assertEqual((e['meta']['minSolid'], e['meta']['solids']['tooSmall']), (24.0, 2))
        self.assertEqual(sorted(self.build(sc, min_solid=256.0)['inst']), [])

    def test_a_large_thin_piece_is_a_floor(self):
        sc = world([dict(base='slab', pos=(200, 200, 300)), dict(base='pebble', pos=(600, 100, 0)), dict(base='plank', pos=(900, 100, 0))])
        e = self.build(sc)
        self.assertEqual(sorted(e['inst']), [0x1000])
        self.assertEqual((e['meta']['minSolid'], e['meta']['minFlat'], e['meta']['solids']['tooSmall']), (24.0, 24.0, 2))

    def test_layer_off_the_list_is_no_solid(self):
        e = self.build(world([dict(base='clutter', pos=(100, 100, 0))]))
        self.assertEqual((len(e['soli']), e['meta']['solids']['noSolid'], e['meta']['solids']['skippedLayerTris']), (0, 1, {'4': 12}))

    def test_animated_marks(self):
        e = self.build(world([dict(base='gate', pos=(100, 100, 0)), dict(base='bridge', pos=(600, 100, 0)), dict(base='rock', pos=(900, 100, 0))]))
        for k, marked in ((0x1000, True), (0x1001, True), (0x1002, False)):
            m = e['solm'][e['inst'][k]['row'][2]]
            self.assertEqual(bool(m[5] & 4), marked)
            self.assertEqual({t[5] for t in e['solt'][m[3]:m[3] + m[4]]}, {1 if marked else 0})
        self.assertEqual(e['meta']['solids']['animatedInstances'], 2)

    def test_ids_of_a_plugin_that_only_solids_come_from(self):
        sc = world([dict(base='rock')]); put(sc, (1 << 24) | 7, 'rock', pos=(500, 0, 0))
        e = self.build(sc)
        self.assertEqual(e['solp'], ['skyrim.esm', 'mod.esp'])
        self.assertEqual([r[0] for r in e['soli']], [0x1000, (1 << 24) | 7])


def mover(z, points=((0, 0, 0), (300, 0, 0)), flags=0x48, kind=1, static_too=False):
    """a root, a controlled node z above it that carries a box body; static_too: a second, unmoved body on the ground"""
    half = 40 / H
    blocks = [('BSFadeNode', N.node(kids=[1, 8] if static_too else [1])), ('NiNode', N.node(ctl=4, coll=2, t=(0, 0, z))),
              ('bhkCollisionObject', N.collision(3)), ('bhkRigidBody', N.body(7, 2, motion=4)),
              ('NiTransformController', N.controller(5, flags)), ('NiTransformInterpolator', N.interpolator(6)),
              ('NiTransformData', N.transform_data(points, kind)), ('bhkBoxShape', N.box((half, half, half)))]
    if static_too: blocks += [('NiNode', N.node(coll=9, t=(0, 0, z))), ('bhkCollisionObject', N.collision(10)), ('bhkRigidBody', N.body(7, 1))]
    return N.nif(blocks)


@unittest.skipIf(np is None, 'numpy / scipy')
class Flyers(unittest.TestCase):
    def read(self, data):
        m = nifcol.read(data); self.assertEqual((m.error, dict(m.failed), dict(m.notes)), (None, {}, {}))
        return len(m.tris), m.flyers

    def test_a_body_carried_about_above_the_origin_is_no_wall(self):
        for kind in (1, 2, 3):
            self.assertEqual(self.read(mover(500, kind=kind)), (0, 12))

    def test_everything_else_stays(self):
        self.assertEqual(self.read(mover(10)), (12, 0))                                  # reaches under the origin
        self.assertEqual(self.read(mover(500, points=((5, 5, 5), (5, 5, 5)))), (12, 0))     # turns or stands: no travel
        self.assertEqual(self.read(mover(500, flags=0x4C)), (12, 0))                      # clamped: plays once and rests
        self.assertEqual(self.read(mover(500, flags=0x40)), (12, 0))                      # not running
        self.assertEqual(self.read(mover(500, static_too=True)), (24, 0))                 # one unmoved solid keeps the model whole


class Files(Base):
    """the export and the append road, against a file written without solids"""

    def make(self):
        import scan, library, export, test_envextract as T
        d = os.path.join(self.tmp.name, 'esm'); os.makedirs(d); T.build_world(d)
        order = ['master.esm', 'override.esp']
        sc = scan.scan_set(order, {n: os.path.join(d, n) for n in order}, procs=1, log=lambda *a: None)
        unit = ('i', next(iter(sc['cells']))); by = library.ref_features(sc, {unit: {}}, 256.0)
        sc['bases'][200] = ('STAT', 'rock', None, 'rock.nif'); put(sc, 0x2000, 200, cell=unit[1], pos=(50, 50, 0))
        sc['bases'][201] = ('STAT', 'odd', None, 'odd.nif'); put(sc, (1 << 24) | 0x2001, 201, cell=unit[1], rot=(0.1, 0.2, 0.3))
        groups = {unit: list(sc['navm'])}
        plain = os.path.join(self.tmp.name, 'plain.mfoenv'); full = os.path.join(self.tmp.name, 'full.mfoenv')
        export.export(sc, unit, groups, by, 'interior_small', {}, plain, 'T')
        export.export(sc, unit, groups, by, 'interior_small', {}, full, 'T', solids=solids.Solids(sc, 'T', source=self.source()))
        return sc, plain, full

    def test_old_sections_keep_their_bytes_and_both_roads_agree(self):
        sc, plain, full = self.make()
        a = {s[0]: s[1:] for s in fmt.sections(open(plain, 'rb').read())}; b = {s[0]: s[1:] for s in fmt.sections(open(full, 'rb').read())}
        self.assertEqual(sorted(set(b) - set(a)), sorted(fmt.SOLID_TAGS))
        for t in a:
            if t != b'META': self.assertEqual(a[t], b[t], t)
        m = json.loads(b[b'META'][0]); self.assertEqual([m.pop(k) is not None for k in ('solidsVersion', 'minSolid', 'minFlat', 'solids')], [True] * 4)
        self.assertEqual(m, json.loads(a[b'META'][0]))
        self.assertEqual(len(fmt.read(full)['soli']), 2)
        out = os.path.join(self.tmp.name, 'appended.mfoenv'); s = solids.Solids(sc, 'T', source=self.source()); s.append(plain, out)
        self.assertEqual(open(out, 'rb').read(), open(full, 'rb').read())
        s.append(out, out + '2'); self.assertEqual(open(out + '2', 'rb').read(), open(out, 'rb').read())      # solids are replaced, not doubled

    def test_append_refuses_a_stale_file(self):
        sc, plain, _full = self.make()
        for k, r in list(sc['refs'].items()): sc['refs'][k] = r[:4] + ((r[4][0] + 100, r[4][1], r[4][2]),) + r[5:]
        with self.assertRaises(ValueError): solids.Solids(sc, 'T', source=self.source()).append(plain, plain + '.x')

    def test_stale_rows(self):
        sc, plain, _full = self.make(); s = solids.Solids(sc, 'T', source=self.source())
        rk = next(k for k, r in sc['refs'].items() if k < 0x1000)      # a ref of the file's REFS
        r = sc['refs'][rk]; row = (rk, r[3], r[4], r[5], r[6], R.start_disabled(sc, rk))
        self.assertFalse(s.disagrees(*row))
        for i, other in ((1, r[3] + 1), (2, (r[4][0], r[4][1], r[4][2] + 1)), (3, (r[5][0], r[5][1], r[5][2] + 0.01)), (4, r[6] + 0.01), (5, not row[5])):
            self.assertTrue(s.disagrees(*row[:i], other, *row[i + 1:]), i)
        self.assertEqual(fmt.read(_full)['meta']['solids']['staleRefs'], 0)

    def test_the_stale_count_reaches_meta(self):
        sc, plain, _full = self.make()
        for k, r in list(sc['refs'].items()):
            if k < 0x1000: sc['refs'][k] = r[:5] + ((r[5][0], r[5][1], r[5][2] + 0.5),) + r[6:]
        n = len(fmt.read(plain)['refs'])
        with self.assertRaises(ValueError): solids.Solids(sc, 'T', source=self.source()).append(plain, plain + '.x')
        with mock.patch.object(solids, 'STALE_SHARE', 1.0): add = solids.Solids(sc, 'T', source=self.source()).append(plain, plain + '.x')
        self.assertGreater(add['solids']['staleRefs'], 0); self.assertLessEqual(add['solids']['staleRefs'], n)
        self.assertEqual(fmt.read(plain + '.x')['meta']['solids'], add['solids'])

    def test_newer_plugins(self):
        where = {}
        for name, t in (('Old.esm', 1000), ('New.esp', 3000)):
            path = where[name.lower()] = os.path.join(self.tmp.name, name); open(path, 'w').close(); os.utime(path, (t, t))
        self.assertEqual(solids.newer_plugins(where, ['Old.esm', 'New.esp'], 2000), ['New.esp'])

    def test_cpp_reader(self):
        if not shutil.which('g++'): self.skipTest('no g++')
        _sc, plain, full = self.make()
        exe = os.path.join(self.tmp.name, 'chk')
        r = subprocess.run(['g++', '-std=c++17', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined', os.path.join(HERE, 'envfile_check.cpp'), '-o', exe], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr[:2000])
        r = subprocess.run([exe, full, '4000'], capture_output=True, text=True); self.assertEqual(r.returncode, 0, r.stdout + r.stderr[:2000])
        self.assertIn('solid models 2, instances 2, box misses 0', r.stdout)
        self.assertNotIn('accepted\n', r.stdout.replace('(only full-length)', ''))
        r = subprocess.run([exe, plain, '100'], capture_output=True, text=True); self.assertIn('solid models 0, instances 0', r.stdout)
        # every index of the solid sections is checked: one bad value per check must be refused
        with open(full, 'rb') as f: raw = f.read()
        n = struct.unpack_from('<I', raw, 12)[0]
        at = {}
        for i in range(n):
            tag, off, cnt, rec = struct.unpack_from('<4sIII', raw, 16 + 16 * i); at[tag] = (off, 16 + 16 * i)
        bad = dict(model_path=(at[b'SOLM'][0], 10 ** 6), vert_base=(at[b'SOLM'][0] + 4, 1), vert_count=(at[b'SOLM'][0] + 8, 10 ** 6),
                   tri_base=(at[b'SOLM'][0] + 12, 1), tri_count=(at[b'SOLM'][0] + 16, 10 ** 6), tri_vertex=(at[b'SOLT'][0], 10 ** 6),
                   inst_ref_plugin=(at[b'SOLI'][0], 200 << 24), inst_base_plugin=(at[b'SOLI'][0] + 4, 200 << 24), inst_model=(at[b'SOLI'][0] + 8, 2),
                   inst_pos=(at[b'SOLI'][0] + 12, 0x7FC00000), plugin_name=(at[b'SOLP'][0], 10 ** 6), vert_nan=(at[b'SOLV'][0], 0x7FC00000),
                   section_missing=(at[b'SOLV'][1], struct.unpack('<I', b'XXXX')[0]),
                   layer=(at[b'SOLT'][0] + 12, 64), part=(at[b'SOLT'][0] + 12, 1 | 2 << 8))          # u8 layer, u8 part, u16 flags
        for what, (off, value) in bad.items():
            b = bytearray(raw); struct.pack_into('<I', b, off, value)
            q = os.path.join(self.tmp.name, what)
            with open(q, 'wb') as f: f.write(b)
            r = subprocess.run([exe, q, '0'], capture_output=True, text=True)
            self.assertTrue(r.returncode == 1 and 'load failed' in r.stdout, what + ': ' + r.stdout + r.stderr[:500])


class Check(Base):
    """solidcheck: a link to nothing is a note; a block that does not decode is a failure and is named"""

    def run_check(self, data):
        with open(os.path.join(self.tmp.name, 'meshes', 'odd.nif'), 'wb') as f: f.write(data)
        sc = world([dict(base=210)], more_bases={210: ('STAT', 'odd', None, 'odd.nif')}); lines = []
        with mock.patch.object(bsa.Source, 'for_set', return_value=self.source()): r = solids.check(sc, 'T', log=lines.append)
        return r, '\n'.join(lines)

    def test_exit_of_the_command(self):
        import envextract, scan
        for found, code in ((dict(failed=0, unknown=0, errorFiles=0), 0), (dict(failed=1, unknown=0, errorFiles=0), 1)):
            with mock.patch.object(scan, 'load'), mock.patch.object(solids, 'check', return_value=found), mock.patch.object(envextract, '_warn_newer'):
                with self.assertRaises(SystemExit) as got: envextract.cmd_solidcheck(mock.Mock(set='T'))
            self.assertEqual(got.exception.code, code)

    def test_a_link_to_no_collision_object_is_a_note(self):
        half = 40 / H; box = ('bhkBoxShape', N.box((half, half, half)))
        for coll, note in ((0, 'collision link to a node'), (99, 'collision link outside the file'), (-7, 'collision link outside the file')):
            r, text = self.run_check(N.nif([('BSFadeNode', N.node(coll=coll))]))
            self.assertEqual(r, dict(failed=0, unknown=0, errorFiles=0), coll); self.assertIn(note, text); self.assertNotIn('odd.nif', text)

    def test_an_empty_shape_reference_and_a_controller_root(self):
        half = 40 / H
        data = N.nif([('BSFadeNode', N.node(coll=1)), ('bhkCollisionObject', N.collision(2)), ('bhkRigidBody', N.body(3)),
                      ('bhkListShape', N.listshape([4, -1])), ('bhkBoxShape', N.box((half, half, half))),
                      ('NiTransformController', N.controller(-1))], roots=(0, 5))
        r, text = self.run_check(data)
        self.assertEqual(r, dict(failed=0, unknown=0, errorFiles=0)); self.assertIn('empty shape reference', text)
        self.assertEqual(len(nifcol.read(data).tris), 12)

    def test_a_block_that_does_not_decode_fails_by_name(self):
        r, text = self.run_check(N.simple([('bhkBoxShape', N.box((1, 1, 1)) + b'x')]))
        self.assertEqual(r['failed'], 1); self.assertIn('odd.nif  refs 1: failed', text)
        r, text = self.run_check(N.simple([('bhkPlaneShape', bytes(40))]))
        self.assertEqual(r['unknown'], 1); self.assertIn('odd.nif  refs 1: failed none unknown', text)
        r, text = self.run_check(b'not a model')
        self.assertEqual(r['errorFiles'], 1); self.assertIn('odd.nif', text)


class NavCheck(Base):
    """navcheck: a navmesh of two triangles over a floor slab"""
    QUAD = [(0.0, 0.0), (200.0, 0.0), (200.0, 200.0), (0.0, 200.0)]

    def place(self, refs, z=0.0, land=(), worlds=(), name='p.mfoenv'):
        sc = world(refs, more_bases={210: ('STAT', 'odd', None, 'odd.nif')})
        extra, add = solids.Solids(sc, 'T', source=self.source()).build(('x', WORLD, 0, 0), 0, ['skyrim.esm'])
        mesh = (1, CELL0, WORLD, 0, 0, 0, 4, 0, 2, 0, 0, 0, 0, 0.0, 0.0, z, 200.0, 200.0, z)
        p = os.path.join(self.tmp.name, name)
        fmt.write(p, dict(name='t', set='T', worlds=list(worlds), **add), [], fmt.Strings(), [mesh], [(x, y, z) for x, y in self.QUAD],
                  [(0, 1, 2, -1, -1, 1, 0, 0), (0, 2, 3, 0, -1, -1, 0, 0)], [], [], [], None, [], [], list(land), extra=extra)
        return p

    def nav(self, *paths):
        import solidnav
        lines = []; return solidnav.run(list(paths), 1, lines.append), '\n'.join(lines)

    def test_a_floor_passes_and_none_fails(self):
        floor = self.place([dict(base='slab', pos=(100, 100, -8))])
        code, text = self.nav(floor); self.assertEqual(code, 0, text); self.assertIn('100.0%', text); self.assertIn('control not judged', text)
        bare = self.place([dict(base='slab', pos=(100, 100, -200))], name='q.mfoenv')
        code, text = self.nav(floor, bare); self.assertEqual(code, 1, text); self.assertIn('q.mfoenv: floor under', text); self.assertNotIn('p.mfoenv: floor', text)

    def test_a_wall_across_the_walk_line_cuts(self):
        import solidnav
        p = self.place([dict(base='slab', pos=(100, 100, -8)), dict(base='wall', pos=(100, 100, 0), rot=(0, 0, math.pi * 0.75))])
        m = solidnav.Place(p).measure(); self.assertEqual(m['cut'], (1, 1))
        code, text = self.nav(p); self.assertEqual(code, 1, text); self.assertIn('walk lines cut', text)

    def test_a_gate_and_the_terrain_cut_no_line(self):
        import solidnav
        p = self.place([dict(base='slab', pos=(100, 100, -8)), dict(base='gate', pos=(100, 100, 0), rot=(0, 0, math.pi * 0.75))])
        self.assertEqual(solidnav.Place(p).measure()['cut'], (0, 1))
        ridge = [(0, 0) + tuple(-500.0 if x == 0 else 500.0 for _y in range(33) for x in range(33))]   # a slope that crosses the line's height
        self.assertEqual(solidnav.Place(self.place([], land=ridge)).measure()['cut'], (0, 1))

    def test_headroom(self):
        import solidnav
        m = solidnav.Place(self.place([dict(base='slab', pos=(100, 100, -8)), dict(base='slab', pos=(100, 100, 80))])).measure()
        self.assertEqual((m['floor'], m['head']), ((2, 2), (2, 2)))

    def test_terrain_is_floor_except_under_a_parents_land(self):
        land = [(0, 0) + (0.0,) * 1089]
        code, text = self.nav(self.place([], land=land, worlds=[dict(useParentLand=False)])); self.assertEqual(code, 0, text)
        code, text = self.nav(self.place([], land=land, worlds=[dict(useParentLand=True)])); self.assertEqual(code, 1, text)

    def test_control(self):
        """a floor to one side of its origin, turned a quarter: the transposed rotation puts it to the other side"""
        import solidnav
        big = box_nif((0, -150, -8), (300, 150, 0))
        with open(os.path.join(self.tmp.name, 'meshes', 'odd.nif'), 'wb') as f: f.write(big)
        ref = dict(base=210, pos=(100, 250, 0), rot=(0, 0, math.pi / 2))
        code, text = self.nav(self.place([ref] * 99)); self.assertIn('control not judged: 99 turned', text)
        p = self.place([ref] * 100)
        code, text = self.nav(p); self.assertEqual(code, 0, text); self.assertIn('clearly worse', text)
        with mock.patch.object(solidnav.Place, 'measure', lambda self, transposed=False: dict(floor=(2, 2), head=(0, 2), cut=(0, 1))):
            code, text = self.nav(p); self.assertEqual(code, 1, text); self.assertIn('not clearly worse', text)

    def test_a_file_without_solids_fails(self):
        p = os.path.join(self.tmp.name, 'n.mfoenv')
        fmt.write(p, dict(name='t'), [], fmt.Strings(), [], [], [], [], [], [], None, [], [], [])
        code, text = self.nav(p); self.assertEqual(code, 1); self.assertIn('no solid sections', text)


if __name__ == '__main__': unittest.main()
