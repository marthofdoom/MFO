#pragma once
#include "PCH.h"
#include "State.h"

// The evaluator. DESIGN.md §4.3. PURE READS -- no engine mutation, ever
// (INVARIANTS #23). Given a follower and their combat table, returns the first
// rule whose condition is true, top-down. That is the whole contract.

namespace MFO::Eval {

    // WHO produced a Choice (IAUS card I1, design 1.3). Runtime only, never serialized. Today every
    // Choice is Table: the IAUS source (card I6) is the second value. Append-only.
    enum class Source : std::uint8_t { Table = 0, Iaus = 1 };

    struct Choice {
        // ORDER + IDENTITY of the choice (was `ruleIndex`, card I1). Lower outranks. -1 = no choice
        // (Scheduler::Rank::kNone). For a Table choice it IS the row index in the table that was scanned
        // (Scheduler::Rank::OfTableRow), so every table-side index read stays exact; an IAUS choice carries
        // Iaus::RankOf(epoch) instead, which is never a row index (only the table source indexes rows).
        int         rank = -1;
        Source      source = Source::Table;
        std::string actionOpcode;
        RE::FormID  actionParam = 0;
        std::uint8_t subject = 0;
        // #68: a SPECIFIC follower target, carried straight from the
        // Gambit (0 = use `subject`'s enum instead). Actuation's
        // ResolveCastTarget is the only reader.
        RE::FormID  subjectActorForm = 0;

        // The foe a selector condition chose. Only set by foe selectors; empty
        // for self/player rules. Carried as a HANDLE, never a pointer -- the
        // scheduler acts on it after the evaluator returns (#2).
        RE::ActorHandle target;

        // #2: the FIRING rule's own condition, carried verbatim so Actuation can
        // re-apply the rule's status requirement to an AUTO beneficial fan-out --
        // a "Self: Health < 30% -> Heal (Auto)" then heals only allies under 30%,
        // not everyone below full. Runtime-only, never serialized (Choice is the
        // evaluator's per-tick output, not save state). Empty/0 when no rule matched.
        std::string conditionOpcode;
        float       conditionParam = 0.0f;

        // 86e3e89w7 S1: the firing ROW's summon count (Gambit::summonCount: 1..7, or SummonRule::kSummonCountMax = as many as
        // the list allows). Read only by the summon roads (CastSummonOnce's a_want, Fire's g_firingSummonWant). 1 = one per
        // spell, the behaviour before the count. An IAUS choice leaves it 1 (marth 2026-12-08, Q4). Runtime-only.
        std::uint8_t summonWant = 1;

        // act.exploit: why the row found nothing to use (scheduler/ExploitRow.cpp); Fire passes the row over with it. Runtime-only.
        std::string note;
        // act.exploit: the spell of the SAME row whose claim this choice takes the place of. Set only by scheduler/ExploitRow.cpp, read only by Fire
        // (act.cast_target, act.equip_silver), which releases it at the last moment before the choice acts. 0 = nothing (every other choice). Runtime-only.
        RE::FormID  displaces = 0;
    };

    // Scan ONE of a_follower's tables top-down; first true condition wins.
    // Reads a_follower's and (for player conditions) the player's state -- both
    // named explicitly, neither defaulted (INVARIANTS #14).
    //
    // a_table selects combat() or logistics() -- the two never interleave
    // (§4.8), so the caller decides which by the follower's combat state, and a
    // single scan function serves both because first-match-wins is identical.
    // Foe selectors only ever appear in the combat table; out of combat they
    // find no combat group and fall through harmlessly, so no special-casing.
    //
    // Returns rank == -1 when nothing matched: the caller then makes NO
    // engine call at all (§4.4's do-nothing guarantee).
    //
    // a_startIndex lets BOTH callers resume the scan past a rule that matched
    // but whose action did nothing: logistics past a "loot potions" with no
    // potions nearby, and the combat scheduler past any TRANSPARENT outcome
    // (satisfied equip, unaffordable cast, empty potion stack -- GAMBIT_FLOWS
    // §2/H1), so a near-always-true rule cannot SHADOW the useful rules below
    // it. Opaque outcomes (act.wait, a latched attack, the cast-grace hold)
    // still consume the tick -- the caller decides; this function just scans.
    Choice Evaluate(RE::Actor* a_follower, const FollowerState& a_state,
                    Table a_table = Table::Combat, int a_startIndex = 0);

    // True when the right hand holds a bow or crossbow, or either hand holds a staff: the
    // ranged / spell swing. Evaluator's own-ray basis choice and the ch.20 target pin's
    // own-line-of-sight flag (apmf/Excursion.cpp, via Targeting.cpp) share this one test.
    bool HoldsBowOrStaff(RE::Actor* a_actor);

    // The follower's currentCombatTarget if it is USABLE as a gambit target, else nullptr: not dead or
    // disabled, 3D loaded, present in his combat group's targets and not kTargetLost, hostile to him (no
    // brawl partner). The one definition shared by the current-target selectors (Foe: Target within /
    // beyond, Foe targeted: Unholy) and the Scheduler's silver-hold demotion. Pure reads, one group read
    // lock inside (#23); call it with no other lock held. Returns a ref-counted pointer, so the actor stays alive for the caller's use.
    RE::NiPointer<RE::Actor> CurrentTargetIfTrackable(RE::Actor* a_self);

}
