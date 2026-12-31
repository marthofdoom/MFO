#pragma once
// native/iaus/kernel/KMoveTypes.h -- THE MOVEMENT PASS'S TYPES IN THE KERNEL SUBSET (GPU slice G5b, Docs/research/2026-12/gpu-g5-plan.md 1 to 4).
// iaus/PartyPicture.h is still the contract (who fills what, when). This file holds, in the same namespace and under the same names:
//   1. THE PLAIN ROWS, MOVED VERBATIM from iaus/PartyPicture.h and MoveOrder.h (_agentlogs/mfo/gpu-g5b-scripts/gen_spots.py regenerates this file and logs
//      each substitution). The rows nested in Work have names of their own here (WorkStage, SpotHit, SpotOffer, GenUnit, PathUnit, PathPair); Work
//      names them as before. Two types changed: PairKey and a flood's row are Kern::KPair (std::pair is not trivially copyable), the same members
//      in the same order.
//   2. THE KERNEL TWINS of the types that own containers: FloodK, WalkedK, WorkK, PartyPictureK (the host's: iaus/PartyPicture.h), and the spot
//      generators' working memory SpotScrK (the host's SpotScr: iaus/Spots.cpp).
//   3. THE CONTRACTS of what kernel/KSpots.h reads.
//   4. THE CAPACITIES: MoveShape -> MoveCaps (CapsFor), and the layout (CarvePicture, CarveSpotScr). The one place a movement bound is stated.
// WHAT A TWIN DOES NOT HAVE: the caches of exact inputs (still, exitMemo, exitFlood: they change no result, a kernel computes fresh) and the trust
//   log. pic.mesh is the view itself (ViewK::cen / in / out), pic.wallVert is ViewK::wallVert. facts and paths are state, in both.
// TO ADD an input or a row member: here (the plain rows are one text). A list: Work / PartyPicture, its twin, its capacity in CapsFor and Carve.
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KEnv.h"
#include "iaus/kernel/KLightField.h"
#include "iaus/kernel/KList.h"
#include "iaus/kernel/KTrust.h"
#include "iaus/kernel/KTuning.h"   // MoveTuningContract
#include "iaus/kernel/KTypes.h"

#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>

// ── 1. The plain rows ──────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
namespace MFO::Iaus::Move {

    using FormID = std::uint32_t;

    // ── spots ──
    // A spot's identity, stable across windows while the mesh's stamp stands: triangle * 4 + which of its points. A member's own place is kStayBit | FormID.
    using SpotKey = std::uint64_t;
    inline constexpr SpotKey kStayBit = std::uint64_t{ 1 } << 63;
    [[nodiscard]] MFO_HD inline constexpr SpotKey KeyOfPoint(std::int32_t a_tri, int a_sub) { return static_cast<SpotKey>(static_cast<std::uint32_t>(a_tri)) * 4u + static_cast<SpotKey>(a_sub); }
    [[nodiscard]] MFO_HD inline constexpr SpotKey KeyOfStay(FormID a_who) { return kStayBit | a_who; }
    [[nodiscard]] MFO_HD inline constexpr std::uint32_t KindBit(SpotKind a_k) { return 1u << static_cast<unsigned>(a_k); }

    enum Need : std::uint32_t { kNeedPin = 1, kNeedFacing = 2, kNeedGait = 4, kNeedKite = 8, kNeedDisengage = 16, kNeedStrict = 32 };   // what a kind needs of the mover
    struct RoadCaps { bool point = true, hold = true, pin = false, facing = false, gait = false;   // what the mover can do NOW (the ABI today: point and hold)
        // STRICT MOVEMENT (ABI 48, kMoveCaps_*): an order is a point that is kept. A strict road IS a pin, whatever t.spotPinKinds says (marth: cover, chokepoint
        // and flank stay on), and it refuses the kite and the disengage kind unless their cap is on. Without strict the two are read by nobody.
        bool strict = false, kite = false, disengage = false; };

    struct Spot {
        SpotKey key = 0; Env::Vec3 p; std::int32_t tri = -1;
        std::uint32_t kinds = 0;                       // KindBit
        std::array<std::uint64_t, 2> portals{};        // the doorways a body here stands in. 0 = none
        std::uint8_t exits = 0;                        // routes out (octants) not toward a foe
    };

    // ── facts shared by the party: "that actor sees that spot", keyed (spot, actor) ──
    struct PairFact { Iaus::Tri sees = Iaus::Tri::Unknown; double t = 0.0; std::int32_t actorTri = -1; Env::Vec3 actorAt, spotAt; };
    using PairKey = Kern::KPair<SpotKey, FormID>;
    inline constexpr std::int32_t kAnyTri = -2;        // a fact whose viewer's triangle is not known: only how far he moved counts
    // t / viewerAt / viewerTri: the window's freeze the question was filed at.
    struct RayAsk    { SpotKey spot = 0; Env::Vec3 p; FormID viewer = 0; double t = 0.0; Env::Vec3 viewerAt; std::int32_t viewerTri = -1;
                       MFO_HD bool operator==(const RayAsk& o) const { return spot == o.spot && viewer == o.viewer; } };
    // t >= 0: when the ray was cast and where the viewer stood (a road that answers later than its window says so). t < 0: as the question was FIRST filed.
    struct RayAnswer { SpotKey spot = 0; FormID viewer = 0; Iaus::Tri sees = Iaus::Tri::Unknown; double t = -1.0; Env::Vec3 viewerAt{}; };

