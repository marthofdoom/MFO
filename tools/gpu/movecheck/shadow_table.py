#!/usr/bin/env python3
"""tools/gpu/movecheck/shadow_table.py <out dir> <tools/iaus_sim> <e1.jobs> <regex of the jobs that run the movement pass>

Judges the shadow runs of g5c.sh (<out>/shadow/<job>.out against <out>/e1/base-t8/<job>.out) and puts their fill tables into one:
line 1 the totals, then one `fill` line a list, the fullest first (paths first of all: MFO-B1026). Exit 1: a job failed, differs from the
base, did not report, or a list refused."""
import os, re, sys
out, simdir, jobs, moves = sys.argv[1:5]
sys.path.insert(0, simdir)
from store import norm_output

def norm(p):
    t = norm_output("\n".join(l for l in open(p, errors="replace").read().split("\n") if not l.startswith("SHADOW")))
    t = re.sub(r"\bbin=[0-9a-fA-F]+", "bin=X", t)
    t = re.sub(r"[0-9.]+ ms each", "X ms each", t); t = re.sub(r"wall [0-9.]+ s", "wall X s", t)
    t = re.sub(r"(MOVECOST .*?fights)\s+[0-9.]+ ms a fight\s+[0-9.]+ ms a window \(worst [0-9.]+\)", r"\1 X ms a fight X ms a window (worst X)", t)
    return t.replace(out, "<OUT>").replace("<OUT>/shadow/", "<OUT>/e1/base-t8/")

FILL = re.compile(r"^SHADOW fill (.+?)\s+most\s+(\d+) of\s+(\d+)\s+highest share\s+([0-9.]+)%( \(sized to it\))?\s+\((.*?)\)\s+rows moved (\d+), most in a call (\d+)")
bad, calls, windows, ran, fills = [], 0, 0, 0, {}
for line in open(jobs).read().splitlines():
    n = line.split("\t", 1)[0]
    if not n: continue
    o = "%s/shadow/%s.out" % (out, n); ran += 1
    rc = open(o[:-4] + ".rc").read().strip() if os.path.exists(o[:-4] + ".rc") else "none"
    if rc != "0": bad.append("%s rc %s: %s" % (n, rc, (open(o[:-4] + ".err", errors="replace").read().strip().split("\n") or [""])[-1][:300])); continue
    if norm(o) != norm("%s/e1/base-t8/%s.out" % (out, n)): bad.append("%s: the output is not the base's" % n)
    m = re.search(r"^SHADOW calls (\d+) windows (\d+) differences 0 refused 0$", open(o, errors="replace").read(), re.M)
    if not m:
        if re.match(moves, n): bad.append("%s: no shadow report" % n)
        continue
    calls += int(m.group(1)); windows += int(m.group(2))
    for l in open(o, errors="replace"):
        f = FILL.match(l)
        if not f: continue
        k = f.group(1); r = fills.setdefault(k, [0, 0, -1.0, "", "", 0, 0, f.group(5) is not None])
        if int(f.group(2)) > r[0]: r[0], r[1] = int(f.group(2)), int(f.group(3))
        if float(f.group(4)) > r[2]: r[2], r[3], r[4] = float(f.group(4)), f.group(6), n
        r[5] += int(f.group(7)); r[6] = max(r[6], int(f.group(8)))
if not fills: bad.append("no fill table at all")
print("shadow jobs %d calls %d windows %d differences 0 refused 0 failed %d" % (ran, calls, windows, len(bad)))
for b in bad: print("BAD " + b)
for k, r in sorted(fills.items(), key=lambda e: (e[0] != "paths", e[1][7], -e[1][2])):
    print("fill %s most %d of %d, highest share %.1f%%%s (%s, %s); rows moved %d, most in a call %d" % (k, r[0], r[1], r[2], " (sized to it)" if r[7] else "", r[3], r[4], r[5], r[6]))
sys.exit(1 if bad else 0)
