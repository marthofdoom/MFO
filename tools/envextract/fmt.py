"""MFOENV v2 writer and reader (format documented in README.md; C++ reader in envfile.h)."""
import struct, json

MAGIC = b'MFOENV\0\0'; VERSION = 2
MESH = struct.Struct('<IIIhhIIIIIIII6f')
VERT = struct.Struct('<3f')
TRI = struct.Struct('<3H3hHH')
LINK = struct.Struct('<IHBBIiHHf')
TCMP = struct.Struct('<HH')
DREF = struct.Struct('<IiifBBBBI')      # door ref joined to its navmesh triangle (appended section)
SEAM = struct.Struct('<If3f3f')         # link seam: linkIdx, gap, from, to
LAND = struct.Struct('<hh1089f')        # LAND heights of one exterior cell (33x33, 128 units apart)
DOOR = struct.Struct('<IHHIIi')
REF = struct.Struct('<IIIBBH3f3ff3f3fIBBHI3f3fIIIIII')
PLUG = struct.Struct('<I')
# solid collision (appended sections, solids.py)
SOLM = struct.Struct('<8I')             # model: modelOff (SOLS), vertBase, vertCount, triBase, triCount, flags, 2 x 0
SOLV = struct.Struct('<3f')             # model space vertex
SOLT = struct.Struct('<3IBBH')          # v (model local), layer, part (0 body; 1 is for terrain the loader makes from LAND), flags
SOLI = struct.Struct('<III3f3ff3f3f')   # instance: ref id, base id, model row, pos, rot, scale, world box min, max
SOLP = struct.Struct('<I')              # plugin name (SOLS offset) of the ids in SOLI
SOLID_TAGS = (b'SOLM', b'SOLV', b'SOLT', b'SOLI', b'SOLS', b'SOLP')
for _s, _n in ((DREF, 24), (SEAM, 32), (LAND, 4360), (TCMP, 4), (MESH, 72), (VERT, 12), (TRI, 16), (LINK, 24), (DOOR, 20), (REF, 128),
              (SOLM, 32), (SOLV, 12), (SOLT, 16), (SOLI, 64), (SOLP, 4)): assert _s.size == _n, (_s.format, _s.size)
NOGRID = 0x7FFF


class Strings:
    def __init__(self): self.buf = bytearray(b'\0'); self.at = {'': 0}
    def add(self, s):
        if not s: return 0
        if s not in self.at: self.at[s] = len(self.buf); self.buf += s.encode('utf-8', 'replace') + b'\0'
        return self.at[s]


def _meta_section(meta):
    b = json.dumps(meta, separators=(',', ':')).encode('utf-8')
    return (b'META', b, 1, len(b))


def write(path, meta, plugins, strings, meshes, verts, tris, links, doors, refs, tcmp=None, dref=(), seam=(), land=(), extra=()):
    """meshes/verts/tris/links/doors/refs: lists of tuples matching the structs; plugins: list of str offsets (u32).
    extra: further appended sections as (tag, bytes, recSize, count)."""
    secs = [_meta_section(meta),
            (b'STRS', bytes(strings.buf), 1, len(strings.buf)),
            (b'PLUG', b''.join(PLUG.pack(o) for o in plugins), 4, len(plugins)),
            (b'MESH', b''.join(MESH.pack(*r) for r in meshes), 72, len(meshes)),
            (b'VERT', b''.join(VERT.pack(*r) for r in verts), 12, len(verts)),
            (b'TRIS', b''.join(TRI.pack(*r) for r in tris), 16, len(tris)),
            (b'LINK', b''.join(LINK.pack(*r) for r in links), 24, len(links)),
            (b'DOOR', b''.join(DOOR.pack(*r) for r in doors), 20, len(doors)),
            (b'REFS', b''.join(REF.pack(*r) for r in refs), 128, len(refs)),
            (b'TCMP', b''.join(TCMP.pack(*r) for r in (tcmp if tcmp is not None else [(0, 0)] * len(tris))), 4, len(tris)),
            (b'DREF', b''.join(DREF.pack(*r) for r in dref), 24, len(dref)),
            (b'SEAM', b''.join(SEAM.pack(*r) for r in seam), 32, len(seam)),
            (b'LAND', b''.join(LAND.pack(*r) for r in land), 4360, len(land))]
    _pack(path, secs + list(extra))


