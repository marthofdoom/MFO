#pragma once
// native/iaus/kernel/KEnvQuery.h -- POINT LOCATION, THE STRAIGHT WALK AND THE GEOMETRY RAY in the KERNEL SUBSET (GPU slice G5a,
// Docs/research/2026-12/gpu-g5-plan.md 2 to 5). iaus/EnvQuery.h is the contract of every query.
// MOVED, NOT REWRITTEN from iaus/EnvQuery.cpp (_agentlogs/mfo/gpu-g5a-scripts/gen_env.py regenerates this file and logs each substitution): one
// text, templated over the view. iaus/EnvQuery.cpp's Env::TriAt, NearestTri, WalkLine, CastRay ... are one call each with the DLL's own View and
// Scratch. The GPU calls the same text with ViewK and ScratchK.
// The bodies live in Env::q, never beside the host functions of the same names, and call each other as q::X: an unqualified call could bind to the
// host's out-of-line form through the argument's namespace. The spelling changes: MFO_HD; `const Grid&` -> auto over GridOf(v); std::floor / ceil /
// sqrt / hypot / fabs -> K::; std::clamp -> Prune::ClampStd (float) or q::ClampInt; std::min -> K::Min; std::sort -> Kern::Sort (ties only between identical rows);
// a.size() -> Kern::Count(a); a float cell number -> int through K::ToInt (x86's answer for a point no cell holds, on every side).
// THE KERNEL ENTRY of a query that fills a list: TryCastRay (false = the crossing list refused a row: the answer is void, fail the job).
// With SightTuning::solids the ray asks the place's real shapes instead of the mesh (kernel/KSolids.h).
// TO CHANGE a sight rule: SightTuning (kernel/KEnv.h). A NEW QUERY: its body here, its host wrapper in iaus/EnvQuery.cpp, a dllequiv probe row.
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KEnv.h"
#include "iaus/kernel/KList.h"
#include "iaus/kernel/KPrune.h"   // Prune::ClampStd
#include "iaus/kernel/KSolids.h"  // the ray against the real shapes (SightTuning::solids)

#include <algorithm>   // std::max: constexpr, so host and device
#include <cstddef>
#include <cstdint>

namespace MFO::Iaus::Env::q {

        [[nodiscard]] MFO_HD constexpr int ClampInt(int a_v, int a_lo, int a_hi) { return a_v < a_lo ? a_lo : a_hi < a_v ? a_hi : a_v; }
        [[nodiscard]] MFO_HD constexpr int AbsInt(int a_v) { return a_v < 0 ? -a_v : a_v; }

        [[nodiscard]] MFO_HD inline float Cross2(float ax, float ay, float bx, float by) { return ax * by - ay * bx; }
        [[nodiscard]] MFO_HD inline float Area2(const Vec3& a, const Vec3& b, const Vec3& c) { return Cross2(b.x - a.x, b.y - a.y, c.x - a.x, c.y - a.y); }

        // Inside in x, y, with a tolerance of a twentieth of a unit past each edge. Either winding.
        [[nodiscard]] MFO_HD inline bool InTri2(const Vec3& a, const Vec3& b, const Vec3& c, float x, float y) {
            const float s = Area2(a, b, c) >= 0.0f ? 1.0f : -1.0f;
            const Vec3* v[4] = { &a, &b, &c, &a };
            for (int k = 0; k < 3; ++k) {
                const float ex = v[k + 1]->x - v[k]->x, ey = v[k + 1]->y - v[k]->y;
                if (s * Cross2(ex, ey, x - v[k]->x, y - v[k]->y) < -0.05f * K::Sqrt(ex * ex + ey * ey)) return false;
            }
            return true;
        }

