#pragma once
// native/iaus/kernel/KPath.h -- THE ROUTE SEARCH in the KERNEL SUBSET (GPU slice G5a, Docs/research/2026-12/gpu-g5-plan.md 2 to 5): the heap, the
// funnel and FindPath's body. iaus/EnvQuery.h is the contract, iaus/PathSearch.cpp tells how the search works and is one call of this text with the
// DLL's own types.
// MOVED, NOT REWRITTEN from iaus/PathSearch.cpp (_agentlogs/mfo/gpu-g5a-scripts/gen_env.py). The spelling changes are KEnvQuery.h's, plus: the
// standard heap -> Kern::HeapPush / HeapPop (two equal nodes are the same node, so the pops come in the same order); growing the search memory
// asks whether the list took it (Kern::Assign / Resize: always yes on the host).
// WHO ANSWERS TriAt AND WalkLine is the caller's `ops`: the host's HostOps (iaus/EnvQuery.h) calls the out-of-line functions, which the profile
// build counts; KernelOps below calls the templates.
// THE KERNEL ENTRY: TryFindPath. false = a list refused an element: the path is void, fail the job. Whether there is a path is a_found.
// TO CHANGE a cost: PathTuning (kernel/KEnv.h).
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KEnv.h"
#include "iaus/kernel/KEnvQuery.h"
#include "iaus/kernel/KList.h"
#include "iaus/kernel/KPrune.h"   // Prune::ClampStd

#include <algorithm>   // std::max / std::min: constexpr, so host and device
#include <cstddef>
#include <cstdint>

namespace MFO::Iaus::Env::path {

