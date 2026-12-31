#pragma once
// native/iaus/kernel/KSnap.h -- the SNAPSHOT in the KERNEL SUBSET (GPU slice G4b, Docs/research/2026-12/gpu-sim-plan.md 4 and 8; marth 2026-12-16,
// option A: one text, templated over the snapshot type).
//
// THREE THINGS LIVE HERE.
//  1. The plain element types of iaus/Snapshot.h, MOVED VERBATIM (same names, namespace, members, order and defaults), so every includer of
//     Snapshot.h sees what it saw: SpellSource, ClassGate (the class gate as PLAIN DATA: schoolBump is a float[kSchools], was std::array<float, 5>;
//     the same layout, every reader indexes it or iterates it), LiveLight, SpellTargetNote, AreaKind, AreaActor, AreaPicture.
//  2. The VIEW types: what a GPU (or slot-world) build hands a templated kernel in place of the DLL's Snapshot. Each view has the SAME MEMBER NAMES
//     and types as the host struct it stands for; a nested std::vector becomes a Kern::KSpan over an array someone else owns, a std::pair row a
//     {first, second} POD, and the std::string `name` is LEFT OUT (a kernel never reads a name: the explain / log side does, on the host).
//       FxKeyView        <-> FxKey        (keywords: KSpan)
//       ResistRow        <-> std::pair<int, float> (Combatant::resists, SpellEntry::buffResists)
//       CombatantView    <-> Combatant    (liveFx, lights, resists: KSpan; name left out)
//       SpellEntryView   <-> SpellEntry   (activeOn, lingerFx, fx, allyRoadOn, buffResists: KSpan; name left out)
//       PotionBuffView   <-> PotionBuff   (G4c1; name left out)
//       BuffTypeStockView <-> BuffTypeStock (G4c1; the std::array rows are C arrays)
//       KitView          <-> Kit          (G4c1; buff / skillBuff / restoreFood: PotionBuffView arrays, restoreValue / restoreBestMag: float[3])
//       PerkReadView     <-> PerkRead     (G4c1; the std::array rows are C arrays)
//       BookView         <-> Book         (entries: KSpan; kit)
//       SnapView         <-> Snapshot     (self; foes, allies, areaActors, book, willWork, liveStreams, buffRoles, perks)
//     BuffRoles (kernel/KBuff.h) is plain data already: host and view hold the same type, as ClassGate.
//  3. THE CONTRACT: one concept per type (FxKeyContract, CombatantContract, SpellEntryContract, PotionBuffContract, BuffTypeStockContract,
//     KitContract, PerkReadContract, BookContract, SnapContract) = the members a templated kernel may read, each with its exact type (an array: its
//     element type and its extent), plus the member functions it may call (Combatant::Resist, SpellEntry::FoeUnits / AllyRoadTo,
//     BuffTypeStock::Of). A kernel template is constrained by it (template <CombatantContract C>); iaus/Snapshot.h static_asserts that the DLL's own
//     structs satisfy it and this file that the views do. WHAT THAT CATCHES AT COMPILE TIME (MFO-B1004, corrected in G4c1): a CONTRACTED member
//     renamed or retyped on either side fails the DLL build (Snapshot.h) or this file. A kernel body that reads a host member with NO X-list row
//     still compiles in the DLL, the harness and CI (a concept does not restrict what a body reads); it fails only where a view instantiates that
//     body: kcheck.sh's kview_use.cpp and the dllequiv fuzz (local acceptance tools, every g4*.sh). A member added to a view only is never caught
//     (harmless: nothing host reads it). The scalar members of each contract are ONE list (the MFO_K_*_SCALARS / *_ARRAYS X-lists below): the
//     view's declaration (scalars), the concept and the fuzz's builder all expand it.
//     LISTS: a kernel reads a list member only by range-for, begin() / end() and empty() (size() is size_t on a std::vector and int on a KSpan).
//     tools/gpu/klint.py rule `list-size` refuses `.size()` on a contracted list member inside a kernel header (MFO-B1004).
//     MEMBER FUNCTIONS (MFO-B1003): the body of every member function a kernel may call is ONE template helper below (ResistOf, FoeUnitsOf,
//     AllyRoadOf, BuffTypeStockOf); the host struct's member and the view's member both call it, so there is no second text to drift.
//  4. The snapshot readers that were free functions of iaus/Snapshot.h, MOVED as templates over the contract (G4c1): FxReplaces, FxAllReplaced,
//     PerkSpellEdge, BuffTypeOpen, KitBuffOf (the same names in the same namespace, so every caller is unchanged).
//
// TO ADD A MEMBER a kernel reads: the host struct (iaus/Snapshot.h) AND one row of the matching X-list here (type, name, the host's default). A list:
// the host's vector + the view's KSpan member + one line of the concept. An array: one row of the *_ARRAYS list + the view's C array with the host's
// default. A member function: one helper in Kernel, called by the host member and the view member.
// The host -> view builder lives with its only user today, the DLL-equivalence fuzz (tools/gpu/dllequiv/ViewOf.h); a slot world builds its views
// from its own arrays (G6a).
#include "iaus/kernel/KBuff.h"    // BuffKind, BuffRoles, BuffUseful, kBuffKinds, kSkillLines (G4c1)
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KPrune.h"   // Prune::Nature, Prune::Drop (SpellEntry)
#include "iaus/kernel/KTypes.h"
#include "iaus/kernel/KWorth.h"   // WorthTable, BuffTypeUnlocked (BuffTypeOpen, G4c1)

