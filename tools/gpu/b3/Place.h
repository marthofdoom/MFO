#pragma once
// tools/gpu/b3/Place.h -- what the dense movement window reads of a PLACE: slice W0's tables (walk, next edge, flat walls and triangles) built from a recorded
// window's own view, and four more that W0 did not have: the near list (which triangles a walk of 1,500 can reach, nearest first), the open octants and the
// doorways of the four fixed points a triangle offers, and a triangle's doorway edges. One place = mesh + which doors are locked. Built once.
#include "gpu/movecheck/MoveCheck.h"
#include "gpu/w0/World.h"

namespace B3 {
    using namespace MoveCheck; namespace pass = MFO::Iaus::MovePass::pass; namespace spots = MFO::Iaus::Move::spots; namespace EQ = MFO::Iaus::Env;
    using u8 = std::uint8_t; using u16 = std::uint16_t; using u32 = std::uint32_t; using u64 = std::uint64_t; using i8 = std::int8_t; using i16 = std::int16_t; using i32 = std::int32_t; using V3 = EQ::Vec3;
    using W0::WallF; using W0::TriF; using W0::MeshF;
    inline constexpr float kFar = 1e29f;
    struct WayF { float ax, ay, bx, by; u64 id; };                         // a doorway's edge, seen from above
    struct Tables {                                                       // shared by every view of one mesh and lock set
        const float* dist = nullptr;                                      // [from * n + to]: centre to centre over the edge middles, the flood's own lengths. 1e30 = no way
        const u32* hop = nullptr;                                         // [to * n + from], 2 bits: the edge to take, 3 = none
        const u32* nearAt = nullptr; const u16* near = nullptr;           // by triangle: the triangles within 1,500 + its own radius, nearest first
        const u8* oct = nullptr; const u64* port = nullptr;               // [tri * 4 + sub]: OpenOctants there; [.. * 2]: PortalsAt there
        const u32* wayAt = nullptr; const WayF* way = nullptr;            // by triangle: the doorway edges PortalsAt looks at, once each, in its order
        const u8* wayBits = nullptr; const u64* door = nullptr;           // a bit an edge that is a doorway; the door standing on the triangle, as a portal's id
        const float* rad = nullptr;                                       // centre to its farthest corner
        const WallF* wf = nullptr; const TriF* tf = nullptr; const MeshF* mf = nullptr; i32 n = 0;
    };
    struct PlaceD { Tables T; EQ::ViewK v; i32 shut = 0, solid = 0; };   // shut: a door that is not open stands here. solid: a look asks the real shapes (v.solids)

    MFO_HD inline float D3(const V3& a, const V3& b) { return spots::Dist(a, b); }
    MFO_HD inline V3 MidOf(const MeshF& m, int k) { return spots::Mid(k == 0 ? m.p[0] : k == 1 ? m.p[1] : m.p[2], k == 0 ? m.p[1] : k == 1 ? m.p[2] : m.p[0]); }

    // A WALK FROM ANY POINT: he leaves his triangle over one of its three edges, and from there the table knows: Dijkstra from the point itself, without a search.
    struct Src { i32 tri = -1, n0 = -1, n1 = -1, n2 = -1; float a0 = 0, a1 = 0, a2 = 0; };
    MFO_HD inline Src SrcOf(const PlaceD& p, i32 tri, const V3& at) {
        Src s; s.tri = tri; if (tri < 0) return s; const MeshF& m = p.T.mf[tri]; const float* out = p.v.out[static_cast<std::size_t>(tri)];
        if (m.nb[0] >= 0) { s.n0 = m.nb[0]; s.a0 = D3(at, MidOf(m, 0)) + out[0]; } if (m.nb[1] >= 0) { s.n1 = m.nb[1]; s.a1 = D3(at, MidOf(m, 1)) + out[1]; } if (m.nb[2] >= 0) { s.n2 = m.nb[2]; s.a2 = D3(at, MidOf(m, 2)) + out[2]; }
        return s; }
    MFO_HD inline float WalkFrom(const PlaceD& p, const Src& s, i32 to) {   // to that triangle's centre; his own = 0, as the flood has it
        if (s.tri == to) return 0.0f; const std::size_t n = static_cast<std::size_t>(p.T.n); float d = 1e30f;
        if (s.n0 >= 0) d = K::Min(d, s.a0 + p.T.dist[static_cast<std::size_t>(s.n0) * n + static_cast<std::size_t>(to)]); if (s.n1 >= 0) d = K::Min(d, s.a1 + p.T.dist[static_cast<std::size_t>(s.n1) * n + static_cast<std::size_t>(to)]); if (s.n2 >= 0) d = K::Min(d, s.a2 + p.T.dist[static_cast<std::size_t>(s.n2) * n + static_cast<std::size_t>(to)]);
        return d; }
    MFO_HD inline float WalkToP(const PlaceD& p, const Src& s, const V3& own, i32 tri, const V3& to, float radius) {   // MovePass WalkTo: < 0 = beyond his gather
        if (tri == s.tri) return D3(own, to); const float d = WalkFrom(p, s, tri); return d <= radius ? d + D3(p.v.cen[static_cast<std::size_t>(tri)], to) : -1.0f; }