        [[nodiscard]] MFO_HD inline float PlaneZ(const Vec3& a, const Vec3& b, const Vec3& c, float x, float y) {
            const float d = Area2(a, b, c);
            if (K::Abs(d) < 1e-6f) return (a.z + b.z + c.z) / 3.0f;
            const float wb = Cross2(x - a.x, y - a.y, c.x - a.x, c.y - a.y) / d, wc = Cross2(b.x - a.x, b.y - a.y, x - a.x, y - a.y) / d;
            return a.z + wb * (b.z - a.z) + wc * (c.z - a.z);
        }

        // Closest point of segment a-b to (x, y), in x, y.
        MFO_HD inline void ClosestOnSeg(const Vec3& a, const Vec3& b, float x, float y, float& ox, float& oy) {
            const float ex = b.x - a.x, ey = b.y - a.y, l2 = ex * ex + ey * ey;
            const float t = l2 > 1e-9f ? Prune::ClampStd(((x - a.x) * ex + (y - a.y) * ey) / l2, 0.0f, 1.0f) : 0.0f;
            ox = a.x + t * ex; oy = a.y + t * ey;
        }

        // Segment a-b against triangle p0 p1 p2 in 3D (Moller-Trumbore). t strictly inside (0, 1).
        [[nodiscard]] MFO_HD inline bool SegTri(const Vec3& a, const Vec3& b, const Vec3& p0, const Vec3& p1, const Vec3& p2, float& tOut) {
            const float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
            const float e1x = p1.x - p0.x, e1y = p1.y - p0.y, e1z = p1.z - p0.z, e2x = p2.x - p0.x, e2y = p2.y - p0.y, e2z = p2.z - p0.z;
            const float px = dy * e2z - dz * e2y, py = dz * e2x - dx * e2z, pz = dx * e2y - dy * e2x;
            const float det = e1x * px + e1y * py + e1z * pz;
            if (K::Abs(det) < 1e-7f) return false;
            const float inv = 1.0f / det, tx = a.x - p0.x, ty = a.y - p0.y, tz = a.z - p0.z;
            const float u = (tx * px + ty * py + tz * pz) * inv; if (u < 0.0f || u > 1.0f) return false;
            const float qx = ty * e1z - tz * e1y, qy = tz * e1x - tx * e1z, qz = tx * e1y - ty * e1x;
            const float v = (dx * qx + dy * qy + dz * qz) * inv; if (v < 0.0f || u + v > 1.0f) return false;
            const float t = (e2x * qx + e2y * qy + e2z * qz) * inv;
            if (t <= 1e-4f || t >= 1.0f - 1e-4f) return false;
            tOut = t; return true;
        }

        // Every cell the x, y segment passes, in order. fn(cell) returns true to stop.
        template <GridContract G, class Fn>
        MFO_HD inline void WalkCells(const G& g, float ax, float ay, float bx, float by, Fn fn) {
            if (g.nx <= 0 || g.ny <= 0) return;
            int cx = ClampInt(K::ToInt(K::Floor((ax - g.x0) / g.cell)), 0, g.nx - 1), cy = ClampInt(K::ToInt(K::Floor((ay - g.y0) / g.cell)), 0, g.ny - 1);
            const int ex = ClampInt(K::ToInt(K::Floor((bx - g.x0) / g.cell)), 0, g.nx - 1), ey = ClampInt(K::ToInt(K::Floor((by - g.y0) / g.cell)), 0, g.ny - 1);
            const float dx = bx - ax, dy = by - ay;
            const int sx = dx > 0.0f ? 1 : -1, sy = dy > 0.0f ? 1 : -1;
            const float invx = K::Abs(dx) > 1e-9f ? 1.0f / K::Abs(dx) : 1e30f, invy = K::Abs(dy) > 1e-9f ? 1.0f / K::Abs(dy) : 1e30f;
            float tx = (dx > 0.0f ? (g.x0 + static_cast<float>(cx + 1) * g.cell - ax) : (ax - (g.x0 + static_cast<float>(cx) * g.cell))) * invx;
            float ty = (dy > 0.0f ? (g.y0 + static_cast<float>(cy + 1) * g.cell - ay) : (ay - (g.y0 + static_cast<float>(cy) * g.cell))) * invy;
            const float stepx = g.cell * invx, stepy = g.cell * invy;
            for (int guard = g.nx + g.ny + 4; guard > 0; --guard) {
                if (fn(cy * g.nx + cx)) return;
                if (cx == ex && cy == ey) return;
                if (tx < ty) { if (cx == ex) { if (cy == ey) return; cy += sy; ty += stepy; } else { cx += sx; tx += stepx; } }
                else         { if (cy == ey) { if (cx == ex) return; cx += sx; tx += stepx; } else { cy += sy; ty += stepy; } }
                if (cx < 0 || cy < 0 || cx >= g.nx || cy >= g.ny) return;
            }
        }

