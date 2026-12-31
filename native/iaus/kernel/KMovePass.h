#pragma once
// native/iaus/kernel/KMovePass.h -- THE MOVEMENT PASS IN THE KERNEL SUBSET: freeze, phase 1 one unit at a time, the answers, the assignment, the orders
// (GPU slice G5c, Docs/research/2026-12/gpu-g5-plan.md 1 to 5). iaus/MovePass.h stays the contract (what each step is for, when it runs).
// MOVED, NOT REWRITTEN from iaus/MovePass.cpp (_agentlogs/mfo/gpu-g5c-scripts/gen_pass.py regenerates this file and logs each substitution): one text over
// the picture, the view, the tuning, the profiles and `o`, THE CALLER'S SIDE:
//   o answers what the environment and the caches are asked: the host's HostSide (iaus/MovePass.cpp: the profiled Env:: functions, the picture's caches of
//     exact inputs) or KernelSide below (the Try* entries, everything fresh). A cache changes no result: both sides give the same picture.
//   o.lists is the working memory of one call (the host's Lists, ListsK below). Nothing in it survives a call as a result.
//   profiles(classId) is a Kernel::ScoreProfile: the host wraps its ClassProfiles, a kernel reads ProfilesK (256 rows, one a class id).
//   The bodies are in MovePass::pass and call other files' bodies qualified (spots::, Trust::q::): an unqualified call could bind to the host's
//   out-of-line form through an argument's namespace.
// THE KERNEL ENTRIES: TryFreeze, TryPhase1, TryAnswer, TryFile, TryPhase3, TryAdopt, TryOrders. false = a list refused a row (kernel/KMoveTypes.h
//   CapsFor states the bounds), a query did, or the view has no per-place facts: the picture is void, fail the job. The picture's flags are sticky.
// TWO RULES of a text that runs on both: a kernel list is a VIEW, so a list is copied with Kern::Copy, a table with Trust::q::CopyTable, and Work is
//   emptied with RenewWork (never `a = b`, never `= Work{}`: MFO-B1025). No pointer to a map's row is held across an insert into that map.
// The spelling changes: MFO_HD; std:: sqrt / isfinite / acos -> K::; std::floor of a double -> K::FloorD, a double -> int64 through K::ToInt64;
//   (std::min) -> K::Min; std::clamp -> Prune::ClampStd; sorts, erase, unique, find -> Kern::; size() -> Kern::Count; local lists -> o.lists; a kind's
//   function pointers -> spots::GenOf and o.Check by CheckId.
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KEnv.h"
#include "iaus/kernel/KEnvQuery.h"
#include "iaus/kernel/KEstimate.h"   // kFireLinePad
#include "iaus/kernel/KLightField.h"
#include "iaus/kernel/KList.h"
#include "iaus/kernel/KMoveTypes.h"
#include "iaus/kernel/KPath.h"
#include "iaus/kernel/KPrune.h"      // Prune::ClampStd
#include "iaus/kernel/KScore.h"
#include "iaus/kernel/KSpots.h"
#include "iaus/kernel/KTrust.h"
#include "iaus/kernel/KTuning.h"

#include <algorithm>   // std::max: constexpr, so host and device
#include <array>
#include <cstddef>
#include <cstdint>

namespace MFO::Iaus::MovePass { using namespace MFO::Iaus::Move; }

namespace MFO::Iaus::MovePass::pass {

    using spots::Dist;   // hides Move::Dist, the host's out-of-line form
    inline constexpr MoveBudget B = kMoveBudget;

    // ── the pass's own rows ──
    using NearRow = Kern::KPair<std::int32_t, std::int32_t>;    // (distance, index)
    using FoeNearRow = Kern::KPair<std::int32_t, FormID>;       // (distance, foe)
    using RowOrder = Kern::KPair<std::int64_t, std::size_t>;    // (nearness, row of the table)
    struct GenRank { std::int32_t q = 0; Cand c; };             // a generator's candidate and its rank
    struct QueueRow { std::int32_t round = 0; PathUnit u{}; };  // a walk to look for, in rounds: each member's nearest first
    struct AskRank { std::int32_t round = 0; std::int64_t q = -1; std::uint32_t member = 0; std::int32_t spot = 0; std::uint8_t action = 0; };
    // what one member's chosen place puts on the others
    struct Plan { bool set = false; Env::Vec3 p; bool lane = false; Env::Vec3 to; std::array<std::uint64_t, 2> portals{}; SpotKey key = 0; };
    // one (member, action, place) of the table
    struct Triple { std::uint32_t member; std::uint8_t action; std::int32_t spot; std::uint32_t kinds; const PathPair* pair; float scale; SpotFacts f; float score = 0.0f; std::int64_t q = 0; bool dead = false, incumbent = false; };

    // ── the working memory ──
    // The host's Lists (iaus/MovePass.cpp) / ListsK: one a thread, one a lane.
    template <class L>
    concept ListsContract = requires(L& l, const L& c, Trust::Region r, SpotKey k, FormID id) {
        { l.price.try_emplace(r, 1.0f).first->second } -> std::same_as<float&>; { l.all.try_emplace(k, SpotHit{}).first->second } -> std::same_as<SpotHit&>;
        { l.sight.try_emplace(id, false).first->second } -> std::same_as<bool&>;
        requires Env::EnvGrowsBy<decltype(l.nearFoes), NearRow> && Env::EnvGrowsBy<decltype(l.foeNear), FoeNearRow> && Env::EnvGrowsBy<decltype(l.found), GenRank>;
        requires Env::EnvGrowsBy<decltype(l.fresh), SpotHit> && Env::EnvGrowsBy<decltype(l.walks), PathUnit> && Env::EnvGrowsBy<decltype(l.queue), QueueRow>;
        requires Env::EnvGrowsBy<decltype(l.want), RayAsk> && Env::EnvGrowsBy<decltype(l.part), RayAsk> && Env::EnvGrowsBy<decltype(l.ranks), AskRank> && Env::EnvGrowsBy<decltype(l.mine), AskRank>;
        l.asked.insert(std::int32_t{}); l.stays.insert(std::uint32_t{});
        requires Env::EnvGrowsBy<decltype(l.plans), Plan> && Env::EnvGrowsBy<decltype(l.picked), const Triple*> && Env::EnvGrowsBy<decltype(l.open), std::uint8_t>;
        requires Env::EnvGrowsBy<decltype(l.table), Triple> && Env::EnvGrowsBy<decltype(l.order), RowOrder> && Env::EnvGrowsBy<decltype(l.stay), float> && Env::EnvGrowsBy<decltype(l.inc), float>;
        requires Env::PathContract<decltype(l.route)>;
    };
    struct ListsK {
        Kern::KMap<Trust::Region, float> price;                                  // Freeze: what a region costs
        Kern::SpanVec<NearRow> nearFoes; Kern::SpanVec<FoeNearRow> foeNear;      // ... the foes on a member, the foes whose walk is flooded
        Kern::SpanVec<GenRank> found;                                            // UnitGenerate
        Kern::KMap<SpotKey, SpotHit> all; Kern::SpanVec<SpotHit> fresh;          // UnitMerge, UnitSelect
        Kern::KMap<FormID, bool> sight;                                          // UnitOffer: CheckSight's answer by target
        Kern::SpanVec<PathUnit> walks; Kern::SpanVec<QueueRow> queue;            // UnitQueue: one member's, everybody's
        Kern::SpanVec<RayAsk> want, part; Kern::SpanVec<AskRank> ranks, mine;    // UnitAsks (part: StablePartition's room)
        Kern::KSet<std::int32_t> asked; Kern::KSet<std::uint32_t> stays;
        Kern::SpanVec<Plan> plans; Kern::SpanVec<const Triple*> picked; Kern::SpanVec<std::uint8_t> open; Kern::SpanVec<Triple> table;   // Phase3
        Kern::SpanVec<RowOrder> order; Kern::SpanVec<float> stay, inc;
        Env::PathK route;                                                        // PathTo's corners
        bool refused = false;                                                    // a Try* entry said false: sticky until the next kernel entry
        [[nodiscard]] MFO_HD bool Overflowed() const {
            return refused || price.Overflowed() || nearFoes.overflow || foeNear.overflow || found.overflow || all.Overflowed() || fresh.overflow || sight.Overflowed() || walks.overflow
                || queue.overflow || want.overflow || part.overflow || ranks.overflow || mine.overflow || asked.Overflowed() || stays.Overflowed() || plans.overflow || picked.overflow
                || open.overflow || table.overflow || order.overflow || stay.overflow || inc.overflow || route.Overflowed();
        }
        MFO_HD void DropFlags() {
            refused = price.rows.overflow = nearFoes.overflow = foeNear.overflow = found.overflow = all.rows.overflow = fresh.overflow = sight.rows.overflow = walks.overflow
                = queue.overflow = want.overflow = part.overflow = ranks.overflow = mine.overflow = asked.rows.overflow = stays.rows.overflow = plans.overflow = picked.overflow
                = open.overflow = table.overflow = order.overflow = stay.overflow = inc.overflow = route.pts.overflow = false;
        }
    };
    static_assert(ListsContract<ListsK>, "ListsK breaks the working memory's contract");
    // The bounds are CapsFor's (kernel/KMoveTypes.h): a region a triangle, a row a foe, a row a member, the picture's own lists for the rest.
    [[nodiscard]] MFO_HD inline ListsK CarveLists(Kern::Carver& a_c, const MoveCaps& a_caps) {
        ListsK l;
        l.price = Kern::TakeMap<Trust::Region, float>(a_c, a_caps.tris); l.nearFoes = a_c.Take<NearRow>(a_caps.foes); l.foeNear = a_c.Take<FoeNearRow>(a_caps.foes);
        l.found = a_c.Take<GenRank>(a_caps.found); l.all = Kern::TakeMap<SpotKey, SpotHit>(a_c, a_caps.hits); l.fresh = a_c.Take<SpotHit>(a_caps.hits);
        l.sight = Kern::TakeMap<FormID, bool>(a_c, a_caps.reach); l.walks = a_c.Take<PathUnit>(a_caps.pool); l.queue = a_c.Take<QueueRow>(a_caps.pathUnits);
        l.want = a_c.Take<RayAsk>(a_caps.wanted); l.part = a_c.Take<RayAsk>(a_caps.wanted); l.ranks = a_c.Take<AskRank>(a_caps.pairs); l.mine = a_c.Take<AskRank>(a_caps.pool);
        l.asked.rows = a_c.Take<std::int32_t>(a_caps.answered); l.stays.rows = a_c.Take<std::uint32_t>(a_caps.party);
        l.plans = a_c.Take<Plan>(a_caps.party); l.picked = a_c.Take<const Triple*>(a_caps.party); l.open = a_c.Take<std::uint8_t>(a_caps.party);
        l.table = a_c.Take<Triple>(a_caps.triples); l.order = a_c.Take<RowOrder>(a_caps.triples); l.stay = a_c.Take<float>(a_caps.party); l.inc = a_c.Take<float>(a_caps.party);
        l.route = Env::CarvePath(a_c, a_caps.env);
        return l;
    }

