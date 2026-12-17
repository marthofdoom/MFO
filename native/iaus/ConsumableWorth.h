#pragma once
// iaus/ConsumableWorth.h -- IS THIS CONSUMABLE WORTH ITS GOLD, HERE AND NOW (feat/consumables, ClickUp 1dfcuabd2t0).
//
// marth 2026-11-13: "For potions, it needs ot be calculated if using that potion is worth the gold cost of the potion, needed enough in that
// situation to win". One pure rule for EVERY consumable use (a restore potion, a buff potion, a food or drink), read by Cons::ConsumableWorth:
//     worth = need * (1 - costShare * (1 - need))
//   need      0..1  how much THIS situation asks for the item's effect (the outcome without it): a vital resource in real danger = 1 outright, a
//                   hurt resource under a fight's pressure, a fortify / resist / regen kind = the fight's pressure alone. The item's WORST case
//                   over every effect it carries counts (a mixed item: the max over its effects).
//   costShare 0..1  the item's gold value against his wealth (the gold he carries): value / max(gold * wealthFrac, wealthFloor).
//   So the need DOMINATES: at need 1 the worth is 1 whatever the item costs (a dying follower drinks the dear potion), at need 0 it is 0 whatever
//   it costs, and in between a dear item needs a bigger reason than a cheap one.
// FLAT-SAFE: a candidate whose Facts::consumableWorth is < 0 (every family that is not a consumable use, and an item with no known need such as
// invisibility) is NOT APPLICABLE to the consideration, so it scores as before. A follower whose gold is unknown (Kit::gold < 0) has costShare 0.
//
// PURE (standard headers only), so tools/iaus_harness and the sim build it with the host compiler. EVERY NUMBER is a labelled PLACEHOLDER in
// WorthTable, NOT searched: the sim / oracle search sets them later (tools/iaus_sim is NOT edited by this change). Tuning::worth carries the table.
#include "iaus/kernel/KWorth.h"   // GPU G4c1: WorthTable and the fight-side readers (the one text: DLL, sim, GPU)

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace MFO::Iaus {

    // WorthTable (the one table) and the fight-side readers WorthUnit, FoePressureShare, Pressure, PoolWinFloor, DeathWinFloor, ResourceNeed,
    // CostShare, kBuffCountMax, BuffTypeUnlocked and Worth: iaus/kernel/KWorth.h (GPU slice G4c1, moved: the kernel subset reads them). What stays
    // here is host-only: the by-name edit surface (string_view) and the loot side's BuffLootAim / BuffWeightCap, which no fight reads.

    // The by-name edit surface of WorthTable (MFO_Tuning/potions.txt: `worth.<name>=<v>`; iaus/TuningFile.cpp). ONE list for the table: add a
    // member there (kernel/KWorth.h), add its row here WITH its valid range (a value that divides by zero or goes NaN downstream is refused, a_why says the range).
    // False on an unknown name, a non-finite value or one outside the range.
    inline bool SetWorthKnob(WorthTable& a_t, std::string_view a_name, float a_v, std::string* a_why = nullptr) {
        struct Knob { const char* name; float WorthTable::* m; float lo; bool loOpen; float hi; };   // valid: lo (or > lo when loOpen) .. hi
        constexpr float kInf = 3.0e38f;
        static constexpr Knob kKnobs[] = {
            { "ratioCap", &WorthTable::ratioCap, 0.0f, true, kInf }, { "pressureFull", &WorthTable::pressureFull, 0.0f, true, kInf }, { "dangerSpan", &WorthTable::dangerSpan, 0.0f, true, kInf },
            { "hurtWeight", &WorthTable::hurtWeight, 0.0f, false, kInf }, { "magickaWinLine", &WorthTable::magickaWinLine, 0.0f, false, 1.0f },
            { "staminaWinLine", &WorthTable::staminaWinLine, 0.0f, false, 1.0f }, { "winNeed", &WorthTable::winNeed, 0.0f, false, 1.0f },
            { "ttlFloorSec", &WorthTable::ttlFloorSec, 0.0f, false, kInf }, { "ttlSpanSec", &WorthTable::ttlSpanSec, 0.0f, true, kInf },
            { "wealthFrac", &WorthTable::wealthFrac, 0.0f, false, kInf }, { "wealthFloor", &WorthTable::wealthFloor, 0.0f, true, kInf },
            { "costWeight", &WorthTable::costWeight, 0.0f, false, kInf }, { "scarcityRate", &WorthTable::scarcityRate, 0.0f, false, kInf },
            { "restoreCostScale", &WorthTable::restoreCostScale, 0.0f, false, kInf }, { "restoreUseWeight", &WorthTable::restoreUseWeight, 0.0f, false, kInf },
            { "floor", &WorthTable::floor, 0.0f, false, 1.0f }, { "foodMinGain", &WorthTable::foodMinGain, 0.0f, false, 1.0f },
            { "buffTypeReserve", &WorthTable::buffTypeReserve, 0.0f, false, kInf }, { "buffTypeBuyBelow", &WorthTable::buffTypeBuyBelow, 0.0f, false, kInf },
            { "buffTypeAim", &WorthTable::buffTypeAim, 0.0f, false, kInf }, { "buffTypeRule", &WorthTable::buffTypeRule, 0.0f, false, 1.0f },
            { "buffTypeWeightShare", &WorthTable::buffTypeWeightShare, 0.0f, false, 1.0f },
            { "buffRankFortifyHealth", &WorthTable::buffRankFortifyHealth, 0.0f, false, kInf }, { "buffRankResist", &WorthTable::buffRankResist, 0.0f, false, kInf },
            { "buffRankAttack", &WorthTable::buffRankAttack, 0.0f, false, kInf }, { "buffRankSkill", &WorthTable::buffRankSkill, 0.0f, false, kInf },
            { "buffRankPool", &WorthTable::buffRankPool, 0.0f, false, kInf }, { "buffRankRegen", &WorthTable::buffRankRegen, 0.0f, false, kInf },
            { "buffRankInvisibility", &WorthTable::buffRankInvisibility, 0.0f, false, kInf },
        };
        if (!std::isfinite(a_v)) { if (a_why) *a_why = "not a finite number"; return false; }
        for (const Knob& k : kKnobs) if (a_name == k.name) {
            if (a_v < k.lo || (k.loOpen && a_v <= k.lo) || a_v > k.hi) {
                if (a_why) *a_why = std::string("out of range: must be ") + (k.loOpen ? "> 0" : ">= 0") + (k.hi < kInf ? " and <= 1" : "");
                return false;
            }
            a_t.*(k.m) = a_v; return true;
        }
        if (a_why) *a_why = "unknown worth knob";
        return false;
    }

    // BuffLootAim = how many of a useful type the loot scorer keeps (the loose aim; 0 = the rule is off). It reads the table beside BuffTypeUnlocked
    // (kernel/KWorth.h), so the drink side and the loot side can never disagree on a number.
    [[nodiscard]] inline int BuffLootAim(const WorthTable& a_t) {
        if (!(a_t.buffTypeRule > 0.0f) || !(a_t.buffTypeAim >= 0.0f)) return 0;
        return static_cast<int>(std::floor((std::min)(a_t.buffTypeAim, kBuffCountMax)));
    }
    // THE WEIGHT CAP (WorthTable "BUFF TYPES"): the most his buff potions may weigh for the loot aim to take more, from his carry weight. < 0 = no cap
    // (the rule off, an unknown carry weight or a non-finite share).
    [[nodiscard]] inline float BuffWeightCap(float a_capacity, const WorthTable& a_t) {
        if (!(a_t.buffTypeRule > 0.0f) || !(a_capacity > 0.0f) || !std::isfinite(a_capacity) || !(a_t.buffTypeWeightShare >= 0.0f)) return -1.0f;
        return (std::min)(a_t.buffTypeWeightShare, 1.0f) * a_capacity;
    }

}