    // Grid::CellOf's body.
    template <GridContract G>
    [[nodiscard]] MFO_HD inline int CellOf(const G& g, float a_x, float a_y) {
        if (g.nx <= 0 || g.ny <= 0) return -1;
        const int cx = K::ToInt(K::Floor((a_x - g.x0) / g.cell)), cy = K::ToInt(K::Floor((a_y - g.y0) / g.cell));
        if (cx < 0 || cy < 0 || cx >= g.nx || cy >= g.ny) return -1;
        return cy * g.nx + cx;
    }

    template <EnvContract V>
    [[nodiscard]] MFO_HD inline float HeightAt(const V& a_v, std::int32_t a_tri, float a_x, float a_y) {
        const Tri& t = a_v.tris[static_cast<std::size_t>(a_tri)];
        return PlaneZ(a_v.verts[t.v[0]], a_v.verts[t.v[1]], a_v.verts[t.v[2]], a_x, a_y);
    }

    template <EnvContract V>
    [[nodiscard]] MFO_HD inline Vec3 Centroid(const V& a_v, std::int32_t a_tri) {
        const Tri& t = a_v.tris[static_cast<std::size_t>(a_tri)]; const Vec3& a = a_v.verts[t.v[0]]; const Vec3& b = a_v.verts[t.v[1]]; const Vec3& c = a_v.verts[t.v[2]];
        return { (a.x + b.x + c.x) / 3.0f, (a.y + b.y + c.y) / 3.0f, (a.z + b.z + c.z) / 3.0f };
    }

    template <EnvContract V>
    [[nodiscard]] MFO_HD inline float OutsideBy(const V& a_v, std::int32_t a_tri, float a_x, float a_y) {
        const Tri& t = a_v.tris[static_cast<std::size_t>(a_tri)]; const Vec3& a = a_v.verts[t.v[0]]; const Vec3& b = a_v.verts[t.v[1]]; const Vec3& c = a_v.verts[t.v[2]];
        if (InTri2(a, b, c, a_x, a_y)) return 0.0f;
        const Vec3* q[4] = { &a, &b, &c, &a }; float bb = 1e30f;
        for (int k = 0; k < 3; ++k) { float ox, oy; ClosestOnSeg(*q[k], *q[k + 1], a_x, a_y, ox, oy); bb = K::Min(bb, (ox - a_x) * (ox - a_x) + (oy - a_y) * (oy - a_y)); }
        return K::Sqrt(bb);
    }

    template <EnvContract V>
    [[nodiscard]] MFO_HD inline std::int32_t TriAt(const V& a_v, Vec3 a_p) {
        const auto* const G = GridOf(a_v); if (!G) return -1;
        const auto& g = *G; const int c = q::CellOf(g, a_p.x, a_p.y); if (c < 0) return -1;
        std::int32_t best = -1; float bd = 1e30f;
        for (std::uint32_t i = g.triStart[static_cast<std::size_t>(c)]; i < g.triStart[static_cast<std::size_t>(c) + 1]; ++i) {
            const Tri& t = a_v.tris[g.triItems[i]]; const Vec3& a = a_v.verts[t.v[0]]; const Vec3& b = a_v.verts[t.v[1]]; const Vec3& cc = a_v.verts[t.v[2]];
            if (!InTri2(a, b, cc, a_p.x, a_p.y)) continue;
            const float d = K::Abs(PlaneZ(a, b, cc, a_p.x, a_p.y) - a_p.z);
            if (d < bd) { bd = d; best = static_cast<std::int32_t>(g.triItems[i]); }
        }
        return best;
    }

