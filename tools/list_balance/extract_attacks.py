#!/usr/bin/env python3
"""list_balance/extract_attacks.py -- WHICH ATTACKS a race has with each weapon, how likely each is, and how long it takes, for the simulator's foe rules
(tools/iaus_sim/FoeAi.h foeAttack, foeAttackPick, foeBash; iaus-sim-v4.md 41).

The game's fighter picks among his race's attack records (RACE ATKD / ATKE). It keeps an attack only when the animation set of what he holds has that EVENT, and
reads its hit time from the animation (1.6.1170 0x8a3960 (49176), 0x8a3d30 (49177)). So three things of the installed list are joined here:
  RACE ATKD / ATKE                    damage, chance, flags (2 bash, 4 power, 8 left hand), stagger, strike angle, recovery, stamina, the event
  meshes/animationsetdatasinglefile   per creature project: which events there are under which iLeftHandType / iRightHandType, and their clips
  meshes/animationdatasinglefile      per clip: HitFrame, AttackWinStart (the next attack may start), attackStop, and the clip's length
The two text files are the enabled mod's with the highest priority, else the ones in "Skyrim - Animations.bsa". Its own file, so that world.json and sim.json stay as
they are. Same arguments as extract.py. READ-ONLY on the list, never committed.
NOT SEEN: a mod that swaps an animation file (.hkx) or adds attack events inside one (the MCO family) changes times these two text files do not hold.
  -> ~/.cache/mfo-list-balance/<name>.attacks.json  {"attacksSchema": 1, "list", "races": {EDID: {"project", "sets": [{"left": [lo, hi], "right": [lo, hi], "at": [row, ..]}]}}}
Every set whose two hand types fit is active at once (a project has one with no condition beside the weapon sets), so a reader joins them.
row = [event, flags, chance, damageMult, stagger, strikeAngle, recovery, staminaMult, hit s, end s]; end = until he may start the next one. Seconds at weapon speed 1.
"""
import argparse, json, os, re, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extract
from extract import ei, f32, find_plugins, scan, u32

SETS, CLIPS = 'animationsetdatasinglefile.txt', 'animationdatasinglefile.txt'
ANY = [0, 99]


def bsa_file(path, want):
    """One file of an SSE archive (version 105), by its lower-case path; None when it is not there."""
    with open(path, 'rb') as f:
        magic, ver, off, aflags, ndir, nfile = struct.unpack('<4s5I', f.read(24))
        if magic != b'BSA\0' or ver != 105: raise SystemExit('%s: not an SSE archive' % path)
        f.seek(0); head = f.read(off + ndir * 24)
        want_dir, want_name = want.rsplit('\\', 1); recs = []; p = off
        counts = [struct.unpack_from('<QIIQ', head, p + i * 24)[1] for i in range(ndir)]
        f.seek(off + ndir * 24)
        for n in counts:
            ln = f.read(1)[0]; d = f.read(ln).rstrip(b'\0').decode('latin1').lower()
            for _ in range(n): h, sz, o = struct.unpack('<QII', f.read(16)); recs.append((d, sz, o))
        names = f.read(struct.unpack_from('<I', head, 28)[0]).split(b'\0')
        for (d, sz, o), nm in zip(recs, names):
            if d != want_dir or nm.decode('latin1').lower() != want_name: continue
            packed = bool(sz & 0x40000000) != bool(aflags & 4); sz &= 0x3FFFFFFF; f.seek(o)
            if aflags & 0x100: k = f.read(1)[0]; f.read(k); sz -= k + 1
            if not packed: return f.read(sz)
            import lz4.frame
            f.read(4); return lz4.frame.decompress(f.read(sz - 4))
    return None


def anim_text(a, name):
    """-> (lines, where from)"""
    if not a.vanilla:
        mods = [l[1:].strip() for l in open(os.path.join(a.list, 'profiles', a.profile, 'modlist.txt'), encoding='utf-8', errors='replace') if l.startswith('+')]
        for d in [os.path.join(a.list, 'overwrite')] + [os.path.join(a.list, 'mods', m) for m in mods] + [os.path.join(a.list, d) for d in a.data]:
            for m in ('meshes', 'Meshes'):
                p = os.path.join(d, m, name)
                if os.path.isfile(p): return [x.rstrip('\r') for x in open(p, encoding='latin1', newline='').read().split('\n')], p
    for d in a.data:
        p = os.path.join(a.list, d, 'Skyrim - Animations.bsa')
        if os.path.isfile(p):
            b = bsa_file(p, 'meshes\\' + name)
            if b: return [x.rstrip('\r') for x in b.decode('latin1').split('\n')], p
    raise SystemExit('no %s in an enabled mod or in Skyrim - Animations.bsa' % name)


def read_sets(L):
    """-> project (lower, no extension) -> [(left range, right range, {event lower: [clip, ..]})], the sets that hold attacks and need no mount"""
    n = int(L[0]); proj = L[1:n + 1]; i = n + 1; out = {}
    for p in proj:
        k = int(L[i]); i += 1 + k; sets = []
        for _ in range(k):
            if L[i] != 'V3': raise SystemExit('animation set data: line %d is not V3' % (i + 1))
            i += 2 + int(L[i + 1]); c = int(L[i]); cond = {L[i + 1 + 3 * j]: [int(L[i + 2 + 3 * j]), int(L[i + 3 + 3 * j])] for j in range(c)}; i += 1 + 3 * c
            t = int(L[i]); i += 1; at = {}
            for _ in range(t): m = int(L[i + 2]); at[L[i].lower()] = L[i + 3:i + 3 + m]; i += 3 + m
            i += 1 + 3 * int(L[i])
            if at and cond.get('iWantMountedWeaponAnims', [0, 0])[0] == 0: sets.append((cond.get('iLeftHandType', ANY), cond.get('iRightHandType', ANY), at))
        out[os.path.splitext(p.replace('\\', '/').split('/')[-1])[0].lower()] = sets
    return out


