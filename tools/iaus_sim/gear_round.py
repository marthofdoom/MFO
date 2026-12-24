#!/usr/bin/env python3
"""tools/iaus_sim/gear_round.py -- THE GEAR VALUE ROUND (EQ-4, Docs/research/2026-12/equipment-round-plan.md 3.2): what a piece of gear is worth is
MEASURED IN FIGHTS, the gear judge's table (native/iaus/kernel/KGear.h GearTuning) is fitted to it, and the result is gated. Stage `gear` of tune_driver.py.

THE STAGE, a pure function of the result store (a stopped round resumes by the same command and pays only for what is missing):
  1 marginal   per cell, level band and list world: his own outfit, each slot emptied, and one piece put in one slot, all on the SAME fights
  2 fit        the fights' worth J on what the judge saw of each outfit (GearFacts.h: unit x column = the judge's worth). A row without a signal keeps its default
  3 blocking   what stamina and armor are worth, played again under three other blocking models (MFO-B1122). A value that changes sign or order is held
  4 margin     the smallest swap margin without a flip (GearReport.h --gear-flip)
  5 regret     on seeds no fit read: the best measured piece a slot, played whole, against what each judge picks out of the same pieces
  (1 to 5 again around the outfits of the table that goes on; kept only when it lowers the regret by more than its own error)
  A fitted table goes on only when it beats the DEFAULT WEIGHTS (the same switches) there by more than its error, else the default weights go on (beats_default)
  6 reports    regret at 2, 4 and 8 pieces a slot; joining level 10 and 25; the whole party by the table; the mages' dry time. Never a gate
  7 gate       every cell at every configuration on held-out places and seeds, no cell worse; the built-in world unchanged to the bit
THE CELLS are the three followers without the classes add-on. "Default" is no cell of the simulator: it is their mean (one table dresses all three).
WHAT A TABLE UNDER TEST DRESSES: the measured subject alone. The player and the other followers wear the shipped table's pick in every arm (MFO-B1144).

HOW A TABLE RIDES THROUGH THE DRIVER. A shared-value string (`sets`) may hold `gear.<row>=<v>` (the table) and `gearrun.<what>=<v>` (this run only); sets_args is
the ONE place that turns the string into switches, so a table reaches every stage and every store key that carries `sets`, and no second road exists.
WHO PLAYS THE KEPT TABLE: the joint's report alone. No search and no gate that decides what ships does, because the table itself does not ship (tune_driver.py final_sets).
TO FIT ANOTHER ROW: its column in GearFacts.h and its range in RANGES. TO CHANGE A SIZE: SIZES. TO ADD A REPORT: reports().
"""
import functools
import hashlib
import math
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
CELLS = ("melee-off", "ranged-off", "mage-off")
BANDS = ((12, 22), (23, 33), (34, 45))
SLOTS = ("head", "body", "hands", "feet", "ring", "amulet", "shield")
# The columns the simulator prints (GearFacts.h kGearColumns, then `harmful`), and the range a fitted row may take (KGear.h's own comments).
RANGES = {"unitHealth": (0, 4), "unitStamina": (0, 4), "unitMagicka": (0, 4), "unitHealRate": (0, 40), "unitStaminaRate": (0, 40), "unitMagickaRate": (0, 40),
          "unitHealRateMult": (0, 8), "unitStaminaRateMult": (0, 8), "unitMagickaRateMult": (0, 8), "unitSchoolCost": (0, 8), "unitSchoolPower": (0, 8), "unitSkill": (0, 8),
          "unitResistElement": (0, 8), "unitResistMagic": (0, 8), "unitResistPoison": (0, 4), "unitArmorRating": (0, 4), "armorWeight": (0.25, 4)}
COLUMNS = tuple(RANGES) + ("harmful",)
# Rows no fight can say anything of, with the reason the report gives.
FIXED = {"castingLead": "held at 1: it scales the magicka and school rows together, so only one of the two can be fitted (MFO-B1132)",
         "unitCarry": "no fight reads carry weight", "unitOtherSkill": "no fight reads the other skills", "unitResistDisease": "no fight reads disease resistance"}
# The switches the owner's ruling implies for IAUS on. Both tables under test play them; only the weights differ.
SWITCHES = ("gear.clothingByValue=0", "gear.goldTie=1", "gear.ratedEffects=1", "gear.fromWearer=1", "gear.wholeOutfit=1")
# MFO-B1122: the blocking models beside the shipped one (hold 2.5, ask 1, no guard without the stamina for it).
BLOCKING = {"hold4-ask1": ("gearrun.ship.ownGuardHold=4", "gearrun.ship.ownGuardAsk=1"), "hold1.5-ask0.5": ("gearrun.ship.ownGuardHold=1.5", "gearrun.ship.ownGuardAsk=0.5"),
            "no-refusal": ("gearrun.refusal=off",)}
GUARD_ROWS = ("unitStamina", "unitStaminaRate", "unitStaminaRateMult", "unitArmorRating", "armorWeight")   # what blocking can move: stamina, armor and shield (no classless cell carries a shield)
SIGNAL_Z = 3.0          # a row is fitted when its slope is this many errors above 0: with 17 rows about 1 chance in 40 that one of them is noise
FLIP_FALLBACK = 0.3     # the widest margin the flip test tries; used, and said, when even it flips
# seeds: the marginal arms a pass; pieces: the most a slot; regret, report, gate: seeds of those arms (gate_own: of the three followers, whose GAIN the gate asks for: the pilot's
# error says 288 seeds on three lists see a gain of about 0.2 J). Seeds of one use are read by no other.
SIZES = {False: dict(seeds=64, pieces=8, bands=3, regret=128, report=128, gate=96, gate_own=288, passes=2, same=8),
         True: dict(seeds=3, pieces=1, bands=1, regret=3, report=2, gate=2, gate_own=2, passes=1, same=1)}
SEED0 = {"marginal": 20001, "regret": 24001, "report": 26001, "gate": 28001}
NOT_SHIPPED = ("gear.txt is written beside this summary and NOT into the live tuning files: no shipped game reads it before EQ-5 (the loader of gear.txt) and EQ-6 (the judge in the "
               "game). A file the game ignores would look like a change that did nothing.")


# ── the table's road into a command ──────────────────────────────────────────────────────────────────────────────────────────────────────
RUN_SWITCHES = {"facts": lambda v: ["--gear-facts"], "levels": lambda v: ["--levels", v], "k": lambda v: ["--gear-k", v], "join": lambda v: ["--gear-join", v],
                "party": lambda v: ["--gear-party", v], "mates": lambda v: ["--mates", v], "refusal": lambda v: ["--no-guard-refusal"]}


def sets_args(sets):
    """A shared-value string as simulator switches: `gear.<row>=<v>` = the fitted table, `gearrun.*` = this run's gear switches, the rest = one --set."""
    rest, rows, slots, out = [], [], {"swap": [], "offer": []}, []
    for tok in (sets or "").split(","):
        name, _, v = tok.partition("=")
        if name.startswith("gear."):
            rows.append(tok[5:])
        elif name.startswith("gearrun."):
            what, _, arg = name[8:].partition(".")
            if what in slots:
                slots[what].append("%s=%s" % (arg, v))
            elif what == "ship":
                out += ["--ship-set", "%s=%s" % (arg, v)]
            elif what in RUN_SWITCHES:
                out += RUN_SWITCHES[what](v)
            else:
                raise RuntimeError("%s: no such run switch (gear_round.py sets_args)" % name)
        elif tok:
            rest.append(tok)
    if rows:
        out = ["--ship-set", "gearJudge=fitted", "--gear-set", ",".join(rows)] + out
    for what, xs in slots.items():
        if xs:
            out += ["--gear-" + what, ",".join(xs)]
    return (["--set", ",".join(rest)] if rest else []) + out


