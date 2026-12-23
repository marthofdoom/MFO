#!/usr/bin/env python3
"""Edge-number search for the IAUS per-class curve table (native/iaus/ClassCurves.cpp) and the shared Tuning scalars.

marth 11-12: "The sim should be used to find all the ideal edge case numbers, thats the point of a sim for iaus".
HOST-ONLY, standard library only. Drives the built simulator binary; never read by the DLL.

    tools/iaus_sim/edge_search.py --bin <sim binary> per-class [--classes a,b] [--list L.sim.json] [--out result.json]
    tools/iaus_sim/edge_search.py --bin <sim binary> wide      [--classes a,b] [--top 12] [--list L.sim.json] [--out result.json]
        every (family, consideration) curve the catalogue scores, per class: a liveness probe on six seeds drops the parameters that
        change nothing for that class, then the most sensitive ones are searched in order (x0.5, x0.75, x1.33, x2), an accepted
        value carried into the next sweep. Same acceptance rule as per-class.
    tools/iaus_sim/edge_search.py --bin <sim binary> global    [--params t.momentum,t.softCd] [--out result.json]
    tools/iaus_sim/edge_search.py --bin <sim binary> gates --curves "<class>:<spec> ..."      # the three 31.11 gates, class by class
    tools/iaus_sim/edge_search.py --bin <sim binary> floor --curves "..."                     # the Knight line's guard floor

METHOD (one value at a time, so every number in the table has its own evidence):
  objective   J of `--classes <slug>` (the class's own scenarios and its natural fights), 48 fights per scenario and 24 natural
              fights per seed, at the tuning target (ship_config.py train()).
  train       seeds 1..N (default 48). For each candidate value the per-seed J is compared with the baseline's per-seed J on
              the SAME seeds: mean paired difference d and its standard error se.
  accept      the best value is kept only when ALL of these hold:
                1. train:   d > 2 se and d >= 0.30 J                         (it beats the noise on the seeds it was picked on)
                2. holdout: on seeds 1001..1000+N, never used to pick, d > 0 and d > 1 se   (the pick is not a selection artefact)
                3. gates:   on train + holdout seeds, the configurations `off` and `shipped` (ship_config.py) lose nothing: d >= -1 se and d >= -0.5 J (Thief and Mercenary -0.25 J)
              anything else is reported as "kept: does not beat noise" and the shared value stays.
  progress    after every finished sweep ONE normal results file is written to the simulator's runs directory for the value the sweep
              kept (the winner, else the baseline), its label naming the sweep and its verdict, so the dashboard shows the search
              moving. The per-value runs write nothing. --no-emit-runs turns it off.
  order       per class the parameters are searched in a fixed order and each accepted value is carried into the next search.
The final table is then held to the literal gates of iaus-sim-v2.md 31.11 (`gates`) and the Knight floor (`floor`) by the caller.
"""
import argparse
import concurrent.futures as cf
import json
import math
import re
import os
import subprocess
import sys
import threading

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ship_config as shipcfg  # noqa: E402

CONFIGS = shipcfg.CONFIGS   # ship_config.py: the one place that states a configuration's switches
BETA1_TREE = "melee,ranged,mage,knight,warrior,mercenary,archer,thief,evoker,conjurer,healer,warlock".split(",")
BASE = ["melee-off", "ranged-off", "mage-off"]
CASTERS = {"mage", "evoker", "conjurer", "healer", "warlock", "mage-off"}   # by the cell's FAMILY: a melee / ranged base cell may know a spell, but its resource potion is stamina
KNIGHTS = {"knight", "great-knight", "ebony-warrior"}
TIGHT = {"thief", "mercenary"}   # 31.11: the two classes whose gate band is 0.5 J, not 1.0

