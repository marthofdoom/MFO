#!/usr/bin/env bash
# Build and run the off-class storage rule tests with the host compiler (no CommonLib, no engine), then plant one fault per rule
# into a copy of the header and require the test to FAIL on each.
# Usage: tools/storage_rules_test/run.sh            (from the repo root, or anywhere)
#        CXX=clang++ tools/storage_rules_test/run.sh
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="${TMPDIR:-/tmp}/storage_rules_test"
mkdir -p "$OUT/plant/logistics"
build() {   # $1 = include root, $2 = binary
    "${CXX:-g++}" -std=c++23 -O2 -Wall -Wextra -Wpedantic -Wconversion -Wno-sign-conversion -Wsign-compare \
        -I "$1" "$ROOT/tools/storage_rules_test/test.cpp" -o "$2"
}
build "$ROOT/native" "$OUT/test"
"$OUT/test"

HDR="$ROOT/native/logistics/StorageRules.h"
plant() {   # $1 = what the fault is, $2 = sed script
    sed "$2" "$HDR" > "$OUT/plant/logistics/StorageRules.h"
    if cmp -s "$HDR" "$OUT/plant/logistics/StorageRules.h"; then echo "PLANT DID NOT APPLY: $1"; exit 1; fi
    build "$OUT/plant" "$OUT/planted"
    if "$OUT/planted" > /dev/null; then echo "PLANT NOT CAUGHT: $1"; exit 1; fi
    echo "caught: $1"
}
plant "the MEO switch is ignored"        's/return !a_meoLoaded || /return /'
plant "enchanted bases go in"            's/ || !a_baseEnchanted || / || a_baseEnchanted || /'
plant "staves are refused"               's/ || a_staffEnchantment;/;/'
plant "any name prefix matches"          's/ \&\&$/ \&\& true;/; /substr(a_plain.size()).starts_with(kOf)/d'
plant "two candidate bases are taken"    's/if (one) return Pick::Ambiguous;/if (one) break;/'
plant "two copies are taken"             's/one->count != 1 || /false || /'
plant "another entry's piece is taken"   's/ || one->tracked / /'
plant "a second claimant is ignored"     's/ || one->otherClaim)/)/'
plant "an unmarked piece is taken"       's/ || !one->marked / /'
plant "a player enchantment is MEO's"    's/ \&\& a_costOverride;/;/'
plant "a second copy sells a kept piece" 's/return a_count == 1 || !a_mayEnter;/return a_count == 1;/'
plant "a better copy may be sold"        's/return a_copyHasOwnData ? a_count : 1;/return 1;/'
plant "a gone entry counts as stored"    's/return a_inChest > 0 ? Standing::Stored : Standing::Gone;/return Standing::Stored;/'
plant "an unread chest sells"            's/a_s == Standing::Unknown ? SameBase::HoldAll : SameBase::Judge/SameBase::Judge/'
plant "re-point while he carries one"    's/return a_carried == 0;/return a_carried >= 0;/'
plant "removal sends the old base"       's/if (a_s == Standing::Stored) return Return::AsRecorded;/if (a_s != Standing::Unknown) return Return::AsRecorded;/'
