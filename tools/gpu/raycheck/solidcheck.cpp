// tools/gpu/raycheck/solidcheck.cpp -- the ray against the real shapes (native/iaus/kernel/KSolids.h) held against the place files themselves (RC-S3). Host only, no card.
//   solidcheck [--rays N] [--threads N] [--cost] [--census <MFO.log>] <place.mfoenv>...     exit 0 = every gate holds
// Per place the simulator's own loader (iaus_sim/Env.h EnvSolids, the switch `solids` on) is held against SolidPlace.h's: the same tree, byte for byte.
// Then N rays (eyes and bodies over the mesh, short looks, and points anywhere in the box) and N / 4 aimed exactly AT AN EDGE or a corner of a row (seams):
//   tree    the tree against a loop over all its rows with the kernel's own test: the same row, the same t bit for bit; AnySolid the same verdict; ViewK the same answer
//   file    against a SECOND TEXT: the file's triangles placed by envfile.h's solidMatrix, terrain and layer list written out here, all in double, each reaching kReach
//           units past its edges (KSolids.h kSolidEdge). What a float may move that line by is worked out a triangle (Slack): the kernel's t must lie between the
//           nearest hit of triangles grown by that much more and of triangles grown by that much less, and its layer must be one of those met there. So a look through a
//           hairline between two pieces is a fault here (MFO-B1229: a tolerance of 0.05 either way used to call both answers right). `grazing` counts the rays where the
//           two bounds differ: both answers are right for them. `held` = the seam rays the file says must be stopped: too few and the check sleeps
//   edges   what the tolerance adds: looks that KEnvQuery.h's bare SegTri lets by and HitsRow stops. At a seam = every one of eight looks 0.15 units beside it is stopped
//           too, so a surface is there; else it passed within 0.05 units of a shape's outline
// Then on the mesh: storeys (from one floor straight up to a man on the floor over him: blocked) and doorways (through each door's own opening, its leaf set aside: free).
// Gates on both, over all places together: kStoreyOpen, kWayShut. A place whose own data has no floor there is named in kKnown.
// --census: the game's own rays (dev.ray_census) against the first place, a FIRST LOOK with no gate. --cost: ns a ray against today's mesh ray, one thread.
#include "SolidPlace.h"
#include "iaus/kernel/KEnvQuery.h"
#include "iaus_sim/Env.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <thread>

