// tools/gpu/dllequiv/EnvProbe.inc -- GPU slice G5a's part of fuzz.cpp (included once, inside its anonymous namespace, after Ri / U01 / H / HV / HF).
// A random small mesh (one or two stacked floors, jittered corners, holes, both windings, drops and their ledges, portals, a degenerate triangle,
// body-size and water flags, doors with and without a leaf), the DLL's own builders over it, and every query of iaus/EnvQuery.h with random points
// (on the mesh, off it, NaN and huge where a caller could pass one), walkers, tunings and avoid lists. Every answer goes into the hash: base vs new.
// In a G5a tree the same queries run on Env::KernelViewOf's view with lists carved at EnvCapsFor (stderr: view5a ... mismatches 0 refused 0), again
// with lists too small, where a query may only refuse or give the same answer (stderr: overflow5a ... wrong 0), and kernel/KList.h's functions
// run against the standard ones (stderr: list5a ... wrong 0).
// RC-S3 (a tree with kernel/KSolids.h): random shapes placed over the mesh, the DLL's builder over them, and rays with SightTuning::solids on Env::View, on
// ViewK and against every row in turn (stderr: solids ... wrong 0, and a hash that both compilers must share). Drawn apart: the base tree's stream does not shift.
struct EnvCounts { long cases = 0, invalid = 0, rays = 0, blocked = 0, paths = 0, found = 0, walks = 0, stopped = 0, drops = 0, crossings = 0,
                   viewed = 0, mismatch = 0, refused = 0, tight = 0, tightRefused = 0, tightWrong = 0, lists = 0, listWrong = 0, solidRays = 0, solidHits = 0, solidWrong = 0; std::uint64_t solidHash = 1469598103934665603ull; } g_env;

std::uint64_t g_s5k = 0x510E527FADE682D1ull;   // the draws only a G5a tree makes: the base tree's stream must not shift
int Rk(int n) { std::swap(g_s, g_s5k); const int r = Ri(n); std::swap(g_s, g_s5k); return r; }

struct Mesh { std::vector<Env::Vec3> verts; std::vector<Env::Tri> tris; std::vector<Env::Door> doors; std::vector<Env::Wall> walls;
              std::vector<std::uint32_t> walk, weak; Env::Grid grid; Env::View view; float w = 0, h = 0; };

