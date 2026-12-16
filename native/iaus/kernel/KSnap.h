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
//       BookView         <-> Book         (entries: KSpan; kit: G4c)
//       SnapView         <-> Snapshot     (self; foes, allies, areaActors, book, willWork, liveStreams; buffRoles, perks: G4c)
//  3. THE CONTRACT: one concept per type (FxKeyContract, CombatantContract, SpellEntryContract, SnapContract) = the members a templated kernel may
//     read, each with its exact type, plus the member functions it may call (Combatant::Resist, SpellEntry::FoeUnits / AllyRoadTo). A kernel
//     template is constrained by it (template <CombatantContract C>); iaus/Snapshot.h static_asserts that the DLL's own structs satisfy it and this
//     file that the views do, so a member renamed, retyped or added on one side only is a COMPILE error, never a silent drift. The scalar members of
//     each contract are ONE list (the MFO_K_*_SCALARS X-lists below): the view's declaration and the concept both expand it.
//     LISTS: a kernel reads a list member only by range-for, begin() / end() and empty() (size() is size_t on a std::vector and int on a KSpan).
//
// TO ADD A MEMBER a kernel reads: the host struct (iaus/Snapshot.h) AND one row of the matching X-list here (type, name, the host's default). A list:
// the host's vector + the view's KSpan member + one line of the concept. G4c adds Kit, PerkRead, BuffRoles (PotionBuff) as kernel POD, then
// BookView::kit, SnapView::buffRoles and SnapView::perks.
// The host -> view builder lives with its only user today, the DLL-equivalence fuzz (tools/gpu/dllequiv/ViewOf.h); a slot world builds its views
// from its own arrays (G6a).
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KPrune.h"   // Prune::Nature, Prune::Drop (SpellEntry)
#include "iaus/kernel/KTypes.h"

#include <concepts>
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
    X(bool, targetIsAlly, false) \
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
    X(std::uint32_t, playerTargetId, 0) \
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

#define MFO_K_REQ(T, n, d) requires std::same_as<decltype(c.n), T>;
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
    // The snapshot. G4c adds book.kit, buffRoles and perks (Kit / BuffRoles / PerkRead as kernel POD first).
    template <class S>
    concept SnapContract = requires(const S& c) {
        MFO_K_SNAPSHOT_SCALARS(MFO_K_REQ)
        requires CombatantContract<std::remove_cvref_t<decltype(c.self)>>;
        requires KList<decltype(c.foes)> && CombatantContract<KElem<decltype(c.foes)>>;
        requires KList<decltype(c.allies)> && CombatantContract<KElem<decltype(c.allies)>>;
        requires KListOf<decltype(c.areaActors), AreaActor>;
        requires KList<decltype(c.book.entries)> && SpellEntryContract<KElem<decltype(c.book.entries)>>;
        requires KListOf<decltype(c.willWork), SpellTargetNote>;
        requires KListOf<decltype(c.liveStreams), SpellTargetNote>;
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
        // Combatant::Resist, the same loop
        [[nodiscard]] MFO_HD float Resist(int a_av) const {
            for (const auto& r : resists)
                if (r.first == a_av) return r.second;
            return 0.0f;
        }
    };

    struct SpellEntryView {
        MFO_K_SPELLENTRY_SCALARS(MFO_K_DECL)
        Kern::KSpan<const std::uint32_t> activeOn;
        Kern::KSpan<const FxKeyView> lingerFx;
        Kern::KSpan<const FxKeyView> fx;
        Kern::KSpan<const std::uint32_t> allyRoadOn;
        Kern::KSpan<const ResistRow> buffResists;
        // SpellEntry::FoeUnits, the same expression
        [[nodiscard]] MFO_HD float FoeUnits() const { return selfDelivery && blastFoeUnits > 0.0f ? blastFoeUnits : areaUnits; }
        // SpellEntry::AllyRoadTo: std::find's answer, as a loop
        [[nodiscard]] MFO_HD bool AllyRoadTo(std::uint32_t a_id) const {
            if (allyRoad) return true;
            for (const std::uint32_t r : allyRoadOn)
                if (r == a_id) return true;
            return false;
        }
    };

    struct BookView {
        Kern::KSpan<const SpellEntryView> entries;
        // kit: G4c
    };

    struct SnapView {
        CombatantView                     self;
        Kern::KSpan<const CombatantView>  foes;
        Kern::KSpan<const CombatantView>  allies;
        Kern::KSpan<const AreaActor>      areaActors;
        BookView                          book;
        Kern::KSpan<const SpellTargetNote> willWork;
        Kern::KSpan<const SpellTargetNote> liveStreams;
        MFO_K_SNAPSHOT_SCALARS(MFO_K_DECL)
        // buffRoles, perks: G4c
    };
#undef MFO_K_DECL

    static_assert(FxKeyContract<FxKeyView>, "FxKeyView breaks the FxKey contract");
    static_assert(CombatantContract<CombatantView>, "CombatantView breaks the Combatant contract");
    static_assert(SpellEntryContract<SpellEntryView>, "SpellEntryView breaks the SpellEntry contract");
    static_assert(SnapContract<SnapView>, "SnapView breaks the Snapshot contract");
    // a view is plain data: a slot world copies it, a GPU build uploads it
    static_assert(std::is_trivially_copyable_v<FxKeyView> && std::is_trivially_copyable_v<CombatantView> && std::is_trivially_copyable_v<SpellEntryView>
                  && std::is_trivially_copyable_v<SnapView> && std::is_trivially_copyable_v<ClassGate>, "a kernel view is trivially copyable");

}