    // ── orders (MoveOrder.h) ──
    enum class MoveMode : std::uint8_t { Free = 0, Stand, GoTo, Kite, Disengage, Path, kCount };   // = Harbinger's MoveMode, never renumbered
    struct MoveOrder {
        MoveMode mode = MoveMode::Free;
        Env::Vec3 p; std::int32_t tri = -1;
        float leashR = 0.0f, arriveR = 0.0f;
        std::uint32_t flags = 0;                       // MoveFlags. 0: lunges allowed, dodge allowed (marth)
        FormID target = 0;                             // what the action he goes there for is aimed at (diagnostics, never an input of the mover)
        std::uint32_t gen = 0;                         // goes up with every order that is another one
        [[nodiscard]] MFO_HD bool Same(const MoveOrder& o) const { return mode == o.mode && (mode == MoveMode::Free || (p.x == o.p.x && p.y == o.p.y && p.z == o.p.z && tri == o.tri && leashR == o.leashR && arriveR == o.arriveR && flags == o.flags)); }
    };

    // ── members and foes ──
    enum Mark : std::uint32_t {   // a REAL event since the last pass: it frees a committed member for the next pass, it never runs one
        kMarkTargetGone = 1, kMarkPathBlocked = 2, kMarkSightLost = 4, kMarkHitHard = 8, kMarkOrder = 16, kMarkCombatEnd = 32, kMarkArrived = 64,
        kMarkActionChanged = 128 };
    struct Commit {
        bool on = false;
        SpotKey key = 0; Env::Vec3 p; std::int32_t tri = -1; std::uint32_t kinds = 0;
        RankedAction act;                              // the action the spot was chosen for
        RankedAction held;                             // the action he held when it was chosen (top[0]): a change of it is an event
        double at = 0.0;
    };
    struct Member {
        FormID id = 0; Env::Vec3 p; std::int32_t tri = -1; float ageSec = 0.0f;
        bool  decides = true;                          // false: a body of the party the pass plans around (the player)
        std::array<RankedAction, 3> top{}; std::uint8_t nTop = 0;   // TopRanked: held action first
        std::uint8_t classId = 0xFF;                   // which Profile (ClassProfiles)
        std::uint32_t kinds = 0xFFFFFFFFu;             // SpotKindsFor(his ClassGate)
        Env::Walker who; float speed = 370.0f;
        Env::Vec3 anchor; float leash = 0.0f;          // 0 = no leash
        Env::Vec3 anchorVel; bool anchorMoves = false; // S5-A: the anchor's own walk, u/s. anchorMoves false = not read: only where it is counts (Cons::HoldPlayer)
        bool  wantsDark = false;                       // S4 (Light::WantsNow or a sneak class): the light facts are read for him, and for nobody else
        float sneakSkill = -1.0f;                      // S4: his Sneak, perks included (DetectIn::skillT). < 0 = not read: spot_detected does not apply
        bool  invisible = false;
        Commit commit;
        MoveOrder order;                               // the order that stands (MovePass::Orders writes it, the holder may reset it)
        std::uint32_t marks = 0;                       // the holder's INBOX: set at any time, also between Freeze and Adopt. Freeze takes it, Adopt never touches it
        // frozen by MovePass::Freeze
        std::uint32_t seen = 0;                        // the marks this window decides on (the inbox it took + what Freeze found). Adopt clears it
        std::array<std::int32_t, 2> threats{ -1, -1 }; // his nearest foes that target him, indexes into PartyPicture::foes
        std::array<std::uint64_t, 2> portals{}; std::uint8_t exits = 0;
        bool  fixed = false;                           // committed and unmarked: a fixed assignment this window
    };
    struct Foe { FormID id = 0; Env::Vec3 p; std::int32_t tri = -1; float ageSec = 0.0f; FormID target = 0; float faceX = 0.0f, faceY = 0.0f;   // facing: unit, 0 0 = unknown
        float skill = -1.0f;                           // S4: its perception skill (DetectIn::skillO). < 0 = not read
        // S5-A (the hold): how far it strikes by hand (both bodies in it), its run in u/s, whether it fights at range (a bow, a spell). < 0 / Unknown = not read
        float reach = -1.0f, speed = -1.0f; Iaus::Tri ranged = Iaus::Tri::Unknown; };
    struct Area { Env::Vec3 p; float r = 0.0f; };                    // an active hostile area
    struct LightAt { SpotKey key = 0; float level = 0.0f; };         // A POINT SAMPLER's answer at a pooled spot (S4 / G6, probe L1): filled after Phase1, before Phase3. Absent = the field below answers, or nobody (unknown, never dark)

