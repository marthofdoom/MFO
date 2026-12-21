#!/usr/bin/env python3
"""tools/gpu/accept/g6n_moved.py <base tree> <new tree> -- slice G6n's "moved, not rewritten" check.
1. The types that left iaus/Core.h and iaus/Generate.h (Key .. Step, AskedPair) stand in kernel/KTypes.h / KGenerate.h letter for letter.
2. The code of base Decide.cpp and base NextAskList (comments and layout stripped), after the spelling substitutions of SUBS, against kernel/KDecide.h:
   every line that is still different is printed (- base, + new). RESIDUAL is the number a reviewer read. Another number fails.
Exit 0 = both hold."""
import difflib, re, sys
RESIDUAL = (87, 112)   # gone, new
base, new = sys.argv[1], sys.argv[2]
rd = lambda t, f: open(f"{t}/native/iaus/{f}").read()
bad = 0

def between(s, a, b):
    i = s.index(a); return s[i:s.index(b, i)]
bc, bg = rd(base, "Core.h"), rd(base, "Generate.h")
kt, kg = rd(new, "kernel/KTypes.h"), rd(new, "kernel/KGenerate.h")
for name, blk, dst in [("Key", between(bc, "    struct Key {\n", "    [[nodiscard]] Key KeyOf"), kt), ("Mind, kRankBase", between(bc, "    struct Mind {\n", "    [[nodiscard]] int RankOf"), kt),
                       ("TickIn", between(bc, "    struct TickIn {\n", "    // Term (one"), kt), ("Verdict, Step", between(bc, "    enum class Verdict", "    struct Decision {"), kt),
                       ("AskedPair", between(bg, "    struct AskedPair {\n", "    // a_prev: the list"), kg)]:
    ok = blk in dst; bad |= not ok; print(f"verbatim {name}: {'yes' if ok else 'NO'} ({blk.count(chr(10))} lines)")

SUBS = [   # base spelling -> kernel spelling, each a regex over a stripped code line
    (r"\(std::min\)\(", "K::Min("), (r"\bcands\.size\(\)", "nCands"), (r"detail::RankRow\(", "RankRow("), (r"detail::DependsOnHeal\(", "DependsOnHeal("),
    (r"Light::(kCastTiers|CastTier)", r"\1"), (r"Kernel::(ClusterEnd|ClusterBefore|RankBefore|PoolEnd|InWindow|Eligible|PickRow|TieKeyLess|PostureBest|Unit)\b", r"\1"),
    (r"const Candidate& (\w+) = ", r"const auto& \1 = "), (r"(?<!Kernel::)\bKeyOf\(", "Kernel::KeyOf("), (r"(?<!Kernel::)\bRankOf\(", "Kernel::RankOf("),
    (r"\bt\.actionWeight\[", "tv.actionWeight["), (r"\bask\.cands\b", "a_move"), (r"\bask\.sight\b", "a_sight"), (r"\bfar\.front\(\)", "far[0]"),
    (r"RankedAction\{", "Row{"), (r"\b(pos|r|far|rows|into|out|kept|a_move|a_sight)\.size\(\)", r"Kern::Count(\1)"), (r"^auto (scoreOne|stepFor) =", r"const auto \1 ="),
    (r"\bconst SpellTarget& t : a_top", "const auto& t : a_top"), (r"\bAskedPair\b", "Pair"), (r"std::isfinite\(", "FiniteD("),
    (r"const auto o = detail::Score\(c, recent, pv, tv, ", "const detail::ScoreOut o = Kernel::Score(c, recent, pv, tv, SetOf(a_sets, c.family, c.scrollOf), "),
]
NEWSUBS = [(r"\ba_out\b", "out"), (r"\ba_kept\b", "kept"), (r"\bKern::Count\(cands\)", "nCands"), (r"MFO_HD ", ""), (r"\binline ", ""), (r"\[\[nodiscard\]\] ", "")]
def code(s, subs):
    out = []
    for l in s.split("\n"):
        l = re.sub(r"//.*", "", l).strip()
        if l in ("", "{", "}", "};", "});") or l.startswith("#"): continue
        for a, b in subs: l = re.sub(a, b, l)
        out.append(re.sub(r"\s+", " ", l))
    return out
b = code(between(rd(base, "Decide.cpp"), "        // A small descending list", "    void OnPostureFired") + between(rd(base, "Decide.cpp"), "    void OnPostureFired", "\n}\n")
         + between(rd(base, "Generate.cpp"), "        const auto live = ", "\n}\n"), SUBS)
n = code(between(rd(new, "kernel/KDecide.h"), "    // A small descending list", "\n}\n"), NEWSUBS)
diff = [l for l in difflib.unified_diff(b, n, lineterm="", n=0) if l[:1] in "+-" and l[:3] not in ("+++", "---")]
print("\n".join(diff))
gone, came = sum(l[0] == "-" for l in diff), sum(l[0] == "+" for l in diff)
print(f"moved: {len(b)} base code lines, {len(b) - gone} the same after {len(SUBS)} substitutions; residual {gone} gone, {came} new")
if RESIDUAL is not None and RESIDUAL != (gone, came): print(f"RESIDUAL CHANGED: read {RESIDUAL}"); bad = 1
sys.exit(1 if bad else 0)
