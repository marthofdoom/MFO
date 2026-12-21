#pragma once
// iaus/Light.h -- LIGHT: how lit is this place, who wants the dark, and what light does to being detected (S4, movement-plan.md 3). PURE: standard headers only, no
// engine type. ONE reader for each question, for every consumer (the spots, the cast rows, later cast/Auto.cpp and logistics/Service.cpp). Nothing in the DLL fills
// the inputs yet (G6), and every reader is NOT APPLICABLE without them: UNKNOWN LIGHT IS NEVER DARK.
//
// WHERE A LEVEL COMES FROM. Samples with a place and a time: actors are light meters (the engine's own cached level of an actor in high process), a point sampler if
// probe L1 proves one, the lab's field. Add keeps the freshest one a cell. At answers with the nearest one and how much it is worth (distance and age).
//
// TO ADD A SOURCE: a Source row and whoever calls Add. TO ADD A REASON TO WANT THE DARK: a Combatant field and one line of WantsNow. TO CHANGE A NUMBER: t.light* (Core.h
// Tuning). TO ADD A CONSUMER of a spot's light: MovePass.cpp FillStatic.
#include "iaus/EnvQuery.h"
#include "iaus/kernel/KLightField.h"   // GPU G5b: the field's readers and writers, the detection formula
#include "iaus/kernel/KLight.h"   // GPU G4c1: the readers Generate calls (WantsNow, WantsDark, WantsLightEnded, RecipientRank, MayEnd, InParty)
#include "iaus/Snapshot.h"

#include <vector>

namespace MFO::Iaus::Light {

    // Source, Sample, Read, kCellU, kFieldSamples, Add, Decay, At: kernel/KLightField.h (GPU slice G5b).
    struct Field { std::vector<Sample> samples; };      // in the order they were added (a replaced one keeps its place)
    static_assert(FieldContract<Field>, "Field breaks the light field contract");

    // ── who wants the dark ──
    // WantsNow (he sneaks, hides or is invisible), WantsDark (for a CAST at him, with the one hysteresis), WantsLightEnded (whose light of OURS is
    // ended) and RecipientRank (whom a light goes to): iaus/kernel/KLight.h (GPU slice G4c1, templates over the Combatant contract).
    // A light cast's TIER (Decide.cpp: a lower one is always first): 0 the player whose light is known, 1 a member whose light is known, 2 and 3 the same where nobody
    // knows how lit he stands. Inside a tier the score says (view and need). Facts::lightRank 0 = the player (RecipientRank).
    inline constexpr int kCastTiers = 4;
    [[nodiscard]] inline int CastTier(const Facts& a_f) { return (a_f.recipientLight >= 0.0f ? 0 : 2) + (a_f.lightRank == 0.0f ? 0 : 1); }
    // MayEnd (a light of OURS that may be ended) and InParty: iaus/kernel/KLight.h (GPU slice G4c1).

    // ── the engine's detection formula ──
    // Moved whole from tools/iaus_sim/Detect.h (source and grades: there, and Docs/research/2026-11/calculate-detection-re.md). The sim includes this one.
    // Values: what Skyrim.esm ships. A holder reads the list's own by name.
    // DetectGmst, DetectIn, DetectOut, DetectLightTerm, DetectLevel: kernel/KLightField.h (GPU slice G5b).
    // The numbers DetectLevel reads, in order (the golden dump's line). A new one goes at the end.
    template <class G, class F> void EachFormulaNumber(G& g, F&& f) {
        for (auto* p : { &g.base, &g.skillMult, &g.alertMod, &g.combatMod, &g.percMin, &g.percMax, &g.maxDist, &g.extDistMult, &g.flyDistMult, &g.attenExp, &g.nonTargetDistMult, &g.losAngle, &g.losMultExt, &g.losMultInt,
                         &g.viewCone, &g.soundsMult, &g.soundLosMult, &g.actionMult, &g.runningMult, &g.weightBase, &g.weightMult, &g.lightMult, &g.lightExtMult, &g.lightMoveMult, &g.lightRunMult, &g.lightMod, &g.lightMax,
                         &g.largeSizeMult, &g.barSneak }) f(*p);
    }
}