    // ── budgets. THE ONE TABLE ──
    // 32 facts is the RATE of new sight answers a window buys. 24 spots is the POOL whose sight is asked at all. A firing spot needs its target's fact and up to two
    // threats': 32 facts make 10 to 32 fresh spots a window, and facts are reused for as long as both ends stand, so 16 to 24 spots stay answered (the plan's section 2
    // item 4 and the brief's number are the same budget from two sides). The other pooled spots are scored with sight unknown. [probe-ray] replaces factsPerWindow.
    struct MoveBudget {
        int   spots = 64;            // the party's pool
        int   answeredSpots = 24;    // pooled spots whose sight is asked
        int   factsPerWindow = 32;   // (spot, actor) sight questions a window
        int   paths = 80;            // path searches a window, after the cache
        int   triples = 1920;        // (member, action, spot) scored
        float sliceMs = 3.0f;        // worker time a pump tick gives phase 1
        int   gatherTris = 2048;     // triangles a flood closes (a bound on the worst mesh: spotRadius 1500 of 64-unit cells is about 3400). A flood it cuts is counted
        int   lateAsks = 64;         // filed questions of earlier windows an answer may still come for
        int   foeFloods = 8;         // foes whose own walk is flooded (kite)
        int   perGen = 3;            // spots a kind keeps for one member and action
        int   geomPerGen = 64;       // ... of which this many may be tested with geometry rays
        int   pathSamples = 4;       // points of a walk tested for exposure
    };
    inline constexpr MoveBudget kMoveBudget{};
    inline constexpr std::size_t kExitFloods = 256;   // memory only: past it the cache is emptied
    // What a budget cost this window. The pass counts, the holder logs (once per fight).
    struct MoveCounts { std::uint32_t spotsDropped = 0, pathsSkipped = 0, asksShort = 0, asksCarried = 0, triplesDropped = 0, generated = 0, paths = 0, triples = 0,
        unfinished = 0,                                // Phase3 ran before Phase1 was done
        floodsShort = 0,                               // a flood stopped at gatherTris inside spotRadius
        viewChanged = 0,                               // the mesh changed under the window: phase 1 was dropped, everyone uncommitted stays
        lateDropped = 0; };                            // filed questions given up on

    struct PathFact {
        bool reachable = false; float length = 0.0f, climb = 0.0f, drop = 0.0f;
        Env::Vec3 from; std::array<Env::Vec3, 8> at{}; std::uint8_t nAt = 0;
        std::array<std::uint64_t, 6> portals{}; std::uint8_t nPortals = 0;
        std::array<Env::Vec3, 16> via{}; std::uint8_t nVia = 0; float narrow = -1.0f;   /* a walk to an actor, strict road: the narrowest doorway on it, t.spotPortalU when there is none */   // the walk as points at most 128 apart (farther on a long one), its end the last: what trust reads
    };
    struct PathKey { FormID who = 0; std::int32_t fromTri = -1; SpotKey to = 0; std::int32_t toTri = -1; bool actor = false; auto operator<=>(const PathKey&) const = default; };

    // ── the pass's working rows (Work's nested types) ──
    using FloodRow = Kern::KPair<std::int32_t, float>;   // (triangle, walk to it), a flood's list sorted by triangle
    using HeapRow = Kern::KPair<float, std::int32_t>;    // (walk, triangle), Flood's heap
    // The walk to a triangle in a flood's list. < 0 = not reached.
    template <class L>
    [[nodiscard]] MFO_HD inline float WalkAt(const L& a_d, std::int32_t a_tri) {
        const std::size_t i = Kern::LowerBound(a_d.data(), Kern::Count(a_d), a_tri, [](const FloodRow& a, std::int32_t b) { return a.first < b; });
        return i != Kern::Count(a_d) && a_d[i].first == a_tri ? a_d[i].second : -1.0f;
    }
    struct SpotPoint { SpotKey key = 0; Env::Vec3 p; std::int32_t tri = -1; float walk = 0.0f; float lit = 0.0f; };   // lit: what its known light adds to its rank (S4, for who wants the dark)
    using Cand = SpotPoint;
    enum class WorkStage : std::uint8_t { Flood, Generate, Merge, Place, Select, Offer, Queue, Paths, Asks, Done };
    struct SpotHit { Spot s; std::int32_t rank = 0; };
    // A spot is SHARED, what it is good for is not: a kind is a claim about ITS member, action, target and threats. Every pooled spot is asked again per
    // (member, action), so a retreat of one member is never another's walk toward his own attacker. Sorted by (spot, member, action).
    struct SpotOffer { std::int32_t spot; std::uint32_t member; std::uint8_t action; std::uint32_t kinds; };
    // The kinds of one offer in a sorted list of them, 0 = not his (Work::Offered).
    template <class L>
    [[nodiscard]] MFO_HD inline std::uint32_t OfferedIn(const L& a_offers, std::int32_t a_spot, std::uint32_t a_member, std::uint8_t a_action) {
        const std::size_t i = Kern::LowerBound(a_offers.data(), Kern::Count(a_offers), a_spot, [&](const SpotOffer& o, std::int32_t) {
            return o.spot != a_spot ? o.spot < a_spot : o.member != a_member ? o.member < a_member : o.action < a_action; });
        return i != Kern::Count(a_offers) && a_offers[i].spot == a_spot && a_offers[i].member == a_member && a_offers[i].action == a_action ? a_offers[i].kinds : 0u;
    }
    struct GenUnit { std::uint32_t member, action, kind; };
    struct PathUnit { std::uint32_t member; std::int32_t spot; FormID actor; std::int32_t near; };   // spot < 0: the walk to the actor (target reachability)
    struct PathPair { std::uint32_t member; std::int32_t spot; PathFact path; float exposedSec = 0.0f; };