namespace {
    namespace Env = MFO::Iaus::Env; using Env::Vec3; using Clock = std::chrono::steady_clock;
    double Ms(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }
    constexpr double kReach = 0.05, kDist = 0.1, kEdgeOn = 2e-3;   // units a row reaches past its edges, units t may differ, the sine under which a ray lies along a plane (a double says nothing about a float there)
    double g_corner = 0.014;   // how far a corner stored as floats stands off: half a step of the place's largest coordinate, on three axes (0.0135 at 262,144 units out)
    struct D3 { double x, y, z; }; D3 operator-(D3 a, D3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; } D3 operator+(D3 a, D3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; } double Dot(D3 a, D3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; } D3 X(D3 a, D3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; } double Len(D3 a) { return std::sqrt(Dot(a, a)); }
    struct Far { D3 a, e1, e2, n; double nl, h1, h2, h3; int layer; D3 lo, hi; };   // h: the heights over the edges a-c, a-b, b-c
    std::vector<Far> FromFile(const RayCheck::SolidPlace& p) {
        std::vector<Far> o; const auto add = [&](D3 a, D3 b, D3 c, int layer) { Far f{ a, b - a, c - a, {}, 0, 0, 0, 0, layer, {}, {} }; f.n = X(f.e1, f.e2); f.nl = Len(f.n); f.h1 = f.nl / std::max(1e-9, Len(f.e2)); f.h2 = f.nl / std::max(1e-9, Len(f.e1)); f.h3 = f.nl / std::max(1e-9, Len(c - b));
            f.lo = { std::min({ a.x, b.x, c.x }), std::min({ a.y, b.y, c.y }), std::min({ a.z, b.z, c.z }) }; f.hi = { std::max({ a.x, b.x, c.x }), std::max({ a.y, b.y, c.y }), std::max({ a.z, b.z, c.z }) }; o.push_back(f); };
        const mfoenv::Env& e = p.file; const bool stops[64] = { false, true, true, false, false, false, false, false, false, true, true, false, false, true, false, false, false, true };
        for (std::uint32_t i = 0; i < e.solidInstanceCount(); ++i) { const auto& in = e.solidInstance(i); const auto& m = e.solidModel(in.model); float r[9]; mfoenv::solidMatrix(in.rot, r); const auto* v = e.solidVerts(m); const auto* t = e.solidTris(m);
            const auto at = [&](std::uint32_t k) { const double x = v[k].x * static_cast<double>(in.scale), y = v[k].y * static_cast<double>(in.scale), z = v[k].z * static_cast<double>(in.scale); return D3{ in.pos[0] + r[0] * x + r[1] * y + r[2] * z, in.pos[1] + r[3] * x + r[4] * y + r[5] * z, in.pos[2] + r[6] * x + r[7] * y + r[8] * z }; };
            for (std::uint32_t k = 0; k < m.triCount; ++k) if (stops[t[k].layer]) add(at(t[k].v[0]), at(t[k].v[1]), at(t[k].v[2]), t[k].layer); }
        for (std::size_t c = 0; c < p.land.size() && !p.parentLand; ++c) for (int q = 0; q < 1024; ++q) { const int x = q % 32, y = q / 32; const auto& L = p.land[c]; const int quarter = (x > 15) + 2 * (y > 15); if (L.quadHide & (1 << quarter)) continue;
            const auto at = [&](int i, int j) { return D3{ (L.gridX * 32.0 + i) * 128.0, (L.gridY * 32.0 + j) * 128.0, static_cast<double>(L.h[static_cast<std::size_t>(33 * j + i)]) }; }; add(at(x, y), at(x + 1, y), at(x + 1, y + 1), 13); add(at(x, y), at(x + 1, y + 1), at(x, y + 1), 13); }
        return o; }
    struct Between { double loose = 1.0, tight = 1.0; std::uint64_t layers = 0; bool any = false, sure = false; };
    Between FileRay(const std::vector<Far>& all, Vec3 fa, Vec3 fb) {
        const D3 a{ fa.x, fa.y, fa.z }, b{ fb.x, fb.y, fb.z }, d = b - a; const double len = Len(d), slack = kDist / std::max(len, 1e-9); Between w; std::vector<std::pair<double, int>> met;
        const double x0 = std::min(a.x, b.x) - 1, x1 = std::max(a.x, b.x) + 1, y0 = std::min(a.y, b.y) - 1, y1 = std::max(a.y, b.y) + 1, z0 = std::min(a.z, b.z) - 1, z1 = std::max(a.z, b.z) + 1;
        for (const Far& f : all) { if (f.lo.x > x1 || f.hi.x < x0 || f.lo.y > y1 || f.hi.y < y0 || f.lo.z > z1 || f.hi.z < z0) continue; const double down = Dot(d, f.n), off = Dot(a - f.a, f.n);
            if (!(f.nl > 1e-9) || std::fabs(down) <= kEdgeOn * len * f.nl) { if (f.nl > 1e-9 && std::fabs(off) > (0.6 + kEdgeOn * len) * f.nl) continue;   // along the plane, and near it: anywhere in its box, or not at all
                double n = 0, x = 1; const double *pa = &a.x, *pd = &d.x, *l = &f.lo.x, *h = &f.hi.x; for (int k = 0; k < 3; ++k) { const double i = 1.0 / (std::fabs(pd[k]) > 1e-12 ? pd[k] : 1e-12), t0 = (l[k] - 0.6 - pa[k]) * i, t1 = (h[k] + 0.6 - pa[k]) * i; n = std::max(n, std::min(t0, t1)); x = std::min(x, std::max(t0, t1)); } if (n <= x) { w.loose = std::min(w.loose, n); w.any = true; met.push_back({ -1.0, f.layer }); } continue; }
            const double t = -off / down; if (t < -slack || t > 1 + slack) continue; const D3 p{ a.x + t * d.x - f.a.x, a.y + t * d.y - f.a.y, a.z + t * d.z - f.a.z }; const double nn = f.nl * f.nl, u = Dot(X(p, f.e2), f.n) / nn, v = Dot(X(f.e1, p), f.n) / nn, s = 1 - u - v, out = std::max({ -u * f.h1, -v * f.h2, -s * f.h3 });   // units outside the nearest edge's line, negative inside
            const double sine = std::fabs(down) / (len * f.nl), move = 0.002 + (2 * g_corner + 0.002) / sine;   // Slack: the corners' own rounding and the products', seen along the plane
            if (out > kReach + move) continue; const double off3 = (g_corner * f.nl + 3e-7 * Len(a - f.a) * Len(f.e1) * Len(f.e2)) / std::fabs(down); /* t's own rounding, as a share of the way: the corners', and the products' (a sliver 0.004 u high and 20 u long puts it 0.2 u off) */ w.any = true;
            const D3 hit = f.a + p; const bool box = hit.x > f.lo.x - 0.4 && hit.x < f.hi.x + 0.4 && hit.y > f.lo.y - 0.4 && hit.y < f.hi.y + 0.4 && hit.z > f.lo.z - 0.4 && hit.z < f.hi.z + 0.4;   // a needle's tip reaches no further than its box (kSolidPad)
            w.loose = std::min(w.loose, std::max(t - off3, 0.0)); met.push_back({ t - off3, f.layer }); if (out < kReach - move && box && t > 1e-4 + slack && t < 1 - 1e-4 - slack) { w.sure = true; w.tight = std::min(w.tight, t + off3); } }
        for (const auto& [t, l] : met) if (t <= w.tight + slack) w.layers |= std::uint64_t{ 1 } << l;
        return w; }
    struct Ray { Vec3 a, b; float margin; bool seam = false; };   // margin: what the caller asks CastRay for. The shapes know none (MFO-B1228)
    // The verdict the bare triangle test gives: what the tolerance at the edges adds is the difference
    bool Bare(const Env::Solids& s, Vec3 a, Vec3 b) { const Env::q::SolidRay q = Env::q::SolidRayOf(a, b); for (const Env::SolidRow& w : s.rows) { float t, lo[3], hi[3], tn, tf; if (!Env::q::SegTri(a, b, w.a, w.b, w.c, t)) continue; Env::q::SolidBox(w, lo, hi); if (Env::q::Slab(q, lo, hi, 1.0f, tn, tf) && t >= tn && t <= tf) return true; } return false; }
    bool Seam(const Env::Solids& s, Vec3 a, Vec3 b) { const D3 d{ b.x - a.x, b.y - a.y, b.z - a.z }; const D3 any = std::fabs(d.z) < 0.9 * Len(d) ? D3{ 0, 0, 1 } : D3{ 1, 0, 0 }; D3 u = X(d, any), v = X(d, u); const double lu = Len(u), lv = Len(v);
        for (int i = 0; i < 8; ++i) { const double w = 0.7853981633974483 * i, cu = 0.15 * std::cos(w) / lu, cv = 0.15 * std::sin(w) / lv; const auto by = [&](Vec3 p) { return Vec3{ static_cast<float>(p.x + cu * u.x + cv * v.x), static_cast<float>(p.y + cu * u.y + cv * v.y), static_cast<float>(p.z + cu * u.z + cv * v.z) }; }; if (!Bare(s, by(a), by(b))) return false; } return true; }
    constexpr double kStoreyOpen = 0.06, kWayShut = 0.1;   // over all places given, for a single one has its stairs without a collision and its hatches (the library of 126, 2026-12-30: 1.4 % and 4 %): the share of storeys that may be open and of doorways that may be blocked
    // Places left out of the storeys for a reason in the game's own data, looked at by hand
    constexpr const char* kKnown[][2] = { { "LoreRim.interior_large_multilevel.i_Skyrim-0466CB", "its navmesh crosses empty air" } };
    template <class F> void Par(int threads, std::size_t n, F&& f) { std::vector<std::thread> t; for (int k = 0; k < threads; ++k) t.emplace_back([&, k] { for (std::size_t i = static_cast<std::size_t>(k); i < n; i += static_cast<std::size_t>(threads)) f(i, k); }); for (auto& x : t) x.join(); }
    int Levels(const Env::Solids& s) { std::vector<int> l(s.nodes.size(), 1); int most = 0; for (std::size_t i = 0; i < s.nodes.size(); ++i) { most = std::max(most, l[i]); if (!s.nodes[i].count) l[s.nodes[i].at] = l[s.nodes[i].at + 1] = l[i] + 1; } return most; }
    int g_bad = 0; void Gate(bool ok, const char* what) { if (!ok) { ++g_bad; std::printf("  FAIL %s\n", what); } }
}

