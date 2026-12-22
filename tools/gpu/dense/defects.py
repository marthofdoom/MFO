#!/usr/bin/env python3
"""tools/gpu/dense/defects.py <list file: specs for check, by blanks> [name part ...] -- defects of the TEXT, what no table can carry (the tables' are Plants.h): each row changes
one place of a private copy of Dense.h (or of the header it names), builds check on it, runs it in shards (shards.sh) and wants boards UNLIKE: a board check calls "on an edge" catches nothing. Text that is no
longer in its header fails too: the row went stale. TO ADD ONE: a row (name, old, new[, a header, else Dense.h[, a tuning of knobs/ it is run under[, the program that judges it: check or bits]]]), and boards that reach it (Gen.h Rare, Exact). DN = the build folder of host.sh (which must have run),
CPUS = the cores, JOBS = shards. "review R<n>" = the defects of the review of D1. Left out: R33 (the commit window: < for <=; the window is a bit of Prep.h now, compared in double as the kernel does) and what no board can show, README.md "What no board shows"."""
import os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
ROWS = [
    ("the running decision is cut by the bound", "!(all & kRun) && !(s >= w.ask", "!(s >= w.ask"),
    ("the cap reads one target more of its row", "MadeOf(i, k) < w.limLeft", "MadeOf(i, k) <= w.limLeft"),
    ("the tail of the ranked list is not pruned", "if (w.score[j] - U.tieEps > s", "if (false && w.score[j] - U.tieEps > s"),
    ("two rows of one key in a tie lose their order", "SameKey(i, j) && w.rs[i]", "false && w.rs[i]"),
    ("a taunt that cools is not counted by the cap", "p.Take(&w.made); if ((f.bits & aTaunted) || (B.hardTaunt & fs)) return;", "if ((f.bits & aTaunted) || (B.hardTaunt & fs)) return; p.Take(&w.made);"),
    ("one potion of several kinds fills the first few", "if (w.nRun > 1 && w.cut > U.floor)", "if (false)"),
    ("the rows before the casts have no order", "switch (f) { case F::Attack: return -9000", "if (f != F::Retreat && f != F::DrinkHealth) return 0; switch (f) { case F::Attack: return -9000"),
    ("a light counts only when it is wanted", "if (li) w.lights = 1;", "if (li && LightX(i, b, m, sc, 0u) > 0.0f) w.lights = 1;"),
    ("a row without a shape term is pruned", "|| Shapeless(id)) return true;", ") return true;"),
    ("one ClassFit for every cast family", "fit = Fit<F::CastSummon>()", "fit = Fit<F::CastOffense>()"),
    ("review R2: healer 0.6 line", "C01((0.6f - w.selfHp) / 0.6f)", "C01((0.5f - w.selfHp) / 0.6f)"),
    ("review R3: regroup margin 150", "d + 150.0f) safer", "d + 100.0f) safer"),
    ("review R4: yard reach 1.15", "t.dist > reach * 1.15f", "t.dist > reach"),
    ("review R5: exposed healer holds others", "w.m[i].hold = 1; });", "(void)i; });"),
    ("review R6: occlusion hold", "hold && s == 3u && U.occlHold > 0.0f", "false && s == 3u && U.occlHold > 0.0f"),
    ("review R7: urgency by hits", "if (hits < kInf && U.hitsDiv > 0.0f)", "if (false && hits < kInf && U.hitsDiv > 0.0f)"),
    ("review R8: control scroll self pad", "off || (b & kHostile) ? 448.0f : 0.0f", "448.0f"),
    ("review R9: wall line radius", "&& t.byLineR > area + kAreaGuard.wallMargin", ""),
    ("review R10: preempt bar", "w.rs[w.pos[run]] * (1.0f + U.preempt)", "w.rs[w.pos[run]] + U.preempt"),
    ("review R11: light yields first tier", "(heal || static_cast<int>(fl >> 4) > first)", "heal"),
    ("review R12: light cap 2 tieEps", "w.under - 2.0f * U.tieEps) : kInf", "w.under - 1.0f * U.tieEps) : kInf"),
    ("review R13: far heal yields", "if (w.score[j] >= U.yield * o)", "if (w.score[j] >= o)"),
    ("review R14: posture tie keeps drawn", "< U.tieEps && run && !br", "< U.tieEps && run"),
    ("review R15: guard line spent by a drink", "B.potion[0] > 0) taunted = 0", "B.potion[0] > 0) taunted += 0"),
    ("review R16: back off press step", "0.6f + 0.2f * static_cast<float>(press - 2)", "0.6f + 0.1f * static_cast<float>(press - 2)"),
    ("review R17: ask six", "have >= 6 ? low - U.tieEps : low", "low"),
    ("review R18: cap already answered", "&& !(Yes(i) >> fs & 1u)", ""),
    ("review R19: step ignores fleeing foe", "if (f.bits & (aPar | aFlee)) continue; if (best < 0", "if (f.bits & aPar) continue; if (best < 0"),
    ("review R20: hand lost redraw", "Mx(U.chanSec, 0.0f) + Mx(U.redraw, 0.0f)", "Mx(U.chanSec, 0.0f)"),
    ("review R21: magicka buys", "w.castsWanted / 3.0f", "w.castsWanted / 4.0f"),
    ("review R22: danger: the kite's 20 to 12 seconds", "C01((20.0f - w.threatTtl) / 12.0f)", "C01((20.0f - w.threatTtl) / 10.0f)"),
    ("review R23: taunt adds his dps", "(f.bits & aOnMe) ? 0.0f : DpsOn(f, A[0])", "0.0f"),
    ("review R24: silent under sneak for scroll/spell rows", "if (w.quiet && !(b & kSilent)) return false;", ""),
    ("review R25: slow heal refused when exposed (far)", "(kConc | kTouch)) && q.hold && q.fastAny", "(kConc | kTouch)) && q.hold && q.fast"),
    ("review R26: ranged give ground", "if (ranged && w.threatTtl < kInf)", "if (w.threatTtl < kInf)"),
    ("review R27: summon outnumbered", "B.nFoe > static_cast<int>(w.party)", "B.nFoe >= static_cast<int>(w.party)"),
    ("review R28: resist threat share", "(a.bits & aOnMe) ? 1.0f : 0.5f", "1.0f"),
    ("review R29: poison product", "((bits & kPoison) ? t.fPoi : t.fMag)", "t.fMag"),
    ("review R30: unmeasured exploit floor (scroll)", "UnmeasuredWorth(t.best, U.unmeas) >= 0.0f) x = Mx(x, 0.0f); }", "UnmeasuredWorth(t.best, U.unmeas) >= 0.0f) x = x; }"),
    ("review R31: roll: tau", "w.ord[k]]] - b0) / sh.tau * 1.44269504f); if (at", "w.ord[k]]] - b0) / sh.tau * 1.4f); if (at"),
    ("review R32: far key order", "(s == w.farS[m] && FormKey(id) < FormKey(w.farId[m]))", "false"),
    ("review R34: damage cap by a buff", "v > w.bestOff) w.capped = 1", "v > w.bestOff) w.capped = 0"),
    ("review R35: cost tie-break of a channel", "c * ((b & kConc) && (of || hl || ct) ? Mx(0.0f, U.chanSec) : 1.0f)", "c"),
    ("review R36: a foe on a ledge: his own height is not read", "A[0].height > 0.0f ? A[0].height : 120.0f", "120.0f"),
    ("review R1: a spell that reaches exactly the strike distance is close", "return r > 0.0f && r < strike;", "return r > 0.0f && r <= strike;"),
    ("a friend who stands exactly at the spell's reach is out of it", "(reach > 0.0f && m.dist > reach)", "(reach > 0.0f && m.dist >= reach)"),
    ("a level cap bars a foe of that very level", "c > 0.0f && A[t.slot].level > c", "c > 0.0f && A[t.slot].level >= c"),
    ("a light under the floor speaks for the unread ones", "if (own >= U.floor) known = Mn(known, own);", "known = Mn(known, own);"),
    ("the raised light takes the last of equals", "Order(w.rid[i]) < Order(w.rid[at])", "Order(w.rid[i]) > Order(w.rid[at])"),
    ("the decasts come before the bash", "case F::Decast: return -7600 + row;", "case F::Decast: return -7750 + row;", "Dense.h", "bash.txt"),
    ("a spot momentum under 1 is a malus", "(same & kSpot) ? Mx(1.0f, U.spotMom) : 1.0f;", "(same & kSpot) ? U.spotMom : 1.0f;", "Dense.h", "spot.txt"),
    ("the exact product in a form of its own", "q *= s + (1.0f - s) * mod * s;", "q *= s * (1.0f + mod * (1.0f - s));", "Dense.h", "prod.txt"),
    ("1 - 2^x as a plain difference", "return x < -0.5f ? 1.0f - Exp2(x) :", "return true ? 1.0f - Exp2(x) :", "Tables.h", "less2.txt"),
    ("a buff has the offense's class fit", "const float fit = Fit<f>(), fitS = Fit<q_, f>()", "const float fit = Fit<F::CastOffense>(), fitS = Fit<q_, f>()", "Dense.h", "classfit.txt"),
    ("a ward has the offense's class fit", "fitW = Fit<F::CastWard>()", "fitW = Fit<F::CastOffense>()", "Dense.h", "classfit.txt"),
    ("a light has the offense's class fit", "FitX(scroll ? Tm<z, C::ClassFit, f>() : Tm<f, C::ClassFit>(), scroll); case 5: return If(!scroll && (b", "FitX(scroll ? Tm<z, C::ClassFit, f>() : Tm<F::CastOffense, C::ClassFit>(), scroll); case 5: return If(!scroll && (b", "Dense.h", "classfit.txt"),
    ("the exact scores use the fast powers", "S<true>(*a.t, a.x)", "S(*a.t, a.x)", "Dense.h", "light.txt", "bits"),
    ("the exact score of a light has its factors in another order", "* Mom(same) * T.r.school[r] * p; }", "* T.r.school[r] * p * Mom(same); }", "Dense.h", "light.txt", "bits"),
    ("the exact score of a heal has its factors in another order", "* T.r.perk[r]) * T.r.school[r] * p; }", ") * T.r.school[r] * p * T.r.perk[r]; }", "Dense.h", "light.txt", "bits"),
    ("a power attack has the attack's class fit", "fitP = Fit<F::PowerAttack>()", "fitP = Fit<F::Attack>()", "Dense.h", "classfit.txt"),
    ("a taunt has the attack's class fit", "fitT = Fit<F::Taunt>()", "fitT = Fit<F::Attack>()", "Dense.h", "classfit.txt"),
]
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
DN = os.environ["DN"]; CPUS = os.environ.get("CPUS", "10-15"); PRE = ["taskset", "-c", CPUS, "nice", "-n", os.environ.get("NICE", "19")]; here = f"{ROOT}/tools/gpu/dense"; text = {f: open(f"{here}/{f}").read() for f in ("Dense.h", "Tables.h")}; ROWS = [r + ("Dense.h", "", "check")[len(r) - 3:] for r in ROWS]
def link(src, dst):
    if os.path.lexists(dst): os.unlink(dst)
    os.symlink(src, dst)