    // THE RAY: Env::CastRay's answer (doors, walls, faces, the mesh itself) over the flat rows. ct: kRayMem numbers of the caller's (shared memory on the card), a wall
    // crossing each, negative = he leaves the mesh there. false in `whole` = more crossings than that
    inline constexpr int kC = 24;
    inline constexpr int kRayMem = static_cast<int>(sizeof(EQ::SolidStack) / sizeof(float));   // what a look needs of ct: kC crossings, or the walk over the real shapes (p.solid)
    static_assert(kRayMem >= kC && sizeof(EQ::SolidStack) % sizeof(float) == 0 && alignof(EQ::SolidStack) <= alignof(float));
    MFO_HD inline bool RayFlat(const PlaceD& p, const V3& a, const V3& b, float* ct, bool& whole) {
        using EQ::q::Cross2; const EQ::SightTuning& S = EQ::kSightTuning; const auto& g = p.v.grid; if (g.nx <= 0 && !p.solid) return true;
        const float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z, len2d = K::Hypot(dx, dy), len3 = K::Sqrt(dx * dx + dy * dy + dz * dz), tEnd = len3 > 1e-3f ? 1.0f - 48.0f / len3 : 1.0f;
        if (p.shut) for (const EQ::Door& d : p.v.doors) { if (d.state == EQ::DoorState::Open || d.tri < 0) continue;
            if (d.leaf) { const float ex = d.bx - d.ax, ey = d.by - d.ay, den = Cross2(dx, dy, ex, ey); if (K::Abs(den) < 1e-9f) continue; const float t = Cross2(d.ax - a.x, d.ay - a.y, ex, ey) / den, u = Cross2(d.ax - a.x, d.ay - a.y, dx, dy) / den;
                if (t > 0.0f && t < tEnd && u >= 0.0f && u <= 1.0f) { const float rz = a.z + t * dz; if (rz >= d.z0 - S.wallBelow && rz <= d.z1) return false; } continue; }
            const MeshF& M = p.T.mf[d.tri]; bool hit = false; const auto edge = [&](const V3& q, const V3& r) { const float ex = r.x - q.x, ey = r.y - q.y, den = Cross2(dx, dy, ex, ey); if (K::Abs(den) < 1e-9f) return; const float t = Cross2(q.x - a.x, q.y - a.y, ex, ey) / den, u = Cross2(q.x - a.x, q.y - a.y, dx, dy) / den;
                if (t <= 0.0f || t >= tEnd || u < 0.0f || u > 1.0f) return; const float ez = q.z + u * (r.z - q.z), rz = a.z + t * dz; hit = hit || (rz >= ez - S.wallBelow && rz <= ez + S.wallH); }; edge(M.p[0], M.p[1]); edge(M.p[1], M.p[2]); edge(M.p[2], M.p[0]); if (hit) return false; }
        if (p.solid) { EQ::SolidStack& k = *reinterpret_cast<EQ::SolidStack*>(ct); k.full = false; const bool hit = EQ::AnySolid(p.v.solids, a, b, tEnd, k); if (k.full) whole = false; return !hit; }
        if (len2d > 1e-3f && !p.v.walls.empty()) { int n = 0; bool face = false, leaves = false;
            EQ::q::WalkCells(g, a.x, a.y, b.x, b.y, [&](int c) { const u32 e = g.wallStart[static_cast<std::size_t>(c) + 1]; for (u32 i = g.wallStart[static_cast<std::size_t>(c)]; i < e; ++i) { const WallF& w = p.T.wf[i]; const float den = Cross2(dx, dy, w.ex, w.ey); if (K::Abs(den) < 1e-9f) continue; const float t = Cross2(w.ax - a.x, w.ay - a.y, w.ex, w.ey) / den; if (t <= 0.0f || t >= tEnd) continue; const float u = Cross2(w.ax - a.x, w.ay - a.y, dx, dy) / den; if (u < 0.0f || u > 1.0f) continue;
                    const float ez = w.az + u * w.dz, rz = a.z + t * dz; if (rz < ez + w.lo || rz > ez + w.hi) continue; if (w.face) { face = true; return true; } const bool out = Cross2(w.ex, w.ey, dx, dy) < 0.0f; leaves = leaves || out; if (n < kC) ct[n++] = out ? -t : t; else whole = false; } return false; });
            if (face) return false;
            if (leaves) { const float gap = (p.v.interior ? S.gapU : S.gapExteriorU) / len2d; for (int i = 0; i < n; ++i) { if (ct[i] >= 0.0f) continue; const float t = -ct[i]; bool back = false; for (int j = 0; j < n && !back; ++j) back = ct[j] >= 0.0f && ct[j] >= t && ct[j] - t < gap; if (!back) return false; } } }
        const float zlo = K::Min(a.z, b.z) - 1.0f, zhi = (std::max)(a.z, b.z) + 1.0f; bool open = true;
        EQ::q::WalkCells(g, a.x, a.y, b.x, b.y, [&](int c) { const u32 e = g.triStart[static_cast<std::size_t>(c) + 1]; for (u32 i = g.triStart[static_cast<std::size_t>(c)]; i < e; ++i) { const TriF& T = p.T.tf[i]; if (T.zhi < zlo || T.zlo > zhi) continue;
                const float tx = a.x - T.ax, ty = a.y - T.ay, tz = a.z - T.az, qx = ty * T.e1z - tz * T.e1y, qy = tz * T.e1x - tx * T.e1z, qz = tx * T.e1y - ty * T.e1x, px = dy * T.e2z - dz * T.e2y, py = dz * T.e2x - dx * T.e2z, pz = dx * T.e2y - dy * T.e2x, det = T.e1x * px + T.e1y * py + T.e1z * pz; if (K::Abs(det) < 1e-7f) continue;
                const float inv = 1.0f / det, u = (tx * px + ty * py + tz * pz) * inv; if (u < 0.0f || u > 1.0f) continue; const float v = (dx * qx + dy * qy + dz * qz) * inv; if (v < 0.0f || u + v > 1.0f) continue; const float t = (T.e2x * qx + T.e2y * qy + T.e2z * qz) * inv; if (t <= 1e-4f || t >= 1.0f - 1e-4f) continue;
                if (t >= tEnd) { const float nx = T.up * (T.e1y * T.e2z - T.e1z * T.e2y), ny = T.up * (T.e1z * T.e2x - T.e1x * T.e2z), nz = T.up * (T.e1x * T.e2y - T.e1y * T.e2x); if (dx * nx + dy * ny + dz * nz <= 0.0f) continue; }
                open = false; return true; } return false; });
        return open; }
    MFO_HD inline bool SeesP(const PlaceD& p, V3 a, V3 b, float eye, float* ct, bool& whole) { a.z += eye; b.z += eye; return RayFlat(p, a, b, ct, whole); }

