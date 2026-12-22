#!/usr/bin/env bash
# tools/gpu/smemcheck.sh <linked HIP program>... -- refuses device code that a COMPILER BUG reads wrongly (found by movecheck, GPU slice G5c).
# hipcc 5.7 (clang 17): loop strength reduction walks a table of rows by the address of a byte member (&row.gen, offset 1) and reads the row's 8-byte
# member as s_load_b64 [that address, imm 7]. A scalar load drops the two low bits of the address and of the immediate EACH, so it reads 4 bytes too low:
# kSpotRules[k].families came back as 0 and no spot was ever generated on the card. No diagnostic, the same at -O1, -O2 and -O3.
# Every device build that is RUN passes -mllvm -disable-lsr, and this check stands behind it: a scalar load whose immediate is no multiple of 4 cannot be right.
# --selftest: a line it must refuse, one it must take. Exit 1: such a load, or a program with no device code.
set -uo pipefail
odd() { awk '/^[ \t]*s_load_/ && match($0, /, (0x[0-9a-f]+|-?[0-9]+)[ \t]+\/\//) { x = substr($0, RSTART + 2, RLENGTH - 2); sub(/[ \t].*/, "", x); d = substr(x, length(x), 1); n = index("0123456789abcdef", d) - 1; if (x !~ /^0x/) n = x + 0; if (n % 4) print }'; }
if [[ "${1:-}" == --selftest ]]; then
    [[ -n "$(printf '\ts_load_b64 s[72:73], s[4:5], 0x7           // 0000000D30B4: F4041202\n' | odd)" && -z "$(printf '\ts_load_b64 s[72:73], s[4:5], 0x1c          // 0000000D30B4: F4041202\n\ts_load_b32 s7, s[4:5], null // 00: F4\n' | odd)" ]] || { echo "smemcheck selftest: FAIL"; exit 1; }
    echo "smemcheck selftest: PASS"; exit 0
fi
LL="${LLVM_BIN:-/usr/lib/llvm-17/bin}"; bad=0
for f in "$@"; do
    d="$(mktemp -d)" || exit 1; T=""
    objcopy -O binary --only-section=.hip_fatbin "$f" "$d/fat" && T="$("$LL/clang-offload-bundler" --list --type=o --input="$d/fat" | grep amdgcn | head -1)"
    if [[ -z "$T" ]] || ! "$LL/clang-offload-bundler" --unbundle --type=o --targets="$T" --input="$d/fat" --output="$d/co" || ! "$LL/llvm-objdump" -d "$d/co" > "$d/s" || ! grep -q 's_load_' "$d/s"; then echo "smemcheck $f: no device code read"; bad=1; rm -rf "$d"; continue; fi
    n="$(grep -c 's_load_' "$d/s")"; o="$(odd < "$d/s")"; rm -rf "$d"
    if [[ -n "$o" ]]; then echo "smemcheck $f: a scalar load at an odd offset (loop strength reduction is on?): $(head -1 <<<"$o" | tr -s ' \t' ' ')"; bad=1; else echo "smemcheck $f: $n scalar loads, every offset a multiple of 4"; fi
done
[[ $# -gt 0 && $bad == 0 ]]
