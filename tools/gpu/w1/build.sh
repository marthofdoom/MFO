#!/usr/bin/env bash
# tools/gpu/w1/build.sh <name> [extra device flags] -- <name>_dev.hip (ROCm 7.2.4, -disable-lsr) + <name>.cpp (g++) -> $W1/<name>. Fails loudly: a binary left from before is then OLD
set -euo pipefail
N="$1"; shift; OUTN="${OUTN:-$N}"; G="${GPUPLAN:-/mnt/gaming/modlists/Projects/_tuning/gpu-plan}"; W1="${W1:-$G/w1/b}"; G6N="${G6N:-$G/w0/g6n}"; ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"; HIP="$ROOT/tools/gpu/w0/hip.sh"; CPU=(taskset -c 0-7 nice -n 19)
mkdir -p "$W1/inc/gpu"; for d in w0 w1; do ln -sfn "$ROOT/tools/gpu/$d" "$W1/inc/gpu/$d"; done; ln -sfn "$G6N/tools/gpu/dllequiv" "$W1/inc/gpu/dllequiv"; [[ -d "$W1/gen" ]] || python3 "$ROOT/tools/gpu/w0/patch_gen.py" "$G6N/native" "$W1/gen"
DEV=("$HIP" 7 -std=c++20 -O2 -mllvm -disable-lsr -ffp-contract=off -fno-gpu-flush-denormals-to-zero -Wno-unused-result "$@"); HOST=(g++ -std=c++23 -O2 -march=x86-64-v3 -ffp-contract=off -Wall -Wextra -Wno-misleading-indentation -Wno-parentheses -Wno-missing-field-initializers)
INC=(-I "$W1/gen" -I "$W1/inc" -I "$G6N/native")
"${CPU[@]}" "${DEV[@]}" "${INC[@]}" -c "$ROOT/tools/gpu/w1/${N}_dev.hip" -o "$W1/${OUTN}_dev.o" & a=$!
"${CPU[@]}" "${HOST[@]}" "${INC[@]}" -c "$ROOT/tools/gpu/w1/$N.cpp" -o "$W1/${OUTN}_host.o" & b=$!
for f in Curves Catalogue ClassCurves Score SpellWorth; do [[ -f "$W1/$f.o" ]] || "${CPU[@]}" "${HOST[@]}" "${INC[@]}" -c "$G6N/native/iaus/$f.cpp" -o "$W1/$f.o"; done
wait $a; wait $b; "$HIP" 7 "$W1/${OUTN}_dev.o" "$W1/${OUTN}_host.o" "$W1"/{Curves,Catalogue,ClassCurves,Score,SpellWorth}.o -pthread -o "$W1/$OUTN"
bash "$ROOT/tools/gpu/w0/scratch.sh" "$W1/$OUTN"
