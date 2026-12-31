// iaus/EnvQuery.cpp -- the derived tables, and the host's queries (contract in iaus/EnvQuery.h). GPU slice G5a: the bodies of the queries (point
// location, the straight walk, the geometry ray) are kernel/KEnvQuery.h, one text; each query below is one call of it with the host's own types.
// Standard headers only: tools/iaus_sim/run.sh and tools/iaus_harness build this file with the host compiler.
// NOT CALLED BY THE DLL YET (sim v4 batch W).
#include "iaus/EnvQuery.h"
#include "iaus/kernel/KEnvQuery.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numeric>

namespace MFO::Iaus::Env {

    namespace {

        using q::Cross2;
        using q::Area2;
        using q::InTri2;
        using q::PlaneZ;

        struct CellRange { int x0, y0, x1, y1; };
        [[nodiscard]] CellRange Cells(const Grid& g, float minX, float minY, float maxX, float maxY) {
            CellRange r;
            r.x0 = std::clamp(static_cast<int>(std::floor((minX - g.x0) / g.cell)), 0, g.nx - 1); r.x1 = std::clamp(static_cast<int>(std::floor((maxX - g.x0) / g.cell)), 0, g.nx - 1);
            r.y0 = std::clamp(static_cast<int>(std::floor((minY - g.y0) / g.cell)), 0, g.ny - 1); r.y1 = std::clamp(static_cast<int>(std::floor((maxY - g.y0) / g.cell)), 0, g.ny - 1);
            return r;
        }

        // Rows per cell from a box per item, as start / items (two passes).
        template <class BoxOf>
        void Rows(const Grid& g, std::size_t n, BoxOf boxOf, std::vector<std::uint32_t>& start, std::vector<std::uint32_t>& items) {
            const std::size_t cells = static_cast<std::size_t>(g.nx) * static_cast<std::size_t>(g.ny);
            start.assign(cells + 1, 0);
            for (std::size_t i = 0; i < n; ++i) { const CellRange r = boxOf(i); for (int y = r.y0; y <= r.y1; ++y) for (int x = r.x0; x <= r.x1; ++x) ++start[static_cast<std::size_t>(y) * g.nx + x + 1]; }
            for (std::size_t c = 0; c < cells; ++c) start[c + 1] += start[c];
            items.assign(start[cells], 0);
            std::vector<std::uint32_t> at(start.begin(), start.end() - 1);
            for (std::size_t i = 0; i < n; ++i) { const CellRange r = boxOf(i); for (int y = r.y0; y <= r.y1; ++y) for (int x = r.x0; x <= r.x1; ++x) items[at[static_cast<std::size_t>(y) * g.nx + x]++] = static_cast<std::uint32_t>(i); }
        }

        // The floors at one x, y other than a_skip, sorted into what the wall builder asks about an edge at height ez.
        struct Floors { bool same = false, lower = false, higher = false; float low = -1e30f, high = 1e30f; };
        void FloorsAt(const View& v, float x, float y, float ez, std::int32_t skip, const SightTuning& t, Floors& f) {
            const Grid& g = *v.grid; const int c = g.CellOf(x, y); if (c < 0) return;
            for (std::uint32_t i = g.triStart[static_cast<std::size_t>(c)]; i < g.triStart[static_cast<std::size_t>(c) + 1]; ++i) {
                const std::int32_t ti = static_cast<std::int32_t>(g.triItems[i]); if (ti == skip) continue;
                const Tri& tr = v.tris[static_cast<std::size_t>(ti)]; const Vec3& a = v.verts[tr.v[0]]; const Vec3& b = v.verts[tr.v[1]]; const Vec3& cc = v.verts[tr.v[2]];
                if (!InTri2(a, b, cc, x, y)) continue;
                const float h = PlaneZ(a, b, cc, x, y);
                if (std::fabs(h - ez) <= t.stepH) f.same = true;
                else if (h < ez) { f.lower = true; f.low = std::max(f.low, h); }
                else if (h - ez <= t.cliffMaxH) { f.higher = true; f.high = std::min(f.high, h); }
            }
        }

    }

    int Grid::CellOf(float a_x, float a_y) const { return q::CellOf(*this, a_x, a_y); }

