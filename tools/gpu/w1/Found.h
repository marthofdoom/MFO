#pragma once
// tools/gpu/w1/Found.h -- THE MOVEMENT WINDOW'S LARGEST PIECE AS A STAGE ON ROWS (GPU slice W1, step 3): a Generate unit's reachable points, their real score
// (spots::GenOf, the spot kind's own generator) and the first few. Built on slice G5c's tree (gpu/movecheck/MoveCheck.h, kernel/KMovePass.h).
//   Serial  = UnitGenerate's first half as the pass has it (KMovePass.h 483-509): the points of every row of his gather, one list, a partial sort. One lane.
//   Dense   = one WAVE a unit: lanes over the rows (the table's row: his gather's walk to every triangle), each lane makes a row's points in registers and scores
//             them, a kept point goes to shared memory as (rank key, spot key); the first few by counting ranks. No list, no sort.
// What both give: the first max(geomPerGen, perGen) points in (rank, key) order, and the even sample of the whole sorted list the pass takes when a move-only
// action toward an occluded foe has a check. Compared as a digest of (rank, key) rows and their count.
#include "gpu/movecheck/MoveCheck.h"

namespace W1M {
    using namespace MoveCheck; namespace MP = MFO::Iaus::MovePass; namespace pass = MFO::Iaus::MovePass::pass;
    using u32 = std::uint32_t; using u64 = std::uint64_t; using i32 = std::int32_t;
    struct Res { u64 h = 0; u32 n = 0, kept = 0, flag = 0; };   // flag 1 = refused, 2 = the shared list was too short (the unit then needs the serial form)
    MFO_HD inline u64 Mix(u64 h, u64 w) { h = (h ^ w) * 0x100000001b3ull; return h ^ (h >> 29); }
    MFO_HD inline u64 Digest(const pass::GenRank* r, int n, u32 total) { u64 h = 0xcbf29ce484222325ull ^ total; for (int i = 0; i < n; ++i) { h = Mix(h, static_cast<u32>(r[i].q)); h = Mix(h, r[i].c.key); } return h; }
    // the serial form, verbatim from KMovePass.h 483-509 (as native-plan/nb/NB.h NbFound): the unit's list in o.lists.found
    template <MP::PicContract P, Env::EnvContract V, Kernel::MoveTuningContract TU, class O>
    MFO_HD inline u32 Serial(P& pic, const V& v, const TU& t, const O& o, std::size_t ui) {
        auto& w = pic.work; const MV::GenUnit u = w.gen[ui]; const MV::Member& m = pic.party[u.member]; const MV::SpotRule& row = MV::kSpotRules[u.kind]; const auto g = pass::MakeGen(pic, v, t, u.member, u.action);
        auto& pts = o.PointsOf(pic, u.member);
        if (pts.empty())
            for (const auto& [tri, d] : g.own.d) { const std::size_t from = Kern::Count(pts); o.Points(pic, v, tri, t, pts); const Env::Vec3 c = pic.mesh->cen[static_cast<std::size_t>(tri)];
                for (std::size_t i = from; i < Kern::Count(pts); ++i) { pts[i].walk = tri == m.tri ? pass::Dist(m.p, pts[i].p) : d + pass::Dist(c, pts[i].p);
                    if (m.wantsDark && !pic.lightField.samples.empty()) pts[i].lit = t.lightGenU * (pass::LitShare(pic, pts[i].p, t) + (pass::LitShare(pic, pass::Between(m.p, pts[i].p, 0.25f), t) + pass::LitShare(pic, pass::Between(m.p, pts[i].p, 0.5f), t) + pass::LitShare(pic, pass::Between(m.p, pts[i].p, 0.75f), t)) / 3.0f); } }
        auto& found = o.lists.found; found.clear();
        for (const MV::Cand& k : pts) { float r = 0.0f; if (MV::spots::GenOf(row.kind, g, k, r) && K::IsFinite(r) && !MFO::Iaus::Trust::q::Refused(pic.trustNow, m.id, k.key)) found.push_back({ pass::QDist(r + k.lit), k }); }
        const auto before = [](const pass::GenRank& x, const pass::GenRank& y) { return x.q != y.q ? x.q < y.q : x.c.key < y.c.key; };
        const std::size_t upTo = K::Min(Kern::Count(found), static_cast<std::size_t>((std::max)(pass::B.geomPerGen, pass::B.perGen)));
        Kern::PartialSort(found.data(), upTo, Kern::Count(found), before); const u32 total = static_cast<u32>(Kern::Count(found));
        if (g.act.moveOnly && g.act.sight == MFO::Iaus::Sight::Occluded && row.check != MV::CheckId::None && Kern::Count(found) > static_cast<std::size_t>(pass::B.geomPerGen)) {
            Kern::Sort(found.data() + upTo, Kern::Count(found) - upTo, before); const auto step = [&](std::size_t i) { return i * Kern::Count(found) / static_cast<std::size_t>(pass::B.geomPerGen); };
            for (std::size_t i = 0; i < static_cast<std::size_t>(pass::B.geomPerGen); ++i) found[i] = found[step(i)]; found.resize(static_cast<std::size_t>(pass::B.geomPerGen)); }
        return total;
    }
    // what the pass keeps of the serial list, as the digest
    template <class L> MFO_HD inline Res Kept(const L& found, u32 total) { Res r; r.n = total; const int upTo = K::Min(static_cast<int>(Kern::Count(found)), (std::max)(pass::B.geomPerGen, pass::B.perGen)); r.kept = static_cast<u32>(upTo); r.h = Digest(found.data(), upTo, total); return r; }

