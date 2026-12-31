#pragma once
// tools/gpu/b3/Win.h -- THE MOVEMENT WINDOW IN BATCH FORM (bench B3, part 1). One text for the card and the host. What each stage computes is kernel/KMovePass.h's; the
// small leaf functions (GenOf's rules, FillStatic, FillMarks, ScoreSpot, OrderOf) ARE its text, called here. What is replaced is the machinery between them:
//   floods (a member's, a spot's exits)   the walk table from the three edges of his triangle, over the near list (Place.h)
//   path searches                         kept: the pass's own search, one a lane (part 1's next-edge table took other ways)
//   sorted lists, heaps, maps             ranks counted by the lanes of one wave
// Stages (one kernel each): Freeze, Exits, Reach, Gen, Pool, Offer, Route, Asks, Look (the rays the asks buy), Answer, Close.
// P = the lane policy (Each / While / One / Take / Or / Max / Min): a wave on the card, a plain loop on the host.
#include "gpu/b3/Place.h"

namespace B3 {
    struct CleanT : TR::TableK { [[nodiscard]] MFO_HD static constexpr bool Clean() { return true; } };   // the leaf text then has no trust branch: Trust::q::Of keeps two lists. TrustAt below has none
    struct PicD : MV::PartyPictureK { CleanT trustNow; };
    struct WinK {
        PicD pic, post;                                       // after Freeze (pool, offers, pairs: each stage reads only what came before it) / with the facts after the answers
        TR::TableK trust; pass::ProfilesK profiles; Kernel::MoveTuningView t; i32 place = 0, moved = 0; u32 allowed = 0;
        Kern::KSpan<const MV::Member> party0; Kern::KSpan<const MV::Foe> foes0; Kern::KSpan<const Kern::KPair<MV::PairKey, MV::PairFact>> facts0; Kern::KSpan<const MV::RayAsk> late0, asked0, carried, asks, late; Kern::KSpan<const Light::Sample> light0; Kern::KSpan<const TR::Mark> marks0; Kern::KSpan<const TR::Refusal> refused0;
        Kern::KSpan<const MV::SpotHit> raw; Kern::KSpan<const MV::Spot> pool0; Kern::KSpan<const MV::RayAnswer> answers;
    };
    template <class T, int N> struct Raw { alignas(8) unsigned char b[sizeof(T) * N]; MFO_HD T& operator[](int i) { return reinterpret_cast<T*>(b)[i]; } };   // rows of shared memory: a type with defaults cannot stand there by itself
    // ── trust without a list: which marks are the first of their event is a bit each (a table keeps 96 at most) ──
    MFO_HD inline TR::Level LevelOf(const TR::TableK& t, TR::Region region) {
        u64 h0 = 0, h1 = 0, seen = 0; int kinds = 0; TR::Level out = TR::Level::Trusted; const int n = K::Min(t.marks.count, 128);
        for (int i = 0; i < n; ++i) { const TR::Mark& m = t.marks.items[i]; if (m.region != region || m.sign >= TR::Sign::kCount) continue; const TR::SignRow& row = TR::q::RowOf(m.sign);
            if (row.lived) { bool told = false; for (int o = 0; o < i && !told; ++o) { if (!((o < 64 ? h0 >> o : h1 >> (o - 64)) & 1u)) continue; const TR::Mark& a = t.marks.items[o]; told = (m.leg != 0 && a.leg == m.leg && a.who == m.who) || TR::q::AbsD(m.t - a.t) < static_cast<double>(t.rules.eventSec); } if (told) continue; if (i < 64) h0 |= u64{ 1 } << i; else h1 |= u64{ 1 } << (i - 64); }
            const int at = 4 * static_cast<int>(m.sign), c = static_cast<int>(seen >> at & 15u); if (c == 0) ++kinds; if (c < 15) seen += u64{ 1 } << at; out = (std::max)(out, row.alone); if ((row.lived && c + 1 >= t.rules.repeat) || kinds >= 2) out = TR::Level::Distrusted; }
        return out; }
    MFO_HD inline TR::Level TrustAt(const TR::TableK& t, const V3& p) { for (int i = 0; i < t.trail.count; ++i) if (TR::q::Dist(t.trail.items[i].p, p) <= t.rules.trailU) return TR::Level::Trusted; return LevelOf(t, TR::q::RegionOf(p, t.rules)); }
    MFO_HD inline TR::Level TrustVia(const TR::TableK& t, const V3& from, const MV::PathFact& f) {
        const TR::Region own = TR::q::RegionOf(from, t.rules); TR::Level worst = TR::Level::Trusted; bool out = false; V3 prev = from;
        for (int i = 0; i < f.nVia; ++i) { const V3 p = f.via[static_cast<std::size_t>(i)]; const TR::Region r = TR::q::RegionOf(p, t.rules); out = out || r != own; if (out) worst = (std::max)(worst, LevelOf(t, r)); if (worst == TR::Level::Distrusted) return worst;
            for (int k = 0; k < t.marks.count; ++k) if (TR::q::Crosses(t.marks.items[k], prev, p, 0.5f * t.rules.aheadU, t.rules.routeU, 0.0f, t.rules)) worst = (std::max)(worst, LevelOf(t, t.marks.items[k].region)); prev = p; }
        return worst; }
    MFO_HD inline bool RefusedIn(const TR::Refusal* r, int n, u32 who, u64 spot) { for (int i = 0; i < n; ++i) if (r[i].who == who && r[i].spot == spot) return true; return false; }
    template <class PicT> MFO_HD inline pass::Triple TripleOf(const WinK& w, const PicT& pic, u32 mi, u8 ai, i32 si, const MV::PathPair* pair, u32 mask) {
        pass::Triple x = pass::MakeTriple(pic, mi, ai, si, pair, mask, w.profiles, w.t);
        if (si >= 0 && w.trust.marks.count) { if (const TR::Level l = TrustAt(w.trust, pic.pool.items[si].p); l != TR::Level::Trusted) x.f.spotRegionTrust = static_cast<float>(l); if (pair) if (const TR::Level l = TrustVia(w.trust, pic.party.items[mi].p, pair->path); l != TR::Level::Trusted) x.f.pathRegionTrust = static_cast<float>(l); }
        return x; }