    // ── the bodies ──
    // The integer a score is compared as.
    [[nodiscard]] MFO_HD inline std::int64_t Quant(float s) { return K::IsFinite(s) ? K::ToInt64(K::FloorD(static_cast<double>(s) * 4096.0 + 0.5)) : 0; }
    [[nodiscard]] MFO_HD inline std::int32_t QDist(float d) { return K::IsFinite(d) ? static_cast<std::int32_t>(K::FloorD(static_cast<double>(Prune::ClampStd(d, -1.0e6f, 1.0e6f)) + 0.5)) : 1000000; }
    [[nodiscard]] MFO_HD inline bool Finite(const Env::Vec3& p) { return K::IsFinite(p.x) && K::IsFinite(p.y) && K::IsFinite(p.z); }
    [[nodiscard]] MFO_HD inline bool SameAct(const RankedAction& a, const RankedAction& b) { return a.family == b.family && a.form == b.form && a.target == b.target; }
    [[nodiscard]] MFO_HD inline bool Sighted(const RankedAction& a) { return a.sight != Sight::None && !a.melee && a.target != 0; }

    template <class L>
    [[nodiscard]] MFO_HD inline auto* ById(L& v, FormID id) {
        const std::size_t i = Kern::LowerBound(v.data(), Kern::Count(v), id, [](const auto& m, FormID k) { return m.id < k; });
        return i != Kern::Count(v) && v[i].id == id ? &v[i] : nullptr;
    }
    template <PicContract P>
    [[nodiscard]] MFO_HD inline bool ActorAt(const P& pic, FormID id, Env::Vec3& p, std::int32_t& tri) {
        if (const Foe* f = ById(pic.foes, id)) { p = f->p; tri = f->tri; return true; }
        if (const Member* m = ById(pic.party, id)) { p = m->p; tri = m->tri; return true; }
        return false;
    }
    template <PicContract P>
    [[nodiscard]] MFO_HD inline Iaus::Tri Sees(const P& pic, SpotKey spot, FormID who) {
        const auto it = pic.facts.find({ spot, who });
        return it == pic.facts.end() ? Iaus::Tri::Unknown : it->second.sees;
    }
    template <Env::EnvContract V, class O>
    [[nodiscard]] MFO_HD inline std::int32_t Locate(const V& v, const O& o, const Env::Vec3& p) {
        if (v.tris.empty() || !GridOf(v) || !Finite(p)) return -1;
        if (const auto t = o.TriAt(v, p); t >= 0 && K::Abs(o.HeightAt(v, t, p.x, p.y) - p.z) < 128.0f) return t;
        Env::Vec3 on; return o.NearestTri(v, p, 128.0f, on);
    }
    [[nodiscard]] MFO_HD inline bool Scores(const Member& m) { return m.decides && !m.fixed && m.nTop > 0 && m.tri >= 0; }
    template <PicContract P, Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline std::uint32_t KindsOf(const P& pic, const Member& m, const TU& t) { return spots::AllowedKinds(pic.caps, t) & m.kinds; }
    // A fact whose end moved, or that is too old, is never used as fresh.
    template <PicContract P, Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline bool Stale(const P& pic, const PairKey& k, const PairFact& f, double now, const TU& t) {
        Env::Vec3 p; std::int32_t tri = -1;
        if (!ActorAt(pic, k.second, p, tri) || tri < 0 || (f.actorTri != kAnyTri && tri != f.actorTri) || !(Dist(p, f.actorAt) <= t.spotFactMoveU)) return true;
        if (!(now - f.t >= 0.0 && now - f.t <= static_cast<double>(t.spotFactMaxAgeSec))) return true;
        if (k.first & kStayBit) { const Member* m = ById(pic.party, static_cast<FormID>(k.first & 0xFFFFFFFFu)); return !m || !(Dist(m->p, f.spotAt) <= t.spotFactMoveU); }
        return false;
    }

    // ── the marks one member's place puts on the others ──
    [[nodiscard]] MFO_HD inline float SegDist(const Env::Vec3& p, const Env::Vec3& a, const Env::Vec3& b) {   // Estimate::SegmentDist's math over points (a Combatant is too heavy for this loop)
        const float bx = b.x - a.x, by = b.y - a.y, bz = b.z - a.z, px = p.x - a.x, py = p.y - a.y, pz = p.z - a.z;
        const float l2 = bx * bx + by * by + bz * bz;
        if (!(l2 > 1.0f)) return Dist(p, a);
        const float u = (px * bx + py * by + pz * bz) / l2;
        if (!(u >= 0.0f && u <= 1.0f)) return kInf;
        return Dist(p, { a.x + bx * u, a.y + by * u, a.z + bz * u });
    }
    [[nodiscard]] MFO_HD inline bool Cross(const Env::Vec3& a, const Env::Vec3& b, const Env::Vec3& c, const Env::Vec3& d) {   // two lanes, seen from above
        const auto side = [](const Env::Vec3& o, const Env::Vec3& u, const Env::Vec3& w) { return (u.x - o.x) * (w.y - o.y) - (u.y - o.y) * (w.x - o.x); };
        return side(a, b, c) * side(a, b, d) < 0.0f && side(c, d, a) * side(c, d, b) < 0.0f;
    }

    [[nodiscard]] MFO_HD inline Env::Vec3 Between(const Env::Vec3& a, const Env::Vec3& b, float k) { return { a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k }; }
    template <PicContract P, Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline float LitShare(const P& pic, const Env::Vec3& p, const TU& t) {   // 0 = dark or not known, 1 = lit
        const auto l = Light::At(pic.lightField, p, pic.t, t);
        return l.Known() && t.lightLitLevel > 0.0f ? K::Min(1.0f, l.level / t.lightLitLevel) : 0.0f;
    }