# The per-class edge constants ClassCurves reaches. Family / consideration indexes are the catalogue's (--list-params):
# 5 drink_health, 6 drink_stamina, 7 drink_magicka, 19 block; 32 need (DrinkNeed), 88 guard_line (BoostGuardLine).
def class_params(cls):
    p = [("drinkHealth.mid", "{c}:5.32.b={v}", 0.34, [0.20, 0.25, 0.30, 0.38, 0.42, 0.46, 0.50, 0.55, 0.60, 0.70]),
         ("drinkHealth.slope", "{c}:5.32.a={v}", -11.0, [-5.0, -7.0, -9.0, -14.0, -18.0, -25.0, -40.0])]
    if cls in CASTERS:
        p.append(("drinkMagicka.mid", "{c}:7.32.b={v}", 0.34, [0.15, 0.20, 0.25, 0.30, 0.40, 0.50, 0.60]))
        p.append(("touchSpentSec", "{c}:scalar.touchSpentSec={v}", 3.0, [0.0, 1.0, 2.0, 4.0, 6.0]))
    else:
        p.append(("drinkStamina.mid", "{c}:6.32.b={v}", 0.34, [0.15, 0.20, 0.25, 0.30, 0.40, 0.50, 0.60]))
    if cls in KNIGHTS:
        if not shipcfg.frozen("guardLine.boost"):
            p.append(("guardLine.boost", "{c}:19.88.b={v}", 2.0, [1.0, 1.25, 1.5, 2.5, 3.0, 4.0]))
        p.append(("drinkHealthLine(explicit)", "{c}:scalar.drinkHealthLine={v}", None, [0.20, 0.25, 0.30, 0.34, 0.40, 0.50]))
    return p


GLOBAL_PARAMS = {  # name: (shipped value, candidates)
    "t.momentum": (1.25, [1.0, 1.1, 1.4, 1.6]), "t.postureMomentum": (1.5, [1.0, 1.25, 2.0]), "t.preempt": (0.25, [0.1, 0.4, 0.6]),
    "t.actFloor": (0.20, [0.1, 0.15, 0.3]), "t.softCd": (4.0, [2.0, 3.0, 6.0, 8.0]), "t.occHold": (4.0, [0.0, 2.0, 6.0, 8.0]),
    "t.tauntCd": (30.0, [15.0, 20.0, 45.0]), "t.powerCd": (10.0, [5.0, 7.0, 15.0]), "t.disengageCd": (25.0, [12.0, 18.0, 35.0]),
    "t.noHealDrink": (0.4167, [0.2, 0.3, 0.55, 0.7, 1.0]), "t.noHealRetreat": (0.25, [0.15, 0.4, 0.6]),
    "t.emergencyHpHigh": (0.35, [0.25, 0.45, 0.55]), "t.emergencyHpLow": (0.10, [0.05, 0.2]), "t.groundCd": (3.0, [1.5, 6.0]),
    "t.blockCd": (2.0, [1.0, 3.0, 4.0]), "t.blockBase": (0.0, [0.25, 0.5]), "t.bashCd": (4.0, [2.0, 8.0]), "t.backOffCd": (6.0, [3.0, 9.0, 12.0]),
    "t.stepCd": (3.0, [1.5, 6.0]), "t.regroupCd": (6.0, [3.0, 12.0]), "t.kite": (0.0, [300.0, 500.0]),
}

ARGS = None
POOL = None
CACHE = {}
EMIT_LOCK = threading.Lock()


def list_args():
    """A list runs with ITS potion-worth table (the simulator refuses a list without one; --potion-worth legacy = the older fixed rate)."""
    return ["--list", ARGS.list, "--potion-worth", ARGS.potion_worth] if ARGS.list else (["--potion-worth", ARGS.potion_worth] if ARGS.potion_worth else [])


def run_sim(extra):
    cmd = [ARGS.bin] + shipcfg.ship_args() + ["--no-json", "--threads", "1"] + list_args() + extra
    return subprocess.run(cmd, capture_output=True, text=True).stdout