    struct Assignment {
        FormID who = 0;
        std::int32_t spot = -1;                        // index into PartyPicture::pool, -1 = stay
        SpotKey key = 0; Env::Vec3 p; std::int32_t tri = -1; std::uint32_t kinds = 0;
        Family action = Family::kCount; std::uint32_t form = 0, target = 0;   // kCount: he had no ranked action
        float  score = 0.0f;
        bool   kept = false;                           // a commit that stands: the executor makes no call
        RankedAction act;
    };

    // ── orders (iaus/MoveOrder.h) ──
    // MoveOrder::flags: go to the point, then fight FREE around it inside a leash (marth 12-13 Q1). For MFO's own executor (M4, K2): NOT a Harbinger flag
    // (APMF_API.h MoveFlags count up from bit 0 and an unknown one is refused), so a sender takes it off. Orders sets it, and only under the strict cap.
    inline constexpr std::uint32_t kOrderLeashFree = 1u << 31;
    struct OrderRow { SpotKind kind; MoveMode mode; bool pin; bool leashFree = false; };   // pin: held at t.orderLeashPin instead of t.orderLeash. leashFree: kOrderLeashFree
    inline constexpr OrderRow kOrderRows[] = {
        { SpotKind::RetreatExit,  MoveMode::Disengage, false },
        { SpotKind::Kite,         MoveMode::Kite,      false },
        { SpotKind::Regroup,      MoveMode::GoTo,      false, true },
        { SpotKind::Flank,        MoveMode::GoTo,      true  },
        { SpotKind::Cover,        MoveMode::Stand,     true  },
        { SpotKind::Chokepoint,   MoveMode::Stand,     true  },
        { SpotKind::Firing,       MoveMode::Stand,     false },
        { SpotKind::HighGround,   MoveMode::Stand,     false },
        { SpotKind::HealReach,    MoveMode::Stand,     false },
        { SpotKind::Peel,         MoveMode::Stand,     false },
        { SpotKind::ReachUnreach, MoveMode::Stand,     false },
        { SpotKind::Hold,         MoveMode::Stand,     false },
        { SpotKind::Stay,         MoveMode::Free,      false },
    };
    static_assert([] { std::uint32_t seen = 0; for (const OrderRow& r : kOrderRows) seen |= 1u << static_cast<unsigned>(r.kind); return seen == ((1u << kSpotKindCount) - 1u - (1u << static_cast<unsigned>(SpotKind::LootRoute))); }(), "every spot kind a fight offers has an order row");

    [[nodiscard]] MFO_HD inline const OrderRow& OrderRowOf(std::uint32_t a_kinds) {
        for (const OrderRow& r : kOrderRows) if (a_kinds & KindBit(r.kind)) return r;
        return kOrderRows[sizeof(kOrderRows) / sizeof(kOrderRows[0]) - 1];
    }
}

// ── 2. The kernel twins ────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
namespace MFO::Iaus::Move {

    // Work::Flood, Work::Walked.
    struct FloodK {
        FormID who = 0; Kern::SpanVec<FloodRow> d; float bound = 0.0f; bool cut = false;
        [[nodiscard]] MFO_HD float At(std::int32_t a_tri) const { return WalkAt(d, a_tri); }
    };
    struct WalkedK { FormID who = 0; FloodK f; [[nodiscard]] MFO_HD const FloodK& Get() const { return f; } };

