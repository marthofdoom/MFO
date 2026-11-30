#pragma once
// iaus/Snapshot.h -- ONE FOLLOWER'S FIGHT AS PLAIN DATA (card I4). The idea of IAUS for MFO is LandingCrew's.
//
// Candidate generation is two layers:
//   1. GATHER (iaus/Candidates.cpp, engine side): the worker's reads plus the SpellBook main-thread mirror fill a
//      Snapshot. Thin: it reads, it never decides.
//   2. GENERATE (iaus/Generate.cpp, PURE): Generate(snapshot, classGate, tuning) -> the candidates.
// Everything in this header is standard types only (a FormID is a std::uint32_t), so the off-line harness and the
// planned combat SIMULATOR (its own card: randomised fight state fed to IAUS tick by tick) build a Snapshot by
// hand and run the very code the game runs. Nothing here may ever include an RE:: header.
//
// CONVENTIONS: pools are ABSOLUTE with their maximum (hp / hpMax ...). A maximum of 0 means the actor could not be
// read (unloaded): the generator skips that actor, it never divides by it. Distances and positions are world
// units. A missing or unknown value keeps its default, which is always the neutral one.
#include "iaus/Core.h"
#include "iaus/PotionBuff.h"
#include "iaus/Prune.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace MFO::Iaus {

    // ── The SpellBook mirror's content (iaus/SpellBook.h measures it on the main thread) ──────────────────
    enum class SpellSource : std::uint8_t { Spell = 0, Scroll, Staff };

        // ONE EFFECT'S IDENTITY FOR THE ENGINE'S "REPLACES" RULES (fix/iaus-claim-thrash, marth 2026-11-13: "no spell that replaced an active buff is valid").
    // The engine's own two rules, nothing authored: (a) an effect with the same base MGEF as a live one replaces it; (b) an MGEF flagged
    // kDispelWithKeywords dispels a live effect whose MGEF shares a keyword with it. Plain ids, so this header stays RE-free.
    struct FxKey {
        std::uint32_t              mgef = 0;
        bool                       dispelByKeyword = false;   // EffectSettingData::Flag::kDispelWithKeywords
        std::vector<std::uint32_t> keywords;                  // the MGEF's own keyword forms
    };
    // True when the effect `a_ask` would replace the live effect `a_live` (rule a, or rule b); a_byKeyword reports which fired.
    inline bool FxReplaces(const FxKey& a_ask, const FxKey& a_live, bool& a_byKeyword) {
        a_byKeyword = false;
        if (a_ask.mgef != 0 && a_ask.mgef == a_live.mgef) return true;
        if (!a_ask.dispelByKeyword) return false;
        for (const auto k : a_ask.keywords)
            if (std::find(a_live.keywords.begin(), a_live.keywords.end(), k) != a_live.keywords.end()) { a_byKeyword = true; return true; }
        return false;
    }

    // True when EVERY effect in a_ask would merely replace a live effect of a_live (an empty side is never "replaced").
    inline bool FxAllReplaced(const std::vector<FxKey>& a_ask, const std::vector<FxKey>& a_live) {
        if (a_ask.empty() || a_live.empty()) return false;
        for (const auto& a : a_ask) {
            bool any = false, kw = false;
            for (const auto& l : a_live) if (FxReplaces(a, l, kw)) { any = true; break; }
            if (!any) return false;
        }
        return true;
    }

