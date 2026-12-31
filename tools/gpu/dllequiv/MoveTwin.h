#pragma once
// tools/gpu/dllequiv/MoveTwin.h -- THE MOVEMENT PASS'S TWO PICTURES SIDE BY SIDE (GPU slice G5c). Host-only but for the digest.
//   Write(sink, x)   one serializer over PartyPicture and PartyPictureK (and every row in them), word by word, padding never read. The caches of exact inputs
//                    are not state and are left out (gpu-g5-plan.md 3); wallVert and mesh are the view's.
//                    Sinks: Words (compare two and name the first section that differs), Digest (the device's answer: 64 bits a section).
//   Load(k, pic)     the host picture into a carved PartyPictureK. false = a list refused (kernel/KMoveTypes.h CapsFor).
//   Room             one job's block, carved by TryCarveJob; EachList names its lists (the fill table), Scrub overwrites the ones a call works in.
// Used by tools/iaus_sim/ShadowPass.h, MoveProbe.inc (probe 5c) and tools/gpu/movecheck.
// TO ADD a member to a row of the pass: its line in Write. A list: Write, Load, EachList.
// Write alone builds in a tree older than G5c too (the fuzz's base side hashes its host pictures with it); the rest needs kernel/KMovePass.h.
#if __has_include("iaus/kernel/KMovePass.h")
#define MOVETWIN_PASS 1
#include "iaus/kernel/KMovePass.h"
#else
#include "iaus/kernel/KMoveTypes.h"
#endif

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace MoveTwin {
    using namespace MFO;
    using namespace MFO::Iaus;
    namespace MV = MFO::Iaus::Move;
    namespace TR = MFO::Iaus::Trust;
#if defined(MOVETWIN_PASS)
    namespace pass = MFO::Iaus::MovePass::pass;
#endif

    inline constexpr int kSectionCount = 29;   // kSections names them
    // One hash a section (a table writes its own twice: they run on).
    struct Digest {
        std::uint64_t h[kSectionCount]; int no = 0;
        MFO_HD Digest() { for (std::uint64_t& x : h) x = 0xcbf29ce484222325ull; }
        MFO_HD void At(int n) { no = n; }
        MFO_HD void Word(std::uint32_t w) { std::uint64_t& x = h[no]; x = (x ^ w) * 0x100000001b3ull; x ^= x >> 31; }
    };

    // ── words ──
    template <class S, class T>
        requires std::is_arithmetic_v<T> || std::is_enum_v<T>
    MFO_HD inline void W(S& s, T x) {
        if constexpr (std::is_same_v<T, float>) s.Word(K::Bits(x));
        else if constexpr (std::is_same_v<T, double>) { const std::uint64_t b = K::BitsD(x); s.Word(static_cast<std::uint32_t>(b)); s.Word(static_cast<std::uint32_t>(b >> 32)); }
        else if constexpr (sizeof(T) == 8) { const std::uint64_t b = static_cast<std::uint64_t>(x); s.Word(static_cast<std::uint32_t>(b)); s.Word(static_cast<std::uint32_t>(b >> 32)); }
        else s.Word(static_cast<std::uint32_t>(x));
    }
    // a family's kCount is 0xFE: its number is not the same in two trees (K1)
    template <class S> MFO_HD inline void W(S& s, Family f) { s.Word(f == Family::kCount ? 0xFEu : static_cast<std::uint32_t>(f)); }
    template <class S, class A, class... R> MFO_HD inline void Ws(S& s, const A& a, const R&... r) { W(s, a); (W(s, r), ...); }
    template <class S> MFO_HD inline void W(S& s, const Env::Vec3& p) { Ws(s, p.x, p.y, p.z); }
    template <class S, class T, std::size_t N> MFO_HD inline void W(S& s, const std::array<T, N>& a) { for (const T& x : a) W(s, x); }
    template <class S> MFO_HD inline void W(S& s, const RankedAction& a) { Ws(s, a.family, a.scrollOf, a.form, a.target, a.score, a.reach, a.melee, a.sight, a.moveOnly); }
    template <class S> MFO_HD inline void W(S& s, const Env::Walker& w) { Ws(s, w.radius, w.opensDoors, w.unlocks, w.large, w.drops, w.maxDrop); }
    template <class S, class T> requires std::is_same_v<T, Env::SightTuning> MFO_HD inline void W(S& s, const T& t) { Ws(s, t.gapU, t.gapExteriorU, t.wallH, t.wallBelow, t.stepH, t.probeU, t.cliffMaxH, t.terrain, t.walls); if constexpr (requires { t.solids; }) if (t.solids) W(s, 7); }   // the base tree of RC-S3 has no such switch: off adds no word
    template <class S> MFO_HD inline void W(S& s, const MV::RoadCaps& c) { Ws(s, c.point, c.hold, c.pin, c.facing, c.gait, c.strict, c.kite, c.disengage); }
    template <class S> MFO_HD inline void W(S& s, const MV::Spot& p) { Ws(s, p.key, p.p, p.tri, p.kinds, p.portals, p.exits); }
    template <class S> MFO_HD inline void W(S& s, const MV::PairFact& f) { Ws(s, f.sees, f.t, f.actorTri, f.actorAt, f.spotAt); }
    template <class S> MFO_HD inline void W(S& s, const MV::PathFact& f) { Ws(s, f.reachable, f.length, f.climb, f.drop, f.from, f.at, f.nAt, f.portals, f.nPortals, f.via, f.nVia, f.narrow); }
    template <class S> MFO_HD inline void W(S& s, const MV::PathKey& k) { Ws(s, k.who, k.fromTri, k.to, k.toTri, k.actor); }
    template <class S> MFO_HD inline void W(S& s, const MV::RayAsk& a) { Ws(s, a.spot, a.p, a.viewer, a.t, a.viewerAt, a.viewerTri); }
    template <class S> MFO_HD inline void W(S& s, const MV::MoveOrder& o) { Ws(s, o.mode, o.p, o.tri, o.leashR, o.arriveR, o.flags & 0x7FFFFFFFu, o.target, o.gen); }   // K1: without kOrderLeashFree, which a base tree does not set (SidestepProbe.inc checks it)
    template <class S> MFO_HD inline void W(S& s, const MV::Commit& c) { Ws(s, c.on, c.key, c.p, c.tri, c.kinds, c.act, c.held, c.at); }
    template <class S> MFO_HD inline void W(S& s, const MV::Member& m) {
        Ws(s, m.id, m.p, m.tri, m.ageSec, m.decides, m.top, m.nTop, m.classId, m.kinds, m.who, m.speed, m.anchor, m.leash, m.anchorVel, m.anchorMoves, m.wantsDark, m.sneakSkill, m.invisible);
        Ws(s, m.commit, m.order, m.marks, m.seen, m.threats, m.portals, m.exits, m.fixed);
    }
    template <class S> MFO_HD inline void W(S& s, const MV::Foe& f) { Ws(s, f.id, f.p, f.tri, f.ageSec, f.target, f.faceX, f.faceY, f.skill, f.reach, f.speed, f.ranged); }
    template <class S> MFO_HD inline void W(S& s, const MV::Area& a) { Ws(s, a.p, a.r); }
    template <class S> MFO_HD inline void W(S& s, const MV::LightAt& l) { Ws(s, l.key, l.level); }
    template <class S> MFO_HD inline void W(S& s, const Light::Sample& l) { Ws(s, l.p, l.level, l.t, l.source); }
    template <class S> MFO_HD inline void W(S& s, const TR::Mark& m) { Ws(s, m.region, m.sign, m.who, m.t, m.at, m.dx, m.dy, m.a, m.b, m.leg); }
    template <class S> MFO_HD inline void W(S& s, const TR::Refusal& r) { Ws(s, r.who, r.spot, r.t); }
    template <class S> MFO_HD inline void W(S& s, const TR::Trail& r) { Ws(s, r.p, r.t); }
    template <class S> MFO_HD inline void W(S& s, const MV::SpotHit& h) { Ws(s, h.s, h.rank); }
    template <class S> MFO_HD inline void W(S& s, const MV::SpotOffer& o) { Ws(s, o.spot, o.member, o.action, o.kinds); }
    template <class S> MFO_HD inline void W(S& s, const MV::GenUnit& g) { Ws(s, g.member, g.action, g.kind); }
    template <class S> MFO_HD inline void W(S& s, const MV::PathUnit& u) { Ws(s, u.member, u.spot, u.actor, u.near); }
    template <class S> MFO_HD inline void W(S& s, const MV::PathPair& p) { Ws(s, p.member, p.spot, p.path, p.exposedSec); }
    template <class S> MFO_HD inline void W(S& s, const MV::Assignment& a) { Ws(s, a.who, a.spot, a.key, a.p, a.tri, a.kinds, a.action, a.form, a.target, a.score, a.kept, a.act); }
    template <class S> MFO_HD inline void W(S& s, const MV::MoveCounts& c) { Ws(s, c.spotsDropped, c.pathsSkipped, c.asksShort, c.asksCarried, c.triplesDropped, c.generated, c.paths, c.triples, c.unfinished, c.floodsShort, c.viewChanged, c.lateDropped); }
    template <class S> MFO_HD inline void W(S& s, const TR::Rules& r) {
        Ws(s, r.regionU, r.regionZ, r.repeat, r.repeatSec, r.eventSec, r.aheadU, r.clearU, r.clearAheadU, r.clearCos, r.routeU, r.levelU, r.trailU, r.trailSec, r.trailStepU, r.lengthFloorU, r.refusedSec, r.doubtMult, r.distrustMult, r.marks, r.trail, r.refused);
    }
    template <class S> MFO_HD inline void W(S& s, const Light::DetectGmst& g) {
        static_assert(sizeof(Light::DetectGmst) % 4 == 0 && alignof(Light::DetectGmst) == 4 && std::is_trivially_copyable_v<Light::DetectGmst>);   // floats only: no padding
        const float* f = &g.base; for (std::size_t i = 0; i < sizeof(g) / 4; ++i) W(s, f[i]);
    }
    template <class S, class K, class V> MFO_HD inline void WRow(S& s, const Kern::KPair<K, V>& e) { Ws(s, e.first, e.second); }
    template <class S> MFO_HD inline void W(S& s, const MV::PairKey& k) { Ws(s, k.first, k.second); }

    // A section: its number names it (kSections). A list writes its rows, then how many there were.
    template <class S, class L> MFO_HD inline void List(S& s, int a_no, const L& l) { s.At(a_no); std::uint32_t n = 0; for (const auto& x : l) { W(s, x); ++n; } s.Word(n); }
    template <class S, class M> MFO_HD inline void Map(S& s, int a_no, const M& m) { s.At(a_no); std::uint32_t n = 0; for (const auto& e : m) { W(s, e.first); W(s, e.second); ++n; } s.Word(n); }
    template <class S, class M> MFO_HD inline void Map2(S& s, int a_no, const M& m) { s.At(a_no); std::uint32_t n = 0; for (const auto& e : m) { Ws(s, e.first.first, e.first.second, e.second); ++n; } s.Word(n); }
    template <class S, class L> MFO_HD inline void Walks(S& s, int a_no, const L& l) {
        s.At(a_no); std::uint32_t n = 0;
        for (const auto& w : l) { const auto& f = w.Get(); Ws(s, w.who, f.bound, f.cut); std::uint32_t k = 0; for (const MV::FloodRow& r : f.d) { Ws(s, r.first, r.second); ++k; } s.Word(k); ++n; }
        s.Word(n);
    }
    template <class S, class T> MFO_HD inline void Table(S& s, int a_no, const T& t) { s.At(a_no); W(s, t.rules); W(s, t.gen); List(s, a_no, t.marks); List(s, a_no, t.refused); List(s, a_no, t.trail); }

    inline constexpr const char* kSections[] = { "envStamp/t/trustGen/window", "party", "foes", "areas", "light", "lightField", "exterior/detect/caps/sight", "trust", "trustNow", "avoid", "facts", "paths",
        "carried", "late", "pool", "counts", "work.stage/cursor", "work.memberFlood", "work.foeFlood", "work.hits", "work.offers", "work.gen", "work.pathUnits", "work.pairs", "work.reach", "work.narrow", "work.asked", "asks", "assignments" };
    static_assert(sizeof(kSections) / sizeof(kSections[0]) == kSectionCount);
    template <class S, class P>
    MFO_HD inline void Write(S& s, const P& p) {
        s.At(0); Ws(s, p.envStamp, p.t, p.trustGen, p.window);
        List(s, 1, p.party); List(s, 2, p.foes); List(s, 3, p.areas); List(s, 4, p.light); List(s, 5, p.lightField.samples);
        s.At(6); Ws(s, p.exterior, p.detect, p.caps, p.sight);
        Table(s, 7, p.trust); Table(s, 8, p.trustNow); List(s, 9, p.avoid); Map(s, 10, p.facts); Map(s, 11, p.paths); List(s, 12, p.carried); List(s, 13, p.late); List(s, 14, p.pool);
        s.At(15); W(s, p.counts);
        const auto& w = p.work; s.At(16); W(s, w.stage); W(s, static_cast<std::uint64_t>(w.cursor));
        Walks(s, 17, w.memberFlood); Walks(s, 18, w.foeFlood); List(s, 19, w.hits); List(s, 20, w.offers); List(s, 21, w.gen); List(s, 22, w.pathUnits); List(s, 23, w.pairs);
        Map2(s, 24, w.reach); Map2(s, 25, w.narrow); List(s, 26, w.asked);
    }

#if defined(MOVETWIN_PASS)
    // The lists of a carved job, by name. fn(name, list, true when a query sizes it to its capacity: it is always full)
    template <class F>
    inline void EachList(pass::JobK& j, F fn) {
        MV::PartyPictureK& p = j.pic; MV::WorkK& w = p.work; pass::ListsK& l = j.lists; MV::SpotScrK& e = j.e;
        fn("paths", p.paths.rows, false); fn("facts", p.facts.rows, false); fn("pool", p.pool, false); fn("carried", p.carried, false); fn("late", p.late, false);
        fn("party", p.party, false); fn("foes", p.foes, false); fn("areas", p.areas, false); fn("light", p.light, false); fn("lightField", p.lightField.samples, false); fn("avoid", p.avoid, true);
        fn("trust.marks", p.trust.marks, false); fn("trust.refused", p.trust.refused, false); fn("trust.trail", p.trust.trail, false);
        fn("trustNow.marks", p.trustNow.marks, false); fn("trustNow.refused", p.trustNow.refused, false); fn("trustNow.trail", p.trustNow.trail, false);
        fn("work.memberFlood", w.memberFlood, false); fn("work.foeFlood", w.foeFlood, false);
        for (int i = 0; i < w.memberFlood.cap; ++i) fn("flood rows", w.memberFlood.items[i].f.d, false);
        for (int i = 0; i < w.foeFlood.cap; ++i) fn("flood rows", w.foeFlood.items[i].f.d, false);
        fn("work.gen", w.gen, false); fn("work.hits", w.hits, false); fn("work.points", w.points, false); fn("work.offers", w.offers, false); fn("work.pathUnits", w.pathUnits, false); fn("work.pairs", w.pairs, false);
        fn("work.reach", w.reach.rows, false); fn("work.narrow", w.narrow.rows, false); fn("work.asked", w.asked, false);
        fn("lists.price", l.price.rows, false); fn("lists.nearFoes", l.nearFoes, false); fn("lists.foeNear", l.foeNear, false); fn("lists.found", l.found, false); fn("lists.all", l.all.rows, false); fn("lists.fresh", l.fresh, false);
        fn("lists.sight", l.sight.rows, false); fn("lists.walks", l.walks, false); fn("lists.queue", l.queue, false); fn("lists.want", l.want, false); fn("lists.part", l.part, false); fn("lists.ranks", l.ranks, false);
        fn("lists.mine", l.mine, false); fn("lists.asked", l.asked.rows, false); fn("lists.stays", l.stays.rows, false); fn("lists.table", l.table, false); fn("lists.order", l.order, false); fn("lists.route", l.route.pts, false);
        fn("lists.plans", l.plans, false); fn("lists.picked", l.picked, false); fn("lists.open", l.open, false); fn("lists.stay", l.stay, false); fn("lists.inc", l.inc, false);
        fn("scr.heap", e.heap, false); fn("scr.best", e.best, true); fn("scr.touched", e.touched, false); fn("scr.oct", e.oct.d, false); fn("scr.exit", e.exit.d, false); fn("scr.here", e.here, false);
        fn("route.heap", e.env.heap, false); fn("route.corridor", e.env.corridor, false); fn("route.portals", e.env.portals, false); fn("ray.cross", e.env.cross, false);
        fn("asks", j.asks, false); fn("assignments", j.as, false);
    }
    // What a call worked in, overwritten: nothing of it may be read by a later call (G6 gives one lane's lists to another slot's picture).
    inline void Scrub(pass::JobK& j) {
        EachList(j, [](const char* n, auto& l, bool) { if (std::strncmp(n, "lists.", 6) == 0 && l.cap > 0) std::memset(static_cast<void*>(l.items), 0x5A, static_cast<std::size_t>(l.cap) * sizeof(l.items[0])); });
        j.lists.refused = true;   // and as if it had refused: an entry drops the flags it finds
    }
#endif
}

