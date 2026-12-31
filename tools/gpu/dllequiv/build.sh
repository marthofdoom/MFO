#!/usr/bin/env bash
# tools/gpu/dllequiv/build.sh -- build fuzz.cpp against one tree's pure IAUS core with the DLL's compiler (GPU slice G3).
#   build.sh <tree root> <out dir> [msvc|gxx]   writes <out>/fuzz.exe (msvc) or <out>/fuzz (gxx) and <out>/fill.sig
# msvc: msvc-wine cl, the DLL's Release flags (native/CMakeLists.txt + _toolchains/mfo-localbuild.sh: /O2 /Ob2 /DNDEBUG /std:c++latest
#   /permissive- /Zc:preprocessor /EHsc), the static CRT (/MT) so the libm the scorer calls is Microsoft's ucrt, never Wine's ucrtbase.
#   Run it with wine. gxx: the harness's g++ flags with -DMFO_K_STD=1 (a quick host twin of the same check), and MFO_SORT_CHECK (kernel/KList.h: a sort whose comparator leaves two different rows equal is counted).
# MSVC_BIN overrides the msvc-wine bin dir, CPUS (0-7) the core list. The fuzz source is always THIS script's own (one source, both trees).
set -euo pipefail
TREE="$(cd "$1" && pwd)"; OUT="$2"; CC="${3:-msvc}"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MSVC_BIN="${MSVC_BIN:-/mnt/gaming/modlists/Projects/_toolchains/msvc/bin/x64}"
mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
python3 -I "$HERE/gen_fill.py" "$TREE/native" "$OUT/fill.inc" > "$OUT/fill.sig"
cp "$HERE/fuzz.cpp" "$HERE/ViewOf.h" "$HERE/EnvProbe.inc" "$HERE/GenProbe.inc" "$HERE/DecideProbe.inc" "$HERE/SpotProbe.inc" "$HERE/LearnProbe.inc" "$HERE/MoveProbe.inc" "$HERE/MoveTwin.h" "$HERE/SidestepProbe.inc" "$OUT/"   # G4b: ViewOf.h (used only where the tree has kernel/KSnap.h)
SRCS=()
for f in Curves Catalogue Score Decide Explain SpellWorth Generate EnvQuery PathSearch EnvTrust Spots MovePass; do SRCS+=("$TREE/native/iaus/$f.cpp"); done   # G4c2: + Generate, G5a: + EnvQuery, PathSearch, G5b: + EnvTrust, Spots, G5c: + MovePass
CPU=(taskset -c "${CPUS:-0-7}" nice -n 19)
case "$CC" in
    msvc)
        cd "$OUT"
        PATH="$MSVC_BIN:$PATH" WINEDEBUG=-all "${CPU[@]}" cl /nologo /O2 /Ob2 /DNDEBUG /std:c++latest /permissive- /Zc:preprocessor /EHsc /MT \
            /I "$TREE/native" /I "$OUT" "${SRCS[@]}" "$OUT/fuzz.cpp" /Fe"$OUT/fuzz.exe" > "$OUT/build.log" 2>&1 || { tail -20 "$OUT/build.log"; exit 1; } ;;
    gxx)
        "${CPU[@]}" g++ -std=c++23 -O2 -DMFO_K_STD=1 -DMFO_SORT_CHECK=1 -I "$TREE/native" -I "$OUT" "${SRCS[@]}" "$OUT/fuzz.cpp" -o "$OUT/fuzz" > "$OUT/build.log" 2>&1 || { tail -20 "$OUT/build.log"; exit 1; } ;;
    *) echo "build.sh: msvc or gxx" >&2; exit 2 ;;
esac
cat "$OUT/fill.sig" "$OUT/fill_new.sig"
