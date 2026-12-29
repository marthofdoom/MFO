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

    // which piece in the chest ({ base, count, marked, tracked, otherClaim })
    std::uint32_t b = 0;
    Check(Run({}, b) == Pick::None, "an empty chest has nothing");
    Check(Run({ { 7, 0, true } }, b) == Pick::None && b == 0, "a candidate with no copy is nothing");
    Check(Run({ { 7, 1, true } }, b) == Pick::Take && b == 7, "one unclaimed converted piece is his");
    Check(Run({ { 7, 0, true }, { 8, 1, true } }, b) == Pick::Take && b == 8, "an absent candidate does not make it ambiguous");
    Check(Run({ { 7, 1, true }, { 8, 1, true } }, b) == Pick::Ambiguous && b == 0, "two possible bases: no pick");
    // two followers: an 'Ebony Sword of Frost' MEO converted, and a plain Ebony Sword
    Check(Run({ { 7, 2, true } }, b) == Pick::Ambiguous && b == 0, "both lie there: the move takes either, no pick");
    Check(Run({ { 7, 1, false } }, b) == Pick::Ambiguous && b == 0, "only the other's plain sword is left: never handed out");
    Check(Run({ { 7, 1, true, true } }, b) == Pick::Ambiguous && b == 0, "another entry's own base is never handed out");
    Check(Run({ { 7, 1, true, false, true } }, b) == Pick::Ambiguous && b == 0, "a second claimant: no pick");

    // MEO's mark
    Check(MeoBuiltEnchant(0xFF000801u, true), "a created enchantment with the cost override is MEO's");
    Check(!MeoBuiltEnchant(0xFF000801u, false), "a player-crafted enchantment is not");
    Check(!MeoBuiltEnchant(0x0001E2CDu, true), "a record enchantment is not");

    // two copies of a kept piece
    Check(SingleEnough(2, false), "a second copy of a refused piece does not make it sell");
    Check(!SingleEnough(2, true), "two copies of a movable piece: no store, as before");
    Check(SingleEnough(1, true), "one copy stores");
    Check(HeldOfRefused(1, false) == 1 && HeldOfRefused(1, true) == 1, "he always keeps one");
    Check(HeldOfRefused(3, false) == 1, "identical spares sell");
    Check(HeldOfRefused(2, true) == 2, "copies that differ are all kept");

    // a gone entry and a new copy
    Check(EntryStanding(true, false, 0) == Standing::Stored, "without MEO the record is taken as it is");
    Check(EntryStanding(false, true, 1) == Standing::Stored, "it lies in the chest");
    Check(EntryStanding(false, true, 0) == Standing::Gone, "MEO converted it: gone");
    Check(EntryStanding(false, false, 0) == Standing::Unknown, "the chest is not read: unknown");
    Check(SameBaseRecorded(Standing::Stored) == SameBase::Sell, "a copy of a stored piece sells");
    Check(SameBaseRecorded(Standing::Gone) == SameBase::Judge, "a new copy of a gone piece is judged afresh");
    Check(SameBaseRecorded(Standing::Unknown) == SameBase::HoldAll, "unknown: nothing sold");

    // already carrying the plain base
    Check(MayRepoint(0), "he has none: ask for it");
    Check(!MayRepoint(1), "he carries that base already: wait");

    // roster removal
    Check(DecideReturn(Standing::Stored, Pick::None) == Return::AsRecorded, "a piece that is there goes back as recorded");
    Check(DecideReturn(Standing::Gone, Pick::Take) == Return::Converted, "a converted piece goes back as what it became");
    Check(DecideReturn(Standing::Gone, Pick::None) == Return::KeepRecord, "nothing to send: keep the record");
    Check(DecideReturn(Standing::Gone, Pick::Ambiguous) == Return::KeepRecord, "cannot be told: keep the record");
    Check(DecideReturn(Standing::Unknown, Pick::None) == Return::KeepRecord, "chest not read: keep the record");

    // do the copies possibly differ (N4): poison / favourite are not in the snapshot, but each lives in an extra list
    Check(!CopiesMayDiffer(true, 0), "bare copies are alike");
    Check(CopiesMayDiffer(true, 1), "one copy with any extra data keeps all");
    Check(CopiesMayDiffer(false, 0), "no entry to look at: keep all");
    Check(HeldOfRefused(2, CopiesMayDiffer(true, 1)) == 2, "a charged / quest / cannot-wear / poisoned copy keeps both");

    // a store past its window (N3)
    Check(StoreStillMoving(true, false), "a fresh store is on its way");
    Check(!StoreStillMoving(true, true), "an expired store holds nothing back");
    Check(!StoreStillMoving(false, false), "another kind of move is no store");

    // a removal while the chest is not read (N1)
    Check(RemovalStep(false, Standing::Unknown, false) == Removal::Wait, "not read yet: wait");
    Check(RemovalStep(false, EntryStanding(false, true, 1), false) == Removal::Settle &&
              DecideReturn(EntryStanding(false, true, 1), Pick::None) == Return::AsRecorded,
          "once read, the unchanged piece goes back as recorded");
    Check(RemovalStep(false, Standing::Unknown, true) == Removal::GiveUp &&
              DecideReturn(Standing::Unknown, Pick::None) == Return::KeepRecord,
          "at the bound the record stays and nothing moves");
    Check(RemovalStep(false, Standing::Stored, true) == Removal::Settle, "a readable piece is settled even at the bound");
    Check(RemovalStep(true, Standing::Stored, false) == Removal::Cancel, "he is back: nothing moves");
    Check(MayQueueReturn(0) && MayQueueReturn(kMaxPendingReturns - 1), "there is room to wait");
    Check(!MayQueueReturn(kMaxPendingReturns), "the list is bounded");

    std::printf("storage_rules_test: %d check(s), %d failed\n", g_checks, g_failed);
    return g_failed;
}