    template <EnvContract V>
    [[nodiscard]] MFO_HD inline std::int32_t NearestTri(const V& a_v, Vec3 a_p, float a_maxDist, Vec3& a_on) {
        const auto* const G = GridOf(a_v); if (!G || G->nx <= 0) return -1;
        const auto& g = *G;
        const int cx = ClampInt(K::ToInt(K::Floor((a_p.x - g.x0) / g.cell)), 0, g.nx - 1), cy = ClampInt(K::ToInt(K::Floor((a_p.y - g.y0) / g.cell)), 0, g.ny - 1);
        const int rings = K::ToInt(K::Ceil(a_maxDist / g.cell)) + 1;
        std::int32_t best = -1; float bd = a_maxDist;
        for (int r = 0; r <= rings; ++r) {
            if (best >= 0 && static_cast<float>(r - 1) * g.cell > bd) break;
            for (int y = cy - r; y <= cy + r; ++y) { if (y < 0 || y >= g.ny) continue;
                for (int x = cx - r; x <= cx + r; ++x) { if (x < 0 || x >= g.nx) continue; if (std::max(AbsInt(x - cx), AbsInt(y - cy)) != r) continue;
                    const std::size_t c = static_cast<std::size_t>(y) * g.nx + x;
                    for (std::uint32_t i = g.triStart[c]; i < g.triStart[c + 1]; ++i) {
                        const Tri& t = a_v.tris[g.triItems[i]]; const Vec3& a = a_v.verts[t.v[0]]; const Vec3& b = a_v.verts[t.v[1]]; const Vec3& cc = a_v.verts[t.v[2]];
                        float px = a_p.x, py = a_p.y;
                        if (!InTri2(a, b, cc, px, py)) { float bx = 0, by = 0, bb = 1e30f; const Vec3* v[4] = { &a, &b, &cc, &a };
                            for (int k = 0; k < 3; ++k) { float ox, oy; ClosestOnSeg(*v[k], *v[k + 1], a_p.x, a_p.y, ox, oy); const float d2 = (ox - a_p.x) * (ox - a_p.x) + (oy - a_p.y) * (oy - a_p.y); if (d2 < bb) { bb = d2; bx = ox; by = oy; } }
                            px = bx; py = by; }
                        const float pz = PlaneZ(a, b, cc, px, py), dz = 2.0f * (pz - a_p.z);
                        const float d = K::Sqrt((px - a_p.x) * (px - a_p.x) + (py - a_p.y) * (py - a_p.y) + dz * dz);
                        if (d < bd || (d == bd && best >= 0 && static_cast<std::int32_t>(g.triItems[i]) < best)) { bd = d; best = static_cast<std::int32_t>(g.triItems[i]);
                            const float gx = (a.x + b.x + cc.x) / 3.0f, gy = (a.y + b.y + cc.y) / 3.0f, gl = std::max(1.0f, K::Hypot(gx - px, gy - py)), in = K::Min(0.5f, gl);   // half a unit inside, so the point is IN the triangle
                            a_on.x = px + (gx - px) / gl * in; a_on.y = py + (gy - py) / gl * in; a_on.z = PlaneZ(a, b, cc, a_on.x, a_on.y); }
                    }
                } }
        }
        return best;
    }