def emit_run(classes, label, curves=(), sets=None):
    """ONE normal results file per finished sweep (marth 11-12: "have it write one JSON per sweep, so progress can be seen in dash"):
    a class report run of the sweep's class (or set) at the value the sweep KEPT (the winner when accepted, else the baseline),
    labelled with what was tested. Written to the simulator's default runs directory (~/.cache/mfo-iaus-sim/runs). The per-value
    search runs stay --no-json. Small on purpose: 4 fights per cell, a 2 + 1 fight gap pass."""
    if not ARGS.emit_runs:
        return
    cmd = [ARGS.bin] + shipcfg.ship_args() + ["--threads", "2", "--classes", classes, "--fights", "4", "--class-oracle", "2", "--gap-scenarios", "1", "--label", label]
    cmd += list_args()
    for c in curves:
        cmd += ["--curve", c]
    if sets:
        cmd += ["--set", sets]
    with EMIT_LOCK:   # one at a time: the run id is a timestamp
        subprocess.run(cmd, capture_output=True, text=True)


def world_name():
    return os.path.basename(ARGS.list).split(".")[0] if ARGS.list else "builtin"


def seeds_arg(seeds):
    return ",".join(str(s) for s in seeds)


def j_per_seed(classes, seeds, cfg, curves=(), sets=None):
    """Per-seed J of `--classes <classes>` (cached)."""
    key = (classes, tuple(seeds), cfg, tuple(curves), sets)
    if key not in CACHE:
        extra = ["--classes", classes, "--seeds", seeds_arg(seeds), "--fights", "48"] + CONFIGS[cfg]
        for c in curves:
            extra += ["--curve", c]
        if sets:
            extra += ["--set", sets]
        out = run_sim(extra)
        js = [float(m.group(1)) for m in re.finditer(r"^SEED \d+  J=([-0-9.]+)", out, re.M)]
        if len(js) != len(seeds):
            raise RuntimeError("sim gave %d seed lines for %d seeds: %s\n%s" % (len(js), len(seeds), " ".join(extra), out[-400:]))
        CACHE[key] = js
    return CACHE[key]


def paired(a, b):
    """(mean, se) of b - a."""
    d = [y - x for x, y in zip(a, b)]
    n = len(d)
    m = sum(d) / n
    v = sum((x - m) ** 2 for x in d) / (n - 1) if n > 1 else 0.0
    return m, math.sqrt(v / n)


def mean(a):
    return sum(a) / len(a)


def search_class(cls):
    train, hold = list(range(1, ARGS.seeds + 1)), list(range(1001, 1001 + ARGS.seeds))
    kept, rows = [], []   # kept = the --curve specs accepted so far
    for name, tmpl, shared, values in class_params(cls):
        base_t = j_per_seed(cls, train, shipcfg.train(), kept)
        cands = []
        for v in values:
            spec = tmpl.format(c=cls, v=v)
            d, se = paired(base_t, j_per_seed(cls, train, shipcfg.train(), kept + [spec]))
            cands.append((d, se, v, spec))
        cands.sort(key=lambda x: -x[0])
        d, se, v, spec = cands[0]
        row = {"class": cls, "param": name, "shared": shared, "best": v, "train_d": round(d, 3), "train_se": round(se, 3),
               "sweep": [[c[2], round(c[0], 3), round(c[1], 3)] for c in sorted(cands, key=lambda x: x[2])], "accepted": False, "why": ""}
        if not (d > 2 * se and d >= 0.30):
            row["why"] = "train: over 2 se but under the 0.30 J floor" if d > 2 * se else "train: does not beat noise"
        else:
            hd, hse = paired(j_per_seed(cls, hold, shipcfg.train(), kept), j_per_seed(cls, hold, shipcfg.train(), kept + [spec]))
            row["hold_d"], row["hold_se"] = round(hd, 3), round(hse, 3)
            if not (hd > 0 and hd > hse):
                row["why"] = "holdout: not confirmed"
            else:
                ok, allseeds = True, train + hold
                for cfg in shipcfg.gates():
                    gd, gse = paired(j_per_seed(cls, allseeds, cfg, kept), j_per_seed(cls, allseeds, cfg, kept + [spec]))
                    row[cfg + "_d"], row[cfg + "_se"] = round(gd, 3), round(gse, 3)
                    if gd < -gse or gd < (-0.25 if cls in TIGHT else -0.5):
                        ok, row["why"] = False, "gate %s: loses" % cfg
                if ok and cls in KNIGHTS:
                    fl = knight_floor(cls, kept + [spec])
                    row["guard_floor"] = fl or "not measured: taunt off"
                    if fl and min(fl.values()) < 60.0:
                        ok, row["why"] = False, "Knight guard floor under 60%"
                if ok:
                    row["accepted"], row["why"] = True, "passes on this world only (not a result: tune_driver.py)"
                    kept.append(spec)
        rows.append(row)
        emit_run(cls, "sweep %s %s %s best %s (%s; train %+.2f J, se %.2f)" % (world_name(), cls, name, v, "passes on this world only" if row["accepted"] else "rejected: " + row["why"], d, se), kept)
        print("%-11s %-26s shared %-6s best %-6s train %+6.2f (se %.2f)%s  %s" % (
            cls, name, shared, v, d, se, ("  hold %+5.2f (se %.2f)" % (row["hold_d"], row["hold_se"])) if "hold_d" in row else "",
            row["why"] + "".join("  %s %+.2f" % (g, row[g + "_d"]) for g in shipcfg.gates() if g + "_d" in row)), flush=True)
    return {"class": cls, "kept": kept, "rows": rows, "values_tried": sum(len(p[3]) for p in class_params(cls))}


