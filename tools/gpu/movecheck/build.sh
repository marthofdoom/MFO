#!/usr/bin/env bash
# tools/gpu/movecheck/build.sh -- build the movement pass's device replay (GPU slice G5c).
#   build.sh <out dir>    movecheck, and movecheck_fma: the same with -ffp-contract=fast on the device half (the self-test: it must differ).
# Host and device objects are compiled apart and linked by hipcc (RCCL's idiom). Contraction off, denormals on, K:: math on both halves.
set -euo pipefail
OUT="${1:?usage: build.sh <out dir>}"; ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"; P="$ROOT/tools/gpu/movecheck"
mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"; CPU=(taskset -c 0-7 nice -n 19); INC=(-I "$ROOT/native" -I "$ROOT/tools")
DEV=(hipcc --offload-arch=gfx1101 -std=c++20 -O2 -fno-gpu-flush-denormals-to-zero -mllvm -disable-lsr -Wall "${INC[@]}"); HOST=(g++ -std=c++23 -O2 -ffp-contract=off -pthread "${INC[@]}")
SRC=(Curves Catalogue ClassCurves Score Decide EnvQuery PathSearch EnvTrust Spots MovePass SpellWorth)
pids=()
"${CPU[@]}" "${DEV[@]}" -ffp-contract=off -c "$P/movecheck_dev.hip" -o "$OUT/dev.o" & pids+=($!)
"${CPU[@]}" "${DEV[@]}" -ffp-contract=fast -c "$P/movecheck_dev.hip" -o "$OUT/dev_fma.o" & pids+=($!)
"${CPU[@]}" "${HOST[@]}" -Wall -Wextra -Wno-misleading-indentation -Wno-parentheses -c "$P/movecheck_host.cpp" -o "$OUT/host.o" & pids+=($!)
OBJ=(); for f in "${SRC[@]}"; do "${CPU[@]}" "${HOST[@]}" -c "$ROOT/native/iaus/$f.cpp" -o "$OUT/$f.o" & pids+=($!); OBJ+=("$OUT/$f.o"); done
for p in "${pids[@]}"; do wait "$p"; done
for v in "" _fma; do "${CPU[@]}" hipcc --offload-arch=gfx1101 "$OUT/dev$v.o" "$OUT/host.o" "${OBJ[@]}" -pthread -o "$OUT/movecheck$v"; done
"$ROOT/tools/gpu/smemcheck.sh" "$OUT/movecheck" "$OUT/movecheck_fma"   # the compiler bug -disable-lsr is there for
