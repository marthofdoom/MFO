#pragma once
// iaus/Disengage.h -- card G3's questions to the snapshot: HAS A FOE FOUND HIM, and (for a class that flees rather than hides)
// IS HE HURT UNDER THREAT? PURE (std types only), so the off-line simulator and the harness read the same answer as the game.
//
// "Has a foe found him" is G2 Layer 1's verdict: each foe's own combat-group record of the follower, read into
// `Combatant::detectsMe` (iaus/Hide.h). Yes = the engine says that foe has him. Unknown and No both mean it does not.
#include "iaus/Snapshot.h"
#include "iaus/kernel/KDisengage.h"   // GPU G4b: every body lives there, templated over the snapshot type (one text: DLL, sim, GPU)

#include <algorithm>

namespace MFO::Iaus::Disengage {

    // kFleeHealthLine, FoeHasFound, Found, DetectShare, Threatened and FleeWanted (THE one flee predicate: Candidates.cpp, Generate.cpp and the
    // simulator's Policy.h call it): kernel/KDisengage.h (GPU slice G4b), the same namespace and names, templates over the snapshot type.

}