#include <algorithm>   // std::max (PerkSpellEdge): constexpr, so host and device
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>   // std::declval (the contract only)

namespace MFO::Iaus {

    // ── 1. The plain element types (MOVED VERBATIM from iaus/Snapshot.h) ──────────────────────────────────────────────────────────
    // The SpellBook mirror's content (iaus/SpellBook.h measures it on the main thread).
    enum class SpellSource : std::uint8_t { Spell = 0, Scroll, Staff };

    // ── The follower's class as the generator gates on it (design section 2) ──────────────────────────────
    // Plain flags so the simulator can write any class by hand. SpellBook::GateFor fills it from the EQUIPPED
    // class when the class tree is on (else his T1 class). With the tree OFF nothing is class-gated (marth Q63,
    // card I6): every flag below is open, as the gambit table leaves it today.
    struct ClassGate {
        float schoolBump[kSchools] = {};   // marth 11-12: mastered casting classes add a small bump at their peak school (ClassCurves::ApplyMastered); 0 = none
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
        // The defaults ARE the shared constants (kDrinkHealthLine, kernel/KTypes.h since G4b; Reposition.h kTouchSpentSec: ClassCurves.cpp asserts it).
        std::uint8_t curveClass = 0xFF;
        float drinkHealthLine = kDrinkHealthLine;   // Generate.cpp: below it with a health potion in stock the Knight guard line is off
        float touchSpentSec = 3.0f;                 // Candidates.cpp: how long after a touch cast he is "backing out"
    };

    // S4: a Light effect live on somebody (iaus/Light.h MayEnd: whose may be ended).
    struct LiveLight { std::uint32_t spell = 0, caster = 0; bool fromItem = false; };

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

    // ── G4c1: PerkRead's two row enums (MOVED VERBATIM from iaus/Snapshot.h, which documents PerkRead; the view's arrays are sized by them) ──
    enum class PerkWeapon : std::uint8_t { OneHand = 0, TwoHand, Bow, Crossbow, kCount };
    enum class PerkArmor : std::uint8_t { Light = 0, Heavy, Shield, kCount };   // APPEND ONLY (logs print the index)
    inline constexpr std::size_t kPerkWeapons = static_cast<std::size_t>(PerkWeapon::kCount);   // the view's row lengths (PerkReadView)
    inline constexpr std::size_t kPerkArmors = static_cast<std::size_t>(PerkArmor::kCount);

}

// ── 2 + 3. The views and the contract ────────────────────────────────────────────────────────────────────────────────────────────────────
// THE SCALAR MEMBERS of each contract, ONE list a type: X(type, name, the host struct's default). The view declares them, the concept checks
// them (the exact type), tools/gpu/dllequiv/ViewOf.h copies them and compares the defaults with the host struct's. Generated once from
// iaus/Snapshot.h's declarations; keep them in the host struct's order.
#define MFO_K_FXKEY_SCALARS(X) \
    X(std::uint32_t, mgef, 0) \
    X(bool, dispelByKeyword, false) \
    /* end */