def knight_floor(cls, curves):
    """Share of the melee blows that land on him under 2+ of his own taunted foes that meet his guard: blows-weighted over the
    brackets and seeds 1..6 (the measure of iaus-sim-v2.md 31.12), in the default config and as shipped."""
    if not shipcfg.is_on("taunt"):   # no foe is ever taunted: nothing to measure, never a number (tune_driver.py knight_floor reports guardAll%)
        return None
    out = {}
    for cfg in shipcfg.pair():
        num = den = 0.0
        for seed in range(1, 7):
            extra = ["--classes", cls, "--seed", str(seed), "--fights", "8", "--rating", "0"] + CONFIGS[cfg]
            for c in curves:
                extra += ["--curve", c]
            txt = run_sim(extra)
            m = re.search(r"^%s\|ALL\s+([0-9.]+)\s+([0-9.]+)" % re.escape(cls), txt, re.M)
            if m:
                num += float(m.group(1)) * float(m.group(2))
                den += float(m.group(2))
        out[cfg] = round(num / den, 1) if den else -1.0
    return out


# ── WIDE: every (family, consideration) curve a class's families read (marth 11-12: "Does it know it can do per class curves") ──
def all_knobs():
    """Every curve parameter a per-class override can move, from the simulator's --list-uses (the catalogue's own sets).
    Lin: a (slope) and b (offset). Logi: a (steepness) and b (midpoint). Pow / Inv: a. Bin: a two-level curve; a pure 0 / 1 gate is
    never touched (it is a rule, not a shape), otherwise the level that is not 0 or 1 is the knob (a boost's multiplier, a floor's
    low level). Piece: its points are not reachable through ClassCurves::SetCurveParam, so it is listed as UNSEARCHED."""
    knobs, piece, gates = [], [], 0
    for line in run_sim(["--list-uses"]).splitlines():
        p = line.split()
        if len(p) != 10 or p[0] != "USE":
            continue
        f, fn, c, cn, kind, a, b = int(p[1]), p[2], int(p[3]), p[4], p[5], float(p[6]), float(p[7])
        name = "%s.%s" % (fn, cn)
        if shipcfg.frozen(name):
            continue
        if kind == "Piece":
            piece.append(name)
        elif kind == "Bin":
            if {a, b} <= {0.0, 1.0}:
                gates += 1
                continue
            if a not in (0.0, 1.0):
                knobs.append((name + ".lo", "{c}:%d.%d.a={v}" % (f, c), a))
            if b not in (0.0, 1.0):
                knobs.append((name + ".hi", "{c}:%d.%d.b={v}" % (f, c), b))
        else:
            knobs.append((name + ".a", "{c}:%d.%d.a={v}" % (f, c), a))
            if kind in ("Lin", "Logi"):
                knobs.append((name + ".b", "{c}:%d.%d.b={v}" % (f, c), b))
    return knobs, piece, gates