    struct WorkK {
        using Stage = WorkStage; using Flood = FloodK; using Walked = WalkedK;
        Stage stage = Stage::Done;
        std::size_t cursor = 0;
        Kern::SpanVec<WalkedK> memberFlood, foeFlood;
        Kern::SpanVec<SpotHit> hits;
        Kern::SpanVec<SpotOffer> offers;
        Kern::SpanVec<SpotPoint> points; std::int32_t pointsOf = -1;   // ONE member's candidate points (the gen units are member-major), refilled when he changes
        int genTested = 0, genKept = 0;   // a Generate unit cut between two checks (KernelSide::Pause): how far it was
        Kern::SpanVec<GenUnit> gen;
        Kern::SpanVec<PathUnit> pathUnits;
        Kern::SpanVec<PathPair> pairs;
        Kern::KMap<Kern::KPair<FormID, FormID>, Iaus::Tri> reach;
        Kern::KMap<Kern::KPair<FormID, FormID>, float> narrow;
        Kern::SpanVec<RayAsk> asked;
        [[nodiscard]] MFO_HD std::uint32_t Offered(std::int32_t a_spot, std::uint32_t a_member, std::uint8_t a_action) const { return OfferedIn(offers, a_spot, a_member, a_action); }
        [[nodiscard]] MFO_HD bool Overflowed() const {
            for (const WalkedK& w : memberFlood) if (w.f.d.overflow) return true;
            for (const WalkedK& w : foeFlood) if (w.f.d.overflow) return true;
            return memberFlood.overflow || foeFlood.overflow || hits.overflow || offers.overflow || points.overflow || gen.overflow || pathUnits.overflow || pairs.overflow
                || reach.Overflowed() || narrow.Overflowed() || asked.overflow;
        }
    };

    // Work's half of what the pass's text calls (the host's: iaus/PartyPicture.h). The lists keep the storage CarvePicture gave them, each walk its own
    // rows: `= WorkK{}` or a pushed WalkedK{} would drop it (MFO-B1025). Every flag stays: it is the entry's to read.
    MFO_HD inline void RenewWork(WorkK& a_w) {
        a_w.stage = WorkStage::Done; a_w.cursor = 0;
        a_w.memberFlood.clear(); a_w.foeFlood.clear(); a_w.hits.clear(); a_w.offers.clear(); a_w.points.clear(); a_w.pointsOf = -1; a_w.genTested = a_w.genKept = 0; a_w.gen.clear(); a_w.pathUnits.clear();
        a_w.pairs.clear(); a_w.reach.clear(); a_w.narrow.clear(); a_w.asked.clear();
    }
    MFO_HD inline void RenewWalk(WalkedK& a_w, FormID a_who) { a_w.who = a_who; a_w.f.who = 0; a_w.f.d.clear(); a_w.f.bound = 0.0f; a_w.f.cut = false; }
    [[nodiscard]] MFO_HD inline bool SetWalks(Kern::SpanVec<WalkedK>& a_l, std::size_t a_n) {
        if (a_n > static_cast<std::size_t>(a_l.cap)) { a_l.overflow = true; return false; }
        for (std::size_t i = 0; i < a_n; ++i) RenewWalk(a_l.items[i], 0);
        a_l.count = static_cast<int>(a_n); a_l.Grew();
        return true;
    }
    MFO_HD inline void AddWalk(Kern::SpanVec<WalkedK>& a_l, FormID a_who) {
        if (a_l.count >= a_l.cap) { a_l.overflow = true; return; }
        RenewWalk(a_l.items[a_l.count++], a_who); a_l.Grew();
    }
    MFO_HD inline void DropPoints(WorkK& a_w) { a_w.points.clear(); a_w.pointsOf = -1; }

    struct PartyPictureK {
        using WorkT = WorkK;
        std::uint64_t envStamp = 0;
        double t = 0.0;
        Kern::SpanVec<Member> party;
        Kern::SpanVec<Foe>    foes;
        Kern::SpanVec<Area>   areas;
        Kern::SpanVec<LightAt> light;
        Light::FieldK lightField;
        bool exterior = false;
        Light::DetectGmst detect;
        RoadCaps caps;
        Env::SightTuning sight;
        Trust::TableK trust, trustNow;
        Kern::SpanVec<float> avoid;
        std::uint32_t trustGen = 0;
        Kern::KMap<PairKey, PairFact> facts;
        Kern::KMap<PathKey, PathFact> paths;
        Kern::SpanVec<RayAsk> carried, late;
        Kern::KSpan<const std::uint8_t> wallVert;      // the view's
        const Env::ViewK* mesh = nullptr;              // the view itself: cen / in / out
        std::uint32_t window = 0;
        Kern::SpanVec<Spot> pool;
        MoveCounts counts;
        WorkK work;
        // A list refused an element: the picture is void, the job fails (never truncated, never retried on the CPU).
        [[nodiscard]] MFO_HD bool Overflowed() const {
            return party.overflow || foes.overflow || areas.overflow || light.overflow || lightField.samples.overflow || trust.Overflowed() || trustNow.Overflowed() || avoid.overflow
                || facts.Overflowed() || paths.Overflowed() || carried.overflow || late.overflow || pool.overflow || work.Overflowed();
        }
    };

