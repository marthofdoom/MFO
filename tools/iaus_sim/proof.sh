#!/usr/bin/env bash
# tools/iaus_sim/proof.sh -- THE PROOF BATTERY of sim-plan-1130 (S1): a sim change that claims "no number moved" is held to it, byte for byte.
#
# Usage: tools/iaus_sim/proof.sh [--base <git rev>] [--quick] [--no-tests]
#   Builds <base> (default origin/main) and this worktree (each its own build dir under $PROOF_DIR, default ${TMPDIR:-/tmp}/iaus_proof),
#   runs every job below with each binary at --threads 1 and --threads 8, and compares the outputs byte for byte after one
#   normalisation: the wall clock is blanked (see NORM below) and the battery's own output file names.
#   Env: SIM_BASE_BIN / SIM_NEW_BIN = use these binaries instead of building (both must exist). PROOF_CPUS (default 0-7) = the cores,
#   PROOF_JOBS (default 8) = jobs in parallel. A base run's outputs are kept by the base binary's sha256 and reused.
#   --quick: items 1 and 2 on seeds 1,2 and item 3 on knight and archer only (a smoke, not a proof).
#   --no-tests: skip item 5 (the pass / fail suites, which run on this worktree only).
#
# THE ITEMS (the plan's list):
#   0. the ship check on the binary just built (shipped/ship_table.py --check --bin): fails first, nothing else runs.
#   1. the committed baselines' shapes (beta1, 8 fights, seed 1): --world v2, v3, v4, v4 --consumables on, and v4 on the position roads
#      point / pinned / strict, each under --utility v1 and under the default (team). stdout + the --baseline metric file.
#   2. the tune's J shape (tune_driver.py sim_cmd: --print-switch --fights 48, the v4 train places, --consumables on) for the 15 cells x
#      the 3 configs of ship_config.py (g3, off, shipped), seeds 1 to 8.
#   3. the gap oracle shape (tune_driver.py gap_cmd with ORACLE_CUTS, --spell-regret, --gap-dump, --oracle-dump) for knight, archer,
#      mage, healer, seeds 6001 and 6002, one natural fight each (the driver plays 4 + 1 scenario: the code path is the same).
#   4. --mode-test (flat and on the places), --spot-test, a loot report, --util-test, --mode-unit, --env-test.
#   5. SIM_CLITEST=1 run.sh, test_tune_driver.py, test_mode_accept.py, live/test_live.py, tools/iaus_harness/run.sh (pass / fail).
# "Determinism" = every job's output at --threads 1 equals its output at --threads 8 (both binaries).
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BASE=origin/main; QUICK=0; TESTS=1
while [[ $# -gt 0 ]]; do case "$1" in --base) BASE="$2"; shift 2;; --quick) QUICK=1; shift;; --no-tests) TESTS=0; shift;; *) echo "proof.sh: unknown $1" >&2; exit 2;; esac; done
PD="${PROOF_DIR:-${TMPDIR:-/tmp}/iaus_proof}"; CPUS="${PROOF_CPUS:-0-7}"; NJ="${PROOF_JOBS:-8}"; mkdir -p "$PD"
build() {   # build <worktree> <out>
    SIM_OUT="$2" taskset -c "$CPUS" nice -n 10 "$1/tools/iaus_sim/run.sh" --help >/dev/null 2>"$2.build.log"; [[ -x "$2" ]] || { echo "proof.sh: build of $1 failed (see $2.build.log)" >&2; exit 1; }
}
if [[ -n "${SIM_BASE_BIN:-}" ]]; then BB="$SIM_BASE_BIN"; else
    BSHA="$(git -C "$ROOT" rev-parse --short "$BASE")"; BB="$PD/base-$BSHA/sim"
    if [[ ! -x "$BB" ]]; then rm -rf "$PD/base-$BSHA"; git -C "$ROOT" worktree add --detach "$PD/base-$BSHA/src" "$BSHA" >/dev/null 2>&1 || exit 1; build "$PD/base-$BSHA/src" "$BB"; fi
fi
if [[ -n "${SIM_NEW_BIN:-}" ]]; then NB="$SIM_NEW_BIN"; else NB="$PD/new/sim"; mkdir -p "$PD/new"; build "$ROOT" "$NB"; fi
BH="$(sha256sum "$BB" | cut -c1-16)"; NH="$(sha256sum "$NB" | cut -c1-16)"
echo "PROOF base $BB ($BH)  new $NB ($NH)  quick=$QUICK"

# 0. THE SHIP CHECK (shipped/ship_table.py): the tree's table fits the game's files and the binary just built plays them. A failure ends the battery here.
python3 -B "$ROOT/tools/iaus_sim/shipped/ship_table.py" --check --bin "$NB" || { echo "PROOF FAIL (item 0: the ship check)"; exit 1; }
# Every job plays --ship legacy (the committed baselines' world), SAID to a binary that knows the switch.
ship_of() { "$1" --print-shipped >/dev/null 2>&1 && echo "--ship legacy"; return 0; }
SHIP_BASE="$(ship_of "$BB")"; SHIP_NEW="$(ship_of "$NB")"; echo "PROOF mode: base '${SHIP_BASE:-(no ship table)}', new '$SHIP_NEW'"

W4="--world v4 --env-set all --env-hold train --books field --consumables on"
CELLS="melee ranged mage knight warrior mercenary archer thief evoker conjurer healer warlock melee-off ranged-off mage-off"
SEEDS="1,2,3,4,5,6,7,8"; GAPC="knight archer mage healer"; [[ $QUICK == 1 ]] && { SEEDS="1,2"; GAPC="knight archer"; }
JOBS="$PD/jobs.txt"; : > "$JOBS"
J() { printf '%s\t%s\n' "$1" "$2" >> "$JOBS"; }   # J <name> <args> (@B@ = a per-job --baseline file, @D@ = a per-job --oracle-dump file)
for u in v1 team; do
    for w in "v2" "v3" "v4" "v4 --consumables on" "v4 --position-road point" "v4 --position-road pinned" "v4 --position-road strict"; do
        J "base.$u.${w// /_}" "--no-json --utility $u --world $w --classes beta1 --fights 8 --seed 1 --baseline @B@"; done; done
for c in $CELLS; do for cfg in g3 off shipped; do
    X="$(python3 -B "$ROOT/tools/iaus_sim/ship_config.py" --print-config "$cfg")" || exit 1   # the one place that states a configuration's switches
    X="${X#--ship legacy}"   # the mode itself is said by run1 (ship_of), a base from before the ship table has no such switch
    J "j.$c.$cfg" "--no-json --print-switch --classes $c --fights 48 $W4 --seeds $SEEDS $X"; done; done
for c in $GAPC; do for s in 6001 6002; do
    J "gap.$c.$s" "--no-json --seed $s --classes $c --fights 1 --rating 0 --class-oracle 1 --gap-scenarios 0 --gap-dump --oracle-subject-only $W4 --spell-regret --oracle-prune target --oracle-pair 0.10 --oracle-nmin 4 --oracle-dump @D@"; done; done
J "t.mode-test" "--no-json --mode-test --mode-n 2 --mode-fights 4 --mode-class archer"
J "t.mode-test-v4" "--no-json --mode-test --mode-n 2 --mode-fights 4 --mode-class archer --env-set all"
J "t.mode-unit" "--no-json --mode-unit"
J "t.spot-test" "--no-json --spot-test --seed 1"
J "t.env-test" "--no-json --env-test"
J "t.util-test" "--no-json --util-test"
J "t.loot" "--no-json --classes beta1 --loot-report 2 --seeds 1,2"

# one job = one binary, one thread count. Output dir: by binary hash (a base run is reused).
run1() {   # run1 <bin> <hash> <threads> <name> <args> <ship args>
    local d="$PD/out-$2-t$3"; mkdir -p "$d"; local o="$d/$4"
    [[ -s "$o.done" ]] && return 0
    local a="${5//@B@/$o.baseline}"; a="${a//@D@/$o.dump}"; rm -f "$o.baseline" "$o.dump"
    # shellcheck disable=SC2086
    taskset -c "$CPUS" nice -n 10 "$1" $6 --threads "$3" $a >"$o.out" 2>"$o.err"; echo "rc=$?" > "$o.rc"
    echo 1 > "$o.done"
}
export -f run1; export PD CPUS
while IFS=$'\t' read -r name args; do for t in 1 8; do printf '%s\t%s\t%s\t%s\t%s\t%s\n' "$BB" "$BH" "$t" "$name" "$args" "$SHIP_BASE"; printf '%s\t%s\t%s\t%s\t%s\t%s\n' "$NB" "$NH" "$t" "$name" "$args" "$SHIP_NEW"; done; done < "$JOBS" \
    | awk -F'\t' '{ print ($4 ~ /^gap\.mage|^gap\.healer/ ? 0 : 1) "\t" $0 }' | sort -s -k1,1n | cut -f2- \
    | xargs -d '\n' -P "$NJ" -I{} bash -c 'IFS=$'"'"'\t'"'"' read -r b h t n a s <<<"$1"; run1 "$b" "$h" "$t" "$n" "$a" "$s"' _ {}

# THE NORMALISATION (only for comparing, never stored): the wall clock (the DECISIONS table's dec.us column, "ms each", "wall N s") and
# the per-run file names the battery itself chose (its --baseline / --oracle-dump paths) are blanked. Everything else is compared as printed.
NORM="$PD/norm.py"; cat > "$NORM" <<'PY'
import re, sys
o = sys.argv[1]
def rd(p):
    try:
        return open(p, encoding="utf-8", errors="replace").read()
    except OSError:
        return ""
sec, col, out = False, None, []
for line in rd(o + ".out").split("\n"):
    st = line.strip()
    if st == "DECISIONS": sec, col = True, None
    elif sec and col is None and st:
        h = line.split(); col = h.index("dec.us") if "dec.us" in h else -1
    elif sec and not st: sec, col = False, None
    elif sec and col is not None and col >= 0:
        t = line.split()
        if col < len(t): t[col] = "-"
        line = " ".join(t)
    line = re.sub(r"[0-9.]+ ms each", "- ms each", line)
    line = re.sub(r"\bwall [0-9.]+ s\b", "wall - s", line)
    line = line.replace(o, "@OUT@")
    out.append(line)
sys.stdout.write("\n".join(out) + "\n" + rd(o + ".rc") + "\n=== baseline\n" + rd(o + ".baseline") + "\n=== dump\n" + rd(o + ".dump"))
PY
nrm() { python3 -I "$NORM" "$1"; }
fail=0; n=0
while IFS=$'\t' read -r name args; do n=$((n + 1))
    for t in 1 8; do
        if ! cmp -s <(nrm "$PD/out-$BH-t$t/$name") <(nrm "$PD/out-$NH-t$t/$name"); then echo "DIFF  $name threads=$t (base vs new)"; fail=$((fail + 1)); fi; done
    for h in "$BH" "$NH"; do
        if ! cmp -s <(nrm "$PD/out-$h-t1/$name") <(nrm "$PD/out-$h-t8/$name"); then echo "NONDET $name binary=$h (threads 1 vs 8)"; [[ $h == "$NH" ]] && fail=$((fail + 1)); fi; done
    grep -q "rc=0" "$PD/out-$NH-t1/$name.rc" || echo "NOTE  $name exits $(cat "$PD/out-$NH-t1/$name.rc") (the same on both sides when not DIFF)"
done < "$JOBS"
echo "PROOF ITEMS 1-4: $n jobs x 2 thread counts, $fail difference(s)"

if [[ $TESTS == 1 ]]; then
    t5=0
    (cd "$ROOT" && SIM_OUT="$NB" SIM_NOBUILD=1 SIM_CLITEST=1 taskset -c "$CPUS" nice -n 10 tools/iaus_sim/run.sh > "$PD/clitest.log" 2>&1); grep -q "^CLI-CHECKS PASS" "$PD/clitest.log" && ! grep -q "CLI-CHECK FAILED" "$PD/clitest.log" && echo "ITEM5 SIM_CLITEST: pass ($(tail -n 1 "$PD/clitest.log" | cut -c1-120))" || { echo "ITEM5 SIM_CLITEST: FAILED (see $PD/clitest.log)"; grep "CLI-CHECK FAILED" "$PD/clitest.log"; t5=1; }
    for py in tools/iaus_sim/test_tune_driver.py tools/iaus_sim/test_mode_accept.py tools/iaus_sim/live/test_live.py; do
        # MFO_SIM_BIN: the tests of the ship table that need a simulator (test_ship.py). -v names a skip, and one of those is a failure here.
        log="$PD/$(basename "$py").log"
        (cd "$ROOT" && MFO_SIM_BIN="$NB" taskset -c "$CPUS" nice -n 10 python3 "$py" -v > "$log" 2>&1) && ! grep -q "skipped .MFO_SIM_BIN" "$log" && echo "ITEM5 $py: pass" || { echo "ITEM5 $py: FAILED (see $log)"; t5=1; }; done
    (cd "$ROOT" && TMPDIR="$PD" taskset -c "$CPUS" nice -n 10 tools/iaus_harness/run.sh > "$PD/harness.log" 2>&1) && echo "ITEM5 iaus_harness: pass ($(tail -n 1 "$PD/harness.log" | cut -c1-120))" || { echo "ITEM5 iaus_harness: FAILED"; t5=1; }
    fail=$((fail + t5))
fi
[[ $fail == 0 ]] && echo "PROOF PASS" || echo "PROOF FAIL ($fail)"
exit $(( fail > 0 ))
