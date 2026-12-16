#!/usr/bin/env python3
"""residue_arms.py -- the residue sensitivity arms of s5-plan.md section 9 (S5-F). HOST-ONLY.

Which placeholder rows of the strict executor's residue table (Move.h kResidue) must the `spots` stage wait for? Each arm is the forced-arm
tournament (`--mode-test --mode-source gen --mode-lines`, IAUS actions, the generator's DESIGN family) with ONE row at its low or high end
(s5-plan.md 4.1), all else at the placeholder; plus the default and two corners (every row at its kinder end, every row at its harsher end).
Every arm plays the same scenarios on the same luck (the luck of a fight does not depend on a residue), so the arms are paired by scenario.

    residue_arms.py run  --sim <binary> --cal <table> --out <dir> [--n 120] [--fights 32] [--caps strict] [--threads 8] [--arms a,b]
                         [--envs <fixture dir>]   (default: $MFO_SIM_ENV_DIR, else this checkout's tools/iaus_sim/envs; passed to the
                                                   simulator as MFO_SIM_ENV_DIR, its hash is in the provenance)
    residue_arms.py run --oracle ...              the ORACLE arms of s5-plan.md 9.1 / 13 decision 7 A (below); same switches plus --lucks, --classes, --chunk
    residue_arms.py read <dir>                    (prints the table and the verdict; also --json; an oracle out dir reads the same way)

ORACLE ARMS (`run --oracle`): `--mode-test --mode-oracle` (the oracle plays the forced arms on the strict road), the default arm and one arm per row
but `arriveZ` (ORACLE_ARMS: 16 rows, the end the IAUS read marked, else the row's one arm; `--arms` also takes the corners), on the plan's 2 classes
(--classes, default archer,knight as the pilot) x --n scenarios. `--lucks` is the fights an arm may play (`--mode-fights`; the judge's minimum is 8).
The cuts are tune_driver's ORACLE_CUTS through oracle_cut_args (the order pair 0 rides along because the mode plays the road). Resumable per UNIT:
one simulator run per (arm, class, chunk of --chunk scenarios) in <out>/units/<arm>/, finished units are not run again (same provenance), and an
arm's units are joined into <out>/<arm>.txt, which `read` takes. Run it again after a kill. ~400 CPU hours an arm at 8 lucks (s5-plan.md 9.1).

Per row and class, against the default arm (plan section 9):
  flip      of the scenarios RESOLVED in both arms, the share whose winning mode changed (and its Wilson upper 95% bound)
  lead      the change of the paired lead between the two best modes (here Stand against Free: the best Stand arm's mean less Free's), U a fight,
            mean over scenarios and its standard error. Only arms that played their LINE's full fight count count, i.e. as many fights as
            that MODESCEN line's own `n=` (review F6a, made per line by review r2 R2: an arm retired early has a noisier mean over fewer
            fights, and the max over unequal means favours it; a scenario resolved at the first look has every arm at 16 and stays in); a
            scenario with no full Free arm or no full Stand arm in either file is left out of the lead. An arm disqualified by ModeSet.h kModeActs that still played every
            fight cannot be told apart from a beaten one on a MODESCEN line and stays in.
  resolved  scenarios resolved in one arm and not in the other
A row is INSENSITIVE when the flip share's upper bound is under 10 percent AND, for every class, the lead shift's |mean| + 2 se is under the
scenario margin 0.25 U; SENSITIVE when an effect is SEEN (a class's |lead shift| - 2 se over the margin, or 10 percent of flips or more); else
NOT SHOWN EITHER WAY (the arms were too small: more scenarios, never a looser bound; s5-plan.md 13 holds whether that third verdict stands,
review F3). A pooled flip mark also needs 2 flips or more (one flip is never a share). The Wilson bound at z 1.96 is a 97.5 percent one-sided
bound (conservative). NO MULTIPLICITY CONTROL: a read is about 88 lead tests (11 arms x 8 classes), so 2 or 3 marks are expected from noise
alone; the verdict prints how many marks a row has, and a row with ONE mark is "SENSITIVE (1 mark)", to be read as possibly noise.
Flips are POOLED over the classes: on one block of 120
scenarios a class resolves 4 to 33 of them (S5-F measured), under the ~35 the plan's per-class bound needs. A corner that flips more than the sum of its rows' flips
by more than its noise marks its largest contributors as a group.
TO ADD A ROW: a kResidue row in Move.h (its lo / hi) and an entry in ROWS below (its arms and which end is kinder).
"""
import hashlib
import json
import math
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tune_driver as TD  # noqa: E402  (ORACLE_CUTS and oracle_cut_args: THE reader of the oracle's cuts, not copied)

