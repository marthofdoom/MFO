#!/usr/bin/env python3
"""tools/gpu/dense/defects.py <files for check...> -- defects of the TEXT, what no table can carry (the tables' are Plants.h): each row changes one place of a private copy
of Dense.h, builds check on it and wants it refused. Text that is no longer in Dense.h fails too: the row went stale. TO ADD ONE: a row (name, old, new).
DN = the build folder of host.sh (which must have run), CPUS = the cores."""
import os, re, subprocess, sys
ROWS = [
    ("the running decision is cut by the bound", "!(all & kRun) && !(s >= w.ask", "!(s >= w.ask"),
    ("the cap reads one target more of its row", "MadeOf(i, k) < w.limLeft", "MadeOf(i, k) <= w.limLeft"),
    ("the tail of the ranked list is not pruned", "if (w.score[j] - U.tieEps > s", "if (false && w.score[j] - U.tieEps > s"),
    ("two rows of one key in a tie lose their order", "SameKey(i, j) && w.rs[i]", "false && w.rs[i]"),
    ("a taunt that cools is not counted by the cap", "p.Take(&w.made); if ((f.bits & aTaunted) || (B.hardTaunt & fs)) return;", "if ((f.bits & aTaunted) || (B.hardTaunt & fs)) return; p.Take(&w.made);"),
]
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
DN = os.environ.get("DN", "/mnt/gaming/modlists/Projects/_tuning/gpu-plan/d1/b"); PRE = ["taskset", "-c", os.environ.get("CPUS", "10-15"), "nice", "-n", "19"]
here, w = f"{ROOT}/tools/gpu/dense", f"{DN}/defects"; inc = f"{w}/inc/gpu"; os.makedirs(f"{inc}/dense", exist_ok=True)
def link(src, dst):
    if os.path.lexists(dst): os.unlink(dst)
    os.symlink(src, dst)
for d in ("w0", "w1", "dllequiv"): link(f"{ROOT}/tools/gpu/{d}", f"{inc}/{d}")
for f in os.listdir(here):
    if f.endswith(".h") and f != "Dense.h": link(f"{here}/{f}", f"{inc}/dense/{f}")
dst = f"{inc}/dense/Dense.h"
if os.path.islink(dst): os.unlink(dst)
text = open(f"{here}/Dense.h").read(); bad = 0
for name, old, new in ROWS:
    if text.count(old) < 1: print(f"defect ({name}): its text is not in Dense.h: STALE"); bad += 1; continue
    with open(dst, "w") as f: f.write(text.replace(old, new, 1))
    subprocess.run(PRE + ["g++", "-std=c++23", "-O2", "-march=x86-64-v3", "-ffp-contract=off", "-DMFO_K_STD=1", "-w", "-I", f"{w}/inc", "-I", f"{ROOT}/native", f"{here}/check.cpp"] + [f"{DN}/{o}.o" for o in ("Curves", "Catalogue", "ClassCurves", "Score", "SpellWorth", "Explain")] + ["-o", f"{w}/check"], check=True)
    r = subprocess.run(PRE + [f"{w}/check"] + sys.argv[1:], capture_output=True, text=True); rows = re.findall(r"^\| \w+ \| (\d+) \| \d+ \| \d+ \| \d+ \| (\d+) \|", r.stdout, re.M); n, u = sum(int(a) for a, _ in rows), sum(int(b) for _, b in rows)
    ok = r.returncode == 3 and u > 0; bad += not ok; print(f"defect ({name}): {u} of {n} boards unlike: {'CAUGHT' if ok else 'NOT CAUGHT, exit ' + str(r.returncode)}", flush=True)
print(f"PASS: {len(ROWS)} of {len(ROWS)} text defects caught" if not bad else "FAIL"); sys.exit(bool(bad))
