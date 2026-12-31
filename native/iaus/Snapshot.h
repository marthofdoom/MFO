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
#include "iaus/kernel/KSnap.h"   // GPU G4b: ClassGate and the plain element types, the snapshot VIEW and its contract (static_asserted at the end)

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace MFO::Iaus {

    // ── The SpellBook mirror's content (iaus/SpellBook.h measures it on the main thread) ──────────────────
    // SpellSource: iaus/kernel/KSnap.h (GPU slice G4b, moved verbatim).

        // ONE EFFECT'S IDENTITY FOR THE ENGINE'S "REPLACES" RULES (fix/iaus-claim-thrash, marth 2026-11-13: "no spell that replaced an active buff is valid").
    // The engine's own two rules, nothing authored: (a) an effect with the same base MGEF as a live one replaces it; (b) an MGEF flagged
    // kDispelWithKeywords dispels a live effect whose MGEF shares a keyword with it. Plain ids, so this header stays RE-free.
    struct FxKey {
        std::uint32_t              mgef = 0;
        bool                       dispelByKeyword = false;   // EffectSettingData::Flag::kDispelWithKeywords
        std::vector<std::uint32_t> keywords;                  // the MGEF's own keyword forms
    };
    // FxReplaces (rule a or rule b, which fired) and FxAllReplaced (every asked effect merely replaces a live one): iaus/kernel/KSnap.h section 4
    // (GPU slice G4c1, moved as templates over the FxKey contract).

struct SpellEntry {
        std::uint32_t form = 0;                 // spell / scroll FormID; for a staff the WEAPON's FormID
        SpellSource   source = SpellSource::Spell;
        Prune::Nature nature = Prune::Nature::Unknown;
        Prune::Drop   drop = Prune::Drop::Keep; // why it is never a candidate (P1 + the "never generated" list)
        RoleTag       role = RoleTag::None;
        std::int8_t   school = -1;              // magic school of the costliest effect, School identity (iaus/Core.h); -1 = none
        int           resistAv = -1;            // actor value of the costliest hostile effect's resist; -1 none
        float         cost = 0.0f;              // magicka THIS caster is charged, a stream per second (0 for scrolls and staves)
        float         reach = 0.0f;             // aimed reach in units; 0 = no cap of its own
        float         areaUnits = 0.0f;         // max effect area in units; 0 = single target. What the GUARD (AreaCensus) reads: the widest of the spell's areas
        float         blastFoeUnits = 0.0f;     // M4, a Self blast only: the HOSTILE effect's own radius (where the harm lands), <= areaUnits; 0 = areaUnits (Prune::SelfBlastRadii)
        bool          leavesHazard = false;     // M4 F7: a Self blast whose hostile effect drops an impact hazard (it lives on: guarded for bystanders with kAreaGuard.wallMargin)
        // Where a Self blast REACHES a foe (the foe-inside gate, foes in area, the range it is fought at): the narrow radius. Anything else: areaUnits.
        [[nodiscard]] float FoeUnits() const { return Kernel::FoeUnitsOf(selfDelivery, blastFoeUnits, areaUnits); }   // the one text: kernel/KSnap.h (MFO-B1003)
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
        [[nodiscard]] bool AllyRoadTo(std::uint32_t a_id) const { return Kernel::AllyRoadOf(allyRoad, allyRoadOn, a_id); }   // the one text: kernel/KSnap.h (MFO-B1003)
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
    // PerkWeapon / PerkArmor (the rows' enums, APPEND ONLY): iaus/kernel/KSnap.h (GPU slice G4c1, moved verbatim: PerkReadView's arrays are sized by them).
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

    // PerkSpellEdge (what his perks are worth to a cast of one school, Cons::BoostSpellPerks' input): iaus/kernel/KSnap.h section 4 (GPU slice G4c1).

    struct Book {
        std::vector<SpellEntry> entries;   // spells first, then scrolls, then staves
        Kit                     kit;
    };

    // ClassGate, the follower's class as the generator gates on it: iaus/kernel/KSnap.h (GPU slice G4b, moved as plain data: schoolBump is a
    // float[kSchools], was std::array; every reader indexes it or iterates it).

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
    // BuffTypeOpen (THE per-type unlock: Generate.cpp BuffPotions and the sim's drink split call it, nothing else decides it) and KitBuffOf (the kit
    // record a DrinkBuff candidate's potion came from): iaus/kernel/KSnap.h section 4 (GPU slice G4c1, templates over the Kit contract).

    // The chase cap waiver (marth 2026-10-19 / 11-13), the ONE reader of its rule: Candidates.cpp keeps a foe past the cap in the snapshot
    // by it and marks Combatant::chaseWaived from it; the range inputs (Catalogue.cpp ChaseX) read only that mark. a_heldId / a_entryId are
    // Harbinger's pinned and Standing-entry foes (0 = none); a_fightsHimOrCompanion = its combat target is the follower or a companion.
    [[nodiscard]] inline bool ChaseWaived(std::uint32_t a_foeId, std::uint32_t a_heldId, std::uint32_t a_entryId, bool a_fightsHimOrCompanion) {
        return a_foeId != 0 && (a_foeId == a_heldId || a_foeId == a_entryId) && a_fightsHimOrCompanion;
    }

    // LiveLight (S4, iaus/Light.h MayEnd): iaus/kernel/KSnap.h (GPU slice G4b, moved verbatim).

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
        bool  targetIsCompanion = false;    // ...and that target is a party member other than the follower, the player one of them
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
        // K1, the sidestep (kernel/KSidestep.h). A FOE's; every default is "not read" and nothing in the DLL fills these yet (M3). An unread fact never scores: it
        // is not a measured 0. handReach, faceX and faceY mean what they mean in Move::Foe (kernel/KMoveTypes.h): ONE reader fills both (but see faceX).
        float closeSpeed = kInf;            // units a second of ITS OWN movement toward him, < 0 = away. HIS movement is not in it (he stands to shoot again), so it is not the
                                            // change of `dist` between two laps. A foe that stands has pace 0, exactly: its jitter of a unit or two is not a pace, and below 0 says "it goes
                                            // away" (KSidestep.h BlowAtHim). +inf = not read
        float handReach = -1.0f;            // its blow, centre to centre: weapon or unarmed reach x its scale + BOTH body radii (the engine's own test, melee-hit-and-aim.md 2.2, 2.3).
                                            // No slack on top, and NOT the lunge: how far a blow carries it is in its clip, which nobody reads before. < 0 = not read
        float faceX = 0.0f, faceY = 0.0f;   // where it faces (unit). 0, 0 = not read. While a blow of its is in the air a host may give the MIDDLE of that blow instead (followDeg says what the
                                            // middle is): then a tail or a wing blow at him from behind the foe counts as one at him. Move::Foe keeps the front
        Tri   sidestepMissed = Tri::Unknown;   // his last sidestep from this foe made it miss (Yes) or not (No), this fight. Unknown = none yet, or not read
        float shotHitSec = kInf;            // seconds until its next shot CAN HIT HIM: what is left until it can leave (the rest of the draw, the reload or the charge, then 0)
                                            // + its flight; one in the air: what is left of its flight. How long the foe goes on HOLDING a drawn bow or a charged spell is not
                                            // in it, nobody can read that: a bow held at him = its flight alone.
                                            //   an arrow, a bolt, a staff's or a hand's spell, a shout that flies: as said. The soonest one, if there are several
                                            //   a stream or a breath: until it first reaches him, then 0 for as long as it plays on him, however many parts it is played in
                                            //   a blast (any area of effect): it does not count, one step does not leave it
                                            // < 0 = read, and none is coming (a bow not drawn, a heal, a ward, a blast, somebody else in its line). +inf = not read: then
                                            // `casting` alone says that one comes, and nobody knows when
        float followDeg = -1.0f;            // degrees to either side of the MIDDLE of its BLOW at which that blow can still find him: what the foe can still turn until it lands
                                            // (0 once it is committed: the clip moves it and it may not rotate) + the half angle the blow covers. The middle is its front turned
                                            // by the attack's own angle (a tail or a wing strikes behind or beside it); he is taken to stand there, for a foe picks its attack
                                            // by where he stands, so that angle is NOT added. No blow in the air: the average over the blows it may strike next where he stands,
                                            // weighted by their chance, each over the whole of that blow, NOT from now (how soon it can strike is another fact). < 0 = not read
        float blowHitSec = kInf;            // seconds until its BLOW now in the air lands on him: what is left until its hit frame, of several the soonest. The clock alone:
                                            // whether the blow can reach him where he stands is the kernel's question (KSidestep.h BlowAtHim), so a host fills it for every blow
                                            // begun at him, from however far.
                                            // < 0 = read, and none is coming (no blow in the air, its hit frame is past, begun at somebody else). +inf = not read: then
                                            // `swinging` alone says whether one is in the air, and nobody knows when it lands
        Tri   noticed = Tri::Unknown;       // does HE notice this foe's coming blow or shot in time to answer it. No = he notices none of its harms: no reason to step, not counted, and it
                                            // hides no other foe's harm (KSidestep.h HarmOf). Yes and Unknown = it counts. Unknown = not read. One answer for the foe: when it has a blow and a
                                            // shot coming and he notices one of them, the answer is Yes and the host gives the other as none coming (blowHitSec or shotHitSec < 0).
                                            // A host answers it from two things, both must hold:
                                            //   he can perceive it, or he is one who need not (the owner's list, in the shared function: Blademaster and Living Legend). To perceive: the foe is
                                            //   inside his view cone, measured from where HE faces (the engine's own, fDetectionViewCone, half of it to either side), or he hears it: a foe close
                                            //   behind him, never an arrow from behind. A sneaking or an invisible foe that he does not perceive: No
                                            //   a roll on his experience and his rapport, made ONCE for each blow or shot and kept until that one is over. Rolled again every lap he would
                                            //   try until he succeeds. A shot is under way from the start of its draw or charge. A foe with a blade in reach that has not begun its next blow is
                                            //   rolled for that blow already, as soon as the last one is over: else he would step between the blows whatever his chance is
                                            // The chances are the host's, not the kernel's: ONE function for both hosts (MFO-B1319). `sight` is a clear line and says nothing of where he looks
        std::vector<std::pair<int, float>> resists;   // (resist actor value, its value) for the book's elements
        [[nodiscard]] float Resist(int a_av) const { return Kernel::ResistOf(resists, a_av); }   // the one text: kernel/KSnap.h (MFO-B1003)
    };

    // SpellTargetNote, AreaKind, AreaActor, AreaPicture: iaus/kernel/KSnap.h (GPU slice G4b, moved verbatim, the same namespace).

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
        bool  sidestepRoad = false, sidestepPoint = false;   // K1: he can be sent one step aside, and a fresh point is known. The host keeps the point SHUT while he holds a place the
                                          // pass marked as held (movement-plan.md 3.2: the kernel has no word for it). false (today): no Sidestep candidate is made
        float sidestepRoom = -1.0f;       // units clear on the side of that point, < 0 = not read
        bool  concealReady = true;        // the hide run or flee that concealPoint offers may start NOW: its hard cooldown (Tuning::disengageCooldownSec, the host's store) is over.
                                          // false = he cannot run yet, so he may step aside. true (today, no host reads it): an offered run always keeps him from a step

        std::vector<SpellTargetNote> willWork;      // G10 answers for the pairs asked last lap (Unknown passes)
        std::vector<SpellTargetNote> liveStreams;   // (spell, recipient) with a live direct stream: answer = Yes
    };

    // GPU G4b / G4c1: the DLL's own structs satisfy the kernel contract (iaus/kernel/KSnap.h), the one the views satisfy too. A CONTRACTED member (one
    // with an X-list row there) renamed or retyped here fails HERE. A kernel body that reads a member with NO X-list row still compiles in the DLL: it
    // fails only where a view instantiates it (kcheck.sh kview_use.cpp, the dllequiv fuzz; MFO-B1004). A member's DEFAULT is compared with the view's
    // by the harness (tools/iaus_harness, row ViewDefaults) and by the fuzz, both through ViewOf.h DefaultMismatches.
    static_assert(Kernel::FxKeyContract<FxKey>, "FxKey and kernel/KSnap.h FxKeyContract disagree");
    static_assert(Kernel::CombatantContract<Combatant>, "Combatant and kernel/KSnap.h CombatantContract disagree");
    static_assert(Kernel::SpellEntryContract<SpellEntry>, "SpellEntry and kernel/KSnap.h SpellEntryContract disagree");
    static_assert(Kernel::PotionBuffContract<PotionBuff>, "PotionBuff and kernel/KSnap.h PotionBuffContract disagree");
    static_assert(Kernel::BuffTypeStockContract<BuffTypeStock>, "BuffTypeStock and kernel/KSnap.h BuffTypeStockContract disagree");
    static_assert(Kernel::KitContract<Kit>, "Kit and kernel/KSnap.h KitContract disagree");
    static_assert(Kernel::PerkReadContract<PerkRead>, "PerkRead and kernel/KSnap.h PerkReadContract disagree");
    static_assert(Kernel::BookContract<Book>, "Book and kernel/KSnap.h BookContract disagree");
    static_assert(Kernel::SnapContract<Snapshot>, "Snapshot and kernel/KSnap.h SnapContract disagree");

}
