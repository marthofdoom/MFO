#pragma once
// iaus/EnvQuery.h -- WHAT THE PURE LAYER MAY ASK ABOUT THE WORLD (sim v4 batch W, Docs/research/2026-11/iaus-sim-v4.md 2.2, 2.4, 8.2).
//
// PURE: standard headers only, no engine type. ONE implementation for the game and the simulator, so the two can never
// fork. NOT WIRED INTO THE DLL YET: nothing in the game calls it. The simulator (tools/iaus_sim/Env.h) builds a View over
// an extracted .mfoenv file. The game will build the same View from the ACTIVE navmesh of the loaded cells (batch N1), on
// the main thread, as an immutable snapshot of plain arrays.
//
// WHAT IS HERE
//   View          plain spans over vertices, triangles, doors, walls, a point-location grid and a stamp.
//   FindPath      route search over triangles (A*), corners by the funnel, drops as one-way breaks, a closed door as a
//                 cost or as a block. The ONE reader of "can he get there and how far is it".    (PathSearch.cpp)
//   WalkLine      a straight walk over the mesh that stops at the first edge it may not cross.
//   CastRay       geometry rays for line of sight. IN THE GAME THE ENGINE'S RAYS ARE THE AUTHORITY (marth 11-23: "I would
//                 lean on the rays"). This ray only chooses which engine rays are worth asking. In the simulator it stands
//                 in for the engine's.
//   BuildGrid / BuildWalls / LabelComponents   the derived tables, built once per snapshot.
//   BuildSolids   the real shapes of a place as one tree. With SightTuning::solids (default OFF) CastRay asks it instead of the mesh.
//
// ONE TEXT FOR THE GPU TOO (GPU slice G5a): the plain types are kernel/KEnv.h (included here, same names), the queries' bodies are kernel/KEnvQuery.h
// and KPath.h, templated over the view. EnvQuery.cpp and PathSearch.cpp hold the builders and one call each with the types below.
//
// TO ADD OR CHANGE
//   a link kind's meaning ........ kLinkKinds (kernel/KEnv.h, one table)
//   a path cost .................. PathTuning (kernel/KEnv.h, one table), read only in kernel/KPath.h
//   a sight rule or threshold .... SightTuning (kernel/KEnv.h, one table), read only in kernel/KEnvQuery.h and by BuildWalls
//   a geometric fact ............. its body in kernel/KEnvQuery.h, its declaration here, one call in EnvQuery.cpp
//   a member a query reads ....... the host type here, its kernel twin and the contract line (kernel/KEnv.h)
//
// LINK KINDS (tools/envextract README, decoded from the data's direction and the community enum, NOT observed in game):
//   0 two-way walk edge. 1 ledge UP, never walked. 2 one-way DROP down. 3 enable / disable portal, closed by default.
// marth 11-23: a drop is used only by a walker whose abilities say so, and that default is OFF until the field probe has
// seen a follower take one.
#include "iaus/kernel/KEnv.h"   // Vec3, Edge, Tri, Door, Wall, Walker, PathTuning, SightTuning, PathPoint, Walk, Sight

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace MFO::Iaus::Env {

    // Point location and ray walking: a uniform grid over x and y, rows of triangle and wall indexes per cell.
    struct Grid {
        float x0 = 0.0f, y0 = 0.0f, cell = 256.0f; int nx = 0, ny = 0;
        std::vector<std::uint32_t> triStart, triItems, wallStart, wallItems;   // start has nx * ny + 1 entries
        [[nodiscard]] int CellOf(float a_x, float a_y) const;                  // -1 = outside
    };

    // The solid shapes of a place, in world space, as the tree BuildSolids makes of a SolidScene (real-cover plan 1.4). Immutable once built.
    struct Solids { std::vector<SolidNode> nodes; std::vector<SolidRow> rows; };

    struct View {
        std::span<const Vec3> verts;
        std::span<const Tri>  tris;
        std::span<const Door> doors;
        std::span<const Wall> walls;
        std::span<const std::uint32_t> weak;   // per triangle: an id shared by everything any link joins. Empty = not labelled
        std::span<const std::uint32_t> walk;   // per triangle: an id shared by everything Walk edges join (doors count as open). Empty = not labelled
        const Grid*   grid = nullptr;
        bool          interior = true;
        bool          portalsOpen = false;     // something enabled the enable / disable portals
        std::uint64_t stamp = 0;               // changes when a door or a triangle changes: every cache keys on it
        const Solids* solids = nullptr;        // the real shapes of the place (BuildSolids), read only with SightTuning::solids
    };

    [[nodiscard]] inline const Grid* GridOf(const View& a_v) { return a_v.grid; }   // the view's grid, as the templates ask for it
    [[nodiscard]] inline const Solids* SolidsOf(const View& a_v) { return a_v.solids && !a_v.solids->nodes.empty() ? a_v.solids : nullptr; }

    struct Path {
        std::vector<PathPoint> pts;        // the corners after the start, the last one is the goal (or where the path ends)
        float length = 0.0f;               // walked length of pts from the start, drops included as their straight fall
        bool  reachable = false;           // pts ends AT the goal
        std::int32_t blockDoor = -1;       // the door that ended it (reachable false, the path stops in front of it)
        bool  blocked = false;             // ended at something he cannot open
        std::uint16_t drops = 0;
        float climb = 0.0f, fall = 0.0f;   // summed height gained and lost on walk edges
        std::uint32_t expanded = 0;        // triangles the search closed (the cost read)
        void Clear() { pts.clear(); length = 0.0f; reachable = false; blockDoor = -1; blocked = false; drops = 0; climb = fall = 0.0f; expanded = 0; }
    };

    // avoid: per triangle, what a step out of it costs times its length (>= 1, trust S3). Empty = nothing is avoided, and the search is what it was.
    struct PathQuery { Vec3 from, to; std::int32_t fromTri = -1, toTri = -1; Walker who; std::span<const float> avoid{}; };

    // Reused search memory. One per thread. Nothing in it survives a call as a result.
    struct Scratch {
        std::vector<float> g; std::vector<std::int32_t> parent; std::vector<std::uint8_t> state; std::vector<std::uint32_t> mark; std::vector<Vec3> entry;
        std::uint32_t gen = 0;
        using Node = SearchNode;
        std::vector<Node> heap;
        using Step = CorridorStep;
        std::vector<Step> corridor;
        using Portal = FunnelPortal;
        std::vector<Portal> portals;
        using Cross = WallCross;
        std::vector<Cross> cross;
        bool solidDeep = false;            // true after a CastRay: that answer is void (never for a view Invalid accepted). Sticky: the reader clears it
    };

    // ── point location ──
    [[nodiscard]] float HeightAt(const View& a_v, std::int32_t a_tri, float a_x, float a_y);
    // The triangle whose x, y holds the point, nearest in height to a_p.z. -1 = none.
    [[nodiscard]] std::int32_t TriAt(const View& a_v, Vec3 a_p);
    // The nearest point of the mesh within a_maxDist (height counts double). Returns the triangle, -1 = none.
    [[nodiscard]] std::int32_t NearestTri(const View& a_v, Vec3 a_p, float a_maxDist, Vec3& a_on);
    [[nodiscard]] Vec3 Centroid(const View& a_v, std::int32_t a_tri);
    // How far (x, y) lies outside the triangle, in x, y. 0 = inside.
    [[nodiscard]] float OutsideBy(const View& a_v, std::int32_t a_tri, float a_x, float a_y);

    // ── a straight walk ──
    // From a_from (inside a_tri) toward a_to in x, y. Crosses Walk edges only. A closed door stops it (door = its index): at the door's leaf when
    // the row carries one, else at the edge of the door's triangle. A triangle his body class is closed out of stops it too.
    [[nodiscard]] Walk WalkLine(const View& a_v, std::int32_t a_tri, Vec3 a_from, Vec3 a_to, const Walker& a_who);

    // ── route search (PathSearch.cpp) ──
    // false = no usable path at all (a_out.pts empty). true with reachable false = a partial path: it ends at the block, or
    // at the nearest point the search reached.
    bool FindPath(const View& a_v, const PathQuery& a_q, Scratch& a_s, Path& a_out, const PathTuning& a_t = kPathTuning);

    // ── sight ──
    // a_endMargin: the ray is aimed AT a body, whose own capsule must not be the thing called a wall (native Sightline.cpp ends its rays 48 short).
    // A wall, a door or a floor met from ABOVE within that margin of the end is ignored. A floor met from BELOW always blocks: cutting the ray short
    // instead would let a look straight up end under the floor the target stands on and read as clear.
    // With SightTuning::solids the margin is the closed doors' alone: the shapes of a place hold nobody's body, so whatever stands before the end blocks (KSolids.h).
    [[nodiscard]] Sight CastRay(const View& a_v, Vec3 a_from, Vec3 a_to, Scratch& a_s, const SightTuning& a_t = kSightTuning, float a_endMargin = 0.0f);

    // Does the walk a -> b cross this door's leaf (x, y)? a_t = where, as a share of a -> b. False for a row with no leaf.
    [[nodiscard]] bool LeafCrossed(const Door& a_d, const Vec3& a_a, const Vec3& a_b, float& a_t);
    // A LIVE SNAPSHOT MUST BE CHECKED ONCE, WHEN IT IS BUILT. The queries index the arrays without bounds checks. nullptr = every vertex, neighbour, door and
    // grid index is in range and the label tables are empty or one per triangle. Else what is wrong: the builder must refuse the snapshot.
    [[nodiscard]] const char* Invalid(const View& a_v);

    // ── derived tables, built once per snapshot ──
    void BuildGrid(Grid& a_g, std::span<const Vec3> a_verts, std::span<const Tri> a_tris);
    void BuildWalls(std::vector<Wall>& a_out, const View& a_v, const SightTuning& a_t = kSightTuning);   // needs a_v.grid with its triangles
    void IndexWalls(Grid& a_g, std::span<const Wall> a_walls);
    // WHAT A PLACE'S SOLIDS ARE MADE OF (tools/envextract README "Solid collision" and LAND). Plain rows: the builder knows no file format.
    //   shape   one model's triangles in its own space, a layer each. Which layers stop a ray: kernel/KSolids.h kSightLayers, asked here.
    //   placed  one instance of it. world = pos + Rx(-rot.x) Ry(-rot.y) Rz(-rot.z) * scale * v (SolidMatrix, proven in the engine: Load3D, 1.6.1170).
    //   land    one exterior cell's 33 x 33 heights, h[y * 33 + x], 128 units apart, from (gridX, gridY) * 4096. quadHide: bit 0 SW, 1 SE, 2 NW, 3 NE is not drawn.
    //           parentLand: the world takes its terrain from its parent, so its own rows are not what stands there: LEFT OUT (MFO-B1215).
    // Animated triangles (a gate, a bridge) stop a ray where the file has them, as AnimStatic does in the game: the caller hands them in or leaves them out.
    struct SolidTri { std::uint32_t v[3] = { 0, 0, 0 }; std::uint32_t layer = 0; };
    struct SolidShape { std::span<const Vec3> verts; std::span<const SolidTri> tris; };
    struct SolidPlaced { std::uint32_t shape = 0; Vec3 pos, rot; float scale = 1.0f; };
    struct SolidLandCell { int gridX = 0, gridY = 0; std::span<const float> h; std::uint8_t quadHide = 0; bool parentLand = false; };
    struct SolidScene { std::span<const SolidShape> shapes; std::span<const SolidPlaced> placed; std::span<const SolidLandCell> land; };
    void SolidMatrix(const Vec3& a_rot, double (&a_m)[9]);   // row major
    // The tree over every triangle that stops a ray, of the placed shapes (a row's instance = its index in a_s.placed) and of the terrain. Same scene, same tree.
    // false = a row of the scene names something past its table, a height list is not 33 x 33 or a value is not finite: a_out is empty then, never half a place.
    [[nodiscard]] bool BuildSolids(Solids& a_out, const SolidScene& a_s);

    // walk: joined by Walk edges only (doors count as open). weak: joined by any link. Id 0 is the largest by triangle count.
    void LabelComponents(std::span<const Tri> a_tris, std::vector<std::uint32_t>& a_walk, std::vector<std::uint32_t>& a_weak);

    // ── the kernel's view (GPU slice G5a) ──
    // The view over the same arrays, with crossCap filled. Only for a view Invalid accepted: the queries check no bounds.
    // Nothing is copied: a_v's arrays must outlive it. cen / in / out / wallVert stay empty (slice G5b).
    [[nodiscard]] ViewK KernelViewOf(const View& a_v);

    // Who answers the route search's TriAt and WalkLine on the host: the out-of-line functions above (kernel/KPath.h).
    struct HostOps {
        [[nodiscard]] std::int32_t TriAt(const View& a_v, Vec3 a_p) const { return Env::TriAt(a_v, a_p); }
        [[nodiscard]] Walk WalkLine(const View& a_v, std::int32_t a_tri, Vec3 a_from, Vec3 a_to, const Walker& a_who) const { return Env::WalkLine(a_v, a_tri, a_from, a_to, a_who); }
    };

    static_assert(EnvContract<View> && PathQueryContract<PathQuery> && ScratchContract<Scratch> && PathContract<Path>, "a host type breaks the queries' contract");

}