#define MFO_K_COMBATANT_SCALARS(X) \
    X(std::uint32_t, id, 0) \
    X(float, hp, 0.0f) \
    X(float, hpMax, 0.0f) \
    X(float, mp, 0.0f) \
    X(float, mpMax, 0.0f) \
    X(float, sp, 0.0f) \
    X(float, spMax, 0.0f) \
    X(float, x, 0.0f) \
    X(float, y, 0.0f) \
    X(float, z, 0.0f) \
    X(float, dist, 0.0f) \
    X(float, bodyRadius, 0.0f) \
    X(float, bodyHeight, 0.0f) \
    X(int, level, 1) \
    X(std::uint32_t, targetId, 0) \
    X(bool, targetIsCompanion, false) \
    X(bool, isPlayer, false) \
    X(bool, downed, false) \
    X(bool, paralysed, false) \
    X(bool, fleeing, false) \
    X(bool, blocking, false) \
    X(bool, caster, false) \
    X(bool, rangedWeapon, false) \
    X(bool, swinging, false) \
    X(bool, casting, false) \
    X(bool, healer, false) \
    X(bool, undead, false) \
    X(bool, unholy, false) \
    X(bool, taunted, false) \
    X(bool, tauntedByMe, false) \
    X(bool, outOfMeleeReach, false) \
    X(bool, chaseWaived, false) \
    X(bool, noApproach, false) \
    X(Tri, detectsMe, Tri::Unknown) \
    X(float, hit, 0.0f) \
    X(float, hitsPerSec, 0.0f) \
    X(bool, hitIsMagic, false) \
    X(int, incomingAv, -1) \
    X(float, weaponLeftShare, 0.0f) \
    X(float, armor, 0.0f) \
    X(float, magicResist, 0.0f) \
    X(float, lossPerSec, 0.0f) \
    X(float, grossPerSec, 0.0f) \
    X(float, maxHit, 0.0f) \
    X(bool, beingHealed, false) \
    X(bool, sneaking, false) \
    X(bool, hideRun, false) \
    X(bool, invisible, false) \
    X(bool, sneakClass, false) \
    X(float, darkAgoSec, kInf) \
    X(float, light, -1.0f) \
    X(Tri, inPlayerView, Tri::Unknown) \
    X(Sight, sight, Sight::Unknown) \
    X(Sight, sightEngine, Sight::Unknown) \
    X(float, occludedSec, 0.0f) \
    X(float, occludedSecEngine, 0.0f) \
    X(float, closeSpeed, kInf) \
    X(float, handReach, -1.0f) \
    X(float, faceX, 0.0f) \
    X(float, faceY, 0.0f) \
    X(Tri, sidestepMissed, Tri::Unknown) \
    X(float, shotHitSec, kInf) \
    X(float, followDeg, -1.0f) \
    X(float, blowHitSec, kInf) \
    X(Tri, noticed, Tri::Unknown) \
    /* end */
#define MFO_K_SPELLENTRY_SCALARS(X) \
    X(std::uint32_t, form, 0) \
    X(SpellSource, source, SpellSource::Spell) \
    X(Prune::Nature, nature, Prune::Nature::Unknown) \
    X(Prune::Drop, drop, Prune::Drop::Keep) \
    X(RoleTag, role, RoleTag::None) \
    X(std::int8_t, school, -1) \
    X(int, resistAv, -1) \
    X(float, cost, 0.0f) \
    X(float, reach, 0.0f) \
    X(float, areaUnits, 0.0f) \
    X(float, blastFoeUnits, 0.0f) \
    X(bool, leavesHazard, false) \
    X(bool, selfDelivery, false) \
    X(bool, targetActor, false) \
    X(bool, touch, false) \
    X(bool, twoHanded, false) \
    X(bool, concentration, false) \
    X(bool, undeadOnly, false) \
    X(bool, meleeBuff, false) \
    X(bool, silent, false) \
    X(bool, onClass, true) \
    X(bool, fromMastered, false) \
    X(bool, liveSummon, false) \
    X(std::int32_t, count, 1) \
    X(float, charge, 0.0f) \
    X(bool, charged, true) \
    X(bool, allyRoad, false) \
    X(bool, light, false) \
    X(float, lightRadius, 0.0f) \
    X(float, damage, 0.0f) \
    X(float, heal, 0.0f) \
    X(float, controlSec, 0.0f) \
    X(bool, measured, false) \
    X(float, levelCap, 0.0f) \
    X(bool, poisonType, false) \
    X(float, chargeSec, -1.0f) \
    X(float, dotPerSec, -1.0f) \
    X(float, dotSec, -1.0f) \
    X(float, directDamage, -1.0f) \
    X(float, summonHit, -1.0f) \
    X(float, summonHitsPerSec, -1.0f) \
    X(float, summonHp, -1.0f) \
    X(float, buffArmor, -1.0f) \
    X(float, buffSec, -1.0f) \
    X(float, wardPower, -1.0f) \
    X(bool, hostileArea, false) \
    X(bool, wall, false) \
    /* end */
#define MFO_K_SNAPSHOT_SCALARS(X) \
    X(AreaPicture, areaPicture, AreaPicture::NotApplicable) \
    X(bool, areaPartyOwnedBlock, true) \
    X(std::uint32_t, playerId, 0) \
    X(bool, selfSneaking, false) \
    X(bool, hideRoad, false) \
    X(std::uint32_t, currentTargetId, 0) \
    X(bool, hasBook, false) \
    X(PostureKind, drawn, PostureKind::None) \
    X(bool, meleeInRightHand, false) \
    X(bool, meleeOnly, false) \
    X(bool, handBusyLeft, false) \
    X(bool, handBusyRight, false) \
    X(bool, scrollRoad, false) \
    X(bool, groundRoad, false) \
    X(bool, concealRoad, false) \
    X(bool, concealPoint, false) \
    X(bool, fleeRun, false) \
    X(bool, backOffRoad, false) \
    X(bool, backOffPoint, false) \
    X(bool, stepRoad, false) \
    X(bool, stepPoint, false) \
    X(std::uint32_t, equippedSpellOther, 0) \
    X(std::uint32_t, chosenCast, 0) \
    X(double, touchAgo, -1.0) \
    X(bool, touchSpent, false) \
    X(std::uint32_t, equippedSpell, 0) \
    X(bool, freeEntry, false) \
    X(bool, blockRoad, false) \
    X(bool, spellsHoldPrev, false) \
    X(bool, guardHeld, false) \
    X(bool, bashRoad, false) \
    X(bool, regroupRoad, false) \
    X(bool, mortal, false) \
    X(bool, tauntEnabled, false) \
    X(bool, tauntBusy, false) \
    X(float, tauntReach, 0.0f) \
    X(float, meleeReach, 200.0f) \
    X(float, weaponEdge, 0.0f) \
    X(float, comboEdge, 0.0f) \
    X(float, chaseCap, 4096.0f) \
    X(float, combatSec, 0.0f) \
    X(bool, moveAsk, false) \
    X(bool, decastRoad, false) \
    X(bool, sidestepRoad, false) \
    X(bool, sidestepPoint, false) \
    X(float, sidestepRoom, -1.0f) \
    X(bool, concealReady, true) \
    /* end */
