#pragma once
// native/iaus/kernel/KSpots.h -- SPOTS IN THE KERNEL SUBSET: the kind table, the mesh helpers, the generators and their geometry checks, the kind rules and the
// spot score (GPU slice G5b, Docs/research/2026-12/gpu-g5-plan.md 1 to 5). iaus/Spots.h stays the contract and says what to edit for a new kind.
// MOVED, NOT REWRITTEN from iaus/Spots.h and Spots.cpp (_agentlogs/mfo/gpu-g5b-scripts/gen_spots.py regenerates this file and logs each substitution): one
// text over the picture, the view, the tuning and the working memory. iaus/Spots.cpp's functions are one call each with the host's types.
//   THE TABLE (kSpotRules) is in Move::, the bodies in Move::spots. They call each other as spots::X: an unqualified call could bind to the host's
//   out-of-line form through an argument's namespace.
//   WHO ANSWERS A RAY AND CheckExit's WALK is the caller's `o`: the host's HostOps (Spots.cpp: the profiled Env::CastRay, the picture's cache of
//   exit walks), KernelOps below (TryCastRay, computed fresh into the scratch).
//   A generator and a check are called by kind: GenOf, CheckOf (no function pointers in the subset).
// THE KERNEL ENTRIES: TryFlood, TryPoints, TryOpenOctants, TryCheck, TryGeomSees. false = a list refused a row (kernel/KMoveTypes.h CapsFor states the
//   bounds) or a ray did: the answer is void, fail the job. Each clears the scratch's own flags first, so a caller asks EACH one and passes a
//   false outward (MFO-B1020). The generators, the rules and the score fill no list.
// The spelling changes: MFO_HD; std:: sqrt / fabs / pow / isfinite -> K::; (std::min) -> K::Min; push_heap / pop_heap / sort -> Kern::; a.size() -> Kern::Count(a);
//   thread_local lists -> the scratch `s`; the terms' std::vector -> SpotTerms.
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KEnv.h"
#include "iaus/kernel/KEnvQuery.h"
#include "iaus/kernel/KList.h"
#include "iaus/kernel/KMoveTypes.h"
#include "iaus/kernel/KScore.h"
#include "iaus/kernel/KSnap.h"     // ClassGate
#include "iaus/kernel/KTuning.h"

#include <algorithm>   // std::max: constexpr, so host and device
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>

// ── the kind table ─────────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
namespace MFO::Iaus::Move {

    MFO_HD inline constexpr std::uint64_t F(Family a_f) { return std::uint64_t{ 1 } << static_cast<unsigned>(a_f); }
    template <class... Fs> MFO_HD inline constexpr std::uint64_t Families(Fs... a_f) { return (F(a_f) | ...); }
    // A kind's row: whether it has a generator (GenOf calls it by kind), which dear half (geometry rays) it has (CheckOf), what it pairs with, what it needs of the
    // mover. The host's kSpotKinds (iaus/Spots.h) is this row plus its name and its two functions' addresses.
    enum class CheckId : std::uint8_t { None = 0, Sight, Cover, Exit };
    struct SpotRule { SpotKind kind; bool gen; CheckId check; std::uint64_t families; std::uint32_t needs; };
    // A Scroll pairs as the family of the spell it reads (RankedAction::Kind).
    inline constexpr std::array<SpotRule, kSpotKindCount> kSpotRules = { {
        { SpotKind::Stay,        false, CheckId::None,  ~std::uint64_t{ 0 }, 0 },   // always exists, needs no generator
        { SpotKind::Firing,      true,  CheckId::Sight, Families(Family::Attack, Family::CastOffense, Family::CastControl, Family::Exploit, Family::Taunt), 0 },
        { SpotKind::Cover,       true,  CheckId::Cover, Families(Family::Retreat, Family::Disengage, Family::DrinkHealth, Family::DrinkMagicka, Family::DrinkStamina, Family::CastHeal, Family::CastBuff, Family::CastSummon, Family::CastWard), kNeedPin },
        { SpotKind::HighGround,  true,  CheckId::Sight, Families(Family::Attack, Family::CastOffense, Family::CastControl), 0 },   // offered UNPINNED (point + hold)
        { SpotKind::Chokepoint,  true,  CheckId::None,  Families(Family::Attack, Family::PowerAttack, Family::Taunt, Family::Block, Family::Bash), kNeedPin },
        { SpotKind::Flank,       true,  CheckId::None,  Families(Family::Attack, Family::PowerAttack, Family::Sneak, Family::Step), kNeedPin },
        { SpotKind::HealReach,   true,  CheckId::Sight, Families(Family::CastHeal, Family::CastBuff), 0 },
        { SpotKind::Peel,        true,  CheckId::None,  Families(Family::Attack, Family::PowerAttack, Family::Taunt, Family::Bash, Family::CastControl), 0 },
        { SpotKind::Kite,        true,  CheckId::None,  Families(Family::GiveGround, Family::BackOff, Family::Attack, Family::CastOffense), kNeedKite },
        { SpotKind::Regroup,     true,  CheckId::None,  Families(Family::Regroup, Family::Retreat), 0 },
        { SpotKind::LootRoute,   false, CheckId::None,  0, 0 },   // the logistics run's: no combat action pairs with it, so it is never offered here
        { SpotKind::RetreatExit, true,  CheckId::Exit, Families(Family::Retreat, Family::Disengage, Family::GiveGround, Family::BackOff, Family::DrinkHealth), kNeedDisengage },
        { SpotKind::ReachUnreach,true,  CheckId::Sight, Families(Family::Attack, Family::PowerAttack, Family::CastOffense, Family::CastControl), 0 },
        { SpotKind::Hold,        false, CheckId::None,  ~std::uint64_t{ 0 }, kNeedStrict },   // its gate is HoldOffered
    } };
    static_assert([] { for (std::size_t i = 0; i < kSpotKindCount; ++i) if (static_cast<std::size_t>(kSpotRules[i].kind) != i) return false; return true; }(), "kSpotRules is indexed by SpotKind");
    static_assert([] { int n = 0; for (const SpotRule& r : kSpotRules) n += r.gen; return n == kGenKinds; }(), "kGenKinds (kernel/KMoveTypes.h, the hit list's bound) counts the kinds with a generator");

