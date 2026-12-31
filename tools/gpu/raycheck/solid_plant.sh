#!/usr/bin/env bash
# tools/gpu/raycheck/solid_plant.sh -- are the checks of the ray against the real shapes awake (RC-S3)? Host only, no card.
#   solid_plant.sh <out dir> <place.mfoenv>...     exit 0 = the clean text passes both checks and every planted fault fails at least one
# A row: file|sed expression|name. The expression must change one or two lines of a COPY of the files (the kernel, Env::BuildSolids / Invalid, the simulator's loader). The checks: tools/iaus_harness/solid_rows.cpp alone (R) and
# solidcheck over the places (S: the tree against all rows, and the kernel against the file's own triangles in double). A fault that stops a check by a signal or by the
# time limit counts as red too, and is printed as that. dllequiv/plant.sh holds the same kind of rows against the DLL's text.
# Give a place on its parent's land, one with a hidden quarter and one interior, or the loader's rows cannot show in S (R has them all).
set -uo pipefail
OUT="${1:?usage: solid_plant.sh <out dir> <place>...}"; shift; [[ $# -gt 0 ]] || { echo "solid_plant.sh: no places" >&2; exit 2; }
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"; mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"; Q=native/iaus/EnvQuery.cpp; K=native/iaus/kernel/KSolids.h; N=native/iaus/kernel/KEnvQuery.h; E=tools/iaus_sim/Env.h
PLANTS=(
    "$Q|s/m\[1\] = sz \* cy; /m[1] = -sz * cy; /|rotation-one-sign-wrong"
    "$Q|s/pos\.x \+ m\[0\] \* x \+ m\[1\] \* y \+ m\[2\] \* z\), static_cast<float>\(in\.pos\.y \+ m\[3\] \* x \+ m\[4\] \* y \+ m\[5\] \* z\), static_cast<float>\(in\.pos\.z \+ m\[6\] \* x \+ m\[7\] \* y/pos.x + m[0] * x + m[3] * y + m[6] * z), static_cast<float>(in.pos.y + m[1] * x + m[4] * y + m[7] * z), static_cast<float>(in.pos.z + m[2] * x + m[5] * y/|rotation-transposed"
    "$Q|s/x = static_cast<double>\(v\.x\) \* in\.scale, y = static_cast<double>\(v\.y\) \* in\.scale, z = static_cast<double>\(v\.z\) \* in\.scale;/x = static_cast<double>(v.x), y = static_cast<double>(v.y), z = static_cast<double>(v.z);/|scale-ignored"
    "$Q|s/if \(l\.parentLand\) continue;/continue;/|land-dropped"
    "$Q|s/if \(l\.parentLand\) continue;//|parent-land-used"
    "$Q|s/if \(\(l\.quadHide >> .*\) & 1\) continue;//|hidden-land-kept"
    "$Q|s/\(y >= 16 \? 2 : 0\) \+ \(x >= 16 \? 1 : 0\)/(y >= 16 ? 1 : 0) + (x >= 16 ? 2 : 0)/|hidden-quarters-swapped"
    "$Q|s/l\.gridX \* 4096 \+ x \* 128/l.gridX * 4096 + y * 128/; s/l\.gridY \* 4096 \+ y \* 128/l.gridY * 4096 + x * 128/|land-turned"
    "$K|s/kSightLayers\[\] = \{ 1, 2, 9, 10, 13, 17 \}/kSightLayers[] = { 1, 9, 10, 13, 17 }/|layer-missing-animstatic"
    "$K|s/kSightLayers\[\] = \{ 1, 2, 9, 10, 13, 17 \}/kSightLayers[] = { 1, 2, 4, 9, 10, 13, 17 }/|layer-too-many"
    "$K|s/k\.full = true; return false;/return false;/|stack-overflow-swallowed"
    "$K|s/if \(k\.n >= kSolidStack\) \{ k\.full = true; return false; \} k\.at\[k\.n\+\+\] = /if (k.n < 12) k.at[k.n++] = /|stack-of-twelve"
    "$K|s/if \(a_any\) return true; \}/return true; }/|first-not-nearest"
    "$K|s/if \(a_any\) return true; \}/if (a_any) return false; }/|any-hit-says-clear"
    "$K|s/i < n\.at \+ n\.count; \+\+i/i + 1 < n.at + n.count; ++i/|leaf-bound-one-short"
    "$K|s/for \(std::uint32_t i = n\.at; i/for (std::uint32_t i = n.at + (n.count > 1); i/|leaf-bound-one-late"
    "$K|s/cur = bFirst \? n\.at \+ 1 : n\.at; down = true; \}/cur = n.at; down = true; }/|a-child-twice"
    "$K|s/else if \(ia \|\| ib\) \{ cur = ia/else if (ia) { cur = ia/|the-second-child-alone"
    "$K|s/\(t == h\.t && static_cast<std::int32_t>\(i\) < h\.row\)/t == h.t/|tie-to-the-last"
    "$K|s/\(t == h\.t && static_cast<std::int32_t>\(i\) < h\.row\)/false/|tie-to-the-walks-order"
    "$K|s/kSolidPad = 0\.5f;/kSolidPad = -0.5f;/|box-too-small"
    "$K|s/kSightLayers\[\] = \{ 1, 2, 9, 10, 13, 17 \}/kSightLayers[] = { 1, 2, 9, 13, 17 }/|layer-missing-props"
    "$K|s/kSolidEdge = 0\.05f;/kSolidEdge = 0.0f;/|edge-tolerance-gone"
    "$K|s/kSolidEdge = 0\.05f;/kSolidEdge = 2.0f;/|edge-tolerance-wide"
    "$K|s/if \(v < 0\.0f && v \* v \* nn > near \* .*\) return false;/if (v < -1.0f) return false;/|edge-v-unmeasured"
    "$K|s/s \* s \* nn > near \* \(ex \* ex \+ ey \* ey \+ ez \* ez\)/s * s * nn > near/|edge-third-unscaled"
    "$K|s/if \(!Slab\(r, lo, hi, 1\.0f, tn, tf\) .* return false;/(void)tn; (void)tf;/|own-box-forgotten"
    "$N|s/if \(hit\) block\(SolidInstanceOf/if (hit \&\& h.t < tEnd) block(SolidInstanceOf/|the-meshs-margin-again"
    "$Q|s/if \(std::find\(held\.begin\(\), held\.end\(\), std::uint8_t\{ 0 \}\) != held\.end\(\)\) return .*;/;/|a-row-in-no-leaf-let-by"
    "$Q|s/if \(!inside\(o, lo, hi\)\) return .a solid row stands out of its leaf's box.;//|a-row-out-of-its-box-let-by"
    "$Q|s/if \(!inside\(o, s->nodes\[c\]\.lo, s->nodes\[c\]\.hi\)\) return [^;]*;//|a-child-out-of-its-box-let-by"
    "$Q|s/kFar = 1\.0e7f;/kFar = 3.0e38f;/|a-place-past-any-world-let-by"
    "$E|s/c\.parentLand = parentLand;/c.parentLand = false;/|the-loader-parent-land"
    "$E|s/c\.quadHide = static_cast<std::uint8_t>\(o\[.quadHide.\]\.num\(\)\);/;/|the-loader-hidden-quarter"
    "$E|s/\{ I\.rot\[0\], I\.rot\[1\], I\.rot\[2\] \}, I\.scale/{ I.rot[0], I.rot[1], I.rot[2] }, 1.0f/|the-loader-scale"
    "$N|s/== kSolidLand \? Blocker::Terrain : Blocker::Solid/== kSolidLand ? Blocker::Solid : Blocker::Terrain/|terrain-and-solid-swapped"
    "$N|s/a_t\.solids \? SolidsOf\(a_v\) : nullptr;/SolidsOf(a_v);/|the-switch-ignored"
    "$N|s/a_t\.solids \? SolidsOf\(a_v\) : nullptr;/a_t.solids \&\& a_t.wallH < -1.0f ? SolidsOf(a_v) : nullptr;/|the-switch-dead"
    "$Q|s/n\.lo\[k\] = std::min\(n\.lo\[k\], lo\[k\]\); n\.hi\[k\] = std::max\(n\.hi\[k\], hi\[k\]\);/n.lo[k] = lo[k]; n.hi[k] = hi[k];/|node-box-of-its-last-child"
)
build() { local d="$1"; CPU=(taskset -c "${CPUS:-0-5}" nice -n 19); local F=(g++ -std=c++23 -O2 -ffp-contract=off -pthread -w -I "$d/native" -I "$d/tools" -I "$ROOT/native" -I "$ROOT/tools" -I "$ROOT/tools/gpu/raycheck")
    "${CPU[@]}" "${F[@]}" -DMFO_K_STD=1 -DSOLID_STANDALONE "$d/$Q" "$ROOT/native/iaus/PathSearch.cpp" "$ROOT/tools/iaus_harness/solid_rows.cpp" -o "$d/rows" > "$d/build.log" 2>&1 & local a=$!
    "${CPU[@]}" "${F[@]}" "$d/$Q" "$ROOT/native/iaus/PathSearch.cpp" "$ROOT/tools/gpu/raycheck/solidcheck.cpp" -o "$d/check" >> "$d/build2.log" 2>&1; local r=$?; wait $a && [[ $r == 0 ]]; }
red() { local rc="$1"; if (( rc == 124 )); then echo "TIME"; elif (( rc > 128 )); then echo "died $((rc - 128))"; elif (( rc )); then echo "red"; else echo "green"; fi; }
bad=0; n=0
for row in "|clean" "${PLANTS[@]}"; do
    name="${row##*|}"; d="$OUT/$name"; rm -rf "$d"; mkdir -p "$d/native/iaus/kernel" "$d/tools/iaus_sim"; cp "$ROOT/$E" "$d/tools/iaus_sim/"; cp "$ROOT/$Q" "$d/native/iaus/"; cp "$ROOT"/native/iaus/*.h "$d/native/iaus/"; cp "$ROOT"/native/iaus/kernel/*.h "$d/native/iaus/kernel/"
    if [[ "$name" != clean ]]; then file="${row%%|*}"; ex="${row#*|}"; ex="${ex%|*}"; sed -E -i "$ex" "$d/$file"; c="$(diff "$ROOT/$file" "$d/$file" | grep -c '^<')"; [[ "$c" == 1 || "$c" == 2 ]] || { echo "NOMATCH $name ($c lines)"; bad=1; continue; }; fi
    build "$d" || { echo "BUILD $name: $(grep -m1 error "$d"/build*.log)"; bad=1; continue; }
    timeout 120 "$d/rows" > "$d/rows.txt" 2>&1; R="$(red $?)"; timeout 600 taskset -c "${CPUS:-0-5}" nice -n 19 "$d/check" --rays "${RAYS:-1000}" "$@" > "$d/check.txt" 2>&1; S="$(red $?)"
    if [[ "$name" == clean ]]; then echo "clean: R $R, S $S"; [[ "$R$S" == greengreen ]] || { tail -n 5 "$d/rows.txt"; tail -n 5 "$d/check.txt"; exit 1; }; else n=$((n + 1)); [[ "$R$S" == greengreen ]] && { echo "NOT SEEN $name"; bad=1; } || echo "caught $name: R $R ($(grep -c FAIL "$d/rows.txt") rows), S $S ($(grep -c FAIL "$d/check.txt") gates)"; rm -f "$d/rows" "$d/check"; fi
done
echo "solid_plant: $n faults, $( (( bad )) && echo FAIL || echo PASS )"; exit $bad