// G4c1: the kit, its potion records and the perk read (iaus/Snapshot.h Kit / PerkRead, iaus/PotionBuff.h PotionBuff / BuffTypeStock). PotionBuff's
// std::string name is left out (a kernel never reads it). An ARRAY row is X(element type, name, extent); the view declares its C array with the
// host's default by hand (a braced default does not pass through a macro argument), and the fuzz compares those defaults too.
#define MFO_K_POTIONBUFF_SCALARS(X) \
    X(std::uint32_t, form, 0) \
    X(std::int32_t, count, 0) \
    X(float, magnitude, 0.0f) \
    X(float, duration, 0.0f) \
    X(int, av, -1) \
    X(bool, active, false) \
    X(float, value, 0.0f) \
    X(std::uint32_t, kindMask, 0) \
    X(std::uint8_t, restoreMask, 0) \
    /* end */
#define MFO_K_BUFFTYPESTOCK_ARRAYS(X) \
    X(std::int32_t, kind, kBuffKinds) \
    X(std::int32_t, skill, kSkillLines) \
    /* end */
#define MFO_K_KIT_SCALARS(X) \
    X(std::int32_t, potionsHealth, 0) \
    X(std::int32_t, potionsStamina, 0) \
    X(std::int32_t, potionsMagicka, 0) \
    X(float, gold, -1.0f) \
    X(std::int32_t, arrows, 0) \
    X(std::int32_t, bolts, 0) \
    X(bool, melee, false) \
    X(bool, silver, false) \
    X(bool, bow, false) \
    X(bool, crossbow, false) \
    X(bool, staff, false) \
    X(bool, staffCharged, false) \
    X(float, precisionWeaponLength, 0.0f) \
    /* end */
#define MFO_K_KIT_ARRAYS(X) \
    X(float, restoreValue, 3) \
    X(float, restoreBestMag, 3) \
    /* end */
#define MFO_K_PERKREAD_SCALARS(X) \
    X(bool, read, false) \
    X(bool, spellsRead, false) \
    X(bool, armorRead, false) \
    X(bool, blockRead, false) \
    X(float, blockPct, 1.0f) \
    /* end */
#define MFO_K_PERKREAD_ARRAYS(X) \
    X(float, weaponDamage, kPerkWeapons) \
    X(float, spellCost, kSchools) \
    X(float, spellMagnitude, kSchools) \
    X(std::uint8_t, spellCount, kSchools) \
    X(bool, dualCast, kSchools) \
    X(float, armorRating, kPerkArmors) \
    /* end */

namespace MFO::Iaus::Kernel {

    // ── the contract ─────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
    // A list member: iterated by range-for (const T& elements), with empty(). The element contract is checked by the type's concept below.
    template <class L>
    concept KList = requires(const L& l) {
        l.begin();
        l.end();
        { l.empty() } -> std::same_as<bool>;
    };
    template <class L>
    using KElem = std::remove_cvref_t<decltype(*std::declval<const L&>().begin())>;
    template <class L, class E>
    concept KListOf = KList<L> && std::same_as<KElem<L>, E>;
    // A (resist actor value, its value) row: std::pair<int, float> on the host, ResistRow in a view.
    template <class R>
    concept ResistRowContract = requires(const R& r) {
        requires std::same_as<decltype(r.first), int>;
        requires std::same_as<decltype(r.second), float>;
    };
    // An ARRAY member (G4c1): a std::array<T, N> on the host, a T[N] in a view. Its element type and its extent are both part of the contract.
    template <class A>
    struct KExtentOf { static constexpr std::size_t value = 0; };   // not an array: matches no extent
    template <class T, std::size_t N>
    struct KExtentOf<T[N]> { static constexpr std::size_t value = N; };
    template <template <class, std::size_t> class A, class T, std::size_t N>
    struct KExtentOf<A<T, N>> { static constexpr std::size_t value = N; };   // std::array<T, N> (no <array> in the subset)
    template <class A>
    using KArrElem = std::remove_cvref_t<decltype(std::declval<const A&>()[0])>;
    template <class A, class E, std::size_t N>
    concept KArrayOf = std::same_as<KArrElem<A>, E> && (KExtentOf<std::remove_cvref_t<A>>::value == N);
    // The snapshot type's own elements (a kernel's local pointer or return type): a Combatant / CombatantView, a SpellEntry / SpellEntryView, the book.
    template <class B>
    using EntryOf = KElem<decltype(std::declval<const B&>().entries)>;
    template <class S>
    using ActorOf = KElem<decltype(std::declval<const S&>().foes)>;
    template <class S>
    using BookOf = std::remove_cvref_t<decltype(std::declval<const S&>().book)>;

