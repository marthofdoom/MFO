#pragma once
// native/iaus/kernel/KTypes.h -- the scorer's POD types in the KERNEL SUBSET (GPU slice G3, Docs/research/2026-12/gpu-sim-plan.md 4 and 8).
// MOVED VERBATIM from iaus/Core.h and iaus/Iaus_internal.h (same names, same namespaces, same members in the same order), so every includer of
// Core.h sees exactly what it saw before. Two changes of form only: Curve::px / py are float[6] (they were std::array<float, 6>: the subset has
// no std::array; same layout, every reader indexes them), and the scorer's part of a Candidate is CandidateCore (Candidate derives from it and
// adds the two display names, iaus/Core.h). Profile's two override rows are ProfileWeight / ProfileCurve here (Profile::WeightOverride /
// CurveOverride name them). One text for MSVC (the DLL), g++ (the CPU sim) and hipcc (the GPU sim): tools/gpu/klint.py and kcheck.sh gate it.
// The APPEND-ONLY rule of each enum is unchanged (the values are in log lines, the Cooldowns id and the tuning files).
#include "iaus/kernel/KCore.h"

#include <array>   // Mind::recent
#include <cstddef>
#include <cstdint>
#include <limits>

namespace MFO::Iaus {

    inline constexpr float kInf = std::numeric_limits<float>::infinity();
    inline constexpr std::uint8_t kGuardLineFoes = 2;   // Q-S-5: taunted foes on the Knight line from which the guard outranks his blows
    inline constexpr float kDrinkHealthLine = 0.34f;     // Cons::DrinkNeed's midpoint (Catalogue.cpp Logi(-11, 0.34)): below it a health potion is a real option
                                                         // (MOVED from iaus/Core.h, GPU G4b: ClassGate's default reads it)
    inline constexpr float kDyingSec = 5.0f;             // the player with less than this to live is dying (Cons::BoostPlayerDying, FoeIn::onDyingPlayer)

    // ── Identity ─────────────────────────────────────────────────────────────────────────────────────────
    // Action families (design section 2). APPEND ONLY: the value is in log lines I9 parses and in the
    // Cooldowns id (CooldownId, iaus/Core.h), so a renumber would make old logs lie.
    enum class Family : std::uint8_t {
        Attack = 0,
        PowerAttack,
        Taunt,
        Sneak,        // act.sneak exists (card G1, IausSource maps it): scored, never generated today
        Retreat,
        DrinkHealth,
        DrinkStamina,
        DrinkMagicka,
        Posture,      // the weapon-category layer (design 1.2), scored by DecidePosture, never by Decide
        CastOffense,
        CastControl,
        CastHeal,
        CastBuff,
        CastSummon,
        CastWard,
        Scroll,       // uses the set of Candidate::scrollOf (Offense / Heal / Buff) with the scroll terms
        Exploit,      // the act.exploit gambit row (I3): the offense set with exploit at w 2.0
        Regroup,      // close on the player or a healer WHILE FIGHTING (Harbinger ch.24 combat approach). Generated only
                      // once that road has its MFO client (Snapshot::regroupRoad), never today
        GiveGround,   // step back from a foe he cannot trade with, still facing it (needs the Harbinger point-centred combat
                      // area: Snapshot::groundRoad). Lab only until that road exists
        Block,        // raise the guard against a swing that is coming (needs the Harbinger leaf promote: Snapshot::blockRoad)
        Bash,         // bash a foe in reach, first of all one that is charging a spell (same road: Snapshot::bashRoad)
        Disengage,    // card G3: a sneak class a foe has found runs to a point no foe can see and crouches there (the H3
                      // disengage drive, Concealment.cpp). Generated only behind Snapshot::concealRoad with a point known
        BackOff,      // batch I (H4 + Mercenary): a short H3 run to a point farther from the foes, then he fights on. A mage inside the
                      // minimum range of his equipped spell, or a Mercenary two or more foes press. Behind Snapshot::backOffRoad + a point
        Step,         // batch I item 5 (gap G18): hidden with no blow ready, a short quiet H3 run toward a foe that does not detect him,
                      // to gain a strike (blade) or a line of fire (bow) and stay hidden. Behind Snapshot::stepRoad + a point
        DrinkBuff,    // feat/buff-potions (ClickUp 1dfcuabd18f): a carried potion whose effect is not a restore (resist, fortify, regen,
                      // invisibility). One candidate per kind he carries (iaus/PotionBuff.h); Candidate::form = the potion, Facts::buffKind = the kind
        Decast,       // S4 (iaus/Light.h): end a light of ours on somebody who wants the dark. form = the light spell, target = who wears it. Generated only behind
                      // Snapshot::decastRoad (never today)
        Sidestep,     // K1 (kernel/KSidestep.h, movement-plan.md 3.2): one step across the line of a foe that is on him or aims at him, shooting while he moves. Whoever holds a bow, a
                      // crossbow, a staff or a ranged spell. Generated only behind Snapshot::sidestepRoad + a point (never today). target = the foe
        kCount
    };
    inline constexpr std::size_t kFamilies = static_cast<std::size_t>(Family::kCount);

    // The posture layer's weapon categories. Bow covers bow and crossbow; Staff counts as ranged for mages
    // (kStaff) but has its own charge veto.
    enum class PostureKind : std::uint8_t { None = 0, Melee, Bow, Staff, Silver };

