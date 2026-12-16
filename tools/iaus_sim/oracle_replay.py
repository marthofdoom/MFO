#!/usr/bin/env python3
"""oracle_replay.py -- the proof of the oracle race's cost cuts (iaus-sim-v4.md 15.7). READ-ONLY, host-only.

    sim ... --class-oracle N --oracle-dump dump.jsonl        (the full race; every option is then run on every stream)
    python3 tools/iaus_sim/oracle_replay.py dump.jsonl [more.jsonl]

A stream's seed does not depend on which options stand (Oracle.h OraclePolicy::Serve), so a decision's utilities are one fixed table:
option x stream. A race rule only chooses which cells of it to pay for. This tool replays rules on the dumped tables and prints, per rule:
the rollouts per decision, the speed-up over the full race, how often the pick is the full race's, and the LOSS in U per decision: the
128-stream mean of the best option minus that of the rule's pick (the full race's own loss is not 0: it may drop the option whose 128
mean is the highest). `race()` below mirrors the race in Oracle.h line for line; `--check` asserts it reproduces the dump's own picks and
rollout counts (dump under the full race, without --oracle-pair / --oracle-nmin / --oracle-prune target; the default --oracle-prune on
has already left its dominated spells out of the dump, so every rule here is on top of it).

S5-F (s5-plan.md 7.2 cut 4): a dump of this build also carries what the STRICT road's pick reads (Oracle.h g_oracleDump: `lead`, `pick`,
`di` / `dl`, per option `f` = its fresh streams, `gd` = the pair guard, `g` = the order group). Then the option PLAYED is replayed too: the
race, then Choose (a default left only on a lead confirmed on fresh streams), and ORDER races get their own table. `--check` asserts the
replay gives the dump's own played option and rollout count under the race the dump was made with:
    oracle_replay.py --check [--pair=<effective width>] [--nmin=N] dump.jsonl   (on strict with the cuts the effective width is max(pair, 0.3))
A dump of a build with the race tag (review F12) records per decision the race it ran (`rp` the pair width RunRace used, `nm` nmin, `cl`
the ceiling) and --check reads them; the switches are only for an older dump, or to override.
`--oracle-dump-only orders` keeps the action races out of a dump (the fresh streams double a dumped race's cost).
"""
import json
import math
import sys

TWIN_MIN = 16   # Oracle.h kTwinMin


def tcrit(n, p):   # Oracle.h TCrit
    if n < 2:
        return 1e300
    q = math.sqrt(-2.0 * math.log(min(max(p, 1e-12), 0.5)))
    z = q - (2.515517 + 0.802853 * q + 0.010328 * q * q) / (1.0 + 1.432788 * q + 0.189269 * q * q + 0.001308 * q ** 3)
    d = n - 1
    z3 = z ** 3
    z5 = z3 * z * z
    z7 = z5 * z * z
    t = z + (z3 + z) / (4 * d) + (5 * z5 + 16 * z3 + 3 * z) / (96 * d * d) + (3 * z7 + 19 * z5 + 17 * z3 - 15 * z) / (384 * d ** 3)
    if n < 8:   # Oracle.h TCrit: the fifth term under 8 streams (--oracle-nmin 4)
        t += (79 * z7 * z * z + 776 * z7 + 1482 * z5 - 1920 * z3 - 945 * z) / (92160 * d ** 4)
    return t


def dominates(a, b, on_foe):   # Oracle.h Dominates (the lab's followers in a dump are not stealthy casters: that term is not replayed)
    A, B = a["sp"], b["sp"]
    area = A["area"] > 0 or A["ak"] != 0
    ka, kb = A["k"], B["k"]
    if not on_foe or area:
        if A["av"] != B["av"]:
            return False
        ka = kb = 1.0
    return (a["tg"] == b["tg"] and A["src"] == 0 and B["src"] == 0 and not A["conc"] and not B["conc"] and A["touch"] == B["touch"] and A["self"] == B["self"]
            and A["row"] == B["row"] and A["area"] == B["area"] and A["ak"] == B["ak"] and not A["ctrl"] and not B["ctrl"] and A["und"] == B["und"]
            and A["cost"] <= B["cost"] and A["sec"] <= B["sec"] and A["reach"] >= B["reach"] and A["dmg"] * ka >= B["dmg"] * kb and A["dot"] * ka >= B["dot"] * kb
            and A["dotDur"] >= B["dotDur"] and A["mp"] * ka >= B["mp"] * kb and A["spd"] * ka >= B["spd"] * kb and (A["stg"] or not B["stg"])
            and A["heal"] >= B["heal"] and A["armor"] >= B["armor"])


