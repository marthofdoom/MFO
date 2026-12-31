#pragma once
// native/iaus/kernel/KEnv.h -- THE ENVIRONMENT'S TYPES IN THE KERNEL SUBSET (GPU slice G5a, Docs/research/2026-12/gpu-g5-plan.md 2 and 4).
// iaus/EnvQuery.h is still the contract (what a query answers, what may be changed where). This file holds, in the same namespace and under the same
// names (the profile build wraps the queries by their mangled names):
//   1. THE PLAIN TYPES, MOVED VERBATIM from iaus/EnvQuery.h (one copy, for the DLL, the sim and the GPU). Walk::At is MFO_HD now. The search
//      memory's four row types were nested in Scratch (Node, Step, Portal, Cross): SearchNode, CorridorStep, FunnelPortal, WallCross here.
//   2. THE KERNEL TWINS of the types that own containers or hold a std::span: GridK, ViewK, PathQueryK, ScratchK, PathK, over KSpan / SpanVec.
//      The host types (Grid, View, PathQuery, Scratch, Path) stay in iaus/EnvQuery.h and are what the DLL and the sim pass: no copy.
//   3. THE CONTRACTS both sides meet (EnvContract, ScratchContract, PathContract). The queries are templates over them: kernel/KEnvQuery.h, KPath.h.
//   4. THE CAPACITIES of a query's lists (EnvCaps), from the place's own size, and their layout (CarveScratch, CarvePath).
// A member the queries need: the host type, its kernel twin and one line of the contract.
// WHO BUILDS A ViewK: the host, once a place, from a View that Env::Invalid accepted (Env::KernelViewOf, iaus/EnvQuery.cpp): the queries index
// without bounds checks. cen / in / out / wallVert are the per-place facts the movement pass reads (Move::KernelFactsOf, iaus/Spots.h, fills them; no query here reads them).
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KList.h"

#include <concepts>
#include <cstddef>
#include <cstdint>

// ── 1. The plain types ─────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
namespace MFO::Iaus::Env {

    struct Vec3 { float x = 0.0f, y = 0.0f, z = 0.0f; };

    // What lies across a triangle's edge.
    enum class Edge : std::uint8_t {
        Wall = 0,   // nothing walkable: the mesh ends here
        Walk,       // an ordinary neighbour, both ways
        Drop,       // a one-way drop DOWN to nb (the landing triangle need not touch this edge)
        LedgeUp,    // the reverse of a drop: never an edge for a walker
        Portal,     // enable / disable portal: closed unless View::portalsOpen
        Border,     // the snapshot ends here (a cell that is not loaded, the window's edge). Not a wall for sight
    };
    // The file's LINK.kind -> Edge. The ONE table of what a link kind means.
    inline constexpr Edge kLinkKinds[4] = { Edge::Walk, Edge::LedgeUp, Edge::Drop, Edge::Portal };

    enum TriFlag : std::uint8_t { kTriWater = 1, kTriPreferred = 2, kTriNoLarge = 4 };

    struct Tri {
        std::uint32_t v[3] = { 0, 0, 0 };          // vertex indexes. Edge k runs v[k] -> v[(k + 1) % 3]
        std::int32_t  nb[3] = { -1, -1, -1 };      // the triangle across edge k (Walk, Drop, LedgeUp, Portal), else -1
        Edge          kind[3] = { Edge::Wall, Edge::Wall, Edge::Wall };
        std::uint8_t  flags = 0;                   // TriFlag
        std::int32_t  door = -1;                   // index into View::doors when a door stands on this triangle
    };

    enum class DoorState : std::uint8_t { Open = 0, Closed, Locked };
    // One row per triangle a door stands on. id: the door's own reference, triangles that share it open together. leaf: the builder knows where
    // the door's leaf stands (a to b, floor z0 to top z1), and sight is tested against that instead of against the whole triangle.
    struct Door { std::int32_t tri = -1; DoorState state = DoorState::Closed; std::uint32_t key = 0; std::uint32_t id = 0;
                  bool leaf = false; float ax = 0, ay = 0, bx = 0, by = 0, z0 = 0, z1 = 0; };