    // THE ONE FILLER of SpotFacts. Static: what no other member's choice changes. a_pair / a_spot null = stay here.
    template <PicContract P, Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline SpotFacts FillStatic(const P& pic, const Member& m, const RankedAction& a, const Spot* spot, const PathPair* pair, const TU& t) {
        SpotFacts f;
        const Env::Vec3 at = spot ? spot->p : m.p;
        const SpotKey key = spot ? spot->key : KeyOfStay(m.id);
        const float speed = m.speed > 1.0f ? m.speed : 1.0f;
        f.pathSec = pair ? pair->path.length / speed : 0.0f;
        f.climb = pair ? pair->path.climb : 0.0f;
        f.drop = pair ? pair->path.drop : 0.0f;
        Env::Vec3 tp; std::int32_t tt = -1;
        const bool hasTarget = a.target != 0 && a.target != m.id && ActorAt(pic, a.target, tp, tt);
        const bool foe = hasTarget && ById(pic.foes, a.target) != nullptr;
        if (hasTarget && Sighted(a)) {
            if (spot) {
                f.sees = Sees(pic, key, a.target);
                // the answer that marked him may be older than a fact lives (the foe ran on): the spot he is freed FROM is not "unknown" again
                // he stands on it (inside the claim's radius) and HIS OWN ray says no: the point may see, he does not
                if ((m.seen & kMarkArrived) && m.commit.on && m.commit.key == key && a.sight == Sight::Occluded) f.sees = Iaus::Tri::No;
                if (f.sees == Iaus::Tri::Unknown && (m.seen & kMarkSightLost) && m.commit.on && m.commit.key == key && m.commit.act.target == a.target) f.sees = Iaus::Tri::No;
            }
            else f.sees = a.sight == Sight::Visible ? Iaus::Tri::Yes : a.sight == Sight::Occluded ? Iaus::Tri::No : Iaus::Tri::Unknown;   // the action facet's own ray
        }
        if (hasTarget && a.reach > 0.0f) {
            const float d = Dist(at, tp);
            f.rangeX = a.melee ? (d <= a.reach ? 0.5f : 1.0f + (d - a.reach) / 3000.0f) : d / a.reach;   // melee closes by itself: a shade, not a band
        }
        if (foe && a.melee) if (const auto it = pic.work.reach.find({ m.id, a.target }); it != pic.work.reach.end()) f.foeReachable = it->second;
        int threats = 0; float seen = 0.0f;
        for (const std::int32_t i : m.threats) if (i >= 0) {
            ++threats;
            const auto s = Sees(pic, key, pic.foes[static_cast<std::size_t>(i)].id);
            seen += s == Iaus::Tri::Yes ? 1.0f : s == Iaus::Tri::No ? 0.0f : t.spotUnknownExposure;
        }
        if (threats) f.exposure = seen / static_cast<float>(threats);
        if (threats) { f.pathExposedSec = pair ? pair->exposedSec : 0.0f; f.exits = static_cast<float>(spot ? spot->exits : m.exits); }
        if (!pic.areas.empty()) {
            f.inHostileArea = Iaus::Tri::No;
            for (const Area& r : pic.areas) if (Dist(at, r.p) < r.r) f.inHostileArea = Iaus::Tri::Yes;
        }
        if (m.leash > 0.0f) f.leashX = Dist(at, m.anchor) / m.leash;
        if (m.wantsDark) {   // S4. Unknown stays NOT APPLICABLE: never dark
            for (const LightAt& l : pic.light) if (l.key == key && l.level >= 0.0f) f.light = l.level;
            if (f.light < 0.0f) f.light = Light::At(pic.lightField, at, pic.t, t).level;
            if (pair && pair->path.nVia) {   // the walk as the engine would take it: the claim names a place, not a way
                float known = 0.0f, lit = 0.0f;   // half of every piece is lit as its one end is, half as its other. What nobody knows is in neither sum
                Env::Vec3 from = m.p; Light::Read was = Light::At(pic.lightField, from, pic.t, t);
                for (std::size_t i = 0; i < pair->path.nVia; ++i) {
                    const Light::Read b = Light::At(pic.lightField, pair->path.via[i], pic.t, t); const float half = 0.5f * Dist(from, pair->path.via[i]);
                    for (const Light::Read* r : { static_cast<const Light::Read*>(&was), &b }) if (r->Known()) { known += half; if (r->level >= t.lightLitLevel) lit += half; }
                    from = pair->path.via[i]; was = b;
                }
                if (known > 0.0f) f.pathLitSec = f.pathSec * lit / known;
            }
            if (f.light >= 0.0f && m.sneakSkill >= 0.0f) {   // the engine's own formula, crouched and still there, per foe that may see the place
                float worst = -1.0f;
                for (const Foe& e : pic.foes) {
                    if (e.skill < 0.0f) continue;
                    Light::DetectIn in; in.dist = Dist(e.p, at); in.exterior = pic.exterior; in.targetIsOsTarget = e.target == m.id; in.oHasTarget = e.target != 0;
                    in.skillO = e.skill; in.skillT = m.sneakSkill; in.sneakingT = true; in.invisible = m.invisible; in.light = f.light;
                    const float dx = at.x - e.p.x, dy = at.y - e.p.y, d = K::Sqrt(dx * dx + dy * dy);
                    if (d > 1.0f && (e.faceX != 0.0f || e.faceY != 0.0f)) in.angleDeg = K::Acos(Prune::ClampStd((e.faceX * dx + e.faceY * dy) / d, -1.0f, 1.0f)) * 57.29578f;   // unknown = straight ahead
                    const auto s = Sees(pic, key, e.id); in.losGeom = s != Iaus::Tri::No;
                    const int level = Light::DetectLevel(pic.detect, in).level;   // a whole number: a last bit of libm does not reach the rank
                    const float x = level > 0 ? K::Min(1.0f, static_cast<float>(level) / (std::max)(1.0f, pic.detect.barSneak)) : 0.0f;
                    worst = (std::max)(worst, s == Iaus::Tri::Unknown ? x * t.spotUnknownExposure : x);
                }
                f.detected = worst;
            }
        }
        if (spot && !pic.trustNow.Clean()) {   // where he stands now is nobody's plan: staying hands him back to the engine, and is never priced
            if (const auto l = Trust::q::Of(pic.trustNow, spot->p); l != Trust::Level::Trusted) f.spotRegionTrust = static_cast<float>(l);
            if (pair) if (const auto l = Trust::q::RouteLevel(pic.trustNow, m.p, Kern::KSpan<const Env::Vec3>(pair->path.via.data(), pair->path.nVia)); l != Trust::Level::Trusted) f.pathRegionTrust = static_cast<float>(l);
        }
        if (spots::IsMove(a.Kind())) f.serves = spot ? Iaus::Tri::Yes : Iaus::Tri::No;
        return f;
    }
    template <class L>
    [[nodiscard]] MFO_HD inline bool Targeted(const L& foes, FormID id) { for (const Foe& e : foes) if (e.target == id) return true; return false; }
    // Marks: what the places already given change. Pure over (f, plans): calling it again with more plans rewrites every field it owns.
    // ... and the hold's half. The shared facts are those of staying: with no hold consideration read, a hold IS a stay. What is not read stays not applicable.
    template <PicContract P, Kernel::MoveTuningContract TU>
    MFO_HD inline void FillHold(SpotFacts& f, const P& pic, const Member& m, const RankedAction& a, const TU& t) {
        f.hold = true;
        Env::Vec3 at; std::int32_t tri = -1; f.holdKept = spots::HoldPoint(m, at, tri) && !m.commit.on;   // on a committed place the momentum is the place's own (the bar), not the hold's
        const Foe* near = nullptr; float nearD = 0.0f;
        int on = 0, known = 0, aimed = 0, ranged = 0, rangedKnown = 0, hid = 0, seenKnown = 0; float contact = -1.0f, pace = -1.0f;
        for (const Foe& e : pic.foes) {
            const float d = Dist(e.p, m.p);
            if (!near || QDist(d) < QDist(nearD)) { near = &e; nearD = d; }   // the party is sorted by FormID: the first of equals
            if (e.target != m.id) continue;
            ++aimed;
            if (e.reach >= 0.0f) { ++known; if (d <= e.reach) ++on; }
            if (e.reach >= 0.0f && e.speed >= 0.0f) { const float s = d <= e.reach ? 0.0f : e.speed > 1.0f ? K::Min(60.0f, (d - e.reach) / e.speed) : 60.0f; if (contact < 0.0f || s < contact) contact = s; }
            if (e.speed >= 0.0f) pace = (std::max)(pace, e.speed / (m.speed > 1.0f ? m.speed : 1.0f));
            if (e.ranged != Iaus::Tri::Unknown) { ++rangedKnown; if (e.ranged == Iaus::Tri::Yes) ++ranged; }
            if (const auto s = Sees(pic, KeyOfStay(m.id), e.id); s != Iaus::Tri::Unknown) { ++seenKnown; if (s == Iaus::Tri::No) ++hid; }
        }
        if (a.melee && known == aimed) f.holdFoesOn = static_cast<float>(on);   // a blade's reason. 0 of none is known too
        if (!a.melee) f.holdContactSec = contact;                               // a shooter's
        f.holdFoeSpeed = pace;
        if (rangedKnown) f.holdFoeRanged = static_cast<float>(ranged) / static_cast<float>(rangedKnown);
        if (seenKnown) f.holdCover = static_cast<float>(hid) / static_cast<float>(seenKnown);
        if (Sighted(a) && a.sight != Sight::Unknown) f.holdSight = a.sight == Sight::Visible ? Iaus::Tri::Yes : Iaus::Tri::No;
        if (near) {
            if (const auto it = pic.work.narrow.find({ m.id, near->id }); it != pic.work.narrow.end()) f.holdNarrowU = it->second;
            f.holdAllyFront = Iaus::Tri::No;
            const float bx = near->p.x - m.p.x, by = near->p.y - m.p.y, l2 = bx * bx + by * by;
            for (const Member& o : pic.party) {
                if (o.id == m.id || !Finite(o.p) || !Targeted(pic.foes, o.id)) continue;
                const float px = o.p.x - m.p.x, py = o.p.y - m.p.y, u = l2 > 1.0f ? (px * bx + py * by) / l2 : -1.0f;
                if (!(u > 0.0f && u < 1.0f)) continue;
                const float x = px - bx * u, y = py - by * u;
                if (x * x + y * y <= t.spotPeelU * t.spotPeelU) f.holdAllyFront = Iaus::Tri::Yes;
            }
        }
        if (m.leash > 0.0f) {
            Env::Vec3 pl = m.anchor;
            if (m.anchorMoves) { pl.x += m.anchorVel.x * t.orderLeadSec; pl.y += m.anchorVel.y * t.orderLeadSec; pl.z += m.anchorVel.z * t.orderLeadSec; }
            f.holdPlayer = Dist(at, pl) / m.leash;
        }
    }
    template <PicContract P, Env::EnvListOf<Plan> L>
    MFO_HD inline void FillMarks(SpotFacts& f, const P& pic, std::size_t me, const RankedAction& a, const Spot* spot, const PathPair* pair, const L& plans) {
        const Member& m = pic.party[me];
        const Env::Vec3 at = spot ? spot->p : m.p;
        const SpotKey key = spot ? spot->key : KeyOfStay(m.id);
        Env::Vec3 tp; std::int32_t tt = -1;
        const bool lane = Sighted(a) && a.target != m.id && ActorAt(pic, a.target, tp, tt) && ById(pic.foes, a.target);
        f.allyDist = -1.0f; f.coversAlly = false;
        f.fireLineClear = lane ? Iaus::Tri::Yes : Iaus::Tri::Unknown;
        f.laneCrossed = f.portalBusy = Iaus::Tri::Unknown;
        for (std::size_t i = 0; i < Kern::Count(pic.party); ++i) {
            if (i == me) continue;
            const Plan& o = plans[i];
            const Env::Vec3 body = o.set ? o.p : pic.party[i].p;   // not chosen yet: where he stands
            if (lane && Finite(body) && SegDist(body, at, tp) <= Estimate::kFireLinePad) f.fireLineClear = Iaus::Tri::No;
            if (!o.set) continue;
            const float d = Dist(at, o.p);
            if (f.allyDist < 0.0f || d < f.allyDist) f.allyDist = d;
            if (o.lane) {
                const bool crossed = SegDist(at, o.p, o.to) <= Estimate::kFireLinePad || (lane && Cross(at, tp, o.p, o.to));
                if (crossed) f.laneCrossed = Iaus::Tri::Yes; else if (f.laneCrossed == Iaus::Tri::Unknown) f.laneCrossed = Iaus::Tri::No;
            }
            if (pair) {
                bool busy = false;
                for (std::size_t k = 0; k < pair->path.nPortals; ++k) for (const auto id : o.portals) if (id && id == pair->path.portals[k]) busy = true;
                if (busy) f.portalBusy = Iaus::Tri::Yes; else if (f.portalBusy == Iaus::Tri::Unknown) f.portalBusy = Iaus::Tri::No;
            }
            for (const Foe& e : pic.foes) if (e.target == pic.party[i].id && Sees(pic, key, e.id) == Iaus::Tri::Yes) f.coversAlly = true;
        }
    }
    template <Env::EnvListOf<Plan> L>
    [[nodiscard]] MFO_HD inline bool Taken(const Spot& s, std::size_t me, const L& plans) {
        for (std::size_t i = 0; i < Kern::Count(plans); ++i) {
            if (i == me || !plans[i].set) continue;
            if (plans[i].key == s.key) return true;
            for (const auto a : s.portals) for (const auto b : plans[i].portals) if (a && a == b) return true;   // one body per portal edge
        }
        return false;
    }
    [[nodiscard]] MFO_HD inline float KindWeight(std::uint32_t mask, const Kernel::ScoreProfile& p) {
        float w = 0.0f;
        for (std::size_t k = 0; k < kSpotKindCount; ++k) if (mask & (1u << k)) w = (std::max)(w, p.spot[k]);
        return w;
    }

    template <PicContract P, class PF, Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline float ScoreTriple(const P& pic, const Triple& x, const PF& profiles, const TU& t) {
        const Member& m = pic.party[x.member];
        const RankedAction& a = m.top[x.action];
        const float s = a.score * x.scale * spots::ScoreSpot(x.f, a.Kind(), profiles(m.classId), t, nullptr);
        return K::IsFinite(s) && s > 0.0f ? s : 0.0f;
    }
    template <PicContract P, class PF, Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline Triple MakeTriple(const P& pic, std::uint32_t mi, std::uint8_t ai, std::int32_t si, const PathPair* pair, std::uint32_t mask, const PF& profiles, const TU& t) {
        const Member& m = pic.party[mi];
        const Spot* s = si >= 0 ? &pic.pool[static_cast<std::size_t>(si)] : nullptr;
        Triple x{ mi, ai, si, mask, pair, 1.0f, FillStatic(pic, m, m.top[ai], s, pair, t) };
        x.incumbent = s && m.commit.on && m.commit.key == s->key;
        x.scale = !s && m.top[ai].moveOnly ? 0.0f : KindWeight(mask, profiles(m.classId)) * (x.incumbent ? t.spotMomentum : 1.0f);   // a move-only action does not work from here
        if (mask == KindBit(SpotKind::Hold)) { FillHold(x.f, pic, m, m.top[ai], t); x.scale *= profiles(m.classId).spot[static_cast<std::size_t>(SpotKind::Stay)]; }   // a hold is a stay with an order on it
        return x;
    }
    template <PicContract P>
    [[nodiscard]] MFO_HD inline std::int32_t TriOf(const P& pic, const Triple& x) { return x.spot >= 0 ? pic.pool[static_cast<std::size_t>(x.spot)].tri : -1; }
    // Highest score, then FormID (the party is sorted by it), then triangle, then key, then action.
    template <PicContract P>
    [[nodiscard]] MFO_HD inline bool Before(const P& pic, const Triple& a, const Triple& b) {
        if (a.q != b.q) return a.q > b.q;
        if (a.member != b.member) return a.member < b.member;
        if (const auto ta = TriOf(pic, a), tb = TriOf(pic, b); ta != tb) return ta < tb;
        if (a.spot != b.spot) return a.spot < b.spot;   // the pool is sorted by key
        if (a.action != b.action) return a.action < b.action;
        return a.kinds < b.kinds;   // Stay before Hold: a hold must be worth MORE than leaving him to the engine
    }

