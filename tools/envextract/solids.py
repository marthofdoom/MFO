"""The solid shapes of every placed object of one place: the appended sections SOLM, SOLV, SOLT, SOLI, SOLS, SOLP (README "Solid
collision").  A model's triangles are stored once per file, in model space; every ref that shows it is one instance row.

One Solids object per SET: it holds the decoded models, and two lists resolve one path to different files.  Needs numpy, scipy, lz4.
"""
import collections, math, os
import numpy as np
import bsa, fmt, nifcol, refs as R

SOLIDS_VERSION = 1
# units: the size of a placed solid's world box that keeps it.  It goes only when it is small in TWO directions: floors, ceilings and roofs
# are large and 4 to 12 u thick.
SIZE = dict(stand=24.0,    # at least this high AND this long in one horizontal direction: a wall, a post, a rock
            flat=24.0)     # or at least this wide in BOTH horizontal directions, however thin: a floor slab
RING = 4096.0         # units of surroundings around an exterior place's bounds (a ray is that long)
# base record types that can be a solid.  Never DOOR (the door rows with their state are the one authority), never an actor or an item.
REF_STARTS_DISABLED = 64                          # REFS flags bit (README)
SOLID_SIGS = ('STAT', 'MSTT', 'SCOL', 'FURN', 'CONT', 'ACTI', 'TREE', 'FLOR')
MF_UNKNOWN, MF_FAILED, MF_ANIMATED = 1, 2, 4      # SOLM.flags: a shape had no decoder; a block did not decode; has animated triangles
STALE_SHARE = 0.01    # an existing file whose REFS disagree with the scan in more than this share is refused: the list has changed
STALE_TOL = dict(pos=0.5, rot=1e-4, scale=1e-4)    # units, radians, factor: what a REFS row may differ from the scan and still agree


class Entry:
    """One decoded model, compacted.  missing: no loose file or archive has the path."""

    def __init__(self, path, data):
        self.path = path; self.missing = data is None
        m = nifcol.read(data) if data is not None else nifcol.Model()
        used, inv = np.unique(m.tris.ravel(), return_inverse=True) if len(m.tris) else (np.zeros(0, np.int64), np.zeros(0, np.int64))
        self.verts = m.verts[used].astype(np.float32); self.tris = inv.reshape(-1, 3).astype(np.uint32)
        self.layers = m.layers; self.flags = m.flags
        self.error = m.error; self.failed = m.failed; self.unknown = m.unknown; self.notes = m.notes; self.skipped = m.skipped_layers
        self.phantoms = m.phantoms; self.bodies = m.bodies; self.flyers = m.flyers; self.bounds_err = m.bounds_err
        self.radius = float(np.sqrt((self.verts.astype(np.float64) ** 2).sum(axis=1).max())) if len(self.verts) else 0.0
        self.mflags = (MF_UNKNOWN if m.unknown else 0) | (MF_FAILED if m.failed or m.error else 0) | \
                      (MF_ANIMATED if (m.flags & nifcol.TRI_ANIMATED).any() else 0)


def placed(verts, pos, rot, scale):
    """model space vertices -> world space (the game's rotation: refs.ref_matrix)"""
    return (verts.astype(np.float64) * scale) @ np.array(R.ref_matrix(*rot)).T + np.array(pos, np.float64)


