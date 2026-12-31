#pragma once
// native/iaus/kernel/KCatalogue.h -- the consideration sets AS DATA (GPU slice G4, Docs/research/2026-12/gpu-sim-plan.md 4 and 8: "Principle 12
// tables (curves, tunables) ARE uploaded as data").
// The per-family sets are MOVED, NOT REWRITTEN from iaus/Catalogue.cpp (the same rows in the same order; the text is the old one, reindented).
// They are flattened at compile time into ONE table (kSetTable: every Use of every set, and a row {first, count} a family) so a GPU build uploads
// one block and every lane reads it through a SetTable view; SetOf is the old SetFor switch over that view. The host reads the same table
// (detail::SetFor in Catalogue.cpp, detail::SetView in Iaus_internal.h). The static_assert below proves every row equals its source set.
// TO ADD OR CHANGE A CONSIDERATION IN A SET: edit the set in Sets below (nothing else; the table follows). TO ADD A FAMILY: its set here and its
// case in RowSource (a family with no case reads an empty set, as the old switch's fall-through did).
#include "iaus/kernel/KTypes.h"

namespace MFO::Iaus::Kernel {

    namespace Sets {
        using U = detail::Use;
        constexpr U kAttack[] = {
            { Cons::RangeChase, 1 }, { Cons::RangeSpell, 1 }, { Cons::Los, 1 }, { Cons::FoeThreat, 1 },
            { Cons::BoostCaster, 1 }, { Cons::FoeEngaged, 1 },
            { Cons::CompanionTarget, 1 }, { Cons::CurrentTarget, 1.5f }, { Cons::FoeFinish, 0.7f },
            { Cons::CooldownHard, 1 }, { Cons::ClassFit, 1 }, { Cons::BoostControlled, 1 }, { Cons::BoostStrike, 1 },
        };
        constexpr U kPowerAttack[] = {
            { Cons::RangeMelee, 1 }, { Cons::RangeSpell, 1 }, { Cons::Los, 1 }, { Cons::FoeThreat, 1 },
            { Cons::BoostCaster, 1 }, { Cons::FoeEngaged, 1 },
            { Cons::CompanionTarget, 1 }, { Cons::CurrentTarget, 1.5f }, { Cons::FoeFinish, 0.7f },
            { Cons::CooldownHard, 1 }, { Cons::ClassFit, 1 },
            { Cons::FoeBlocking, 1 }, { Cons::SelfStamina, 1 }, { Cons::FoeStronger, 1 }, { Cons::BoostControlled, 1 }, { Cons::BoostStrike, 1 },
        };
        constexpr U kTaunt[] = {
            { Cons::RangeTaunt, 1 }, { Cons::Los, 1 }, { Cons::FoeOnCompanion, 2 }, { Cons::OnPlayerRetired, 2 },
            { Cons::TauntSelfHp, 1 }, { Cons::FoeTaunted, 1 }, { Cons::CooldownHard, 1 }, { Cons::ClassFit, 1 },
            { Cons::TauntSurvive, 1.995f },   /* set A2 */ { Cons::BoostPlayerDying, 1 }, { Cons::TauntChance, 1 }, { Cons::MortalTaunt, 1 },
        };
        constexpr U kGiveGround[] = { { Cons::GroundNeed, 1 }, { Cons::CooldownHard, 1 } };
        constexpr U kDisengage[] = { { Cons::DisengageClass, 1 }, { Cons::DisengageNeed, 1 }, { Cons::CooldownHard, 1 } };   // card G3
        constexpr U kBackOff[] = { { Cons::BackOffNeed, 1 }, { Cons::CooldownHard, 1 } };   // batch I (iaus/Reposition.h fills the need)
        // batch I item 5: the hold row's own gates (hidden from every listed foe, no blow ready) + its pacing; the step is generated
        // only when a point is known, so the row it outranks is the one that stands still.
        constexpr U kStep[] = { { Cons::Unseen, 1 }, { Cons::HoldStill, 1 }, { Cons::ClassFit, 1 }, { Cons::CooldownHard, 1 } };
        constexpr U kBlock[] = { { Cons::BlockNeed, 1 }, { Cons::BoostGuardLine, 1 }, { Cons::CooldownHard, 1 } };
        constexpr U kBash[] = { { Cons::RangeMelee, 1 }, { Cons::Los, 1 }, { Cons::BashNeed, 1 }, { Cons::SelfStamina, 1 }, { Cons::CooldownHard, 1 }, { Cons::FoeThreat, 1 } };
        constexpr U kRegroup[] = { { Cons::RegroupNeed, 1 }, { Cons::RegroupFar, 1 }, { Cons::CooldownHard, 1 } };
        constexpr U kSneak[] = { { Cons::Unseen, 1 }, { Cons::HoldStill, 1 }, { Cons::ClassFit, 1 }, { Cons::SelfLight, 1 } };   // G2 Layer 1: the hold row (Generate.cpp Holds)
        constexpr U kDecast[] = { { Cons::LightOnStealth, 1 } };   // S4
        constexpr U kSidestep[] = {   // K1 (kernel/KSidestep.h)
            { Cons::SidestepStrike, 1 }, { Cons::SidestepRoom, 1 }, { Cons::SidestepHp, 1 }, { Cons::SidestepShot, 1 }, { Cons::SidestepSwing, 1 },
            { Cons::SidestepFoes, 1 }, { Cons::SidestepFriend, 1 }, { Cons::SidestepMissed, 1 }, { Cons::SidestepAim, 1 }, { Cons::SidestepFollow, 1 }, { Cons::CooldownHard, 1 },
        };
        constexpr U kRetreat[] = { { Cons::RetreatDanger, 1 }, { Cons::NoHealRetreat, 1 }, { Cons::DisengageClass, 1 }, { Cons::BoostMortalDanger, 1 } };
        constexpr U kDrinkHealth[] = {
            { Cons::DrinkNeed, 1 }, { Cons::Stock, 1 }, { Cons::NoHealDrink, 1 }, { Cons::CooldownHard, 1 },
            { Cons::BoostMortalDanger, 1 }, { Cons::BoostFleeHeal, 1 }, { Cons::ConsumableWorth, 1 },
        };
        // feat/buff-potions: ONE family, one candidate per carried buff kind (Facts::buffKind); a consideration that does not apply to the kind
        // is not applicable (Input returns Off), so a resist potion is scored by buff_threat alone, a fortify by fight_start, a regen by need,
        // an invisibility by buff_stealth. already_active and stock apply to all. cooldown_hard is listed but NO DrinkBuff candidate declares a
        // hard cooldown (Generate.cpp BuffPotions sets none), so it reads not-applicable: a buff kind is paced by already_active (drunk again only
        // once its effect has ended) and by its stock, nothing else (review F4 of 4a9e7b2f).
        constexpr U kDrinkBuff[] = {
            { Cons::BuffThreat, 1 }, { Cons::FightStart, 1 }, { Cons::BuffStealth, 1 }, { Cons::DrinkNeed, 1 },
            { Cons::AlreadyActive, 1 }, { Cons::Stock, 1 }, { Cons::CooldownHard, 1 }, { Cons::ConsumableWorth, 1 },
        };
        constexpr U kDrinkOther[] = { { Cons::DrinkNeed, 1 }, { Cons::Stock, 1 }, { Cons::CooldownHard, 1 }, { Cons::MagickaBuys, 1 }, { Cons::ConsumableWorth, 1 } };
        constexpr U kPosture[] = {
            { Cons::PostureRanged, 1 }, { Cons::PostureMelee, 1 }, { Cons::Ammo, 1 }, { Cons::StaffCharge, 1 },
            { Cons::MeleeReach, 1 }, { Cons::Unholy, 1 }, { Cons::MundaneVsUnholy, 1 }, { Cons::ClassWeapon, 1 },
            { Cons::PostureTrade, 1 }, { Cons::BoostPosturePerks, 1 },
        };
        constexpr U kOffense[] = {
            { Cons::RangeSpell, 1 }, { Cons::Los, 1 }, { Cons::HandFree, 1 }, { Cons::CooldownHard, 1 },
            { Cons::CooldownSoft, 1 }, { Cons::FoeThreat, 1 }, { Cons::BoostCaster, 1 }, { Cons::OnPlayerRetired, 1 },
            { Cons::CompanionTarget, 1 }, { Cons::CurrentTarget, 1 }, { Cons::Exploit, 1.3f },
            { Cons::Affordable, 1 }, { Cons::MpReserve, 0.5f }, { Cons::SplashSafe, 1 }, { Cons::AreaValue, 1 },
            { Cons::Variety, 0.5f }, { Cons::WillWork, 1 }, { Cons::TargetCond, 1 }, { Cons::ClassFit, 1 },
            { Cons::DamageValue, 0.9975f }, { Cons::Overkill, 0.931f },   // set A2
            { Cons::BoostSpellPerks, 1 },
        };
        constexpr U kExploit[] = {
            { Cons::RangeSpell, 1 }, { Cons::Los, 1 }, { Cons::HandFree, 1 }, { Cons::CooldownHard, 1 },
            { Cons::CooldownSoft, 1 }, { Cons::FoeThreat, 1 }, { Cons::BoostCaster, 1 }, { Cons::OnPlayerRetired, 1 },
            { Cons::CompanionTarget, 1 }, { Cons::CurrentTarget, 1 }, { Cons::Exploit, 2.0f },
            { Cons::Affordable, 1 }, { Cons::MpReserve, 0.5f }, { Cons::SplashSafe, 1 }, { Cons::AreaValue, 1 },
            { Cons::Variety, 0.5f }, { Cons::WillWork, 1 }, { Cons::TargetCond, 1 }, { Cons::ClassFit, 1 },
            { Cons::BoostSpellPerks, 1 },
        };
        constexpr U kControl[] = {
            { Cons::RangeSpell, 1 }, { Cons::Los, 1 }, { Cons::HandFree, 1 }, { Cons::CooldownHard, 1 },
            { Cons::CooldownSoft, 1 }, { Cons::FoeThreat, 1.5f }, { Cons::BoostCaster, 1 },
            { Cons::FoeControlled, 1 }, { Cons::WillWork, 1 }, { Cons::TargetCond, 1 },
            { Cons::FoeCountControl, 1 }, { Cons::Affordable, 1 }, { Cons::MpReserve, 0.5f }, { Cons::ClassFit, 1 },
            { Cons::ControlWorth, 1 }, { Cons::BoostSpellPerks, 1 }, { Cons::SplashSafe, 1 },
        };
        constexpr U kHeal[] = {
            { Cons::HealReach, 1 }, { Cons::Los, 1 }, { Cons::HandFree, 1 }, { Cons::CooldownHard, 1 },
            { Cons::HealNeed, 1 }, { Cons::BoostDowned, 1 }, { Cons::BoostFleeHeal, 1 }, { Cons::AlreadyActive, 1 }, { Cons::Affordable, 1 },
            { Cons::MpReserve, 0.5f }, { Cons::ClassFit, 1 },
            { Cons::HealSize, 0.8f }, { Cons::BoostRecipientDying, 1 }, { Cons::HealClaimed, 1 }, { Cons::HealUrgency, 0.7f },
            { Cons::BoostSpellPerks, 1 }, { Cons::HealRate, 1 },
        };
        constexpr U kBuff[] = {
            { Cons::HealReach, 1 }, { Cons::HandFree, 1 }, { Cons::CooldownHard, 1 }, { Cons::AlreadyActive, 1 },
            { Cons::BuffEarly, 1 }, { Cons::BuffMelee, 1 }, { Cons::Affordable, 1 }, { Cons::MpReserve, 0.5f },
            { Cons::ClassFit, 1 }, { Cons::BoostBuffThreat, 1 }, { Cons::BoostSpellPerks, 1 }, { Cons::HandLost, 1 },
            { Cons::LightVeto, 1 }, { Cons::LightNeed, 1 }, { Cons::LightRank, 1 },   // S4: a light buff only
        };
        constexpr U kSummon[] = {
            { Cons::HandFree, 1 }, { Cons::CooldownHard, 1 }, { Cons::CooldownSoft, 1 }, { Cons::SummonLive, 1 },
            { Cons::SummonFoes, 1 }, { Cons::BoostOutnumbered, 1 }, { Cons::Affordable, 1 },
            { Cons::MpReserve, 0.5f }, { Cons::ClassFit, 1 }, { Cons::BoostSpellPerks, 1 },
        };
        constexpr U kWard[] = {
            { Cons::HandFree, 1 }, { Cons::CooldownHard, 1 }, { Cons::WardCaster, 1 }, { Cons::WardHp, 1 },
            { Cons::AlreadyActive, 1 }, { Cons::Affordable, 1 }, { Cons::MpReserve, 0.5f }, { Cons::ClassFit, 1 },
            { Cons::BoostSpellPerks, 1 }, { Cons::HandLost, 1 },
        };
        // Scrolls: the spell family's set without the magicka terms (a scroll costs none), plus the stock
        // gate, scroll_stock and mp_low (section 3.2).
        constexpr U kScrollOffense[] = {
            { Cons::RangeSpell, 1 }, { Cons::Los, 1 }, { Cons::HandFree, 1 }, { Cons::CooldownHard, 1 },
            { Cons::CooldownSoft, 1 }, { Cons::FoeThreat, 1 }, { Cons::BoostCaster, 1 }, { Cons::OnPlayerRetired, 1 },
            { Cons::CompanionTarget, 1 }, { Cons::CurrentTarget, 1 }, { Cons::Exploit, 1.3f },
            { Cons::SplashSafe, 1 }, { Cons::AreaValue, 1 }, { Cons::Variety, 0.5f }, { Cons::WillWork, 1 },
            { Cons::TargetCond, 1 }, { Cons::ClassFit, 1 },
            { Cons::Stock, 1 }, { Cons::ScrollStock, 1 }, { Cons::ScrollMpLow, 1 },
        };
        constexpr U kScrollHeal[] = {
            { Cons::HealReach, 1 }, { Cons::Los, 1 }, { Cons::HandFree, 1 }, { Cons::CooldownHard, 1 },
            { Cons::HealNeed, 1 }, { Cons::BoostDowned, 1 }, { Cons::BoostFleeHeal, 1 }, { Cons::AlreadyActive, 1 }, { Cons::ClassFit, 1 },
            { Cons::Stock, 1 }, { Cons::ScrollStock, 1 }, { Cons::ScrollMpLow, 1 },
        };
        constexpr U kScrollBuff[] = {
            { Cons::HealReach, 1 }, { Cons::HandFree, 1 }, { Cons::CooldownHard, 1 }, { Cons::AlreadyActive, 1 },
            { Cons::BuffEarly, 1 }, { Cons::BuffMelee, 1 }, { Cons::ClassFit, 1 },
            { Cons::LightVeto, 1 }, { Cons::LightNeed, 1 }, { Cons::LightRank, 1 },
            { Cons::Stock, 1 }, { Cons::ScrollStock, 1 }, { Cons::ScrollMpLow, 1 },
        };
    }