#if !defined(__HIPCC__) || !defined(__HIP_DEVICE_COMPILE__)
#include <string>
#include <vector>
namespace MoveTwin {
    struct Words {
        std::vector<std::uint32_t> w; std::vector<std::pair<int, std::size_t>> at;
        void At(int n) { at.push_back({ n, w.size() }); }
        void Word(std::uint32_t x) { w.push_back(x); }
        void Clear() { w.clear(); at.clear(); }
        // Which section differs first. Empty = the same.
        [[nodiscard]] std::string Off(const Words& o) const {
            if (w == o.w && at == o.at) return {};
            std::size_t i = 0; while (i < w.size() && i < o.w.size() && w[i] == o.w[i]) ++i;
            std::size_t k = 0; while (k + 1 < at.size() && at[k + 1].second <= i) ++k;
            return std::string(at.empty() ? "?" : kSections[static_cast<std::size_t>(at[k].first)]) + ", word " + std::to_string(at.empty() ? i : i - at[k].second) + ": " + (i < w.size() ? std::to_string(w[i]) : "end") + " against " + (i < o.w.size() ? std::to_string(o.w[i]) : "end");
        }
    };

#if defined(MOVETWIN_PASS)
    // One job's block. Fit carves it anew at the caps (the memory is what the last job left: nothing may read it).
    struct Room {
        std::vector<unsigned char> mem; pass::JobK j; std::size_t used = 0;
        [[nodiscard]] bool Fit(const MV::MoveCaps& caps) {
            j = pass::JobK{}; Kern::Carver need{}; (void)pass::TryCarveJob(need, caps, j); used = need.used;
            if (mem.size() < used + 16) mem.assign(used + used / 4 + 16, static_cast<unsigned char>(0xC5));
            const std::size_t off = (16 - reinterpret_cast<std::uintptr_t>(mem.data()) % 16) % 16;
            Kern::Carver c{ mem.data() + off, used }; j = pass::JobK{};
            return pass::TryCarveJob(c, caps, j) && c.used == used;
        }
    };