int main(int argc, char** argv) {
    int n = 10000, threads = 6; bool cost = false; std::string census; std::vector<std::string> places; for (int i = 1; i < argc; ++i) { const std::string a = argv[i]; if (a == "--rays" && i + 1 < argc) n = std::atoi(argv[++i]); else if (a == "--threads" && i + 1 < argc) threads = std::atoi(argv[++i]); else if (a == "--cost") cost = true; else if (a == "--census" && i + 1 < argc) census = argv[++i]; else places.push_back(a); }
    if (places.empty()) { std::fprintf(stderr, "usage: solidcheck [--rays N] [--threads N] [--cost] [--census log] <place.mfoenv>...\n"); return 2; }
    long total = 0, hits = 0, treeBad = 0, fileBad = 0, grazing = 0, layerBad = 0, floors = 0, floorOpen = 0, ways = 0, wayShut = 0, wayFile = 0, more = 0, moreSeam = 0, looks = 0;
    for (const std::string& path : places) {
        const std::string name = path.substr(path.rfind('/') + 1); RayCheck::SolidPlace p; std::string err; Sim::g_sightT.solids = true; if (!p.Load(path, err)) { std::printf("%s: %s\n", name.c_str(), err.c_str()); Gate(false, "the place loads"); continue; }
        const auto t0 = Clock::now(); Env::Solids s; const bool built = Env::BuildSolids(s, p.Scene()); const double ms = Ms(t0); { float most = 1; for (const Env::SolidRow& r : s.rows) for (const Vec3* q : { &r.a, &r.b, &r.c }) most = std::max({ most, std::fabs(q->x), std::fabs(q->y), std::fabs(q->z) }); g_corner = 0.5 * std::sqrt(3.0) * static_cast<double>(std::nextafter(most, 1e30f) - most); }
        const std::vector<Far> far = FromFile(p); std::printf("%s: rows %zu (terrain cells %zu%s, hidden quarters %d) nodes %zu in %d levels, %.1f MB, built in %.0f ms\n", name.c_str(), s.rows.size(), p.land.size(), p.parentLand ? ", its parent's: left out" : "", p.hiddenQuarters, s.nodes.size(), Levels(s), static_cast<double>(s.rows.size() * sizeof(Env::SolidRow) + s.nodes.size() * sizeof(Env::SolidNode)) / 1e6, ms);
        Gate(built && s.rows.size() == far.size(), "BuildSolids keeps the file's triangles that stop a look, no more and no fewer");
        const auto E = Sim::LoadEnv(path, &err); if (!E) { std::printf("  its mesh: %s\n", err.c_str()); Gate(false, "its mesh loads"); continue; } if (const char* skip = Sim::EnvUnusable(*E)) std::printf("  its mesh: %s (the simulator does not draw it; its shapes are checked)\n", skip);
        Gate(E->solids.nodes.size() == s.nodes.size() && E->solids.rows.size() == s.rows.size() && std::memcmp(E->solids.nodes.data(), s.nodes.data(), s.nodes.size() * sizeof(Env::SolidNode)) == 0 && std::memcmp(E->solids.rows.data(), s.rows.data(), s.rows.size() * sizeof(Env::SolidRow)) == 0, "the simulator's loader builds the same tree");
        std::printf("  floor under %.1f %% of the dry mesh%s%s\n", static_cast<double>(100.0f * E->floorShare), E->solidsWhy.empty() ? "" : " | the simulator refuses it: ", E->solidsWhy.c_str()); Gate(E->solidsWhy.empty(), "the simulator plays the place with its shapes");
        std::vector<Env::Door> open = E->doors0; for (Env::Door& d : open) d.state = Env::DoorState::Open; Env::View v = E->View(open, 0); v.solids = &s; const char* why = Env::Invalid(v); if (why) std::printf("  %s\n", why); Gate(!why, "Env::Invalid accepts the place"); if (!built || why || s.rows.empty()) { Gate(false, "the place has rows"); continue; }
        const Env::ViewK k = Env::KernelViewOf(v); Env::SightTuning on; on.solids = true; std::mt19937 rng(1230); const auto U = [&] { return static_cast<float>(rng() >> 8) * (1.0f / 16777216.0f); };
        const auto spot = [&] { const Env::Tri& T = v.tris[rng() % v.tris.size()]; float a = U(), b = U(); if (a + b > 1) { a = 1 - a; b = 1 - b; } const Vec3 &x = v.verts[T.v[0]], &y = v.verts[T.v[1]], &z = v.verts[T.v[2]]; return Vec3{ x.x + a * (y.x - x.x) + b * (z.x - x.x), x.y + a * (y.y - x.y) + b * (z.y - x.y), x.z + a * (y.z - x.z) + b * (z.z - x.z) }; };
        const auto dist = [](Vec3 a, Vec3 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); };
        // 1. the rays
        std::vector<Ray> rays; const Env::SolidNode& root = s.nodes[0];
        for (int i = 0; i < n; ++i) { Ray r; if (i % 5 == 4) { const auto any = [&] { return Vec3{ root.lo[0] + U() * (root.hi[0] - root.lo[0]), root.lo[1] + U() * (root.hi[1] - root.lo[1]), root.lo[2] + U() * (root.hi[2] - root.lo[2]) }; }; r = { any(), any(), 0.0f }; }
            else { const float reach = i % 5 < 2 ? 3000.0f : 700.0f; r.a = spot(); r.b = spot(); for (int t = 0; t < 40 && dist(r.a, r.b) > reach; ++t) r.b = spot(); r.a.z += 108.0f; r.b.z += i % 3 == 0 ? 16.0f : i % 3 == 1 ? 66.0f : 108.0f; r.margin = i % 2 ? 48.0f : 0.0f; } rays.push_back(r); }
        for (int i = 0; i < n / 4; ++i) {   // at an edge's own line or, one in eight, a corner: from anywhere within 400 units of it, and as far again behind it
            const Env::SolidRow& w = s.rows[rng() % s.rows.size()]; const Vec3* c[4] = { &w.a, &w.b, &w.c, &w.a }; const std::size_t e = rng() % 3; const float f = i % 8 == 0 ? 0.0f : U(); const Vec3 at{ c[e]->x + f * (c[e + 1]->x - c[e]->x), c[e]->y + f * (c[e + 1]->y - c[e]->y), c[e]->z + f * (c[e + 1]->z - c[e]->z) }, off{ (U() - 0.5f) * 800.0f, (U() - 0.5f) * 800.0f, (U() - 0.5f) * 800.0f };
            rays.push_back({ { at.x + off.x, at.y + off.y, at.z + off.z }, { at.x - off.x, at.y - off.y, at.z - off.z }, 0.0f, true }); }
        struct Sum { long hits = 0, tree = 0, file = 0, graze = 0, layer = 0, seams = 0, held = 0, more = 0, moreSeam = 0, fewer = 0; std::string first; }; std::vector<Sum> sums(static_cast<std::size_t>(threads));
        Par(threads, rays.size(), [&](std::size_t i, int th) { Sum& u = sums[static_cast<std::size_t>(th)]; const Ray& r = rays[i]; Env::SolidStack st; Env::SolidHit h, w; const auto all = [&](Env::SolidHit& o) { o = {}; const Env::q::SolidRay q = Env::q::SolidRayOf(r.a, r.b); for (std::size_t j = 0; j < s.rows.size(); ++j) { float t; if (Env::q::HitsRow(q, s.rows[j], t) && (o.row < 0 || t < o.t)) { o.t = t; o.row = static_cast<std::int32_t>(j); } } return o.row >= 0; };
            const bool got = Env::NearestSolid(s, r.a, r.b, st, h), want = all(w); bool bad = got != want || h.row != w.row || std::memcmp(&h.t, &w.t, 4) != 0 || Env::AnySolid(s, r.a, r.b, st) != want || st.full;
            { Env::WallCross room[4]; Env::ScratchK sk; sk.cross = MFO::Kern::SpanVec<Env::WallCross>(room, 4); Env::Sight o; const float m = r.margin; const bool good = Env::q::TryCastRay(k, r.a, r.b, sk, o, on, m); static thread_local Env::Scratch hs; hs.solidDeep = false; const Env::Sight x = Env::CastRay(v, r.a, r.b, hs, on, m); bad = bad || !good || hs.solidDeep || o.clear != x.clear || o.by != x.by || std::memcmp(&o.t, &x.t, 4) != 0 || x.clear == want || (want && x.t != w.t) || (want && (x.by == Env::Blocker::Terrain) != (Env::SolidInstanceOf(s.rows[static_cast<std::size_t>(w.row)]) == Env::kSolidLand)); }
            u.hits += want; u.tree += bad;
            const Env::SolidHit& z = h; const bool whole = got; const Between f = FileRay(far, r.a, r.b); const double slack = kDist / std::max(1e-3f, dist(r.a, r.b)); u.graze += f.any != f.sure || f.tight - f.loose > 4 * slack;
            const bool out = whole ? !f.any || z.t < f.loose - slack || z.t > f.tight + slack : f.sure; const bool layer = whole && !out && !((f.layers >> Env::SolidLayerOf(s.rows[static_cast<std::size_t>(z.row)])) & 1); u.file += out; u.layer += layer; u.seams += r.seam; u.held += r.seam && f.sure;
            if (!r.seam) { const bool bare = Bare(s, r.a, r.b); u.fewer += bare && !got; if (got && !bare) { ++u.more; u.moreSeam += Seam(s, r.a, r.b); } }
            if ((bad || out || layer) && u.first.empty()) { char b[240]; std::snprintf(b, sizeof b, "ray %zu (%.1f %.1f %.1f) to (%.1f %.1f %.1f): tree row %d t %.6f, all rows %d %.6f, file %.6f to %.6f%s", i, r.a.x, r.a.y, r.a.z, r.b.x, r.b.y, r.b.z, h.row, h.t, w.row, w.t, f.loose, f.tight, f.sure ? " (must be stopped)" : ""); u.first = b; } });
        Sum u; for (const Sum& x : sums) { u.hits += x.hits; u.tree += x.tree; u.file += x.file; u.graze += x.graze; u.layer += x.layer; u.seams += x.seams; u.held += x.held; u.more += x.more; u.moreSeam += x.moreSeam; u.fewer += x.fewer; if (u.first.empty()) u.first = x.first; }
        std::printf("  rays %zu blocked %ld | tree against all rows: %ld differ | against the file: %ld outside, %ld another layer (grazing %ld) | seams %ld, held %ld | edges: %ld more stopped, %ld of them at a seam\n", rays.size(), u.hits, u.tree, u.file, u.layer, u.graze, u.seams, u.held, u.more, u.moreSeam); Gate(u.fewer == 0, "the tolerance only adds hits"); Gate(u.held * 4 > u.seams, "a quarter of the seam rays and more must be stopped by the file"); more += u.more; moreSeam += u.moreSeam; looks += static_cast<long>(rays.size()) - u.seams; if (!u.first.empty()) std::printf("  first: %s\n", u.first.c_str());
        Gate(u.tree == 0, "the tree gives what a loop over all rows gives"); Gate(u.file == 0 && u.layer == 0, "the kernel gives what the file's triangles give"); total += static_cast<long>(rays.size()); hits += u.hits; treeBad += u.tree; fileBad += u.file; layerBad += u.layer; grazing += u.graze;
        // 2. storeys and doorways
        { Env::Scratch sc; long fl = 0, fo = 0, wy = 0, ws = 0, wf = 0; std::set<std::size_t> openAt; if (E->interior) for (int i = 0; i < 4000; ++i) { const Vec3 q = spot(); for (std::size_t t = 0; t < v.tris.size(); ++t) { const Vec3 at{ q.x, q.y, 0 }; if (Env::OutsideBy(v, static_cast<std::int32_t>(t), q.x, q.y) > 0.0f) continue; const float z = Env::HeightAt(v, static_cast<std::int32_t>(t), at.x, at.y); if (z - q.z < 150.0f || z - q.z > 600.0f) continue; ++fl; if (Env::CastRay(v, { q.x, q.y, q.z + 60.0f }, { q.x, q.y, z + 60.0f }, sc, on, 0.0f).clear) { ++fo; openAt.insert(t); } break; } }
          // each plain door once, its opening asked over the middle of its box: as the loader has the box, and as the file's REFS row has it (MFO-B1213: a turned door beside its doorway)
          std::set<std::uint32_t> seen; for (const Env::Door& d : open) { if (!d.leaf || !seen.insert(d.id).second) continue; const float ex = d.bx - d.ax, ey = d.by - d.ay, l = std::sqrt(ex * ex + ey * ey); if (l < 40.0f) continue; const float nx = -ey / l * 60.0f, ny = ex / l * 60.0f, z = d.z0 + 0.45f * (d.z1 - d.z0);
              const auto shut = [&](float mx, float my) { return !Env::CastRay(v, { mx - nx, my - ny, z }, { mx + nx, my + ny, z }, sc, on, 0.0f).clear; }; ++wy; ws += shut(0.5f * (d.ax + d.bx), 0.5f * (d.ay + d.by));
              for (std::uint32_t i = 0; i < p.file.refCount(); ++i) { const mfoenv::Ref& ref = p.file.ref(i); if (ref.id == d.id) { wf += shut(0.5f * (ref.boundsMin[0] + ref.boundsMax[0]), 0.5f * (ref.boundsMin[1] + ref.boundsMax[1])); break; } } }
          const char* known = nullptr; for (const auto& q : kKnown) if (name.starts_with(q[0])) known = q[1];
          std::printf("  storeys %ld, looks through the floor between %ld (%zu triangles)%s%s | doorways %ld, blocked %ld (%ld where the file has the box)\n", fl, fo, openAt.size(), known ? ", not counted: " : "", known ? known : "", wy, ws, wf); if (!known) { floors += fl; floorOpen += fo; } ways += wy; wayShut += ws; wayFile += wf; }
        // 3. what a ray costs, one thread, the same rays
        if (cost) { Env::Scratch sc; Env::SightTuning off; double best[3] = { 1e30, 1e30, 1e30 }; volatile long keep = 0; for (int rep = 0; rep < 5; ++rep) for (int w = 0; w < 3; ++w) { const auto c0 = Clock::now(); long c = 0; Env::SolidStack st; for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i) { if (i % 5 == 4) continue; const Ray& r = rays[i]; c += w == 2 ? !Env::AnySolid(s, r.a, r.b, st) : Env::CastRay(v, r.a, r.b, sc, w ? on : off, r.margin).clear; } keep = keep + c; best[w] = std::min(best[w], Ms(c0) * 1e6 / (0.8 * n)); }
            std::printf("  ns a ray, one thread: mesh %.0f, shapes nearest %.0f, shapes any %.0f\n", best[0], best[1], best[2]); }
        // 4. the game's own rays
        if (!census.empty() && path == places[0]) { std::ifstream f(census); std::string l; long c[3][2][2] = {}, near = 0, same = 0, layer = 0; std::map<std::string, int> missed, extra;
            while (std::getline(f, l)) { const std::size_t at = l.find("] i="); Vec3 a, b; if (at == std::string::npos || l.find("[census]") == std::string::npos || std::sscanf(l.c_str() + l.find(" from="), " from=%f,%f,%f to=%f,%f,%f", &a.x, &a.y, &a.z, &b.x, &b.y, &b.z) != 6) continue;
                for (int h = 0; h < 3; ++h) { const std::string tag = " h" + std::to_string(h) + "["; const std::size_t q = l.find(tag); if (q == std::string::npos) continue; const std::string cell = l.substr(q + tag.size(), l.find(']', q) - q - tag.size()); const bool game = cell[0] == 'L'; int gl = 0; float gt = 1; char ref[16] = "", base[16] = ""; if (game) std::sscanf(cell.c_str(), "L%d@%f ref=%8s base=%8s", &gl, &gt, ref, base);
                    const float up[3] = { 16.0f, 42.0f, 78.0f }; Env::SolidStack st; Env::SolidHit z; const Vec3 eye{ a.x, a.y, a.z + 108.0f }, to{ b.x, b.y, b.z + up[h] }; const bool ours = Env::NearestSolid(s, eye, to, st, z); ++c[h][game][ours]; const float len = dist(eye, to);
                    if (game && ours) { ++same; near += std::fabs(z.t - gt) * len <= 0.01f * len + 10.0f; layer += static_cast<int>(Env::SolidLayerOf(s.rows[static_cast<std::size_t>(z.row)])) == gl; }
                    else if (game) ++missed["L" + std::to_string(gl) + " base " + base]; else if (ours) { const std::uint32_t in = Env::SolidInstanceOf(s.rows[static_cast<std::size_t>(z.row)]); char m[200]; if (in == Env::kSolidLand) std::snprintf(m, sizeof m, "terrain"); else std::snprintf(m, sizeof m, "L%u base %08X %s", Env::SolidLayerOf(s.rows[static_cast<std::size_t>(z.row)]), p.file.solidInstance(in).baseId, p.file.solidStr(p.file.solidModel(p.file.solidInstance(in).model).modelOff)); ++extra[m]; } } }
            long agree = 0, all = 0; for (int h = 0; h < 3; ++h) { std::printf("  census height %d: both clear %ld, both blocked %ld, only the game %ld, only the shapes %ld\n", h, c[h][0][0], c[h][1][1], c[h][1][0], c[h][0][1]); agree += c[h][0][0] + c[h][1][1]; all += c[h][0][0] + c[h][1][1] + c[h][1][0] + c[h][0][1]; }
            std::printf("  census: %ld of %ld agree (%.1f %%); of %ld both blocked, %ld at the same place, %ld the same layer\n", agree, all, 100.0 * static_cast<double>(agree) / static_cast<double>(std::max(1L, all)), same, near, layer);
            for (const auto* m : { &missed, &extra }) { std::vector<std::pair<int, std::string>> o; for (const auto& [x, y] : *m) o.push_back({ y, x }); std::sort(o.rbegin(), o.rend()); std::printf("  %s:", m == &missed ? "only the game" : "only the shapes"); for (std::size_t i = 0; i < std::min<std::size_t>(12, o.size()); ++i) std::printf(" %s x%d;", o[i].second.c_str(), o[i].first); std::printf("\n"); } }
        std::fflush(stdout);
    }
    Gate(static_cast<double>(floorOpen) <= kStoreyOpen * static_cast<double>(floors), "floors stop a look"); Gate(static_cast<double>(wayShut) <= kWayShut * static_cast<double>(ways) + 1.0 && wayShut <= wayFile, "doorways let one by, and no fewer than where the file has the doors");
    std::printf("total: rays %ld blocked %ld | tree %ld | file %ld, layer %ld, grazing %ld | the edges stop %ld of %ld looks more, %ld at a seam | storeys %ld open %ld | doorways %ld blocked %ld (%ld where the file has them) | %d gate(s) failed\n", total, hits, treeBad, fileBad, layerBad, grazing, more, looks, moreSeam, floors, floorOpen, ways, wayShut, wayFile, g_bad); return g_bad ? 1 : 0;
}