        // Two meshes joined by a link need not meet exactly (the extractor's validator: 2.5 percent of links lie more than 32 units from their
        // target triangle). A walk that crossed such a seam can end a little outside the triangle it is in. Put it on that triangle.
        template <EnvContract V>
        MFO_HD inline void OntoTri(const V& v, Walk& w) {
            const Tri& T = v.tris[static_cast<std::size_t>(w.tri)]; const Vec3& a = v.verts[T.v[0]]; const Vec3& b = v.verts[T.v[1]]; const Vec3& c = v.verts[T.v[2]];
            if (InTri2(a, b, c, w.end.x, w.end.y)) return;
            const Vec3* q[4] = { &a, &b, &c, &a }; float bb = 1e30f, bx = w.end.x, by = w.end.y;
            for (int k = 0; k < 3; ++k) { float ox, oy; ClosestOnSeg(*q[k], *q[k + 1], w.end.x, w.end.y, ox, oy); const float d2 = (ox - w.end.x) * (ox - w.end.x) + (oy - w.end.y) * (oy - w.end.y); if (d2 < bb) { bb = d2; bx = ox; by = oy; } }
            const float gx = (a.x + b.x + c.x) / 3.0f, gy = (a.y + b.y + c.y) / 3.0f, gl = std::max(1.0f, K::Hypot(gx - bx, gy - by)), in = K::Min(0.5f, gl);
            w.end.x = bx + (gx - bx) / gl * in; w.end.y = by + (gy - by) / gl * in; w.end.z = PlaneZ(a, b, c, w.end.x, w.end.y);
        }

    [[nodiscard]] MFO_HD inline bool LeafCrossed(const Door& a_d, const Vec3& a_a, const Vec3& a_b, float& a_t) {
        if (!a_d.leaf) return false;
        const float dx = a_b.x - a_a.x, dy = a_b.y - a_a.y, ex = a_d.bx - a_d.ax, ey = a_d.by - a_d.ay, den = Cross2(dx, dy, ex, ey); if (K::Abs(den) < 1e-9f) return false;
        const float t = Cross2(a_d.ax - a_a.x, a_d.ay - a_a.y, ex, ey) / den, u = Cross2(a_d.ax - a_a.x, a_d.ay - a_a.y, dx, dy) / den;
        if (t < 0.0f || t > 1.0f || u < 0.0f || u > 1.0f) return false;
        a_t = t; return true;
    }