    // ── Freeze: who stands where, which facts still hold, what each commit is worth, which units there are ──
    inline constexpr int kBodies = 24, kMem = 12, kGenMax = 256;
    struct FreezeO { i32 tri[kBodies]; u64 facts[2]; u32 late, light, marks, nGen, flag; struct M { i32 threat[2]; u64 portal[2]; u32 seen; u8 on, fixed; } m[kMem]; u16 gen[kGenMax]; };   // tri: party first, then foes
    template <class P> MFO_HD inline void Freeze(P& p, const WinK& w, const PlaceD& pl, FreezeO& s, FreezeO& out, bool plant) {
        const int np = w.party0.count, nf = w.foes0.count, nb = np + nf, ne = w.facts0.count; const double now = w.pic.t; const auto& t = w.t;
        p.One([&] { s.facts[0] = s.facts[1] = 0; s.late = s.light = s.marks = s.nGen = 0; s.flag = nb > kBodies || np > kMem || ne > 128 ? 1u : 0u; for (int i = 0; i < kMem; ++i) s.m[i] = {}; });
        if (s.flag) { p.One([&] { out.flag = 1; }); return; }
        p.Each(nb, [&](int i) { s.tri[i] = LocateP(pl, i < np ? w.party0[i].p : w.foes0[i - np].p); });
        const auto body = [&](u32 id) { for (int i = 0; i < nf; ++i) if (w.foes0[i].id == id) return np + i; for (int i = 0; i < np; ++i) if (w.party0[i].id == id) return i; return -1; };
        const auto posOf = [&](int b) { return b < np ? w.party0[b].p : w.foes0[b - np].p; };
        if (!w.moved) p.Each(ne, [&](int i) { const auto& [k, f] = w.facts0[i]; const int b = body(k.second); if (b < 0 || s.tri[b] < 0 || (f.actorTri != MV::kAnyTri && s.tri[b] != f.actorTri) || !(D3(posOf(b), f.actorAt) <= t.spotFactMoveU)) return; if (!(now - f.t >= 0.0 && now - f.t <= static_cast<double>(t.spotFactMaxAgeSec)) && !plant) return;
            if (k.first & MV::kStayBit) { const u32 id = static_cast<u32>(k.first & 0xFFFFFFFFu); int m = -1; for (int q = 0; q < np; ++q) if (w.party0[q].id == id) m = q; if (m < 0 || !(D3(w.party0[m].p, f.spotAt) <= t.spotFactMoveU)) return; } P::Or64(&s.facts[i >> 6], u64{ 1 } << (i & 63)); });
        if (!w.moved) p.Each(w.late0.count + w.asked0.count, [&](int i) { const MV::RayAsk& a = i < w.late0.count ? w.late0[i] : w.asked0[i - w.late0.count]; if (i >= w.late0.count) for (const MV::RayAsk& o : w.late0) if (o == a) return; if (now - a.t >= 0.0 && now - a.t <= static_cast<double>(t.spotFactMaxAgeSec)) (void)P::TakeU(&s.late); });
        p.Each(w.light0.count, [&](int i) { const double age = now - w.light0[i].t; if (age >= 0.0 && age < static_cast<double>(t.lightMaxAgeSec)) (void)P::TakeU(&s.light); });
        if (!w.moved) p.Each(w.marks0.count, [&](int i) { const TR::Mark& m = w.marks0[i]; if (m.sign < TR::Sign::kCount && now - m.t >= 0.0 && now - m.t < static_cast<double>(TR::q::RowOf(m.sign).decaySec)) (void)P::TakeU(&s.marks); });
        p.Each(np, [&](int i) { const MV::Member& m = w.party0[i]; auto& o = s.m[i]; const MV::Commit& c = m.commit; i32 a = -1, b = -1, qa = 0, qb = 0;
            for (int k = 0; k < nf; ++k) { if (w.foes0[k].target != m.id) continue; const i32 q = pass::QDist(D3(w.foes0[k].p, m.p)); if (a < 0 || q < qa) { b = a; qb = qa; a = k; qa = q; } else if (b < 0 || q < qb) { b = k; qb = q; } }
            o.threat[0] = plant ? -1 : a; o.threat[1] = b; PortalsP(pl, s.tri[i], m.p, t.spotPortalStandU, o.portal[0], o.portal[1]); u32 seen = m.seen | m.marks; bool on = c.on;
            if (on && pass::Sighted(c.act) && !w.moved) for (int k = 0; k < ne; ++k) if (w.facts0[k].first.first == c.key && w.facts0[k].first.second == c.act.target && w.facts0[k].second.sees == MFO::Iaus::Tri::No) seen |= MV::kMarkSightLost;
            if (on) { if (w.moved && (c.tri < 0 || c.tri >= pl.T.n || LocateP(pl, c.p) != c.tri)) { on = false; seen |= MV::kMarkPathBlocked; } if (c.act.target && body(c.act.target) < 0) seen |= MV::kMarkTargetGone; if (D3(m.p, c.p) <= t.spotArriveU) seen |= MV::kMarkArrived; if (m.nTop == 0 || !pass::SameAct(m.top[0], c.held)) seen |= MV::kMarkActionChanged;
                if (!(c.kinds & w.allowed & m.kinds)) { on = false; seen |= MV::kMarkOrder; } if (!w.moved && RefusedIn(w.refused0.data, w.refused0.count, m.id, c.key)) { bool live = false; for (int k = 0; k < w.refused0.count; ++k) { const TR::Refusal& r = w.refused0[k]; live = live || (r.who == m.id && r.spot == c.key && now - r.t >= 0.0 && now - r.t < static_cast<double>(w.trust.rules.refusedSec)); } if (live) { on = false; seen |= MV::kMarkPathBlocked; } } if (seen & MV::kMarkCombatEnd) on = false; }
            o.seen = seen; o.on = on; o.fixed = m.decides && on && seen == 0; });
        p.Each(np * 3 * static_cast<int>(kSpotKindCount), [&](int q) { const int i = q / (3 * static_cast<int>(kSpotKindCount)), a = q / static_cast<int>(kSpotKindCount) % 3, k = q % static_cast<int>(kSpotKindCount); const MV::Member& m = w.party0[i]; if (k == 0 || a >= m.nTop || !m.decides || s.m[i].fixed || s.tri[i] < 0) return;
            if (!(w.allowed & m.kinds & (1u << k)) || !MV::kSpotRules[static_cast<std::size_t>(k)].gen || !MV::Pairs(static_cast<SpotKind>(k), m.top[static_cast<std::size_t>(a)])) return; const u32 at = P::TakeU(&s.nGen); if (at < kGenMax) s.gen[at] = static_cast<u16>(i << 8 | a << 4 | k); });
        p.Each(static_cast<int>(K::Min(s.nGen, static_cast<u32>(kGenMax))), [&](int i) { out.gen[i] = s.gen[i]; }); p.Each(nb, [&](int i) { out.tri[i] = s.tri[i]; if (i < np) out.m[i] = s.m[i]; });
        p.One([&] { out.facts[0] = s.facts[0]; out.facts[1] = s.facts[1]; out.late = s.late; out.light = s.light; out.marks = s.marks; out.nGen = s.nGen; out.flag = s.nGen > kGenMax ? 2u : 0u; }); }

    // ── Exits: the octants a walk from where he stands leads into (MovePass OwnExits), one wave a member with somebody on him ──
    inline constexpr int kRing = 448;
    struct ExitS { float d[kRing]; u16 at[kRing]; i32 bin[64]; i32 n, edge, before; u32 open; float far; };
    struct ExitO { u8 exits = 0, flag = 0; };
    MFO_HD inline u32 OctOf(const V3& c, const V3& q) { return 1u << spots::Octant(c.x - q.x, c.y - q.y); }
    template <class P> MFO_HD inline void Exits(P& p, const WinK& w, const PlaceD& pl, int mi, ExitS& s, ExitO& out, bool plant) {
        const MV::Member& m = w.pic.party.items[mi]; const V3 at = m.p; const i32 tri = m.tri; const float R = 2.0f * w.t.spotExitU; p.One([&] { s.n = 0; s.open = 0; s.far = 0.0f; s.edge = 64; s.before = 0; }); p.Each(64, [&](int i) { s.bin[i] = 0; });
        if (tri < 0) { p.One([&] { out = {}; }); return; }
        const Src src = SrcOf(pl, tri, at); const u32 from = pl.T.nearAt[tri]; const int nn = static_cast<int>(pl.T.nearAt[tri + 1] - from); const float cut = R + D3(at, pl.v.cen[static_cast<std::size_t>(tri)]) + 1.0f; const float* row = pl.T.dist + static_cast<std::size_t>(tri) * static_cast<std::size_t>(pl.T.n);
        p.While(nn, [&](int i) { const i32 b = pl.T.near[from + static_cast<u32>(i)]; if (row[b] > cut || s.n >= kRing) return false; const float d = WalkFrom(pl, src, b); if (d <= R) { const int k = P::Take(&s.n); if (k < kRing) { s.d[k] = d; s.at[k] = static_cast<u16>(b); (void)P::Take(&s.bin[K::Min(63, static_cast<int>(d * 64.0f / R))]); } } return true; });
        const int n = K::Min(s.n, kRing); const bool full = n >= MV::kOctTris;   // the flood closes the 96 nearest and no more
        if (full) p.One([&] { int c = 0; for (int i = 0; i < 64; ++i) { if (c + s.bin[i] >= MV::kOctTris) { s.edge = i; s.before = c; break; } c += s.bin[i]; } });
        const auto in = [&](int i) { if (!full) return true; const int b = K::Min(63, static_cast<int>(s.d[i] * 64.0f / R)); if (b != s.edge) return b < s.edge; int r = s.before; for (int k = 0; k < n; ++k) r += K::Min(63, static_cast<int>(s.d[k] * 64.0f / R)) == s.edge && (s.d[k] < s.d[i] || (s.d[k] == s.d[i] && s.at[k] < s.at[i])); return r < MV::kOctTris; };
        p.Each(n, [&](int i) { if (!in(i)) { s.d[i] = -1.0f - s.d[i]; return; } P::Max(&s.far, s.d[i]); if (s.d[i] >= w.t.spotExitU) P::Or(&s.open, OctOf(pl.v.cen[s.at[i]], at)); });
        if (!s.open && full) p.Each(n, [&](int i) { if (s.d[i] >= 0.8f * s.far) P::Or(&s.open, OctOf(pl.v.cen[s.at[i]], at)); });
        p.One([&] { out.exits = spots::ExitsOf(static_cast<u8>(plant ? s.open | 1u : s.open), at, w.pic.foes, w.t); out.flag = s.n >= kRing ? 1 : 0; }); }   // 1: more triangles near him than the ring holds. The 96 nearest are inside it unless they are tiny

