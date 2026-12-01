#!/usr/bin/env bash
# S2a acceptance 2: the cause reader's known-answer rows, then each mutant (CAUSE_MUTANT 1..6) must fail at least one row.
# Needs a run.sh build first (SIM_OUT=<out>: its .patch and .gen copies). Usage: cause_test.sh <SIM_OUT>
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"; OUT="$1"; P="$OUT.patch"; G="$OUT.gen"
b() { g++ -std=c++23 -O1 -DCAUSE_MUTANT=$1 -DSIM_ENV_DIR="\"$ROOT/tools/iaus_sim/envs\"" -include "$G/simknobs.h" -I "$P" -I "$G" -I "$ROOT/tools/iaus_sim/stub" -I "$ROOT/native" -I "$ROOT/tools" \
      "$ROOT/tools/iaus_sim/rejudge/cause_test.cpp" "$P/iaus/EnvQuery.cpp" "$P/iaus/PathSearch.cpp" -o "$OUT.cause$1"; }
b 0 || exit 2; "$OUT.cause0"; plain=$?
caught=0
for m in 1 2 3 4 5 6; do b $m || exit 2; if "$OUT.cause$m" > "$OUT.cause$m.txt"; then echo "MUTANT $m NOT CAUGHT"; else echo "mutant $m caught: $(grep -c ^FAIL "$OUT.cause$m.txt") row(s) fail"; caught=$((caught+1)); fi; done
echo "plain exit $plain, mutants caught $caught/6"; [[ $plain == 0 && $caught == 6 ]]