    // What a class profile's row bump (section 4.9) narrows to: the row's SpellRole for spells, the weapon
    // category for postures. APPEND ONLY (I8 data indexes it).
    enum class RoleTag : std::uint8_t {
        None = 0, Fire, Frost, Shock, OtherDamage, Heal, Buff, Ward, Summon, Control,
        Melee, Ranged, Staff, Silver,
        kCount
    };
    inline constexpr std::size_t kRoleTags = static_cast<std::size_t>(RoleTag::kCount);

    enum class Sight : std::uint8_t { None = 0, Visible, Unknown, Occluded };   // None = not a sighted action
    enum class Tri : std::uint8_t { Unknown = 0, Yes, No };                     // Unknown always PASSES

    // ── Considerations (design section 3) ────────────────────────────────────────────────────────────────
    // APPEND ONLY (Tuning::curve is indexed by it; [iaus-why] prints its name).
    enum class Cons : std::uint8_t {
        // shared (3.1)
        RangeMelee = 0, RangeSpell, Los, FoeThreat, FoeOnMe,
        OnPlayerRetired,    // was "the foe is on the player": nobody is on the player apart from the party now (marth 2026-12-23). The input reads
                            // false for every foe, which is what a foe on an ally always read in the sets that carry it; the slot keeps the index
        FoeOnCompanion, CompanionTarget, CurrentTarget,
        FoeFinish, Affordable, MpReserve, CooldownHard, CooldownSoft, Variety, WillWork, TargetCond, AlreadyActive,
        HandFree, SplashSafe, Exploit, ClassFit,
        // per action (3.2)
        FoeBlocking, SelfStamina, FoeStronger, FoeTaunted, TauntSelfHp, Unseen, FightStart, RetreatHp,
        NoHealRetreat, DisengageClass, DrinkNeed, Stock, NoHealDrink, PostureRanged, PostureMelee, Ammo,
        StaffCharge, MeleeReach, Unholy, MundaneVsUnholy, ClassWeapon, AreaValue, FoeControlled, FoeCountControl, HealNeed,
        HealReach, BuffEarly, BuffMelee, SummonLive, SummonFoes, WardCaster, WardHp, ScrollStock, ScrollMpLow, FoeEngaged,
        // multipliers (> 1 when the fact holds; outside the compensated product)
        BoostCaster, BoostDowned, BoostOutnumbered,
        // estimates (iaus/Estimate.h, the damage-estimate part of card I8). Each one is NOT APPLICABLE while its
        // inputs are unmeasured, so a follower without estimates scores exactly as before.
        DamageValue,        // this spell's expected damage on this target against his best option on it
        Overkill,           // the target's remaining health against that expected damage
        TauntSurvive,       // seconds he would live with this foe on him as well
        RetreatDanger,      // low health, or seconds to live at the present incoming damage
        HealSize,           // how much of the heal the recipient can use
        BoostPlayerDying,   // multiplier: the player has seconds to live
        BoostRecipientDying,   // multiplier: the heal's recipient has seconds to live
        RangeChase,         // ruling Q70: a melee ATTACK names a target anywhere in chase range (distance shades, the cap vetoes)
        BoostControlled,    // multiplier: a blow on a foe that cannot answer (PARALYSED only: Facts::foeHelpless)
        TauntChance,        // ruling Q69: the stat-based chance this taunt works on this foe
        HealClaimed,        // another follower's heal is already in flight on this recipient
        HealUrgency,        // seconds the recipient has left at the damage he is taking
        ControlWorth,       // how long this control holds the foe, and how much of the foe is left to hold
        MagickaBuys,        // magicka potion: the casts the fight still asks of him
        RangeTaunt,         // the taunt's reach: inside it every distance is the same (a shout, not an aimed cast)
        MortalTaunt,        // multiplier (<= 1): a follower who dies for good does not pull a foe he cannot outlast
        BoostMortalDanger,  // multiplier: a follower who dies for good backs off / drinks sooner
        PostureTrade,       // the melee category: seconds he lives at the damage coming in (do not draw steel to trade with a brute)
        RegroupNeed,        // regroup: the player is being killed, or he is and the anchor is away from it, or he is hurt and it heals
        RegroupFar,         // regroup: how far the anchor is (already beside it = nothing to do)
        GroundNeed,         // give ground: he is being beaten by something he cannot trade with, or it is closing on a ranged fighter
        BlockNeed,          // block: a foe's swing at him is in the air, and how much it matters
        BashNeed,           // bash: the foe is charging a spell (an interrupt), else it is on him
        BoostStrike,        // multiplier: a weapon blow on a foe that does not detect him while he sneaks (G2 Layer 1: the engine's own sneak attack)
        HoldStill,          // gate: the hold row (G2 Layer 1) stands only while no blow from stealth is ready
        DisengageNeed,      // disengage (card G3): a sneak class = the share of the foes that have found him; any other class = the
                            // retreat's own RetreatDanger (low health under threat)
        BoostFleeHeal,      // multiplier: a heal or a health potion for HIMSELF while a non-sneak flee runs (heal as soon as possible)
        BackOffNeed,        // back off (batch I): a mage = how far inside the minimum range of his equipped spell a foe on him stands;
                            // a Mercenary = how many foes press him (two or more)
        BoostGuardLine,     // multiplier x2.0 (APPENDED, Q-S-5): the Knight line holds two or more taunted foes and a swing at him is in the air:
                            // the guard outranks his own blows (marth: the line blocks at least 60% of the attacks aimed at it then)
        BuffThreat,         // buff potion (resist kinds): the share of the foes whose incoming element is the one this potion resists
        BuffStealth,        // buff potion (invisibility): gate, he sneaks or is a sneak class (stealth intent)
        BoostBuffThreat,    // multiplier (APPENDED, batch 3 "sim decides the edge"): a buff cast, by the foes in the fight (x = min(foes, 4) / 4).
                            // Ships FLAT 1.0 at every x (bit-identical); a class row's curve override is the searched knob (iaus-sim-v2.md 35)
        BoostPosturePerks,  // multiplier (APPENDED, batch 3 part C): a weapon posture by its side's share of his weapon-damage perk multipliers (Facts::perkShare).
                            // Ships FLAT 1.0 (bit-identical); NOT APPLICABLE while Snapshot::perks is unread (the game today)
        ConsumableWorth,    // (APPENDED, feat/consumables, marth 2026-11-13): is this potion / food worth its gold, needed enough here to win (iaus/ConsumableWorth.h).
                            // NOT APPLICABLE (flat-safe) while Facts::consumableWorth < 0; a veto below WorthTable::floor
        BoostSpellPerks,    // multiplier (APPENDED, ClickUp 1dfcuabd2pk, marth 11-12 "what spells to use ... it needs to read perks like potions"): a spell
                            // cast by what his perks do for that spell's SCHOOL (Facts::spellPerkEdge = 1 - cost multiplier / magnitude multiplier,
                            // iaus/Snapshot.h PerkSpellEdge). NOT APPLICABLE while Snapshot::perks.spellsRead is false (the sim today) or the cast is a scroll / staff
        HandLost,           // (APPENDED, ClickUp 1dfcuabd22x, field 11-12 Auri): a CONCENTRATION buff / ward holds his left hand for the whole channel, so a weapon that
                            // needs that hand (bow, crossbow, two-hander) is put away. x = the share of the top foe's current health his weapon would have dealt in
                            // that time (Facts::handLost, iaus/Generate.cpp HandLostShare). NOT APPLICABLE (bit-identical) for any other candidate, a fire-and-forget
                            // spell, a follower whose weapon does not need that hand, or while his weapon damage is unmeasured
        HealRate,           // (APPENDED, field 11-17b Jesper "when he does choose to heal it's a weak spell"): a heal by what it MENDS PER SECOND of cast against his BEST castable
                            // heal on that recipient (Facts::healRate / Facts::bestHealRate, the bestDamage pattern): heals are ranked among themselves and healing as a family is never
                            // penalised. HealSize stays the overheal brake (a heal bigger than the missing health). NOT APPLICABLE while the heal is unmeasured
        // MOVEMENT (S1, movement-plan.md): considerations over a (action, SPOT) pair, scored by Spots.cpp ScoreSpot from SpotFacts, in no
        // action family's own set. Every curve is linear / piecewise / boolean (no exp, no pow): gcc and MSVC must rank alike.
        SpotPath,           // seconds of walking to the spot
        SpotSight,          // the target sees the spot (an engine ray's answer). Unknown = NOT APPLICABLE, never clear
        SpotExposure,       // the share of his threats (those answered) that see the spot
        SpotFireLine,       // no ally's body in the lane from the spot to the target
        SpotRange,          // the action's range band at the spot
        SpotPathExposed,    // seconds of the walk a threat can see
        SpotExits,          // routes out that do not lead through a foe
        SpotAllyDist,       // distance to the nearest ally's chosen place
        SpotHostileArea,    // the spot lies in an active hostile area
        SpotLeash,          // distance to the anchor / the leash. Past 1: veto
        SpotClimb, SpotDrop,   // height gained / lost on the way
        SpotDetected,       // how detected he would be there (S4 fills it: not applicable until then)
        SpotLight,          // how lit the spot is, for a member who wants the dark (input hook: PartyPicture::light)
        SpotFoeReach,       // melee: can he walk to the target at all
        SpotLane,           // his body or lane crosses another member's chosen lane
        SpotPortalBusy,     // the walk goes through a doorway another member's chosen place stands in
        SpotServes,         // a movement action (retreat, regroup ...) served by a spot (1) or by standing still (0)
        BoostSpotCover,     // multiplier: from the spot he sees a foe that threatens an ally who has his place (cover each other)
        SpotRegionTrust,    // (APPENDED, S3) how far the mesh round the spot is trusted (iaus/EnvTrust.h): 1 doubted, 2 distrusted. NOT APPLICABLE while trusted
        SpotPathTrust,      // (APPENDED, S3) ... and the walk to it
        // LIGHT (APPENDED, S4, iaus/Light.h). NOT APPLICABLE while its fact is unread (the game until G6).
        LightVeto,          // gate: a light buff on somebody who wants the dark
        LightNeed,          // a light buff: how dark it is where the recipient stands (the level). Past the curve's zero: he is lit already
        LightRank,          // a light buff: whom (Light::RecipientRank). The player first, then members in his view
        SelfLight,          // the hidden hold: how lit he stands
        LightOnStealth,     // decast: one of our lights is on somebody who wants the dark
        SpotPathLight,      // seconds of the walk over lit ground, for a member who wants the dark
        // HOLD (APPENDED, S5-A, Spots.cpp kHoldSet): factors round 1 on the score of staying, for a Stand order on his own place. w = Profile::hold. Off = not read.
        HoldFoesOn,         // a blade: foes whose target he is and whose own hand reach covers him now
        HoldContact,        // a shooter: seconds until the nearest foe that targets him could strike him
        HoldFoeSpeed,       // the fastest foe that targets him over his own run
        HoldFoeRanged,      // the share of the foes that target him that fight at range
        HoldSight,          // the action's sight from there
        HoldCover,          // the share of the foes that target him (those answered) that do not see the place
        HoldNarrow,         // the narrowest doorway between him and the nearest foe
        HoldAllyFront,      // an ally with a foe on him stands between him and the nearest foe
        HoldPlayer,         // the player's distance over the leash, where he will be in t.orderLeadSec
        HoldKept,           // he holds this point already: x = t.orderHoldMomentum, else 1
        // SIDESTEP (K1): Family::Sidestep's own set (kernel/KSidestep.h fills the facts). A fact nobody read leaves its row out of the score.
        SidestepStrike,     // the blade's case: seconds until the foe on him can strike by hand
        SidestepRoom,       // the clear share of the step on the chosen side
        SidestepHp,         // his own health
        SidestepShot,       // his shots the foe still needs to go down
        SidestepSwing,      // the blade's case: seconds until its blow in the air lands on him (no blow in the air: does not apply)
        SidestepFoes,       // how many foes have a harm coming at him
        SidestepFriend,     // a friend stands near enough to take the foe
        SidestepMissed,     // his last sidestep from this foe made it miss
        SidestepAim,        // the shooter's case: seconds until its shot hits him (then SidestepStrike does not apply, and the other way round)
        SidestepFollow,     // the blade's case: how far its blow can still follow him, against how far one step takes him round it (1 = just as far)
        kCount
    };
    inline constexpr std::size_t kCons = static_cast<std::size_t>(Cons::kCount);