    // ── a way: the pass's own search (kernel/KPath.h), one a lane, its lists in the lane's room of the card's memory. The next-edge table is NOT used here: it knows neither
    // water, preferred floor, nor where he stands in his triangle, and took another way in 8 of 100 (part 1) ──
    struct LaneK { EQ::ScratchK s; EQ::PathK p; };
    inline constexpr EQ::EnvCaps kLaneCaps{ 8192, 6144, 2048, 2048, 1024, 1 };   // triangles, heap, corridor, portals, corners. A place or a search past them: the window goes to the processor
    MFO_HD inline std::size_t LaneRoom() { Kern::Carver c{}; (void)EQ::CarveScratch(c, kLaneCaps); (void)EQ::CarvePath(c, kLaneCaps); return Up16(sizeof(LaneK)) + Up16(c.used); }
    MFO_HD inline void LaneInit(unsigned char* m) { Kern::Carver c{ m + Up16(sizeof(LaneK)), LaneRoom() - Up16(sizeof(LaneK)) }; LaneK& l = *reinterpret_cast<LaneK*>(m); l.s = EQ::CarveScratch(c, kLaneCaps); l.p = EQ::CarvePath(c, kLaneCaps); }
    // MovePass PathTo: the cache of earlier windows, else the search and what the pass keeps of it. flag 1 = past the lane's room
    MFO_HD inline void WayTo(const WinK& w, const PlaceD& pl, const MV::Member& m, const MV::PathKey& k, const V3& to, LaneK& L, MV::PathFact& f, i32& flag, i32& cached, bool plant) {
        const auto& pic = w.pic; const EQ::ViewK& v = pl.v; const auto& t = w.t; cached = 0;
        if (const auto it = pic.paths.find(k); it != pic.paths.end() && D3(it->second.from, m.p) <= t.spotFactMoveU && (!k.actor || D3(it->second.at[0], to) <= t.spotFactMoveU)) { f = it->second; cached = 1; return; }
        f.reachable = false; f.nAt = f.nPortals = f.nVia = 0; f.narrow = -1.0f; f.from = m.p; for (int i = 0; i < 8; ++i) f.at[static_cast<std::size_t>(i)] = V3{}; for (int i = 0; i < 6; ++i) f.portals[static_cast<std::size_t>(i)] = 0; for (int i = 0; i < 16; ++i) f.via[static_cast<std::size_t>(i)] = V3{};
        if (v.tris.count > kLaneCaps.tris) { flag = 1; return; } bool found = false; EQ::PathTuning pt = EQ::kPathTuning; if (plant) pt.cornerInset = 0.0f;
        if (!EQ::path::TryFindPath(v, EQ::PathQueryK{ m.p, to, m.tri, k.toTri, m.who, Kern::KSpan<const float>(pic.avoid.items, pic.avoid.count) }, L.s, L.p, found, pt)) { flag = 1; return; }
        const auto& p = L.p; const auto& cor = L.s.corridor; f.reachable = found && p.reachable; f.length = p.length; f.climb = p.climb; f.drop = p.fall;
        if (k.actor) { f.at[0] = to; f.nAt = 1; if (f.reachable && pic.caps.strict) { f.narrow = t.spotPortalU; if (m.tri != k.toTri) for (int i = 0; i + 1 < cor.count; ++i) { const EQ::Tri& T = v.tris[static_cast<std::size_t>(cor.items[i].tri)];
                for (int e = 0; e < 3; ++e) if (T.nb[e] == cor.items[i + 1].tri && (pl.T.wayBits[cor.items[i].tri] >> e & 1u)) { const V3 &q = v.verts[T.v[e]], &r = v.verts[T.v[(e + 1) % 3]]; f.narrow = K::Min(f.narrow, K::Sqrt((q.x - r.x) * (q.x - r.x) + (q.y - r.y) * (q.y - r.y))); } } } return; }
        if (!f.reachable) return; const int n = K::Min(MV::kMoveBudget.pathSamples, 8), nv = K::Min(16, 1 + static_cast<int>(p.length / 128.0f)); V3 prev = m.p; float done = 0.0f; int next = 1, nx = 1;
        for (int c = 0; c < p.pts.count; ++c) { const V3 cp = p.pts.items[c].p; const float leg = D3(prev, cp);
            while (next <= n && leg > 0.0f && p.length * static_cast<float>(next) <= (done + leg) * static_cast<float>(n + 1)) { const float at = (p.length * static_cast<float>(next) / static_cast<float>(n + 1) - done) / leg; f.at[f.nAt++] = { prev.x + (cp.x - prev.x) * at, prev.y + (cp.y - prev.y) * at, prev.z + (cp.z - prev.z) * at }; ++next; }
            while (nx < nv && leg > 0.0f && p.length * static_cast<float>(nx) <= (done + leg) * static_cast<float>(nv)) { const float at = (p.length * static_cast<float>(nx) / static_cast<float>(nv) - done) / leg; f.via[f.nVia++] = { prev.x + (cp.x - prev.x) * at, prev.y + (cp.y - prev.y) * at, prev.z + (cp.z - prev.z) * at }; ++nx; }
            done += leg; prev = cp; } f.via[f.nVia++] = to;
        if (m.tri != k.toTri) { const auto add = [&](u64 id) { if (!id || f.nPortals >= 6) return; for (int q = 0; q < f.nPortals; ++q) if (f.portals[static_cast<std::size_t>(q)] == id) return; f.portals[f.nPortals++] = id; };
            for (int i = 0; i + 1 < cor.count && f.nPortals < 6; ++i) { const i32 a = cor.items[i].tri, b = cor.items[i + 1].tri; const EQ::Tri& T = v.tris[static_cast<std::size_t>(a)]; for (int e = 0; e < 3; ++e) if (T.nb[e] == b && (pl.T.wayBits[a] >> e & 1u)) add(static_cast<u64>(K::Min(a, b) + 1) << 32 | static_cast<u64>((std::max)(a, b) + 1)); add(pl.T.door[b]); } } }

