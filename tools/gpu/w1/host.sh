#!/usr/bin/env bash
# tools/gpu/w1/host.sh <name> -- builds a host-only W1 program (check, stats) into $W1 (default _tuning/gpu-plan/w1/b). G6N = the tree with slice G6n
set -euo pipefail
G="${GPUPLAN:-/mnt/gaming/modlists/Projects/_tuning/gpu-plan}"; W1="${W1:-$G/w1/b}"; G6N="${G6N:-$G/w0/g6n}"; ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
mkdir -p "$W1/inc/gpu"; for d in w0 w1; do ln -sfn "$ROOT/tools/gpu/$d" "$W1/inc/gpu/$d"; done; ln -sfn "$G6N/tools/gpu/dllequiv" "$W1/inc/gpu/dllequiv"; python3 "$ROOT/tools/gpu/w0/patch_gen.py" "$G6N/native" "$W1/gen"
CXX=(taskset -c 0-7 nice -n 19 g++ -std=c++23 ${OPT:--O2} -march=x86-64-v3 -ffp-contract=off -Wall -Wextra -Wno-misleading-indentation -Wno-parentheses -Wno-missing-field-initializers -I "$W1/gen" -I "$W1/inc" -I "$G6N/native")
for f in Curves Catalogue ClassCurves Score SpellWorth; do [[ -f "$W1/$f.o" ]] || "${CXX[@]}" -c "$G6N/native/iaus/$f.cpp" -o "$W1/$f.o"; done
"${CXX[@]}" "$ROOT/tools/gpu/w1/$1.cpp" "$W1"/{Curves,Catalogue,ClassCurves,Score,SpellWorth}.o -o "$W1/$1"
