#pragma once
// native/iaus/kernel/KReach.h -- the one centre-to-centre reach formula in the KERNEL SUBSET (GPU slice G4c1, Docs/research/2026-12/gpu-sim-plan.md
// 4 and 8; marth 2026-12-16, option A: one text).
// MOVED VERBATIM from iaus/ReachBook.h (whose header documents what is learned and who reads it): kRefRadius, the Use enum and the PURE
// CentreReach(blowEdge, comboEdge, use, foeRadius, flat), the reader kernel/KReposition.h's blade readers call. The namespace stays
// Iaus::ReachBook, so every caller is unchanged. iaus/ReachBook.h includes this file and keeps the host's book, the published map (a mutex: host
// only) and the CentreReach / SwingLimit overloads that read it by follower id. The only spelling change: MFO_HD.
// G4c2: Reach::kGate (iaus/Reach.h's) is here too (end of file).
#include "iaus/kernel/KCore.h"

#include <cstdint>

namespace MFO::Iaus::ReachBook {

    inline constexpr float kRefRadius = 22.0f;      // a humanoid body's radius: the seed's conversion from fMeleeReach (centre to centre) to an edge, and the radius of a foe whose own is unread
    enum class Use : std::uint8_t { Blow = 0, Combo = 1 };

    // THE reader behind every centre-to-centre reach question about a_foe (a_foeRadius <= 0 = unread: the humanoid kRefRadius).
    // a_flat = fMeleeReach, answered while nothing is learned for him.
    [[nodiscard]] MFO_HD inline float CentreReach(float a_blowEdge, float a_comboEdge, Use a_use, float a_foeRadius, float a_flat) {
        const float edge = a_use == Use::Blow ? a_blowEdge : a_comboEdge;
        return edge > 0.0f ? edge + (a_foeRadius > 0.0f ? a_foeRadius : kRefRadius) : a_flat;
    }

}

// G4c2: MOVED VERBATIM from iaus/Reach.h (Generate's SwingReach reads it; Reach.h includes this file; the learner is kernel/KReachBook.h).
namespace MFO::Iaus::Reach {

    inline constexpr float kGate = 1.05f / 1.15f;     // the gate's reach as a share of the learned value (see Gate())

}
