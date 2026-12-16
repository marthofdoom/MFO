// tools/gpu/probe/RayK.h -- G0 probe (d): native/iaus/EnvQuery.cpp's CastRay and NearestTri COPIED into the kernel subset (flat POD views,
// no heap, no std::, a fixed-capacity crossing list with a loud overflow flag), so one text runs on the host (g++) and the device (hipcc).
// Not called by the sim or the DLL: it measures what a ray costs on the GPU before G2..G9 build on it. The operations are the original's,
// in its order. Two deliberate differences, both named in the probe's output: std::hypot -> K::Hypot (glibc's hypotf is not on the device),
// and std::sort of the crossings -> an insertion sort under the same comparator (elements it calls equal are identical in what is read).
#pragma once
#include "KMath.h"

namespace RK {

    struct V3 { float x, y, z; };
    struct Tri { std::uint32_t v[3]; };
    struct Wall { float ax, ay, az, bx, by, bz, lo, hi; std::uint32_t face; };
    struct Door { std::int32_t tri; std::uint32_t open, leaf; float ax, ay, bx, by, z0, z1; };
    struct Grid { float x0, y0, cell; int nx, ny; const std::uint32_t *triStart, *triItems, *wallStart, *wallItems; };
    struct View { const V3* verts; const Tri* tris; const Door* doors; int nDoors; const Wall* walls; int nWalls; Grid g; int interior; };
    struct Tuning { float gapU, gapExteriorU, wallH, wallBelow; int terrain, walls; };
    struct Sight { std::uint32_t clear, by; float t; std::uint32_t overflow; };   // by: 0 none 1 wall 2 face 3 terrain 4 door (EQ::Blocker)
    inline constexpr int kCross = 64;

