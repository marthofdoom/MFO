#pragma once
#include "PCH.h"

// The gambit vocabulary. DESIGN.md §3.
//
// HAND-WRITTEN for now. ARCHITECTURE.md §1 plans this as codegen from a design
// JSON (gen_vocab_header.py) -- correct once there are dozens of entries, but a
// six-entry table does not need a code generator. The opcode STRINGS are a
// frozen serialization contract (INVARIANTS #10): they land in co-saves, so
// their spelling may never change once shipped. Codegen, when it lands, must
// emit exactly these strings.
//
// M5 FIRST SLICE: cheap conditions only (one actor-value read on a known
// actor -- no world snapshot, so no cost-tier machinery yet), and cast/wait
// actions. No foe/ally-scan conditions, no standing orders, no drink/equip.

namespace MFO::Vocab {

    // WHAT COUNTS AS A REAL, PICKABLE SPELL. marth, 2026-07-22: the picker was
    // listing "non-spell spells" -- a follower's spell list (VisitSpells) is
    // full of PASSIVE entries typed as spells: racial/perk constant-effect
    // abilities, granted always-on effects. They are kSpell by type but a
    // follower can never volitionally cast them. The distinguishing mark is the
    // casting type: kConstantEffect is applied-and-held, never a deliberate
    // cast. A castable spell fires-and-forgets or is concentrated. This is the
    // one gate for both the board picker and the seed's auto-pick, so they can
    // never disagree about what a spell is.
    [[nodiscard]] inline bool IsCastableSpell(const RE::SpellItem* a_sp) {
        if (!a_sp) return false;
        if (a_sp->GetSpellType() != RE::MagicSystem::SpellType::kSpell) return false;
        if (a_sp->GetCastingType() == RE::MagicSystem::CastingType::kConstantEffect) return false;
        return true;
    }


    // Who a condition reads / an action targets.
    enum class Subject : std::uint8_t {
        Self        = 0,
        Player      = 1,
        // #68: the nearest living player-teammate that is not the follower
        // himself -- resolved at cast time (Actuation::NearestAlly), never
        // cached. A SPECIFIC follower is NOT an enum value: it is carried
        // separately as Gambit::subjectActorForm (a FormID), because the
        // roster is open-ended and a frozen enum cannot name a follower.
        NearestAlly = 2,
        // APPENDED (marth 2026-10-06, the TARGET picker's "Enemy (gambit target)" and "Self").
        // The byte is persisted raw in the FLWR record, so these values are FROZEN: never
        // renumber them, only append after them.
        //   Enemy  = the follower's commanded target (Targeting::Current: the pin / latch MFO's
        //            highest targeting gambit set). None commanded -> the rule NoOps
        //            transparently, never a self cast and never the player fallback.
        //   Caster = the follower himself: the same CastOn self road as act.cast_self
        //            (Subject::Self = 0 is NOT the caster on a cast_target row, it is AUTO).
        // Both are ABSOLUTE: they override a selector's pick for the tick (the condition stays a
        // gate). DOWNGRADE: an older MFO.dll does not know them, so the FLWR writer stores such a
        // rule's enabled bit in flags bit 1, not bit 0 (Serialization.cpp). The older reader sees
        // the rule DISABLED instead of running it at its player-fallback rung.
        Enemy       = 3,
        Caster      = 4,
    };

    // True for a subject value an MFO.dll older than the Enemy / Caster append cannot read.
    [[nodiscard]] inline constexpr bool IsAppendedSubject(std::uint8_t a_subject) {
        return a_subject == static_cast<std::uint8_t>(Subject::Enemy) ||
               a_subject == static_cast<std::uint8_t>(Subject::Caster);
    }

    // ── conditions (stable opcode strings) ──────────────────────────────────
    inline constexpr const char* kCondAlways        = "cond.always";
    inline constexpr const char* kCondSelfHpBelow   = "cond.self_hp_pct_below";
    inline constexpr const char* kCondSelfMpBelow   = "cond.self_mp_pct_below";
    inline constexpr const char* kCondSelfSpBelow   = "cond.self_sp_pct_below";
    inline constexpr const char* kCondPlayerHpBelow = "cond.player_hp_pct_below";