    // A picture copied whole, as the lab's rollouts copy a PartyPicture: the target keeps its own storage, the rows are its own. false = a list of the
    // target is too small (its flag says which). The view it was frozen on stays shared.
    MFO_HD inline void CopyWalks(Kern::SpanVec<WalkedK>& a_to, const Kern::SpanVec<WalkedK>& a_from) {
        if (!SetWalks(a_to, Kern::Count(a_from))) return;
        for (int i = 0; i < a_from.count; ++i) {
            WalkedK& t = a_to.items[i]; const WalkedK& f = a_from.items[i];
            t.who = f.who; t.f.who = f.f.who; t.f.bound = f.f.bound; t.f.cut = f.f.cut; (void)Kern::Copy(t.f.d, f.f.d);
        }
    }
    [[nodiscard]] MFO_HD inline bool CopyPicture(PartyPictureK& a_to, const PartyPictureK& a_from) {
        a_to.envStamp = a_from.envStamp; a_to.t = a_from.t; a_to.exterior = a_from.exterior; a_to.detect = a_from.detect; a_to.caps = a_from.caps; a_to.sight = a_from.sight;
        a_to.trustGen = a_from.trustGen; a_to.wallVert = a_from.wallVert; a_to.mesh = a_from.mesh; a_to.window = a_from.window; a_to.counts = a_from.counts;
        (void)Kern::Copy(a_to.party, a_from.party); (void)Kern::Copy(a_to.foes, a_from.foes); (void)Kern::Copy(a_to.areas, a_from.areas); (void)Kern::Copy(a_to.light, a_from.light);
        (void)Kern::Copy(a_to.lightField.samples, a_from.lightField.samples); Trust::q::CopyTable(a_to.trust, a_from.trust); Trust::q::CopyTable(a_to.trustNow, a_from.trustNow);
        (void)Kern::Copy(a_to.avoid, a_from.avoid); (void)Kern::Copy(a_to.facts, a_from.facts); (void)Kern::Copy(a_to.paths, a_from.paths);
        (void)Kern::Copy(a_to.carried, a_from.carried); (void)Kern::Copy(a_to.late, a_from.late); (void)Kern::Copy(a_to.pool, a_from.pool);
        WorkK& w = a_to.work; const WorkK& f = a_from.work;
        w.stage = f.stage; w.cursor = f.cursor; w.pointsOf = f.pointsOf; w.genTested = f.genTested; w.genKept = f.genKept; CopyWalks(w.memberFlood, f.memberFlood); CopyWalks(w.foeFlood, f.foeFlood);
        (void)Kern::Copy(w.hits, f.hits); (void)Kern::Copy(w.offers, f.offers); (void)Kern::Copy(w.points, f.points); (void)Kern::Copy(w.gen, f.gen);
        (void)Kern::Copy(w.pathUnits, f.pathUnits); (void)Kern::Copy(w.pairs, f.pairs); (void)Kern::Copy(w.reach, f.reach); (void)Kern::Copy(w.narrow, f.narrow); (void)Kern::Copy(w.asked, f.asked);
        return !a_to.Overflowed();
    }

    // What Flood, OpenOctants and CheckExit work in. The host's twin is SpotScr (iaus/Spots.cpp, one a thread). It may be kept between calls.
    struct SpotScrK {
        Kern::SpanVec<HeapRow> heap;
        Kern::SpanVec<float> best; Kern::SpanVec<std::int32_t> touched;   // best: kInf outside a call, but for the rows `touched` names
        FloodK oct;                             // OpenOctants' walk
        FloodK exit;                            // CheckExit's walk (the host keeps it in the picture's exitFlood)
        Kern::SpanVec<float> here;              // CheckExit: each foe's walk to the spot
        Env::ScratchK env;                      // the rays'
        bool refused = false;                   // a ray's crossing list refused (TryCastRay said false): sticky until the next Try* call
        [[nodiscard]] MFO_HD bool Overflowed() const { return refused || heap.overflow || best.overflow || touched.overflow || oct.d.overflow || exit.d.overflow || here.overflow; }
        MFO_HD void DropFlags() {
            if (heap.overflow || best.overflow || touched.overflow) { best.clear(); touched.clear(); }   // a call that broke off did not clean up: best is filled again
            refused = heap.overflow = best.overflow = touched.overflow = oct.d.overflow = exit.d.overflow = here.overflow = false;
        }
    };

}

// ── 3. The contracts ───────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
namespace MFO::Iaus::Move {

