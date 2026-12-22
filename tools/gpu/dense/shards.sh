#!/usr/bin/env bash
# tools/gpu/dense/shards.sh <check binary> <list file: specs, by blanks> [options of check] -- runs check on a list of boards in $JOBS shards (6) and prints the sum of their
# tables, a line a set and one over all, with every shard's other lines. Exit = the worst shard's; a shard that dies counts as a failure. PRE=<spec prefix, "knobs:<file>:">
set -uo pipefail
BIN="$1" LIST="$2"; shift 2; JOBS="${JOBS:-6}"; PRE="${PRE:-}"; T="$(mktemp -d)" || exit 1; trap 'rm -rf "$T"' EXIT; declare -a P
read -r -a F < <(tr '\n' ' ' < "$LIST"); [[ ${#F[@]} -gt 0 ]] || { echo "shards.sh: $LIST is empty"; exit 2; }
for ((k = 0; k < JOBS && k < ${#F[@]}; ++k)); do S=(); for ((i = k; i < ${#F[@]}; i += JOBS)); do S+=("$PRE${F[i]}"); done; taskset -c "${CPUS:-10-15}" nice -n "${NICE:-19}" "$BIN" "${S[@]}" "$@" > "$T/$k" 2>&1 & P[k]=$!; done
bad=0; for p in "${P[@]}"; do wait "$p"; rc=$?; ((rc > bad)) && bad=$rc; done
cat "$T"/* | grep -v '^|' | grep -v -e '^PASS$' -e '^on an edge:'
cat "$T"/* | awk -F'|' '/^\| set/ { if (!h++) print; next } /^\|---/ { if (!l++) print; next } /^\|/ { s = $2; if (!(s in seen)) { seen[s] = 1; o[++m] = s } for (i = 3; i < NF; ++i) { v[s, i] += $i; t[i] += $i } nf = NF } END { for (j = 1; j <= m; ++j) { printf "|%s|", o[j]; for (i = 3; i < nf; ++i) printf " %d |", v[o[j], i]; print "" } printf "| ALL |"; for (i = 3; i < nf; ++i) printf " %d |", t[i]; print "" }'
# the boards on edges are judged over ALL shards by the run's own allowance (Compare.h: 3 and one in 100,000), not 3 a shard
awk '/^on an edge:/ { e += $4; n += $6; split($0, k, ";"); for (i = 2; i in k; ++i) if (match(k[i], / [0-9]+$/)) { x = substr(k[i], 1, RSTART - 1); if (!(x in c)) o[++m] = x; c[x] += substr(k[i], RSTART) } } END { printf "edges: %d of %d boards, at most %d;", e, n, 3 + int(n / 100000); for (i = 1; i <= m; ++i) printf "%s %d;", o[i], c[o[i]]; print ""; exit e > 3 + int(n / 100000) }' "$T"/* || { echo "too many boards on edges"; ((bad < 3)) && bad=3; }
[[ $bad == 0 ]] && echo PASS || echo "FAIL (exit $bad)"; exit "$bad"
