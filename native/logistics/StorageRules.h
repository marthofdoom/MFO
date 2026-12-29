#pragma once
// logistics/StorageRules.h -- the PURE rules of off-class storage beside MEO (marth-enchanting-overhaul): may a piece go into the
// MFO chest, and which piece in the chest is the converted form of a stored one that is gone. No engine type, no CommonLib:
// logistics/Storage.cpp feeds them, tools/storage_rules_test compiles them with the host compiler.
//
// WHY. MEO turns a "generic" enchanted base into the plain base plus a gem (and, with its uncovered-generics toggle off, strips
// others to the plain base) as soon as one lands in a container; living followers are exempt, containers are not. So a piece
// stored in the MFO chest would lose its base form there: it could never be asked back, and its tempering is gone.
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
        bool          tracked = false;      // some follower's entry IS this base
        bool          otherClaim = false;   // another lost entry (any follower) could have become this base too
    };
    enum class Pick : std::uint8_t { Take, None, Ambiguous };
    // Take only when exactly one base qualifies, exactly one copy of it lies there and nobody else can claim it: never another
    // follower's piece.
    constexpr Pick PickConverted(std::span<const Candidate> a_cands, std::uint32_t& a_base) {
        const Candidate* one = nullptr;
        for (const auto& c : a_cands) {
            if (c.count <= 0) continue;
            if (one) return Pick::Ambiguous;
            one = &c;
        }
        if (!one) return Pick::None;
        if (one->count != 1 || one->tracked || one->otherClaim) return Pick::Ambiguous;
        a_base = one->base;
        return Pick::Take;
    }

}
