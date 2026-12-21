#pragma once
// iaus/Spots.h -- SPOT KINDS: how candidate places are found, which actions pair with them, and how one is scored (S1). PURE.
//
// TO ADD A SPOT KIND: append to kernel/KTypes.h SpotKind, add its row to kernel/KSpots.h kSpotRules and its generator there (GenOf), its class rule in
// SpotKindsFor there, and here its name (kSpotNames) and its generator's host form.
// TO ADD A CONSIDERATION: a kernel/KTypes.h Cons + SpotFacts field, its curve in Catalogue.cpp, its row in kernel/KSpots.h kSpotSet / SpotInput, its fill in
// MovePass.cpp Fill. Nowhere else.
// TO ADD A HOLD CONSIDERATION: a Cons before HoldKept (one run, kernel/KTypes.h kHoldCons) + its SpotFacts field, name, curve and RoleOf line in Catalogue.cpp, its row in
// kernel/KSpots.h kHoldSet / HoldInput, its fill in MovePass.cpp FillHold. Its weight is spot.hold.<name> (TuningFile.cpp, the sim's Tune.h) by itself.
#include "iaus/ClassCurves.h"
#include "iaus/PartyPicture.h"
#include "iaus/kernel/KSpots.h"   // GPU G5b: every body below, one text over the picture, the view and the tuning

namespace MFO::Iaus::Move {

    // What a generator is asked: is this point of the mesh a spot of my kind for this member and this action, and how good (lower = better, world units)?
    // spots::GenInT (kernel/KSpots.h) over the host's types: pic, v, t, m, act, own, target, hasTarget, foe, targetIsAlly, targetUnreachable.
    using GenIn = spots::GenInT<PartyPicture, Env::View, Tuning, Work::Flood>;
    using SpotGen   = bool (*)(const GenIn&, const Cand&, float& a_rank);
    using SpotCheck = bool (*)(const GenIn&, const Cand&, Env::Scratch&);   // the dear half (geometry rays), on the best few only. Null = none

    // His committed spot, for the same action and target: the generator's "better than where I stand" half no longer applies, its direction does.
    [[nodiscard]] bool KeptHolds(SpotKind, const GenIn&, const Cand&);

    bool GenFiring(const GenIn&, const Cand&, float&);      bool CheckSight(const GenIn&, const Cand&, Env::Scratch&);
    bool GenCover(const GenIn&, const Cand&, float&);       bool CheckCover(const GenIn&, const Cand&, Env::Scratch&);
    bool GenHighGround(const GenIn&, const Cand&, float&);
    bool GenChokepoint(const GenIn&, const Cand&, float&);
    bool GenFlank(const GenIn&, const Cand&, float&);
    bool GenHealReach(const GenIn&, const Cand&, float&);
    bool GenPeel(const GenIn&, const Cand&, float&);
    bool GenKite(const GenIn&, const Cand&, float&);
    bool GenRegroup(const GenIn&, const Cand&, float&);
    bool GenRetreatExit(const GenIn&, const Cand&, float&); bool CheckExit(const GenIn&, const Cand&, Env::Scratch&);
    bool GenReachUnreach(const GenIn&, const Cand&, float&);
    // HOLD has no generator: there is one place, his own (HoldPoint), and Phase3 makes its row beside Stay's. This is its gate: the action works from here.
    [[nodiscard]] bool HoldOffered(const PartyPicture& a_pic, const Member& a_m, const RankedAction& a_act, const Tuning& a_t);
    // The point a hold is on: his own, or the standing order's while he is within twice its leash (a hold does not creep with every push). True = the order's.
    [[nodiscard]] bool HoldPoint(const Member& a_m, Env::Vec3& a_p, std::int32_t& a_tri);

    // The host's row of a kind: kernel/KSpots.h kSpotRules (families, needs, which halves there are: the ONE table) plus the name (an INI and class-file key:
    // never renamed) and the two functions' addresses.
    struct SpotKindRow { SpotKind kind; const char* name; SpotGen gen; SpotCheck check; std::uint64_t families; std::uint32_t needs; };
    inline constexpr const char* kSpotNames[kSpotKindCount] = { "stay", "firing", "cover", "high_ground", "chokepoint", "flank", "heal_reach", "peel", "kite", "regroup", "loot_route", "retreat", "reach", "hold" };
    inline constexpr SpotGen kSpotGens[kSpotKindCount] = { nullptr, &GenFiring, &GenCover, &GenHighGround, &GenChokepoint, &GenFlank, &GenHealReach, &GenPeel, &GenKite, &GenRegroup, nullptr, &GenRetreatExit, &GenReachUnreach, nullptr };
    inline constexpr SpotCheck kSpotChecks[] = { nullptr, &CheckSight, &CheckCover, &CheckExit };   // by CheckId
    inline constexpr std::array<SpotKindRow, kSpotKindCount> kSpotKinds = [] {
        std::array<SpotKindRow, kSpotKindCount> k{};
        for (std::size_t i = 0; i < kSpotKindCount; ++i) k[i] = { kSpotRules[i].kind, kSpotNames[i], kSpotGens[i], kSpotChecks[static_cast<std::size_t>(kSpotRules[i].check)], kSpotRules[i].families, kSpotRules[i].needs };
        return k;
    }();
    static_assert([] { for (std::size_t i = 0; i < kSpotKindCount; ++i) if ((kSpotGens[i] != nullptr) != kSpotRules[i].gen) return false; return true; }(), "kSpotGens and kSpotRules disagree on who has a generator");