    // The kinds whose places make a MOVE-ONLY action work (in reach AND in sight of its target).
    inline constexpr std::uint32_t kServesMoveOnly = KindBit(SpotKind::HealReach);
    [[nodiscard]] MFO_HD inline bool Pairs(SpotKind a_k, const RankedAction& a_a) {
        if (a_a.moveOnly && !(KindBit(a_k) & kServesMoveOnly)) return false;
        return a_a.Kind() < Family::kCount && (kSpotRules[static_cast<std::size_t>(a_k)].families & F(a_a.Kind())) != 0;
    }

}

namespace MFO::Iaus::Move::spots {

    // What a generator is asked: is this point of the mesh a spot of my kind for this member and this action, and how good (lower = better, world units)?
    template <class P, class V, class T, class Fl>
    struct GenInT {
        using Flood = Fl;
        const P& pic; const V& v; const T& t; const Member& m; const RankedAction& act;
        const Fl& own;
        Env::Vec3 target; bool hasTarget = false; const Foe* foe = nullptr; bool targetIsAlly = false; bool targetUnreachable = false;
    };
    using GenInK = GenInT<PartyPictureK, Env::ViewK, Kernel::MoveTuningView, FloodK>;
    template <class G>
    concept GenContract = requires(const G& g) {
        requires PicContract<std::remove_cvref_t<decltype(g.pic)>> && Env::EnvContract<std::remove_cvref_t<decltype(g.v)>> && Kernel::MoveTuningContract<std::remove_cvref_t<decltype(g.t)>>;
        requires FloodContract<typename G::Flood>;
    };

    // ── helpers ──
    [[nodiscard]] MFO_HD inline bool IsMove(Family f) {
        return f == Family::Retreat || f == Family::Regroup || f == Family::GiveGround || f == Family::Disengage || f == Family::BackOff || f == Family::Step;
    }
    [[nodiscard]] MFO_HD inline float Dist(const Env::Vec3& a, const Env::Vec3& b) { const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z; return K::Sqrt(x * x + y * y + z * z); }
    [[nodiscard]] MFO_HD inline float Dist2D(const Env::Vec3& a, const Env::Vec3& b) { const float x = a.x - b.x, y = a.y - b.y; return K::Sqrt(x * x + y * y); }
    [[nodiscard]] MFO_HD inline Env::Vec3 Mid(const Env::Vec3& a, const Env::Vec3& b) { return { 0.5f * (a.x + b.x), 0.5f * (a.y + b.y), 0.5f * (a.z + b.z) }; }
    template <Kernel::MoveTuningContract T>
    [[nodiscard]] MFO_HD inline Env::Vec3 Eye(Env::Vec3 p, const T& t) { p.z += t.spotEyeU; return p; }
    template <GenContract G>
    [[nodiscard]] MFO_HD inline const Foe* ThreatOf(const G& g, std::size_t i) {
        const auto k = g.m.threats[i];
        return k >= 0 && static_cast<std::size_t>(k) < Kern::Count(g.pic.foes) ? &g.pic.foes[static_cast<std::size_t>(k)] : nullptr;
    }
    // The distance the action works at: the range veto's side of the band, with a margin so a hold's drift does not leave it.
    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool InBand(const G& g, const Cand& c) { return g.act.reach > 0.0f && Dist(c.p, g.target) <= 0.9f * g.act.reach; }
    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool Ranged(const G& g) { return !g.act.melee; }
    template <Env::EnvContract V>
    [[nodiscard]] MFO_HD inline bool OpenTo(const V& v, const Env::Tri& n, const Env::Walker& w) {
        if (w.large && (n.flags & Env::kTriNoLarge)) return false;
        if (n.door < 0 || static_cast<std::size_t>(n.door) >= Kern::Count(v.doors)) return true;
        const auto s = v.doors[static_cast<std::size_t>(n.door)].state;
        return s == Env::DoorState::Open || (w.opensDoors && (s == Env::DoorState::Closed || w.unlocks));
    }
    template <Env::EnvContract V>
    [[nodiscard]] MFO_HD inline bool Walks(const V& v, Env::Edge e) { return e == Env::Edge::Walk || (e == Env::Edge::Portal && v.portalsOpen); }