struct SpellEntry {
        std::uint32_t form = 0;                 // spell / scroll FormID; for a staff the WEAPON's FormID
        SpellSource   source = SpellSource::Spell;
        Prune::Nature nature = Prune::Nature::Unknown;
        Prune::Drop   drop = Prune::Drop::Keep; // why it is never a candidate (P1 + the "never generated" list)
        RoleTag       role = RoleTag::None;
        std::int8_t   school = -1;              // magic school of the costliest effect, School identity (iaus/Core.h); -1 = none
        int           resistAv = -1;            // actor value of the costliest hostile effect's resist; -1 none
        float         cost = 0.0f;              // magicka cost for THIS caster (0 for scrolls and staves)
        float         reach = 0.0f;             // aimed reach in units; 0 = no cap of its own
        float         areaUnits = 0.0f;         // max effect area in units; 0 = single target. What the GUARD (AreaCensus) reads: the widest of the spell's areas
        float         blastFoeUnits = 0.0f;     // M4, a Self blast only: the HOSTILE effect's own radius (where the harm lands), <= areaUnits; 0 = areaUnits (Prune::SelfBlastRadii)
        bool          leavesHazard = false;     // M4 F7: a Self blast whose hostile effect drops an impact hazard (it lives on: guarded for bystanders with kAreaGuard.wallMargin)
        // Where a Self blast REACHES a foe (the foe-inside gate, foes in area, the range it is fought at): the narrow radius. Anything else: areaUnits.
        [[nodiscard]] float FoeUnits() const { return selfDelivery && blastFoeUnits > 0.0f ? blastFoeUnits : areaUnits; }
        bool          selfDelivery = false;
        bool          targetActor = false;      // Delivery::kTargetActor (batch I H4: a lock-on spell; aimed otherwise when not touch / self)
        bool          touch = false;            // reach = the melee reach
        bool          twoHanded = false;
        bool          concentration = false;
        bool          undeadOnly = false;       // a TurnUndead-archetype effect: undead foes only
        bool          meleeBuff = false;        // armor / cloak type: values a recipient in melee
        bool          silent = false;           // G2: the engine's own cast-sound entry point (55) leaves his cast of THIS spell soundless
                                                // (Fills::CastsSilently; false = loud or not measurable, which is today's behaviour)
        // The class-allowed bits AS THE BOOK MEASURED THEM (log / board). Generate reads the live ClassGate.
        bool          onClass = true;           // class_fit (ruling Q34): his current class casts spells
        bool          fromMastered = false;     // class_fit: a class he has MASTERED casts spells
        bool          liveSummon = false;       // Summon: he already commands a live summon from this spell
        std::int32_t  count = 1;                // scrolls / staves carried
        float         charge = 0.0f;            // staff: current charge
        bool          charged = true;           // staff: at least one cast left
        std::vector<std::uint32_t> activeOn;    // Buff / Ward: party members this spell's effect is live on
        std::vector<FxKey> lingerFx;            // Offense / Control: the hostile effects that LINGER on a foe (duration > 0), only when the spell has no instant
                                                // hostile effect and is not a concentration stream; empty = never pruned as "already on him". All must be replaced
        std::vector<FxKey> fx;                  // Buff / Ward: one per beneficial effect, read off its MGEF (fix/iaus-claim-thrash, marth 2026-11-13)
        bool          allyRoad = false;         // Buff / Heal, Self delivery: a proxy road serves it at an ally NOW (1dfcuabd309): Harbinger's
                                                // delivery-flip proxy on the claim road, or MFO's ConcProxy for a concentration spell
                                                // (Actuation::BuffServedAtAlly / HealServedAtAlly, filled by iaus/Candidates.cpp each lap,
                                                // never by the book). false = himself only
        // S4 (iaus/Light.h): a LIGHT effect on its recipient (archetype kLight, 12), and how far it shines. false until the book reads it (G6): no light fact applies.
        bool          light = false;
        float         lightRadius = 0.0f;
        std::vector<std::uint32_t> allyRoadOn;  // the recipients a proxy road serves NOW, when the filler asks each (G6). allyRoad above = the old filler's one answer for all
        [[nodiscard]] bool AllyRoadTo(std::uint32_t a_id) const { return allyRoad || std::find(allyRoadOn.begin(), allyRoadOn.end(), a_id) != allyRoadOn.end(); }
        // Estimates (iaus/Estimate.h): one cast on an unresisting target, after his perks. 0 = not measured.
        float         damage = 0.0f;            // health damage (a damage-over-time effect counted for its duration)
        float         heal = 0.0f;              // healing
        float         controlSec = 0.0f;        // Control: seconds its effect holds the target (the control effect's duration)
        // MFO-B684: the three estimates above were MEASURED for this entry (the engine fill ran, iaus/Fills.h). false =
        // the zeros mean "not known" and no damage consideration applies to this spell. true = a 0 is a real 0 (a spell
        // that does no health damage scores 0 against his best measured one).
        bool          measured = false;
        // fix/spell-worth C5: the LOWEST level cap of the spell's level-capped effects (Calm / Frenzy / Demoralize / Rally / Turn Undead / Reanimate:
        // cast/WillWork.cpp's own reader, perks included), judged at generation against each foe's level. 0 = no capped effect (or not read).
        float         levelCap = 0.0f;
        // fix/spell-worth C3: a poison-TYPE spell (SPIT spellType kPoison). The engine's resist rule reads the foe's kPoisonResist for it where every
        // other spell reads kResistMagic (iaus-i8-damage-research.md 2.3), so Estimate::SpellOn must too.
        bool          poisonType = false;
        // S11b (iaus/SpellWorth.h): the inputs the spell-worth reader needs beside the three estimates above. FORM DATA only (Fills.cpp ReadSpellForm for
        // every nature, MeasureSpell for the DoT split). < 0 = NOT READ: the matching term of Estimate::SpellWorthOn does not apply (never a made-up number).
        float         chargeSec = -1.0f;        // SPIT charge time (fire-and-forget; a concentration spell holds, it does not charge)
        float         dotPerSec = -1.0f;        // health damage over time, per second (every damage effect with a duration, magnitude after his perks)
        float         dotSec = -1.0f;           // ... for this long (the total over the per-second rate, so the total is kept)
        float         directDamage = -1.0f;     // the instant part of `damage` (damage = directDamage + dotPerSec x dotSec for a fire-and-forget spell)
        float         summonHit = -1.0f;        // Summon: the summoned body's unarmed damage (its race); the rate and health are NOT read (left < 0)
        float         summonHitsPerSec = -1.0f;
        float         summonHp = -1.0f;
        float         buffArmor = -1.0f;        // Buff: armor rating points the spell adds (kDamageResist value modifiers, summed)
        std::vector<std::pair<int, float>> buffResists;   // Buff: (resist actor value, points), one row per AV, the largest of several on one AV. Empty = none read
        float         buffSec = -1.0f;          // Buff / Ward / Summon: how long its beneficial effect lasts (the longest duration)
        float         wardPower = -1.0f;        // Ward: the ward's magnitude (Actuation::IsWardEffect)
        // M2 (iaus/AreaCensus.h): an effect hostile by its own flag has an area of its own (Prune::HostileAreaEffect, the impact hazard included). Read for
        // Nature::Control only: Harmony's calm area is no crime and stays ungated. The simulator leaves it false.
        bool          hostileArea = false;
        // M3 (placed-spells-plan 3.2): the Wall shape (a concentration stream whose impact hazard drops to the ground, Prune::IsWallShape). Its `areaUnits` is
        // the hazard's footprint radius, and the stream's line from him to the foe is guarded for bystanders too (Generate.cpp). The simulator leaves it false.
        bool          wall = false;
        std::string   name;
    };

    // Inventory facts the drink and posture candidates read.
    struct Kit {
        std::int32_t potionsHealth = 0;
        std::int32_t potionsStamina = 0;
        std::int32_t potionsMagicka = 0;
        BuffStock    buff;           // every other beneficial potion effect he carries, by kind (iaus/PotionBuff.h; counts, best potion, live)
        // HIS STOCK PER BUFF TYPE (marth 2026-11-30: "above 3 of one type unlocks that type"; PotionBuff.h BuffTypeStock): potions only, FortifySkill per
        // skill line. Filled in the game by SpellBook.cpp NoteConsumable (main thread, Measure), in the sim by Setup.h FillConsumables (and lowered by its
        // drink). Read through BuffTypeStock::Of; the rule is BuffTypeOpen below.
        BuffTypeStock buffTypes;
        // FortifySkill PER SKILL LINE (review N2 of bdad70d2; PotionBuff.h BuffSkillStock): the best potion and the count per line, food included as in
        // `buff`. Filled beside `buff` (SpellBook.cpp NoteConsumable; the sim's Setup.h FillConsumables); `buff[FortifySkill]` stays the kind's total. The
        // drink side reads this, one candidate per line (Generate.cpp BuffPotions); KitBuffOf finds the record a candidate's form came from.
        BuffSkillStock skillBuff;
        // feat/consumables (marth 2026-11-13: potions AND food / drink, every effect, worth its gold). Per restore family (0 health, 1 stamina,
        // 2 magicka): the gold value of the strongest restore POTION he carries (what DrinkBest drinks in a fight), and the best restore FOOD
        // or drink (an ALCH with the food flag; PotionBuff reused: form, count, best magnitude, value, masks, name). gold < 0 = unknown.
        std::array<float, 3>      restoreValue{};
        std::array<float, 3>      restoreBestMag{};   // bookkeeping of the strongest restore potion per family (what restoreValue belongs to)
        std::array<PotionBuff, 3> restoreFood;
        float        gold = -1.0f;   // the gold he carries: the wealth the worth-the-gold rule measures an item's price against
        std::int32_t arrows = 0;
        std::int32_t bolts = 0;
        bool melee = false;          // carries a melee weapon
        bool silver = false;         // carries a silver MELEE weapon
        bool bow = false;
        bool crossbow = false;
        bool staff = false;
        bool staffCharged = false;   // at least one carried staff has a cast left
        // Card I6 (marth Q64), MEASURED ONLY, NOT SCORED YET: Precision's attack-collision capsule length of his
        // right-hand weapon, in units (0 = Precision absent, refused, or nothing to measure). It is the weapon's
        // LENGTH from the hand, not a centre-to-centre reach, so Generate still reads Snapshot::meleeReach
        // (Docs/research/2026-11/iaus-i6.md "Precision reach").
        float precisionWeaponLength = 0.0f;
    };

    // WHAT HIS PERKS DO, read "like potions" by EFFECT (batch 3 part C, marth 11-12: "Perks are just one more thing that needs a weight"; the
    // follow-up ClickUp 1dfcuabd2pk extends it to spell choice and armor / weapon pick). A small GENERAL reader keyed by entry point and effect,
    // never by perk name: each value is the multiplier his perks give that effect (1.0 = no perk). Room is left for the spell entries
    // (ModSpellCost / ModSpellMagnitude per school) and armor rating per type; only weapon damage is defined now.
    // FILLED IN THE GAME by iaus/PerkEffects.h (ClickUp 1dfcuabd2pk): the ENGINE's own answer per entry point (HandleEntryPoint on the main thread, with
    // his own weapons / spells / armor as the items asked about), published as a table the worker reads. The simulator fills the weapon group from its
    // perk chain (tools/iaus_sim/Policy.h) and nothing else yet.
    enum class PerkWeapon : std::uint8_t { OneHand = 0, TwoHand, Bow, Crossbow, kCount };
    enum class PerkArmor : std::uint8_t { Light = 0, Heavy, Shield, kCount };   // APPEND ONLY (logs print the index)
    struct PerkRead {
        bool read = false;
        std::array<float, static_cast<std::size_t>(PerkWeapon::kCount)> weaponDamage{ 1.0f, 1.0f, 1.0f, 1.0f };   // entry point ModAttackDamage, by weapon kind
        // ── APPENDED, ClickUp 1dfcuabd2pk (iaus/PerkEffects.h fills all of it in the game; each group has its OWN read flag, because the simulator
        // sets `read` for the weapon group alone and a group nobody filled must stay NOT APPLICABLE, never a real 1.0) ──
        // SPELLS, per School identity (iaus/Core.h): the mean over the spells HE KNOWS of that school. spellCount = how many were asked (0 = none: the
        // 1.0 beside it is "not known"). spellCost < 1 = cheaper (entry point ModSpellCost); spellMagnitude > 1 = stronger (ModSpellMagnitude).
        bool spellsRead = false;
        std::array<float, kSchools>        spellCost{ 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
        std::array<float, kSchools>        spellMagnitude{ 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
        std::array<std::uint8_t, kSchools> spellCount{};
        std::array<bool, kSchools>         dualCast{};   // entry point CanDualCastSpell says yes for at least one of his spells of the school
        // ARMOR, per PerkArmor: the multiplier his perks give a piece's rating (entry point ModArmorRating; 1.0 = no perk).
        bool armorRead = false;
        std::array<float, static_cast<std::size_t>(PerkArmor::kCount)> armorRating{ 1.0f, 1.0f, 1.0f };
        // BLOCK: the multiplier on the share of a blow his guard stops (entry point ModPercentBlocked). Recorded, not scored yet.
        bool  blockRead = false;
        float blockPct = 1.0f;
    };

    // WHAT HIS PERKS ARE WORTH TO A CAST OF ONE SCHOOL, as the consideration input of Cons::BoostSpellPerks: the share of the cast's worth the perks
    // pay for, 1 - (cost multiplier / magnitude multiplier). 0 = no perk in the school (or they make it worse), 0.5 = the perks double what a point of
    // magicka buys. < 0 = NOT KNOWN (group not read, no school, or no spell of the school was asked): the consideration is then not applicable.
    [[nodiscard]] inline float PerkSpellEdge(const PerkRead& a_p, int a_school) {
        if (!a_p.spellsRead || a_school < 0 || static_cast<std::size_t>(a_school) >= kSchools) return -1.0f;
        const auto i = static_cast<std::size_t>(a_school);
        if (a_p.spellCount[i] == 0) return -1.0f;
        const float c = a_p.spellCost[i], m = a_p.spellMagnitude[i];
        if (!(c >= 0.0f) || !(m > 0.0f) || c > 1.0e6f || m > 1.0e6f) return -1.0f;   // NaN, negative or absurd: a reader fault is "not known", never a score
        const float per = (std::max)(c, 0.05f) / m;   // a free spell is floored, so the edge never reaches 1
        return per >= 1.0f ? 0.0f : 1.0f - per;
    }

    struct Book {
        std::vector<SpellEntry> entries;   // spells first, then scrolls, then staves
        Kit                     kit;
    };

    // ── The follower's class as the generator gates on it (design section 2) ──────────────────────────────
    // Plain flags so the simulator can write any class by hand. SpellBook::GateFor fills it from the EQUIPPED
    // class when the class tree is on (else his T1 class). With the tree OFF nothing is class-gated (marth Q63,
    // card I6): every flag below is open, as the gambit table leaves it today.
    struct ClassGate {
        std::array<float, kSchools> schoolBump{};   // marth 11-12: mastered casting classes add a small bump at their peak school (ClassCurves::ApplyMastered); 0 = none
        bool resolved = false;        // false: no class known yet -- weapons and spells are not gated
        bool treeOn = false;
        bool strict = false;          // strict adherence: the posture layer's weapon gate (G16)
        bool spellsOnClass = true;    // ruling Q34: a casting class (mage line or a hybrid)
        bool casterLine = false;      // marth 2026-11-13 "Mage line only": the Mage-line class (tree ON) or the Mage T1 root (tree OFF). NOT hybrids. Gates the posture / close-spell rules
        bool spellsFromMastered = false;   // ruling Q34: he has MASTERED a casting class
        bool scrollUser = true;       // ruling Q36
        bool powerAttack = false;     // a ch.18 power share or a power-attack default row
        float powerCooldownSec = 0.0f;   // that row's cooldown (10 s); 0 = none declared
        bool block = false;           // a Block default row (act.block; Q-melee-2: Knight, Great Knight, Ebony Warrior). false with the tree OFF
        float blockCooldownSec = 0.0f;   // that row's cooldown (4 s); 0 = none declared (Tuning::blockCooldownSec then)
        bool taunt = false;           // a taunt default row
        float tauntCooldownSec = 0.0f;   // that row's cooldown; 0 = none declared (Tuning::rowlessTauntCooldownSec then)
        bool disengage = false;       // Flag::kDisengage (Retreat)
        bool damage = false;          // Flag::kDamage: a destruction caster (Evoker, Warlock, Wizard, Arch-Mage): attacks rank at or above buffs. false with the tree OFF
        bool backOffPressed = false;  // batch I (Q-T2-3): the Mercenary backs off when two or more foes press him. Knight and Warrior keep no
                                      // way out by design. false with the tree OFF
        bool sneakClass = false;      // Flag::kSneakAlways: a sneak class (card G3's hide run). false with the tree OFF
        bool darkClass = false;       // Classes::WantsDark: a class that sneaks, for LIGHT (the sneak classes and the Nightblade). What fills Combatant::sneakClass. false with the tree OFF
        bool weaponMelee = true;      // the class weapon set holds a melee weapon (dagger / 1H / 2H)
        bool weaponBow = true;
        bool weaponCrossbow = true;
        bool weaponStaff = true;
        // Per-class curves (ruling Q-class-curves): which iaus/ClassCurves.h row this follower scores with (a Classes::Id ordinal;
        // kNoCurveClass = none resolved = the shared defaults), and the two class-relevant edge constants that row carries.
        // The defaults ARE the shared constants (Core.h kDrinkHealthLine, Reposition.h kTouchSpentSec: ClassCurves.cpp asserts it).
        std::uint8_t curveClass = 0xFF;
        float drinkHealthLine = kDrinkHealthLine;   // Generate.cpp: below it with a health potion in stock the Knight guard line is off
        float touchSpentSec = 3.0f;                 // Candidates.cpp: how long after a touch cast he is "backing out"
    };

    // WHAT HIS CLASS USES, FOR THE BUFF RULE (marth 2026-11-30: "Fight buffs useful to his class"; review N1 of bdad70d2: ONE roles reader). THE pick
    // both the IAUS unlock (BuffTypeOpen, via Snapshot::buffRoles) and the loot aim (iaus/LootNeed.h, via LootInv::buffRoles) read; the game fills both
    // from Logistics::BuffRolesFor (logistics/LootNeed.cpp), the sim from its own loadout (Policy.h SimBuffRoles, Logistics.h LootInvOf).
    //   CLASSES ON for him (ClassGate treeOn and resolved): HIS CLASS decides (marth's words are "useful to his class"): melee / bow or crossbow from the
    //     class weapon set, caster = a casting class, sneaks = a class that sneaks (sneakClass or darkClass). A non-casting class with a cast gambit
    //     is no caster here, an act.sneak row on a class that does not sneak is no sneaker.
    //   CLASSES OFF (or not resolved yet): ClassGate restricts nothing BY CONTRACT (marth Q63: every weapon and casting flag open, no class sneaks), so it
    //     says nothing about what he uses; a_loadout does: the loot side's own read of him (a carried / gambit-chosen weapon, a magic loadout with a cast
    //     gambit, an act.sneak row in his tables). That was the loot side's answer before, and it is what the table leaves him today.
    [[nodiscard]] inline BuffRoles BuffRolesOfClass(const ClassGate& a_g) {
        BuffRoles r;
        r.melee = a_g.weaponMelee; r.ranged = a_g.weaponBow || a_g.weaponCrossbow; r.caster = a_g.spellsOnClass; r.sneaks = a_g.sneakClass || a_g.darkClass;
        return r;
    }
    [[nodiscard]] inline BuffRoles BuffRolesFor(const ClassGate& a_g, const BuffRoles& a_loadout) {
        return a_g.treeOn && a_g.resolved ? BuffRolesOfClass(a_g) : a_loadout;
    }
    // THE PER-TYPE UNLOCK (WorthTable "BUFF TYPES"; marth 11-30: "above 3 of one type unlocks that type"): the buff type of a kind (FortifySkill: of
    // a_skillAv's line) is open when it is useful to what his class uses (PotionBuff.h BuffUseful over BuffRolesFor's answer) and he holds more potions
    // of it than the reserve (ConsumableWorth.h BuffTypeUnlocked). Generate.cpp BuffPotions and the sim's drink split call this, nothing else decides it.
    [[nodiscard]] inline bool BuffTypeOpen(const Kit& a_kit, BuffKind a_k, int a_skillAv, const BuffRoles& a_roles, const WorthTable& a_t) {
        return BuffUseful(a_k, a_skillAv, a_roles) && BuffTypeUnlocked(a_kit.buffTypes.Of(a_k, a_skillAv), a_t);
    }
    // The kit record a DrinkBuff candidate's potion came from (review N2): a FortifySkill candidate is per skill line (Kit::skillBuff), every other kind
    // is Kit::buff. Falls back to the kind's record when no line holds the form.
    [[nodiscard]] inline const PotionBuff& KitBuffOf(const Kit& a_kit, std::size_t a_kind, std::uint32_t a_form) {
        if (a_kind == static_cast<std::size_t>(BuffKind::FortifySkill) && a_form != 0)
            for (const PotionBuff& p : a_kit.skillBuff) if (p.form == a_form && p.count > 0) return p;
        return a_kit.buff[a_kind < kBuffKinds ? a_kind : 0];
    }

    // The chase cap waiver (marth 2026-10-19 / 11-13), the ONE reader of its rule: Candidates.cpp keeps a foe past the cap in the snapshot
    // by it and marks Combatant::chaseWaived from it; the range inputs (Catalogue.cpp ChaseX) read only that mark. a_heldId / a_entryId are
    // Harbinger's pinned and Standing-entry foes (0 = none); a_fightsHimOrPlayer = its combat target is the follower or the player.
    [[nodiscard]] inline bool ChaseWaived(std::uint32_t a_foeId, std::uint32_t a_heldId, std::uint32_t a_entryId, bool a_fightsHimOrPlayer) {
        return a_foeId != 0 && (a_foeId == a_heldId || a_foeId == a_entryId) && a_fightsHimOrPlayer;
    }

    // S4: a Light effect live on somebody (iaus/Light.h MayEnd: whose may be ended).
    struct LiveLight { std::uint32_t spell = 0, caster = 0; bool fromItem = false; };

    // ── One actor ─────────────────────────────────────────────────────────────────────────────────────────
    struct Combatant {
        std::uint32_t id = 0;
        std::vector<FxKey> liveFx;          // a FOE's live effects by base MGEF, from SpellBook's main-thread mirror (empty = none read yet: nothing is pruned)
        std::string   name;
        float hp = 0.0f, hpMax = 0.0f;      // hpMax <= 0: unreadable, the generator skips this actor
        float mp = 0.0f, mpMax = 0.0f;
        float sp = 0.0f, spMax = 0.0f;
        float x = 0.0f, y = 0.0f, z = 0.0f;
        float dist = 0.0f;                  // from the follower (0 for the follower himself)
        float bodyRadius = 0.0f;            // CombatSense::BodyRadius (0 = not read: ReachBook::kRefRadius); the edge reach adds it back
        float bodyHeight = 0.0f;            // CombatSense::BodyHeight (0 = not read: the nominal 120 is used); the vertical-reach line reads it
        int   level = 1;
        std::uint32_t targetId = 0;         // its current combat target, 0 = none
        bool  targetIsAlly = false;         // ...and that target is a party member other than the follower and the player
        bool  isPlayer = false;
        bool  downed = false;               // bleedout
        bool  paralysed = false;
        bool  fleeing = false;
        bool  blocking = false;
        bool  caster = false;               // a spell in either hand right now
        bool  rangedWeapon = false;         // a bow or crossbow in hand right now (it does not have to close to hurt)
        bool  swinging = false;             // its melee swing is in the air right now (started, not landed)
        bool  casting = false;              // it is charging a spell right now (a bash or a stagger stops the cast)
        bool  healer = false;               // party member: knows a heal it can put on another (the regroup anchor "to the healer")
        bool  undead = false;               // race keyword ActorTypeUndead
        bool  unholy = false;               // what the load order's silver hits
        bool  taunted = false;              // already under a live taunt (any taunter)
        bool  tauntedByMe = false;          // under a live taunt of THIS follower (Taunt::TauntedBy; the Knight line's guard count, Q-S-5)
        bool  outOfMeleeReach = false;      // airborne beyond a swing (CombatSense::OutOfMeleeReach)
        bool  chaseWaived = false;          // ChaseWaived() held for it (Candidates.cpp): kept past the chase cap; act.attack scores it at the cap's edge
        bool  noApproach = false;           // 11-17 A3: kept past the chase cap WITHOUT a waiver (a bow's shot in weapon range, or a foe that targets him): the cap limits
                                            // MOVEMENT, not shots or the threat read. No approach, no chase, no melee pick is made on it (Reposition::InWeaponRange)
        // G2 Layer 1 (iaus/Hide.h): the FOE's combat group's record of the follower. Yes = a live, positive detect level;
        // No = absent / lost / detect level <= 0 (hidden from this foe); Unknown = the foe has no group (and every actor that is not a foe).
        Tri   detectsMe = Tri::Unknown;
        // Estimates (iaus/Estimate.h). 0 = not measured, which every reader treats as unknown.
        float hit = 0.0f;                   // physical damage of ONE weapon hit before the target's armor
        float hitsPerSec = 0.0f;            // the engine's rate model: weapon speed x fCombatDPS(Melee|Bow)SpeedMult
        bool  hitIsMagic = false;           // the hit is a spell in hand (armor does not apply)
        int   incomingAv = -1;              // buff potions: the resist actor value of the element it hits with (the spell in its hand or the one it is
                                            // casting: the costliest hostile effect's resist), -1 = none known (Candidates.cpp FoeElementAv)
        float weaponLeftShare = 0.0f;       // 1dfcuabd22x: the share of its weapon damage that needs the LEFT hand: 1 = a bow / crossbow / two-hander, 0.5 = a melee weapon
                                            // in each hand (the left one), 0 = a one-hander in the right hand, a staff, a spell or bare hands. Filled with `hit` (Fills.cpp)
        float armor = 0.0f;                 // its physical mitigation, 0..1
        float magicResist = 0.0f;           // kResistMagic, points
        float lossPerSec = 0.0f;            // health it has been losing per second (observed, NET of heals landing on it)
        float grossPerSec = 0.0f;           // 11-17g: health it has been HIT for per second over the last Tuning::grossWindowSec, heals not subtracted (0 = none seen)
        float maxHit = 0.0f;                // 11-17g: the largest burst (one lap's gross damage) it took in the last Tuning::maxHitWindowSec, absolute health (0 = none seen)
        bool  beingHealed = false;          // a heal by ANOTHER party member is in flight on it (a party claim: no second heal)
        // S4 (iaus/Light.h). Every default is "not read": nothing in the DLL fills these yet (G6).
        bool  sneaking = false, hideRun = false, invisible = false;   // he wants the dark NOW (the player too)
        bool  sneakClass = false;           // ClassGate::darkClass: his CLASS is one that sneaks (crouched or not): no light is ever cast on him, and ours on him is ended
        float darkAgoSec = kInf;            // seconds since he last wanted the dark
        float light = -1.0f;                // the light level where he stands, < 0 = unknown (never dark)
        Tri   inPlayerView = Tri::Unknown;  // the player sees him
        std::vector<LiveLight> lights;      // the Light effects live on him
        Sight sight = Sight::Unknown;       // the follower's OWN ray to it (spells, bows)
        Sight sightEngine = Sight::Unknown; // the engine basis (a melee swing)
        float occludedSec = 0.0f;           // seconds the OWN ray has been Occluded without a break (0 = not; Tuning::occlusionHoldSec)
        float occludedSecEngine = 0.0f;     // the same for the ENGINE ray (sightEngine): what a melee swing's los reads
        std::vector<std::pair<int, float>> resists;   // (resist actor value, its value) for the book's elements
        [[nodiscard]] float Resist(int a_av) const {
            for (const auto& r : resists)
                if (r.first == a_av) return r.second;
            return 0.0f;
        }
    };

    struct SpellTargetNote {   // a (spell, target) pair with a known answer
        std::uint32_t spell = 0;
        std::uint32_t target = 0;   // 0 = the follower himself
        Tri           answer = Tri::Unknown;
    };

    // ── M2: the bystander picture (iaus/AreaCensus.h; built by iaus/AreaActors.h on the main thread) ──
    // PartySummon / PlayerHorse (APPENDED, placed-spells M3 review F2): a summon commanded by the player, a teammate or the caster, and a mount the player
    // owns. They count as bystanders only while the MCM option "Summons and horses block area spells" is ON (Snapshot::areaPartyOwnedBlock).
    enum class AreaKind : std::uint8_t { Person = 0, Guard, Teammate, Commanded, Mount, PartySummon, PlayerHorse };   // for the log
    struct AreaActor {   // an actor that is not hostile to the follower (Gather leaves out himself, his foes and his allies)
        std::uint32_t id = 0;
        float x = 0.0f, y = 0.0f, z = 0.0f;
        float radius = 0.0f;   // its body (0 = the nominal pad)
        AreaKind kind = AreaKind::Person;
        // M3 review F1 (the crime hole): this actor has a crime faction and is NOT fighting the party (EngageOnSight::FightingParty), so hitting him is a crime
        // whatever IsHostileToActor says (a bounty, a vampire or a werewolf names every guard hostile). Gather keeps him in the picture even when he is in
        // the follower's foe list.
        bool crimeNotFighting = false;
    };
    // NotApplicable = this host has no bystanders (the simulator, the harness). In the game Gather always sets Ready or NotReady.
    enum class AreaPicture : std::uint8_t { NotApplicable = 0, Ready, NotReady };

    // ── The whole tick ────────────────────────────────────────────────────────────────────────────────────
    struct Snapshot {
        Combatant              self;
        std::vector<Combatant> foes;     // every foe that passed the P3 gates (own combat group, hostile, alive, loaded,
                                    // inside the chase cap). The top-5 cut is the generator's (pure).
        std::vector<Combatant> allies;   // the player (isPlayer) and the active followers other than the follower
        AreaPicture            areaPicture = AreaPicture::NotApplicable;   // M2: NotReady closes every hostile area gate this lap
        std::vector<AreaActor> areaActors;                                 // M2: who is NOT hostile to him nearby
        bool                   areaPartyOwnedBlock = true;                 // M3 F2: party summons and the player's horse count as bystanders (Config::g_areaSummonsBlock; the game's default is OFF)
        std::uint32_t playerId = 0;
        bool  selfSneaking = false;   // G2 Layer 1: Actor::IsSneaking() on the follower this lap, counted only when MFO owns the sneak
                                      // (bSneakInCombat on, or G1's stance claim live): with the defaults it stays false, as on main
        bool  hideRoad = false;       // G2: Harbinger can hold him still and quiet (ch.1 + ch.7). false: no hold row is generated
        std::uint32_t currentTargetId = 0;   // Targeting::Current, else his engine combat target
        std::uint32_t playerTargetId = 0;    // the player's combat target (design fact 8)

        bool hasBook = false;       // false: no fresh SpellBook yet -- no cast, drink or posture candidates
        Book book;
        // What his class uses, for the buff rule (BuffRolesFor's answer; review N1): the game's Candidates.cpp Build fills it from Logistics::BuffRolesFor,
        // the sim's MakeSnapshot from Policy.h SimBuffRoles. Default: no role (only the kinds useful to everyone count).
        BuffRoles buffRoles;

        PostureKind drawn = PostureKind::None;   // the weapon category in his hands now
        PerkRead perks;                          // what his perks multiply, by effect (iaus/PerkEffects.h in the game; a group whose read flag is false is not known)
        bool  meleeInRightHand = false;   // Taunt::MeleeInRightHand (the act.taunt offer gate)
        bool  meleeOnly = false;          // Actuation::MeleeOnly (the reach gate's subject)
        bool  handBusyLeft = false;       // a heal stands on that hand (design 1.3: never preempted)
        bool  handBusyRight = false;
        bool  scrollRoad = false;         // card S3: a scroll can be READ as a cast (the actuation exists). false (today):
                                          // scrolls stay in the book and no scroll candidate is made
        bool  groundRoad = false;         // Harbinger can step him back from a point (lab only today)
        bool  concealRoad = false;           // card G3: the hide run's road is open ([Debug] bIausHideRoad, Harbinger ABI 39)
        bool  concealPoint = false;          // ...and Concealment knows a fresh point (hidden from every listed foe; a flee: away from them)
        bool  fleeRun = false;               // card G3: a NON-sneak flee run stands (Concealment::FleeRunning): no offense is generated,
                                             // his own heals and health potions are boosted
        // batch I: the H3 runs that are not a hide or a flee. Each road is Concealment::RoadOpen() (the hide road switch, Harbinger ABI 39);
        // each point is a FRESH answer of Concealment's pick for that kind (asked only while the generator could use it).
        bool  backOffRoad = false, backOffPoint = false;
        bool  stepRoad = false, stepPoint = false;
        std::uint32_t equippedSpellOther = 0; // Q-I-2: the spell in the OTHER hand when it holds a different one; 0 = none
        std::uint32_t chosenCast = 0;         // Q-I-2: the form of the cast IAUS ranked first on its LAST decision (Candidates::NoteDecision); 0 = none
        double touchAgo = -1.0;               // seconds since the touch spell fired while it is the running decision; -1 = not applicable (Candidates::Build derives touchSpent from it with the class's touchSpentSec)
        bool  touchSpent = false;             // Q-I-2: the touch spell of his hands fired within Reposition::kTouchSpentSec (Mind::firedAt)
        std::uint32_t equippedSpell = 0;      // batch I H4: the spell in his right hand (else left); 0 = no spell in hand. Looked up in the book
        bool  freeEntry = false;              // batch I item 2: this fight is a guaranteed stealth-entry fight and the entry is not spent (the gather
                                              // already read foes the engine has no verdict on as unaware; logged by Classes::StealthEntry)
        bool  blockRoad = false;          // Harbinger serves the held guard (ch.31 kCombatMove_Block) and his hands can block now (batch I item 4)
        bool  spellsHoldPrev = false;     // last tick's Generated::spellsHold for him (Candidates::Build keeps it): the posture gate's latch, so the magicka cost edge cannot flip it
        bool  guardHeld = false;          // a block request of his is out or his guard is up (APMFBridge::BlockHoldLive): the held-guard gate
                                          // (marth Q-melee-3) -- no attack, power attack, bash, taunt, cast or weapon change is generated
        bool  bashRoad = false;           // Harbinger can make him bash now (lab only today)
        bool  regroupRoad = false;        // the ch.24 regroup client exists (close on the player / a healer while fighting).
                                          // false (today): no regroup candidate is made
        bool  mortal = false;             // he dies FOR GOOD at 0 health (no bleedout he recovers from: not essential, not
                                          // protected, the list lets followers die). false = he goes down and stands up, or
                                          // it is not known. A mortal follower weighs his own life far more.
        bool  tauntEnabled = false;       // the taunt feature switch
        bool  tauntBusy = false;          // his taunt attempt is in flight or a foe is still pinned to him: act.taunt
                                          // refuses (Taunt::Fire), so no taunt candidate is made (card I6)
        float tauntReach = 0.0f;
        float meleeReach = 200.0f;        // fMeleeReach
        float weaponEdge = 0.0f;          // marth 2026-11-17 "Edge reach + split uses": the learned reach to a foe's EDGE of the weapon in his hand,
                                          // one blow, NO lunge (iaus/ReachBook.h BlowEdge). Read by "can one blow land / is it in height
                                          // reach" (Reposition::BladeReach: MeleeUnreachableNow, StrikeReady). 0 = not learned (or the kill
                                          // switch bIausReachLearn is 0): fMeleeReach.
        float comboEdge = 0.0f;           // ...the same for the sequence he would start (ComboEdge: the max over his weapon's chains, lunge
                                          // included). Read by the approach and the swing gate: the attack's range test, PowerAttack, Bash
                                          // (Reposition::ComboReach; Generate Ctx::SwingReach). 0 = not learned. Touch spells, the buff test and
                                          // the strike distance stay on meleeReach (they are not a weapon's reach).
        float chaseCap = 4096.0f;         // Confidence::ChaseRadius
        float combatSec = 0.0f;           // seconds since this fight started for him

        bool  moveAsk = false;            // a movement pass will read this lap's ranking (TopRanked): heals past their reach or round a corner are then kept apart as
                                          // MOVE-ONLY candidates (Generated::moveOnly), and a heal says its reach. false (the DLL until G2): not one is made
        bool  decastRoad = false;         // S4: a light of ours can be ended (the G6 Harbinger call). false (today): no Decast candidate is made

        std::vector<SpellTargetNote> willWork;      // G10 answers for the pairs asked last lap (Unknown passes)
        std::vector<SpellTargetNote> liveStreams;   // (spell, recipient) with a live direct stream: answer = Yes
    };

}