    // FOE SELECTORS. These are conditions that also CHOOSE A TARGET -- the FFXII
    // shape, where "Foe: Lowest HP" is one clause, not two. Candidates come from
    // the follower's own combat group, never a world sweep: the engine already
    // knows who is in this fight, and a swept list could name someone the
    // follower is not engaged with.
    inline constexpr const char* kCondFoeAny      = "cond.foe_any";            // nearest
    inline constexpr const char* kCondFoeHpBelow  = "cond.foe_hp_pct_below";   // lowest under X%
    inline constexpr const char* kCondFoeLowestHp = "cond.foe_lowest_hp";      // lowest, any %

    // ── COMBAT VOCABULARY EXPANSION (GAMBIT_LIBRARY.md, marth-approved) ──────
    // Frozen serialization strings (#10), same contract as everything above.
    // Self-value ABOVE gates -- the mirror of the _below trio; param is pct [0,1].
    inline constexpr const char* kCondSelfHpAbove = "cond.self_hp_pct_above";
    inline constexpr const char* kCondSelfMpAbove = "cond.self_mp_pct_above";
    inline constexpr const char* kCondSelfSpAbove = "cond.self_sp_pct_above";
    // World gates -- no param.
    inline constexpr const char* kCondIsInterior  = "cond.is_interior";
    inline constexpr const char* kCondIsNight     = "cond.is_night";
    // "In the dark" -- a no-param SELF/environment condition, same shape as
    // kCondAlways (no threshold, no foe target). Composite of the two gates
    // above (interior OR night) so a player who wants "cast Magelight when
    // it's dark" -- dungeons AND outdoor night both -- doesn't have to author
    // an OR out of two separate rules the evaluator has no OR for.
    inline constexpr const char* kCondDark        = "cond.dark";
    // Foe-COUNT gate -- true when at least `param` live foes are in the group.
    // Reads the combat group but chooses NO target (not a selector).
    inline constexpr const char* kCondFoeCountAtLeast = "cond.foe_count_at_least";
    // Foe SELECTORS -- choose a target AND gate, resolved in PickFoe.
    inline constexpr const char* kCondFoeHighestHp       = "cond.foe_highest_hp";
    // Highest-LEVEL selector -- mirrors kCondFoeHighestHp's shape but sorts by
    // GetLevel() instead of HealthPct (score = -level, so the strongest sorts
    // first). Frozen serialization string (#10).
    inline constexpr const char* kCondFoeHighestLevel    = "cond.foe_highest_level";
    inline constexpr const char* kCondFoeWithinRange     = "cond.foe_within_range";   // param = units; TARGET-relative (current combat target)
    inline constexpr const char* kCondFoeBeyondRange     = "cond.foe_beyond_range";   // param = units; TARGET-relative (current combat target)
    inline constexpr const char* kCondFoeAttackingPlayer = "cond.foe_attacking_player";
    inline constexpr const char* kCondFoeAttackingMe     = "cond.foe_attacking_me";
    inline constexpr const char* kCondFoeAttackingMeMelee  = "cond.foe_attacking_me_melee";   // targets follower, melee
    inline constexpr const char* kCondFoeAttackingMeRanged = "cond.foe_attacking_me_ranged";  // targets follower, fights from range (FoeIsRanged: bow/xbow, staff, non-touch spell)
    inline constexpr const char* kCondFoeIsUndead        = "cond.foe_is_undead";
    inline constexpr const char* kCondFoeIsDragon        = "cond.foe_is_dragon";
    // Foe TRAIT selectors -- what the foe IS or is DOING right now (no param).
    // Caster = a SpellItem equipped in either hand; ranged = attacks from range (a
    // bow or crossbow, a staff, or a spell whose delivery is not Self or Touch --
    // field 0928c, marth: "ranged is a concept, spellcaster is specific");
    // weaker = lower level than this follower; blocking/fleeing read the
    // foe's live actor/combat state. Frozen serialization strings (#10).
    inline constexpr const char* kCondFoeIsCaster        = "cond.foe_is_caster";
    inline constexpr const char* kCondFoeIsRanged        = "cond.foe_is_ranged";
    inline constexpr const char* kCondFoeWeakerThanMe    = "cond.foe_weaker_than_me";
    // Exact mirror of kCondFoeWeakerThanMe (foe->GetLevel() <= self level
    // instead of >=). Frozen serialization string (#10).
    inline constexpr const char* kCondFoeStrongerThanMe  = "cond.foe_stronger_than_me";
    inline constexpr const char* kCondFoeBlocking        = "cond.foe_blocking";
    inline constexpr const char* kCondFoeFleeing         = "cond.foe_fleeing";
    // ELEMENTAL WEAKNESS selectors -- choose the nearest foe whose resistance to
    // this element is NEGATIVE (an active weakness: race trait, ability, or a
    // -resist effect). Read from the actor's own resist actor-value, never a
    // name (§4.8.2). "Foe: Weak to fire -> Cast Flames" is the FFXII play.
    inline constexpr const char* kCondFoeWeakFire        = "cond.foe_weak_fire";
    inline constexpr const char* kCondFoeWeakFrost       = "cond.foe_weak_frost";
    inline constexpr const char* kCondFoeWeakShock       = "cond.foe_weak_shock";
    // MECHANICAL selector (field 0928c; marth: "Only if they count as mechanical. The
    // point is to be able to target magic that damages mechanical enemies."): the
    // nearest foe whose RACE is a Dwemer construct -- ActorTypeDwarven, and NOT
    // ActorTypeUndead / ActorTypeGhost / DLC2AshSpawnKeyword (Evaluator.cpp
    // FoeIsMechanical). APPENDED; frozen serialization string (#10). Opcodes are saved
    // as STRINGS (Serialization.cpp WriteString(g.conditionOpcode)), so a new one shifts
    // no stored index.
    inline constexpr const char* kCondFoeIsMechanical    = "cond.foe_is_mechanical";
    // CLUSTER selector (ClickUp 86e3g81x0; for area spells: Fireball, Chain Lightning, a
    // Fear shout): true when some foe has at least 2 OTHER live, engaged foes within
    // `param` units of it (a cluster of 3+; the count of 3 is implied, no count param).
    // Chooses the cluster's CENTRE foe: the one with the most foes within `param`, ties
    // to the one nearest the follower (Evaluator.cpp PickFoe). param = units (Distance).
    // APPENDED; frozen serialization string (#10), saved as a string like every opcode.
    inline constexpr const char* kCondFoeMultipleWithin  = "cond.foe_multiple_within";
    // "Foe targeted: Unholy" (ClickUp 86e3p2gp9, marth 2026-10-12): true only when the foe the follower
    // is CURRENTLY fighting (currentCombatTarget, the kCondFoeWithinRange path) is one the load order's
    // SILVER bonuses hit -- the live SilverPerk's target conditions or the silver enchantment effect's
    // (logistics/Silver.cpp Logistics::IsUnholy; fallback undead, vampires, werewolves). It never scans
    // for another Unholy foe and never switches the target. Pairs with act.equip_silver. APPENDED;
    // frozen serialization string (#10): the opcode keeps its "foe_is_unholy" spelling.
    inline constexpr const char* kCondFoeIsUnholy        = "cond.foe_is_unholy";
    // "Foe: Targeting an ally" (taunt S2, ClickUp 86e3g6duw, Docs/TAUNT-DESIGN.md 4.1): a FOE SELECTOR in the
    // kCondFoeAttackingPlayer / kCondFoeAttackingMe shape. Picks the nearest foe whose combat target is a PARTY
    // member other than this follower: the player, a player teammate, or a summon one of them commands.
    // APPENDED; frozen serialization string (#10), saved as a string like every opcode.
    inline constexpr const char* kCondFoeAttackingAlly   = "cond.foe_attacking_ally";
    // "Foe: Dragon flying" / "Foe: Dragon landed" (ClickUp 86e3g4vdr, marth 2026-09-29: a split of Foe: Dragon).
    // FOE SELECTORS in kCondFoeIsDragon's shape: the nearest foe whose race carries ActorTypeDragon AND whose
    // FLY_STATE is airborne (TakeOff / Cruising / Hovering / Action) for "flying", or is not airborne (None,
    // Perching, Landing: CombatSense::IsAirborne) for "landed". cond.foe_is_dragon keeps its meaning (any dragon).
    // APPENDED; frozen serialization strings (#10), saved as strings like every opcode.
    inline constexpr const char* kCondFoeIsDragonFlying  = "cond.foe_is_dragon_flying";
    inline constexpr const char* kCondFoeIsDragonLanded  = "cond.foe_is_dragon_landed";
    // FOE TYPE selectors (ClickUp 86e3g81x0, marth 2026-09-29), kCondFoeIsUndead's shape (nearest foe of the type),
    // APPENDED, frozen strings (#10): Daedra = race keyword ActorTypeDaedra; Summoned = a conjured or reanimated
    // creature (Banish / Dispel targets). Evaluator.cpp. (Foe: Werewolf was dropped, marth 2026-10-27: Unholy covers it.)
    inline constexpr const char* kCondFoeIsDaedra        = "cond.foe_is_daedra";
    inline constexpr const char* kCondFoeIsSummoned      = "cond.foe_is_summoned";
    // "Foe: Targeting my summon" (class plan card G6): a FOE SELECTOR in kCondFoeAttackingAlly's shape. Picks the
    // nearest foe whose combat target is one of the live actors THIS follower commands (the card G5 mirror,
    // SelfStatus::CommandedLive). No fresh mirror = no summon known = no candidate (fail closed).
    // APPENDED, a frozen serialization string (#10).
    inline constexpr const char* kCondFoeAttackingMySummon = "cond.foe_attacking_my_summon";
    // "Corpse: Within" (class plan card G7): a CORPSE SELECTOR, param = units (0 = the whole scan radius). True when
    // a dead, non-teammate humanoid lies within `param` of the follower; on an act.cast_target row that corpse
    // becomes the rule's target (a Reanimate spell is then cast AT it: Harbinger ABI v42 kCastFlag_CorpseTarget),
    // on any other action it is a gate only. With a spell on the row the pick skips a corpse the spell cannot
    // raise (cast::WillWork, card G10) and one whose claim never fired this fight; the highest-level corpse left
    // wins, nearest on a tie. Reads the cast/Corpse.cpp main-thread mirror (1 s refresh, 5 s trust); no fresh
    // measurement = no corpse (fail closed). APPENDED, a frozen serialization string (#10).
    inline constexpr const char* kCondCorpseWithin = "cond.corpse_within";            // param = units
    // SITUATIONAL STATE gates (ClickUp 86e3g81x0), APPENDED, frozen strings (#10). Self = the follower the rule belongs
    // to (no param, no target, kCondDark's shape). Underwater: the water surface is above his head (Waterbreathing).
    // Poisoned: a live poison is on him (Cure Poison). Player sneaking: the player's own sneak state.
    // Self: Downed / Paralysed do NOT exist (a downed or paralysed follower cannot act, marth 2026-10-27): they are Ally only.
    inline constexpr const char* kCondSelfUnderwater     = "cond.self_underwater";
    inline constexpr const char* kCondSelfPoisoned       = "cond.self_poisoned";
    inline constexpr const char* kCondPlayerSneaking     = "cond.player_sneaking";
    // SUMMON gates (class plan card G5): Self = the follower. "Has summon" is true when he commands at least one LIVE
    // actor (a conjured creature or a Reanimate thrall: the process's commandedActors list, dead entries not counted).
    // "No summon" is its negation for the "summon when none is out" row. Both read the SelfStatus main-thread mirror
    // (1 s refresh, 5 s trust) and BOTH read false without a fresh measurement (fail closed). No param, no target.
    // APPENDED, frozen strings (#10), saved as strings like every opcode.
    inline constexpr const char* kCondSelfHasSummon      = "cond.self_has_summon";
    inline constexpr const char* kCondSelfNoSummon       = "cond.self_no_summon";
    // ALLY STATE SELECTORS (ClickUp 86e3g81x0, marth 2026-10-27), kCondAllyHpBelow's shape (no param): the NEAREST
    // teammate (or the player, as the HP picker does) in the state, and that ally becomes the rule's target. Downed:
    // bleedout / essential-down. Paralysed: Paralysis actor value up. Poisoned: a live poison (SelfStatus mirror).
    // Underwater: water over his head. Evaluator.cpp PickAllyState. APPENDED, frozen strings (#10).
    inline constexpr const char* kCondAllyDowned         = "cond.ally_downed";
    inline constexpr const char* kCondAllyParalysed      = "cond.ally_paralysed";
    inline constexpr const char* kCondAllyPoisoned       = "cond.ally_poisoned";
    inline constexpr const char* kCondAllyUnderwater     = "cond.ally_underwater";
    // ALLY SELECTOR -- the lowest-HP teammate under `param` pct; chooses that
    // ally as the target (for Cast at ally / Heal Other). Walks the maintained
    // teammate list, not a world sweep.
    inline constexpr const char* kCondAllyHpBelow = "cond.ally_hp_pct_below";         // param = pct