    // ── the mesh ──
    // Dijkstra over triangle centres, nearest first, ties by triangle. An estimate of the walk: FindPath is the authority for a spot that is paired.
    template <Env::EnvContract V, FloodContract O, MeshContract M, SpotScrContract S>
    MFO_HD inline void Flood(const V& v, const Env::Vec3& from, std::int32_t tri, const Env::Walker& who, float radius, int maxTris, O& out, const M* mesh, S& s) {
        out.d.clear();
        if (tri < 0 || static_cast<std::size_t>(tri) >= Kern::Count(v.tris)) return;
        auto& heap = s.heap; heap.clear();   // the nearest first, ties by triangle
        const auto later = [](const HeapRow& a, const HeapRow& b) { return a.first != b.first ? a.first > b.first : a.second > b.second; };
        const auto push = [&](HeapRow n) { heap.push_back(n); Kern::HeapPush(heap.data(), Kern::Count(heap), later); };
        // One array kept by the caller, only the triangles touched are cleaned again (a 16k mesh cost 63 KB a flood, 60 to 80 floods a window). -1 = closed.
        auto& best = s.best; auto& touched = s.touched;
        if (Kern::Count(best) < Kern::Count(v.tris)) { best.resize(Kern::Count(v.tris), kInf); if (Kern::Count(best) < Kern::Count(v.tris)) return; }   // refused (a kernel list only): `overflow` says so
        for (const auto i : touched) best[static_cast<std::size_t>(i)] = kInf;
        touched.clear();
        out.cut = false; out.bound = radius;
        push({ 0.0f, tri }); best[static_cast<std::size_t>(tri)] = 0.0f; touched.push_back(tri);
        while (!heap.empty()) {
            Kern::HeapPop(heap.data(), Kern::Count(heap), later);
            const auto [d, at] = heap.back(); heap.pop_back();
            if (best[static_cast<std::size_t>(at)] < 0.0f) continue;
            if (static_cast<int>(Kern::Count(out.d)) >= maxTris) { out.cut = true; out.bound = d; break; }
            best[static_cast<std::size_t>(at)] = -1.0f;
            out.d.push_back({ at, d });
            const Env::Tri& T = v.tris[static_cast<std::size_t>(at)];
            const bool known = mesh && at != tri;   // from a triangle's middle the two lengths are the mesh's own
            const Env::Vec3 here = at == tri ? from : known ? Env::Vec3{} : Env::q::Centroid(v, at);
            for (int k = 0; k < 3; ++k) {
                const std::int32_t nb = T.nb[k];
                if (nb < 0 || static_cast<std::size_t>(nb) >= Kern::Count(v.tris) || !Walks(v, T.kind[k]) || best[static_cast<std::size_t>(nb)] < 0.0f) continue;
                if (!OpenTo(v, v.tris[static_cast<std::size_t>(nb)], who)) continue;
                float in, on;
                if (known) { in = mesh->in[static_cast<std::size_t>(at)][static_cast<std::size_t>(k)]; on = mesh->out[static_cast<std::size_t>(at)][static_cast<std::size_t>(k)]; }
                else { const Env::Vec3 e = Mid(v.verts[T.v[k]], v.verts[T.v[(k + 1) % 3]]); in = Dist(here, e); on = Dist(e, Env::q::Centroid(v, nb)); }
                const float nd = d + in + on;
                if (!(nd <= radius)) continue;
                if (best[static_cast<std::size_t>(nb)] <= nd) continue;
                if (best[static_cast<std::size_t>(nb)] == kInf) touched.push_back(nb);
                best[static_cast<std::size_t>(nb)] = nd; push({ nd, nb });
            }
        }
        Kern::Sort(out.d.data(), Kern::Count(out.d), [](const FloodRow& a, const FloodRow& b) { return a.first < b.first; });   // a triangle is once in it
    }

    template <Env::EnvContract V, Kernel::MoveTuningContract TU, class L, MeshContract M>
    MFO_HD inline void Points(const V& v, std::int32_t tri, const TU& t, L& out, const M* mesh) {
        const Env::Tri& T = v.tris[static_cast<std::size_t>(tri)];
        if (T.flags & Env::kTriWater) return;   // nobody is sent to stand in water
        const Env::Vec3 c = mesh ? mesh->cen[static_cast<std::size_t>(tri)] : Env::q::Centroid(v, tri);
        out.push_back({ KeyOfPoint(tri, 0), c, tri, 0.0f });
        const Env::Vec3 &a = v.verts[T.v[0]], &b = v.verts[T.v[1]], &d = v.verts[T.v[2]];
        const float area = 0.5f * K::Abs((b.x - a.x) * (d.y - a.y) - (b.y - a.y) * (d.x - a.x));
        if (!(area > t.spotSplitArea)) return;
        for (int k = 0; k < 3; ++k) out.push_back({ KeyOfPoint(tri, k + 1), Mid(c, v.verts[T.v[k]]), tri, 0.0f });
    }

    template <Env::EnvContract V, class W, Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline std::uint64_t DoorwayOf(const V& v, const W& wall, std::int32_t tri, int k, const TU& t) {
        const Env::Tri& T = v.tris[static_cast<std::size_t>(tri)];
        const std::int32_t nb = T.nb[k];
        if (nb < 0 || !Walks(v, T.kind[k])) return 0;
        const std::uint32_t a = T.v[k], b = T.v[(k + 1) % 3];
        if (a >= Kern::Count(wall) || b >= Kern::Count(wall) || !wall[a] || !wall[b] || !(Dist2D(v.verts[a], v.verts[b]) < t.spotPortalU)) return 0;
        const auto lo = static_cast<std::uint64_t>(K::Min(tri, nb)) + 1, hi = static_cast<std::uint64_t>((std::max)(tri, nb)) + 1;
        return (lo << 32) | hi;
    }

    template <Env::EnvContract V, class W, Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline std::array<std::uint64_t, 2> PortalsAt(const V& v, const W& wall, std::int32_t tri, const Env::Vec3& p, const TU& t) {
        std::array<std::uint64_t, 2> out{}; std::size_t n = 0;
        if (tri < 0 || static_cast<std::size_t>(tri) >= Kern::Count(v.tris)) return out;
        const Env::Tri& T = v.tris[static_cast<std::size_t>(tri)];
        if (T.door >= 0 && static_cast<std::size_t>(T.door) < Kern::Count(v.doors)) out[n++] = kStayBit | (v.doors[static_cast<std::size_t>(T.door)].id ? v.doors[static_cast<std::size_t>(T.door)].id : static_cast<std::uint32_t>(T.door) + 1u);
        const auto edge = [&](std::int32_t of, int k) {
            const std::uint64_t id = spots::DoorwayOf(v, wall, of, k, t);
            if (!id || n >= Kern::Count(out)) return;
            for (std::size_t i = 0; i < n; ++i) if (out[i] == id) return;
            const Env::Tri& E = v.tris[static_cast<std::size_t>(of)];
            const Env::Vec3 &a = v.verts[E.v[k]], &b = v.verts[E.v[(k + 1) % 3]];
            const float dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
            float s = l2 > 0.0f ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / l2 : 0.0f;
            s = s < 0.0f ? 0.0f : s > 1.0f ? 1.0f : s;
            if (Dist2D(p, { a.x + dx * s, a.y + dy * s, 0.0f }) < t.spotPortalStandU) out[n++] = id;
        };
        for (int k = 0; k < 3; ++k) edge(tri, k);
        // the doorway's other edge may be the next triangle's: a gap one square deep is two triangles, and a body in either stands in the same gap
        for (int k = 0; k < 3; ++k)
            if (const std::int32_t nb = T.nb[k]; nb >= 0 && static_cast<std::size_t>(nb) < Kern::Count(v.tris) && Walks(v, T.kind[k]))
                for (int j = 0; j < 3; ++j) edge(nb, j);
        return out;
    }