class Solids:
    def __init__(self, sc, setname, min_solid=None, source=None):
        """min_solid: one value for both limits of SIZE (the command line's --min-solid)"""
        self.sc = sc; self.setname = setname
        self.min_solid, self.min_flat = (float(SIZE[k] if min_solid is None else min_solid) for k in ('stand', 'flat'))
        self.source = source if source is not None else bsa.Source.for_set(setname)
        self.models = {}                      # bsa.norm(MODL) -> Entry
        self._places = None; self._index = {}; self._ext = None

    def model(self, modl):
        k = bsa.norm(modl)
        e = self.models.get(k)
        if e is None:
            try: data = self.source.open_model(k)
            except (bsa.BsaError, OSError, RuntimeError, ValueError) as ex:
                self.source.errors.append((k, str(ex))); data = None
            e = self.models[k] = Entry(k, data)
        return e

    def _candidates(self, place):
        """place = ('x', world key) or ('i', cell key) -> the enabled refs there that could be a solid: (keys, models, x, y, radius)"""
        if self._places is None:
            sc = self.sc; self._places = collections.defaultdict(list)
            for rk, r in sc['refs'].items():
                cell = sc['cells'].get(r[0]); b = sc['bases'].get(r[3])
                if cell is None or b is None or r[2] or b[0] not in SOLID_SIGS: continue
                self._places[('i', r[0]) if cell['flags'] & 1 and not cell['persist'] else ('x', cell['world'])].append(rk)
        got = self._index.get(place)
        if got is None:
            sc = self.sc; keys = []; models = []; x = []; y = []; rad = []
            for rk in sorted(self._places.get(place, ())):
                if R.start_disabled(sc, rk): continue
                r = sc['refs'][rk]; modl = sc['bases'][r[3]][3]
                e = self.model(modl) if modl else None
                keys.append(rk); models.append(e); x.append(r[4][0]); y.append(r[4][1]); rad.append(e.radius * abs(r[6]) if e else 0.0)
            got = self._index[place] = (keys, models, np.array(x), np.array(y), np.array(rad))
        return got

    def unscanned(self, world, rect):
        """exterior cells inside rect that the scan kept no refs for (no navmesh in or beside them)"""
        if self._ext is None:
            self._ext = {(c['world'], c['grid'][0], c['grid'][1]): ck for ck, c in self.sc['cells'].items()
                         if c['grid'] is not None and not c['flags'] & 1 and not c['persist']}
        n = 0
        for gx in range(int(math.floor(rect[0] / 4096.0)), int(math.ceil(rect[2] / 4096.0))):
            for gy in range(int(math.floor(rect[1] / 4096.0)), int(math.ceil(rect[3] / 4096.0))):
                ck = self._ext.get((world, gx, gy))
                if ck is not None and ck not in self.sc.get('want', ()): n += 1
        return n

    def keeps(self, mn, mx):
        """the size rule (SIZE) on a placed world box"""
        x, y, z = mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2]
        return (z >= self.min_solid and max(x, y) >= self.min_solid) or min(x, y) >= self.min_flat

    def build(self, unit, win, plugins, lo=None, hi=None, stale=0):
        """unit: ('i', cell key) or ('x', world key, gx, gy) with a (2*win+1)^2 window; plugins: the file's PLUG names in order; lo / hi: the
        navmesh's bounds; stale: REFS rows of an existing file that disagree with the scan.  -> (extra sections for fmt, the META keys)"""
        sc = self.sc; rect = None; unscanned = 0
        if unit[0] == 'i':
            keys, models, x, y, rad = self._candidates(unit)
            near = range(len(keys))
        else:
            keys, models, x, y, rad = self._candidates(('x', unit[1]))
            rect = [(unit[2] - win) * 4096.0, (unit[3] - win) * 4096.0, (unit[2] + win + 1) * 4096.0, (unit[3] + win + 1) * 4096.0]
            if lo is not None: rect = [min(rect[0], lo[0]), min(rect[1], lo[1]), max(rect[2], hi[0]), max(rect[3], hi[1])]
            rect = [rect[0] - RING, rect[1] - RING, rect[2] + RING, rect[3] + RING]
            dx = np.maximum(np.maximum(rect[0] - x, x - rect[2]), 0.0) if len(keys) else x
            dy = np.maximum(np.maximum(rect[1] - y, y - rect[3]), 0.0) if len(keys) else y
            near = np.nonzero(dx * dx + dy * dy <= rad * rad)[0].tolist() if len(keys) else []      # could its shape reach in?
            unscanned = self.unscanned(unit[1], rect)
        names = list(plugins); at = {n: i for i, n in enumerate(names)}
        def eid(k):
            if not k: return 0
            gi = k >> 24
            name = sc['order'][gi].lower() if gi < len(sc['order']) else 'unknown'
            if name not in at:
                if len(names) > 255: raise SystemExit('more than 255 plugins in one environment')
                at[name] = len(names); names.append(name)
            return (at[name] << 24) | (k & 0xFFFFFF)

        pool = fmt.Strings(); rows = {}; solm = []; solv = []; solt = []; soli = []
        nvert = ntri = 0; used = {}; c = collections.Counter(); flyer_models = set()
        for i in near:
            rk = keys[i]; e = models[i]; r = sc['refs'][rk]; pos, rot, scale = r[4], r[5], abs(r[6])
            if e is None: c['noModel'] += 1; continue
            used[e.path] = e
            if e.missing: c['missingRefs'] += 1; continue
            if e.flyers: c['flyerRefs'] += 1; flyer_models.add(e.path)
            if not len(e.tris): c['noSolid'] += 1; continue
            w = placed(e.verts, pos, rot, scale)
            mn = w.min(axis=0); mx = w.max(axis=0)
            if rect is not None and (mx[0] < rect[0] or mn[0] > rect[2] or mx[1] < rect[1] or mn[1] > rect[3]): continue
            if not self.keeps(mn, mx): c['tooSmall'] += 1; continue
            row = rows.get(e.path)
            if row is None:
                row = rows[e.path] = len(solm)
                solm.append(fmt.SOLM.pack(pool.add(e.path), nvert, len(e.verts), ntri, len(e.tris), e.mflags, 0, 0))
                solv.append(e.verts.astype('<f4').tobytes())
                tr = np.zeros(len(e.tris), np.dtype([('v', '<u4', 3), ('layer', 'u1'), ('part', 'u1'), ('flags', '<u2')]))
                tr['v'] = e.tris; tr['layer'] = e.layers; tr['flags'] = e.flags
                solt.append(tr.tobytes()); nvert += len(e.verts); ntri += len(e.tris)
                c['animatedTris'] += int((e.flags & nifcol.TRI_ANIMATED).astype(bool).sum())
            if e.mflags & MF_ANIMATED: c['animatedInstances'] += 1
            soli.append(fmt.SOLI.pack(eid(rk), eid(r[3]), row, *pos, *rot, scale, *mn.tolist(), *mx.tolist()))
        solp = [fmt.SOLP.pack(pool.add(n)) for n in names]
        extra = [(b'SOLM', b''.join(solm), fmt.SOLM.size, len(solm)), (b'SOLV', b''.join(solv), fmt.SOLV.size, nvert),
                 (b'SOLT', b''.join(solt), fmt.SOLT.size, ntri), (b'SOLI', b''.join(soli), fmt.SOLI.size, len(soli)),
                 (b'SOLS', bytes(pool.buf), 1, len(pool.buf)), (b'SOLP', b''.join(solp), fmt.SOLP.size, len(solp))]

        failed = collections.Counter(); unknown = collections.Counter(); notes = collections.Counter(); skipped = collections.Counter()
        for e in used.values():
            failed.update(e.failed); unknown.update(e.unknown); notes.update(e.notes); skipped.update(e.skipped)
            c['phantoms'] += e.phantoms; c['errorFiles'] += 1 if e.error else 0; c['missingModels'] += 1 if e.missing else 0
        counts = dict(models=len(solm), verts=nvert, tris=ntri, instances=len(soli), flyerModels=len(flyer_models), unscannedCells=unscanned,
                      sourceErrors=len(self.source.errors), unloadedArchives=len(self.source.unloaded), staleRefs=stale)
        for k in ('animatedTris', 'animatedInstances', 'tooSmall', 'noSolid', 'noModel', 'missingModels', 'missingRefs', 'errorFiles',
                  'phantoms', 'flyerRefs'): counts[k] = c[k]
        for k, v in (('failed', failed), ('unknown', unknown), ('notes', notes), ('skippedLayerTris', skipped)):
            counts[k] = {str(n): v[n] for n in sorted(v)}
        return extra, dict(solidsVersion=SOLIDS_VERSION, minSolid=self.min_solid, minFlat=self.min_flat, solids=counts)

    # ---- an existing file: which place it is, and whether the scan still agrees with it ----
    def of_file(self, path):
        """-> (unit, win, plugin names, navmesh lo, navmesh hi, stale refs, refs)"""
        e = fmt.read(path); names = e['plugins']
        gi = {}
        for i, n in enumerate(self.sc['order']): gi[n.lower()] = i
        def key(i):
            if not i: return 0
            if names[i >> 24] not in gi: raise ValueError('%s: plugin %s is not in the scan' % (path, names[i >> 24]))
            return (gi[names[i >> 24]] << 24) | (i & 0xFFFFFF)
        meshes = e['meshes']; meta = e['meta']
        if not meshes: raise ValueError('%s: no navmesh' % path)
        lo = hi = None
        if e['verts']:
            v = np.array(e['verts'], np.float64); lo = v.min(axis=0).tolist(); hi = v.max(axis=0).tolist()
        if meta['interior']: unit = ('i', key(meshes[0][1])); win = 0
        else:
            unit = ('x', key(meshes[0][2]), int(meta['unit'][1]), int(meta['unit'][2]))
            cells = [(m[3], m[4]) for m in meshes] + [(l[0], l[1]) for l in e['land']] + \
                    [(c['gridX'], c['gridY']) for c in meta['cells'] if c['gridX'] is not None]
            win = max(max(abs(gx - unit[2]), abs(gy - unit[3])) for gx, gy in cells)
        stale = 0
        for r in e['refs']:
            if self.disagrees(key(r[0]), key(r[1]), r[6:9], r[9:12], r[12], bool(r[5] & REF_STARTS_DISABLED)): stale += 1
        return unit, win, names, lo, hi, stale, len(e['refs'])

    def disagrees(self, rk, base, pos, rot, scale, off):
        """a REFS row against the scan: is the ref gone, another base, moved, turned, scaled, or enabled the other way"""
        old = self.sc['refs'].get(rk)
        if old is None or old[3] != base or R.start_disabled(self.sc, rk) != off: return True
        far = lambda a, b, tol: any(abs(x - y) > tol for x, y in zip(a, b))
        return far(old[4], pos, STALE_TOL['pos']) or far(old[5], rot, STALE_TOL['rot']) or abs(old[6] - scale) > STALE_TOL['scale']

    def append(self, src, dst):
        """Write dst = src plus this place's solids (every other section byte for byte).  -> the META keys added"""
        unit, win, names, lo, hi, stale, nref = self.of_file(src)
        if stale > STALE_SHARE * nref: raise ValueError('%s: %d of %d refs differ from the scan: rescan, or re-export the library' % (src, stale, nref))
        extra, add = self.build(unit, win, names, lo, hi, stale)
        fmt.append_solids(src, dst, add, extra)
        return add