    // How a consideration takes part in the combination (section 4, and why in Catalogue.cpp):
    //   Shape  -- a real [0,1] utility, compensated and multiplied, counted in n.
    //   Gate   -- 0 or 1 only. 0 vetoes; 1 is NOT counted in n (a passing gate carries no information, and
    //             counting it would raise every other term's compensation).
    //   Boost  -- a multiplier >= 1 applied outside the compensated product (x1.15 caster, x1.4 downed ...).
    enum class Role : std::uint8_t { Shape = 0, Gate, Boost };

    // The five schools, by IDENTITY (the index into Profile::school, Candidate::school, ClassCurves schoolPeak and the sim's
    // `schoolPeak` scalar). The identity numbers never change; the ORDER ON THE CIRCLE is kSchoolCircle (iaus/Core.h).
    enum School : std::int8_t { kDestruction = 0, kAlteration = 1, kRestoration = 2, kIllusion = 3, kConjuration = 4 };
    inline constexpr std::size_t kSchools = 5;

    // ── Curve library (section 3) ────────────────────────────────────────────────────────────────────────
    // Lin(m,b)   = m x + b
    // Pow(k)     = x^k                      (x clamped to [0,1])
    // Logi(k,x0) = 1 / (1 + e^(-k (x - x0)))   (k < 0 = falling)
    // Inv(k)     = 1 - x^k                  (x clamped to [0,1])
    // Bin(lo,hi) = x >= 0.5 ? hi : lo       (booleans arrive as 0 / 1)
    // Piece      = linear through up to 6 (x, y) points, flat outside them
    // then: x > zeroAbove or x < zeroBelow -> 0 (the Step veto), else max(y, floor), and a Shape/Gate result is
    // clamped to [0,1]. Bin(lo, hi) with hi > 1 is how a Boost is written.
    enum class CurveKind : std::uint8_t { Lin = 0, Pow, Logi, Inv, Bin, Piece };

