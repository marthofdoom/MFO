#pragma once
#include "PCH.h"

// RAPPORT BIAS (ClickUp 1dfcuabc4pq, marth 2026-12-07). A follower who trusts you holds his ground (Confidence) and helps allies and
// friends (Assistance). Aggression is NOT biased (it is an enum whose upper values make a follower attack neutrals and the player).
//
//   OFFSET, not override: a whole step on top of his OWN value, never past the engine's maximum for that value.
//   UP ONLY: ranks I and II add nothing, ranks III and IV add +1, rank V adds +2 (at strength 1.0; BiasStep is the exact rule).
//   MECHANISM: generated MFO.esp ABILITY spells (MFO_GenerateESP.py make_rapport_*; Forms.h kRapportAbilityBase), one constant-effect
//   Value Modifier ability per whole step per value (Confidence +1 / +2, Assistance +1 / +2). MFO adds / removes the right one through
//   EngineOps (AddSpell / RemoveSpell, #83). The .ess keeps them, so on a load MFO reconciles by asking which of ITS OWN abilities he
//   has (HasSpell): no ledger, no co-save, no guessed range. One he should not have (toggle off, rank dropped, dismissed, no longer a
//   follower) is removed at first sight (the fix-forward sweep, Tick). Unexplained state is logged, never guessed.
//   UNINSTALL: the abilities live in the save. If MFO is removed they stay on the followers (the plugin that defines them is gone with
//   it, so the engine drops the missing forms on the next load); with MFO.esp present and the DLL absent, the console
//   `player.removespell <id>` / `<follower>.removespell <id>` with 0x91C..0x91F (local ids, load-order prefix first) removes one.
//
// TO CHANGE THE CURVE edit kRapportBiasRows (one row per value: its peak bonus at the top rank and its engine maximum). The rank
// shape (linear from rank I = 0 to rank V = peak, floored to a whole step) is BiasStep. The two MCM keys scale / switch the whole thing.
// A new step or value is a new ESP row (generator + Forms.h, append only) plus a table row here.
// Threading: Tick / Release / Reset are WORKER-domain (the g_followers domain, #4); the engine writes go through EngineOps (#83).
namespace MFO::RapportBias {

    struct RapportBiasRow {
        RE::ActorValue av;
        const char*    name;       // the log tag
        float          peak;       // the bonus at the top rank at strength 1.0
        float          engineMax;  // the engine's own range top for this value (Confidence 0-4, Assistance 0-2)
    };
    inline constexpr std::size_t kRows = 2;      // = Forms::kRapportRows (Forms.h); row i here is g_rapportAbility[i]
    inline constexpr int         kMaxStep = 2;   // = Forms::kRapportSteps: the largest ability the ESP carries
    inline constexpr RapportBiasRow kRapportBiasRows[kRows] = {
        { RE::ActorValue::kConfidence, "conf",   2.0f, 4.0f },
        { RE::ActorValue::kAssistance, "assist", 2.0f, 2.0f },
    };

    // THE shared reader: the whole step (0..kMaxStep) for one row at a rank (1..5) and a strength, BEFORE the clamp to his room.
    // rank I and II 0, III and IV 1, V 2 at strength 1.0 (floor of peak * (rank-1)/4 * strength).
    int BiasStep(const RapportBiasRow& a_row, std::uint8_t a_rank, float a_strength);

    // Once per pump, after Followers::Refresh, for every tracked follower. Puts him on the ability step he should have (adds / removes
    // our abilities when rank, toggle, strength or his permanent value changed, and at first sight after a load). Change-only log line,
    // plus a read-back line the tick after a write.
    void Tick();

    // He leaves MFO's care (dismissal, MFO off, roster removal): take our abilities off. Idempotent. WORKER.
    void Release(RE::FormID a_actorID);

    // The session cache is forgotten on a load / revert (ResetAllState, after StopPump). Nothing is written to the engine here.
    void Reset();
}