    // ── phase 1, one unit at a time ──
    template <PicContract P, Env::EnvContract V, Kernel::MoveTuningContract TU, class O>
    MFO_HD inline void PathTo(P& pic, const V& v, const TU& t, const O& o, const Member& m, const PathKey& k, const Env::Vec3& to, PathFact*& out) {
        out = nullptr;
        if (const auto it = pic.paths.find(k); it != pic.paths.end() && Dist(it->second.from, m.p) <= t.spotFactMoveU && (!k.actor || Dist(it->second.at[0], to) <= t.spotFactMoveU)) { out = &it->second; return; }
        if (pic.counts.paths >= static_cast<std::uint32_t>(B.paths)) { ++pic.counts.pathsSkipped; return; }
        ++pic.counts.paths;
        PathFact f; f.from = m.p;
        const bool any = o.FindPath(v, m.p, to, m.tri, k.toTri, m.who, pic.avoid);
        const auto& p = o.lists.route; const auto& corridor = o.Corridor();
        f.reachable = any && p.reachable; f.length = p.length; f.climb = p.climb; f.drop = p.fall;
        if (k.actor) {
            f.at[0] = to; f.nAt = 1;
            if (f.reachable && pic.caps.strict) {   // the hold's passage (Cons::HoldNarrow). A foe in his own triangle: the corridor is none of this walk's
                f.narrow = t.spotPortalU;
                if (m.tri != k.toTri) for (std::size_t i = 0; i + 1 < Kern::Count(corridor); ++i) {
                    const std::int32_t a = corridor[i].tri, b = corridor[i + 1].tri; const Env::Tri& T = v.tris[static_cast<std::size_t>(a)];
                    for (int e = 0; e < 3; ++e) if (T.nb[e] == b && spots::DoorwayOf(v, pic.wallVert, a, e, t)) { const Env::Vec3 &q = v.verts[T.v[e]], &r = v.verts[T.v[(e + 1) % 3]]; f.narrow = K::Min(f.narrow, K::Sqrt((q.x - r.x) * (q.x - r.x) + (q.y - r.y) * (q.y - r.y))); }
                }
            }
        }
        else if (f.reachable) {
            const int n = K::Min(B.pathSamples, static_cast<int>(Kern::Count(f.at)));   // evenly along the walk
            Env::Vec3 prev = m.p; float done = 0.0f; int next = 1;
            for (const auto& c : p.pts) {
                const float leg = Dist(prev, c.p);
                while (next <= n && leg > 0.0f && p.length * static_cast<float>(next) <= (done + leg) * static_cast<float>(n + 1)) {
                    const float at = (p.length * static_cast<float>(next) / static_cast<float>(n + 1) - done) / leg;
                    f.at[f.nAt++] = { prev.x + (c.p.x - prev.x) * at, prev.y + (c.p.y - prev.y) * at, prev.z + (c.p.z - prev.z) * at };
                    ++next;
                }
                done += leg; prev = c.p;
            }
            const int nv = K::Min(static_cast<int>(Kern::Count(f.via)), 1 + static_cast<int>(p.length / 128.0f));   // the walk in equal pieces
            prev = m.p; done = 0.0f; next = 1;
            for (const auto& c : p.pts) {
                const float leg = Dist(prev, c.p);
                while (next < nv && leg > 0.0f && p.length * static_cast<float>(next) <= (done + leg) * static_cast<float>(nv)) {
                    const float at = (p.length * static_cast<float>(next) / static_cast<float>(nv) - done) / leg;
                    f.via[f.nVia++] = { prev.x + (c.p.x - prev.x) * at, prev.y + (c.p.y - prev.y) * at, prev.z + (c.p.z - prev.z) * at };
                    ++next;
                }
                done += leg; prev = c.p;
            }
            f.via[f.nVia++] = to;
            if (m.tri != k.toTri)
                for (std::size_t i = 0; i + 1 < Kern::Count(corridor) && f.nPortals < Kern::Count(f.portals); ++i) {
                    const auto add = [&](std::uint64_t id) { if (id && f.nPortals < Kern::Count(f.portals) && !Kern::Has(f.portals.data(), f.nPortals, id)) f.portals[f.nPortals++] = id; };
                    const std::int32_t a = corridor[i].tri, b = corridor[i + 1].tri;
                    for (int e = 0; e < 3; ++e) if (v.tris[static_cast<std::size_t>(a)].nb[e] == b) add(spots::DoorwayOf(v, pic.wallVert, a, e, t));
                    if (const auto d = v.tris[static_cast<std::size_t>(b)].door; d >= 0 && static_cast<std::size_t>(d) < Kern::Count(v.doors))
                        add(kStayBit | (v.doors[static_cast<std::size_t>(d)].id ? v.doors[static_cast<std::size_t>(d)].id : static_cast<std::uint32_t>(d) + 1u));
                }
        }
        out = &(pic.paths[k] = f);
    }

    // One flood (a member's with the reach of his foes, then the foes'). False = none left.
    template <PicContract P, Env::EnvContract V, Kernel::MoveTuningContract TU, class O>
    [[nodiscard]] MFO_HD inline bool UnitFlood(P& pic, const V& v, const TU& t, const O& o) {
        auto& w = pic.work;
        const std::size_t i = w.cursor++;
        if (i < Kern::Count(pic.party)) {
            const Member& m = pic.party[i];
            if (!Scores(m)) return true;
            o.WalkOf(pic, v, w.memberFlood[i], m.id, m.p, m.tri, m.who, t);
            if (w.memberFlood[i].Get().cut) ++pic.counts.floodsShort;
            for (std::size_t k = 0; k < m.nTop; ++k) {
                const Foe* f = ById(pic.foes, m.top[k].target);
                if (!f || f->tri < 0 || w.reach.count({ m.id, f->id })) continue;   // a foe off the mesh: unknown, never "unreachable"
                PathFact* p = nullptr;
                pass::PathTo(pic, v, t, o, m, { m.id, m.tri, f->id, f->tri, true }, f->p, p);
                if (p) w.reach[{ m.id, f->id }] = p->reachable ? Iaus::Tri::Yes : Iaus::Tri::No;
                if (p && p->narrow >= 0.0f) w.narrow[{ m.id, f->id }] = p->narrow;
            }
            return true;
        }
        const std::size_t j = i - Kern::Count(pic.party);
        if (j >= Kern::Count(w.foeFlood)) return false;
        if (const Foe* f = ById(pic.foes, w.foeFlood[j].who)) {
            o.WalkOf(pic, v, w.foeFlood[j], f->id, f->p, f->tri, Env::Walker{}, t);
            if (w.foeFlood[j].Get().cut) ++pic.counts.floodsShort;
        }
        return true;
    }

    template <PicContract P> using FloodOf = typename std::remove_cvref_t<decltype(std::declval<P&>().work)>::Flood;
    template <PicContract P, Env::EnvContract V, Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline spots::GenInT<P, V, TU, FloodOf<P>> MakeGen(const P& pic, const V& v, const TU& t, std::uint32_t mi, std::uint32_t ai) {
        const Member& m = pic.party[mi];
        const RankedAction& a = m.top[ai];
        spots::GenInT<P, V, TU, FloodOf<P>> g{ pic, v, t, m, a, pic.work.memberFlood[mi].Get(), {} };
        std::int32_t tt = -1;
        g.hasTarget = a.target != 0 && a.target != m.id && ActorAt(pic, a.target, g.target, tt);
        g.foe = g.hasTarget ? ById(pic.foes, a.target) : nullptr;
        g.targetIsAlly = g.hasTarget && !g.foe;
        if (const auto it = pic.work.reach.find({ m.id, a.target }); it != pic.work.reach.end()) g.targetUnreachable = it->second == Iaus::Tri::No;
        return g;
    }
    template <PicContract P, FloodContract F>
    [[nodiscard]] MFO_HD inline float WalkTo(const P& pic, const Member& m, const F& fl, const Env::Vec3& p, std::int32_t tri) {   // < 0: beyond his gather
        if (tri == m.tri) return Dist(m.p, p);
        const float d = fl.At(tri);
        return d < 0.0f ? -1.0f : d + Dist(pic.mesh->cen[static_cast<std::size_t>(tri)], p);
    }

    template <PicContract P, Env::EnvContract V, Kernel::MoveTuningContract TU, class O>
    MFO_HD inline void UnitGenerate(P& pic, const V& v, const TU& t, const O& o) {
        auto& w = pic.work;
        const GenUnit u = w.gen[w.cursor++];
        const Member& m = pic.party[u.member];
        const SpotRule& row = kSpotRules[u.kind];
        const auto g = pass::MakeGen(pic, v, t, u.member, u.action);
        auto& pts = o.PointsOf(pic, u.member);
        if (pts.empty())
            for (const auto& [tri, d] : g.own.d) {
                const std::size_t from = Kern::Count(pts);
                o.Points(pic, v, tri, t, pts);
                const Env::Vec3 c = pic.mesh->cen[static_cast<std::size_t>(tri)];
                for (std::size_t i = from; i < Kern::Count(pts); ++i) {
                    pts[i].walk = tri == m.tri ? Dist(m.p, pts[i].p) : d + Dist(c, pts[i].p);
                    if (m.wantsDark && !pic.lightField.samples.empty())   // only the best few are kept or tested: a lit place must not crowd a dark one out. Unknown adds nothing
                        pts[i].lit = t.lightGenU * (LitShare(pic, pts[i].p, t) + (LitShare(pic, Between(m.p, pts[i].p, 0.25f), t) + LitShare(pic, Between(m.p, pts[i].p, 0.5f), t) + LitShare(pic, Between(m.p, pts[i].p, 0.75f), t)) / 3.0f);   // the place, and the straight way to it
                }
            }
        auto& found = o.lists.found; found.clear();
        // a place his leg was refused at is not looked at, so it takes no room of the sorted part below (S3 review R1)
        for (const Cand& k : pts) { float r = 0.0f; if (spots::GenOf(row.kind, g, k, r) && K::IsFinite(r) && !Trust::q::Refused(pic.trustNow, m.id, k.key)) found.push_back({ QDist(r + k.lit), k }); }
        // only the first geomPerGen are ever looked at, and the order is total (a key is one point)
        const auto before = [](const GenRank& x, const GenRank& y) { return x.q != y.q ? x.q < y.q : x.c.key < y.c.key; };
        const std::size_t upTo = K::Min(Kern::Count(found), static_cast<std::size_t>((std::max)(B.geomPerGen, B.perGen)));
        Kern::PartialSort(found.data(), upTo, Kern::Count(found), before);
        // A move-only action round a corner: every near place fails the sight test, so the tests are spread over the whole walk (nearest first still)
        if (g.act.moveOnly && g.act.sight == Sight::Occluded && row.check != CheckId::None && Kern::Count(found) > static_cast<std::size_t>(B.geomPerGen)) {
            Kern::Sort(found.data() + upTo, Kern::Count(found) - upTo, before);
            const auto step = [&](std::size_t i) { return i * Kern::Count(found) / static_cast<std::size_t>(B.geomPerGen); };
            for (std::size_t i = 0; i < static_cast<std::size_t>(B.geomPerGen); ++i) found[i] = found[step(i)];
            found.resize(static_cast<std::size_t>(B.geomPerGen));
        }
        int kept = 0, tested = 0;
        for (std::size_t i = o.Resume(pic, kept, tested); i < Kern::Count(found); ++i) {   // the host: 0
            const GenRank& x = found[i];
            if (kept >= B.perGen) break;
            if (row.check != CheckId::None) { if (tested >= B.geomPerGen) break; if (o.Pause(pic, kept, tested)) return; ++tested; if (!o.Check(row.check, g, x.c)) continue; }
            Spot sp; sp.key = x.c.key; sp.p = x.c.p; sp.tri = x.c.tri; sp.kinds = KindBit(row.kind);
            w.hits.push_back({ sp, kept * 100000 + K::Min(99999, QDist(x.c.walk)) });   // the first of every kind before the second of any, nearest first
            ++kept;
        }
    }