    struct Curve {
        CurveKind kind = CurveKind::Lin;
        float a = 1.0f;                 // Lin m | Pow k | Logi k | Inv k | Bin lo
        float b = 0.0f;                 // Lin b | Logi x0 | Bin hi
        float floor = 0.0f;             // minimum output when not vetoed (shaping, never a veto)
        float zeroAbove = kInf;         // Step veto above
        float zeroBelow = -kInf;        // Step veto below
        float px[6] = {};               // Piece points, ascending x (a C array: the subset has no std::array; G3 changed nothing else)
        float py[6] = {};
        std::uint8_t np = 0;
    };

    struct Sharpness {        // section 5.1, one row per rapport rank
        int   k = 1;          // pool size
        float floor = 1.0f;   // pool admits S >= floor x S_best
        float tau = 0.0f;     // softmax temperature; 0 = always the best
    };

    // ── Candidate facts: everything the scorer reads, already read by the caller (I4) ─────────────────────
    // Defaults are the neutral value, so a family only fills what its considerations read. A fact a
    // consideration does not apply to makes it NOT APPLICABLE (dropped, not counted in n): see Catalogue.cpp.
    struct Facts {
        // range and sight
        float dist = 0.0f;
        float reach = 0.0f;               // <= 0: range not applicable (self actions)
        bool  meleeRange = false;         // true: melee range curve, false: spell / ranged curve
        Sight sight = Sight::None;
        float occludedSec = 0.0f;         // how long the ray this candidate reads (sight) has been Occluded (0 = not, or not tracked)
        // the foe
        float foeLevelRatio = 1.0f;       // foe level / self level
        float foeHpPct = 1.0f;
        bool  foeCaster = false;
        bool  foeOnMe = false;
        bool  foeOnCompanion = false;     // the foe's target is a companion, the player one of them (Kernel::FoeOnCompanion)
        bool  companionTarget = false;    // some companion fights this foe (Kernel::IsCompanionTarget)
        bool  currentTarget = false;      // the foe is Targeting::Current
        bool  foeBlocking = false;
        bool  foeStronger = false;
        bool  foeControlled = false;
        bool  foeTaunted = false;
        bool  foeChaseWaived = false;     // the foe is chase-waived (Combatant::chaseWaived): act.attack's range input clamps to the cap's edge, no veto
        bool  foeOutOfMeleeReach = false;
        bool  foeUnholy = false;
        bool  damageClass = false;        // a destruction caster (Classes::Flag::kDamage): Decide caps a buff's score at the best viable offense
        // resources (magicka absolute; cost <= 0 = no magicka cost, Affordable not applicable)
        float cost = 0.0f;
        float magicka = 0.0f;
        float magickaMax = 0.0f;
        int   stock = -1;                 // potions / scrolls carried; -1 = not a stocked item
        // pacing (Engine::FillCooldowns writes the two read-backs)
        float hardCooldownSec = 0.0f;     // class row cooldown (power attack 10 s); 0 = none
        float hardCooldownLeft = 0.0f;
        float sinceFired = kInf;          // seconds since this (family, form) last fired; inf = not recently
        // gates
        Tri   willWork = Tri::Unknown;    // G10 + CTDA mirror
        Tri   targetCond = Tri::Unknown;  // the spell's own target conditions
        bool  alreadyActive = false;
        bool  handFree = true;            // HealStandsOnHand / CastInFlightOnHand on the needed hand
        bool  splashSafe = true;          // no party member inside area of the target
        bool  areaGuardOk = true;         // M2 (AreaCensus.h): no bystander in a hostile area and the picture is readable (Control: no party member either). Read by splash_safe
        // element and area
        float resist = 0.0f;              // target's resist AV for the spell's element; 0 = none / non-elemental
        bool  hasArea = false;
        float foesInArea = 0.0f;
        // self
        float selfHp = 1.0f;
        float selfStamina = 1.0f;
        float selfMagicka = 1.0f;         // pct, now
        // recipient (heal / buff)
        float recipientHp = 1.0f;
        bool  recipientIsPlayer = false;
        bool  recipientDowned = false;
        bool  recipientInMelee = false;
        bool  meleeBuff = false;          // armor / cloak type: values a recipient in melee
        Tri   inHealReach = Tri::Unknown;
        // the fight
        float combatSec = 0.0f;
        int   foeCount = 1;
        int   partyCount = 1;
        bool  liveSummon = false;
        bool  casterOnMe = false;         // a hostile caster targets me (G11 refines to "charging at me")
        Tri   unseen = Tri::Unknown;      // no foe has me in sight (G2 Layer 1: he sneaks and every listed foe's group record says he is not detected)
        bool  selfSneaking = false;       // Snapshot::selfSneaking
        Tri   foeUnaware = Tri::Unknown;  // THIS candidate's foe does not detect him (Combatant::detectsMe == No -> Yes)
        std::uint8_t tauntedOnMe = 0;     // Q-S-5: foes under a live taunt that have him as their target (Generate counts, Block candidates only)
        float backOffNeed = 0.0f;         // batch I: Cons::BackOffNeed's input, 0..1 (Generate fills it; iaus/Reposition.h)
        bool  strikeReady = false;        // the hold row: a blow from stealth is ready now (an unaware foe in reach / in sight)
        bool  disengageClass = false;     // Flag::kDisengage
        bool  disengageFlee = false;      // disengage: a non-sneak flee (need = RetreatDanger) rather than a hide run (need = detectShare)
        float detectShare = 0.0f;         // disengage (hide run): the share of the counted foes whose group record says they have him
        bool  fleeHeal = false;           // a non-sneak flee runs and this heal / health potion is for himself (BoostFleeHeal)
        // posture
        PostureKind posture = PostureKind::None;
        bool  postureCurrent = false;     // this category is what is drawn now ("keep")
        bool  outOfAmmo = false;
        bool  staffCharged = true;
        bool  classAllowsWeapon = true;   // false only under strict adherence (G16)
        float perkShare = -1.0f;          // batch 3 part C: this posture's share of his weapon-damage perk multipliers, mine / (mine + the other side's); < 0 = not read
        float handLost = -1.0f;           // 1dfcuabd22x: the share of the fight's foe health his weapon would deal while a concentration stream holds his hand, 0..1; < 0 = not applicable
        float spellPerkEdge = -1.0f;      // 1dfcuabd2pk: the share of this spell's worth his perks pay for in its school, 0..1 (Snapshot.h PerkSpellEdge); < 0 = not read
        // class (ruling Q34). onClass: the ability belongs to the follower's current class (tree OFF: its T1
        // class). fromMastered: a class the follower has MASTERED grants it. emergency: EmergencyLevel().
        bool  onClass = true;
        bool  fromMastered = false;
        float emergency = 0.0f;
        // estimates (iaus/Estimate.h). 0 / +inf = not measured: the considerations that read them do not apply.
        float expDamage = 0.0f;           // this cast's expected health damage on this target; < 0 = this spell is not measured
        float bestDamage = 0.0f;          // the best expected damage PER CAST SECOND (Generate.cpp EffectRate's unit) among his castable offense spells on this target (fix/spell-worth F5)
        float expRate = -1.0f;            // this spell's expDamage in that same unit, an unmeasured spell's placeholder included (DamageValue's numerator); < 0 = not known
        float foeHealth = 0.0f;           // the target's health now, absolute
        float expHeal = 0.0f;             // this cast's expected healing
        float healRate = 0.0f;            // this heal's expected healing per second of cast (Generate.cpp EffectRate); 0 = not measured
        float bestHealRate = 0.0f;        // his best healing per second of cast among the heals he can cast at THIS recipient now (Generate.cpp BestHealRateOn); 0 = none measured
        float effectRate = 0.0f;          // 11-17b: this spell's expected damage / healing per second of cast (the tie-break's first read; 0 = not measured)
        bool  concentration = false;      // 11-17b: a concentration stream (its cost is per second: the tie-break counts it over the channel, Tuning::concChannelSec)
        bool  recipientSelf = false;      // a heal for the caster himself (Cons::BoostRecipientDying's low-health read)
        float recipientMissing = 0.0f;    // health the recipient is missing, absolute
        float selfTtl = kInf;             // seconds he lives at the present incoming damage
        float tauntTtl = kInf;            // ... with this foe on him as well (taunt)
        float playerTtl = kInf;           // the player's, on a candidate whose foe is on him; else inf
        float recipientTtl = kInf;        // the heal recipient's
        float recipientHitsToDown = kInf; // 11-17g: his health / the largest burst (one lap) he took lately (Estimate::HitsToDown); +inf = no hit seen
        float chase = 0.0f;               // melee attack: how far he may chase (Snapshot::chaseCap); 0 = not a chase
        float tauntChance = -1.0f;        // taunt: the chance it works on this foe (Estimate::TauntChance); < 0 = unknown
        bool  recipientBeingHealed = false;   // another party member's heal is in flight on the recipient
        float controlSec = 0.0f;          // control cast: seconds the effect holds the foe (SpellEntry::controlSec); 0 = not measured
        float castsWanted = -1.0f;        // magicka potion: casts of his best spell the fight still asks for; < 0 = unknown
        bool  mortal = false;             // Snapshot::mortal
        float meleeThreatDist = kInf;     // retreat: distance of the nearest foe that targets him and has to close to hurt; +inf = none
        bool  rangedDrawn = false;        // retreat: a bow, crossbow or staff is in his hands (he fights at range)
        float threatTtl = kInf;           // retreat: seconds he would live with every foe that targets him on him (Estimate::ThreatOn)
        bool  anchorHealer = false;       // regroup: the anchor can heal others
        bool  anchorSafer = false;        // regroup: the anchor stands clearly farther from what is hitting him than he does
        bool  foeSwinging = false;        // block / bash: this foe's swing at him is in the air
        bool  foeCasting = false;         // bash: this foe is charging a spell right now
        // buff potions (Family::DrinkBuff; iaus/PotionBuff.h). Each is "not applicable" at its sentinel, so the consideration that reads it drops out.
        std::uint8_t buffKind = 0xFF;     // the BuffKind this candidate drinks for; 0xFF = not a buff potion
        float buffThreat = -1.0f;         // resist kinds: 0..1 share of the kept foes whose incoming element the potion resists; < 0 = n/a
        float buffRegenPct = -1.0f;       // regen kinds: the resource's pct now (feeds DrinkNeed); < 0 = n/a
        bool  buffOpener = false;         // fortify kinds: FightStart applies (a fortify is an opener, drunk before the fight is old)
        Tri   buffStealth = Tri::Unknown; // invisibility: Yes = stealth intent stands, No = it does not (a gate); Unknown = n/a
        float consumableWorth = -1.0f;    // Cons::ConsumableWorth: iaus/ConsumableWorth.h Worth(need, cost share) for the item this drink uses; < 0 = n/a
        // S4 (iaus/Light.h): each not applicable at its sentinel
        bool  lightBuff = false;          // a buff cast / scroll that lights its recipient: the three below are read, and Decide keeps it under a heal or a ward
        bool  recipientWantsDark = false;
        float recipientLight = -1.0f;     // the level where he stands; < 0 = unknown
        float lightRank = -1.0f;          // Light::RecipientRank
        float selfLight = -1.0f;          // the hold row: the level where he himself stands; < 0 = unknown
        bool  lightOnStealth = false;     // decast
        // K1 (kernel/KSidestep.h): each "not read" at its default, and the consideration that reads it then does not apply
        float sidestepStrikeSec = -1.0f;  // seconds until the foe can strike him by hand, 0 = it can now, at most Sidestep::kStrikeFarSec
        float sidestepBlowSec = -1.0f;    // seconds until its blow in the air lands on him, the same cap. Only one that can land where he stands
        float sidestepShotHitSec = -1.0f; // seconds until the foe's shot hits him, the same cap. Never beside one of the two above
        float sidestepRoom = -1.0f;       // the clear share of the step on the chosen side, 0..1
        float sidestepShots = -1.0f;      // his shots until the foe is down
        int   sidestepFoes = 0;           // foes on him with a harm coming soon (Sidestep::Coming)
        bool  sidestepFriend = false;     // a friend is near enough to take the foe
        Tri   sidestepMissed = Tri::Unknown;   // Combatant::sidestepMissed
        float sidestepFollow = -1.0f;     // Combatant::followDeg / the angle one step makes round the foe, at most Sidestep::kFollowMany. A blow's alone
        bool  foeHelpless = false;        // BoostControlled: the foe is PARALYSED (he cannot answer a blow). Not a fleeing foe:
                                          // foeControlled also covers fleeing (the control-cast gate), and a boost on a runner
                                          // pulled followers after him (review of 303c14d, F2)
    };