def moved(v, k):
    """A knob's value moved by factor k; a value near 0 moves by an absolute step instead (a factor of 0 is no move). The move never
    leaves the value's side of 0: a small positive offset, floor or level stops at 0.02 (never 0 = a veto, never negative), and a
    level above 1 (a boost) never goes under 1. tune_driver.py holds the full per-kind ranges; this is the single-sweep tool's guard."""
    if abs(v) >= 0.2:
        nv = v * k
    else:
        nv = v + (0.15 if k > 1 else -0.15) * (2.0 if k in (0.5, 2.0) else 1.0)
        if v >= 0.0:
            nv = max(0.02, nv)
        else:
            nv = min(-0.02, nv)
    if v > 1.0:
        nv = max(1.0, nv)
    return round(nv, 5)


def wide_class(cls):
    knobs, _, _ = KNOBS
    probe = [1, 2, 3, 4, 5, 6]
    base = j_per_seed(cls, probe, shipcfg.train())
    live = []
    for name, tmpl, v in knobs:   # LIVENESS: does moving the knob change ANY of six seeds' J, and by how much
        best = 0.0
        for k in (0.67, 1.5):
            d = [y - x for x, y in zip(base, j_per_seed(cls, probe, shipcfg.train(), [tmpl.format(c=cls, v=moved(v, k))]))]
            if any(abs(x) > 1e-9 for x in d):
                best = max(best, abs(sum(d) / len(d)), 1e-6)
        if best > 0.0:
            live.append((best, name, tmpl, v))
    live.sort(reverse=True)
    dead = len(knobs) - len(live)
    train, hold = list(range(1, ARGS.seeds + 1)), list(range(1001, 1001 + ARGS.seeds))
    kept, rows = [], []
    for sens, name, tmpl, v in live[:ARGS.top]:   # most sensitive first; an accepted value is carried into the next sweep
        base_t = j_per_seed(cls, train, shipcfg.train(), kept)
        cands = []
        for k in (0.5, 0.75, 1.33, 2.0):
            nv = moved(v, k)
            spec = tmpl.format(c=cls, v=nv)
            d, se = paired(base_t, j_per_seed(cls, train, shipcfg.train(), kept + [spec]))
            cands.append((d, se, nv, spec))
        cands.sort(key=lambda x: -x[0])
        d, se, nv, spec = cands[0]
        row = {"class": cls, "param": name, "shared": v, "best": nv, "probe": round(sens, 3), "train_d": round(d, 3), "train_se": round(se, 3),
               "sweep": [[c[2], round(c[0], 3), round(c[1], 3)] for c in sorted(cands, key=lambda x: x[2])], "accepted": False, "why": "", "spec": spec}
        if not (d > 2 * se and d >= 0.30):
            row["why"] = "train: over 2 se but under the 0.30 J floor" if (d > 2 * se and se > 0) else "train: does not beat noise"
        else:
            hd, hse = paired(j_per_seed(cls, hold, shipcfg.train(), kept), j_per_seed(cls, hold, shipcfg.train(), kept + [spec]))
            row["hold_d"], row["hold_se"] = round(hd, 3), round(hse, 3)
            if not (hd > 0 and hd > hse):
                row["why"] = "holdout: not confirmed"
            else:
                ok, allseeds = True, train + hold
                for cfg in shipcfg.gates():
                    gd, gse = paired(j_per_seed(cls, allseeds, cfg, kept), j_per_seed(cls, allseeds, cfg, kept + [spec]))
                    row[cfg + "_d"], row[cfg + "_se"] = round(gd, 3), round(gse, 3)
                    if gd < -gse or gd < (-0.25 if cls in TIGHT else -0.5):
                        ok, row["why"] = False, "gate %s: loses" % cfg
                if ok and cls in KNIGHTS:
                    fl = knight_floor(cls, kept + [spec])
                    row["guard_floor"] = fl or "not measured: taunt off"
                    if fl and min(fl.values()) < 60.0:
                        ok, row["why"] = False, "Knight guard floor under 60%"
                if ok:
                    row["accepted"], row["why"] = True, "passes on this world ONLY: not a result (tune_driver.py runs the cross-world confirmatory and the many-seed gates)"
                    kept.append(spec)
        rows.append(row)
        emit_run(cls, "wide %s %s %s %s -> %s (%s; train %+.2f J, se %.2f)" % (world_name(), cls, name, v, nv, "passes here only" if row["accepted"] else "rejected: " + row["why"], d, se), kept)
        print("%-11s %-34s probe %5.2f  shared %-8g best %-8g train %+6.2f (se %.2f)%s  %s" % (
            cls, name, sens, v, nv, d, se, ("  hold %+5.2f (se %.2f)" % (row["hold_d"], row["hold_se"])) if "hold_d" in row else "",
            row["why"] + "".join("  %s %+.2f" % (g, row[g + "_d"]) for g in shipcfg.gates() if g + "_d" in row)), flush=True)
    return {"class": cls, "kept": kept, "rows": rows, "knobs": len(knobs), "dead": dead, "live": [[n, round(x, 3)] for x, n, _, _ in live],
            "searched": len(rows), "values_tried": 4 * len(rows)}