    // ── actions ─────────────────────────────────────────────────────────────
    inline constexpr const char* kActWait      = "act.wait";
    inline constexpr const char* kActCastSelf  = "act.cast_self";    // param = SpellItem
    inline constexpr const char* kActCastTarget= "act.cast_target";  // param = SpellItem, subject = target
    inline constexpr const char* kActCastPlayer= "act.cast_player";  // param = SpellItem, effect applied to the PLAYER
    inline constexpr const char* kActAttack    = "act.attack";       // target = the chosen foe
    // "Use what this enemy is weak to" (ClickUp 1dfcuabcr8k). No param: the row's foe selector names the foe, and the IAUS offense scorer picks
    // the best of his known offense spells (or his silver) for that one foe (scheduler/ExploitRow.cpp). Transparent when nothing clears the floor.
    // APPENDED; an older DLL reads it as an unknown action and passes the row over.
    inline constexpr const char* kActExploit   = "act.exploit";
    // Tier-A equip actions: equip best-in-category from the follower's OWN
    // inventory (ActorEquipManager, §4.5 Tier A). Idempotent -- no-op if already
    // holding that category.
    inline constexpr const char* kActEquipRanged = "act.equip_ranged";
    inline constexpr const char* kActEquipMelee  = "act.equip_melee";
    inline constexpr const char* kActFlee         = "act.flee";          // disengage -> retreat to player
    inline constexpr const char* kActPowerAttack  = "act.power_attack";  // close-to-melee then power-attack the blocking foe
    // keep_distance / flee_total (1.0.8) REMOVED: KeepOffsetFromActor's offset is in
    // the FOE's local frame, so "away from foe" is inexpressible -- it flanked/circled
    // instead (Fable). Needs a real travel-away package; deferred to #35.
    inline constexpr const char* kActEquipTorch  = "act.equip_torch";
    // SWITCH TO SILVER (ClickUp 86e3p2gp9, marth 2026-10-12): put the follower's best owned silver
    // melee weapon (Logistics::BestSilverWeapon) in the MAIN weapon's hand(s), off-hand untouched,
    // through the same force-hold ledger / Harbinger declaration act.equip_melee uses; when the
    // condition goes false the main weapon comes back (cast/EquipSilver.cpp). A melee equip for the
    // Scheduler's hand claim and stance (category 1). APPENDED; frozen serialization string (#10).
    inline constexpr const char* kActEquipSilver = "act.equip_silver";
    // TAUNT (taunt S2, ClickUp 86e3g6duw, Docs/TAUNT-DESIGN.md): the follower plays a combat taunt idle (Harbinger ch.12),
    // then the chosen foe and up to 3 more nearby each roll to be pinned onto him for fTauntDuration (ch.20 on the
    // FOE, Taunt.cpp). MELEE-ONLY: offered, and run, only while a melee weapon is in the right hand. No param.
    // APPENDED; frozen serialization string (#10).
    inline constexpr const char* kActTaunt = "act.taunt";
    // BASH (Harbinger ch.31 combat move, ABI v38; sim v2 section 26 "Design A"): the follower bashes the chosen foe NOW,
    // when that foe is inside melee reach (no closing leg: a bash is a move of the moment). Sent through
    // apmf/CombatMove.cpp, never as a bare animation event. IAUS-ONLY today: the scheduler's IAUS source produces it for
    // Family::Bash; it is in NO board table and no class row, so it is never serialized. If it ever joins the row
    // vocabulary this string becomes a frozen serialization string (#10).
    inline constexpr const char* kActBash = "act.bash";
    // GIVE GROUND (Harbinger ch.24 on a point, ABI v39; sim v2 section 26 "Design B"): the follower steps back from the
    // chosen foe: his combat area is bounded for a moment to a point 400 units straight away from that foe, and the
    // engine's own movement walks him there while he keeps fighting. Filed through apmf/GroundApproach.cpp. IAUS-ONLY, in
    // no board table and no class row, never serialized (the same note as act.bash).
    inline constexpr const char* kActGiveGround = "act.give_ground";
    // DISENGAGE TO OUT OF SIGHT, THEN SNEAK (class plan card G3; Concealment.cpp + apmf/Disengage.cpp). IAUS-ONLY like
    // act.bash and act.give_ground: produced by scheduler/IausSource.cpp for Iaus::Family::Disengage, in NO board table
    // and no class row, so it is never serialized. If it ever joins the row vocabulary its string freezes (#10).
    inline constexpr const char* kActDisengage = "act.disengage";
    // SNEAK (class plan card G1): enter and hold sneak while the rule stands. Files ONE Harbinger ch.3 kIntent_Stance
    // claim (ABI 1) and keeps it while the rule keeps being reached with its condition true. A rule that stops being
    // reached lets the claim go (apmf/SneakClaims.cpp). ch.3 does not re-assert, so MFO does: while the claim is live
    // and IsSneaking reads false, it releases and re-files, throttled. NOT ch.16 (that would erase a thief's perks).
    // TRANSPARENT: the scan goes on to the rows below, so "Always -> Sneak" can sit on top. In combat it is a
    // dev-switch road (bSneakInCombat, default OFF) until a field run proves the combat AI keeps him crouched.
    // Combat AND logistics table. No param. APPENDED, a frozen serialization string (#10).
    inline constexpr const char* kActSneak = "act.sneak";
    // BLOCK (T2 batch M item 1; Harbinger ch.31 kCombatMove_Block, ABI v43; apmf/BlockClaims.cpp): the follower holds
    // his guard up for [Evaluator] fBlockHoldSeconds (default 2.5 s). Harbinger raises it by the engine's own block
    // action and, while it stands, his own attacks and casts and the engine's own shorter block do not run. Needs a
    // drawn weapon and hands that block (a shield or torch in the left hand, or a one-handed / two-handed melee weapon
    // with nothing else in the left). TRANSPARENT when it cannot be asked for (no road, hands, back-off); a raise is
    // Fired and starts the row's cooldown (the time from one raise to the next). Combat table. No param.
    // APPENDED, a frozen serialization string (#10).
    inline constexpr const char* kActBlock = "act.block";
    // DRINK A BUFF POTION (feat/buff-potions, ClickUp 1dfcuabd18f): the follower drinks ONE named potion (Choice::actionParam = the
    // AlchemyItem's FormID) whose effect is not a restore: a resist, a fortify, a regeneration, invisibility. Drunk by the SAME road as
    // act.drink_*_potion (Logistics::DrinkPotionForm -> ActorEquipManager::EquipObject, logistics/PotionFx.cpp). IAUS-ONLY like act.bash:
    // produced by scheduler/IausSource.cpp for Iaus::Family::DrinkBuff, in NO board table and no class row, so it is never serialized. If it
    // ever joins the row vocabulary this string becomes a frozen serialization string (#10).
    inline constexpr const char* kActDrinkBuffPotion = "act.drink_buff_potion";
#ifdef MFO_DEV_SELFTEST
    // DEV BUILDS ONLY (CMake MFO_DEV_SELFTEST; ClickUp 1dfcuabcqr7, Docs/SELFTEST.md): "DEV: run self-tests".
    // A STANDING MARKER, never an action: an enabled combat rule holding it turns the self-test runner
    // (native/selftest/) on for that follower; the Evaluator skips the rule, so it never takes a tick.
    // Absent from a release build: there the string is an UNKNOWN action -- the FLWR reader keeps it
    // verbatim, Fire returns FailedOther TRANSPARENT ("unknown action"), and the combat scan falls past it.
    // APPENDED; frozen serialization string (#10).
    inline constexpr const char* kActDevSelftest = "act.dev_selftest";
#endif