    struct Term { Cons cons; float x; float raw; float w; float s; float comp; };

    struct Scored {
        std::uint16_t idx = 0;           // into the candidate span
        float         score = 0.0f;      // final, momentum included
        float         base = 0.0f;       // before momentum
        float         focus = 1.0f;      // the player-focus multiplier that applied
        bool          running = false;
    };

    // The scorer's part of a candidate (iaus/Core.h Candidate derives from it and adds formName / targetName, display only). The members in
    // the order Candidate had them.
    struct CandidateCore {
        Family      family = Family::Attack;
        Family      scrollOf = Family::CastOffense;  // Scroll only: whose consideration set the spell uses
        RoleTag     role = RoleTag::None;
        std::int8_t school = -1;                     // a spell / scroll's magic school (School identity 0..kSchools-1); -1 = none / not a spell
        float       schoolBump = 0.0f;               // cross-class bump at this spell's school from the MASTERED casting classes (ClassGate::schoolBump); 0 = none
        std::uint32_t form = 0;                      // spell / scroll / potion FormID; 0 for attacks
        std::uint32_t target = 0;                    // explicit target FormID; 0 = self / none
        Facts       f;
    };

    // ── one tick's decision (GPU slice G6n), MOVED VERBATIM from iaus/Core.h ──
    // The identity momentum, the commitment window, the variety ring and Cooldowns key on.
    struct Key {
        Family        family = Family::Attack;
        PostureKind   posture = PostureKind::None;
        std::uint32_t form = 0;
        std::uint32_t target = 0;
        bool operator==(const Key&) const = default;
    };