    // ── Reach: can he walk to that foe, and how narrow is the way (the hold's fact) ──
    struct ReachIn { i32 w, m, f; }; struct ReachO { float narrow; i32 yes, flag, cached; };
    MFO_HD inline void Reach(const WinK& w, const PlaceD& pl, const ReachIn& q, LaneK& L, MV::PathFact& f, ReachO& o, bool plant) {   // f: the fact, which the next window's cache keeps
        const MV::Member& m = w.pic.party.items[q.m]; const MV::Foe& e = w.pic.foes.items[q.f]; o.flag = 0; WayTo(w, pl, m, { m.id, m.tri, e.id, e.tri, true }, e.p, L, f, o.flag, o.cached, false); o.yes = f.reachable; o.narrow = plant ? 1.0f : f.narrow; }

    // ── Gen: one wave a (member, action, kind): his reachable points, their rank, the first that pass the kind's ray test ──
    inline constexpr int kList = 1536, kChunk = 128;
    struct GenIn { i32 w; u16 m; u8 a, k; };
    struct GenO { u32 key[3]; i32 rank[3]; u16 n, flag; u16 tested, looked; };   // flag 1: more points than the list holds, 2: a ray met more walls than a lane holds, 4: a kind left to the processor
    struct GenS { u32 q[kList]; u32 sorted[64]; float ct[32][kRayMem]; i32 n, sure; u32 pass, flag; };
    MFO_HD inline int LowBit(u32 b) { int i = 0; while (!(b >> i & 1u)) ++i; return i; }
    MFO_HD inline u32 PackQ(i32 q, u32 key) { q = K::Min(65535 + 65535, (std::max)(q, -1000) + 1000); return static_cast<u32>(q) << 15 | key; }   // (rank, key) in one number: 17 and 15 bits
    template <class G> MFO_HD inline bool RankOf(SpotKind k, const G& g, const PlaceD& pl, const MV::Cand& c, float& r) {
        switch (k) { case SpotKind::Firing: return spots::GenFiring(g, c, r); case SpotKind::Cover: return spots::GenCover(g, c, r); case SpotKind::HighGround: return spots::GenHighGround(g, c, r);
        case SpotKind::Chokepoint: if (!g.foe || !g.act.melee || pl.T.port[2 * c.key] == 0 || !(D3(c.p, g.target) < D3(g.m.p, g.target))) return false; r = c.walk; return true;
        case SpotKind::Flank: return spots::GenFlank(g, c, r); case SpotKind::HealReach: return spots::GenHealReach(g, c, r); case SpotKind::Peel: return spots::GenPeel(g, c, r); case SpotKind::Regroup: return spots::GenRegroup(g, c, r); case SpotKind::ReachUnreach: return spots::GenReachUnreach(g, c, r); default: return false; } }
    template <class P> MFO_HD inline void Gen(P& p, const WinK& w, const PlaceD& pl, const GenIn& u, GenS& s, GenO& out, bool plant) {
        const auto& pic = w.pic; const auto& t = w.t; const MV::Member& m = pic.party.items[u.m]; const SpotKind kind = static_cast<SpotKind>(u.k); const MV::CheckId check = MV::kSpotRules[u.k].check; const auto g = pass::MakeGen(pic, pl.v, t, u.m, u.a);
        p.One([&] { s.n = 0; s.flag = kind == SpotKind::Kite || kind == SpotKind::RetreatExit ? 4u : 0u; });
        const i32 tri = m.tri; const Src src = SrcOf(pl, tri, m.p); const u32 from = pl.T.nearAt[tri]; const int nn = static_cast<int>(pl.T.nearAt[tri + 1] - from); const float R = t.spotRadius, off = D3(m.p, pl.v.cen[static_cast<std::size_t>(tri)]); const float* row = pl.T.dist + static_cast<std::size_t>(tri) * static_cast<std::size_t>(pl.T.n);
        const bool dark = m.wantsDark && !pic.lightField.samples.empty(), sample = g.act.moveOnly && g.act.sight == Sight::Occluded && check != MV::CheckId::None; const int need = check == MV::CheckId::None ? MV::kMoveBudget.perGen : MV::kMoveBudget.geomPerGen; const float slope = kind == SpotKind::Peel ? 0.25f : 1.0f;
        const auto lit = [&](const V3& q) { return t.lightGenU * (pass::LitShare(pic, q, t) + (pass::LitShare(pic, pass::Between(m.p, q, 0.25f), t) + pass::LitShare(pic, pass::Between(m.p, q, 0.5f), t) + pass::LitShare(pic, pass::Between(m.p, q, 0.75f), t)) / 3.0f); };
        int looked = 0;
        for (int at = 0; at < nn; at += kChunk) {   // nearest first, so he stops when nothing farther out can still be among the first
            p.Each(K::Min(kChunk, nn - at), [&](int j) { if (plant && at + j == 0) return; const i32 b = pl.T.near[from + static_cast<u32>(at + j)]; if (pl.v.tris[static_cast<std::size_t>(b)].flags & EQ::kTriWater) return; const float d = WalkFrom(pl, src, b); if (!(d <= R)) return;
                const V3 c = pl.v.cen[static_cast<std::size_t>(b)]; const MeshF& M = pl.T.mf[b]; const float area = 0.5f * K::Abs((M.p[1].x - M.p[0].x) * (M.p[2].y - M.p[0].y) - (M.p[1].y - M.p[0].y) * (M.p[2].x - M.p[0].x)); const int np = area > t.spotSplitArea ? 4 : 1;
                for (int k = 0; k < np; ++k) { MV::Cand cd; cd.key = MV::KeyOfPoint(b, k); cd.p = PointP(pl, cd.key); cd.tri = b; cd.walk = b == tri ? D3(m.p, cd.p) : d + D3(c, cd.p); cd.lit = 0.0f; float r = 0.0f;
                    if (!RankOf(kind, g, pl, cd, r) || !K::IsFinite(r) || RefusedIn(w.trust.refused.items, w.trust.refused.count, m.id, cd.key)) continue; if (dark) cd.lit = lit(cd.p); const int i = P::Take(&s.n); if (i < kList) s.q[i] = PackQ(pass::QDist(r + cd.lit), static_cast<u32>(cd.key)); } });
            looked = at + kChunk; if (sample || at + kChunk >= nn) continue;
            const u32 sureQ = PackQ(static_cast<i32>(K::Floor(slope * (std::max)(0.0f, row[pl.T.near[from + static_cast<u32>(at + kChunk)]] - off))) - 1, 0); p.One([&] { s.sure = 0; }); p.Each(K::Min(s.n, kList), [&](int i) { if (s.q[i] < sureQ) (void)P::Take(&s.sure); }); if (s.sure >= need) break; }
        const int n = K::Min(s.n, kList), G = MV::kMoveBudget.geomPerGen; const bool spread = sample && n > G; const int first = K::Min(n, G);
        p.Each(n, [&](int i) { const u32 q = s.q[i]; int rk = 0; for (int x = 0; x < n; ++x) rk += s.q[x] < q; if (!spread) { if (rk < G) s.sorted[rk] = q; } else { const int y = static_cast<int>((static_cast<long>(rk) * G + n - 1) / n); if (y < G && static_cast<int>(static_cast<long>(y) * n / G) == rk) s.sorted[y] = q; } });
        int kept = 0, tested = 0; p.One([&] { out = {}; });
        for (int at = 0; at < first && kept < 3; at += 32) { p.One([&] { s.pass = 0; });
            p.Each(K::Min(32, first - at), [&](int j) { const u32 key = s.sorted[at + j] & 0x7FFFu; bool ok = true, whole = true; if (check != MV::CheckId::None) { const V3 q = PointP(pl, key); float* ct = s.ct[P::Slot(j)]; if (check == MV::CheckId::Sight) ok = SeesP(pl, g.target, q, t.spotEyeU, ct, whole); else for (int k = 0; k < 2 && ok; ++k) if (const MV::Foe* f = spots::ThreatOf(g, static_cast<std::size_t>(k))) ok = !SeesP(pl, f->p, q, t.spotEyeU, ct, whole); }
                if (ok) P::Or(&s.pass, 1u << j); if (!whole) P::Or(&s.flag, 2u); });
            const u32 bits = s.pass; p.One([&] { u32 b = bits; for (int k = kept; k < 3 && b; ++k, b &= b - 1) { const int j = LowBit(b); const u32 key = s.sorted[at + j] & 0x7FFFu; const i32 bt = static_cast<i32>(key >> 2); const V3 q = PointP(pl, key); const float walk = bt == tri ? D3(m.p, q) : WalkSum(pl, src, bt) + D3(pl.v.cen[static_cast<std::size_t>(bt)], q); out.key[k] = key; out.rank[k] = k * 100000 + K::Min(99999, pass::QDist(walk)); } });
            int c = 0; for (u32 b = bits; b; b &= b - 1) ++c; kept = K::Min(3, kept + c); tested += K::Min(32, first - at); }
        p.One([&] { out.n = static_cast<u16>(kept); out.flag = static_cast<u16>(s.flag | (s.n > kList ? 1u : 0u)); out.tested = static_cast<u16>(check == MV::CheckId::None ? 0 : tested); out.looked = static_cast<u16>(K::Min(looked, nn)); }); }

