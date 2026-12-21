#!/usr/bin/env bash
# tools/gpu/accept/g6n.sh -- slice G6n's acceptance (Docs/research/2026-12/gpu-g6-plan.md section 7): the decision (Decide, both TopRanked forms,
# DecidePosture, OnFired, OnPostureFired, EndDecision, NextAskList) as one text in the kernel subset (kernel/KDecide.h), and the learned reach
# (Reach::Learner, ReachBook::Book's bodies, kernel/KReachBook.h). The DLL, the sim and the harness give the numbers they gave before.
#
# Launch detached, read only the verdict:
#   systemd-run --user --unit=mfo-gpu-g6n-<sha8> --collect <repo>/tools/gpu/accept/g6n.sh --out <durable dir>
#   head -1 <durable dir>/VERDICT
# Never in /tmp. CPU work runs on cores G6N_CPUS (8-15) at nice 19 (never touches _tuning/rounds).
# Resumable: <out>/steps/<step>.done holds the step's input hash; a re-launch skips a step whose hash is unchanged (the verdict names it), and the E1
# step keeps one .done per job. Steps that need nothing of each other run side by side (`bg`); the verdict waits for all of them, and a step that broke or
# left no result fails it.
# Steps (those marked = are g5a.sh's, on this slice's files):
#   scope =   klint =   kcheck = (+ units kg6n_use, kg6l_use)   harness =   plant = (+ the shuffle line names both combo-order rows)   knob =   build =   e1 =   compare =   msvc =   prof = (Decide, Generate)
#   moved     g6n_moved.py: the types letter for letter, the bodies the base's after a list of spellings, the rest printed and counted
#   dllequiv = and G6n's probes (DecideProbe.inc, LearnProbe.inc): base against new, the kernel's entries against the host's, short lists refused, ComboEdge
#             under shuffled insertions; G5b's lines (view5b, overflow5b, list5b) are asked for too: this tree carries both slices
#   instr     base and new instructions (callgrind, no machine load in it) of a decision job, a mode test and a strict movement job. More than 5% fails, for
#             the whole job AND for the inclusive count of Decide and of the learner (ReachBook::Book::Observe) alone (review F3)
#   timing    user seconds of the same kind of jobs, printed and named when 5% slower; seconds scatter, so instr is the gate
# Knobs (env): G6N_BASE (merge-base with origin/main), G6N_PAR (E1 jobs in parallel, 4), G6N_FUZZ_CASES (50000), G6N_FUZZ_SEEDS (1 2 3 4), G6N_CPUS (8-15).
set -uo pipefail
OUTD=""; while [[ $# -gt 0 ]]; do case "$1" in --out) OUTD="$2"; shift 2;; *) echo "usage: g6n.sh --out <dir>" >&2; exit 2;; esac; done
[[ -n "$OUTD" ]] || { echo "usage: g6n.sh --out <dir>" >&2; exit 2; }
[[ "$OUTD" == /tmp/* ]] && { echo "g6n.sh: --out must be durable, not /tmp" >&2; exit 2; }
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
SHA="$(git -C "$ROOT" rev-parse --short=8 HEAD)"; HEADF="$(git -C "$ROOT" rev-parse HEAD)"
if [[ -n "$(git -C "$ROOT" status --porcelain --untracked-files=normal -- native tools)" ]]; then echo "g6n.sh: refusing a dirty tree (the proofs build the working tree but are labelled with HEAD's SHA); commit first" >&2; exit 2; fi
mkdir -p "$OUTD"/{steps,logs,build,tmp}; OUTD="$(cd "$OUTD" && pwd)"
V="$OUTD/VERDICT"; rm -f "$V"; cd "$OUTD" || exit 2   # a run that drops a file drops it here
export TMPDIR="$OUTD/tmp"
CPUS="${G6N_CPUS:-8-15}"; export CPUS   # kcheck.sh, plant.sh and build.sh read it
CPU=(taskset -c "$CPUS" nice -n 19)
BASE="${G6N_BASE:-$(git -C "$ROOT" merge-base HEAD origin/main)}"; PAR="${G6N_PAR:-4}"
FCASES="${G6N_FUZZ_CASES:-50000}"; FSEEDS="${G6N_FUZZ_SEEDS:-1 2 3 4}"
B="$OUTD/build"; S="$ROOT/tools/iaus_sim"; KH="$ROOT/native/iaus/kernel"
BINS=(base new fast)

fail() { { echo "FAIL G6n $SHA: $1"; shift; for l in "$@"; do echo "$l"; done; } | head -24 > "$V"; exit 1; }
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

# ── scope: G6n touches only these (MAP / docs are outside native/ and tools/) ──
ALLOWED='^(native/iaus/(Decide|Generate|Catalogue)\.cpp|native/iaus/(Core|Generate|Iaus_internal|Light|Reach|ReachBook)\.h|native/iaus/kernel/(KDecide|KGenerate|KLight|KLightField|KReach|KReachBook|KTypes)\.h|tools/gpu/.*)$'
s_scope() { local d; d="$(git -C "$ROOT" diff --name-status "$BASE" HEAD -- native tools)"
    echo "$d" > "$OUTD/scope.txt"; echo "$d"
    local bad; bad="$(awk '{print $NF}' <<<"$d" | grep -vE "$ALLOWED" | grep -v '^$')"
    [[ -z "$bad" ]] || { echo "outside G6n's files: $bad"; return 1; }; return 0; }
step scope "$BASE-$HEADF-$(hashof "$0")" s_scope

# ── moved: the bodies are the base's, but for a list of spellings and a counted rest ──
s_moved() { local d="$OUTD/moved"; rm -rf "$d"; mkdir -p "$d"; git -C "$ROOT" archive "$BASE" native/iaus | tar -x -C "$d" || return 2
    python3 -I "$ROOT/tools/gpu/accept/g6n_moved.py" "$d" "$ROOT"; }
step moved "$BASE-$HEADF" s_moved

s_klint() { "${CPU[@]}" python3 -I "$ROOT/tools/gpu/klint.py" --selftest || return 1; "${CPU[@]}" python3 -I "$ROOT/tools/gpu/klint.py" --root "$ROOT"; }
step klint "$HEADF" s_klint

s_kcheck() { "$ROOT/tools/gpu/kcheck.sh" "$OUTD/kcheck"; local rc=$?; cat "$OUTD"/kcheck/kcheck.*.txt; return $rc; }
bg kcheck "$(hashof "$KH"/*.h "$ROOT/tools/gpu/kcheck.sh")" s_kcheck

# ── plant: the fuzz sees a defect in every moved function (tools/gpu/dllequiv/plant.sh, the g++ twin) ──
s_plant() { local rc r; PAR=8 "${CPU[@]}" "$ROOT/tools/gpu/dllequiv/plant.sh" "$ROOT" "$OUTD/plant" 5000; rc=$?
    # MFO-B1022's ruling: a ComboEdgeOf that depends on the map's order is seen by the shuffle check itself, not only by the hash
    for r in last mean; do grep -E '^shuffle6l cases [1-9][0-9]* wrong [1-9]' "$OUTD/plant/learn-combo-order-$r/out.txt" || { echo "MISSED learn-combo-order-$r: the shuffle line is clean"; rc=1; }; done
    return $rc; }
bg plant "$HEADF-$(hashof "$ROOT"/tools/gpu/dllequiv/*)" s_plant

s_harness() { mkdir -p "$OUTD/harness"; TMPDIR="$OUTD/harness" "${CPU[@]}" timeout 3600 "$ROOT/tools/iaus_harness/run.sh"; local rc=$?
    local n; n="$(grep -oE '^[0-9]+ check\(s\) failed' "$OUTD/logs/harness.log" 2>/dev/null | tail -1)"; echo "harness $n rc=$rc" > "$OUTD/harness.txt"
    [[ $rc == 0 ]] && return 0 || return 1; }
bg harness "$HEADF" s_harness

# ── build: base from an archive of BASE, new and fast from this (clean) tree ──
s_build() ( set -e
    rm -rf "$B"; mkdir -p "$B/basesrc"
    git -C "$ROOT" archive "$BASE" native tools | tar -x -C "$B/basesrc"
    one() { local n="$1" src="$2"; shift 2; env SIM_OUT="$B/$n" "$@" "${CPU[@]}" "$src/tools/iaus_sim/run.sh" --print-choosable > "$B/$n.build.log" 2>&1 || { echo "build $n failed:"; tail -5 "$B/$n.build.log"; return 1; }; }
    one base "$B/basesrc" & one new "$ROOT" & one fast "$ROOT" SIM_OPT=fast &
    local bad=0; for j in $(jobs -p); do wait "$j" || bad=1; done
    for n in "${BINS[@]}"; do [[ -x "$B/$n" ]] || { echo "no binary $n"; bad=2; }; echo "$n $(sha256sum < "$B/$n" | cut -c1-16)"; done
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
        ( WINEDEBUG=-all "${CPU[@]}" timeout 7200 wine "$FZ/$t-msvc/fuzz.exe" "$FCASES" "$s" > "$FZ/$t-msvc.s$s.txt" 2> "$FZ/$t-msvc.s$s.err" || { echo "wine $t seed $s failed"; exit 2; } ) & pids+=($!)
        ( "${CPU[@]}" timeout 7200 "$FZ/$t-gxx/fuzz" "$FCASES" "$s" > "$FZ/$t-gxx.s$s.txt" 2> "$FZ/$t-gxx.s$s.err" || { echo "gxx $t seed $s failed"; exit 2; } ) & pids+=($!)
    done; done
    for p in "${pids[@]}"; do wait "$p" || return 2; done
    for s in $FSEEDS; do
        for c in msvc gxx; do   # G4b / G4c1: on this commit the views give the real structs' bits (stderr; a missing line fails too)
            grep -qE '^view cases [0-9]+ mismatches 0 default_mismatches 0' "$FZ/new-$c.s$s.err" || { vbad=1; bad=1; echo "$c seed $s VIEW: $(grep -h '^view' "$FZ/new-$c.s$s.err" || echo 'no view line')"; }
            grep -qE $'^view4c cases [1-9][0-9]* mismatches 0\r?$' "$FZ/new-$c.s$s.err" || { vbad=1; bad=1; echo "$c seed $s VIEW4C: $(grep -h '^view4c ' "$FZ/new-$c.s$s.err" || echo 'no view4c line')"; }
            grep -qE $'^view4c2 cases [1-9][0-9]* mismatches 0\r?$' "$FZ/new-$c.s$s.err" || { vbad=1; bad=1; echo "$c seed $s VIEW4C2: $(grep -h '^view4c2' "$FZ/new-$c.s$s.err" || echo 'no view4c2 line')"; }
            grep -qE $'^overflow4c2 cases [1-9][0-9]* overflowed [1-9][0-9]* wrong 0\r?$' "$FZ/new-$c.s$s.err" \
                || { vbad=1; bad=1; echo "$c seed $s OVERFLOW4C2: $(grep -h '^overflow4c2' "$FZ/new-$c.s$s.err" || echo 'no overflow4c2 line')"; }
            local want; for want in '^view6n cases [1-9][0-9]* mismatches 0 refused 0 open [1-9][0-9]* cluster [1-9][0-9]*' '^overflow6n cases [1-9][0-9]* wrong 0 refused( [1-9][0-9]*){12}' '^ask6n cases [1-9][0-9]* wrong 0 refused [1-9]' '^view6l cases [1-9][0-9]* mismatches 0 refused 0 copies [1-9]' '^overflow6l cases [1-9][0-9]* wrong 0 refused( [1-9][0-9]*){2}' '^shuffle6l cases [1-9][0-9]* wrong 0 moved [1-9]' '^view5b cases [1-9][0-9]* mismatches 0 refused 0 octants_full [1-9][0-9]* exits_cut [1-9]' '^overflow5b cases [1-9][0-9]* refused [1-9][0-9]* wrong 0' '^list5b cases [1-9][0-9]* wrong 0' '^view5a cases [1-9][0-9]* mismatches 0 refused 0' '^overflow5a cases [1-9][0-9]* refused [1-9][0-9]* wrong 0' '^list5a cases [1-9][0-9]* wrong 0' '^sorttie 0 nan'; do
                [[ "$c" == msvc && "$want" == ^sorttie* ]] && continue   # counted by the g++ build only (MFO_SORT_CHECK)
                grep -qE "$want" "$FZ/new-$c.s$s.err" || { vbad=1; bad=1; echo "$c seed $s VIEW5 / 6N: want $want: $(grep -hE "^${want:1:6}" "$FZ/new-$c.s$s.err" | head -1)"; }; done
            if cmp -s "$FZ/base-$c.s$s.txt" "$FZ/new-$c.s$s.txt"; then same=$((same + 1)); echo "$c seed $s same: $(tail -1 "$FZ/new-$c.s$s.txt")"
            else diff=$((diff + 1)); bad=1; echo "$c seed $s DIFFERS: base $(tail -1 "$FZ/base-$c.s$s.txt") | new $(tail -1 "$FZ/new-$c.s$s.txt")"; fi
        done
    done
    { echo "dllequiv_runs_same $same"; echo "dllequiv_runs_differ $diff"; echo "dllequiv_cases $FCASES x seeds ($FSEEDS)"
      echo "dllequiv_coverage $(grep -h '^coverage' "$FZ"/new-msvc.s*.txt | head -1)"; echo "dllequiv_facts $(cat "$FZ/new-msvc/fill.sig")"
      echo "dllequiv_g4b $(grep -h '^g4b answers' "$FZ"/new-msvc.s*.txt | head -1)"; echo "dllequiv_g4c1 $(grep -h '^g4c1 answers' "$FZ"/new-msvc.s*.txt | head -1)"
      echo "dllequiv_g4c2 $(grep -h '^g4c2 cases' "$FZ"/new-msvc.s*.txt | head -1)"; echo "dllequiv_overflow $(grep -h '^overflow4c2' "$FZ"/new-msvc.s*.err | head -1 | tr -d '\r')"
      echo "dllequiv_g5a $(grep -h '^g5a cases' "$FZ"/new-msvc.s*.txt | head -1 | tr -d '\r')"
      echo "dllequiv_g6n $(grep -h '^g6n boards' "$FZ"/new-msvc.s*.txt | head -1 | tr -d '\r')"
      echo "dllequiv_g6l $(grep -h '^g6l cases' "$FZ"/new-msvc.s*.txt | head -1 | tr -d '\r')"; echo "dllequiv_g5b $(grep -h '^g5b cases' "$FZ"/new-msvc.s*.txt | head -1 | tr -d '\r')"
      echo "dllequiv_views $( [[ $vbad == 0 ]] && echo 'views == structs' || echo 'VIEW MISMATCH'): $(grep -hE '^(view|overflow5b|list5b|overflow6|ask6n|shuffle6l)' "$FZ"/new-msvc.s1.err | tr -d '\r' | tr '\n' ';')"; } > "$OUTD/dllequiv.txt"
    return $bad; }
bg dllequiv "$BASE-$HEADF-$FCASES-$FSEEDS-$(hashof "$ROOT"/tools/gpu/dllequiv/*)" s_dllequiv

# ── msvc: the whole DLL with the local msvc-wine toolchain ──
s_msvc() { "${CPU[@]}" timeout 7200 /mnt/gaming/modlists/Projects/_toolchains/mfo-localbuild.sh "$ROOT" "$OUTD/msvc-build"; local rc=$?
    local dll; dll="$(find "$OUTD/msvc-build" -maxdepth 2 -name '*.dll' | head -1)"
    echo "msvc rc=$rc dll=${dll##*/} sha256=$( [[ -n "$dll" ]] && sha256sum < "$dll" | cut -c1-16)" > "$OUTD/msvc.txt"
    [[ $rc == 0 ]] && return 0 || return 1; }
bg msvc "$HEADF" s_msvc

# ── prof: the profile build links and still sees the calls of Decide, Generate and the geometry ──
s_prof() { SIM_PROF=1 SIM_OUT="$B/prof" "${CPU[@]}" "$ROOT/tools/iaus_sim/run.sh" --print-choosable > "$OUTD/logs/prof.build.log" 2>&1 || { tail -5 "$OUTD/logs/prof.build.log"; return 1; }
    "${CPU[@]}" "$B/prof" --no-json --threads 4 --world v4 --position-road strict --move-caps strict --classes archer --seeds 1 --fights 2 > /dev/null 2> "$OUTD/prof.txt" || return 1
    local bad=0 n; for n in Decide Generate NearestTri TriAt WalkLine CastRay FindPath; do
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
    taskset -c "$CPUS" nice -n 19 "$B/$1" --no-json --threads "$2" $a > "$o.out" 2> "$o.err"; echo "$?" > "$o.rc"; : > "$o.done"; }
export -f run1; export OUTD B CPUS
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

wait   # every background step

# ── instr: the same work counted in instructions, base against new ──
IKINDS=("v4|--world v4 --classes knight,mage --seeds 1 --fights 6" "modetest|--mode-test --move-caps strict --mode-n 6 --mode-fights 4"
        "strict|--world v4 --position-road strict --move-caps strict --classes archer,healer --seeds 1 --fights 4")
FN_Decide='MFO::Iaus::Decide('; FN_Learner='MFO::Iaus::ReachBook::Book::Observe(|MFO::Iaus::ReachBook::ObserveInto<MFO::Iaus::ReachBook::Book>('   # base | new (the forwarder is inlined); the readers of a book are inlined into their callers: Observe is what can be named
# fn_ir <callgrind file> <function up to its bracket, or several with |>: the function's own symbol's inclusive count (not its lambdas'); the largest when the compiler cloned it
fn_ir() { callgrind_annotate --inclusive=yes --threshold=100 --auto=no "$1" 2>/dev/null \
    | awk -v f="$2" 'BEGIN { nf = split(f, F, "|") } { i = 0; for (k = 1; k <= nf && !i; ++k) i = index($0, F[k]); if (!i || index($0, "::{lambda") || substr($0, i - 1, 1) !~ /[: ]/ || !match($0, /^ *[0-9,]+ \(/)) next; v = $1; gsub(",", "", v); if (v + 0 > m) m = v + 0 } END { if (m) printf "%.0f\n", m }'; }
s_instr() { local d="$OUTD/instr" k n a b ib in f fv bad=0; local -a pids=(); rm -rf "$d"; mkdir -p "$d"; : > "$OUTD/instr.txt"
    for k in "${IKINDS[@]}"; do n="${k%%|*}"; a="${k#*|}"; for b in base new; do
        # shellcheck disable=SC2086
        "${CPU[@]}" timeout 7200 valgrind --tool=callgrind --callgrind-out-file="$d/cg.$n.$b" "$B/$b" --no-json --threads 1 $a > "$d/$n.$b.log" 2>&1 & pids+=($!); done; done
    wait "${pids[@]}"
    for k in "${IKINDS[@]}"; do n="${k%%|*}"
        ib="$(sed -nE 's/.*I +refs: +([0-9,]+).*/\1/p' "$d/$n.base.log" | tr -d ,)"; in="$(sed -nE 's/.*I +refs: +([0-9,]+).*/\1/p' "$d/$n.new.log" | tr -d ,)"
        [[ -n "$ib" && -n "$in" ]] || { echo "$n: no instruction count"; bad=1; continue; }
        for f in Decide Learner; do fv="FN_$f"; ib="$(fn_ir "$d/cg.$n.base" "${!fv}")"; in="$(fn_ir "$d/cg.$n.new" "${!fv}")"
            [[ -n "$ib" && -n "$in" ]] || { echo "$n: $f is not in the profile (base '${ib}', new '${in}')"; bad=1; continue; }
            awk -v n="$n.$f" -v a="$ib" -v b="$in" 'BEGIN { printf "%s %.2f / %.2f M (%+.2f%%)%s\n", n, a / 1e6, b / 1e6, 100 * (b / a - 1), (b > 1.05 * a ? " SLOWER" : "") }' >> "$OUTD/instr.txt"; done
        ib="$(sed -nE 's/.*I +refs: +([0-9,]+).*/\1/p' "$d/$n.base.log" | tr -d ,)"; in="$(sed -nE 's/.*I +refs: +([0-9,]+).*/\1/p' "$d/$n.new.log" | tr -d ,)"
        awk -v n="$n" -v a="$ib" -v b="$in" 'BEGIN { printf "%s %.0f / %.0f M (%+.2f%%)%s\n", n, a / 1e6, b / 1e6, 100 * (b / a - 1), (b > 1.05 * a ? " SLOWER" : "") }' >> "$OUTD/instr.txt"
    done
    cat "$OUTD/instr.txt"; ! grep -q SLOWER "$OUTD/instr.txt" || bad=1; return $bad; }
bg instr "$BH-$(hashof "$0")" s_instr
wait

# ── timing: alone on the machine as far as this script goes, interleaved ──
GKINDS=("gmage|--seed 6001 --classes mage $GAP" "garcher|--seed 6001 --classes archer $GAP"
        "strict|--world v4 --position-road strict --move-caps strict --classes knight,archer,evoker,healer --seeds 1,2 --fights 24")
s_timing() { local d="$OUTD/timing" k n a i b c="${CPUS%%[-,]*}"; rm -rf "$d"; mkdir -p "$d"; : > "$OUTD/timing.txt"
    for k in "${GKINDS[@]}"; do n="${k%%|*}"; a="${k#*|}"
        for i in 1 2 3; do for b in base new; do
            # shellcheck disable=SC2086
            /usr/bin/time -a -f "%U" -o "$d/$n.$b.time" taskset -c "$c" nice -n 19 "$B/$b" --no-json --threads 1 $a > "$d/$n.$b.out" 2>&1
        done; done
        echo "timing $n $(sort -n "$d/$n.base.time" | head -1) $(sort -n "$d/$n.new.time" | head -1)" >> "$OUTD/timing.txt"
    done
    awk '$4 > 1.05 * $3 { print "SLOWER", $0 }' "$OUTD/timing.txt"; return 0; }
step timing "$BH-$(hashof "$0")" s_timing

# ── the verdict ──
FAILS=(); for s in scope moved klint kcheck plant harness build knob e1 compare dllequiv msvc prof instr timing; do [[ "$(rcof $s)" == 0 ]] || FAILS+=("$s"); done
KL="$(orskip klint "$(grep -h '^klint:' "$OUTD/logs/klint.log" 2>/dev/null | tail -1)")"
KC="$(orskip kcheck "$(cat "$OUTD"/kcheck/kcheck.{gxx,hip,msvc}.txt 2>/dev/null | awk '{print $2"="$1}' | tr '\n' ' ')")"
PL="$(orskip plant "$(grep -h '^plant:' "$OUTD/logs/plant.log" 2>/dev/null | sed -E 's/^plant: caught //; s/ planted defects.*//')")"
HN="$(orskip harness "$(cat "$OUTD/harness.txt" 2>/dev/null)")"
MS="$(orskip msvc "$(sed -E 's/^msvc //' "$OUTD/msvc.txt" 2>/dev/null)")"
TM="$(awk '{ printf "%s %.1f/%.1f s (%+.1f%%)%s; ", $2, $3, $4, 100 * ($4 / $3 - 1), ($4 > 1.05 * $3 ? " SLOWER" : "") }' "$OUTD/timing.txt" 2>/dev/null)"
NUM="E1 $(kv e1.txt e1_jobs) jobs x {1,8} threads x {new,fast} vs base: $(kv e1.txt e1_value_diffs) value differences, $(kv e1.txt e1_missing) missing, $(kv e1.txt e1_order_only) order-only; DLL compiler (msvc-wine, base vs new, + g++ twin): $(kv dllequiv.txt dllequiv_runs_same) runs same, $(kv dllequiv.txt dllequiv_runs_differ) differ over $(kv dllequiv.txt dllequiv_cases), $(kv dllequiv.txt dllequiv_views); ${HN}; klint $(sed -E 's/^klint: //; s/ over .*//' <<<"$KL"); kcheck ${KC}; plant ${PL} caught; $(orskip moved "$(grep -h '^moved:' "$OUTD/logs/moved.log" 2>/dev/null)"); knobs(kPressCount, kCloseSlack, kMinimumFrac, kRangeVeto) $( [[ "$(rcof knob)" == 0 ]] && echo PASS || echo FAIL); local MSVC DLL ${MS}; instructions $(tr '\n' ';' < "$OUTD/instr.txt" 2>/dev/null); prof $( [[ "$(rcof prof)" == 0 ]] && echo PASS || echo FAIL)"
DET=( "base $BASE, sim binaries (sha256/16) base-new-fast: $BH"
      "scope (native + tools vs base): $(awk '{print $1":"$NF}' "$OUTD/scope.txt" 2>/dev/null | tr '\n' ' ')"
      "base 1 vs 8 threads differs (own): $(kv e1.txt base_1_vs_8_differs)"
      "dllequiv: $(kv dllequiv.txt dllequiv_coverage); $(kv dllequiv.txt dllequiv_facts); $(kv dllequiv.txt dllequiv_g4b); $(kv dllequiv.txt dllequiv_g4c1); $(kv dllequiv.txt dllequiv_g4c2); $(kv dllequiv.txt dllequiv_overflow)"
      "klint: $(grep -h '^klint selftest' "$OUTD/logs/klint.log" 2>/dev/null | cut -c1-160); $KL"
      "timing (1 thread, base/new user s, best of 3): $TM"
      "decision probe: $(kv dllequiv.txt dllequiv_g6n); learner probe: $(kv dllequiv.txt dllequiv_g6l); spot probe: $(kv dllequiv.txt dllequiv_g5b)"
      "prof: $(grep -h '^prof' "$OUTD/logs/prof.log" 2>/dev/null | tr '\n' ';')" )
mapfile -t ER < <(grep -E '^(VALUE-DIFF|MISSING|ORDER-ONLY)' "$OUTD/e1.txt" 2>/dev/null | head -8); DET+=("${ER[@]}")
mapfile -t FR < <(grep -h 'DIFFERS\|failed\|VIEW\|OVERFLOW\|VIEW5A' "$OUTD/logs/dllequiv.log" 2>/dev/null | head -4); DET+=("${FR[@]}")
SK=""; for k in "$OUTD"/steps/*.skip; do [[ -f "$k" ]] && SK+="$(basename "$k" .skip) "; done; [[ -n "$SK" ]] && DET+=("steps skipped on unchanged inputs (MFO-B1006): $SK")
DET+=("knob: $(grep -h '^const_probe' "$OUTD/logs/knob.log" 2>/dev/null | tr '\n' ';')")
mapfile -t PR < <(grep -hE '^(MISSED|NOMATCH|BUILD)' "$OUTD/logs/plant.log" 2>/dev/null | head -3); DET+=("${PR[@]}")
if [[ ${#FAILS[@]} -eq 0 ]]; then { echo "PASS G6n $SHA: $NUM"; printf '%s\n' "${DET[@]}"; } | head -24 > "$V"
else { echo "FAIL G6n $SHA: step(s) ${FAILS[*]} failed a check; $NUM"; printf '%s\n' "${DET[@]}"; } | head -24 > "$V"; fi
exit 0