    // ── Per-follower runtime memory (momentum, decision epoch, variety ring, log pacing) ──────────────────
    // RUNTIME ONLY, never saved (design 7). Cleared by Engine::Clear from ResetAllState after StopPump.
    struct Mind {
        bool          hasRunning = false;
        Key           running{};
        std::uint32_t epoch = 0;              // decision epoch; rank = kRankBase - epoch
        double        firedAt = -1.0e300;     // FIRST Fired of the running decision (window anchor; a repeat Fired of the same decision does not move it, marth Q67)
        double        decidedAt = -1.0e300;   // when the running decision started (readout "how long")
        std::array<std::uint32_t, 4> recent{};   // last 4 Fired forms (variety)
        std::uint8_t  recentN = 0;
        std::uint8_t  recentHead = 0;
        bool          hasPosture = false;
        Key           posture{};
        bool          hasLogged = false;
        Key           logged{};
        std::uint8_t  loggedVerdict = 0;      // the logged line's verdict and fired flag are part of the dedupe
        bool          loggedFired = false;
        double        loggedAt = -1.0e300;
        void Clear() { *this = Mind{}; }
    };

    // Choice.rank for I1 (design 1.3): far above any table index (64 rows max); a newer decision has a LOWER
    // rank, so it outranks an older hold.
    inline constexpr int kRankBase = 1'000'000'000;

