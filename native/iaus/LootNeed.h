#pragma once
#include <atomic>
// iaus/LootNeed.h -- IAUS LOOTING: WHAT a follower takes from what LootScan found, scored by his CURRENT INVENTORY (ClickUp 1dfcuabd18f,
// branch feat/iaus-loot).
//
// marth 2026-11-12: "still find loot the same way we currently do, but then iaus what gets looted by current inventory" / "That way they
// would loot potions they may want to use in battle later". marth 2026-11-13: "Potions shoudl also read all effects, in fact food and drink
// as well". Finding stays LootScan's; with Sentient AI on (and bIausLoot), the act.loot_* gambit rows are skipped and these scores decide
// which loot CATEGORIES he goes for and, for consumables (potions AND food / drink), WHICH items and how many.
//
// PURE: standard headers + iaus/PotionBuff.h only, no RE:: type (the iaus/Core.h rule), so tools/iaus_harness builds it with the host
// compiler. The engine side (logistics/LootNeed.cpp) fills LootInv / Consumable from the follower and the source ref.
//
// EVERY NUMBER IN LootTuning IS A LABELLED PLACEHOLDER: the logistics world of tools/iaus_sim searches them later (sim is Fable-only;
// nothing here is sim-derived yet).
#include "iaus/PotionBuff.h"
#include "iaus/ConsumableWorth.h"   // WorthTable: the ranked keep's buffRank* rows (BuffRankRow)

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace MFO::Iaus {

    // The loot categories IAUS looting decides (logistics Category minus museum / smith mats / steal / pick locks, which keep their own
    // roads). Order = the log's names, nothing else.
    enum class LootKind : std::uint8_t { Arrows = 0, Bolts, Potions, Equipment, Gold, Jewelry, SoulGems, Lockpicks, Ingredients, Valuables, kCount };
    inline constexpr std::size_t kLootKinds = static_cast<std::size_t>(LootKind::kCount);

    [[nodiscard]] inline const char* LootKindName(LootKind a_k) {
        constexpr const char* n[] = { "arrows", "bolts", "potions", "equipment", "gold", "jewelry", "soulgems", "lockpicks", "ingredients", "valuables" };
        static_assert(std::size(n) == kLootKinds, "LootKindName out of step with LootKind");
        const auto i = static_cast<std::size_t>(a_k);
        return i < kLootKinds ? n[i] : "?";
    }

    // Restore families of a consumable, index into LootInv::restore.
    inline constexpr int kRestoreHealth = 0, kRestoreStamina = 1, kRestoreMagicka = 2, kRestoreFamilies = 3;

    // THE RANKED KEEP's view of one buff POTION stack he holds (see "THE RANKED KEEP" below). Filled by BuffHeldAdd, keyed and pinned by BuffHeldFinish.
    struct BuffRankKey { float worth = 0.0f, strength = 0.0f; };   // worth = the best useful type's buffRank* row (0 = no use to him), strength breaks a tie
    [[nodiscard]] inline bool RankAtLeast(const BuffRankKey& a_a, const BuffRankKey& a_b) {
        return a_a.worth > a_b.worth || (a_a.worth == a_b.worth && a_a.strength >= a_b.strength);
    }
    struct BuffHeld {
        std::vector<PotionFx> fx;     // every buff effect of the potion (ReadConsumable)
        bool          restores = false;   // it also restores a family: its restore stock is its own, never obsolete here
        bool          pin = false;        // the engine side's own pin (a quest instance, a catalog exclusion): never obsolete
        float         weight = 0.0f;      // one potion's weight
        int           count = 0;
        std::uint32_t id = 0;             // the base form (engine side), the fixture item (sim); the scorer never reads it
        BuffRankKey   key;                // BuffHeldFinish
        int           pinned = 0;         // BuffHeldFinish: how many of the stack are never obsolete (restores / pin / a useful type's table target)
    };

    // What he carries and is, read on the worker right before a loot decision.
    struct LootInv {
        // Ammo NEED (marth 2026-11-12): his class uses ranged of the kind AND he carries a launcher of that kind (bow -> arrows,
        // crossbow -> bolts). false = that ammo is valued as sale gold only.
        bool  usesArrows = false, usesBolts = false;
        int   arrows = 0, bolts = 0;
        int   arrowTarget = 0, boltTarget = 0;   // SwapUp's AmmoKeepTarget for the kind he uses (0 when he does not)
        int   lockpicks = 0;
        float carried = 0.0f, capacity = 0.0f;   // weight in his inventory, his CarryWeight
        // Role flags: the same split IAUS drink rules read (Generate.cpp buff block: weapon / casts / skill groups).
        bool  melee = false, ranged = false, caster = false, sneaks = false;
        std::array<int, kRestoreFamilies> restore{};   // restore potions carried per family (CountPotions)
        std::array<int, kBuffKinds>       buff{};      // consumables carried that hold each buff kind
        // HIS STOCK PER BUFF TYPE (marth 2026-11-30: "useful types are looted"; "they'll always loot them if available"): POTIONS per type, FortifySkill
        // per skill line (PotionBuff.h BuffTypeStock, the count IAUS's unlock reads on Kit::buffTypes), and how many of a useful type he keeps
        // (ConsumableWorth.h BuffLootAim of the live WorthTable, the loose aim 20; 0 = the rule is off). BuffCarryNeed reads both.
        BuffTypeStock types;
        int   buffAim = 0;
        // WHAT HIS CLASS USES, for the buff rule (review N1 of bdad70d2): Snapshot.h BuffRolesFor's answer, the SAME the IAUS unlock reads (the game:
        // Logistics::BuffRolesFor in ReadLootInv; the sim: LootInvOf). BuffTarget / BuffAimTarget read only this, never the role flags above.
        BuffRoles buffRoles;
        // THE WEIGHT CAP (marth 11-30: "Cap potion weight to a reasonable percentage of carry weight"; WorthTable::buffTypeWeightShare): what his buff
        // POTIONS weigh now (each potion that holds a buff kind, food and hostile items excluded) and the most they may weigh for the aim to take more
        // (ConsumableWorth.h BuffWeightCap; < 0 = no cap). buffWeight is the sum over buffHeld (BuffHeldFinish writes it).
        float buffWeight = 0.0f, buffWeightCap = -1.0f;
        // THE RANKED KEEP (marth 11-30 "Rank + sell displaced"): the rank row of each buff kind (BuffRankRow of the live WorthTable; FillBuffRanks) and
        // every buff potion stack he holds (BuffHeldAdd, then BuffHeldFinish once his roles and the ranks are set). BuffAimRoomRanked / BuffObsolete read them.
        std::array<float, kBuffKinds> buffRank{};
        std::vector<BuffHeld>         buffHeld;
        int   poisons = 0;                             // poisons carried (ALCH with the poison flag)
        // SOUL GEMS' USE (marth 2026-11-13: "cap em, but better is a weapon charge check a weapon with a charge below 50% triggers the
        // looting of gems"): the LOWEST charge, as a fraction of its maximum, over every copy of every enchanted weapon he carries (runtime
        // read of each copy's own charge, never a mod or list name; 1 = none carried / all full), and the soul gems he carries (filled or
        // empty). A gem has a use only while weaponChargeFrac < LootTuning::gemChargeTrigger, up to LootTuning::soulGemTarget gems.
        float weaponChargeFrac = 1.0f;
        int   soulGems = 0;
    };

    // One consumable (an ALCH: potion, food or drink) as the scorer sees it: EVERY beneficial effect read (catalog row first, the
    // runtime fallback otherwise), the plain restores separately.
    struct Consumable {
        bool  food = false;
        bool  hostile = false;            // a poison or a drug (any Hostile / Detrimental effect): no drink need
        bool  poison = false;             // an ALCH with the poison flag: carry value through PoisonCarryValue (weapon users)
        float poisonPower = 0.0f;         // poison: the sum over ALL its hostile effects of magnitude x duration (duration 0 counts as 1 s)
        std::array<float, kRestoreFamilies> restoreMag{};   // per family, the restore magnitude (0 = none)
        std::vector<PotionFx> fx;         // every buff kind it carries
        // feat/consumables (the USE side, never read by the loot scorer): a FOOD or drink's restore per family (health / stamina / magicka;
        // the same archetype split as restoreMag, but a food is not excluded). 0 = none. Empty for a potion (its restores are restoreMag).
        std::array<float, kRestoreFamilies> foodRestoreMag{};
        std::array<float, kRestoreFamilies> foodRestoreDur{};   // ...and the duration (seconds) of the effect that set that magnitude (0 = instant)
        float value = 0.0f, weight = 0.0f;
        float maxDuration = 0.0f;         // feat/consumables (the USE side): the longest duration over EVERY effect it carries, restores included; 0 = none
    };

    struct LootTuning {
        // PLACEHOLDER (sim-search later). A score at or above this is a TAKE.
        float takeThreshold = 0.5f;
        // PLACEHOLDER. need(short, target) = needBase + needSlope * short / target (clamped to 1) while short > 0, else 0.
        float needBase = 0.55f, needSlope = 0.45f;
        // PLACEHOLDER. Carry room: full credit at roomKnee of his capacity free, linear to 0 at none free.
        float roomKnee = 0.25f;
        // PLACEHOLDER. Sale value: gold per unit weight that scores 1 (before saleWeight and the room factor).
        float saleGoldPerWeight = 50.0f, saleWeight = 0.7f;
        // PLACEHOLDER. Category bases (times the room factor): gold is weightless coin.
        float gold = 1.0f, equipment = 0.8f, valuables = 0.75f, jewelry = 0.75f;
        // marth 2026-11-13: a soul gem is wanted only while a carried enchanted weapon is below gemChargeTrigger of its max charge (a fraction),
        // and only up to soulGemTarget gems carried (PLACEHOLDER 3, sim-search later). NeedScore does the rest.
        float gemChargeTrigger = 0.5f;
        int   soulGemTarget = 3;
        // A SALE score counts only where MFO has a sell road for the form type (review F2): Economy.cpp sells WEAP, ARMO (jewellery
        // included) and valuable MISC only. No ALCH / INGR / AMMO road exists today, so a consumable's sale value is 0 until one does;
        // flip this when an economy road sells ALCH. Never a sale floor that clears takeThreshold on its own (review F3).
        bool  consumableSellRoad = false;
        // PLACEHOLDER. Carry targets for the consumables IAUS drinks.
        int   healthTarget = 6, staminaTarget = 4, staminaTargetNoWeapon = 2, magickaTarget = 5;
        int   resistTarget = 2, fortifyTarget = 1, regenTarget = 1, invisTarget = 1, lockpickTarget = 10;
        // PLACEHOLDER. A buff-kind need weighs this much against a restore need; food against a potion (IAUS does not eat yet).
        float buffScale = 0.95f, foodScale = 0.9f;
        // PLACEHOLDER. Poisons (weapon users): carry this many; a poison of poisonPowerRef (magnitude x duration summed) or more scores the
        // full need, a weaker one down to poisonWeakScale of it.
        int   poisonTarget = 3;
        float poisonPowerRef = 100.0f, poisonWeakScale = 0.8f;
        // RETIRED IN THE GAME (2026-11-30, STEAL FOLLOWS LOOT, see StealLootKinds): the old thief-need rule's four PLACEHOLDERS, read now only by the
        // sim's old arm (`--loot-rule stealLoot=0`, ScoreStealNeed) and kept so tuning files that name them still parse. The game steals exactly what it loots.
        //   stealNeedMin       the need an owned item had to keep after risk.
        //   stealRiskWeight    the most the risk term could subtract (at a bounty of stealBountyRef or more).
        //   stealBountyPerGold the bounty a theft would cost per gold of the item's value (an estimate).
        //   stealBountyRef     the bounty at which the risk term reached stealRiskWeight.
        float stealNeedMin = 0.8f, stealRiskWeight = 0.3f, stealBountyPerGold = 1.0f, stealBountyRef = 500.0f;
        // GUARD-BARRED CORPSE (field 2026-11-17 L1, Raven Rock: four bodies, 19 BARRED:guard arrivals as three followers cycled A->C, B->A):
        // a corpse a guard barred is skipped by EVERY follower's candidate scan for at least this many seconds, then while a guard still
        // sees it (re-asked every few seconds). A FLOOR, not an expiry (the bar outlives it while the guard can see). PLACEHOLDER.
        float guardBarFloorSec = 20.0f;
        // GUARD ANSWER CACHE (field 2026-11-17c F1: a PENDING follower-level answer dropped every candidate in a guardless fort). TheftGate.cpp's
        // three timers, ALL PLACEHOLDERS: a cached verdict is trusted guardFreshSec; an answer nobody has read yet is usable once up to
        // guardUnreadMaxSec; a (follower, source) is re-asked no faster than guardRepostSec. The service lap re-asks the follower-level answer
        // (src = 0) once it is older than guardFreshSec / 2, so it never lapses while he loots.
        float guardFreshSec = 2.0f, guardUnreadMaxSec = 10.0f, guardRepostSec = 0.5f;
        // COMMITMENT (field 2026-11-17c: "stops and restarts more than the old system"). After a leg boundary scan finds "no valid item left" the
        // batch holds in place this long and rescans ONCE before it releases to follow. PLACEHOLDER. 0 = release at once (the old behaviour).
        float batchHoldMinSec = 3.0f;
        // OFF-CLASS WEAPON DWELL (EquipAuthority.cpp OffClassTick): an off-class weapon counts as the fallback (flag, penalty, notice) only after it has
        // been held this long (the engine briefly equips a hauled relic at 3D load). PLACEHOLDER.
        float offClassDwellSec = 3.0f;
        // GATED SKIP (loot M1): the "behind the same block" cone. PLACEHOLDERS, never widened without a field reason (82 GATED-BEHIND vs 18 GATED in
        // 11-17c): the half-angle of the cone around block->target (degrees) and how far past the target an item still counts (units).
        float gateConeDeg = 45.0f, gateBeyondU = 1024.0f;
        // GATED RE-ADMIT (besides the door / lever / cell events): a record is lifted after gateReadmitSec (0 = no timer, marth 2026-09-24 "no
        // timer") or once the follower that made it stands more than gateReadmitMoveU from the block point. BOTH DEFAULT OFF (marth 2026-11-24: a gate lifts
        // on REAL events only -- door, lever, cell, somebody else at the item -- until native has an active navmesh to lift on a route; the follower's own walk off
        // the block point looped, field 11-18 item 000EA786). The rows stay for later. PLACEHOLDERS.
        float gateReadmitSec = 0.0f, gateReadmitMoveU = 0.0f;
        // GATED IS A FACT, NOT A FREEZE (field 11-17g: a follower STUCK at one point gated the targets and a cone past them, outdoors loot froze).
        // gateRepeatU: a block within this of the same follower's previous block point is stuck-at-origin evidence, NOT a gate (the stuck rescue
        // fires instead). gateShortU: a block farther than this short of the target gates only that target, no cone. gateNearU: a record is lifted
        // when any follower or the player stands within this of the gated item (0 = off). gateReadmitMoveU above defaults to 0 (off). PLACEHOLDERS.
        float gateRepeatU = 300.0f, gateShortU = 300.0f, gateNearU = 200.0f;
        // GATED LIFT BY THE PLAYER MOVING THROUGH (marth 2026-11-24: "real events or the player moving through"): the player's step between two
        // consecutive sweep samples crosses the block point's far-side plane (the plane through the block point, normal block->target) from the near
        // side, within gatePassU of the block point (0 = off). gatePassRunU is the fastest the player can really cover per second (a horse); a step
        // longer than that times the real period is a teleport and never lifts. PLACEHOLDERS.
        float gatePassU = 150.0f, gatePassRunU = 1000.0f;
    };
    // The geometry of the "moved through" lift, pure (self-test row t2.theft e). Points are (x, y, z) game units. True when the segment a->b goes from the
    // NEAR side of the block point B (behind it, opposite the target T: signed distance along B->T below the plane, which sits min(96, len/2) toward T from B) to the FAR side (>= 0), crossing that plane
    // within a_tolU of B sideways and within a_zBand of B in height. Far to near, a pass beside the point, a start on the far side and a segment that stays
    // on one side are all false. The caller owns the space and teleport checks.
    struct GatePt { float x = 0.0f, y = 0.0f, z = 0.0f; };
    [[nodiscard]] inline bool GatePassCrossed(const GatePt& a_block, const GatePt& a_target, const GatePt& a_a, const GatePt& a_b, float a_tolU, float a_zBand) {
        const float dx = a_target.x - a_block.x, dy = a_target.y - a_block.y;
        const float len = std::sqrt(dx * dx + dy * dy);
        if (len < 1.0f || a_tolU <= 0.0f) return false;
        const auto along = [&](const GatePt& p) { return ((p.x - a_block.x) * dx + (p.y - a_block.y) * dy) / len; };
        const auto side  = [&](const GatePt& p) { return ((p.x - a_block.x) * -dy + (p.y - a_block.y) * dx) / len; };
        // The plane sits shifted toward T by min(96, len/2): the stall point is up to 256u IN FRONT of the door, so the unshifted plane let a player
        // walking up to the shut door (or jittering there) cross it. The shift puts it past the door.
        const float shift = std::min(96.0f, len * 0.5f);
        const float sa = along(a_a) - shift, sb = along(a_b) - shift;
        if (!(sa < 0.0f && sb >= 0.0f)) return false;
        const float t  = sa / (sa - sb);
        const float lc = side(a_a) + t * (side(a_b) - side(a_a));
        const float zc = a_a.z + t * (a_b.z - a_a.z);
        return std::fabs(lc) <= a_tolU && std::fabs(zc - a_block.z) <= a_zBand;
    }
    // The teleport test, pure: a step of a_dist units over a_dtSec real seconds is a run only when it fits the fastest run plus a_slack.
    [[nodiscard]] inline bool GatePassStepPlausible(float a_dist, float a_dtSec, float a_runU, float a_slack) {
        return a_dtSec >= 0.0f && a_dist <= a_runU * a_dtSec + a_slack;
    }
    // THREAD MIRROR of the three guard-cache timers (review 11-17c): TheftGate::GuardCheck also runs on the MAIN thread (a_onMain callers), while
    // the worker rewrites LiveLootTuning() when looting.txt is applied (TuningFile.cpp). The cache reads these atomics, never the table.
    struct GuardTimerMirror { std::atomic<float> fresh{ 2.0f }, unreadMax{ 10.0f }, repost{ 0.5f }; };
    [[nodiscard]] inline GuardTimerMirror& GuardTimers() { static GuardTimerMirror m; return m; }
    inline void PublishGuardTimers(const LootTuning& a_t) {
        auto& m = GuardTimers();
        m.fresh.store(a_t.guardFreshSec, std::memory_order_relaxed);
        m.unreadMax.store(a_t.guardUnreadMaxSec, std::memory_order_relaxed);
        m.repost.store(a_t.guardRepostSec, std::memory_order_relaxed);
    }
    // DefaultLootTuning() is the LIVE table: the compiled values until iaus/TuningFile.cpp (MFO_Tuning/looting.txt) swaps edited ones in on the worker between
    // ticks. ShippedLootTuning() is never edited (a reload starts from it); LiveLootTuning() is the editable object (TuningFile only).
    [[nodiscard]] inline const LootTuning& ShippedLootTuning() { static const LootTuning t; return t; }
    [[nodiscard]] inline LootTuning& LiveLootTuning() { static LootTuning t = ShippedLootTuning(); return t; }
    [[nodiscard]] inline const LootTuning& DefaultLootTuning() { return LiveLootTuning(); }
    // The by-name edit surface of LootTuning (`loot.<name>=<v>`). ONE list, next to the table: add a member above, add its row here WITH its valid range
    // (a_why says it). An int member takes a whole number >= 0, the bool 0 or 1. False on an unknown name or a bad / out-of-range value.
    inline bool SetLootKnob(LootTuning& a_t, std::string_view a_name, float a_v, std::string* a_why = nullptr) {
        auto why = [&](const char* a_m) { if (a_why) *a_why = a_m; return false; };
        if (!std::isfinite(a_v)) return why("not a finite number");
        struct F { const char* name; float LootTuning::* m; bool open; float hi; };   // valid: >= 0 (> 0 when open) .. hi
        constexpr float kNoMax = 3.0e38f;
        static constexpr F kFloats[] = {
            { "takeThreshold", &LootTuning::takeThreshold, false, 1.0f }, { "needBase", &LootTuning::needBase, false, kNoMax }, { "needSlope", &LootTuning::needSlope, false, kNoMax },
            { "roomKnee", &LootTuning::roomKnee, true, 1.0f }, { "saleGoldPerWeight", &LootTuning::saleGoldPerWeight, true, kNoMax }, { "saleWeight", &LootTuning::saleWeight, false, kNoMax },
            { "gold", &LootTuning::gold, false, kNoMax }, { "equipment", &LootTuning::equipment, false, kNoMax }, { "valuables", &LootTuning::valuables, false, kNoMax },
            { "jewelry", &LootTuning::jewelry, false, kNoMax }, { "gemChargeTrigger", &LootTuning::gemChargeTrigger, false, 1.0f }, { "buffScale", &LootTuning::buffScale, false, kNoMax },
            { "foodScale", &LootTuning::foodScale, false, kNoMax }, { "poisonPowerRef", &LootTuning::poisonPowerRef, true, kNoMax }, { "poisonWeakScale", &LootTuning::poisonWeakScale, false, kNoMax },
            { "stealNeedMin", &LootTuning::stealNeedMin, false, 1.0f }, { "stealRiskWeight", &LootTuning::stealRiskWeight, false, kNoMax },
            { "stealBountyPerGold", &LootTuning::stealBountyPerGold, false, kNoMax }, { "stealBountyRef", &LootTuning::stealBountyRef, true, kNoMax },
            { "guardBarFloorSec", &LootTuning::guardBarFloorSec, false, kNoMax },
            { "guardFreshSec", &LootTuning::guardFreshSec, true, kNoMax }, { "guardUnreadMaxSec", &LootTuning::guardUnreadMaxSec, true, kNoMax },
            { "guardRepostSec", &LootTuning::guardRepostSec, true, kNoMax }, { "batchHoldMinSec", &LootTuning::batchHoldMinSec, false, kNoMax }, { "offClassDwellSec", &LootTuning::offClassDwellSec, false, kNoMax },
            { "gateConeDeg", &LootTuning::gateConeDeg, true, 90.0f }, { "gateBeyondU", &LootTuning::gateBeyondU, false, kNoMax },
            { "gateReadmitSec", &LootTuning::gateReadmitSec, false, kNoMax }, { "gateReadmitMoveU", &LootTuning::gateReadmitMoveU, false, kNoMax },
            { "gateRepeatU", &LootTuning::gateRepeatU, false, kNoMax }, { "gateShortU", &LootTuning::gateShortU, false, kNoMax }, { "gateNearU", &LootTuning::gateNearU, false, kNoMax },
            { "gatePassU", &LootTuning::gatePassU, false, kNoMax }, { "gatePassRunU", &LootTuning::gatePassRunU, false, kNoMax },
        };
        for (const F& k : kFloats) if (a_name == k.name) {
            if (a_v < 0.0f || (k.open && a_v <= 0.0f) || a_v > k.hi) return why(k.open ? (k.hi < kNoMax ? "out of range: must be > 0 and <= 1" : "out of range: must be > 0") : (k.hi < kNoMax ? "out of range: must be 0..1" : "out of range: must be >= 0"));
            a_t.*(k.m) = a_v; return true;
        }
        struct I { const char* name; int LootTuning::* m; };
        static constexpr I kInts[] = {
            { "soulGemTarget", &LootTuning::soulGemTarget }, { "healthTarget", &LootTuning::healthTarget }, { "staminaTarget", &LootTuning::staminaTarget },
            { "staminaTargetNoWeapon", &LootTuning::staminaTargetNoWeapon }, { "magickaTarget", &LootTuning::magickaTarget }, { "resistTarget", &LootTuning::resistTarget },
            { "fortifyTarget", &LootTuning::fortifyTarget }, { "regenTarget", &LootTuning::regenTarget }, { "invisTarget", &LootTuning::invisTarget },
            { "lockpickTarget", &LootTuning::lockpickTarget }, { "poisonTarget", &LootTuning::poisonTarget },
        };
        for (const I& k : kInts) if (a_name == k.name) {
            if (a_v != std::floor(a_v) || a_v < 0.0f || a_v > 1.0e6f) return why("out of range: must be a whole number 0..1000000");
            a_t.*(k.m) = static_cast<int>(a_v); return true; }
        if (a_name == "consumableSellRoad") { if (a_v != 0.0f && a_v != 1.0f) return why("must be 0 or 1"); a_t.consumableSellRoad = a_v != 0.0f; return true; }
        return why("unknown loot knob");
    }

    struct LootVerdict {
        float       score = 0.0f;
        bool        take = false;
        int         takeCount = 0;   // consumables only: how many of the stack (need shortfall, or all for a sale take)
        bool        buffAim = false; // the score is a useful buff type's LOOT AIM need (BuffCarryNeed aim); read by the log and the sim's old steal arm
        std::string why;
    };

    [[nodiscard]] inline float LootClamp01(float a_v) { return std::clamp(a_v, 0.0f, 1.0f); }

    // 1 with at least roomKnee of his capacity free, linearly down to 0 when he is full. capacity <= 0 = unknown -> 1.
    [[nodiscard]] inline float CarryRoom(const LootInv& a_inv, const LootTuning& a_t) {
        if (a_inv.capacity <= 0.0f) return 1.0f;
        const float freeFrac = (a_inv.capacity - a_inv.carried) / a_inv.capacity;
        return a_t.roomKnee > 0.0f ? LootClamp01(freeFrac / a_t.roomKnee) : (freeFrac > 0.0f ? 1.0f : 0.0f);
    }

    [[nodiscard]] inline float NeedScore(int a_have, int a_target, const LootTuning& a_t) {
        if (a_target <= 0 || a_have >= a_target) return 0.0f;
        const float shortFrac = static_cast<float>(a_target - a_have) / static_cast<float>(a_target);
        return LootClamp01(a_t.needBase + a_t.needSlope * shortFrac);
    }

    // Sale gold vs carry weight, times the room factor. A weightless item scores the full saleWeight while he has room.
    [[nodiscard]] inline float SaleScore(float a_value, float a_weight, float a_room, const LootTuning& a_t) {
        if (a_value <= 0.0f) return 0.0f;
        const float gpw = a_weight > 0.0f ? a_value / a_weight : a_t.saleGoldPerWeight;
        return LootClamp01(gpw / a_t.saleGoldPerWeight) * a_t.saleWeight * a_room;
    }

    [[nodiscard]] inline int RestoreTarget(int a_family, const LootInv& a_inv, const LootTuning& a_t) {
        switch (a_family) {
        case kRestoreHealth:  return a_t.healthTarget;
        case kRestoreStamina: return (a_inv.melee || a_inv.ranged) ? a_t.staminaTarget : a_t.staminaTargetNoWeapon;
        case kRestoreMagicka: return a_inv.caster ? a_t.magickaTarget : 0;
        default:              return 0;
        }
    }

    // His roles as the buff rule reads them: LootInv::buffRoles, the ONE roles reader's answer (Snapshot.h BuffRolesFor; review N1).
    [[nodiscard]] inline const BuffRoles& BuffRolesOf(const LootInv& a_inv) { return a_inv.buffRoles; }
    // How many of a buff kind he wants carried (the table's carry targets): only a kind useful to him (PotionBuff.h BuffUseful, THE one judgement the
    // IAUS unlock also calls), so water breathing, the cures, the crafting skills, pickpocket and lockpicking are worth their sale gold only.
    // a_skillAv: FortifySkill's skill (-1 = none: no FortifySkill target).
    [[nodiscard]] inline int BuffTarget(BuffKind a_k, int a_skillAv, const LootInv& a_inv, const LootTuning& a_t) {
        if (!BuffUseful(a_k, a_skillAv, BuffRolesOf(a_inv))) return 0;
        if (IsResist(a_k)) return a_t.resistTarget;
        if (IsFortify(a_k)) return a_t.fortifyTarget;
        if (IsRegen(a_k)) return a_t.regenTarget;
        return a_k == BuffKind::Invisibility ? a_t.invisTarget : 0;
    }
    // THE LOOT AIM (marth 2026-11-30: "Aiming for 10-20 loosely, they'll always loot them if available"): a type useful to him is looted whenever one
    // is there, up to the loose aim (LootInv::buffAim, WorthTable::buffTypeAim): the need score's only upper bound. 0 = not useful, or the rule is off.
    [[nodiscard]] inline int BuffAimTarget(BuffKind a_k, int a_skillAv, const LootInv& a_inv) {
        return a_inv.buffAim > 0 && BuffUseful(a_k, a_skillAv, BuffRolesOf(a_inv)) ? a_inv.buffAim : 0;
    }
    // ONE buff type's carry need: the table target over every consumable of the kind (LootInv::buff, food included) and, for a POTION, the loot aim
    // over his potions of that type (LootInv::types: a food never moves the per-type stock, so it is never taken for it). The larger wins. Under
    // the aim a useful potion scores at least needBase x buffScale (0.52 at the placeholders, over takeThreshold 0.5): it is taken whenever it is
    // there, while the carry room and the crime pre-checks allow.
    // a_aimRoom: how many potions the aim may still take under the WEIGHT CAP (BuffAimRoomRanked, THE RANKED KEEP; 0 = none: the aim drops out, the table target stands). An aim
    // need's shortfall (target - have) is bounded by it, so an aim take always lands inside the kept set (a better type may push the lowest out).
    struct BuffCarry { float score = 0.0f; int have = 0, target = 0; bool aim = false; };
    [[nodiscard]] inline BuffCarry BuffCarryNeed(BuffKind a_k, int a_skillAv, int a_aimRoom, const LootInv& a_inv, const LootTuning& a_t) {
        BuffCarry c;
        const auto i = static_cast<std::size_t>(a_k);
        if (i >= kBuffKinds) return c;
        c.have = a_inv.buff[i]; c.target = BuffTarget(a_k, a_skillAv, a_inv, a_t);
        c.score = NeedScore(c.have, c.target, a_t) * a_t.buffScale;
        if (a_aimRoom > 0) {
            const int th = a_inv.types.Of(a_k, a_skillAv), tt = BuffAimTarget(a_k, a_skillAv, a_inv);
            const float u = NeedScore(th, tt, a_t) * a_t.buffScale;
            if (u > c.score) { c.score = u; c.have = th; c.target = (std::min)(tt, th + a_aimRoom); c.aim = true; }
        }
        return c;
    }
    inline constexpr int kBuffAimRoomMax = 1000000;
    [[nodiscard]] inline bool IsBuffPotion(const Consumable& a_c) { return !a_c.food && !a_c.hostile && !a_c.fx.empty(); }

    // THE RANKED KEEP (marth 2026-11-30, his pick "Rank + sell displaced", verbatim: "Rank types by usefulness like arrows, take a better type at the cap,
    // and sell the displaced potions at a vendor"; the weight cap: "Cap potion weight to a reasonable percentage of carry weight, and implement a similar
    // system to arrows where the most useful potions have priority"). The ARROW ROAD's shape (logistics/SwapUp.cpp AmmoCutoff / SwapUpAmmoTakeSet /
    // ObsoleteHeldAmmo, Economy.cpp's obsolete-ammo rows) on his buff POTIONS (IsBuffPotion: never food, never hostile):
    //   RANK  a potion ranks by the WorthTable buffRank* row of the best type it holds that is USEFUL to him (PotionBuff.h BuffUseful over his roles, the
    //         ONE judgement the unlock and the loot aim use), then by that effect's strength (magnitude x duration). A potion with no useful type ranks 0.
    //   KEEP  best first, what fits under the weight cap (LootInv::buffWeightCap) is kept; the first potion that does not fit and EVERY potion ranked
    //         below it is OBSOLETE (a strict cut, as AmmoCutoff: a lower potion is never kept while a higher one goes). Never obsolete (BuffHeld::pinned,
    //         counted against the cap first): a potion that also restores (the restore stock is its own rule), an engine-side pin (quest instance, catalog
    //         exclusion), and the best BuffTarget potions of each useful type (resistTarget 2, fortifyTarget 1 ...), because looting takes those right back.
    //   TAKE  the loot aim takes a buff potion only as far as it lands INSIDE the kept set: the room left under the cap after the pinned potions and every
    //         potion ranked at or above it (BuffAimRoomRanked). So a better type IS taken at the cap, and the lowest potions become obsolete.
    //   SELL  the obsolete potions are offered at the next vendor (logistics/Economy.cpp, "SELL (obsolete buff potion)"; LootNeed.cpp ObsoleteBuffPotions).
    // No cap (the rule off, buffTypeRule 0, or an unknown carry weight): unbounded room and nothing obsolete. TO RETUNE: a buffRank* row (ConsumableWorth.h);
    // TO ADD a kind: its row in BuffRankRow (and BuffUseful).
    [[nodiscard]] inline float BuffRankRow(BuffKind a_k, const WorthTable& a_w) {
        if (IsResist(a_k)) return a_w.buffRankResist;
        switch (a_k) {
        case BuffKind::FortifyHealth:  return a_w.buffRankFortifyHealth;
        case BuffKind::FortifyAttack:  return a_w.buffRankAttack;
        case BuffKind::FortifySkill:   return a_w.buffRankSkill;
        case BuffKind::FortifyStamina: case BuffKind::FortifyMagicka: return a_w.buffRankPool;
        case BuffKind::RegenHealth: case BuffKind::RegenStamina: case BuffKind::RegenMagicka: return a_w.buffRankRegen;
        case BuffKind::Invisibility:   return a_w.buffRankInvisibility;
        default:                       return 0.0f;   // water breathing, the cures: no fight use (BuffUseful says never)
        }
    }
    inline void FillBuffRanks(LootInv& a_inv, const WorthTable& a_w) {
        for (std::size_t i = 0; i < kBuffKinds; ++i) a_inv.buffRank[i] = BuffRankRow(static_cast<BuffKind>(i), a_w);
    }
    // A potion's rank for him (non-finite rows and strengths read as 0).
    [[nodiscard]] inline BuffRankKey BuffPotionRank(const std::vector<PotionFx>& a_fx, const LootInv& a_inv) {
        BuffRankKey best;
        for (const PotionFx& fx : a_fx) {
            const auto i = static_cast<std::size_t>(fx.kind);
            if (i >= kBuffKinds || !BuffUseful(fx.kind, fx.av, a_inv.buffRoles)) continue;
            const float w = std::isfinite(a_inv.buffRank[i]) ? (std::max)(a_inv.buffRank[i], 0.0f) : 0.0f;
            const float st = fx.magnitude * (std::max)(fx.duration, 1.0f);
            const BuffRankKey k{ w, std::isfinite(st) ? (std::max)(st, 0.0f) : 0.0f };
            if (k.worth > best.worth || (k.worth == best.worth && k.strength > best.strength)) best = k;
        }
        return best;
    }
    // One buff potion stack he holds (only an IsBuffPotion item; anything else is ignored). a_pin: the engine side's own pin.
    inline void BuffHeldAdd(LootInv& a_inv, const Consumable& a_c, int a_count, std::uint32_t a_id, bool a_pin = false) {
        if (!IsBuffPotion(a_c) || a_count <= 0) return;
        BuffHeld h;
        h.fx = a_c.fx; h.weight = a_c.weight; h.count = a_count; h.id = a_id; h.pin = a_pin;
        h.restores = std::any_of(a_c.restoreMag.begin(), a_c.restoreMag.end(), [](float m) { return m > 0.0f; });
        a_inv.buffHeld.push_back(std::move(h));
    }
    [[nodiscard]] inline float BuffUnitWeight(float a_w) { return std::isfinite(a_w) && a_w > 0.0f ? a_w : 0.0f; }
    // Keys every held stack, pins it (see THE RANKED KEEP) and writes buffWeight. Call once his roles (buffRoles), the ranks (FillBuffRanks) and the stacks
    // are set; again after any of them changes. a_t: the loot table whose BuffTarget the pins keep.
    inline void BuffHeldFinish(LootInv& a_inv, const LootTuning& a_t) {
        a_inv.buffWeight = 0.0f;
        for (BuffHeld& h : a_inv.buffHeld) {
            h.key = BuffPotionRank(h.fx, a_inv);
            h.pinned = (h.restores || h.pin) ? h.count : 0;
            a_inv.buffWeight += BuffUnitWeight(h.weight) * static_cast<float>(h.count);
        }
        // Each useful TYPE (a kind; FortifySkill per skill line) keeps its best BuffTarget potions: those stacks' units are pinned up to the target.
        std::vector<std::pair<int, int>> types;   // (kind, base skill av or -1)
        for (const BuffHeld& h : a_inv.buffHeld)
            for (const PotionFx& fx : h.fx) {
                if (static_cast<std::size_t>(fx.kind) >= kBuffKinds) continue;
                const std::pair<int, int> ty{ static_cast<int>(fx.kind), fx.kind == BuffKind::FortifySkill ? BaseSkillAv(fx.av) : -1 };
                if (std::find(types.begin(), types.end(), ty) == types.end()) types.push_back(ty);
            }
        std::vector<std::size_t> order(a_inv.buffHeld.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            const BuffRankKey& ka = a_inv.buffHeld[a].key; const BuffRankKey& kb = a_inv.buffHeld[b].key;
            return ka.worth > kb.worth || (ka.worth == kb.worth && ka.strength > kb.strength); });
        for (const auto& [k, av] : types) {
            const auto kind = static_cast<BuffKind>(k);
            int left = BuffTarget(kind, av, a_inv, a_t);
            for (std::size_t oi = 0; oi < order.size() && left > 0; ++oi) {
                BuffHeld& h = a_inv.buffHeld[order[oi]];
                const bool holds = std::any_of(h.fx.begin(), h.fx.end(), [&](const PotionFx& fx) {
                    return fx.kind == kind && (kind != BuffKind::FortifySkill || BaseSkillAv(fx.av) == av); });
                if (!holds) continue;
                const int p = (std::min)(h.count, left);
                h.pinned = (std::max)(h.pinned, p);
                left -= p;
            }
        }
    }
    // TAKE: how many potions of a_weight with rank a_key the aim may still take so that they land inside the kept set. 0 = none (the aim drops out, the
    // table target stands). Only a buff POTION is ever taken for the aim. No cap or a weightless potion: unbounded.
    [[nodiscard]] inline int BuffAimRoomRanked(bool a_buffPotion, float a_weight, const BuffRankKey& a_key, const LootInv& a_inv) {
        if (!a_buffPotion) return 0;
        if (!(a_inv.buffWeightCap >= 0.0f)) return kBuffAimRoomMax;
        float above = 0.0f;
        for (const BuffHeld& h : a_inv.buffHeld) {
            const float w = BuffUnitWeight(h.weight);
            above += w * static_cast<float>(h.pinned);
            if (RankAtLeast(h.key, a_key)) above += w * static_cast<float>(h.count - h.pinned);
        }
        const float left = a_inv.buffWeightCap - above;
        if (!(left > 0.0f)) return 0;
        if (!(a_weight > 0.0f) || !std::isfinite(a_weight)) return kBuffAimRoomMax;
        return static_cast<int>((std::min)(std::floor(left / a_weight), static_cast<float>(kBuffAimRoomMax)));
    }
    // KEEP / SELL: per held stack (the order of LootInv::buffHeld), how many potions are OBSOLETE. All zero with no cap.
    [[nodiscard]] inline std::vector<int> BuffObsolete(const LootInv& a_inv) {
        std::vector<int> out(a_inv.buffHeld.size(), 0);
        if (!(a_inv.buffWeightCap >= 0.0f)) return out;
        float used = 0.0f;
        for (const BuffHeld& h : a_inv.buffHeld) used += BuffUnitWeight(h.weight) * static_cast<float>(h.pinned);
        std::vector<std::size_t> order(a_inv.buffHeld.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            const BuffRankKey& ka = a_inv.buffHeld[a].key; const BuffRankKey& kb = a_inv.buffHeld[b].key;
            return ka.worth > kb.worth || (ka.worth == kb.worth && ka.strength > kb.strength); });
        bool cut = false;
        for (const std::size_t i : order) {
            const BuffHeld& h = a_inv.buffHeld[i];
            const int free = h.count - h.pinned;
            if (free <= 0) continue;
            if (cut) { out[i] = free; continue; }
            const float w = BuffUnitWeight(h.weight);
            if (w <= 0.0f) continue;   // weightless: costs the cap nothing, never obsolete
            const float roomW = a_inv.buffWeightCap - used;
            const int fit = roomW > 0.0f ? static_cast<int>((std::min)(std::floor(roomW / w), static_cast<float>(free))) : 0;
            used += w * static_cast<float>(fit);
            if (fit < free) { out[i] = free - fit; cut = true; }
        }
        return out;
    }

    // One loot CATEGORY: is it worth a trip / a strip right now? Consumables (Potions) score their best family need here; the item filter
    // (ScoreConsumable) then picks the items. Equipment / valuables / jewellery / soul gems / ingredients keep their own per-item rules
    // (LootEquipment's keep logic, ValuableRatioClears ...); this only weighs the trip against his free carry weight.
    [[nodiscard]] inline LootVerdict ScoreLootKind(LootKind a_k, const LootInv& a_inv, const LootTuning& a_t = DefaultLootTuning()) {
        LootVerdict v;
        const float room = CarryRoom(a_inv, a_t);
        char buf[160];
        switch (a_k) {
        case LootKind::Arrows:
        case LootKind::Bolts: {
            const bool bolt = a_k == LootKind::Bolts;
            const bool uses = bolt ? a_inv.usesBolts : a_inv.usesArrows;
            const int  have = bolt ? a_inv.bolts : a_inv.arrows;
            const int  tgt  = bolt ? a_inv.boltTarget : a_inv.arrowTarget;
            if (uses) {
                v.score = NeedScore(have, tgt, a_t);
                std::snprintf(buf, sizeof buf, "need %d/%d (uses the kind + carries its launcher)", have, tgt);
            } else {
                v.score = 0.0f;   // no sell road for AMMO (review F2): unused ammo is left
                std::snprintf(buf, sizeof buf, "unused (no ranged use of the kind or no launcher), no sell road for ammo");
            }
            break;
        }
        case LootKind::Potions: {
            float best = 0.0f; int bestFam = -1;
            for (int f = 0; f < kRestoreFamilies; ++f) {
                const float s = NeedScore(a_inv.restore[static_cast<std::size_t>(f)], RestoreTarget(f, a_inv, a_t), a_t);
                if (s > best) { best = s; bestFam = f; }
            }
            int bestBuff = -1; BuffCarry bestCarry;
            for (std::size_t i = 0; i < kBuffKinds; ++i) {
                const auto k = static_cast<BuffKind>(i);
                if (k == BuffKind::FortifySkill) continue;   // per-skill: judged per item only
                // the category: is there ANY room for the strongest potion of this kind in the ranked keep (the item judge bounds the count)
                const BuffRankKey top{ BuffUseful(k, -1, a_inv.buffRoles) && std::isfinite(a_inv.buffRank[i]) ? (std::max)(a_inv.buffRank[i], 0.0f) : 0.0f, 3.0e38f };
                const int aimRoom = BuffAimRoomRanked(true, 0.0f, top, a_inv);
                const BuffCarry bc = BuffCarryNeed(k, -1, aimRoom, a_inv, a_t);
                if (bc.score > best) { best = bc.score; bestFam = -1; bestBuff = static_cast<int>(i); bestCarry = bc; }
            }
            // NEED only: no ALCH sell road exists (review F2), so a stocked follower leaves potions, food and drink alone.
            v.score = best;
            v.buffAim = bestBuff >= 0 && bestCarry.aim;
            constexpr const char* fam[] = { "health", "stamina", "magicka" };
            if (bestFam >= 0)
                std::snprintf(buf, sizeof buf, "need restore %s %d/%d", fam[bestFam], a_inv.restore[static_cast<std::size_t>(bestFam)],
                              RestoreTarget(bestFam, a_inv, a_t));
            else if (bestBuff >= 0)
                std::snprintf(buf, sizeof buf, "need buff %s %d/%d%s", std::string(BuffName(static_cast<BuffKind>(bestBuff))).c_str(),
                              bestCarry.have, bestCarry.target, bestCarry.aim ? " (the type's loot aim)" : "");
            else
                std::snprintf(buf, sizeof buf, "stocked, no sell road for consumables");
            break;
        }
        case LootKind::Lockpicks:
            v.score = NeedScore(a_inv.lockpicks, a_t.lockpickTarget, a_t);
            std::snprintf(buf, sizeof buf, "need %d/%d", a_inv.lockpicks, a_t.lockpickTarget);
            break;
        case LootKind::Gold:        v.score = a_t.gold;              std::snprintf(buf, sizeof buf, "coin (weightless)"); break;
        case LootKind::Equipment:   v.score = a_t.equipment * room;  std::snprintf(buf, sizeof buf, "keep-logic upgrades, room=%.2f", static_cast<double>(room)); break;
        case LootKind::Valuables:   v.score = a_t.valuables * room;  std::snprintf(buf, sizeof buf, "sale gold vs weight, room=%.2f", static_cast<double>(room)); break;
        case LootKind::Jewelry:     v.score = a_t.jewelry * room;    std::snprintf(buf, sizeof buf, "sale gold vs weight, room=%.2f", static_cast<double>(room)); break;
        case LootKind::SoulGems:
            // marth 2026-11-13: a gem is for charging a weapon. NEED (up to soulGemTarget carried) only while he carries an enchanted weapon
            // below gemChargeTrigger of its max charge; otherwise 0 (Economy's valuable-MISC road excludes soul gems: IsValuableMisc, so
            // there is no sale value to keep).
            if (a_inv.weaponChargeFrac < a_t.gemChargeTrigger) {
                v.score = NeedScore(a_inv.soulGems, a_t.soulGemTarget, a_t);
                std::snprintf(buf, sizeof buf, "use: a weapon below %.0f%% charge, gems %d/%d", static_cast<double>(a_t.gemChargeTrigger) * 100.0, a_inv.soulGems, a_t.soulGemTarget);
            } else {
                v.score = 0.0f;
                std::snprintf(buf, sizeof buf, "no weapon below %.0f%% charge, no sell road for gems", static_cast<double>(a_t.gemChargeTrigger) * 100.0);
            }
            break;
        case LootKind::Ingredients: v.score = 0.0f; std::snprintf(buf, sizeof buf, "no use, no sell road for ingredients"); break;
        case LootKind::kCount:      buf[0] = '\0'; break;
        }
        v.take = v.score >= a_t.takeThreshold;
        v.why = buf;
        return v;
    }

    // STEAL FOLLOWS LOOT (marth 2026-11-30, verbatim: "With current rules (never steal if get caught, making getting caught impossible) stealing has
    // the same rules as looting"; "stealing will acquire any items set as looting targets through stealing, alongside the regular looting, preferred over
    // buying in most cases"; pickpocketing is NOT part of this). A Thief-line follower's steal road takes an OWNED loose item exactly when looting would take
    // an unowned copy of it: the steal road is armed when looting takes ANY kind he may steal (StealLootKinds), and a candidate is the item a planned kind's
    // OWN loose test takes (logistics/LootScan.cpp, the Steal case under IausStealScope). No need-minus-risk, no stealNeedMin. Every crime pre-check stays
    // the steal road's (sneaking, Steal::LooseBarred, the witness Steal::Check at arrival and Steal::CheckNow at the write).
    //
    // WHO MAY STEAL WHICH KIND (marth 2026-11-30, verbatim: "Only t3 and up thieving classes will steal valuables and coin"; jewellery counts as a
    // valuable: "Yes, T3+ only"; with the class system OFF: "Whatever the gambit says to steal, the follower will try"). kStealMinTier is the ONE table:
    // the lowest tier of a THIEVING class (his equipped class ships an act.steal default row) that may steal the kind; 0 = any follower on a steal road.
    // MayStealKind is the ONE reader, and every steal road asks it (the IAUS steal scan via StealLootKinds, the act.steal row's loose superset in
    // logistics/LootScan.cpp, the owned-chest take in logistics/Steal.cpp). Its tier argument is logistics' StealClassTier (LootNeed.cpp):
    //   kStealNoClassGate  the class system is off, or no class is equipped: NO tier gate, a player-written steal row steals whatever it targets;
    //   0                  a class is equipped but it is not a thieving class: only the kinds whose row is 0;
    //   N >= 1             the tier of his equipped thieving class.
    // To move a kind to another tier, or keep it off every steal road (a tier above 5), edit its row here.
    inline constexpr int kStealNoClassGate = -1;
    inline constexpr std::array<std::uint8_t, kLootKinds> kStealMinTier = {
        0,    // Arrows
        0,    // Bolts
        0,    // Potions (restores, buff types, food, poisons: the item judge ScoreConsumable)
        0,    // Equipment (the keep-logic upgrades)
        3,    // Gold (coin, coin items, purses): T3+ thieving classes only (marth 11-30)
        3,    // Jewelry: a valuable, T3+ only (marth 11-30)
        0,    // SoulGems
        0,    // Lockpicks
        0,    // Ingredients
        3,    // Valuables: T3+ thieving classes only (marth 11-30)
    };
    [[nodiscard]] inline bool MayStealKind(LootKind a_k, int a_stealTier) {
        const auto i = static_cast<std::size_t>(a_k);
        if (i >= kLootKinds) return false;
        if (a_stealTier == kStealNoClassGate) return true;   // classes off / no class: the gambit decides
        return kStealMinTier[i] == 0 || a_stealTier >= static_cast<int>(kStealMinTier[i]);
    }
    // The kinds the steal road may take for: looting's TAKE kinds (ScoreLootKind), best score first, minus the kinds MayStealKind refuses for his
    // tier. Empty = the steal road is not armed. The same verdicts IausLootPlan's free-loot categories come from.
    [[nodiscard]] inline std::vector<std::pair<float, LootKind>> StealLootKinds(const LootInv& a_inv, int a_stealTier,
                                                                                 const LootTuning& a_t = DefaultLootTuning()) {
        std::vector<std::pair<float, LootKind>> out;
        for (std::size_t i = 0; i < kLootKinds; ++i) {
            if (!MayStealKind(static_cast<LootKind>(i), a_stealTier)) continue;
            const LootVerdict v = ScoreLootKind(static_cast<LootKind>(i), a_inv, a_t);
            if (v.take) out.emplace_back(v.score, static_cast<LootKind>(i));
        }
        std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        return out;
    }

    // RETIRED IN THE GAME (STEAL FOLLOWS LOOT above replaced it on 2026-11-30): the old thief-need rule, kept ONLY for the sim's A/B arm (tools/iaus_sim
    // Loot.h, `--loot-rule stealLoot=0`) and so tuning files naming loot.stealNeedMin / stealRiskWeight / stealBountyPerGold / stealBountyRef still parse.
    // a_need = the verdict an unowned copy would get; risk = stealRiskWeight * clamp01(value * stealBountyPerGold / stealBountyRef); TAKE iff need - risk
    // >= stealNeedMin, except a useful buff type under its loot aim (a_need.buffAim), which took exactly when looting would.
    [[nodiscard]] inline LootVerdict ScoreStealNeed(const LootVerdict& a_need, float a_value, const LootTuning& a_t = DefaultLootTuning()) {
        LootVerdict v;
        if (a_need.buffAim) {
            v.score = a_need.score; v.takeCount = a_need.takeCount; v.take = a_need.take; v.buffAim = true;
            v.why = "a useful buff type under its loot aim: steals as it would loot (marth 11-30); " + a_need.why;
            return v;
        }
        const float bounty = std::max(a_value, 0.0f) * a_t.stealBountyPerGold;
        const float risk = a_t.stealRiskWeight * (a_t.stealBountyRef > 0.0f ? LootClamp01(bounty / a_t.stealBountyRef) : 1.0f);
        v.score = a_need.score - risk;
        v.takeCount = a_need.takeCount;
        v.take = a_need.take && v.score >= a_t.stealNeedMin;
        char buf[160];
        std::snprintf(buf, sizeof buf, "need %.2f - risk %.2f (value %.0fg, est. bounty %.0fg) vs min %.2f; %s", static_cast<double>(a_need.score),
                      static_cast<double>(risk), static_cast<double>(a_value), static_cast<double>(bounty), static_cast<double>(a_t.stealNeedMin),
                      a_need.why.c_str());
        v.why = buf;
        return v;
    }

    // POISON CARRY VALUE (marth 2026-11-13: "A stub for poisons, followers may be able to apply them in certain lists.", then: "All our
    // current lists allow it. if not via the lust itself(im sure it does) via MAOs perk"). A follower who fights with a weapon (melee or
    // ranged) wants a few poisons carried; the score reads ALL the poison's hostile effects (Consumable::poisonPower = magnitude x duration
    // summed) and is capped by poisonTarget. No list or mod is named or detected here, and no apply logic lives here (filed separately).
    // A non-weapon follower, or a drug (hostile effects without the poison flag): 0, sale gold only. a_wantCount = how many he still wants.
    [[nodiscard]] inline float PoisonCarryValue(const Consumable& a_c, const LootInv& a_inv, const LootTuning& a_t, int& a_wantCount) {
        a_wantCount = 0;
        if (!a_c.poison || !(a_inv.melee || a_inv.ranged)) return 0.0f;
        const float need = NeedScore(a_inv.poisons, a_t.poisonTarget, a_t);
        if (need <= 0.0f) return 0.0f;
        a_wantCount = a_t.poisonTarget - a_inv.poisons;
        const float strength = a_t.poisonPowerRef > 0.0f ? LootClamp01(a_c.poisonPower / a_t.poisonPowerRef) : 1.0f;
        return need * (a_t.poisonWeakScale + (1.0f - a_t.poisonWeakScale) * strength);
    }

    // One consumable stack of a_count in the source: take, how many, and why. Reads EVERY effect (marth 2026-11-13): each restore family
    // and each buff kind scores its need against what he carries; a food scales by foodScale; the sale score (gold vs weight, room) stands
    // beside it. A hostile item (poison / drug) has no carry need: sale gold only.
    [[nodiscard]] inline LootVerdict ScoreConsumable(const Consumable& a_c, int a_count, const LootInv& a_inv,
                                                     const LootTuning& a_t = DefaultLootTuning()) {
        LootVerdict v;
        if (a_count <= 0) { v.why = "empty"; return v; }
        const float room = CarryRoom(a_inv, a_t);
        float need = 0.0f; int needShort = 0; bool needAim = false;
        std::string needWhy;
        const int aimRoom = BuffAimRoomRanked(IsBuffPotion(a_c), a_c.weight, BuffPotionRank(a_c.fx, a_inv), a_inv);   // THE RANKED KEEP: how many land inside the kept set
        if (!a_c.hostile) {
            constexpr const char* fam[] = { "health", "stamina", "magicka" };
            // A FOOD never creates a restore need (review F1): the stock count (CountPotions / PotionRestores) excludes food, so the need
            // could never be seen filled. Its buff kinds still count (the stock side reads those for every ALCH).
            for (int f = 0; f < kRestoreFamilies && !a_c.food; ++f) {
                if (a_c.restoreMag[static_cast<std::size_t>(f)] <= 0.0f) continue;
                const int have = a_inv.restore[static_cast<std::size_t>(f)], tgt = RestoreTarget(f, a_inv, a_t);
                const float s = NeedScore(have, tgt, a_t);
                if (s > need) { need = s; needAim = false; needWhy = std::string("restore ") + fam[f] + " " + std::to_string(have) + "/" + std::to_string(tgt); }
                if (s > 0.0f) needShort = std::max(needShort, tgt - have);
            }
            for (const auto& fx : a_c.fx) {
                const auto i = static_cast<std::size_t>(fx.kind);
                if (i >= kBuffKinds) continue;
                const BuffCarry bc = BuffCarryNeed(fx.kind, fx.av, aimRoom, a_inv, a_t);
                if (bc.score > need) { need = bc.score; needAim = bc.aim; needWhy = std::string(BuffName(fx.kind)) + " " + std::to_string(bc.have) + "/" + std::to_string(bc.target) + (bc.aim ? " (the type's loot aim)" : ""); }
                if (bc.score > 0.0f) needShort = std::max(needShort, bc.target - bc.have);
            }
            if (a_c.food) need *= a_t.foodScale;
        } else {
            int want = 0;
            need = PoisonCarryValue(a_c, a_inv, a_t, want);   // weapon users only; a drug or a non-weapon follower: 0 (sale gold only)
            if (need > 0.0f) { needShort = want; needWhy = "poison " + std::to_string(a_inv.poisons) + "/" + std::to_string(a_t.poisonTarget); }
        }
        const float sale = a_t.consumableSellRoad ? SaleScore(a_c.value, a_c.weight, room, a_t) : 0.0f;
        char buf[96];
        if (need >= sale) {
            v.score = need;
            v.buffAim = needAim;
            v.takeCount = std::min(a_count, needShort);
            v.why = (a_c.food ? "food need " : "need ") + (needWhy.empty() ? std::string("none") : needWhy);
        } else {
            v.score = sale;
            v.takeCount = a_count;
            std::snprintf(buf, sizeof buf, "%ssale %.0fg/%.1fw room=%.2f", a_c.poison ? "poison, " : (a_c.hostile ? "hostile, " : ""), static_cast<double>(a_c.value),
                          static_cast<double>(a_c.weight), static_cast<double>(room));
            v.why = buf;
        }
        v.take = v.score >= a_t.takeThreshold && v.takeCount > 0;
        return v;
    }

}