    template <EnvContract V>
    [[nodiscard]] MFO_HD inline Walk WalkLine(const V& a_v, std::int32_t a_tri, Vec3 a_from, Vec3 a_to, const Walker& a_who) {
        Walk w; w.tri = a_tri; w.end = a_from;
        if (a_tri < 0) return w;
        const float dx = a_to.x - a_from.x, dy = a_to.y - a_from.y, len = K::Hypot(dx, dy);
        if (len < 1e-4f) { w.reached = true; w.zMiss = a_from.z - a_to.z; return w; }
        std::int32_t cur = a_tri; float tcur = 0.0f; const float back = K::Min(0.5f / len, 0.5f); bool seam = false;
        for (int iter = 0; iter < 512; ++iter) {
            const Tri& T = a_v.tris[static_cast<std::size_t>(cur)];
            const Vec3* p[4] = { &a_v.verts[T.v[0]], &a_v.verts[T.v[1]], &a_v.verts[T.v[2]], &a_v.verts[T.v[0]] };
            const float s = Area2(*p[0], *p[1], *p[2]) >= 0.0f ? 1.0f : -1.0f;
            float bt = 1e30f; int bk = -1;
            for (int k = 0; k < 3; ++k) {
                const float nx = s * (p[k + 1]->y - p[k]->y), ny = -s * (p[k + 1]->x - p[k]->x);   // outward
                const float den = dx * nx + dy * ny; if (den <= 1e-9f) continue;
                const float t = ((p[k]->x - a_from.x) * nx + (p[k]->y - a_from.y) * ny) / den;
                if (t < bt) { bt = t; bk = k; }
            }
            const bool closedLeaf = T.door >= 0 && a_v.doors[static_cast<std::size_t>(T.door)].leaf && a_v.doors[static_cast<std::size_t>(T.door)].state != DoorState::Open;
            if (closedLeaf) { float tl; const Vec3 b2{ a_to.x, a_to.y, a_from.z };   // the leaf stands somewhere on this triangle: he stops AT it, the rest of the triangle is floor
                if (q::LeafCrossed(a_v.doors[static_cast<std::size_t>(T.door)], a_from, b2, tl) && tl >= tcur - 1e-4f && tl <= K::Min(bt, 1.0f) + 1e-4f) { const float te = std::max(tcur, tl - 2.0f * back);
                    w.tri = cur; w.door = T.door; w.hit = Edge::Wall; w.end.x = a_from.x + dx * te; w.end.y = a_from.y + dy * te; w.end.z = q::HeightAt(a_v, cur, w.end.x, w.end.y); w.zMiss = w.end.z - a_to.z; if (seam) OntoTri(a_v, w); return w; } }
            if (bk < 0 && q::OutsideBy(a_v, cur, a_to.x, a_to.y) > 1.0f) { w.tri = cur; w.end.x = a_from.x + dx * tcur; w.end.y = a_from.y + dy * tcur; w.end.z = q::HeightAt(a_v, cur, w.end.x, w.end.y); w.zMiss = w.end.z - a_to.z; return w; }   // a degenerate triangle has no way out and does not hold the goal: not reached
            if (bk < 0 || bt >= 1.0f) { w.reached = true; w.tri = cur; w.end = { a_to.x, a_to.y, q::HeightAt(a_v, cur, a_to.x, a_to.y) }; if (seam) OntoTri(a_v, w); w.zMiss = w.end.z - a_to.z; return w; }
            bt = std::max(bt, tcur);
            const Edge kind = T.kind[bk]; const std::int32_t n = T.nb[bk];
            bool cross = kind == Edge::Walk && n >= 0;
            if (cross) { const Tri& N = a_v.tris[static_cast<std::size_t>(n)];
                if (a_who.large && (N.flags & kTriNoLarge)) cross = false;
                else if (N.door >= 0 && !a_v.doors[static_cast<std::size_t>(N.door)].leaf && a_v.doors[static_cast<std::size_t>(N.door)].state != DoorState::Open) { cross = false; w.door = N.door; } }
            if (!cross) { const float te = std::max(tcur, bt - back); w.tri = cur; w.hit = kind; w.hitTri = cur; w.hitEdge = static_cast<std::int8_t>(bk);
                w.end.x = a_from.x + dx * te; w.end.y = a_from.y + dy * te; w.end.z = q::HeightAt(a_v, cur, w.end.x, w.end.y); if (seam) OntoTri(a_v, w); w.zMiss = w.end.z - a_to.z; return w; }
            cur = n; tcur = bt; seam = true;
        }
        w.tri = cur; w.end.x = a_from.x + dx * tcur; w.end.y = a_from.y + dy * tcur; w.end.z = q::HeightAt(a_v, cur, w.end.x, w.end.y); OntoTri(a_v, w); w.zMiss = w.end.z - a_to.z;
        return w;
    }

