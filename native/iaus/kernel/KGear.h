#pragma once
// native/iaus/kernel/KGear.h -- THE GEAR JUDGE: what a piece of armor, clothing or jewelry is worth to one wearer, and which pieces he puts on
// (EQ-2, Docs/research/2026-12/equipment-round-plan.md 1.2). Pure, in the KERNEL SUBSET: the DLL, the harness and the simulator compile this one text.
// Actor-generic: a wearer is WearerFacts, nothing here knows a follower. No caller in the game yet (EQ-5 reads the facts, EQ-6 switches the consumers).
//
//   PieceFacts   what a piece is        WearerFacts  who wears it        GearTuning  the ONE table (every number and every switch)
//   EffectWorth  one effect             PieceWorth   one piece           PickOutfit  one piece a slot, never two on one body part
//   WhyInvalid   may this table be used at all (the loader of gear.txt and the round's writer ask it)
//
// THE DEFAULT TABLE IS THE SHIPPED GAME, number for number: JewelryScore and ChooseJewelry, MageBestPerSlot, the rated slate and the order the
// declaration accepts pieces in (logistics/EquipAuthority.cpp), ArmorScoreOf (TradeBridge.h). tools/iaus_harness GearRows holds it against copies of them.
// What the host still decides, as today: which pieces are candidates at all (relics, quest pieces, blacklists, ArmorIsBetter's per biped bit loop),
// robes against armor (WearerFacts::wearsClothing) and the strict school key (bMageApparelStrictSchool, not expressed here).
//
// TO ADD AN EFFECT KIND: append it to EffectKind, give it a case in RuleOf (its row and what makes it matter) and a row in GearTuning.
// TO CHANGE A WEIGHT: GearTuning. TO CHANGE WHAT MAKES AN EFFECT USELESS TO HIM: Dead.
//
// WEARER FACTS ARE HIS VALUES WITHOUT THE PIECES HE WEARS (trap T6): base values plus perks, never the live pool a worn ring has already raised.
// Read live, the judge feeds on its own answer: a magicka ring raises the pool, the larger pool makes the cost ring look better, wearing that one
// lowers the pool again, and he swaps for ever (harness row "the reader's trap"). The kernel cannot see the mistake, so the reader must not make it.
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KPrune.h"   // Prune::ClampStd

#include <cstdint>
#include <type_traits>

namespace MFO::Iaus::Gear {

    // ── the piece ──
    enum PieceSlot : std::uint8_t { kHead = 0, kBody, kHands, kFeet, kRing, kAmulet, kShield, kSlots };   // the logical slots, as <World>.gear.json
    enum class ArmorType : std::uint8_t { Light = 0, Heavy, Clothing };                              // the engine's order

    // APPEND ONLY. The names are the `kind` strings of <World>.gear.json (tools/list_balance/compile_world.py AV_KIND, fortifies).
    enum class EffectKind : std::uint8_t {
        Other = 0,   // nothing here can say what it is worth: always 0
        Health, Stamina, Magicka,
        HealRate, StaminaRate, MagickaRate,               // points of the rate: percent of the pool a second
        HealRateMult, StaminaRateMult, MagickaRateMult,   // percent on the rate he has
        SchoolCost, SchoolPower,                          // percent, `skill` = the school's skill
        SkillFortify,                                     // `skill` = the skill (a school's skill too)
        ResistFire, ResistFrost, ResistShock, ResistMagic, ResistPoison, ResistDisease,
        ArmorRating, CarryWeight,
        kCount
    };

    // The 18 skills in the engine's order: index = the skill's actor value - kFirstSkillAv.
    inline constexpr int kFirstSkillAv = 6, kSkills = 18;
    enum Skill : std::uint8_t { kOneHanded = 0, kTwoHanded, kArchery, kBlock, kSmithing, kHeavyArmor, kLightArmor, kPickpocket, kLockpicking, kSneak, kAlchemy,
                                kSpeech, kAlteration, kConjuration, kDestruction, kIllusion, kRestoration, kEnchanting, kNoSkill = 255 };
    inline constexpr int kFirstSchool = kAlteration, kSchoolCount = 5;
    [[nodiscard]] MFO_HD constexpr bool IsSchool(int a_skill) { return a_skill >= kFirstSchool && a_skill < kFirstSchool + kSchoolCount; }
    [[nodiscard]] MFO_HD constexpr bool IsFightSkill(int a_skill) {
        return a_skill == kOneHanded || a_skill == kTwoHanded || a_skill == kArchery || a_skill == kBlock || a_skill == kHeavyArmor || a_skill == kLightArmor || a_skill == kSneak;
    }

    struct EffectFact {
        float        magnitude = 0.0f;   // a harmful (detrimental) effect keeps its kind and is NEGATIVE
        EffectKind   kind = EffectKind::Other;
        std::uint8_t skill = kNoSkill;   // SchoolCost, SchoolPower, SkillFortify
        std::uint8_t cond = 0;           // how many conditions the record puts on it (it may not work now); 0 = always on
    };

    // The most effects a piece can hold: the largest seen on the three lists read is 13, a socketed gem adds a few. One more is not cut off: the
    // piece is REFUSED (WhyRefused, Outfit::refused), so a list that needs more says so instead of losing a stat.
    inline constexpr int kMaxEffects = 32;