    // The candidates one decision reads (Tuning::maxCandidates, DecideTuningView): a SAFETY STOP, not a budget. The cut is by push order, so past it the best
    // action can be lost (MFO-B1053: at 384 it was, on 1% of the boards). It must stay above any real board: the most ever recorded is 480 (132 spells, five
    // foes each). The cost is linear, about 0.2 to 0.5 us a candidate (a full list: up to 1 ms, twice the budget). Never above 65535 (Scored::idx, MFO-B643). Hitting it logs one WARN (Engine.cpp Decide).
    inline constexpr int kMaxCandidates = 2048;
    struct TickIn {
        double        now = 0.0;              // seconds, one monotonic clock for the whole session
        std::uint8_t  rapportRank = 1;        // 1..5 (Rapport::RankFor)
        double        commitWindowSec = 1.5;  // g_suppressWindow x (0.88 + 0.24 Temperament), Engine::MakeTick
        std::uint64_t seed = 0;               // per follower (Temperament bits), Engine::MakeTick
        bool          hasSpotAction = false;  // MOVEMENT (8.1): the movement pass holds a place for him, chosen for spotAction. A bonus (Tuning::spotActionMomentum), never an order
        Key           spotAction{};
    };

    enum class Verdict : std::uint8_t {
        Act = 0,    // walk `order`
        Hold,       // commitment window: only the running decision may go; if it is transparent the scan stops
                    // "suppressed" (the #26 analogue)
        Idle,       // nothing above the floor: issue nothing (the follower's own AI runs)
    };

    struct Step {
        std::uint16_t idx = 0;
        int           rank = 0;          // Choice.rank for this try (RankOf(epoch))
        std::uint32_t epoch = 0;         // the decision epoch this try belongs to (OnFired adopts it)
        bool          running = false;   // continuing the running decision
    };

