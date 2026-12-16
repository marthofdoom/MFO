#!/usr/bin/env bash
# tools/gpu/accept/g2.sh -- slice G2's acceptance (gpu-sim-plan.md 8.0 / 8): the kernel subset's foundation, unattended, resumable, one verdict.
#
# Launch detached, read only the verdict:
#   systemd-run --user --unit=mfo-gpu-g2-<sha8> --collect -p CPUQuota=800% <repo>/tools/gpu/accept/g2.sh --out <durable dir>
#   head -1 <durable dir>/VERDICT
# Never in /tmp. CPU work runs on cores 0-7 at nice 19. Every GPU launch is bounded (well under 20 ms).
# Resumable: <out>/steps/<step>.done holds the step's input hash; a re-launch skips a step whose hash is unchanged.
# Steps:
#   scope     the branch adds native/iaus/kernel/ and changes nothing else under native/ or tools/iaus_sim/ (nothing calls the subset yet,
#             so the DLL and the sim are untouched: their own CI / E1 have nothing to prove)
#   toolchain hipcc and rocminfo (gfx1101)
#   klint     tools/gpu/klint.py --selftest (every rule fires on its planted defect) then the tree: 0 findings
#   kcheck    tools/gpu/kcheck.sh: every kernel header + the instantiation unit on g++, hipcc (gfx1101) and MSVC (msvc-wine cl, the DLL's compiler)
#   build     the probe (tools/gpu/probe) on the new K::
#   kmath     G0's probe (b) RERUN on KCore.h's K:: (plan 8 G2 row): GPU vs host bit for bit on G2_KMATH_N inputs a function, accuracy against
#             glibc, and the host speed gate for the rewritten Pow and Hypot (at most 1.5x glibc); Pow's specials grid (47^2 pairs of
#             +-0 / subnormal / +-1 / +-inf / NaN / odd, even, non-integer and huge y) against glibc powf, check_specials_Pow (review F1)
#   kcore     Philox 4x32-10 known answers on host and device, G2_PHILOX_N counters device vs host bit for bit; InlineVec's overflow flag
#   harness   tools/iaus_harness/run.sh: 0 failed
# Knobs (env): G2_KMATH_N (1e8), G2_PHILOX_N (2^26), G2_BASE (merge-base with origin/main).
set -uo pipefail
OUTD=""; while [[ $# -gt 0 ]]; do case "$1" in --out) OUTD="$2"; shift 2;; *) echo "usage: g2.sh --out <dir>" >&2; exit 2;; esac; done
[[ -n "$OUTD" ]] || { echo "usage: g2.sh --out <dir>" >&2; exit 2; }
[[ "$OUTD" == /tmp/* ]] && { echo "g2.sh: --out must be durable, not /tmp" >&2; exit 2; }
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
SHA="$(git -C "$ROOT" rev-parse --short=8 HEAD)"
if [[ -n "$(git -C "$ROOT" status --porcelain --untracked-files=normal -- native tools)" ]]; then echo "g2.sh: refusing a dirty tree (the proofs build the working tree but are labelled with HEAD's SHA); commit first" >&2; exit 2; fi
mkdir -p "$OUTD"/{steps,logs,build}; OUTD="$(cd "$OUTD" && pwd)"
V="$OUTD/VERDICT"; rm -f "$V"
CPU=(taskset -c 0-7 nice -n 19)
KN="${G2_KMATH_N:-100000000}"; PN="${G2_PHILOX_N:-67108864}"
BASE="${G2_BASE:-$(git -C "$ROOT" merge-base HEAD origin/main)}"
P="$ROOT/tools/gpu/probe"; KH="$ROOT/native/iaus/kernel"

fail() { { echo "FAIL G2 $SHA: $1"; shift; for l in "$@"; do echo "$l"; done; } > "$V"; exit 1; }
hashof() { cat "$@" 2>/dev/null | sha256sum | cut -c1-16; }
# step <name> <input hash> <command...>: rc 0 = checks pass, 1 = a check failed (recorded, the run goes on), else the step itself broke (FAIL now)
step() { local n="$1" h="$2"; shift 2
    if [[ -f "$OUTD/steps/$n.done" && "$(sed -n 1p "$OUTD/steps/$n.done")" == "$h" ]]; then return 0; fi
    echo "[$(date -u +%FT%TZ)] step $n start" >> "$OUTD/logs/run.log"
    "$@" > "$OUTD/logs/$n.log" 2>&1; local rc=$?
    echo "[$(date -u +%FT%TZ)] step $n rc=$rc" >> "$OUTD/logs/run.log"
    if [[ $rc -gt 1 ]]; then fail "step $n broke (rc=$rc), see logs/$n.log" "$(tail -5 "$OUTD/logs/$n.log")"; fi
    printf '%s\n%s\n' "$h" "$rc" > "$OUTD/steps/$n.done"; }
rcof() { sed -n 2p "$OUTD/steps/$1.done" 2>/dev/null; }
kv() { awk -v k="$2" '$1==k { $1=""; sub(/^ /, ""); print; exit }' "$OUTD/$1"; }

# ── scope: only native/iaus/kernel/ is new under native/; tools/iaus_sim/ untouched ──
s_scope() { local d; d="$(git -C "$ROOT" diff --name-status "$BASE" HEAD -- native tools/iaus_sim)"
    echo "$d" > "$OUTD/scope.txt"; echo "$d"
    local bad; bad="$(grep -vE '^A[[:space:]]+native/iaus/kernel/' <<<"$d" | grep -v '^$')"
    [[ -z "$bad" ]] || { echo "outside the subset: $bad"; return 1; }; return 0; }
step scope "$BASE-$(git -C "$ROOT" rev-parse HEAD)" s_scope

s_toolchain() {
    { echo "hipcc $(hipcc --version 2>&1 | grep -m1 'HIP version')"; echo "gxx $(g++ --version | head -1)"; echo "glibc $(ldd --version | head -1)"
      echo "rocminfo_gfx $(rocminfo 2>&1 | grep -o 'gfx[0-9a-f]*' | sort -u | tr '\n' ' ')"; } > "$OUTD/toolchain.txt"
    rocminfo 2>&1 | grep -q gfx1101 || { echo "rocminfo does not list gfx1101"; return 1; }; return 0; }
step toolchain "$(hashof "$0")" s_toolchain
[[ "$(rcof toolchain)" == 0 ]] || fail "toolchain: rocminfo does not list gfx1101" "$(cat "$OUTD/toolchain.txt")"

s_klint() { "${CPU[@]}" python3 -I "$ROOT/tools/gpu/klint.py" --selftest || return 1; "${CPU[@]}" python3 -I "$ROOT/tools/gpu/klint.py" --root "$ROOT"; }
step klint "$(git -C "$ROOT" rev-parse HEAD)" s_klint

s_kcheck() { "$ROOT/tools/gpu/kcheck.sh" "$OUTD/kcheck"; local rc=$?; cat "$OUTD"/kcheck/kcheck.*.txt; return $rc; }
step kcheck "$(hashof "$KH"/*.h "$ROOT/tools/gpu/kcheck.sh")" s_kcheck

B="$OUTD/build"
s_build() ( set -e
    "${CPU[@]}" timeout 1800 hipcc --offload-arch=gfx1101 -std=c++20 -O2 -ffp-contract=off -fno-gpu-flush-denormals-to-zero -Wall -I "$ROOT/native" -c "$P/probe_dev.hip" -o "$B/dev.o"
    "${CPU[@]}" timeout 1800 g++ -std=c++23 -O2 -ffp-contract=off -pthread -Wall -Wextra -I "$ROOT/native" -c "$P/probe_host.cpp" -o "$B/host.o"
    "${CPU[@]}" timeout 1800 hipcc --offload-arch=gfx1101 "$B/dev.o" "$B/host.o" -pthread -o "$B/probe" )
step build "$(hashof "$P"/*.h "$P"/*.hip "$P"/*.cpp "$KH"/*.h "$0")" s_build
PH="$(hashof "$B/probe")"; PROBE=(timeout 3600 "${CPU[@]}" "$B/probe")

step kmath "$PH-$KN" "${PROBE[@]}" kmath "$OUTD/kmath.txt" "$KN"
step kcore "$PH-$PN" "${PROBE[@]}" kcore "$OUTD/kcore.txt" "$PN"

s_harness() { mkdir -p "$OUTD/harness"; TMPDIR="$OUTD/harness" "${CPU[@]}" timeout 3600 "$ROOT/tools/iaus_harness/run.sh"; local rc=$?
    local n; n="$(grep -oE '^[0-9]+ check\(s\) failed' "$OUTD/logs/harness.log" 2>/dev/null | tail -1)"; echo "harness $n rc=$rc" > "$OUTD/harness.txt"
    [[ $rc == 0 ]] && return 0 || return 1; }
step harness "$(git -C "$ROOT" rev-parse HEAD)" s_harness

# ── the verdict ──
FAILS=(); for s in scope toolchain klint kcheck build kmath kcore harness; do [[ "$(rcof $s)" == 0 ]] || FAILS+=("$s"); done
ALLC="$(grep -h '^check_' "$OUTD"/{kmath,kcore}.txt 2>/dev/null | grep -v ' PASS$' | head -8)"
KD="$(grep -h '^kmath_' "$OUTD/kmath.txt" 2>/dev/null | sed -E 's/^kmath_([A-Za-z0-9]+) gpu_vs_host_diffs=([0-9]+).*/\2/' | awk '{s+=$1} END {print s+0}')"
spd() { grep -h "^kmath_$1 " "$OUTD/kmath.txt" 2>/dev/null | sed -E 's/.*host_K_ns=([0-9.]+) host_glibc_ns=([0-9.]+).*/\1 \2/' | awk '{ printf "%.1f/%.1f ns (x%.2f)", $1, $2, $1/$2 }'; }
ulp() { grep -h "^kmath_$1 " "$OUTD/kmath.txt" 2>/dev/null | sed -E 's/.*maxulp_vs_glibc=([0-9]+).*/\1/'; }
KL="$(grep -h '^klint:' "$OUTD/logs/klint.log" 2>/dev/null | tail -1)"
KC="$(cat "$OUTD"/kcheck/kcheck.{gxx,hip,msvc}.txt 2>/dev/null | awk '{print $2"="$1}' | tr '\n' ' ')"
NUM="klint $(sed -E 's/^klint: //; s/ over .*//' <<<"$KL"), kcheck ${KC}, K:: bitwise diffs=${KD} over ${KN} x 10 fns, host Pow $(spd Pow) Hypot $(spd Hypot), Pow specials vs glibc: $(kv kmath.txt specials_Pow), Philox KAT+device==host over ${PN}: $(kv kcore.txt check_philox_device_equals_host), $(cat "$OUTD/harness.txt" 2>/dev/null)"
DET=( "scope (native + tools/iaus_sim vs $BASE): $(tr '\n' ' ' < "$OUTD/scope.txt" 2>/dev/null)"
      "toolchain: $(tr '\n' ' ' < "$OUTD/toolchain.txt" | cut -c1-300)"
      "klint: $(grep -h '^klint selftest' "$OUTD/logs/klint.log" 2>/dev/null | cut -c1-160); $KL"
      "kmath maxulp vs glibc: $(for f in Sqrt Hypot Exp Log Pow Sin Cos Atan2 Atan; do printf '%s=%s ' "$f" "$(ulp $f)"; done); GPU Pow $(grep -h '^kmath_Pow ' "$OUTD/kmath.txt" | grep -o 'gpu_Geval_s=[0-9.]*') (G0: 3.2)"
      "kcore: $(grep -h '^check_' "$OUTD/kcore.txt" 2>/dev/null | tr '\n' ' '), philox $(kv kcore.txt philox_gpu_Gblocks_s) G blocks/s on the GPU" )
if [[ ${#FAILS[@]} -eq 0 ]]; then { echo "PASS G2 $SHA: $NUM"; printf '%s\n' "${DET[@]}"; } > "$V"
else { echo "FAIL G2 $SHA: step(s) ${FAILS[*]} failed a check; $NUM"; [[ -n "$ALLC" ]] && echo "$ALLC"; printf '%s\n' "${DET[@]}"; } | head -21 > "$V"; fi
exit 0