        [[nodiscard]] MFO_HD inline float Dist(const Vec3& a, const Vec3& b) { return K::Sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }
        [[nodiscard]] MFO_HD inline float Cross2(const Vec3& o, const Vec3& a, const Vec3& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); }   // > 0: b is left of o -> a
        [[nodiscard]] MFO_HD inline bool  Same2(const Vec3& a, const Vec3& b) { return K::Abs(a.x - b.x) < 1e-3f && K::Abs(a.y - b.y) < 1e-3f; }
        [[nodiscard]] MFO_HD inline float TriMult(const Tri& t, const PathTuning& pt) { float m = 1.0f; if (t.flags & kTriPreferred) m *= pt.preferredMult; if (t.flags & kTriWater) m *= pt.waterMult; return m; }

        constexpr std::uint8_t kOpen = 1, kClosed = 2, kPenal = 4;

        template <EnvGrowsBy<SearchNode> H>
        MFO_HD inline void Push(H& h, SearchNode n) {
            h.push_back(n); Kern::HeapPush(h.data(), Kern::Count(h), [](const SearchNode& a, const SearchNode& b) { return a.f > b.f || (a.f == b.f && a.tri > b.tri); });
        }
        template <EnvGrowsBy<SearchNode> H>
        MFO_HD inline SearchNode Pop(H& h) {
            Kern::HeapPop(h.data(), Kern::Count(h), [](const SearchNode& a, const SearchNode& b) { return a.f > b.f || (a.f == b.f && a.tri > b.tri); });
            const SearchNode n = h.back(); h.pop_back(); return n;
        }

        // The closest point of a triangle to p in x, y (the landing of a drop).
        template <EnvContract V>
        [[nodiscard]] MFO_HD inline Vec3 ClosestIn(const V& v, std::int32_t tri, const Vec3& p) {
            Vec3 on; const Vec3 c = q::Centroid(v, tri);
            const Tri& T = v.tris[static_cast<std::size_t>(tri)]; const Vec3* q[4] = { &v.verts[T.v[0]], &v.verts[T.v[1]], &v.verts[T.v[2]], &v.verts[T.v[0]] };
            const float s = Cross2(*q[0], *q[1], *q[2]) >= 0.0f ? 1.0f : -1.0f; bool in = true;
            for (int k = 0; k < 3; ++k) if (s * Cross2(*q[k], *q[k + 1], p) < 0.0f) { in = false; break; }
            if (in) { on = { p.x, p.y, q::HeightAt(v, tri, p.x, p.y) }; return on; }
            float bb = 1e30f; float bx = c.x, by = c.y;
            for (int k = 0; k < 3; ++k) { const float ex = q[k + 1]->x - q[k]->x, ey = q[k + 1]->y - q[k]->y, l2 = ex * ex + ey * ey;
                const float t = l2 > 1e-9f ? Prune::ClampStd(((p.x - q[k]->x) * ex + (p.y - q[k]->y) * ey) / l2, 0.0f, 1.0f) : 0.0f, ox = q[k]->x + t * ex, oy = q[k]->y + t * ey;
                const float d2 = (ox - p.x) * (ox - p.x) + (oy - p.y) * (oy - p.y); if (d2 < bb) { bb = d2; bx = ox; by = oy; } }
            const float gl = std::max(1.0f, K::Hypot(c.x - bx, c.y - by)), inl = std::min(8.0f, 0.5f * gl);   // a step inside, so he lands ON the triangle
            on.x = bx + (c.x - bx) / gl * inl; on.y = by + (c.y - by) / gl * inl; on.z = q::HeightAt(v, tri, on.x, on.y);
            return on;
        }

        // The funnel over portals[first .. last) from a_from to a_to. Appends the corners after a_from, a_to included.
        template <EnvListOf<FunnelPortal> LP, EnvGrowsBy<PathPoint> LO>
        MFO_HD inline void Funnel(const LP& P, std::size_t first, std::size_t last, const Vec3& a_from, const Vec3& a_to, std::int32_t toTri, Corner endKind, LO& out) {
            const std::size_t n = last - first;   // portal i (1 .. n) is P[first + i - 1], portal n + 1 is the goal
            auto L = [&](std::size_t i) -> const Vec3& { return i == 0 ? a_from : i > n ? a_to : P[first + i - 1].l; };
            auto R = [&](std::size_t i) -> const Vec3& { return i == 0 ? a_from : i > n ? a_to : P[first + i - 1].r; };
            auto triOf = [&](std::size_t i) { return i == 0 || i > n ? toTri : P[first + i - 1].tri; };
            Vec3 apex = a_from, left = a_from, right = a_from; std::size_t ai = 0, li = 0, ri = 0;
            for (std::size_t i = 1, guard = 0; i <= n + 1 && guard < 8 * (n + 2); ++i, ++guard) {
                const Vec3& nl = L(i); const Vec3& nr = R(i);
                if (Cross2(apex, right, nr) >= 0.0f) {                       // the new right end narrows the funnel
                    if (Same2(apex, right) || Cross2(apex, left, nr) < 0.0f) { right = nr; ri = i; }
                    else { out.push_back({ left, triOf(li), Corner::Walk }); apex = left; ai = li; left = right = apex; li = ri = ai; i = ai; continue; }   // it crossed the left side: the left end is a corner
                }
                if (Cross2(apex, left, nl) <= 0.0f) {
                    if (Same2(apex, left) || Cross2(apex, right, nl) > 0.0f) { left = nl; li = i; }
                    else { out.push_back({ right, triOf(ri), Corner::Walk }); apex = right; ai = ri; left = right = apex; li = ri = ai; i = ai; continue; }
                }
            }
            out.push_back({ a_to, toTri, endKind });
        }

    template <EnvContract V, PathQueryContract Q, ScratchContract S, PathContract PathOut, class Ops>
    MFO_HD inline bool FindPath(const V& a_v, const Q& a_q, S& a_s, PathOut& a_out, const PathTuning& a_t, const Ops& a_ops) {
        a_out.Clear();
        const std::size_t n = Kern::Count(a_v.tris);
        if (a_q.fromTri < 0 || a_q.toTri < 0 || static_cast<std::size_t>(a_q.fromTri) >= n || static_cast<std::size_t>(a_q.toTri) >= n) return false;
        // A door's LEAF stands inside its triangle, so the last straight piece of a path (into the goal's triangle, or the whole path when start and
        // goal share one) can cross a leaf the walker cannot open without crossing any edge. -1 = it does not. a_t = where along a -> b the leaf is.
        const auto shutLeaf = [&](std::int32_t tri, const Vec3& a, const Vec3& b, float& t) -> std::int32_t {
            const std::int32_t d = a_v.tris[static_cast<std::size_t>(tri)].door; if (d < 0) return -1;
            const Door& D = a_v.doors[static_cast<std::size_t>(d)]; if (!D.leaf || D.state == DoorState::Open || !q::LeafCrossed(D, a, b, t)) return -1;
            const bool opens = D.state == DoorState::Closed ? a_q.who.opensDoors : (a_q.who.opensDoors && a_q.who.unlocks);
            return opens ? -1 : d;
        };
        if (a_q.fromTri == a_q.toTri) {
            float lt = 0.0f; const std::int32_t sd = shutLeaf(a_q.fromTri, a_q.from, a_q.to, lt);
            if (sd >= 0) {   // BLOCKED: the path ends short of the leaf
                const float len = std::max(1.0f, Dist(a_q.from, a_q.to)), te = std::max(0.0f, lt - 4.0f / len);
                Vec3 at{ a_q.from.x + (a_q.to.x - a_q.from.x) * te, a_q.from.y + (a_q.to.y - a_q.from.y) * te, 0.0f }; at.z = q::HeightAt(a_v, a_q.fromTri, at.x, at.y);
                a_out.pts.push_back({ at, a_q.fromTri, Corner::Goal }); a_out.length = Dist(a_q.from, at); a_out.reachable = false; a_out.blocked = true; a_out.blockDoor = sd; return true; }
            a_out.pts.push_back({ a_q.to, a_q.toTri, Corner::Goal }); a_out.length = Dist(a_q.from, a_q.to); a_out.reachable = true; return true; }
        if (!a_v.weak.empty() && a_v.weak[static_cast<std::size_t>(a_q.fromTri)] != a_v.weak[static_cast<std::size_t>(a_q.toTri)]) return false;   // no link of any kind joins them
        if (Kern::Count(a_s.mark) < n) { if (!Kern::Assign(a_s.mark, n, 0u) || !Kern::Resize(a_s.g, n) || !Kern::Resize(a_s.parent, n) || !Kern::Resize(a_s.state, n) || !Kern::Resize(a_s.entry, n)) { a_s.mark.clear(); return false; } a_s.gen = 0; }
        if (++a_s.gen == 0) { for (std::uint32_t& m : a_s.mark) m = 0u; a_s.gen = 1; }
        const std::uint32_t gen = a_s.gen; const float hMult = std::min(1.0f, a_t.preferredMult);
        auto touch = [&](std::int32_t t) { const std::size_t i = static_cast<std::size_t>(t); if (a_s.mark[i] != gen) { a_s.mark[i] = gen; a_s.g[i] = 1e30f; a_s.parent[i] = -1; a_s.state[i] = 0; } };
        a_s.heap.clear();
        touch(a_q.fromTri); a_s.g[static_cast<std::size_t>(a_q.fromTri)] = 0.0f; a_s.entry[static_cast<std::size_t>(a_q.fromTri)] = a_q.from; a_s.state[static_cast<std::size_t>(a_q.fromTri)] = kOpen;
        Push(a_s.heap, { hMult * Dist(a_q.from, a_q.to), a_q.fromTri });
        std::int32_t best = a_q.fromTri; float bestH = Dist(a_q.from, a_q.to); bool found = false;
        while (!a_s.heap.empty()) {
            const SearchNode nd = Pop(a_s.heap); const std::size_t ci = static_cast<std::size_t>(nd.tri);
            if (a_s.state[ci] & kClosed) continue;
            a_s.state[ci] |= kClosed; ++a_out.expanded;
            if (nd.tri == a_q.toTri) { found = true; break; }
            if (a_t.maxExpand > 0 && a_out.expanded >= static_cast<std::uint32_t>(a_t.maxExpand)) break;
            const Tri& T = a_v.tris[ci]; const Vec3 P = a_s.entry[ci]; const float gT = a_s.g[ci], mT = TriMult(T, a_t) * (Kern::Count(a_q.avoid) == n ? a_q.avoid[ci] : 1.0f);
            if (gT < a_t.blockPenalty) { const float h = Dist(P, a_q.to); if (h < bestH) { bestH = h; best = nd.tri; } }
            const Door* leaf = T.door >= 0 && a_v.doors[static_cast<std::size_t>(T.door)].leaf && a_v.doors[static_cast<std::size_t>(T.door)].state != DoorState::Open ? &a_v.doors[static_cast<std::size_t>(T.door)] : nullptr;
            for (int k = 0; k < 3; ++k) {
                const std::int32_t nb = T.nb[k]; if (nb < 0 || static_cast<std::size_t>(nb) >= n) continue;
                const Edge kind = T.kind[k];
                const Vec3& a = a_v.verts[T.v[k]]; const Vec3& b = a_v.verts[T.v[(k + 1) % 3]];
                const Vec3 mid{ 0.5f * (a.x + b.x), 0.5f * (a.y + b.y), 0.5f * (a.z + b.z) };
                Vec3 in = mid; float cost = Dist(P, mid) * mT; bool penal = false;
                if (kind == Edge::Walk) {}
                else if (kind == Edge::Drop) { if (!a_q.who.drops) continue; in = ClosestIn(a_v, nb, mid); const float dz = mid.z - in.z; if (dz > a_q.who.maxDrop) continue;
                    cost += K::Hypot(in.x - mid.x, in.y - mid.y) + a_t.dropBaseU + a_t.dropPerU * std::max(0.0f, dz); }
                else if (kind == Edge::Portal) { if (!a_v.portalsOpen) continue; }
                else continue;
                const Tri& N = a_v.tris[static_cast<std::size_t>(nb)];
                if (a_q.who.large && (N.flags & kTriNoLarge)) continue;
                // a door with a leaf gates the walk that CROSSES the leaf, inside its own triangle: the rest of that triangle is plain floor
                float lt = 0.0f; const Door* gate = leaf && q::LeafCrossed(*leaf, P, mid, lt) ? leaf : (N.door >= 0 && !a_v.doors[static_cast<std::size_t>(N.door)].leaf) ? &a_v.doors[static_cast<std::size_t>(N.door)] : nullptr;
                if (gate) { const DoorState ds = gate->state;
                    if (ds == DoorState::Closed) { if (a_q.who.opensDoors) cost += a_t.doorOpenU; else { cost += a_t.blockPenalty; penal = true; } }
                    else if (ds == DoorState::Locked) { if (a_q.who.opensDoors && a_q.who.unlocks) cost += a_t.unlockU; else { cost += a_t.blockPenalty; penal = true; } } }
                touch(nb); const std::size_t ni = static_cast<std::size_t>(nb);
                if (a_s.state[ni] & kClosed) continue;
                const float g = gT + cost;
                if (g < a_s.g[ni]) { a_s.g[ni] = g; a_s.parent[ni] = nd.tri; a_s.entry[ni] = in; a_s.state[ni] = static_cast<std::uint8_t>(kOpen | (penal ? kPenal : 0));
                    Push(a_s.heap, { g + hMult * Dist(in, a_q.to), nb }); }
            }
        }
        // the corridor, goal first
        std::int32_t end = found ? a_q.toTri : best; Vec3 goal = found ? a_q.to : a_s.entry[static_cast<std::size_t>(best)]; bool reach = found;
        a_s.corridor.clear();
        for (std::int32_t t = end; t >= 0; t = a_s.parent[static_cast<std::size_t>(t)]) { a_s.corridor.push_back({ t, 0 }); if (t == a_q.fromTri) break; }
        Kern::Reverse(a_s.corridor.data(), Kern::Count(a_s.corridor));
        if (a_s.corridor.empty() || a_s.corridor.front().tri != a_q.fromTri) return false;
        for (std::size_t i = 1; i < Kern::Count(a_s.corridor); ++i) if (a_s.state[static_cast<std::size_t>(a_s.corridor[i].tri)] & kPenal) {   // BLOCKED: the path ends in front of the first thing he cannot open
            { const std::int32_t d0 = a_v.tris[static_cast<std::size_t>(a_s.corridor[i].tri)].door, d1 = a_v.tris[static_cast<std::size_t>(a_s.corridor[i - 1].tri)].door; a_out.blockDoor = d0 >= 0 && !a_v.doors[static_cast<std::size_t>(d0)].leaf ? d0 : d1 >= 0 ? d1 : d0; }
            a_out.blocked = true; reach = false;
            const std::int32_t pd = a_v.tris[static_cast<std::size_t>(a_s.corridor[i - 1].tri)].door; const bool atLeaf = pd >= 0 && a_v.doors[static_cast<std::size_t>(pd)].leaf && a_out.blockDoor == pd;
            // a leaf stands INSIDE the triangle before: the path ends where he came into that triangle, short of the leaf
            const Vec3 at = atLeaf ? (i >= 2 ? a_s.entry[static_cast<std::size_t>(a_s.corridor[i - 1].tri)] : a_q.from) : a_s.entry[static_cast<std::size_t>(a_s.corridor[i].tri)]; const Vec3 c = q::Centroid(a_v, a_s.corridor[i - 1].tri);
            const float l = std::max(1.0f, K::Hypot(c.x - at.x, c.y - at.y)), inl = std::min(4.0f, 0.5f * l);
            goal = { at.x + (c.x - at.x) / l * inl, at.y + (c.y - at.y) / l * inl, 0.0f }; goal.z = q::HeightAt(a_v, a_s.corridor[i - 1].tri, goal.x, goal.y);
            a_s.corridor.resize(i); break; }
        if (reach && Kern::Count(a_s.corridor) > 1) {   // the goal lies across a shut leaf inside its own triangle: the path ends where it came into that triangle
            float lt = 0.0f; const Vec3 in = a_s.entry[static_cast<std::size_t>(a_q.toTri)]; const std::int32_t sd = shutLeaf(a_q.toTri, in, a_q.to, lt);
            if (sd >= 0) { const float len = std::max(1.0f, Dist(in, a_q.to)), te = std::max(0.0f, lt - 4.0f / len);
                goal = { in.x + (a_q.to.x - in.x) * te, in.y + (a_q.to.y - in.y) * te, 0.0f }; goal.z = q::HeightAt(a_v, a_q.toTri, goal.x, goal.y);
                a_out.blocked = true; a_out.blockDoor = sd; reach = false; } }
        if (Kern::Count(a_s.corridor) == 1) { a_out.pts.push_back({ goal, a_q.fromTri, Corner::Goal }); a_out.length = Dist(a_q.from, goal); a_out.reachable = reach; return true; }
        // portals, split into funnel runs at each drop
        const float inset = a_t.cornerInset * a_q.who.radius;
        a_s.portals.clear(); Vec3 runFrom = a_q.from; std::size_t runFirst = 0;
        for (std::size_t i = 0; i + 1 < Kern::Count(a_s.corridor); ++i) {
            const std::int32_t ti = a_s.corridor[i].tri, tn = a_s.corridor[i + 1].tri; const Tri& T = a_v.tris[static_cast<std::size_t>(ti)];
            int k = -1; for (int e = 0; e < 3; ++e) if (T.nb[e] == tn && (T.kind[e] == Edge::Walk || T.kind[e] == Edge::Drop || T.kind[e] == Edge::Portal) && (k < 0 || T.kind[e] == Edge::Walk)) k = e;
            if (k < 0) return false;
            const Vec3& a = a_v.verts[T.v[k]]; const Vec3& b = a_v.verts[T.v[(k + 1) % 3]];
            if (T.kind[k] == Edge::Drop) {
                const Vec3 mid{ 0.5f * (a.x + b.x), 0.5f * (a.y + b.y), 0.5f * (a.z + b.z) };
                Funnel(a_s.portals, runFirst, Kern::Count(a_s.portals), runFrom, mid, ti, Corner::DropStart, a_out.pts);
                const Vec3 land = ClosestIn(a_v, tn, mid); a_out.pts.push_back({ land, tn, Corner::DropLand }); ++a_out.drops;
                runFrom = land; runFirst = Kern::Count(a_s.portals); continue;
            }
            const bool ccw = Cross2(a_v.verts[T.v[0]], a_v.verts[T.v[1]], a_v.verts[T.v[2]]) >= 0.0f;
            Vec3 l = ccw ? b : a, r = ccw ? a : b;   // facing out of a counter-clockwise triangle across a -> b, b is on the left
            const float w = Dist(l, r), pull = std::min(inset, 0.45f * w);
            if (w > 1e-3f) { const Vec3 d{ (r.x - l.x) / w, (r.y - l.y) / w, (r.z - l.z) / w }; l = { l.x + d.x * pull, l.y + d.y * pull, l.z + d.z * pull }; r = { r.x - d.x * pull, r.y - d.y * pull, r.z - d.z * pull }; }
            a_s.portals.push_back({ l, r, tn });
        }
        Funnel(a_s.portals, runFirst, Kern::Count(a_s.portals), runFrom, goal, a_s.corridor.back().tri, Corner::Goal, a_out.pts);
        // a straight piece through a place the search was told to avoid is not a shortcut (the walk round it was the point)
        const auto dear = [&](const Vec3& a, const Vec3& b) {
            if (Kern::Count(a_q.avoid) != n) return false;
            const float l = Dist(a, b);
            for (float s = 32.0f; s < l; s += 64.0f) { const float k = s / l; const std::int32_t t = a_ops.TriAt(a_v, { a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k }); if (t >= 0 && a_q.avoid[static_cast<std::size_t>(t)] > 1.0f) return true; }
            return false; };
        // The corridor A* chose need not hold the straight line (its nodes are edge middles), so the funnel can leave a corner the
        // open floor does not need. Drop every corner the straight walk from the corner before it to the one after it clears.
        { Vec3 from = a_q.from; std::int32_t fromTri = a_q.fromTri; std::size_t w = 0;
          for (std::size_t i = 0; i < Kern::Count(a_out.pts); ++i) {
              const PathPoint& c = a_out.pts[i];
              const bool last = i + 1 >= Kern::Count(a_out.pts), fixed = c.kind != Corner::Walk || last || a_out.pts[i + 1].kind == Corner::DropLand;
              if (!fixed) { const PathPoint& nx = a_out.pts[i + 1]; const Walk wk = a_ops.WalkLine(a_v, fromTri, from, nx.p, a_q.who);
                  if (wk.At() && !dear(from, nx.p)) continue; }   // skipped: the next corner is reached without it
              if (w && K::Abs(a_out.pts[w - 1].p.x - c.p.x) < 0.5f && K::Abs(a_out.pts[w - 1].p.y - c.p.y) < 0.5f && K::Abs(a_out.pts[w - 1].p.z - c.p.z) < 8.0f && a_out.pts[w - 1].kind == Corner::Walk) --w;   // the same point twice
              a_out.pts[w++] = c;
              if (c.kind == Corner::DropLand) { from = c.p; fromTri = c.tri; }
              else { const Walk wk = a_ops.WalkLine(a_v, fromTri, from, c.p, a_q.who); if (wk.reached) { from = c.p; fromTri = wk.tri; } else { from = c.p; fromTri = c.tri; } }
          }
          a_out.pts.resize(w); }
        Vec3 prev = a_q.from;
        for (const PathPoint& p : a_out.pts) { a_out.length += Dist(prev, p.p); prev = p.p; }
        // height gained and lost, along the corridor (a ridge between two corners still counts)
        { float z = a_q.from.z; for (std::size_t i = 1; i < Kern::Count(a_s.corridor); ++i) { const Tri& T = a_v.tris[static_cast<std::size_t>(a_s.corridor[i - 1].tri)]; bool drop = false;
              for (int e = 0; e < 3; ++e) if (T.nb[e] == a_s.corridor[i].tri && T.kind[e] == Edge::Drop) drop = true;
              const float nz = a_s.entry[static_cast<std::size_t>(a_s.corridor[i].tri)].z; if (!drop) { if (nz > z) a_out.climb += nz - z; else a_out.fall += z - nz; } z = nz; }
          if (goal.z > z) a_out.climb += goal.z - z; else a_out.fall += z - goal.z; }
        a_out.reachable = reach;
        return true;
    }

    // The kernel's own answers.
    struct KernelOps {
        template <EnvContract V>
        [[nodiscard]] MFO_HD std::int32_t TriAt(const V& a_v, Vec3 a_p) const { return q::TriAt(a_v, a_p); }
        template <EnvContract V>
        [[nodiscard]] MFO_HD Walk WalkLine(const V& a_v, std::int32_t a_tri, Vec3 a_from, Vec3 a_to, const Walker& a_who) const { return q::WalkLine(a_v, a_tri, a_from, a_to, a_who); }
    };

    // ── the kernel entry ──
    // false = a list of the search memory or of the path refused an element (EnvCapsFor states the bounds). a_out is then no path. a_found:
    // Env::FindPath's answer.
    template <EnvContract V>
    [[nodiscard]] MFO_HD inline bool TryFindPath(const V& a_v, const PathQueryK& a_q, ScratchK& a_s, PathK& a_out, bool& a_found, const PathTuning& a_t) {
        a_s.DropFlags(); a_out.pts.Reset();
        a_found = path::FindPath(a_v, a_q, a_s, a_out, a_t, KernelOps{});
        return !a_s.Overflowed() && !a_out.Overflowed();
    }

}
