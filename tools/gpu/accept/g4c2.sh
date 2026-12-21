#!/usr/bin/env bash
# tools/gpu/accept/g4c2.sh -- slice G4c2's acceptance (gpu-sim-plan.md 8.0 / 8, the G4c2 row; marth 2026-12-16 option A): Generate ITSELF in the
# kernel subset (kernel/KGenerate.h: GenK::GenerateInto, one text templated over the snapshot / tuning / output types; the DLL instantiates it
# with Snapshot, Tuning and Generated, whose lists stay std::vector; a GPU caller with SnapView, TuningView and a GeneratedK whose GenVec lists
# REFUSE LOUDLY past their capacity), the tuning view and contract (kernel/KTuning.h, EmergencyLevelOf), and what moved beside it: Prune::FamilyOf
# / Affordable / kHealFull / Hurt (KPrune.h), detail::IsHeal (KTypes.h), Reach::kGate (KReach.h); MFO-B1007 and MFO-B1008. The DLL, the sim and the
# harness give the numbers they gave before; Generate's full output is the same bit for bit (DLL compiler, base vs new) and the views give it too.
#
# Launch detached, read only the verdict:
#   systemd-run --user --unit=mfo-gpu-g4c2-<sha8> --collect -p CPUQuota=800% <repo>/tools/gpu/accept/g4c2.sh --out <durable dir>
#   head -1 <durable dir>/VERDICT
# Never in /tmp. CPU work runs on cores 0-7 at nice 19 (a tuning round may own 4-15 at idle; this never touches _tuning/rounds).
# Resumable: <out>/steps/<step>.done holds the step's input hash; a re-launch skips a step whose hash is unchanged (the verdict then names it
# "skipped (unchanged inputs, <hash>)" where its numbers are not on disk, MFO-B1006), and the E1 step keeps one .done per job, so a killed run
# picks up at the next job.
# Steps:
#   scope     the branch changes under native/ and tools/ only the files G4c2 names (anything else = FAIL)
#   regen     the moved bodies are ONLY the logged substitutions: the movers (G4C2_GEN: mv_prune.py, mv_reach.py, host_generate.py, gen.py and
#             gen.py's hand-written head hdr_KGenerate.h) re-run on a clone at BASE must give this commit's KGenerate.h, KPrune.h, KTypes.h, KReach.h,
#             Prune.h, Iaus_internal.h, Reach.h, Generate.h and Generate.cpp byte for byte (gen.py checks every substitution's exact count)
#   klint     tools/gpu/klint.py --selftest (every rule fires on its planted defect; G4c2: `if constexpr` is no call) then the tree: 0 findings
#   kcheck    tools/gpu/kcheck.sh: every kernel header + the instantiation units (G4c2: kg4c2_use.cpp, GenK::GenerateInto instantiated with
#             SnapView, TuningView and a GeneratedK) on g++, hipcc (gfx1101) and MSVC
#   plant     the dllequiv fuzz's self-test (tools/gpu/dllequiv/plant.sh): a planted defect in every moved function (G4c2: every GenK body and
#             Ctx member, GenerateInto, TopFoesOf, GenVec / GeneratedK::Overflowed / FoldOverflow, the names, the KPrune / KTypes / KTuning /
#             KReach moves, the TuningView default) changes the fuzz's output
#   knob      the knobs in kernel/ (const_probe.sh): kPressCount 2 (shipped) vs 3, kCloseSlack 1.15 vs 1.30, kMinimumFrac 0.4 vs 0.5
#             (kernel/KReposition.h) and (G4c2) kRangeVeto 1.15 vs 1.30 (kernel/KGenerate.h, Casts): the copy's kernel header carries each value
#             and the two binaries differ; run.sh's patch dir holds every native/iaus/kernel header, KReposition.h with exactly its two runtime
#             knobs (kCloseSlack, kMinimumFrac) and KGenerate.h with exactly its one (kRangeVeto) made references
#   harness   tools/iaus_harness/run.sh: 0 failed
#   build     the sim three times: base (an archive of BASE), new (this commit) and fast (this commit, SIM_OPT=fast)
#   e1        E1 (plan 6), the g1.sh shape: iaus-sim-v4.md 30.2's 14 command shapes, the --baseline metric tables and a seeded --oracle-dump per
#             class, each at --threads 1 and 8, with base, new and fast
#   compare   new and fast against base, job by job (store.norm_output + the host-time normalisers of g1.sh): VALUE differences must be 0
#   dllequiv  the DLL's own compiler: tools/gpu/dllequiv/fuzz.cpp built with msvc-wine cl (the DLL's Release flags, static CRT) against BASE
#             and against this commit, run under wine on G4B_FUZZ_CASES cases for each of G4B_FUZZ_SEEDS: every bit of Decide, ScoreOne (+ terms),
#             DecidePosture, both TopRanked forms, Eval, SharpPick, Unit, SetFor, TopFoes and (G4b) every Estimate:: / Disengage:: answer over
#             random Snapshots and ClassGate's layout and (G4c1) every moved callee over a richer random Snapshot (Probe4c) and the scalar readers
#             and (G4c2) Generate's FULL output (every list, every candidate in order, every fact, both names, every scalar) over a random
#             Snapshot, ClassGate and Tuning must be the same (and the same with g++ -DMFO_K_STD=1, a twin); and on this commit the views built
#             from each Snapshot give the same bits (stderr `view ... mismatches 0 default_mismatches 0`, `view4c ... mismatches 0`, `view4c2 ...
#             mismatches 0`: Generate on SnapView + TuningView into a GeneratedK) and a small GeneratedK refuses loudly exactly when a list outgrew
#             it, with every list the full output's prefix (`overflow4c2 ... wrong 0`, the scratch lists' refusal included), both compilers
#   msvc      the whole DLL, locally (/mnt/gaming/modlists/Projects/_toolchains/mfo-localbuild.sh into <out>/msvc-build): exit 0
#   timing    informational: base and new user seconds on two oracle kinds, 1 thread, at the same time on two cores (no gate)
# Knobs (env): G4C2_BASE (merge-base with origin/main), G4C2_PAR (E1 jobs in parallel, 4), G4C2_FUZZ_CASES (50000), G4C2_FUZZ_SEEDS (1 2 3 4),
# G4C2_GEN (the movers' dir, /mnt/gaming/modlists/Projects/_agentlogs/mfo/gpu-g4c2-scripts).
set -uo pipefail
OUTD=""; while [[ $# -gt 0 ]]; do case "$1" in --out) OUTD="$2"; shift 2;; *) echo "usage: g4c2.sh --out <dir>" >&2; exit 2;; esac; done
[[ -n "$OUTD" ]] || { echo "usage: g4c2.sh --out <dir>" >&2; exit 2; }
[[ "$OUTD" == /tmp/* ]] && { echo "g4c2.sh: --out must be durable, not /tmp" >&2; exit 2; }
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
SHA="$(git -C "$ROOT" rev-parse --short=8 HEAD)"; HEADF="$(git -C "$ROOT" rev-parse HEAD)"
if [[ -n "$(git -C "$ROOT" status --porcelain --untracked-files=normal -- native tools)" ]]; then echo "g4c2.sh: refusing a dirty tree (the proofs build the working tree but are labelled with HEAD's SHA); commit first" >&2; exit 2; fi
mkdir -p "$OUTD"/{steps,logs,build,tmp}; OUTD="$(cd "$OUTD" && pwd)"
V="$OUTD/VERDICT"; rm -f "$V"; cd "$OUTD" || exit 2   # a run that drops a file drops it here
export TMPDIR="$OUTD/tmp"
CPU=(taskset -c 0-7 nice -n 19)
BASE="${G4C2_BASE:-$(git -C "$ROOT" merge-base HEAD origin/main)}"; PAR="${G4C2_PAR:-4}"
FCASES="${G4C2_FUZZ_CASES:-50000}"; FSEEDS="${G4C2_FUZZ_SEEDS:-1 2 3 4}"
B="$OUTD/build"; S="$ROOT/tools/iaus_sim"; KH="$ROOT/native/iaus/kernel"
GEN="${G4C2_GEN:-/mnt/gaming/modlists/Projects/_agentlogs/mfo/gpu-g4c2-scripts}"
BINS=(base new fast)

fail() { { echo "FAIL G4c2 $SHA: $1"; shift; for l in "$@"; do echo "$l"; done; } | head -21 > "$V"; exit 1; }
hashof() { cat "$@" 2>/dev/null | sha256sum | cut -c1-16; }
# step <name> <input hash> <command...>: rc 0 = checks pass, 1 = a check failed (recorded, the run goes on), else the step itself broke (FAIL now)
declare -A SKIP=()
step() { local n="$1" h="$2"; shift 2
    if [[ -f "$OUTD/steps/$n.done" && "$(sed -n 1p "$OUTD/steps/$n.done")" == "$h" ]]; then
        SKIP[$n]="skipped (unchanged inputs, ${h:0:24})"; echo "[$(date -u +%FT%TZ)] step $n ${SKIP[$n]}" >> "$OUTD/logs/run.log"; return 0; fi
    echo "[$(date -u +%FT%TZ)] step $n start" >> "$OUTD/logs/run.log"
    "$@" > "$OUTD/logs/$n.log" 2>&1; local rc=$?
    echo "[$(date -u +%FT%TZ)] step $n rc=$rc" >> "$OUTD/logs/run.log"
    if [[ $rc -gt 1 ]]; then fail "step $n broke (rc=$rc), see logs/$n.log" "$(tail -5 "$OUTD/logs/$n.log")"; fi
    printf '%s\n%s\n' "$h" "$rc" > "$OUTD/steps/$n.done"; }
rcof() { sed -n 2p "$OUTD/steps/$1.done" 2>/dev/null; }
kv() { awk -v k="$2" '$1==k { $1=""; sub(/^ /, ""); print; exit }' "$OUTD/$1"; }
# orskip <step> <text>: the text, or (MFO-B1006) the step's skip note when the text is empty, or "missing"
orskip() { if [[ -n "$2" ]]; then printf '%s' "$2"; elif [[ -n "${SKIP[$1]:-}" ]]; then printf '%s' "${SKIP[$1]}"; else printf 'missing'; fi; }

# ── scope: G4c2 touches only these (MAP / docs are outside native/ and tools/) ──
ALLOWED='^(native/iaus/(Generate|Prune|Iaus_internal|Core|Reach)\.h|native/iaus/(Generate|Catalogue)\.cpp|native/iaus/kernel/(KGenerate|KTuning|KPrune|KTypes|KReach|KLight|KSpellWorth)\.h|tools/gpu/.*|tools/iaus_sim/(const_probe\.sh|run\.sh))$'
s_scope() { local d; d="$(git -C "$ROOT" diff --name-status "$BASE" HEAD -- native tools)"
    echo "$d" > "$OUTD/scope.txt"; echo "$d"
    local bad; bad="$(awk '{print $NF}' <<<"$d" | grep -vE "$ALLOWED" | grep -v '^$')"
    [[ -z "$bad" ]] || { echo "outside G4c2's files: $bad"; return 1; }; return 0; }
step scope "$BASE-$HEADF-$(hashof "$0")" s_scope

# ── regen: the moved bodies are only the logged substitutions (the movers re-run at BASE give this commit's files byte for byte) ──
REGEN_FILES=(native/iaus/kernel/KGenerate.h native/iaus/kernel/KPrune.h native/iaus/kernel/KTypes.h native/iaus/kernel/KReach.h native/iaus/Prune.h
             native/iaus/Iaus_internal.h native/iaus/Reach.h native/iaus/Generate.h native/iaus/Generate.cpp)
s_regen() { local d="$OUTD/regen"; rm -rf "$d"; mkdir -p "$d"
    git clone -q --no-checkout "$ROOT" "$d/repo" && git -C "$d/repo" checkout -q "$BASE" || { echo "clone at $BASE failed"; return 2; }
    python3 -I "$GEN/mv_prune.py" "$d/repo" "$BASE" > "$d/mv_prune.txt" || { echo "mv_prune.py failed"; return 2; }
    python3 -I "$GEN/mv_reach.py" "$d/repo" > "$d/mv_reach.txt" || { echo "mv_reach.py failed"; return 2; }
    python3 -I "$GEN/host_generate.py" "$d/repo" > "$d/host_generate.txt" || { echo "host_generate.py failed"; return 2; }
    python3 -I "$GEN/gen.py" "$d/repo" "$BASE" > "$d/substitutions.txt" || { echo "gen.py failed (a substitution count changed?)"; tail -5 "$d/substitutions.txt"; return 2; }
    local bad=0 f; for f in "${REGEN_FILES[@]}"; do
        if cmp -s "$d/repo/$f" "$ROOT/$f"; then echo "regen same $f"; else echo "regen DIFFERS $f"; bad=1; fi; done
    echo "regen ${#REGEN_FILES[@]} files, $(grep -c ' x[0-9]' "$d/substitutions.txt") gen.py substitutions, bad=$bad"; return $bad; }
step regen "$BASE-$HEADF-$(hashof "$GEN"/*)" s_regen

s_klint() { "${CPU[@]}" python3 -I "$ROOT/tools/gpu/klint.py" --selftest || return 1; "${CPU[@]}" python3 -I "$ROOT/tools/gpu/klint.py" --root "$ROOT"; }
step klint "$HEADF" s_klint

s_kcheck() { "$ROOT/tools/gpu/kcheck.sh" "$OUTD/kcheck"; local rc=$?; cat "$OUTD"/kcheck/kcheck.*.txt; return $rc; }
step kcheck "$(hashof "$KH"/*.h "$ROOT/tools/gpu/kcheck.sh")" s_kcheck

# ── plant: the fuzz sees a defect in every moved function (tools/gpu/dllequiv/plant.sh, the g++ twin) ──
s_plant() { "${CPU[@]}" "$ROOT/tools/gpu/dllequiv/plant.sh" "$ROOT" "$OUTD/plant" 5000; }
step plant "$HEADF-$(hashof "$ROOT"/tools/gpu/dllequiv/*)" s_plant

s_harness() { mkdir -p "$OUTD/harness"; TMPDIR="$OUTD/harness" "${CPU[@]}" timeout 3600 "$ROOT/tools/iaus_harness/run.sh"; local rc=$?
    local n; n="$(grep -oE '^[0-9]+ check\(s\) failed' "$OUTD/logs/harness.log" 2>/dev/null | tail -1)"; echo "harness $n rc=$rc" > "$OUTD/harness.txt"
    [[ $rc == 0 ]] && return 0 || return 1; }
step harness "$HEADF" s_harness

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
step knob "$BASE-$HEADF-$(hashof "$0")" s_knob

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
    for s in $FSEEDS; do
        for t in base new; do
            WINEDEBUG=-all "${CPU[@]}" timeout 3600 wine "$FZ/$t-msvc/fuzz.exe" "$FCASES" "$s" > "$FZ/$t-msvc.s$s.txt" 2> "$FZ/$t-msvc.s$s.err" || { echo "wine $t seed $s failed"; return 2; }
            "${CPU[@]}" timeout 3600 "$FZ/$t-gxx/fuzz" "$FCASES" "$s" > "$FZ/$t-gxx.s$s.txt" 2> "$FZ/$t-gxx.s$s.err" || { echo "gxx $t seed $s failed"; return 2; }
        done
        for c in msvc gxx; do   # G4b / G4c1: on this commit the views give the real structs' bits (stderr; a missing line fails too)
            grep -qE '^view cases [0-9]+ mismatches 0 default_mismatches 0' "$FZ/new-$c.s$s.err" || { vbad=1; bad=1; echo "$c seed $s VIEW: $(grep -h '^view' "$FZ/new-$c.s$s.err" || echo 'no view line')"; }
            grep -qE $'^view4c cases [1-9][0-9]* mismatches 0\r?$' "$FZ/new-$c.s$s.err" || { vbad=1; bad=1; echo "$c seed $s VIEW4C: $(grep -h '^view4c ' "$FZ/new-$c.s$s.err" || echo 'no view4c line')"; }
            grep -qE $'^view4c2 cases [1-9][0-9]* mismatches 0\r?$' "$FZ/new-$c.s$s.err" || { vbad=1; bad=1; echo "$c seed $s VIEW4C2: $(grep -h '^view4c2' "$FZ/new-$c.s$s.err" || echo 'no view4c2 line')"; }
            grep -qE $'^overflow4c2 cases [1-9][0-9]* overflowed [1-9][0-9]* scratch [1-9][0-9]* wrong 0\r?$' "$FZ/new-$c.s$s.err" \
                || { vbad=1; bad=1; echo "$c seed $s OVERFLOW4C2: $(grep -h '^overflow4c2' "$FZ/new-$c.s$s.err" || echo 'no overflow4c2 line')"; }
            if cmp -s "$FZ/base-$c.s$s.txt" "$FZ/new-$c.s$s.txt"; then same=$((same + 1)); echo "$c seed $s same: $(tail -1 "$FZ/new-$c.s$s.txt")"
            else diff=$((diff + 1)); bad=1; echo "$c seed $s DIFFERS: base $(tail -1 "$FZ/base-$c.s$s.txt") | new $(tail -1 "$FZ/new-$c.s$s.txt")"; fi
        done
    done
    { echo "dllequiv_runs_same $same"; echo "dllequiv_runs_differ $diff"; echo "dllequiv_cases $FCASES x seeds ($FSEEDS)"
      echo "dllequiv_coverage $(grep -h '^coverage' "$FZ"/new-msvc.s*.txt | head -1)"; echo "dllequiv_facts $(cat "$FZ/new-msvc/fill.sig")"
      echo "dllequiv_g4b $(grep -h '^g4b answers' "$FZ"/new-msvc.s*.txt | head -1)"; echo "dllequiv_g4c1 $(grep -h '^g4c1 answers' "$FZ"/new-msvc.s*.txt | head -1)"
      echo "dllequiv_g4c2 $(grep -h '^g4c2 cases' "$FZ"/new-msvc.s*.txt | head -1)"; echo "dllequiv_overflow $(grep -h '^overflow4c2' "$FZ"/new-msvc.s*.err | head -1 | tr -d '\r')"
      echo "dllequiv_views $( [[ $vbad == 0 ]] && echo 'views == structs' || echo 'VIEW MISMATCH'): $(grep -h '^view' "$FZ"/new-msvc.s*.err | head -3 | tr -d '\r' | tr '\n' ';')"; } > "$OUTD/dllequiv.txt"
    return $bad; }
step dllequiv "$BASE-$HEADF-$FCASES-$FSEEDS-$(hashof "$ROOT"/tools/gpu/dllequiv/*)" s_dllequiv

# ── msvc: the whole DLL with the local msvc-wine toolchain ──
s_msvc() { "${CPU[@]}" timeout 7200 /mnt/gaming/modlists/Projects/_toolchains/mfo-localbuild.sh "$ROOT" "$OUTD/msvc-build"; local rc=$?
    local dll; dll="$(find "$OUTD/msvc-build" -maxdepth 2 -name '*.dll' | head -1)"
    echo "msvc rc=$rc dll=${dll##*/} sha256=$( [[ -n "$dll" ]] && sha256sum < "$dll" | cut -c1-16)" > "$OUTD/msvc.txt"
    [[ $rc == 0 ]] && return 0 || return 1; }
step msvc "$HEADF" s_msvc

# ── timing (informational): base and new on the same machine load ──
GKINDS=("gmage|--seed 6001 --classes mage $GAP" "garcher|--seed 6001 --classes archer $GAP")
s_timing() { local d="$OUTD/timing"; mkdir -p "$d"; : > "$OUTD/timing.txt"
    for k in "${GKINDS[@]}"; do local n="${k%%|*}" a="${k#*|}"
        # shellcheck disable=SC2086
        /usr/bin/time -f "%U" -o "$d/$n.base.time" taskset -c 2 nice -n 19 "$B/base" --no-json --threads 1 $a > "$d/$n.base.out" 2>&1 &
        # shellcheck disable=SC2086
        /usr/bin/time -f "%U" -o "$d/$n.new.time" taskset -c 3 nice -n 19 "$B/new" --no-json --threads 1 $a > "$d/$n.new.out" 2>&1 &
        wait
        echo "timing $n base_user_s $(tail -1 "$d/$n.base.time") new_user_s $(tail -1 "$d/$n.new.time")" >> "$OUTD/timing.txt"
    done; return 0; }
step timing "$BH" s_timing

# ── the verdict ──
FAILS=(); for s in scope regen klint kcheck plant harness build knob e1 compare dllequiv msvc; do [[ "$(rcof $s)" == 0 ]] || FAILS+=("$s"); done
KL="$(orskip klint "$(grep -h '^klint:' "$OUTD/logs/klint.log" 2>/dev/null | tail -1)")"
KC="$(orskip kcheck "$(cat "$OUTD"/kcheck/kcheck.{gxx,hip,msvc}.txt 2>/dev/null | awk '{print $2"="$1}' | tr '\n' ' ')")"
PL="$(orskip plant "$(grep -h '^plant:' "$OUTD/logs/plant.log" 2>/dev/null | sed -E 's/^plant: caught //; s/ planted defects.*//')")"
HN="$(orskip harness "$(cat "$OUTD/harness.txt" 2>/dev/null)")"
MS="$(orskip msvc "$(sed -E 's/^msvc //' "$OUTD/msvc.txt" 2>/dev/null)")"
TM="$(orskip timing "$(awk '{ printf "%s %.1f/%.1f s; ", $2, $4, $6 }' "$OUTD/timing.txt" 2>/dev/null)")"
NUM="E1 $(kv e1.txt e1_jobs) jobs x {1,8} threads x {new,fast} vs base: $(kv e1.txt e1_value_diffs) value differences, $(kv e1.txt e1_missing) missing, $(kv e1.txt e1_order_only) order-only; DLL compiler (msvc-wine, base vs new, + g++ twin): $(kv dllequiv.txt dllequiv_runs_same) runs same, $(kv dllequiv.txt dllequiv_runs_differ) differ over $(kv dllequiv.txt dllequiv_cases), $(kv dllequiv.txt dllequiv_views); ${HN}; klint $(sed -E 's/^klint: //; s/ over .*//' <<<"$KL"); kcheck ${KC}; plant ${PL} caught; regen $(orskip regen "$(grep -h '^regen [0-9]' "$OUTD/logs/regen.log" 2>/dev/null | sed -E 's/^regen //')"); knobs(kPressCount, kCloseSlack, kMinimumFrac, kRangeVeto) $( [[ "$(rcof knob)" == 0 ]] && echo PASS || echo FAIL); local MSVC DLL ${MS}"
DET=( "base $BASE, sim binaries (sha256/16) base-new-fast: $BH"
      "scope (native + tools vs base): $(awk '{print $1":"$NF}' "$OUTD/scope.txt" 2>/dev/null | tr '\n' ' ')"
      "base 1 vs 8 threads differs (own): $(kv e1.txt base_1_vs_8_differs)"
      "dllequiv: $(kv dllequiv.txt dllequiv_coverage); $(kv dllequiv.txt dllequiv_facts); $(kv dllequiv.txt dllequiv_g4b); $(kv dllequiv.txt dllequiv_g4c1); $(kv dllequiv.txt dllequiv_g4c2); $(kv dllequiv.txt dllequiv_overflow)"
      "klint: $(grep -h '^klint selftest' "$OUTD/logs/klint.log" 2>/dev/null | cut -c1-160); $KL"
      "timing (informational, 1 thread, base/new user s): $TM" )
mapfile -t ER < <(grep -E '^(VALUE-DIFF|MISSING|ORDER-ONLY)' "$OUTD/e1.txt" 2>/dev/null | head -8); DET+=("${ER[@]}")
mapfile -t FR < <(grep -h 'DIFFERS\|failed\|VIEW\|OVERFLOW' "$OUTD/logs/dllequiv.log" 2>/dev/null | head -4); DET+=("${FR[@]}")
mapfile -t RG < <(grep -h 'DIFFERS' "$OUTD/logs/regen.log" 2>/dev/null | head -3); DET+=("${RG[@]}")
SK=""; for k in "${!SKIP[@]}"; do SK+="$k "; done; [[ -n "$SK" ]] && DET+=("steps skipped on unchanged inputs (MFO-B1006): $SK")
DET+=("knob: $(grep -h '^const_probe' "$OUTD/logs/knob.log" 2>/dev/null | tr '\n' ';')")
mapfile -t PR < <(grep -hE '^(MISSED|NOMATCH|BUILD)' "$OUTD/logs/plant.log" 2>/dev/null | head -3); DET+=("${PR[@]}")
if [[ ${#FAILS[@]} -eq 0 ]]; then { echo "PASS G4c2 $SHA: $NUM"; printf '%s\n' "${DET[@]}"; } | head -21 > "$V"
else { echo "FAIL G4c2 $SHA: step(s) ${FAILS[*]} failed a check; $NUM"; printf '%s\n' "${DET[@]}"; } | head -21 > "$V"; fi
exit 0
