#pragma once
// logistics/StorageRules.h -- the PURE rules of off-class storage beside MEO (marth-enchanting-overhaul): may a piece go into the
// MFO chest, and which piece in the chest is the converted form of a stored one that is gone. No engine type, no CommonLib:
// logistics/Storage.cpp feeds them, tools/storage_rules_test compiles them with the host compiler.
//
// WHY. MEO turns a "generic" enchanted base into the plain base plus a gem (and, with its uncovered-generics toggle off, strips
// others to the plain base) as soon as one lands in a container; living followers are exempt, containers are not. So a piece
// stored in the MFO chest would lose its base form there: it could never be asked back, and its tempering is gone.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace MFO::Logistics::Storage::Rules {

    // THE ONE ANSWER to "may this piece go into the chest". MEO's public interface (MEO_API.h) cannot say whether it would convert
    // a base, so the rule is the narrowest one MEO's installer proves: it converts / strips only records that carry an enchantment
    // of their own, and never a staff enchantment (class "keep-cast"). Caught needlessly: artifacts, uniques, quest and named
    // enchanted pieces, and generics MEO has no gem for while its uncovered-generics toggle is on.
    constexpr bool MayEnterChest(bool a_meoLoaded, bool a_baseEnchanted, bool a_staffEnchantment) {
        return !a_meoLoaded || !a_baseEnchanted || a_staffEnchantment;
    }

    // Beside MEO a refused piece is never moved, so a second copy cannot confuse a confirm: it is judged like a single one.
    constexpr bool SingleEnough(std::int32_t a_count, bool a_mayEnter) { return a_count == 1 || !a_mayEnter; }

    // How many copies of a refused piece worth keeping are held back from the sale. The sale removes by base form and cannot
    // choose the copy, so the spares sell only when no copy may have data of its own (CopiesMayDiffer below).
    constexpr std::int32_t HeldOfRefused(std::int32_t a_count, bool a_copyHasOwnData) { return a_copyHasOwnData ? a_count : 1; }

    // Do the copies of a piece possibly differ? The sale removes by base and cannot choose the copy. The inventory snapshot carries
    // temper, enchantment, name, charge, quest alias and cannot-wear; it does NOT carry poison or a favourite mark. All of those
    // live in an extra data list, so ANY list on any copy (or no entry to look at) keeps every copy.
    constexpr bool CopiesMayDiffer(bool a_entryKnown, std::size_t a_extraLists) { return !a_entryKnown || a_extraLists != 0; }

    // Is a move into the chest still on its way? One past its confirm window is not: its owner may be dismissed or unloaded and
    // never settle it, and it must not hold other retrievals back.
    constexpr bool StoreStillMoving(bool a_isStore, bool a_pastDeadline) { return a_isStore && !a_pastDeadline; }

    // Is a recorded piece really in the chest? A base MEO cannot convert is taken at its record. Else the chest decides.
    enum class Standing : std::uint8_t { Stored, Gone, Unknown };
    constexpr Standing EntryStanding(bool a_mayEnter, bool a_chestRead, std::int32_t a_inChest) {
        if (a_mayEnter) return Standing::Stored;
        if (!a_chestRead) return Standing::Unknown;
        return a_inChest > 0 ? Standing::Stored : Standing::Gone;
    }

    // He carries a copy of a base he has a record of: sell it (the record's piece is there), hold every copy (cannot tell yet),
    // or judge it as if there were no record (the recorded piece is gone).
    enum class SameBase : std::uint8_t { Sell, HoldAll, Judge };
    constexpr SameBase SameBaseRecorded(Standing a_s) {
        if (a_s == Standing::Stored) return SameBase::Sell;
        return a_s == Standing::Unknown ? SameBase::HoldAll : SameBase::Judge;
    }

    // MEO's mark on a piece it converted: it builds the instance enchantment at runtime (an FF form) and always sets the cost
    // override flag (MEO plugin.cpp IsMEOBuiltEnchant; a player-crafted enchantment has no such flag, by MEO's account).
    constexpr bool MeoBuiltEnchant(std::uint32_t a_enchFormID, bool a_costOverride) {
        return a_enchFormID >= 0xFF000000u && a_costOverride;
    }

    // The name half of "the same item without its enchantment": "<plain name> of <suffix>" (MEO's installer pairs untemplated
    // generics with their base by exactly this shape). The template root is the other half (Storage.cpp).
    constexpr bool NamedFrom(std::string_view a_enchanted, std::string_view a_plain) {
        constexpr std::string_view kOf = " of ";
        return !a_plain.empty() && a_enchanted.size() > a_plain.size() + kOf.size() && a_enchanted.starts_with(a_plain) &&
               a_enchanted.substr(a_plain.size()).starts_with(kOf);
    }

    // A plain piece lying in the chest that could be what a lost stored piece became.
    struct Candidate {
        std::uint32_t base = 0;
        std::int32_t  count = 0;            // how many lie in the chest
        bool          marked = false;       // that copy carries MEO's mark of a converted piece
        bool          tracked = false;      // some follower's entry IS this base
        bool          otherClaim = false;   // another lost entry (any follower) could have become this base too
    };
    enum class Pick : std::uint8_t { Take, None, Ambiguous };
    // Take only when exactly one base qualifies, exactly one copy of it lies there (the move takes any copy of a base), that
    // copy is MEO's and nobody else can claim it: never another follower's piece.
    constexpr Pick PickConverted(std::span<const Candidate> a_cands, std::uint32_t& a_base) {
        const Candidate* one = nullptr;
        for (const auto& c : a_cands) {
            if (c.count <= 0) continue;
            if (one) return Pick::Ambiguous;
            one = &c;
        }
        if (!one) return Pick::None;
        if (one->count != 1 || !one->marked || one->tracked || one->otherClaim) return Pick::Ambiguous;
        a_base = one->base;
        return Pick::Take;
    }

    // The converted piece may be asked for only while he carries none of that base: a retrieval is confirmed (after a load too)
    // by his count of it, and a copy he already has would pass for the arrival.
    constexpr bool MayRepoint(std::int32_t a_carried) { return a_carried == 0; }

    // Roster removal, one recorded piece: send it back by its own base, send back what MEO made of it, or keep the record.
    enum class Return : std::uint8_t { AsRecorded, Converted, KeepRecord };
    constexpr Return DecideReturn(Standing a_s, Pick a_pick) {
        if (a_s == Standing::Stored) return Return::AsRecorded;
        return a_s == Standing::Gone && a_pick == Pick::Take ? Return::Converted : Return::KeepRecord;
    }

    // A removal's piece that cannot be judged yet waits for the chest to be read, within bounds: the followers waiting at once,
    // and the time each waits (Storage.cpp kReturnWindow). Past a bound DecideReturn's answer for it stands (the record is kept).
    // A follower who is back in the party before then keeps his pieces stored.
    inline constexpr std::size_t kMaxPendingReturns = 16;
    constexpr bool MayQueueReturn(std::size_t a_waiting) { return a_waiting < kMaxPendingReturns; }
    enum class Removal : std::uint8_t { Settle, Wait, GiveUp, Cancel };
    constexpr Removal RemovalStep(bool a_rejoined, Standing a_s, bool a_pastBound) {
        if (a_rejoined) return Removal::Cancel;
        if (a_s != Standing::Unknown) return Removal::Settle;
        return a_pastBound ? Removal::GiveUp : Removal::Wait;
    }

}
