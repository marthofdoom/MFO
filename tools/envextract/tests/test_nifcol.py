"""nifcol on synthetic NIF bytes: every shape type, transforms, meshes, both streams, the layer list, what is counted."""
import math, os, re, subprocess, sys, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [os.path.dirname(HERE), HERE]
try:
    import numpy as np, nifcol
    import nifsynth as S
except ImportError: nifcol = None

K = 1 / 0.0142875          # Havok -> game units


@unittest.skipIf(nifcol is None, 'numpy / scipy not installed')
class Base(unittest.TestCase):
    def read(self, data, ok=True):
        m = nifcol.read(data)
        if ok: self.assertEqual((m.error, dict(m.failed), dict(m.unknown)), (None, {}, {}))
        return m

    def one(self, *shape_blocks, **kw): return self.read(S.simple(shape_blocks, **kw))

    def close(self, a, b, tol=0.02):
        a, b = np.asarray(a, float), np.asarray(b, float)
        self.assertEqual(a.shape, b.shape); self.assertLess(np.abs(a - b).max(), tol, '%s != %s' % (a.tolist(), b.tolist()))

    def box_is(self, m, lo, hi, tol=0.05):
        b = m.bounds(); self.assertIsNotNone(b); self.close(b[0], lo, tol); self.close(b[1], hi, tol)

    def normals(self, m):
        v = m.verts.astype(float)[m.tris]; return np.cross(v[:, 1] - v[:, 0], v[:, 2] - v[:, 0])

    def outward(self, m):
        v = m.verts.astype(float)[m.tris]; mid = v.reshape(-1, 3).mean(axis=0)
        self.assertGreater(((v.mean(axis=1) - mid) * self.normals(m)).sum(axis=1).min(), 0)


class Shapes(Base):
    def test_both_streams(self):
        for stream in (83, 100):
            m = self.one(('bhkBoxShape', S.box((1, 2, 3))), stream=stream)
            self.assertEqual((m.stream, len(m.tris), m.bodies), (stream, 12, 1))
            self.box_is(m, (-K, -2 * K, -3 * K), (K, 2 * K, 3 * K)); self.outward(m)
            self.assertEqual(set(m.layers.tolist()), {1})

    def test_sphere(self):
        m = self.one(('bhkSphereShape', S.sphere(2.0)))
        self.assertEqual(len(m.tris), 20); self.close(np.linalg.norm(m.verts, axis=1), np.full(len(m.verts), 2 * K)); self.outward(m)

    def test_capsule_and_cylinder(self):
        m = self.one(('bhkCapsuleShape', S.capsule((0, 0, 0), (0, 0, 2), 0.5)))
        b = m.bounds(); self.close((b[0][2], b[1][2]), (-0.5 * K, 2.5 * K)); self.close(b[1][:2], (0.5 * K, 0.5 * K), 0.1); self.outward(m)
        m = self.one(('bhkCylinderShape', S.cylinder((0, 0, 0), (0, 0, 2), 0.5)))
        b = m.bounds(); self.close((b[0][2], b[1][2]), (0, 2 * K)); self.assertEqual(len(m.tris), 32); self.outward(m)

    def test_convex_hull(self):
        cube = [(x, y, z) for x in (0, 1) for y in (0, 2) for z in (0, 3)] + [(0.5, 1, 1.5)]      # an inner point adds nothing
        m = self.one(('bhkConvexVerticesShape', S.convex(cube)))
        self.assertEqual(len(m.tris), 12); self.box_is(m, (0, 0, 0), (K, 2 * K, 3 * K)); self.outward(m)
        flat = self.one(('bhkConvexVerticesShape', S.convex([(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)])))
        self.assertEqual(len(flat.tris), 2)
        self.assertAlmostEqual(float(np.linalg.norm(self.normals(flat), axis=1).sum()) / 2, K * K, delta=1)

    def test_list_mopp_transforms(self):
        for kind in ('bhkTransformShape', 'bhkConvexTransformShape'):
            m = self.one(('bhkMoppBvTreeShape', S.mopp(4)), ('bhkListShape', S.listshape([5, 7])),
                         (kind, S.transform(6, S.ROTZ, (10, 0, 0))), ('bhkBoxShape', S.box((2, 1, 1))), ('bhkBoxShape', S.box((1, 1, 1))))
            self.assertEqual(len(m.tris), 24)
            self.box_is(m, (-K, -2 * K, -K), (11 * K, 2 * K, K))     # the long side turned to y, moved along x

    def test_packed(self):
        verts = [(0, 0, 0), (1, 0, 0), (0, 2, 0)]
        for half in (False, True):
            m = self.one(('bhkPackedNiTriStripsShape', S.packed_shape(4, (1, 1, 2))), ('hkPackedNiTriStripsData', S.packed_data(verts, [(0, 1, 2)], half)))
            self.close(m.verts[m.tris[0]], np.array(verts) * K)

    def test_nistrips_in_game_units(self):
        verts = [(0, 0, 0), (100, 0, 0), (0, 100, 0), (100, 100, 0)]
        m = self.one(('bhkNiTriStripsShape', S.nistrips_shape([4])), ('NiTriStripsData', S.nistrips_data(verts, [(0, 1, 2, 3)])))
        self.assertEqual(len(m.tris), 2); self.box_is(m, (0, 0, 0), (100, 100, 0))
        self.assertGreater((self.normals(m)[:, 2]).min(), 0)         # every second triangle of a strip is turned back


