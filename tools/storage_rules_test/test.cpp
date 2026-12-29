// tools/storage_rules_test -- the pure rules of off-class storage beside MEO (native/logistics/StorageRules.h).
// RUN: tools/storage_rules_test/run.sh   (host g++ or CXX=clang++; exit code = number of failed checks).
//      run.sh also plants one fault per rule into a copy of the header and requires each to FAIL the test.
// Not part of the CMake/CI build: the DLL never links it. It compiles the header Storage.cpp calls.
#include "logistics/StorageRules.h"

#include <cstdio>
#include <vector>

using namespace MFO::Logistics::Storage::Rules;

namespace {
    int g_failed = 0;
    int g_checks = 0;
    void Check(bool ok, const char* what) {
        ++g_checks;
        if (!ok) { ++g_failed; std::printf("  [FAIL] %s\n", what); }
    }
    Pick Run(const std::vector<Candidate>& a_c, std::uint32_t& a_base) {
        a_base = 0;
        return PickConverted(a_c, a_base);
    }
}

int main() {
    // may a piece go into the chest
    Check(MayEnterChest(false, true, false), "without MEO an enchanted base is stored as before");
    Check(MayEnterChest(false, false, false), "without MEO a plain base is stored");
    Check(!MayEnterChest(true, true, false), "with MEO an enchanted base stays in his pack");
    Check(MayEnterChest(true, false, false), "with MEO a plain (socketed or not) base is stored");
    Check(MayEnterChest(true, true, true), "with MEO a staff is stored (MEO never converts a staff enchantment)");

    // the name shape
    Check(NamedFrom("Iron Sword of Flames", "Iron Sword"), "'X of Y' comes from X");
    Check(!NamedFrom("Iron Sword", "Iron Sword"), "the same name is not the converted shape");
    Check(!NamedFrom("Iron Swordfish of Flames", "Iron Sword"), "a longer word is not X");
    Check(!NamedFrom("Iron Sword of ", "Iron Sword"), "'of' needs a suffix");
    Check(!NamedFrom("Steel Sword of Flames", "Iron Sword"), "another item is not X");
    Check(!NamedFrom(" of Flames", ""), "an unnamed plain piece matches nothing");

    // which piece in the chest
    std::uint32_t b = 0;
    Check(Run({}, b) == Pick::None, "an empty chest has nothing");
    Check(Run({ { 7, 0 } }, b) == Pick::None && b == 0, "a candidate with no copy is nothing");
    Check(Run({ { 7, 1 } }, b) == Pick::Take && b == 7, "one unclaimed plain piece is his");
    Check(Run({ { 7, 0 }, { 8, 1 } }, b) == Pick::Take && b == 8, "an absent candidate does not make it ambiguous");
    Check(Run({ { 7, 1 }, { 8, 1 } }, b) == Pick::Ambiguous && b == 0, "two possible bases: no pick");
    Check(Run({ { 7, 2 } }, b) == Pick::Ambiguous && b == 0, "two copies could be two followers': no pick");
    Check(Run({ { 7, 1, true, false } }, b) == Pick::Ambiguous && b == 0, "another entry's own base is never handed out");
    Check(Run({ { 7, 1, false, true } }, b) == Pick::Ambiguous && b == 0, "a second claimant: no pick");

    std::printf("storage_rules_test: %d check(s), %d failed\n", g_checks, g_failed);
    return g_failed;
}