    // How many of the eight compass octants a walk out of here leads into (it must get spotExitU away), not counting one a near foe stands in.
    [[nodiscard]] MFO_HD inline std::uint32_t Octant(float x, float y) { return (x >= 0.0f ? 1u : 0u) | (y >= 0.0f ? 2u : 0u) | (K::Abs(x) >= K::Abs(y) ? 4u : 0u); }
    template <Env::EnvContract V, Kernel::MoveTuningContract T, MeshContract M, SpotScrContract S>
    [[nodiscard]] MFO_HD inline std::uint8_t OpenOctants(const V& v, std::int32_t tri, const Env::Vec3& p, const Env::Walker& who, const T& t, const M* mesh, S& s) {
        if (tri < 0) return 0;
        auto& f = s.oct;
        spots::Flood(v, p, tri, who, 2.0f * t.spotExitU, kOctTris, f, mesh, s);
        const auto mid = [&](std::int32_t at) { return mesh ? mesh->cen[static_cast<std::size_t>(at)] : Env::q::Centroid(v, at); };
        std::uint32_t open = 0;
        for (const auto& [at, d] : f.d) if (d >= t.spotExitU) { const Env::Vec3 c = mid(at); open |= 1u << Octant(c.x - p.x, c.y - p.y); }
        // a mesh of small triangles fills the cap inside the radius: its outermost ring is the frontier
        if (!open && Kern::Len(f.d) >= kOctTris) {
            float far = 0.0f; for (const auto& e : f.d) far = (std::max)(far, e.second);
            for (const auto& [at, d] : f.d) if (d >= 0.8f * far) { const Env::Vec3 c = mid(at); open |= 1u << Octant(c.x - p.x, c.y - p.y); }
        }
        return static_cast<std::uint8_t>(open);
    }
    template <class L, Kernel::MoveTuningContract T>
    [[nodiscard]] MFO_HD inline std::uint8_t ExitsOf(std::uint8_t open, const Env::Vec3& p, const L& foes, const T& t) {
        std::uint32_t shut = 0;
        for (const Foe& e : foes) if (Dist(e.p, p) < 1.5f * t.spotExitU) shut |= 1u << Octant(e.p.x - p.x, e.p.y - p.y);
        std::uint8_t n = 0;
        for (std::uint32_t m = open & ~shut; m; m &= m - 1) ++n;
        return n;
    }

    template <class O, Env::EnvContract V, Kernel::MoveTuningContract T, class E>
    [[nodiscard]] MFO_HD inline bool GeomSees(const O& o, const V& v, const Env::Vec3& a, const Env::Vec3& b, const T& t, E& s, const Env::SightTuning& sight) {
        return o.CastRay(v, Eye(a, t), Eye(b, t), s, sight, 48.0f).clear;
    }

    // ── generators. Cheap: distances and facts already there. The geometry rays are in the checks ──────────────────────
    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool GenFiring(const G& g, const Cand& c, float& r) {
        if (!g.hasTarget || g.targetIsAlly || !Ranged(g) || !InBand(g, c)) return false;
        r = c.walk; return true;
    }
    template <class O, GenContract G, class E>
    [[nodiscard]] MFO_HD inline bool CheckSight(const O& o, const G& g, const Cand& c, E& s) { return spots::GeomSees(o, g.v, g.target, c.p, g.t, s, g.pic.sight); }

    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool GenCover(const G& g, const Cand& c, float& r) {
        if (!ThreatOf(g, 0)) return false;
        if ((g.act.Kind() == Family::CastHeal || g.act.Kind() == Family::CastBuff) && g.hasTarget && g.act.reach > 0.0f && !InBand(g, c)) return false;
        r = c.walk; return true;
    }
    template <class O, GenContract G, class E>
    [[nodiscard]] MFO_HD inline bool CheckCover(const O& o, const G& g, const Cand& c, E& s) {
        for (std::size_t i = 0; i < Kern::Count(g.m.threats); ++i)
            if (const Foe* f = ThreatOf(g, i); f && spots::GeomSees(o, g.v, f->p, c.p, g.t, s, g.pic.sight)) return false;
        return true;
    }

    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool GenHighGround(const G& g, const Cand& c, float& r) {
        if (!g.foe || !Ranged(g) || !InBand(g, c) || !(c.p.z - g.target.z > g.t.spotHighU)) return false;
        r = c.walk; return true;
    }

    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool GenChokepoint(const G& g, const Cand& c, float& r) {
        if (!g.foe || !g.act.melee || spots::PortalsAt(g.v, g.pic.wallVert, c.tri, c.p, g.t)[0] == 0) return false;
        if (!(Dist(c.p, g.target) < Dist(g.m.p, g.target))) return false;   // between him and the foe
        r = c.walk; return true;
    }

    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool GenFlank(const G& g, const Cand& c, float& r) {
        if (!g.foe || (g.foe->faceX == 0.0f && g.foe->faceY == 0.0f)) return false;
        const auto front = [&](const Env::Vec3& p) {   // the cosine to the foe's facing, times the distance's square root free form
            const float d = Dist2D(p, g.target);
            return d > 1.0f ? ((p.x - g.target.x) * g.foe->faceX + (p.y - g.target.y) * g.foe->faceY) / d : 1.0f;
        };
        const float d = Dist2D(c.p, g.target);
        if (d > 300.0f || d < 60.0f || front(c.p) > -0.3f) return false;
        for (const float s : { 0.25f, 0.5f, 0.75f }) {   // the straight way there does not cross the front arc
            const Env::Vec3 p{ g.m.p.x + (c.p.x - g.m.p.x) * s, g.m.p.y + (c.p.y - g.m.p.y) * s, c.p.z };
            if (front(p) > 0.7f) return false;
        }
        r = c.walk; return true;
    }

    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool GenHealReach(const G& g, const Cand& c, float& r) {
        if (!g.hasTarget || !g.targetIsAlly || !InBand(g, c)) return false;
        r = c.walk; return true;
    }