def prune(opts, on_foe):
    idx = [i for i, o in enumerate(opts) if o["l"] == "cast_offense" and "sp" in o]
    dead = set()
    for x, i in enumerate(idx):
        if i in dead:
            continue
        for j in idx[x + 1:]:
            if j in dead:
                continue
            if not opts[j]["iaus"] and dominates(opts[i], opts[j], on_foe):
                dead.add(j)
            elif not opts[i]["iaus"] and dominates(opts[j], opts[i], on_foe):
                dead.add(i)
                break
    return dead


TIE_U = 0.3     # Oracle.h OraclePolicy::kTieU: a lead under this is a tie; on the strict road also the pair rule's least width (pairW)


def race(opts, guard, skip=(), nmin=8, ceil=128, p=0.001, pair=-1.0):
    """Oracle.h RunRace, line for line. -> (best, live, n, ran, u, used). pair < 0: the full race. guard[i]: never retired by the pair rule.
    ran[i] = the streams option i ran (it stops at the look that retires it, or at the stream its rollout could not be applied)."""
    N = len(opts)
    U = [o["u"] for o in opts]
    alive = [i not in skip for i in range(N)]
    ran = [0] * N
    u = [-1e9] * N
    used = 0
    n = 0
    nxt = max(1, min(nmin, ceil))
    best = N - 1
    live = N

    def lead(a, b):
        m = min(ran[a], ran[b])
        if m == 0:
            return 0.0, 0.0
        d = [U[a][k] - U[b][k] for k in range(m)]
        s = sum(d)
        mean = s / m
        sq = sum(x * x for x in d)
        return mean, (math.sqrt(max(0.0, (sq - s * mean) / (m - 1))) if m > 1 else 0.0)

    while True:
        for k in range(n, nxt):
            for i in range(N):
                if not alive[i]:
                    continue
                if k >= len(U[i]):   # the rollout could not be applied on this stream: Apply refused it
                    alive[i] = False
                    continue
                ran[i] = k + 1
                used += 1
        n = nxt
        anyb = False
        for i in range(N):
            if not alive[i]:
                continue
            u[i] = sum(U[i][:ran[i]]) / ran[i]
            if not anyb or u[i] > u[best]:
                best = i
                anyb = True
        tc, rn = tcrit(n, p), math.sqrt(n)
        live = 0
        for i in range(N):
            if not alive[i]:
                continue
            if i == best:
                live += 1
                continue
            d, sd = lead(best, i)
            if n >= 2 and ((d > 0.0 or (d >= 0.0 and (pair < 0.0 or n >= TWIN_MIN))) if sd <= 0.0 else d > tc * sd / rn):
                alive[i] = False
            else:
                live += 1
        if pair >= 0.0 and n >= 2 and live > 1:
            for i in range(N - 1, -1, -1):
                if not alive[i] or i == best or guard[i]:
                    continue
                for j in range(N):
                    if j == i or not alive[j]:
                        continue
                    d, sd = lead(j, i)
                    if (d >= 0.0 and j < i and n >= TWIN_MIN) if sd <= 0.0 else (pair > 0.0 and d > tc * sd / rn - pair and d > -0.5 * pair):
                        alive[i] = False
                        live -= 1
                        break
        if live <= 1 or n >= ceil:
            break
        nxt = min(ceil, n * 2)
    return best, live, n, ran, u, used, alive


def beats(d, sd, n):   # Oracle.h OraclePolicy::Beats
    return n >= 2 and d > TIE_U and d > 2.0 * sd / math.sqrt(n)


def lead_of(A, B):   # Oracle.h OraclePolicy::Lead over the streams both ran
    m = min(len(A), len(B))
    if not m:
        return 0.0, 0.0
    d = [A[k] - B[k] for k in range(m)]
    s = sum(d)
    mean = s / m
    sq = sum(x * x for x in d)
    return mean, (math.sqrt(max(0.0, (sq - s * mean) / (m - 1))) if m > 1 else 0.0)