    // The pool, in units: one per spot where the cost is per spot (the exits flood, the offers), one for the sorts.
    template <PicContract P, class O>
    MFO_HD inline void UnitMerge(P& pic, const O& o) {
        auto& w = pic.work;
        auto& all = o.lists.all; all.clear();
        for (const SpotHit& h : w.hits) {
            auto [it, fresh] = all.try_emplace(h.s.key, h);
            if (!fresh) { it->second.s.kinds |= h.s.kinds; it->second.rank = K::Min(it->second.rank, h.rank); }
        }
        pic.counts.generated = static_cast<std::uint32_t>(Kern::Count(all));
        w.hits.clear();
        for (const auto& [key, h] : all) w.hits.push_back(h);
    }
    template <PicContract P, Env::EnvContract V, Kernel::MoveTuningContract TU, class O>
    MFO_HD inline void UnitPlace(P& pic, const V& v, const TU& t, const O& o) {
        Spot& s = pic.work.hits[pic.work.cursor++].s;
        s.portals = spots::PortalsAt(v, pic.wallVert, s.tri, s.p, t);
        s.exits = o.SpotExits(pic, v, s.key, s.tri, s.p, Env::Walker{}, t);
        if (s.exits == 0) s.kinds &= ~KindBit(SpotKind::RetreatExit);   // a dead end is not offered
    }
    template <PicContract P, class O>
    MFO_HD inline void UnitSelect(P& pic, const O& o) {
        auto& list = o.lists.fresh; list.clear();
        for (const SpotHit& h : pic.work.hits) {
            bool in = false;   // a committed spot is in the pool already (Freeze): it gains the kinds found this window
            for (Spot& p : pic.pool) if (p.key == h.s.key) { p.kinds |= h.s.kinds; in = true; }
            if (!in && h.s.kinds) list.push_back(h);
        }
        Kern::Sort(list.data(), Kern::Count(list), [](const SpotHit& a, const SpotHit& b) { return a.rank != b.rank ? a.rank < b.rank : a.s.key < b.s.key; });
        const std::size_t room = static_cast<std::size_t>((std::max)(0, B.spots - static_cast<int>(Kern::Count(pic.pool))));
        if (Kern::Count(list) > room) { pic.counts.spotsDropped += static_cast<std::uint32_t>(Kern::Count(list) - room); list.resize(room); }
        for (const auto& h : list) pic.pool.push_back(h.s);
        Kern::Sort(pic.pool.data(), Kern::Count(pic.pool), [](const Spot& a, const Spot& b) { return a.key < b.key; });
    }
    // One pooled spot: what is it for each member and action that could use it, by the row's own rule (Work::Offer)?
    template <PicContract P, Env::EnvContract V, Kernel::MoveTuningContract TU, class O>
    MFO_HD inline void UnitOffer(P& pic, const V& v, const TU& t, const O& o) {
        auto& w = pic.work;
        const auto si = static_cast<std::int32_t>(w.cursor++);
        const Spot& sp = pic.pool[static_cast<std::size_t>(si)];
        auto& sight = o.lists.sight; sight.clear();   // CheckSight reads the target and the spot only
        for (std::uint32_t i = 0; i < Kern::Count(pic.party); ++i) {
            const Member& m = pic.party[i];
            if (!Scores(m) || Trust::q::Refused(pic.trustNow, m.id, sp.key)) continue;   // his last leg there was refused
            const bool own = m.commit.on && m.commit.key == sp.key;
            Cand c{ sp.key, sp.p, sp.tri, WalkTo(pic, m, w.memberFlood[i].Get(), sp.p, sp.tri) };
            if (c.walk < 0.0f) { if (!own) continue; c.walk = Dist(m.p, sp.p); }   // beyond his own gather: another member's spot
            const std::uint32_t allowed = KindsOf(pic, m, t);
            for (std::uint8_t ai = 0; ai < m.nTop; ++ai) {
                const RankedAction& a = m.top[ai];
                const auto g = pass::MakeGen(pic, v, t, i, ai);
                const bool same = own && a.family == m.commit.act.family && a.target == m.commit.act.target;
                std::uint32_t mask = 0;
                for (std::size_t k = 1; k < kSpotKindCount; ++k) {
                    const SpotRule& row = kSpotRules[k];
                    if (!(sp.kinds & allowed & (1u << k)) || !row.gen || !Pairs(row.kind, a)) continue;
                    if (same && (m.commit.kinds & (1u << k))) { if (spots::KeptHolds(row.kind, g, c)) mask |= 1u << k; continue; }
                    float r = 0.0f;
                    if (!spots::GenOf(row.kind, g, c, r) || !K::IsFinite(r)) continue;
                    if (row.check == CheckId::Sight) {
                        const auto [it, fresh] = sight.try_emplace(a.target, false);
                        if (fresh) it->second = o.Check(CheckId::Sight, g, c);
                        if (!it->second) continue;
                    } else if (row.check != CheckId::None && !o.Check(row.check, g, c)) continue;
                    mask |= 1u << k;
                }
                if (mask) w.offers.push_back({ si, i, ai, mask });
            }
        }
    }

    template <PicContract P, class O>
    MFO_HD inline void UnitQueue(P& pic, const O& o) {
        auto& w = pic.work;
        // who may walk where, each member's nearest first, one round at a time
        auto& us = o.lists.queue; us.clear();
        for (std::uint32_t i = 0; i < Kern::Count(pic.party); ++i) {
            const Member& m = pic.party[i];
            if (!Scores(m)) continue;
            auto& mine = o.lists.walks; mine.clear();
            for (std::size_t k = 0; k < Kern::Count(pic.pool); ++k) {
                const Spot& sp = pic.pool[k];
                const bool own = m.commit.on && m.commit.key == sp.key;
                std::uint32_t any = 0;
                for (std::uint8_t ai = 0; ai < m.nTop; ++ai) any |= w.Offered(static_cast<std::int32_t>(k), i, ai);
                if (!any) continue;
                mine.push_back({ i, static_cast<std::int32_t>(k), 0, own ? -1 : QDist(WalkTo(pic, m, w.memberFlood[i].Get(), sp.p, sp.tri)) });
            }
            Kern::Sort(mine.data(), Kern::Count(mine), [](const PathUnit& a, const PathUnit& b) { return a.near != b.near ? a.near < b.near : a.spot < b.spot; });
            for (std::size_t k = 0; k < Kern::Count(mine); ++k) us.push_back({ static_cast<std::int32_t>(k), mine[k] });
        }
        Kern::Sort(us.data(), Kern::Count(us), [](const QueueRow& a, const QueueRow& b) {
            if (a.round != b.round) return a.round < b.round;
            if (a.u.near != b.u.near) return a.u.near < b.u.near;
            return a.u.member < b.u.member; });
        for (const QueueRow& u : us) w.pathUnits.push_back(u.u);
    }

    template <PicContract P, Env::EnvContract V, Kernel::MoveTuningContract TU, class O>
    MFO_HD inline void UnitPath(P& pic, const V& v, const TU& t, const O& o) {
        auto& w = pic.work;
        const PathUnit u = w.pathUnits[w.cursor++];
        const Member& m = pic.party[u.member];
        const Spot& sp = pic.pool[static_cast<std::size_t>(u.spot)];
        PathFact* p = nullptr;
        pass::PathTo(pic, v, t, o, m, { m.id, m.tri, sp.key, sp.tri, false }, sp.p, p);
        if (!p || !p->reachable) return;
        PathPair out{ u.member, u.spot, *p };
        int seen = 0;
        for (std::size_t k = 0; k < p->nAt; ++k)
            for (const std::int32_t f : m.threats)
                if (f >= 0 && o.GeomSees(v, pic.foes[static_cast<std::size_t>(f)].p, p->at[k], t, pic.sight)) { ++seen; break; }
        if (p->nAt) out.exposedSec = static_cast<float>(seen) / static_cast<float>(p->nAt) * (p->length / (m.speed > 1.0f ? m.speed : 1.0f));
        w.pairs.push_back(out);
    }

    // What phase 1 alone needed. A picture is copied whole (the lab's rollouts), and phase 3 reads the pool, the offers, the pairs and reach.
    template <class W>
    MFO_HD inline void Spent(W& w) { w.memberFlood.clear(); w.foeFlood.clear(); DropPoints(w); w.hits.clear(); w.gen.clear(); w.pathUnits.clear(); }

    template <PicContract P, class PF, Kernel::MoveTuningContract TU, class O>
    MFO_HD inline void UnitAsks(P& pic, const PF& profiles, const TU& t, const O& o) {
        auto& w = pic.work;
        Kern::Sort(w.pairs.data(), Kern::Count(w.pairs), [](const PathPair& a, const PathPair& b) { return a.member != b.member ? a.member < b.member : a.spot < b.spot; });
        auto& want = o.lists.want; want.clear();
        const auto ask = [&](SpotKey key, const Env::Vec3& p, FormID who, float maxAge) {
            if (const auto it = pic.facts.find({ key, who }); it != pic.facts.end() && pic.t - it->second.t < static_cast<double>(maxAge)) return;   // still fresh (Freeze dropped the stale ones)
            RayAsk a{ key, p, who, pic.t, {}, -1 };
            if (!ActorAt(pic, who, a.viewerAt, a.viewerTri)) return;
            if (!Kern::Has(want.data(), Kern::Count(want), a)) want.push_back(a);
        };
        for (const Member& m : pic.party)   // is a kept spot still good for its action: the sight-lost event
            if (m.fixed && Sighted(m.commit.act)) ask(m.commit.key, m.commit.p, m.commit.act.target, t.spotKeptAgeSec);
        const std::size_t kept = Kern::Count(want);
        auto& rs = o.lists.ranks; rs.clear();
        for (std::uint32_t i = 0; i < Kern::Count(pic.party); ++i) {
            const Member& m = pic.party[i];
            if (!Scores(m)) continue;
            auto& mine = o.lists.mine; mine.clear();
            for (const auto& p : w.pairs) {
                if (p.member != i) continue;
                AskRank best{ 0, -1, i, p.spot, 0 };
                for (std::uint8_t a = 0; a < m.nTop; ++a)
                    if (const auto mask = w.Offered(p.spot, i, a)) {
                        const Triple x = pass::MakeTriple(pic, i, a, p.spot, &p, mask, profiles, t);
                        if (const auto q = Quant(ScoreTriple(pic, x, profiles, t)); q > best.q) { best.q = q; best.action = a; }
                    }
                if (best.q > 0) mine.push_back(best);
            }
            Kern::Sort(mine.data(), Kern::Count(mine), [](const AskRank& a, const AskRank& b) { return a.q != b.q ? a.q > b.q : a.spot < b.spot; });
            for (std::size_t k = 0; k < Kern::Count(mine); ++k) { mine[k].round = static_cast<std::int32_t>(k); rs.push_back(mine[k]); }
        }
        Kern::Sort(rs.data(), Kern::Count(rs), [](const AskRank& a, const AskRank& b) { return a.round != b.round ? a.round < b.round : a.q != b.q ? a.q > b.q : a.member != b.member ? a.member < b.member : a.spot < b.spot; });
        auto& asked = o.lists.asked; auto& stays = o.lists.stays; asked.clear(); stays.clear();
        for (const AskRank& r : rs) {
            if (!asked.count(r.spot) && Kern::Count(asked) >= static_cast<std::size_t>(B.answeredSpots)) { ++pic.counts.asksShort; continue; }
            asked.insert(r.spot);
            const Member& m = pic.party[r.member];
            const Spot& sp = pic.pool[static_cast<std::size_t>(r.spot)];
            if (Sighted(m.top[r.action])) ask(sp.key, sp.p, m.top[r.action].target, kInf);
            for (const std::int32_t f : m.threats) if (f >= 0) ask(sp.key, sp.p, pic.foes[static_cast<std::size_t>(f)].id, kInf);
            // a spot is only worth something against what sees him where he stands
            if (Kern::Added(stays, r.member))
                for (const std::int32_t f : m.threats) if (f >= 0) ask(KeyOfStay(m.id), m.p, pic.foes[static_cast<std::size_t>(f)].id, kInf);
        }
        // the kept spots' questions first (at most one a member), then what the last window could not serve, if it is still wanted
        if (!Kern::Resize(o.lists.part, Kern::Count(want))) return;
        pic.counts.asksCarried = static_cast<std::uint32_t>(Kern::StablePartition(want.data() + kept, Kern::Count(want) - kept, o.lists.part.data(), [&](const RayAsk& a) { return Kern::Has(pic.carried.data(), Kern::Count(pic.carried), a); }));
        const std::size_t cap = static_cast<std::size_t>(B.factsPerWindow);
        pic.carried.clear();
        if (Kern::Count(want) > cap) { pic.counts.asksShort += static_cast<std::uint32_t>(Kern::Count(want) - cap); for (std::size_t k = cap; k < Kern::Count(want); ++k) pic.carried.push_back(want[k]); want.resize(cap); }
        (void)Kern::Copy(w.asked, want);
    }