    // One row a family (indexed by Family), plus the two scroll sets that are not Family::Scroll's own row (a Scroll reads its spell's set).
    inline constexpr int kRowScrollHeal = static_cast<int>(kFamilies);
    inline constexpr int kRowScrollBuff = static_cast<int>(kFamilies) + 1;
    inline constexpr int kSetRows = static_cast<int>(kFamilies) + 2;

    struct SetRange { std::uint16_t first = 0, count = 0; };

    // The row a (family, scrollOf) reads: Catalogue.cpp's old SetFor switch. -1 = no set (Family::kCount or an out-of-range value).
    MFO_HD constexpr int SetRow(Family f, Family scrollOf) {
        if (f == Family::Scroll) {
            if (scrollOf == Family::CastHeal) return kRowScrollHeal;
            if (scrollOf == Family::CastBuff) return kRowScrollBuff;
            return static_cast<int>(Family::Scroll);   // kScrollOffense
        }
        return static_cast<unsigned>(f) < kFamilies ? static_cast<int>(f) : -1;
    }

    namespace detail_sets {
        struct Src { const detail::Use* p = nullptr; int n = 0; };
        template <int N> constexpr Src Of(const detail::Use (&a)[N]) { return Src{ a, N }; }
        // a row's source set: the old SetFor switch, case by case
        constexpr Src RowSource(int row) {
            using namespace Sets;
            if (row == kRowScrollHeal) return Of(kScrollHeal);
            if (row == kRowScrollBuff) return Of(kScrollBuff);
            switch (static_cast<Family>(row)) {
            case Family::Attack:       return Of(kAttack);
            case Family::PowerAttack:  return Of(kPowerAttack);
            case Family::Taunt:        return Of(kTaunt);
            case Family::Sneak:        return Of(kSneak);
            case Family::Retreat:      return Of(kRetreat);
            case Family::DrinkHealth:  return Of(kDrinkHealth);
            case Family::DrinkStamina:
            case Family::DrinkMagicka: return Of(kDrinkOther);
            case Family::DrinkBuff:    return Of(kDrinkBuff);
            case Family::Posture:      return Of(kPosture);
            case Family::CastOffense:  return Of(kOffense);
            case Family::CastControl:  return Of(kControl);
            case Family::CastHeal:     return Of(kHeal);
            case Family::CastBuff:     return Of(kBuff);
            case Family::CastSummon:   return Of(kSummon);
            case Family::CastWard:     return Of(kWard);
            case Family::Exploit:      return Of(kExploit);
            case Family::Regroup:      return Of(kRegroup);
            case Family::GiveGround:   return Of(kGiveGround);
            case Family::Block:        return Of(kBlock);
            case Family::Bash:         return Of(kBash);
            case Family::Disengage:    return Of(kDisengage);
            case Family::BackOff:      return Of(kBackOff);
            case Family::Step:         return Of(kStep);
            case Family::Decast:       return Of(kDecast);
            case Family::Sidestep:     return Of(kSidestep);
            case Family::Scroll:       return Of(kScrollOffense);
            case Family::kCount:       break;
            }
            return Src{};
        }
        // the first row that reads the same set as row r (a set two families share, kDrinkOther, is stored once), else -1
        constexpr int SharedWith(int r) {
            const Src s = RowSource(r);
            for (int q = 0; q < r; ++q) if (s.p != nullptr && RowSource(q).p == s.p) return q;
            return -1;
        }
        constexpr int UseCount() {
            int n = 0;
            for (int r = 0; r < kSetRows; ++r) if (SharedWith(r) < 0) n += RowSource(r).n;
            return n;
        }
    }