    // Which triangle is he on (MovePass Locate): the grid cell's rows, else the nearest within 128
    MFO_HD inline i32 LocateP(const PlaceD& p, const V3& q) {
        if (p.T.n == 0 || p.v.grid.nx <= 0 || !pass::Finite(q)) return -1; if (const i32 t = EQ::q::TriAt(p.v, q); t >= 0 && K::Abs(EQ::q::HeightAt(p.v, t, q.x, q.y) - q.z) < 128.0f) return t; V3 on; return EQ::q::NearestTri(p.v, q, 128.0f, on); }

    // The doorways a body at q stands in (spots::PortalsAt)
    MFO_HD inline void PortalsP(const PlaceD& p, i32 tri, const V3& q, float standU, u64& a, u64& b) {
        a = b = 0; if (tri < 0) return; a = p.T.door[tri]; for (u32 i = p.T.wayAt[tri]; i < p.T.wayAt[tri + 1] && !b; ++i) { const WayF w = p.T.way[i]; const float dx = w.bx - w.ax, dy = w.by - w.ay, l2 = dx * dx + dy * dy; float s = l2 > 0.0f ? ((q.x - w.ax) * dx + (q.y - w.ay) * dy) / l2 : 0.0f; s = s < 0.0f ? 0.0f : s > 1.0f ? 1.0f : s;
            const float ex = q.x - (w.ax + dx * s), ey = q.y - (w.ay + dy * s); if (K::Sqrt(ex * ex + ey * ey) < standU) { if (!a) a = w.id; else if (a != w.id) b = w.id; } } }
    MFO_HD inline V3 PointP(const PlaceD& p, u64 key) { const i32 t = static_cast<i32>(key >> 2), k = static_cast<i32>(key & 3u); const V3& c = p.v.cen[static_cast<std::size_t>(t)]; const MeshF& m = p.T.mf[t]; return k == 0 ? c : spots::Mid(c, k == 1 ? m.p[0] : k == 2 ? m.p[1] : m.p[2]); }