KNOBS = None


def cmd_wide():
    global KNOBS
    KNOBS = all_knobs()
    knobs, piece, gates = KNOBS
    classes = ARGS.classes.split(",") if ARGS.classes else BETA1_TREE + BASE
    print("WIDE per-class curve search  world=%s  %d curve parameters over the catalogue's (family, consideration) pairs; never touched: %d pure 0/1 gates; UNSEARCHED (not reachable through SetCurveParam): %d Piece curves: %s" % (
        world_name(), len(knobs), gates, len(piece), " ".join(piece)), flush=True)
    res = list(POOL.map(wide_class, classes))
    print("\nLIVENESS (six seeds, each parameter moved x0.67 and x1.5): parameters that changed any seed's J / all, then the %d most sensitive were searched" % ARGS.top)
    for r in res:
        print("  %-11s live %3d of %d   searched %2d   top: %s" % (r["class"], len(r["live"]), r["knobs"], r["searched"], " ".join("%s %.2f" % (n, x) for n, x in r["live"][:6])))
    print("\nPASSED ON THIS WORLD ONLY (each still needs the fresh-seed three-world confirmatory and the literal 31.11 gates before it may be written):")
    for r in res:
        print("  %-11s %s" % (r["class"], " ".join(r["kept"]) if r["kept"] else "(none)"))
    print("%d values tried in %d sweeps" % (sum(r["values_tried"] for r in res), sum(r["searched"] for r in res)))
    if ARGS.out:
        json.dump({"knobs": len(knobs), "piece_unsearched": piece, "gates_untouched": gates, "classes": res}, open(ARGS.out, "w"), indent=1)


def cmd_per_class():
    classes = ARGS.classes.split(",") if ARGS.classes else BETA1_TREE + BASE
    res = list(POOL.map(search_class, classes))
    print("\n%d (class, parameter, value) candidates tried over %d parameters: with a 2 se bar on the best of each sweep, a few train passes are expected by chance alone; the holdout is what removes them" % (sum(r["values_tried"] for r in res), sum(len(r["rows"]) for r in res)))
    print("\nPASSED ON THIS WORLD ONLY, per class. NOT a result and NOT to be written into native/iaus/ClassCurves.cpp: a value is accepted\nonly by tools/iaus_sim/tune_driver.py, whose accept path holds the fresh-seed cross-world confirmatory and the many-seed gates:")
    for r in res:
        print("  %-11s %s" % (r["class"], " ".join(r["kept"]) if r["kept"] else "(nothing beats noise: the shared values stay)"))
    if ARGS.out:
        json.dump(res, open(ARGS.out, "w"), indent=1)