    template <PicContract P>
    MFO_HD inline void File(P& pic) {
        for (const RayAsk& a : pic.work.asked) {   // filed, never answered
            pic.carried.push_back(a);
            if (!Kern::Has(pic.late.data(), Kern::Count(pic.late), a)) pic.late.push_back(a);   // the first filing is the one that counts
        }
        pic.work.asked.clear();
    }

    template <PicContract P, Env::EnvContract V, Kernel::MoveTuningContract TU, class O>
    MFO_HD inline void Freeze(P& pic, const V& v, const TU& t, const O& o) {
        ++pic.window;
        pic.counts = {};
        pass::File(pic);
        RenewWork(pic.work);
        pic.pool.clear();
        const auto tidy = [](auto& list) {
            Kern::StableSort(list.data(), Kern::Count(list), [](const auto& a, const auto& b) { return a.id < b.id; });
            Kern::DropRepeats(list, [](const auto& a, const auto& b) { return a.id == b.id; });
        };
        tidy(pic.party); tidy(pic.foes);
        (void)Kern::EraseIf(pic.foes, [](const Foe& f) { return !Finite(f.p); });
        const bool moved = pic.envStamp != v.stamp || Kern::Count(pic.wallVert) != Kern::Count(v.verts);
        if (moved) { pic.envStamp = v.stamp; pic.facts.clear(); pic.paths.clear(); pic.carried.clear(); pic.late.clear(); }
        o.NewMesh(pic, v, moved);                      // the per-place facts and the caches of exact inputs, for this view
        if (moved) Trust::q::Forget(pic.trust);           // a door, a cell: what was learned is about another mesh
        Trust::q::Decay(pic.trust, pic.t);
        Light::Decay(pic.lightField, pic.t, t);
        Trust::q::CopyTable(pic.trustNow, pic.trust);
        if (moved || pic.trustGen != pic.trust.gen) {
            pic.trustGen = pic.trust.gen; pic.paths.clear(); pic.avoid.clear();
            if (!pic.trustNow.Clean()) {
                auto& price = o.lists.price; price.clear();
                if (!Kern::Assign(pic.avoid, Kern::Count(v.tris), 1.0f)) return;
                for (std::size_t i = 0; i < Kern::Count(v.tris); ++i) {
                    const auto r = Trust::q::RegionOf(pic.mesh->cen[i], pic.trustNow.rules);
                    const auto [it, fresh] = price.try_emplace(r, 1.0f);
                    if (fresh) { const auto l = Trust::q::Of(pic.trustNow, r); it->second = l == Trust::Level::Distrusted ? pic.trustNow.rules.distrustMult : l == Trust::Level::Doubted ? pic.trustNow.rules.doubtMult : 1.0f; }
                    pic.avoid[i] = it->second;
                }
            }
        }
        for (Foe& f : pic.foes) f.tri = pass::Locate(v, o, f.p);
        for (Member& m : pic.party) {
            m.tri = pass::Locate(v, o, m.p);
            m.nTop = K::Min(m.nTop, static_cast<std::uint8_t>(Kern::Count(m.top)));
            for (std::size_t i = 0; i < m.nTop; ++i) if (!K::IsFinite(m.top[i].score) || !K::IsFinite(m.top[i].reach)) m.top[i].score = m.top[i].reach = 0.0f;
        }
        const auto given = Kern::Count(pic.late);
        (void)Kern::EraseIf(pic.late, [&](const RayAsk& a) { return !(pic.t - a.t >= 0.0 && pic.t - a.t <= static_cast<double>(t.spotFactMaxAgeSec)); });
        if (Kern::Count(pic.late) > static_cast<std::size_t>(B.lateAsks)) Kern::DropFront(pic.late, Kern::Count(pic.late) - static_cast<std::size_t>(B.lateAsks));
        pic.counts.lateDropped = static_cast<std::uint32_t>(given - Kern::Count(pic.late));
        // the holder's inbox, and what this freeze finds. A window that was never adopted keeps its marks. Sight first: a runner's fact dies in the next lines
        for (Member& m : pic.party) {
            m.seen |= m.marks; m.marks = 0;
            if (m.commit.on && Sighted(m.commit.act) && Sees(pic, m.commit.key, m.commit.act.target) == Iaus::Tri::No) m.seen |= kMarkSightLost;
        }
        // facts and paths whose ends moved, or that are too old, are gone (never used as fresh)
        (void)Kern::EraseIf(pic.facts, [&](const auto& e) { return Stale(pic, e.first, e.second, pic.t, t); });
        (void)Kern::EraseIf(pic.paths, [&](const auto& e) {
            const Member* m = ById(pic.party, e.first.who);
            if (!m || m->tri != e.first.fromTri || Dist(m->p, e.second.from) > t.spotFactMoveU) return true;
            if (!e.first.actor) return false;
            const Foe* f = ById(pic.foes, static_cast<FormID>(e.first.to));   // a walk to where a foe no longer stands
            return !f || f->tri != e.first.toTri; });

        for (Member& m : pic.party) {
            m.threats = { -1, -1 };
            auto& near = o.lists.nearFoes; near.clear();
            for (std::size_t i = 0; i < Kern::Count(pic.foes); ++i) if (pic.foes[i].target == m.id) near.push_back({ QDist(Dist(pic.foes[i].p, m.p)), static_cast<std::int32_t>(i) });
            Kern::Sort(near.data(), Kern::Count(near), [](const NearRow& a, const NearRow& b) { return a < b; });
            for (std::size_t i = 0; i < K::Min(Kern::Count(near), Kern::Count(m.threats)); ++i) m.threats[i] = near[i].second;
            m.portals = spots::PortalsAt(v, pic.wallVert, m.tri, m.p, t);
            m.exits = m.threats[0] >= 0 ? o.OwnExits(pic, v, m, t) : std::uint8_t{ 0 };
            Commit& c = m.commit;
            if (c.on) {
                if (moved && (c.tri < 0 || static_cast<std::size_t>(c.tri) >= Kern::Count(v.tris) || pass::Locate(v, o, c.p) != c.tri)) { c.on = false; m.seen |= kMarkPathBlocked; }   // the mesh under it is another one
                Env::Vec3 p; std::int32_t tri = -1;
                if (c.act.target && !ActorAt(pic, c.act.target, p, tri)) m.seen |= kMarkTargetGone;
                if (Dist(m.p, c.p) <= t.spotArriveU) m.seen |= kMarkArrived;
                if (m.nTop == 0 || !SameAct(m.top[0], c.held)) m.seen |= kMarkActionChanged;
                if (!(c.kinds & KindsOf(pic, m, t))) { c.on = false; m.seen |= kMarkOrder; }       // the road or the class no longer offers it
                if (Trust::q::Refused(pic.trustNow, m.id, c.key)) { c.on = false; m.seen |= kMarkPathBlocked; }
                if (m.seen & kMarkCombatEnd) c.on = false;
            }
            m.fixed = m.decides && c.on && m.seen == 0;
            if (m.decides && c.on) {
                bool in = false; for (Spot& s : pic.pool) if (s.key == c.key) { s.kinds |= c.kinds; in = true; }
                if (!in) { Spot s; s.key = c.key; s.p = c.p; s.tri = c.tri; s.kinds = c.kinds; s.portals = spots::PortalsAt(v, pic.wallVert, c.tri, c.p, t); s.exits = o.SpotExits(pic, v, c.key, c.tri, c.p, m.who, t); pic.pool.push_back(s); }
            }
        }
        Kern::Sort(pic.pool.data(), Kern::Count(pic.pool), [](const Spot& a, const Spot& b) { return a.key < b.key; });
        if (v.tris.empty()) return;   // no view: "stay here" only

        auto& w = pic.work;
        w.stage = WorkStage::Flood;
        if (!SetWalks(w.memberFlood, Kern::Count(pic.party))) return;
        bool foesWalk = false;   // a foe's own walk is read by kite and by retreat's way on, and both need somebody on him
        for (std::uint32_t i = 0; i < Kern::Count(pic.party); ++i) {
            const Member& m = pic.party[i];
            if (!Scores(m)) continue;
            const std::uint32_t allowed = KindsOf(pic, m, t);
            for (std::uint32_t a = 0; a < m.nTop; ++a)
                for (std::uint32_t k = 1; k < kSpotKindCount; ++k)
                    if ((allowed & (1u << k)) && kSpotRules[k].gen && Pairs(static_cast<SpotKind>(k), m.top[a])) { w.gen.push_back({ i, a, k }); foesWalk = foesWalk || (m.threats[0] >= 0 && (k == static_cast<std::uint32_t>(SpotKind::Kite) || k == static_cast<std::uint32_t>(SpotKind::RetreatExit))); }
        }
        if (!foesWalk) return;
        auto& fl = o.lists.foeNear; fl.clear();
        for (const Foe& f : pic.foes) {
            if (f.tri < 0 || f.target == 0) continue;
            float d = kInf; for (const Member& m : pic.party) if (Scores(m)) d = K::Min(d, Dist(m.p, f.p));
            fl.push_back({ QDist(d), f.id });
        }
        Kern::Sort(fl.data(), Kern::Count(fl), [](const FoeNearRow& a, const FoeNearRow& b) { return a < b; });
        for (std::size_t i = 0; i < K::Min(Kern::Count(fl), static_cast<std::size_t>(B.foeFloods)); ++i) AddWalk(w.foeFlood, fl[i].second);
    }

    // Up to a_units units of phase 1. True = done, and the asks are in `asks`. What is computed never depends on where it pauses.
    template <PicContract P, Env::EnvContract V, class PF, Kernel::MoveTuningContract TU, Env::EnvGrowsBy<RayAsk> L, class O>
    [[nodiscard]] MFO_HD inline bool Phase1Units(P& pic, const V& v, const PF& profiles, const TU& t, L& asks, int a_units, const O& o) {
        using Stage = WorkStage;
        asks.clear();
        auto& w = pic.work;
        if (w.stage == Stage::Done) return true;
        if (v.stamp != pic.envStamp || Kern::Count(v.verts) != Kern::Count(pic.wallVert)) { RenewWork(w); pic.counts.viewChanged = 1; return true; }   // every index in the work is the other mesh's
        for (int n = 0; n < a_units; ++n) {
            switch (w.stage) {
            case Stage::Flood:    if (!pass::UnitFlood(pic, v, t, o)) { w.stage = Stage::Generate; w.cursor = 0; } break;
            case Stage::Generate: if (w.cursor < Kern::Count(w.gen)) pass::UnitGenerate(pic, v, t, o); else w.stage = Stage::Merge; break;
            case Stage::Merge:    pass::UnitMerge(pic, o); w.stage = Stage::Place; w.cursor = 0; break;
            case Stage::Place:    if (w.cursor < Kern::Count(w.hits)) pass::UnitPlace(pic, v, t, o); else w.stage = Stage::Select; break;
            case Stage::Select:   pass::UnitSelect(pic, o); w.stage = Stage::Offer; w.cursor = 0; break;
            case Stage::Offer:    if (w.cursor < Kern::Count(pic.pool)) pass::UnitOffer(pic, v, t, o); else w.stage = Stage::Queue; break;
            case Stage::Queue:    pass::UnitQueue(pic, o); w.stage = Stage::Paths; w.cursor = 0; break;
            case Stage::Paths:    if (w.cursor < Kern::Count(w.pathUnits)) pass::UnitPath(pic, v, t, o); else { w.stage = Stage::Asks; w.cursor = 0; } break;
            case Stage::Asks:     pass::UnitAsks(pic, profiles, t, o); (void)Kern::Copy(asks, w.asked); w.stage = Stage::Done; Spent(w); return true;
            case Stage::Done:     return true;
            }
        }
        return false;
    }

