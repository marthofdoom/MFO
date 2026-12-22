#!/usr/bin/env bash
# tools/gpu/raycheck/build.sh <out dir> -- builds the ray check (GPU slice G5a): <out>/raycheck (portable K:: on the host, gfx1101 with the kernel's
# flags), <out>/raycheck_fma (the same host side, the device side built with contraction ON: the self-test, its answers must differ) and
# <out>/raycheck_std (MFO_K_STD, no device: writes the sim's own math's answers for the printed count)
set -euo pipefail
OUT="${1:?usage: build.sh <out dir>}"; ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"; P="$ROOT/tools/gpu/raycheck"
mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"; CPU=(taskset -c 0-7 nice -n 19); INC=(-I "$ROOT/native" -I "$ROOT/tools")
DEV=(hipcc --offload-arch=gfx1101 -std=c++20 -O2 -fno-gpu-flush-denormals-to-zero -mllvm -disable-lsr -Wall -I "$ROOT/native"); HOST=(g++ -std=c++23 -O2 -ffp-contract=off -pthread "${INC[@]}")
WARN=(-Wall -Wextra -Wno-misleading-indentation -Wno-parentheses)
pids=()
"${CPU[@]}" "${DEV[@]}" -ffp-contract=off -c "$P/raycheck_dev.hip" -o "$OUT/dev.o" & pids+=($!)
"${CPU[@]}" "${DEV[@]}" -ffp-contract=fast -c "$P/raycheck_dev.hip" -o "$OUT/dev_fma.o" & pids+=($!)
"${CPU[@]}" "${HOST[@]}" "${WARN[@]}" -c "$P/raycheck_host.cpp" -o "$OUT/host.o" & pids+=($!)
for f in EnvQuery PathSearch; do "${CPU[@]}" "${HOST[@]}" -c "$ROOT/native/iaus/$f.cpp" -o "$OUT/$f.o" & pids+=($!); done
printf '#include "RayCheck.h"\nnamespace RayCheck { const char* DevError() { return "no device"; } int DevInfo(char*, int) { return 1; } int DevPlace(const Env::ViewK&, const float*) { return 1; } int DevLanes() { return 0; } int DevWarm() { return 1; } int DevRun(int, const Query*, int, Row*, float*) { return 1; } }\n' > "$OUT/nodev.cpp"
"${CPU[@]}" "${HOST[@]}" -DMFO_K_STD=1 -I "$P" "$P/raycheck_host.cpp" "$OUT/nodev.cpp" "$ROOT/native/iaus/EnvQuery.cpp" "$ROOT/native/iaus/PathSearch.cpp" -o "$OUT/raycheck_std" & pids+=($!)
for p in "${pids[@]}"; do wait "$p"; done
for v in "" _fma; do "${CPU[@]}" hipcc --offload-arch=gfx1101 "$OUT/dev$v.o" "$OUT/host.o" "$OUT/EnvQuery.o" "$OUT/PathSearch.o" -pthread -o "$OUT/raycheck$v"; done
"$ROOT/tools/gpu/smemcheck.sh" "$OUT/raycheck" "$OUT/raycheck_fma"   # the compiler bug -disable-lsr is there for
