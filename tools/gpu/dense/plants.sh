#!/usr/bin/env bash
# tools/gpu/dense/plants.sh <check or decide binary> <files...> -- runs every planted defect (Plants.h); exit 1 if one is not caught. PLANT_BOARDS=n: boards a file (not MAX: guard.sh has one)
set -uo pipefail
BIN="$1"; shift; N="$("$BIN" --plants)"; bad=0
for ((i = 1; i <= N; ++i)); do line="$("$BIN" "$@" --max "${PLANT_BOARDS:-100000}" --plant "$i" | grep '^plant')"; echo "$line"; [[ "$line" == *": CAUGHT" ]] || bad=1; done
[[ $bad = 0 && $N -gt 0 ]] && echo "PASS: $N of $N plants caught" || { echo "FAIL"; exit 1; }
