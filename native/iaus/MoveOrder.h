#pragma once
// iaus/MoveOrder.h -- THE ORDER a movement assignment becomes (tight-movement-plan.md 6.3 and 11 item 1): mode, point, leash, arrival. PURE, no caller in the DLL yet.
//
// The modes are Harbinger's own (APMF_API.h MoveMode, ABI 48: Free 0, Stand 1, GoTo 2, Kite 3, Disengage 4, Path 5). The pass says WHO STANDS WHERE, this says
// what the engine is asked for. Free = no order: the engine fights as it does today. Path is in the vocabulary (the pass emits single points, so it emits none).
//
// TO ADD OR CHANGE
//   which mode a spot kind asks for ...... kernel/KMoveTypes.h kOrderRows (one table, its ORDER is the precedence when a place is good for several kinds)
//   a mode the oracle may order .......... one row of kOrderRows plus its cap
//   Free against a hold .................. Spots.cpp kHoldSet (scored, no rule). A radius: t.order* (Core.h Tuning)
//   a cap a kind needs ................... Spots.h kSpotKinds needs + Spots.cpp AllowedKinds
#include "iaus/Spots.h"

namespace MFO::Iaus::Move {

    // OrderRow, kOrderRows (THE TABLE), OrderRowOf: kernel/KMoveTypes.h (GPU slice G5b).

    // The order of one assignment. a_m.order is the one that stands: an order that says the same keeps its point and its gen.
    // a_as.kinds is read through what the caps and his class allow NOW: a bit whose cap went off since he committed orders nothing.
    [[nodiscard]] MoveOrder OrderOf(const PartyPicture& a_pic, const Member& a_m, const Assignment& a_as, const Tuning& a_t);
}
