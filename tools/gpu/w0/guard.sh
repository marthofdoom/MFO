#!/usr/bin/env bash
# tools/gpu/w0/guard.sh <log> <command...> -- runs a command on the card and watches it: hotspot, memory temperature and power every half second into
# <log>; the command is stopped above 85 C (hotspot or memory) or when a sensor cannot be read. Exit 85 = stopped by the guard.
set -uo pipefail
LOG="$1"; shift
H=(/sys/class/drm/card1/device/hwmon/hwmon*); H="${H[0]}"; MAX="${GUARD_MAX_C:-85}"
rd() { cat "$H/$1" 2>/dev/null; }
row() { local j m p; j=$(rd temp2_input); m=$(rd temp3_input); p=$(rd power1_average); [[ -n "$j" && -n "$m" && -n "$p" ]] || return 1; J=$((j / 1000)); M=$((m / 1000)); printf '%s hotspot %d mem %d W %d\n' "$(date +%s.%1N)" $J $M $((p / 1000000)) >>"$LOG"; }
: >"$LOG"; row || { echo "guard: no sensors, not started" >&2; exit 85; }
"$@" & pid=$!
while kill -0 $pid 2>/dev/null; do
    if ! row || (( J > MAX || M > MAX )); then echo "guard: stopped (hotspot ${J:-?} mem ${M:-?})" >&2; kill $pid; wait $pid; exit 85; fi
    sleep 0.5
done
wait $pid; rc=$?
awk '{ if ($3 > a) a = $3; if ($5 > b) b = $5; if ($7 > c) c = $7; s += $7 } END { printf "guard: %d samples, max hotspot %d C, max mem %d C, max %d W, mean %d W\n", NR, a, b, c, s / NR }' "$LOG" >&2
exit $rc