class Compressed(Base):
    V = [(0, 0, 0), (1000, 0, 0), (0, 1000, 0), (1000, 1000, 0), (0, 2000, 0), (5000, 0, 0), (6000, 0, 0), (5000, 1000, 0)]

    def mesh(self, **kw):
        return self.one(('bhkCompressedMeshShape', S.cmesh(4)), ('bhkCompressedMeshShapeData', S.cmesh_data(**kw)))

    def tri_set(self, m): return sorted(tuple(map(tuple, np.round(m.verts[t] / K, 2).tolist())) for t in m.tris)

    def test_big_triangles(self):
        m = self.mesh(big=[(0, 0, 0), (4, 0, 0), (0, 4, 0)], bigtris=[(0, 1, 2)])
        self.close(m.verts[m.tris[0]], np.array([(0, 0, 0), (4, 0, 0), (0, 4, 0)]) * K)

    def test_chunk_strips_list_and_offset(self):
        # one strip of five points (three triangles), a strip of three, then one single triangle
        chunk = dict(offset=(10, 20, 30), verts=self.V, idx=[0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 3], strips=[5, 3])
        m = self.mesh(chunks=[chunk])
        self.assertEqual(len(m.tris), 5); self.assertEqual(dict(m.notes), {})
        def w(*i): return tuple(tuple(round(c / 1000 + o, 2) for c, o in zip(self.V[k], (10, 20, 30))) for k in i)
        self.assertEqual(self.tri_set(m), sorted([w(0, 1, 2), w(2, 1, 3), w(2, 3, 4), w(5, 6, 7), w(0, 1, 3)]))
        self.assertGreater((self.normals(m)[:, 2]).min(), 0)

    def test_chunk_transform_and_instance(self):
        a = dict(verts=self.V[:3], idx=[0, 1, 2], ti=0)
        b = dict(offset=(5, 0, 0), ref=0, ti=1)                       # chunk 0's triangles, placed by chunk 1
        half = math.sqrt(0.5)
        m = self.mesh(chunks=[a, b], transforms=[(0, 0, 0, 0, 0, 0, 1), (0, 0, 7, 0, 0, half, half)])    # 90 degrees about z, up 7
        self.assertEqual(len(m.tris), 2)
        self.close(m.verts[m.tris[1]] / K, [(0, 5, 7), (0, 6, 7), (-1, 5, 7)], 0.01)

    def test_leftover_indices_are_noted(self):
        m = self.mesh(chunks=[dict(verts=self.V[:3], idx=[0, 1, 2, 0])])
        self.assertEqual((len(m.tris), dict(m.notes)), (1, {'loose indices left over': 1}))

    def test_bad_index_fails(self):
        m = self.read(S.simple([('bhkCompressedMeshShape', S.cmesh(4)), ('bhkCompressedMeshShapeData', S.cmesh_data(chunks=[dict(verts=self.V[:3], idx=[0, 1, 9])]))]), ok=False)
        self.assertEqual((len(m.tris), dict(m.failed)), (0, {'bhkCompressedMeshShapeData': 1}))