void RandMesh(Mesh& m, int a_least = 2, int a_more = 5, float a_jitter = 0.4f) {   // squares a side: a_least .. a_least + a_more - 1. a_jitter 0: even flat squares (equal walks)
    const int nx = a_least + Ri(a_more), ny = a_least + Ri(a_more), floors = Ri(3) == 0 ? 2 : 1; const float step = 90.0f + U01() * 200.0f;
    m.w = static_cast<float>(nx) * step; m.h = static_cast<float>(ny) * step;
    std::vector<int> cellTri;   // per floor and square, its first triangle or -1
    for (int f = 0; f < floors; ++f) {
        const std::uint32_t v0 = static_cast<std::uint32_t>(m.verts.size()); const float z0 = static_cast<float>(f) * (100.0f + U01() * 300.0f), rough = (Ri(3) == 0 ? 120.0f : 20.0f) * (a_jitter > 0.0f ? 1.0f : 0.0f);
        for (int y = 0; y <= ny; ++y) for (int x = 0; x <= nx; ++x)
            m.verts.push_back({ (static_cast<float>(x) + (U01() - 0.5f) * a_jitter) * step, (static_cast<float>(y) + (U01() - 0.5f) * a_jitter) * step, z0 + U01() * rough });
        const auto V = [&](int x, int y) { return v0 + static_cast<std::uint32_t>(y * (nx + 1) + x); };
        for (int y = 0; y < ny; ++y) for (int x = 0; x < nx; ++x) {
            if (Ri(8) == 0) { cellTri.push_back(-1); continue; }
            cellTri.push_back(static_cast<int>(m.tris.size()));
            for (int k = 0; k < 2; ++k) {
                Env::Tri t;
                if (k == 0) { t.v[0] = V(x, y); t.v[1] = V(x + 1, y); t.v[2] = V(x + 1, y + 1); } else { t.v[0] = V(x, y); t.v[1] = V(x + 1, y + 1); t.v[2] = V(x, y + 1); }
                if (Ri(12) == 0) { const std::uint32_t s = t.v[1]; t.v[1] = t.v[2]; t.v[2] = s; }   // the other winding
                t.flags = static_cast<std::uint8_t>((Ri(5) == 0 ? 1 : 0) | (Ri(5) == 0 ? 2 : 0) | (Ri(8) == 0 ? 4 : 0));
                m.tris.push_back(t);
            }
        }
    }
    if (Ri(10) == 0 && !m.tris.empty()) { Env::Tri& t = m.tris[static_cast<std::size_t>(Ri(static_cast<int>(m.tris.size())))]; t.v[2] = t.v[1]; }   // degenerate
    // neighbours over shared edges, then some of them turned into the other link kinds
    for (std::size_t a = 0; a < m.tris.size(); ++a) for (std::size_t b = a + 1; b < m.tris.size(); ++b)
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) {
            const std::uint32_t a0 = m.tris[a].v[i], a1 = m.tris[a].v[(i + 1) % 3], b0 = m.tris[b].v[j], b1 = m.tris[b].v[(j + 1) % 3];
            if (!((a0 == b0 && a1 == b1) || (a0 == b1 && a1 == b0)) || m.tris[a].nb[i] >= 0 || m.tris[b].nb[j] >= 0) continue;
            const int r = Ri(24);
            m.tris[a].nb[i] = static_cast<std::int32_t>(b); m.tris[b].nb[j] = static_cast<std::int32_t>(a);
            m.tris[a].kind[i] = r == 0 ? Env::Edge::Portal : r == 1 ? Env::Edge::Drop : Env::Edge::Walk;
            m.tris[b].kind[j] = r == 0 ? Env::Edge::Portal : r == 1 ? Env::Edge::LedgeUp : Env::Edge::Walk;
        }
    // drops from the upper floor onto the lower one, off its open edges
    if (floors == 2) for (std::size_t a = m.tris.size() / 2; a < m.tris.size(); ++a) for (int i = 0; i < 3; ++i)
        if (m.tris[a].nb[i] < 0 && Ri(3) == 0) { m.tris[a].nb[i] = Ri(static_cast<int>(m.tris.size() / 2)); m.tris[a].kind[i] = Env::Edge::Drop; }
    if (Ri(6) == 0 && !m.tris.empty()) m.tris[0].kind[Ri(3)] = Env::Edge::Border;
    for (int d = Ri(5); d > 0 && !m.tris.empty(); --d) {
        Env::Door o; o.tri = Ri(static_cast<int>(m.tris.size())); Env::Tri& t = m.tris[static_cast<std::size_t>(o.tri)]; if (t.door >= 0) continue;
        o.state = static_cast<Env::DoorState>(Ri(3)); o.id = static_cast<std::uint32_t>(1 + d); t.door = static_cast<std::int32_t>(m.doors.size());
        if (Ri(3) != 0) {   // a leaf across the triangle, from a corner to about the middle of the far edge
            const Env::Vec3& a = m.verts[t.v[0]]; const Env::Vec3& b = m.verts[t.v[1]]; const Env::Vec3& c = m.verts[t.v[2]]; const float u = 0.3f + U01() * 0.4f;
            o.leaf = true; o.ax = a.x; o.ay = a.y; o.bx = b.x + (c.x - b.x) * u; o.by = b.y + (c.y - b.y) * u; o.z0 = a.z; o.z1 = a.z + 200.0f; }
        m.doors.push_back(o);
    }
    if (m.tris.empty()) { m.verts.clear(); }
    m.view.verts = m.verts; m.view.tris = m.tris; m.view.doors = m.doors; m.view.interior = Ri(2) == 0; m.view.portalsOpen = Ri(3) == 0; m.view.stamp = Next();
    if (Ri(3) == 0) { for (Env::Tri& t : m.tris) for (int k = 0; k < 3; ++k) if (t.kind[k] == Env::Edge::Wall) t.nb[k] = -1; }
    Env::BuildGrid(m.grid, m.view.verts, m.view.tris); m.view.grid = &m.grid;
    Env::BuildWalls(m.walls, m.view); Env::IndexWalls(m.grid, m.walls); m.view.walls = m.walls;
    if (Ri(4) != 0) { Env::LabelComponents(m.view.tris, m.walk, m.weak); m.view.walk = m.walk; m.view.weak = m.weak; }
}
Env::Vec3 RandPoint(const Mesh& m, bool a_wild) {
    if (a_wild) switch (Ri(60)) { case 0: return { std::numeric_limits<float>::quiet_NaN(), 10.0f, 10.0f }; case 1: return { 1.0e30f, -1.0e12f, 0.0f }; case 2: return { -5.0e9f, 5.0f, 5.0f };
                                  case 3: return { std::numeric_limits<float>::infinity(), 0.0f, 0.0f }; default: break; }
    if (Ri(6) == 0 && !m.verts.empty()) return m.verts[static_cast<std::size_t>(Ri(static_cast<int>(m.verts.size())))];   // exactly on a corner
    return { (U01() * 1.3f - 0.15f) * m.w, (U01() * 1.3f - 0.15f) * m.h, U01() * 450.0f - 20.0f };
}
Env::Walker RandWalker() { Env::Walker w; w.radius = Ri(4) == 0 ? 0.0f : 20.0f + U01() * 60.0f; w.opensDoors = Ri(3) != 0; w.unlocks = Ri(3) == 0; w.large = Ri(4) == 0; w.drops = Ri(2) == 0; w.maxDrop = Ri(3) == 0 ? 60.0f : 600.0f; return w; }