    template <EnvContract V, ScratchContract S>
    [[nodiscard]] MFO_HD inline Sight CastRay(const V& a_v, Vec3 a_from, Vec3 a_to, S& a_s, const SightTuning& a_t, float a_endMargin) {
        Sight out;
        const auto* const SO = a_t.solids ? SolidsOf(a_v) : nullptr;   // the real shapes, when the switch is on and the view has them
        const auto* const G = GridOf(a_v); if (!SO && (!G || G->nx <= 0)) return out;
        const float dx = a_to.x - a_from.x, dy = a_to.y - a_from.y, dz = a_to.z - a_from.z, len2d = K::Hypot(dx, dy);
        const float len3 = K::Sqrt(dx * dx + dy * dy + dz * dz), tEnd = len3 > 1e-3f ? 1.0f - a_endMargin / len3 : 1.0f;   // past tEnd the ray is inside the target's own margin
        auto block = [&](Blocker by, float t) { if (out.clear || t < out.t) { out.clear = false; out.by = by; out.t = t; } };
        // closed doors: the door stands on its triangle, wallH high
        for (const Door& d : a_v.doors) { if (d.state == DoorState::Open || d.tri < 0) continue;
            if (d.leaf) { const float ex = d.bx - d.ax, ey = d.by - d.ay, den = Cross2(dx, dy, ex, ey); if (K::Abs(den) < 1e-9f) continue;
                const float t = Cross2(d.ax - a_from.x, d.ay - a_from.y, ex, ey) / den, u = Cross2(d.ax - a_from.x, d.ay - a_from.y, dx, dy) / den;
                if (t > 0.0f && t < tEnd && u >= 0.0f && u <= 1.0f) { const float rz = a_from.z + t * dz; if (rz >= d.z0 - a_t.wallBelow && rz <= d.z1) block(Blocker::Door, t); }
                continue; }
            const Tri& T = a_v.tris[static_cast<std::size_t>(d.tri)]; const Vec3* p[4] = { &a_v.verts[T.v[0]], &a_v.verts[T.v[1]], &a_v.verts[T.v[2]], &a_v.verts[T.v[0]] };
            for (int k = 0; k < 3; ++k) { const float ex = p[k + 1]->x - p[k]->x, ey = p[k + 1]->y - p[k]->y, den = Cross2(dx, dy, ex, ey); if (K::Abs(den) < 1e-9f) continue;
                const float t = Cross2(p[k]->x - a_from.x, p[k]->y - a_from.y, ex, ey) / den, u = Cross2(p[k]->x - a_from.x, p[k]->y - a_from.y, dx, dy) / den;
                if (t <= 0.0f || t >= tEnd || u < 0.0f || u > 1.0f) continue;
                const float ez = p[k]->z + u * (p[k + 1]->z - p[k]->z), rz = a_from.z + t * dz;
                if (rz >= ez - a_t.wallBelow && rz <= ez + a_t.wallH) { block(Blocker::Door, t); break; } } }
        if (!out.clear) return out;
        if (SO) {   // the whole truth beside the doors: no wall raised on the mesh, no floor of the mesh, no gap rule. And no end margin: that is the mesh's and the doors' (KSolids.h)
            SolidStack k; SolidHit h; const bool hit = q::WalkSolids(*SO, q::SolidRayOf(a_from, a_to), a_t.anyHit, k, h); if (k.full) a_s.solidDeep = true; if (hit) block(SolidInstanceOf(SO->rows[static_cast<std::size_t>(h.row)]) == kSolidLand ? Blocker::Terrain : Blocker::Solid, h.t);
            return out;
        }
        const auto& g = *G;
        if (a_t.walls && len2d > 1e-3f && !a_v.walls.empty()) {
            a_s.cross.clear(); bool face = false; float faceT = 1.0f;
            WalkCells(g, a_from.x, a_from.y, a_to.x, a_to.y, [&](int c) {
                for (std::uint32_t i = g.wallStart[static_cast<std::size_t>(c)]; i < g.wallStart[static_cast<std::size_t>(c) + 1]; ++i) {
                    const Wall& w = a_v.walls[g.wallItems[i]]; const float ex = w.bx - w.ax, ey = w.by - w.ay, den = Cross2(dx, dy, ex, ey); if (K::Abs(den) < 1e-9f) continue;
                    const float t = Cross2(w.ax - a_from.x, w.ay - a_from.y, ex, ey) / den, u = Cross2(w.ax - a_from.x, w.ay - a_from.y, dx, dy) / den;
                    if (t <= 0.0f || t >= tEnd || u < 0.0f || u > 1.0f) continue;
                    const float ez = w.az + u * (w.bz - w.az), rz = a_from.z + t * dz;
                    if (rz < ez + w.lo || rz > ez + w.hi) continue;
                    if (w.kind == WallKind::Face) { face = true; faceT = K::Min(faceT, t); continue; }
                    a_s.cross.push_back({ t, Cross2(ex, ey, dx, dy) < 0.0f });   // the interior is on the left of a -> b: he leaves it when he heads to its right
                }
                return false; });
            if (face) block(Blocker::Face, faceT);
            if (!a_s.cross.empty()) {
                Kern::Sort(a_s.cross.data(), Kern::Count(a_s.cross), [](const WallCross& a, const WallCross& b) { return a.t < b.t || (a.t == b.t && a.leaving && !b.leaving); });
                const float gap = (a_v.interior ? a_t.gapU : a_t.gapExteriorU) / len2d;
                for (std::size_t i = 0; i < Kern::Count(a_s.cross); ++i) { if (!a_s.cross[i].leaving) continue;
                    bool back = false; for (std::size_t j = i + 1; j < Kern::Count(a_s.cross) && a_s.cross[j].t - a_s.cross[i].t < gap; ++j) if (!a_s.cross[j].leaving) { back = true; break; }
                    if (!back) { block(Blocker::Wall, a_s.cross[i].t); break; } }
            }
        }
        if (!out.clear) return out;
        if (a_t.terrain) {
            const float zlo = K::Min(a_from.z, a_to.z) - 1.0f, zhi = std::max(a_from.z, a_to.z) + 1.0f;
            WalkCells(g, a_from.x, a_from.y, a_to.x, a_to.y, [&](int c) {
                for (std::uint32_t i = g.triStart[static_cast<std::size_t>(c)]; i < g.triStart[static_cast<std::size_t>(c) + 1]; ++i) {
                    const Tri& T = a_v.tris[g.triItems[i]]; const Vec3& a = a_v.verts[T.v[0]]; const Vec3& b = a_v.verts[T.v[1]]; const Vec3& cc = a_v.verts[T.v[2]];
                    if ((a.z < zlo && b.z < zlo && cc.z < zlo) || (a.z > zhi && b.z > zhi && cc.z > zhi)) continue;
                    float t; if (!SegTri(a_from, a_to, a, b, cc, t)) continue;
                    if (t >= tEnd) { float nz = Cross2(b.x - a.x, b.y - a.y, cc.x - a.x, cc.y - a.y), nx = (b.y - a.y) * (cc.z - a.z) - (b.z - a.z) * (cc.y - a.y), ny = (b.z - a.z) * (cc.x - a.x) - (b.x - a.x) * (cc.z - a.z);
                        if (nz < 0.0f) { nx = -nx; ny = -ny; nz = -nz; } if (dx * nx + dy * ny + dz * nz <= 0.0f) continue; }   // from above, at his feet: the floor he stands on
                    block(Blocker::Terrain, t); return true;
                }
                return false; });
        }
        return out;
    }

    // ── the kernel entry ──
    // false = the crossing list refused a row (its capacity is ViewK::crossCap: a view that did not come from KernelViewOf) or the solids' tree is deeper than its
    // stack (a tree Env::Invalid did not see). a_out is then no answer.
    template <EnvContract V>
    [[nodiscard]] MFO_HD inline bool TryCastRay(const V& a_v, Vec3 a_from, Vec3 a_to, ScratchK& a_s, Sight& a_out, const SightTuning& a_t, float a_endMargin) {
        a_s.DropFlags();
        a_out = q::CastRay(a_v, a_from, a_to, a_s, a_t, a_endMargin);
        return !a_s.Overflowed();
    }

}