    // ── LOGISTICS TABLE (DESIGN §4.8) ───────────────────────────────────────
    // A SEPARATE non-combat table (State::logistics() == tables[1]). It runs on
    // the out-of-combat idle tick and NEVER interleaves with the combat table
    // (§4.8). These opcode strings are the same frozen serialization contract
    // (#10) as the combat ones -- once shipped in a co-save they are permanent.
    //
    // NAMING: cond.self_* mirrors the existing self-vitals conditions; the
    // supply conditions read the follower's OWN inventory/ammo (INVARIANTS #14
    // -- the subject is always the named follower, never the player). act.drink_*
    // and act.loot_* mirror the act.cast_* shape.

    // Supply conditions. conditionParam is a COUNT (a whole number carried in the
    // float), not a percentage -- "fewer than N of this potion", "fewer than N
    // arrows". Cheap in isolation but each walks the follower's inventory, so
    // they are ONLY legible in the logistics table, which ticks at ~1 s out of
    // combat (§4.8.1) where an inventory walk is affordable -- unlike the 133 ms
    // combat tick, whose #23 no-allocation rule these would violate.
    inline constexpr const char* kCondSelfLowHealthPotion  = "cond.self_low_health_potion";
    inline constexpr const char* kCondSelfLowStaminaPotion = "cond.self_low_stamina_potion";
    inline constexpr const char* kCondSelfLowMagickaPotion = "cond.self_low_magicka_potion";
    inline constexpr const char* kCondSelfOutOfArrows      = "cond.self_out_of_arrows";  // param = count of ARROWS carried
    inline constexpr const char* kCondSelfOutOfBolts       = "cond.self_out_of_bolts";   // param = count of BOLTS carried
    // Encumbrance gate -- true when the follower's carried weight is ABOVE
    // param (a fraction of their carry-weight cap, [0,1] like every Percent
    // param). The natural guard rule: "carry weight above 90% -> Wait" stops
    // the loot gambits below it before he loots himself immobile.
    inline constexpr const char* kCondSelfCarryWeightAbove = "cond.self_carry_weight_pct_above";