def defaults():
    """GearTuning's defaults, read from the kernel's own text: {row: value}."""
    with open(os.path.join(HERE, "..", "..", "native", "iaus", "kernel", "KGear.h"), encoding="utf-8") as f:
        txt = f.read()
    body = txt[txt.index("struct GearTuning {"):]
    return {k: float(v) for k, v in re.findall(r"^\s*float (\w+) = ([-0-9.]+)f;", body[:body.index("};")], re.M)}


def table_sets(table, margin):
    """The --set entries of a table: the switches, the margin and every row that is not at its default."""
    d = defaults()
    return list(SWITCHES) + ["gear.swapMargin=%g" % margin] + ["gear.%s=%s" % (r, num(table[r])) for r in COLUMNS if r in table and num(table[r]) != num(d[r])]


def num(v):
    return "%.4g" % v


# ── the fit ──────────────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
def solve(A, B):
    """X of A X = B (lists), or the index of the first column that the others explain (no answer for it)."""
    n = len(A)
    M = [list(A[i]) + list(B[i]) for i in range(n)]
    for c in range(n):
        p = max(range(c, n), key=lambda r: abs(M[r][c]))
        if abs(M[p][c]) < 1e-8:
            return c
        M[c], M[p] = M[p], M[c]
        for r in range(n):
            if r != c and M[r][c]:
                f = M[r][c] / M[c][c]
                for k in range(c, len(M[r])):
                    M[r][k] -= f * M[c][k]
    return [[M[i][n + j] / M[i][i] for j in range(len(B[0]))] for i in range(n)]


def fit(clusters):
    """The slopes of J on the columns. clusters: lists of (columns, J), one list per (pass, world, cell, band, seed): the arms of ONE set of fights, compared only with each
    other. The error is taken over whole clusters, so arms that share their fights do not count as independent.
    -> {"rows": {column: {"b", "se", "t", "spread"}}, "blind": {column: why}, "n": clusters, "arms": rows}"""
    clusters = [c for c in clusters if len(c) > 1]
    dem = []
    for c in clusters:
        n = len(c)
        mx = [sum(x[k] for x, _ in c) / n for k in range(len(COLUMNS))]
        my = sum(y for _, y in c) / n
        dem.append([([x[k] - mx[k] for k in range(len(COLUMNS))], y - my) for x, y in c])
    N = sum(len(c) for c in dem)
    out = {"rows": {}, "blind": {}, "n": len(dem), "arms": N}
    if not N:
        return out
    var = [sum(x[k] ** 2 for c in dem for x, _ in c) / N for k in range(len(COLUMNS))]
    use = [k for k in range(len(COLUMNS)) if var[k] > 1e-12]
    for k in range(len(COLUMNS)):
        if k not in use:
            out["blind"][COLUMNS[k]] = "no measured piece moves it"
    sd = [math.sqrt(v) if v > 1e-12 else 1.0 for v in var]
    while use:
        XtX = [[sum(x[i] * x[j] for c in dem for x, _ in c) / (sd[i] * sd[j] * N) for j in use] for i in use]
        inv = solve(XtX, [[1.0 if i == j else 0.0 for j in range(len(use))] for i in range(len(use))])
        if isinstance(inv, int):
            out["blind"][COLUMNS[use.pop(inv)]] = "always together with another effect: the two cannot be told apart"
            continue
        break
    if not use:
        return out
    Xty = [sum(x[i] * y for c in dem for x, y in c) / (sd[i] * N) for i in use]
    b = [sum(inv[i][j] * Xty[j] for j in range(len(use))) for i in range(len(use))]
    meat = [[0.0] * len(use) for _ in use]
    for c in dem:
        s = [0.0] * len(use)
        for x, y in c:
            e = y - sum(b[i] * x[k] / sd[k] for i, k in enumerate(use))
            for i, k in enumerate(use):
                s[i] += x[k] / sd[k] * e
        for i in range(len(use)):
            for j in range(len(use)):
                meat[i][j] += s[i] * s[j]
    G = len(dem)
    for i, k in enumerate(use):
        v = sum(inv[i][p] * meat[p][q] * inv[q][i] for p in range(len(use)) for q in range(len(use))) / N / N * (G / (G - 1.0) if G > 1 else 0.0)
        se = math.sqrt(max(v, 0.0)) / sd[k]
        out["rows"][COLUMNS[k]] = {"b": b[i] / sd[k], "se": se, "t": b[i] / sd[k] / se if se > 0 else 0.0, "spread": sd[k]}
    return out


def verdicts(f, per_cell, held=None):
    """{row: (word, why)}: signal, or why the row stays at its default. held: rows the blocking models disagree on."""
    out = {}
    for r in RANGES:
        g = f["rows"].get(r)
        if g is None:
            out[r] = ("no signal", f["blind"].get(r, "not measured"))
            continue
        said = "%+.3g J a unit, error %.2g (%.1f errors)" % (g["b"], g["se"], g["t"])
        signs = {c: p["rows"][r]["t"] for c, p in per_cell.items() if r in p["rows"] and abs(p["rows"][r]["t"]) > SIGNAL_Z}
        if g["t"] < -SIGNAL_Z:
            out[r] = ("held", "measured as harmful, %s: a value below 0 is no weight, look at it" % said)
        elif min(signs.values(), default=0) < 0 < max(signs.values(), default=0):
            out[r] = ("held", "helps one follower and harms another beyond noise (%s): one table cannot say both" % ", ".join("%s %+.1f errors" % kv for kv in sorted(signs.items())))
        elif g["t"] <= SIGNAL_Z:
            out[r] = ("no signal", said)
        elif held and r in held:
            out[r] = ("held", held[r])
        else:
            out[r] = ("signal", said)
    return out


def make_table(f, v, clusters):
    """The fitted table: J's slopes brought to the judge's units by ONE factor, so that over the measured outfits the fitted rows spread his worths as widely as their defaults
    do. THE RATIOS BETWEEN THE FITTED ROWS ARE THE RESULT, so no row is ever cut at an end of its range alone: the factor is lowered for all of them until the largest fits. A row
    that is then below its lower end has no value that keeps its ratio, so it is held at its default and named.
    -> (table, scale {"wanted", "used", "why"}, held {row: why})"""
    d = defaults()
    sig = [r for r in RANGES if v[r][0] == "signal"]
    table, scale, held = {r: d[r] for r in RANGES}, None, {}
    if not sig:
        return table, scale, held
    idx = {r: COLUMNS.index(r) for r in sig}
    was = now = 0.0
    for c in clusters:
        for kind in (0, 1):
            w = [sum((d[r] if kind == 0 else f["rows"][r]["b"]) * x[idx[r]] for r in sig) for x, _ in c]
            m = sum(w) / len(w)
            s = sum((q - m) ** 2 for q in w)
            if kind == 0:
                was += s
            else:
                now += s
    want = math.sqrt(was / now) if now > 0 else 1.0
    top = min(sig, key=lambda r: RANGES[r][1] / f["rows"][r]["b"])   # a signal's slope is above 0 (verdicts)
    k = min(want, RANGES[top][1] / f["rows"][top]["b"])
    scale = {"wanted": float(num(want)), "used": float(num(k)), "why": "" if k == want else "%s would be %s and its range ends at %g, so every fitted row is lowered by the same factor (%.3g)" % (
        top, num(want * f["rows"][top]["b"]), RANGES[top][1], k / want)}
    for r in sig:
        x, (lo, hi) = f["rows"][r]["b"] * k, RANGES[r]
        if x < lo * (1 - 1e-9):
            held[r] = "its ratio to %s asks for %s and its range starts at %g: no value in its range says what was measured" % (top, num(x), lo)
        else:
            table[r] = float(num(min(x, hi)))
    return table, scale, held