MARGIN_U = 0.25     # s5-plan.md 9: the scenario margin of the acceptance
FLIP_MAX = 0.10     # s5-plan.md 9: the flip share's upper bound

# row -> ([(arm name, {residue: value})], kinder {residue: value}, harsher {residue: value}). Values are Move.h kResidue's lo / hi (s5-plan.md 4.1).
ROWS = {
    "startDelay":      ([("startDelay.hi", {"startDelay": 1.0})], {"startDelay": 0.0}, {"startDelay": 1.0}),
    "refileStall":     ([("refileStall.lo", {"refileStall": 0.25})], {"refileStall": 0.25}, {"refileStall": 1.1}),
    "bridgeLag":       ([("bridgeLag.hi", {"bridgeLag": 0.27})], {"bridgeLag": 0.0}, {"bridgeLag": 0.27}),
    "arriveError":     ([("arriveError.hi", {"arriveError": 64.0 / 24.0})], {"arriveError": 1.0}, {"arriveError": 64.0 / 24.0}),
    "arriveZ":         ([("arriveZ.hi", {"arriveZ": 24.0})], {"arriveZ": 0.0}, {"arriveZ": 24.0}),
    "standDrift":      ([("standDrift.hi", {"standDrift": 15.0})], {"standDrift": 0.0}, {"standDrift": 15.0}),
    "kiteSpeed":       ([("kiteSpeed.lo", {"kiteSpeed": 60.0}), ("kiteSpeed.hi", {"kiteSpeed": 193.0})], {"kiteSpeed": 193.0}, {"kiteSpeed": 60.0}),
    "strafeSpeed":     ([("strafeSpeed.hi", {"strafeSpeed": 370.0})], {"strafeSpeed": 370.0}, {"strafeSpeed": 150.0}),
    "walkBackSpeed":   ([("walkBackSpeed.lo", {"walkBackSpeed": 60.0}), ("walkBackSpeed.hi", {"walkBackSpeed": 193.0})], {"walkBackSpeed": 193.0}, {"walkBackSpeed": 60.0}),
    "shotStop":        ([("shotStop.hi", {"shotStop": 1.0})], {"shotStop": 0.0}, {"shotStop": 1.0}),
    "lunge":           ([("lunge.lo", {"lungeOut": 0.0, "lungeOutPower": 0.0}), ("lunge.hi", {"lungeOut": 120.0, "lungeOutPower": 200.0, "lungeShare": 1.0})],
                        {"lungeOut": 0.0, "lungeOutPower": 0.0}, {"lungeOut": 120.0, "lungeOutPower": 200.0, "lungeShare": 1.0}),
    "blockedShare":    ([("blockedShare.lo", {"blockedShare": 0.0}), ("blockedShare.hi", {"blockedShare": 0.22})], {"blockedShare": 0.0}, {"blockedShare": 0.22}),
    "blockTold":       ([("blockTold.hi", {"blockTold": 1.0})], {"blockTold": 1.0}, {"blockTold": 0.0}),
    "displace":        ([("displace.hi", {"displaceU": 120.0, "displaceDownU": 300.0})], {"displaceU": 0.0, "displaceDownU": 0.0}, {"displaceU": 120.0, "displaceDownU": 300.0}),
    "fearUncarried":   ([("fearUncarried.lo", {"fearUncarried": 0.0}), ("fearUncarried.hi", {"fearUncarried": 3.0})], {"fearUncarried": 0.0}, {"fearUncarried": 3.0}),
    "fearActs":        ([("fearActs.lo", {"fearActs": 0.0})], {"fearActs": 1.0}, {"fearActs": 0.0}),
    "notCarriedShare": ([("notCarriedShare.hi", {"notCarriedShare": 0.1})], {"notCarriedShare": 0.0}, {"notCarriedShare": 0.1}),
}