    // A sight blocker raised on a mesh edge. The interior of the mesh is on the LEFT of a -> b. At a point of the edge
    // whose height is ez the wall stands from ez + lo to ez + hi.
    //   Solid : a wall. It blocks unless the ray is back on the mesh within SightTuning::gapU (furniture, a pillar).
    //   Face  : a cliff face under a ledge, or over the foot of one. It blocks whatever follows.
    enum class WallKind : std::uint8_t { Solid = 0, Face };
    struct Wall { float ax = 0, ay = 0, az = 0, bx = 0, by = 0, bz = 0, lo = 0, hi = 0; WallKind kind = WallKind::Solid; };

    // Who walks.
    struct Walker {
        float radius = 35.0f;
        bool  opensDoors = true;     // a closed door costs him its open time. false = it blocks him
        bool  unlocks = false;       // he has the key or a pick road
        bool  large = false;         // closed out of NoLargeCreatures triangles
        bool  drops = false;         // may take a Drop edge (iaus/Traversal.h will fill this, batch M2)
        float maxDrop = 0.0f;        // the deepest drop he takes, units
    };

    // THE PATH COSTS. One table. Each value is a MODEL until the field leg log (travelled length against FindPath's) fits it.
    struct PathTuning {
        float preferredMult = 0.85f;   // length x this on a preferred-path triangle (MODEL: the engine prefers them)
        float waterMult     = 1.8f;    // followers wade (README "Water"): a cost, not a wall
        float doorOpenU     = 370.0f;  // a closed door he can open: about a second at the run speed
        float unlockU       = 1500.0f; // a locked door he can unlock
        float dropBaseU     = 150.0f;  // a drop: the landing, plus dropPerU per unit of height
        float dropPerU      = 0.5f;
        float blockPenalty  = 1.0e6f;  // an edge he cannot open. A path that needs one is BLOCKED there
        float cornerInset   = 0.6f;    // corners stand this share of his radius inside the portal's end
        int   maxExpand     = 20000;   // triangles closed before the search gives up and returns the nearest point it reached (0 = no cap). A loaded
                                       // area is a few thousand triangles: the cap bounds one search on a mesh that is larger or broken
    };
    inline constexpr PathTuning kPathTuning{};

    // THE SIGHT RULES. One table. The geometry layer reads windows, railings and low walls as solid and misses thin
    // statics on walkable floor (iaus-sim-v4.md 8.5). Its error against the engine's rays is not measured yet.
    struct SightTuning {
        float gapU         = 80.0f;    // interior: off-mesh space narrower than this is furniture, not a wall
        float gapExteriorU = 256.0f;   // exterior: a rock or a tree's hole. ASSUMPTION
        float wallH        = 280.0f;   // a wall stands this high over its floor edge
        float wallBelow    = 24.0f;    // and this far under it
        float stepH        = 64.0f;    // two floors closer in height than this are one level
        float probeU       = 160.0f;   // how far past an edge the builder looks for the next floor
        float cliffMaxH    = 4000.0f;  // a higher floor farther up than this is not this edge's cliff
        bool  terrain      = true;     // rays are also tested against the mesh's own triangles (a ridge, a floor above)
        bool  walls        = true;
        bool  solids       = false;    // THE REAL SHAPES (real-cover plan 1.5): on a view that has them (SolidsOf) they and the terrain are the whole truth. The mesh's
                                       // walls and floors, gapU, gapExteriorU, terrain and walls are then not read, wallH and wallBelow only for a closed door
        bool  anyHit       = false;    // with solids: the caller reads nothing but `clear`, so the first shape met ends the look; Sight::by and t are then SOME hit's, not the nearest one's
    };
    inline constexpr SightTuning kSightTuning{};

    enum class Corner : std::uint8_t { Walk = 0, DropStart, DropLand, Goal };
    struct PathPoint { Vec3 p; std::int32_t tri = -1; Corner kind = Corner::Walk; };

    // reached = the walk got to a_to's x, y. THAT IS NOT "he is there": on stacked floors the same x, y exists on every storey. zMiss is the height of
    // where the walk ended less a_to.z, and At() is the answer to "did he arrive at that point". Use At() whenever a_to carries a real height.
    struct Walk { Vec3 end; std::int32_t tri = -1; bool reached = false; Edge hit = Edge::Wall; std::int32_t hitTri = -1; std::int8_t hitEdge = -1; std::int32_t door = -1; float zMiss = 0.0f;
                  [[nodiscard]] MFO_HD bool At(float a_tol = 16.0f) const { return reached && zMiss <= a_tol && zMiss >= -a_tol; } };