    struct PieceFacts {
        std::uint32_t id = 0;            // the form (the simulator: any stable number). Breaks ties, the higher wins
        std::uint32_t slots = 0;         // the biped slots it covers: no two pieces he wears may share one
        std::uint8_t  slot = kSlots;     // PieceSlot, the reader's choice
        ArmorType     type = ArmorType::Clothing;
        bool          gemHost = false;   // a gem can be put in it NOW: the piece takes one AND the game has sockets
        bool          worn = false;      // he wears this copy
        float         rating = 0.0f, weight = 0.0f;
        std::int32_t  value = 0;         // gold
        Kern::InlineVec<EffectFact, kMaxEffects> fx{};   // the enchantment of THIS copy, in its own order. Add by fx.Push
    };
    static_assert(std::is_trivially_copyable_v<PieceFacts>, "a kernel type is trivially copyable");

    // ── the wearer (values WITHOUT his worn pieces, see the head) ──
    inline constexpr std::uint32_t kAllSkills = (1u << kSkills) - 1u;
    struct WearerFacts {
        bool  caster = false;            // he casts: magicka and school effects count at all
        bool  wearsClothing = false;     // his body wears clothing, not rated armor (a mage). The host's gate, robes against armor is not judged here
        float skill[kSkills] = {};       // base skill / 100
        float heavyBias = 1.0f, lightBias = 1.0f;   // ArmorPref's two multipliers

