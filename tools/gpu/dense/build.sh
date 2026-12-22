#!/usr/bin/env bash
# tools/gpu/dense/build.sh [extra device flags] -- decide_dev.hip (ROCm 7.2.4, -disable-lsr) + decide.cpp (g++) -> $DN/$OUTN. It runs smemcheck and the private memory
# check ITSELF and gives the program its name only when both pass ($OUTN.new until then).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"; DN="${DN:?the build folder, a durable one of your own}"; CPUS="${CPUS:-10-15}"; OUTN="${OUTN:-decide}"; HIP="$ROOT/tools/gpu/w0/hip.sh"; HERE="$ROOT/tools/gpu/dense"
"$HERE/host.sh"; rm -f "${DN:?}/${OUTN:?}"; CPU=(taskset -c "$CPUS" nice -n "${NICE:-19}"); INC=(-I "$DN/inc" -I "$ROOT/native")
"${CPU[@]}" "$HIP" 7 -std=c++20 -O2 -mllvm -disable-lsr -ffp-contract=off -fno-gpu-flush-denormals-to-zero -mllvm -amdgpu-function-calls=false -mllvm -amdgpu-inline-max-bb=0 -Wno-unused-result "$@" "${INC[@]}" -c "$HERE/decide_dev.hip" -o "$DN/${OUTN}_dev.o"
"${CPU[@]}" g++ -std=c++23 -O2 -march=x86-64-v3 -ffp-contract=off -DMFO_K_STD=1 -Wall -Wextra -Wno-misleading-indentation -Wno-parentheses -Wno-missing-field-initializers "${INC[@]}" -c "$HERE/decide.cpp" -o "$DN/${OUTN}_host.o"
"$HIP" 7 "$DN/${OUTN}_dev.o" "$DN/${OUTN}_host.o" "$DN"/{Curves,Catalogue,ClassCurves,Score,SpellWorth,Explain}.o -pthread -o "$DN/$OUTN.new"
"$HERE/smemcheck.sh" --selftest; LLVM_BIN="${LLVM_BIN:-/mnt/gaming/modlists/Projects/_tools/rocm-7.2.4/root/opt/rocm-7.2.4/llvm/bin}" "$HERE/smemcheck.sh" "$DN/$OUTN.new"
S="$(bash "$ROOT/tools/gpu/w0/scratch.sh" "$DN/$OUTN.new")"; echo "$S"; [[ -n "$S" ]] && ! grep -vq "private 0 " <<<"$S" || { echo "a kernel with private memory: refused"; exit 1; }
mv "$DN/$OUTN.new" "$DN/$OUTN"