def blocking_holds(main, variants, v):
    """MFO-B1122: {row: why} for every stamina or armor row with a signal whose sign, or whose place against another such row or health, one blocking model turns around.
    Read on the same arms: `main` is the shipped model's fit of exactly the arms the variants played."""
    size = lambda f, r: (f["rows"][r]["b"] * main["rows"][r]["spread"], f["rows"][r]["se"] * main["rows"][r]["spread"])
    held = {}
    for r in GUARD_ROWS:
        if v.get(r, ("",))[0] != "signal" or r not in main["rows"]:
            continue
        why = []
        for name, f in variants.items():
            if r not in f["rows"]:
                why.append("%s: not measured there" % name)
                continue
            a, ase = size(f, r)
            if a <= 0:
                why.append("%s: its sign turns (%+.2g J, error %.2g)" % (name, a, ase))
            for o in GUARD_ROWS + ("unitHealth",):
                if o == r or v.get(o, ("",))[0] != "signal" or o not in main["rows"] or o not in f["rows"]:
                    continue
                m, mo, b, bo = size(main, r), size(main, o), size(f, r), size(f, o)
                d0, d1 = m[0] - mo[0], b[0] - bo[0]
                if d0 * d1 < 0 and abs(d0) > math.hypot(m[1], mo[1]) and abs(d1) > math.hypot(b[1], bo[1]):
                    why.append("%s: its order against %s turns (%+.2g to %+.2g J)" % (name, o, d0, d1))
        if why:
            held[r] = "depends on the blocking model (MFO-B1122): " + "; ".join(why)
    return held


# ── the arms ─────────────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
def run_sets(table=None, margin=None, swap=None, offer=None, band=None, extra=()):
    """The `sets` string of one arm. table None = the shipped judge. swap {slot: id or None}, offer {slot: [ids]}."""
    out = [] if table is None else table_sets(table, margin)
    out += ["gearrun.facts=1"] + (["gearrun.levels=%d:%d" % band] if band else []) + list(extra)
    out += ["gearrun.offer.%s=%s" % (s, "|".join(offer[s])) for s in SLOTS if offer and offer.get(s)]
    out += ["gearrun.swap.%s=%s" % (s, swap[s] or "none") for s in SLOTS if swap and s in swap]
    return ",".join(out)


def read_list(text):
    """--gear-list: [{cell, slot, level, parts, rating, x, id}]. Refuses a simulator whose columns are not this file's."""
    cols = re.search(r"^GEARCOLS (.*)$", text, re.M)
    if not cols or tuple(cols.group(1).split()) != COLUMNS:
        raise RuntimeError("--gear-list: the simulator's columns are not gear_round.py COLUMNS: %s" % (cols.group(1) if cols else "none"))
    out = []
    for line in text.splitlines():
        if line.startswith("GEARPIECE\t"):
            _, cell, slot, level, parts, rating, x, pid = line.split("\t")
            out.append({"cell": cell, "slot": slot, "level": int(level), "parts": int(parts), "rating": float(rating), "x": [float(q) for q in x.split()], "id": pid})
    return out


def choose(pieces, band, most):
    """The pieces measured in one cell and band: {slot: [piece]}. Every follower of the band may wear them; two pieces that read the same to the judge count once; first the
    strongest of each effect, then pieces spread over what is left, so a slope rests on more than its largest value."""
    d = defaults()
    d["harmful"] = 1.0
    out = {}
    for s in SLOTS:
        seen, ps = set(), []
        for p in sorted((p for p in pieces if p["slot"] == s and p["level"] <= band[0]), key=lambda p: p["id"]):
            key = (p["parts"],) + tuple(num(x) for x in p["x"])
            if any(abs(x) > 1e-9 for x in p["x"]) and key not in seen and not re.search(r"[,|\t]", p["id"]):
                seen.add(key)
                ps.append(p)
        pick = []
        for k in range(len(COLUMNS)):
            by = sorted((p for p in ps if abs(p["x"][k]) > 1e-9), key=lambda p: (-abs(p["x"][k]), p["id"]))
            if by and not any(q in pick for q in by[:1]):
                pick.append(by[0])
        # the effects that fewest pieces have come first when there are more effects than places
        rare = {id(p): min(sum(1 for q in ps if abs(q["x"][k]) > 1e-9) for k in range(len(COLUMNS)) if abs(p["x"][k]) > 1e-9) for p in pick}
        pick = sorted(pick, key=lambda p: (rare[id(p)], p["id"]))[:most]
        rest = sorted((p for p in ps if p not in pick), key=lambda p: (sum(x * d[c] for x, c in zip(p["x"], COLUMNS)), p["id"]))
        n = most - len(pick)
        if n > 0 and rest:
            pick += [rest[int(round((i + 0.5) * len(rest) / n - 0.5))] for i in range(n)] if len(rest) > n else rest
        if pick:
            out[s] = pick
    return out


def best_outfit(gain, chosen):
    """THE OUTFIT ORACLE: the best measured piece a slot, no two on one body part. gain: {slot: {id or None: J over his own outfit}}. -> {slot: id or None}"""
    slots = [s for s in SLOTS if s in chosen]
    parts = {(s, p["id"]): p["parts"] for s in slots for p in chosen[s]}
    opts = [sorted(gain[s].items(), key=lambda kv: (-kv[1], kv[0] or "")) for s in slots]
    ahead = [0.0] * (len(slots) + 1)
    for i in range(len(slots) - 1, -1, -1):
        ahead[i] = ahead[i + 1] + opts[i][0][1]
    best = [None, None]

    def go(i, taken, total, picks):
        if best[0] is not None and total + ahead[i] <= best[0]:
            return
        if i == len(slots):
            best[0], best[1] = total, dict(picks)
            return
        for pid, g in opts[i]:
            p = parts.get((slots[i], pid), 0)
            if p & taken:
                continue
            picks[slots[i]] = pid
            go(i + 1, taken | p, total + g, picks)
            del picks[slots[i]]
    go(0, 0, 0.0, {})
    return best[1] or {}


def steadied(gain, said):
    """THE BEST OF MANY NOISY NUMBERS IS MOSTLY LUCK (the pilot: an outfit of the highest measured means lost to both judges on the melee by 2 J). Each measured gain is drawn towards
    what the fit says of the piece, by as much as the measurement is noise and not the piece's own: the average miss of the fit beyond the errors is what pieces hold that no column
    says. gain: {slot: {id: (mean, error)}}; said: {slot: {id: the fit's gain}}. -> {slot: {id: J}}"""
    miss = [(m - said[s][p]) ** 2 - se * se for s, opts in gain.items() for p, (m, se) in opts.items()]
    own = max(0.0, sum(miss) / len(miss)) if miss else 0.0
    return {s: {p: said[s][p] + (m - said[s][p]) * (own / (own + se * se) if own + se * se > 0 else 1.0) for p, (m, se) in opts.items()} for s, opts in gain.items()}


def fewer(chosen, k, key):
    """k of the measured pieces a slot, by a draw that is the same everywhere and nested: what a follower who came across fewer would choose from."""
    return {s: sorted(ps, key=lambda p: hashlib.sha256(("%s|%s|%s" % (key, s, p["id"])).encode()).hexdigest())[:k] for s, ps in chosen.items()}