    // ── Pool: the hits of every unit made one list (Merge), each with its exits and doorways (Place), the best 64 (Select) ──
    inline constexpr int kRaw = 192, kPool = 80;
    struct PoolS { u32 kinds[kRaw], pk[kMem]; i32 rank[kRaw]; u64 key[kRaw]; u8 state[kRaw], exits[kRaw]; i32 fresh; };   // state 0 = a repeat, 1 = its first, 2 = fresh and kept
    struct PoolO { MV::Spot s[kPool]; i32 n, flag, generated; };
    template <class P> MFO_HD inline void Pool(P& p, const WinK& w, const PlaceD& pl, PoolS& s, PoolO& out, bool plant) {
        const int n = w.raw.count, n0 = w.pool0.count; if (n > kRaw || n0 > kMem) { p.One([&] { out.flag = 1; out.n = 0; }); return; }
        p.Each(n, [&](int i) { s.kinds[i] = 0; s.rank[i] = 0x7fffffff; s.key[i] = w.raw[i].s.key; s.state[i] = 0; }); p.Each(n0, [&](int i) { s.pk[i] = w.pool0[i].kinds; }); p.One([&] { s.fresh = 0; });
        p.Each(n, [&](int i) { int f = 0; while (s.key[f] != s.key[i]) ++f; P::Or(&s.kinds[f], w.raw[i].s.kinds); P::Min(&s.rank[f], w.raw[i].rank); if (f == i) s.state[i] = 1; });
        p.Each(n, [&](int i) { if (!s.state[i]) return; const V3 q = PointP(pl, s.key[i]); s.exits[i] = spots::ExitsOf(pl.T.oct[s.key[i]], q, w.pic.foes, w.t); if (s.exits[i] == 0) s.kinds[i] &= ~MV::KindBit(SpotKind::RetreatExit); int in = -1; for (int k = 0; k < n0 && !plant; ++k) if (w.pool0[k].key == s.key[i]) in = k; if (in >= 0) { P::Or(&s.pk[in], s.kinds[i]); s.state[i] = 3; } else if (!s.kinds[i]) s.state[i] = 3; });
        const int room = MV::kMoveBudget.spots - n0; p.Each(n, [&](int i) { if (s.state[i] != 1) return; int r = 0; for (int k = 0; k < n; ++k) r += (s.state[k] == 1 || s.state[k] == 2) && (s.rank[k] < s.rank[i] || (s.rank[k] == s.rank[i] && s.key[k] < s.key[i])); if (r < room) { s.state[i] = 2; (void)P::Take(&s.fresh); } });
        const auto place = [&](u64 key) { int r = 0; for (int k = 0; k < n; ++k) r += s.state[k] == 2 && s.key[k] < key; for (int k = 0; k < n0; ++k) r += w.pool0[k].key < key; return r; };
        p.Each(n, [&](int i) { if (s.state[i] != 2) return; const int r = place(s.key[i]); if (r >= kPool) return; MV::Spot& o = out.s[r]; o.key = s.key[i]; o.p = PointP(pl, s.key[i]); o.tri = static_cast<i32>(s.key[i] >> 2); o.kinds = s.kinds[i]; o.portals[0] = pl.T.port[2 * s.key[i]]; o.portals[1] = pl.T.port[2 * s.key[i] + 1]; o.exits = s.exits[i]; });
        p.Each(n0, [&](int i) { const int r = place(w.pool0[i].key); if (r >= kPool) return; MV::Spot& o = out.s[r]; o = w.pool0[i]; o.kinds = s.pk[i]; }); p.One([&] { out.n = n0 + s.fresh; out.flag = 0; }); }

    // ── Offer: is that pooled spot any good for this member and action, kind by kind ──
    struct OfferIn { i32 w; i16 spot; u8 m, a; };
    MFO_HD inline u32 Offer(const WinK& w, const PlaceD& pl, const OfferIn& q, float* ct, bool plant) {
        const auto& pic = w.pic; const auto& t = w.t; const MV::Spot& sp = pic.pool.items[q.spot]; const MV::Member& m = pic.party.items[q.m]; if (RefusedIn(w.trust.refused.items, w.trust.refused.count, m.id, sp.key)) return 0; const bool own = m.commit.on && m.commit.key == sp.key;
        MV::Cand c{ sp.key, sp.p, sp.tri, WalkToP(pl, SrcOf(pl, m.tri, m.p), m.p, sp.tri, sp.p, t.spotRadius), 0.0f }; if (c.walk < 0.0f) { if (!own) return 0; c.walk = D3(m.p, sp.p); }
        const MFO::Iaus::RankedAction& a = m.top[q.a]; const auto g = pass::MakeGen(pic, pl.v, t, q.m, q.a); const bool same = own && a.family == m.commit.act.family && a.target == m.commit.act.target; u32 want = 0, mask = 0; bool look = false, hide = false, whole = true;
        for (u32 k = 1; k < kSpotKindCount; ++k) { const MV::SpotRule& row = MV::kSpotRules[k]; if (!((plant ? ~0u : sp.kinds) & w.allowed & m.kinds & (1u << k)) || !row.gen || !MV::Pairs(row.kind, a)) continue; if (same && (m.commit.kinds & (1u << k))) { if (spots::KeptHolds(row.kind, g, c)) mask |= 1u << k; continue; }
            if (row.kind == SpotKind::Kite || row.kind == SpotKind::RetreatExit) { whole = false; continue; }   // not in the dense form: the window goes to the processor
            float r = 0.0f; if (!RankOf(row.kind, g, pl, c, r) || !K::IsFinite(r)) continue; if (row.check == MV::CheckId::None) mask |= 1u << k; else { want |= 1u << k; look = look || row.check == MV::CheckId::Sight; hide = hide || row.check == MV::CheckId::Cover; } }
        if (look) look = SeesP(pl, g.target, sp.p, t.spotEyeU, ct, whole); if (hide) for (std::size_t k = 0; k < 2 && hide; ++k) if (const MV::Foe* f = spots::ThreatOf(g, k)) hide = !SeesP(pl, f->p, sp.p, t.spotEyeU, ct, whole);
        for (u32 k = 1; k < kSpotKindCount; ++k) if (want & (1u << k)) { const bool sight = MV::kSpotRules[k].check == MV::CheckId::Sight; if (sight ? look : hide) mask |= 1u << k; }
        return whole ? mask : mask | 0x80000000u; }