    void BuildGrid(Grid& a_g, std::span<const Vec3> a_verts, std::span<const Tri> a_tris) {
        a_g = Grid{};
        if (a_verts.empty() || a_tris.empty()) return;
        float minX = 1e30f, minY = 1e30f, maxX = -1e30f, maxY = -1e30f;
        for (const Vec3& p : a_verts) { minX = std::min(minX, p.x); minY = std::min(minY, p.y); maxX = std::max(maxX, p.x); maxY = std::max(maxY, p.y); }
        const float ext = std::max(maxX - minX, maxY - minY);
        a_g.cell = std::clamp(ext / 96.0f, 96.0f, 1024.0f); a_g.x0 = minX - 1.0f; a_g.y0 = minY - 1.0f;
        a_g.nx = std::max(1, static_cast<int>(std::ceil((maxX - a_g.x0 + 1.0f) / a_g.cell))); a_g.ny = std::max(1, static_cast<int>(std::ceil((maxY - a_g.y0 + 1.0f) / a_g.cell)));
        const Grid& g = a_g;
        Rows(g, a_tris.size(), [&](std::size_t i) { const Tri& t = a_tris[i]; const Vec3& a = a_verts[t.v[0]]; const Vec3& b = a_verts[t.v[1]]; const Vec3& c = a_verts[t.v[2]];
            return Cells(g, std::min({ a.x, b.x, c.x }) - 0.1f, std::min({ a.y, b.y, c.y }) - 0.1f, std::max({ a.x, b.x, c.x }) + 0.1f, std::max({ a.y, b.y, c.y }) + 0.1f); }, a_g.triStart, a_g.triItems);
        a_g.wallStart.assign(static_cast<std::size_t>(a_g.nx) * static_cast<std::size_t>(a_g.ny) + 1, 0); a_g.wallItems.clear();
    }

    void IndexWalls(Grid& a_g, std::span<const Wall> a_walls) {
        if (a_g.nx <= 0) return;
        const Grid& g = a_g;
        Rows(g, a_walls.size(), [&](std::size_t i) { const Wall& w = a_walls[i]; return Cells(g, std::min(w.ax, w.bx) - 0.1f, std::min(w.ay, w.by) - 0.1f, std::max(w.ax, w.bx) + 0.1f, std::max(w.ay, w.by) + 0.1f); }, a_g.wallStart, a_g.wallItems);
    }

    float HeightAt(const View& a_v, std::int32_t a_tri, float a_x, float a_y) { return q::HeightAt(a_v, a_tri, a_x, a_y); }
    Vec3 Centroid(const View& a_v, std::int32_t a_tri) { return q::Centroid(a_v, a_tri); }
    float OutsideBy(const View& a_v, std::int32_t a_tri, float a_x, float a_y) { return q::OutsideBy(a_v, a_tri, a_x, a_y); }
    std::int32_t TriAt(const View& a_v, Vec3 a_p) { return q::TriAt(a_v, a_p); }
    std::int32_t NearestTri(const View& a_v, Vec3 a_p, float a_maxDist, Vec3& a_on) { return q::NearestTri(a_v, a_p, a_maxDist, a_on); }
    Walk WalkLine(const View& a_v, std::int32_t a_tri, Vec3 a_from, Vec3 a_to, const Walker& a_who) { return q::WalkLine(a_v, a_tri, a_from, a_to, a_who); }
    bool LeafCrossed(const Door& a_d, const Vec3& a_a, const Vec3& a_b, float& a_t) { return q::LeafCrossed(a_d, a_a, a_b, a_t); }