    enum class Blocker : std::uint8_t { None = 0, Wall, Face, Terrain, Door, Solid };   // Solid: a placed object's own shape. With SightTuning::solids Terrain is the LAND
    struct Sight { bool clear = true; Blocker by = Blocker::None; float t = 1.0f; };

    // The search memory's rows (Scratch::Node, Step, Portal and Cross on the host).
    struct SearchNode { float f; std::int32_t tri; };
    struct CorridorStep { std::int32_t tri; std::int8_t edge; };   // edge = the edge of the PREVIOUS triangle he came through
    struct FunnelPortal { Vec3 l, r; std::int32_t tri; };
    struct WallCross { float t; bool leaving; };

    // THE SOLID SHAPES OF A PLACE (real-cover plan 1.4): world space triangles in the leaves of one bounding volume tree. Built by Env::BuildSolids (iaus/EnvQuery.cpp),
    // walked only by kernel/KSolids.h, which also holds the list of the layers that stop a ray.
    //   node: its box holds every row below it (each grown by kSolidPad). count 0: two children, at `at` and `at` + 1. Else a leaf: the rows `at` .. `at` + count - 1.
    //   row:  the three corners, and what: the collision layer (low 8 bits) and the placed instance's number (the 24 above; kSolidLand = terrain).
    struct SolidNode { float lo[3]; std::uint32_t at; float hi[3]; std::uint32_t count; };
    struct SolidRow { Vec3 a, b, c; std::uint32_t what; };
    static_assert(sizeof(SolidNode) == 32 && sizeof(SolidRow) == 40, "the solid rows' layout");
    inline constexpr std::uint32_t kSolidLand = 0xFFFFFF;
    inline constexpr int kSolidStack = 48;   // nodes put off at once: one a level at most, and the builder keeps every tree inside it: 36 levels at most in the 86 places of 12-30 (Env::Invalid checks)
    // A walk's own memory. full: a tree deeper than the stack was cut short, the answer is void (CastRay keeps the word in its scratch: solidDeep).
    struct SolidStack { std::uint32_t at[kSolidStack]; int n = 0; bool full = false; };

}

// ── 2. The kernel twins ────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
namespace MFO::Iaus::Env {

    struct GridK {
        float x0 = 0.0f, y0 = 0.0f, cell = 256.0f; int nx = 0, ny = 0;
        Kern::KSpan<const std::uint32_t> triStart, triItems, wallStart, wallItems;   // Grid's rows: start has nx * ny + 1 entries
    };

    struct SolidsK { Kern::KSpan<const SolidNode> nodes; Kern::KSpan<const SolidRow> rows; };

    struct ViewK {
        Kern::KSpan<const Vec3> verts;
        Kern::KSpan<const Tri>  tris;
        Kern::KSpan<const Door> doors;
        Kern::KSpan<const Wall> walls;
        Kern::KSpan<const std::uint32_t> weak;
        Kern::KSpan<const std::uint32_t> walk;
        GridK         grid;                    // nx 0 = the view has none (View::grid null)
        bool          interior = true;
        bool          portalsOpen = false;
        std::uint64_t stamp = 0;
        int           crossCap = 0;            // the most wall crossings one ray can meet here (EnvCaps::cross)
        Kern::KSpan<const Vec3> cen;           // G5b: a triangle's centre, its edge lengths in and out, the vertices on a wall
        Kern::KSpan<const float[3]> in, out;
        Kern::KSpan<const std::uint8_t> wallVert;
        SolidsK       solids;                  // no nodes = the view has none (View::solids null). WHO COPIES A VIEW'S ROWS ELSEWHERE copies these too
    };
    [[nodiscard]] MFO_HD inline const GridK* GridOf(const ViewK& a_v) { return a_v.grid.nx > 0 ? &a_v.grid : nullptr; }
    [[nodiscard]] MFO_HD inline const SolidsK* SolidsOf(const ViewK& a_v) { return a_v.solids.nodes.empty() ? nullptr : &a_v.solids; }

    struct PathQueryK { Vec3 from, to; std::int32_t fromTri = -1, toTri = -1; Walker who; Kern::KSpan<const float> avoid{}; };

