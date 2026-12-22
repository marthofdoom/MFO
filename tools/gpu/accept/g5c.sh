#!/usr/bin/env bash
# tools/gpu/accept/g5c.sh -- slice G5c's acceptance (Docs/research/2026-12/gpu-g5-plan.md section 7): the movement pass as one text (kernel/KMovePass.h),
# its host side (iaus/MovePass.cpp), the shadow pass of the sim and the device replay (movecheck); and MFO-B1025 to B1029, B1020. The DLL, the sim and
# the harness give the numbers they gave before.
#
# Launch detached, read only the verdict:
#   systemd-run --user --unit=mfo-gpu-g5c-<sha8> --collect -p CPUQuota=800% <repo>/tools/gpu/accept/g5c.sh --out <durable dir>
#   head -1 <durable dir>/VERDICT
# Never in /tmp. CPU work runs on cores 0-7 at nice 19 (never touches _tuning/rounds).
# Resumable: <out>/steps/<step>.done holds the step's input hash; a re-launch skips a step whose hash is unchanged (the verdict names it), and the E1
# step keeps one .done per job. Steps that need nothing of each other run side by side (`bg`); the verdict waits for all of them, and a step that broke or
# left no result fails it.
# Steps (those marked = are g5b.sh's, on this slice's files):
#   scope =   regen = (gen_pass.py + its hand-written heads)   klint =   kcheck = (+ unit kg5c_use)   harness =   plant = (+ G5c's rows)   knob =   build =
#   e1 =   compare =   msvc =   raycheck =   probe =   prof =   caps =   timing =
#             (klint: nothing the base does not have. plant: its --selftest first, then every row, G6n's too, and the shuffle line of g6n.sh. raycheck: two places a run, an extracted one alone)
#   dllequiv = and G5c's probe (MoveProbe.inc): whole windows base vs new, view5c, overflow5c, carves, and G6n's lines (view6n .. shuffle6l)
#   golden    golden_move.txt is the base's and move_rows --write writes the same bytes
#   shadow    every E1 job on the sim whose movement pass is run twice (run.sh SIM_SHADOW_PASS=1), host's and kernel's: 0 differences, 0 refusals, the output is
#             the base's, and the fill of every list (shadow.txt, all jobs together)
#   movecheck the 42 golden windows and the first 2,000 of two shadow jobs on the GPU against the host: 0 differences; ns a window; a launch over 20 ms fails
#             (one lane, one unit: 60 ms, printed on its own); a build with contraction on must differ. --measure is information, in runs of its own: a part the card
#             has no memory for says so and fails nothing
# Every run on the card goes through card(): the card lock, the sensor guard, its seconds in card.txt. No limit here turns into a pass: a run that was cut off fails
# its step (timeouts are wall time and wide; plant.sh's are CPU time).
# Knobs (env): G5C_BASE (merge-base with origin/main), G5C_PAR (E1 jobs in parallel, 4), G5C_FUZZ_CASES (50000), G5C_FUZZ_SEEDS (1 2 3 4), G5C_KN
# (100000000), G5C_GEN (the movers' dir, /mnt/gaming/modlists/Projects/_agentlogs/mfo/gpu-g5c-scripts), G5C_PLACES (extracted places; default: three of
# the local cache, the first by id of three classes).
set -uo pipefail
OUTD=""; while [[ $# -gt 0 ]]; do case "$1" in --out) OUTD="$2"; shift 2;; *) echo "usage: g5c.sh --out <dir>" >&2; exit 2;; esac; done
[[ -n "$OUTD" ]] || { echo "usage: g5c.sh --out <dir>" >&2; exit 2; }
[[ "$OUTD" == /tmp/* ]] && { echo "g5c.sh: --out must be durable, not /tmp" >&2; exit 2; }
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
SHA="$(git -C "$ROOT" rev-parse --short=8 HEAD)"; HEADF="$(git -C "$ROOT" rev-parse HEAD)"
if [[ -n "$(git -C "$ROOT" status --porcelain --untracked-files=normal -- native tools)" ]]; then echo "g5c.sh: refusing a dirty tree (the proofs build the working tree but are labelled with HEAD's SHA); commit first" >&2; exit 2; fi
mkdir -p "$OUTD"/{steps,logs,build,tmp}; OUTD="$(cd "$OUTD" && pwd)"
V="$OUTD/VERDICT"; rm -f "$V"; cd "$OUTD" || exit 2   # a run that drops a file drops it here
export TMPDIR="$OUTD/tmp"
# cl.exe writes its PDBs through one mspdbsrv.exe a machine, which dies with the systemd unit that started it: another agent's build ended and this one's failed with
# C1090 (2026-12-21 23:57:50). An endpoint of its own gives this run a server of its own
export _MSPDBSRV_ENDPOINT_="g5c-$SHA"
CPU=(taskset -c 0-7 nice -n 19)
BASE="${G5C_BASE:-$(git -C "$ROOT" merge-base HEAD origin/main)}"; PAR="${G5C_PAR:-4}"
FCASES="${G5C_FUZZ_CASES:-50000}"; FSEEDS="${G5C_FUZZ_SEEDS:-1 2 3 4}"
KN="${G5C_KN:-100000000}"
B="$OUTD/build"; S="$ROOT/tools/iaus_sim"; KH="$ROOT/native/iaus/kernel"
GEN="${G5C_GEN:-/mnt/gaming/modlists/Projects/_agentlogs/mfo/gpu-g5c-scripts}"
BINS=(base new fast)

# card <name> <command...>: a run on the card, alone (the lock is held while a game runs: it waits) and under the sensor guard (85 C, or no sensor: stopped, exit
# 85). guard.sh stands under `timeout`, so game_pause.py never stops the shell that watches the heat. The seconds of every run are in card.txt,
# from the guard's own samples: this shell can be stopped by a game while the run ends, and its clock would count the game
LOCK="${G5C_LOCK:-/mnt/gaming/modlists/Projects/_tuning/gpu-plan/card.lock}"
card() { local n="$1" rc; shift; ( flock 9 || exit 90; timeout "${G5C_CARD_S:-600}" "$ROOT/tools/gpu/w0/guard.sh" "$OUTD/logs/guard.$n.log" "${CPU[@]}" "$@" 9>&-; rc=$?; echo "card $n rc=$rc $(awk 'NR == 1 { a = $1 } $1 + 0 > 0 { b = $1 } END { printf "%d", b - a }' "$OUTD/logs/guard.$n.log") s" | tee -a "$OUTD/card.txt"; exit $rc ) 9>>"$LOCK"; }

fail() { { echo "FAIL G5c $SHA: $1"; shift; for l in "$@"; do echo "$l"; done; } | head -28 > "$V"; exit 1; }
hashof() { cat "$@" 2>/dev/null | sha256sum | cut -c1-16; }
# step <name> <input hash> <command...>: rc 0 = checks pass, 1 = a check failed, more = the step itself broke. Each is recorded in steps/ (a background
# step runs in a subshell, so nothing is kept in a variable); need <step> stops the run when a later step cannot do without it
rm -f "$OUTD"/steps/*.skip
step() { local n="$1" h="$2"; shift 2
    if [[ -f "$OUTD/steps/$n.done" && "$(sed -n 1p "$OUTD/steps/$n.done")" == "$h" && "$(sed -n 2p "$OUTD/steps/$n.done")" == 0 ]]; then
        echo "skipped (unchanged inputs, ${h:0:24})" > "$OUTD/steps/$n.skip"; echo "[$(date -u +%FT%TZ)] step $n skipped" >> "$OUTD/logs/run.log"; return 0; fi
    rm -f "$OUTD/steps/$n.done"; echo "[$(date -u +%FT%TZ)] step $n start" >> "$OUTD/logs/run.log"
    "$@" > "$OUTD/logs/$n.log" 2>&1; local rc=$?
    echo "[$(date -u +%FT%TZ)] step $n rc=$rc" >> "$OUTD/logs/run.log"
    printf '%s\n%s\n' "$h" "$rc" > "$OUTD/steps/$n.done"; }
bg() { step "$@" & }
need() { [[ "$(rcof "$1")" == 0 ]] || { wait; fail "step $1 failed or broke (rc=$(rcof "$1")), later steps need it, see logs/$1.log" "$(tail -5 "$OUTD/logs/$1.log")"; }; }
rcof() { sed -n 2p "$OUTD/steps/$1.done" 2>/dev/null; }
kv() { awk -v k="$2" '$1==k { $1=""; sub(/^ /, ""); print; exit }' "$OUTD/$1"; }
# orskip <step> <text>: the text, or (MFO-B1006) the step's skip note when the text is empty, or "missing"
orskip() { if [[ -n "$2" ]]; then printf '%s' "$2"; elif [[ -f "$OUTD/steps/$1.skip" ]]; then cat "$OUTD/steps/$1.skip"; else printf 'missing'; fi; }

# ── scope: G5c touches only these (MAP / docs are outside native/ and tools/) ──
ALLOWED='^(native/iaus/(MovePass\.cpp|PartyPicture\.h)|native/iaus/kernel/(KCore|KList|KMovePass|KMoveTypes|KTrust|KTypes)\.h|tools/iaus_sim/(MoveWorld\.h|Oracle\.h|ShadowPass\.h|run\.sh)|tools/gpu/.*)$'
s_scope() { local d; d="$(git -C "$ROOT" diff --name-status "$BASE" HEAD -- native tools)"
    echo "$d" > "$OUTD/scope.txt"; echo "$d"
    local bad; bad="$(awk '{print $NF}' <<<"$d" | grep -vE "$ALLOWED" | grep -v '^$')"
    [[ -z "$bad" ]] || { echo "outside G5c's files: $bad"; return 1; }; return 0; }
step scope "$BASE-$HEADF-$(hashof "$0")" s_scope

# ── regen: the moved bodies are only the logged substitutions (the movers re-run at BASE give this commit's files byte for byte) ──
REGEN_FILES=(native/iaus/MovePass.cpp native/iaus/PartyPicture.h native/iaus/kernel/K{Core,List,MovePass,MoveTypes,Trust,Types}.h)
s_regen() { local d="$OUTD/regen"; rm -rf "$d"; mkdir -p "$d"
    git clone -q --no-checkout "$ROOT" "$d/repo" && git -C "$d/repo" checkout -q "$BASE" || { echo "clone at $BASE failed"; return 2; }
    mkdir "$d/gen" && cp "$GEN"/* "$d/gen/" || return 2   # the mover writes its log beside itself
    python3 -I "$d/gen/gen_pass.py" "$d/repo" > "$d/gen_pass.txt" || { echo "gen_pass.py failed (a substitution count changed?)"; tail -5 "$d/gen_pass.txt"; return 2; }
    local bad=0 f; for f in "${REGEN_FILES[@]}"; do
        if cmp -s "$d/repo/$f" "$ROOT/$f"; then echo "regen same $f"; else echo "regen DIFFERS $f"; bad=1; fi; done
    echo "regen ${#REGEN_FILES[@]} files, $(sed -nE 's/^gen_pass: ([0-9]+) substitutions.*/\1/p' "$d/gen_pass.txt") substitutions, bad=$bad"; rm -rf "$d/repo"; return $bad; }
step regen "$BASE-$HEADF-$(hashof "$GEN"/*.py "$GEN"/*.txt "$GEN"/hdr_* "$GEN"/host_*)" s_regen

# main's W0 / W1 benches (tools/gpu/w0, w1) carry findings of their own, so the step is: no finding the base does not have (line numbers dropped), none in a kernel file
s_klint() { local d="$OUTD/klint" t; rm -rf "$d"; mkdir -p "$d/base"; "${CPU[@]}" python3 -I "$ROOT/tools/gpu/klint.py" --selftest || return 1
    git -C "$ROOT" archive "$BASE" native tools | tar -x -C "$d/base" || return 2
    "${CPU[@]}" python3 -I "$ROOT/tools/gpu/klint.py" --root "$d/base" > "$d/base.txt" 2>&1; "${CPU[@]}" python3 -I "$ROOT/tools/gpu/klint.py" --root "$ROOT" > "$d/new.txt" 2>&1; rm -rf "$d/base"
    for t in base new; do [[ "$(grep -c '^klint: ' "$d/$t.txt")" == 1 ]] || { echo "klint broke on $t"; tail -3 "$d/$t.txt"; return 2; }; grep -v '^klint' "$d/$t.txt" | sed -E 's/:[0-9]+: /: /' | LC_ALL=C sort > "$d/$t.sorted"; done
    LC_ALL=C comm -13 "$d/base.sorted" "$d/new.sorted" > "$d/added.txt"; grep -h '^native/' "$d/new.sorted" > "$d/native.txt"
    echo "$(grep '^klint: ' "$d/new.txt"), $(wc -l < "$d/added.txt") the base does not have, $(wc -l < "$d/native.txt") in native/"; cat "$d/added.txt" "$d/native.txt"
    [[ ! -s "$d/added.txt" && ! -s "$d/native.txt" ]]; }
step klint "$BASE-$HEADF-$(hashof "$0")" s_klint

s_kcheck() { "$ROOT/tools/gpu/kcheck.sh" "$OUTD/kcheck"; local rc=$?; cat "$OUTD"/kcheck/kcheck.*.txt; return $rc; }
bg kcheck "$(hashof "$KH"/*.h "$ROOT/tools/gpu/kcheck.sh")" s_kcheck

# ── plant: the fuzz sees a defect in every moved function (tools/gpu/dllequiv/plant.sh, the g++ twin) ──
# first its own test: a row that hangs, crashes or leaves early must not count. A run's limit is CPU time, so a pause or a loaded machine is no failure and no catch
s_plant() { local rc r; export PAR="${G5C_PLANT_PAR:-6}"; "${CPU[@]}" "$ROOT/tools/gpu/dllequiv/plant.sh" --selftest "$ROOT" "$OUTD/plant-self" || return 1
    "${CPU[@]}" "$ROOT/tools/gpu/dllequiv/plant.sh" "$ROOT" "$OUTD/plant" 5000; rc=$?
    # MFO-B1022's ruling (g6n.sh): a ComboEdgeOf that depends on the map's order is seen by the shuffle check itself, not only by the hash
    for r in last mean; do grep -E '^shuffle6l cases [1-9][0-9]* wrong [1-9]' "$OUTD/plant/learn-combo-order-$r/out.txt" || { echo "MISSED learn-combo-order-$r: the shuffle line is clean"; rc=1; }; done
    return $rc; }
bg plant "$HEADF-$(hashof "$ROOT"/tools/gpu/dllequiv/*)" s_plant

s_harness() { mkdir -p "$OUTD/harness"; TMPDIR="$OUTD/harness" "${CPU[@]}" timeout 3600 "$ROOT/tools/iaus_harness/run.sh"; local rc=$?
    local n; n="$(grep -oE '^[0-9]+ check\(s\) failed' "$OUTD/logs/harness.log" 2>/dev/null | tail -1)"; echo "harness $n rc=$rc" > "$OUTD/harness.txt"
    [[ $rc == 0 ]] && return 0 || return 1; }
bg harness "$HEADF" s_harness

# ── golden: the 42 golden windows were not rewritten, and writing them again gives the same bytes ──
s_golden() { local d="$OUTD/golden" H="$ROOT/tools/iaus_harness"; rm -rf "$d"; mkdir -p "$d"; git -C "$ROOT" diff --exit-code --stat "$BASE" HEAD -- tools/iaus_harness || { echo "the harness moved"; return 1; }
    cp "$H/golden_move.txt" "$d/golden_move.txt"
    "${CPU[@]}" g++ -std=c++23 -O2 -DMFO_K_STD=1 -DMOVE_STANDALONE -I "$ROOT/native" "$ROOT"/native/iaus/{Curves,Catalogue,ClassCurves,Score,Decide,EnvQuery,PathSearch,EnvTrust,Spots,MovePass,SpellWorth}.cpp "$H/move_rows.cpp" -o "$d/move_rows" || return 2
    "${CPU[@]}" "$d/move_rows" "$d/golden_move.txt" --write || return 1
    cmp "$H/golden_move.txt" "$d/golden_move.txt" || return 1; echo "golden $(grep -c '^case' "$d/golden_move.txt") windows, the same bytes written again"; }
bg golden "$HEADF" s_golden

# ── build: base from an archive of BASE, new and fast from this (clean) tree ──
s_build() ( set -e
    rm -rf "$B"; mkdir -p "$B/basesrc"
    git -C "$ROOT" archive "$BASE" native tools | tar -x -C "$B/basesrc"
    one() { local n="$1" src="$2"; shift 2; env SIM_OUT="$B/$n" "$@" "${CPU[@]}" "$src/tools/iaus_sim/run.sh" --print-choosable > "$B/$n.build.log" 2>&1 || { echo "build $n failed:"; tail -5 "$B/$n.build.log"; return 1; }; }
    one base "$B/basesrc" & one new "$ROOT" & one fast "$ROOT" SIM_OPT=fast & one shadow "$ROOT" SIM_SHADOW_PASS=1 &
    local bad=0; for j in $(jobs -p); do wait "$j" || bad=1; done
    for n in "${BINS[@]}"; do [[ -x "$B/$n" ]] || { echo "no binary $n"; bad=2; }; echo "$n $(sha256sum < "$B/$n" | cut -c1-16)"; done
    [[ -x "$B/shadow" ]] || { echo "no binary shadow"; bad=2; }
    [[ $bad == 0 ]] || exit 2 )
step build "$BASE-$HEADF" s_build
need build
BH="$(for n in "${BINS[@]}"; do sha256sum < "$B/$n" | cut -c1-16; done | tr '\n' '-')"

# ── knob: the knobs G4c1 moved into native/iaus/kernel/ still reach the binary through const_probe.sh; run.sh's patch dir carries the kernel ──
KNOBS=("kPressCount|kernel/KReposition.h|2|3" "kCloseSlack|kernel/KReposition.h|1.15|1.30" "kMinimumFrac|kernel/KReposition.h|0.4|0.5"
       "kRangeVeto|kernel/KGenerate.h|1.15|1.30")
# run.sh makes these references to sim globals (--set const.<name>) in its patch copy of the kernel header: header|knobs|count
RUNKNOBS=("KReposition.h|kCloseSlack|kMinimumFrac|2" "KGenerate.h|kRangeVeto|1")
s_knob() { local d="$OUTD/knob"; rm -rf "$d"; mkdir -p "$d"; local bad=0 k n f v v1 v2 h h1 h2   # local: step() keeps its own n / h (dynamic scope)
    for k in "${KNOBS[@]}"; do IFS='|' read -r n f v1 v2 <<<"$k"
        for v in "$v1" "$v2"; do
            "${CPU[@]}" "$S/const_probe.sh" "$n" "$v" "$d/$n.$v" > "$d/$n.$v.log" 2>&1 || { echo "const_probe $n=$v failed"; tail -5 "$d/$n.$v.log"; return 2; }
            grep -qE "$n = ${v}f?;" "$d/$n.$v.patch/iaus/$f" || { echo "the copy's $f does not carry $n = $v"; bad=1; }
        done
        local h1 h2; h1="$(sha256sum < "$d/$n.$v1" | cut -c1-16)"; h2="$(sha256sum < "$d/$n.$v2" | cut -c1-16)"
        echo "const_probe $n $v1 -> $h1, $v2 -> $h2"
        [[ "$h1" != "$h2" ]] || { echo "$n: the two variants are the same binary: the kernel rewrite was ignored"; bad=1; }
    done
    for h in "$KH"/*.h; do local pc="$B/new.patch/iaus/kernel/$(basename "$h")" rk="" rn="" r
        for r in "${RUNKNOBS[@]}"; do [[ "${r%%|*}" == "$(basename "$h")" ]] && { rk="${r#*|}"; rn="${rk##*|}"; rk="${rk%|*}"; }; done
        if [[ -n "$rk" ]]; then   # the runtime knobs are references there; every other line is the header's
            cmp -s <(grep -vE "\b($rk) = " "$h") <(grep -vE "\b($rk) = " "$pc") || { echo "run.sh's patch $(basename "$h") differs beyond its knobs"; bad=1; }
            [[ "$(grep -cE "const float& ($rk) = SimKnob_" "$pc")" == "$rn" ]] || { echo "run.sh's patch $(basename "$h") does not carry its $rn runtime knob(s) ($rk)"; bad=1; }
        else cmp -s "$h" "$pc" || { echo "run.sh's patch dir lacks or differs from kernel/$(basename "$h")"; bad=1; }; fi
    done
    echo "knob bad=$bad"; return $bad; }
bg knob "$BASE-$HEADF-$(hashof "$0")" s_knob

# ── dllequiv: the DLL's compiler on the moved code, base vs this commit, bit for bit ──
FZ="$OUTD/dllequiv"
s_dllequiv() { local bad=0; rm -rf "$FZ"; mkdir -p "$FZ"
    local D="$ROOT/tools/gpu/dllequiv"
    for c in msvc gxx; do
        "$D/build.sh" "$B/basesrc" "$FZ/base-$c" "$c" > "$FZ/build-base-$c.log" 2>&1 || { echo "build base $c failed"; tail -5 "$FZ/build-base-$c.log"; return 2; }
        "$D/build.sh" "$ROOT" "$FZ/new-$c" "$c" > "$FZ/build-new-$c.log" 2>&1 || { echo "build new $c failed"; tail -5 "$FZ/build-new-$c.log"; return 2; }
        cmp -s "$FZ/base-$c/fill.sig" "$FZ/new-$c/fill.sig" || { echo "the two trees' Facts differ: $(cat "$FZ/base-$c/fill.sig") vs $(cat "$FZ/new-$c/fill.sig")"; bad=1; }
    done
    local same=0 diff=0 vbad=0
    local pids=() p
    for s in $FSEEDS; do for t in base new; do   # a seed's two trees at once, both compilers
        ( WINEDEBUG=-all "${CPU[@]}" timeout 21600 wine "$FZ/$t-msvc/fuzz.exe" "$FCASES" "$s" > "$FZ/$t-msvc.s$s.txt" 2> "$FZ/$t-msvc.s$s.err" || { echo "wine $t seed $s failed"; exit 2; } ) & pids+=($!)
        ( "${CPU[@]}" timeout 21600 "$FZ/$t-gxx/fuzz" "$FCASES" "$s" > "$FZ/$t-gxx.s$s.txt" 2> "$FZ/$t-gxx.s$s.err" || { echo "gxx $t seed $s failed"; exit 2; } ) & pids+=($!)
    done; done
    for p in "${pids[@]}"; do wait "$p" || return 2; done
    for s in $FSEEDS; do
        for c in msvc gxx; do   # G4b / G4c1: on this commit the views give the real structs' bits (stderr; a missing line fails too)
            grep -qE '^view cases [0-9]+ mismatches 0 default_mismatches 0' "$FZ/new-$c.s$s.err" || { vbad=1; bad=1; echo "$c seed $s VIEW: $(grep -h '^view' "$FZ/new-$c.s$s.err" || echo 'no view line')"; }
            grep -qE $'^view4c cases [1-9][0-9]* mismatches 0\r?$' "$FZ/new-$c.s$s.err" || { vbad=1; bad=1; echo "$c seed $s VIEW4C: $(grep -h '^view4c ' "$FZ/new-$c.s$s.err" || echo 'no view4c line')"; }
            grep -qE $'^view4c2 cases [1-9][0-9]* mismatches 0\r?$' "$FZ/new-$c.s$s.err" || { vbad=1; bad=1; echo "$c seed $s VIEW4C2: $(grep -h '^view4c2' "$FZ/new-$c.s$s.err" || echo 'no view4c2 line')"; }
            grep -qE $'^overflow4c2 cases [1-9][0-9]* overflowed [1-9][0-9]* wrong 0\r?$' "$FZ/new-$c.s$s.err" \
                || { vbad=1; bad=1; echo "$c seed $s OVERFLOW4C2: $(grep -h '^overflow4c2' "$FZ/new-$c.s$s.err" || echo 'no overflow4c2 line')"; }
            local want; for want in '^view5a cases [1-9][0-9]* mismatches 0 refused 0' '^overflow5a cases [1-9][0-9]* refused [1-9][0-9]* wrong 0' '^list5a cases [1-9][0-9]* wrong 0' '^view5b cases [1-9][0-9]* mismatches 0 refused 0 octants_full [1-9][0-9]* exits_cut [1-9]' '^overflow5b cases [1-9][0-9]* refused [1-9][0-9]* wrong 0' '^list5b cases [1-9][0-9]* wrong 0' '^sorttie 0 nan' \
                '^view5c cases [1-9][0-9]* mismatches 0 refused 0 copies [1-9][0-9]* carves [1-9][0-9]* carve_wrong 0' '^overflow5c cases [1-9][0-9]* refused [1-9][0-9]* wrong 0' '^list5c cases [1-9][0-9]* wrong 0' \
                '^view6n cases [1-9][0-9]* mismatches 0 refused 0 open [1-9][0-9]* cluster [1-9][0-9]*' '^overflow6n cases [1-9][0-9]* wrong 0 refused( [1-9][0-9]*){12}' '^ask6n cases [1-9][0-9]* wrong 0 refused [1-9]' '^view6l cases [1-9][0-9]* mismatches 0 refused 0 copies [1-9]' '^overflow6l cases [1-9][0-9]* wrong 0 refused( [1-9][0-9]*){2}' '^shuffle6l cases [1-9][0-9]* wrong 0 moved [1-9]'; do
                [[ "$c" == msvc && "$want" == ^sorttie* ]] && continue   # counted by the g++ build only (MFO_SORT_CHECK)
                grep -qE "$want" "$FZ/new-$c.s$s.err" || { vbad=1; bad=1; echo "$c seed $s VIEW5A: want $want: $(grep -hE "^${want:1:6}" "$FZ/new-$c.s$s.err" | head -1)"; }; done
            if cmp -s "$FZ/base-$c.s$s.txt" "$FZ/new-$c.s$s.txt"; then same=$((same + 1)); echo "$c seed $s same: $(tail -1 "$FZ/new-$c.s$s.txt")"
            else diff=$((diff + 1)); bad=1; echo "$c seed $s DIFFERS: base $(tail -1 "$FZ/base-$c.s$s.txt") | new $(tail -1 "$FZ/new-$c.s$s.txt")"; fi
        done
    done
    { echo "dllequiv_runs_same $same"; echo "dllequiv_runs_differ $diff"; echo "dllequiv_cases $FCASES x seeds ($FSEEDS)"
      echo "dllequiv_coverage $(grep -h '^coverage' "$FZ"/new-msvc.s*.txt | head -1)"; echo "dllequiv_facts $(cat "$FZ/new-msvc/fill.sig")"
      echo "dllequiv_g4b $(grep -h '^g4b answers' "$FZ"/new-msvc.s*.txt | head -1)"; echo "dllequiv_g4c1 $(grep -h '^g4c1 answers' "$FZ"/new-msvc.s*.txt | head -1)"
      echo "dllequiv_g4c2 $(grep -h '^g4c2 cases' "$FZ"/new-msvc.s*.txt | head -1)"; echo "dllequiv_overflow $(grep -h '^overflow4c2' "$FZ"/new-msvc.s*.err | head -1 | tr -d '\r')"
      echo "dllequiv_g5a $(grep -h '^g5a cases' "$FZ"/new-msvc.s*.txt | head -1 | tr -d '\r')"
      echo "dllequiv_g5b $(grep -h '^g5b cases' "$FZ"/new-msvc.s*.txt | head -1 | tr -d '\r')"
      echo "dllequiv_g5c $(grep -h '^g5c cases' "$FZ"/new-msvc.s*.txt | head -1 | tr -d '\r')"
      echo "dllequiv_views $( [[ $vbad == 0 ]] && echo 'views == structs' || echo 'VIEW MISMATCH'): $(grep -hE '^(view|overflow5[bc]|list5b|overflow6|ask6n|shuffle6l)' "$FZ"/new-msvc.s1.err | tr -d '\r' | tr '\n' ';')"; } > "$OUTD/dllequiv.txt"
    return $bad; }
bg dllequiv "$BASE-$HEADF-$FCASES-$FSEEDS-$(hashof "$ROOT"/tools/gpu/dllequiv/*)" s_dllequiv

# ── msvc: the whole DLL with the local msvc-wine toolchain ──
s_msvc() { "${CPU[@]}" timeout 7200 /mnt/gaming/modlists/Projects/_toolchains/mfo-localbuild.sh "$ROOT" "$OUTD/msvc-build"; local rc=$?
    local dll; dll="$(find "$OUTD/msvc-build" -maxdepth 2 -name '*.dll' | head -1)"
    echo "msvc rc=$rc dll=${dll##*/} sha256=$( [[ -n "$dll" ]] && sha256sum < "$dll" | cut -c1-16)" > "$OUTD/msvc.txt"
    [[ $rc == 0 ]] && return 0 || return 1; }
bg msvc "$HEADF" s_msvc

# ── raycheck: the same rays, points, walks and routes on the host's view, the kernel's view and the GPU ──
RAY="$OUTD/raycheck"
s_raycheck() { rm -rf "$RAY"; mkdir -p "$RAY"; "$ROOT/tools/gpu/raycheck/build.sh" "$RAY" || return 2
    local -a F=("$S"/envs/*.mfoenv) X=(); local c="$HOME/.cache/mfo-env/Vanilla" r
    if [[ -n "${G5C_PLACES:-}" ]]; then read -r -a X <<<"$G5C_PLACES"
    else for r in interior_large_multilevel exterior_wide_open interior_narrow; do X+=("$(ls "$c/Vanilla.$r."*.mfoenv 2>/dev/null | LC_ALL=C sort | head -1)"); done; fi
    local p; for p in "${X[@]}"; do [[ -f "$p" ]] || { echo "an extracted place is missing: '$p'"; return 1; }; done
    local -a A=(--rays 200000 --points 50000 --segs 100000 --paths 20000)
    # two places a run and the large extracted ones alone, so that one run holds the card for a minute at most (ten took 60 to 207 s, four up to 77); every group has its own verdict line
    local -a P; local g k ng=0 rc=0 rf; P=("${F[@]}" "${X[@]}"); : > "$RAY/raycheck.txt"
    for ((g = 0; g < ${#P[@]}; g += k)); do ng=$((ng + 1)); k=1; ((g < ${#F[@]})) && k=$((${#F[@]} - g < 2 ? ${#F[@]} - g : 2))
        "${CPU[@]}" timeout 7200 "$RAY/raycheck_std" "$RAY/std.out" "${A[@]}" --std-write "$RAY/std.bin" "${P[@]:g:k}" || { echo "raycheck_std failed"; return 2; }
        card "raycheck$ng" "$RAY/raycheck" "$RAY/part.txt" "${A[@]}" --std "$RAY/std.bin" "${P[@]:g:k}" || rc=1
        cat "$RAY/part.txt" >> "$RAY/raycheck.txt"; rm -f "$RAY/std.bin" "$RAY/part.txt"; done
    cat "$RAY/raycheck.txt"; [[ "$(grep -c '^verdict PASS' "$RAY/raycheck.txt")" == "$ng" ]] || rc=1
    card raycheck_fma "$RAY/raycheck_fma" "$RAY/fma.txt" --rays 20000 --points 5000 --segs 5000 --paths 1000 --expect-diff "${X[@]}"; rf=$?
    sed 's/^/contraction /' "$RAY/fma.txt"; echo "raycheck places ${#F[@]} + ${#X[@]} in $ng runs rc=$rc contraction rc=$rf"
    [[ $rc == 0 && $rf == 0 ]] || return 1; tail -1 "$RAY/raycheck.txt" | grep -q '^verdict PASS' || return 1; }

s_probe() { local d="$OUTD/probe" P="$ROOT/tools/gpu/probe"; rm -rf "$d"; mkdir -p "$d"
    "${CPU[@]}" hipcc --offload-arch=gfx1101 -std=c++20 -O2 -ffp-contract=off -fno-gpu-flush-denormals-to-zero -mllvm -disable-lsr -Wall -I "$ROOT/native" -c "$P/probe_dev.hip" -o "$d/dev.o" || return 2
    "${CPU[@]}" g++ -std=c++23 -O2 -ffp-contract=off -pthread -Wall -Wextra -I "$ROOT/native" -c "$P/probe_host.cpp" -o "$d/host.o" || return 2
    "${CPU[@]}" hipcc --offload-arch=gfx1101 "$d/dev.o" "$d/host.o" -pthread -o "$d/probe" || return 2; "$ROOT/tools/gpu/smemcheck.sh" --selftest && "$ROOT/tools/gpu/smemcheck.sh" "$d/probe" || return 2
    card probe "$d/probe" kmath "$d/kmath.txt" "$KN" Trunc Acos; local rc=$?; cat "$d/kmath.txt"; [[ $rc -le 1 ]] || return 2
    [[ "$(grep -cE '^kmath_(Trunc|Acos) gpu_vs_host_diffs=0 ' "$d/kmath.txt")" == 2 && "$(grep -cE '^check_.* PASS$' "$d/kmath.txt")" -ge 5 ]] || return 1
    ! grep -qE '^check_.* FAIL' "$d/kmath.txt"; }
# the GPU steps one after the other (their timings mean something only alone on the device)
{ step raycheck "$HEADF-$(hashof "$0")" s_raycheck; step probe "$HEADF-$KN" s_probe; } &

# ── prof: the profile build links and still sees the geometry's calls ──
s_prof() { SIM_PROF=1 SIM_OUT="$B/prof" "${CPU[@]}" "$ROOT/tools/iaus_sim/run.sh" --print-choosable > "$OUTD/logs/prof.build.log" 2>&1 || { tail -5 "$OUTD/logs/prof.build.log"; return 1; }
    "${CPU[@]}" "$B/prof" --no-json --threads 4 --world v4 --position-road strict --move-caps strict --classes archer --seeds 1 --fights 2 > /dev/null 2> "$OUTD/prof.txt" || return 1
    local bad=0 n; for n in NearestTri TriAt WalkLine CastRay FindPath; do
        local c; c="$(awk -v n="$n" '$1=="PROF" && $2==n { print $3 }' "$OUTD/prof.txt")"; echo "prof $n calls ${c:-none}"; [[ "${c:-0}" -gt 0 ]] || bad=1; done
    return $bad; }
bg prof "$HEADF-$(hashof "$0")" s_prof

# ── E1 jobs (name <TAB> args; @B@ = this job's --baseline file, @D@ = its --oracle-dump file): g1.sh's set ──
L="$HOME/.cache/mfo-list-balance/Tuxborn.sim.json"
W4="--world v4 --env-set all --env-hold train --books field --consumables on"
GAP="--fights 1 --rating 0 --class-oracle 1 --gap-scenarios 0 --gap-dump --oracle-subject-only $W4 --spell-regret --oracle-prune target --oracle-pair 0.10 --oracle-nmin 4"
MO="--mode-test --mode-oracle --mode-class archer --mode-n 1 --mode-fights 3 --move-caps strict --oracle-prune target --oracle-pair 0.10 --oracle-nmin 4 --oracle-order-pair 0"
JOBS="$OUTD/e1.jobs"; : > "$JOBS"
J() { printf '%s\t%s\n' "$1" "$2" >> "$JOBS"; }
J v2         "--utility v1 --world v2 --classes beta1"
J v3         "--utility v1 --classes beta1"
J v4         "--world v4 --classes beta1 --seeds 1,2"
J v4list     "--world v4 --list $L --potion-worth legacy --env-set Tuxborn --env-hold train --books field --classes knight,archer,evoker --seeds 1"
J point      "--world v4 --position-road point --classes knight,archer,evoker --seeds 1,2"
J strict     "--world v4 --position-road strict --move-caps strict --classes knight,archer,evoker,healer --seeds 1,2"
J strictkite "--world v4 --position-road strict --move-caps strict,kite --classes knight,archer,evoker --seeds 1"
J orc_off    "--world v4 --seed 1 --fights 1 --rating 0 --class-oracle 1 --gap-scenarios 0 --gap-dump --oracle-subject-only --oracle-ceiling 32 --classes knight,archer,evoker"
J orc_strict "--world v4 --position-road strict --move-caps strict --seed 1 --fights 1 --rating 0 --class-oracle 1 --gap-scenarios 0 --gap-dump --oracle-subject-only --oracle-ceiling 16 --oracle-prune target --oracle-pair 0.10 --oracle-nmin 4 --classes knight,archer,evoker"
J modetest   "--mode-test --move-caps strict --mode-n 24 --mode-fights 8"
J modegen    "--mode-test --mode-source gen --move-caps strict --mode-n 8 --mode-fights 8"
J spot       "--spot-test --spot-fights 8"
J unit       "--mode-unit"
J util       "--util-test"
J bl.v4          "--world v4 --classes beta1 --seeds 1 --baseline @B@"
J bl.point       "--world v4 --position-road point --classes knight,archer,evoker,healer --seeds 1 --baseline @B@"
J bl.strict      "--world v4 --position-road strict --move-caps strict --classes knight,archer,evoker,healer,warrior --seeds 1 --baseline @B@"
J bl.strictkite  "--world v4 --position-road strict --move-caps strict,kite --classes knight,archer,evoker --seeds 1 --baseline @B@"
for c in knight archer mage healer; do J "dump.$c" "--seed 6001 --classes $c $GAP --oracle-dump @D@"; done
J dump.modeoracle "$MO --oracle-dump @D@"

run1() {   # run1 <bin> <threads> <name> <args>: one job, its own .done
    local d="$OUTD/e1/$1-t$2"; mkdir -p "$d"; local o="$d/$3"
    [[ -f "$o.done" ]] && return 0
    local a="${4//@B@/$o.baseline}"; a="${a//@D@/$o.dump}"; rm -f "$o.baseline" "$o.dump"
    # shellcheck disable=SC2086
    taskset -c 0-7 nice -n 19 "$B/$1" --no-json --threads "$2" $a > "$o.out" 2> "$o.err"; echo "$?" > "$o.rc"; : > "$o.done"; }
export -f run1; export OUTD B
s_e1() {
    rm -rf "$OUTD/e1.prev"; [[ -f "$OUTD/e1/.hash" && "$(cat "$OUTD/e1/.hash")" != "$BH" ]] && mv "$OUTD/e1" "$OUTD/e1.prev"   # rebuilt binaries: start over
    mkdir -p "$OUTD/e1"; echo "$BH" > "$OUTD/e1/.hash"
    while IFS=$'\t' read -r n a; do for t in 1 8; do for b in "${BINS[@]}"; do printf '%s\t%s\t%s\t%s\n' "$b" "$t" "$n" "$a"; done; done; done < "$JOBS" \
      | awk -F'\t' '{ print ($3 ~ /^(orc_|dump\.|modetest|modegen)/ ? 0 : 1) "\t" $0 }' | sort -s -k1,1n | cut -f2- \
      | xargs -d '\n' -P "$PAR" -I{} bash -c 'IFS=$'"'"'\t'"'"' read -r b t n a <<<"$1"; run1 "$b" "$t" "$n" "$a"' _ {}
    local nr=0; for f in "$OUTD"/e1/*/*.rc; do [[ "$(cat "$f")" == 0 ]] || { echo "rc $(cat "$f"): $f"; nr=$((nr + 1)); }; done
    [[ $nr == 0 ]] || return 1; return 0; }
step e1 "$BH-$(hashof "$JOBS")" s_e1

s_compare() { python3 -I - "$OUTD" "$S" "$JOBS" > "$OUTD/e1.txt" <<'PY'
import os, re, sys
outd, simdir, jobs = sys.argv[1], sys.argv[2], sys.argv[3]
sys.path.insert(0, simdir)
from store import norm_output
names = [l.split("\t", 1)[0] for l in open(jobs).read().splitlines() if l]
def norm(p):
    if not os.path.exists(p): return None
    t = norm_output(open(p, errors="replace").read())
    t = re.sub(r"\bbin=[0-9a-fA-F]+", "bin=X", t)
    t = re.sub(r"[0-9.]+ ms each", "X ms each", t); t = re.sub(r"wall [0-9.]+ s", "wall X s", t)
    t = re.sub(r"(MOVECOST .*?fights)\s+[0-9.]+ ms a fight\s+[0-9.]+ ms a window \(worst [0-9.]+\)", r"\1 X ms a fight X ms a window (worst X)", t)   # host time
    t = t.replace(outd, "<OUT>")
    t = re.sub(r"<OUT>/e1/[a-z]+-t[18]/", "<OUT>/e1/<bin>/", t)
    return t
val = order = same = missing = 0; rows = []
for b in ("new", "fast"):
    for n in names:
        for t in ("1", "8"):
            for ext in ("out", "baseline", "dump"):
                pa, pb = "%s/e1/base-t%s/%s.%s" % (outd, t, n, ext), "%s/e1/%s-t%s/%s.%s" % (outd, b, t, n, ext)
                a, c = norm(pa), norm(pb)
                if a is None and c is None: continue
                if a is None or c is None: missing += 1; rows.append("MISSING %s %s t=%s %s" % (b, n, t, ext)); continue
                if a == c: same += 1; continue
                if sorted(a.split("\n")) == sorted(c.split("\n")): order += 1; rows.append("ORDER-ONLY %s %s t=%s %s" % (b, n, t, ext)); continue
                val += 1; la, lc = a.split("\n"), c.split("\n")
                k = next((i for i in range(min(len(la), len(lc))) if la[i] != lc[i]), min(len(la), len(lc)))
                rows.append("VALUE-DIFF %s %s t=%s %s first at line %d: base %r | %s %r" % (b, n, t, ext, k + 1, la[k][:120] if k < len(la) else "<end>", b, lc[k][:120] if k < len(lc) else "<end>"))
b18 = []
for n in names:
    a, c = norm("%s/e1/base-t1/%s.out" % (outd, n)), norm("%s/e1/base-t8/%s.out" % (outd, n))
    if a is not None and c is not None and a != c: b18.append(n + ("(order)" if sorted(a.split("\n")) == sorted(c.split("\n")) else "(VALUES)"))
print("e1_jobs %d" % len(names))
print("e1_compared %d" % (same + order + val + missing))
print("e1_same %d" % same); print("e1_order_only %d" % order); print("e1_value_diffs %d" % val); print("e1_missing %d" % missing)
print("base_1_vs_8_differs %s" % (" ".join(b18) or "none"))
for r in rows: print(r)
sys.exit(1 if (val or missing) else 0)
PY
}
step compare "$BH-$(hashof "$JOBS")-$(hashof "$0")" s_compare

# ── shadow: the E1 jobs with the pass run twice. After E1: it is compared with the base's output ──
SHD="$OUTD/shadow"
MOVES='^(point|strict|strictkite|orc_strict|modetest|modegen|spot|bl\.point|bl\.strict|bl\.strictkite|dump\.modeoracle)$'   # the jobs that run the pass: each must report
shadow1() {   # <name> <args>
    local o="$SHD/$1" a="${2//@B@/$SHD/$1.baseline}"; a="${a//@D@/$SHD/$1.dump}"; [[ -f "$o.done" ]] && return 0; rm -f "$o".*
    [[ "$1" == strict || "$1" == modetest ]] && export SIM_SHADOW_RECORD="$SHD/$1.windows"
    # shellcheck disable=SC2086
    taskset -c 0-7 nice -n 19 "$B/shadow" --no-json --threads 8 $a > "$o.out" 2> "$o.err"; echo "$?" > "$o.rc"; : > "$o.done"; }
export -f shadow1; export SHD
s_shadow() { mkdir -p "$SHD"; local h; h="$(sha256sum < "$B/shadow" | cut -c1-16)"; [[ -f "$SHD/.hash" && "$(cat "$SHD/.hash")" == "$h" ]] || { rm -rf "$SHD"; mkdir -p "$SHD"; echo "$h" > "$SHD/.hash"; }
    xargs -d '\n' -P "$PAR" -I{} bash -c 'IFS=$'"'"'\t'"'"' read -r n a <<<"$1"; shadow1 "$n" "$a"' _ {} < "$JOBS"
    python3 -I "$ROOT/tools/gpu/movecheck/shadow_table.py" "$OUTD" "$S" "$JOBS" "$MOVES" > "$OUTD/shadow.txt"; local rc=$?; cat "$OUTD/shadow.txt"; return $rc; }
step shadow "$BH-$(sha256sum < "$B/shadow" | cut -c1-16)-$(hashof "$JOBS" "$0" "$ROOT/tools/gpu/movecheck/shadow_table.py")" s_shadow

wait   # every background step: the device and the CPU are free, so the ns a window mean something
MCK="$OUTD/movecheck"
s_movecheck() { rm -rf "$MCK"; mkdir -p "$MCK"; "$ROOT/tools/gpu/movecheck/build.sh" "$MCK" || return 2; local G="$ROOT/tools/iaus_harness/golden_move.txt" bad=0
    local n; for n in strict modetest; do
        card "movecheck_$n" "$MCK/movecheck" "$MCK/$n.txt" --golden "$G" --windows "$SHD/$n.windows" --lanes 1024,4096,16384 || bad=1
        card "measure_$n" "$MCK/movecheck" "$MCK/$n.measure.txt" --golden "$G" --windows "$SHD/$n.windows" --measure || bad=1; done
    card movecheck_fma "$MCK/movecheck_fma" "$MCK/fma.txt" --golden "$G" --windows "$SHD/strict.windows" --expect-diff || bad=1
    grep -qE '^replay windows 2042 differences [1-9][0-9]* refused 0 ' "$MCK/fma.txt" || bad=1   # they differ in their answers, not by lanes that gave up
    local f; for f in strict modetest; do grep -q '^replay windows 2042 differences 0 refused 0 ' "$MCK/$f.txt" && tail -1 "$MCK/$f.txt" | grep -q '^verdict PASS' || bad=1; done; tail -1 "$MCK/fma.txt" | grep -q '^verdict PASS' || bad=1
    return $bad; }
step movecheck "$HEADF-$(cat "$SHD"/*.windows | sha256sum | cut -c1-16)-$(hashof "$0")" s_movecheck


# ── caps: Generate's lists at the capacities CapsFor derives from the board ──
s_caps() { local bad=0 c s f; for c in msvc gxx; do for s in $FSEEDS; do f="$FZ/new-$c.s$s.err"
        grep -qE '^caps5a cases [1-9][0-9]* refused 0 fullest [0-9.]+ boards [1-9][0-9]* mismatches 0 too_small [1-9][0-9]* refused [1-9][0-9]* scratch [1-9][0-9]* wrong 0' "$f" || { bad=1; echo "$c seed $s: $(grep -h '^caps5a' "$f" || echo 'no caps5a line')"; }
        grep -qE '^terms5a wrong 0,' "$f" || { bad=1; echo "$c seed $s: $(grep -h '^terms5a' "$f" || echo 'no terms5a line')"; }
        grep -qE '^g5a boards [1-9][0-9]* .* named 3 wrong 0' "${f%.err}.txt" || { bad=1; echo "$c seed $s: $(grep -h '^g5a boards' "${f%.err}.txt")"; }
    done; done
    grep -h '^g5a boards' "$FZ"/new-msvc.s1.txt | tr -d '\r'; grep -h '^caps5a\|^terms5a' "$FZ"/new-msvc.s1.err | tr -d '\r'; echo "caps bad=$bad"; return $bad; }
step caps "$HEADF-$FCASES-$FSEEDS-$(hashof "$0")" s_caps

# ── timing: alone on the machine as far as this script goes, interleaved ──
GKINDS=("gmage|--seed 6001 --classes mage $GAP" "garcher|--seed 6001 --classes archer $GAP"
        "strict|--world v4 --position-road strict --move-caps strict --classes knight,archer,evoker,healer --seeds 1,2 --fights 24" "modetest|--mode-test --move-caps strict --mode-n 6 --mode-fights 4")
s_timing() { local d="$OUTD/timing" k n a i b; rm -rf "$d"; mkdir -p "$d"; : > "$OUTD/timing.txt"
    for k in "${GKINDS[@]}"; do n="${k%%|*}"; a="${k#*|}"
        for i in 1 2 3; do for b in base new; do
            # shellcheck disable=SC2086
            /usr/bin/time -a -f "%U" -o "$d/$n.$b.time" taskset -c 2 nice -n 19 "$B/$b" --no-json --threads 1 $a > "$d/$n.$b.out" 2>&1 || { echo "timing: $n $b failed"; return 1; }
        done; done
        echo "timing $n $(sort -n "$d/$n.base.time" | head -1) $(sort -n "$d/$n.new.time" | head -1)" >> "$OUTD/timing.txt"
    done
    # the same work counted in instructions (callgrind: no machine load in it): the two movement jobs, where seconds scatter by 20 percent
    local -a pids=() CG=("modetest|--mode-test --move-caps strict --mode-n 6 --mode-fights 4" "strict|--world v4 --position-road strict --move-caps strict --classes knight,archer,evoker,healer --seeds 1 --fights 8"); local bad=0 ib in
    for k in "${CG[@]}"; do for b in base new; do "${CPU[@]}" timeout 21600 valgrind --tool=callgrind --callgrind-out-file="$d/cg.${k%%|*}.$b" "$B/$b" --no-json --threads 1 ${k#*|} > "$d/cg.${k%%|*}.$b.log" 2>&1 & pids+=($!); done; done
    # valgrind prints a count for a run that was killed too, and a short run counts as a fast one: every one must have ended by itself
    for k in "${pids[@]}"; do wait "$k" || bad=1; done; [[ $bad == 0 ]] || { echo "a callgrind run failed or was cut off"; return 1; }; : > "$OUTD/instr.txt"
    for k in "${CG[@]}"; do n="${k%%|*}"; ib="$(sed -nE 's/.*I +refs: +([0-9,]+).*/\1/p' "$d/cg.$n.base.log" | tr -d ,)"; in="$(sed -nE 's/.*I +refs: +([0-9,]+).*/\1/p' "$d/cg.$n.new.log" | tr -d ,)"
        [[ -n "$ib" && -n "$in" ]] || { echo "no instruction count for $n"; return 1; }
        awk -v n="$n" -v a="$ib" -v b="$in" 'BEGIN { printf "%s instructions %.0f / %.0f M (%+.2f%%)%s; ", n, a / 1e6, b / 1e6, 100 * (b / a - 1), (b > 1.05 * a ? " SLOWER" : "") }' >> "$OUTD/instr.txt"; done
    cat "$OUTD/instr.txt"; echo; grep -q SLOWER "$OUTD/instr.txt" && bad=1
    awk '$4 > 1.05 * $3 { print "SLOWER", $0 }' "$OUTD/timing.txt"; return $bad; }
step timing "$BH-$(hashof "$0")" s_timing

# ── the verdict ──
FAILS=(); for s in scope regen klint kcheck plant harness golden build knob e1 compare shadow movecheck dllequiv msvc raycheck probe prof caps timing; do [[ "$(rcof $s)" == 0 ]] || FAILS+=("$s"); done
KL="$(orskip klint "$(grep -h '^klint:' "$OUTD/logs/klint.log" 2>/dev/null | tail -1)")"
KC="$(orskip kcheck "$(cat "$OUTD"/kcheck/kcheck.{gxx,hip,msvc}.txt 2>/dev/null | awk '{print $2"="$1}' | tr '\n' ' ')")"
PL="$(orskip plant "$(grep -h '^plant:' "$OUTD/logs/plant.log" 2>/dev/null | sed -E 's/^plant: caught //; s/ planted defects.*//')")"
HN="$(orskip harness "$(cat "$OUTD/harness.txt" 2>/dev/null)")"
MS="$(orskip msvc "$(sed -E 's/^msvc //' "$OUTD/msvc.txt" 2>/dev/null)")"
TM="$(awk '{ printf "%s %.1f/%.1f s (%+.1f%%)%s; ", $2, $3, $4, 100 * ($4 / $3 - 1), ($4 > 1.05 * $3 ? " SLOWER" : "") }' "$OUTD/timing.txt" 2>/dev/null)"
SH="$(sed -n 1p "$OUTD/shadow.txt" 2>/dev/null)"; MC="$(for f in strict modetest; do grep -h '^replay' "$MCK/$f.txt" 2>/dev/null; done | tr '\n' ';') contraction $(tail -1 "$MCK/fma.txt" 2>/dev/null | sed 's/^verdict //')"
RY="$(tail -1 "$RAY/raycheck.txt" 2>/dev/null | sed 's/^verdict //'), contraction $(tail -1 "$RAY/fma.txt" 2>/dev/null | sed 's/^verdict //')"
CP="$(grep -h '^g5a boards' "$OUTD/logs/caps.log" 2>/dev/null); $(grep -h '^caps5a' "$OUTD/logs/caps.log" 2>/dev/null)"
NUM="E1 $(kv e1.txt e1_jobs) jobs x {1,8} threads x {new,fast} vs base: $(kv e1.txt e1_value_diffs) value differences, $(kv e1.txt e1_missing) missing, $(kv e1.txt e1_order_only) order-only; DLL compiler (msvc-wine, base vs new, + g++ twin): $(kv dllequiv.txt dllequiv_runs_same) runs same, $(kv dllequiv.txt dllequiv_runs_differ) differ over $(kv dllequiv.txt dllequiv_cases), $(kv dllequiv.txt dllequiv_views); ${HN}; klint $(sed -E 's/^klint: //; s/ over .*//' <<<"$KL"); kcheck ${KC}; plant ${PL} caught; regen $(orskip regen "$(grep -h '^regen [0-9]' "$OUTD/logs/regen.log" 2>/dev/null | sed -E 's/^regen //')"); knobs(kPressCount, kCloseSlack, kMinimumFrac, kRangeVeto) $( [[ "$(rcof knob)" == 0 ]] && echo PASS || echo FAIL); local MSVC DLL ${MS}; raycheck ${RY}; caps $( [[ "$(rcof caps)" == 0 ]] && echo PASS || echo FAIL); prof $( [[ "$(rcof prof)" == 0 ]] && echo PASS || echo FAIL); ${SH}; movecheck ${MC}; golden $( [[ "$(rcof golden)" == 0 ]] && echo PASS || echo FAIL); Trunc/Acos $( [[ "$(rcof probe)" == 0 ]] && echo PASS || echo FAIL)"
DET=( "base $BASE, sim binaries (sha256/16) base-new-fast: $BH"
      "scope (native + tools vs base): $(awk '{print $1":"$NF}' "$OUTD/scope.txt" 2>/dev/null | tr '\n' ' ')"
      "base 1 vs 8 threads differs (own): $(kv e1.txt base_1_vs_8_differs)"
      "dllequiv: $(kv dllequiv.txt dllequiv_coverage); $(kv dllequiv.txt dllequiv_facts); $(kv dllequiv.txt dllequiv_g4b); $(kv dllequiv.txt dllequiv_g4c1); $(kv dllequiv.txt dllequiv_g4c2); $(kv dllequiv.txt dllequiv_overflow)"
      "klint: $(grep -h '^klint selftest' "$OUTD/logs/klint.log" 2>/dev/null | cut -c1-160); $KL"
      "timing (1 thread, base/new user s, best of 3): $TM$(cat "$OUTD/instr.txt" 2>/dev/null)"
      "caps: $CP; $(kv dllequiv.txt dllequiv_g5a); $(kv dllequiv.txt dllequiv_g5b); $(kv dllequiv.txt dllequiv_g5c)"
      "shadow fills: $(grep -h '^fill' "$OUTD/shadow.txt" 2>/dev/null | head -12 | tr '\n' ';')"
      "movecheck ns a window, strict: $(grep -hE '^(host ns|lanes|solo|measure|coherent|items)' "$MCK/strict.txt" "$MCK/strict.measure.txt" 2>/dev/null | tr '\n' ';')"
      "movecheck ns a window, modetest: $(grep -hE '^(host ns|lanes|solo|measure|coherent|items)' "$MCK/modetest.txt" "$MCK/modetest.measure.txt" 2>/dev/null | tr '\n' ';')"
      "raycheck GPU: $(grep -hE 'gpu_ns|longest|std' "$RAY/raycheck.txt" 2>/dev/null | tr '\n' ';' | cut -c1-900)"
      "card runs (alone, guarded): $(tr '\n' ';' < "$OUTD/card.txt" 2>/dev/null)"
      "prof: $(grep -h '^prof' "$OUTD/logs/prof.log" 2>/dev/null | tr '\n' ';')" )
mapfile -t ER < <(grep -E '^(VALUE-DIFF|MISSING|ORDER-ONLY)' "$OUTD/e1.txt" 2>/dev/null | head -8); DET+=("${ER[@]}")
mapfile -t FR < <(grep -h 'DIFFERS\|failed\|VIEW\|OVERFLOW\|VIEW5A' "$OUTD/logs/dllequiv.log" 2>/dev/null | head -4); DET+=("${FR[@]}")
mapfile -t RG < <(grep -h 'DIFFERS' "$OUTD/logs/regen.log" 2>/dev/null | head -3); DET+=("${RG[@]}")
SK=""; for k in "$OUTD"/steps/*.skip; do [[ -f "$k" ]] && SK+="$(basename "$k" .skip) "; done; [[ -n "$SK" ]] && DET+=("steps skipped on unchanged inputs (MFO-B1006): $SK")
DET+=("knob: $(grep -h '^const_probe' "$OUTD/logs/knob.log" 2>/dev/null | tr '\n' ';')")
mapfile -t PR < <(grep -hE '^(MISSED|TIMEOUT|CRASHED|EXIT|CUT|COPY|NOMATCH|BUILD) ' "$OUTD/logs/plant.log" 2>/dev/null | head -5); DET+=("${PR[@]}")
if [[ ${#FAILS[@]} -eq 0 ]]; then { echo "PASS G5c $SHA: $NUM"; printf '%s\n' "${DET[@]}"; } | head -28 > "$V"
else { echo "FAIL G5c $SHA: step(s) ${FAILS[*]} failed a check; $NUM"; printf '%s\n' "${DET[@]}"; } | head -28 > "$V"; fi
exit 0
