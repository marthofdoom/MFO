#pragma once
// native/iaus/kernel/KSolids.h -- A RAY AGAINST THE REAL SHAPES OF A PLACE, in the KERNEL SUBSET (real-cover plan 1.4 to 1.6, slice RC-S3).
// The tree and its rows are kernel/KEnv.h's SolidNode / SolidRow, built by Env::BuildSolids (iaus/EnvQuery.cpp). One text for the DLL, the simulator and the card.
//   NearestSolid   the first thing the ray meets (the smallest t; of two rows at the same t the lower one). q::CastRay's answer with SightTuning::solids.
//   AnySolid       is anything in the way? Stops at the first row it finds. The same verdict as NearestSolid, never the same row.
// WHAT COUNTS AS A HIT (HitsRow, the one test, for every row and every caller): SegTri's hit, at a t inside the row's own box grown by kSolidPad, and either before
// tEnd or on a floor met from below (EnvQuery.h CastRay's rule on the end margin: a wall or a floor from above beside the target is his own cover, a floor between is not).
// WHY THE TREE CANNOT MISS A ROW: a node's box holds the grown boxes of its rows, and Slab's float arithmetic is monotone in the box (one subtraction, one product,
// min and max). So a t inside a row's box is inside every box above it, bit for bit, and a box is left out only when it starts AFTER the best t so far.
// The tree and a loop over all rows give the same row and the same t: tools/iaus_harness/solid_rows.cpp and tools/gpu/raycheck/solidcheck.cpp compare them.
// NO heap, no recursion: an explicit stack of kSolidStack nodes, the caller's own (a local where the walk is, never a member of the scratch: KEnv.h solidDeep). A deeper tree sets SolidStack::full, and the answer is void.
// TO CHANGE WHAT STOPS A RAY: kSightLayers below. The exporter's own list is tools/envextract/nifcol.py SOLID_LAYERS: change both.
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KEnv.h"
#include "iaus/kernel/KList.h"

#include <cstddef>
#include <cstdint>

namespace MFO::Iaus::Env {

    // THE COLLISION LAYERS THAT STOP A LOOK, by RE::COL_LAYER's numbers: Static, AnimStatic, Trees, Props, Terrain, Ground. One table for the game's own cover rays
    // (native/Sightline.cpp kCover is made of it and checks the numbers against the enum) and for the shapes here (BuildSolids asks StopsSight).
    inline constexpr std::uint8_t kSightLayers[] = { 1, 2, 9, 10, 13, 17 };
    inline constexpr std::uint8_t kLandLayer = 13;   // the terrain's own rows
    [[nodiscard]] MFO_HD constexpr std::uint64_t SightLayerBits() { std::uint64_t b = 0; for (const std::uint8_t l : kSightLayers) b |= std::uint64_t{ 1 } << l; return b; }
    [[nodiscard]] MFO_HD constexpr bool StopsSight(std::uint32_t a_layer) { return a_layer < 64 && ((SightLayerBits() >> a_layer) & 1u) != 0; }

    [[nodiscard]] MFO_HD constexpr std::uint32_t SolidLayerOf(const SolidRow& a_r) { return a_r.what & 0xFFu; }
    [[nodiscard]] MFO_HD constexpr std::uint32_t SolidInstanceOf(const SolidRow& a_r) { return a_r.what >> 8; }   // BuildSolids' own number, kSolidLand = terrain

    inline constexpr float kSolidPad = 0.5f;       // units a row's box is grown by. Larger than the rounding of a corner 260,000 units out (1/64) and of t on it
    inline constexpr float kSolidFloorUp = 0.5f;   // a row whose normal points up or down by this share or more (60 degrees at most from level) is a floor or a ceiling. ASSUMPTION

    inline constexpr float kSolidFirst = 1e-4f, kSolidLast = 1.0f - 1e-4f;   // SegTri takes hits between these alone: a box outside holds none (a ray 1e30 long would else open every box)

    struct SolidHit { float t = 1.0f; std::int32_t row = -1; };

}

namespace MFO::Iaus::Env::q {

        [[nodiscard]] MFO_HD inline bool SegTri(const Vec3& a, const Vec3& b, const Vec3& p0, const Vec3& p1, const Vec3& p2, float& tOut);   // kernel/KEnvQuery.h (included below)

        [[nodiscard]] MFO_HD constexpr float Lower(float a, float b) { return b < a ? b : a; }
        [[nodiscard]] MFO_HD constexpr float Higher(float a, float b) { return b > a ? b : a; }
        // A row's own box: the builder's node boxes are the lowest and the highest of these.
        MFO_HD constexpr void SolidBox(const SolidRow& r, float (&lo)[3], float (&hi)[3]) {
            lo[0] = Lower(r.a.x, Lower(r.b.x, r.c.x)) - kSolidPad; lo[1] = Lower(r.a.y, Lower(r.b.y, r.c.y)) - kSolidPad; lo[2] = Lower(r.a.z, Lower(r.b.z, r.c.z)) - kSolidPad;
            hi[0] = Higher(r.a.x, Higher(r.b.x, r.c.x)) + kSolidPad; hi[1] = Higher(r.a.y, Higher(r.b.y, r.c.y)) + kSolidPad; hi[2] = Higher(r.a.z, Higher(r.b.z, r.c.z)) + kSolidPad;
        }