    template <PicContract P, Env::EnvListOf<RayAnswer> L, Kernel::MoveTuningContract TU>
    MFO_HD inline void Answer(P& pic, const L& answers, const TU& t) {
        auto& asked = pic.work.asked; auto& late = pic.late;
        for (const RayAnswer& a : answers) {
            const auto mine = [&](const RayAsk& k) { return k.spot == a.spot && k.viewer == a.viewer; };
            const std::size_t now = Kern::FindIf(asked.data(), Kern::Count(asked), mine), old = Kern::FindIf(late.data(), Kern::Count(late), mine);
            const bool inAsked = now != Kern::Count(asked), inLate = old != Kern::Count(late);
            if (!inAsked && !inLate) continue;                       // not a question that is open
            if (a.sees == Iaus::Tri::Unknown) continue;              // not an answer: it stays asked and is carried
            const RayAsk q = inLate ? late[old] : asked[now];
            if (inAsked) Kern::EraseAt(asked, now);
            if (inLate) Kern::EraseAt(late, old);
            PairFact f; f.sees = a.sees; f.spotAt = q.p; f.t = q.t; f.actorAt = q.viewerAt; f.actorTri = q.viewerTri;
            if (K::IsFiniteD(a.t) && a.t >= 0.0 && Finite(a.viewerAt)) { f.t = a.t; f.actorAt = a.viewerAt; f.actorTri = kAnyTri; }
            // a kept shooter's spot: the event counts although the runner's fact may already be too far off to keep
            if (a.sees == Iaus::Tri::No && pic.t - f.t <= static_cast<double>(t.spotKeptAgeSec))
                for (Member& m : pic.party) if (m.fixed && m.commit.key == a.spot && m.commit.act.target == a.viewer && Sighted(m.commit.act)) m.marks |= kMarkSightLost;
            if (Stale(pic, { a.spot, a.viewer }, f, (std::max)(pic.t, f.t), t)) continue;
            const auto [it, fresh] = pic.facts.try_emplace({ a.spot, a.viewer }, f);
            if (!fresh && it->second.t <= f.t) it->second = f;
        }
    }

    template <PicContract P, class PF, Kernel::MoveTuningContract TU, Env::EnvGrowsBy<Assignment> L, class O>
    MFO_HD inline void Phase3(P& pic, const PF& profiles, const TU& t, L& out, const O& o) {
        out.clear();
        const auto& w = pic.work;
        const bool done = w.stage == WorkStage::Done;
        if (!done) pic.counts.unfinished = 1;   // a half made pool would make the result depend on the slicing: everyone who is not committed stays
        auto& plans = o.lists.plans; auto& picked = o.lists.picked; auto& open = o.lists.open;
        if (!Kern::Assign(plans, Kern::Count(pic.party), Plan{}) || !Kern::Assign(picked, Kern::Count(pic.party), static_cast<const Triple*>(nullptr)) || !Kern::Assign(open, Kern::Count(pic.party), std::uint8_t{ 0 })) return;
        const auto poolIndex = [&](SpotKey k) {
            const std::size_t i = Kern::LowerBound(pic.pool.data(), Kern::Count(pic.pool), k, [](const Spot& a, SpotKey b) { return a.key < b; });
            return i != Kern::Count(pic.pool) && pic.pool[i].key == k ? static_cast<std::int32_t>(i) : -1;
        };
        const auto plan = [&](std::size_t i, const Spot* s, const RankedAction* a) {
            const Member& m = pic.party[i];
            Plan& p = plans[i];
            p.set = true; p.p = s ? s->p : m.p; p.portals = s ? s->portals : m.portals; p.key = s ? s->key : KeyOfStay(m.id);
            std::int32_t tri = -1;
            p.lane = a && Sighted(*a) && a->target != m.id && ById(pic.foes, a->target) && ActorAt(pic, a->target, p.to, tri);
        };
        // committed and unmarked members, and everyone with nothing to decide, are fixed first
        for (std::size_t i = 0; i < Kern::Count(pic.party); ++i) {
            const Member& m = pic.party[i];
            if (m.fixed) { if (const auto k = poolIndex(m.commit.key); k >= 0) { plan(i, &pic.pool[static_cast<std::size_t>(k)], &m.commit.act); continue; } }
            if (!m.decides) { if (Finite(m.p)) plan(i, nullptr, nullptr); continue; }
            if (m.nTop == 0 || !Finite(m.p)) { if (Finite(m.p)) plan(i, nullptr, nullptr); continue; }
            open[i] = 1;
        }
        // the table
        auto& table = o.lists.table; table.clear();
        auto& order = o.lists.order; order.clear();   // (nearness, row): which rows a full budget drops
        for (std::uint32_t i = 0; i < Kern::Count(pic.party); ++i) {
            if (!open[i]) continue;
            const Member& m = pic.party[i];
            for (std::uint8_t a = 0; a < m.nTop; ++a) {
                table.push_back(pass::MakeTriple(pic, i, a, -1, nullptr, KindBit(SpotKind::Stay), profiles, t));
                if (spots::HoldOffered(pic, m, m.top[a], t)) table.push_back(pass::MakeTriple(pic, i, a, -1, nullptr, KindBit(SpotKind::Hold), profiles, t));
            }
        }
        const std::size_t stays = Kern::Count(table);
        if (done) for (const auto& p : w.pairs) {
            if (!open[p.member]) continue;
            const Member& m = pic.party[p.member];
            for (std::uint8_t a = 0; a < m.nTop; ++a)
                if (const auto mask = w.Offered(p.spot, p.member, a)) {
                    order.push_back({ QDist(p.path.length), Kern::Count(table) });
                    table.push_back(pass::MakeTriple(pic, p.member, a, p.spot, &p, mask, profiles, t));
                }
        }
        if (Kern::Count(order) > static_cast<std::size_t>(B.triples)) {   // nearest first
            Kern::Sort(order.data(), Kern::Count(order), [](const RowOrder& a, const RowOrder& b) { return a < b; });
            pic.counts.triplesDropped = static_cast<std::uint32_t>(Kern::Count(order) - static_cast<std::size_t>(B.triples));
            for (std::size_t k = static_cast<std::size_t>(B.triples); k < Kern::Count(order); ++k) table[order[k].second].dead = true;
        }
        pic.counts.triples = static_cast<std::uint32_t>(Kern::Count(table) - stays);
        const auto rescore = [&](bool first) {
            for (Triple& x : table) {
                if (x.dead || !open[x.member]) continue;
                const Spot* s = x.spot >= 0 ? &pic.pool[static_cast<std::size_t>(x.spot)] : nullptr;
                if (s && Taken(*s, x.member, plans)) { x.dead = true; continue; }
                const SpotFacts before = x.f;
                FillMarks(x.f, pic, x.member, pic.party[x.member].top[x.action], s, x.pair, plans);
                if (!first && x.f == before) continue;   // the marks did not touch it
                x.score = ScoreTriple(pic, x, profiles, t); x.q = Quant(x.score);
            }
        };
        rescore(true);
        for (;;) {
            // the bar: a new spot must beat where he is going (or where he stands) by spotPreempt
            auto& stay = o.lists.stay; auto& inc = o.lists.inc;
            if (!Kern::Assign(stay, Kern::Count(pic.party), 0.0f) || !Kern::Assign(inc, Kern::Count(pic.party), -1.0f)) return;
            for (const Triple& x : table) {
                if (x.dead || !open[x.member]) continue;
                if (x.spot < 0) stay[x.member] = (std::max)(stay[x.member], x.score);
                else if (x.incumbent) inc[x.member] = (std::max)(inc[x.member], x.score);
            }
            const Triple* best = nullptr;
            for (const Triple& x : table) {
                if (x.dead || !open[x.member]) continue;
                if (x.kinds == KindBit(SpotKind::Hold) && inc[x.member] >= 0.0f) continue;   // his committed place never loses to the hold's own factors, which it has none of (review R2-1)
                if (x.spot >= 0 && !x.incumbent) {
                    const float bar = inc[x.member] >= 0.0f ? inc[x.member] : stay[x.member];
                    if (!(x.score > 0.0f) || x.q <= Quant(bar * (1.0f + t.spotPreempt))) continue;
                }
                if (!best || Before(pic, x, *best)) best = &x;
            }
            if (!best) break;
            picked[best->member] = best;
            open[best->member] = 0;
            plan(best->member, best->spot >= 0 ? &pic.pool[static_cast<std::size_t>(best->spot)] : nullptr, &pic.party[best->member].top[best->action]);
            rescore(false);
        }
        for (std::size_t i = 0; i < Kern::Count(pic.party); ++i) {
            const Member& m = pic.party[i];
            if (!m.decides) continue;
            Assignment a; a.who = m.id; a.p = m.p; a.tri = m.tri; a.key = KeyOfStay(m.id); a.kinds = KindBit(SpotKind::Stay);
            const auto spotOf = [&](std::int32_t k) { const Spot& s = pic.pool[static_cast<std::size_t>(k)]; a.spot = k; a.key = s.key; a.p = s.p; a.tri = s.tri; };
            if (m.fixed) {
                if (const auto k = poolIndex(m.commit.key); k >= 0) spotOf(k);
                a.act = m.commit.act; a.kinds = m.commit.kinds; a.kept = true;
            } else if (const Triple* x = picked[i]) {
                a.act = m.top[x->action]; a.score = x->score;
                if (x->spot >= 0) { spotOf(x->spot); a.kinds = x->kinds; a.kept = x->incumbent; }
                else if (x->kinds == KindBit(SpotKind::Hold)) { a.kinds = x->kinds; a.kept = spots::HoldPoint(m, a.p, a.tri); }
            }
            a.action = a.act.family; a.form = a.act.form; a.target = a.act.target;
            out.push_back(a);
        }
    }

    template <PicContract P, Env::EnvListOf<Assignment> L>
    MFO_HD inline void Adopt(P& pic, const L& as) {
        for (const Assignment& a : as) {
            Member* m = ById(pic.party, a.who);
            if (!m) continue;
            if (a.spot < 0) m->commit = Commit{};
            else if (!m->fixed) {
                const double at = a.kept ? m->commit.at : pic.t;
                m->commit = Commit{ true, a.key, a.p, a.tri, a.kinds, a.act, m->top[0], at };
            }
            m->seen = 0;
        }
    }