    // ── movement (S1), MOVED VERBATIM from iaus/Core.h (GPU slice G5b) ──
    // MOVEMENT (S1): what kind of place a spot is. The rows (generator, check, families, needs) are kernel/KSpots.h kSpotRules, the names iaus/Spots.h kSpotNames. APPEND ONLY:
    // per-class weights, the class masks and iIausSpotKinds index it.
    enum class SpotKind : std::uint8_t { Stay = 0, Firing, Cover, HighGround, Chokepoint, Flank, HealReach, Peel, Kite, Regroup, LootRoute, RetreatExit, ReachUnreach, Hold /* stay, held by a Stand order (S5-A) */, kCount };
    inline constexpr std::size_t kSpotKindCount = static_cast<std::size_t>(SpotKind::kCount);
    inline constexpr std::size_t kHoldFirst = static_cast<std::size_t>(Cons::HoldFoesOn), kHoldCons = static_cast<std::size_t>(Cons::HoldKept) - kHoldFirst + 1;   // the hold's rows, in one run: Profile::hold is indexed by Cons - kHoldFirst
    inline constexpr float kMoveDecisionFloorSec = 0.5f;   // marth: no movement decision faster than 500 ms. The reader (MoveDecisionSec) clamps
    // MOVEMENT (S1): the facts of one (member, action, spot) triple, filled in ONE place (kernel/KMovePass.h FillStatic, FillMarks, FillHold) and read by kernel/KSpots.h ScoreSpot.
    // A negative float, a Tri::Unknown = NOT APPLICABLE.
    struct SpotFacts {
        float pathSec = -1.0f, pathExposedSec = -1.0f, climb = -1.0f, drop = -1.0f;
        Tri   sees = Tri::Unknown, fireLineClear = Tri::Unknown, inHostileArea = Tri::Unknown, foeReachable = Tri::Unknown;
        Tri   laneCrossed = Tri::Unknown, portalBusy = Tri::Unknown, serves = Tri::Unknown;
        float exposure = -1.0f, rangeX = -1.0f, exits = -1.0f, allyDist = -1.0f, leashX = -1.0f;
        float detected = -1.0f, light = -1.0f, pathLitSec = -1.0f;   // S4: for a member who wants the dark, where the light is known
        float spotRegionTrust = -1.0f, pathRegionTrust = -1.0f;   // Trust::Level as a number, -1 while trusted (S3)
        bool  coversAlly = false;
        bool  hold = false, holdKept = false;   // S5-A: this is the Hold place. Without it none of the rest is read
        float holdFoesOn = -1.0f, holdContactSec = -1.0f, holdFoeSpeed = -1.0f, holdFoeRanged = -1.0f, holdCover = -1.0f, holdNarrowU = -1.0f, holdPlayer = -1.0f;
        Tri   holdSight = Tri::Unknown, holdAllyFront = Tri::Unknown;
        bool operator==(const SpotFacts&) const = default;
    };
    // MOVEMENT (S1): one of a member's ranked actions, exported from a Decision (TopRanked) for the movement pass to pair with spots.
    struct RankedAction {
        Family family = Family::kCount; Family scrollOf = Family::CastOffense;
        std::uint32_t form = 0, target = 0;
        float score = 0.0f, reach = 0.0f;   // reach <= 0: range not applicable
        bool  melee = false;
        Sight sight = Sight::None;          // from where he stands, as the action facet read it. None = not a sighted action
        bool  moveOnly = false;             // Generated::moveOnly: it does not work from where he stands. Staying is worth nothing for it, and only kServesMoveOnly places pair with it
        MFO_HD Family Kind() const { return family == Family::Scroll ? scrollOf : family; }
    };

    // Profile's two override rows (iaus/Core.h Profile::WeightOverride / CurveOverride name these).
    struct ProfileWeight { Family family; Cons cons; float w; };
    struct ProfileCurve { Family family; Cons cons; Curve curve; };

}

namespace MFO::Iaus::detail {

    // One consideration in a family's set, with its default weight (the s^w exponent, section 3).
    struct Use { Cons cons; float w; };

    // A consideration's input: `on` is the EXPLICIT applicability test (false = the term does not apply to this
    // candidate: dropped, not counted in n), x the value when it applies. Not a NaN sentinel (review round 1,
    // finding 2): a NaN x that DOES apply is a bad fact and vetoes the candidate.
    struct In {
        bool  on = true;
        float x = 0.0f;
        In() = default;
        MFO_HD In(float v) : x(v) {}   // NOLINT: implicit on purpose, `return value;` reads as "applies"
        MFO_HD static In Off() { In i(0.0f); i.on = false; return i; }
    };

    struct ScoreOut {
        float score = 0.0f;              // final (momentum included when a_momentum != 1)
        float focus = 1.0f;
        Cons  vetoBy = Cons::kCount;
        bool  vetoed = false;
        bool  pruned = false;            // P5: stopped once base x partial product fell below a_cutoff
        bool  badFact = false;           // vetoed because a fact or an input was NaN / inf
    };


    // G4c2: MOVED from iaus/Iaus_internal.h (it reads only the CandidateCore part; a Candidate binds to it). Decide calls it.
    // A heal candidate for the best-heal read (CastHeal, or a Scroll whose spell is a heal).
    [[nodiscard]] MFO_HD inline bool IsHeal(const CandidateCore& c) {
        return c.family == Family::CastHeal || (c.family == Family::Scroll && c.scrollOf == Family::CastHeal);
    }

}