using Rec = std::vector<std::uint32_t>;
void Put(Rec& o, float v) { std::uint32_t u; std::memcpy(&u, &v, 4); o.push_back(u); }
void Put(Rec& o, const Env::Vec3& v) { Put(o, v.x); Put(o, v.y); Put(o, v.z); }
template <class I> requires std::is_integral_v<I> || std::is_enum_v<I>
void Put(Rec& o, I v) { o.push_back(static_cast<std::uint32_t>(v)); }
void Put(Rec& o, const Env::Walk& w) { Put(o, w.end); Put(o, w.tri); Put(o, w.reached); Put(o, w.hit); Put(o, w.hitTri); Put(o, w.hitEdge); Put(o, w.door); Put(o, w.zMiss); Put(o, w.At()); }
void Put(Rec& o, const Env::Sight& s) { Put(o, s.clear); Put(o, s.by); Put(o, s.t); }
template <class P>
void PutPath(Rec& o, bool a_found, const P& p) {
    Put(o, a_found); Put(o, static_cast<std::uint32_t>(p.pts.size()));
    for (const Env::PathPoint& c : p.pts) { Put(o, c.p); Put(o, c.tri); Put(o, c.kind); }
    Put(o, p.length); Put(o, p.reachable); Put(o, p.blockDoor); Put(o, p.blocked); Put(o, p.drops); Put(o, p.climb); Put(o, p.fall); Put(o, p.expanded);
}
void HashRec(const Rec& r) { HV(r.size()); for (const std::uint32_t u : r) HV(u); }

