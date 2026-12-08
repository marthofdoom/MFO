#pragma once
#include "PCH.h"

// RAPPORT BIAS (ClickUp 1dfcuabc4pq, marth 2026-12-07). A follower who trusts you fights more readily (Aggression), holds his
// ground (Confidence) and helps allies and friends (Assistance).
//
//   OFFSET, not override: a delta on top of his OWN value, clamped to the engine's range for that value.
//   UP ONLY: the lowest rank adds nothing, the top rank adds RapportBiasTuning's peak, linear in between. Low rapport leaves him alone.
//   RUNTIME MODIFIER, never the base data: the delta is added to the actor's TEMPORARY modifier (EngineOps) and this file keeps a
//   ledger of exactly what it added, so it can take exactly that back (dismissal, MFO off for him, the toggle off). Nothing is
//   persisted and no co-save changes: a modifier that reached an old save is swept at first sight (RapportBias.cpp, Tick).
//
// TO CHANGE THE CURVE edit kRapportBiasRows (one row per value: its peak bonus at the top rank and its engine maximum). The rank
// shape (linear from rank I = 0 to rank V = peak) is BiasFor. The two MCM keys scale / switch the whole thing (Config.h).
// Threading: Tick / Release / Reset are WORKER-domain (the g_followers domain, #4); the engine write goes through EngineOps (#83).
namespace MFO::RapportBias {

    struct RapportBiasRow {
        RE::ActorValue av;
        const char*    name;       // the log tag
        float          peak;       // the bonus at the top rank at strength 1.0
        float          engineMax;  // the engine's own range top for this value (Aggression 0-3, Confidence 0-4, Assistance 0-2)
    };
    inline constexpr std::size_t kRows = 3;
    inline constexpr RapportBiasRow kRapportBiasRows[kRows] = {
        { RE::ActorValue::kAggression, "aggr",   2.0f, 3.0f },
        { RE::ActorValue::kConfidence, "conf",   2.0f, 4.0f },
        { RE::ActorValue::kAssistance, "assist", 2.0f, 2.0f },
    };

    // THE shared reader: the bonus for one row at a rank (1..5) and a strength, BEFORE the clamp to the engine range. 0 at rank I.
    float BiasFor(const RapportBiasRow& a_row, std::uint8_t a_rank, float a_strength);

    // Once per pump, after Followers::Refresh, for every tracked follower with MFO on. Applies / adjusts / removes his modifiers
    // when his rank, the toggle or the strength changed (and sweeps a stale one at first sight after a load). Change-only log line.
    void Tick();

    // He leaves MFO's care (dismissal, MFO off, roster removal): take back exactly what was added. Idempotent. WORKER.
    void Release(RE::FormID a_actorID);

    // The ledger is session state: forgotten on a load / revert (ResetAllState, after StopPump). Nothing is written to the engine here.
    void Reset();
}
