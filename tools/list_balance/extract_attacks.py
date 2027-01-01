#!/usr/bin/env python3
"""list_balance/extract_attacks.py -- WHICH ATTACKS a race has with each weapon, how likely each is, and how long it takes, for the simulator's foe rules
(tools/iaus_sim/FoeAi.h foeAttack, foeAttackPick, foeBash; iaus-sim-v4.md 41).

The game's fighter picks among HIS attack records: his own (NPC_ ATKR / ATKD / ATKE) where he has any, else his race's (RACE ATKD / ATKE). It keeps an attack only when the
animation set of what he holds has that EVENT, and reads its hit time from the animation (1.6.1170 0x8a3960 (49176), 0x8a3d30 (49177)). So three things of the installed list are joined here:
  RACE, NPC_ ATKD / ATKE              damage, chance, flags (2 bash, 4 power, 8 left hand), stagger, attack angle, strike angle, recovery, stamina, the event
  RACE UNES                           the slot of his bare hands: the left hand's (DOBJ 'LHEQ') = he strikes with the left-hand attacks (0x8a25b0 (49167))
  meshes/animationsetdatasinglefile   per creature project: which events there are under which iLeftHandType / iRightHandType, and their clips
  meshes/animationdatasinglefile      per clip: HitFrame, AttackWinStart (the next attack may start), AttackWinEnd (from now on not until attackStop), attackStop, and the clip's length; and how far the clip carries him until its hit frame
The two text files are the enabled mod's with the highest priority, else the ones in "Skyrim - Animations.bsa". Its own file, so that world.json and sim.json stay as
they are. Same arguments as extract.py. READ-ONLY on the list, never committed.
NOT SEEN: a mod that swaps an animation file (.hkx) or adds attack events inside one (the MCO family) changes times these two text files do not hold.
WHOSE RECORDS (0x1cc4d0 (14098), 0x442f20 (27405), 0x3bb4b7 in 0x3bad70 (24720)): a template he uses the attack data of (ACBS 0x800), when it has records that are not its race's; else
his own: with an attack race (ATKR) that race's, his own record in place of the one with the same event; without one his own alone; else his race's. A template that is a leveled list: its
first actor (MODEL, as extract_world.py). An actor stands in the file only where that makes another table than his race's.
  -> ~/.cache/mfo-list-balance/<name>.attacks.json  {"attacksSchema": 4, "list", "races": {EDID: {"project", "leftFists", "sets": [{"left": [lo, hi], "right": [lo, hi], "at": [row, ..]}]}},
                                                     "actors": {NPC_ EDID: {"race": EDID, "table": index}}, "tables": [sets, ..]}
Every set whose two hand types fit is active at once (a project has one with no condition beside the weapon sets), so a reader joins them.
row = [event, flags, chance, damageMult, stagger, strikeAngle, recovery, staminaMult, hit s, end s, attack angle, shut s, stop s, forward, right]; angle = where the target must stand, degrees off his front; end = until he may start the next one; shut = until when
(AttackWinEnd); after it not before stop. Seconds at weapon speed 1. Which event does what: 1.6.1170 0x7b7ac0 / 0x7b7b00 / 0x7b7b40 (42812 / 42813 / 42814) set the attack state to 4 / 5 / 0, and a blow starts
only in 0 or 4 (0x6b9030 (38597)). Schema 2 lacked shut and stop, schema 3 the movement.
THE MOVEMENT (forward, right: units from the start of the blow to its hit frame, off the way he faces when it starts; backward and left are negative; null: the file has no motion for the clip, a reader takes 0
and says so). Of the clip the hit time is from, which is the FIRST one the event has in the set data. What that tells and what not:
  sprint, forward, side and back attacks   have events of their own, so they have their own clips and their own movement
  walking and running                      CANNOT BE TOLD. A plain swing's event names its standing clips alone. Its walking and running twins (1HM_RunFwdAttackRight: 83 units) are in no event, the behaviour
                                           graph plays them by his speed. CHOICE: the standing clip, for everybody
  an NPC's own clip                        CANNOT BE TOLD either (2HM_AttackRightNPC and its like: in no event). CHOICE: the event's
  several clips of one event               the first; the others that carry him elsewhere are counted and named
  a mirrored clip ("mirror" in its name)   the file gives it the unmirrored motion, turning included. INFERRED: the game mirrors it, because a bear's blow to his RIGHT is its left one mirrored; so its right is negated
The playback speed changes how long that takes and not how far it goes: the events' times count from the clip's crop start at speed 1 (slowed and plain clips of one animation hold the same numbers), the motion's
from the start of the animation.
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


def motion_line(x):
    """(s, right, forward) of one line of a clip's motion, "t x y z", with the word animmotion behind the time in some mods' files. None: not such a line."""
    w = [v for v in x.split() if v != 'animmotion']
    try: return (float(w[0]), float(w[1]), float(w[2])) if len(w) == 4 else None
    except ValueError: return None


def place(track, t):
    """Where the clip has carried him at t s of the animation: between the lines in a straight line, before the first from nothing, after the last no farther."""
    at = (0.0, 0.0, 0.0)
    for p in track:
        if p[0] >= t: k = (t - at[0]) / (p[0] - at[0]) if p[0] > at[0] else 1.0; return tuple(at[i] + k * (p[i] - at[i]) for i in (1, 2))
        at = p
    return at[1:]


def read_clips(L):
    """-> project -> clip name lower -> (hit s or None, end s, shut s, stop s, (forward, right) until the hit or None: no hit, or no motion in the file)"""
    n = int(L[0]); proj = L[1:n + 1]; i = n + 1; out = {}
    for p in proj:
        k = int(L[i]); B = L[i + 1:i + 1 + k]; i += 1 + k; j = 2 + int(B[1]); motion = int(B[j]); j += 1; raw = []
        while j < len(B):
            if B[j] == '': j += 1; continue
            nt = int(B[j + 5]); ev = {}
            for t in B[j + 6:j + 6 + nt]: e, s = re.match(r'(.*?)[: ]*([-+.\de]+)$', t).groups(); ev.setdefault(e.lower(), float(s))   # some mods write a space for the colon
            raw.append((B[j].lower(), int(B[j + 1]), abs(float(B[j + 2])) or 1.0, float(B[j + 3]), ev)); j += 6 + nt
        dur = {}; track = {}
        if motion:
            k = int(L[i]); B = L[i + 1:i + 1 + k]; i += 1 + k; j = 0
            while j < len(B):
                if B[j] == '': j += 1; continue
                cid = int(B[j]); dur[cid] = float(B[j + 1]); k = int(B[j + 2]); t = [motion_line(x) for x in B[j + 3:j + 3 + k]]; j += 3 + k; j += 1 + int(B[j])
                if t and None not in t: track[cid] = t
        cl = {}
        for nm, cid, sp, crop, ev in raw:
            stop = ev.get('attackstop', dur.get(cid)); end = ev.get('attackwinstart', stop)   # no window: he is free when the attack stops
            if nm in cl or not end: continue
            shut = max(end, ev['attackwinend']) if 'attackwinstart' in ev and 'attackwinend' in ev else max(end, stop or end)   # a window nobody closes lasts until the stop
            move = None
            if 'hitframe' in ev and cid in track:
                (x0, y0), (x1, y1) = place(track[cid], crop), place(track[cid], crop + ev['hitframe']); move = (y1 - y0, (x0 - x1) if 'mirror' in nm else (x1 - x0))
            cl[nm] = (ev['hitframe'] / sp if 'hitframe' in ev else None, end / sp, shut / sp, max(shut, stop or shut) / sp, move)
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
            end, shut, stop = (max(cs[0][0], sum(c[i] for c in cs) / len(cs)) for i in (1, 2, 3))   # MODEL: the mean over the event's clips (a chain goes through them)
            move = cs[0][4]; stats['noMove'] += move is None
            if move and any(c[0] and c[4] and max(abs(c[4][0] - move[0]), abs(c[4][1] - move[1])) > 20 for c in cs[1:]): stats.setdefault('others', set()).add('%s (%s)' % (ev, at[ev.lower()][0]))
            rows.append([ev, d['flags'], d['chance'], d['dmg'], d['stagger'], d['strike'], d['recovery'], d['sta'], round(cs[0][0], 3), round(end, 3), d['angle'], round(shut, 3), round(stop, 3)] + ([round(v, 1) + 0.0 for v in move] if move else [None, None]))
        if rows: out.append(dict(left=left, right=right, at=rows))
    return out


def records(subs):
    """The attack records of one RACE or NPC_, in the file's order: [(event, fields)]"""
    out = []; cur = None
    for t, d in subs:
        if t == 'ATKD' and len(d) >= 44: cur = d
        elif t == 'ATKE' and cur is not None:
            out.append((ei._zstr(d), dict(dmg=round(f32(cur, 0), 3), chance=round(f32(cur, 4), 3), flags=u32(cur, 12), angle=round(f32(cur, 16), 1), strike=round(f32(cur, 20), 1), stagger=round(f32(cur, 24), 3), recovery=round(f32(cur, 36), 3), sta=round(f32(cur, 40), 3)))); cur = None
    return out


