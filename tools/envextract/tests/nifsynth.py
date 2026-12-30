"""Builders for synthetic NIF and BSA bytes (no game data).  The layouts are the ones nifcol.py / bsa.py name."""
import struct, zlib

def p(fmt, *v): return struct.pack('<' + fmt, *v)
def refs(ids): return p('I', len(ids)) + b''.join(p('i', i) for i in ids)
I9 = (1, 0, 0, 0, 1, 0, 0, 0, 1)
ROTZ = (0, -1, 0, 1, 0, 0, 0, 0, 1)        # rows: +x goes to +y


def nif(blocks, roots=(0,), stream=100):
    """blocks: [(type, bytes)] in block order"""
    types = sorted({t for t, _ in blocks})
    out = b'Gamebryo File Format, Version 20.2.0.7\n' + p('IBII', 0x14020007, 1, 12, len(blocks)) + p('I', stream)
    out += b'\x01\x00' * 3                                              # three short strings
    out += p('H', len(types)) + b''.join(p('I', len(t)) + t.encode() for t in types)
    out += b''.join(p('H', types.index(t)) for t, _ in blocks) + b''.join(p('I', len(b)) for _, b in blocks)
    out += p('III', 1, 4, 4) + b'Name' + p('I', 0)                      # strings (count, longest, "Name"), no groups
    return out + b''.join(b for _, b in blocks) + refs(list(roots))


def av(coll=-1, t=(0, 0, 0), r=I9, s=1.0, ctl=-1):
    return p('iIiI', 0, 0, ctl, 14) + p('3f', *t) + p('9f', *r) + p('f', s) + p('i', coll)


def node(kids=(), **kw): return av(**kw) + refs(list(kids)) + refs([])
def controller(interp, flags=0x48): return p('iHffffi', -1, flags, 1.0, 0.0, 0.0, 10.0, 0) + p('i', interp)
def interpolator(data): return p('3f4ffi', 0, 0, 0, 1, 0, 0, 0, 1.0, data)
def transform_data(points, kind=1):
    """no rotation keys, translation keys at the points"""
    out = p('I', 0) + p('II', len(points), kind)
    for i, v in enumerate(points): out += p('f3f', float(i), *v) + bytes({1: 0, 2: 24, 3: 12}[kind])
    return out + p('I', 0)


def collision(body, target=0): return p('iHi', target, 1, body)


def body(shape, layer=1, t=(0, 0, 0), q=(0, 0, 0, 1), constraints=(), motion=5):
    head = p('iI', shape, layer | 0x0700 << 8) + bytes(20 + 4 + 20)
    head += p('4f', *t, 0) + p('4f', *q)
    return head + bytes(224 - len(head)) + p('B', motion) + bytes(19) + refs(list(constraints)) + p('H', 0)


def box(half, radius=0.05): return p('If8x3ff', 0, radius, *half, 0)
def sphere(r): return p('If', 0, r)
def capsule(a, b, r): return p('If8x3ff3ff', 0, r, *a, r, *b, r)
def cylinder(a, b, r): return p('If8x3ff3fff', 0, 0.05, *a, 0, *b, 0, r) + bytes(12)


def convex(verts, radius=0.05):
    return p('If', 0, radius) + bytes(24) + p('I', len(verts)) + b''.join(p('4f', *v, 0) for v in verts) + p('I', 1) + p('4f', 0, 0, 1, -1)


def listshape(kids): return refs(list(kids)) + p('I', 0) + bytes(24) + p('I', len(kids)) + bytes(4 * len(kids))


def transform(kid, rows=I9, t=(0, 0, 0)):
    """rows: the 3x3 as rows; stored column by column with the translation in the last column"""
    cols = [(rows[0], rows[3], rows[6], 0), (rows[1], rows[4], rows[7], 0), (rows[2], rows[5], rows[8], 0), (*t, 0)]
    return p('iIf8x', kid, 0, 0.05) + b''.join(p('4f', *c) for c in cols)


def mopp(kid, code=b'\x01\x02\x03'): return p('i12xfI4fB', kid, 1.0, len(code), 0, 0, 0, 0, 1) + code
def cmesh(data): return p('iIff4ff4fi', 0, 0, 0.005, 0.0, 1, 1, 1, 0, 0.005, 1, 1, 1, 0, data)