def sections(d):
    """bytes of a v2 file -> [(tag, bytes, recSize, count)] in table order"""
    if d[:8] != MAGIC: raise ValueError('bad magic')
    ver, n = struct.unpack_from('<II', d, 8)
    if ver != VERSION: raise ValueError('unsupported version %d' % ver)
    out = []
    for i in range(n):
        tag, off, cnt, rec = struct.unpack_from('<4sIII', d, 16 + 16 * i)
        out.append((tag, d[off:off + cnt * rec], rec, cnt))
    return out


def append_solids(src, dst, meta_add, extra):
    """Copy src to dst with the solid sections replaced by extra: every other section keeps its bytes, META gains the keys of meta_add."""
    with open(src, 'rb') as fh: secs = sections(fh.read())
    out = []
    for tag, data, rec, cnt in secs:
        if tag in SOLID_TAGS: continue
        if tag == b'META':
            meta = json.loads(data.decode('utf-8')); meta.update(meta_add)
            out.append(_meta_section(meta))
        else: out.append((tag, data, rec, cnt))
    _pack(dst, out + list(extra))


def _pack(path, secs):
    hdr = 16 + 16 * len(secs); off = (hdr + 3) & ~3; table = []; body = bytearray()
    for tag, data, rec, cnt in secs:
        table.append(struct.pack('<4sIII', tag, off + len(body), cnt, rec)); body += data; body += b'\0' * (-len(body) % 4)
    with open(path, 'wb') as f:
        f.write(MAGIC + struct.pack('<II', VERSION, len(secs)) + b''.join(table)); f.write(b'\0' * (off - hdr)); f.write(body)


def read(path):
    with open(path, 'rb') as fh: d = fh.read()
    if d[:8] != MAGIC: raise ValueError('bad magic')
    ver, n = struct.unpack_from('<II', d, 8)
    if ver != VERSION: raise ValueError('unsupported version %d' % ver)
    out = {'version': ver}; sec = {}
    for i in range(n):
        tag, off, cnt, rec = struct.unpack_from('<4sIII', d, 16 + 16 * i); sec[tag] = (off, cnt, rec)
    def rows(tag, st): off, cnt, rec = sec[tag]; return [st.unpack_from(d, off + rec * i) for i in range(cnt)]
    off, cnt, _ = sec[b'META']; out['meta'] = json.loads(d[off:off + cnt].decode('utf-8'))
    off, cnt, _ = sec[b'STRS']; strs = d[off:off + cnt]
    def s(o): return strs[o:strs.index(b'\0', o)].decode('utf-8', 'replace')
    out['str'] = s; out['plugins'] = [s(r[0]) for r in rows(b'PLUG', PLUG)]
    out['meshes'] = rows(b'MESH', MESH); out['verts'] = rows(b'VERT', VERT); out['tris'] = rows(b'TRIS', TRI)
    out['links'] = rows(b'LINK', LINK); out['doors'] = rows(b'DOOR', DOOR); out['refs'] = rows(b'REFS', REF)
    out['tcmp'] = rows(b'TCMP', TCMP)
    out['dref'] = rows(b'DREF', DREF) if b'DREF' in sec else []      # appended sections: older v2 files do not have them
    out['seam'] = rows(b'SEAM', SEAM) if b'SEAM' in sec else []
    out['land'] = rows(b'LAND', LAND) if b'LAND' in sec else []
    for tag, st in ((b'SOLM', SOLM), (b'SOLV', SOLV), (b'SOLT', SOLT), (b'SOLI', SOLI)):
        out[tag.decode().lower()] = rows(tag, st) if tag in sec else []
    if b'SOLS' in sec:
        off, cnt, _ = sec[b'SOLS']; pool = d[off:off + cnt]
        def ss(o): return pool[o:pool.index(b'\0', o)].decode('utf-8', 'replace')
        out['sstr'] = ss; out['solp'] = [ss(r[0]) for r in rows(b'SOLP', SOLP)]
    return out
