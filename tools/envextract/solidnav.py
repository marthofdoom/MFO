"""The navmesh against the solid sections of place files (command `navcheck`): a test of the shapes without the game.  Actors walk where the
navmesh is, so there must be a floor under it and little between a triangle and its neighbour.  Needs numpy.
"""
import collections, json, math, multiprocessing, os
import numpy as np
import fmt, refs as R

LIMITS = dict(floor=85.0,          # percent: a place fails with fewer of its dry navmesh triangles on a floor
              cut=8.0,             # percent: and with more of its walk lines cut by a solid
              control_turned=100,  # the control is judged from this many instances whose rotation and its transpose differ
              control_floor=5.0,   # the control (every rotation transposed) must have this many floor points fewer
              control_cut=2.0)     # and this many times the share of cut walk lines
SIGHT = dict(floor=48.0,           # units above and below a triangle's middle within which a surface is its floor
             head=(56.0, 106.0),   # headroom: a solid this far above the middle counts
             walk=72.0)            # the height of the walk line from a middle over the shared edge to the next middle
BIN = 128.0                        # units: the grid the rays look triangles up in
MARGIN = 300.0                     # units around the navmesh the grid covers
BATCH = 1 << 21                    # ray and triangle pairs worked at once

MESH_T = np.dtype([('id', '<u4'), ('cell', '<u4'), ('world', '<u4'), ('grid', '<i2', 2), ('vb', '<u4'), ('vn', '<u4'), ('tb', '<u4'), ('tn', '<u4'),
                   ('rest', '<u4', 4), ('box', '<f4', 6)])
TRI_T = np.dtype([('v', '<u2', 3), ('nb', '<i2', 3), ('flags', '<u2'), ('cover', '<u2')])
LAND_T = np.dtype([('grid', '<i2', 2), ('h', '<f4', (33, 33))])
SOLM_T = np.dtype([('off', '<u4'), ('vb', '<u4'), ('vn', '<u4'), ('tb', '<u4'), ('tn', '<u4'), ('flags', '<u4'), ('pad', '<u4', 2)])
SOLT_T = np.dtype([('v', '<u4', 3), ('layer', 'u1'), ('part', 'u1'), ('flags', '<u2')])
SOLI_T = np.dtype([('ref', '<u4'), ('base', '<u4'), ('model', '<u4'), ('pos', '<f4', 3), ('rot', '<f4', 3), ('scale', '<f4'), ('box', '<f4', 6)])
assert [t.itemsize for t in (MESH_T, TRI_T, LAND_T, SOLM_T, SOLT_T, SOLI_T)] == [72, 16, 4360, 32, 16, 64]
F_DELETED, F_WATER, T_ANIMATED = 8, 0x200, 1       # TRIS flags (README), SOLT flags


def _spread(n):
    """[2, 3] -> which row each entry comes from [0 0 1 1 1], and its number within the row [0 1 0 1 2]"""
    row = np.repeat(np.arange(len(n)), n)
    return row, np.arange(len(row)) - np.repeat(np.cumsum(n) - n, n)