def build(at):
    name, old, new, head, _, judge = ROWS[at]; w = f"{DN}/defects/{at}"; inc = f"{w}/inc/gpu"; os.makedirs(f"{inc}/dense", exist_ok=True)
    if text[head].count(old) < 1: return None
    for d in ("w0", "w1", "dllequiv"): link(f"{ROOT}/tools/gpu/{d}", f"{inc}/{d}")
    for f in os.listdir(here):
        if f.endswith(".h") and f != head: link(f"{here}/{f}", f"{inc}/dense/{f}")
    if os.path.lexists(f"{inc}/dense/{head}"): os.unlink(f"{inc}/dense/{head}")
    with open(f"{inc}/dense/{head}", "w") as f: f.write(text[head].replace(old, new, 1))
    subprocess.run(PRE + ["g++", "-std=c++23", "-O2", "-march=x86-64-v3", "-ffp-contract=off", "-DMFO_K_STD=1", "-w", "-I", f"{w}/inc", "-I", f"{ROOT}/native", f"{here}/{judge}.cpp"] + [f"{DN}/{o}.o" for o in ("Curves", "Catalogue", "ClassCurves", "Score", "SpellWorth", "Explain")] + ["-o", f"{w}/check"], check=True); return f"{w}/check"
pick = [i for i, r in enumerate(ROWS) if not sys.argv[2:] or any(p in r[0] for p in sys.argv[2:])]; bad = 0
with ThreadPoolExecutor(int(os.environ.get("BUILDS", "4"))) as pool:
    for at, exe in zip(pick, pool.map(build, pick)):
        name = ROWS[at][0]
        if not exe: print(f"defect ({name}): its text is not in {ROWS[at][3]}: STALE", flush=True); bad += 1; continue
        r = subprocess.run([f"{here}/shards.sh", exe, sys.argv[1]] + ([] if ROWS[at][5] == "bits" else ["--show", "0"]), capture_output=True, text=True, env=dict(os.environ, PRE=f"knobs:{here}/knobs/{ROWS[at][4]}:" if ROWS[at][4] else "")); m = None if ROWS[at][5] == "bits" else re.search(r"^\| ALL \| (\d+) \| (\d+) \| (\d+) \| (\d+) \|", r.stdout, re.M); os.unlink(exe)
        if ROWS[at][5] == "bits":
            q = [tuple(map(int, x)) for x in re.findall(r"^lights (\d+), not equal (\d+); heals to walk for (\d+), not equal (\d+)", r.stdout, re.M)]; l, lb, h, hb = (sum(x) for x in zip(*q)) if q else (0, 0, 0, 0); ok = r.returncode == 3 and lb + hb > 0; bad += not ok
            print(f"defect ({name}): {lb} of {l} lights and {hb} of {h} heals to walk for not equal to the bit: {'CAUGHT by bits' if ok else 'NOT CAUGHT, exit ' + str(r.returncode)}", flush=True); continue
        n, no, e, u = (int(x) for x in m.groups()) if m else (0, 0, 0, 0); ok = r.returncode == 3 and u > 0; bad += not ok; print(f"defect ({name}): {u} of {n} boards unlike, {e} on an edge, {no} refused: {'CAUGHT' if ok else 'NOT CAUGHT, exit ' + str(r.returncode)}", flush=True)
print(f"PASS: {len(pick)} of {len(pick)} text defects caught" if not bad and pick else f"FAIL: {bad} of {len(pick)} not caught"); sys.exit(bool(bad) or not pick)