    inline constexpr int kSetUses = detail_sets::UseCount();
    static_assert(kSetUses < 65536, "KCatalogue: SetRange is 16-bit");

    // The flat table: what a GPU build uploads, what the host reads in place.
    struct SetTableData {
        detail::Use uses[kSetUses];
        SetRange    rows[kSetRows];
    };
    namespace detail_sets {
        constexpr SetTableData Build() {
            SetTableData t{};
            int at = 0;
            for (int r = 0; r < kSetRows; ++r) {
                const int q = SharedWith(r);
                if (q >= 0) { t.rows[r] = t.rows[q]; continue; }
                const Src s = RowSource(r);
                t.rows[r] = SetRange{ static_cast<std::uint16_t>(at), static_cast<std::uint16_t>(s.n) };
                for (int i = 0; i < s.n; ++i) t.uses[at++] = s.p[i];
            }
            return t;
        }
        // every row of the table is its source set, use for use (cons and weight), and the table holds nothing else
        constexpr bool Matches(const SetTableData& t) {
            int used = 0;
            for (int r = 0; r < kSetRows; ++r) {
                const Src s = RowSource(r);
                if (t.rows[r].count != s.n) return false;
                for (int i = 0; i < s.n; ++i) {
                    const detail::Use& u = t.uses[t.rows[r].first + i];
                    if (u.cons != s.p[i].cons || u.w != s.p[i].w) return false;
                }
                if (t.rows[r].first + t.rows[r].count > used) used = t.rows[r].first + t.rows[r].count;
            }
            return used == kSetUses;
        }
    }
    inline constexpr SetTableData kSetTable = detail_sets::Build();
    static_assert(detail_sets::Matches(kSetTable), "KCatalogue: the flat table must equal the sets, row by row");

    // A view of a set table: the host points it at kSetTable (kSetView), a GPU build at its uploaded copy.
    struct SetTable {
        const detail::Use* uses = nullptr;
        const SetRange*    rows = nullptr;
    };
    inline constexpr SetTable kSetView{ kSetTable.uses, kSetTable.rows };

    // The consideration set of a candidate's family (Scroll resolves through scrollOf); empty for no family.
    MFO_HD inline Kern::KSpan<const detail::Use> SetOf(const SetTable& a_t, Family a_family, Family a_scrollOf) {
        const int r = SetRow(a_family, a_scrollOf);
        if (r < 0) return Kern::KSpan<const detail::Use>();
        return Kern::KSpan<const detail::Use>(a_t.uses + a_t.rows[r].first, static_cast<int>(a_t.rows[r].count));
    }

}