class Grid:
    """triangles (n, 3, 3) binned by their xy box; hits() says which segments cross one"""

    def __init__(self, tris, lo, hi):
        self.a = tris[:, 0]; self.e1 = tris[:, 1] - tris[:, 0]; self.e2 = tris[:, 2] - tris[:, 0]
        self.lo = lo; self.n = ((hi - lo) / BIN).astype(int) + 1
        cell, tri = self._cells(tris.min(axis=1), tris.max(axis=1))
        order = np.argsort(cell, kind='stable'); self.tri = tri[order]
        self.count = np.bincount(cell, minlength=self.n[0] * self.n[1]); self.start = np.cumsum(self.count) - self.count

    def _cells(self, mn, mx):
        """xy boxes -> (cell, box) pairs, a box outside the grid gives none"""
        c0 = np.maximum(np.floor((mn[:, :2] - self.lo) / BIN).astype(np.int64), 0)
        c1 = np.minimum(np.floor((mx[:, :2] - self.lo) / BIN).astype(np.int64), self.n - 1)
        w = np.maximum(c1 - c0 + 1, 0)
        box, k = _spread(w[:, 0] * w[:, 1])
        return (c0[box, 1] + k // w[box, 0]) * self.n[0] + c0[box, 0] + k % w[box, 0], box

    def hits(self, p, d, use):
        """segments p .. p + d (m, 3), use: a bool per triangle -> a bool per segment"""
        out = np.zeros(len(p), bool)
        cell, ray = self._cells(np.minimum(p, p + d), np.maximum(p, p + d))
        num = self.count[cell]; ends = np.cumsum(num); at = 0
        while at < len(cell):
            to = max(at + 1, int(np.searchsorted(ends, (ends[at - 1] if at else 0) + BATCH, 'right')))
            row, k = _spread(num[at:to])
            tri = self.tri[self.start[cell[at:to]][row] + k]; r = ray[at:to][row]; at = to
            keep = use[tri] & ~out[r]; tri = tri[keep]; r = r[keep]
            if not len(r): continue
            e1 = self.e1[tri]; e2 = self.e2[tri]; dv = d[r]; s = p[r] - self.a[tri]
            h = np.cross(dv, e2); det = (e1 * h).sum(axis=1)
            with np.errstate(divide='ignore', invalid='ignore'):
                u = (s * h).sum(axis=1) / det; q = np.cross(s, e1); v = (dv * q).sum(axis=1) / det; t = (e2 * q).sum(axis=1) / det
                got = (np.abs(det) >= 1e-9) & (u >= -1e-6) & (u <= 1 + 1e-6) & (v >= -1e-6) & (u + v <= 1 + 1e-6) & (t >= 0) & (t <= 1)
            out[r[got]] = True
        return out


class Place:
    def __init__(self, path):
        with open(path, 'rb') as fh: secs = {t: (b, n) for t, b, _rec, n in fmt.sections(fh.read())}
        if b'SOLI' not in secs: raise ValueError('no solid sections')
        def rows(tag, dt): return np.frombuffer(secs[tag][0], dt) if tag in secs else np.zeros(0, dt)
        self.meta = json.loads(secs[b'META'][0].decode('utf-8'))
        mesh = rows(b'MESH', MESH_T); vert = rows(b'VERT', np.dtype(('<f4', 3))).astype(np.float64); tri = rows(b'TRIS', TRI_T)
        self.mid = []; self.above = []; self.dry = []; walk = []          # per live triangle; walk: (middle, edge middle, next middle)
        for m in mesh:
            v = vert[m['vb']:m['vb'] + m['vn']]; t = tri[m['tb']:m['tb'] + m['tn']]
            p = v[t['v'].astype(np.int64)]; c = p.mean(axis=1); live = (t['flags'] & F_DELETED) == 0
            self.mid.append(c[live]); self.dry.append((t['flags'][live] & F_WATER) == 0)
            for j in range(3):
                n = t['nb'][:, j].astype(np.int64); k = np.nonzero(live & (n > np.arange(len(t))))[0]
                walk.append(np.stack([c[k], (p[k, j] + p[k, (j + 1) % 3]) / 2, c[n[k]]], axis=1))
        self.mid = np.concatenate(self.mid) if self.mid else np.zeros((0, 3))
        self.dry = np.concatenate(self.dry) if self.dry else np.zeros(0, bool)
        self.walk = np.concatenate(walk) if walk else np.zeros((0, 3, 3))
        self.solm = rows(b'SOLM', SOLM_T); self.soli = rows(b'SOLI', SOLI_T); self.solt = rows(b'SOLT', SOLT_T)
        self.solv = rows(b'SOLV', np.dtype(('<f4', 3))).astype(np.float64)
        self.matrix = [np.array(R.ref_matrix(*map(float, i['rot']))) for i in self.soli]
        self.turned = sum(1 for m in self.matrix if np.abs(m - m.T).max() > 0.01)
        self.land = self._land(rows(b'LAND', LAND_T))

    def _land(self, land):
        """the terrain triangles; none in a world that uses its parent's land data (its own rows are not what the game draws)"""
        if any(w['useParentLand'] for w in self.meta.get('worlds', ())): return np.zeros((0, 3, 3))
        out = [np.zeros((0, 3, 3))]; y, x = np.mgrid[0:33, 0:33]
        for l in land:
            v = np.stack([l['grid'][0] * 4096.0 + x * 128.0, l['grid'][1] * 4096.0 + y * 128.0, l['h'].astype(np.float64)], axis=2)
            a, b, c, d = (q.reshape(-1, 3) for q in (v[:-1, :-1], v[:-1, 1:], v[1:, 1:], v[1:, :-1]))
            out += [np.stack([a, b, c], axis=1), np.stack([a, c, d], axis=1)]
        return np.concatenate(out)

    def measure(self, transposed=False):
        """-> dict of counts: (on a floor, dry triangles), (without headroom, triangles), (walk lines cut, walk lines)"""
        tris = [self.land]; anim = [np.zeros(len(self.land), bool)]
        for i, m in zip(self.soli, self.matrix):
            mo = self.solm[i['model']]; t = self.solt[mo['tb']:mo['tb'] + mo['tn']]
            w = (self.solv[mo['vb']:mo['vb'] + mo['vn']] * float(i['scale'])) @ (m if transposed else m.T) + i['pos']
            tris.append(w[t['v'].astype(np.int64)]); anim.append((t['flags'] & T_ANIMATED) != 0)
        tris = np.concatenate(tris); anim = np.concatenate(anim)
        solid = ~anim; solid[:len(self.land)] = False                      # what cuts a line: a solid that stays where the file has it
        lo = self.mid[:, :2].min(axis=0) - MARGIN; hi = self.mid[:, :2].max(axis=0) + MARGIN
        g = Grid(tris, lo, hi); up = lambda h: np.array((0.0, 0.0, h))
        dry = self.mid[self.dry]; f = SIGHT['floor']
        floor = g.hits(dry + up(f), np.broadcast_to(up(-2 * f), dry.shape), np.ones(len(tris), bool))
        h0, h1 = SIGHT['head']
        head = g.hits(self.mid + up(h0), np.broadcast_to(up(h1 - h0), self.mid.shape), solid)
        w = self.walk + up(SIGHT['walk'])
        cut = g.hits(w[:, 0], w[:, 1] - w[:, 0], solid) | g.hits(w[:, 1], w[:, 2] - w[:, 1], solid)
        return dict(floor=(int(floor.sum()), len(dry)), head=(int(head.sum()), len(self.mid)), cut=(int(cut.sum()), len(w)))


def share(c): return 100.0 * c[0] / c[1] if c[1] else 0.0


def faults(m):
    """the limits a place breaks, as text"""
    out = []
    if not m['floor'][1]: out.append('no dry navmesh triangle')
    elif share(m['floor']) < LIMITS['floor']: out.append('floor under %g %%' % LIMITS['floor'])
    if share(m['cut']) > LIMITS['cut']: out.append('more than %g %% of the walk lines cut' % LIMITS['cut'])
    return out


def _place(path):
    try:
        p = Place(path)
        if not len(p.mid): raise ValueError('no navmesh')
        return path, p.meta.get('set', ''), p.turned, p.measure(), p.measure(transposed=True), None
    except (OSError, ValueError, KeyError) as e:
        return path, '', 0, None, None, str(e) or type(e).__name__


def files(paths):
    out = []
    for p in paths:
        if not os.path.isdir(p): out.append(p); continue
        for root, dirs, names in os.walk(p):
            dirs.sort(); out += [os.path.join(root, n) for n in sorted(names) if n.endswith('.mfoenv')]
    return out


def run(paths, procs=6, log=print):
    """-> 0 when every place is inside LIMITS and the control is clearly worse, else 1"""
    todo = files(paths)
    if not todo: log('no .mfoenv file'); return 1
    if procs > 1 and len(todo) > 1:
        with multiprocessing.Pool(min(procs, len(todo))) as pool: got = pool.map(_place, todo, chunksize=1)
    else: got = [_place(p) for p in todo]
    total = collections.defaultdict(lambda: {k: [0, 0] for k in ('floor', 'head', 'cut', 'floor_t', 'cut_t')}); bad = []; turned = 0
    log('%-86s %7s %7s %6s   %s' % ('place', 'floor', 'nohead', 'cut', 'control (transposed): floor, cut'))
    for path, setname, nturn, m, t, err in got:
        name = os.path.basename(path)
        if err: log('%-86s FAIL: %s' % (name, err)); bad.append((name, err)); continue
        why = faults(m); turned += nturn
        for s in (setname, 'all'):
            for k, v in (('floor', m['floor']), ('head', m['head']), ('cut', m['cut']), ('floor_t', t['floor']), ('cut_t', t['cut'])):
                total[s][k][0] += v[0]; total[s][k][1] += v[1]
        log('%-86s %6.1f%% %6.2f%% %5.2f%%   %5.1f%% %5.2f%%%s' % (name, share(m['floor']), share(m['head']), share(m['cut']), share(t['floor']),
                                                           share(t['cut']), '   FAIL: ' + ', '.join(why) if why else ''))
        if why: bad.append((name, ', '.join(why)))
    for s in sorted(total, key=lambda s: (s == 'all', s)):
        n = total[s]
        log('%-86s %6.1f%% %6.2f%% %5.2f%%   %5.1f%% %5.2f%%' % ('total ' + s, share(n['floor']), share(n['head']), share(n['cut']), share(n['floor_t']), share(n['cut_t'])))
    weak = False
    if turned < LIMITS['control_turned']: log('control not judged: %d turned instances, under %d' % (turned, LIMITS['control_turned']))
    else:
        n = total['all']
        weak = not (share(n['floor_t']) <= share(n['floor']) - LIMITS['control_floor'] and share(n['cut_t']) >= LIMITS['control_cut'] * share(n['cut']))
        log('control (%d turned instances): %s' % (turned, 'FAIL: the transposed rotation is not clearly worse' if weak else 'clearly worse'))
    log('%d places, %d fail%s' % (len(got), len(bad), ':' if bad else ''))
    for name, why in bad: log('  %s: %s' % (name, why))
    return 1 if bad or weak else 0