    // Path's members, its corners in caller storage.
    struct PathK {
        Kern::SpanVec<PathPoint> pts;
        float length = 0.0f;
        bool  reachable = false;
        std::int32_t blockDoor = -1;
        bool  blocked = false;
        std::uint16_t drops = 0;
        float climb = 0.0f, fall = 0.0f;
        std::uint32_t expanded = 0;
        MFO_HD void Clear() { pts.clear(); length = 0.0f; reachable = false; blockDoor = -1; blocked = false; drops = 0; climb = fall = 0.0f; expanded = 0; }
        [[nodiscard]] MFO_HD bool Overflowed() const { return pts.overflow; }
    };

    // Scratch's members in caller storage. One a lane. It may be kept between queries (gen marks what a search touched).
    struct ScratchK {
        Kern::SpanVec<float> g; Kern::SpanVec<std::int32_t> parent; Kern::SpanVec<std::uint8_t> state; Kern::SpanVec<std::uint32_t> mark; Kern::SpanVec<Vec3> entry;
        std::uint32_t gen = 0;
        Kern::SpanVec<SearchNode> heap;
        Kern::SpanVec<CorridorStep> corridor;
        Kern::SpanVec<FunnelPortal> portals;
        Kern::SpanVec<WallCross> cross;
        bool solidDeep = false;   // a look's walk over the solids was cut short. The flag alone: with the stack itself here the whole scratch lay in a card kernel's private memory, and a look cost twice as much with the solids OFF
        [[nodiscard]] MFO_HD bool Overflowed() const {
            return g.overflow || parent.overflow || state.overflow || mark.overflow || entry.overflow || heap.overflow || corridor.overflow || portals.overflow || cross.overflow || solidDeep;
        }
        MFO_HD void DropFlags() {   // a new query's answer is its own
            g.overflow = parent.overflow = state.overflow = mark.overflow = entry.overflow = heap.overflow = corridor.overflow = portals.overflow = cross.overflow = solidDeep = false;
        }
    };

}

// ── 3. The contracts ───────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
namespace MFO::Iaus::Env {

    // A list read by index (std::span, KSpan, std::vector): elements of T, empty(), a size (Kern::Len / Count read it).
    template <class L, class T>
    concept EnvListOf = requires(const L& l, std::size_t i) {
        { l[i] } -> std::convertible_to<const T&>;
        { l.empty() } -> std::convertible_to<bool>;
        l.size();
    };
    template <class G>
    concept GridContract = requires(const G& g) {
        { g.x0 } -> std::convertible_to<float>; { g.y0 } -> std::convertible_to<float>; { g.cell } -> std::convertible_to<float>;
        { g.nx } -> std::convertible_to<int>;   { g.ny } -> std::convertible_to<int>;
        requires EnvListOf<decltype(g.triStart), std::uint32_t> && EnvListOf<decltype(g.triItems), std::uint32_t>;
        requires EnvListOf<decltype(g.wallStart), std::uint32_t> && EnvListOf<decltype(g.wallItems), std::uint32_t>;
    };
    template <class S>
    concept SolidsContract = requires(const S& s) { requires EnvListOf<decltype(s.nodes), SolidNode> && EnvListOf<decltype(s.rows), SolidRow>; };
    // View / ViewK. GridOf(v): a pointer to its grid, null when it has none. SolidsOf(v): the same for its solid shapes.
    template <class V>
    concept EnvContract = requires(const V& v) {
        requires EnvListOf<decltype(v.verts), Vec3> && EnvListOf<decltype(v.tris), Tri> && EnvListOf<decltype(v.doors), Door> && EnvListOf<decltype(v.walls), Wall>;
        requires EnvListOf<decltype(v.weak), std::uint32_t> && EnvListOf<decltype(v.walk), std::uint32_t>;
        { v.interior } -> std::convertible_to<bool>; { v.portalsOpen } -> std::convertible_to<bool>; { v.stamp } -> std::convertible_to<std::uint64_t>;
        requires GridContract<std::remove_cvref_t<decltype(*GridOf(v))>>;
        requires SolidsContract<std::remove_cvref_t<decltype(*SolidsOf(v))>>;
    };
    template <class Q>
    concept PathQueryContract = requires(const Q& q) {
        { q.from } -> std::convertible_to<const Vec3&>; { q.to } -> std::convertible_to<const Vec3&>;
        { q.fromTri } -> std::convertible_to<std::int32_t>; { q.toTri } -> std::convertible_to<std::int32_t>;
        { q.who } -> std::convertible_to<const Walker&>;
        requires EnvListOf<decltype(q.avoid), float>;
    };
    // A list written by the queries (std::vector, SpanVec).
    template <class L, class T>
    concept EnvGrowsBy = EnvListOf<L, T> && requires(L& l, const T& t, std::size_t n) { l.push_back(t); l.clear(); l.resize(n); l.data(); };
    template <class S>
    concept ScratchContract = requires(S& s) {
        requires EnvGrowsBy<decltype(s.g), float> && EnvGrowsBy<decltype(s.parent), std::int32_t> && EnvGrowsBy<decltype(s.state), std::uint8_t>;
        requires EnvGrowsBy<decltype(s.mark), std::uint32_t> && EnvGrowsBy<decltype(s.entry), Vec3>;
        requires EnvGrowsBy<decltype(s.heap), SearchNode> && EnvGrowsBy<decltype(s.corridor), CorridorStep> && EnvGrowsBy<decltype(s.portals), FunnelPortal>;
        requires EnvGrowsBy<decltype(s.cross), WallCross>;
        { s.gen } -> std::same_as<std::uint32_t&>;
        { s.solidDeep } -> std::same_as<bool&>;
    };
    template <class P>
    concept PathContract = requires(P& p) {
        requires EnvGrowsBy<decltype(p.pts), PathPoint>;
        { p.length } -> std::same_as<float&>; { p.climb } -> std::same_as<float&>; { p.fall } -> std::same_as<float&>;
        { p.reachable } -> std::same_as<bool&>; { p.blocked } -> std::same_as<bool&>;
        { p.blockDoor } -> std::same_as<std::int32_t&>; { p.drops } -> std::same_as<std::uint16_t&>; { p.expanded } -> std::same_as<std::uint32_t&>;
        p.Clear();
    };