    // ── THE MEMBER FUNCTIONS' ONE TEXT (MFO-B1003, G4c1) ──────────────────────────────────────────────────────────────────────────────────
    // Each member function a kernel may call is ONE helper here; the host struct's member (iaus/Snapshot.h, iaus/PotionBuff.h) and the view's
    // member below both call it. TO ADD a member function: a helper here, then a one-line member on each side and a line of the concept.
    // The first element of a_list equal to a_v (std::find's answer as its loop).
    template <class L, class V>
    [[nodiscard]] MFO_HD inline bool Contains(const L& a_list, const V& a_v) {
        for (const auto& x : a_list)
            if (x == a_v) return true;
        return false;
    }
    // Some element of a_list has this id (std::any_of(..., a.id == a_id) as its loop: Light::InParty).
    template <class L>
    [[nodiscard]] MFO_HD inline bool AnyIdIn(const L& a_list, std::uint32_t a_id) {
        for (const auto& a : a_list)
            if (a.id == a_id) return true;
        return false;
    }
    // Combatant::Resist: the value of the first row of this resist actor value, 0 when none.
    template <class L>
    [[nodiscard]] MFO_HD inline float ResistOf(const L& a_rows, int a_av) {
        for (const auto& r : a_rows)
            if (r.first == a_av) return r.second;
        return 0.0f;
    }
    // ── THE TWO RELATIONS OF A FOE TO THE DECIDING ACTOR'S PARTY (marth 2026-12-23: the player is one more companion). A companion is any party
    // member that is not the decider himself, the player one of them. These two are the ONLY readers: no consumer asks "is it the player".
    // The foe's combat target is a companion (the builder's answer, Combatant::targetIsCompanion: a commanded summon of the party counts too).
    template <class C>
    [[nodiscard]] MFO_HD inline bool FoeOnCompanion(const C& a_foe) { return a_foe.targetIsCompanion; }
    // Some companion's combat target is this foe: the allies' own targetId. A companion in bleedout fights nobody.
    template <class S>
    [[nodiscard]] MFO_HD inline bool IsCompanionTarget(const S& a_s, std::uint32_t a_foe) {
        for (const auto& a : a_s.allies)
            if (!a.downed && a.id != a_s.self.id && a.targetId != 0 && a.targetId == a_foe) return true;
        return false;
    }
    // SpellEntry::FoeUnits: the radius foes are counted in (a self blast's own foe radius when it has one).
    [[nodiscard]] MFO_HD inline float FoeUnitsOf(bool a_selfDelivery, float a_blastFoeUnits, float a_areaUnits) {
        return a_selfDelivery && a_blastFoeUnits > 0.0f ? a_blastFoeUnits : a_areaUnits;
    }
    // SpellEntry::AllyRoadTo: a proxy road serves this recipient.
    template <class L>
    [[nodiscard]] MFO_HD inline bool AllyRoadOf(bool a_allyRoad, const L& a_allyRoadOn, std::uint32_t a_id) {
        return a_allyRoad || Contains(a_allyRoadOn, a_id);
    }
    // BuffTypeStock::Of (iaus/PotionBuff.h documents the stock): his potions of one buff type, FortifySkill per skill line. a_kind / a_skill: the
    // rows (std::array on the host, C arrays in a view).
    template <class KindRow, class SkillRow>
    [[nodiscard]] MFO_HD inline std::int32_t BuffTypeStockOf(const KindRow& a_kind, const SkillRow& a_skill, BuffKind a_k, int a_skillAv) {
        const auto i = static_cast<std::size_t>(a_k);
        if (i >= kBuffKinds) return 0;
        if (a_k != BuffKind::FortifySkill) return a_kind[i] > 0 ? a_kind[i] : 0;
        const int av = BaseSkillAv(a_skillAv);
        if (av < 0) return 0;
        const std::int32_t n = a_skill[static_cast<std::size_t>(av - 6)];
        return n > 0 ? n : 0;
    }

#define MFO_K_REQ(T, n, d) requires std::same_as<decltype(c.n), T>;
#define MFO_K_REQ_ARR(T, n, N) requires KArrayOf<decltype(c.n), T, N>;
    template <class F>
    concept FxKeyContract = requires(const F& c) {
        MFO_K_FXKEY_SCALARS(MFO_K_REQ)
        requires KListOf<decltype(c.keywords), std::uint32_t>;
    };
    template <class C>
    concept CombatantContract = requires(const C& c, int av) {
        MFO_K_COMBATANT_SCALARS(MFO_K_REQ)
        requires KList<decltype(c.liveFx)> && FxKeyContract<KElem<decltype(c.liveFx)>>;
        requires KListOf<decltype(c.lights), LiveLight>;
        requires KList<decltype(c.resists)> && ResistRowContract<KElem<decltype(c.resists)>>;
        { c.Resist(av) } -> std::same_as<float>;
    };
    template <class E>
    concept SpellEntryContract = requires(const E& c, std::uint32_t id) {
        MFO_K_SPELLENTRY_SCALARS(MFO_K_REQ)
        requires KListOf<decltype(c.activeOn), std::uint32_t>;
        requires KList<decltype(c.lingerFx)> && FxKeyContract<KElem<decltype(c.lingerFx)>>;
        requires KList<decltype(c.fx)> && FxKeyContract<KElem<decltype(c.fx)>>;
        requires KListOf<decltype(c.allyRoadOn), std::uint32_t>;
        requires KList<decltype(c.buffResists)> && ResistRowContract<KElem<decltype(c.buffResists)>>;
        { c.FoeUnits() } -> std::same_as<float>;
        { c.AllyRoadTo(id) } -> std::same_as<bool>;
    };
    // G4c1: the kit and the perk read.
    template <class P>
    concept PotionBuffContract = requires(const P& c) {
        MFO_K_POTIONBUFF_SCALARS(MFO_K_REQ)
    };
    template <class T>
    concept BuffTypeStockContract = requires(const T& c, BuffKind k, int av) {
        MFO_K_BUFFTYPESTOCK_ARRAYS(MFO_K_REQ_ARR)
        { c.Of(k, av) } -> std::same_as<std::int32_t>;
    };
    template <class K>
    concept KitContract = requires(const K& c) {
        MFO_K_KIT_SCALARS(MFO_K_REQ)
        MFO_K_KIT_ARRAYS(MFO_K_REQ_ARR)
        requires PotionBuffContract<KArrElem<decltype(c.buff)>> && (KExtentOf<std::remove_cvref_t<decltype(c.buff)>>::value == kBuffKinds);
        requires KArrayOf<decltype(c.skillBuff), KArrElem<decltype(c.buff)>, kSkillLines>;
        requires KArrayOf<decltype(c.restoreFood), KArrElem<decltype(c.buff)>, 3>;
        requires BuffTypeStockContract<std::remove_cvref_t<decltype(c.buffTypes)>>;
    };
    template <class P>
    concept PerkReadContract = requires(const P& c) {
        MFO_K_PERKREAD_SCALARS(MFO_K_REQ)
        MFO_K_PERKREAD_ARRAYS(MFO_K_REQ_ARR)
    };
    template <class B>
    concept BookContract = requires(const B& c) {
        requires KList<decltype(c.entries)> && SpellEntryContract<KElem<decltype(c.entries)>>;
        requires KitContract<std::remove_cvref_t<decltype(c.kit)>>;
    };
    // The snapshot.
    template <class S>
    concept SnapContract = requires(const S& c) {
        MFO_K_SNAPSHOT_SCALARS(MFO_K_REQ)
        requires CombatantContract<std::remove_cvref_t<decltype(c.self)>>;
        requires KList<decltype(c.foes)> && CombatantContract<KElem<decltype(c.foes)>>;
        requires KList<decltype(c.allies)> && CombatantContract<KElem<decltype(c.allies)>>;
        requires KListOf<decltype(c.areaActors), AreaActor>;
        requires BookContract<std::remove_cvref_t<decltype(c.book)>>;
        requires KListOf<decltype(c.willWork), SpellTargetNote>;
        requires KListOf<decltype(c.liveStreams), SpellTargetNote>;
        requires std::same_as<std::remove_cvref_t<decltype(c.buffRoles)>, BuffRoles>;
        requires PerkReadContract<std::remove_cvref_t<decltype(c.perks)>>;
        // the view's members and the host's are the same kind of thing: self is one actor, not a list
        requires std::same_as<std::remove_cvref_t<decltype(c.self)>, KElem<decltype(c.foes)>>;
        requires std::same_as<KElem<decltype(c.foes)>, KElem<decltype(c.allies)>>;
    };
#undef MFO_K_REQ