def read_clips(L):
    """-> project -> clip name lower -> (hit s or None, end s)"""
    n = int(L[0]); proj = L[1:n + 1]; i = n + 1; out = {}
    for p in proj:
        k = int(L[i]); B = L[i + 1:i + 1 + k]; i += 1 + k; j = 2 + int(B[1]); motion = int(B[j]); j += 1; raw = []
        while j < len(B):
            if B[j] == '': j += 1; continue
            nt = int(B[j + 5]); ev = {}
            for t in B[j + 6:j + 6 + nt]: e, s = re.match(r'(.*?)[: ]*([-+.\de]+)$', t).groups(); ev.setdefault(e.lower(), float(s))   # some mods write a space for the colon
            raw.append((B[j].lower(), int(B[j + 1]), abs(float(B[j + 2])) or 1.0, ev)); j += 6 + nt
        dur = {}
        if motion:
            k = int(L[i]); B = L[i + 1:i + 1 + k]; i += 1 + k; j = 0
            while j < len(B):
                if B[j] == '': j += 1; continue
                cid = int(B[j]); dur[cid] = float(B[j + 1]); j += 3 + int(B[j + 2]); j += 1 + int(B[j])
        cl = {}
        for nm, cid, sp, ev in raw:
            end = next((ev[e] for e in ('attackwinstart', 'attackstop') if e in ev), dur.get(cid))
            if nm not in cl and end: cl[nm] = (ev['hitframe'] / sp if 'hitframe' in ev else None, end / sp)
        out[os.path.splitext(p)[0].lower()] = cl
    return out


def join(attacks, sets, clips, stats):
    """The race's records under each set: a record stays when the set has its event and the event's first clip a hit time (the engine reads the first clip's)."""
    out = []
    for left, right, at in sets:
        rows = []
        for ev, d in attacks:
            cs = [clips[c.lower()] for c in at.get(ev.lower(), []) if c.lower() in clips]
            if ev.lower() not in at: stats['noEvent'] += 1; continue
            if not cs or not cs[0][0]: stats['noHit'] += 1; continue
            end = sum(c[1] for c in cs) / len(cs)   # MODEL: the mean over the event's clips (a chain goes through them)
            rows.append([ev, d['flags'], d['chance'], d['dmg'], d['stagger'], d['strike'], d['recovery'], d['sta'], round(cs[0][0], 3), round(max(end, cs[0][0]), 3)])
        if rows: out.append(dict(left=left, right=right, at=rows))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--list', required=True); ap.add_argument('--profile', required=True); ap.add_argument('--data', action='append', default=[])
    ap.add_argument('--name'); ap.add_argument('--out'); ap.add_argument('--vanilla', action='store_true')
    a = ap.parse_args(); name = a.name or ('Vanilla' if a.vanilla else os.path.basename(a.list.rstrip('/')))
    order, where = find_plugins(a.list, a.profile, a.data)
    if a.vanilla: order = order[:5]
    extract.WANT = {b'RACE'}; win = {}
    for pl in order:
        p = where.get(pl.lower())
        if not p: continue
        try: masters, light, recs = scan(p)
        except Exception as e: print('skip', pl, e, file=sys.stderr); continue
        names = [m.lower() for m in masters] + [pl.lower()]
        for sig, fid, subs in recs:
            owner = names[min(fid >> 24, len(names) - 1)]; atk = []; cur = None; hkx = None; graph = False
            for t, d in subs:
                if t == 'ATKD' and len(d) >= 44: cur = d
                elif t == 'ATKE' and cur is not None:
                    atk.append((ei._zstr(d), dict(dmg=round(f32(cur, 0), 3), chance=round(f32(cur, 4), 3), flags=u32(cur, 12), strike=round(f32(cur, 20), 1), stagger=round(f32(cur, 24), 3), recovery=round(f32(cur, 36), 3), sta=round(f32(cur, 40), 3)))); cur = None
                elif t == 'NAM3': graph = True
                elif t == 'MODL' and graph and hkx is None: hkx = ei._zstr(d)
            win[(owner, fid & (0xFFF if light and owner == pl.lower() else 0xFFFFFF))] = (ei._zstr(next((x for t, x in subs if t == 'EDID'), b'')), atk, hkx or '')
    sl, sf = anim_text(a, SETS); cl, cf = anim_text(a, CLIPS); sets = read_sets(sl); clips = read_clips(cl)
    stats = dict(noEvent=0, noHit=0); races = {}; bare = []
    for e, atk, hkx in win.values():
        p = os.path.splitext(hkx.replace('\\', '/').split('/')[-1])[0].lower(); s = join(atk, sets.get(p, []), clips.get(p, {}), stats)
        races[e] = dict(project=p, sets=s)
        if atk and not any(r for q in s for r in q['at']): bare.append('%s (%s)' % (e, p or 'no graph'))
    path = a.out or os.path.expanduser('~/.cache/mfo-list-balance/%s.attacks.json' % name)
    json.dump(dict(attacksSchema=1, list=name, races=dict(sorted(races.items()))), open(path, 'w'), separators=(',', ':'))
    print(path, 'races', len(races), 'with attack records but none a graph plays', len(bare), bare[:12], stats); print('  sets from', sf); print('  clips from', cf)


if __name__ == '__main__':
    main()
