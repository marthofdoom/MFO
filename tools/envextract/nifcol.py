"""The solid collision of a Skyrim model file, as one triangle soup in model space (game units), each triangle with its Havok layer.
Own reader for NIF 20.2.0.7, BS stream 83 (LE) and 100 (SE); no third party NIF code.

    m = nifcol.read(bsa.Source.for_set('Tuxborn').open_model(path))
    m.verts (N,3) f4   m.tris (M,3) i4   m.layers (M,) u1   m.flags (M,) u1 (TRI_ANIMATED)
    m.flyers (triangles left out: a body the file itself carries away for ever)   m.bounds_err
    m.failed {block type: n}   m.unknown {type: n}   m.skipped_layers {layer: triangles}   m.notes {oddity: n}
    m.phantoms   m.bodies   m.stream   m.error   m.bounds()

Only the blocks that lead to collision are decoded; the header's block size table skips the rest.  Every decoded block must use exactly its
declared size, or it counts in `failed` and gives nothing.  A shape type this reader has no decoder for counts in `unknown`.  Neither is
dropped silently; a file that cannot be read at all sets `error`.

Layout source for every block: the niftools "nif.xml" file format documentation.  The sizes were checked against the block size table of
the files of an installed list (the size equations are the checks below).  Matrix and unit conventions were checked against OBND boxes.
NOT the transform of the root block: the placement of a ref replaces it in the game.
"""
import collections, struct

try:
    import numpy as np
    from scipy.spatial import ConvexHull
except ImportError as e:
    raise ImportError('nifcol needs numpy and scipy (scipy.spatial.ConvexHull builds the convex shapes): pip install numpy scipy (%s)' % e)

# Havok units -> game units.  1 / the game's own world scale 0.0142875 (the float at AE id 188105, SE id 231896; Linux-Native-Tools
# addresses-by-version.md "Havok world scale").
HAVOK_SCALE = 1.0 / 0.0142875

# THE layer list: the layers MFO's own cover rays stop on, native/Sightline.cpp:341-344 (kCover).  Numbers: RE::COL_LAYER
# (CommonLibSSE CollisionLayers.h).  A body on any other layer is not a solid for sight.
SOLID_LAYERS = {1: 'Static', 2: 'AnimStatic', 9: 'Trees', 10: 'Props', 13: 'Terrain', 17: 'Ground'}

NIF_VERSION, USER_VERSION, STREAMS = 0x14020007, 12, (83, 100)

# an animated body: a mover, not a fixed wall.  The motion type is the rigid body block's byte 224 (hkpMotion::MotionType 4 = keyframed).
MOTION_OFFSET, MOTION_KEYFRAMED, LAYER_ANIMSTATIC = 224, 4, 2
TRI_ANIMATED = 1          # Model.flags bit
# NiTimeController flags: bit 3 active, bits 1-2 cycle type (0 = loop)
CTRL_ACTIVE, CTRL_CYCLE_MASK = 0x8, 0x6
KEY_BYTES = {1: (8, 16), 2: (16, 40), 3: (20, 28)}    # NiKeyframeData interpolation type -> (float key, vector key) bytes
BOUNDS_TOL = 4.0          # game units a compressed mesh may differ from its own stored bounds before it is noted

# NiNode and the subclasses of it: type -> the bytes after NiNode's own fields, as a decoder name
NODES = {'NiNode': '', 'BSFadeNode': '', 'BSLeafAnimNode': '', 'RootCollisionNode': '', 'AvoidNode': '', 'NiBSAnimationNode': '',
         'NiBSParticleNode': '', 'NiBillboardNode': 'u16', 'NiSortAdjustNode': 'u32', 'BSValueNode': 'value', 'BSOrderedNode': 'ordered',
         'BSMultiBoundNode': 'multibound', 'BSBlastNode': 'u8x3', 'BSDamageStage': 'u8x3', 'BSDebrisNode': 'u8x3', 'BSRangeNode': 'u8x3',
         'BSTreeNode': 'tree', 'NiSwitchNode': 'switch', 'NiLODNode': 'lod'}