def own_records(npcs, lists, races):
    """key -> (race key, his records or None for his race's), as the engine resolves them (WHOSE RECORDS above)."""
    done = {}

    def first(k, depth=0):   # a leveled template: its first actor (MODEL)
        if k in npcs or depth > 8: return k if k in npcs else None
        return next((r for r in (first(e, depth + 1) for e in lists.get(k, ())) if r), None)

    def one(k, depth=0):
        if k in done: return done[k]
        q = npcs[k]; race = q['race']; own = None; t = None
        if q['tpl'] and depth < 12 and q['flags'] & 0x801:
            f = first(q['tpl']); t = one(f, depth + 1) if f and f != k else None
        if t and q['flags'] & 1: race = t[0]
        if t and q['flags'] & 0x800: own = t[1]
        if own is None and (q['atk'] or q['atkr'] in races):
            mine = {e.lower(): (e, d) for e, d in q['atk']}
            if q['atkr'] in races: own = [mine.get(e.lower(), (e, d)) for e, d in races[q['atkr']]['atk']]
            else: own = list(mine.values())
        done[k] = (race, own); return done[k]

    for k in npcs: one(k)
    return done


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--list', required=True); ap.add_argument('--profile', required=True); ap.add_argument('--data', action='append', default=[])
    ap.add_argument('--name'); ap.add_argument('--out'); ap.add_argument('--vanilla', action='store_true')
    a = ap.parse_args(); name = a.name or ('Vanilla' if a.vanilla else os.path.basename(a.list.rstrip('/')))
    order, where = find_plugins(a.list, a.profile, a.data)
    if a.vanilla: order = order[:5]
    extract.WANT = {b'RACE', b'NPC_', b'LVLN', b'DOBJ'}; races = {}; npcs = {}; lists = {}; slot = None
    for pl in order:
        p = where.get(pl.lower())
        if not p: continue
        try: masters, light, recs = scan(p)
        except Exception as e: print('skip', pl, e, file=sys.stderr); continue
        names = [m.lower() for m in masters] + [pl.lower()]
        key = lambda f: (names[min(f >> 24, len(names) - 1)], f & (0xFFF if light and f >> 24 >= len(masters) else 0xFFFFFF))
        for sig, fid, subs in recs:
            get = lambda n: next((d for t, d in subs if t == n), None)
            ref = lambda n: key(u32(d, 0)) if (d := get(n)) and len(d) >= 4 and u32(d, 0) else None
            if sig == 'DOBJ':
                d = get('DNAM') or b''
                for i in range(0, len(d) - 7, 8):
                    if d[i:i + 4] == b'LHEQ': slot = key(u32(d, i + 4))
            elif sig == 'LVLN': lists[key(fid)] = [key(u32(d, 4)) for t, d in subs if t == 'LVLO' and len(d) >= 12]
            elif sig == 'NPC_':
                d = get('ACBS') or b''
                npcs[key(fid)] = dict(edid=ei._zstr(get('EDID') or b''), race=ref('RNAM'), tpl=ref('TPLT'), atkr=ref('ATKR'), flags=struct.unpack_from('<H', d, 18)[0] if len(d) >= 20 else 0, atk=records(subs))
            else:
                hkx = None; graph = False
                for t, d in subs:
                    if t == 'NAM3': graph = True
                    elif t == 'MODL' and graph and hkx is None: hkx = ei._zstr(d)
                races[key(fid)] = dict(edid=ei._zstr(get('EDID') or b''), atk=records(subs), unes=ref('UNES'), project=os.path.splitext((hkx or '').replace('\\', '/').split('/')[-1])[0].lower())
    if slot is None: raise SystemExit("no DOBJ entry 'LHEQ': which slot is the left hand's is not known")
    sl, sf = anim_text(a, SETS); cl, cf = anim_text(a, CLIPS); sets = read_sets(sl); clips = read_clips(cl)
    stats = dict(noEvent=0, noHit=0, noMove=0); out = {}; bare = []
    for r in races.values():
        p = r['project']; r['sets'] = join(r['atk'], sets.get(p, []), clips.get(p, {}), stats)
        out[r['edid']] = dict(project=p, sets=r['sets'], **({'leftFists': 1} if r['unes'] == slot else {}))
        if r['atk'] and not any(x for q in r['sets'] for x in q['at']): bare.append('%s (%s)' % (r['edid'], p or 'no graph'))
    actors = {}; own = 0; made = {}; more = dict(noEvent=0, noHit=0, noMove=0); tables = []; at = {}; same = lambda sets: json.dumps([dict(q, at=sorted(q['at'])) for q in sets])   # the order of the records says nothing
    for k, (race, atk) in own_records(npcs, lists, races).items():
        r = races.get(race)
        if atk is None or not r or not npcs[k]['edid']: continue
        own += 1; h = (race, json.dumps(atk))
        if h not in made: made[h] = join(atk, sets.get(r['project'], []), clips.get(r['project'], {}), more)
        t = same(made[h])
        if t == same(r['sets']): continue
        if t not in at: at[t] = len(tables); tables.append(made[h])
        actors[npcs[k]['edid']] = dict(race=r['edid'], table=at[t])
    path = a.out or os.path.expanduser('~/.cache/mfo-list-balance/%s.attacks.json' % name)
    json.dump(dict(attacksSchema=4, list=name, races=dict(sorted(out.items())), actors=dict(sorted(actors.items())), tables=tables), open(path, 'w'), separators=(',', ':'))
    others = sorted(stats.pop('others', set()) | more.pop('others', set()))
    print(path, 'races', len(out), 'with attack records but none a graph plays', len(bare), bare[:12], stats); print('  sets from', sf); print('  clips from', cf)
    print('  rows whose clip has no motion in the file (null, read as standing):', stats['noMove'] + more['noMove'], ' events whose other clips carry him more than 20 units elsewhere than the first:', len(others), others)
    print('  bare hands of the left slot:', sorted(e for e, r in out.items() if r.get('leftFists'))); print('  actors with attack data of their own', own, 'of', len(npcs), 'another table than the race', len(actors), 'distinct', len(tables))


if __name__ == '__main__':
    main()
