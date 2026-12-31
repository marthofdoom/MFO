#!/usr/bin/env bash
# Build and run the IAUS core harness with the host compiler (no CommonLib, no engine). Card I2.
# Usage: tools/iaus_harness/run.sh            (from the repo root, or anywhere)
#        CXX=clang++ tools/iaus_harness/run.sh
# The movement rows alone (the same golden file on any compiler; --write rewrites it after a deliberate change of a t.spot* / spot curve / generator):
#        g++ -std=c++23 -O2 -DMFO_K_STD=1 -DMOVE_STANDALONE -I native native/iaus/{Curves,Catalogue,ClassCurves,Score,Decide,EnvQuery,PathSearch,EnvTrust,Spots,MovePass,SpellWorth}.cpp \
#            tools/iaus_harness/move_rows.cpp -o move_rows && ./move_rows tools/iaus_harness/golden_move.txt [--write]
# The gear judge's rows alone: the g++ line in the head of gear_rows.cpp. The solid shapes' rows: solid_rows.cpp. The sidestep's: sidestep_rows.cpp
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="${TMPDIR:-/tmp}/iaus_harness"
# TES walk check: no code under native/ may call RE::TES::ForEachReference / ForEachReferenceInRange (crash on AE, logistics/Logistics.h has the
# safe walk). Comments are skipped; cell->ForEachReference* is fine. A TES object = TES::GetSingleton(), tes / a_tes, or a name set from either.
find "$ROOT/native" \( -name 'build*' -o -name vcpkg_installed \) -prune -o -type f \( -name '*.cpp' -o -name '*.h' \) -print0 | xargs -0 perl -0777 -ne '
    s{//[^\n]*|/\*.*?\*/|("(?:\\.|[^"\\\n])*"|\x27(?:\\.|[^\x27\\\n])\x27)}{ defined $1 ? $1 : "\n" x (() = $& =~ /\n/g) }gse;
    my %v = (tes => 1, a_tes => 1);
    $v{$1} = 1 while /\b(\w+)\s*=\s*(?:RE::)?TES::GetSingleton\s*\(\s*\)(?!\s*(?:->|\.))/g;
    $v{$1} = 1 while /\bTES\s*\*\s*(?:const\s+)?(\w+)/g;
    my $n = join "|", keys %v;
    while (/(?:\bTES::(?:GetSingleton\s*\(\s*\)\s*->\s*)?|\b(?:$n)\s*->\s*)ForEachReference(?:InRange)?\b/g) {
        print "FAIL: TES reference walk: $ARGV:", 1 + (substr($_, 0, $-[0]) =~ tr/\n//), "\n"; $bad = 1;
    }
    END { $? = 1 if $bad }
'
# end of the TES walk check
# -DMFO_K_STD=1: the kernel subset's K:: math is the host libm here, as in the DLL (kernel/KCore.h; GPU slice G3), so every number is the one
# it was before the scorer moved into native/iaus/kernel/.
"${CXX:-g++}" -std=c++23 -O2 -Wall -Wextra -Wpedantic -Wconversion -Wno-sign-conversion -DMFO_K_STD=1 \
    -I "$ROOT/native" \
    "$ROOT/native/iaus/Curves.cpp" "$ROOT/native/iaus/Catalogue.cpp" "$ROOT/native/iaus/ClassCurves.cpp" "$ROOT/native/iaus/Score.cpp" \
    "$ROOT/native/iaus/Decide.cpp" "$ROOT/native/iaus/Explain.cpp" "$ROOT/native/iaus/Generate.cpp" "$ROOT/native/iaus/SpellWorth.cpp" \
    "$ROOT/native/iaus/EnvQuery.cpp" "$ROOT/native/iaus/PathSearch.cpp" "$ROOT/native/iaus/EnvTrust.cpp" "$ROOT/native/iaus/Spots.cpp" "$ROOT/native/iaus/MovePass.cpp" \
    -DMOVE_GOLDEN="\"$ROOT/tools/iaus_harness/golden_move.txt\"" "$ROOT/tools/iaus_harness/move_rows.cpp" "$ROOT/tools/iaus_harness/gear_rows.cpp" "$ROOT/tools/iaus_harness/solid_rows.cpp" "$ROOT/tools/iaus_harness/sidestep_rows.cpp" \
    "$ROOT/tools/iaus_harness/harness.cpp" -o "$OUT"
# The iaus-five probes' own rows (native/selftest/*Calc.h; no kernel in them)
"${CXX:-g++}" -std=c++23 -O2 -Wall -Wextra -Wpedantic -Wconversion -Wno-sign-conversion -I "$ROOT/native" "$ROOT/tools/iaus_harness/probe_rows.cpp" -o "${OUT}_probe"
"${OUT}_probe"
exec "$OUT"