COLLISION_EXTRA = {'bhkCollisionObject': 0, 'bhkBlendCollisionObject': 8}    # blend: two gains after flags and body
PHANTOMS = ('bhkSPCollisionObject', 'bhkPCollisionObject', 'bhkSimpleShapePhantom', 'bhkAabbPhantom')
BODIES = ('bhkRigidBody', 'bhkRigidBodyT')
BOX_TRIS = np.array([(0, 2, 1), (1, 2, 3), (4, 5, 6), (5, 7, 6), (0, 1, 4), (1, 5, 4),
                     (2, 6, 3), (3, 6, 7), (0, 4, 2), (2, 4, 6), (1, 3, 5), (3, 7, 5)], np.int32)    # vertex i: bit 0 x, bit 1 y, bit 2 z
_PHI = (1 + 5 ** 0.5) / 2
ICO_VERTS = np.array([(-1, _PHI, 0), (1, _PHI, 0), (-1, -_PHI, 0), (1, -_PHI, 0), (0, -1, _PHI), (0, 1, _PHI), (0, -1, -_PHI),
                      (0, 1, -_PHI), (_PHI, 0, -1), (_PHI, 0, 1), (-_PHI, 0, -1), (-_PHI, 0, 1)], np.float64) / (1 + _PHI * _PHI) ** 0.5
ICO_TRIS = np.array([(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2), (10, 7, 6), (7, 1, 8),
                     (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10), (8, 6, 7), (9, 8, 1)], np.int32)
PRISM_SIDES = 8
MAX_DEPTH = 64
# a footer may name property, data and controller blocks as roots too (effect stubs, some shrubs): they are no scene objects, they carry
# no collision
NOT_A_ROOT = ('Property', 'Flags', 'Data', 'Controller')


class Bad(Exception):
    """A block that does not decode to its own size, or points at something that is not there."""


class Model:
    def __init__(self):
        self.verts = np.zeros((0, 3), np.float32); self.tris = np.zeros((0, 3), np.int32); self.layers = np.zeros(0, np.uint8)
        self.failed = collections.Counter(); self.unknown = collections.Counter(); self.skipped_layers = collections.Counter()
        self.notes = collections.Counter()      # decoded, but the data was odd
        self.phantoms = 0; self.bodies = 0; self.stream = 0; self.error = None
        self.flags = np.zeros(0, np.uint8); self.flyers = 0
        self.bounds_err = -1.0                  # worst difference (game units) between a compressed mesh and its own stored bounds; -1: none

    def bounds(self):
        """-> (min3, max3) of the solid triangles, or None"""
        if not len(self.tris): return None
        v = self.verts[self.tris.ravel()]
        return v.min(axis=0), v.max(axis=0)


class Cur:
    """A read position inside one block; reading past its end raises."""

    def __init__(self, data, off, size):
        self.d = data; self.p = off; self.end = off + size

    def raw(self, n):
        if n < 0 or self.p + n > self.end: raise Bad('read past the block')
        b = self.d[self.p:self.p + n]; self.p += n
        return b

    def get(self, fmt): return struct.unpack('<' + fmt, self.raw(struct.calcsize('<' + fmt)))
    def u8(self): return self.raw(1)[0]
    def u16(self): return self.get('H')[0]
    def u32(self): return self.get('I')[0]
    def i32(self): return self.get('i')[0]
    def f32(self): return self.get('f')[0]

    def arr(self, dtype, n):
        dt = np.dtype(dtype)
        return np.frombuffer(self.raw(n * dt.itemsize), dt)

    def refs(self): return self.arr('<i4', self.u32()).tolist()

    def done(self):
        if self.p != self.end: raise Bad('%d bytes of the block not read' % (self.end - self.p))