#if __has_include("iaus/kernel/KPath.h")
#define DLLEQ_ENV5A 1
void ListProbe() {   // kernel/KList.h against the standard algorithms, over rows whose ties are real (a key with few values, a number each)
    namespace KN = MFO::Kern;
    struct Row { int key, no; bool operator==(const Row&) const = default; };
    const auto byKey = [](const Row& a, const Row& b) { return a.key < b.key; };
    const auto total = [](const Row& a, const Row& b) { return a.key < b.key || (a.key == b.key && a.no < b.no); };
    std::vector<Row> v(static_cast<std::size_t>(Rk(60))); { int n = 0; for (Row& r : v) r = { Rk(12), n++ }; }
    ++g_env.lists; bool ok = true; const std::size_t n = v.size();
    { auto a = v, b = v; KN::Sort(a.data(), n, total); std::sort(b.begin(), b.end(), total); ok &= a == b; }
    { auto a = v, b = v; KN::StableSort(a.data(), n, byKey); std::stable_sort(b.begin(), b.end(), byKey); ok &= a == b;
      const int key = Rk(14); const auto lt = [](const Row& r, int k) { return r.key < k; };
      ok &= KN::LowerBound(a.data(), n, key, lt) == static_cast<std::size_t>(std::lower_bound(b.begin(), b.end(), key, lt) - b.begin()); }
    { auto a = v, b = v, tmp = v; const auto keep = [](const Row& r) { return r.key % 3 != 0; };
      ok &= KN::StablePartition(a.data(), n, tmp.data(), keep) == static_cast<std::size_t>(std::stable_partition(b.begin(), b.end(), keep) - b.begin()) && a == b; }
    { std::vector<Row> h, out, want = v; for (const Row& r : v) { h.push_back(r); KN::HeapPush(h.data(), h.size(), total); }
      while (!h.empty()) { KN::HeapPop(h.data(), h.size(), total); out.push_back(h.back()); h.pop_back(); }
      std::sort(want.begin(), want.end(), total); std::reverse(want.begin(), want.end()); ok &= out == want; }
    { auto a = v, b = v; KN::Reverse(a.data(), n); std::reverse(b.begin(), b.end()); ok &= a == b; }
    {   // a bounded list: refuses past its capacity, says so, keeps what it had; clear() keeps the flag, Reset() drops it
        const int cap = Rk(8), push = Rk(12); std::vector<Row> mem(8); KN::SpanVec<Row> s(mem.data(), cap); KN::CapVec<Row, 4> c;
        for (int i = 0; i < push; ++i) { s.push_back({ i, i }); c.push_back({ i, i }); }
        ok &= s.count == std::min(cap, push) && s.overflow == (push > cap) && c.count == std::min(4, push) && c.overflow == (push > 4);
        for (int i = 0; i < s.count; ++i) ok &= s[static_cast<std::size_t>(i)].no == i;
        const bool was = s.overflow; const int had = s.count; ok &= KN::Resize(s, static_cast<std::size_t>(cap) + 1) == false && s.overflow && s.count == had;
        s.overflow = was; s.clear(); ok &= s.empty() && s.overflow == was; s.Reset(); ok &= !s.overflow;
        ok &= KN::Assign(s, static_cast<std::size_t>(cap), Row{ 7, 7 }) && s.count == cap && (cap == 0 || s.back() == Row{ 7, 7 });
        c.clear(); ok &= c.empty() && c.overflow == (push > 4);
        KN::Carver m{}; (void)m.Take<char>(3); (void)m.Take<float>(cap); ok &= m.used == 4 + 4 * static_cast<std::size_t>(cap) && !m.overflow;
        alignas(16) unsigned char block[64]; KN::Carver k{ block, m.used }; (void)k.Take<char>(3); auto f = k.Take<float>(cap); ok &= !k.overflow && f.cap == cap;
        ok &= k.Take<float>(1).cap == 0 && k.overflow;
    }
    if (!ok) ++g_env.listWrong;
}
#if __has_include("iaus/kernel/KSolids.h")
#define DLLEQ_SOLIDS 1
std::uint64_t g_sSolid = 0x1F83D9ABFB41BD6Bull;   // its own draws
void SolidCase(const Env::View& v, float w, float h) {
    std::swap(g_s, g_sSolid); struct Back { ~Back() { std::swap(g_s, g_sSolid); } } back;
    std::vector<Env::Vec3> verts; std::vector<Env::SolidTri> tris; const int n = 1 + Ri(40);
    for (int i = 0; i < n; ++i) { Env::SolidTri t; const bool flat = Ri(3) == 0; const float z = U01() * 200.0f; for (std::uint32_t k = 0; k < 3; ++k) { t.v[k] = static_cast<std::uint32_t>(verts.size()); verts.push_back({ (U01() - 0.5f) * 300.0f, (U01() - 0.5f) * 300.0f, flat ? z : U01() * 200.0f }); } t.layer = Ri(3) ? 1u : static_cast<std::uint32_t>(Ri(64)); tris.push_back(t); }
    if (Ri(6) == 0) tris[0].v[2] = tris[0].v[1];   // degenerate
    const Env::SolidShape shape{ verts, tris }; std::vector<Env::SolidPlaced> placed(static_cast<std::size_t>(1 + Ri(6)));
    for (Env::SolidPlaced& p : placed) { p.pos = { U01() * w, U01() * h, U01() * 200.0f }; if (Ri(3)) p.rot = { (U01() - 0.5f) * 6.0f, (U01() - 0.5f) * 6.0f, (U01() - 0.5f) * 6.0f }; p.scale = Ri(2) ? 1.0f : 0.3f + U01() * 2.0f; }
    std::vector<float> land; Env::SolidLandCell cell; if (Ri(3) == 0) { for (int i = 0; i < 33 * 33; ++i) land.push_back(U01() * 60.0f - 30.0f); cell.h = land; cell.quadHide = static_cast<std::uint8_t>(Ri(16)); cell.parentLand = Ri(5) == 0; }
    Env::Solids s; const bool built = Env::BuildSolids(s, { { &shape, 1 }, placed, { &cell, land.empty() ? 0u : 1u } }); Env::View o = v; o.solids = &s; if (!built || Env::Invalid(o)) { ++g_env.solidWrong; return; }
    const auto word = [](std::uint32_t x) { g_env.solidHash = (g_env.solidHash ^ x) * 1099511628211ull; }; for (const Env::SolidRow& r : s.rows) { word(K::Bits(r.a.x)); word(K::Bits(r.b.y)); word(K::Bits(r.c.z)); word(r.what); } for (const Env::SolidNode& r : s.nodes) { word(r.at); word(r.count); word(K::Bits(r.lo[0])); word(K::Bits(r.hi[2])); }
    static Env::Scratch scratch; const Env::ViewK k = Env::KernelViewOf(o); Env::SightTuning t; t.solids = true;
    for (int i = 0; i < 12; ++i) {
        const auto pt = [&] { return Env::Vec3{ U01() * w * 1.4f - 0.2f * w, U01() * h * 1.4f - 0.2f * h, U01() * 400.0f - 60.0f }; }; Env::Vec3 a = pt(), b = pt(); if (Ri(9) == 0) b.z = a.z; if (Ri(9) == 0) b.x = a.x; if (Ri(60) == 0) a = verts[0]; if (Ri(60) == 0) b.y = std::numeric_limits<float>::quiet_NaN(); const float margin = Ri(2) ? 48.0f : 0.0f;
        scratch.solidDeep = false; const Env::Sight x = Env::CastRay(o, a, b, scratch, t, margin); static std::vector<Env::WallCross> room; room.resize(static_cast<std::size_t>(k.crossCap) + 1); Env::ScratchK sk; sk.cross = MFO::Kern::SpanVec<Env::WallCross>(room.data(), k.crossCap); Env::Sight y; const bool good = Env::q::TryCastRay(k, a, b, sk, y, t, margin);
        ++g_env.solidRays; g_env.solidHits += !x.clear; word(static_cast<std::uint32_t>(x.by)); word(K::Bits(x.t));
        if (!good || scratch.solidDeep || x.clear != y.clear || x.by != y.by || K::Bits(x.t) != K::Bits(y.t)) ++g_env.solidWrong;
        Env::SightTuning any = t; any.anyHit = true; const Env::Sight x1 = Env::CastRay(o, a, b, scratch, any, margin); Env::Sight y1; if (!Env::q::TryCastRay(k, a, b, sk, y1, any, margin) || x1.clear != x.clear || y1.clear != x.clear || y1.by != x1.by || K::Bits(y1.t) != K::Bits(x1.t)) ++g_env.solidWrong;   // the first hit found: the same verdict
        // every row in turn
        const float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z; if (!K::IsFinite(K::Sqrt(dx * dx + dy * dy + dz * dz))) continue;
        Env::SolidHit h1, h2; const Env::q::SolidRay r = Env::q::SolidRayOf(a, b); for (std::size_t j = 0; j < s.rows.size(); ++j) { float at; if (Env::q::HitsRow(r, s.rows[j], at) && (h2.row < 0 || at < h2.t)) { h2.t = at; h2.row = static_cast<std::int32_t>(j); } }
        Env::SolidStack st; const bool near = Env::NearestSolid(k.solids, a, b, st, h1); if (near != (h2.row >= 0) || h1.row != h2.row || K::Bits(h1.t) != K::Bits(h2.t) || Env::AnySolid(k.solids, a, b, st) != near || st.full) ++g_env.solidWrong;
    }
}
#endif
struct Mem { std::vector<Env::Vec3> bytes; unsigned char* At() { const auto p = reinterpret_cast<std::uintptr_t>(bytes.data()); return reinterpret_cast<unsigned char*>((p + 15) / 16 * 16); } };
// caps -> scratch and path over m
void Carve(Mem& m, const Env::EnvCaps& caps, Env::ScratchK& s, Env::PathK& p) {
    MFO::Kern::Carver need{}; (void)Env::CarveScratch(need, caps); (void)Env::CarvePath(need, caps);
    m.bytes.assign(need.used / sizeof(Env::Vec3) + 4, Env::Vec3{ -7.5f, -7.5f, -7.5f });   // never zeroed memory: a read before a write shows
    MFO::Kern::Carver c{ m.At(), need.used }; s = Env::CarveScratch(c, caps); p = Env::CarvePath(c, caps);
    if (c.overflow || c.used != need.used) ++g_env.mismatch;
}
#endif

