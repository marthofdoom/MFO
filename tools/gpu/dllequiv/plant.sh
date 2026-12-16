#!/usr/bin/env bash
# tools/gpu/dllequiv/plant.sh -- the dllequiv fuzz's self-test (GPU slice G4): every planted defect in a moved body must change the fuzz's output.
#   plant.sh <tree root> <out dir> [cases]   exit 0 = every defect was caught, 1 = one was not (or its pattern did not match exactly once)
# For each row of PLANTS: copy <tree>/native and <tree>/tools, apply ONE sed edit to ONE file (the pattern must match exactly one line), build the
# fuzz with g++ (build.sh gxx, the quick twin of the MSVC check) and compare its output with the unplanted tree's on the same seed. A defect the
# fuzz does not see is an instrument hole: the equivalence proof of that function means nothing until the fuzz reaches it.
# TO ADD a moved function: one PLANTS row (file|sed expression|name) whose edit changes its result on ordinary inputs.
set -uo pipefail
TREE="$(cd "${1:?usage: plant.sh <tree> <out> [cases]}" && pwd)"; OUT="${2:?usage: plant.sh <tree> <out> [cases]}"; CASES="${3:-5000}"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
PLANTS=(
    "native/iaus/Catalogue.cpp|s/v\.noHealRetreat = t\.noHealRetreat;/v.noHealRetreat = t.dyingSelfHp;/|tuneview-swap-noHealRetreat"
    "native/iaus/Catalogue.cpp|s/v\.dyingAllyHp = t\.dyingAllyHp;/v.dyingAllyHp = t.dyingSelfHp;/|tuneview-swap-dyingAllyHp"
    "native/iaus/Catalogue.cpp|s/v\.offClassCap = t\.offClassCap;/v.offClassCap = t.offClassBase;/|tuneview-swap-offClassCap"
    "native/iaus/kernel/KCatalogue.h|s/if \(scrollOf == Family::CastHeal\) return kRowScrollHeal;/if (scrollOf == Family::CastHeal) return kRowScrollBuff;/|sets-scroll-row"
    "native/iaus/kernel/KCatalogue.h|s/\{ Cons::DamageValue, 0\.9975f \}/{ Cons::DamageValue, 0.99f }/|sets-weight"
    "native/iaus/kernel/KPrune.h|s/return a_foes\[a\]\.id < a_foes\[b\]\.id;/return a_foes[a].id <= a_foes[b].id;/|topfoes-full-tie"
    "native/iaus/kernel/KPrune.h|s/if \(a_f\.onAlly\) s \+= 1\.5f;/if (a_f.onAlly) s += 1.4f;/|foerelevance-onally"
    "native/iaus/kernel/KPrune.h|s/return \(a_v < a_lo\) \? a_lo : \(a_hi < a_v\) \? a_hi : a_v;/return (a_v < a_lo) ? a_lo : a_v;/|clampstd-no-hi"
    "native/iaus/kernel/KPick.h|s/\(a_now - a_firedAt\) < a_windowSec;/(a_now - a_firedAt) < 2.0 * a_windowSec;/|inwindow-span"
    "native/iaus/kernel/KPick.h|s/bar = r\[a_runPos\]\.score \* \(1\.0f \+ a_preemptMargin\);/bar = r[a_runPos].score * (1.0f + 0.5f * a_preemptMargin);/|eligible-bar"
    "native/iaus/kernel/KPick.h|s/if \(a_rows\.empty\(\)\) return a_runPos == 0 \? 0 : -1;/if (a_rows.empty()) return a_runPos == 0 ? 0 : (a_runPos > 0 ? 0 : -1);/|pickrow-hold"
    "native/iaus/kernel/KPick.h|s/\(K::Abs\(a_score - best\) < a_tieEps && a_running && !running\);/(K::Abs(a_score - best) < a_tieEps \&\& a_running);/|posture-tie"
    "native/iaus/kernel/KPick.h|s/if \(idx >= 0 && best < a_actFloor\) idx = -1;/if (idx >= 0 \&\& best < 0.5f * a_actFloor) idx = -1;/|posture-floor"
)
"$HERE/build.sh" "$TREE" "$OUT/clean" gxx > "$OUT/clean.build.log" 2>&1 || { echo "plant: the clean build failed"; tail -5 "$OUT/clean.build.log"; exit 2; }
"$OUT/clean/fuzz" "$CASES" 1 > "$OUT/clean.txt" || { echo "plant: the clean run failed"; exit 2; }
bad=0; caught=0
for row in "${PLANTS[@]}"; do
    IFS='|' read -r f expr name <<<"$row"
    d="$OUT/$name"; rm -rf "$d"; mkdir -p "$d/src"
    cp -r "$TREE/native" "$TREE/tools" "$d/src/" 2>/dev/null || { echo "plant $name: copy failed"; exit 2; }
    n="$(sed -nE "${expr}p" "$d/src/$f" | wc -l)"
    if [[ "$n" != 1 ]]; then echo "NOMATCH $name: the edit matched $n lines of $f (must be 1)"; bad=1; continue; fi
    sed -i -E "$expr" "$d/src/$f"
    if ! "$HERE/build.sh" "$d/src" "$d/fz" gxx > "$d/build.log" 2>&1; then echo "BUILD $name: the planted tree does not build"; tail -3 "$d/build.log"; bad=1; continue; fi
    "$d/fz/fuzz" "$CASES" 1 > "$d/out.txt" 2>&1
    if cmp -s "$OUT/clean.txt" "$d/out.txt"; then echo "MISSED $name: the fuzz output did not change"; bad=1
    else echo "caught $name"; caught=$((caught + 1)); fi
    rm -rf "$d/src"
done
echo "plant: caught $caught of ${#PLANTS[@]} planted defects over $CASES cases"
exit $bad