# s5-plan.md 13 decision 7 A: every row but `arriveZ` (its spot row judges it) gets one oracle arm. Row -> the arm: the end the IAUS read marked
# SENSITIVE (9.1: kiteSpeed.lo, walkBackSpeed.lo, lunge.hi, blockedShare.hi), else the row's one arm / its harsher end.
ORACLE_ARMS = {"startDelay": "startDelay.hi", "refileStall": "refileStall.lo", "bridgeLag": "bridgeLag.hi", "arriveError": "arriveError.hi",
               "standDrift": "standDrift.hi", "kiteSpeed": "kiteSpeed.lo", "strafeSpeed": "strafeSpeed.hi", "walkBackSpeed": "walkBackSpeed.lo",
               "shotStop": "shotStop.hi", "lunge": "lunge.hi", "blockedShare": "blockedShare.hi", "blockTold": "blockTold.hi", "displace": "displace.hi",
               "fearUncarried": "fearUncarried.hi", "fearActs": "fearActs.lo", "notCarriedShare": "notCarriedShare.hi"}
ORACLE_CLASSES = "archer,knight"   # the pilot's two (s5-plan.md 9.1: "2 classes")


def oracle_default_arms():
    return ["default"] + list(ORACLE_ARMS.values())


def arms():
    out = [("default", {})]
    for row, (a, _, _) in ROWS.items():
        out += a
    kind, harsh = {}, {}
    for row, (_, k, h) in ROWS.items():
        kind.update(k)
        harsh.update(h)
    out += [("corner.kind", kind), ("corner.harsh", harsh)]
    return out


RUN_OPTS = {"--n": "120", "--fights": "32", "--caps": "strict", "--threads": "8", "--arms": "", "--cpus": "0-7", "--sim": None, "--cal": None, "--out": None,
            "--envs": None, "--lucks": "8", "--classes": ORACLE_CLASSES, "--chunk": "6"}


def default_envs():
    """The fixture folder a run plays (review r2 R6): MFO_SIM_ENV_DIR if set, else this checkout's envs/."""
    return os.environ.get("MFO_SIM_ENV_DIR") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "envs")


def fixture_hash(d):
    """`cd <d> && (export LC_ALL=C; sha256sum *.mfoenv | sha256sum)`: the glob ALSO in C order (only *.mfoenv are read by the simulator).
    NOT the same number as the pin e04f3aab... of iaus-sim-v4.md 30.3, which is `LC_ALL=C sha256sum *.mfoenv | sha256sum` typed in an
    en_US.UTF-8 shell: there the glob is expanded in en_US order (doorway.mfoenv before doorway-open.mfoenv) before LC_ALL=C applies.
    The same 54 files: 90288885... here. This one does not depend on the caller's locale."""
    names = sorted((n for n in os.listdir(d) if n.endswith(".mfoenv")), key=lambda n: n.encode())
    if not names:
        sys.exit("residue_arms.py: no .mfoenv fixtures in %s" % d)
    return hashlib.sha256("".join("%s  %s\n" % (sha256_of(os.path.join(d, n)), n) for n in names).encode()).hexdigest()


def run_opts(argv):
    """The switches of `run` (RUN_OPTS: an unknown switch or one without its value is refused, review F6c). `--oracle` is a flag: opt["--oracle"]."""
    opt = {k: v for k, v in RUN_OPTS.items() if v is not None}
    opt["--oracle"] = "--oracle" in argv
    argv = [a for a in argv if a != "--oracle"]
    i = 0
    while i < len(argv):
        if argv[i] not in RUN_OPTS:
            sys.exit("residue_arms.py run: unknown switch %s (known: %s)" % (argv[i], " ".join(sorted(RUN_OPTS))))
        if i + 1 >= len(argv):
            sys.exit("residue_arms.py run: %s needs a value" % argv[i])
        opt[argv[i]] = argv[i + 1]
        i += 2
    for k in ("--sim", "--cal", "--out"):
        if k not in opt:
            sys.exit("residue_arms.py run: %s is required" % k)
    opt.setdefault("--envs", default_envs())
    return opt


