#!/usr/bin/env python3
"""tools/gpu/dense/rec.py -- records the dense decision's proof boards (iaus_sim/GpuRec.h) with the TUNE'S OWN commands: every command line is built by
tools/iaus_sim/tune_driver.py's functions (followup_args, apply_cells, world_flags, sim_cmd, gap_cmd), never typed here. The boards are game data: --out stays outside git.

  rec.py --bin <a sim built with SIM_CXXFLAGS=-DSIM_GPU_REC> --out <dir> [--ship legacy|game|target] [--ship-set a=v,...] [--groups tune,strict,extra,draw] [--jobs N] [--cpus 10-15] [--print] [--only <regex>]

  THE GAME: --ship game by default: the boards a round of the shipped game asks about (tools/iaus_sim/ship_config.py; the binary must hold this tree's ship table or nothing is
  recorded). Every command says its mode, and the mode with its hash is the first line of the text beside each .bin. --ship legacy is the lab before the ship table: the old corpus.

  tune    the follow-up round's training run of every cell (38 with --unfinished) at the training configuration (`shipped`), builtin world; the pooled runs, builtin and each list, at
          the gate configuration (`target`). Under --ship legacy: the lists at "g3", the pooled runs at "off" and "shipped"
  strict  the oracle gap run (gap_cmd) of every cell with the strict road and the strict move caps
  draw    the oracle check's GENERATED set (ModeGen.h: up to 25 foes and 4 allies on a board): for each family of --families and each class of --draw-classes the calibration, the IAUS arm
          on every scenario and the oracle's arm on a few (--scens; its race cut to 2 streams of 20 s: what is wanted is its boards, not its verdict). A sim knows the classes of
          ModeSet.h kModeClasses: for more, build one from a private copy with a longer list
  extra   NOT the tune's: the same training run with the roads the tune, or the shipped game, leaves off (EXTRA below: `taunt` and `legacy-roads` are the game's own switches, off today). To reach another rule by recording, add a row there.
"""
import argparse, concurrent.futures as cf, contextlib, os, re, subprocess, sys, types
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, "..", "..", "iaus_sim"))
import tune_driver as td
STRICT = ["--position-road", "strict", "--move-caps", "strict"]     # the strict oracle's switches; the order race's cuts ride along by themselves (oracle_cut_args)
CASTERS, MIXED = "mage,evoker,conjurer,healer,warlock,mage-off", "knight,archer,thief,evoker,healer,melee-off,ranged-off,mage-off,templar,spellsword"
TANKS = "knight,great-knight,warrior,mercenary,templar,melee-off"   # the cells whose taunt cover.cpp must see
EXTRA = {                                                           # name: (cells, switches of the lab[, switches of the ship table])
    "scroll": (MIXED, ["--scroll-road"]), "roads": (MIXED, ["--roads", "ground,block,bash"]), "regroup": (MIXED, ["--regroup-road"]), "decast": (MIXED, ["--decast-road"]),
    "mortal": (MIXED, ["--follower-death"]), "all": (MIXED, ["--scroll-road", "--roads", "ground,block,bash", "--regroup-road", "--decast-road", "--follower-death"]),
    "taunt": (TANKS, [], "taunt=on"), "taunt-mortal": (TANKS, ["--follower-death"], "taunt=on,fillMortal=on"),   # bTaunt and bIausFillMortal ship OFF: "foe taunted", "taunt busy", "mortal", "mortal taunt"
    "legacy-roads": (MIXED + ",mage,conjurer,warlock", [], "sneakInCombat=on,hideRoad=on"),                     # both stealth keys ship OFF: "disengage: hide run", "disengage: flee", the hold row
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

def ship(a, sets=""):
    """The game the next commands say: the run's mode and --ship-set, a row's own switches after them (the last value of a switch stands). ship_config.py writes the words."""
    st = td.shipcfg.STATE
    @contextlib.contextmanager
    def f():
        was = dict(st); st["set"] = ",".join(x for x in (a.ship_set, sets) if x)
        try: yield
        finally: st.update(was)
    return f()

def draw_jobs(a):
    """(name, commands in order, every): the accept runs read the table the calibration prints, of the same binary"""
    out = []; base = [os.path.abspath(a.bin), "--no-json", "--threads", a.draw_threads, "--move-caps", "strict", "--seed", "1", "--mode-n", "120"] + td.shipcfg.ship_args(); cuts = td.ORACLE_CUTS.split() + td.ORACLE_ORDER_CUTS.split()
    for fam in a.families.split(","):
        for i, c in enumerate(a.draw_classes.split(",")):
            cal = os.path.join(a.out, "draw.%s.%s.cal" % (fam, c)); one = base + ["--mode-family", fam, "--mode-class", c]; scens = ",".join(str((7 * i + 17 * k) % 120) for k in range(a.scens)); acc = one + ["--mode-accept", "--mode-cal", cal]
            out.append((fam, c, [("cal", one + ["--mode-calib", "--mode-fights", "8", "--mode-check", "8"], 1999, cal), ("iaus", acc + ["--mode-iaus-only", "--mode-luck", "0:8"], 199, None)]
                        + ([("oracle", acc + cuts + ["--mode-luck", "0:1", "--mode-scen", scens, "--mode-k", "2", "--oracle-k", "2", "--oracle-h", "20"], 4999, None)] if a.scens else [])))
    return [(("draw.%s.%s.%s" % (fam, kind, c)), cmd, every, 100000, to) for fam, c, steps in out for kind, cmd, every, to in steps]

def jobs(a):
    out = []; wrap = lambda flags, cmd: [cmd[0]] + flags + cmd[1:]  # what the driver's wrapper script does: its flags first, then the command's own
    def tune(name, cls, world, cfg, extra, seeds, every, most, sets=""):
        with ship(a, sets): fl = driver(a, extra); out.append((name, wrap(fl, td.sim_cmd(world, cls, cfg, [], None, None)) + ["--seeds", seeds], every, most))
    driver(a); cells = list(td.CELLS); T, gates, legacy = td.shipcfg.train(), td.shipcfg.gates(), a.ship == "legacy"
    if "tune" in a.groups:
        for i, c in enumerate(cells): tune("tune.%s" % c, c, "builtin", T, (), str(1 + i), 17, 100000)
        for j, w in enumerate(("LoreRim", "Tuxborn", "Vanilla")): tune("tune.%s" % w, "beta1", w, T if legacy else gates[-1], (), str(101 + j), 131, 100000)
        for cfg in gates: tune("tune.%s" % cfg, "beta1", "builtin", cfg, (), "111", 211, 100000)
    if "strict" in a.groups:
        for i, c in enumerate(cells):
            fl = driver(a, STRICT); cmd = wrap(fl, td.gap_cmd("builtin", c, [], td.GAP_SEEDS0 + i))
            if td.oracle_plays_road(cmd) and "--oracle-order-pair" not in cmd: cmd += td.ORACLE_ORDER_CUTS.split()   # the road stands in the wrapper, which gap_cmd does not see
            out.append(("strict.%s" % c, cmd, 2999, 100000))
    if "extra" in a.groups:
        for k, (cls, fl, *sets) in EXTRA.items(): tune("extra.%s" % k, cls, "builtin", T, fl, "201", 37, 100000, *sets)
    return [j for j in out if not a.only or re.search(a.only, j[0])]

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); ap.add_argument("--bin", required=True); ap.add_argument("--out", required=True); ap.add_argument("--groups", default="tune,strict,extra,draw"); ap.add_argument("--ship", choices=td.shipcfg.MODES, default="game"); ap.add_argument("--ship-set", default=""); ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--families", default="design,heldout"); ap.add_argument("--draw-classes", default="warrior,knight,mercenary,archer,thief,evoker,healer,conjurer"); ap.add_argument("--scens", type=int, default=6); ap.add_argument("--draw-threads", default="4")
    ap.add_argument("--cpus", default="10-15"); ap.add_argument("--print", action="store_true"); ap.add_argument("--only"); ap.add_argument("--timeout", type=int); a = ap.parse_args(); a.groups = a.groups.split(","); os.makedirs(a.out, exist_ok=True)
    td.shipcfg.start(os.path.abspath(a.bin), a.ship, a.ship_set)   # a recorder of another game records nothing
    def run(j):
        name, cmd, every, most, *to = j; f = os.path.join(a.out, name + ".bin")
        if a.print: print("%s every %s at most %s %s\n" % (name, every, most, " ".join(cmd)), end="", flush=True); return 0   # one write: the lines come from several threads
        if os.path.exists(f): return 0
        env = dict(os.environ, SIM_REC_BOARDS=f + ".tmp", SIM_REC_EVERY=str(every), SIM_REC_MAX=str(most))
        with open(f[:-4] + ".txt", "w") as t: t.write(" ".join(cmd) + "\n"); t.flush(); rc = subprocess.run(["taskset", "-c", a.cpus, "nice", "-n", "19"] + cmd, env=env, stdout=open(to[0], "w") if to and to[0] else t, stderr=t, timeout=a.timeout).returncode
        ok = os.path.exists(f + ".tmp"); ok and os.replace(f + ".tmp", f); print(name, "rc", rc, "boards" if ok else "NO BOARDS", flush=True); return 0 if ok else 1
    todo = [[j] for j in jobs(a)]
    if "draw" in a.groups:   # a class's three runs in order: the later ones read the first one's table
        by = {}
        for j in draw_jobs(a): by.setdefault((j[0].split(".")[1], j[0].split(".", 3)[3]), []).append(j)
        todo += [[j for j in v if not a.only or re.search(a.only, j[0])] for v in by.values()]
    with cf.ThreadPoolExecutor(a.jobs) as p: sys.exit(max(p.map(lambda l: max(map(run, l), default=0), todo), default=0))
if __name__ == "__main__": main()