    // The "hurt / low-magicka / low-stamina out of combat" drink triggers reuse
    // the existing self-vitals conditions (kCondSelfHpBelow / kCondSelfMpBelow /
    // kCondSelfSpBelow) rather than duplicating them -- a percentage read of the
    // named follower is identical whether the rule sits in the combat or the
    // logistics table, and #28 says MFO does not second-guess which table the
    // player put a rule in.

    // Logistics actions.
    //   drink_*  -- consume the BEST (highest-magnitude) restore potion of that
    //               resource the follower already carries, via the AlchemyItem
    //               equip path (DESIGN §4.5 Tier A). Health/Stamina/Magicka only
    //               (§4.8.2), classified by MGEF archetype, never by name.
    //   loot_*   -- take from a nearby corpse/container, gated by the first-dibs
    //               delay + player-looted waiver (§4.8.3, INVARIANTS #22e/#22g/
    //               #22h). Arrows and the three potions are self-contained;
    //               loot_equipment is generalized by category, never by item.
    inline constexpr const char* kActDrinkHealthPotion  = "act.drink_health_potion";
    inline constexpr const char* kActDrinkStaminaPotion = "act.drink_stamina_potion";
    inline constexpr const char* kActDrinkMagickaPotion = "act.drink_magicka_potion";
    inline constexpr const char* kActLootArrows         = "act.loot_arrows";
    inline constexpr const char* kActLootBolts          = "act.loot_bolts";
    // Potion looting comes in FOUR flavours. loot_potions is the catch-all --
    // grab ANY drinkable (health/stamina/magicka/fortify/resist/cure), the
    // "top up on everything" action. The three per-resource actions loot ONLY
    // that restorative (classified by PotionRestores' MGEF archetype, never by
    // name), so a player who wants a healer to hoard only healing potions can
    // say so EXPLICITLY -- the type is the action, not inferred from the paired
    // condition (marth: the catch-all never replaced per-type selection).
    inline constexpr const char* kActLootPotions        = "act.loot_potions";
    inline constexpr const char* kActLootHealthPotion   = "act.loot_health_potion";
    inline constexpr const char* kActLootStaminaPotion  = "act.loot_stamina_potion";
    inline constexpr const char* kActLootMagickaPotion  = "act.loot_magicka_potion";
    inline constexpr const char* kActLootEquipment      = "act.loot_equipment";
    inline constexpr const char* kActLootGold           = "act.loot_gold";
    inline constexpr const char* kActLootJewelry        = "act.loot_jewelry";
    // Logistics valuables/consumables, same shape as gold/jewellery. Soul gems
    // are Valuables tier (held for the player, wait out first dibs); lockpicks
    // are Free tier like ammo -- a consumable nobody competes for.
    inline constexpr const char* kActLootSoulGems       = "act.loot_soul_gems";
    inline constexpr const char* kActLootLockpicks      = "act.loot_lockpicks";
    // Ingredients tier: alchemy reagents, classified by FormType::Ingredient
    // (never by name). Free tier like ammo/lockpicks -- nobody competes for
    // a flower.
    inline constexpr const char* kActLootIngredients    = "act.loot_ingredients";
    // Valuables: MISC items whose gold/weight ratio clears
    // Config::g_valuablesRatio (raw gemstones etc.), excluding anything a more
    // specific category already covers. Grabbed and dibs-protected like other
    // looted goods -- selling them is a separate existing/future path.
    inline constexpr const char* kActLootValuables      = "act.loot_valuables";
    // LOTD awareness (feat/mfo-lotd, ClickUp 86e3edghj, marth 2026-09-24): "Loot
    // museum items". Takes the relics the Legacy of the Dragonborn museum still
    // NEEDS and, with the same rule, SHIPS them: a follower carrying needed items
    // near an enabled Museum Shipments crate walks to it and deposits them
    // (logistics/Lotd.cpp). Offered on the board only while LOTD is detected AND
    // bLootLOTD is on; inert without Harbinger ABI v17. APPENDED -- a frozen
    // serialization string (#10) like every opcode above.
    inline constexpr const char* kActLootMuseum         = "act.loot_museum";
    // STEAL (class plan card G13, ClickUp 1dfcuabczbg follow-up; logistics/Steal.cpp): the Thief's deliberate action. The loose-item loot
    // selection as a superset that ALSO takes OWNED loose items, and ONLY when the witness pre-check proves nobody sees the
    // follower or the player (Steal::Check, which G14 shares). Any hit = the take does not happen (never a refund after the
    // fact). Pickpocket is cut. Logistics table only, no param. APPENDED, a frozen serialization string (#10).
    inline constexpr const char* kActSteal              = "act.steal";
    // PICK LOCKS (card G14, ClickUp 86e3t1gg0): seek nearby LOCKED chests on its own and open them with the existing chest
    // lockpicking (logistics/Lockpick.cpp). An OWNED lock is picked only when Steal::Check passes; town doors stay barred.
    // The opened chest is looted by his ordinary loot rules. Logistics table only, no param. APPENDED, frozen (#10).
    inline constexpr const char* kActPickLocks          = "act.pick_locks";