        // Read only by a table with fromWearer = 1. BELOW 0 (the default) = NOT KNOWN: the effect keeps its flat weight, it is never scored as useless.
        // 0 IS 0. So is a full share or a full mask "not known" for the three facts that are shares and masks.
        float health = -1.0f, stamina = -1.0f, magicka = -1.0f;                  // his pools
        float healthBack = -1.0f, staminaBack = -1.0f, magickaBack = -1.0f;      // points he recovers a second in a fight, everything counted: pool x rate x the share below
        // The share of his recovery a fight leaves him (1 = all). THE ENGINE (1.6.1170, 0x6b1ee0): points a second = pool x rate / 100 x share x rate multiplier / 100.
        // A flat rate effect adds to the RATE, a percent effect to the MULTIPLIER: one whose race recovers nothing (Back 0) still gains from the flat one,
        // and only a share of 0 kills both. Magicka and stamina: fCombatMagickaRegenRateMult, fCombatStaminaRegenRateMult. Health: his ACTOR VALUE
        // CombatHealthRegenMult (134), and 1 for a race that recovers health in combat. The setting fCombatHealthRegenRateMult is read by nothing: do not use it.
        float healthFight = -1.0f, staminaFight = -1.0f, magickaFight = -1.0f;
        float spellPrice = -1.0f;                                                // the mean magicka price of the spells he uses, his perks included. 0 = they are free
        float schoolShare[kSchoolCount] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };      // the share of ALL HIS FIGHT ACTIONS (swings, shots and casts) that casts of the school (Alteration first), 0 = he does not cast it. A mage's add up to about 1, a fighter's with one heal to a few hundredths
        std::uint8_t  costPerks = 0x1f, powerPerks = 0x1f;                       // bit = school: he has a perk that READS the school's cost / power value. Without it the effect does nothing
        std::uint32_t usesSkill = kAllSkills;                                    // bit = skill: he uses it
        float armorPct = -1.0f;          // percent of a blow one point of rating stops under the list's settings (fArmorScalingFactor)
        float armorRoom = -1.0f;         // the armor (ArmorScore: rating x his bias) his WHOLE OUTFIT can still use before the list's ceiling (fMaxArmorRating), read without his worn pieces. Below 0 = not known, 0 = he is at it bare
    };

    // ── THE TABLE. The defaults are what ships. MFO_Tuning/gear.txt (EQ-5) and the round (EQ-4) name the rows `gear.<row>`; the range of a fitted row is beside it ──
    struct GearTuning {
        // one unit of each kind
        float unitHealth = 0.5f;          // 0..4, a point
        float unitStamina = 0.5f;         // 0..4. Its own row: a blocked hit costs stamina, so it is not another health
        float unitMagicka = 0.5f;         // 0..4
        float unitHealRate = 5.0f;        // 0..40
        float unitStaminaRate = 5.0f;     // 0..40
        float unitMagickaRate = 5.0f;     // 0..40
        float unitHealRateMult = 1.0f;    // 0..8, a percent
        float unitStaminaRateMult = 1.0f; // 0..8
        float unitMagickaRateMult = 1.0f; // 0..8
        float unitSchoolCost = 1.0f;      // 0..8, a percent
        float unitSchoolPower = 1.0f;     // 0..8
        float unitSkill = 1.0f;           // 0..8, a point of a skill he fights or casts with
        float unitOtherSkill = 0.0f;      // smithing, locks, speech ...: no fight reads them. Fixed 0
        float unitResistElement = 1.0f;   // 0..8, fire, frost, shock
        float unitResistMagic = 1.0f;     // 0..8
        float unitResistPoison = 0.3f;    // 0..4
        float unitResistDisease = 0.3f;   // no fight reads it. Fixed
        float unitArmorRating = 0.3f;     // 0..4, an enchantment's armor points
        float unitCarry = 0.3f;           // no fight reads it. Fixed
        // how an effect counts
        float castingLead = 1.0f;         // 0.25..8, how much more an effect that serves his casting (ServesCasting) counts for one who WEARS CLOTHING, against everything else. Fitted by the round. The owner's rule for a mage's clothes: most useful for his casting first
        float castNeedCap = 4.0f;         // 1..8, the most a high spell price or a small pool can raise what magicka is worth to him (CastNeed)
        float standingCap = 1.5f;         // a skill counts up to this many hundreds
        float harmful = 0.0f;             // the share of its weight a harmful effect is held against the piece at. 0 = ignored (ships), 1 = in full
        float conditioned = 1.0f;         // the share an effect with conditions counts at. 1 = as if it always worked (ships)
        float emptyHostScore = 0.05f;     // an unenchanted ring or amulet a gem fits in: worn when nothing better exists
        // the piece
        float armorWeight = 1.0f;         // 0.25..4, the armor term (rating x his bias) against the effects
        float weightPenalty = 0.0f;       // 0..2, per unit of weight. Fixed 0 unless the lab reads weight
        float swapMargin = 0.0f;          // set by rule: how much better another piece must be than the WORN one, as a share of the worn one's worth. Above 0 in any table with fromWearer = 1
        // the switches, 0 or 1
        float clothingByValue = 1.0f;     // 1 (ships) = the dearest piece: clothing is worth its gold, and a ring or amulet of one who wears clothing falls back to the dearest. 0 = by use
        float goldTie = 0.0f;             // 1 = of two pieces of exactly equal worth the dearer. Gold decides nothing else, so it can never outvote an effect
        float ratedEffects = 0.0f;        // 1 = a rated piece counts its effects too (and a rated ring its rating). 0 (ships) = the rating alone
        float fromWearer = 0.0f;          // 1 = pools, recovery, spell price, schools and perks decide what an effect does for him (RuleOf, Dead). 0 (ships) = flat
        float wholeOutfit = 0.0f;         // 1 = the outfit of the highest total worth. 0 (ships) = the best of each slot, body first, a piece whose body part is taken is dropped
        // MODEL: the wearer at which every computed relevance is 1, so a fitted unit stays comparable with the shipped one
        float refPool = 100.0f;           // points
        float refBack = 1.0f;             // points a second
        float refFight = 0.33f;           // the share of recovery a fight leaves (the unmodded game's magicka: 100 points x 3% x 0.33 = refBack)
        float refPrice = 50.0f;           // magicka a cast
        float refArmorPct = 0.12f;        // the unmodded game's fArmorScalingFactor
    };
    static_assert(std::is_trivially_copyable_v<GearTuning>, "the table is plain data");

    // MAY THIS TABLE BE USED? The loader of gear.txt (EQ-5) and the round's writer (EQ-4) refuse a table with a fault and say which. The judge itself does not
    // ask: the harness plants such tables on purpose.
    enum class TableFault : std::uint8_t { None = 0, NoMargin, BadReference };
    [[nodiscard]] MFO_HD inline TableFault WhyInvalid(const GearTuning& a_t) {
        if (!(a_t.swapMargin >= 0.0f)) return TableFault::NoMargin;
        if (!(a_t.fromWearer > 0.0f)) return a_t.fromWearer == 0.0f ? TableFault::None : TableFault::BadReference;
        if (!(a_t.swapMargin > 0.0f)) return TableFault::NoMargin;   // his numbers move a little from build to build: without a margin two near equal pieces change places every time
        return a_t.refPool > 0.0f && a_t.refBack > 0.0f && a_t.refFight > 0.0f && a_t.refPrice > 0.0f && a_t.refArmorPct > 0.0f && a_t.castNeedCap > 0.0f ? TableFault::None : TableFault::BadReference;
    }

    // ── one effect ──
    [[nodiscard]] MFO_HD inline float Relative(float a_v, float a_ref) { return a_v >= 0.0f && a_ref > 0.0f ? a_v / a_ref : 1.0f; }   // below 0 = not known = 1. 0 is 0

    // HOW BADLY HE NEEDS MAGICKA: the price of a cast against his pool, so on a list with steep prices, or with a small pool, magicka, its recovery and
    // cheaper spells all count for more (the owner, 2026-12-22). 1 = the reference wearer or nothing known. Free spells: 0. No pool at all: the cap.
    [[nodiscard]] MFO_HD inline float CastNeed(const WearerFacts& a_w, const GearTuning& a_t) {
        const float price = Relative(a_w.spellPrice, a_t.refPrice), pool = Relative(a_w.magicka, a_t.refPool);
        return price < a_t.castNeedCap * pool ? price / pool : price > 0.0f ? a_t.castNeedCap : 0.0f;
    }
    // The share of his fight actions that are casts.
    [[nodiscard]] MFO_HD inline float CastShare(const WearerFacts& a_w) {
        float sum = 0.0f; for (const float x : a_w.schoolShare) sum += x;
        return sum < 1.0f ? sum : 1.0f;
    }

    // An effect that serves his casting, for castingLead: the magicka kinds, a school's cost and power, a school's skill.
    [[nodiscard]] MFO_HD inline bool ServesCasting(const EffectFact& a_e) {
        const EffectKind k = a_e.kind;
        return k == EffectKind::Magicka || k == EffectKind::MagickaRate || k == EffectKind::MagickaRateMult || k == EffectKind::SchoolCost || k == EffectKind::SchoolPower || (k == EffectKind::SkillFortify && IsSchool(a_e.skill));
    }

    // EVERY KIND IS CLASSIFIED HERE AND NOWHERE ELSE: its row of the table and how much it matters to this wearer.
    struct EffectRule { float unit = 0.0f, relevance = 1.0f; };
    [[nodiscard]] MFO_HD inline EffectRule RuleOf(const EffectFact& a_e, const WearerFacts& a_w, const GearTuning& a_t) {
        const bool own = a_t.fromWearer > 0.0f;
        const float need = own ? CastNeed(a_w, a_t) : 1.0f, cast = own ? need * CastShare(a_w) : 1.0f;   // a point of magicka: his need, times how much of what he does is casting
        const auto standing = [&](int a_skill) { return Prune::ClampStd(a_w.skill[a_skill], 0.0f, a_t.standingCap); };
        const auto by = [&](float a_v, float a_ref) { return own ? Relative(a_v, a_ref) : 1.0f; };
        const int s = a_e.skill;
        switch (a_e.kind) {
        case EffectKind::Health:          return { a_t.unitHealth, 1.0f };
        case EffectKind::Stamina:         return { a_t.unitStamina, 1.0f };
        case EffectKind::Magicka:         return { a_t.unitMagicka, cast };
        case EffectKind::HealRate:        return { a_t.unitHealRate, by(a_w.health, a_t.refPool) * by(a_w.healthFight, a_t.refFight) };
        case EffectKind::StaminaRate:     return { a_t.unitStaminaRate, by(a_w.stamina, a_t.refPool) * by(a_w.staminaFight, a_t.refFight) };
        case EffectKind::MagickaRate:     return { a_t.unitMagickaRate, by(a_w.magicka, a_t.refPool) * by(a_w.magickaFight, a_t.refFight) * cast };
        case EffectKind::HealRateMult:    return { a_t.unitHealRateMult, by(a_w.healthBack, a_t.refBack) };
        case EffectKind::StaminaRateMult: return { a_t.unitStaminaRateMult, by(a_w.staminaBack, a_t.refBack) };
        case EffectKind::MagickaRateMult: return { a_t.unitMagickaRateMult, by(a_w.magickaBack, a_t.refBack) * cast };
        // flat: his standing in the school. Computed, cost: the magicka it saves out of his pool, by his need, times the share of his actions it reaches (its own school, not all his casting).
        // Power: that share alone. A stronger spell saves no magicka
        case EffectKind::SchoolCost:      return { a_t.unitSchoolCost, own ? a_w.schoolShare[s - kFirstSchool] * by(a_w.magicka, a_t.refPool) * need : standing(s) };
        case EffectKind::SchoolPower:     return { a_t.unitSchoolPower, own ? a_w.schoolShare[s - kFirstSchool] : standing(s) };
        case EffectKind::SkillFortify:    return { IsFightSkill(s) || IsSchool(s) ? a_t.unitSkill : a_t.unitOtherSkill, standing(s) };
        case EffectKind::ResistFire: case EffectKind::ResistFrost: case EffectKind::ResistShock: return { a_t.unitResistElement, 1.0f };
        case EffectKind::ResistMagic:     return { a_t.unitResistMagic, 1.0f };
        case EffectKind::ResistPoison:    return { a_t.unitResistPoison, 1.0f };
        case EffectKind::ResistDisease:   return { a_t.unitResistDisease, 1.0f };
        case EffectKind::ArmorRating:     return { a_t.unitArmorRating, by(a_w.armorPct, a_t.refArmorPct) };
        case EffectKind::CarryWeight:     return { a_t.unitCarry, 1.0f };
        case EffectKind::Other: case EffectKind::kCount: break;
        }
        return {};
    }

    [[nodiscard]] MFO_HD inline bool NeedsSkill(EffectKind a_k) { return a_k == EffectKind::SchoolCost || a_k == EffectKind::SchoolPower || a_k == EffectKind::SkillFortify; }

    // THE DEAD MASK: the effect does nothing for THIS wearer. The first line ships, the rest needs fromWearer = 1 (the shipped judge pays a school cost
    // ring whether or not a perk reads it).
    [[nodiscard]] MFO_HD inline bool Dead(const EffectFact& a_e, const WearerFacts& a_w, const GearTuning& a_t) {
        const EffectKind k = a_e.kind; const bool school = NeedsSkill(k) && IsSchool(a_e.skill);
        if (!a_w.caster && (school || k == EffectKind::Magicka || k == EffectKind::MagickaRate || k == EffectKind::MagickaRateMult)) return true;
        if (!(a_t.fromWearer > 0.0f)) return false;
        if (school && !(a_w.schoolShare[a_e.skill - kFirstSchool] > 0.0f)) return true;
        if (k == EffectKind::SchoolCost) return !((a_w.costPerks >> (a_e.skill - kFirstSchool)) & 1u);
        if (k == EffectKind::SchoolPower) return !((a_w.powerPerks >> (a_e.skill - kFirstSchool)) & 1u);
        return k == EffectKind::SkillFortify && !((a_w.usesSkill >> a_e.skill) & 1u);
    }

    // a_e must be sound (WhyRefused checks a whole piece).
    [[nodiscard]] MFO_HD inline float EffectWorth(const EffectFact& a_e, const WearerFacts& a_w, const GearTuning& a_t) {
        if (Dead(a_e, a_w, a_t)) return 0.0f;
        if (!(a_e.magnitude > 0.0f) && !(a_t.harmful > 0.0f)) return 0.0f;
        const EffectRule r = RuleOf(a_e, a_w, a_t);
        float v = a_e.magnitude * r.unit * r.relevance;
        // By wearsClothing, not by caster: caster is true of anybody who has a spell, so a fighter with one heal would dress for it. One who wears clothing has chosen
        // casting over armor, and one who wears it without casting gets nothing here (Dead has answered already).
        if (a_w.wearsClothing && ServesCasting(a_e)) v *= a_t.castingLead;
        if (a_e.magnitude < 0.0f) v *= a_t.harmful;
        return a_e.cond ? v * a_t.conditioned : v;
    }

    // ── one piece ──
    // A piece the facts of which cannot be judged. Never cut down to what fits, never quietly worth 0: PieceWorth answers "keep it, no worth",
    // PickOutfit leaves it out and counts it, and the host logs the reason.
    enum class Refusal : std::uint8_t { None = 0, TooManyEffects, BadSlot, BadEffect, BadNumber, TooManyShapes };
    [[nodiscard]] MFO_HD inline Refusal WhyRefused(const PieceFacts& a_p) {
        if (a_p.fx.overflow) return Refusal::TooManyEffects;
        if (a_p.slot >= kSlots || !a_p.slots) return Refusal::BadSlot;   // no biped slot = a reader that forgot it: nothing could keep a second piece off that part
        if (!K::IsFinite(a_p.rating) || !K::IsFinite(a_p.weight)) return Refusal::BadNumber;
        for (const EffectFact& e : a_p.fx) {
            if (e.kind >= EffectKind::kCount || (NeedsSkill(e.kind) && e.skill >= kSkills)) return Refusal::BadEffect;
            if ((e.kind == EffectKind::SchoolCost || e.kind == EffectKind::SchoolPower) && !IsSchool(e.skill)) return Refusal::BadEffect;
            if (!K::IsFinite(e.magnitude)) return Refusal::BadNumber;
        }
        return Refusal::None;
    }

    // TradeBridge::ArmorScoreOf's arithmetic: rating x his multiplier for the type; clothing with a rating is its rating.
    [[nodiscard]] MFO_HD inline float ArmorScore(float a_rating, ArmorType a_type, float a_heavyBias, float a_lightBias) {
        if (a_rating <= 0.0f) return 0.0f;
        return a_type == ArmorType::Heavy ? a_rating * a_heavyBias : a_type == ArmorType::Light ? a_rating * a_lightBias : a_rating;
    }

    [[nodiscard]] MFO_HD inline bool IsJewelry(const PieceFacts& a_p) { return a_p.slot == kRing || a_p.slot == kAmulet; }
    [[nodiscard]] MFO_HD inline bool IsClothing(const PieceFacts& a_p) { return a_p.slot <= kFeet && !(a_p.rating > 0.0f); }   // head, body, hands, feet without a rating

    [[nodiscard]] MFO_HD inline std::int32_t Gold(const PieceFacts& a_p) { return a_p.value > 0 ? a_p.value : 0; }   // a price below 0 is none, as shipped

    // The sum of his effects, in the piece's own order (the shipped sum). Under goldTie the smallest first, so two pieces with the same effects
    // written in another order are EXACTLY equal and gold can break the tie.
    [[nodiscard]] MFO_HD inline float EffectSum(const PieceFacts& a_p, const WearerFacts& a_w, const GearTuning& a_t) {
        float total = 0.0f;
        if (!(a_t.goldTie > 0.0f)) {
            for (const EffectFact& e : a_p.fx) total += EffectWorth(e, a_w, a_t);
            return total;
        }
        float v[kMaxEffects]; int n = 0;
        for (const EffectFact& e : a_p.fx) {
            const float x = EffectWorth(e, a_w, a_t); int i = n++;
            for (; i > 0 && x < v[i - 1]; --i) v[i] = v[i - 1];
            v[i] = x;
        }
        for (int i = 0; i < n; ++i) total += v[i];
        return total;
    }

    // The two halves of a sound piece's worth. Apart, because the list's ceiling caps the armor of the whole outfit and the rest of no piece.
    struct WorthHalves { float armor = 0.0f, rest = 0.0f; };
    // What one point of ArmorScore is worth to him.
    [[nodiscard]] MFO_HD inline float ArmorUnit(const WearerFacts& a_w, const GearTuning& a_t) {
        return a_t.fromWearer > 0.0f ? a_t.armorWeight * Relative(a_w.armorPct, a_t.refArmorPct) : a_t.armorWeight;
    }
    [[nodiscard]] MFO_HD inline bool HasRoom(const WearerFacts& a_w, const GearTuning& a_t) { return a_t.fromWearer > 0.0f && a_w.armorRoom >= 0.0f; }   // the ceiling is known and counts
    [[nodiscard]] MFO_HD inline WorthHalves HalvesOf(const PieceFacts& a_p, const WearerFacts& a_w, const GearTuning& a_t) {
        if (IsClothing(a_p) && a_t.clothingByValue > 0.0f) return { 0.0f, static_cast<float>(Gold(a_p)) };   // the dearest-piece rule: its gold and nothing else
        const bool both = a_t.ratedEffects > 0.0f, jewelry = IsJewelry(a_p);
        WorthHalves w;
        if (!jewelry || both) w.armor = ArmorScore(a_p.rating, a_p.type, a_w.heavyBias, a_w.lightBias) * ArmorUnit(a_w, a_t);
        if (jewelry || both || IsClothing(a_p)) w.rest = jewelry && a_p.fx.empty() ? (a_p.gemHost ? a_t.emptyHostScore : 0.0f) : EffectSum(a_p, a_w, a_t);
        w.rest -= a_t.weightPenalty * a_p.weight;
        return w;
    }

    // WHAT A PIECE IS WORTH, OR THAT NOBODY CAN SAY. A refused piece has no worth: a seller, a buyer or a loot rule that compared one would act on a made-up
    // number, so the answer is not a float. Ask Keep() first: true = he keeps the piece if he has it, and neither sells it nor goes after another one like it.
    struct PieceVerdict {
        float   worth = 0.0f;            // of one piece on its own (its armor up to the ceiling). Meaningless while Keep()
        Refusal why = Refusal::None;
        [[nodiscard]] MFO_HD constexpr bool Keep() const { return why != Refusal::None; }
    };
    [[nodiscard]] MFO_HD inline PieceVerdict PieceWorth(const PieceFacts& a_p, const WearerFacts& a_w, const GearTuning& a_t) {
        if (const Refusal r = WhyRefused(a_p); r != Refusal::None) return { 0.0f, r };
        const WorthHalves w = HalvesOf(a_p, a_w, a_t);
        if (!HasRoom(a_w, a_t)) return { w.armor + w.rest, Refusal::None };
        const float most = a_w.armorRoom * ArmorUnit(a_w, a_t);
        return { (w.armor < most ? w.armor : most) + w.rest, Refusal::None };
    }

    // ── the outfit ──
    // THE RULE FOR A PIECE THAT COVERS SEVERAL PARTS (a hooded robe): no two chosen pieces share a biped slot, and two head pieces are one part
    // even on different biped slots (hair and circlet), as the declaration has it. Then
    //   wholeOutfit = 1: the set of the highest TOTAL worth wins, so the hooded robe is worn exactly when it is worth more than the best robe and
    //                    hood he could wear instead (and a robe that beats every other still leaves the hood he can add).
    //   wholeOutfit = 0 (ships): the best piece of each slot on its own, taken body, head, hands, feet, ring, amulet, shield; one that shares a part with
    //                    a taken piece is dropped and its slot stays empty.
    // THE ARMOR CEILING (WearerFacts::armorRoom, when known) caps the armor of the pieces TOGETHER: wholeOutfit 1 weighs every set with its sum cut off
    // there, wholeOutfit 0 gives each slot the room the slots before it left. At the ceiling a piece is worth its effects only, and still fills a bare slot.
    // A REFUSED piece is never picked, worn or not. The host keeps it (PieceVerdict::Keep) and leaves a worn one on.
    // Of equal pieces: the dearer (goldTie), the worn one, the higher id, the first. Under the dearest-piece rule worn does not count (it ships so).
    inline constexpr std::uint32_t kHeadParts = 0x1u | 0x2u | 0x1000u;   // head, hair, circlet (Logistics IsHeadSlotMask)
    [[nodiscard]] MFO_HD constexpr std::uint32_t PartsOf(std::uint32_t a_slots) { return a_slots & kHeadParts ? a_slots | kHeadParts : a_slots; }

    inline constexpr int kMaxShapes = 32;   // different slot masks among the candidates of ONE slot (the lists read have at most 13). More: no outfit, refused loudly
    struct Outfit {
        int     pick[kSlots] = { -1, -1, -1, -1, -1, -1, -1 };   // index into the candidates, -1 = none
        int     refused = 0;                                     // candidates that could not be judged...
        int     firstRefused = -1;                               // ...the first of them (or, with TooManyShapes, the candidate that was one too many)...
        Refusal why = Refusal::None;                             // ...and its reason. TooManyShapes = NO outfit was chosen: keep what he wears
    };

    namespace detail {
        struct Option {
            double        worth = 0.0;     // PieceWorth, plus the worn piece's bonus. Under a known ceiling: the same without its armor...
            double        armor = 0.0;     // ...which is here (else 0)
            std::int64_t  gold = 0;        // the tie breaker, 0 where gold does not count
            std::int32_t  filled = 0;      // 2 a piece, 1 more for the worn one: a bare slot is filled, and he keeps what he wears
            std::uint32_t id = 0, parts = 0;
            bool          worn = false;    // of two copies of one form the worn one
            int           index = -1;
        };
        // The sum of an outfit so far, compared as the pieces are. a_room = the most its armor may count for.
        struct Total { double worth = 0.0, armor = 0.0; std::int64_t gold = 0; std::int32_t filled = 0; };
        [[nodiscard]] MFO_HD inline double ValueOf(const Total& a, double a_room) { return a.worth + (a.armor < a_room ? a.armor : a_room); }
        [[nodiscard]] MFO_HD inline Total Plus(const Total& a, const Total& b) { return { a.worth + b.worth, a.armor + b.armor, a.gold + b.gold, a.filled + b.filled }; }
        [[nodiscard]] MFO_HD inline Total TotalOf(const Option& a_o) { return { a_o.worth, a_o.armor, a_o.gold, a_o.filled }; }
        [[nodiscard]] MFO_HD inline bool Beats(const Total& a, const Total& b, double a_room) {
            const double x = ValueOf(a, a_room), y = ValueOf(b, a_room);
            if (x != y) return x > y;
            return a.gold != b.gold ? a.gold > b.gold : a.filled > b.filled;
        }
        // A total order, so the answer does not depend on the order of the candidates (but for two copies of one form, where the first wins).
        [[nodiscard]] MFO_HD inline bool Better(const Option& a, const Option& b, double a_room) {
            const Total x = TotalOf(a), y = TotalOf(b);
            if (Beats(x, y, a_room) || Beats(y, x, a_room)) return Beats(x, y, a_room);
            if (a.id != b.id) return a.id > b.id;
            return a.worn != b.worn ? a.worn : a.index < b.index;
        }

        // Is a the better one of the slot WHATEVER THE OTHER SLOTS HOLD? Without armor (no ceiling) the better one always is. Under a ceiling the others may have used
        // up any part of the room, so it must be no worse both with all of its armor and with none: then it is no worse at every cut between.
        [[nodiscard]] MFO_HD inline bool Always(const Option& a, const Option& b, double a_room) {
            if (a.armor == b.armor) return Better(a, b, a_room);
            const double x = a.worth + a.armor, y = b.worth + b.armor;
            if (a.worth < b.worth || x < y) return false;
            if (a.worth > b.worth && x > y) return true;
            Option p = a, q = b; p.worth = q.worth = p.armor = q.armor = 0.0; return Better(p, q, a_room);   // equal at one end: the tie breakers must agree too
        }

        // One slot's options for the total: only a piece no other always beats with no more parts, the best first. False = more than kMaxShapes.
        using Options = Kern::InlineVec<Option, kMaxShapes>;
        [[nodiscard]] MFO_HD inline bool Offer(Options& a_list, const Option& a_o, double a_room) {
            int n = 0;
            for (const Option& x : a_list) if (!(x.parts & ~a_o.parts) && Always(x, a_o, a_room)) return true;
            for (int i = 0; i < a_list.size(); ++i) if ((a_o.parts & ~a_list[i].parts) || !Always(a_o, a_list[i], a_room)) a_list[n++] = a_list[i];
            a_list.count = n;
            if (!a_list.Push(a_o)) return false;
            for (int i = n; i > 0 && Better(a_list[i], a_list[i - 1], a_room); --i) { const Option t = a_list[i]; a_list[i] = a_list[i - 1]; a_list[i - 1] = t; }
            return true;
        }

        // The best total over one option (or none) a slot with no part shared. Exact: a branch is left only when the best the open slots could add,
        // shared parts ignored, does not beat the set already found. Under a ceiling that best is the smaller of two: every open slot at its best with all of
        // its armor counted, or every open slot at its best without any and the whole room full.
        MFO_HD inline void BestTotal(const Options (&a_slot)[kSlots], double a_room, Outfit& a_out) {
            struct Open { double all = 0.0, bare = 0.0; std::int64_t gold = 0; std::int32_t filled = 0; };
            Open open[kSlots + 1]; bool armor = false;
            Total have[kSlots + 1], best; std::uint32_t taken[kSlots + 1] = {}; int next[kSlots + 1] = {}, now[kSlots]; bool found = false;
            for (int s = kSlots - 1; s >= 0; --s) {
                open[s] = open[s + 1]; if (a_slot[s].empty()) continue;
                const Option& first = a_slot[s][0]; Open m{ first.worth + first.armor, first.worth, first.gold, first.filled };
                for (const Option& o : a_slot[s]) {
                    if (o.armor != 0.0) armor = true;
                    if (o.worth + o.armor > m.all) m.all = o.worth + o.armor;
                    if (o.worth > m.bare) m.bare = o.worth;
                }
                // Without armor the first option is the best and its gold is the tie to beat. With it another may tie, so the bound takes the most of each.
                if (armor) { for (const Option& o : a_slot[s]) { if (o.gold > m.gold) m.gold = o.gold; if (o.filled > m.filled) m.filled = o.filled; } if (m.all < 0.0) m.all = 0.0; if (m.bare < 0.0) m.bare = 0.0; }
                open[s] = { m.all + open[s + 1].all, m.bare + open[s + 1].bare, m.gold + open[s + 1].gold, m.filled + open[s + 1].filled };
            }
            const auto hope = [&](const Total& a_have, const Open& a_open) {   // the most a set that starts with a_have can still reach, as a set without armor
                const double all = a_have.worth + a_have.armor + a_open.all, full = a_have.worth + a_open.bare + a_room;
                return Total{ all < full ? all : full, 0.0, a_have.gold + a_open.gold, a_have.filled + a_open.filled };
            };
            for (int d = 0; d >= 0;) {
                if (d == kSlots) {
                    if (!found || Beats(have[d], best, a_room)) { found = true; best = have[d]; for (int s = 0; s < kSlots; ++s) a_out.pick[s] = now[s]; }
                    --d; continue;
                }
                const Options& list = a_slot[d]; const int i = next[d]++;
                if (i > list.size()) { --d; continue; }
                const bool none = i == list.size();
                const Total with = none ? have[d] : Plus(have[d], TotalOf(list[i]));
                if (found && !Beats(hope(with, open[d + 1]), { ValueOf(best, a_room), 0.0, best.gold, best.filled }, a_room)) {
                    if (!armor) --d;   // the best first: no later option of this slot can either. Under a ceiling a later one can
                    continue;
                }
                if (!none && (list[i].parts & taken[d])) continue;
                now[d] = none ? -1 : list[i].index; have[d + 1] = with; taken[d + 1] = taken[d] | (none ? 0u : list[i].parts); next[d + 1] = 0; ++d;
            }
        }
    }

    // May this wearer wear this piece in the judge's eyes: one who wears clothing takes no rated piece, one who wears armor no unrated one (shipped;
    // whether robes or armor suit him is the host's gate). The shield is a rated piece for either: offering one is the host's choice.
    [[nodiscard]] MFO_HD inline bool Eligible(const PieceFacts& a_p, const WearerFacts& a_w) {
        if (a_p.slot == kShield) return a_p.rating > 0.0f;
        if (a_w.wearsClothing) return !(a_p.rating > 0.0f);
        return IsJewelry(a_p) || a_p.rating > 0.0f;
    }

    // The outfit out of everything he could wear (what he wears now included, PieceFacts::worn). A piece worth 0 or less is left off, except that one
    // who wears clothing fills a bare slot with a plain piece.
    [[nodiscard]] MFO_HD inline Outfit PickOutfit(Kern::KSpan<const PieceFacts> a_c, const WearerFacts& a_w, const GearTuning& a_t) {
        using namespace detail;
        Outfit out;
        const bool dearest = a_t.clothingByValue > 0.0f && a_w.wearsClothing, gold = a_t.goldTie > 0.0f, whole = a_t.wholeOutfit > 0.0f, roomKnown = HasRoom(a_w, a_t);
        const double room = roomKnown ? static_cast<double>(a_w.armorRoom) * static_cast<double>(ArmorUnit(a_w, a_t)) : 0.0;
        // the worth of what he wears, a slot (the bonus below is a share of it)
        bool has[kSlots] = {}; float held[kSlots] = {};
        for (const PieceFacts& p : a_c) {
            if (!p.worn || !Eligible(p, a_w)) continue;
            const PieceVerdict v = PieceWorth(p, a_w, a_t); if (v.Keep()) continue;
            if (!has[p.slot] || v.worth > held[p.slot]) { has[p.slot] = true; held[p.slot] = v.worth; }
        }
        // One sound, eligible candidate as an option, its worth on its own in a_worth.
        const auto option = [&](int a_i, float& a_worth) {
            const PieceFacts& p = a_c[a_i]; const bool byGold = dearest && IsClothing(p);
            Option o; o.id = p.id; o.parts = PartsOf(p.slots); o.worn = p.worn; o.index = a_i;
            const float w = a_worth = PieceWorth(p, a_w, a_t).worth;
            // THE WORN PIECE'S BONUS (swapMargin). A piece of exactly its worth gets it too, so gold still decides a true tie.
            const double bonus = has[p.slot] && w == held[p.slot] ? static_cast<double>(a_t.swapMargin) * static_cast<double>(K::Abs(w)) : 0.0;
            if (roomKnown) { const WorthHalves h = HalvesOf(p, a_w, a_t); o.worth = static_cast<double>(h.rest) + bonus; o.armor = static_cast<double>(h.armor); }
            else o.worth = static_cast<double>(w) + bonus;
            o.gold = gold || byGold ? Gold(p) : 0;
            o.filled = p.worn && !byGold ? 3 : 2;
            return o;
        };
        Options list[kSlots]; Option best[kSlots], dear[kSlots]; double dearUse[kSlots] = {};
        for (int i = 0; i < a_c.size(); ++i) {
            const PieceFacts& p = a_c[i];
            if (const Refusal r = WhyRefused(p); r != Refusal::None) { if (!out.refused++) { out.firstRefused = i; out.why = r; } continue; }
            if (!Eligible(p, a_w)) continue;
            const bool fallback = dearest && IsJewelry(p);
            float w = 0.0f; const Option o = option(i, w);
            if (fallback) {   // the dearest: by gold, then the id
                Option d = o; d.worth = static_cast<double>(Gold(p)); d.armor = 0.0; d.gold = 0; d.filled = 0;
                if (dear[p.slot].index < 0 || Better(d, dear[p.slot], room)) { dear[p.slot] = d; dearUse[p.slot] = o.worth; }
            }
            if (!(w > 0.0f) && !(w == 0.0f && (o.armor > 0.0 || (a_w.wearsClothing && !fallback)))) continue;   // armor beyond the ceiling still fills a bare slot
            if (!whole || fallback) { if (best[p.slot].index < 0 || Better(o, best[p.slot], room)) best[p.slot] = o; }
            else if (!Offer(list[p.slot], o, room)) { out.why = Refusal::TooManyShapes; out.firstRefused = i; return out; }
        }
        // The dearest ring and amulet of one who wears clothing stand unless another is of strictly more use (ChooseJewelry's mage half).
        for (int s = kRing; s <= kAmulet; ++s) {
            if (dear[s].index < 0) continue;
            if (best[s].index < 0 || !(best[s].worth > dearUse[s])) { best[s] = dear[s]; best[s].worth = dearUse[s]; }
            if (whole && !Offer(list[s], best[s], room)) { out.why = Refusal::TooManyShapes; out.firstRefused = best[s].index; return out; }
        }
        if (whole) { BestTotal(list, room, out); return out; }
        constexpr int kOrder[kSlots] = { kBody, kHead, kHands, kFeet, kRing, kAmulet, kShield };
        std::uint32_t taken = 0; double left = room;
        for (const int s : kOrder) {
            if (roomKnown && left < room && best[s].index >= 0) {   // the slots before it used some of the room: the best of this slot in what is left
                best[s] = Option{};
                for (int i = 0; i < a_c.size(); ++i) {
                    if (a_c[i].slot != s || WhyRefused(a_c[i]) != Refusal::None || !Eligible(a_c[i], a_w)) continue;
                    float w = 0.0f; const Option o = option(i, w);
                    const double x = ValueOf(TotalOf(o), left);
                    if ((x > 0.0 || (x == 0.0 && o.armor > 0.0)) && (best[s].index < 0 || Better(o, best[s], left))) best[s] = o;
                }
            }
            if (best[s].index < 0 || (best[s].parts & taken)) continue;
            taken |= best[s].parts; out.pick[s] = best[s].index;
            left = left > best[s].armor ? left - best[s].armor : 0.0;
        }
        return out;
    }

}