    // ── the views ────────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
#define MFO_K_DECL(T, n, d) T n = d;
    struct ResistRow { int first = 0; float second = 0.0f; };

    struct FxKeyView {
        MFO_K_FXKEY_SCALARS(MFO_K_DECL)
        Kern::KSpan<const std::uint32_t> keywords;
    };

    struct CombatantView {
        MFO_K_COMBATANT_SCALARS(MFO_K_DECL)
        Kern::KSpan<const FxKeyView> liveFx;
        Kern::KSpan<const LiveLight> lights;
        Kern::KSpan<const ResistRow> resists;
        [[nodiscard]] MFO_HD float Resist(int a_av) const { return ResistOf(resists, a_av); }   // Combatant::Resist: the one text (ResistOf)
    };

    struct SpellEntryView {
        MFO_K_SPELLENTRY_SCALARS(MFO_K_DECL)
        Kern::KSpan<const std::uint32_t> activeOn;
        Kern::KSpan<const FxKeyView> lingerFx;
        Kern::KSpan<const FxKeyView> fx;
        Kern::KSpan<const std::uint32_t> allyRoadOn;
        Kern::KSpan<const ResistRow> buffResists;
        [[nodiscard]] MFO_HD float FoeUnits() const { return FoeUnitsOf(selfDelivery, blastFoeUnits, areaUnits); }               // SpellEntry::FoeUnits
        [[nodiscard]] MFO_HD bool AllyRoadTo(std::uint32_t a_id) const { return AllyRoadOf(allyRoad, allyRoadOn, a_id); }          // SpellEntry::AllyRoadTo
    };