def sha256_of(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def provenance(opt, res):
    """What an arm's output was made with (review F6c): the simulator's and the calibration table's sha256, the fixtures' hash (review r2 R6:
    the generated family reads Env.h kGenFixtures at run time, so the same simulator on other fixtures is another run), the scenarios, the
    fights, the caps and the arm's residues. The thread and cpu switches do not change a MODESCEN value and are left out. The fixture
    FOLDER is not recorded, only its hash: the same fixtures from another folder are the same run."""
    return {"sim": sha256_of(opt["--sim"]), "cal": sha256_of(opt["--cal"]), "envs": fixture_hash(opt["--envs"]), "n": opt["--n"],
            "fights": opt["--fights"], "caps": opt["--caps"], "residue": {k: "%g" % v for k, v in sorted(res.items())}}


def oracle_cmd(opt, res, classes, scen):
    """One oracle unit's simulator command line (no taskset/time wrapper): the forced-arm tournament with the ORACLE playing, the class list, the scenarios."""
    cmd = [opt["--sim"], "--no-json", "--threads", opt["--threads"], "--mode-test", "--mode-oracle", "--mode-source", "gen", "--mode-family", "design",
           "--seed", "1", "--mode-class", classes, "--mode-scen", ",".join(str(k) for k in scen), "--mode-fights", opt["--lucks"],
           "--move-caps", opt["--caps"], "--mode-cal", opt["--cal"], "--mode-lines"]
    for k, v in res.items():
        cmd += ["--residue", "%s=%g" % (k, v)]
    return cmd + TD.oracle_cut_args(cmd, TD.ORACLE_CUTS)   # after the mode switches: the order pair rides along on a road-on mode


def run_oracle(opt):
    chunk = max(1, int(opt["--chunk"]))
    n = int(opt["--n"])
    classes = [c for c in opt["--classes"].split(",") if c]
    want = [a for a in opt["--arms"].split(",") if a] or oracle_default_arms()
    table = dict(arms())
    tail = TD.oracle_cut_args(["--mode-test", "--mode-oracle"], TD.ORACLE_CUTS)
    for name in want:
        if name not in table:
            sys.exit("residue_arms.py run --oracle: unknown arm %s" % name)
        res = table[name]
        f = os.path.join(opt["--out"], name + ".txt")
        meta = os.path.join(opt["--out"], name + ".meta.json")
        ud = os.path.join(opt["--out"], "units", name)
        os.makedirs(ud, exist_ok=True)
        prov = provenance(opt, res)
        prov.update({"oracle": True, "lucks": opt["--lucks"], "classes": opt["--classes"], "chunk": opt["--chunk"], "cuts": tail})
        if os.path.exists(meta) and os.path.exists(f):
            with open(meta) as m:
                if json.load(m) == prov:
                    continue
            sys.exit("residue_arms.py: oracle arm %s exists with other settings: remove %s and %s or use another --out" % (name, f, ud))
        units = [(c, k, list(range(k, min(n, k + chunk)))) for c in classes for k in range(0, n, chunk)]
        for c, k, scen in units:
            uf = os.path.join(ud, "%s.%d.txt" % (c, k))
            um = uf[:-4] + ".meta.json"
            up = dict(prov, unit=[c, scen])
            if os.path.exists(uf) and os.path.getsize(uf) > 0:   # a finished unit (renamed from .part only after the run and its meta): not run again
                try:
                    with open(um) as m:
                        old = json.load(m)
                except (OSError, ValueError):
                    old = None
                if old != up:
                    sys.exit("residue_arms.py: unit %s exists with another provenance: remove %s to run it again" % (uf, ud))
                continue
            cmd = ["taskset", "-c", opt["--cpus"]] + oracle_cmd(opt, res, c, scen)
            with open(uf + ".part", "w") as o, open(uf[:-4] + ".err", "w") as e:
                r = subprocess.run(["/usr/bin/time", "-f", "TIME %s %s.%d USER %%U SYS %%S WALL %%e" % (name, c, k)] + cmd, stdout=o, stderr=e,
                                   env=dict(os.environ, MFO_SIM_ENV_DIR=opt["--envs"]))
            if r.returncode != 0:
                sys.exit("residue_arms.py: oracle unit %s %s.%d failed (exit %d), see %s.err" % (name, c, k, r.returncode, uf[:-4]))
            with open(um, "w") as m:
                json.dump(up, m, sort_keys=True)
            os.replace(uf + ".part", uf)
            print("unit %s %s.%d done" % (name, c, k), flush=True)
        with open(f + ".part", "w") as o:   # the arm's one file, the way an IAUS arm's is, for `read`
            o.write("MODE-TEST oracle arm %s\n" % name)
            for c, k, _ in units:
                with open(os.path.join(ud, "%s.%d.txt" % (c, k))) as u:
                    o.writelines(l for l in u if l.startswith("MODESCEN"))
        with open(meta, "w") as m:
            json.dump(prov, m, sort_keys=True)
        os.replace(f + ".part", f)
        print("arm %s done" % name, flush=True)
    return 0


def run(argv):
    opt = run_opts(argv)
    os.makedirs(opt["--out"], exist_ok=True)
    if opt["--oracle"]:
        return run_oracle(opt)
    want = set(a for a in opt["--arms"].split(",") if a)
    for name, res in arms():
        if want and name not in want:
            continue
        f = os.path.join(opt["--out"], name + ".txt")
        meta = os.path.join(opt["--out"], name + ".meta.json")
        prov = provenance(opt, res)
        if os.path.exists(f) and os.path.getsize(f) > 0:   # reused only when it was made by the same simulator, table and settings
            try:
                with open(meta) as m:
                    old = json.load(m)
            except (OSError, ValueError):
                old = None
            if old != prov:
                sys.exit("residue_arms.py: %s exists but was made %s: remove it (and its .meta.json) to run it again, or use another --out"
                         % (f, "without a provenance record" if old is None else "with other settings (%s)" % ", ".join(sorted(k for k in prov if old.get(k) != prov[k]))))
            continue
        cmd = ["taskset", "-c", opt["--cpus"], opt["--sim"], "--no-json", "--threads", opt["--threads"], "--mode-test", "--mode-source", "gen", "--mode-family", "design",
               "--seed", "1", "--mode-n", opt["--n"], "--mode-fights", opt["--fights"], "--move-caps", opt["--caps"], "--mode-cal", opt["--cal"], "--mode-lines"]
        for k, v in res.items():
            cmd += ["--residue", "%s=%g" % (k, v)]
        with open(f + ".part", "w") as o, open(os.path.join(opt["--out"], name + ".err"), "w") as e:
            r = subprocess.run(["/usr/bin/time", "-f", "TIME %s USER %%U SYS %%S WALL %%e" % name] + cmd, stdout=o, stderr=e,
                               env=dict(os.environ, MFO_SIM_ENV_DIR=opt["--envs"]))
        if r.returncode != 0:
            sys.exit("residue_arms.py: arm %s failed (exit %d), see %s.err" % (name, r.returncode, name))
        with open(meta, "w") as m:
            json.dump(prov, m, sort_keys=True)
        os.replace(f + ".part", f)
        print("arm %s done" % name, flush=True)
    return 0


def parse(f):
    """-> {(scenario, class): (resolved mode or None, {mode: best arm mean})}. An arm is `name=mean/fights/standing`; the best per mode is taken
    over the arms that played their LINE's full fight count only (the line's own `n=`; review F6a, per line by review r2 R2: a scenario
    resolved at the first look has n=16 and every arm at 16, and must not be dropped), so a mode whose arms all retired early has no entry."""
    rows = []
    with open(f) as fh:
        lines = fh.readlines()
    for line in lines:
        if not line.startswith("MODESCEN "):
            continue
        head, arms_ = line.rstrip("\n").split(" | ", 1)
        w = head.split()
        res = w[5].split("=", 1)[1]
        a = []
        for x in arms_.split():
            name, v = x.split("=", 1)
            p = v.split("/")
            a.append((name.split(":")[0].capitalize(), float(p[0]), int(p[1]) if len(p) > 1 else 0))
        rows.append(((int(w[1]), w[2]), None if res == "open" else res, a, int(w[3].split("=", 1)[1])))
    out = {}
    for key, res, a, full in rows:
        best = {}
        for mode, mean, nf in a:
            if nf == full:
                best[mode] = max(best.get(mode, -1e300), mean)
        out[key] = (res, best)
    return out


def wilson_upper(k, n, z=1.96):
    if n == 0:
        return 1.0
    p = k / n
    d = 1 + z * z / n
    c = p + z * z / (2 * n)
    r = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n))
    return (c + r) / d