def header(data):
    """-> (stream, [(type, offset, size)], [root block ids])"""
    nl = data.find(b'\n', 0, 64)
    if nl < 0 or not data.startswith(b'Gamebryo File Format'): raise Bad('not a NIF')
    c = Cur(data, nl + 1, len(data) - nl - 1)
    ver, endian, user, nblocks = c.get('IBII')
    if ver != NIF_VERSION or endian != 1 or user != USER_VERSION: raise Bad('NIF version %08X user %d endian %d' % (ver, user, endian))
    stream = c.u32()
    if stream not in STREAMS: raise Bad('BS stream %d' % stream)
    for _ in range(3): c.raw(c.u8())                         # author, process script, export script
    types = [c.raw(c.u32()).decode('latin-1') for _ in range(c.u16())]
    index = c.arr('<u2', nblocks); sizes = c.arr('<u4', nblocks).tolist()
    nstr, _maxlen = c.get('II')
    for _ in range(nstr): c.raw(c.u32())
    c.raw(4 * c.u32())                                       # groups
    blocks = []
    for i, size in enumerate(sizes):
        t = int(index[i]) & 0x7FFF
        if t >= len(types): raise Bad('block type index out of range')
        blocks.append((types[t], c.p, size)); c.raw(size)
    roots = c.refs(); c.done()
    return stream, blocks, roots


def quat_matrix(x, y, z, w):
    n = x * x + y * y + z * z + w * w
    if not n > 1e-12: raise Bad('zero quaternion')
    s = 2.0 / n
    return np.array([(1 - s * (y * y + z * z), s * (x * y - z * w), s * (x * z + y * w)),
                     (s * (x * y + z * w), 1 - s * (x * x + z * z), s * (y * z - x * w)),
                     (s * (x * z - y * w), s * (y * z + x * w), 1 - s * (x * x + y * y))])


def affine(rot=None, trans=(0.0, 0.0, 0.0), scale=1.0):
    m = np.eye(4)
    m[:3, :3] = (np.eye(3) if rot is None else rot) * scale; m[:3, 3] = trans
    return m


def strip_tris(points):
    """A triangle strip -> triangles with one winding (every second one is flipped); degenerate joints are left out."""
    out = []
    for i in range(len(points) - 2):
        a, b, c = points[i], points[i + 1], points[i + 2]
        if a == b or b == c or a == c: continue
        out.append((b, a, c) if i & 1 else (a, b, c))
    return out


def prism(p0, p1, radius, pointed):
    """An 8-sided prism from p0 to p1.  pointed: a cap with its tip one radius beyond each end (a capsule), else flat ends (a cylinder)."""
    axis = p1 - p0; length = np.linalg.norm(axis)
    if length < 1e-9: return ICO_VERTS * radius + p0, ICO_TRIS
    axis = axis / length
    ref = np.array((1.0, 0, 0) if abs(axis[0]) < 0.9 else (0, 1.0, 0))
    u = np.cross(axis, ref); u /= np.linalg.norm(u); w = np.cross(axis, u)
    ang = np.arange(PRISM_SIDES) * (2 * np.pi / PRISM_SIDES)
    ring = (np.cos(ang)[:, None] * u + np.sin(ang)[:, None] * w) * radius
    n = PRISM_SIDES
    tips = (p0 - axis * radius, p1 + axis * radius) if pointed else (p0, p1)
    verts = np.vstack([p0 + ring, p1 + ring, tips])
    tris = []
    for i in range(n):
        j = (i + 1) % n
        tris += [(i, j, n + j), (i, n + j, n + i), (2 * n, j, i), (2 * n + 1, n + i, n + j)]
    return verts, np.array(tris, np.int32)


def hull(points):
    """The convex hull of a point cloud, outward wound.  A flat cloud gives the flat polygon."""
    if len(points) < 3: raise Bad('convex shape with %d vertices' % len(points))
    mid = points.mean(axis=0); _u, s, vt = np.linalg.svd(points - mid)
    size = max(s[0], 1e-12)
    if len(s) < 3 or s[2] <= size * 1e-6:
        if s[1] <= size * 1e-6: raise Bad('convex shape is a line')
        flat = ConvexHull((points - mid) @ vt[:2].T).vertices.tolist()      # counter-clockwise order
        return points, np.array([(flat[0], flat[i], flat[i + 1]) for i in range(1, len(flat) - 1)], np.int32)
    h = ConvexHull(points)
    tris = h.simplices.astype(np.int32).copy()
    n = np.cross(points[tris[:, 1]] - points[tris[:, 0]], points[tris[:, 2]] - points[tris[:, 0]])
    flip = (n * h.equations[:, :3]).sum(axis=1) < 0
    tris[flip] = tris[flip][:, [0, 2, 1]]
    return points, tris