class Scene(Base):
    def scene(self, bt='bhkRigidBodyT', q=(0, 0, 0, 1), t=(1, 0, 0), root=((900, 900, 900), S.ROTZ)):
        return self.read(S.nif([('BSFadeNode', S.node([1], t=root[0], r=root[1], s=3.0)), ('NiNode', S.node([2], t=(100, 0, 0), r=S.ROTZ)),
                                ('NiNode', S.node(t=(10, 0, 0), s=2.0, coll=3)), ('bhkCollisionObject', S.collision(4, 2)),
                                (bt, S.body(5, t=t, q=q, constraints=[-1, -1])), ('bhkBoxShape', S.box((1, 2, 3)))]))

    def test_nested(self):
        # box +-(1,2,3) Havok, body +1 x -> times K -> the inner node (x2, +10 x) -> the middle node (turned 90 about z, +100 x); root ignored
        m = self.scene()
        self.box_is(m, (100 - 4 * K, 10 + 0, -6 * K), (100 + 4 * K, 10 + 4 * K, 6 * K))

    def test_body_rotation_and_plain_body(self):
        half = math.sqrt(0.5)
        m = self.scene(q=(0, 0, half, half), t=(0, 0, 0))           # the body turns the box back again
        self.box_is(m, (100 - 2 * K, 10 - 4 * K, -6 * K), (100 + 2 * K, 10 + 4 * K, 6 * K))
        m = self.scene(q=(half, 0, 0, half), t=(0, 0, 0))           # about x: y and z swap
        self.box_is(m, (100 - 6 * K, 10 - 2 * K, -4 * K), (100 + 6 * K, 10 + 2 * K, 4 * K))
        m = self.scene(bt='bhkRigidBody', t=(50, 50, 50), q=(half, 0, 0, half))      # a plain body's own transform is not applied
        self.box_is(m, (100 - 4 * K, 10 - 2 * K, -6 * K), (100 + 4 * K, 10 + 2 * K, 6 * K))

    def test_switch_shows_one_child(self):
        kid = lambda x: S.node(t=(x, 0, 0), coll=4)
        m = self.read(S.nif([('NiSwitchNode', S.av() + S.refs([1, 2]) + S.refs([]) + S.p('HI', 0, 1)), ('NiNode', kid(0)), ('NiNode', kid(5000)),
                             ('bhkBoxShape', S.box((1, 1, 1))), ('bhkCollisionObject', S.collision(5)), ('bhkRigidBody', S.body(3))]))
        self.box_is(m, (5000 - K, -K, -K), (5000 + K, K, K))

    def test_property_roots_are_not_walked(self):
        m = self.read(S.nif([('BSXFlags', bytes(8))]))
        self.assertEqual(len(m.tris), 0)
        m = self.read(S.nif([('BSFadeNode', S.node()), ('BSLightingShaderProperty', bytes(5)), ('NiAlphaProperty', bytes(5))], roots=(0, 1, 2)))


