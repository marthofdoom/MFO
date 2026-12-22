#!/usr/bin/env bash
# tools/gpu/dense/plants.sh <check or decide binary> <files...> -- runs every planted defect (Plants.h) and, with check, every row of Outside.h (the refusals); exit 1 if one is not caught. PLANT_BOARDS=n: boards a file (not MAX: guard.sh has one)
set -uo pipefail
BIN="$1"; shift; N="$("$BIN" --plants)"; bad=0
for ((i = 1; i <= N; ++i)); do line="$("$BIN" "$@" --max "${PLANT_BOARDS:-100000}" --plant "$i" | grep '^plant')"; echo "$line"; [[ "$line" == *": CAUGHT" ]] || bad=1; done
M="$("$BIN" --outsides 2>/dev/null)"; [[ "$M" =~ ^[0-9]+$ ]] || M=0   # decide has none
for ((i = 1; i <= M; ++i)); do line="$("$BIN" "$@" --max "${PLANT_BOARDS:-100000}" --outside "$i" | grep '^outside')"; echo "$line"; [[ "$line" == *": CAUGHT" ]] || bad=1; done
[[ $bad = 0 && $N -gt 0 ]] && echo "PASS: $N of $N plants caught, $M of $M rows outside" || { echo "FAIL"; exit 1; }