    // Work::Flood / FloodK.
    template <class F>
    concept FloodContract = requires(F& f, const F& c, std::int32_t tri) {
        requires Env::EnvGrowsBy<decltype(f.d), FloodRow>;
        { f.bound } -> std::same_as<float&>; { f.cut } -> std::same_as<bool&>; { c.At(tri) } -> std::same_as<float>;
    };
    // MeshFacts / ViewK: per triangle its centre, per edge the two lengths of the way to the neighbour's centre.
    template <class M>
    concept MeshContract = requires(const M& m, std::size_t i) {
        { m.cen[i] } -> std::convertible_to<const Env::Vec3&>; { m.in[i][i] } -> std::convertible_to<float>; { m.out[i][i] } -> std::convertible_to<float>;
    };
    // SpotScr / SpotScrK.
    template <class S>
    concept SpotScrContract = requires(S& s) {
        requires Env::EnvGrowsBy<decltype(s.heap), HeapRow> && Env::EnvGrowsBy<decltype(s.best), float> && Env::EnvGrowsBy<decltype(s.touched), std::int32_t>;
        requires FloodContract<decltype(s.oct)> && Env::EnvGrowsBy<decltype(s.here), float>;
    };
    // PartyPicture / PartyPictureK, what the spot generators and checks read of it.
    template <class P>
    concept PicContract = requires(const P& p) {
        requires Env::EnvListOf<decltype(p.party), Member> && Env::EnvListOf<decltype(p.foes), Foe> && Env::EnvListOf<decltype(p.wallVert), std::uint8_t>;
        { p.caps } -> std::convertible_to<const RoadCaps&>; { p.sight } -> std::convertible_to<const Env::SightTuning&>;
        requires MeshContract<std::remove_cvref_t<decltype(*p.mesh)>>;
        requires FloodContract<std::remove_cvref_t<decltype(p.work.foeFlood[0].Get())>>;
        { p.work.foeFlood[0].who } -> std::convertible_to<FormID>;
    };
    static_assert(FloodContract<FloodK> && MeshContract<Env::ViewK> && SpotScrContract<SpotScrK> && PicContract<PartyPictureK>, "a kernel twin breaks its contract");

}

// ── 4. The capacities ──────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
namespace MFO::Iaus::Move {

    // The job's sizes. paths: how many path facts the picture keeps, 0 = the default below (the only list with no small structural bound: a member who
    // stands still keeps every path he was ever given from there).
    struct MoveShape { int party = 0, foes = 0, tris = 0, areas = 0, lightRows = 0, crossCap = 0, paths = 0; };

    // Bounds of the code and the job's input, never measured maxima (gpu-g5-plan.md section 4). P party, F foes, T triangles, b the budget (kMoveBudget):
    //   pool        b.spots + P (the merged best and every commit).
    //   gen         3 actions x every kind with a generator, a member.                    hits  gen x b.perGen.
    //   points      4 a triangle of his flood (min(b.gatherTris, T)), one member's.   found  the same (a generator's list over them).
    //   flood rows  min(b.gatherTris, T) a member's or a foe's; min(96, T) an octant walk; min(256, T) an exit walk.
    //   heap        3 T + 1, best and touched T: as FindPath's.          foe floods  b.foeFloods.
    //   offers      P x 3 x pool.   path units, pairs  P x pool, and P x 3 walks to a target.   reach, narrow  3 P.
    //   answered    b.answeredSpots, the spots the pass asks about.
    //   asked       b.factsPerWindow.   wanted, carried  3 P + 3 P pool.   late  b.lateAsks + b.factsPerWindow.
    //   triples     6 P + 3 P pool (b.triples marks rows dead, it does not shrink the table).
    //   facts       (b.factsPerWindow + b.lateAsks) new ones a window at most, windows no faster than kMoveDecisionFloorSec, none older than spotFactMaxAgeSec.
    //   paths       2 P (pool + F), never above P x (points + F): every place and body a member can be sent to from one place.
    // At a bound the list refuses, the kernel entry returns false, and the caller fails the job.
    struct MoveCaps {
        int party = 0, foes = 0, areas = 0, light = 0, lightSamples = 0, tris = 0, pool = 0, gen = 0, hits = 0, points = 0, found = 0, floodRows = 0, octRows = 0, exitRows = 0,
            heap = 0, foeFloods = 0, offers = 0, pathUnits = 0, pairs = 0, reach = 0, answered = 0, asked = 0, wanted = 0, carried = 0, late = 0, triples = 0, facts = 0, paths = 0;
        Trust::TrustCaps trust;
        Env::EnvCaps env;
    };
    inline constexpr int kOctTris = 96, kExitTris = 256;   // the two short walks' triangle budgets
    inline constexpr int kGenKinds = 11;                   // the kinds with a generator (kernel/KSpots.h kSpotRules, asserted there)
    template <Kernel::MoveTuningContract T>
    [[nodiscard]] MFO_HD inline MoveCaps CapsFor(const MoveShape& a_s, const Trust::Rules& a_r, const T& a_t, const MoveBudget& a_b = kMoveBudget) {
        MoveCaps c; const int P = a_s.party, T3 = a_s.tris, acts = 3 * P;
        const int gather = K::Min(a_b.gatherTris, T3);
        c.party = P; c.foes = a_s.foes; c.areas = a_s.areas; c.light = a_s.lightRows; c.lightSamples = static_cast<int>(Light::kFieldSamples); c.tris = T3;
        c.pool = a_b.spots + P;
        c.gen = acts * kGenKinds; c.hits = c.gen * a_b.perGen;
        c.floodRows = gather; c.octRows = K::Min(kOctTris, T3); c.exitRows = K::Min(kExitTris, T3);
        c.points = 4 * gather; c.found = c.points; c.heap = 3 * T3 + 1; c.foeFloods = a_b.foeFloods;
        c.offers = acts * c.pool; c.pathUnits = P * c.pool + acts; c.pairs = P * c.pool; c.reach = acts;
        c.answered = a_b.answeredSpots; c.asked = a_b.factsPerWindow; c.wanted = acts + acts * c.pool; c.carried = c.wanted; c.late = a_b.lateAsks + a_b.factsPerWindow; c.triples = 2 * acts + acts * c.pool;
        const float windows = K::Ceil(a_t.spotFactMaxAgeSec / kMoveDecisionFloorSec);
        c.facts = (a_b.factsPerWindow + a_b.lateAsks) * ((windows > 0.0f ? (windows < 1.0e4f ? static_cast<int>(windows) : 10000) : 0) + 1);
        const int ceiling = P * (c.points + a_s.foes);
        c.paths = K::Min(a_s.paths > 0 ? a_s.paths : 2 * P * (c.pool + a_s.foes), ceiling);
        c.trust = Trust::TrustCapsFor(a_r);
        c.env = Env::EnvCapsFor(T3, a_s.crossCap);
        return c;
    }