def choose(opts, best, n, ran, di, dl):
    """Oracle.h OraclePolicy::Choose on the strict road: the race's winner leaves a default (di, then dl) only on a confirmed lead, the
    confirmation on FRESH streams (the dump's `f`, FreshOf). -> the option played."""
    FU = {}
    for d in (di, dl):
        if d < 0 or ran[d] == 0 or d == best:
            continue
        Ub, Ud = opts[best]["u"][:ran[best]], opts[d]["u"][:ran[d]]
        m, sd = lead_of(Ub, Ud)
        go = beats(m, sd, min(len(Ub), len(Ud)))
        if go:
            K = max(8, n)
            for i in (best, d):
                FU[i] = opts[i].get("f", [])[:K]
            m, sd = lead_of(FU[best], FU[d])
            go = beats(m, sd, min(len(FU[best]), len(FU[d])))
        if not go:
            best = d
    return best


def play(d, rule):
    """-> (the option played, rollouts) of one dumped decision under a rule (dict: nmin, ceil, pair, prune)."""
    opts = d["opts"]
    N = len(opts)
    skip = prune(opts, rule.get("prune") == "foe") if rule.get("prune") else ()
    guard = [bool(o.get("gd", 0)) for o in opts]
    if "gd" not in opts[0]:   # a dump from before S5-F carries no guards: rebuild the C++ race's own (review F8)
        if d.get("order"):    # an S5-C order race guards the default (0) and the incumbent (last)
            guard = [i == 0 or i == d["last"] for i in range(N)]
        else:                 # an action race guards IAUS's pick and the action he is on (an alternate's pick is not in an old dump: a dump made with
            guard = [bool(o.get("iaus", 0)) or i == d.get("last", -1) for i, o in enumerate(opts)]   # --regret-alt replays without that guard)
    best, live, n, ran, u, used, alive = race(opts, guard, skip, rule.get("nmin", 8), rule.get("ceil", 128), 0.001, rule.get("pair", -1.0))
    if d.get("lead"):
        if d.get("order"):
            g = [o.get("g", i) for i, o in enumerate(opts)]

            def row(i):   # Oracle.h Order's row(): of the options that are the same order, the one that ran the most streams, then the best mean
                b = i
                for j in range(N):
                    if g[j] == g[i] and (ran[j] > ran[b] or (ran[j] == ran[b] and u[j] > u[b])):
                        b = j
                return b
            last = d["last"]
            di, dl = row(0), (row(last) if last != 0 else -1)
        else:
            di, dl = d.get("di", -1), d.get("dl", -1)
        return choose(opts, best, n, ran, di, dl), used
    last = d["last"]
    if 0 <= last < N and alive[last] and u[last] >= u[best] - 0.3:   # the other roads: the action he is on wins within 0.3 U (a person does not dither)
        best = last
    return best, used


def strict_rules():   # the strict road: the pair width is at least the tie width (Oracle.h pairW, cuts 1), --oracle-prune applies to actions only
    return [
        ("the full race (no pair, first look at 8)", {}),
        ("--oracle-pair 0.10 (0.3 on strict: pairW)", {"pair": 0.3}),
        ("--oracle-nmin 4", {"nmin": 4}),
        ("THE TUNE (ORACLE_CUTS): pair 0.3 + nmin 4", {"pair": 0.3, "nmin": 4, "prune": "foe"}),
        ("--oracle-order-cuts 0: pair 0.10 + nmin 4", {"pair": 0.10, "nmin": 4, "prune": "foe"}),
        ("pair 0 (twins only) + nmin 4", {"pair": 0.0, "nmin": 4, "prune": "foe"}),
        ("for scale: ceiling 64", {"ceil": 64}),
        ("for scale: ceiling 32", {"ceil": 32}),
    ]


RULES = [   # name, race arguments ("prune": "foe" = --oracle-prune target on top of the dump's own)
    ("the full race (as dumped)", {}),
    ("A  --oracle-prune target", {"prune": "foe"}),
    ("B  --oracle-pair 0 (twins only)", {"pair": 0.0}),
    ("C  --oracle-pair 0.10", {"pair": 0.10}),
    ("D  --oracle-nmin 4", {"nmin": 4}),
    ("A+C+D  THE TUNE (tune_driver ORACLE_CUTS)", {"pair": 0.10, "nmin": 4, "prune": "foe"}),
    ("A+C+D with --oracle-pair 0.25", {"pair": 0.25, "nmin": 4, "prune": "foe"}),
    ("for scale: --oracle-ceiling 64", {"ceil": 64}),
    ("for scale: --oracle-ceiling 32", {"ceil": 32}),
]


