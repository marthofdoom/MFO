#!/usr/bin/env bash
# tools/gpu/w0/build.sh p1|w0 <out dir> [5|7] -- builds a bench: device half by hip.sh (7 by default), host half by g++. P1_TREE = a tree that has slice G6n's
# KGenerate.h and KDecide.h under native/ (P1 only).
set -euo pipefail
WHAT="$1"; OUT="$2"; V="${3:-7}"; ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"; P="$ROOT/tools/gpu/w0"; mkdir -p "$OUT"; rm -f "$OUT/${WHAT}_$V"; CPU=(taskset -c 0-7 nice -n 19)
FIX=(); [[ -n "${W0_FIX:-}" ]] && FIX=(-DW0_FIX="$W0_FIX"); LSR=(-mllvm -disable-lsr); [[ -n "${LSR_ON:-}" ]] && LSR=()
DEV=("$P/hip.sh" "$V" -std=c++20 -O2 "${LSR[@]}" ${EXTRA:-} -ffp-contract=off -fno-gpu-flush-denormals-to-zero -Wno-unused-result); HOST=(g++ -std=c++23 -O2 -march=x86-64-v3 -ffp-contract=off -pthread -Wall -Wextra -Wno-misleading-indentation -Wno-parentheses)
if [[ "$WHAT" == p1 ]]; then
    T="${P1_TREE:?P1_TREE = a tree with slice G6n}"; python3 "$P/patch_gen.py" "$T/native" "$OUT/gen"; mkdir -p "$OUT/inc/gpu"; ln -sfn "$P" "$OUT/inc/gpu/w0"; ln -sfn "$T/tools/gpu/dllequiv" "$OUT/inc/gpu/dllequiv"; INC=(-I "$OUT/gen" -I "$OUT/inc" -I "$T/native")
    pids=(); "${CPU[@]}" "${DEV[@]}" "${INC[@]}" -c "$P/p1_dev.hip" -o "$OUT/p1_dev$V.o" & pids+=($!)
    "${CPU[@]}" "${HOST[@]}" "${INC[@]}" -c "$P/p1_host.cpp" -o "$OUT/p1_host.o" & pids+=($!)
    OBJ=(); for f in Curves Catalogue ClassCurves Score SpellWorth; do [[ -f "$OUT/$f.o" ]] || "${CPU[@]}" "${HOST[@]}" -I "$T/native" -c "$T/native/iaus/$f.cpp" -o "$OUT/$f.o" & pids+=($!); OBJ+=("$OUT/$f.o"); done
    for p in "${pids[@]}"; do wait "$p"; done; "$P/hip.sh" "$V" "$OUT/p1_dev$V.o" "$OUT/p1_host.o" "${OBJ[@]}" -pthread -o "$OUT/p1_$V"
else
    "${CPU[@]}" "${DEV[@]}" "${FIX[@]}" -I "$ROOT/tools" -I "$ROOT/native" -c "$P/world_dev.hip" -o "$OUT/world_dev$V.o" & a=$!
    "${CPU[@]}" "${HOST[@]}" -I "$ROOT/tools" -I "$ROOT/native" -c "$P/world_host.cpp" -o "$OUT/world_host.o"; wait $a
    "$P/hip.sh" "$V" "$OUT/world_dev$V.o" "$OUT/world_host.o" -pthread -o "$OUT/w0_$V"
fi