        struct SolidRay { Vec3 a, b; float dx, dy, dz, ix, iy, iz, tEnd; };
        [[nodiscard]] MFO_HD inline SolidRay SolidRayOf(const Vec3& a, const Vec3& b, float tEnd) {
            SolidRay r; r.a = a; r.b = b; r.dx = b.x - a.x; r.dy = b.y - a.y; r.dz = b.z - a.z; r.tEnd = tEnd;
            const auto inv = [](float d) { return K::Abs(d) > 1e-30f ? 1.0f / d : 1e30f; };   // never infinite: 0 * inf has no answer
            r.ix = inv(r.dx); r.iy = inv(r.dy); r.iz = inv(r.dz); return r;
        }
        // Where the ray's line is inside the box: from tn to tf. false = nowhere a hit can be, up to tMax.
        [[nodiscard]] MFO_HD inline bool Slab(const SolidRay& r, const float (&lo)[3], const float (&hi)[3], float tMax, float& tn, float& tf) {
            const float x0 = (lo[0] - r.a.x) * r.ix, x1 = (hi[0] - r.a.x) * r.ix, y0 = (lo[1] - r.a.y) * r.iy, y1 = (hi[1] - r.a.y) * r.iy, z0 = (lo[2] - r.a.z) * r.iz, z1 = (hi[2] - r.a.z) * r.iz;
            tn = Higher(Higher(Lower(x0, x1), Lower(y0, y1)), Lower(z0, z1)); tf = Lower(Lower(Higher(x0, x1), Higher(y0, y1)), Higher(z0, z1));
            return tn <= tf && tn <= tMax && tf > kSolidFirst && tn < kSolidLast;
        }
        [[nodiscard]] MFO_HD inline bool HitsRow(const SolidRay& r, const SolidRow& w, float& t) {
            float at; if (!SegTri(r.a, r.b, w.a, w.b, w.c, at)) return false;
            float lo[3], hi[3], tn, tf; SolidBox(w, lo, hi); if (!Slab(r, lo, hi, 1.0f, tn, tf) || !(at >= tn && at <= tf)) return false;   // a ray along the row's plane: rounding can put its t anywhere
            if (!(at < r.tEnd)) {   // in the target's margin: only a floor met from below
                const float ux = w.b.x - w.a.x, uy = w.b.y - w.a.y, uz = w.b.z - w.a.z, vx = w.c.x - w.a.x, vy = w.c.y - w.a.y, vz = w.c.z - w.a.z;
                float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx; if (nz < 0.0f) { nx = -nx; ny = -ny; nz = -nz; }
                if (nz < kSolidFloorUp * K::Sqrt(nx * nx + ny * ny + nz * nz) || !(r.dx * nx + r.dy * ny + r.dz * nz > 0.0f)) return false;
            }
            t = at; return true;
        }

        // The walk. a_any: stop at the first row that counts. Nearer child first; a node's box is asked again when its turn comes, for the best t may have moved.
        template <SolidsContract S>
        [[nodiscard]] MFO_HD inline bool WalkSolids(const S& s, const SolidRay& r, bool a_any, SolidStack& k, SolidHit& h) {
            h = SolidHit{}; k.n = 0; const float whole = r.a.x + r.a.y + r.a.z + r.b.x + r.b.y + r.b.z;
            if (s.nodes.empty() || !(whole - whole == 0.0f)) return false;   // a point that is no point sees nothing and is stopped by nothing, as with the mesh's walls
            std::uint32_t cur = 0;
            for (;;) {
                const SolidNode& n = s.nodes[cur]; float tn, tf; bool down = false;
                if (Slab(r, n.lo, n.hi, h.t, tn, tf)) {
                    if (n.count) {
                        for (std::uint32_t i = n.at; i < n.at + n.count; ++i) { float t; if (!HitsRow(r, s.rows[i], t)) continue;
                            if (h.row < 0 || t < h.t || (t == h.t && static_cast<std::int32_t>(i) < h.row)) { h.t = t; h.row = static_cast<std::int32_t>(i); } if (a_any) return true; }
                    } else {
                        const SolidNode& a = s.nodes[n.at]; const SolidNode& b = s.nodes[n.at + 1]; float an, af, bn, bf; const bool ia = Slab(r, a.lo, a.hi, h.t, an, af), ib = Slab(r, b.lo, b.hi, h.t, bn, bf);
                        if (ia && ib) { const bool bFirst = bn < an; if (k.n >= kSolidStack) { k.full = true; return false; } k.at[k.n++] = bFirst ? n.at : n.at + 1; cur = bFirst ? n.at + 1 : n.at; down = true; }
                        else if (ia || ib) { cur = ia ? n.at : n.at + 1; down = true; }
                    }
                }
                if (down) continue;
                if (k.n == 0) return h.row >= 0;
                cur = k.at[--k.n];
            }
        }

}

namespace MFO::Iaus::Env {

    // a_tEnd: the share of the way where the target's own margin begins (1 = none). k.full after a call = void: check it.
    template <SolidsContract S>
    [[nodiscard]] MFO_HD inline bool NearestSolid(const S& a_s, const Vec3& a_from, const Vec3& a_to, float a_tEnd, SolidStack& a_k, SolidHit& a_hit) { return q::WalkSolids(a_s, q::SolidRayOf(a_from, a_to, a_tEnd), false, a_k, a_hit); }
    template <SolidsContract S>
    [[nodiscard]] MFO_HD inline bool AnySolid(const S& a_s, const Vec3& a_from, const Vec3& a_to, float a_tEnd, SolidStack& a_k) { SolidHit h; return q::WalkSolids(a_s, q::SolidRayOf(a_from, a_to, a_tEnd), true, a_k, h); }

}

#include "iaus/kernel/KEnvQuery.h"   // SegTri's body. Last on purpose: that header needs the names above