# ── the cost, said before anything runs ──────────────────────────────────────────────────────────────────────────────────────────────────
# CPU seconds of one seed (48 fights), of a classless cell and of a class cell (the evoker alone costs 4 to 5), MEASURED 2026-12-23 on this machine with 13 runs side by side.
# Tuxborn was not measured: LoreRim's.
SEED_CPU = {"LoreRim": (0.31, 0.80), "Tuxborn": (0.31, 0.80), "Vanilla": (0.21, 0.91), "builtin": (0.19, 0.69)}
# CPU hours of the round's other stages at 15 cells and four worlds (estimate_lines). prep: two seeds of the potion table timed, times its seeds. worth: the 70000 fresh seed runs of
# the round of 2026-11-25 at today's cost of a seed. joint: nearly all of it is the oracle gate, 720 oracle runs, one of each cell and world timed.
OTHER_HOURS = {"prep": 18.0, "worth": 25.0, "joint": 80.0}
SLOTS_WORN = 6                                        # no classless cell carries a shield


def plan(T):
    """The seed runs of the stage: [(step, {world: classless seed runs}, {world: class seed runs})], the most it can come to (two passes, every slot full)."""
    z = SIZES[bool(T.A.smoke)]
    worlds, others = lists_of(T), max(0, len(T.cells()) - len(CELLS))
    base = len(CELLS) * z["bands"]
    arms = SLOTS_WORN * (z["pieces"] + 1) + 1
    each = lambda n: {w: n for w in worlds}
    out = []
    for p in range(z["passes"]):
        out += [("marginal %d" % (p + 1), each(base * arms * z["seeds"]), {})]
        if p == 0:
            out += [("blocking", each(int(base * 2 / 3.0 * arms * z["seeds"] * len(BLOCKING))), {})]
        out += [("regret %d" % (p + 1), each(base * 4 * z["regret"]), {})]
    out += [("reports", each(base * 9 * z["report"] + len(CELLS) * 8 * z["report"]), {})]
    cfg = len(T.CONFIGS)
    out += [("gate", each(len(CELLS) * (2 * cfg + 1) * z["gate_own"]), each(others * 2 * cfg * z["gate"]))]
    return out


def lists_of(T):
    return [w for w in (T.A.worlds if isinstance(T.A.worlds, list) else T.A.worlds.split(",")) if w != "builtin"]


def estimate_lines(T, stages):
    """What the round costs, per stage and in all, at 12 cores (75 percent) and at 7 (45 percent). Printed before the first fight."""
    out, total = [], 0.0
    for s in stages:
        if s == "gear":
            steps = [(n, sum(k * SEED_CPU.get(w, SEED_CPU["LoreRim"])[i] for i, d in enumerate((a, b)) for w, k in d.items())) for n, a, b in plan(T)]
            h = sum(c for _, c in steps) / 3600.0
            out.append("ESTIMATE gear %.1f CPU hours: %s" % (h, ", ".join("%s %.1f" % (n, c / 3600.0) for n, c in steps)))
        elif s in OTHER_HOURS and not T.A.smoke:
            h = OTHER_HOURS[s]
            out.append("ESTIMATE %s %.1f CPU hours (from timed samples)" % (s, h))
        else:
            continue
        out[-1] += "; %.1f h on 12 cores, %.1f h on 7" % (h / 12.0, h / 7.0)
        total += h
    if out:
        out.append("ESTIMATE total %.1f h on 12 cores (75%%), %.1f h on 7 (45%%)%s" % (total / 12.0, total / 7.0, "" if T.A.smoke else "; about: the oracle runs of the joint differ a lot from fight to fight"))
    return out


def check(a):
    """What the stage needs, said before any work."""
    worlds = [w for w in (a.worlds if isinstance(a.worlds, list) else a.worlds.split(",")) if w != "builtin"]
    if a.ship == "legacy":
        raise SystemExit("--stages has gear, which needs --ship game: in legacy nobody is dressed; refused before any work")
    if not worlds:
        raise SystemExit("--stages has gear, which needs a list among --worlds: the built-in world has no gear; refused before any work")
    if "--utility team" not in (a.sim_flags or ""):
        raise SystemExit("--stages has gear, which needs --utility team (--followup sets it): its gate reads the party rows; refused before any work")