def newer_plugins(where, order, scan_time):
    """the plugins of a list written after its scan: what they changed is not in it.  where: lower name -> path (lists.resolve)"""
    return [n for n in order if os.path.getmtime(where[n.lower()]) > scan_time]


def check(sc, setname, log=print):
    """The proof against the installed files of a set: every model a placed solid-kind ref shows."""
    src = bsa.Source.for_set(setname); s = Solids(sc, setname, source=src)
    use = collections.Counter(); obnd = {}
    for r in sc['refs'].values():
        b = sc['bases'].get(r[3])
        if b is None or r[2] or b[0] not in SOLID_SIGS or not b[3]: continue
        k = bsa.norm(b[3]); use[k] += 1
        if b[2] is not None and any(b[2]): obnd[k] = b[2]
    n = collections.Counter(); failed = collections.Counter(); unknown = collections.Counter(); notes = collections.Counter()
    fit = {8: 0, 16: 0, 64: 0}; nfit = 0; bounds = collections.Counter(); flyers = []; broken = []
    for k in sorted(use):
        e = s.model(k)
        if e.missing: n['missing'] += 1; continue
        n['read'] += 1; n['errorFiles'] += 1 if e.error else 0; n['withBody'] += 1 if e.bodies else 0; n['withSolid'] += 1 if len(e.tris) else 0
        n['animated'] += 1 if e.mflags & MF_ANIMATED else 0
        failed.update(e.failed); unknown.update(e.unknown); notes.update(e.notes)
        if e.failed or e.unknown or e.error: broken.append((k, e, use[k]))
        if e.flyers: flyers.append((k, e.flyers, use[k]))
        if e.bounds_err >= 0: bounds['within 0.5' if e.bounds_err <= 0.5 else 'within %g' % nifcol.BOUNDS_TOL if e.bounds_err <= nifcol.BOUNDS_TOL else 'outside'] += 1
        if len(e.tris) and k in obnd:
            o = obnd[k]; mn = e.verts.min(axis=0); mx = e.verts.max(axis=0); nfit += 1
            over = max(max(o[i] - mn[i] for i in range(3)), max(mx[i] - o[i + 3] for i in range(3)))
            for t in fit: fit[t] += 1 if over <= t else 0
    log('%s: %d distinct models on placed refs; %s' % (setname, len(use), ' '.join('%s %d' % (k, n[k]) for k in ('read', 'missing', 'errorFiles', 'withBody', 'withSolid', 'animated'))))
    log('  failed %s' % (dict(failed) or 'none')); log('  unknown %s' % (dict(unknown) or 'none')); log('  notes %s' % (dict(notes) or 'none'))
    for k, e, u in broken:
        log('    %s  refs %d: failed %s unknown %s%s' % (k, u, dict(e.failed) or 'none', dict(e.unknown) or 'none', ', ' + e.error if e.error else ''))
    if nfit: log('  collision inside the OBND box (+ tolerance), %d models: %s' % (nfit, ', '.join('%du %.1f%%' % (t, 100.0 * v / nfit) for t, v in fit.items())))
    log('  compressed meshes against their own stored bounds, files: %s' % (dict(bounds) or 'none'))
    log('  archive / folder errors %d, archives not loaded %d' % (len(src.errors), len(src.unloaded)))
    for p, msg in src.errors: log('    %s: %s' % (p, msg))
    log('  flying bodies left out, %d models:' % len(flyers))
    for k, tris, u in flyers: log('    %s  triangles %d, refs %d' % (k, tris, u))
    return dict(failed=sum(failed.values()), unknown=sum(unknown.values()), errorFiles=n['errorFiles'])