    const char* Invalid(const View& a_v) {
        const std::size_t nv = a_v.verts.size(), nt = a_v.tris.size(), nd = a_v.doors.size();
        for (const Tri& t : a_v.tris) { for (int k = 0; k < 3; ++k) { if (t.v[k] >= nv) return "a triangle names a vertex past the table"; if (t.nb[k] < -1 || (t.nb[k] >= 0 && static_cast<std::size_t>(t.nb[k]) >= nt)) return "a triangle names a neighbour past the table";
                if (static_cast<std::uint8_t>(t.kind[k]) > static_cast<std::uint8_t>(Edge::Border)) return "an edge kind out of range"; }
            if (t.door < -1 || (t.door >= 0 && static_cast<std::size_t>(t.door) >= nd)) return "a triangle names a door past the table"; }
        for (const Door& d : a_v.doors) if (d.tri < -1 || (d.tri >= 0 && static_cast<std::size_t>(d.tri) >= nt)) return "a door names a triangle past the table";
        for (const Vec3& p : a_v.verts) if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return "a vertex is not finite";
        for (const Wall& w : a_v.walls) { if (!std::isfinite(w.ax) || !std::isfinite(w.ay) || !std::isfinite(w.az) || !std::isfinite(w.bx) || !std::isfinite(w.by) || !std::isfinite(w.bz) || !std::isfinite(w.lo) || !std::isfinite(w.hi)) return "a wall is not finite";
            if (static_cast<std::uint8_t>(w.kind) > static_cast<std::uint8_t>(WallKind::Face)) return "a wall kind out of range"; }
        for (const Door& d : a_v.doors) if (d.leaf && (!std::isfinite(d.ax) || !std::isfinite(d.ay) || !std::isfinite(d.bx) || !std::isfinite(d.by) || !std::isfinite(d.z0) || !std::isfinite(d.z1))) return "a door leaf is not finite";
        if (!a_v.weak.empty() && a_v.weak.size() != nt) return "the weak labels are not one per triangle";
        if (!a_v.walk.empty() && a_v.walk.size() != nt) return "the walk labels are not one per triangle";
        if (a_v.grid) { const Grid& g = *a_v.grid; const std::size_t cells = static_cast<std::size_t>(std::max(0, g.nx)) * static_cast<std::size_t>(std::max(0, g.ny));
            if (g.nx < 0 || g.ny < 0 || !(g.cell > 0.0f)) return "the grid has no size";
            if (cells) { if (g.triStart.size() != cells + 1 || g.wallStart.size() != cells + 1) return "the grid's row tables do not match its cells";
                if (g.triStart.back() != g.triItems.size() || g.wallStart.back() != g.wallItems.size()) return "the grid's rows do not match its items";
                for (std::size_t c = 0; c < cells; ++c) if (g.triStart[c] > g.triStart[c + 1] || g.wallStart[c] > g.wallStart[c + 1]) return "the grid's rows are not in order";
                for (std::uint32_t i : g.triItems) if (i >= nt) return "the grid names a triangle past the table";
                for (std::uint32_t i : g.wallItems) if (i >= a_v.walls.size()) return "the grid names a wall past the table"; } }
        if (const Solids* const s = SolidsOf(a_v)) {   // children after their parent (no circle), no deeper than the walk's stack, every row in a leaf, every box round all that hangs below it
            const std::size_t n = s->nodes.size(), nr = s->rows.size(); std::vector<std::uint8_t> level(n, 0), held(nr, 0);
            const auto inside = [](const SolidNode& o, const float (&lo)[3], const float (&hi)[3]) { for (int k = 0; k < 3; ++k) if (!(lo[k] >= o.lo[k] && hi[k] <= o.hi[k])) return false; return true; };
            for (const SolidRow& r : s->rows) for (const Vec3* p : { &r.a, &r.b, &r.c }) if (!std::isfinite(p->x) || !std::isfinite(p->y) || !std::isfinite(p->z)) return "a solid row is not finite";
            for (std::size_t i = 0; i < n; ++i) { const SolidNode& o = s->nodes[i];
                for (int k = 0; k < 3; ++k) if (!std::isfinite(o.lo[k]) || !std::isfinite(o.hi[k])) return "a solid node's box is not finite";
                if (o.count) { if (o.at >= nr || o.count > nr - o.at) return "a solid node names a row past the table";
                    for (std::size_t r = o.at; r < std::size_t{ o.at } + o.count; ++r) { float lo[3], hi[3]; q::SolidBox(s->rows[r], lo, hi); if (!inside(o, lo, hi)) return "a solid row stands out of its leaf's box"; held[r] = 1; } continue; }
                if (o.at <= i || n < 2 || o.at > n - 2) return "a solid node names a child that is not after it";
                if (level[i] >= kSolidStack) return "the solids' tree is deeper than its stack";
                for (std::size_t c = o.at; c < std::size_t{ o.at } + 2; ++c) { level[c] = std::max<std::uint8_t>(level[c], static_cast<std::uint8_t>(level[i] + 1)); if (!inside(o, s->nodes[c].lo, s->nodes[c].hi)) return "a solid node's child stands out of its box"; } }
            if (std::find(held.begin(), held.end(), std::uint8_t{ 0 }) != held.end()) return "a solid row is in no leaf";
        }
        return nullptr;
    }

