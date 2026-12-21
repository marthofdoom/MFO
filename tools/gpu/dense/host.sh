#!/usr/bin/env bash
# tools/gpu/dense/host.sh <name...> -- builds the host-only programs (cover, check, genboards ...) into $DN (default _tuning/gpu-plan/d1/b), straight from this tree's native/
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"; DN="${DN:-/mnt/gaming/modlists/Projects/_tuning/gpu-plan/d1/b}"; CPUS="${CPUS:-10-15}"
mkdir -p "$DN/inc"; ln -sfn "$ROOT/tools/gpu" "$DN/inc/gpu"
CXX=(taskset -c "$CPUS" nice -n 19 g++ -std=c++23 ${OPT:--O2} -march=x86-64-v3 -ffp-contract=off -DMFO_K_STD=1 -Wall -Wextra -Wno-misleading-indentation -Wno-parentheses -Wno-missing-field-initializers -I "$DN/inc" -I "$ROOT/native")
SRC=(Curves Catalogue ClassCurves Score SpellWorth Explain); OBJ=(); for f in "${SRC[@]}"; do o="$DN/$f.o"; OBJ+=("$o"); [[ -f "$o" && "$o" -nt "$ROOT/native/iaus/$f.cpp" ]] || "${CXX[@]}" -c "$ROOT/native/iaus/$f.cpp" -o "$o" & done; wait
for n in "$@"; do "${CXX[@]}" "$ROOT/tools/gpu/dense/$n.cpp" "${OBJ[@]}" -o "$DN/$n"; done