    // A bow in his hands blocks nobody: peel is for a body (melee) or a control.
    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool Intercepts(const G& g) { return g.act.melee || g.act.Kind() == Family::CastControl || g.act.Kind() == Family::Taunt; }
    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool GenPeel(const G& g, const Cand& c, float& r) {
        if (!g.foe || g.foe->target == 0 || g.foe->target == g.m.id || !Intercepts(g)) return false;
        for (const Member& a : g.pic.party)
            if (a.id == g.foe->target) {
                if (Dist(a.p, g.foe->p) > 2.0f * g.t.spotPeelU) return false;   // an attacker ON the ally, not one who shoots from across the place: there is nothing to step between
                const float off = Dist(c.p, Mid(a.p, g.foe->p));
                if (off > g.t.spotPeelU) return false;
                r = off + 0.25f * c.walk; return true;
            }
        return false;
    }

    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool GenKite(const G& g, const Cand& c, float& r) {
        const Foe* f = ThreatOf(g, 0);
        if (!f || (g.act.melee && !spots::IsMove(g.act.family)) || !(c.walk > 100.0f)) return false;
        const typename G::Flood* fl = nullptr;
        for (const auto& e : g.pic.work.foeFlood) if (e.who == f->id) { fl = &e.Get(); break; }
        if (!fl) return false;
        const float his = fl->At(c.tri);
        const float lead = (his >= 0.0f ? his : fl->bound) - c.walk;   // not reached by the foe's flood: at least its bound
        if (!(lead > 150.0f)) return false;
        if (!spots::IsMove(g.act.family) && g.hasTarget && !InBand(g, c)) return false;
        r = c.walk - lead; return true;
    }

    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool GenRegroup(const G& g, const Cand& c, float& r) {
        if (!(g.m.leash > 0.0f)) return false;
        const float d = Dist(c.p, g.m.anchor);
        if (d > 0.5f * g.m.leash || d < 80.0f || !(d < Dist(g.m.p, g.m.anchor))) return false;
        r = c.walk; return true;
    }

    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool GenRetreatExit(const G& g, const Cand& c, float& r) {
        const Foe* f = ThreatOf(g, 0);
        if (!f) return false;
        float near = kInf;
        for (const Foe& e : g.pic.foes) near = K::Min(near, Dist(e.p, c.p));
        if (!(Dist(f->p, c.p) > Dist(f->p, g.m.p) + 200.0f)) return false;   // away from what is on him
        r = c.walk - near; return true;                                     // the exits are counted on the pooled spot: a dead end is dropped there
    }
    // A route leads on from there: to a place twice spotExitU past the spot that he reaches before any foe does, and that lies spotExitU farther from every foe than
    // the spot itself. Counting open directions alone called a pocket room a way on: its mouth is open, and closed by whoever follows him into it. Flood
    // distances run centre to centre and read long, so a room of less than about 1000 units across is never its own way on.
    template <class O, GenContract G, SpotScrContract S>
    [[nodiscard]] MFO_HD inline bool CheckExit(const O& o, const G& g, const Cand& c, S& s) {
        const float radius = 2.5f * g.t.spotExitU;
        const auto kept = o.ExitFlood(g, c, radius, s);   // the walk out of there (the host keeps it in the picture)
        const typename G::Flood& f = *kept;
        const float far = f.cut ? K::Min(2.0f * g.t.spotExitU, 0.8f * f.bound) : 2.0f * g.t.spotExitU;   // a mesh of small triangles fills the cap first: its frontier
        const auto walkOf = [&](const Foe& e, std::int32_t tri, const Env::Vec3& p) {   // not flooded (he targets nobody now, or the flood budget): the straight line, never longer than his walk
            const float line = Dist(e.p, p);
            for (const auto& fl : g.pic.work.foeFlood) if (fl.who == e.id && !fl.Get().d.empty()) { const float w = fl.Get().At(tri); return w >= 0.0f ? w : (std::max)(line, fl.Get().bound); }
            return line;
        };
        auto& here = s.here; here.clear();
        for (const Foe& e : g.pic.foes) here.push_back(walkOf(e, c.tri, c.p));
        for (const auto& [at, d] : f.d) {
            if (d < far) continue;
            bool on = true;
            const Env::Vec3 q = g.pic.mesh->cen[static_cast<std::size_t>(at)];
            for (std::size_t i = 0; i < Kern::Count(here) && on; ++i) { const float his = walkOf(g.pic.foes[i], at, q); on = his > c.walk + d && his >= here[i] + g.t.spotExitU; }
            if (on) return true;
        }
        return false;
    }

    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool GenReachUnreach(const G& g, const Cand& c, float& r) {
        if (!g.foe || !g.targetUnreachable || !InBand(g, c)) return false;
        r = c.walk; return true;
    }

