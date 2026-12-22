#!/usr/bin/env python3
"""tools/gpu/dense/rec.py -- records the dense decision's proof boards (iaus_sim/GpuRec.h) with the TUNE'S OWN commands: every command line is built by
tools/iaus_sim/tune_driver.py's functions (followup_args, apply_cells, world_flags, sim_cmd, gap_cmd), never typed here. The boards are game data: --out stays outside git.

  rec.py --bin <a sim built with SIM_CXXFLAGS=-DSIM_GPU_REC> --out <dir> [--groups tune,strict,extra] [--jobs N] [--cpus 10-15] [--print] [--only <regex>]

  tune    the follow-up round's training run of every cell (38 with --unfinished), builtin world; the pooled run on each list; the configs "off" and "shipped"
  strict  the oracle gap run (gap_cmd) of every cell with the strict road and the strict move caps
  extra   NOT the tune's: the same training run with the roads the tune leaves off (EXTRA below). To reach another rule by recording, add a row there.
"""
import argparse, concurrent.futures as cf, os, re, subprocess, sys, types
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, "..", "..", "iaus_sim"))
import tune_driver as td
STRICT = ["--position-road", "strict", "--move-caps", "strict"]     # the strict oracle's switches; the order race's cuts ride along by themselves (oracle_cut_args)
CASTERS, MIXED = "mage,evoker,conjurer,healer,warlock,mage-off", "knight,archer,thief,evoker,healer,melee-off,ranged-off,mage-off,templar,spellsword"
EXTRA = {                                                           # name: (cells, switches)
    "scroll": (MIXED, ["--scroll-road"]), "roads": (MIXED, ["--roads", "ground,block,bash"]), "regroup": (MIXED, ["--regroup-road"]), "decast": (MIXED, ["--decast-road"]),
    "mortal": (MIXED, ["--follower-death"]), "all": (MIXED, ["--scroll-road", "--roads", "ground,block,bash", "--regroup-road", "--decast-road", "--follower-death"]),
    "allstrict": (MIXED, ["--scroll-road", "--roads", "ground,block,bash", "--regroup-road", "--decast-road", "--follower-death"] + STRICT),
}

def td_worth(A, world): td.A = A; return td.worth_path(world)

def driver(a, extra=()):
    """tune_driver's own state for one kind of run, as main() builds it"""
    A = types.SimpleNamespace(bin=os.path.abspath(a.bin), out=a.out, sim_flags=" ".join(extra), stages="", cells="all", unfinished=True, worlds=["builtin", "LoreRim", "Tuxborn", "Vanilla"],
                              builtin_worth=None, train_world="builtin", oracle_cuts=td.ORACLE_CUTS, world="v4", bin_hold=None, live=None)
    td.followup_args(A, None)
    for w in [A.builtin_worth] + [td_worth(A, x) for x in A.worlds[1:]]:   # prep's measured potion tables (rec.py does not measure them again)
        if not os.path.exists(w): sys.exit("rec.py: %s is missing: copy the potworth-*.txt of a finished round's folder into --out" % w)
    td.A, td.CFG = A, dict(td.FULL, gap_nat=1, gap_scen=0); td.CELLS = list(td.CELLS15); td.apply_cells(A)
    return td.world_flags("v4", A.sim_flags)

def jobs(a):
    out = []; wrap = lambda flags, cmd: [cmd[0]] + flags + cmd[1:]  # what the driver's wrapper script does: its flags first, then the command's own
    def tune(name, cls, world, cfg, extra, seeds, every, most):
        fl = driver(a, extra); out.append((name, wrap(fl, td.sim_cmd(world, cls, cfg, [], None, None)) + ["--seeds", seeds], every, most))
    driver(a); cells = list(td.CELLS)
    if "tune" in a.groups:
        for i, c in enumerate(cells): tune("tune.%s" % c, c, "builtin", "g3", (), str(1 + i), 17, 100000)
        for j, w in enumerate(("LoreRim", "Tuxborn", "Vanilla")): tune("tune.%s" % w, "beta1", w, "g3", (), str(101 + j), 131, 100000)
        for cfg in ("off", "shipped"): tune("tune.%s" % cfg, "beta1", "builtin", cfg, (), "111", 211, 100000)
    if "strict" in a.groups:
        for i, c in enumerate(cells):
            fl = driver(a, STRICT); cmd = wrap(fl, td.gap_cmd("builtin", c, [], td.GAP_SEEDS0 + i))
            if td.oracle_plays_road(cmd) and "--oracle-order-pair" not in cmd: cmd += td.ORACLE_ORDER_CUTS.split()   # the road stands in the wrapper, which gap_cmd does not see
            out.append(("strict.%s" % c, cmd, 2999, 100000))
    if "extra" in a.groups:
        for k, (cls, fl) in EXTRA.items(): tune("extra.%s" % k, cls, "builtin", "g3", fl, "201", 37, 100000)
    return [j for j in out if not a.only or re.search(a.only, j[0])]

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); ap.add_argument("--bin", required=True); ap.add_argument("--out", required=True); ap.add_argument("--groups", default="tune,strict,extra"); ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--cpus", default="10-15"); ap.add_argument("--print", action="store_true"); ap.add_argument("--only"); ap.add_argument("--timeout", type=int, default=1500); a = ap.parse_args(); a.groups = a.groups.split(","); os.makedirs(a.out, exist_ok=True)
    def run(j):
        name, cmd, every, most = j; f = os.path.join(a.out, name + ".bin")
        if a.print: print(name, "every", every, "at most", most, " ".join(cmd)); return 0
        if os.path.exists(f): return 0
        env = dict(os.environ, SIM_REC_BOARDS=f + ".tmp", SIM_REC_EVERY=str(every), SIM_REC_MAX=str(most))
        with open(f[:-4] + ".txt", "w") as t: t.write(" ".join(cmd) + "\n"); t.flush(); rc = subprocess.run(["taskset", "-c", a.cpus, "nice", "-n", "19"] + cmd, env=env, stdout=t, stderr=subprocess.STDOUT, timeout=a.timeout).returncode
        ok = os.path.exists(f + ".tmp"); ok and os.replace(f + ".tmp", f); print(name, "rc", rc, "boards" if ok else "NO BOARDS", flush=True); return 0 if ok else 1
    with cf.ThreadPoolExecutor(a.jobs) as p: sys.exit(max(p.map(run, jobs(a)), default=0))
if __name__ == "__main__": main()
