#!/usr/bin/env python3
"""IS --ray-replay AWAKE (real-cover plan section 4, RC-S4)? The place's file is spoilt in one way at a time and the replay must turn red.

usage: ray_plant.py <simulator> <place.mfoenv with solids> <MFO.log> <out dir> [--set Tuxborn]
       exit 0 = the clean place passes, every fault of FAULTS that is said to be seen here is red. --set: the scan the place came from, for the two faults that export it again.

The faults are made in the FILE (tools/envextract/fmt.py), so no simulator is built. A fault this place cannot show (`here` False) is run and printed, and names the row that
catches it: solid_plant.sh (tools/gpu/raycheck), solid_rows.cpp. TO ADD ONE: a function and a row of FAULTS."""
import argparse, collections, os, re, struct, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, '..', 'envextract'))
import fmt  # noqa: E402


class Place:
    def __init__(self, path):
        self.path = path; self.secs = [list(s) for s in fmt.sections(open(path, 'rb').read())]; self.read = fmt.read(path)
    def rows(self, tag, st): return [list(st.unpack_from(s[1], st.size * i)) for s in self.secs if s[0] == tag for i in range(s[3])]
    def put(self, tag, st, rows):
        for s in self.secs:
            if s[0] == tag: s[1] = b''.join(st.pack(*r) for r in rows); s[3] = len(rows)
    def write(self, path): fmt._pack(path, [tuple(s) for s in self.secs])


def no_wall(p):
    names = [p.read['sstr'](m[0]) for m in p.read['solm']]; n = collections.Counter(i[2] for i in p.read['soli'] if 'wall' in names[i[2]].rsplit('\\', 1)[-1])
    worst, count = n.most_common(1)[0]; p.put(b'SOLI', fmt.SOLI, [r for r in p.rows(b'SOLI', fmt.SOLI) if r[2] != worst]); return '%d x %s' % (count, names[worst])
def no_rotation(p): p.put(b'SOLI', fmt.SOLI, [r[:6] + [0.0] * 3 + r[9:] for r in p.rows(b'SOLI', fmt.SOLI)])
def no_land(p): n = len(p.rows(b'LAND', fmt.LAND)); p.put(b'LAND', fmt.LAND, []); return '%d cells' % n
def havok_scale(p): p.put(b'SOLV', fmt.SOLV, [[1.1 * x for x in r] for r in p.rows(b'SOLV', fmt.SOLV)])
def no_props(p): t = p.rows(b'SOLT', fmt.SOLT); p.put(b'SOLT', fmt.SOLT, [r[:3] + [0 if r[3] == 10 else r[3]] + r[4:] for r in t]); return '%d triangles of layer 10' % sum(r[3] == 10 for r in t)


def again(a, dst, min_solid=None, layer=None):
    """the place exported again from the game's files: with another size limit, or with one more layer (written as layer 1, for the kernel drops what is not on its own list)"""
    import envextract as X, scan, solids, nifcol
    X.ORDER[:] = []; sc = again.sc = getattr(again, 'sc', None) or scan.load(X.SCAN(a.set)); keep = dict(nifcol.SOLID_LAYERS)
    if layer: nifcol.SOLID_LAYERS[layer] = 'planted'
    try: add = solids.Solids(sc, a.set, min_solid).append(a.place, dst)
    finally: nifcol.SOLID_LAYERS.clear(); nifcol.SOLID_LAYERS.update(keep)
    if layer: p = Place(dst); t = p.rows(b'SOLT', fmt.SOLT); n = sum(r[3] == layer for r in t); p.put(b'SOLT', fmt.SOLT, [r[:3] + [1 if r[3] == layer else r[3]] + r[4:] for r in t]); p.write(dst); return '%d triangles of layer %d' % (n, layer)
    return '%d instances' % add['solids']['instances']


FAULTS = [  # name, what is done, does the replay see it here, who else must
    ('solids-off', None, True, ''),
    ('wall-model-gone', no_wall, True, ''),
    ('rotation-ignored', no_rotation, True, ''),
    ('land-dropped', no_land, True, ''),
    ('min-solid-256', lambda a, d: again(a, d, min_solid=256.0), True, ''),
    ('layer-more', lambda a, d: again(a, d, layer=4), False, 'solid_plant.sh layer-too-many'),
    ('layer-less-props', no_props, False, 'solid_plant.sh layer-missing-props'),
    ('scale-10-percent', havok_scale, True, ''),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); [ap.add_argument(x) for x in ('sim', 'place', 'log', 'out')]; ap.add_argument('--set', default='Tuxborn'); a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True); bad = 0
    def replay(path, *more):
        r = subprocess.run([a.sim, '--ship', 'game', *more, '--env', path, '--ray-replay', a.log], capture_output=True, text=True); s = r.stdout + r.stderr
        m = lambda k: (re.findall(k + r'.*agree\s+([\d.]+) %', s) or ['?'])[0]
        refused = re.findall(r'PLACE REFUSED .*?: (.*)', s); return r.returncode, 'all %s %%, blocked %s %%' % (m('all rays'), m('blocked in the game')) if not refused else 'refused: ' + refused[0][:110], 'RAY-REPLAY FAIL' in s or bool(refused)
    rc, text, _ = replay(a.place); print('clean: exit %d, %s' % (rc, text)); bad += rc != 0
    for name, make, here, other in FAULTS:
        path = os.path.join(a.out, name + '.mfoenv'); note = ''; more = ()
        if make is None: path = a.place; more = ('--ship-set', 'solids=off')
        elif make.__code__.co_argcount == 2: note = make(a, path)
        else: p = Place(a.place); note = make(p) or ''; p.write(path)
        rc, text, red = replay(path, *more); red = red and rc != 0; ok = red or not here; bad += not ok
        print('%-8s %-18s %s%s%s' % ('red' if red else 'NOT SEEN' if here else 'green', name, text, ' (%s)' % note if note else '', '' if red or not other else ' -> ' + other), flush=True)
        if path != a.place: os.remove(path)
    print('ray_plant: %s' % ('FAIL' if bad else 'PASS')); return 1 if bad else 0


if __name__ == '__main__': sys.exit(main())