    // G4c1: the kit and the perk read. The host's std::array rows are C arrays here, with the host's defaults.
    struct PotionBuffView {
        MFO_K_POTIONBUFF_SCALARS(MFO_K_DECL)
    };
    struct BuffTypeStockView {
        std::int32_t kind[kBuffKinds] = {};
        std::int32_t skill[kSkillLines] = {};
        [[nodiscard]] MFO_HD std::int32_t Of(BuffKind a_k, int a_skillAv) const { return BuffTypeStockOf(kind, skill, a_k, a_skillAv); }   // BuffTypeStock::Of
    };
    struct KitView {
        MFO_K_KIT_SCALARS(MFO_K_DECL)
        PotionBuffView    buff[kBuffKinds] = {};
        BuffTypeStockView buffTypes;
        PotionBuffView    skillBuff[kSkillLines] = {};
        float             restoreValue[3] = {};
        float             restoreBestMag[3] = {};
        PotionBuffView    restoreFood[3] = {};
    };
    struct PerkReadView {
        MFO_K_PERKREAD_SCALARS(MFO_K_DECL)
        float        weaponDamage[kPerkWeapons] = { 1.0f, 1.0f, 1.0f, 1.0f };
        float        spellCost[kSchools] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
        float        spellMagnitude[kSchools] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
        std::uint8_t spellCount[kSchools] = {};
        bool         dualCast[kSchools] = {};
        float        armorRating[kPerkArmors] = { 1.0f, 1.0f, 1.0f };
    };

    struct BookView {
        Kern::KSpan<const SpellEntryView> entries;
        KitView                           kit;
    };

    struct SnapView {
        CombatantView                     self;
        Kern::KSpan<const CombatantView>  foes;
        Kern::KSpan<const CombatantView>  allies;
        Kern::KSpan<const AreaActor>      areaActors;
        BookView                          book;
        Kern::KSpan<const SpellTargetNote> willWork;
        Kern::KSpan<const SpellTargetNote> liveStreams;
        BuffRoles                         buffRoles;
        PerkReadView                      perks;
        MFO_K_SNAPSHOT_SCALARS(MFO_K_DECL)
    };
#undef MFO_K_DECL
#undef MFO_K_REQ_ARR

    static_assert(FxKeyContract<FxKeyView>, "FxKeyView breaks the FxKey contract");
    static_assert(CombatantContract<CombatantView>, "CombatantView breaks the Combatant contract");
    static_assert(SpellEntryContract<SpellEntryView>, "SpellEntryView breaks the SpellEntry contract");
    static_assert(PotionBuffContract<PotionBuffView>, "PotionBuffView breaks the PotionBuff contract");
    static_assert(BuffTypeStockContract<BuffTypeStockView>, "BuffTypeStockView breaks the BuffTypeStock contract");
    static_assert(KitContract<KitView>, "KitView breaks the Kit contract");
    static_assert(PerkReadContract<PerkReadView>, "PerkReadView breaks the PerkRead contract");
    static_assert(BookContract<BookView>, "BookView breaks the Book contract");
    static_assert(SnapContract<SnapView>, "SnapView breaks the Snapshot contract");
    // a view is plain data: a slot world copies it, a GPU build uploads it
    static_assert(std::is_trivially_copyable_v<FxKeyView> && std::is_trivially_copyable_v<CombatantView> && std::is_trivially_copyable_v<SpellEntryView>
                  && std::is_trivially_copyable_v<SnapView> && std::is_trivially_copyable_v<ClassGate>, "a kernel view is trivially copyable");
    static_assert(std::is_trivially_copyable_v<PotionBuffView> && std::is_trivially_copyable_v<BuffTypeStockView> && std::is_trivially_copyable_v<KitView>
                  && std::is_trivially_copyable_v<PerkReadView> && std::is_trivially_copyable_v<BuffRoles> && std::is_trivially_copyable_v<WorthTable>,
                  "a kernel view is trivially copyable (G4c1)");

}

