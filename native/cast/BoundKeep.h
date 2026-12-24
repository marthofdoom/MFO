#pragma once
// cast/BoundKeep.h -- the PURE half of "does the conjured weapon in his hand stay there" (review F1 of 14b638f4; the engine half is
// cast/Equip.cpp EquipWeapon). Standard types only, so tools/iaus_harness/harness.cpp reads the same rule as the game.
//
// He keeps it while a rule of its OWN kind wants it. A rule of the OTHER kind that already held his hands when he conjured it is not a
// new want, so it keeps it too, but only until the bound weapon has once served its own kind: from then on a rule of the other kind is
// the fight calling for the other weapon, and he lets the bound one go (its effect ends with the unequip, so it cannot flap back).
// "Already stood" is EITHER the rule of the force-hold OR the rule that asked last BEFORE the bound weapon was first seen: a rule the
// weapon in hand had already satisfied files no hold (field 2026-12-23: the sword in hand, the bow thrown away 194 ms after the spell).
// A rule is its index AND the kind of weapon it wants: the IAUS postures share one rank, so the index alone calls ranged-then-melee standing.
#include <cstdint>
#include <limits>
#include <unordered_map>

namespace MFO::BoundKeep {
    inline constexpr int kNone = std::numeric_limits<int>::max();   // no rule (the value of Actuation's kNoRule)

    // One asking of an equip rule (and, for the force-hold, the rule it carries with the kind of its weapon).
    struct Ask {
        int  rule   = kNone;
        bool ranged = false;
        [[nodiscard]] constexpr bool operator==(const Ask&) const = default;
    };

    // The bound weapon in hand, whether it has served its own kind, and the asking before it was first seen.
    struct Served { std::uint32_t form = 0; bool own = false; Ask prior{}; };

    // THE ONE ANSWER to "did this rule already stand when he conjured it". a_hold: the force-hold's rule and weapon kind (none = no rule).
    [[nodiscard]] constexpr bool Stood(const Served& a_served, Ask a_asking, Ask a_hold) {
        return a_asking.rule != kNone && (a_hold == a_asking || a_served.prior == a_asking);
    }

    // One asking of an equip rule. a_ownKind: the rule wants the bound weapon's kind. a_last: the asking before this one.
    [[nodiscard]] constexpr bool Keeps(Served& a_served, std::uint32_t a_form, bool a_ownKind, Ask a_asking, Ask a_hold, Ask a_last) {
        if (a_served.form != a_form) a_served = { a_form, false, a_last };
        if (a_ownKind) a_served.own = true;
        return a_ownKind || (Stood(a_served, a_asking, a_hold) && !a_served.own);
    }

    // THE ONE RESET of "that rule stands" (rule known false, hold released or unranked): the last asking AND what the bound weapon in hand
    // took from it, else a rule that turned false and true again still counts as the one that already stood (review F1 of 42f66d58).
    inline void Forget(std::unordered_map<std::uint32_t, Ask>& a_last, std::unordered_map<std::uint32_t, Served>& a_served, std::uint32_t a_follower) {
        a_last.erase(a_follower);
        if (const auto it = a_served.find(a_follower); it != a_served.end()) it->second.prior = {};
    }
}