    // The order of one assignment (iaus/MoveOrder.h).
    template <PicContract P, Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline MoveOrder OrderOf(const P& pic, const Member& m, const Assignment& a, const TU& t) {
        MoveOrder o;
        if (!pic.caps.strict || !m.decides) return o;
        const OrderRow& r = OrderRowOf(a.kinds & spots::AllowedKinds(pic.caps, t) & m.kinds);
        o.mode = r.mode;
        if (o.mode == MoveMode::Free) return o;
        o.p = a.p; o.tri = a.tri; o.target = a.act.target; if (r.leashFree) o.flags |= kOrderLeashFree;
        o.leashR = r.pin ? t.orderLeashPin : t.orderLeash; o.arriveR = K::Min(t.orderArrive, o.leashR);
        if (Env::Vec3 p; a.spot < 0) if (std::int32_t tri = -1; spots::HoldPoint(m, p, tri)) { o.p = p; o.tri = tri; o.leashR = m.order.leashR; o.arriveR = m.order.arriveR; }   // the point he holds already, at its own radii
        return o;
    }
    template <PicContract P, Env::EnvListOf<Assignment> L, Kernel::MoveTuningContract TU>
    MFO_HD inline void Orders(P& pic, const L& as, const TU& t) {
        for (Member& m : pic.party) {
            MoveOrder o;
            for (const Assignment& a : as) if (a.who == m.id) o = pass::OrderOf(pic, m, a, t);
            o.gen = m.order.gen + (o.Same(m.order) ? 0u : 1u);
            m.order = o;
        }
    }
}

// ── the kernel's side ──────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
namespace MFO::Iaus::MovePass::pass {

    // The profiles by class id: 256 rows, so every id has one (the caller fills a class nobody has with the default's).
    struct ProfilesK {
        Kern::KSpan<const Kernel::ScoreProfile> rows;
        [[nodiscard]] MFO_HD bool Whole() const { return rows.size() == 256; }
        [[nodiscard]] MFO_HD Kernel::ScoreProfile operator()(std::uint8_t a_id) const { return rows[a_id]; }
    };

    // Everything is asked through a Try* entry, each answer checked: a false stays in lists.refused, and the entry that runs returns it.
    struct KernelSide {
        SpotScrK& e; ListsK& lists; int* checks = nullptr;   // checks: how many geometry checks the call may still make (TryPhase1), null = any number
        MFO_HD void Ask(bool a_ok) const { if (!a_ok) lists.refused = true; }
        template <Env::EnvContract V> [[nodiscard]] MFO_HD std::int32_t TriAt(const V& v, const Env::Vec3& p) const { return Env::q::TriAt(v, p); }
        template <Env::EnvContract V> [[nodiscard]] MFO_HD float HeightAt(const V& v, std::int32_t tri, float x, float y) const { return Env::q::HeightAt(v, tri, x, y); }
        template <Env::EnvContract V> [[nodiscard]] MFO_HD std::int32_t NearestTri(const V& v, const Env::Vec3& p, float a_max, Env::Vec3& a_on) const { return Env::q::NearestTri(v, p, a_max, a_on); }
        // The route, its corners in lists.route, its triangles in Corridor().
        template <Env::EnvContract V> [[nodiscard]] MFO_HD bool FindPath(const V& v, const Env::Vec3& a_from, const Env::Vec3& a_to, std::int32_t a_fromTri, std::int32_t a_toTri, const Env::Walker& a_who, const Kern::SpanVec<float>& a_avoid) const {
            bool found = false;
            Ask(Env::path::TryFindPath(v, Env::PathQueryK{ a_from, a_to, a_fromTri, a_toTri, a_who, Kern::KSpan<const float>(a_avoid.items, a_avoid.count) }, e.env, lists.route, found, Env::kPathTuning));
            return found;
        }
        [[nodiscard]] MFO_HD const Kern::SpanVec<Env::CorridorStep>& Corridor() const { return e.env.corridor; }
        template <Env::EnvContract V, Kernel::MoveTuningContract TU> [[nodiscard]] MFO_HD bool GeomSees(const V& v, const Env::Vec3& a, const Env::Vec3& b, const TU& t, const Env::SightTuning& a_sight) const {
            bool sees = false; Ask(spots::TryGeomSees(v, a, b, t, e, a_sight, sees)); return sees;
        }
        // A Generate unit cut between two checks: up to geomPerGen of them, each a walk of kExitTris triangles, are 60 ms on one lane. What it had tested and kept is
        // in the picture, the ranked list is worked out again: the same hits in the same order.
        [[nodiscard]] MFO_HD std::size_t Resume(PartyPictureK& pic, int& a_kept, int& a_tested) const {
            WorkK& w = pic.work; a_kept = w.genKept; a_tested = w.genTested; w.genKept = w.genTested = 0; return static_cast<std::size_t>(a_tested);
        }
        [[nodiscard]] MFO_HD bool Pause(PartyPictureK& pic, int a_kept, int a_tested) const {
            if (!checks || (*checks)-- > 0) return false;
            pic.work.genKept = a_kept; pic.work.genTested = a_tested; --pic.work.cursor; return true;
        }
        template <spots::GenContract G> [[nodiscard]] MFO_HD bool Check(CheckId a_id, const G& g, const Cand& c) const { bool ok = false; Ask(spots::TryCheck(a_id, g, c, e, ok)); return ok; }
        template <Env::EnvContract V, Kernel::MoveTuningContract TU> MFO_HD void Points(const PartyPictureK& pic, const V& v, std::int32_t tri, const TU& t, Kern::SpanVec<Cand>& a_out) const { Ask(spots::TryPoints(v, tri, t, a_out, pic.mesh)); }
        // The host's caches, worked out fresh.
        template <Env::EnvContract V> MFO_HD void NewMesh(PartyPictureK& pic, const V& v, bool) const { pic.mesh = &v; pic.wallVert = v.wallVert; }
        template <Env::EnvContract V, Kernel::MoveTuningContract TU> MFO_HD void WalkOf(PartyPictureK& pic, const V& v, WalkedK& a_out, FormID who, const Env::Vec3& p, std::int32_t tri, const Env::Walker& w, const TU& t) const {
            a_out.who = who; a_out.f.who = who; a_out.f.bound = 0.0f; a_out.f.cut = false;
            Ask(spots::TryFlood(v, p, tri, w, t.spotRadius, B.gatherTris, a_out.f, pic.mesh, e));
        }
        template <Env::EnvContract V, Kernel::MoveTuningContract TU> [[nodiscard]] MFO_HD std::uint8_t OwnExits(PartyPictureK& pic, const V& v, const Member& m, const TU& t) const { return SpotExits(pic, v, KeyOfStay(m.id), m.tri, m.p, m.who, t); }
        template <Env::EnvContract V, Kernel::MoveTuningContract TU> [[nodiscard]] MFO_HD std::uint8_t SpotExits(PartyPictureK& pic, const V& v, SpotKey, std::int32_t tri, const Env::Vec3& p, const Env::Walker& w, const TU& t) const {
            std::uint8_t open = 0; Ask(spots::TryOpenOctants(v, tri, p, w, t, pic.mesh, e, open));
            return spots::ExitsOf(open, p, pic.foes, t);
        }
        // One member's candidate points: empty when they are not worked out yet. The gen units are member-major, so one buffer serves everybody.
        [[nodiscard]] MFO_HD Kern::SpanVec<Cand>& PointsOf(PartyPictureK& pic, std::uint32_t a_member) const {
            WorkK& w = pic.work;
            if (w.pointsOf != static_cast<std::int32_t>(a_member)) { w.points.clear(); w.pointsOf = static_cast<std::int32_t>(a_member); }
            return w.points;
        }
    };

    // Everything one job's pass needs, cut from one block: the picture, both scratches, the asks and the assignments.
    struct JobK { PartyPictureK pic; SpotScrK e; ListsK lists; Kern::SpanVec<RayAsk> asks; Kern::SpanVec<Assignment> as; };
    // false = the block is too small: some list has no storage, nothing may run on it (MFO-B1027). With no block (Kern::Carver{}) a_c.used is the size to ask for.
    [[nodiscard]] MFO_HD inline bool TryCarveJob(Kern::Carver& a_c, const MoveCaps& a_caps, JobK& a_job) {
        a_job.pic = CarvePicture(a_c, a_caps); a_job.e = CarveSpotScr(a_c, a_caps); a_job.lists = CarveLists(a_c, a_caps);
        a_job.asks = a_c.Take<RayAsk>(a_caps.asked); a_job.as = a_c.Take<Assignment>(a_caps.party);
        return !a_c.overflow;
    }

    [[nodiscard]] MFO_HD inline bool Sound(const PartyPictureK& pic, const ListsK& a_l) { return !a_l.Overflowed() && !pic.Overflowed(); }

    [[nodiscard]] MFO_HD inline bool TryFile(PartyPictureK& pic) { pass::File(pic); return !pic.Overflowed(); }
    template <Env::EnvContract V, Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline bool TryFreeze(PartyPictureK& pic, const V& v, const TU& t, SpotScrK& a_e, ListsK& a_l) {
        a_l.DropFlags();
        if (Kern::Count(v.cen) != Kern::Count(v.tris) || Kern::Count(v.wallVert) != Kern::Count(v.verts)) return false;   // KernelFactsOf (iaus/Spots.h) did not fill the view
        pass::Freeze(pic, v, t, KernelSide{ a_e, a_l });
        return Sound(pic, a_l);
    }
    // At most a_units units and a_checks (> 0) geometry checks of Generate's: a unit that has more goes on in the next call.
    // a_done: the asks are in a_asks (the host's Phase1 said true). A device launch is as long as its units: the caller sets them.
    template <Env::EnvContract V, Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline bool TryPhase1(PartyPictureK& pic, const V& v, const ProfilesK& a_profiles, const TU& t, Kern::SpanVec<RayAsk>& a_asks, int a_units, SpotScrK& a_e, ListsK& a_l, bool& a_done, int a_checks = 0x7fffffff) {
        a_l.DropFlags(); a_asks.Reset(); a_done = false;
        if (!a_profiles.Whole()) return false;
        for (int i = 0; i < a_units && !a_done && a_checks > 0; ++i) {
            a_done = pass::Phase1Units(pic, v, a_profiles, t, a_asks, 1, KernelSide{ a_e, a_l, &a_checks });
            if (!Sound(pic, a_l) || a_asks.overflow) return false;
        }
        return true;
    }
    template <Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline bool TryAnswer(PartyPictureK& pic, Kern::KSpan<const RayAnswer> a_answers, const TU& t) { pass::Answer(pic, a_answers, t); return !pic.Overflowed(); }
    template <Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline bool TryPhase3(PartyPictureK& pic, const ProfilesK& a_profiles, const TU& t, Kern::SpanVec<Assignment>& a_out, SpotScrK& a_e, ListsK& a_l) {
        a_l.DropFlags(); a_out.Reset();
        if (!a_profiles.Whole()) return false;
        pass::Phase3(pic, a_profiles, t, a_out, KernelSide{ a_e, a_l });
        return Sound(pic, a_l) && !a_out.overflow;
    }
    [[nodiscard]] MFO_HD inline bool TryAdopt(PartyPictureK& pic, Kern::KSpan<const Assignment> a_as) { pass::Adopt(pic, a_as); return !pic.Overflowed(); }
    template <Kernel::MoveTuningContract TU>
    [[nodiscard]] MFO_HD inline bool TryOrders(PartyPictureK& pic, Kern::KSpan<const Assignment> a_as, const TU& t) { pass::Orders(pic, a_as, t); return !pic.Overflowed(); }

}