def cmd_global():
    params = [p for p in (ARGS.params.split(",") if ARGS.params else list(GLOBAL_PARAMS)) if not shipcfg.frozen(p)]
    scope = "beta1"
    train, hold = list(range(1, ARGS.seeds + 1)), list(range(1001, 1001 + ARGS.seeds))
    curves = ARGS.curves.split() if ARGS.curves else []

    def one(name):
        shared, values = GLOBAL_PARAMS[name]
        base = j_per_seed(scope, train, shipcfg.train(), curves)
        cands = []
        for v in values:
            d, se = paired(base, j_per_seed(scope, train, shipcfg.train(), curves, "%s=%s" % (name, v)))
            cands.append((d, se, v))
        best = max(cands)
        row = {"param": name, "shared": shared, "best": best[2], "train_d": round(best[0], 3), "train_se": round(best[1], 3),
               "sweep": [[c[2], round(c[0], 3), round(c[1], 3)] for c in sorted(cands, key=lambda x: x[2])], "verdict": "kept: does not beat noise"}
        if best[0] > 2 * best[1] and best[0] >= 0.30:   # the SAME rule as a per-class value (the docstring's): 2 se and 0.30 J
            st = "%s=%s" % (name, best[2])
            hd, hse = paired(j_per_seed(scope, hold, shipcfg.train(), curves), j_per_seed(scope, hold, shipcfg.train(), curves, st))
            row["hold_d"], row["hold_se"] = round(hd, 3), round(hse, 3)
            row["verdict"] = "holdout: not confirmed"
            if hd > 0 and hd > hse:
                row["verdict"] = "BEATS NOISE at %s" % shipcfg.train()
                for cfg in shipcfg.gates():
                    gd, gse = paired(j_per_seed(scope, train + hold, cfg, curves), j_per_seed(scope, train + hold, cfg, curves, st))
                    row[cfg + "_d"], row[cfg + "_se"] = round(gd, 3), round(gse, 3)
                    if gd < -gse or gd < -0.5:
                        row["verdict"] = "beats noise at %s but LOSES at %s" % (shipcfg.train(), cfg)
        emit_run(scope, "sweep %s global %s best %s (%s; train %+.2f J, se %.2f)" % (world_name(), name, best[2], row["verdict"], best[0], best[1]),
                 curves, "%s=%s" % (name, best[2]) if row["verdict"].startswith("BEATS") else None)
        print("%-20s shipped %-7s best %-7s train %+5.2f (se %.2f)%s  %s   sweep %s" % (
            name, shared, best[2], best[0], best[1], ("  hold %+5.2f (se %.2f)" % (row["hold_d"], row["hold_se"])) if "hold_d" in row else "",
            row["verdict"] + "".join("  %s %+.2f" % (g, row[g + "_d"]) for g in shipcfg.gates() if g + "_d" in row),
            " ".join("%s:%+.2f" % (c[0], c[1]) for c in row["sweep"])), flush=True)
        return row
    res = list(POOL.map(one, params))
    if ARGS.out:
        json.dump(res, open(ARGS.out, "w"), indent=1)


def cmd_gates():
    """The three gates of iaus-sim-v2.md 31.11, literally: seeds 1..6, 24 fights per scenario, class by class and the two sets."""
    curves = ARGS.curves.split() if ARGS.curves else []
    seeds = "1,2,3,4,5,6"

    def j(classes, cfg, cv):
        extra = ["--classes", classes, "--seeds", seeds] + CONFIGS[cfg]
        for c in cv:
            extra += ["--curve", c]
        if ARGS.sets:
            extra += ["--set", ARGS.sets]
        m = re.search(r"HEADLINE  J mean=([-0-9.]+)", run_sim(extra))
        return float(m.group(1))
    names = BETA1_TREE + BASE + ["beta1-tree", "beta1"]
    jobs = [(n, cfg, tuple(cv)) for n in names for cfg in CONFIGS for cv in ([], curves)]
    vals = dict(zip(jobs, POOL.map(lambda a: j(a[0], a[1], list(a[2])), jobs)))
    print("%-12s %s" % ("class", "   ".join("%-8s old    new     d" % c for c in CONFIGS)))
    bad = []
    for n in names:
        line = "%-12s" % n
        for cfg in CONFIGS:
            o, w = vals[(n, cfg, ())], vals[(n, cfg, tuple(curves))]
            band = 0.0 if n.startswith("beta1") else (0.5 if n in TIGHT else 1.0)
            flag = "" if w >= o - band - 1e-9 else " FAIL"
            if flag:
                bad.append((n, cfg))
            line += "   %8s %6.2f %6.2f %+5.2f%s" % ("", o, w, w - o, flag)
        print(line)
    print("GATES %s (band: a class may not fall more than 1.0 J under its old value, Thief and Mercenary 0.5; a set mean may not fall)" % ("PASS" if not bad else "FAIL " + str(bad)))
    return 0 if not bad else 1


