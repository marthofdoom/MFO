// tools/iaus_harness/solid_rows.cpp -- the ray against a place's real shapes (native/iaus/kernel/KSolids.h, Env::BuildSolids; real-cover plan, RC-S3). Host only.
//
// Small places made of boxes whose answers are worked out by hand: what stands between two storeys, in a doorway, behind a low wall, on the terrain. Then the tree against a
// loop over all rows, on random triangles. The same comparison on real places, and against an independent double precision text, is tools/gpu/raycheck/solidcheck.cpp.
// Alone: g++ -std=c++23 -O2 -DMFO_K_STD=1 -DSOLID_STANDALONE -I native native/iaus/{EnvQuery,PathSearch}.cpp tools/iaus_harness/solid_rows.cpp -o solid_rows && ./solid_rows
#include "iaus/EnvQuery.h"
#include "iaus/kernel/KEnvQuery.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

namespace {
    using namespace MFO::Iaus::Env;
    int g_bad = 0;
    void Row(bool a_ok, const std::string& a_what) { std::printf("  %s %s\n", a_ok ? "ok  " : "FAIL", a_what.c_str()); if (!a_ok) ++g_bad; }
    constexpr float kHalfTurn = 3.14159265358979f;
    std::mt19937 g_rng(1230);
    float U() { return static_cast<float>(g_rng() >> 8) * (1.0f / 16777216.0f); }

    // ── a scene of boxes ──
    struct Model { std::vector<Vec3> v; std::vector<SolidTri> t; };
    Model Box(Vec3 lo, Vec3 hi, std::uint32_t layer = 1) {
        Model m; for (int i = 0; i < 8; ++i) m.v.push_back({ i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z });
        for (const auto& q : { std::array<std::uint32_t, 4>{ 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } }) { SolidTri a, b; a.v[0] = q[0]; a.v[1] = q[1]; a.v[2] = q[2]; b.v[0] = q[0]; b.v[1] = q[2]; b.v[2] = q[3]; a.layer = b.layer = layer; m.t.push_back(a); m.t.push_back(b); }
        return m; }
    struct Scene {
        std::vector<Model> models; std::vector<SolidPlaced> placed; std::vector<std::vector<float>> heights; std::vector<SolidLandCell> land;
        void Put(Model m, Vec3 pos = {}, Vec3 rot = {}, float scale = 1.0f) { models.push_back(std::move(m)); placed.push_back({ static_cast<std::uint32_t>(models.size() - 1), pos, rot, scale }); }
        void Land(int gx, int gy, std::vector<float> h, std::uint8_t hide = 0, bool parent = false) { heights.push_back(std::move(h)); land.push_back({ gx, gy, {}, hide, parent }); }
        bool Build(Solids& s) { std::vector<SolidShape> shapes; for (const Model& m : models) shapes.push_back({ m.v, m.t }); for (std::size_t i = 0; i < land.size(); ++i) land[i].h = heights[i]; return BuildSolids(s, { shapes, placed, land }); } };
    struct Place { Solids s; View v; std::vector<Door> doors; std::vector<Tri> tris; std::vector<Vec3> verts;
        explicit Place(Scene& a) { if (!a.Build(s)) { std::printf("  FAIL a scene was refused\n"); ++g_bad; } v.solids = &s; } };
    SightTuning On() { SightTuning t; t.solids = true; return t; }
    Sight Ray(const View& v, Vec3 a, Vec3 b, float margin = 0.0f, const SightTuning& t = On()) {
        Scratch s; const Sight h = CastRay(v, a, b, s, t, margin); const ViewK k = KernelViewOf(v); ScratchK sk; WallCross room[8]; sk.cross = MFO::Kern::SpanVec<WallCross>(room, 8); Sight o;
        const bool good = q::TryCastRay(k, a, b, sk, o, t, margin); if (!good || o.clear != h.clear || o.by != h.by || std::memcmp(&o.t, &h.t, 4) != 0) { std::printf("  FAIL the kernel view answers otherwise than the host's\n"); ++g_bad; } return h; }
    bool At(const Sight& s, Blocker by, float t) { return !s.clear && s.by == by && std::fabs(s.t - t) < 1e-5f; }