    // ── Route: the way to a spot, its length, climb, doorways, and how much of it his foes see ──
    struct RouteIn { i32 w; i16 m, spot; };
    struct RouteO { MV::PathPair p; i32 have, flag, cached; };   // have 0 = no way there. flag 1: past the lane's room, 2: a ray over its walls
    MFO_HD inline void Route(const WinK& w, const PlaceD& pl, const RouteIn& q, LaneK& L, float* ct, RouteO& o, bool plant) {
        const MV::Member& m = w.pic.party.items[q.m]; const MV::Spot& sp = w.pic.pool.items[q.spot]; o.flag = 0; o.p.member = static_cast<u32>(q.m); o.p.spot = q.spot; o.p.exposedSec = 0.0f; MV::PathFact& f = o.p.path; WayTo(w, pl, m, { m.id, m.tri, sp.key, sp.tri, false }, sp.p, L, f, o.flag, o.cached, plant); o.have = f.reachable && !o.flag; if (!o.have) return;
        int seen = 0; bool whole = true; for (int i = 0; i < f.nAt; ++i) for (int k = 0; k < 2; ++k) { const i32 e = m.threats[static_cast<std::size_t>(k)]; if (e >= 0 && SeesP(pl, w.pic.foes.items[e].p, f.at[static_cast<std::size_t>(i)], w.t.spotEyeU, ct, whole)) { ++seen; break; } }
        if (f.nAt) o.p.exposedSec = static_cast<float>(seen) / static_cast<float>(f.nAt) * (f.length / (m.speed > 1.0f ? m.speed : 1.0f)); if (!whole) o.flag = 2; }

    // ── Asks: which sight questions the window buys: each member's best places in rounds, what is known already left out, last window's leftovers first ──
    inline constexpr int kPairs = 64, kAskSlots = kMem + 5 * kPairs;
    struct AskS { i32 q[kPairs], order[kPairs], rank[kPairs]; u8 first[kPairs]; u32 viewer[kAskSlots]; i32 spot[kAskSlots]; u8 use[kAskSlots]; };   // spot: the pool's index, -1 - member = where he stands
    struct AskO { MV::RayAsk a[32]; i32 n, total, flag; };
    template <class P> MFO_HD inline void Asks(P& p, const WinK& w, AskS& s, AskO& out, bool plant) {
        const auto& pic = w.pic; const int np = pic.party.count, nq = pic.work.pairs.count, no = pic.work.offers.count; if (nq > kPairs || np > kMem) { p.One([&] { out.flag = 1; out.n = 0; }); return; } const MV::PathPair* pairs = pic.work.pairs.items;
        p.Each(nq, [&](int i) { s.q[i] = 0; }); p.Each(kPairs, [&](int i) { s.order[i] = -1; }); p.Each(np + 5 * nq, [&](int i) { s.use[i] = 0; });
        p.Each(no, [&](int i) { const MV::SpotOffer& o = pic.work.offers.items[i]; int k = 0; while (k < nq && (pairs[k].member != o.member || pairs[k].spot != o.spot)) ++k; if (k == nq) return; const pass::Triple x = TripleOf(w, pic, o.member, o.action, o.spot, &pairs[k], o.kinds); const i32 q = static_cast<i32>(pass::Quant(pass::ScoreTriple(pic, x, w.profiles, w.t))); if (q > 0) P::Max(&s.q[k], q << 2 | (3 - o.action)); });
        p.Each(nq, [&](int i) { int r = 0; const i32 q = s.q[i] >> 2; for (int k = 0; k < nq; ++k) r += pairs[k].member == pairs[i].member && (s.q[k] >> 2) > 0 && ((s.q[k] >> 2) > q || ((s.q[k] >> 2) == q && pairs[k].spot < pairs[i].spot)); s.rank[i] = r; });
        p.Each(nq, [&](int i) { const i32 q = s.q[i] >> 2; if (q <= 0) return; int r = 0; for (int k = 0; k < nq; ++k) { const i32 u = s.q[k] >> 2; if (u <= 0 || k == i) continue; r += s.rank[k] != s.rank[i] ? s.rank[k] < s.rank[i] : u != q ? u > q : pairs[k].member != pairs[i].member ? pairs[k].member < pairs[i].member : pairs[k].spot < pairs[i].spot; } s.order[r] = i; });
        p.Each(nq, [&](int r) { const int i = s.order[r]; s.first[r] = 0; if (i < 0) return; s.first[r] = 1; for (int k = 0; k < r; ++k) if (pairs[s.order[k]].spot == pairs[i].spot) s.first[r] = 0; });
        const auto known = [&](u64 key, u32 who, float age) { const auto it = pic.facts.find({ key, who }); return it != pic.facts.end() && pic.t - it->second.t < static_cast<double>(age); };
        const auto put = [&](int slot, i32 spot, u32 who, float age) { const u64 key = spot >= 0 ? pic.pool.items[spot].key : MV::KeyOfStay(pic.party.items[-1 - spot].id); if (known(key, who, age) && !plant) return; V3 at; i32 tri = -1; if (!pass::ActorAt(pic, who, at, tri)) return; s.spot[slot] = spot; s.viewer[slot] = who; s.use[slot] = 1; };
        p.Each(np, [&](int i) { const MV::Member& m = pic.party.items[i]; if (!m.fixed || !pass::Sighted(m.commit.act)) return; int k = 0; while (k < pic.pool.count && pic.pool.items[k].key != m.commit.key) ++k; if (k < pic.pool.count) put(i, k, m.commit.act.target, w.t.spotKeptAgeSec); });
        p.Each(nq, [&](int r) { const int i = s.order[r]; if (i < 0) return; const i32 spot = pairs[i].spot; int before = 0; for (int k = 0; k <= r; ++k) { if (pairs[s.order[k]].spot == spot) break; before += s.first[k]; } if (before >= MV::kMoveBudget.answeredSpots) return;
            const MV::Member& m = pic.party.items[pairs[i].member]; const auto& a = m.top[static_cast<std::size_t>(3 - (s.q[i] & 3))]; const int at = np + 5 * r; if (pass::Sighted(a)) put(at, spot, a.target, kInf); for (int f = 0; f < 2; ++f) if (m.threats[static_cast<std::size_t>(f)] >= 0) { const u32 who = pic.foes.items[m.threats[static_cast<std::size_t>(f)]].id; put(at + 1 + f, spot, who, kInf); if (s.rank[i] == 0) put(at + 3 + f, -1 - static_cast<i32>(pairs[i].member), who, kInf); } });
        const int slots = np + 5 * nq; p.Each(slots, [&](int i) { if (!s.use[i]) return; for (int k = 0; k < i; ++k) if (s.use[k] && s.spot[k] == s.spot[i] && s.viewer[k] == s.viewer[i]) { s.use[i] = 5; return; }   // asked already, by somebody before him. 5 still counts as asked for whoever comes later
            if (i < np) { s.use[i] = 2; return; } const u64 key = s.spot[i] >= 0 ? pic.pool.items[s.spot[i]].key : MV::KeyOfStay(pic.party.items[-1 - s.spot[i]].id); bool was = false; for (const MV::RayAsk& c : w.carried) was = was || (c.spot == key && c.viewer == s.viewer[i]); s.use[i] = was ? 3 : 4; });
        p.One([&] { int n = 0; for (int i = 0; i < slots; ++i) n += s.use[i] >= 2 && s.use[i] <= 4; out.total = n; out.n = K::Min(n, 32); out.flag = 0; });
        p.Each(slots, [&](int i) { const u8 u = s.use[i]; if (u < 2 || u > 4) return; int r = 0; for (int k = 0; k < slots; ++k) r += s.use[k] >= 2 && (s.use[k] < u || (s.use[k] == u && k < i)); if (r >= 32) return; MV::RayAsk a; a.viewer = s.viewer[i]; a.t = pic.t; if (s.spot[i] >= 0) { a.spot = pic.pool.items[s.spot[i]].key; a.p = pic.pool.items[s.spot[i]].p; } else { const MV::Member& m = pic.party.items[-1 - s.spot[i]]; a.spot = MV::KeyOfStay(m.id); a.p = m.p; } (void)pass::ActorAt(pic, a.viewer, a.viewerAt, a.viewerTri); out.a[r] = a; }); }