// ── 4. The snapshot readers that were free functions of iaus/Snapshot.h (MOVED as templates over the contract, G4c1) ───────────────────────────
// The same names in the same namespace, so every caller is unchanged. The only changes: MFO_HD; the template heads (each FxKey / Kit / PerkRead
// parameter is its contract's type); FxReplaces' std::find(...) != end -> Kernel::Contains (the same first-match answer); KitBuffOf returns
// `const auto&` (the kit's own record type) and its loop's `const PotionBuff&` -> `const auto&`.
namespace MFO::Iaus {

    // True when the effect `a_ask` would replace the live effect `a_live` (rule a, or rule b); a_byKeyword reports which fired.
    // (iaus/Snapshot.h's FxKey documents the engine's two "replaces" rules.)
    template <Kernel::FxKeyContract A, Kernel::FxKeyContract L>
    MFO_HD inline bool FxReplaces(const A& a_ask, const L& a_live, bool& a_byKeyword) {
        a_byKeyword = false;
        if (a_ask.mgef != 0 && a_ask.mgef == a_live.mgef) return true;
        if (!a_ask.dispelByKeyword) return false;
        for (const auto k : a_ask.keywords)
            if (Kernel::Contains(a_live.keywords, k)) { a_byKeyword = true; return true; }
        return false;
    }

    // True when EVERY effect in a_ask would merely replace a live effect of a_live (an empty side is never "replaced").
    template <class LA, class LL>
        requires Kernel::KList<LA> && Kernel::FxKeyContract<Kernel::KElem<LA>> && Kernel::KList<LL> && Kernel::FxKeyContract<Kernel::KElem<LL>>
    MFO_HD inline bool FxAllReplaced(const LA& a_ask, const LL& a_live) {
        if (a_ask.empty() || a_live.empty()) return false;
        for (const auto& a : a_ask) {
            bool any = false, kw = false;
            for (const auto& l : a_live) if (FxReplaces(a, l, kw)) { any = true; break; }
            if (!any) return false;
        }
        return true;
    }

    // WHAT HIS PERKS ARE WORTH TO A CAST OF ONE SCHOOL, as the consideration input of Cons::BoostSpellPerks: the share of the cast's worth the perks
    // pay for, 1 - (cost multiplier / magnitude multiplier). 0 = no perk in the school (or they make it worse), 0.5 = the perks double what a point of
    // magicka buys. < 0 = NOT KNOWN (group not read, no school, or no spell of the school was asked): the consideration is then not applicable.
    template <Kernel::PerkReadContract P>
    [[nodiscard]] MFO_HD inline float PerkSpellEdge(const P& a_p, int a_school) {
        if (!a_p.spellsRead || a_school < 0 || static_cast<std::size_t>(a_school) >= kSchools) return -1.0f;
        const auto i = static_cast<std::size_t>(a_school);
        if (a_p.spellCount[i] == 0) return -1.0f;
        const float c = a_p.spellCost[i], m = a_p.spellMagnitude[i];
        if (!(c >= 0.0f) || !(m > 0.0f) || c > 1.0e6f || m > 1.0e6f) return -1.0f;   // NaN, negative or absurd: a reader fault is "not known", never a score
        const float per = (std::max)(c, 0.05f) / m;   // a free spell is floored, so the edge never reaches 1
        return per >= 1.0f ? 0.0f : 1.0f - per;
    }

    // THE PER-TYPE UNLOCK (WorthTable "BUFF TYPES"; marth 11-30: "above 3 of one type unlocks that type"): the buff type of a kind (FortifySkill: of
    // a_skillAv's line) is open when it is useful to what his class uses (PotionBuff.h BuffUseful over BuffRolesFor's answer) and he holds more potions
    // of it than the reserve (ConsumableWorth.h BuffTypeUnlocked). Generate.cpp BuffPotions and the sim's drink split call this, nothing else decides it.
    template <Kernel::KitContract K>
    [[nodiscard]] MFO_HD inline bool BuffTypeOpen(const K& a_kit, BuffKind a_k, int a_skillAv, const BuffRoles& a_roles, const WorthTable& a_t) {
        return BuffUseful(a_k, a_skillAv, a_roles) && BuffTypeUnlocked(a_kit.buffTypes.Of(a_k, a_skillAv), a_t);
    }
    // The kit record a DrinkBuff candidate's potion came from (review N2): a FortifySkill candidate is per skill line (Kit::skillBuff), every other kind
    // is Kit::buff. Falls back to the kind's record when no line holds the form.
    template <Kernel::KitContract K>
    [[nodiscard]] MFO_HD inline const auto& KitBuffOf(const K& a_kit, std::size_t a_kind, std::uint32_t a_form) {
        if (a_kind == static_cast<std::size_t>(BuffKind::FortifySkill) && a_form != 0)
            for (const auto& p : a_kit.skillBuff) if (p.form == a_form && p.count > 0) return p;
        return a_kit.buff[a_kind < kBuffKinds ? a_kind : 0];
    }

}