def table(decs, rules, title):
    print("%s: %d decisions, %.1f options each" % (title, len(decs), sum(len(d["opts"]) for d in decs) / max(1, len(decs))))
    if not decs:
        return
    print("%-46s %9s %6s %6s %21s %8s" % ("rule", "rollouts", "x", "same", "loss U/dec (se)", "max"))
    base = None
    for name, kw in rules:
        rows = []
        for d in decs:
            opts = d["opts"]
            full = max(len(o["u"]) for o in opts)
            m = [sum(o["u"]) / len(o["u"]) if len(o["u"]) >= full else None for o in opts]
            pick, used = play(d, kw)
            top = max(x for x in m if x is not None)
            rows.append((pick, used, top - (m[pick] if m[pick] is not None else min(x for x in m if x is not None))))
        if base is None:
            base = rows
        n = len(rows)
        dl = [r[2] - b[2] for r, b in zip(rows, base)]
        md = sum(dl) / n
        se = math.sqrt(sum((x - md) ** 2 for x in dl) / max(1, n - 1) / n)
        print("%-46s %9.0f %6.2f %5.1f%% %8.4f (%+.4f %.4f) %8.2f" % (name, sum(r[1] for r in rows) / n, sum(b[1] for b in base) / max(1, sum(r[1] for r in rows)),
                                                                  100.0 * sum(1 for r, b in zip(rows, base) if r[0] == b[0]) / n, sum(r[2] for r in rows) / n, md, se, max(r[2] for r in rows)))


def main(argv):
    check = "--check" in argv
    kw = {}
    for a in argv:   # --check under the race the dump was made with: --pair X (the EFFECTIVE width: 0.3 or more on strict with the cuts) --nmin N
        if a.startswith("--pair="):
            kw["pair"] = float(a.split("=", 1)[1])
        elif a.startswith("--nmin="):
            kw["nmin"] = int(a.split("=", 1)[1])
        elif a.startswith("--ceil="):
            kw["ceil"] = int(a.split("=", 1)[1])
    files = [a for a in argv if not a.startswith("--")]
    if not files:
        print(__doc__)
        return 2
    decs = []
    for f in files:
        for line in open(f):
            try:
                decs.append(json.loads(line))
            except ValueError:
                pass   # a line cut short by a stopped run
    if check:
        ceil0 = max((max(len(o["u"]) for o in d["opts"]) for d in decs), default=128)
        bad = untagged = 0
        for d in decs:
            # the race the dump ran: its own `rp` / `nm` / `cl` (review F12; a hand-given --pair / --nmin / --ceil overrides); an older dump without
            # them needs the settings by hand, else the full race (pair off, nmin 8) and the largest stream count in the files
            untagged += "rp" not in d
            rule = {"pair": kw.get("pair", d.get("rp", -1.0)), "nmin": kw.get("nmin", d.get("nm", 8)), "ceil": kw.get("ceil", d.get("cl", ceil0))}
            want = (d.get("pick", d["best"]) if "pick" in d else d["best"], sum(o["n0"] for o in d["opts"]))
            if "pick" in d:
                got = play(d, rule)
            else:   # an older dump: the race alone
                opts = d["opts"]
                best, live, n, ran, u, used, alive = race(opts, [bool(o["iaus"]) or i == d["last"] for i, o in enumerate(opts)], (), rule["nmin"], rule["ceil"], 0.001, rule["pair"])
                got = (best, used)
            bad += got != want
        if untagged and not ("pair" in kw and "nmin" in kw):
            print("check: %d decision(s) do not record their race (a dump from before the race tag): pass --pair= and --nmin= as it was made" % untagged)
        print("check: %d decisions, %d differ from the dump's own race" % (len(decs), bad))
        return 1 if bad else 0
    full = [d for d in decs if any(len(o["u"]) >= 128 for o in d["opts"])]
    orders = [d for d in full if d.get("order")]
    acts = [d for d in full if not d.get("order")]
    if orders:
        table(orders, strict_rules(), "ORDER races (s5-plan.md 7.2 cut 4)")
    if acts:
        table(acts, strict_rules() if any(d.get("lead") for d in acts) else RULES, "ACTION races")
    print("loss: the 128-stream mean of the best option minus that of the option played; in brackets the difference to the full race, and its standard error")
    print("same: the option played is the full race's. On the strict road the option played is Choose's (a default left only on a lead confirmed on fresh streams)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