def cmd_floor():
    curves = ARGS.curves.split() if ARGS.curves else []
    if not shipcfg.is_on("taunt"):
        print("KNIGHT FLOOR not measured: taunt off")
        return 0
    ok = True
    for cls in sorted(KNIGHTS):
        own = [c for c in curves]
        o, w = knight_floor(cls, []), knight_floor(cls, own)
        print("%-14s guard under 2+ own-taunted foes: %s %5.1f -> %5.1f   %s %5.1f -> %5.1f" % ((cls,) + sum(((n, o[g], w[g]) for g, n in zip(shipcfg.pair(), ("default", "as shipped") if shipcfg.train() == "g3" else shipcfg.pair())), ())))
        ok &= min(w.values()) >= 60.0
    print("KNIGHT FLOOR (>= 60%%) %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


def main():
    global ARGS, POOL
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("mode", choices=["per-class", "wide", "global", "gates", "floor"])
    ap.add_argument("--top", type=int, default=12, help="wide: how many of a class's most sensitive live parameters are searched (default 12)")
    ap.add_argument("--bin", required=True, help="the built simulator (run.sh's SIM_OUT)")
    ap.add_argument("--list", help="a <list>.sim.json (test input only); default the built-in world")
    ap.add_argument("--potion-worth", help="the world's potion-worth table (potion_worth.py), or legacy; REQUIRED with --list")
    ap.add_argument("--classes", help="comma list (per-class); default the 12 Beta 1 classes + the 3 base cells")
    ap.add_argument("--params", help="comma list (global); default every Tuning scalar of GLOBAL_PARAMS")
    ap.add_argument("--curves", help="space-separated --curve specs to apply (gates, floor, global)")
    ap.add_argument("--sets", help="a --set string to apply (gates)")
    ap.add_argument("--seeds", type=int, default=48, help="seeds in the train set and in the holdout set (default 48)")
    ap.add_argument("--jobs", type=int, default=8)
    ap.add_argument("--out")
    ap.add_argument("--no-emit-runs", dest="emit_runs", action="store_false", help="do not write one results JSON per finished sweep")
    ap.add_argument("--ship", choices=shipcfg.MODES, default="legacy", help="which game the fights play (ship_config.py)")
    ap.add_argument("--ship-set", default="", help="simulator switches on top of --ship")
    ap.add_argument("--ship-accept", metavar="HASH", help="go on with a binary whose game is not this tree's any more")
    ARGS = ap.parse_args()
    shipcfg.start(ARGS.bin, ARGS.ship, ARGS.ship_set, ARGS.ship_accept)   # the binary plays the game this tree ships, or nothing runs
    for switch, why, names in shipcfg.FROZEN:
        if not shipcfg.is_on(switch):
            print("NOT TRAINED (%s): %s" % (why, ", ".join(names)), flush=True)
    if ARGS.list and not ARGS.potion_worth:
        ap.error("--list needs --potion-worth <table> (tools/iaus_sim/potion_worth.py --list ... --out <table>) or --potion-worth legacy")
    POOL = cf.ThreadPoolExecutor(max_workers=ARGS.jobs)
    return {"per-class": cmd_per_class, "wide": cmd_wide, "global": cmd_global, "gates": cmd_gates, "floor": cmd_floor}[ARGS.mode]() or 0


if __name__ == "__main__":
    sys.exit(main())
