#!/usr/bin/env bash
# tools/gpu/dense/host.sh <name...> -- builds the host-only programs (cover, check, genboards ...) into $DN (no default: every slice has its own), straight from this tree's native/
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"; DN="${DN:?the build folder, a durable one of your own}"; CPUS="${CPUS:-10-15}"
mkdir -p "$DN/inc"; ln -sfn "$ROOT/tools/gpu" "$DN/inc/gpu"
CXX=(taskset -c "$CPUS" nice -n "${NICE:-19}" g++ -std=c++23 ${OPT:--O2} -march=x86-64-v3 -ffp-contract=off -DMFO_K_STD=1 -Wall -Wextra -Wno-misleading-indentation -Wno-parentheses -Wno-missing-field-initializers -I "$DN/inc" -I "$ROOT/native")
NEW="$(find "$ROOT/native/iaus" -name '*.h' -printf '%T@ %p\n' | sort -n | tail -1 | cut -d' ' -f2-)"   # the newest header: an object older than it is built again (review F5)
SRC=(Curves Catalogue ClassCurves Score SpellWorth Explain); OBJ=(); for f in "${SRC[@]}"; do o="$DN/$f.o"; OBJ+=("$o"); [[ -f "$o" && "$o" -nt "$ROOT/native/iaus/$f.cpp" && "$o" -nt "$NEW" ]] || "${CXX[@]}" -c "$ROOT/native/iaus/$f.cpp" -o "$o" & done; wait
for n in "$@"; do "${CXX[@]}" "$ROOT/tools/gpu/dense/$n.cpp" "${OBJ[@]}" -o "$DN/$n"; done