    // The picture's lists, cut from one block. The per-place facts come from the view (iaus/Spots.h KernelFactsOf filled them).
    [[nodiscard]] MFO_HD inline PartyPictureK CarvePicture(Kern::Carver& a_c, const MoveCaps& a_caps) {
        PartyPictureK p;
        p.party = a_c.Take<Member>(a_caps.party); p.foes = a_c.Take<Foe>(a_caps.foes); p.areas = a_c.Take<Area>(a_caps.areas); p.light = a_c.Take<LightAt>(a_caps.light);
        p.lightField.samples = a_c.Take<Light::Sample>(a_caps.lightSamples);
        p.trust = Trust::CarveTable(a_c, a_caps.trust); p.trustNow = Trust::CarveTable(a_c, a_caps.trust);
        p.avoid = a_c.Take<float>(a_caps.tris);
        p.facts = Kern::TakeMap<PairKey, PairFact>(a_c, a_caps.facts); p.paths = Kern::TakeMap<PathKey, PathFact>(a_c, a_caps.paths);
        p.carried = a_c.Take<RayAsk>(a_caps.carried); p.late = a_c.Take<RayAsk>(a_caps.late);
        p.pool = a_c.Take<Spot>(a_caps.pool);
        WorkK& w = p.work;
        w.memberFlood = a_c.Take<WalkedK>(a_caps.party); w.foeFlood = a_c.Take<WalkedK>(a_caps.foeFloods);
        for (int k = 0; k < 2; ++k) {   // each flood's rows: a list of lists, its headers written here
            Kern::SpanVec<WalkedK>& of = k == 0 ? w.memberFlood : w.foeFlood; const int n = k == 0 ? a_caps.party : a_caps.foeFloods;
            for (int i = 0; i < n; ++i) { WalkedK one; one.f.d = a_c.Take<FloodRow>(a_caps.floodRows); if (of.items) of.items[i] = one; }
        }
        w.hits = a_c.Take<SpotHit>(a_caps.hits); w.offers = a_c.Take<SpotOffer>(a_caps.offers); w.points = a_c.Take<SpotPoint>(a_caps.points);
        w.gen = a_c.Take<GenUnit>(a_caps.gen); w.pathUnits = a_c.Take<PathUnit>(a_caps.pathUnits); w.pairs = a_c.Take<PathPair>(a_caps.pairs);
        w.reach = Kern::TakeMap<Kern::KPair<FormID, FormID>, Iaus::Tri>(a_c, a_caps.reach); w.narrow = Kern::TakeMap<Kern::KPair<FormID, FormID>, float>(a_c, a_caps.reach);
        w.asked = a_c.Take<RayAsk>(a_caps.asked);
        return p;
    }
    [[nodiscard]] MFO_HD inline SpotScrK CarveSpotScr(Kern::Carver& a_c, const MoveCaps& a_caps) {
        SpotScrK s;
        s.heap = a_c.Take<HeapRow>(a_caps.heap); s.best = a_c.Take<float>(a_caps.tris); s.touched = a_c.Take<std::int32_t>(a_caps.tris);
        s.oct.d = a_c.Take<FloodRow>(a_caps.octRows); s.exit.d = a_c.Take<FloodRow>(a_caps.exitRows); s.here = a_c.Take<float>(a_caps.foes);
        s.env = Env::CarveScratch(a_c, a_caps.env);
        return s;
    }

}