    void ByHand() {
        // two storeys: a floor slab of 8 units, its underside at 252
        { Scene a; a.Put(Box({ -512, -512, -8 }, { 512, 512, 0 })); a.Put(Box({ -512, -512, 252 }, { 512, 512, 260 })); Place p(a);
          Row(At(Ray(p.v, { 0, 0, 108 }, { 0, 0, 368 }), Blocker::Solid, 144.0f / 260.0f), "storeys: a look from the ground floor to a man upstairs ends at the slab's underside, t 0.5538");
          Row(At(Ray(p.v, { 300, 0, 368 }, { -300, 0, 66 }), Blocker::Solid, 108.0f / 302.0f), "storeys: and from upstairs down at its top, t 0.3576");
          Row(At(Ray(p.v, { 0, 0, 108 }, { 0, 0, 276 }, 48.0f), Blocker::Solid, 144.0f / 168.0f), "storeys: aimed at his feet the slab stands inside the caller's end margin and still blocks");
          Row(Ray(p.v, { 100, 0, 368 }, { 0, 0, 262 }, 48.0f).clear, "storeys: two men on one floor see each other, down to the feet");
          Row(Ray(p.v, { -500, 0, 108 }, { 500, 0, 66 }).clear, "storeys: along one floor under the slab nothing stands in the way"); }
        // a wall with a doorway 128 wide and 192 high, a door leaf standing in it
        { Scene a; a.Put(Box({ -8, -512, 0 }, { 8, -64, 256 })); a.Put(Box({ -8, 64, 0 }, { 8, 512, 256 })); a.Put(Box({ -8, -64, 192 }, { 8, 64, 256 })); Place p(a);
          Row(Ray(p.v, { -200, 0, 108 }, { 200, 0, 66 }).clear, "doorway: the look through the opening is free");
          Row(At(Ray(p.v, { -200, 100, 108 }, { 200, 100, 108 }), Blocker::Solid, 192.0f / 400.0f), "doorway: beside it the wall blocks at its near face, t 0.48");
          Row(At(Ray(p.v, { -200, 0, 220 }, { 200, 0, 220 }), Blocker::Solid, 192.0f / 400.0f), "doorway: over it the lintel blocks");
          p.verts = { { -64, -64, 0 }, { 64, -64, 0 }, { 0, 64, 0 } }; Tri t; t.v[0] = 0; t.v[1] = 1; t.v[2] = 2; t.door = 0; p.tris = { t }; Door d; d.tri = 0; d.leaf = true; d.ay = -64; d.by = 64; d.z1 = 192; p.doors = { d }; p.v.verts = p.verts; p.v.tris = p.tris; p.v.doors = p.doors;
          Row(At(Ray(p.v, { -200, 0, 108 }, { 200, 0, 108 }), Blocker::Door, 0.5f), "doorway: a closed door is a door as before (the file's shapes hold none)");
          Row(Ray(p.v, { -200, 0, 108 }, { 30, 0, 108 }, 48.0f).clear && !Ray(p.v, { -200, 0, 108 }, { 60, 0, 108 }, 48.0f).clear, "margin: the closed door keeps the caller's: a leaf 30 from the end is the target's own, one 60 from it is not");
          p.doors[0].state = DoorState::Open; Row(Ray(p.v, { -200, 0, 108 }, { 200, 0, 108 }).clear, "doorway: and an open one is out of the way"); }
        // a wall 60 high
        { Scene a; a.Put(Box({ -10, -300, 0 }, { 10, 300, 60 })); Place p(a);
          Row(Ray(p.v, { -300, 0, 108 }, { 300, 0, 108 }).clear, "low wall: eye to eye over it is free");
          Row(At(Ray(p.v, { -300, 0, 108 }, { 100, 0, 16 }), Blocker::Solid, 290.0f / 400.0f), "low wall: the look at his feet behind it stops at its near face, t 0.725");
          Row(At(Ray(p.v, { -300, 0, 30 }, { 300, 0, 30 }), Blocker::Solid, 290.0f / 600.0f), "low wall: and one at knee height goes into it, t 0.4833");
          Row(At(Ray(p.v, { -300, 0, 30 }, { 30, 0, 30 }, 48.0f), Blocker::Solid, 290.0f / 330.0f), "margin: a low wall one step in front of him hides him, whatever end margin the caller asks for (MFO-B1228), t 0.8788");
          Row(At(Ray(p.v, { -300, 0, 30 }, { 10.5f, 0, 30 }, 400.0f), Blocker::Solid, 290.0f / 310.5f), "margin: and one longer than the look itself changes nothing"); }
        // the terrain: a ridge along x = 1024, 400 high
        { std::vector<float> h; for (int y = 0; y < 33; ++y) for (int x = 0; x < 33; ++x) h.push_back(x == 8 ? 400.0f : 0.0f);
          const auto cell = [&](int gx, std::uint8_t hide, bool parent) { Scene a; a.Land(gx, 0, h, hide, parent); a.Put(Box({ -9000, 0, 0 }, { -8990, 10, 10 })); return a; };
          { Scene a = cell(0, 0, false); Place p(a); const float want = (896.0f + 128.0f * 100.0f / 400.0f) / 2000.0f;
            Row(p.s.rows.size() == 2048 + 12 && At(Ray(p.v, { 0, 600, 100 }, { 2000, 600, 100 }), Blocker::Terrain, want), "terrain: the ridge blocks where its slope reaches the ray, t 0.464, and is Terrain");
            Row(Ray(p.v, { 0, 600, 410 }, { 2000, 600, 410 }).clear, "terrain: over the crest is free"); }
          { Scene a = cell(-2, 0, false); Place p(a); Row(At(Ray(p.v, { -8192, 600, 100 }, { -6192, 600, 100 }), Blocker::Terrain, 0.464f), "terrain: a cell stands at its grid number times 4096"); }
          { Scene a = cell(0, 1, false); Place p(a); Row(p.s.rows.size() == 1536 + 12 && Ray(p.v, { 0, 600, 100 }, { 2000, 600, 100 }).clear && !Ray(p.v, { 0, 2600, 100 }, { 2000, 2600, 100 }).clear, "terrain: a hidden south west quarter is not there, the north west one is"); }
          { Scene a = cell(0, 2, false); Place p(a); Row(!Ray(p.v, { 0, 600, 100 }, { 2000, 600, 100 }).clear && Ray(p.v, { 2100, 600, -10 }, { 2100, 600, 10 }).clear && !Ray(p.v, { 2100, 2600, -10 }, { 2100, 2600, 10 }).clear, "terrain: bit 1 hides the south east"); }
          { Scene a = cell(0, 4, false); Place p(a); Row(!Ray(p.v, { 0, 600, 100 }, { 2000, 600, 100 }).clear && Ray(p.v, { 0, 2600, 100 }, { 2000, 2600, 100 }).clear, "terrain: bit 2 hides the north west"); }
          { Scene a = cell(0, 0, true); Place p(a); Row(p.s.rows.size() == 12 && Ray(p.v, { 0, 600, 100 }, { 2000, 600, 100 }).clear, "terrain: a world on its parent's land has none of its own (MFO-B1215)"); } }
    }