void EnvCase() {
    static Env::Scratch scratch; static Env::Path path;   // reused over the whole run, as the DLL's are
    Mesh m; RandMesh(m); const Env::View& v = m.view; ++g_env.cases;
    // the builders (they stayed on the host, but read the moved Cross2 / InTri2 / PlaneZ)
    for (const auto* l : { &m.grid.triStart, &m.grid.triItems, &m.grid.wallStart, &m.grid.wallItems, &m.walk, &m.weak }) HashRec(*l);
    { Rec r; for (const Env::Wall& w : m.walls) { Put(r, w.ax); Put(r, w.ay); Put(r, w.az); Put(r, w.bx); Put(r, w.by); Put(r, w.bz); Put(r, w.lo); Put(r, w.hi); Put(r, w.kind); } HashRec(r); }
    if (Env::Invalid(v)) { ++g_env.invalid; HV(1); return; }
    if (Ri(20) == 0) scratch.gen = 0xFFFFFFFFu;   // the generation wraps: every mark is cleared
#if defined(DLLEQ_ENV5A)
    ListProbe();
#if defined(DLLEQ_SOLIDS)
    SolidCase(v, m.w, m.h);
#endif
    const Env::ViewK vk = Env::KernelViewOf(v); const Env::EnvCaps caps = Env::EnvCapsFor(static_cast<int>(m.tris.size()), vk.crossCap);
    Mem mem, small; Env::ScratchK sk; Env::PathK pk; Carve(mem, caps, sk, pk); const Env::ViewK& kv = vk;
    const auto same = [](const Rec& a, const Rec& b) { ++g_env.viewed; if (a != b) ++g_env.mismatch; };
#endif
    const int nt = static_cast<int>(m.tris.size());
    for (int i = 0; i < 6; ++i) {   // point location and the straight walk
        const Env::Vec3 p = RandPoint(m, true), q = RandPoint(m, true); const float maxd = U01() * 900.0f; Env::Vec3 on{}; const Env::Walker who = RandWalker(); Rec r;
        const std::int32_t at = Env::TriAt(v, p), near = Env::NearestTri(v, p, maxd, on);
        Put(r, at); Put(r, near); Put(r, on); Put(r, m.grid.CellOf(p.x, p.y));
        const std::int32_t some = nt ? Ri(nt) : -1;
        if (some >= 0) { Put(r, Env::HeightAt(v, some, p.x, p.y)); Put(r, Env::OutsideBy(v, some, p.x, p.y)); Put(r, Env::Centroid(v, some)); }
        const Env::Walk w = Env::WalkLine(v, near >= 0 ? near : some, near >= 0 ? on : p, q, who); Put(r, w); ++g_env.walks; if (!w.reached) ++g_env.stopped;
        for (const Env::Door& d : m.doors) { float t = -1.0f; Put(r, Env::LeafCrossed(d, p, q, t)); Put(r, t); }
        HashRec(r);
#if defined(DLLEQ_ENV5A)
        { Env::Vec3 onK{}; Rec k; const std::int32_t atK = Env::q::TriAt(kv, p), nearK = Env::q::NearestTri(kv, p, maxd, onK);
          Put(k, atK); Put(k, nearK); Put(k, onK); Put(k, kv.grid.nx > 0 ? Env::q::CellOf(kv.grid, p.x, p.y) : -1);
          if (some >= 0) { Put(k, Env::q::HeightAt(kv, some, p.x, p.y)); Put(k, Env::q::OutsideBy(kv, some, p.x, p.y)); Put(k, Env::q::Centroid(kv, some)); }
          Put(k, Env::q::WalkLine(kv, nearK >= 0 ? nearK : some, nearK >= 0 ? onK : p, q, who));
          for (const Env::Door& d : kv.doors) { float t = -1.0f; Put(k, Env::q::LeafCrossed(d, p, q, t)); Put(k, t); }
          same(r, k); }
#endif
    }
    for (int i = 0; i < 8; ++i) {   // rays
        Env::SightTuning t; if (Ri(4) == 0) { t.gapU = U01() * 300.0f; t.gapExteriorU = U01() * 500.0f; t.wallBelow = U01() * 60.0f; t.wallH = 100.0f + U01() * 300.0f; t.terrain = Ri(3) != 0; t.walls = Ri(4) != 0; }
        Env::Vec3 a = RandPoint(m, true), b = RandPoint(m, true); const float margin = Ri(2) == 0 ? 0.0f : 48.0f; Env::Vec3 on;
        if (Ri(4) != 0) { if (Env::NearestTri(v, a, 400.0f, on) >= 0) { a = on; a.z += 120.0f; } if (Env::NearestTri(v, b, 400.0f, on) >= 0) { b = on; b.z += Ri(2) ? 60.0f : 0.0f; } }   // eye to body, along the floor
        const Env::Sight s = Env::CastRay(v, a, b, scratch, t, margin); ++g_env.rays; if (!s.clear) ++g_env.blocked; Rec r; Put(r, s);
        if (static_cast<long>(scratch.cross.size()) > g_env.crossings) g_env.crossings = static_cast<long>(scratch.cross.size());
        HashRec(r);
#if defined(DLLEQ_ENV5A)
        { Env::Sight o; if (!Env::q::TryCastRay(kv, a, b, sk, o, t, margin)) ++g_env.refused; Rec k; Put(k, o); same(r, k); }
        { Env::EnvCaps c = caps; c.cross = Rk(3); Env::ScratchK s2; Env::PathK p2; Carve(small, c, s2, p2); Env::Sight o; ++g_env.tight;   // too few crossings: refuse, or the same
          if (!Env::q::TryCastRay(kv, a, b, s2, o, t, margin)) ++g_env.tightRefused; else { Rec k; Put(k, o); if (k != r) ++g_env.tightWrong; }
          if (!Env::q::TryCastRay(kv, on, on, s2, o, t, margin)) ++g_env.tightWrong; }   // a refusal is that query's own: a ray that crosses nothing is answered after it
#endif
    }
    std::vector<float> avoid;
    for (int i = 0; i < 6 && nt; ++i) {   // routes
        Env::PathQuery q; q.from = RandPoint(m, false); q.to = RandPoint(m, false); q.who = RandWalker(); Env::Vec3 on;
        q.fromTri = Env::NearestTri(v, q.from, 600.0f, on); if (q.fromTri >= 0) q.from = on; q.toTri = Env::NearestTri(v, q.to, 600.0f, on); if (q.toTri >= 0) q.to = on;
        if (Ri(10) == 0) { q.to = q.from; q.to.x += 20.0f; q.toTri = q.fromTri; }
        if (Ri(4) == 0) { avoid.clear(); for (int k = 0; k < nt; ++k) avoid.push_back(Ri(3) == 0 ? 1.0f + U01() * 6.0f : 1.0f); if (Ri(8) == 0) avoid.pop_back(); q.avoid = avoid; }
        Env::PathTuning t; if (Ri(5) == 0) { t.maxExpand = Ri(12); t.preferredMult = 0.5f + U01(); t.cornerInset = U01(); t.doorOpenU = U01() * 900.0f; }
        const bool f = Env::FindPath(v, q, scratch, path, t); ++g_env.paths; if (f && path.reachable) ++g_env.found; g_env.drops += path.drops; Rec r; PutPath(r, f, path); HashRec(r);
#if defined(DLLEQ_ENV5A)
        Env::PathQueryK qk; qk.from = q.from; qk.to = q.to; qk.fromTri = q.fromTri; qk.toTri = q.toTri; qk.who = q.who; qk.avoid = MFO::Kern::KSpan(q.avoid.data(), static_cast<int>(q.avoid.size()));
        { bool fk = false; if (!Env::path::TryFindPath(kv, qk, sk, pk, fk, t)) ++g_env.refused; Rec k; PutPath(k, fk, pk); same(r, k); }
        { Env::EnvCaps c = caps; const int part = 1 + Rk(6); int* const l[] = { &c.tris, &c.heap, &c.corridor, &c.portals, &c.path }; int* const x = l[Rk(5)]; *x = *x / (part + 1);   // one list too small: refuse, or the same
          Env::ScratchK s2; Env::PathK p2; Carve(small, c, s2, p2); bool fk = false; ++g_env.tight;
          if (!Env::path::TryFindPath(kv, qk, s2, p2, fk, t)) ++g_env.tightRefused; else { Rec k; PutPath(k, fk, p2); if (k != r) ++g_env.tightWrong; }
          if (p2.pts.cap > 0 && qk.fromTri >= 0) { qk.to = qk.from; qk.toTri = qk.fromTri; if (!Env::path::TryFindPath(kv, qk, s2, p2, fk, t) || !fk) ++g_env.tightWrong; } }
#endif
    }
}