    static_assert(EnvContract<ViewK>, "ViewK breaks the view contract");
    static_assert(PathQueryContract<PathQueryK> && ScratchContract<ScratchK> && PathContract<PathK>, "a kernel twin breaks its contract");

}

// ── 4. The capacities ──────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
namespace MFO::Iaus::Env {

    // The room one query needs on a mesh of a_tris triangles (gpu-g5-plan.md section 4). Bounds of the code, not measured maxima:
    //   tris      g, parent, state, mark, entry: a row a triangle.
    //   heap      3 T + 1: a triangle is closed once and pushes at most its three neighbours, plus the start.
    //   corridor  T: the parent chain visits a triangle once.   portals  T: at most one between two corridor triangles.
    //   path      2 T + 2: a run of n portals gives at most n corners and its end, a drop ends one run and adds the landing.
    //   cross     ViewK::crossCap: every wall row in the cells a ray passes, each cell once (KernelViewOf computes it).
    // At a bound the list refuses, the query's kernel entry returns false, and the caller fails the job.
    struct EnvCaps { int tris = 0, heap = 0, corridor = 0, portals = 0, path = 0, cross = 0; };
    [[nodiscard]] MFO_HD constexpr EnvCaps EnvCapsFor(int a_tris, int a_crossCap) {
        return { a_tris, 3 * a_tris + 1, a_tris, a_tris, 2 * a_tris + 2, a_crossCap };
    }
    [[nodiscard]] MFO_HD inline ScratchK CarveScratch(Kern::Carver& a_c, const EnvCaps& a_caps) {
        ScratchK s;
        s.g = a_c.Take<float>(a_caps.tris); s.parent = a_c.Take<std::int32_t>(a_caps.tris); s.mark = a_c.Take<std::uint32_t>(a_caps.tris); s.entry = a_c.Take<Vec3>(a_caps.tris);
        s.heap = a_c.Take<SearchNode>(a_caps.heap); s.corridor = a_c.Take<CorridorStep>(a_caps.corridor); s.portals = a_c.Take<FunnelPortal>(a_caps.portals);
        s.cross = a_c.Take<WallCross>(a_caps.cross); s.state = a_c.Take<std::uint8_t>(a_caps.tris);
        return s;
    }
    [[nodiscard]] MFO_HD inline PathK CarvePath(Kern::Carver& a_c, const EnvCaps& a_caps) {
        PathK p;
        p.pts = a_c.Take<PathPoint>(a_caps.path);
        return p;
    }

}