    MFO_HD inline float Cross2(float ax, float ay, float bx, float by) { return ax * by - ay * bx; }
    MFO_HD inline float Area2(const V3& a, const V3& b, const V3& c) { return Cross2(b.x - a.x, b.y - a.y, c.x - a.x, c.y - a.y); }
    MFO_HD inline int ClampI(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
    MFO_HD inline float ClampF(float v, float lo, float hi) { return v < lo ? lo : (hi < v ? hi : v); }
    MFO_HD inline float MinF(float a, float b) { return b < a ? b : a; }
    MFO_HD inline float MaxF(float a, float b) { return a < b ? b : a; }
    MFO_HD inline float Floor(float x) { return __builtin_floorf(x); }
    MFO_HD inline float Ceil(float x) { return __builtin_ceilf(x); }

    MFO_HD inline bool InTri2(const V3& a, const V3& b, const V3& c, float x, float y) {
        const float s = Area2(a, b, c) >= 0.0f ? 1.0f : -1.0f;
        const V3* v[4] = { &a, &b, &c, &a };
        for (int k = 0; k < 3; ++k) {
            const float ex = v[k + 1]->x - v[k]->x, ey = v[k + 1]->y - v[k]->y;
            if (s * Cross2(ex, ey, x - v[k]->x, y - v[k]->y) < -0.05f * K::Sqrt(ex * ex + ey * ey)) return false;
        }
        return true;
    }
    MFO_HD inline float PlaneZ(const V3& a, const V3& b, const V3& c, float x, float y) {
        const float d = Area2(a, b, c);
        if (K::Abs(d) < 1e-6f) return (a.z + b.z + c.z) / 3.0f;
        const float wb = Cross2(x - a.x, y - a.y, c.x - a.x, c.y - a.y) / d, wc = Cross2(b.x - a.x, b.y - a.y, x - a.x, y - a.y) / d;
        return a.z + wb * (b.z - a.z) + wc * (c.z - a.z);
    }
    MFO_HD inline void ClosestOnSeg(const V3& a, const V3& b, float x, float y, float& ox, float& oy) {
        const float ex = b.x - a.x, ey = b.y - a.y, l2 = ex * ex + ey * ey;
        const float t = l2 > 1e-9f ? ClampF(((x - a.x) * ex + (y - a.y) * ey) / l2, 0.0f, 1.0f) : 0.0f;
        ox = a.x + t * ex; oy = a.y + t * ey;
    }
    MFO_HD inline bool SegTri(const V3& a, const V3& b, const V3& p0, const V3& p1, const V3& p2, float& tOut) {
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

    // EnvQuery.cpp WalkCells, as a resumable cursor (no lambda through a template on the device)
    struct Cells {
        int cx, cy, ex, ey, sx, sy, guard; float tx, ty, stepx, stepy; bool done;
        MFO_HD Cells(const Grid& g, float ax, float ay, float bx, float by) {
            done = g.nx <= 0 || g.ny <= 0; if (done) { cx = cy = ex = ey = sx = sy = guard = 0; tx = ty = stepx = stepy = 0; return; }
            cx = ClampI(static_cast<int>(Floor((ax - g.x0) / g.cell)), 0, g.nx - 1); cy = ClampI(static_cast<int>(Floor((ay - g.y0) / g.cell)), 0, g.ny - 1);
            ex = ClampI(static_cast<int>(Floor((bx - g.x0) / g.cell)), 0, g.nx - 1); ey = ClampI(static_cast<int>(Floor((by - g.y0) / g.cell)), 0, g.ny - 1);
            const float dx = bx - ax, dy = by - ay;
            sx = dx > 0.0f ? 1 : -1; sy = dy > 0.0f ? 1 : -1;
            const float invx = K::Abs(dx) > 1e-9f ? 1.0f / K::Abs(dx) : 1e30f, invy = K::Abs(dy) > 1e-9f ? 1.0f / K::Abs(dy) : 1e30f;
            tx = (dx > 0.0f ? (g.x0 + static_cast<float>(cx + 1) * g.cell - ax) : (ax - (g.x0 + static_cast<float>(cx) * g.cell))) * invx;
            ty = (dy > 0.0f ? (g.y0 + static_cast<float>(cy + 1) * g.cell - ay) : (ay - (g.y0 + static_cast<float>(cy) * g.cell))) * invy;
            stepx = g.cell * invx; stepy = g.cell * invy; guard = g.nx + g.ny + 4;
        }
        // the cell to visit now, -1 = the walk is over
        MFO_HD int Cur(const Grid& g) const { return done || guard <= 0 ? -1 : cy * g.nx + cx; }
        MFO_HD void Next(const Grid& g) {
            --guard;
            if (cx == ex && cy == ey) { done = true; return; }
            if (tx < ty) { if (cx == ex) { if (cy == ey) { done = true; return; } cy += sy; ty += stepy; } else { cx += sx; tx += stepx; } }
            else         { if (cy == ey) { if (cx == ex) { done = true; return; } cx += sx; tx += stepx; } else { cy += sy; ty += stepy; } }
            if (cx < 0 || cy < 0 || cx >= g.nx || cy >= g.ny) done = true;
        }
    };

    MFO_HD inline Sight CastRay(const View& a_v, V3 a_from, V3 a_to, const Tuning& a_t, float a_endMargin) {
        Sight out{ 1u, 0u, 1.0f, 0u };
        if (a_v.g.nx <= 0) return out;
        const Grid& g = a_v.g;
        const float dx = a_to.x - a_from.x, dy = a_to.y - a_from.y, dz = a_to.z - a_from.z, len2d = K::Hypot(dx, dy);
        const float len3 = K::Sqrt(dx * dx + dy * dy + dz * dz), tEnd = len3 > 1e-3f ? 1.0f - a_endMargin / len3 : 1.0f;
        auto block = [&](std::uint32_t by, float t) { if (out.clear || t < out.t) { out.clear = 0u; out.by = by; out.t = t; } };
        for (int di = 0; di < a_v.nDoors; ++di) { const Door& d = a_v.doors[di]; if (d.open || d.tri < 0) continue;
            if (d.leaf) { const float ex = d.bx - d.ax, ey = d.by - d.ay, den = Cross2(dx, dy, ex, ey); if (K::Abs(den) < 1e-9f) continue;
                const float t = Cross2(d.ax - a_from.x, d.ay - a_from.y, ex, ey) / den, u = Cross2(d.ax - a_from.x, d.ay - a_from.y, dx, dy) / den;
                if (t > 0.0f && t < tEnd && u >= 0.0f && u <= 1.0f) { const float rz = a_from.z + t * dz; if (rz >= d.z0 - a_t.wallBelow && rz <= d.z1) block(4u, t); }
                continue; }
            const Tri& T = a_v.tris[d.tri]; const V3* p[4] = { &a_v.verts[T.v[0]], &a_v.verts[T.v[1]], &a_v.verts[T.v[2]], &a_v.verts[T.v[0]] };
            for (int k = 0; k < 3; ++k) { const float ex = p[k + 1]->x - p[k]->x, ey = p[k + 1]->y - p[k]->y, den = Cross2(dx, dy, ex, ey); if (K::Abs(den) < 1e-9f) continue;
                const float t = Cross2(p[k]->x - a_from.x, p[k]->y - a_from.y, ex, ey) / den, u = Cross2(p[k]->x - a_from.x, p[k]->y - a_from.y, dx, dy) / den;
                if (t <= 0.0f || t >= tEnd || u < 0.0f || u > 1.0f) continue;
                const float ez = p[k]->z + u * (p[k + 1]->z - p[k]->z), rz = a_from.z + t * dz;
                if (rz >= ez - a_t.wallBelow && rz <= ez + a_t.wallH) { block(4u, t); break; } } }
        if (!out.clear) return out;
        if (a_t.walls && len2d > 1e-3f && a_v.nWalls > 0) {
            float ct[kCross]; std::uint32_t cl[kCross]; int n = 0; bool face = false; float faceT = 1.0f;
            for (Cells w(g, a_from.x, a_from.y, a_to.x, a_to.y); w.Cur(g) >= 0; w.Next(g)) { const int c = w.Cur(g);
                for (std::uint32_t i = g.wallStart[c]; i < g.wallStart[c + 1]; ++i) {
                    const Wall& wl = a_v.walls[g.wallItems[i]]; const float ex = wl.bx - wl.ax, ey = wl.by - wl.ay, den = Cross2(dx, dy, ex, ey); if (K::Abs(den) < 1e-9f) continue;
                    const float t = Cross2(wl.ax - a_from.x, wl.ay - a_from.y, ex, ey) / den, u = Cross2(wl.ax - a_from.x, wl.ay - a_from.y, dx, dy) / den;
                    if (t <= 0.0f || t >= tEnd || u < 0.0f || u > 1.0f) continue;
                    const float ez = wl.az + u * (wl.bz - wl.az), rz = a_from.z + t * dz;
                    if (rz < ez + wl.lo || rz > ez + wl.hi) continue;
                    if (wl.face) { face = true; faceT = MinF(faceT, t); continue; }
                    if (n == kCross) { out.overflow = 1u; continue; }   // LOUD: the caller refuses a ray whose list overflowed
                    ct[n] = t; cl[n] = Cross2(ex, ey, dx, dy) < 0.0f ? 1u : 0u; ++n;
                } }
            if (face) block(2u, faceT);
            if (n > 0) {
                for (int i = 1; i < n; ++i) { const float t = ct[i]; const std::uint32_t l = cl[i]; int j = i - 1;   // insertion sort, std::sort's comparator
                    while (j >= 0 && (t < ct[j] || (t == ct[j] && l && !cl[j]))) { ct[j + 1] = ct[j]; cl[j + 1] = cl[j]; --j; }
                    ct[j + 1] = t; cl[j + 1] = l; }
                const float gap = (a_v.interior ? a_t.gapU : a_t.gapExteriorU) / len2d;
                for (int i = 0; i < n; ++i) { if (!cl[i]) continue;
                    bool back = false; for (int j = i + 1; j < n && ct[j] - ct[i] < gap; ++j) if (!cl[j]) { back = true; break; }
                    if (!back) { block(1u, ct[i]); break; } }
            }
        }
        if (!out.clear) return out;
        if (a_t.terrain) {
            const float zlo = MinF(a_from.z, a_to.z) - 1.0f, zhi = MaxF(a_from.z, a_to.z) + 1.0f;
            bool stop = false;
            for (Cells w(g, a_from.x, a_from.y, a_to.x, a_to.y); !stop && w.Cur(g) >= 0; w.Next(g)) { const int c = w.Cur(g);
                for (std::uint32_t i = g.triStart[c]; i < g.triStart[c + 1]; ++i) {
                    const Tri& T = a_v.tris[g.triItems[i]]; const V3& a = a_v.verts[T.v[0]]; const V3& b = a_v.verts[T.v[1]]; const V3& cc = a_v.verts[T.v[2]];
                    if ((a.z < zlo && b.z < zlo && cc.z < zlo) || (a.z > zhi && b.z > zhi && cc.z > zhi)) continue;
                    float t; if (!SegTri(a_from, a_to, a, b, cc, t)) continue;
                    if (t >= tEnd) { float nz = Cross2(b.x - a.x, b.y - a.y, cc.x - a.x, cc.y - a.y), nx = (b.y - a.y) * (cc.z - a.z) - (b.z - a.z) * (cc.y - a.y), ny = (b.z - a.z) * (cc.x - a.x) - (b.x - a.x) * (cc.z - a.z);
                        if (nz < 0.0f) { nx = -nx; ny = -ny; nz = -nz; } if (dx * nx + dy * ny + dz * nz <= 0.0f) continue; }
                    block(3u, t); stop = true; break;
                } }
        }
        return out;
    }

    MFO_HD inline std::int32_t NearestTri(const View& a_v, V3 a_p, float a_maxDist, V3& a_on) {
        if (a_v.g.nx <= 0) return -1;
        const Grid& g = a_v.g;
        const int cx = ClampI(static_cast<int>(Floor((a_p.x - g.x0) / g.cell)), 0, g.nx - 1), cy = ClampI(static_cast<int>(Floor((a_p.y - g.y0) / g.cell)), 0, g.ny - 1);
        const int rings = static_cast<int>(Ceil(a_maxDist / g.cell)) + 1;
        std::int32_t best = -1; float bd = a_maxDist;
        for (int r = 0; r <= rings; ++r) {
            if (best >= 0 && static_cast<float>(r - 1) * g.cell > bd) break;
            for (int y = cy - r; y <= cy + r; ++y) { if (y < 0 || y >= g.ny) continue;
                for (int x = cx - r; x <= cx + r; ++x) { if (x < 0 || x >= g.nx) continue; const int ax = x - cx < 0 ? cx - x : x - cx, ay = y - cy < 0 ? cy - y : y - cy; if ((ax > ay ? ax : ay) != r) continue;
                    const int c = y * g.nx + x;
                    for (std::uint32_t i = g.triStart[c]; i < g.triStart[c + 1]; ++i) {
                        const Tri& t = a_v.tris[g.triItems[i]]; const V3& a = a_v.verts[t.v[0]]; const V3& b = a_v.verts[t.v[1]]; const V3& cc = a_v.verts[t.v[2]];
                        float px = a_p.x, py = a_p.y;
                        if (!InTri2(a, b, cc, px, py)) { float bx = 0, by = 0, bb = 1e30f; const V3* v[4] = { &a, &b, &cc, &a };
                            for (int k = 0; k < 3; ++k) { float ox, oy; ClosestOnSeg(*v[k], *v[k + 1], a_p.x, a_p.y, ox, oy); const float d2 = (ox - a_p.x) * (ox - a_p.x) + (oy - a_p.y) * (oy - a_p.y); if (d2 < bb) { bb = d2; bx = ox; by = oy; } }
                            px = bx; py = by; }
                        const float pz = PlaneZ(a, b, cc, px, py), dz = 2.0f * (pz - a_p.z);
                        const float d = K::Sqrt((px - a_p.x) * (px - a_p.x) + (py - a_p.y) * (py - a_p.y) + dz * dz);
                        if (d < bd || (d == bd && best >= 0 && static_cast<std::int32_t>(g.triItems[i]) < best)) { bd = d; best = static_cast<std::int32_t>(g.triItems[i]);
                            const float gx = (a.x + b.x + cc.x) / 3.0f, gy = (a.y + b.y + cc.y) / 3.0f, gl = MaxF(1.0f, K::Hypot(gx - px, gy - py)), in = MinF(0.5f, gl);
                            a_on.x = px + (gx - px) / gl * in; a_on.y = py + (gy - py) / gl * in; a_on.z = PlaneZ(a, b, cc, a_on.x, a_on.y); }
                    }
                } }
        }
        return best;
    }

}
