#pragma once
// cast/BoundKeep.h -- the PURE half of "does the conjured weapon in his hand stay there" (review F1 of 14b638f4; the engine half is
// cast/Equip.cpp EquipWeapon). Standard types only, so tools/iaus_harness/harness.cpp reads the same rule as the game.
//
// He keeps it while a rule of its OWN kind wants it. A rule of the OTHER kind that already held his hands when he conjured it is not a
// new want, so it keeps it too, but only until the bound weapon has once served its own kind: from then on a rule of the other kind is
// the fight calling for the other weapon, and he lets the bound one go (its effect ends with the unequip, so it cannot flap back).
// "Already stood" is EITHER the rule of the force-hold OR the rule that asked last BEFORE the bound weapon was first seen: a rule the
// weapon in hand had already satisfied files no hold (field 2026-12-23: the sword in hand, the bow thrown away 194 ms after the spell).
#include <cstdint>
#include <limits>

namespace MFO::BoundKeep {
    inline constexpr int kNone = std::numeric_limits<int>::max();   // no rule (the value of Actuation's kNoRule)

    // The bound weapon in hand, whether it has served its own kind, and the rule that asked last before it was first seen.
    struct Served { std::uint32_t form = 0; bool own = false; int priorRule = kNone; };

    // THE ONE ANSWER to "did this rule already stand when he conjured it". a_holdRule: the force-hold's rule (kNone = no hold).
    [[nodiscard]] constexpr bool Stood(const Served& a_served, int a_rule, int a_holdRule) {
        return a_rule != kNone && (a_holdRule == a_rule || a_served.priorRule == a_rule);
    }

    // One asking of an equip rule. a_ownKind: the rule wants the bound weapon's kind. a_lastRule: the rule of the asking before this one.
    [[nodiscard]] constexpr bool Keeps(Served& a_served, std::uint32_t a_form, bool a_ownKind, int a_rule, int a_holdRule, int a_lastRule) {
        if (a_served.form != a_form) a_served = { a_form, false, a_lastRule };
        if (a_ownKind) a_served.own = true;
        return a_ownKind || (Stood(a_served, a_rule, a_holdRule) && !a_served.own);
    }
}
