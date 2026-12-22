#!/usr/bin/env python3
"""tools/gpu/dense/knobs.py -- random tunings over THE DRIVER'S WHOLE KNOB TABLE, for `check knobs:<file>:<spec>` (Knobs.h). Every knob, its name and its values come from
tools/iaus_sim/tune_driver.py's own functions (all_knobs, class_knobs, GLOBALS, spell_knobs with SW_KNOBS, WORTH_KNOBS), never typed here: a new knob there is drawn here.

  knobs.py --bin <a sim binary (--list-uses)> --out <dir> [--seeds 1-12] [--live 0.25,0.5,1.0]

Seed n writes <out>/k<n>.txt: half of the shared knobs and a third of the class knobs at a value of the driver's own list, plus the outermost values in turn (an even seed draws
only the first and last of a list: the steep and the flat ends). sw.live is drawn by its own files, live-<v>.txt: a tuning the dense text refuses by name (README.md "sw.live").
--edges n: n more tunings, e1.txt ..., whose class knobs stand PAST the lists, where the driver's edge stage looks (its own widen(): x4 / x0.25 of the shared value, or 2 and 4
steps, inside the knob's valid range). Not drawn, because no decision reads them: LOOT_KNOBS (the loot world's). Prints how many knobs of the table the seeds moved at least once: all of them, or it fails."""
import argparse, os, random, subprocess, sys, types
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, "..", "..", "iaus_sim"))
import tune_driver as td

def table(binary):
    td.A = types.SimpleNamespace(bin=os.path.abspath(binary), knobs=None); td.LIVE = None; td.ALLOW_SIGHT_KNOBS = True
    td.text_run = lambda key, cmd, *a, **k: subprocess.run(cmd, capture_output=True, text=True, check=True).stdout   # the driver's own caches its answer in a store: a check has none
    cls, _ = td.all_knobs(); knight = td.class_knobs(sorted(td.KNIGHTS)[0], cls)
    shared = list(td.GLOBALS) + [k for k in td.spell_knobs() if not k[0].startswith("sw.")] + list(td.WORTH_KNOBS); live = [k for k in td.SW_KNOBS]
    if {k[0] for k in live} != {"sw.live"}: sys.exit("knobs.py: the driver has a new sw. knob: does the dense text read it? " + str([k[0] for k in live]))
    return shared, [(k[0], k[1].format(c="*", v="{v}"), k[3], [v for side in ("down", "up") for v in td.widen(k[0], k[2], k[3], side)]) for k in knight], live

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); ap.add_argument("--bin", required=True); ap.add_argument("--out", required=True); ap.add_argument("--seeds", default="1-12"); ap.add_argument("--edges", type=int, default=0); a = ap.parse_args()
    lo, hi = (int(x) for x in a.seeds.split("-")); shared, cls, live = table(a.bin); os.makedirs(a.out, exist_ok=True); moved = set()
    for n in list(range(lo, hi + 1)) + [-e for e in range(1, a.edges + 1)]:   # below 0: an edge tuning
        r = random.Random(7919 * n); pick = lambda v: r.choice([v[0], v[-1]] if n % 2 == 0 else v); out = ["# knobs.py seed %d" % n]
        force = lambda name: n == hi and name not in moved   # the last seed takes what no seed has moved yet
        for name, start, vals in shared:
            if r.random() < 0.5 or force(name): out.append("%s=%.9g" % (name, pick(vals))); moved.add(name)
        seen = set()
        for name, tmpl, vals, past in sorted(cls, key=lambda k: not force("class " + k[0])):
            if n < 0: vals = past
            if not vals: continue
            if (r.random() >= 1 / 3 and not force("class " + name)) or tmpl in seen: continue
            if ".px" in tmpl and tmpl.rsplit(".", 1)[0] in seen: continue   # one x of a curve a tuning: two may cross, which native's editor refuses
            seen |= {tmpl, tmpl.rsplit(".", 1)[0]} if ".px" in tmpl else {tmpl}; out.append(tmpl.format(v="%.9g" % pick(vals))); moved.add("class " + name)
        open(os.path.join(a.out, ("k%d.txt" if n > 0 else "e%d.txt") % abs(n)), "w").write("\n".join(out) + "\n"); print(("k%d" if n > 0 else "e%d") % abs(n) + ": %d knobs moved" % ( len(out) - 1))
    for name, _, vals in live:
        for v in vals: open(os.path.join(a.out, "live-%g.txt" % v), "w").write("%s=%g\n" % (name, v)); moved.add(name)
    every = {k[0] for k in shared} | {"class " + k[0] for k in cls} | {k[0] for k in live}; miss = sorted(every - moved)
    print("%d of the driver's %d knobs moved at least once%s" % (len(every) - len(miss), len(every), ": MISSING " + " ".join(miss) if miss else "")); sys.exit(bool(miss))
if __name__ == "__main__": main()
