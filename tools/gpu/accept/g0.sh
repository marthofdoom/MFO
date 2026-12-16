#!/usr/bin/env bash
# tools/gpu/accept/g0.sh -- slice G0's acceptance (gpu-sim-plan.md 8.0 / 8): the toolchain and the probes, unattended, resumable, one verdict.
#
# Launch detached, read only the verdict:
#   systemd-run --user --unit=mfo-gpu-g0-<sha8> --collect -p CPUQuota=400% <repo>/tools/gpu/accept/g0.sh --out <durable dir>
#   head -1 <durable dir>/VERDICT
# Never in /tmp. CPU work runs on cores 0-3 at nice 19 (a tuning round may own 4-15). Every GPU launch is bounded (about 20 ms at most).
# Resumable: <out>/steps/<step>.done holds the step's input hash; a re-launch skips a step whose hash is unchanged.
# Steps: toolchain, build, info (a), kmath (b), fp (c), desk (desktop under compute load), rays (d, the oracle's fixtures), rays_real (d, extracted
# places, informational), identity (the ordinary sim is byte for byte the base's: the maxima hooks are inert), simmax_build, simmax (e, the slot maxima).
# Knobs (env): G0_KMATH_N (1e8), G0_RAYS (262144), G0_RAYS_REAL (131072), G0_DESK_SEC (20), G0_DESK_MS (15), G0_SIMMAX_SEC (600 a family), G0_BASE (merge-base with origin/main).
set -uo pipefail
OUTD=""; while [[ $# -gt 0 ]]; do case "$1" in --out) OUTD="$2"; shift 2;; *) echo "usage: g0.sh --out <dir>" >&2; exit 2;; esac; done
[[ -n "$OUTD" ]] || { echo "usage: g0.sh --out <dir>" >&2; exit 2; }
[[ "$OUTD" == /tmp/* ]] && { echo "g0.sh: --out must be durable, not /tmp" >&2; exit 2; }
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
SHA="$(git -C "$ROOT" rev-parse --short=8 HEAD)"
[[ -f "$ROOT/tools/gpu/probe/RayK.h" ]] || { echo "g0.sh: G0's acceptance needs G0's probe copies (KMath.h, RayK.h), which G2 replaced with native/iaus/kernel/KCore.h; run it on a checkout of 86b5c689 (the K:: rerun is tools/gpu/accept/g2.sh)" >&2; exit 2; }
if [[ -n "$(git -C "$ROOT" status --porcelain --untracked-files=no -- native tools)" ]]; then echo "g0.sh: refusing a dirty tree (the proofs build the working tree but are labelled with HEAD's SHA); commit or stash first" >&2; exit 2; fi
mkdir -p "$OUTD"/{steps,logs,build}; OUTD="$(cd "$OUTD" && pwd)"
V="$OUTD/VERDICT"; rm -f "$V"
CPU=(taskset -c 0-3 nice -n 19)
KN="${G0_KMATH_N:-100000000}"; NR="${G0_RAYS:-262144}"; NRR="${G0_RAYS_REAL:-131072}"; DS="${G0_DESK_SEC:-20}"; DM="${G0_DESK_MS:-15}"; SMS="${G0_SIMMAX_SEC:-600}"
BASE="${G0_BASE:-$(git -C "$ROOT" merge-base HEAD origin/main)}"
P="$ROOT/tools/gpu/probe"; S="$ROOT/tools/iaus_sim"

fail() { { echo "FAIL G0 $SHA: $1"; shift; for l in "$@"; do echo "$l"; done; } > "$V"; exit 1; }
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

# ── toolchain: versions, gfx1101 seen by the runtime ──
s_toolchain() {
    { echo "date $(date -u +%FT%TZ)"; echo "kernel $(uname -r)"; echo "hipcc $(hipcc --version 2>&1 | grep -m1 'HIP version')"; echo "clang $(hipcc --version 2>&1 | grep -m1 'clang version')"
      echo "kfd $(ls -l /dev/kfd 2>&1)"; echo "groups $(id -nG)"
      echo "packages $(dpkg-query -W -f='${Package}=${Version} ' 'hipcc' 'rocminfo' 'rocm-smi' 'libamdhip64-dev' 'libamdhip64-5' 'rocm-device-libs*' 'libhsa-runtime64-1' 2>/dev/null)"
      echo "rocminfo_gfx $(rocminfo 2>&1 | grep -o 'gfx[0-9a-f]*' | sort -u | tr '\n' ' ')"
      echo "rocm_smi $(rocm-smi --showproductname --showmeminfo vram 2>&1 | grep -E 'Card series|VRAM Total Memory' | tr -s ' ' | tr '\n' ';')"
      echo "displays $(for c in /sys/class/drm/card*-*/status; do [[ "$(cat "$c")" == connected ]] && basename "$(dirname "$c")"; done | tr '\n' ' ')"; } > "$OUTD/toolchain.txt"
    rocminfo 2>&1 | grep -q gfx1101 || { echo "rocminfo does not list gfx1101"; return 1; }; return 0; }
step toolchain "$(hashof "$0")" s_toolchain
[[ "$(rcof toolchain)" == 0 ]] || fail "toolchain: rocminfo does not list gfx1101 (plan 5: install AMD's userspace, or HSA_OVERRIDE_GFX_VERSION=11.0.0)" "$(cat "$OUTD/toolchain.txt")"

# ── build the probe: device side by hipcc for gfx1101, host side by g++ (the sim's compiler) ──
B="$OUTD/build"; SRCH="$(hashof "$P"/*.h "$P"/*.hip "$P"/*.cpp "$ROOT"/native/iaus/EnvQuery.* "$ROOT"/native/iaus/PathSearch.cpp "$S"/Env.h "$ROOT"/tools/envextract/envfile.h "$0")"
s_build() ( set -e
    "${CPU[@]}" hipcc --offload-arch=gfx1101 -std=c++20 -O2 -ffp-contract=off -fno-gpu-flush-denormals-to-zero -Wall -c "$P/probe_dev.hip" -o "$B/dev.o"
    "${CPU[@]}" g++ -std=c++23 -O2 -ffp-contract=off -pthread -Wall -Wextra -Wno-misleading-indentation -Wno-parentheses -I "$ROOT/native" -I "$ROOT/tools" -c "$P/probe_host.cpp" -o "$B/host.o"
    for f in EnvQuery PathSearch; do "${CPU[@]}" g++ -std=c++23 -O2 -pthread -I "$ROOT/native" -I "$ROOT/tools" -c "$ROOT/native/iaus/$f.cpp" -o "$B/$f.o"; done   # the sim's own flags (run.sh)
    "${CPU[@]}" hipcc --offload-arch=gfx1101 "$B/dev.o" "$B/host.o" "$B/EnvQuery.o" "$B/PathSearch.o" -pthread -o "$B/probe" )
step build "$SRCH" s_build
PH="$(hashof "$B/probe")"; PROBE=(timeout 1800 "${CPU[@]}" "$B/probe")

step info  "$PH" "${PROBE[@]}" info "$OUTD/info.txt"
step kmath "$PH-$KN" "${PROBE[@]}" kmath "$OUTD/kmath.txt" "$KN"
step fp    "$PH" "${PROBE[@]}" fp "$OUTD/fp.txt"
s_desk() { local t0; t0="$(date '+%F %T')"; "${PROBE[@]}" desk "$OUTD/desk.txt" "$DS" "$DM"; local rc=$?
    local k; k="$(journalctl -k --since "$t0" --no-pager 2>&1)"
    if grep -q "No journal files\|insufficient permissions\|not seeing messages" <<<"$k"; then echo "kernel_log unreadable" >> "$OUTD/desk.txt"
    else local bad; bad="$(grep -iE 'amdgpu.*(timeout|ring .* reset|gpu reset|fault)' <<<"$k" | head -3)"; echo "kernel_log_amdgpu_faults $(grep -ciE 'amdgpu.*(timeout|ring .* reset|gpu reset|fault)' <<<"$k")" >> "$OUTD/desk.txt"
         [[ -n "$bad" ]] && { echo "check_kernel_log FAIL $bad" >> "$OUTD/desk.txt"; return 1; }; fi
    return $rc; }
step desk "$PH-$DS-$DM" s_desk

# ── rays: the oracle's world (the strict movement fixtures, mode-* and gen-*), and extracted places ──
ENVD="${MFO_SIM_ENV_DIR:-$S/envs}"
mapfile -t FIX < <(ls "$ENVD"/mode-*.mfoenv "$ENVD"/gen-*.mfoenv 2>/dev/null | sort)
[[ ${#FIX[@]} -gt 0 ]] || fail "rays: no mode-*/gen-* fixtures under $ENVD"
step rays "$PH-$NR-$(hashof "${FIX[@]}")" "${PROBE[@]}" rays "$OUTD/rays.txt" "$NR" "${FIX[@]}"
CACHE="${MFO_ENV_CACHE:-$HOME/.cache/mfo-env}"
mapfile -t REAL < <(python3 -I - "$CACHE" <<'PY'
import json, sys, os
root = sys.argv[1]
try: j = json.load(open(os.path.join(root, "index.json")))
except Exception: sys.exit(0)
envs = sorted(j["sets"].get("Vanilla", {}).get("envs", []), key=lambda e: e["id"])
for cls in ("interior_large_multilevel", "exterior_wide_open", "interior_narrow"):
    for e in envs:
        if e["class"] == cls: print(os.path.join(root, e["file"])); break
PY
)
if [[ ${#REAL[@]} -gt 0 ]]; then step rays_real "$PH-$NRR-$(hashof "${REAL[@]}")" "${PROBE[@]}" rays "$OUTD/rays_real.txt" "$NRR" "${REAL[@]}"
else echo "no extracted library at $CACHE" > "$OUTD/rays_real.txt"; fi

# ── identity: with the maxima hooks OFF (the ordinary build) the sim is byte for byte the base's. Paths are normalised (run.sh bakes the
#    checkout's path into __FILE__ and SIM_ENV_DIR), everything else is run.sh's own build ──
s_identity() ( set -e
    local I="$OUTD/ident"; rm -rf "$I"; mkdir -p "$I/basesrc"
    git -C "$ROOT" archive "$BASE" native tools | tar -x -C "$I/basesrc"
    for side in base branch; do local src="$ROOT"; [[ $side == base ]] && src="$I/basesrc"
        SIM_OUT="$I/$side" SIM_ENV_DIR=/g0/envs SIM_CXXFLAGS="-ffile-prefix-map=$src=/g0/root -ffile-prefix-map=$I/$side.patch=/g0/patch -ffile-prefix-map=$I/$side.gen=/g0/gen" \
            "${CPU[@]}" "$src/tools/iaus_sim/run.sh" --print-choosable > "$I/$side.out" 2>&1
    done
    local a b; a="$(sha256sum < "$I/base" | cut -c1-64)"; b="$(sha256sum < "$I/branch" | cut -c1-64)"
    echo "base $BASE $a"; echo "branch $SHA $b"
    { echo "base_sha256 $a"; echo "branch_sha256 $b"; } > "$OUTD/identity.txt"
    [[ "$a" == "$b" ]] || exit 1 )
step identity "$BASE-$(git -C "$ROOT" rev-parse HEAD)" s_identity

# ── (e) the slot maxima: the sim built with -DMFO_SIM_MAXIMA, every family bounded, one thread each, four at a time on cores 0-3 ──
SM="$OUTD/simmax"; mkdir -p "$SM"
s_simmax_build() { SIM_OUT="$SM/sim" SIM_CXXFLAGS="-DMFO_SIM_MAXIMA $P/sim_maxima_new.cpp" "${CPU[@]}" "$S/run.sh" --print-choosable; }
step simmax_build "$(git -C "$ROOT" rev-parse HEAD)-$(hashof "$P/SimMaxima.h" "$P/sim_maxima_new.cpp")" s_simmax_build
FAM=(
  "plain|--seed 1 --fights 2 --rating 0 --class-oracle 0 --gap-scenarios 0"
  "classes-beta1|--seed 2 --classes beta1 --fights 1 --rating 1 --class-oracle 0 --gap-scenarios 0"
  "field|--scenario field --seed 1 --fights 2 --rating 0 --class-oracle 0 --gap-scenarios 0"
  "class-oracle-v3|--seed 3 --fights 1 --rating 0 --class-oracle 1 --gap-scenarios 1"
  "oracle-v4-strict|--world v4 --position-road strict --seed 1 --fights 1 --rating 0 --class-oracle 1 --gap-scenarios 0 --oracle-k 2 --oracle-h 4 --classes archer,knight,evoker"
  "mode-oracle-archer|--mode-test --mode-oracle --mode-class archer --mode-n 1 --mode-fights 2"
  "mode-oracle-knight|--mode-test --mode-oracle --mode-class knight --mode-n 1 --mode-fights 2"
  "mode-gen|--mode-test --mode-source gen --mode-n 2 --mode-fights 4 --mode-class archer"
  "places-v4|--world v4 --position-road strict --env-set Vanilla --seed 1 --fights 1 --rating 0 --class-oracle 1 --gap-scenarios 0 --oracle-k 2 --oracle-h 4 --classes knight,evoker"
)
s_simmax() { local pids=() names=() i=0
    rm -f "$SM"/max.*
    for f in "${FAM[@]}"; do local n="${f%%|*}" a="${f#*|}"
        # shellcheck disable=SC2086
        ( cd "$SM" && MFO_SIM_MAXIMA_OUT="$SM/max.$n" timeout "$SMS" taskset -c $((i % 4)) nice -n 19 "$SM/sim" --no-json --threads 1 $a > "$SM/$n.out" 2>&1; echo "$?" > "$SM/$n.rc" ) &
        pids+=($!); names+=("$n"); i=$((i + 1))
        if [[ ${#pids[@]} -ge 4 ]]; then wait "${pids[0]}"; pids=("${pids[@]:1}"); fi
    done
    wait
    local bad=0; for n in "${names[@]}"; do local rc; rc="$(cat "$SM/$n.rc")"; ls "$SM"/max."$n".* >/dev/null 2>&1 || { echo "family $n wrote no counters (rc=$rc)"; bad=1; }
        [[ "$rc" == 0 || "$rc" == 124 ]] || { echo "family $n exited rc=$rc: $(tail -2 "$SM/$n.out")"; bad=1; }; done
    python3 -I - "$SM" "${names[@]}" > "$OUTD/simmax.txt" <<'PY' || bad=1
import sys, glob, os
d, names = sys.argv[1], sys.argv[2:]
tot, per = {}, {}
for n in names:
    m = {}
    for f in glob.glob(os.path.join(d, "max.%s.*" % n)):
        if f.endswith(".tmp"): continue
        for line in open(f):
            k, v = line.split(); v = int(v)
            m[k] = max(m.get(k, 0), v) if k != "copy_bytes_min" else (min(m[k], v) if m.get(k) and v else max(m.get(k, 0), v))
    per[n] = m
    for k, v in m.items():
        if k == "copy_bytes_min": tot[k] = min(tot[k], v) if tot.get(k) and v else max(tot.get(k, 0), v)
        else: tot[k] = max(tot.get(k, 0), v)
keys = ["bodies", "ctl", "fx_per_body", "fx_all_bodies", "spellReady_per_body", "burst_per_body", "lit_per_body", "pairLvl_per_body", "shots", "hazards", "hazardHits", "areas",
        "commanded", "late", "occluders", "doors", "xs_streams", "cand_actions", "cand_postures", "cand_moveOnly", "spots_pool", "move_members", "ray_asks_window",
        "copy_bytes_max", "copy_bytes_min", "sizeof_Fight", "sizeof_Body", "sizeof_Ctl", "steps_seen", "copies_seen"]
print("ALL " + " ".join("%s=%d" % (k, tot.get(k, 0)) for k in keys))
for n in names: print("family_%s " % n + " ".join("%s=%d" % (k, per[n].get(k, 0)) for k in keys))
PY
    return $bad; }
step simmax "$(hashof "$SM/sim")-$SMS-$(printf '%s;' "${FAM[@]}" | sha256sum | cut -c1-8)" s_simmax

# ── the verdict ──
FAILS=(); for s in toolchain info kmath fp desk rays identity simmax; do [[ "$(rcof $s)" == 0 ]] || FAILS+=("$s"); done
[[ -f "$OUTD/steps/rays_real.done" && "$(rcof rays_real)" != 0 ]] && FAILS+=("rays_real")
ALLC="$(grep -h '^check_' "$OUTD"/{info,kmath,fp,desk,rays,rays_real}.txt 2>/dev/null | grep -v ' PASS$' | head -8)"
KD="$(grep -h '^kmath_' "$OUTD/kmath.txt" | sed -E 's/^kmath_([A-Za-z0-9]+) gpu_vs_host_diffs=([0-9]+).*/\2/' | awk '{s+=$1} END {print s+0}')"
RV="$(python3 -I -c 'import sys; print("%.3g" % float(sys.argv[1]))' "$(kv rays.txt cast_per_s_gpu)")"
RH="$(python3 -I -c 'import sys; print("%.3g" % float(sys.argv[1]))' "$(kv rays.txt cast_per_s_host16_estimate)")"
RR="$(python3 -I -c 'import sys; print("%.1f" % float(sys.argv[1]))' "$(kv rays.txt cast_gpu_over_host16_estimate)")"
SMALL="$(sed -n 1p "$OUTD/simmax.txt" 2>/dev/null | tr ' ' '\n' | grep -E '^(bodies|fx_per_body|spellReady_per_body|cand_actions|spots_pool|copy_bytes_max)=' | tr '\n' ' ')"
NUM="hip $(grep -o 'HIP version: [0-9.]*' "$OUTD/toolchain.txt" | cut -d' ' -f3) gfx1101=$(kv info.txt arch), K:: bitwise diffs=$KD over $KN x 10 fns, rays/s gpu=$RV cpu16est=$RH (x$RR), fp64/fp32=$(kv fp.txt fp64_over_fp32), maxima: $SMALL"
DET=( "toolchain: $(grep -E '^(hipcc|packages|rocminfo_gfx|displays)' "$OUTD/toolchain.txt" | tr '\n' ' ' | cut -c1-400)"
      "fp: fp32 $(kv fp.txt fp32_fma_gflops) GFLOPS, fp64 $(kv fp.txt fp64_fma_gflops) GFLOPS, launch+sync mean $(kv fp.txt launch_sync_mean_us) us p99 $(kv fp.txt launch_sync_p99_us) us"
      "desk: $(kv desk.txt launches) launches at ${DM} ms target, p50 $(kv desk.txt kernel_ms_p50) p99 $(kv desk.txt kernel_ms_p99) max $(kv desk.txt kernel_ms_max) ms, kernel log faults $(if grep -q '^kernel_log unreadable' "$OUTD/desk.txt"; then echo 'UNREADABLE (not checked)'; else kv desk.txt kernel_log_amdgpu_faults; fi)"
      "rays (fixtures): host1 $(kv rays.txt cast_per_s_host1) host4 $(kv rays.txt cast_per_s_host4) gpu $(kv rays.txt cast_per_s_gpu)/s; nearest host4 $(kv rays.txt nearest_per_s_host4) gpu $(kv rays.txt nearest_per_s_gpu)/s"
      "rays (places): $(kv rays_real.txt cast_per_s_host4) host4, $(kv rays_real.txt cast_per_s_gpu) gpu, x$(kv rays_real.txt cast_gpu_over_host16_estimate) over host16 est"
      "copy vs original: cast verdicts differ $(kv rays.txt copy_vs_orig_cast_by_differs), t bits differ $(kv rays.txt copy_vs_orig_cast_t_differs), nearest tri differ $(kv rays.txt copy_vs_orig_nearest_tri_differs), NearestTri projected points differ (ungated, K::Hypot vs hypotf) $(kv rays.txt copy_vs_orig_nearest_on_differs) fixtures / $(kv rays_real.txt copy_vs_orig_nearest_on_differs) places"
      "identity: $(tr '\n' ' ' < "$OUTD/identity.txt" 2>/dev/null)"
      "simmax: $(sed -n 1p "$OUTD/simmax.txt" 2>/dev/null | cut -c1-600)" )
if [[ ${#FAILS[@]} -eq 0 ]]; then { echo "PASS G0 $SHA: $NUM"; printf '%s\n' "${DET[@]}"; } > "$V"
else { echo "FAIL G0 $SHA: step(s) ${FAILS[*]} failed a check; $NUM"; [[ -n "$ALLC" ]] && echo "$ALLC"; printf '%s\n' "${DET[@]}"; } | head -21 > "$V"; fi
exit 0