    // ── the rules ──
    template <Kernel::MoveTuningContract T>
    [[nodiscard]] MFO_HD inline std::uint32_t AllowedKinds(const RoadCaps& c, const T& t) {
        if (!c.point) return KindBit(SpotKind::Stay);
        std::uint32_t have = 0;
        if (c.strict || (c.pin && t.spotPinKinds >= 1.0f)) have |= kNeedPin;
        if (!c.strict || c.kite) have |= kNeedKite;
        if (!c.strict || c.disengage) have |= kNeedDisengage;
        if (c.strict) have |= kNeedStrict;
        if (c.facing) have |= kNeedFacing;
        if (c.gait) have |= kNeedGait;
        std::uint32_t m = 0;
        for (const SpotRule& r : kSpotRules) if ((r.needs & ~have) == 0) m |= KindBit(r.kind);
        return m;
    }

    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool KeptHolds(SpotKind k, const G& g, const Cand& c) {
        if (k == SpotKind::Peel) { float r = 0.0f; return spots::GenPeel(g, c, r); }   // the pair he stepped between moved on: the place is worth nothing now, and the claim would hold him there
        if (k != SpotKind::RetreatExit && k != SpotKind::Kite) return true;
        const Foe* f = ThreatOf(g, 0);
        return !f || Dist(f->p, c.p) > Dist(f->p, g.m.p) - g.t.spotArriveU;   // never toward what is on him now
    }

    [[nodiscard]] MFO_HD inline bool HoldPoint(const Member& m, Env::Vec3& p, std::int32_t& tri) {
        const bool kept = m.order.mode != MoveMode::Free && Dist(m.order.p, m.p) <= 2.0f * m.order.leashR;
        p = kept ? m.order.p : m.p; tri = kept ? m.order.tri : m.tri;
        return kept;
    }
    template <PicContract P, Kernel::MoveTuningContract T>
    [[nodiscard]] MFO_HD inline bool HoldOffered(const P& pic, const Member& m, const RankedAction& a, const T& t) {
        if (!(spots::AllowedKinds(pic.caps, t) & m.kinds & KindBit(SpotKind::Hold))) return false;   // the strict cap, his class
        if (a.Kind() >= Family::kCount || spots::IsMove(a.Kind()) || a.moveOnly || a.target == 0 || a.target == m.id) return false;
        if (a.Kind() == Family::Sidestep) return false;   // K1: a step off this point does not work from it. The pass pairs a sidestep with no place it makes (no row of kSpotRules with a generator has it)
        const Env::Vec3* at = nullptr;
        for (const Foe& f : pic.foes) if (f.id == a.target) at = &f.p;
        if (!at) for (const Member& o : pic.party) if (o.id == a.target) at = &o.p;
        // it works from here. A hold that stands is judged with its leash for play: a target that steps over the edge of his reach and back must not file and release a claim each time
        Env::Vec3 p; std::int32_t tri = -1; const float play = spots::HoldPoint(m, p, tri) ? m.order.leashR : 0.0f;
        return at && !(a.reach > 0.0f && !(Dist(m.p, *at) <= a.reach + play));
    }

    [[nodiscard]] MFO_HD inline std::uint32_t SpotKindsFor(const ClassGate& g) {
        if (!g.resolved) return 0xFFFFFFFFu;   // no class known: nothing is class-gated
        std::uint32_t m = KindBit(SpotKind::Stay) | KindBit(SpotKind::HealReach) | KindBit(SpotKind::Regroup) | KindBit(SpotKind::LootRoute) | KindBit(SpotKind::ReachUnreach) | KindBit(SpotKind::Hold);
        const bool ranged = g.casterLine || g.weaponBow || g.weaponCrossbow || g.weaponStaff || g.spellsOnClass;
        const bool melee = g.weaponMelee && !g.casterLine;
        if (ranged) m |= KindBit(SpotKind::Firing) | KindBit(SpotKind::HighGround);
        if (ranged && !g.taunt) m |= KindBit(SpotKind::Kite);
        if (!g.taunt) m |= KindBit(SpotKind::Cover);
        if (melee) m |= KindBit(SpotKind::Peel) | KindBit(SpotKind::Chokepoint);
        if (melee && !g.taunt) m |= KindBit(SpotKind::Flank);
        if (g.disengage || g.backOffPressed || g.casterLine || g.sneakClass) m |= KindBit(SpotKind::RetreatExit);
        return m;
    }

