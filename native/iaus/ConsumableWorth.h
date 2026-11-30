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
#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace MFO::Iaus {

    struct WorthTable {
        // PRESSURE of the fight (0..1): each kept foe adds min(foe level / his level, ratioCap) / ratioCap; the sum / pressureFull, capped at 1.
        // Two equal-level foes (or one twice his level) = 1; a mudcrab against a veteran ~ 0.1.
        float ratioCap = 2.0f;
        float pressureFull = 1.0f;
        // RESOURCE NEED: below `line` (ClassGate::drinkHealthLine, 0.34) a VITAL resource (health) needs the item at 1 whatever the fight; the
        // need falls to 0 at line + dangerSpan. Any resource ABOVE the band is hurt x pressure x hurtWeight. A non-vital resource (stamina,
        // magicka) takes the low band only as far as the pressure.
        float dangerSpan = 0.34f;
        float hurtWeight = 1.0f;
        // CANNOT-WIN FLOOR (fix round, review F1): a need floor from facts the Snapshot already holds, for the case where the fight cannot be won
        // without the resource whatever its pressure reads. PLACEHOLDERS, not searched.
        //   magicka: a caster the fight still asks casts of (Facts::castsWanted > 0) with no weapon offense and a spent pool (<= magickaWinLine)
        //   stamina: a class whose offense needs stamina (a power-attack row and a melee weapon) at <= staminaWinLine
        //   health : his own time to live (Estimate::Ttl on the damage coming in): need 1 at <= ttlFloorSec, 0 at ttlFloorSec + ttlSpanSec
        // Each ramps linearly from 0 at its line to winNeed at an empty pool.
        float magickaWinLine = 0.15f;
        float staminaWinLine = 0.10f;
        float winNeed = 1.0f;
        float ttlFloorSec = 4.0f;
        float ttlSpanSec = 6.0f;
        // COST SHARE: the item's value / max(gold * wealthFrac, wealthFloor), times costWeight, capped at 1.
        float wealthFrac = 0.25f;
        float wealthFloor = 100.0f;
        float costWeight = 1.0f;
        // SCARCITY (marth 2026-11-13: "scarcity should also factor in"): the cost share is divided by 1 + scarcityRate x (carried - 1), so the last
        // one is dear and a full stack is cheap to use (restore potions are mostly abundant). A RESTORE item (potion, food or drink) also pays only
        // restoreCostScale of its cost share, and its need never falls below (1 - the resource now) x restoreUseWeight, so a hurt follower is not
        // held back from a heal that is useful. The gate's main target is the BUFF potions (invisibility, fortify, resist): drunk when NEEDED
        // (the need of a fortify / resist is the fight's pressure alone), not merely when they would help. PLACEHOLDERS.
        float scarcityRate = 0.5f;
        float restoreCostScale = 0.25f;
        float restoreUseWeight = 0.5f;
        // A worth below this vetoes the use (Cons::ConsumableWorth's curve; Generate's fortify gate, which replaces the old
        // kBuffFortifyFoeRatio level rule, reads the same number).
        float floor = 0.2f;
        // FOOD: a restore food is offered only while he carries no restore POTION of that resource, and only if it restores at least this share
        // of the resource's maximum (an apple is not a heal).
        float foodMinGain = 0.05f;
        // BUFF TYPES (marth 2026-11-30, verbatim: "above 3 of one type unlocks that type, useful types are looted and bought"; and "Aiming for 10-20
        // loosely, they'll always loot them if available, only buy them if under 10"). His stock is read PER BUFF TYPE: a BuffKind, and FortifySkill
        // per skill line (PotionBuff.h BuffTypeStock, Kit::buffTypes, counted per potion, never food). A type he holds MORE than buffTypeReserve
        // potions of is UNLOCKED: he may drink it whenever it is useful (Generate.cpp BuffPotions gives it need 1, so the worth-the-gold gate opens at
        // any price). At buffTypeReserve or fewer nothing changes: today's emergency rule (the fight's pressure decides). So the last buffTypeReserve
        // of each type are his reserve, and drinking that type stops loosening when he is down to them. Only a type USEFUL TO HIS CLASS unlocks
        // (PotionBuff.h BuffUseful over Snapshot.h BuffRolesFor, the ONE roles reader); every other gate stays (the kind must be useful in this fight, a
        // resist must answer an incoming element, the kind not already live). A useful type is LOOTED whenever one is there, up to the loose aim
        // buffTypeAim (iaus/LootNeed.h BuffCarryNeed; the carry room, take threshold and crime pre-checks stay), and BOUGHT only while he holds fewer
        // than buffTypeBuyBelow (no buy road for buff potions exists yet: that row is read by nothing until one does). A THIEF steals a useful type by the
        // same need as looting (marth 11-30: "stealing has the same rules as looting"; iaus/LootNeed.h ScoreStealNeed).
        // THE WEIGHT CAP (marth 11-30: "Cap potion weight to a reasonable percentage of carry weight, and implement a similar system to arrows where the
        // most useful potions have priority"): the aim takes a buff potion only while his buff potions weigh less than buffTypeWeightShare of his carry
        // weight, and only as many as fit under it ABOVE potions of a lower rank (iaus/LootNeed.h BuffAimRoomRanked, THE RANKED KEEP below).
        // THE RANKED KEEP (marth 11-30, his pick "Rank + sell displaced": "Rank types by usefulness like arrows, take a better type at the cap, and sell
        // the displaced potions at a vendor"): every buff potion he holds ranks by the buffRank* row of the best type in it that is USEFUL to him (BuffUseful),
        // then by its strength; best-first, what fits under the cap is kept, the rest is OBSOLETE and offered at the next vendor (logistics/Economy.cpp);
        // a better type is taken at the cap and pushes the lowest out (iaus/LootNeed.h BuffObsolete / BuffAimRoomRanked).
        float buffTypeReserve = 3.0f;    // RULING (marth 11-30: "above 3 of one type unlocks that type"), NOT a placeholder, NOT searched: his reserve per type
        float buffTypeBuyBelow = 10.0f;  // RULING (marth 11-30: "only buy them if under 10"), NOT searched: buy a useful type only while he holds fewer
        float buffTypeAim = 20.0f;       // RULING (marth 11-30: "Aiming for 10-20 loosely"), NOT searched: the loose upper aim per type, the loot keep bound
        // THE RANK ROWS of the ranked keep, one per family of useful buff types (iaus/LootNeed.h BuffRankRow maps a kind to its row). Higher = kept
        // longer. ALL PLACEHOLDERS (no number given; loot side, no fight reads them, NOT searched): fortify health first (raw survival), then the
        // resists, the weapon damage kind, a fight skill, the stamina / magicka fortify, the regen kinds, invisibility last (a sneak class only).
        float buffRankFortifyHealth = 1.0f, buffRankResist = 0.9f, buffRankAttack = 0.85f, buffRankSkill = 0.8f, buffRankPool = 0.7f, buffRankRegen = 0.6f,
              buffRankInvisibility = 0.5f;
        float buffTypeWeightShare = 0.15f;   // PLACEHOLDER (marth 11-30 "a reasonable percentage of carry weight"; no number given), NOT searched (loot side, no fight reads it): the most his buff potions may weigh, as a share of his carry weight, for the aim to take more
        // The rule's switch: 1 = on, 0 = off: no unlock, no loot aim, no weight cap (the sim's --utility v1). The usefulness filter on the loot's own
        // carry targets (BuffTarget via BuffUseful: pickpocket / lockpicking / crafting lines keep no target) is NOT part of the switch (review N5). Not searched
        float buffTypeRule = 1.0f;
    };

    // The by-name edit surface of the table above (MFO_Tuning/potions.txt: `worth.<name>=<v>`; iaus/TuningFile.cpp). ONE list, next to the table: add a
    // member above, add its row here WITH its valid range (a value that divides by zero or goes NaN downstream is refused, a_why says the range).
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

    [[nodiscard]] inline float WorthUnit(float a_v) { return std::isfinite(a_v) ? std::clamp(a_v, 0.0f, 1.0f) : 0.0f; }

    // One foe's share of the pressure (see WorthTable). a_ratio = the foe's level / his level (already safe).
    [[nodiscard]] inline float FoePressureShare(float a_ratio, const WorthTable& a_t) {
        return std::isfinite(a_ratio) ? std::clamp(a_ratio, 0.0f, a_t.ratioCap) / a_t.ratioCap : 0.0f;
    }
    [[nodiscard]] inline float Pressure(float a_shareSum, const WorthTable& a_t) {
        return WorthUnit(a_t.pressureFull > 0.0f ? a_shareSum / a_t.pressureFull : 0.0f);
    }

    // The cannot-win floor of a spent pool (see WorthTable): ramps from 0 at a_line to a_t.winNeed at 0.
    [[nodiscard]] inline float PoolWinFloor(float a_pct, float a_line, const WorthTable& a_t) {
        return a_line > 0.0f ? WorthUnit((a_line - WorthUnit(a_pct)) / a_line) * WorthUnit(a_t.winNeed) : 0.0f;
    }
    // The cannot-win floor of his health from his time to live in seconds (kInf / non-finite = nothing is hitting him = 0).
    [[nodiscard]] inline float DeathWinFloor(float a_ttl, const WorthTable& a_t) {
        if (!std::isfinite(a_ttl) || !(a_t.ttlSpanSec > 0.0f)) return 0.0f;
        return WorthUnit((a_t.ttlFloorSec + a_t.ttlSpanSec - a_ttl) / a_t.ttlSpanSec) * WorthUnit(a_t.winNeed);
    }

    // The need of a resource's restore: a_pct = the resource now (0..1), a_vital = health. a_winFloor = the cannot-win floor (0 = none).
    [[nodiscard]] inline float ResourceNeed(float a_pct, float a_pressure, float a_line, bool a_vital, const WorthTable& a_t, float a_winFloor = 0.0f) {
        const float pct = WorthUnit(a_pct), pressure = WorthUnit(a_pressure);
        const float span = a_t.dangerSpan > 0.0f ? a_t.dangerSpan : 1.0f;
        const float low = WorthUnit((a_line + span - pct) / span) * (a_vital ? 1.0f : pressure);
        const float hurt = (1.0f - pct) * pressure * a_t.hurtWeight;
        return WorthUnit(std::max({ low, hurt, WorthUnit(a_winFloor) }));
    }

    // The item's gold value against his wealth. a_gold < 0 = unknown: no cost is held against the item.
    // a_count = how many of that item (or kind) he carries (scarcity); a_restore = a restore item (its cost is held lightly, see WorthTable).
    [[nodiscard]] inline float CostShare(float a_value, float a_gold, const WorthTable& a_t, int a_count = 1, bool a_restore = false) {
        if (!(a_value > 0.0f) || !std::isfinite(a_value) || !(a_gold >= 0.0f) || !std::isfinite(a_gold)) return 0.0f;
        const float ref = std::max(a_gold * a_t.wealthFrac, a_t.wealthFloor);
        const float scarcity = 1.0f / (1.0f + std::max(0.0f, a_t.scarcityRate) * static_cast<float>(std::max(a_count, 1) - 1));
        return WorthUnit(a_value / ref * a_t.costWeight * scarcity * (a_restore ? WorthUnit(a_t.restoreCostScale) : 1.0f));
    }

    // THE PER-TYPE BUFF RULE (WorthTable "BUFF TYPES"): a type with a_typeStock potions is unlocked when the rule is on and he holds MORE than
    // buffTypeReserve of it. BuffLootAim = how many of a useful type the loot scorer keeps (the loose aim; 0 = the rule is off). Both read the
    // table, so the drink side and the loot side can never disagree on a number.
    inline constexpr float kBuffCountMax = 1.0e6f;   // a row past this reads as this (no float -> int overflow)
    [[nodiscard]] inline bool BuffTypeUnlocked(int a_typeStock, const WorthTable& a_t) {
        if (!(a_t.buffTypeRule > 0.0f) || !(a_t.buffTypeReserve >= 0.0f)) return false;   // off, or a NaN / negative reserve: today's rule
        return static_cast<float>(a_typeStock) > (std::min)(a_t.buffTypeReserve, kBuffCountMax);
    }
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

    [[nodiscard]] inline float Worth(float a_need, float a_costShare) {
        const float n = WorthUnit(a_need), c = WorthUnit(a_costShare);
        return n * (1.0f - c * (1.0f - n));
    }

}