    // ── the dense form ──
    inline constexpr int kCap = 768;
    struct DenseW { i32 q[kCap]; u64 key[kCap]; i32 n; i32 sorted[64]; };
    template <class Wv> MFO_HD inline void Dense(Wv& p, const Window& w, const pass::JobK& j, std::size_t ui, DenseW& s, Res& out) {
        const bool plant = static_cast<long>(ui) < 0; if (plant) ui = static_cast<std::size_t>(-1 - static_cast<long>(ui));
        const auto& pic = j.pic; const auto& v = w.v; const auto& t = w.t; const MV::GenUnit u = pic.work.gen[ui]; const MV::Member& m = pic.party[u.member]; const MV::SpotRule& row = MV::kSpotRules[u.kind]; const auto g = pass::MakeGen(pic, v, t, u.member, u.action);
        p.One([&] { s.n = 0; });
        const auto& rows = g.own.d; const int nr = static_cast<int>(Kern::Count(rows)); const bool dark = m.wantsDark && !pic.lightField.samples.empty();
        p.Each(nr, [&](int i) { if (plant && i == 0) return; const i32 tri = rows[static_cast<std::size_t>(i)].first; const float d = rows[static_cast<std::size_t>(i)].second; const Env::Tri& T = v.tris[static_cast<std::size_t>(tri)]; if (T.flags & Env::kTriWater) return;
            const Env::Vec3 c = pic.mesh->cen[static_cast<std::size_t>(tri)]; const Env::Vec3 &a = v.verts[T.v[0]], &b = v.verts[T.v[1]], &e = v.verts[T.v[2]]; const float area = 0.5f * K::Abs((b.x - a.x) * (e.y - a.y) - (b.y - a.y) * (e.x - a.x)); const int np = area > t.spotSplitArea ? 4 : 1;
            for (int k = 0; k < np; ++k) { MV::Cand cd; cd.key = MV::KeyOfPoint(tri, k); cd.p = k == 0 ? c : MV::spots::Mid(c, v.verts[T.v[k - 1]]); cd.tri = tri; cd.walk = tri == m.tri ? pass::Dist(m.p, cd.p) : d + pass::Dist(c, cd.p); cd.lit = 0.0f;
                if (dark) cd.lit = t.lightGenU * (pass::LitShare(pic, cd.p, t) + (pass::LitShare(pic, pass::Between(m.p, cd.p, 0.25f), t) + pass::LitShare(pic, pass::Between(m.p, cd.p, 0.5f), t) + pass::LitShare(pic, pass::Between(m.p, cd.p, 0.75f), t)) / 3.0f);
                float r = 0.0f; if (!MV::spots::GenOf(row.kind, g, cd, r) || !K::IsFinite(r) || MFO::Iaus::Trust::q::Refused(pic.trustNow, m.id, cd.key)) continue;
                const int at = Wv::Take(&s.n); if (at < kCap) { s.q[at] = pass::QDist(r + cd.lit); s.key[at] = cd.key; } } });
        const int n = s.n; if (n > kCap) { p.One([&] { out = Res{}; out.flag = 2; out.n = static_cast<u32>(n); }); return; }
        const bool sample = g.act.moveOnly && g.act.sight == MFO::Iaus::Sight::Occluded && row.check != MV::CheckId::None && n > pass::B.geomPerGen;
        const int upTo = K::Min(n, (std::max)(pass::B.geomPerGen, pass::B.perGen)), G = pass::B.geomPerGen;
        p.Each(n, [&](int i) { const i32 q = s.q[i]; const u64 k = s.key[i]; int rk = 0; for (int x = 0; x < n; ++x) rk += s.q[x] < q || (s.q[x] == q && s.key[x] < k);
            if (!sample) { if (rk < upTo && rk < 64) s.sorted[rk] = i; return; }
            for (int y = 0; y < G && y < 64; ++y) if (static_cast<long>(y) * n / G == rk) s.sorted[y] = i; });
        p.One([&] { out = Res{}; out.n = static_cast<u32>(n); const int kept = sample ? K::Min(G, 64) : K::Min(upTo, 64); out.kept = static_cast<u32>(kept); u64 h = 0xcbf29ce484222325ull ^ out.n; for (int y = 0; y < kept; ++y) { h = Mix(h, static_cast<u32>(s.q[s.sorted[y]])); h = Mix(h, s.key[s.sorted[y]]); } out.h = h; });
    }
}