    // ── scoring: the same combination as Score.cpp (compensated product of shapes, boosts outside), over the spot set ──────────────
    inline constexpr detail::Use kSpotSet[] = {
        { Cons::SpotPath, 1 }, { Cons::SpotSight, 1 }, { Cons::SpotExposure, 1 }, { Cons::SpotFireLine, 1 }, { Cons::SpotRange, 1 }, { Cons::SpotPathExposed, 1 },
        { Cons::SpotExits, 1 }, { Cons::SpotAllyDist, 1 }, { Cons::SpotHostileArea, 1 }, { Cons::SpotLeash, 1 }, { Cons::SpotClimb, 1 }, { Cons::SpotDrop, 1 },
        { Cons::SpotDetected, 1 }, { Cons::SpotLight, 1 }, { Cons::SpotFoeReach, 1 }, { Cons::SpotLane, 1 }, { Cons::SpotPortalBusy, 1 }, { Cons::SpotServes, 1 },
        { Cons::BoostSpotCover, 1 }, { Cons::SpotRegionTrust, 1 }, { Cons::SpotPathTrust, 1 }, { Cons::SpotPathLight, 1 },
    };
    inline constexpr detail::Use kHoldSet[] = {   // factors round 1, over the product above: with every weight 0 a hold is exactly a stay
        { Cons::HoldFoesOn, 1 }, { Cons::HoldContact, 1 }, { Cons::HoldFoeSpeed, 1 }, { Cons::HoldFoeRanged, 1 }, { Cons::HoldSight, 1 },
        { Cons::HoldCover, 1 }, { Cons::HoldNarrow, 1 }, { Cons::HoldAllyFront, 1 }, { Cons::HoldPlayer, 1 }, { Cons::HoldKept, 1 },
    };
    static_assert(sizeof(kHoldSet) / sizeof(kHoldSet[0]) == kHoldCons);
    [[nodiscard]] MFO_HD inline detail::In Num(float v) { return v < 0.0f ? detail::In::Off() : detail::In(v); }   // a NaN applies, and is refused below
    [[nodiscard]] MFO_HD inline detail::In Three(Iaus::Tri v) { return v == Iaus::Tri::Unknown ? detail::In::Off() : detail::In(v == Iaus::Tri::Yes ? 1.0f : 0.0f); }
    [[nodiscard]] MFO_HD inline detail::In SpotInput(Cons c, const SpotFacts& f) {
        switch (c) {
        case Cons::SpotPath:        return Num(f.pathSec);
        case Cons::SpotSight:       return Three(f.sees);
        case Cons::SpotExposure:    return Num(f.exposure);
        case Cons::SpotFireLine:    return Three(f.fireLineClear);
        case Cons::SpotRange:       return Num(f.rangeX);
        case Cons::SpotPathExposed: return Num(f.pathExposedSec);
        case Cons::SpotExits:       return Num(f.exits);
        case Cons::SpotAllyDist:    return Num(f.allyDist);
        case Cons::SpotHostileArea: return Three(f.inHostileArea);
        case Cons::SpotLeash:       return Num(f.leashX);
        case Cons::SpotClimb:       return Num(f.climb);
        case Cons::SpotDrop:        return Num(f.drop);
        case Cons::SpotDetected:    return Num(f.detected);
        case Cons::SpotLight:       return Num(f.light);
        case Cons::SpotFoeReach:    return Three(f.foeReachable);
        case Cons::SpotLane:        return Three(f.laneCrossed);
        case Cons::SpotPortalBusy:  return Three(f.portalBusy);
        case Cons::SpotServes:      return Three(f.serves);
        case Cons::BoostSpotCover:  return detail::In(f.coversAlly ? 1.0f : 0.0f);
        case Cons::SpotRegionTrust: return Num(f.spotRegionTrust);
        case Cons::SpotPathTrust:   return Num(f.pathRegionTrust);
        case Cons::SpotPathLight:   return Num(f.pathLitSec);
        default:                    return detail::In::Off();
        }
    }

    template <Kernel::MoveTuningContract T>
    [[nodiscard]] MFO_HD inline detail::In HoldInput(Cons c, const SpotFacts& f, const T& t) {
        switch (c) {
        case Cons::HoldFoesOn:    return Num(f.holdFoesOn);
        case Cons::HoldContact:   return Num(f.holdContactSec);
        case Cons::HoldFoeSpeed:  return Num(f.holdFoeSpeed);
        case Cons::HoldFoeRanged: return Num(f.holdFoeRanged);
        case Cons::HoldSight:     return Three(f.holdSight);
        case Cons::HoldCover:     return Num(f.holdCover);
        case Cons::HoldNarrow:    return Num(f.holdNarrowU);
        case Cons::HoldAllyFront: return Three(f.holdAllyFront);
        case Cons::HoldPlayer:    return Num(f.holdPlayer);
        case Cons::HoldKept:      return detail::In(f.holdKept ? t.orderHoldMomentum : 1.0f);
        default:                  return detail::In::Off();
        }
    }

    inline constexpr int kSpotTerms = static_cast<int>(sizeof(kSpotSet) / sizeof(kSpotSet[0]) + kHoldCons);
    using SpotTerms = Kern::InlineVec<Term, kSpotTerms>;   // a term a consideration at most: never full
    template <Kernel::MoveTuningContract T>
    [[nodiscard]] MFO_HD inline float ScoreSpot(const SpotFacts& f, Family fam, const Kernel::ScoreProfile& p, const T& t, SpotTerms* terms) {
        const Curve* const curves = Kernel::CurvesOf(t);
        std::size_t n = 0;
        for (const auto& u : kSpotSet) {
            const detail::In in = SpotInput(u.cons, f);
            if (!in.on) continue;
            if (!K::IsFinite(in.x)) return 0.0f;   // a reader bug never scores
            if (Kernel::RoleOf(u.cons) == Role::Shape) ++n;
        }
        const float mod = n > 0 ? 1.0f - 1.0f / static_cast<float>(n) : 0.0f;
        float prod = 1.0f, boost = 1.0f;
        for (const auto& u : kSpotSet) {
            const detail::In in = SpotInput(u.cons, f);
            if (!in.on) continue;
            const float raw = Kernel::Eval(Kernel::CurveFor(fam, u.cons, p, curves), in.x);
            if (Kernel::RoleOf(u.cons) == Role::Boost) { boost *= raw; if (terms) (void)terms->Push({ u.cons, in.x, raw, 1.0f, raw, raw }); continue; }
            if (!(raw > 0.0f)) { if (terms) (void)terms->Push({ u.cons, in.x, raw, 0.0f, 0.0f, 0.0f }); return 0.0f; }
            const float w = Kernel::WeightFor(fam, u, p);
            const float s = w == 1.0f ? K::Min(raw, 1.0f) : K::Pow(K::Min(raw, 1.0f), w);   // a searched weight is the one libm call: Quant absorbs its last bit
            const float comp = s + (1.0f - s) * mod * s;
            prod *= comp;
            if (terms) (void)terms->Push({ u.cons, in.x, raw, w, s, comp });
        }
        if (f.hold) for (const auto& u : kHoldSet) {
            const detail::In in = HoldInput(u.cons, f, t);
            const float w = p.hold[static_cast<std::size_t>(u.cons) - kHoldFirst];
            if (!in.on || !(w > 0.0f)) continue;
            if (!K::IsFinite(in.x)) return 0.0f;
            const float raw = Kernel::Eval(Kernel::CurveFor(fam, u.cons, p, curves), in.x);
            if (!(raw > 0.0f)) return 0.0f;
            const float s = w == 1.0f ? raw : K::Pow(raw, w);
            boost *= s;
            if (terms) (void)terms->Push({ u.cons, in.x, raw, w, s, s });
        }
        const float out = prod * boost;
        return K::IsFinite(out) ? out : 0.0f;
    }
}