class _Reader:
    def __init__(self, data):
        self.d = data; self.m = Model()
        self.m.stream, self.blocks, self.roots = header(data)
        self.out = []                      # (verts game units, tris, layer, flags)
        self.body_flags = 0                # of the body whose shapes are being read
        self.carried = False               # a looping controller on the way down moves the current node from place to place
        self.seen = set()                  # the nodes on the way down
        self.open_shapes = set()           # the shapes on the way down

    def cur(self, i, types=None):
        if not 0 <= i < len(self.blocks): raise Bad('reference to block %d' % i)
        t, off, size = self.blocks[i]
        if types and t not in types: raise Bad('reference to a %s' % t)
        return Cur(self.d, off, size)

    def guard(self, i, fn, *args):
        """Run a block's decoder; a failure is counted under the block's type."""
        try: fn(i, *args)
        except (Bad, struct.error, ValueError, IndexError, ArithmeticError):
            self.m.failed[self.blocks[i][0] if 0 <= i < len(self.blocks) else 'bad reference'] += 1
        except Exception as e:             # Qhull's own error type
            if type(e).__name__ != 'QhullError': raise
            self.m.failed[self.blocks[i][0]] += 1

    # ---- the scene graph: only transforms, children and the collision link ----
    def av(self, i, parent, depth, root=False):
        if depth > MAX_DEPTH or i in self.seen: raise Bad('node cycle')
        self.seen.add(i)
        t = self.blocks[i][0]; c = self.cur(i)
        c.i32(); c.refs(); c.i32()                                  # name, extra data, controller
        c.u32()                                                     # flags
        trans = c.arr('<f4', 3).astype(np.float64); rot = c.arr('<f4', 9).astype(np.float64).reshape(3, 3); scale = c.f32()
        coll = c.i32()
        kids = []
        if t in NODES:
            kids = c.refs(); c.refs()                               # children, effects
            shown = self.node_tail(c, NODES[t])
            c.done()
            if shown is not None:                                   # a switch shows one child: a harvested plant and the like
                kids = [kids[shown]] if shown < len(kids) else kids[:1]
        elif t.endswith('Node'):
            self.m.unknown['node ' + t] += 1
        world = parent if root else parent @ affine(rot, trans, scale)
        was = self.carried
        self.carried = was or self.carries(i)
        if coll != -1:
            if np.abs(np.linalg.norm(world[:3, :3], axis=0) - 1.0).max() > 1e-3: self.m.notes['scaled node over a body'] += 1
            self.guard(coll, self.collision, world)
        for k in kids:
            if k != -1: self.guard(k, self.av, world, depth + 1)
        self.carried = was
        self.seen.discard(i)

    def carries(self, i):
        """Does the file itself move node i from place to place for ever: an active, looping NiTransformController with translation keys that
        are not all one point.  (A NiControllerManager's sequences are played by the game's state and do not count.)"""
        try:
            head = self.cur(i); head.i32(); head.refs(); ci = head.i32()
            if not 0 <= ci < len(self.blocks): return False        # none, or a child that is no scene object at all
            seen = set()
            while ci != -1 and ci not in seen:
                seen.add(ci)
                c = self.cur(ci); nxt = c.i32(); flags = c.u16()
                if self.blocks[ci][0] == 'NiTransformController' and flags & CTRL_ACTIVE and not flags & CTRL_CYCLE_MASK:
                    c.raw(16 + 4)                                   # frequency, phase, start, stop, target
                    if self.translates(c.i32()): return True
                ci = nxt
        except (Bad, struct.error, ValueError, KeyError):
            self.m.notes['controller not read'] += 1
        return False

    def translates(self, i):
        if i == -1: return False
        c = self.cur(i)
        if self.blocks[i][0] != 'NiTransformInterpolator': return False
        c.raw(32); data = c.i32()                                   # the pose: translation, rotation, scale
        if data == -1: return False
        d = self.cur(data, ('NiTransformData',))
        n = d.u32()
        if n:
            kind = d.u32()
            if kind == 4:                                           # one float key group per euler angle
                for _ in range(3):
                    k = d.u32()
                    if k: d.raw(k * KEY_BYTES[d.u32()][0])
            else: d.raw(n * (32 if kind == 3 else 20))              # time and quaternion, with tension / bias / continuity
        k = d.u32()
        if not k: return False
        size = KEY_BYTES[d.u32()][1]
        keys = np.frombuffer(d.raw(k * size), np.dtype([('t', '<f4'), ('v', '<f4', 3), ('rest', 'V%d' % (size - 16))]) if size > 16
                             else np.dtype([('t', '<f4'), ('v', '<f4', 3)]))['v']
        return bool(np.ptp(keys, axis=0).max() > 1.0)

    def node_tail(self, c, tail):
        """The bytes a node type has after NiNode's.  -> the index of the child shown, for a switch node, else None"""
        if tail == 'u16': c.u16()
        elif tail == 'u32': c.u32()
        elif tail == 'value': c.get('IB')
        elif tail == 'ordered': c.get('4fB')
        elif tail == 'multibound': c.get('iI')
        elif tail == 'u8x3': c.raw(3)
        elif tail == 'tree': c.refs(); c.refs()
        elif tail in ('switch', 'lod'):
            c.u16(); shown = c.u32()
            if tail == 'lod': c.i32()
            return shown
        return None

    # ---- collision object -> rigid body -> shapes ----
    def collision(self, i, world):
        # a link that does not lead to a collision object is no collision: noted, nothing was left undecoded
        if not 0 <= i < len(self.blocks): self.m.notes['collision link outside the file'] += 1; return
        t = self.blocks[i][0]
        if t.endswith('Node'): self.m.notes['collision link to a node'] += 1; return
        if t in PHANTOMS: self.m.phantoms += 1; return
        if t not in COLLISION_EXTRA: self.m.unknown['collision ' + t] += 1; return
        c = self.cur(i)
        c.i32(); c.u16(); body = c.i32(); c.raw(COLLISION_EXTRA[t]); c.done()
        if body == -1: return
        bt = self.blocks[body][0] if 0 <= body < len(self.blocks) else ''
        if bt in PHANTOMS: self.m.phantoms += 1; return
        if bt and bt not in BODIES: self.m.unknown['body ' + bt] += 1; return
        self.guard(body, self.body, world)

    def body(self, i, world):
        t = self.blocks[i][0]; c = self.cur(i, BODIES)
        shape = c.i32()
        layer = c.u32() & 0x7F                                      # Havok filter: the layer is the low 7 bits
        c.raw(20 + 4)                                               # world object info, entity info
        c.raw(20)                                                   # the 2010 info's own head: unused, filter, unused, response
        tr = c.get('4f'); q = c.get('4f')
        c.raw(MOTION_OFFSET - c.p + self.blocks[i][1])              # velocities, inertia, mass, friction: not needed
        motion = c.u8()
        c.raw(244 - c.p + self.blocks[i][1])
        c.raw(4 * c.u32())                                          # constraints
        c.u16()                                                     # body flags
        c.done()
        self.m.bodies += 1
        self.body_flags = TRI_ANIMATED if motion == MOTION_KEYFRAMED or layer == LAYER_ANIMSTATIC else 0
        m = affine(quat_matrix(*q), tr[:3]) if t == 'bhkRigidBodyT' else np.eye(4)     # only the T body's own transform applies
        if shape != -1: self.guard(shape, self.shape, m, world, layer, 0)

    def emit(self, verts, tris, m, world, layer):
        """verts in Havok units in the shape's frame; m = shape -> body node (Havok), world = node -> model (game units)."""
        if not len(tris): return
        tris = np.asarray(tris, np.int32)
        if tris.min() < 0 or tris.max() >= len(verts): raise Bad('triangle index out of range')
        v = (np.asarray(verts, np.float64) @ m[:3, :3].T + m[:3, 3]) * HAVOK_SCALE
        v = v @ world[:3, :3].T + world[:3, 3]
        if not np.isfinite(v).all(): raise Bad('vertex not finite')
        self.out.append((v.astype(np.float32), tris, layer, self.body_flags, self.carried))

    def shape(self, i, m, world, layer, depth):
        if depth > MAX_DEPTH or i in self.open_shapes: raise Bad('shape cycle')
        t = self.blocks[i][0] if 0 <= i < len(self.blocks) else None
        fn = SHAPES.get(t)
        if fn is None:
            if t is None: raise Bad('reference to block %d' % i)
            self.m.unknown[t] += 1; return
        self.open_shapes.add(i)
        try: fn(self, i, self.cur(i), m, world, layer, depth)
        finally: self.open_shapes.discard(i)

    def child(self, ref, m, world, layer, depth):
        if ref == -1: self.m.notes['empty shape reference'] += 1; return      # the null reference: a list may hold some
        self.guard(ref, self.shape, m, world, layer, depth + 1)

    def s_box(self, i, c, m, world, layer, depth):
        c.get('If8x'); half = np.array(c.get('3f')); c.f32(); c.done()
        v = np.array([[half[0] if k & 1 else -half[0], half[1] if k & 2 else -half[1], half[2] if k & 4 else -half[2]] for k in range(8)])
        self.emit(v, BOX_TRIS, m, world, layer)

    def s_sphere(self, i, c, m, world, layer, depth):
        _mat, r = c.get('If'); c.done()
        self.emit(ICO_VERTS * r, ICO_TRIS, m, world, layer)

    def s_capsule(self, i, c, m, world, layer, depth):
        c.get('If8x'); p0 = np.array(c.get('3f')); r0 = c.f32(); p1 = np.array(c.get('3f')); r1 = c.f32(); c.done()
        self.emit(*prism(p0, p1, max(r0, r1), True), m, world, layer)

    def s_cylinder(self, i, c, m, world, layer, depth):
        c.get('If8x'); p0 = np.array(c.get('3f')); c.f32(); p1 = np.array(c.get('3f')); c.f32(); r = c.f32(); c.raw(12); c.done()
        self.emit(*prism(p0, p1, r, False), m, world, layer)

    def s_convex(self, i, c, m, world, layer, depth):
        c.get('If'); c.raw(24)                                      # material, radius, two array headers
        v = c.arr('<f4', 4 * c.u32()).reshape(-1, 4)[:, :3].astype(np.float64)
        c.raw(16 * c.u32()); c.done()                               # plane equations
        self.emit(*hull(v), m, world, layer)

    def s_list(self, i, c, m, world, layer, depth):
        kids = c.refs(); c.u32(); c.raw(24); c.raw(4 * c.u32()); c.done()
        for k in kids: self.child(k, m, world, layer, depth)

    def s_transform(self, i, c, m, world, layer, depth):
        kid = c.i32(); c.get('If8x'); f = c.arr('<f4', 16).astype(np.float64); c.done()
        t = f.reshape(4, 4).T.copy(); t[3] = (0, 0, 0, 1)           # stored column by column: the translation is the last column
        self.child(kid, m @ t, world, layer, depth)

    def s_mopp(self, i, c, m, world, layer, depth):
        kid = c.i32(); c.raw(12); c.f32(); n = c.u32(); c.raw(16); c.u8(); c.raw(n); c.done()    # scale, code size, offset, build type
        self.child(kid, m, world, layer, depth)

    # ---- meshes ----
    def s_compressed(self, i, c, m, world, layer, depth):
        c.i32(); c.u32(); c.f32(); c.f32(); c.get('4f'); c.f32(); c.get('4f'); data = c.i32(); c.done()
        self.guard(data, self.compressed_data, m, world, layer)

    def compressed_data(self, i, m, world, layer):
        c = self.cur(i, ('bhkCompressedMeshShapeData',))
        c.raw(16); error = c.f32()                                  # index bit layout, quantum
        lo = np.array(c.get('4f')[:3]); hi = np.array(c.get('4f')[:3]); c.u8(); c.u8()    # bounds, welding and material type
        for _ in range(3): c.raw(4 * c.u32())                       # 32, 16, 8 bit material arrays
        c.raw(8 * c.u32())                                          # chunk materials (material, filter)
        c.u32()                                                     # named materials: a count only
        xf = c.arr('<f4', 8 * c.u32()).reshape(-1, 8)               # transforms: translation, quaternion
        xforms = [affine(quat_matrix(*x[4:]), x[:3]) for x in xf.astype(np.float64)]
        big = c.arr('<f4', 4 * c.u32()).reshape(-1, 4)[:, :3].astype(np.float64)
        bt = c.arr(np.dtype([('v', '<u2', 3), ('mat', '<u4'), ('weld', '<u2')]), c.u32())
        chunks = []
        for _ in range(c.u32()):
            off = np.array(c.get('4f')[:3]); c.u32(); ref = c.u16(); ti = c.u16()
            v = c.arr('<u2', c.u32()); idx = c.arr('<u2', c.u32()).tolist(); strips = c.arr('<u2', c.u32()).tolist()
            c.raw(2 * c.u32())                                      # welding info
            if len(v) % 3: raise Bad('chunk vertex values not in threes')
            chunks.append((off, ref, ti, v.reshape(-1, 3).astype(np.float64), idx, strips))
        c.raw(0 if not c.u32() else -1)                             # convex pieces: none in any file seen
        c.done()
        out = []
        if len(bt): out.append((big, bt['v'].astype(np.int32), np.eye(4)))
        for off, ref, ti, v, idx, strips in chunks:
            if ref != 0xFFFF:                                       # an instance of another chunk's geometry, placed by this one
                _o, _r, _t, v, idx, strips = chunks[ref]
            tris = []; at = 0
            for n in strips:
                if at + n > len(idx): raise Bad('strip longer than the index list')
                tris += strip_tris(idx[at:at + n]); at += n
            # after the strips come single triangles; one or two indices left over make no triangle (seen in real files): noted
            if (len(idx) - at) % 3: self.m.notes['loose indices left over'] += 1
            tris += [tuple(idx[k:k + 3]) for k in range(at, len(idx) - 2, 3)]
            if ti >= len(xforms): raise Bad('chunk transform index')
            out.append((off + v * error, tris, xforms[ti]))
        if out:                                                     # against the file's own bounds, before the chunk transforms
            every = np.vstack([v for v, _t, _x in out])
            if len(every):
                off_by = float(max(np.abs(every.min(axis=0) - lo).max(), np.abs(every.max(axis=0) - hi).max())) * HAVOK_SCALE
                self.m.bounds_err = max(self.m.bounds_err, off_by)
                if not off_by <= BOUNDS_TOL: self.m.notes['compressed mesh outside its stored bounds'] += 1
        for v, tris, local in out: self.emit(v, tris, m @ local, world, layer)

    def s_packed(self, i, c, m, world, layer, depth):
        c.u32(); c.u32(); c.f32(); c.u32(); sc = c.get('4f')[:3]; c.f32(); c.get('4f'); data = c.i32(); c.done()
        self.guard(data, self.packed_data, m @ np.diag([sc[0], sc[1], sc[2], 1.0]), world, layer)

    def packed_data(self, i, m, world, layer):
        c = self.cur(i, ('hkPackedNiTriStripsData',))
        tris = c.arr(np.dtype([('v', '<u2', 3), ('weld', '<u2')]), c.u32())['v'].astype(np.int32)
        n = c.u32(); compressed = c.u8()
        v = c.arr('<f2' if compressed else '<f4', 3 * n).reshape(-1, 3).astype(np.float64)
        c.raw(12 * c.u16()); c.done()                               # sub shapes (filter, vertex count, material)
        self.emit(v, tris, m, world, layer)

    def s_nistrips(self, i, c, m, world, layer, depth):
        c.get('If'); c.raw(20); c.u32(); sc = c.get('4f')[:3]; datas = c.refs(); c.raw(4 * c.u32()); c.done()
        # its vertices are in game units, not Havok units: undo the factor emit() applies
        m = m @ affine(np.diag(sc), scale=1.0 / HAVOK_SCALE)
        for d in datas: self.guard(d, self.nistrips_data, m, world, layer)

    def nistrips_data(self, i, m, world, layer):
        c = self.cur(i, ('NiTriStripsData',))
        c.i32(); n = c.u16(); c.u8(); c.u8()                        # group, vertex count, keep and compress flags
        v = c.arr('<f4', 3 * n if c.u8() else 0).reshape(-1, 3).astype(np.float64)
        flags = c.u16(); c.u32()                                    # data flags, material CRC
        if c.u8(): c.raw(12 * n * (3 if flags & 0x1000 else 1))     # normals, with tangents and bitangents
        c.raw(16)                                                   # bounding sphere
        if c.u8(): c.raw(16 * n)                                    # vertex colors
        if flags & 1: c.raw(8 * n)                                  # one UV set
        c.u16(); c.i32(); c.u16()                                   # consistency, additional data, triangle count
        lengths = c.arr('<u2', c.u16()).tolist()
        tris = []
        if c.u8():
            for length in lengths: tris += strip_tris(c.arr('<u2', length).tolist())
        c.done()
        self.emit(v, tris, m, world, layer)

    def run(self):
        for r in self.roots:
            if r != -1 and not (0 <= r < len(self.blocks) and self.blocks[r][0].endswith(NOT_A_ROOT)): self.guard(r, self.av, np.eye(4), 0, True)
        m = self.m; verts = []; tris = []; layers = []; flags = []; base = 0
        solid = [o for o in self.out if o[2] in SOLID_LAYERS]
        # a flying body (a circling bird): the file carries every solid of the model about for ever and all of it is above the model's own
        # origin.  It has no place where it is a wall.  Anything that stands on or reaches under the origin stays (marked as it is).
        flying = bool(solid) and all(o[4] for o in solid) and min(float(o[0][:, 2].min()) for o in solid) > 0.0
        for v, t, layer, fl, _carried in self.out:
            if layer not in SOLID_LAYERS: m.skipped_layers[layer] += len(t); continue
            if flying: m.flyers += len(t); continue
            verts.append(v); tris.append(t + base); layers.append(np.full(len(t), layer, np.uint8))
            flags.append(np.full(len(t), fl, np.uint8)); base += len(v)
        if tris: m.verts = np.vstack(verts); m.tris = np.vstack(tris); m.layers = np.concatenate(layers); m.flags = np.concatenate(flags)
        return m


SHAPES = {'bhkBoxShape': _Reader.s_box, 'bhkSphereShape': _Reader.s_sphere, 'bhkCapsuleShape': _Reader.s_capsule,
          'bhkCylinderShape': _Reader.s_cylinder, 'bhkConvexVerticesShape': _Reader.s_convex, 'bhkListShape': _Reader.s_list,
          'bhkTransformShape': _Reader.s_transform, 'bhkConvexTransformShape': _Reader.s_transform, 'bhkMoppBvTreeShape': _Reader.s_mopp,
          'bhkCompressedMeshShape': _Reader.s_compressed, 'bhkPackedNiTriStripsShape': _Reader.s_packed,
          'bhkNiTriStripsShape': _Reader.s_nistrips}


def read(data):
    """NIF bytes -> Model.  Never raises on a bad file: see Model.error, .failed, .unknown."""
    try: r = _Reader(data)
    except (Bad, struct.error, UnicodeDecodeError, ValueError, IndexError) as e:
        m = Model(); m.error = str(e) or type(e).__name__
        return m
    return r.run()