    // ── Look: the sim's answer to an ask (MoveWorld MoveRays): three rays, from the viewer's eye to the place's feet, middle and head ──
    MFO_HD inline u8 Look(const PlaceD& pl, const MV::RayAsk& a, float* ct) { bool whole = true; const V3 eye{ a.viewerAt.x, a.viewerAt.y, a.viewerAt.z + W0::kEye }; for (int h = 0; h < 3; ++h) { const V3 to{ a.p.x, a.p.y, a.p.z + (h == 0 ? 16.0f : h == 1 ? 66.0f : 108.0f) }; if ((!pl.solid && D3(eye, to) <= W0::kMargin) || RayFlat(pl, eye, to, ct, whole)) return 1; } return whole ? 0 : 2; }

    // ── Answer: the answers become facts, the facts one sorted list again ──
    inline constexpr int kFacts = 160;
    struct AnswerS { u8 good[64]; i32 n; u32 marks[kMem]; Raw<MV::PairFact, 64> f; };
    struct AnswerO { Kern::KPair<MV::PairKey, MV::PairFact> rows[kFacts]; u32 marks[kMem]; i32 n, flag; };
    template <class P> MFO_HD inline void Answer(P& p, const WinK& w, AnswerS& s, AnswerO& out, bool plant) {
        const auto& pic = w.pic; const auto& t = w.t; const int na = w.answers.count, ne = pic.facts.rows.count, np = pic.party.count; if (na > 64 || ne + na > kFacts || np > kMem) { p.One([&] { out.flag = 1; out.n = 0; }); return; }
        p.Each(np, [&](int i) { s.marks[i] = pic.party.items[i].marks; }); p.One([&] { s.n = 0; });
        p.Each(na, [&](int i) { s.good[i] = 0; const MV::RayAnswer& a = w.answers[i]; if (a.sees == MFO::Iaus::Tri::Unknown) return; const MV::RayAsk* q = nullptr; for (const MV::RayAsk& k : w.late) if (k.spot == a.spot && k.viewer == a.viewer) { q = &k; break; } if (!q) for (const MV::RayAsk& k : w.asks) if (k.spot == a.spot && k.viewer == a.viewer) { q = &k; break; } if (!q) return;
            for (int k = 0; k < i; ++k) if (w.answers[k].spot == a.spot && w.answers[k].viewer == a.viewer && w.answers[k].sees != MFO::Iaus::Tri::Unknown) return;   // the question is closed
            MV::PairFact f; f.sees = a.sees; f.spotAt = q->p; f.t = q->t; f.actorAt = q->viewerAt; f.actorTri = q->viewerTri; if (K::IsFiniteD(a.t) && a.t >= 0.0 && pass::Finite(a.viewerAt)) { f.t = a.t; f.actorAt = a.viewerAt; f.actorTri = MV::kAnyTri; }
            if (a.sees == MFO::Iaus::Tri::No && pic.t - f.t <= static_cast<double>(t.spotKeptAgeSec)) for (int k = 0; k < np; ++k) { const MV::Member& m = pic.party.items[k]; if (m.fixed && m.commit.key == a.spot && m.commit.act.target == a.viewer && pass::Sighted(m.commit.act)) P::Or(&s.marks[k], static_cast<u32>(MV::kMarkSightLost)); }
            if (!plant && pass::Stale(pic, { a.spot, a.viewer }, f, (std::max)(pic.t, f.t), t)) return; if (const auto it = pic.facts.find({ a.spot, a.viewer }); it != pic.facts.end() && !(it->second.t <= f.t)) return; s.f[i] = f; s.good[i] = 1; (void)P::Take(&s.n); });
        const auto less = [](const MV::PairKey& a, const MV::PairKey& b) { return a < b; };
        p.Each(ne, [&](int i) { const auto& e = pic.facts.rows.items[i]; int r = i; bool gone = false; for (int k = 0; k < na; ++k) { if (!s.good[k]) continue; const MV::PairKey key{ w.answers[k].spot, w.answers[k].viewer }; if (less(key, e.first)) ++r; else if (!less(e.first, key)) gone = true; } for (int k = 0; k < na; ++k) if (s.good[k]) { const MV::PairKey key{ w.answers[k].spot, w.answers[k].viewer }; const auto it = pic.facts.find(key); if (it != pic.facts.end() && less(key, e.first)) --r; } if (!gone) out.rows[r] = e; });
        p.Each(na, [&](int i) { if (!s.good[i]) return; const MV::PairKey key{ w.answers[i].spot, w.answers[i].viewer }; int r = pic.facts.At(key); for (int k = 0; k < na; ++k) if (k != i && s.good[k]) { const MV::PairKey o{ w.answers[k].spot, w.answers[k].viewer }; if (less(o, key) && pic.facts.find(o) == pic.facts.end()) ++r; } out.rows[r].first = key; out.rows[r].second = s.f[i]; });
        p.One([&] { int fresh = 0; for (int k = 0; k < na; ++k) if (s.good[k] && pic.facts.find({ w.answers[k].spot, w.answers[k].viewer }) == pic.facts.end()) ++fresh; out.n = ne + fresh; out.flag = 0; for (int i = 0; i < np; ++i) out.marks[i] = s.marks[i]; }); }