    Sight CastRay(const View& a_v, Vec3 a_from, Vec3 a_to, Scratch& a_s, const SightTuning& a_t, float a_endMargin) { return q::CastRay(a_v, a_from, a_to, a_s, a_t, a_endMargin); }

    void BuildWalls(std::vector<Wall>& a_out, const View& a_v, const SightTuning& a_t) {
        a_out.clear();
        if (!a_v.grid) return;
        for (std::size_t ti = 0; ti < a_v.tris.size(); ++ti) {
            const Tri& T = a_v.tris[ti]; const Vec3* p[4] = { &a_v.verts[T.v[0]], &a_v.verts[T.v[1]], &a_v.verts[T.v[2]], &a_v.verts[T.v[0]] };
            const float s = Area2(*p[0], *p[1], *p[2]) >= 0.0f ? 1.0f : -1.0f;
            for (int k = 0; k < 3; ++k) {
                if (T.kind[k] == Edge::Walk || T.kind[k] == Edge::Border) continue;
                if (T.kind[k] == Edge::Portal && a_v.portalsOpen) continue;
                const Vec3& a = *p[k]; const Vec3& b = *p[k + 1];
                const float ex = b.x - a.x, ey = b.y - a.y, el = std::hypot(ex, ey); if (el < 1e-3f) continue;
                const float nx = s * ey / el, ny = -s * ex / el, mx = 0.5f * (a.x + b.x), my = 0.5f * (a.y + b.y), ez = 0.5f * (a.z + b.z);
                Floors f; for (const float d : { 0.25f, 0.5f, 1.0f }) FloorsAt(a_v, mx + nx * d * a_t.probeU, my + ny * d * a_t.probeU, ez, static_cast<std::int32_t>(ti), a_t, f);
                Wall w; if (s > 0.0f) { w.ax = a.x; w.ay = a.y; w.az = a.z; w.bx = b.x; w.by = b.y; w.bz = b.z; } else { w.ax = b.x; w.ay = b.y; w.az = b.z; w.bx = a.x; w.by = a.y; w.bz = a.z; }
                if (T.kind[k] == Edge::Drop && T.nb[k] >= 0 && !f.lower) { const float lz = Centroid(a_v, T.nb[k]).z; if (lz < ez - a_t.stepH) { f.lower = true; f.low = lz; } }
                if (f.same) { w.kind = WallKind::Solid; w.lo = -a_t.wallBelow; w.hi = a_t.wallH; }
                else if (f.higher) { w.kind = WallKind::Face; w.lo = -a_t.wallBelow; w.hi = std::max(a_t.wallH, f.high - ez); }   // the foot of a cliff, or a wall with a floor behind and above it
                else if (f.lower) {   // a ledge: he looks down over it. Its face blocks only what passes under the edge, and a balcony (floor under his own) has no face
                    Floors under; FloorsAt(a_v, mx - nx * 8.0f, my - ny * 8.0f, ez, static_cast<std::int32_t>(ti), a_t, under);
                    if (under.lower) continue;
                    w.kind = WallKind::Face; w.lo = f.low - ez; w.hi = -1.0f;
                }
                else { w.kind = WallKind::Solid; w.lo = -a_t.wallBelow; w.hi = a_t.wallH; }
                a_out.push_back(w);
            }
        }
    }

    void SolidMatrix(const Vec3& a_rot, double (&m)[9]) {
        const double cx = std::cos(static_cast<double>(a_rot.x)), sx = std::sin(static_cast<double>(a_rot.x)), cy = std::cos(static_cast<double>(a_rot.y)), sy = std::sin(static_cast<double>(a_rot.y)), cz = std::cos(static_cast<double>(a_rot.z)), sz = std::sin(static_cast<double>(a_rot.z));
        m[0] = cz * cy;                m[1] = sz * cy;                m[2] = -sy;
        m[3] = cz * sy * sx - sz * cx; m[4] = sz * sy * sx + cz * cx; m[5] = cy * sx;
        m[6] = cz * sy * cx + sz * sx; m[7] = sz * sy * cx - cz * sx; m[8] = cy * cx;
    }