// ── the kernel's side ──────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
namespace MFO::Iaus::Move::spots {

    // A generator by its kind. false for a kind without one.
    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool GenOf(SpotKind a_k, const G& g, const Cand& c, float& r) {
        switch (a_k) {
        case SpotKind::Firing:       return spots::GenFiring(g, c, r);
        case SpotKind::Cover:        return spots::GenCover(g, c, r);
        case SpotKind::HighGround:   return spots::GenHighGround(g, c, r);
        case SpotKind::Chokepoint:   return spots::GenChokepoint(g, c, r);
        case SpotKind::Flank:        return spots::GenFlank(g, c, r);
        case SpotKind::HealReach:    return spots::GenHealReach(g, c, r);
        case SpotKind::Peel:         return spots::GenPeel(g, c, r);
        case SpotKind::Kite:         return spots::GenKite(g, c, r);
        case SpotKind::Regroup:      return spots::GenRegroup(g, c, r);
        case SpotKind::RetreatExit:  return spots::GenRetreatExit(g, c, r);
        case SpotKind::ReachUnreach: return spots::GenReachUnreach(g, c, r);
        default:                     return false;
        }
    }
    // The dear half of a kind. true for one without.
    template <class O, GenContract G, class E, SpotScrContract S>
    [[nodiscard]] MFO_HD inline bool CheckOf(CheckId a_id, const O& o, const G& g, const Cand& c, E& a_rays, S& s) {
        switch (a_id) {
        case CheckId::Sight: return spots::CheckSight(o, g, c, a_rays);
        case CheckId::Cover: return spots::CheckCover(o, g, c, a_rays);
        case CheckId::Exit:  return spots::CheckExit(o, g, c, s);
        default:             return true;
        }
    }

    // Every ray of a call goes through TryCastRay, which drops the crossing list's flag first: `refused` keeps a false.
    struct KernelOps {
        template <Env::EnvContract V>
        [[nodiscard]] MFO_HD Env::Sight CastRay(const V& v, const Env::Vec3& a, const Env::Vec3& b, SpotScrK& s, const Env::SightTuning& t, float a_endMargin) const {
            Env::Sight o;
            if (!Env::q::TryCastRay(v, a, b, s.env, o, t, a_endMargin)) s.refused = true;
            return o;
        }
        template <GenContract G>
        [[nodiscard]] MFO_HD const FloodK* ExitFlood(const G& g, const Cand& c, float a_radius, SpotScrK& s) const {
            spots::Flood(g.v, c.p, c.tri, g.m.who, a_radius, kExitTris, s.exit, g.pic.mesh, s);
            return &s.exit;
        }
    };

    template <Env::EnvContract V, MeshContract M>
    [[nodiscard]] MFO_HD inline bool TryFlood(const V& v, const Env::Vec3& a_from, std::int32_t a_tri, const Env::Walker& a_who, float a_radius, int a_maxTris, FloodK& a_out, const M* a_mesh, SpotScrK& s) {
        s.DropFlags(); a_out.d.Reset();
        spots::Flood(v, a_from, a_tri, a_who, a_radius, a_maxTris, a_out, a_mesh, s);
        return !s.Overflowed() && !a_out.d.overflow;
    }
    template <Env::EnvContract V, Kernel::MoveTuningContract T, MeshContract M>
    [[nodiscard]] MFO_HD inline bool TryPoints(const V& v, std::int32_t a_tri, const T& t, Kern::SpanVec<Cand>& a_out, const M* a_mesh) {   // appended: a flag an earlier triangle raised stands
        spots::Points(v, a_tri, t, a_out, a_mesh);
        return !a_out.overflow;
    }
    template <Env::EnvContract V, Kernel::MoveTuningContract T, MeshContract M>
    [[nodiscard]] MFO_HD inline bool TryOpenOctants(const V& v, std::int32_t a_tri, const Env::Vec3& a_p, const Env::Walker& a_who, const T& t, const M* a_mesh, SpotScrK& s, std::uint8_t& a_open) {
        s.DropFlags();
        a_open = spots::OpenOctants(v, a_tri, a_p, a_who, t, a_mesh, s);
        return !s.Overflowed();
    }
    template <GenContract G>
    [[nodiscard]] MFO_HD inline bool TryCheck(CheckId a_id, const G& g, const Cand& c, SpotScrK& s, bool& a_ok) {
        s.DropFlags();
        a_ok = spots::CheckOf(a_id, KernelOps{}, g, c, s, s);
        return !s.Overflowed();
    }
    template <Env::EnvContract V, Kernel::MoveTuningContract T>
    [[nodiscard]] MFO_HD inline bool TryGeomSees(const V& v, const Env::Vec3& a, const Env::Vec3& b, const T& t, SpotScrK& s, const Env::SightTuning& a_sight, bool& a_sees) {
        s.DropFlags();
        a_sees = spots::GeomSees(KernelOps{}, v, a, b, t, s, a_sight);
        return !s.Overflowed();
    }

}
