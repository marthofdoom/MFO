#!/usr/bin/env bash
# tools/gpu/dllequiv/plant.sh -- the dllequiv fuzz's self-test (GPU slice G4): every planted defect in a moved body must change the fuzz's output.
#   plant.sh <tree root> <out dir> [cases]   exit 0 = every defect was caught, 1 = one was not (or its pattern did not match exactly once)
# For each row of PLANTS: copy <tree>/native and <tree>/tools, apply ONE sed edit to ONE file (the pattern must match exactly one line), build the
# fuzz with g++ (build.sh gxx, the quick twin of the MSVC check) and compare its output with the unplanted tree's on the same seed. A defect the
# fuzz does not see is an instrument hole: the equivalence proof of that function means nothing until the fuzz reaches it.
# Both streams are compared (G4b: the views' check against the real structs prints on stderr).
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
    # G4b: every moved estimate / flee body (kernel/KEstimate.h, KDisengage.h), the host BurstReads forwarder, the class gate's moved defaults,
    # and the views' own member functions and defaults (kernel/KSnap.h: those show on the view line, stderr)
    "native/iaus/kernel/KEstimate.h|s/\(K::IsFinite\(a_v\) && a_v > 0\.0f\) \? a_v : 0\.0f;/(K::IsFinite(a_v) \&\& a_v > 0.0f) ? a_v : 1.0f;/|est-pos"
    "native/iaus/kernel/KEstimate.h|s/return hit \* rate \* \(1\.0f - armor\);/return hit * rate * (1.0f - 0.5f * armor);/|est-dps"
    "native/iaus/kernel/KEstimate.h|s/\(std::max\)\(150\.0f, K::IsFinite\(a_meleeReach\)/(std::max)(160.0f, K::IsFinite(a_meleeReach)/|est-strike-float"
    "native/iaus/kernel/KEstimate.h|s/\{ return StrikeDistance\(a_s\.meleeReach\); \}/{ return StrikeDistance(a_s.meleeReach + 1.0f); }/|est-strike-snap"
    "native/iaus/kernel/KEstimate.h|s/return !a_f\.rangedWeapon && !a_f\.caster && !a_f\.hitIsMagic;/return !a_f.rangedWeapon \&\& !a_f.caster;/|est-mustclose"
    "native/iaus/kernel/KEstimate.h|s/return K::IsFinite\(d\) \? d : 1\.0e9f;/return K::IsFinite(d) ? d * 1.001f : 1.0e9f;/|est-apart"
    "native/iaus/kernel/KEstimate.h|s/if \(f\.targetId != 0 && f\.targetId == a_who\.id && !f\.paralysed && !f\.fleeing\) sum/if (f.targetId != 0 \&\& f.targetId == a_who.id \&\& !f.paralysed) sum/|est-threaton"
    "native/iaus/kernel/KEstimate.h|s/if \(MustClose\(f\) && Apart\(f, a_who\) > strike\) continue;/if (MustClose(f) \&\& Apart(f, a_who) > 0.5f * strike) continue;/|est-incoming-strike"
    "native/iaus/kernel/KEstimate.h|s/return \(std::max\)\(sum, \(std::max\)\(Pos\(a_who\.lossPerSec\), Pos\(a_who\.grossPerSec\)\)\);/return (std::max)(sum, Pos(a_who.lossPerSec));/|est-incoming-gross"
    "native/iaus/kernel/KEstimate.h|s/return a_events > 0 \? \(std::max\)\(lost, Pos\(a_floor\)\) : lost;/return a_events > 1 ? (std::max)(lost, Pos(a_floor)) : lost;/|est-lapgross"
    "native/iaus/kernel/KEstimate.h|s/if \(o\.t >= s\.t && o\.t - s\.t < a_burstWinSec/if (o.t > s.t \&\& o.t - s.t < a_burstWinSec/|est-burst"
    "native/iaus/kernel/KEstimate.h|s/return h \/ m;/return h \/ m + 1.0f;/|est-hitstodown"
    "native/iaus/kernel/KEstimate.h|s/return h \/ in;/return h \/ in * 1.5f;/|est-ttl"
    "native/iaus/kernel/KEstimate.h|s/if \(!\(t >= 0\.0f && t <= 1\.0f\)\) return/if (!(t >= 0.0f \&\& t <= 0.9f)) return/|est-segment"
    "native/iaus/kernel/KEstimate.h|s/return SegmentDist\(a_who, a_caster, a_target\) <= kFireLinePad;/return SegmentDist(a_who, a_caster, a_target) <= kFireBodyPad;/|est-lineoffire"
    "native/iaus/kernel/KEstimate.h|s/a_foeLevel\), 0\.1f, 0\.9f\);/a_foeLevel), 0.2f, 0.9f);/|est-taunt"
    "native/iaus/kernel/KEstimate.h|s/return a_e\.poisonType \? kAvPoisonResist : kAvResistMagic;/return a_e.poisonType ? kAvResistMagic : kAvPoisonResist;/|est-primaryav"
    "native/iaus/kernel/KEstimate.h|s/\(a_e\.resistAv >= 0 && a_e\.resistAv != prim\) \?/(a_e.resistAv >= 0) ?/|est-spellon"
    "native/iaus/kernel/KEstimate.h|s/return a_offense && a_hasIndirectEffect && !\(Pos/return a_offense \&\& !(Pos/|est-unmeasurable"
    "native/iaus/kernel/KEstimate.h|s/return a_offense && a_measured && Pos\(a_damage\) > 0\.0f;/return a_offense \&\& Pos(a_damage) > 0.0f;/|est-carried"
    "native/iaus/kernel/KEstimate.h|s/a_frac : 0\.0f, 0\.0f, 0\.99f\);/a_frac : 0.0f, 0.0f, 0.9f);/|est-unmeasuredworth"
    "native/iaus/kernel/KEstimate.h|s/static_cast<float>\(a_foeLevel\) > a_cap;/static_cast<float>(a_foeLevel) >= a_cap;/|est-levelcap"
    "native/iaus/Estimate.h|s/a_now, a_grossWinSec, a_maxWinSec, a_burstWinSec, a_gross, a_maxHit\);/a_now, a_maxWinSec, a_grossWinSec, a_burstWinSec, a_gross, a_maxHit);/|est-burst-forward"
    "native/iaus/kernel/KDisengage.h|s/return a_foe\.detectsMe == Tri::Yes;/return a_foe.detectsMe != Tri::No;/|dis-foehasfound"
    "native/iaus/kernel/KDisengage.h|s/if \(!f\.paralysed && !f\.fleeing && FoeHasFound\(f\)\) return true;/if (!f.paralysed \&\& FoeHasFound(f)) return true;/|dis-found"
    "native/iaus/kernel/KDisengage.h|s/if \(f\.paralysed [^ ]+ f\.fleeing\) continue;/if (f.paralysed) continue;/|dis-detectshare"   # no literal bar: the row splits on it
    "native/iaus/kernel/KDisengage.h|s/if \(!f\.paralysed && !f\.fleeing && f\.targetId != 0 && f\.targetId == a_s\.self\.id\) return true;/if (!f.fleeing \&\& f.targetId != 0 \&\& f.targetId == a_s.self.id) return true;/|dis-threatened"
    "native/iaus/kernel/KDisengage.h|s/a_hpPct <= kFleeHealthLine && Threatened/a_hpPct < kFleeHealthLine \&\& Threatened/|dis-fleewanted"
    "native/iaus/kernel/KDisengage.h|s/kFleeHealthLine = 0\.30f;/kFleeHealthLine = 0.31f;/|dis-fleeline"
    "native/iaus/kernel/KTypes.h|s/kDrinkHealthLine = 0\.34f;/kDrinkHealthLine = 0.35f;/|gate-drinkline"
    "native/iaus/kernel/KSnap.h|s/bool scrollUser = true;       \/\/ ruling Q36/bool scrollUser = false;      \/\/ ruling Q36/|gate-default"
    "native/iaus/kernel/KSnap.h|s/if \(r\.first == a_av\) return r\.second;/if (r.first != a_av) return r.second;/|view-resist"
    "native/iaus/kernel/KSnap.h|s/\{ return selfDelivery && blastFoeUnits > 0\.0f \? blastFoeUnits : areaUnits; \}/{ return blastFoeUnits > 0.0f ? blastFoeUnits : areaUnits; }/|view-foeunits"
    "native/iaus/kernel/KSnap.h|s/if \(r == a_id\) return true;/if (r != a_id) return true;/|view-allyroadto"
    "native/iaus/kernel/KSnap.h|s/X\(float, meleeReach, 200\.0f\)/X(float, meleeReach, 201.0f)/|view-default"
)
"$HERE/build.sh" "$TREE" "$OUT/clean" gxx > "$OUT/clean.build.log" 2>&1 || { echo "plant: the clean build failed"; tail -5 "$OUT/clean.build.log"; exit 2; }
"$OUT/clean/fuzz" "$CASES" 1 > "$OUT/clean.txt" 2>&1 || { echo "plant: the clean run failed"; exit 2; }   # both streams, as a planted run (G4b: the view line is on stderr)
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