# ── the stage ────────────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
class Progress:
    """`gear  <step>  <done>/<planned> seed runs, <n>% of the stage, about <m> min left` after every batch. The time left is the work left at the pace of the middle batch, so a
    pause (which stretches one batch) does not move it."""

    def __init__(self, T, planned):
        self.T, self.planned, self.done, self.pace = T, max(1, planned), 0, []

    def run(self, step, reqs, facts=True):
        """facts: the arms carry gearrun.facts (run_sets), so their rows hold the columns behind the six numbers."""
        T, out = self.T, []
        size = max(24, 4 * T.A.jobs)
        for i in range(0, len(reqs), size):
            batch = reqs[i:i + size]
            t0, cached0 = T.time.time(), T.SUMMARY.get("cache_stats", {}).get("gear", {}).get("from_cache", 0)
            got = T.jmany(batch)
            for r, rows in zip(batch, got):   # before anything reads them: a row the store holds damaged is named, so it can be taken out and played again
                want = 6 + (len(COLUMNS) + 1 if facts else 0)
                bad = [j for j, row in enumerate(rows) if len(row) != want]
                if bad:
                    key, seed = T.row_of(r, bad[0])
                    raise RuntimeError("a result row of the gear stage holds %d numbers, not %d: it is damaged in the store, or the simulator did not answer --gear-facts or --utility team. Seed %d of the key %s "
                                       "(%d such row(s) of this key). Take it out (store.py del_row) and run the same command: only that row is played again" % (len(rows[bad[0]]), want, seed, key, len(bad)))
            out += got
            n = sum(len(rows) for rows in out[i:])
            fresh = n - (T.SUMMARY.get("cache_stats", {}).get("gear", {}).get("from_cache", 0) - cached0)
            self.done += n
            self.planned = max(self.planned, self.done)
            if fresh * 2 >= n:
                self.pace.append((T.time.time() - t0) / fresh)
            left = sorted(self.pace)[len(self.pace) // 2] * (self.planned - self.done) / 60.0 if self.pace else None
            T.log("gear  %s  %d/%d seed runs, %d%% of the stage, %s" % (step, self.done, self.planned, 100 * self.done // self.planned, "about %.0f min left" % left if left is not None else "all from the store so far"))
        return out

    def skip(self, n):
        self.planned = max(self.done, self.planned - n)


def facts_of(row):
    """(columns, dry share) of a seed's row, behind its six numbers (tune_driver.run_chunk)."""
    x = row[6:]
    if len(x) != len(COLUMNS) + 1:
        raise RuntimeError("a gear arm's row holds %d facts, not %d: the simulator did not answer --gear-facts" % (len(x), len(COLUMNS) + 1))
    return x[1:], x[0]


def mean_se(T, parts):
    """(mean, error) of independent paired lists, each weighted alike."""
    ms = [T.mse(p) for p in parts if p]
    n = max(1, len(ms))
    return sum(m for m, _ in ms) / n, math.sqrt(sum(s * s for _, s in ms)) / n


def pair(a, b):
    return [y[0] - x[0] for x, y in zip(a, b)]


def columns_of(rows):
    """The mean columns of an arm's seeds."""
    return [sum(q) / len(rows) for q in zip(*[facts_of(r)[0] for r in rows])]


def taken_off(base, empty, slot, rows, x, meets):
    """What a piece took off his OTHER slots, in columns (a hood where he wore a hooded robe is two swaps in one arm). What he wears there is a mix over the fights and only some of
    it goes, so it is counted column by column: what the arm is short of (the slot emptied, plus the piece, less what he had), never more than the other slots gave him of it (the
    kit's own cap makes an arm short too). The fit prices it and it is given back (Round.settle), so the loss of the robe is never charged to the hood; the outfit oracle pays it
    where it belongs, in the body slot, which it can then only fill with a piece the hood leaves alone.
    base: his own outfit's rows; empty: {slot: rows of that slot emptied}; x: the piece's columns; meets: the slots whose pieces can lie on its body parts."""
    mb, out = columns_of(base), [0.0] * len(COLUMNS)
    others = [columns_of(empty[t]) for t in meets if t != slot and t in empty]
    if not others:
        return out
    for k, (e, p, g) in enumerate(zip(columns_of(empty[slot]), x, columns_of(rows))):
        gave = sum(mb[k] - o[k] for o in others)
        out[k] = min(max(e + p - g, 0.0), gave) if gave > 0 else max(min(e + p - g, 0.0), gave)
    return out


class Round:
    def __init__(self, T):
        self.T, self.z = T, SIZES[bool(T.A.smoke)]
        self.worlds, self.bands, self.cfg = lists_of(T), BANDS[:self.z["bands"]], T.TR()
        self.where = [(w, c, b) for w in self.worlds for c in CELLS for b in self.bands]
        self.bar = Progress(T, sum(sum(a.values()) + sum(b.values()) for _, a, b in plan(T)))
        self.st = T.SUMMARY["stages"]["gear"] = {"kept": [], "complete": False, "cells": list(CELLS), "default_is": "the mean of the three cells: one table dresses every follower", "worlds": self.worlds,
                                                 "bands": ["%d-%d" % b for b in self.bands], "sizes": dict(self.z), "fixed": dict(FIXED), "passes": []}
        self.chosen, self.cover, self.clusters, self.arms, self.gain, self.said = {}, {}, {}, {}, {}, {}

    def seeds(self, use, n=None, skip=0):
        s = SEED0[use] + skip
        return range(s, s + (n or self.z[use]))

    def req(self, where, sets, seeds, binary=None, cfg=None):
        return self.T.req(where[0], where[1], cfg or self.cfg, [], seeds, sets=sets or None, binary=binary)

    def pieces(self):
        T = self.T
        for w in self.worlds:
            for b in self.bands:
                cmd = [T.A.bin, "--no-json", "--gear-list", ",".join(CELLS), "--levels", "%d:%d" % b] + T.world_args(w) + T.CONFIGS[self.cfg]
                ps = read_list(T.text_run("gearlist:%s:%d:%d:%s" % ((",".join(CELLS),) + b + (self.cfg,)), cmd, w, check=read_list))
                for c in CELLS:
                    self.cover[(w, c, b)] = {s: functools.reduce(int.__or__, [p["parts"] for p in ps if p["cell"] == c and p["slot"] == s], 0) for s in SLOTS}
                    self.chosen[(w, c, b)] = choose([p for p in ps if p["cell"] == c], b, self.z["pieces"])
        n = sum(len(ps) for ch in self.chosen.values() for ps in ch.values())
        full = len(self.where) * SLOTS_WORN * self.z["pieces"]
        self.bar.skip(int((full - n) * self.z["seeds"] * (self.z["passes"] + len(BLOCKING) * 2 / 3.0)))
        T.log("gear  %d pieces to measure in %d places (3 followers x %d level bands x %s)" % (n, len(self.where), len(self.bands), ", ".join(self.worlds)))
        self.st["measured"] = {"%s/%s/%d-%d" % (w, c, b[0], b[1]): {s: [p["id"] for p in ps] for s, ps in ch.items()} for (w, c, b), ch in self.chosen.items()}

    def marginal(self, step, table, margin, seeds, extra=(), only=None):
        """The arms of every place: his own outfit, each slot emptied, each piece. only(place, piece or None) picks a part of them. -> {place: [(slot, id, rows)]}"""
        arms, reqs = [], []
        for at in self.where:
            if only and not only(at, None):
                continue
            todo = [(None, None)] + [(s, None) for s in self.chosen[at]] + [(s, p["id"]) for s, ps in self.chosen[at].items() for p in ps if not only or only(at, p)]
            for s, pid in todo:
                arms.append((at, s, pid))
                reqs.append(self.req(at, run_sets(table, margin, swap={s: pid} if s else None, band=at[2], extra=extra), seeds))
        out = {}
        for (at, s, pid), rows in zip(arms, self.bar.run(step, reqs)):
            out.setdefault(at, []).append((s, pid, rows))
        return out

    @staticmethod
    def as_clusters(got, tag=0):
        """{(tag, place, seed index): [(columns, J)]}"""
        out = {}
        for at, arms in got.items():
            for i in range(len(arms[0][2])):
                out[(tag, at, i)] = [(facts_of(rows[i])[0], rows[i][0]) for _, _, rows in arms]
        return out

    def note_gain(self, got):
        """What each arm did over his own outfit, kept for settle: {place: {slot: {id or None: [(paired J, the columns that moved, the columns of other slots it took off)]}}}, a pass each"""
        for at, arms in got.items():
            base, empty = arms[0][2], {s: rows for s, pid, rows in arms[1:] if pid is None}
            by, mb = {(s, p["id"]): p for s, ps in self.chosen[at].items() for p in ps}, columns_of(base)
            for s, pid, rows in arms[1:]:
                p = by.get((s, pid))
                off = taken_off(base, empty, s, rows, p["x"], [t for t, m in self.cover[at].items() if m & p["parts"]]) if p else [0.0] * len(COLUMNS)
                self.arms.setdefault(at, {}).setdefault(s, {}).setdefault(pid, []).append((pair(base, rows), [g - q for g, q in zip(columns_of(rows), mb)], off))

    def settle(self, f):
        """The arms of every pass so far, priced by the fit. gain: J over his own outfit, with what the piece took off his other slots given back; said: the fit's own answer, from
        the columns the arm really moved (the piece's listed armor is far more than he gets of it under the armor cap)."""
        b = [f["rows"].get(c, {"b": 0.0})["b"] for c in COLUMNS]
        j = lambda x: sum(p * q for p, q in zip(b, x))
        for at, slots in self.arms.items():
            self.gain[at] = {s: {pid: [d + j(off) for ds, _, off in ps for d in ds] for pid, ps in opts.items()} for s, opts in slots.items()}
            self.said[at] = {s: {pid: sum(j(moved) + j(off) for _, moved, off in ps) / len(ps) for pid, ps in opts.items()} for s, opts in slots.items()}
            for s, opts in slots.items():
                for pid, ps in opts.items():
                    off = [sum(q) / len(ps) for q in zip(*[o for _, _, o in ps])]
                    if any(abs(q) > 1e-6 for q in off):
                        self.st.setdefault("takes_off_too", {})["%s/%s/%d-%d %s %s" % (at[:2] + at[2] + (s, pid))] = dict({c: float(num(q)) for c, q in zip(COLUMNS, off) if abs(q) > 1e-6}, J=round(j(off), 3))

    def oracle(self, at, chosen):
        g = steadied({s: {pid: self.T.mse(d) for pid, d in opts.items()} for s, opts in self.gain[at].items()}, self.said[at])
        return best_outfit({s: {pid: v for pid, v in g[s].items() if pid is None or any(p["id"] == pid for p in chosen[s])} for s in chosen}, chosen)

    def margin(self, table):
        """The smallest margin with no flip in any cell and world. -> (margin, {margin: flips})"""
        T, flips = self.T, {}
        for w in self.worlds:
            cmd = [T.A.bin, "--no-json", "--gear-flip", ",".join(CELLS)] + T.world_args(w) + T.CONFIGS[self.cfg] + sets_args(",".join(table_sets(table, FLIP_FALLBACK)))
            for m in re.finditer(r"^GEARFLIP \S+ (\S+) (\d+) ", T.text_run("gearflip:%s:%s" % (self.cfg, ",".join(table_sets(table, FLIP_FALLBACK))), cmd, w), re.M):
                flips[float(m.group(1))] = flips.get(float(m.group(1)), 0) + int(m.group(2))
        if not flips:
            raise RuntimeError("--gear-flip printed no GEARFLIP line")
        clean = [m for m in sorted(flips) if not any(flips[q] for q in flips if q >= m)]
        return (clean[0] if clean else FLIP_FALLBACK), {"%g" % m: n for m, n in sorted(flips.items())}

    def regret(self, step, tables, use="regret", k=None):
        """THE MEASURE OF A JUDGE: on seeds no fit and no oracle read, J of the best measured outfit less J of what the judge picks from the same pieces. tables: {name: (table or None,
        margin)}. -> {name: {"regret": [d, se], "cells": {cell: [d, se]}}, ..., "gain": {name: over shipped}}"""
        T, reqs, order = self.T, [], []
        for at in self.where:
            ch = fewer(self.chosen[at], k, "%s|%s|%s" % at) if k else self.chosen[at]
            offer = {s: [p["id"] for p in ps] for s, ps in ch.items()}
            reqs.append(self.req(at, run_sets(offer=offer, swap=self.oracle(at, ch), band=at[2]), self.seeds(use)))
            order.append((at, "oracle"))
            for name, (t, m) in tables.items():
                reqs.append(self.req(at, run_sets(t, m, offer=offer, band=at[2]), self.seeds(use)))
                order.append((at, name))
        got = {}
        for (at, name), rows in zip(order, self.bar.run(step, reqs)):
            got[(at, name)] = rows
        self.last = got
        r3 = lambda v: [round(x, 3) for x in v]
        out = {"seeds": [self.seeds(use)[0], self.seeds(use)[-1]], "judges": {}, "gain_over_shipped": {}}
        for name in tables:
            d = {at: pair(got[(at, name)], got[(at, "oracle")]) for at in self.where}
            out["judges"][name] = {"regret": r3(mean_se(T, d.values())), "cells": {c: r3(mean_se(T, [x for at, x in d.items() if at[1] == c])) for c in CELLS},
                                   "worlds": {w: r3(mean_se(T, [x for at, x in d.items() if at[0] == w])) for w in self.worlds}}
            if name != "shipped":
                g = {at: pair(got[(at, "shipped")], got[(at, name)]) for at in self.where}
                out["gain_over_shipped"][name] = dict({"all": r3(mean_se(T, g.values()))}, **{c: r3(mean_se(T, [x for at, x in g.items() if at[1] == c])) for c in CELLS})
        return out

    def between(self, a, b):
        """(mean, error) of judge b over judge a in the last regret run."""
        return mean_se(self.T, [pair(self.last[(at, a)], self.last[(at, b)]) for at in self.where])

    def fit_pass(self, p, table, margin):
        """One pass around a table's outfits. -> (table, margin, record)"""
        T, z = self.T, self.z
        seeds = self.seeds("marginal", z["seeds"], skip=p * z["seeds"])
        got = self.marginal("marginal %d" % (p + 1), table, margin, seeds)
        self.note_gain(got)
        self.clusters.update(self.as_clusters(got, p))
        every = list(self.clusters.values())
        f = fit(every)
        self.settle(f)
        cells = {c: fit([v for k, v in self.clusters.items() if k[1][1] == c]) for c in CELLS}
        if p == 0:
            self.blocking(got, seeds, table, margin)
        held = blocking_holds(self.block[0], self.block[1], verdicts(f, cells))
        self.st["blocking"]["held"].update(held)
        v = verdicts(f, cells, held)
        for r, why in held.items():
            T.log("gear  HELD at its default: %s, %s" % (r, why))
        new, scale, out = make_table(f, v, every)
        for r, why in out.items():
            v[r] = ("held", why + "; " + v[r][1])
            T.log("gear  HELD at its default: %s, %s" % (r, why))
        if scale and scale["why"]:
            T.log("gear  the common factor is lowered from %g to %g: %s" % (scale["wanted"], scale["used"], scale["why"]))
        rows = {r: {"default": defaults()[r], "fitted": new[r], "verdict": v[r][0], "why": v[r][1], "worth_J": float(num(new[r] / scale["used"])) if scale else None,
                    "slope": [float(num(f["rows"][r]["b"])), float(num(f["rows"][r]["se"]))] if r in f["rows"] else None,
                    "cells": {c: [float(num(g["rows"][r]["b"])), float(num(g["rows"][r]["se"]))] for c, g in cells.items() if r in g["rows"]}} for r in RANGES}
        for r in RANGES:
            g = f["rows"].get(r)   # the row shape of the shared stages (the tuner's SHARED_ROW_RE): old -> new  train [slope, error]  verdict
            T.log("gear  pass %d  %-20s %-6g -> %-6g train %s  %s: %s" % (p + 1, r, rows[r]["default"], rows[r]["fitted"], "[%+.5f, %.5f]" % (g["b"], g["se"]) if g else "None",
                                                                          {"signal": "ACCEPTED"}.get(rows[r]["verdict"], rows[r]["verdict"]), rows[r]["why"]))
        return new, rows, {"pass": p + 1, "arms": f["arms"], "clusters": f["n"], "rows": rows, "scale": scale}

    def blocking(self, got, seeds, table, margin):
        """MFO-B1122: every stamina and armor row again under the other blocking models, on the first pass's arms. Only where armor is worn, and only the pieces that carry stamina or
        armor (with his own outfit and the emptied slots). Played whatever the first pass shows: a row may get its signal from the second."""
        armored = {at for at in self.where if any(p["x"][COLUMNS.index("armorWeight")] > 0 for ps in self.chosen[at].values() for p in ps)}
        idx = [COLUMNS.index(r) for r in GUARD_ROWS]
        only = lambda at, p: at in armored and (p is None or any(abs(p["x"][k]) > 1e-9 for k in idx))
        ids = {(at, s, p["id"]) for at in armored for s, ps in self.chosen[at].items() for p in ps if only(at, p)}
        same = fit(list(self.as_clusters({at: [a for a in arms if a[1] is None or (at, a[0], a[1]) in ids] for at, arms in got.items() if at in armored}).values()))
        fits = {name: fit(list(self.as_clusters(self.marginal("blocking %s" % name, table, margin, seeds, extra=extra, only=only)).values())) for name, extra in BLOCKING.items()}
        self.block = (same, fits)
        slope = lambda f, r: [float(num(f["rows"][r]["b"])), float(num(f["rows"][r]["se"]))]
        self.st["blocking"] = {"models": {n: list(x) for n, x in BLOCKING.items()}, "asked": list(GUARD_ROWS), "held": {}, "shield": "no classless cell carries a shield, so its worth is not measured here",
                               "slopes": {r: {name: slope(f, r) for name, f in [("shipped", same)] + list(fits.items()) if r in f["rows"]} for r in GUARD_ROWS}}

    def reports(self, tables):
        """Never a gate. Regret with fewer pieces to choose from; his joining level; the whole party by the table; the mages' dry time."""
        T, st = self.T, self.st
        st["regret_by_k"] = {str(k): self.regret("regret at %d pieces a slot" % k, {n: tables[n] for n in ("shipped", "fitted")}, use="report", k=k) for k in (2, 4, 8)}
        fit_t, m = tables["fitted"]
        arms = {"shipped": run_sets(), "default weights": run_sets(*tables["default weights"]), "fitted": run_sets(fit_t, m), "whole party by the fitted table": run_sets(fit_t, m, extra=("gearrun.party=same",))}
        for j in (10, 25):
            arms["shipped, joined at %d" % j] = run_sets(extra=("gearrun.join=%d" % j,))
            arms["fitted, joined at %d" % j] = run_sets(fit_t, m, extra=("gearrun.join=%d" % j,))
        keys = [(w, c, a) for w in self.worlds for c in CELLS for a in arms]
        got = dict(zip(keys, self.bar.run("joining level, whole party, dry time", [self.req((w, c), arms[a], self.seeds("report")) for w, c, a in keys])))
        r3 = lambda v: [round(x, 3) for x in v]
        over = lambda a, b: dict({"all": r3(mean_se(T, [pair(got[(w, c, a)], got[(w, c, b)]) for w in self.worlds for c in CELLS]))},
                                 **{c: r3(mean_se(T, [pair(got[(w, c, a)], got[(w, c, b)]) for w in self.worlds])) for c in CELLS})
        st["own_offers"] = {"note": "his own chance of 4 pieces a slot at levels 12 to 45, not the measured ones", "fitted over shipped": over("shipped", "fitted"), "fitted over default weights": over("default weights", "fitted")}
        st["join_level"] = {str(j): over("shipped, joined at %d" % j, "fitted, joined at %d" % j) for j in (10, 25)}
        st["whole_party"] = over("shipped", "whole party by the fitted table")
        st["mage_dry"] = {w: {a: round(T.mse([facts_of(r)[1] for r in got[(w, "mage-off", a)]])[0], 2) for a in ("shipped", "default weights", "fitted")} for w in self.worlds}
        T.log("gear  the mage is out of magicka: %s" % "; ".join("%s %.1f%% shipped, %.1f%% fitted" % (w, d["shipped"], d["fitted"]) for w, d in st["mage_dry"].items()))

    def gate(self, table, margin, dflt):
        """THE EXISTING GATE'S RULES ON THE LISTS (the driver's own judge and joint train on the built-in world, where nobody is dressed): held-out places and books, fresh seeds, every
        cell of the round at every configuration, the subject alone changing his table. -> {"ok", "why", ...}"""
        T, z, why = self.T, self.z, []
        fitted, seeds = ",".join(table_sets(table, margin)), lambda c: self.seeds("gate", z["gate_own" if c in CELLS else "gate"])
        hold, names = T.hold_bin(), list(T.CONFIGS)
        keys = [(w, c, g) for w in self.worlds for c in T.cells() for g in names]
        reqs = [self.req(k, s, seeds(k[1]), binary=hold, cfg=k[2]) for k in keys for s in ("", fitted)]
        extra = [(w, c) for w in self.worlds for c in CELLS]
        reqs += [self.req(k, ",".join(table_sets(*dflt)), seeds(k[1]), binary=hold) for k in extra]
        got = self.bar.run("gate", reqs, facts=False)
        a = {k: got[2 * i] for i, k in enumerate(keys)}
        b = {k: got[2 * i + 1] for i, k in enumerate(keys)}
        d0 = dict(zip(extra, got[2 * len(keys):]))
        per = {(c, g): [x for w in self.worlds for x in pair(a[(w, c, g)], b[(w, c, g)])] for c in T.cells() for g in names}
        cells = {k: T.mse(v) for k, v in per.items()}
        worlds = {(c, w): T.mse([sum(x) / len(x) for x in zip(*[pair(a[(w, c, g)], b[(w, c, g)]) for g in names])]) for c in T.cells() for w in self.worlds}
        for fam in (cells, worlds):   # Holm over each family, so many quiet cells do not refuse a good table by chance; the hard band as everywhere
            low = T.holm({k: T.p_rise(-d, se) for k, (d, se) in fam.items()}, T.ORACLE_GATE_ALPHA)
            for k, (d, se) in sorted(fam.items()):
                if (k in low and d < -0.05 * T.U_SCALE) or T.out_of_band(k[0], d, se, 1.0) and T.worse(d, se):
                    why.append("%s worse (%+.2f, error %.2f)" % ("/".join(k), d, se))
        for c in T.cells():
            ra, rb = [x for w in self.worlds for x in a[(w, c, self.cfg)]], [x for w in self.worlds for x in b[(w, c, self.cfg)]]
            for m, (d, se, bad) in T.party_rows([r[:6] for r in ra], [r[:6] for r in rb], many=True).items():
                if bad:
                    why.append("%s: %s rises %+.3f (error %.3f)" % (c, m, d, se))
        mean = {g: mean_se(T, [per[(c, g)] for c in CELLS]) for g in names}
        for g, (d, se) in mean.items():   # a gain at the configuration the round judges by; at the others no loss, as for every accepted value
            if g == self.cfg and not d > 2.0 * se:
                why.append("the three classless followers do not gain beyond noise at %s (%+.2f, error %.2f)" % (g, d, se))
            elif T.worse(d, se):
                why.append("the three classless followers lose at %s (%+.2f, error %.2f)" % (g, d, se))
        over = mean_se(T, [pair(d0[k], b[(k[0], k[1], self.cfg)]) for k in extra])
        if T.worse(*over):
            why.append("worse than the same switches at their default weights (%+.2f, error %.2f)" % over)
        same = [T.req("builtin", c, self.cfg, [], range(1, z["same"] + 1), sets=s) for c in CELLS for s in (None, fitted)]
        rows = self.bar.run("gate, built-in world", same, facts=False)
        moved = [c for i, c in enumerate(CELLS) if [list(r) for r in rows[2 * i]] != [list(r) for r in rows[2 * i + 1]]]
        if moved:
            why.append("the built-in world has no gear and still moved: %s" % ", ".join(moved))
        r3 = lambda v: [round(x, 3) for x in v]
        return {"ok": not why, "why": "; ".join(why), "seeds": [seeds(CELLS[0])[0], seeds(CELLS[0])[-1]], "places": "held out", "cells": {"/".join(k): r3(v) for k, v in cells.items()}, "worlds": {"/".join(k): r3(v) for k, v in worlds.items()},
                "classless": {g: r3(v) for g, v in mean.items()}, "over_default_weights": r3(over), "builtin_same": not moved}


def beats_default(signal, same, over):
    """Does the fitted table go on, or the default weights with the same switches? Only a gain on the regret seeds above its own error is a reason to leave the defaults: the gate
    asks for a gain over the SHIPPED judge, which the switches alone can give, and for "not worse" than the default weights. -> (yes, why not)"""
    if not signal:
        return False, "no effect stands out of the noise"
    if same:
        return False, "%s alone has a signal, and one row has nothing to be compared with, so its value is its default" % signal[0] if len(signal) == 1 else "the fit gives the default values back"
    if over[0] > over[1]:
        return True, ""
    return False, "on the regret seeds the fitted weights change J by %+.2f against the default weights (error %.2f), no gain above the error" % tuple(over)


def stage(T):
    """Stage `gear`. Leaves SUMMARY.stages.gear; .kept (gear.<row>=<v>) is what the potion search and the joint's report dress the subject by, empty when nothing passed."""
    R = Round(T)
    st, d = R.st, defaults()
    R.pieces()
    start = {r: d[r] for r in RANGES}
    dm, flips = R.margin(start)
    st["default_weights"] = {"margin": dm, "flips": flips}
    best = None      # the pass whose verdicts stand, and the table that goes on: its own, or the default weights
    for p in range(R.z["passes"]):
        new, rows, rec = R.fit_pass(p, best["table"] if best else start, best["margin"] if best else dm)
        signal = [r for r in RANGES if rows[r]["verdict"] == "signal"]
        nm, flips = R.margin(new)
        tables = {"shipped": (None, None), "default weights": (start, dm), "fitted": (new, nm)}
        if best and best["fitted"]:
            tables["fitted before"] = (best["table"], best["margin"])
        rec.update({"margin": nm, "flips": flips, "signal": signal, "regret": R.regret("regret %d" % (p + 1), tables)})
        st["passes"].append(rec)
        g = rec["regret"]["judges"]
        T.log("gear  pass %d  regret: %s" % (p + 1, "; ".join("%s %.2f (error %.2f)" % ((n,) + tuple(x["regret"])) for n, x in g.items())))
        over = R.between("default weights", "fitted")
        beats, why = beats_default(signal, new == start, over)
        rec["kept"], rec["goes_on"] = True, "fitted" if beats else "default weights"
        if best and best["fitted"]:
            gain, se = R.between("fitted before", "fitted")
            rec["over_the_pass_before"] = [round(gain, 3), round(se, 3)]
            if not gain > se:
                T.log("gear  pass %d changes the regret by %+.2f (error %.2f): not more than its own error, the table of pass %d stands" % (p + 1, -gain, se, p))
                rec["kept"] = False
            elif not beats:
                T.log("gear  pass %d: %s; the table of pass %d stands" % (p + 1, why, p))
                rec["kept"] = False
        elif best and best["signal"] and not signal:   # nothing new to say: the verdicts of the pass before stand. A pass before WITHOUT a signal never stands in this one's way
            rec["kept"] = False
        if rec["kept"]:
            best = {"table": new if beats else start, "margin": nm if beats else dm, "rows": rows, "signal": signal, "over": over, "fitted": beats, "why": why, "scale": rec["scale"]}
            if signal and not beats:
                T.log("gear  pass %d  THE DEFAULT WEIGHTS GO ON, not the fitted ones: %s" % (p + 1, why))
        T.save_summary()
    R.bar.skip(R.bar.planned - R.bar.done - sum(sum(a.values()) + sum(b.values()) for s, a, b in plan(T) if s in ("reports", "gate")))
    st.update({"rows": best["rows"], "margin": best["margin"], "signal": best["signal"], "held": {r: x["why"] for r, x in best["rows"].items() if x["verdict"] == "held"},
               "no_signal": {r: x["why"] for r, x in best["rows"].items() if x["verdict"] == "no signal"}, "over_default_weights": [round(x, 3) for x in best["over"]],
               "goes_on": "fitted" if best["fitted"] else "default weights", "why_default": "" if best["fitted"] else best["why"], "scale": best["scale"]})
    force = bool(T.A.smoke)   # a smoke round walks every later road with the table it has; its numbers are not results and never ship
    if not best["signal"] and not force:
        st["verdict"], st["complete"] = "NOTHING SHIPS: no effect stands out of the noise on these seeds", True
    else:
        R.reports({"shipped": (None, None), "default weights": (start, dm), "fitted": (best["table"], best["margin"])})
        st["gate"] = R.gate(best["table"], best["margin"], (start, dm))
        if st["gate"]["ok"] or force:
            st["kept"] = table_sets(best["table"], best["margin"])
        st["verdict"], st["complete"] = ("PASS" if st["gate"]["ok"] else "NOTHING SHIPS: " + st["gate"]["why"]) + ("" if best["fitted"] else "; the table is the DEFAULT WEIGHTS with the ruled switches: " + best["why"]) + (
            " (SMOKE: carried on whatever the gate says)" if force else ""), True
    write_file(T, st["kept"])
    T.save_summary()
    T.log("gear  %s" % st["verdict"])


# ── the file ─────────────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
def file_text(kept, name):
    return "\n".join(["# MFO IAUS gear table, found by the round %s (tools/iaus_sim/gear_round.py)." % name, "# One entry per line, '#' starts a comment. The rows are native/iaus/kernel/KGear.h GearTuning's.",
                      "# " + NOT_SHIPPED, ""] + list(kept) + [""])


def read_file(lt, path):
    """The entries of a gear.txt by the loader's text rules (live/table.py _line_entries). A row the kernel does not have is an error."""
    d, out = defaults(), []
    with open(path, encoding="utf-8") as f:
        for n, raw in enumerate(f, 1):
            for e in lt._line_entries("potions", raw):   # one entry a line, no comma list, as every shared file but shared.txt
                k, _, v = e.partition("=")
                if not k.startswith("gear.") or k[5:] not in d or not math.isfinite(float(v)):
                    raise ValueError("%s line %d: %s is no row of the gear table" % (path, n, e))
                out.append("gear.%s=%s" % (k[5:], num(float(v))))
    return out


def write_file(T, kept):
    """<out>/gear.txt when the stage keeps a table, none otherwise (an earlier start's is taken away). Read back before it counts as written."""
    p = os.path.join(T.A.out, "gear.txt")
    if not kept:
        if os.path.exists(p):
            os.remove(p)
        return None
    with open(p + ".tmp", "w", encoding="utf-8") as f:
        f.write(file_text(kept, os.path.basename(os.path.abspath(T.A.out))))
    got = read_file(T.livetab, p + ".tmp")
    if sorted(got) != sorted("gear.%s=%s" % (k[5:], num(float(v))) for k, v in (x.split("=", 1) for x in kept)):
        raise RuntimeError("gear.txt does not read back as the table the round kept: %s against %s" % (got, kept))
    os.replace(p + ".tmp", p)
    return p


def md(st):
    """The stage's part of summary.md."""
    L = ["## What gear is worth (stage gear)", "", "Verdict: **%s**" % st.get("verdict", "running"), "",
         "Followers without the classes add-on: %s. \"Default\" is their mean. Worlds: %s, levels %s. The table under test dresses the measured follower alone." % (", ".join(st["cells"]), ", ".join(st["worlds"]), ", ".join(st["bands"])), ""]
    if st.get("rows"):
        L += ["| Row | Default | Fitted | Says, J a unit | Measured, J a unit (error) | Verdict | Why |", "|---|---|---|---|---|---|---|"] + ["| %s | %g | %g | %s | %s | %s | %s |" % (
            r, x["default"], x["fitted"], "%.2g" % x["worth_J"] if x.get("worth_J") is not None else "-", "%+.2g (%.2g)" % tuple(x["slope"]) if x["slope"] else "-", x["verdict"], x["why"]) for r, x in st["rows"].items()]
        L += ["", "What goes on: **%s**%s." % (st.get("goes_on", "not recorded"), ": " + st["why_default"] if st.get("why_default") else "")]
        if st.get("scale"):
            L += ["\"Says\" is the row's value over the common factor (%g%s): what the fitted table claims a unit is worth. For a row that kept its default that is a claim nobody measured, compare it with the slope beside it." % (
                st["scale"]["used"], "; wanted %g, lowered because %s" % (st["scale"]["wanted"], st["scale"]["why"]) if st["scale"]["why"] else "")]
        L += ["", "Held by rule: " + "; ".join("%s (%s)" % kv for kv in st["fixed"].items()) + ".", "Swap margin %g: the smallest without a flip." % st["margin"], ""]
    for p in st["passes"]:
        L += ["Pass %d%s: regret (J the best measured outfit is ahead by, on seeds no fit read): %s." % (p["pass"], "" if p.get("kept") else " (not kept)", "; ".join("%s %.2f (error %.2f)" % ((n,) + tuple(x["regret"])) for n, x in p["regret"]["judges"].items()))]
    if st.get("gate"):
        g = st["gate"]
        L += ["", "Gate on held-out places: %s. The three followers: %s; over the same switches at default weights %+.2f (error %.2f)." % ("PASS" if g["ok"] else g["why"], ", ".join("%s %+.2f (error %.2f)" % ((n,) + tuple(v)) for n, v in g["classless"].items()), g["over_default_weights"][0], g["over_default_weights"][1])]
    if st.get("join_level"):
        L += ["", "Not gates: gain when he joined at level 10 %+.2f (error %.2f), at 25 %+.2f (error %.2f); the whole party by the table %+.2f (error %.2f)." % (tuple(st["join_level"]["10"]["all"]) + tuple(st["join_level"]["25"]["all"]) + tuple(st["whole_party"]["all"]))]
        L += ["The mage is out of magicka: " + "; ".join("%s %.1f%% of a fight shipped, %.1f%% fitted" % (w, x["shipped"], x["fitted"]) for w, x in st["mage_dry"].items()) + "."]
    if st["kept"]:
        L += ["", NOT_SHIPPED, "", "```"] + st["kept"] + ["```"]
    return L + [""]