    // The kinds the mover and the tuning allow now (KindBit mask): `needs` met by the caps, and a pin kind only with t.spotPinKinds on or on a strict road.
    [[nodiscard]] std::uint32_t AllowedKinds(const RoadCaps& a_caps, const Tuning& a_t);
    // The kinds a class may be offered (the ClassGate rule, as families are gated).
    [[nodiscard]] std::uint32_t SpotKindsFor(const ClassGate& a_g);
    // kServesMoveOnly, Pairs: kernel/KSpots.h.
    // An action that IS a movement: standing still does not serve it.
    [[nodiscard]] bool IsMove(Family a_f);

    // The score of the (action, spot) considerations, 0..(boosts). 0 = vetoed. a_terms (optional) receives every term that applies.
    [[nodiscard]] float ScoreSpot(const SpotFacts& a_f, Family a_family, const Profile& a_p, const Tuning& a_t, std::vector<Term>* a_terms = nullptr);

    // ── geometry helpers of the pass ──
    [[nodiscard]] float Dist(const Env::Vec3& a, const Env::Vec3& b);
    void Flood(const Env::View& a_v, const Env::Vec3& a_from, std::int32_t a_tri, const Env::Walker& a_who, float a_radius, int a_maxTris, Work::Flood& a_out, const MeshFacts* a_mesh = nullptr);   // a_mesh: the same walk, with the lengths worked out once
    void Points(const Env::View& a_v, std::int32_t a_tri, const Tuning& a_t, std::vector<Cand>& a_out, const MeshFacts* a_mesh = nullptr);   // the candidate points of one triangle, appended
    void WallVerts(const Env::View& a_v, std::vector<std::uint8_t>& a_out);
    [[nodiscard]] std::uint64_t DoorwayOf(const Env::View& a_v, const std::vector<std::uint8_t>& a_wallVert, std::int32_t a_tri, int a_edge, const Tuning& a_t);   // 0 = not a doorway
    [[nodiscard]] std::array<std::uint64_t, 2> PortalsAt(const Env::View& a_v, const std::vector<std::uint8_t>& a_wallVert, std::int32_t a_tri, const Env::Vec3& a_p, const Tuning& a_t);
    [[nodiscard]] std::uint8_t ExitsAt(const Env::View& a_v, std::int32_t a_tri, const Env::Vec3& a_p, const std::vector<Foe>& a_foes, const Env::Walker& a_who, const Tuning& a_t);
    [[nodiscard]] std::uint8_t OpenOctants(const Env::View& a_v, std::int32_t a_tri, const Env::Vec3& a_p, const Env::Walker& a_who, const Tuning& a_t, const MeshFacts* a_mesh = nullptr);   // the mesh half of ExitsAt
    [[nodiscard]] std::uint8_t ExitsOf(std::uint8_t a_open, const Env::Vec3& a_p, const std::vector<Foe>& a_foes, const Tuning& a_t);   // ... and the foes'
    [[nodiscard]] std::shared_ptr<const MeshFacts> FactsOf(const Env::View& a_v);
    // The per-place facts of a kernel view (KernelViewOf leaves them out): the arrays stay the caller's.
    void KernelFactsOf(Env::ViewK& a_to, const MeshFacts& a_mesh, const std::vector<std::uint8_t>& a_wallVert);
    [[nodiscard]] inline std::uint32_t WalkerBits(const Env::Walker& a_w) { return (a_w.large ? 1u : 0u) | (a_w.opensDoors ? 2u : 0u) | (a_w.unlocks ? 4u : 0u); }   // all a flood reads of him
    [[nodiscard]] bool GeomSees(const Env::View& a_v, const Env::Vec3& a_a, const Env::Vec3& a_b, const Tuning& a_t, Env::Scratch& a_s, const Env::SightTuning& a_sight = Env::kSightTuning);
}
