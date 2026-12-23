#!/usr/bin/env bash
# tools/gpu/b3/build.sh <win|...> <out dir> -- builds one bench of B3 and checks its device code: no kernel with more than 128 bytes of private memory (scratch.sh; the route search has 72 in its own text), no scalar load at an
# odd offset (smemcheck.sh). The program gets its name only when both pass. G5C = the tree whose kernel text and movecheck are used (this one)
set -euo pipefail
WHAT="$1"; OUT="$2"; ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"; G5C="${G5C:-$ROOT}"; HIP="$ROOT/tools/gpu/w0/hip.sh"; CPU=(taskset -c 8-15 nice -n 19)
mkdir -p "$OUT/fi/gpu"; for d in w0 w1 b3; do ln -sfn "$ROOT/tools/gpu/$d" "$OUT/fi/gpu/$d"; done; INC=(-I "$OUT/fi" -I "$G5C/native" -I "$G5C/tools")
"${CPU[@]}" "$HIP" 7 -std=c++20 -O2 -mllvm -disable-lsr -ffp-contract=off -fno-gpu-flush-denormals-to-zero -Wno-unused-result "${INC[@]}" -c "$ROOT/tools/gpu/b3/${WHAT}_dev.hip" -o "$OUT/${WHAT}_dev.o" & a=$!
"${CPU[@]}" g++ -std=c++23 -O2 -march=x86-64-v3 -ffp-contract=off -pthread "${INC[@]}" -c "$ROOT/tools/gpu/b3/$WHAT.cpp" -o "$OUT/${WHAT}_host.o" || { wait $a || true; exit 1; }; wait $a
"$HIP" 7 "$OUT/${WHAT}_dev.o" "$OUT/${WHAT}_host.o" -pthread -o "$OUT/$WHAT.new"
S="$(bash "$ROOT/tools/gpu/w0/scratch.sh" "$OUT/$WHAT.new")"; echo "$S"
if awk '{ if ($3 > 128) bad = 1 } END { exit !bad }' <<<"$S"; then echo "build: a kernel with more than 128 bytes of private memory: refused" >&2; exit 1; fi
LLVM_BIN="${ROCM7:-/mnt/gaming/modlists/Projects/_tools/rocm-7.2.4/root/opt/rocm-7.2.4}/llvm/bin" bash "$G5C/tools/gpu/smemcheck.sh" "$OUT/$WHAT.new"; mv "$OUT/$WHAT.new" "$OUT/$WHAT"
