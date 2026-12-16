#!/usr/bin/env bash
# tools/gpu/accept/g1.sh -- slice G1's acceptance (gpu-sim-plan.md 8.0 / 8): the exact CPU cuts (S1b's memos, lean rollouts, build flags,
# the arena) give the base sim's output byte for byte (E1, plan 6), and how much faster they are. Unattended, resumable, one verdict.
#
# Launch detached, read only the verdict:
#   systemd-run --user --unit=mfo-gpu-g1-<sha8> --collect -p CPUQuota=800% <repo>/tools/gpu/accept/g1.sh --out <durable dir>
#   head -1 <durable dir>/VERDICT
# Never in /tmp. CPU work runs on cores 0-7 at nice 19 (a tuning round may own 4-15 at idle; this never touches _tuning/rounds).
# Resumable: <out>/steps/<step>.done holds the step's input hash; a re-launch skips a step whose hash is unchanged, and the E1 / timing
# steps keep one .done per job, so a killed run picks up at the next job.
#
# Binaries (each run.sh's own build): base = the merge-base with origin/main (G1_BASE overrides), new = this commit (the default build),
# fast = this commit with SIM_OPT=fast (S1b.5), noarena = this commit with -DSIM_NO_ARENA (the arena's share of the speed-up),
# verify = this commit with SIM_VERIFY_GEOM=1 (every memo hit recomputed, a difference aborts).
# Steps:
#   build    the five binaries.
#   e1       E1 (plan 6): iaus-sim-v4.md 30.2's 14 command shapes, the --baseline metric tables of v4 / point / strict / strict,kite and a seeded
#            --oracle-dump per class (knight, archer, mage, healer: every rollout's utility), each at --threads 1 and 8, with base, new and fast.
#   compare  new against base and fast against base, job by job and thread count by thread count, after store.norm_output (the DECISIONS
#            table's host-time columns), the "N ms each" / "wall N s" host times, the generator header's bin= (the binary's own FNV, by design) and the per-run file names the
#            script chose. A VALUE difference = the outputs differ as multisets of lines. ORDER-only = the same lines in another order (the
#            8-thread oracles print per-fight lines as threads finish; base does the same between its own 1 and 8 thread runs): listed, not a value.
#   verify   the six timing kinds once with the verify binary: rc 0 (no memo mismatch) and its output equal to base's.
#   timing   S1b's timing set (bench.sh: j15, gap oracle knight / archer / healer / mage) and the residue arms' oracle shape (plan 1, the
#            mode oracle, three fights), each at --threads 1, G1_REPS times (default 3). Per kind and rep the four binaries run AT THE SAME TIME on four cores,
#            so they see the same machine load; the speed-up is the median over reps of base user seconds / binary user seconds.
# Knobs (env): G1_BASE, G1_REPS (3), G1_PAR (E1 jobs in parallel, 4).
set -uo pipefail
OUTD=""; while [[ $# -gt 0 ]]; do case "$1" in --out) OUTD="$2"; shift 2;; *) echo "usage: g1.sh --out <dir>" >&2; exit 2;; esac; done
[[ -n "$OUTD" ]] || { echo "usage: g1.sh --out <dir>" >&2; exit 2; }
[[ "$OUTD" == /tmp/* ]] && { echo "g1.sh: --out must be durable, not /tmp" >&2; exit 2; }
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
SHA="$(git -C "$ROOT" rev-parse --short=8 HEAD)"; HEADF="$(git -C "$ROOT" rev-parse HEAD)"
if [[ -n "$(git -C "$ROOT" status --porcelain --untracked-files=no -- native tools)" ]]; then echo "g1.sh: refusing a dirty tree (the proofs build the working tree but are labelled with HEAD's SHA); commit or stash first" >&2; exit 2; fi
mkdir -p "$OUTD"/{steps,logs,build,tmp}; OUTD="$(cd "$OUTD" && pwd)"
V="$OUTD/VERDICT"; rm -f "$V"; cd "$OUTD" || exit 2   # a run that drops a file drops it here
export TMPDIR="$OUTD/tmp"   # the builds' temporaries: /tmp is a small tmpfs shared with other work (it ran out during S1b's builds)
CPU=(taskset -c 0-7 nice -n 19)
BASE="${G1_BASE:-$(git -C "$ROOT" merge-base HEAD origin/main)}"; REPS="${G1_REPS:-3}"; PAR="${G1_PAR:-4}"
B="$OUTD/build"; S="$ROOT/tools/iaus_sim"
BINS=(base new fast noarena verify)

fail() { { echo "FAIL G1 $SHA: $1"; shift; for l in "$@"; do echo "$l"; done; } | head -21 > "$V"; exit 1; }
hashof() { cat "$@" 2>/dev/null | sha256sum | cut -c1-16; }
step() { local n="$1" h="$2"; shift 2
    if [[ -f "$OUTD/steps/$n.done" && "$(sed -n 1p "$OUTD/steps/$n.done")" == "$h" ]]; then return 0; fi
    echo "[$(date -u +%FT%TZ)] step $n start" >> "$OUTD/logs/run.log"
    "$@" > "$OUTD/logs/$n.log" 2>&1; local rc=$?
    echo "[$(date -u +%FT%TZ)] step $n rc=$rc" >> "$OUTD/logs/run.log"
    if [[ $rc -gt 1 ]]; then fail "step $n broke (rc=$rc), see logs/$n.log" "$(tail -5 "$OUTD/logs/$n.log")"; fi
    printf '%s\n%s\n' "$h" "$rc" > "$OUTD/steps/$n.done"; }
rcof() { sed -n 2p "$OUTD/steps/$1.done" 2>/dev/null; }

# ── build: base from an archive of BASE, the other four from this (clean) tree ──
s_build() ( set -e
    rm -rf "$B"; mkdir -p "$B/basesrc"
    git -C "$ROOT" archive "$BASE" native tools | tar -x -C "$B/basesrc"
    one() { local n="$1" src="$2"; shift 2; env SIM_OUT="$B/$n" "$@" "${CPU[@]}" "$src/tools/iaus_sim/run.sh" --print-choosable > "$B/$n.build.log" 2>&1 || { echo "build $n failed:"; tail -5 "$B/$n.build.log"; return 1; }; }
    one base "$B/basesrc" & one new "$ROOT" & one fast "$ROOT" SIM_OPT=fast & one noarena "$ROOT" SIM_CXXFLAGS=-DSIM_NO_ARENA & one verify "$ROOT" SIM_VERIFY_GEOM=1 &
    local bad=0; for j in $(jobs -p); do wait "$j" || bad=1; done
    for n in "${BINS[@]}"; do [[ -x "$B/$n" ]] || { echo "no binary $n"; bad=2; }; echo "$n $(sha256sum < "$B/$n" | cut -c1-16)"; done
    [[ $bad == 0 ]] || exit 2 )
step build "$BASE-$HEADF" s_build
BH="$(for n in "${BINS[@]}"; do sha256sum < "$B/$n" | cut -c1-16; done | tr '\n' '-')"

# ── E1 jobs (name <TAB> args; @B@ = this job's --baseline file, @D@ = its --oracle-dump file) ──
L="$HOME/.cache/mfo-list-balance/Tuxborn.sim.json"
W4="--world v4 --env-set all --env-hold train --books field --consumables on"
GAP="--fights 1 --rating 0 --class-oracle 1 --gap-scenarios 0 --gap-dump --oracle-subject-only $W4 --spell-regret --oracle-prune target --oracle-pair 0.10 --oracle-nmin 4"
MO="--mode-test --mode-oracle --mode-class archer --mode-n 1 --mode-fights 3 --move-caps strict --oracle-prune target --oracle-pair 0.10 --oracle-nmin 4 --oracle-order-pair 0"
JOBS="$OUTD/e1.jobs"; : > "$JOBS"
J() { printf '%s\t%s\n' "$1" "$2" >> "$JOBS"; }
# iaus-sim-v4.md 30.2 (the S5-F freeze proof's 14 shapes, _tuning/s5-f/proof.sh)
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
# the whole --baseline metric tables (30.2's second bullet, _tuning/s5-f/proof2.sh)
J bl.v4          "--world v4 --classes beta1 --seeds 1 --baseline @B@"
J bl.point       "--world v4 --position-road point --classes knight,archer,evoker,healer --seeds 1 --baseline @B@"
J bl.strict      "--world v4 --position-road strict --move-caps strict --classes knight,archer,evoker,healer,warrior --seeds 1 --baseline @B@"
J bl.strictkite  "--world v4 --position-road strict --move-caps strict,kite --classes knight,archer,evoker --seeds 1 --baseline @B@"
# a seeded oracle fight per class with every rollout's utility (plan 6: "an --oracle-dump of a seeded oracle fight per class")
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
    # the long jobs first, so the parallel slots drain evenly
    while IFS=$'\t' read -r n a; do for t in 1 8; do for b in base new fast; do printf '%s\t%s\t%s\t%s\n' "$b" "$t" "$n" "$a"; done; done; done < "$JOBS" \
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
    t = re.sub(r"\bbin=[0-9a-fA-F]+", "bin=X", t)                  # the generator header: the binary's own FNV, by design
    t = re.sub(r"[0-9.]+ ms each", "X ms each", t); t = re.sub(r"wall [0-9.]+ s", "wall X s", t)   # host time (_tuning/s5-f/proof.sh's norm)
    t = t.replace(outd, "<OUT>")                                      # the per-run file names this script chose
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
# base's own 1 vs 8 threads, for the ORDER-only rows (information)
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

# ── the timing kinds (S1b's bench.sh + the residue arms' oracle shape) ──
KINDS=(
  "j15|--print-switch --classes melee,ranged,mage,knight,warrior,mercenary,archer,thief,evoker,conjurer,healer,warlock,melee-off,ranged-off,mage-off --fights 48 $W4 --seeds 1,2"
  "gknight|--seed 6001 --classes knight $GAP"
  "garcher|--seed 6001 --classes archer $GAP"
  "ghealer|--seed 6001 --classes healer $GAP"
  "gmage|--seed 6001 --classes mage $GAP"
  "oarcher|$MO"
)
s_verify() { local d="$OUTD/verify" bad=0; mkdir -p "$d"
    for k in "${KINDS[@]}"; do local n="${k%%|*}" a="${k#*|}"
        # shellcheck disable=SC2086
        "${CPU[@]}" "$B/verify" --no-json --threads 8 $a > "$d/$n.v.out" 2> "$d/$n.v.err"; local rc=$?
        # shellcheck disable=SC2086
        "${CPU[@]}" "$B/base" --no-json --threads 8 $a > "$d/$n.b.out" 2> "$d/$n.b.err"
        if [[ $rc != 0 ]]; then echo "verify $n rc=$rc: $(grep -m1 SIM_VERIFY_GEOM "$d/$n.v.err")"; bad=1; fi
        python3 -I -c 'import sys; sys.path.insert(0, sys.argv[3]); import re; from store import norm_output as n; r = lambda p: sorted(re.sub(r"wall [0-9.]+ s", "wall X s", re.sub(r"[0-9.]+ ms each", "X ms each", n(open(p).read()))).split("\n")); sys.exit(0 if r(sys.argv[1]) == r(sys.argv[2]) else 1)' "$d/$n.v.out" "$d/$n.b.out" "$S" \
            && echo "verify $n rc=$rc output=base" || { echo "verify $n output differs from base"; bad=1; }
    done; return $bad; }
step verify "$BH-$(printf '%s;' "${KINDS[@]}" | sha256sum | cut -c1-8)" s_verify

s_timing() { local d="$OUTD/timing"; [[ -f "$d/.hash" && "$(cat "$d/.hash")" != "$BH" ]] && rm -rf "$d"; mkdir -p "$d"; echo "$BH" > "$d/.hash"
    local slot=0 pids=()
    for r in $(seq 1 "$REPS"); do for k in "${KINDS[@]}"; do local n="${k%%|*}" a="${k#*|}"
        [[ -f "$d/$n.r$r.done" ]] && continue
        # one kind and rep: the four binaries at once, each on its own core (cores 0-3 or 4-7)
        ( local c0=$((slot * 4)) i=0
          for b in base new fast noarena; do
              # shellcheck disable=SC2086
              /usr/bin/time -f "%U %e %M" -o "$d/$n.r$r.$b.time" taskset -c $((c0 + i)) nice -n 19 "$B/$b" --no-json --threads 1 $a > "$d/$n.r$r.$b.out" 2> "$d/$n.r$r.$b.err" &
              i=$((i + 1)); done; wait; : > "$d/$n.r$r.done" ) &
        pids+=($!); slot=$(( (slot + 1) % 2 ))
        if [[ ${#pids[@]} -ge 2 ]]; then wait "${pids[0]}"; pids=("${pids[@]:1}"); fi
    done; done; wait
    python3 -I - "$d" "$REPS" "$S" "${KINDS[@]%%|*}" > "$OUTD/timing.txt" <<'PY'
import re, sys, statistics as st
d, reps, simdir, kinds = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4:]
sys.path.insert(0, simdir)
from store import norm_output
u = lambda k, r, b: float(open("%s/%s.r%d.%s.time" % (d, k, r, b)).read().split()[-3])
bad = 0; tot = {b: 0.0 for b in ("base", "new", "fast", "noarena")}
for k in kinds:
    row = [k]
    for b in ("new", "fast", "noarena"):
        rat = [u(k, r, "base") / max(1e-9, u(k, r, b)) for r in range(1, reps + 1)]
        row.append("%s=x%.3f(%s)" % (b, st.median(rat), ",".join("%.2f" % x for x in rat)))
    for b in tot: tot[b] += st.median([u(k, r, b) for r in range(1, reps + 1)])
    row.append("base_user_s=%.1f" % st.median([u(k, r, "base") for r in range(1, reps + 1)]))
    o = lambda b: sorted(re.sub(r"wall [0-9.]+ s", "wall X s", re.sub(r"[0-9.]+ ms each", "X ms each", norm_output(open("%s/%s.r1.%s.out" % (d, k, b)).read()))).split("\n"))
    eq = all(o(b) == o("base") for b in ("new", "fast", "noarena"))
    row.append("outputs=" + ("same" if eq else "DIFFER")); bad |= not eq
    print("kind " + " ".join(row))
print("total base=%.1fs new=x%.3f fast=x%.3f noarena=x%.3f" % (tot["base"], tot["base"] / tot["new"], tot["base"] / tot["fast"], tot["base"] / tot["noarena"]))
sys.exit(1 if bad else 0)
PY
}
step timing "$BH-$REPS-$(printf '%s;' "${KINDS[@]}" | sha256sum | cut -c1-8)" s_timing

# ── the verdict ──
kv() { awk -v k="$2" '$1==k { $1=""; sub(/^ /, ""); print; exit }' "$OUTD/$1"; }
FAILS=(); for s in build e1 compare verify timing; do [[ "$(rcof $s)" == 0 ]] || FAILS+=("$s"); done
SPD="$(grep '^kind ' "$OUTD/timing.txt" 2>/dev/null | awk '{ printf "%s %s %s; ", $2, $3, $4 }' | sed -E 's/\([^)]*\)//g; s/; $//')"
NUM="E1 $(kv e1.txt e1_jobs) jobs x {1,8} threads x {new,fast} vs base: $(kv e1.txt e1_value_diffs) value differences, $(kv e1.txt e1_missing) missing, $(kv e1.txt e1_order_only) order-only; verify (memo hits recomputed) $(grep -c 'rc=0 output=base' "$OUTD/logs/verify.log" 2>/dev/null)/${#KINDS[@]}; speed-up (1 thread, median of $REPS): $SPD; $(grep '^total ' "$OUTD/timing.txt" 2>/dev/null)"
DET=( "base $BASE, binaries (sha256/16) base-new-fast-noarena-verify: $BH"
      "base 1 vs 8 threads differs (own): $(kv e1.txt base_1_vs_8_differs)" )
mapfile -t KR < <(grep '^kind ' "$OUTD/timing.txt" 2>/dev/null); DET+=("${KR[@]}")
mapfile -t ER < <(grep -E '^(VALUE-DIFF|MISSING|ORDER-ONLY)' "$OUTD/e1.txt" 2>/dev/null | head -8); DET+=("${ER[@]}")
mapfile -t VR < <(grep -v 'rc=0 output=base' "$OUTD/logs/verify.log" 2>/dev/null | head -3); DET+=("${VR[@]}")
if [[ ${#FAILS[@]} -eq 0 ]]; then { echo "PASS G1 $SHA: $NUM"; printf '%s\n' "${DET[@]}"; } | head -21 > "$V"
else { echo "FAIL G1 $SHA: step(s) ${FAILS[*]} failed a check; $NUM"; printf '%s\n' "${DET[@]}"; } | head -21 > "$V"; fi
exit 0
