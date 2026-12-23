#!/usr/bin/env python3
"""list_balance/extract_cast_perks.py -- which MASTERY PERK every castable spell names (SPIT offset 32), for the simulator's spell prices (iaus-sim-v4.md 34).

A cost perk asks the spell for that perk (condition 713, SpellHasCastingPerk), not for its skill level. The older extracts do not hold it, and this file is its own
so that they stay as they are: compile_world.py joins it when it is there. Same arguments as extract.py; READ-ONLY on the list.
  -> ~/.cache/mfo-list-balance/<name>.castperks.json   {"key": {"<owner>:<hex>": id}, "edid": {"<EDID>": id}}
id = the perk's own FormID when Skyrim.esm owns it (the 25 mastery perks), 0 = the spell names none, -1 = another plugin's perk, or two spells of one EDID that differ.
"""
import argparse, json, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extract
from extract import ei, find_plugins, scan, u32


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--list', required=True); ap.add_argument('--profile', required=True); ap.add_argument('--data', action='append', default=[])
    ap.add_argument('--name'); ap.add_argument('--out'); ap.add_argument('--vanilla', action='store_true')
    a = ap.parse_args(); name = a.name or ('Vanilla' if a.vanilla else os.path.basename(a.list.rstrip('/')))
    order, where = find_plugins(a.list, a.profile, a.data)
    if a.vanilla: order = order[:5]
    extract.WANT = {b'SPEL'}; win = {}
    for pl in order:
        p = where.get(pl.lower())
        if not p: continue
        try: masters, light, recs = scan(p)
        except Exception as e: print('skip', pl, e, file=sys.stderr); continue
        names = [m.lower() for m in masters] + [pl.lower()]

        def ref(fid):
            owner = names[min(fid >> 24, len(names) - 1)]
            return owner, fid & (0xFFF if (light and owner == pl.lower()) else 0xFFFFFF)
        for sig, fid, subs in recs:
            d = next((x for t, x in subs if t == 'SPIT'), None)
            if d is None or len(d) < 36: continue
            pk = u32(d, 32); o, loc = ref(pk) if pk else ('', 0)
            win[ref(fid)] = (ei._zstr(next((x for t, x in subs if t == 'EDID'), b'')), 0 if not pk else loc if o == 'skyrim.esm' else -1)
    ed = {}
    for e, v in win.values(): ed[e] = v if ed.get(e, v) == v else -1
    path = a.out or os.path.expanduser('~/.cache/mfo-list-balance/%s.castperks.json' % name)
    json.dump(dict(key={'%s:%x' % k: v[1] for k, v in sorted(win.items())}, edid=dict(sorted(ed.items()))), open(path, 'w'), separators=(',', ':'))
    print(path, 'spells', len(win), 'naming a perk', sum(1 for v in win.values() if v[1] > 0), 'of another plugin', sum(1 for v in win.values() if v[1] < 0))


if __name__ == '__main__':
    main()
