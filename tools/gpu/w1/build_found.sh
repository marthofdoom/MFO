#!/usr/bin/env bash
# tools/gpu/w1/build_found.sh -- the movement-window points bench (found) against slice G5c's tree (G5C, default _tuning/gpu-plan/w0/g5c), into $W1/found
set -euo pipefail
G="${GPUPLAN:-/mnt/gaming/modlists/Projects/_tuning/gpu-plan}"; W1="${W1:-$G/w1/b}"; G5C="${G5C:-$G/w0/g5c}"; ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"; HIP="$ROOT/tools/gpu/w0/hip.sh"; CPU=(taskset -c 0-7 nice -n 19)
mkdir -p "$W1/fi/gpu"; ln -sfn "$ROOT/tools/gpu/w0" "$W1/fi/gpu/w0"; ln -sfn "$ROOT/tools/gpu/w1" "$W1/fi/gpu/w1"; INC=(-I "$W1/fi" -I "$G5C/native" -I "$G5C/tools")
"${CPU[@]}" "$HIP" 7 -std=c++20 -O2 -mllvm -disable-lsr -ffp-contract=off -fno-gpu-flush-denormals-to-zero -Wno-unused-result "${INC[@]}" -c "$ROOT/tools/gpu/w1/found_dev.hip" -o "$W1/found_dev.o" & a=$!
"${CPU[@]}" g++ -std=c++23 -O2 -ffp-contract=off -pthread "${INC[@]}" -c "$ROOT/tools/gpu/w1/found.cpp" -o "$W1/found_host.o"; wait $a
"$HIP" 7 "$W1/found_dev.o" "$W1/found_host.o" -pthread -o "$W1/found"
bash "$ROOT/tools/gpu/w0/scratch.sh" "$W1/found"
