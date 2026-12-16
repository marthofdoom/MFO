#pragma once
// iaus/Reposition.h -- batch I (T2): the PURE questions behind the three short moves IAUS asks Harbinger for besides the hide run:
//   H4   a mage's spell range (the distance he should fight at, from the spell in his hand) and the minimum under which he backs off
//   Q-T2-3  the Mercenary's back-off (two or more foes press him)
//   G18  the hidden step (hidden with no blow ready: close on a foe that does not detect him, quietly)
// Standard types only (iaus/Snapshot.h), so the off-line harness and the simulator read the very same answers as the game.
//
// GPU slice G4c1 (Docs/research/2026-12/gpu-sim-plan.md 8, marth 2026-12-16 option A: one text): every body lives in iaus/kernel/KReposition.h,
// templated over the snapshot type (the DLL, the harness and the CPU sim instantiate it with their real structs; a GPU build with the views of
// kernel/KSnap.h). The names and the namespace (Iaus::Reposition) are unchanged, so every caller is too. TO CHANGE a rule: kernel/KReposition.h.
#include "iaus/ConsumableWorth.h"
#include "iaus/Estimate.h"
#include "iaus/ReachBook.h"
#include "iaus/Snapshot.h"
#include "iaus/kernel/KReposition.h"