    // A cheap actor-value-percentage read. Reads THE NAMED actor's state
    // (INVARIANTS #15 -- say whose).
    //
    // Returns 1.0 (full) on any failure, so an unreadable actor never triggers
    // a "below X%" condition. Failing toward NOT acting is the safe default:
    // MFO doing nothing is always compatible, MFO acting on garbage is not.
    //
    // THE MAXIMUM IS NOT GetPermanentActorValue. That call is base + permanent
    // and OMITS the temporary modifier -- which is exactly where fortify-health
    // from gear and potions lands. A follower at 100 permanent wearing +50
    // fortify would read 150/100, clamp to 1.0 while untouched, and still read
    // "full" after losing 50 HP; a "HP < 40%" rule would not fire until 40/150
    // = 27% of true maximum. In a heavily-modded order every follower wears
    // that gear, so this would have shipped as "the heal always comes late".
    inline float Pct(RE::Actor* a_actor, RE::ActorValue a_av) {
        if (!a_actor) return 1.0f;
        auto* avo = a_actor->AsActorValueOwner();
        if (!avo) return 1.0f;
        const float mx = avo->GetPermanentActorValue(a_av) +
                         a_actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, a_av);
        if (mx <= 0.0f) return 1.0f;
        return std::clamp(avo->GetActorValue(a_av) / mx, 0.0f, 1.0f);
    }

    inline float HealthPct(RE::Actor* a)  { return Pct(a, RE::ActorValue::kHealth); }
    inline float MagickaPct(RE::Actor* a) { return Pct(a, RE::ActorValue::kMagicka); }
    inline float StaminaPct(RE::Actor* a) { return Pct(a, RE::ActorValue::kStamina); }

    // Raw current / max of a vital, for the roster H/M/S readout. Max is the SAME
    // permanent+temporary sum Pct divides by (so the number matches the bar), never
    // GetPermanentActorValue alone. Main-thread reads (like Pct).
    inline float VitalCur(RE::Actor* a_actor, RE::ActorValue a_av) {
        auto* avo = a_actor ? a_actor->AsActorValueOwner() : nullptr;
        return avo ? avo->GetActorValue(a_av) : 0.0f;
    }
    inline float VitalMax(RE::Actor* a_actor, RE::ActorValue a_av) {
        auto* avo = a_actor ? a_actor->AsActorValueOwner() : nullptr;
        if (!avo) return 0.0f;
        return avo->GetPermanentActorValue(a_av) +
               a_actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, a_av);
    }

    // The effective "full HP" mark for a HEAL threshold. A heal condition of
    // "HP below 100%" (param 1.0) is otherwise ALWAYS satisfiable -- HealthPct
    // asymptotes to but rarely equals exactly 1.0, so a topped-off target keeps
    // re-triggering forever ("won't stop casting"). Clamp a heal threshold's TOP
    // to this so a target at >= 99.95% counts as full and stops the heal; the
    // SAME value gates the stream heal-full early-stop, so re-dispatch and stream
    // stop agree. Only the top boundary needs it (min(param, kHealFull)); a
    // threshold under 100% is unchanged.
    constexpr float kHealFull = 0.9995f;

}
