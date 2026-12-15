#pragma once
// iaus/TownNeed.h -- THE TOWN TABLE AND THE TOWN NEED READER (town redo T1, ClickUp 1dfcuabd3m2; plan Docs/research/2026-12/town-redo-plan.md).
//
// Every town number sits in ONE table, TownTuning, hot-swapped from Data/SKSE/Plugins/MFO_Tuning/town.txt (iaus/TuningFile.cpp, `town.<name>=<v>`).
// Town is IAUS for every managed follower whatever his Sentient AI box says (marth 11-30); the engine side is logistics/TownPlan.cpp.
//
// THE RESTOCK TARGET (marth 2026-12-15, plan Q1: "IAUS targets based on usage/accrual since last restock"): per kind, what he USED since his last
// town restock (stock that went down) minus a share of what he ACCRUED in between (stock that came up: looting, a gift), never below the FLOOR.
// The floor is the loot side's fixed target (LootTuning healthTarget / staminaTarget / magickaTarget via RestoreTarget, SwapUp's arrow / bolt keep
// target in LootInv): it is also the cold-start value when there is no history yet (a fresh load, a new follower). Town READS those targets, it
// never copies them (plan trap 3: no second reader). A kind whose floor is 0 (magicka for a non-caster, ammo with no launcher) is never wanted.
//
// PURE: standard headers + iaus/LootNeed.h only, no RE:: type, so tools/iaus_harness (and later tools/iaus_sim, slice S-T1) compile it.
// Every value is a labelled PLACEHOLDER until the town round (S-T2) searches it, except the RULING rows (the purse shares), which no search may move.
//
// TO ADD a town number: a member of TownTuning plus its row in TownKnobRows() (below, with its valid range).
// TO ADD a thing town restocks: one TownKind (append before kTownKinds), its name in TownKindName, its floor in TownFloor, its count in TownStock,
// and its NeedCat mapping in logistics/TownPlan.cpp NeedCatOf.
#include "iaus/LootNeed.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace MFO::Iaus {

    // The kinds town restocks in T1 (the restore families and ammo). T2 appends the buff types.
    enum class TownKind : int { Health = 0, Stamina, Magicka, Arrows, Bolts };
    inline constexpr std::size_t kTownKinds = 5;
    [[nodiscard]] inline const char* TownKindName(TownKind a_k) {
        static constexpr const char* n[] = { "health", "stamina", "magicka", "arrows", "bolts" };
        static_assert(std::size(n) == kTownKinds, "TownKindName out of step with TownKind");
        const auto i = static_cast<std::size_t>(a_k);
        return i < kTownKinds ? n[i] : "?";
    }
    static_assert(kRestoreHealth == static_cast<int>(TownKind::Health) && kRestoreStamina == static_cast<int>(TownKind::Stamina) &&
                  kRestoreMagicka == static_cast<int>(TownKind::Magicka), "TownKind's first three rows are the LootNeed restore families, in order");

    // Scores are in STOP UNITS: 1.0 is what one stop must be worth to be walked to. Today's planner works in gold, 100 gold = 1 unit (kTownGoldPerUnit).
    inline constexpr float kTownGoldPerUnit = 100.0f;

    struct TownTuning {
        // ── trip rows (T1: ErrandTrip.cpp's Plan reads the ones today's algorithm has; T3's ScoreTrip reads all) ──
        float stopThreshold = 1.0f;    // PLACEHOLDER (T3). A stop is visited when its net score reaches this
        float sellGoldRef   = 100.0f;  // sale gold that scores 1.0 (today iErrandMinSellGold; the INI key, changed from its default, seeds it: TownSeeded)
        float sellCap       = 4.0f;    // PLACEHOLDER (T3). The most sale gold alone can add to a stop
        float carryKnee     = 0.8f;    // carry fraction above which carry relief scores (T1: the phase-1 sell reason's "carry > 0.8")
        float carryWeight   = 1.0f;    // PLACEHOLDER (T3). Carry relief at a full bag, linear from the knee
        float needWeight    = 2.5f;    // PLACEHOLDER (T3). A supply need at NeedScore 1 (today's 250)
        float buffNeedWeight = 1.5f;   // PLACEHOLDER (T2/T3). A buff type under the buy line
        float wishWeight    = 1.5f;    // PLACEHOLDER (T3). A gear, apparel or tome wish (today's 150)
        float wishPurseRef  = 200.0f;  // purse at which a wish scores in full (T1: the wish reason's purse, today iErrandMinPurse, same INI seeding)
        float matsWeight    = 2.5f;    // PLACEHOLDER (T3). Smithing materials
        float walkPer1000   = 1.0f;    // cost of 1000 units of walk, in stop units (T1: addNearest's dist / 10 on the gold scale)
        float crowdPenalty  = 1.5f;    // per other follower heading to the same chest, in stop units (T1: kCrowdPenalty 150 gold)
        float buyFloor      = 0.2f;    // PLACEHOLDER (T2). A buy line whose worth is below this is not bought (starts at WorthTable::floor)
        float stealCover    = 1.0f;    // PLACEHOLDER (T4). How much one known undetectable steal candidate of a kind lowers that kind's buy quota
        float innScore = 1.0f, templeScore = 1.0f, smithScore = 1.0f;   // T3: the rest stops as scored rows (pass or fail, never searched)
        int   maxStops      = 5;       // kMaxShopStops (logistics/Errand_internal.h); never searched; 1..5 (the trip and the ERND tail are sized for 5)
        // ── RULINGS (marth 10-26 "cap at half"): in the table so there is ONE place, REFUSED by every search (TOWN_NOT_SEARCHED, S-T2) ──
        float potionPurseShare = 0.5f, matsPurseShare = 0.5f, foodPurseShare = 0.5f, gearReserveShare = 0.5f;
        // ── THE RESTOCK TARGET (marth 2026-12-15 "IAUS targets based on usage/accrual since last restock") ──
        float usageGain     = 1.0f;    // PLACEHOLDER. Target = usageGain x used - accrualCredit x accrued since the last restock, at least the floor
        float accrualCredit = 0.5f;    // PLACEHOLDER. Share of what he looted / was given in between that counts against the buy (he will likely loot again)
        float usageCapMult  = 3.0f;    // PLACEHOLDER. The target never exceeds this many times the floor (one heavy fight does not empty the purse)
        float usageSampleSec = 10.0f;  // seconds between two stock samples of the usage ledger (logistics/TownPlan.cpp NoteStock)
    };

    // The by-name rows of TownTuning (`town.<name>=<v>`): ONE list, next to the table, read by SetTownKnob AND GetTownKnob (the hot-values self-test).
    struct TownKnobRow {
        const char* name;
        float TownTuning::* f;   // a float row, or nullptr
        int   TownTuning::* i;   // an int row, or nullptr
        float lo, hi;            // the valid range, inclusive
        bool  open;              // lo is exclusive (a divisor / a cadence)
    };
    [[nodiscard]] inline const std::vector<TownKnobRow>& TownKnobRows() {
        constexpr float kNoMax = 3.0e38f;
        static const std::vector<TownKnobRow> rows = {
            { "stopThreshold", &TownTuning::stopThreshold, nullptr, 0.0f, kNoMax, false },
            { "sellGoldRef", &TownTuning::sellGoldRef, nullptr, 0.0f, 100000.0f, false },
            { "sellCap", &TownTuning::sellCap, nullptr, 0.0f, kNoMax, false },
            { "carryKnee", &TownTuning::carryKnee, nullptr, 0.0f, 1.0f, false },
            { "carryWeight", &TownTuning::carryWeight, nullptr, 0.0f, kNoMax, false },
            { "needWeight", &TownTuning::needWeight, nullptr, 0.0f, kNoMax, false },
            { "buffNeedWeight", &TownTuning::buffNeedWeight, nullptr, 0.0f, kNoMax, false },
            { "wishWeight", &TownTuning::wishWeight, nullptr, 0.0f, kNoMax, false },
            { "wishPurseRef", &TownTuning::wishPurseRef, nullptr, 0.0f, 1000000.0f, false },
            { "matsWeight", &TownTuning::matsWeight, nullptr, 0.0f, kNoMax, false },
            { "walkPer1000", &TownTuning::walkPer1000, nullptr, 0.0f, kNoMax, false },
            { "crowdPenalty", &TownTuning::crowdPenalty, nullptr, 0.0f, kNoMax, false },
            { "buyFloor", &TownTuning::buyFloor, nullptr, 0.0f, 1.0f, false },
            { "stealCover", &TownTuning::stealCover, nullptr, 0.0f, kNoMax, false },
            { "innScore", &TownTuning::innScore, nullptr, 0.0f, kNoMax, false },
            { "templeScore", &TownTuning::templeScore, nullptr, 0.0f, kNoMax, false },
            { "smithScore", &TownTuning::smithScore, nullptr, 0.0f, kNoMax, false },
            { "maxStops", nullptr, &TownTuning::maxStops, 1.0f, 5.0f, false },
            { "potionPurseShare", &TownTuning::potionPurseShare, nullptr, 0.0f, 1.0f, false },
            { "matsPurseShare", &TownTuning::matsPurseShare, nullptr, 0.0f, 1.0f, false },
            { "foodPurseShare", &TownTuning::foodPurseShare, nullptr, 0.0f, 1.0f, false },
            { "gearReserveShare", &TownTuning::gearReserveShare, nullptr, 0.0f, 1.0f, false },
            { "usageGain", &TownTuning::usageGain, nullptr, 0.0f, kNoMax, false },
            { "accrualCredit", &TownTuning::accrualCredit, nullptr, 0.0f, kNoMax, false },
            { "usageCapMult", &TownTuning::usageCapMult, nullptr, 1.0f, kNoMax, false },
            { "usageSampleSec", &TownTuning::usageSampleSec, nullptr, 1.0f, 3600.0f, false },
        };
        return rows;
    }

    // False on an unknown name or a bad / out-of-range value (a_why says which). An int row takes a whole number.
    inline bool SetTownKnob(TownTuning& a_t, std::string_view a_name, float a_v, std::string* a_why = nullptr) {
        auto why = [&](std::string a_m) { if (a_why) *a_why = std::move(a_m); return false; };
        if (!std::isfinite(a_v)) return why("not a finite number");
        for (const auto& r : TownKnobRows()) {
            if (a_name != r.name) continue;
            if (a_v < r.lo || (r.open && a_v <= r.lo) || a_v > r.hi)
                return why(r.hi < 1.0e38f ? std::string("out of range: must be ") + std::to_string(r.lo) + " .. " + std::to_string(r.hi)
                                          : std::string("out of range: must be >= ") + std::to_string(r.lo));
            if (r.i) {
                if (a_v != std::floor(a_v)) return why("must be a whole number");
                a_t.*(r.i) = static_cast<int>(a_v);
            } else {
                a_t.*(r.f) = a_v;
            }
            return true;
        }
        return why("unknown town knob");
    }
    // The current value of a row by name; false on an unknown name.
    inline bool GetTownKnob(const TownTuning& a_t, std::string_view a_name, float& a_out) {
        for (const auto& r : TownKnobRows())
            if (a_name == r.name) { a_out = r.i ? static_cast<float>(a_t.*(r.i)) : a_t.*(r.f); return true; }
        return false;
    }

    // TownTuning's LIVE table: the compiled values until iaus/TuningFile.cpp (MFO_Tuning/town.txt) swaps edited ones in on the worker between ticks.
    // ShippedTownTuning() is never edited (a reload starts from it); LiveTownTuning() is the editable object (TuningFile only). WORKER ONLY: every
    // reader in T1 (Trip::Plan, Town::Needs, Town::NoteStock) runs on the pump's AddTask worker. A reader on another thread (T2's PlanBuy on the
    // Papyrus VM thread) must take a VALUE COPY on the worker (plan trap 1).
    [[nodiscard]] inline const TownTuning& ShippedTownTuning() { static const TownTuning t; return t; }
    [[nodiscard]] inline TownTuning& LiveTownTuning() { static TownTuning t = ShippedTownTuning(); return t; }
    [[nodiscard]] inline const TownTuning& DefaultTownTuning() { return LiveTownTuning(); }

    // THE INI SEEDING of sellGoldRef / wishPurseRef (plan 1.2 + 5.1 step 4): iErrandMinSellGold / iErrandMinPurse still read; the INI value replaces the
    // row only when the user changed the key from its default AND town.txt left the row at its shipped value (a town.txt edit of the row wins).
    [[nodiscard]] inline float TownSeeded(float a_live, float a_shipped, int a_ini, int a_iniDefault) {
        if (a_live != a_shipped) return a_live;
        return a_ini != a_iniDefault ? static_cast<float>(a_ini) : a_live;
    }

    // What he used and accrued of each kind since his last town restock (logistics/TownPlan.cpp's ledger, or the sim). history = at least one
    // stock change was measured in this window (false = cold start: the floor alone).
    struct TownUsage {
        std::array<int, kTownKinds> used{}, accrued{};
        bool history = false;
    };

    // The floor (cold-start) target of a kind: the loot side's targets, read, never copied.
    [[nodiscard]] inline int TownFloor(TownKind a_k, const LootInv& a_inv, const LootTuning& a_lt) {
        switch (a_k) {
        case TownKind::Health:  return RestoreTarget(kRestoreHealth, a_inv, a_lt);
        case TownKind::Stamina: return RestoreTarget(kRestoreStamina, a_inv, a_lt);
        case TownKind::Magicka: return RestoreTarget(kRestoreMagicka, a_inv, a_lt);
        case TownKind::Arrows:  return a_inv.usesArrows ? a_inv.arrowTarget : 0;
        case TownKind::Bolts:   return a_inv.usesBolts ? a_inv.boltTarget : 0;
        }
        return 0;
    }
    // What he carries of a kind (LootInv's counts: the ONE stock reader).
    [[nodiscard]] inline int TownStock(TownKind a_k, const LootInv& a_inv) {
        switch (a_k) {
        case TownKind::Health:  return a_inv.restore[kRestoreHealth];
        case TownKind::Stamina: return a_inv.restore[kRestoreStamina];
        case TownKind::Magicka: return a_inv.restore[kRestoreMagicka];
        case TownKind::Arrows:  return a_inv.arrows;
        case TownKind::Bolts:   return a_inv.bolts;
        }
        return 0;
    }

    // THE RESTOCK TARGET of one kind: max(floor, ceil(usageGain x used - accrualCredit x accrued)), at most ceil(usageCapMult x floor). A floor of 0 = not his kind: 0.
    // Every float is clamped IN FLOAT before its int cast (review F7): the knob rows allow up to 3e38, so a product can be +-inf (or NaN from inf - inf),
    // and a float outside int's range cast to int is undefined.
    [[nodiscard]] inline int TownTarget(int a_floor, int a_used, int a_accrued, const TownTuning& a_t) {
        if (a_floor <= 0) return 0;
        constexpr float kIntMaxF = 2147483520.0f;   // the largest float below 2^31: every float in [0, this] casts to int
        float want = std::ceil(a_t.usageGain * static_cast<float>(std::max(a_used, 0)) - a_t.accrualCredit * static_cast<float>(std::max(a_accrued, 0)));
        if (std::isnan(want)) want = 0.0f;           // inf - inf (both knobs extreme): no usable usage signal, the floor
        want = std::clamp(want, 0.0f, kIntMaxF);     // -inf (a huge accrual credit) -> the floor below, +inf -> the cap below
        const float capF = std::clamp(std::ceil(a_t.usageCapMult * static_cast<float>(a_floor)), 0.0f, kIntMaxF);
        const int   cap  = std::max(a_floor, static_cast<int>(capF));
        return std::clamp(static_cast<int>(want), a_floor, cap);
    }

    // One thing he is short of.
    struct TownWant {
        TownKind kind = TownKind::Health;
        int      have = 0, target = 0, floor = 0, used = 0, accrued = 0;
        float    need = 0.0f;   // NeedScore(have, target): what T3's ScoreStop weighs with needWeight
    };

    // THE ONE PLACE town derives a need (plan 1.3). A want per kind he is below its restock target of.
    [[nodiscard]] inline std::vector<TownWant> TownWants(const LootInv& a_inv, const LootTuning& a_lt, const TownUsage& a_use, const TownTuning& a_t) {
        std::vector<TownWant> out;
        for (std::size_t i = 0; i < kTownKinds; ++i) {
            const auto k = static_cast<TownKind>(i);
            TownWant w;
            w.kind    = k;
            w.floor   = TownFloor(k, a_inv, a_lt);
            w.used    = a_use.used[i];
            w.accrued = a_use.accrued[i];
            w.target  = TownTarget(w.floor, w.used, w.accrued, a_t);
            w.have    = TownStock(k, a_inv);
            if (w.target <= 0 || w.have >= w.target) continue;
            w.need = NeedScore(w.have, w.target, a_lt);
            out.push_back(w);
        }
        return out;
    }
}