    // ── Close: the table of (member, action, place), one member placed a round, his marks put on the others (Phase3), the commits and the orders (Adopt, Orders) ──
    inline constexpr int kTrip = 192;
    struct CloseS { Raw<pass::Plan, kMem> plans; u8 open[kMem]; i32 pick[kMem]; float stay[kMem], inc[kMem]; i32 q[kTrip]; float score[kTrip]; i16 spot[kTrip], pair[kTrip]; u8 m[kTrip], a[kTrip], dead[kTrip], incumbent[kTrip]; u32 kinds[kTrip]; i32 n, topQ; u32 topK; };
    struct CloseO { struct A { i32 spot = -1; u32 kinds = 0; float score = 0; u8 action = 254, kept = 0, on = 0, mode = 0; u32 gen = 0; V3 p; float leashR = 0; i32 tri = -1; } a[kMem]; i32 n = 0, flag = 0; };   // spot -1 = he stays. action: his own, 254 = none, 255 = his commit's
    struct Trip { SpotFacts f; float scale; };   // kept between the rounds in the window's own room, not in shared memory
    template <class P> MFO_HD inline void Close(P& p, const WinK& w, CloseS& s, Trip* room, CloseO& out, bool plant) {
        const auto& pic = w.post; const auto& t = w.t; const int np = pic.party.count, no = pic.work.offers.count, nq = pic.work.pairs.count; const MV::PathPair* pairs = pic.work.pairs.items; if (np > kMem || 6 * np + no > kTrip) { p.One([&] { out.flag = 1; }); return; }
        const auto indexOf = [&](u64 key) { for (int k = 0; k < pic.pool.count; ++k) if (pic.pool.items[k].key == key) return k; return -1; };
        const auto plan = [&](int i, const MV::Spot* sp, const MFO::Iaus::RankedAction* a) { const MV::Member& m = pic.party.items[i]; pass::Plan& o = s.plans[i]; o.set = true; o.p = sp ? sp->p : m.p; o.portals[0] = sp ? sp->portals[0] : m.portals[0]; o.portals[1] = sp ? sp->portals[1] : m.portals[1]; o.key = sp ? sp->key : MV::KeyOfStay(m.id); const MV::Foe* f = a && pass::Sighted(*a) && a->target != m.id ? pass::ById(pic.foes, a->target) : nullptr; o.lane = f != nullptr; if (f) o.to = f->p; };
        p.Each(kMem, [&](int i) { s.plans[i] = pass::Plan{}; s.open[i] = 0; s.pick[i] = -1; }); p.One([&] { s.n = 0; });
        p.Each(np, [&](int i) { const MV::Member& m = pic.party.items[i]; if (m.fixed) if (const int k = indexOf(m.commit.key); k >= 0) { plan(i, &pic.pool.items[k], &m.commit.act); return; } if (!m.decides || m.nTop == 0 || !pass::Finite(m.p)) { if (pass::Finite(m.p)) plan(i, nullptr, nullptr); return; } s.open[i] = 1; });
        const auto row = [&](u32 mi, u8 ai, i32 si, i32 pi, u32 mask) { const int k = P::Take(&s.n); const pass::Triple x = TripleOf(w, pic, mi, ai, si, pi >= 0 ? &pairs[pi] : nullptr, mask); room[k].f = x.f; room[k].scale = x.scale; s.spot[k] = static_cast<i16>(si); s.pair[k] = static_cast<i16>(pi); s.m[k] = static_cast<u8>(mi); s.a[k] = ai; s.kinds[k] = mask; s.incumbent[k] = x.incumbent; s.dead[k] = 0; };
        const int all = 6 * np + no; p.Each(all, [&](int i) { if (i < 6 * np) { const int mi = i / 6, ai = i / 2 % 3; const MV::Member& m = pic.party.items[mi]; if (!s.open[mi] || ai >= m.nTop) return; if (i & 1) { if (!spots::HoldOffered(pic, m, m.top[static_cast<std::size_t>(ai)], t)) return; } row(static_cast<u32>(mi), static_cast<u8>(ai), -1, -1, MV::KindBit(i & 1 ? SpotKind::Hold : SpotKind::Stay)); return; }
            const MV::SpotOffer& o = pic.work.offers.items[i - 6 * np]; if (!s.open[o.member]) return; int k = 0; while (k < nq && (pairs[k].member != o.member || pairs[k].spot != o.spot)) ++k; if (k < nq) row(o.member, o.action, o.spot, k, o.kinds); });
        const int n = s.n; bool first = true;
        for (int round = 0; round <= kMem; ++round) {
            p.Each(n, [&](int i) { if (s.dead[i] || !s.open[s.m[i]]) return; const int mi = s.m[i]; const MV::Member& m = pic.party.items[mi]; const auto& a = m.top[s.a[i]]; const MV::Spot* sp = s.spot[i] >= 0 ? &pic.pool.items[s.spot[i]] : nullptr; const Kern::KSpan<const pass::Plan> plans(&s.plans[0], np); if (sp && pass::Taken(*sp, static_cast<std::size_t>(mi), plans)) { s.dead[i] = 1; return; }
                SpotFacts f = room[i].f; pass::FillMarks(f, pic, static_cast<std::size_t>(mi), a, sp, s.pair[i] >= 0 ? &pairs[s.pair[i]] : nullptr, plans); if (!first && f == room[i].f) return; room[i].f = f; float x = a.score * room[i].scale * spots::ScoreSpot(f, a.Kind(), w.profiles.rows[m.classId], t, nullptr); x = K::IsFinite(x) && x > 0.0f ? x : 0.0f; s.score[i] = x; s.q[i] = static_cast<i32>(pass::Quant(x)); });
            first = false; p.Each(np, [&](int i) { s.stay[i] = 0.0f; s.inc[i] = -1.0f; }); p.One([&] { s.topQ = -1; s.topK = 0xffffffffu; });
            p.Each(n, [&](int i) { if (s.dead[i] || !s.open[s.m[i]]) return; if (s.spot[i] < 0) P::Max(&s.stay[s.m[i]], s.score[i]); else if (s.incumbent[i]) P::Max(&s.inc[s.m[i]], s.score[i]); });
            const auto may = [&](int i) { if (s.dead[i] || !s.open[s.m[i]]) return false; const float inc = s.inc[s.m[i]]; if (s.kinds[i] == MV::KindBit(SpotKind::Hold) && inc >= 0.0f) return false; if (s.spot[i] >= 0 && !s.incumbent[i]) { const float bar = inc >= 0.0f ? inc : s.stay[s.m[i]]; if (!(s.score[i] > 0.0f) || (!plant && s.q[i] <= static_cast<i32>(pass::Quant(bar * (1.0f + t.spotPreempt))))) return false; } return true; };
            const auto keyOf = [&](int i) { return static_cast<u32>(s.m[i]) << 24 | static_cast<u32>(s.spot[i] + 1) << 12 | static_cast<u32>(s.a[i]) << 9 | static_cast<u32>(s.kinds[i] == MV::KindBit(SpotKind::Hold)) << 8; };   // the order between equals: member, place, action, stay before hold
            p.Each(n, [&](int i) { if (may(i)) P::Max(&s.topQ, s.q[i]); }); if (s.topQ < 0) break; p.Each(n, [&](int i) { if (s.q[i] == s.topQ && may(i)) P::MinU(&s.topK, keyOf(i)); });
            p.Each(n, [&](int i) { if (s.q[i] != s.topQ || keyOf(i) != s.topK || !may(i)) return; const int mi = s.m[i]; s.pick[mi] = i; plan(mi, s.spot[i] >= 0 ? &pic.pool.items[s.spot[i]] : nullptr, &pic.party.items[mi].top[s.a[i]]); }); p.One([&] { s.open[s.topK >> 24] = 0; }); }
        p.Each(np, [&](int i) { const MV::Member& m = pic.party.items[i]; typename CloseO::A o; MV::Assignment a; a.who = m.id; a.p = m.p; a.tri = m.tri; a.kinds = MV::KindBit(SpotKind::Stay); if (m.decides) { const int k = s.pick[i]; if (m.fixed) { a.spot = indexOf(m.commit.key); a.act = m.commit.act; a.kinds = m.commit.kinds; a.kept = true; o.action = 255; }
                else if (k >= 0) { a.act = m.top[s.a[k]]; a.score = s.score[k]; o.action = s.a[k]; if (s.spot[k] >= 0) { a.spot = s.spot[k]; a.kinds = s.kinds[k]; a.kept = s.incumbent[k]; } else if (s.kinds[k] == MV::KindBit(SpotKind::Hold)) { a.kinds = s.kinds[k]; a.kept = spots::HoldPoint(m, a.p, a.tri); } } if (a.spot >= 0) { a.p = pic.pool.items[a.spot].p; a.tri = pic.pool.items[a.spot].tri; } }
            MV::MoveOrder r; if (m.decides) r = pass::OrderOf(pic, m, a, t); r.gen = m.order.gen + (r.Same(m.order) ? 0u : 1u); o.spot = a.spot; o.kinds = a.kinds; o.score = a.score; o.kept = a.kept; o.on = m.decides ? a.spot >= 0 && (!m.fixed || m.commit.on) : m.commit.on; o.mode = static_cast<u8>(r.mode); o.gen = r.gen; o.p = r.p; o.tri = r.tri; o.leashR = r.leashR; out.a[i] = o; });
        p.One([&] { out.n = np; out.flag = 0; }); }
}