def cmesh_data(chunks=(), big=(), bigtris=(), transforms=((0, 0, 0, 0, 0, 0, 1),), materials=1, bounds=None):
    """chunks: dict(offset, verts [(x,y,z) in thousandths], idx, strips, ti, ref)"""
    if bounds is None:                                                  # the mesh's own stored bounds: of its vertices, before the chunk transforms
        pts = [tuple(v) for v in big] + [tuple(o + x * 0.001 for o, x in zip(c.get('offset', (0, 0, 0)), v)) for c in chunks for v in c.get('verts', ())]
        pts = pts or [(0, 0, 0)]
        bounds = (tuple(map(min, zip(*pts))), tuple(map(max, zip(*pts))))
    out = p('IIIIf', 17, 18, 0x3FFFF, 0x1FFFF, 0.001) + p('8f', *bounds[0], 0, *bounds[1], 0) + p('BB', 0, 1) + p('III', 0, 0, 0)
    out += p('I', materials) + p('II', 0, 1) * materials + p('I', 0)
    out += p('I', len(transforms)) + b''.join(p('4f4f', x[0], x[1], x[2], 0, *x[3:]) for x in transforms)
    out += p('I', len(big)) + b''.join(p('4f', *v, 0) for v in big)
    out += p('I', len(bigtris)) + b''.join(p('HHHIH', *t, 0, 0) for t in bigtris)
    out += p('I', len(chunks))
    for c in chunks:
        v = [x for tri in c.get('verts', ()) for x in tri]; idx = c.get('idx', ()); st = c.get('strips', ())
        out += p('4fIHH', *c.get('offset', (0, 0, 0)), 0, 0, c.get('ref', 0xFFFF), c.get('ti', 0))
        for a in (v, idx, st, [0] * len(idx)): out += p('I', len(a)) + b''.join(p('H', x) for x in a)
    return out + p('I', 0)


def packed_shape(data, scale=(1, 1, 1)): return p('IIfI4ff4fi', 0, 0, 0.1, 0, *scale, 0, 0.1, *scale, 0, data)


def packed_data(verts, tris, half=False):
    out = p('I', len(tris)) + b''.join(p('HHHH', *t, 0) for t in tris) + p('IB', len(verts), half)
    out += b''.join(p('3e' if half else '3f', *v) for v in verts)
    return out + p('H', 1) + p('III', 1, len(verts), 0)


def nistrips_shape(datas, scale=(1, 1, 1)):
    return p('If20xI4f', 0, 0.1, 1, *scale, 0) + refs(list(datas)) + p('I', 1) + p('I', 1)


def nistrips_data(verts, strips):
    n = len(verts)
    out = p('iHBBB', 0, n, 0, 0, 1) + b''.join(p('3f', *v) for v in verts) + p('HIB', 0x1001, 0, 1) + bytes(36 * n)    # normals, tangents, one UV set
    out += bytes(16) + p('B', 0) + bytes(8 * n) + p('HiH', 0, -1, sum(len(s) - 2 for s in strips)) + p('H', len(strips))
    return out + b''.join(p('H', len(s)) for s in strips) + p('B', 1) + b''.join(p('H', i) for s in strips for i in s)


def simple(shape_blocks, layer=1, stream=100, body_type='bhkRigidBody', **bodykw):
    """root node -> collision -> body -> shape_blocks[0]; the shape blocks are numbered from 3"""
    return nif([('BSFadeNode', node(coll=1)), ('bhkCollisionObject', collision(2)), (body_type, body(3, layer, **bodykw))] + list(shape_blocks),
               stream=stream)


def bsa(version, files, compress=False, embed=False, toggle=()):
    """files: {'meshes\\\\a\\\\b.nif': bytes}; toggle: names whose compression bit is flipped against the archive's"""
    folders = {}
    for k in files: folders.setdefault(k.rsplit('\\', 1)[0], []).append(k)
    names = b''.join(k.rsplit('\\', 1)[1].encode() + b'\0' for d in folders for k in folders[d])
    flags = 3 | (4 if compress else 0) | (0x100 if embed else 0)
    rsz = 16 if version == 104 else 24
    head = 36 + rsz * len(folders) + sum(len(d) + 2 + 16 * len(folders[d]) for d in folders) + len(names)
    table = b''; blocks = b''; data = b''
    for d in folders:
        table += p('QI', 0, len(folders[d])) + (p('I', 0) if version == 104 else p('IQ', 0, 0))
        blocks += p('B', len(d) + 1) + d.encode() + b'\0'
        for k in folders[d]:
            body_ = files[k]; packed = compress != (k in toggle)
            if packed:
                if version == 105:
                    import lz4.frame
                    body_ = p('I', len(files[k])) + lz4.frame.compress(files[k])
                else: body_ = p('I', len(files[k])) + zlib.compress(files[k])
            if embed: body_ = p('B', len(k)) + k.encode() + body_
            blocks += p('QII', 0, len(body_) | (0x40000000 if k in toggle else 0), head + len(data)); data += body_
    return b'BSA\0' + p('IIIIIIII', version, 36, flags, len(folders), len(files), sum(len(d) + 1 for d in folders), len(names), 0) + table + blocks + names + data
