#pragma once
// cast/SummonRule.h -- THE SUMMON COUNT RULE (ClickUp 86e3e89w7, card G18, plan Docs/research/2026-12/summon-count-plan.md
// section 3.1). Standard headers only: tools/iaus_harness tests it on the host.
//
// The summon gate is split in two. The MAIN thread reads the engine into FACTS (cast/Summon.cpp SummonFactsOf: how many of
// this spell's creatures are live, appearing, how many commanded actors are listed, the list's limit), and ONE pure function
// judges those facts against the ASKING ROW's count. Facts, not verdicts, are what the caches keep, because each gambit row
// keeps its own count (marth 2026-12-08, Q1): a verdict computed for one row's count is wrong for another row.
//
// To change the count rule, edit Judge. To add a fact, add it here and fill it in SummonFactsOf (main thread only).
//
// WANT 1 IS TODAY'S GATE, CASE BY CASE (plan trap 1). Every existing row is count 1. Judge(facts, 1) gives exactly the answer
// the old SummonGate gave for the same engine state; the harness (tools/iaus_harness SummonRuleRows) enumerates the inputs
// and compares with a literal transcription of the old gate.

#include <algorithm>
#include <cstdint>

namespace MFO::SummonRule {

    // A row's count: 1..7, or kSummonCountMax = "as many as the list allows" (Q2, resolves to the list's limit, never to
    // "no bound", even under the engine's skip-cap flag: plan trap 9).
    inline constexpr int kSummonCountMax = 8;
    inline constexpr int kSummonCountTop = 7;   // the largest explicit count

    struct SummonFacts {
        int   ownLive = -1;            // this spell's summon / reanimate effects whose commanded actor is alive (the effect
                                       //   mirror's test, CasterHasLiveSummon's). -1 = the caster's effects are not read yet
        int   ownAppearing = 0;        // this spell's SummonCreatureEffects still appearing (engine read)
        int   ownEffects = 0;          // this spell's SummonCreatureEffects on the caster, in any state (the old `ownEffect`)
        int   ownEffectsAtCast = 0;    // ownEffects when our own last cast of this spell was made (SummonState)
        bool  castYoung = false;       // our own last cast of this spell is inside fMagicSummonMaxAppearTime + 1 s
        int   listed = 0;              // commandedActors.size(), RAW (dead-but-listed entries included: the engine's count)
        int   otherPending = 0;        // other summon spells of his still appearing (engine effect, or our own cast floor)
        int   limit = 0;               // SummonLimit(caster, spell), the engine's add-commanded-actor arithmetic
        bool  noCap = false;           // the engine's skip-cap flag
        float youngestOwnAgeSec = 1.0e9f;   // age of the youngest own SummonCreatureEffect (large when none). Read by S3.
    };

    enum class Verdict : std::uint8_t { Clear, Live, Landing, Limit };

    // The row's count as a number of creatures: an explicit count clamped to 1..7, "max" = the list's limit (never below 1:
    // a row that casts a summon wants at least one).
    [[nodiscard]] constexpr int EffectiveWant(int a_want, int a_limit) noexcept {
        if (a_want == kSummonCountMax) return a_limit > 1 ? a_limit : 1;
        return std::clamp(a_want, 1, kSummonCountTop);
    }

    // THE RULE. In the order of the old gate (cast/Summon.cpp before 86e3e89w7), so want 1 answers as it did:
    //   1. unread                                   -> Live   (cast nothing: the old CasterHasLiveSummon's unread answer)
    //   2. ownLive >= the row's count                -> Live   (want 1: "a live creature from this spell is up", as before)
    //   3. one of this spell's creatures is appearing -> Landing (one cast of a spell in flight at a time, always)
    //   4. THE CAST FLOOR: our own cast is young and its effect has not shown yet -> Landing.
    //      Want 1: "no own effect at all" (the old test, unchanged). Want 2+: a creature of this spell is normally ALREADY up
    //      when we cast, so "no own effect" would not cover the gap after cast two and a third cast could slip in (plan 3.1,
    //      trap 4); there the own-effect count must have risen above the count at our cast.
    //      Why want 1 keeps the old form: at want 1 the gate never casts while an own creature is live or appearing, so an own
    //      effect present at our cast is a dead / failed one, and the old gate did not hold for it. Keeping the old form keeps
    //      want 1 byte for byte the old behaviour (the review demands it); widening it is a separate decision.
    //   5. the list is full (raw listed + other pending >= limit), unless the engine skips the cap -> Limit
    //   6. Clear: cast.
    [[nodiscard]] constexpr Verdict Judge(const SummonFacts& a_f, int a_want) noexcept {
        if (a_f.ownLive < 0) return Verdict::Live;
        const int want = EffectiveWant(a_want, a_f.limit);
        if (a_f.ownLive >= want) return Verdict::Live;
        if (a_f.ownAppearing > 0) return Verdict::Landing;
        if (a_f.castYoung && (a_f.ownEffects == 0 || (want > 1 && a_f.ownEffects <= a_f.ownEffectsAtCast)))
            return Verdict::Landing;
        if (!a_f.noCap && a_f.listed + a_f.otherPending >= a_f.limit) return Verdict::Limit;
        return Verdict::Clear;
    }

    [[nodiscard]] constexpr const char* VerdictName(Verdict a_v) noexcept {
        switch (a_v) {
        case Verdict::Clear:   return "clear";
        case Verdict::Live:    return "live";
        case Verdict::Landing: return "landing";
        case Verdict::Limit:   return "limit";
        }
        return "?";
    }

}