    bool BuildSolids(Solids& a_out, const SolidScene& a_s) {
        a_out = Solids{};
        constexpr float kFar = 1.0e7f;   // units: no world is that large, and past it the tree's sums and the ray's products leave what a float holds. NaN fails too
        const auto finite = [](const Vec3& p) { return std::fabs(p.x) <= kFar && std::fabs(p.y) <= kFar && std::fabs(p.z) <= kFar; };
        std::vector<SolidRow> rows; std::vector<Vec3> world;
        // 1. the placed shapes, in world space
        if (a_s.placed.size() >= kSolidLand) return false;
        for (std::size_t i = 0; i < a_s.placed.size(); ++i) {
            const SolidPlaced& in = a_s.placed[i]; if (in.shape >= a_s.shapes.size() || !finite(in.pos) || !finite(in.rot) || !std::isfinite(in.scale)) return false;
            const SolidShape& sh = a_s.shapes[in.shape]; double m[9]; SolidMatrix(in.rot, m); world.clear();
            for (const Vec3& v : sh.verts) { const double x = static_cast<double>(v.x) * in.scale, y = static_cast<double>(v.y) * in.scale, z = static_cast<double>(v.z) * in.scale;
                world.push_back({ static_cast<float>(in.pos.x + m[0] * x + m[1] * y + m[2] * z), static_cast<float>(in.pos.y + m[3] * x + m[4] * y + m[5] * z), static_cast<float>(in.pos.z + m[6] * x + m[7] * y + m[8] * z) });
                if (!finite(world.back())) return false; }
            for (const SolidTri& t : sh.tris) {
                if (t.v[0] >= world.size() || t.v[1] >= world.size() || t.v[2] >= world.size()) return false;
                if (StopsSight(t.layer)) rows.push_back({ world[t.v[0]], world[t.v[1]], world[t.v[2]], t.layer | static_cast<std::uint32_t>(i) << 8 });
            }
        }
        // 2. the terrain: two triangles a quad, split from its south west corner to its north east one
        for (const SolidLandCell& l : a_s.land) {
            if (l.parentLand) continue;
            if (l.h.size() != 33 * 33 || std::fabs(l.gridX * 4096.0) > kFar || std::fabs(l.gridY * 4096.0) > kFar) return false;
            for (const float h : l.h) if (!(std::fabs(h) <= kFar)) return false;
            const auto at = [&](int x, int y) { return Vec3{ static_cast<float>(l.gridX * 4096 + x * 128), static_cast<float>(l.gridY * 4096 + y * 128), l.h[static_cast<std::size_t>(y * 33 + x)] }; };
            for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
                if ((l.quadHide >> ((y >= 16 ? 2 : 0) + (x >= 16 ? 1 : 0))) & 1) continue;
                const Vec3 a = at(x, y), b = at(x + 1, y), c = at(x + 1, y + 1), d = at(x, y + 1); const std::uint32_t what = kLandLayer | kSolidLand << 8;
                rows.push_back({ a, b, c, what }); rows.push_back({ a, c, d, what });
            }
        }
        if (rows.empty()) return true;
        if (rows.size() > 0x7FFFFFFFu) return false;   // a hit names its row in 31 bits
        // 3. the tree, down to leaves of four rows. The cut is where the two halves' boxes, each times its rows, come out smallest (16 slices of each axis are tried: a look
        //    meets a box about as often as its surface is large). Measured on 14 places: half the time a ray of the median cut, which put a ray at 3 times the mesh's.
        //    The median of the longest axis instead where no slice cuts, and where the levels left are just enough for it: no tree is deeper than its walk's stack.
        //    Same scene, same tree: a cut is a SET of rows (slices by number, the median by a total order), and a leaf keeps its rows in their own order.
        std::vector<Vec3> mid(rows.size()); for (std::size_t i = 0; i < rows.size(); ++i) { const SolidRow& r = rows[i]; mid[i] = { (r.a.x + r.b.x + r.c.x) / 3.0f, (r.a.y + r.b.y + r.c.y) / 3.0f, (r.a.z + r.b.z + r.c.z) / 3.0f }; }
        std::vector<std::uint32_t> order(rows.size()); std::iota(order.begin(), order.end(), 0u);
        struct Slice { float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f }; std::uint32_t n = 0;
            void Add(const float (&l)[3], const float (&h)[3], std::uint32_t c) { for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], l[k]); hi[k] = std::max(hi[k], h[k]); } n += c; }
            float Cost() const { if (n == 0) return 0.0f; const float x = hi[0] - lo[0], y = hi[1] - lo[1], z = hi[2] - lo[2]; return (x * y + y * z + z * x) * static_cast<float>(n); } };
        constexpr int kSlices = 16;
        struct Job { std::uint32_t node, from, to; int level; };
        std::vector<Job> jobs{ { 0, 0, static_cast<std::uint32_t>(rows.size()), 0 } }; a_out.nodes.reserve(rows.size()); a_out.nodes.emplace_back();
        while (!jobs.empty()) {
            const Job j = jobs.back(); jobs.pop_back(); const auto first = order.begin() + j.from, last = order.begin() + j.to; SolidNode n{};
            if (j.to - j.from <= 4) { std::sort(first, last); n.at = j.from; n.count = j.to - j.from; a_out.nodes[j.node] = n; continue; }
            Vec3 lo = mid[*first], hi = lo; for (auto i = first; i != last; ++i) { const Vec3& c = mid[*i]; lo = { std::min(lo.x, c.x), std::min(lo.y, c.y), std::min(lo.z, c.z) }; hi = { std::max(hi.x, c.x), std::max(hi.y, c.y), std::max(hi.z, c.z) }; }
            std::uint32_t half = j.from; float best = 1e38f, cutFrom = 0.0f, cutPer = 0.0f; int cut = -1; float Vec3::* cutAxis = &Vec3::x;
            const auto slice = [](float v, float from, float per) { return std::min(kSlices - 1, static_cast<int>((v - from) * per)); };
            if (j.level + std::bit_width(j.to - j.from) < kSolidStack) for (float Vec3::* const axis : { &Vec3::x, &Vec3::y, &Vec3::z }) {
                const float from = lo.*axis, wide = hi.*axis - from; if (!(wide > 1e-3f)) continue;
                const float per = static_cast<float>(kSlices) / wide; Slice s[kSlices]; for (auto i = first; i != last; ++i) { float l[3], h[3]; q::SolidBox(rows[*i], l, h); s[slice(mid[*i].*axis, from, per)].Add(l, h, 1); }
                float after[kSlices] = {}; Slice r; for (int c = kSlices - 1; c > 0; --c) { r.Add(s[c].lo, s[c].hi, s[c].n); after[c - 1] = r.Cost(); }
                Slice l; for (int c = 0; c < kSlices - 1; ++c) { l.Add(s[c].lo, s[c].hi, s[c].n); if (const float cost = l.Cost() + after[c]; l.n > 0 && l.n < j.to - j.from && cost < best) { best = cost; cut = c; cutAxis = axis; cutFrom = from; cutPer = per; } }
            }
            if (cut >= 0) half = static_cast<std::uint32_t>(std::partition(first, last, [&](std::uint32_t a) { return slice(mid[a].*cutAxis, cutFrom, cutPer) <= cut; }) - order.begin());
            else {
                const float ex = hi.x - lo.x, ey = hi.y - lo.y, ez = hi.z - lo.z; float Vec3::* const axis = ex >= ey && ex >= ez ? &Vec3::x : ey >= ez ? &Vec3::y : &Vec3::z; half = j.from + (j.to - j.from) / 2;
                std::nth_element(first, order.begin() + half, last, [&](std::uint32_t a, std::uint32_t b) { const float u = mid[a].*axis, v = mid[b].*axis; return u < v || (u == v && a < b); });
            }
            n.at = static_cast<std::uint32_t>(a_out.nodes.size()); n.count = 0; a_out.nodes[j.node] = n; a_out.nodes.emplace_back(); a_out.nodes.emplace_back();
            jobs.push_back({ n.at + 1, half, j.to, j.level + 1 }); jobs.push_back({ n.at, j.from, half, j.level + 1 });
        }
        a_out.rows.reserve(rows.size()); for (const std::uint32_t i : order) a_out.rows.push_back(rows[i]);
        // 4. the boxes, from the leaves up (a child stands after its parent)
        for (std::size_t i = a_out.nodes.size(); i-- > 0;) { SolidNode& n = a_out.nodes[i];
            for (int k = 0; k < 3; ++k) { n.lo[k] = 1e30f; n.hi[k] = -1e30f; }
            const auto grow = [&](const float (&lo)[3], const float (&hi)[3]) { for (int k = 0; k < 3; ++k) { n.lo[k] = std::min(n.lo[k], lo[k]); n.hi[k] = std::max(n.hi[k], hi[k]); } };
            if (n.count) for (std::uint32_t r = n.at; r < n.at + n.count; ++r) { float lo[3], hi[3]; q::SolidBox(a_out.rows[r], lo, hi); grow(lo, hi); }
            else for (std::uint32_t c = n.at; c < n.at + 2; ++c) grow(a_out.nodes[c].lo, a_out.nodes[c].hi); }
        a_out.nodes.shrink_to_fit();
        return true;
    }

    void LabelComponents(std::span<const Tri> a_tris, std::vector<std::uint32_t>& a_walk, std::vector<std::uint32_t>& a_weak) {
        const std::size_t n = a_tris.size();
        auto label = [&](bool weak, std::vector<std::uint32_t>& out) {
            std::vector<std::uint32_t> par(n); std::iota(par.begin(), par.end(), 0u);
            auto find = [&](std::uint32_t x) { while (par[x] != x) { par[x] = par[par[x]]; x = par[x]; } return x; };
            for (std::size_t i = 0; i < n; ++i) for (int k = 0; k < 3; ++k) { const std::int32_t nb = a_tris[i].nb[k]; if (nb < 0 || static_cast<std::size_t>(nb) >= n) continue;
                if (a_tris[i].kind[k] != Edge::Walk && !(weak && (a_tris[i].kind[k] == Edge::Drop || a_tris[i].kind[k] == Edge::LedgeUp || a_tris[i].kind[k] == Edge::Portal))) continue;
                const std::uint32_t a = find(static_cast<std::uint32_t>(i)), b = find(static_cast<std::uint32_t>(nb)); if (a != b) par[std::max(a, b)] = std::min(a, b); }
            std::vector<std::uint32_t> count(n, 0); for (std::size_t i = 0; i < n; ++i) ++count[find(static_cast<std::uint32_t>(i))];
            std::vector<std::uint32_t> roots; for (std::size_t i = 0; i < n; ++i) if (count[i]) roots.push_back(static_cast<std::uint32_t>(i));
            std::stable_sort(roots.begin(), roots.end(), [&](std::uint32_t a, std::uint32_t b) { return count[a] > count[b]; });   // ties keep the lower root first
            std::vector<std::uint32_t> id(n, 0); for (std::size_t r = 0; r < roots.size(); ++r) id[roots[r]] = static_cast<std::uint32_t>(r);
            out.resize(n); for (std::size_t i = 0; i < n; ++i) out[i] = id[find(static_cast<std::uint32_t>(i))];
        };
        label(false, a_walk); label(true, a_weak);
    }

    ViewK KernelViewOf(const View& a_v) {
        const auto span = [](const auto& a) { return Kern::KSpan(a.data(), static_cast<int>(a.size())); };
        ViewK k;
        k.verts = span(a_v.verts); k.tris = span(a_v.tris); k.doors = span(a_v.doors); k.walls = span(a_v.walls); k.weak = span(a_v.weak); k.walk = span(a_v.walk);
        k.interior = a_v.interior; k.portalsOpen = a_v.portalsOpen; k.stamp = a_v.stamp;
        if (const Solids* const s = SolidsOf(a_v)) { k.solids.nodes = span(s->nodes); k.solids.rows = span(s->rows); }
        if (!a_v.grid || a_v.grid->nx <= 0) return k;
        const Grid& g = *a_v.grid;
        k.grid.x0 = g.x0; k.grid.y0 = g.y0; k.grid.cell = g.cell; k.grid.nx = g.nx; k.grid.ny = g.ny;
        k.grid.triStart = span(g.triStart); k.grid.triItems = span(g.triItems); k.grid.wallStart = span(g.wallStart); k.grid.wallItems = span(g.wallItems);
        // a ray enters at most nx + ny + 4 cells (WalkCells' guard), each once, and meets a row's wall at most once there
        std::uint64_t most = 0;
        for (std::size_t c = 0; c + 1 < g.wallStart.size(); ++c) most = std::max<std::uint64_t>(most, g.wallStart[c + 1] - g.wallStart[c]);
        k.crossCap = static_cast<int>(std::min<std::uint64_t>(g.wallItems.size(), most * static_cast<std::uint64_t>(g.nx + g.ny + 4)));
        return k;
    }

}
