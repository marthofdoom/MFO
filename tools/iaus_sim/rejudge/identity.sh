#!/usr/bin/env bash
# S2a acceptance 1 (sim-plan-1130): the card binary is an OBSERVER. Byte-identical stdout against the round binary on
#   (a) the tune's J shape (--print-switch --fights 48) for the 15 cells x 3 configs x seeds 1..8, at --threads 1 and 8;
#   (b) --baseline /dev/stdout for ranged, archer, warrior, knight, mage (48 fights, seeds 1..3), with the S2a metric lines filtered out, at 1 and 8.
# Usage: identity.sh <round sim> <card sim> <outdir>
set -euo pipefail
R="$1"; C="$2"; O="$3"; mkdir -p "$O"
F=(--world v4 --env-set all --env-hold train --books field --consumables on)
CELLS="melee ranged mage knight warrior mercenary archer thief evoker conjurer healer warlock melee-off ranged-off mage-off"
NEW='^[a-z-]+\|[^|]+\|(cc\.|contactChosen%|contactRushed%|contactConfined%|contactEpisodes/f|powTaken%|powAvail%|powNo\.|powRowReady%|blows/f|powAcct\.)'
jobs=()
for th in 1 8; do
  for c in $CELLS; do for cfg in g3 off shipped; do
    case $cfg in g3) X="";; off) X="--stealth off";; shipped) X="--stealth off --no-fill-swing --no-estimates";; esac
    jobs+=("J|$th|$c|$cfg|$X")
  done; done
  for c in ranged archer warrior knight mage; do for sd in 1 2 3; do jobs+=("B|$th|$c|$sd|"); done; done
done
run() { IFS='|' read -r kind th c a X <<<"$1"
  for b in R C; do bin=${!b}
    if [[ $kind == J ]]; then out="$O/J.$th.$c.$a.$b"; "$bin" "${F[@]}" --no-json --threads "$th" --print-switch --classes "$c" --fights 48 --seeds 1,2,3,4,5,6,7,8 $X > "$out" 2>&1
    else out="$O/B.$th.$c.$a.$b"
      # the baseline goes to its OWN file: with --baseline /dev/stdout the baseline FILE* and stdout interleave at buffer boundaries, and a
      # binary that prints more lines splits a line at another place (seen 11-30: 30/30 false DIFFs). Then: the S2a metric lines out of the
      # baseline, and the DECISIONS table's dec.us column blanked in both (decision TIME in microseconds: wall clock, differs run to run).
      "$bin" "${F[@]}" --no-json --threads "$th" --classes "$c" --seed "$a" --fights 48 --rating 0 --baseline "$out.base" > "$out.stdout" 2>&1
      { grep -Ev "$NEW" "$out.base"; sed "s#$out.base#BASE#" "$out.stdout"; } | awk '/^DECISIONS/{d=1} /^$/{d=0} d && /^[a-z-]+\|[^ ]+ /{$12="-"} {print}' > "$out"; fi
  done
  base="${out%.C}"; base="${base%.R}"
  if cmp -s "$base.R" "$base.C"; then echo "SAME $kind $th $c $a"; else echo "DIFF $kind $th $c $a"; fi
}
export -f run; export R C O NEW; export F_STR="${F[*]}"
# F is an array: re-create inside the subshell
run_wrap() { F=($F_STR); run "$1"; }; export -f run_wrap
printf '%s\n' "${jobs[@]}" | xargs -P 8 -I{} bash -c 'run_wrap "$@"' _ {} | sort > "$O/verdict.txt"
echo "same: $(grep -c ^SAME "$O/verdict.txt")  diff: $(grep -c ^DIFF "$O/verdict.txt" || true)"
# the dec.us column is timing: the round binary against itself differs there too
"$R" "${F[@]}" --no-json --threads 1 --classes archer --seed 1 --fights 48 --rating 0 --baseline "$O/self.base" > "$O/self.1" 2>&1
"$R" "${F[@]}" --no-json --threads 1 --classes archer --seed 1 --fights 48 --rating 0 --baseline "$O/self.base" > "$O/self.2" 2>&1
echo "round binary against itself, raw: $(diff "$O/self.1" "$O/self.2" | grep -c '^<') line(s) differ (dec.us)"
