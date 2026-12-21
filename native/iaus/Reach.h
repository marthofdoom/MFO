#pragma once
// iaus/Reach.h -- THE SWING REACH, LEARNED FROM WHAT HIT AND WHAT MISSED (ruling Q68, marth 2026-11-11).
// LandingCrew's idea for MFO, as the rest of iaus/.
//
// marth: "precision reach will be different for every single weapon. so find one formula won't work." and "In game I
// would measure by whether it hits or not. A miss that should have hit (based on distance alone) lowers the distance,
// hits distance is also tracked."
//
// So the reach the SWING gate uses (the power attack, later the bash; ruling Q70: never the target choice) is not a
// constant and not a formula. It is one number per (follower, weapon, swing kind) that starts at the best estimate
// there is (Precision's own for that weapon when the bridge answers, else the vanilla fMeleeReach) and then follows
// the outcomes of his committed swings:
//   a HIT at distance d   says the reach is at least d;
//   a MISS at distance d  says the reach is under d, when d was inside the reach he believed in.
//
// THE ESTIMATOR. Keep the last kWindow outcomes and the present value r. After every outcome the new r is the
// distance of the LONGEST HIT THE EVIDENCE SUPPORTS: over every split point, count the misses inside it (weight
// kMissWeight: a whiff wastes the swing, its stamina and its cooldown) and the hits beyond it (weight 1: a swing he
// would not have tried), take the split with the lowest count (on a tie the one nearest the present value), and r is the longest hit under
// that split. The present r itself votes as one hit, which is what makes the value a memory and not only a window: a
// miss that has left the window does not let r jump back up. With no hit under the split r goes just under the
// shortest miss. One outcome moves r by at most kStep of itself, and r never leaves [kFloor, kCap] x the start value.
//   It rises only on a real hit beyond r (the gate lets him try up to 1.15 x r, and the engine's own swings are
//   outcomes too), so it cannot creep. It falls on a miss inside r that no longer hit contradicts. One stray miss
//   (the target stepped aside) is outvoted by the hits recorded beyond it.
//
// NO EXPIRY (principle 9: a floor is safe, an expiry is not). Nothing here reads a clock: the window is counted in
// swings, so a follower who has not swung for a minute knows what he knew.
//
// PURE: standard headers and the kernel subset only. The engine side (which events are a committed swing, a hit, a miss "by distance alone")
// is its own card; this file is what the game, the harness and the simulator all run.
#include "iaus/kernel/KReach.h"       // kGate (GPU G4c2)
#include "iaus/kernel/KReachBook.h"   // the estimator itself (GPU G6n)

namespace MFO::Iaus::Reach {

    // kWindow, kMissWeight, kFloor, kCap, kStep, kUnderMiss and struct Learner: kernel/KReachBook.h (GPU slice G6n, one text). kGate: kernel/KReach.h.

}
