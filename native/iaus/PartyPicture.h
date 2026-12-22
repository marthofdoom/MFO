#pragma once
// iaus/PartyPicture.h -- WHAT THE MOVEMENT PASS DECIDES FROM (S1, Docs/research/2026-11/movement-plan.md, iaus-sim-v4.md 8.7).
//
// One picture for the whole party, frozen once per decision window. PURE: standard headers only, no engine type, no caller in the DLL yet.
// The holder (the simulator's world, the harness, later the worker in G3) fills the INPUT part, calls MovePass::Freeze, and runs the pass.
// The WORK part is the pass's own. A picture lives across windows: the facts, the path cache and each member's commit carry over.
//
// TO ADD OR CHANGE
//   an input about a member / a foe ...... Member / Foe here, its canonical dump line in MoveDump.h
//   a budget ............................. kMoveBudget (one table)
//   an event that frees a commit ......... Mark
#include "iaus/Core.h"
#include "iaus/EnvQuery.h"
#include "iaus/EnvTrust.h"
#include "iaus/Light.h"
#include "iaus/kernel/KMoveTypes.h"   // GPU G5b: the plain rows, and the kernel twins of the types below

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

namespace MFO::Iaus::Move {

    // The plain rows (FormID ... PathKey, SpotPoint, Assignment, the working rows of Work): kernel/KMoveTypes.h (GPU slice G5b).

    // CACHES OF EXACT INPUTS (S3, the cost of S2). Nothing here changes a result: each value is the one a fresh computation gives, for the same inputs to the last
    // bit, and all of it is dropped when the view's stamp moves. A copied picture (a rollout) shares them; a shared one is never written (Own()).
    struct MeshFacts { std::vector<Env::Vec3> cen; std::vector<std::array<float, 3>> in, out; };   // per triangle: its middle, and per edge the way middle -> edge middle -> the neighbour's middle
    struct ExitMemo { float exitU = -1.0f; std::vector<std::uint16_t> open; };                     // per spot point (KeyOfPoint), for a plain Walker: the open octants (OpenOctants), 0xFFFF = not worked out

    // The pass's working memory for one window. Nothing outside MovePass.cpp / Spots.cpp reads it.
    struct Work {
        using Stage = WorkStage; Stage stage = Stage::Done;
        std::size_t cursor = 0;
        struct Flood { FormID who = 0; std::vector<FloodRow> d; float bound = 0.0f; bool cut = false; [[nodiscard]] float At(std::int32_t a_tri) const; };   // sorted by triangle. < 0 = not reached, so at least `bound` away
        struct Walked { FormID who = 0; std::shared_ptr<const Flood> f; [[nodiscard]] const Flood& Get() const { static const Flood none; return f ? *f : none; } };
        std::vector<Walked> memberFlood, foeFlood;     // memberFlood by party index (empty for who does not decide), foeFlood: the foes whose walk is asked
        // CheckExit's flood of a spot, by (spot, WalkerBits) and for its exact point and reach: the same for every member, action and window of one stamp
        struct ExitFlood { Env::Vec3 p; float radius = -1.0f; std::shared_ptr<const Flood> f; };
        using ExitFloods = std::map<std::pair<SpotKey, std::uint32_t>, ExitFlood>;
        using Hit = SpotHit;
        std::vector<Hit> hits;                         // what the generators found; after Stage::Merge one per key
        using Offer = SpotOffer;                       // sorted by (spot, member, action)
        std::vector<Offer> offers;
        [[nodiscard]] std::uint32_t Offered(std::int32_t a_spot, std::uint32_t a_member, std::uint8_t a_action) const;   // 0 = not his
        std::vector<std::vector<SpotPoint>> points;    // by party index: the candidate points of his gather, once for all his (action, kind) units
        using GenUnit = Move::GenUnit;
        std::vector<GenUnit> gen;
        using PathUnit = Move::PathUnit;
        std::vector<PathUnit> pathUnits;
        using Pair = PathPair;
        std::vector<Pair> pairs;                       // reachable (member, spot)
        std::map<std::pair<FormID, FormID>, Iaus::Tri> reach;   // (member, target): can he walk to it
        std::map<std::pair<FormID, FormID>, float> narrow;      // ... and the narrowest doorway on the way (strict road)
        std::vector<RayAsk> asked;                     // filed this window, not answered yet
    };

    // Work's half of what the pass's text calls (the kernel's: kernel/KMoveTypes.h): Work{}, the walks asked for, one more, the candidate points given up.
    inline void RenewWork(Work& a_w) { a_w = Work{}; }
    [[nodiscard]] inline bool SetWalks(std::vector<Work::Walked>& a_l, std::size_t a_n) { a_l.assign(a_n, {}); return true; }
    inline void AddWalk(std::vector<Work::Walked>& a_l, FormID a_who) { a_l.push_back({ a_who, {} }); }
    inline void DropPoints(Work& a_w) { a_w.points.clear(); }

    struct PartyPicture {
        // INPUT, filled by the holder before Freeze
        std::uint64_t envStamp = 0;                    // View::stamp the caches below were made on (Freeze keeps it)
        double t = 0.0;
        std::vector<Member> party;                     // Freeze sorts by FormID
        std::vector<Foe>    foes;
        std::vector<Area>   areas;
        std::vector<LightAt> light;
        Light::Field lightField;                       // S4: what the actors' own levels (and any sampler) told lately. The holder adds between windows, Freeze ages it
        bool exterior = false;                         // S4: for the detection formula
        Light::DetectGmst detect;                      // S4: the list's own numbers
        RoadCaps caps;
        Env::SightTuning sight;                        // the geometry rays' rules (what is worth asking). Shipped = Env::kSightTuning; the sim's sight layers are switches
        // THE TRUST TABLE (S3). The holder writes it whenever it lives something (Trust::Leg, Note, Walked), and takes `log` to print. The pass reads the copy
        // Freeze makes, so nothing that happens between Freeze and Adopt changes a window.
        Trust::Table trust;
        Trust::Table trustNow;                         // frozen
        std::vector<float> avoid;                      // per triangle: what a route pays there (1 = plain). Empty while everything is trusted
        std::uint32_t trustGen = 0;
        // carried across windows
        std::map<PairKey, PairFact> facts;
        std::map<PathKey, PathFact> paths;
        std::vector<RayAsk> carried;                   // wanted, not answered: asked first next window
        std::vector<RayAsk> late;                      // filed in an earlier window, not answered yet, oldest first: an answer is still taken
        std::vector<std::uint8_t> wallVert;            // per vertex: an end of a Wall edge (the doorway test), for envStamp
        std::shared_ptr<const MeshFacts> mesh;         // for envStamp
        std::shared_ptr<ExitMemo> exitMemo;
        mutable std::shared_ptr<Work::ExitFloods> exitFlood;   // bounded (kExitFloods); copied before a write while another picture shares it
        struct Still { FormID who = 0; Env::Vec3 p; std::int32_t tri = -1; std::uint32_t bits = 0; float radius = -1.0f; std::shared_ptr<const Work::Flood> flood; float exitU = -1.0f; std::uint8_t open = 0; };
        std::vector<Still> still;                      // a body that has not moved at all: its walk and its ways out are last window's
        std::uint32_t window = 0;
        // this window
        std::vector<Spot> pool;                        // sorted by key
        MoveCounts counts;
        Work work;
        // Everything the pass remembers (ResetAllState's half, and a new cell's).
        void Clear() { *this = PartyPicture{}; }
    };
}