    template <class K, class V, class M> inline void LoadMap(Kern::KMap<K, V>& to, const M& from) { to.clear(); for (const auto& e : from) to.rows.push_back(Kern::KPair<K, V>{ K{ e.first.first, e.first.second }, e.second }); }
    template <class T, class L> inline void LoadList(Kern::SpanVec<T>& to, const L& from) { to.clear(); for (const auto& x : from) to.push_back(x); }
    template <class T> inline void LoadTable(TR::TableK& to, const T& from) { to.rules = from.rules; to.gen = from.gen; LoadList(to.marks, from.marks); LoadList(to.refused, from.refused); LoadList(to.trail, from.trail); }
    template <class L> inline void LoadWalks(Kern::SpanVec<MV::WalkedK>& to, const L& from) {
        if (!MV::SetWalks(to, from.size())) return;
        for (std::size_t i = 0; i < from.size(); ++i) { const auto& f = from[i].Get(); MV::WalkedK& t = to[i]; t.who = from[i].who; t.f.who = f.who; t.f.bound = f.bound; t.f.cut = f.cut; LoadList(t.f.d, f.d); }
    }
    // a_v: the picture's own view (its mesh stays null when the host picture has none yet). The candidate points are worked out again by whoever asks.
    template <class P>
    [[nodiscard]] inline bool Load(MV::PartyPictureK& k, const P& p, const Env::ViewK* a_v) {
        k.envStamp = p.envStamp; k.t = p.t; k.trustGen = p.trustGen; k.window = p.window; k.exterior = p.exterior; k.detect = p.detect; k.caps = p.caps; k.sight = p.sight; k.counts = p.counts;
        LoadList(k.party, p.party); LoadList(k.foes, p.foes); LoadList(k.areas, p.areas); LoadList(k.light, p.light); LoadList(k.lightField.samples, p.lightField.samples);
        LoadTable(k.trust, p.trust); LoadTable(k.trustNow, p.trustNow); LoadList(k.avoid, p.avoid); LoadMap(k.facts, p.facts);
        k.paths.clear(); for (const auto& e : p.paths) k.paths.rows.push_back({ e.first, e.second });
        LoadList(k.carried, p.carried); LoadList(k.late, p.late); LoadList(k.pool, p.pool);
        k.wallVert = Kern::KSpan<const std::uint8_t>(p.wallVert.data(), static_cast<int>(p.wallVert.size())); k.mesh = p.mesh ? a_v : nullptr;
        MV::WorkK& w = k.work; MV::RenewWork(w); w.stage = p.work.stage; w.cursor = p.work.cursor;
        LoadWalks(w.memberFlood, p.work.memberFlood); LoadWalks(w.foeFlood, p.work.foeFlood); LoadList(w.hits, p.work.hits); LoadList(w.offers, p.work.offers); LoadList(w.gen, p.work.gen);
        LoadList(w.pathUnits, p.work.pathUnits); LoadList(w.pairs, p.work.pairs); LoadMap(w.reach, p.work.reach); LoadMap(w.narrow, p.work.narrow); LoadList(w.asked, p.work.asked);
        return !k.Overflowed();
    }
    template <class P>
    [[nodiscard]] inline MV::MoveShape ShapeOf(const P& p, const Env::ViewK& v) {
        return { static_cast<int>(p.party.size()), static_cast<int>(p.foes.size()), Kern::Len(v.tris), static_cast<int>(p.areas.size()), static_cast<int>(p.light.size()), v.crossCap, 0 };
    }
#endif
}
#endif