    // world = pos + Rx(-x) Ry(-y) Rz(-z) * scale * v, composed here of the three plain matrices
    void Placement() {
        using M = std::array<double, 9>; const auto mul = [](const M& a, const M& b) { M o{}; for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) for (int k = 0; k < 3; ++k) o[static_cast<std::size_t>(3 * i + j)] += a[static_cast<std::size_t>(3 * i + k)] * b[static_cast<std::size_t>(3 * k + j)]; return o; };
        const auto want = [&](Vec3 r, Vec3 pos, float sc, Vec3 v) { const double x = -static_cast<double>(r.x), y = -static_cast<double>(r.y), z = -static_cast<double>(r.z); const M X{ 1, 0, 0, 0, std::cos(x), -std::sin(x), 0, std::sin(x), std::cos(x) }, Y{ std::cos(y), 0, std::sin(y), 0, 1, 0, -std::sin(y), 0, std::cos(y) }, Z{ std::cos(z), -std::sin(z), 0, std::sin(z), std::cos(z), 0, 0, 0, 1 };
            const M m = mul(X, mul(Y, Z)); const double a = v.x * static_cast<double>(sc), b = v.y * static_cast<double>(sc), c = v.z * static_cast<double>(sc); return Vec3{ static_cast<float>(pos.x + m[0] * a + m[1] * b + m[2] * c), static_cast<float>(pos.y + m[3] * a + m[4] * b + m[5] * c), static_cast<float>(pos.z + m[6] * a + m[7] * b + m[8] * c) }; };
        const auto built = [&](Vec3 r, Vec3 pos, float sc, Vec3 v) { Model m; m.v = { v, { 10, 0, 0 }, { 0, 10, 5 } }; SolidTri t; t.v[1] = 1; t.v[2] = 2; t.layer = 1; m.t = { t }; Scene a; a.Put(m, pos, r, sc); Solids s; return a.Build(s) && s.rows.size() == 1 ? s.rows[0].a : Vec3{ -1, -1, -1 }; };
        const auto near = [](Vec3 a, Vec3 b, float e) { return std::fabs(a.x - b.x) <= e && std::fabs(a.y - b.y) <= e && std::fabs(a.z - b.z) <= e; };
        Row(near(built({ 0, 0, 0.5f * kHalfTurn }, { 1000, 1000, 0 }, 1.0f, { 200, 0, 0 }), { 1000, 800, 0 }, 0.01f), "placement: the worked example: a point 200 east of its origin, turned by 90 degrees, stands 200 SOUTH of it (clockwise)");
        Row(near(built({ 0, 0, 0 }, { 5, 6, 7 }, 2.0f, { 100, -50, 25 }), { 205, -94, 57 }, 0.001f), "placement: the scale counts before the position");
        bool ok = true; for (int i = 0; i < 500; ++i) { const Vec3 r{ (U() - 0.5f) * 6.0f, (U() - 0.5f) * 6.0f, (U() - 0.5f) * 6.0f }, pos{ (U() - 0.5f) * 1e5f, (U() - 0.5f) * 1e5f, U() * 1e4f }, v{ (U() - 0.5f) * 900.0f, (U() - 0.5f) * 900.0f, (U() - 0.5f) * 900.0f }; const float sc = 0.3f + U() * 2.0f; ok = ok && near(built(r, pos, sc, v), want(r, pos, sc, v), 0.01f); }
        Row(ok, "placement: 500 pieces turned about all three axes stand where Rx(-x) Ry(-y) Rz(-z) puts them");
    }

    void Layers() {
        bool ok = true; for (std::uint32_t l = 0; l < 64; ++l) { Scene a; a.Put(Box({ -10, -100, 0 }, { 10, 100, 200 }, l)); a.Put(Box({ 5000, 0, 0 }, { 5010, 10, 10 })); Place p(a); const bool stops = l == 1 || l == 2 || l == 9 || l == 10 || l == 13 || l == 17; ok = ok && Ray(p.v, { -100, 0, 50 }, { 100, 0, 50 }).clear != stops; }
        Row(ok, "layers: Static, AnimStatic, Trees, Props, Terrain and Ground stop a look, the 58 others do not"); Row(!StopsSight(64) && !StopsSight(65) && !StopsSight(257), "layers: a number past the table stops nothing");
        Scene a; a.Put(Box({ 100, -100, 0 }, { 110, 100, 200 }, 9)); a.Put(Box({ 300, -100, 0 }, { 310, 100, 200 }, 10)); Place p(a); SolidStack k; SolidHit h; const bool hit = NearestSolid(p.s, Vec3{ 0, 0, 50 }, Vec3{ 400, 0, 50 }, k, h); const SolidRow r = hit ? p.s.rows[static_cast<std::size_t>(h.row)] : SolidRow{};
        Row(hit && SolidLayerOf(r) == 9 && SolidInstanceOf(r) == 0 && std::fabs(h.t - 0.25f) < 1e-6f, "a hit names its layer and the instance it belongs to");
    }

    // Looks aimed at the lines where two rows meet (MFO-B1229)
    void Seams() {
        // a floor of 8 x 8 kit pieces, 128 wide, each two triangles, `gap` apart, in a place 100,000 units out so that the corners round. Looks straight and slanted at every edge and corner
        const auto floor = [](float gap) { Scene a; for (int i = 0; i < 64; ++i) a.Put(Box({ 0, 0, -8 }, { 128, 128, 0 }), { 100000.0f + static_cast<float>(i % 8) * (128.0f + gap), 50000.0f + static_cast<float>(i / 8) * (128.0f + gap), 300 }); return a; };
        const auto through = [](const View& v, float gap) { int n = 0; for (int i = 1; i < 8; ++i) for (int j = 0; j < 400; ++j) { const float x = 100000.0f + static_cast<float>(i) * (128.0f + gap) - 0.5f * gap, y = 50000.0f + 20.0f + static_cast<float>(j) * 2.5f, dx = static_cast<float>(j % 3) * 7.0f, dy = static_cast<float>(j % 5) * 11.0f; n += Ray(v, { x - dx, y - dy, 400 }, { x + dx, y + dy, 200 }).clear; } return n; };
        { Scene a = floor(0.0f); Place p(a); Row(through(p.v, 0.0f) == 0, "seams: 2800 looks at the edges that two floor pieces share: none goes through"); }
        { Scene a = floor(0.01f); Place p(a); Row(through(p.v, 0.01f) == 0, "seams: pieces that stand 0.01 units apart, as a kit's do: none goes through"); }
        { Scene a = floor(0.25f); Place p(a); int n = 0; for (int i = 1; i < 8; ++i) for (int j = 0; j < 7; ++j) { const float x = 100000.0f + static_cast<float>(i) * 128.25f - 0.125f, y = 50000.0f + 64.0f + static_cast<float>(j) * 128.25f; n += Ray(p.v, { x, y, 400 }, { x, y, 200 }).clear; } Row(n == 49, "seams: a slit of 0.25 units is a slit: " + std::to_string(n) + " of 49 looks straight down go through it"); }
        // one closed box, turned: every look at a point ON one of its edges or corners that goes on into the box is stopped, and one past the same edge, 0.35 units outside it, is free
        { int into = 0, open = 0, past = 0, shut = 0; for (int c = 0; c < 40; ++c) { Scene a; const Vec3 at{ U() * 60000.0f, U() * 60000.0f, U() * 3000.0f }, turn{ U() * 6.0f, U() * 6.0f, U() * 6.0f }; a.Put(Box({ -90, -60, -40 }, { 90, 60, 40 }), at, turn); Place p(a); double m[9]; SolidMatrix(turn, m);
              using V = std::array<float, 3>; constexpr V half{ 90, 60, 40 }; const auto W = [&](const V& q) { return Vec3{ static_cast<float>(at.x + m[0] * q[0] + m[1] * q[1] + m[2] * q[2]), static_cast<float>(at.y + m[3] * q[0] + m[4] * q[1] + m[5] * q[2]), static_cast<float>(at.z + m[6] * q[0] + m[7] * q[1] + m[8] * q[2]) }; };
              for (int i = 0; i < 300; ++i) { const std::size_t along = static_cast<std::size_t>(i % 3), x = (along + 1) % 3, y = (along + 2) % 3; const float sx = U() < 0.5f ? -1.0f : 1.0f, sy = U() < 0.5f ? -1.0f : 1.0f, share = i % 10 == 0 ? (U() < 0.5f ? -1.0f : 1.0f) : 2.0f * U() - 1.0f; V e; e[along] = half[along] * share; e[x] = half[x] * sx; e[y] = half[y] * sy;
                  V from, in, p0 = e, p1 = e; for (std::size_t k = 0; k < 3; ++k) { from[k] = 4.2f * e[k]; in[k] = 0.2f * e[k]; } ++into; open += Ray(p.v, W(from), W(in)).clear;
                  if (i % 10 == 0) continue;   // at a corner the second look would lie in the end face's own plane, where a float has no answer
                  p0[x] += sx * (0.25f - 50.0f); p1[x] += sx * (0.25f + 50.0f); p0[y] += sy * (0.25f + 50.0f); p1[y] += sy * (0.25f - 50.0f); ++past; shut += !Ray(p.v, W(p0), W(p1)).clear; } }
          Row(open == 0, "seams: " + std::to_string(into) + " looks into 40 turned boxes, aimed at a point of an edge or a corner: " + std::to_string(open) + " go in"); Row(shut == 0, "seams: " + std::to_string(past) + " looks past the same edges, 0.35 units outside them: " + std::to_string(shut) + " are stopped"); }
        // how far past an edge a row reaches, at a long thin row's needle too: one flat triangle, looks straight down beside it
        { Model m; m.v = { { 0, 0, 0 }, { 400, 0, 0 }, { 400, 6, 0 } }; SolidTri t; t.v[1] = 1; t.v[2] = 2; t.layer = 1; m.t = { t }; Scene a; a.Put(m); a.Put(Box({ 900, 900, 0 }, { 910, 910, 10 })); Place p(a); const auto down = [&](float x, float y) { return !Ray(p.v, { x, y, 100 }, { x, y, -100 }).clear; };
          Row(down(200, -0.04f) && !down(200, -0.06f) && down(400.04f, 3) && !down(400.06f, 3) && down(200, 3.04f) && !down(200, 3.06f), "seams: a row reaches 0.05 units past each of its three edges and no further"); const SolidRow tip{ { 0, 0, 0 }, { 400, 0, 0 }, { 400, 6, 0 }, 0 }; const auto on = [&](float x) { float h; return q::HitsRow(q::SolidRayOf({ x, 0, 100 }, { x, 0, -100 }), tip, h); };   // the row alone, no leaf's box round it
          Row(on(-0.4f) && !on(-0.6f) && !on(-3) && !down(-3, 0), "seams: and at its needle's tip no more than its own box does (0.5)"); }
    }

    // every row in turn: what the tree must answer
    bool Brute(const Solids& s, Vec3 a, Vec3 b, SolidHit& h) { h = {}; const q::SolidRay r = q::SolidRayOf(a, b); for (std::size_t i = 0; i < s.rows.size(); ++i) { float t; if (q::HitsRow(r, s.rows[i], t) && (h.row < 0 || t < h.t)) { h.t = t; h.row = static_cast<std::int32_t>(i); } } return h.row >= 0; }
    void Tree() {
        { Scene a; for (const float x : { 700.0f, 300.0f, 500.0f }) a.Put(Box({ x, -100, 0 }, { x + 20, 100, 200 })); Place p(a); Row(At(Ray(p.v, { 0, 0, 50 }, { 1000, 0, 50 }), Blocker::Solid, 0.3f) && At(Ray(p.v, { 1000, 0, 50 }, { 0, 0, 50 }), Blocker::Solid, 0.28f), "nearest: of three walls the first on the way answers, from either side"); }
        { Scene a; for (int i = 0; i < 40; ++i) a.Put(Box({ 100, -100, 0 }, { 120, 100, 200 })); Place p(a); SolidStack k; SolidHit h, w; const bool hit = NearestSolid(p.s, Vec3{ 0, 3, 50 }, Vec3{ 400, 3, 50 }, k, h); (void)Brute(p.s, { 0, 3, 50 }, { 400, 3, 50 }, w); Row(hit && h.row == w.row, "nearest: forty walls in one place: the lowest row answers"); }
        {   // 64 floors through one point, their middles 32 units apart, the later half on a slope: every look crosses all of them at t = 0.5, and the walk comes to the slopes' larger boxes, the higher rows, first
            Scene a; Model m; for (int i = 0; i < 64; ++i) { const float x = static_cast<float>(i * 32 - 3072); const float up = i < 32 ? 0.0f : 0.25f; const std::uint32_t n = static_cast<std::uint32_t>(m.v.size()); m.v.push_back({ x, -2048, -2048 * up }); m.v.push_back({ x + 8192.0f, -2048, -2048 * up }); m.v.push_back({ x, 6144, 6144 * up }); SolidTri t; for (std::uint32_t k = 0; k < 3; ++k) t.v[k] = n + k; t.layer = 1; m.t.push_back(t); }
            a.Put(m); Place p(a); int wrong = 0, half = 0; for (const float x : { -512.0f, -64.0f, 64.0f, 512.0f }) for (const float y : { -64.0f, 0.0f, 64.0f }) for (const float z : { -64.0f, 64.0f }) { SolidStack k; SolidHit h, w; const Vec3 from{ x, y, z }, to{ -x, -y, -z }; const bool got = NearestSolid(p.s, from, to, k, h), want = Brute(p.s, from, to, w); half += want && w.t == 0.5f; wrong += got != want || h.row != w.row || h.t != w.t; }
            Row(half == 24 && wrong == 0, "nearest: of rows at the same t the lowest answers, whichever the walk meets first"); }
        long rays = 0, hits = 0, wrong = 0, any = 0, look = 0; bool same = true, sound = true;
        for (int c = 0; c < 60; ++c) {
            Model m; const int n = c < 12 ? c + 1 : 20 + static_cast<int>(U() * 700.0f); const float size = U() < 0.5f ? 60.0f : 900.0f, off = c % 3 == 0 ? 200000.0f : 0.0f;
            for (int i = 0; i < n; ++i) { const Vec3 o{ off + U() * 3000.0f, off + U() * 3000.0f, U() * 600.0f }; for (int k = 0; k < 3; ++k) { const bool flat = i % 3 == 0; m.v.push_back({ o.x + (U() - 0.5f) * size, o.y + (U() - 0.5f) * size, flat ? o.z : o.z + (U() - 0.5f) * size }); } SolidTri t; for (std::uint32_t k = 0; k < 3; ++k) t.v[k] = static_cast<std::uint32_t>(3 * i) + k; t.layer = 1; m.t.push_back(t); }
            Scene a; a.Put(m); Place p(a); Solids again; same = same && a.Build(again) && again.rows.size() == p.s.rows.size() && again.nodes.size() == p.s.nodes.size() && std::memcmp(again.rows.data(), p.s.rows.data(), again.rows.size() * sizeof(SolidRow)) == 0 && std::memcmp(again.nodes.data(), p.s.nodes.data(), again.nodes.size() * sizeof(SolidNode)) == 0;
            sound = sound && !Invalid(p.v) && p.s.rows.size() == static_cast<std::size_t>(n); SolidStack k;
            for (int i = 0; i < 1500; ++i) { const auto pt = [&] { return Vec3{ off + U() * 3000.0f, off + U() * 3000.0f, U() * 600.0f }; }; Vec3 x = pt(), y = pt(); if (i % 7 == 0) y.z = x.z; if (i % 11 == 0) y.x = x.x; if (i % 13 == 0) { y.x = x.x; y.y = x.y; } if (i % 101 == 0) (i % 3 ? x : y).x = i % 2 ? 1e30f : -7e9f; if (i % 17 == 0) x = p.s.rows[static_cast<std::size_t>(i) % p.s.rows.size()].a;
                if (i % 5 == 0) { const SolidRow& w = p.s.rows[static_cast<std::size_t>(i) % p.s.rows.size()]; y = { (w.a.x + w.b.x + w.c.x) / 3.0f, (w.a.y + w.b.y + w.c.y) / 3.0f, (w.a.z + w.b.z + w.c.z) / 3.0f + 15.0f }; x.z = y.z - 300.0f; }   // from below at a man's feet on a row
                SolidHit h, w; const bool got = NearestSolid(p.s, x, y, k, h), want = Brute(p.s, x, y, w);
                ++rays; hits += want; wrong += got != want || h.row != w.row || std::memcmp(&h.t, &w.t, 4) != 0; any += AnySolid(p.s, x, y, k) != want || k.full; SightTuning one = On(); one.anyHit = true; look += Ray(p.v, x, y, 0.0f, one).clear != Ray(p.v, x, y).clear; } }
        char b[200]; std::snprintf(b, sizeof b, "the tree against every row in turn: %ld rays, %ld hits, %ld with another row or t", rays, hits, wrong); Row(wrong == 0 && hits > 20000 && rays - hits > 10000, b);
        std::snprintf(b, sizeof b, "the any-hit form gives the same verdict: %ld otherwise", any); Row(any == 0, b); std::snprintf(b, sizeof b, "SightTuning::anyHit changes no look's verdict: %ld otherwise", look); Row(look == 0 && !kSightTuning.anyHit, b); Row(same, "the same scene makes the same tree, byte for byte"); Row(sound, "every tree passes Env::Invalid and holds every row");
    }

    void Refusals() {
        // a chain: every inner node has a leaf and the next inner node, which starts a little earlier on the ray, so the leaves are put off one by one
        const auto chain = [](int levels) { Solids s; const SolidRow r{ { 900, -10, -10 }, { 900, 10, -10 }, { 900, 0, 10 }, 1 }; s.rows.push_back(r); const auto node = [](float from, std::uint32_t at, std::uint32_t count) { return SolidNode{ { from, -20, -20 }, at, { 950, 20, 20 }, count }; };
            s.nodes.push_back(node(100, 1, 0)); for (int i = 1; i < levels; ++i) { s.nodes.push_back(node(500, 0, 1)); s.nodes.push_back(node(100, static_cast<std::uint32_t>(s.nodes.size() + 1), 0)); } s.nodes.push_back(node(500, 0, 1)); s.nodes.push_back(node(500, 0, 1)); return s; };
        for (const int levels : { kSolidStack, kSolidStack + 1 }) { const Solids s = chain(levels); View v; v.solids = &s; Scratch sc; const Sight h = CastRay(v, { 0, 0, 0 }, { 1000, 0, 0 }, sc, On()); const ViewK k = KernelViewOf(v); ScratchK sk; Sight o; const bool good = q::TryCastRay(k, { 0, 0, 0 }, { 1000, 0, 0 }, sk, o, On(), 0.0f); SolidStack st; (void)AnySolid(s, Vec3{ 0, 0, 0 }, Vec3{ 1000, 0, 0 }, st);
            if (levels == kSolidStack) Row(good && !sc.solidDeep && !st.full && At(h, Blocker::Solid, 0.9f) && !Invalid(v), "stack: a tree of 48 inner levels is walked to its end"); else Row(!good && sk.Overflowed() && sc.solidDeep && st.full && Invalid(v), "stack: one level more is refused aloud, by the walk, the kernel's entry and Env::Invalid");
            if (levels != kSolidStack) { Solids flat; Scene a; a.Put(Box({ 0, 0, 0 }, { 1, 1, 1 })); (void)a.Build(flat); View w; w.solids = &flat; Row(q::TryCastRay(KernelViewOf(w), { 5, 0, 0 }, { 9, 0, 0 }, sk, o, On(), 0.0f) && o.clear, "stack: a refusal is that ray's own, the next one is answered"); } }
        Scene a; a.Put(Box({ 0, 0, 0 }, { 10, 10, 10 })); a.Land(0, 0, std::vector<float>(33 * 33, 0.0f)); Place p(a); const float nan = std::numeric_limits<float>::quiet_NaN();
        const auto broken = [&](auto&& f) { Solids s = p.s; f(s); View v; v.solids = &s; return Invalid(v) != nullptr; };
        Row(!Invalid(p.v) && broken([](Solids& s) { s.nodes[0].at = 0; }) && broken([](Solids& s) { s.nodes[0].at = static_cast<std::uint32_t>(s.nodes.size() - 1); }) && broken([](Solids& s) { s.nodes.back().at = static_cast<std::uint32_t>(s.rows.size() - 1); }) && broken([](Solids& s) { s.nodes.back().count = 0xFFFFFFFFu; }) && broken([&](Solids& s) { s.nodes[1].hi[2] = nan; }) && broken([&](Solids& s) { s.rows[7].b.y = nan; }),
            "Env::Invalid finds a circle, a child, a row or a count past the table and a value that is no number");
        Row(broken([](Solids& s) { s.rows.push_back(s.rows[0]); }) && broken([](Solids& s) { s.rows[3].a.z += 4000.0f; }) && broken([](Solids& s) { s.nodes[1].hi[0] += 1.0f; s.nodes[0].hi[0] = s.nodes[1].hi[0] - 0.5f; }),
            "Env::Invalid finds a row in no leaf, a row outside its leaf's box and a node outside its parent's: a walk would pass them by");
        const auto refused = [&](auto&& f) { Scene x = a; f(x); Solids s; s.nodes.resize(3); return !x.Build(s) && s.nodes.empty() && s.rows.empty(); };
        Row(refused([](Scene& x) { x.placed[0].shape = 1; }) && refused([](Scene& x) { x.models[0].t[3].v[1] = 8; }) && refused([](Scene& x) { x.heights[0].pop_back(); }) && refused([&](Scene& x) { x.heights[0][5] = nan; }) && refused([&](Scene& x) { x.placed[0].pos.z = nan; }) && refused([](Scene& x) { x.placed[0].scale = std::numeric_limits<float>::infinity(); }) && refused([](Scene& x) { x.models[0].v[2].y = 3e38f; }) && refused([](Scene& x) { x.placed[0].pos.x = 1.1e7f; }) && refused([](Scene& x) { x.heights[0][9] = -2e7f; }) && refused([](Scene& x) { x.land[0].gridX = 9000000; }), "BuildSolids refuses a scene it cannot trust and leaves nothing behind");
        Row(Ray(p.v, { nan, 0, 5 }, { 20, 5, 5 }).clear && Ray(p.v, { -20, 5, 5 }, { std::numeric_limits<float>::infinity(), 5, 5 }).clear && !Ray(p.v, { -20, 5, 5 }, { 20, 5, 5 }).clear, "a ray whose end is no point is stopped by nothing");
        Scene none; Place e(none); Row(e.s.nodes.empty() && !SolidsOf(e.v), "an empty scene is a view without solids");
    }

    // The switch: off = the mesh as before, whatever the view carries. On = the mesh is not read
    void Switch() {
        std::vector<Vec3> verts{ { 0, 0, 0 }, { 400, 0, 0 }, { 400, 400, 0 }, { 0, 400, 0 } }; Tri a, b; a.v[0] = 0; a.v[1] = 1; a.v[2] = 2; b.v[0] = 0; b.v[1] = 2; b.v[2] = 3; a.nb[2] = 1; a.kind[2] = Edge::Walk; b.nb[0] = 0; b.kind[0] = Edge::Walk; std::vector<Tri> tris{ a, b };
        Grid g; BuildGrid(g, verts, tris); View v; v.verts = verts; v.tris = tris; v.grid = &g; std::vector<Wall> walls; BuildWalls(walls, v); v.walls = walls; IndexWalls(g, walls);
        Scene s; s.Put(Box({ 190, 0, 0 }, { 210, 400, 200 })); Place p(s); View w = v; w.solids = &p.s; const Vec3 in{ 100, 200, 60 }, out{ 700, 200, 60 }, in2{ 300, 200, 60 };
        const SightTuning off; Row(!off.solids && !kSightTuning.solids, "the switch ships OFF");
        Row(At(Ray(v, in, out, 0, off), Blocker::Wall, 0.5f) && At(Ray(w, in, out, 0, off), Blocker::Wall, 0.5f) && Ray(w, in, in2, 0, off).clear, "off: the mesh answers and the shapes a view carries are not read");
        Row(At(Ray(w, in, in2), Blocker::Solid, 0.45f) && Ray(w, in2, out).clear, "on: the shapes answer, the mesh's edge is no wall any more"); Row(At(Ray(v, in, out), Blocker::Wall, 0.5f), "on, but the view has no shapes: the mesh answers as before");
        SightTuning odd = On(); odd.walls = odd.terrain = false; odd.gapU = odd.gapExteriorU = odd.wallH = 0; Row(At(Ray(w, in, in2, 0, odd), Blocker::Solid, 0.45f), "on: the mesh's own switches and gaps are not read");
    }
}

int SolidRows() {
    std::printf("SOLIDS: a ray against the real shapes of a place\n");
    ByHand(); Placement(); Layers(); Seams(); Tree(); Refusals(); Switch(); return g_bad;
}

#if defined(SOLID_STANDALONE)
int main() { const int bad = SolidRows(); std::printf("\n%d solid check(s) failed\n", bad); return bad; }
#endif