class Counted(Base):
    def test_wrong_size_block(self):
        for bad in (S.box((1, 1, 1)) + b'\0', S.box((1, 1, 1))[:-1]):
            m = self.read(S.simple([('bhkListShape', S.listshape([4, 5])), ('bhkBoxShape', bad), ('bhkSphereShape', S.sphere(1))]), ok=False)
            self.assertEqual((dict(m.failed), len(m.tris)), ({'bhkBoxShape': 1}, 20))      # named, and the sphere beside it still read
        m = self.read(S.nif([('BSFadeNode', S.node() + b'\0')]), ok=False)
        self.assertEqual(dict(m.failed), {'BSFadeNode': 1})

    def test_shape_cycle_ends(self):
        m = self.read(S.simple([('bhkListShape', S.listshape([3, 3, 4])), ('bhkSphereShape', S.sphere(1))]), ok=False)
        self.assertEqual((dict(m.failed), len(m.tris)), ({'bhkListShape': 2}, 20))

    def test_unknown_shape(self):
        m = self.read(S.simple([('bhkListShape', S.listshape([4, 5])), ('bhkPlaneShape', bytes(40)), ('bhkSphereShape', S.sphere(1))]), ok=False)
        self.assertEqual((dict(m.unknown), dict(m.failed), len(m.tris)), ({'bhkPlaneShape': 1}, {}, 20))
        m = self.read(S.nif([('BSNewKindOfNode', S.node())]), ok=False)
        self.assertEqual(dict(m.unknown), {'node BSNewKindOfNode': 1})

    def test_phantoms(self):
        m = self.read(S.nif([('BSFadeNode', S.node(coll=1)), ('bhkSPCollisionObject', S.collision(2)), ('bhkSimpleShapePhantom', bytes(100))]))
        self.assertEqual((m.phantoms, len(m.tris), m.bodies), (1, 0, 0))

    def test_not_a_nif(self):
        self.assertTrue(nifcol.read(b'nothing').error)
        self.assertTrue(nifcol.read(S.simple([('bhkBoxShape', S.box((1, 1, 1)))])[:-9]).error)
        self.assertTrue(nifcol.read(S.simple([('bhkBoxShape', S.box((1, 1, 1)))], stream=130)).error)


class Layers(Base):
    def test_exactly_the_listed_layers(self):
        kept = []
        for layer in range(47):
            m = self.one(('bhkBoxShape', S.box((1, 1, 1))), layer=layer)
            if len(m.tris): kept.append(layer); self.assertEqual(set(m.layers.tolist()), {layer})
            else: self.assertEqual(dict(m.skipped_layers), {layer: 12})
        self.assertEqual(kept, [1, 2, 9, 10, 13, 17])     # Static AnimStatic Trees Props Terrain Ground

    def test_same_list_as_the_game(self):
        # the DLL's list, the kernel's and this one are one: native/Sightline.cpp holds kSightLayers to the engine's names with a static_assert
        src = os.path.join(HERE, '..', '..', '..', 'native', 'iaus', 'kernel', 'KSolids.h')
        if not os.path.isfile(src): self.skipTest('no native sources beside this tool')
        with open(src, encoding='utf-8') as f: block = re.search(r'kSightLayers\[\]\s*=\s*\{(.*?)\}', f.read(), re.S).group(1)
        self.assertEqual([int(x) for x in block.split(',')], sorted(nifcol.SOLID_LAYERS))


class NoScipy(unittest.TestCase):
    def test_clear_message(self):
        code = "import sys; sys.modules['scipy'] = None; sys.path.insert(0, sys.argv[1])\nimport nifcol"
        r = subprocess.run([sys.executable, '-c', code, os.path.dirname(HERE)], capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0); self.assertIn('nifcol needs numpy and scipy', r.stderr)


class Marks(unittest.TestCase):
    """the notes and marks RC-S2 added (the animated mark itself: test_solids)"""

    def test_scaled_node_over_a_body_is_noted(self):
        data = S.nif([('BSFadeNode', S.node(kids=[1])), ('NiNode', S.node(coll=2, s=2.0)), ('bhkCollisionObject', S.collision(3)),
                      ('bhkRigidBody', S.body(4)), ('bhkBoxShape', S.box((1, 1, 1)))])
        self.assertEqual(dict(nifcol.read(data).notes), {'scaled node over a body': 1})

    def test_compressed_mesh_against_its_own_bounds(self):
        def mesh(bounds=None):
            return S.simple([('bhkCompressedMeshShape', S.cmesh(4)),
                             ('bhkCompressedMeshShapeData', S.cmesh_data(big=[(0, 0, 0), (1, 0, 0), (0, 1, 0)], bigtris=[(0, 1, 2)], bounds=bounds))])
        m = nifcol.read(mesh()); self.assertEqual((dict(m.notes), round(m.bounds_err, 3)), ({}, 0.0))
        m = nifcol.read(mesh(((0, 0, 0), (2, 1, 0)))); self.assertEqual(dict(m.notes), {'compressed mesh outside its stored bounds': 1})
        self.assertAlmostEqual(m.bounds_err, 1 / 0.0142875, 2)
        self.assertEqual(len(m.tris), 1)                                    # noted, the triangles stay


if __name__ == '__main__': unittest.main()