    // THE WAY by the next-edge table, the string pulled through its doorways (W0 Corner, heights kept): the next corner after q
    MFO_HD inline int HopOf(const PlaceD& p, i32 from, i32 to) { const u64 at = static_cast<u64>(to) * static_cast<u64>(p.T.n) + static_cast<u64>(from); return static_cast<int>((p.T.hop[at >> 4] >> ((at & 15u) * 2u)) & 3u); }
    MFO_HD inline i32 NbOf(const PlaceD& p, i32 t, int k) { const MeshF& m = p.T.mf[t]; return k == 0 ? m.nb[0] : k == 1 ? m.nb[1] : m.nb[2]; }
    MFO_HD inline bool CornerP(const PlaceD& p, i32 from, const V3& q, i32 to, const V3& goal, float inset, V3& o, i32& ot) {
        using EQ::q::Cross2; i32 cur = from, lt = from, rt = from; float lx = 0, ly = 0, lz = 0, rx = 0, ry = 0, rz = 0; bool open = false; const float px = q.x, py = q.y;
        const auto take = [&](float x, float y, float z, i32 t) { if ((x - px) * (x - px) + (y - py) * (y - py) < 36.0f) { open = false; return false; } o = { x, y, z }; ot = t; return true; };
        for (int it = 0; it < 2048; ++it) {
            if (cur == to) { if (open) { if (Cross2(lx - px, ly - py, goal.x - px, goal.y - py) > 0.0f) { if (take(lx, ly, lz, lt)) return true; } else if (Cross2(rx - px, ry - py, goal.x - px, goal.y - py) < 0.0f && take(rx, ry, rz, rt)) return true; } o = goal; ot = to; return true; }
            const int k = HopOf(p, cur, to); if (k == 3) return false; const MeshF& M = p.T.mf[cur]; const V3 a = k == 0 ? M.p[0] : k == 1 ? M.p[1] : M.p[2], b = k == 0 ? M.p[1] : k == 1 ? M.p[2] : M.p[0]; const i32 next = k == 0 ? M.nb[0] : k == 1 ? M.nb[1] : M.nb[2]; if (next < 0) return false;
            const float ex = b.x - a.x, ey = b.y - a.y, ez = b.z - a.z, el = (std::max)(1e-3f, K::Sqrt(ex * ex + ey * ey + ez * ez)), in = K::Min(inset, 0.45f * el) / el; float ax = a.x + ex * in, ay = a.y + ey * in, az = a.z + ez * in, cx = b.x - ex * in, cy = b.y - ey * in, cz = b.z - ez * in;
            const V3 m = p.v.cen[static_cast<std::size_t>(cur)]; if (Cross2(ax - m.x, ay - m.y, cx - m.x, cy - m.y) < 0.0f) { float t = ax; ax = cx; cx = t; t = ay; ay = cy; cy = t; t = az; az = cz; cz = t; }
            if (open) { if (Cross2(lx - px, ly - py, ax - px, ay - py) > 0.0f) { if (take(lx, ly, lz, lt)) return true; } else if (Cross2(rx - px, ry - py, cx - px, cy - py) < 0.0f && take(rx, ry, rz, rt)) return true; }
            if (!open) { rx = ax; ry = ay; rz = az; lx = cx; ly = cy; lz = cz; lt = rt = next; open = true; }
            else { if (Cross2(rx - px, ry - py, ax - px, ay - py) >= 0.0f) { rx = ax; ry = ay; rz = az; rt = next; } if (Cross2(lx - px, ly - py, cx - px, cy - py) <= 0.0f) { lx = cx; ly = cy; lz = cz; lt = next; } }
            cur = next; }
        return false; }
    // WalkFrom's length added up in the flood's own order, edge after edge from him: the last bit decides a rank that is rounded to a unit
    MFO_HD inline float WalkSum(const PlaceD& p, const Src& s, i32 to) {
        if (s.tri == to) return 0.0f; const std::size_t n = static_cast<std::size_t>(p.T.n); float best = 1e30f; for (int k = 0; k < 3; ++k) { i32 c = k == 0 ? s.n0 : k == 1 ? s.n1 : s.n2; float d = k == 0 ? s.a0 : k == 1 ? s.a1 : s.a2; if (c < 0 || d + p.T.dist[static_cast<std::size_t>(c) * n + static_cast<std::size_t>(to)] > best + 1.0f) continue;
            int it = 0; for (; c != to && it < 4096; ++it) { const int h = HopOf(p, c, to); if (h == 3) break; d = d + p.v.in[static_cast<std::size_t>(c)][h] + p.v.out[static_cast<std::size_t>(c)][h]; c = NbOf(p, c, h); } if (c == to) best = K::Min(best, d); }
        return best; }
}