def compare(base, other):
    """per class: flips, resolved-in-both, lead shifts, resolved shift"""
    per = {}
    for key, (rb, mb) in base.items():
        if key not in other:
            continue
        ro, mo = other[key]
        c = per.setdefault(key[1], {"both": 0, "flip": 0, "lead": [], "rshift": 0, "n": 0})
        c["n"] += 1
        if rb and ro:
            c["both"] += 1
            c["flip"] += rb != ro
        elif bool(rb) != bool(ro):
            c["rshift"] += 1
        if "Free" in mb and "Stand" in mb and "Free" in mo and "Stand" in mo:
            c["lead"].append((mo["Stand"] - mo["Free"]) - (mb["Stand"] - mb["Free"]))
    return per


def stats(c):
    L = c["lead"]
    m = sum(L) / len(L) if L else 0.0
    se = math.sqrt(sum((x - m) ** 2 for x in L) / max(1, len(L) - 1) / max(1, len(L))) if len(L) > 1 else 0.0
    return m, se, wilson_upper(c["flip"], c["both"])


def read(argv):
    d = argv[0]
    as_json = "--json" in argv
    if not os.path.exists(os.path.join(d, "default.txt")):
        sys.exit("residue_arms.py read: no default arm in %s" % d)
    base = parse(os.path.join(d, "default.txt"))
    classes = sorted({k[1] for k in base})
    nres = {c: sum(1 for k, v in base.items() if k[1] == c and v[0]) for c in classes}
    print("default arm: %d (scenario, class) pairs; resolved per class: %s" % (len(base), ", ".join("%s %d" % (c, nres[c]) for c in classes)))
    verdict, out, marks_of = {}, {}, {}
    flips_of = {}
    for row, (arms_, _, _) in list(ROWS.items()) + [("corner.kind", ([("corner.kind", {})], {}, {})), ("corner.harsh", ([("corner.harsh", {})], {}, {}))]:
        sens = False   # an effect SEEN beyond a bound
        marks = 0      # how many (arm, class) lead marks and pooled flip marks made it SENSITIVE (no multiplicity control: review F6e)
        ok = True      # every bound MET (the plan's INSENSITIVE)
        have = False
        for name, _ in arms_:
            f = os.path.join(d, name + ".txt")
            if not os.path.exists(f):
                continue
            have = True
            per = compare(base, parse(f))
            line = []
            fl = both = 0
            for c in classes:
                if c not in per:
                    continue
                m, se, up = stats(per[c])
                fl += per[c]["flip"]
                both += per[c]["both"]
                seen = abs(m) - 2 * se >= MARGIN_U   # the lead moved beyond the margin, beyond noise
                met = abs(m) + 2 * se < MARGIN_U
                sens = sens or seen
                marks += seen
                ok = ok and met
                line.append("%s %d/%d lead%+.2f(%.2f) r%d%s" % (c, per[c]["flip"], per[c]["both"], m, se, per[c]["rshift"], "!" if seen else "" if met else "?"))
                out.setdefault(name, {})[c] = {"flip": per[c]["flip"], "both": per[c]["both"], "flip_upper": up, "lead": m, "lead_se": se, "resolved_shift": per[c]["rshift"], "seen": seen, "met": met}
            pu = wilson_upper(fl, both)
            # flips POOLED over the classes: a class resolves too few scenarios for its own bound at this size (the per-class bound needs ~35 resolved)
            if both and fl / both >= FLIP_MAX and fl >= 2:
                sens = True
                marks += 1
            ok = ok and pu < FLIP_MAX
            flips_of[name] = fl
            print("%-20s flips %d/%d (upper %.2f)  %s" % (name, fl, both, pu, "  ".join(line)))
        if have:
            verdict[row] = ("SENSITIVE" + (" (1 mark)" if marks == 1 else "")) if sens else "insensitive" if ok else "not shown either way"
            marks_of[row] = marks
    # corners: more flips than the sum of the rows' own, beyond noise (Poisson sd of the sum)
    for corner, side in (("corner.kind", 1), ("corner.harsh", 2)):
        if corner not in flips_of:
            continue
        rows_sum = 0
        for row, (arms_, k, h) in ROWS.items():
            end = k if side == 1 else h
            for name, res in arms_:
                if res == end and name in flips_of:
                    rows_sum += flips_of[name]
        extra = flips_of[corner] - rows_sum
        print("%s: %d flips against %d by its rows one at a time (extra %+d, noise ~%.1f)%s" % (corner, flips_of[corner], rows_sum, extra, 2 * math.sqrt(max(1, rows_sum)),
              "  -> rows that only matter together: mark its largest contributors" if extra > 2 * math.sqrt(max(1, rows_sum)) else ""))
    print("VERDICT (s5-plan.md 9): SENSITIVE = a class's |lead shift| - 2 se over the 0.25 U margin (!), or pooled flips 10% or more (2 or more); insensitive = every bound met; else not shown either way (? = a class whose lead bound is open). No multiplicity control: a row with ONE mark may be noise")
    for row, v in verdict.items():
        print("  %-16s %s" % (row, v))
    if as_json:
        print(json.dumps({"verdict": verdict, "marks": marks_of, "arms": out}))
    return 0


if __name__ == "__main__":
    if len(sys.argv) < 2 or sys.argv[1] not in ("run", "read"):
        print(__doc__)
        sys.exit(2)
    sys.exit(run(sys.argv[2:]) if sys.argv[1] == "run" else read(sys.argv[2:]))
