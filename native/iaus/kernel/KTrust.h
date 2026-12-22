#pragma once
// native/iaus/kernel/KTrust.h -- WHERE THE MAP LIES (iaus/EnvTrust.h) in the KERNEL SUBSET (GPU slice G5b, Docs/research/2026-12/gpu-g5-plan.md).
// iaus/EnvTrust.h stays the contract (what a sign is, what clears it, what may be changed). MOVED, NOT REWRITTEN from iaus/EnvTrust.h and EnvTrust.cpp
// (_agentlogs/mfo/gpu-g5b-scripts/gen_spots.py regenerates this file and logs each substitution): the plain types and THE ONE TABLE of signs in Trust::,
// the bodies in Trust::q, one text over the host's Table (std::vector) and TableK (SpanVec). iaus/EnvTrust.cpp's functions are one call each.
// The bodies call each other as q::X (an unqualified call could bind to the host's out-of-line form).
// BOUNDS: each writer drops the oldest row at rules.marks / refused / trail, so a TableK whose lists have those capacities (CarveTable) never refuses.
//   Of keeps the head of each lived event apart: at most a mark a head, in room of the marks' own capacity.
// HOST ONLY: Name, Text, and what a Table says once a region (Table::Say: log / said, strings). TableK::Say does nothing.
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KEnv.h"
#include "iaus/kernel/KList.h"
#include "iaus/kernel/KPrune.h"   // Prune::ClampStd

#include <algorithm>   // std::max: constexpr, so host and device
#include <array>
#include <cstddef>
#include <cstdint>

namespace MFO::Iaus::Trust {

    using FormID = std::uint32_t;
    using Region = std::int64_t;
    enum class Level : std::uint8_t { Trusted = 0, Doubted, Distrusted };

    enum class Sign : std::uint8_t {
        FarFromGround = 0, DanglingLink, OneWayLinks, IslandUnderParty, InsideGeometry, DoorlessPortal,   // static: the snapshot's builder reads them (G1), Note
        NoGround, EngineRefused, LengthFar, MovedUnwalked, UnplannedMove, Falling,                        // lived
        kCount };
    inline constexpr std::size_t kSigns = static_cast<std::size_t>(Sign::kCount);
    struct SignRow { Sign sign; const char* name; bool lived; float threshold; Level alone; float decaySec; const char* says; };
    // THE SIGNS. threshold: in the unit the row says, read by Seen(). alone: the level one mark argues for by itself. Every number a PLACEHOLDER ([probe-trust]).
    inline constexpr std::array<SignRow, kSigns> kTrustSigns = { {
        { Sign::FarFromGround,    "far-from-ground",   false, 96.0f, Level::Distrusted, 300.0f, "units between a sampled triangle and the ground under it: floating or buried navmesh" },
        { Sign::DanglingLink,     "dangling-link",     false, 1.0f,  Level::Doubted,    300.0f, "links of the region to a missing or stale triangle: a plugin conflict" },
        { Sign::OneWayLinks,      "one-way-links",     false, 0.02f, Level::Doubted,    300.0f, "share of the region's links whose other side does not name them (vanilla 0.00005)" },
        { Sign::IslandUnderParty, "island",            false, 1.0f,  Level::Doubted,    300.0f, "the flood under the party finds no way off" },
        { Sign::InsideGeometry,   "inside-geometry",   false, 1.0f,  Level::Distrusted, 300.0f, "triangles the rays say stand in or over geometry" },
        { Sign::DoorlessPortal,   "doorless-portal",   false, 1.0f,  Level::Doubted,    300.0f, "door portals whose door is null, disabled or deleted" },
        { Sign::NoGround,         "no-ground",         true,  0.0f,  Level::Doubted,    30.0f,  "a leg ended STUCK with a clear path, no door and no actor in the lane" },
        { Sign::EngineRefused,    "engine-refused",    true,  0.0f,  Level::Doubted,    30.0f,  "the engine ended a path we found" },
        { Sign::LengthFar,        "length-far",        true,  1.6f,  Level::Doubted,    30.0f,  "walked length / our route's length" },
        { Sign::MovedUnwalked,    "moved-unwalked",    true,  2.5f,  Level::Doubted,    30.0f,  "distance between two samples / what his speed allows: a teleport, a warp, a script" },
        { Sign::UnplannedMove,    "unplanned-move",    true,  1.0f,  Level::Doubted,    30.0f,  "a drop, a ladder or a parkour move on a leg whose route had none" },
        { Sign::Falling,          "falling",           true,  120.0f, Level::Doubted,   30.0f,  "height lost with no link under it" },
    } };
    static_assert([] { for (std::size_t i = 0; i < kSigns; ++i) if (static_cast<std::size_t>(kTrustSigns[i].sign) != i) return false; return true; }(), "kTrustSigns is indexed by Sign");
    // Does a measured value make the sign? (>= the row's threshold.) The one comparison of every sign.
    [[nodiscard]] MFO_HD inline bool Seen(Sign a_s, float a_value) { return a_value >= kTrustSigns[static_cast<std::size_t>(a_s)].threshold; }

    // THE RULES. One table. PLACEHOLDERS.
    struct Rules {
        float regionU = 512.0f, regionZ = 256.0f;
        int   repeat = 2;              // one LIVED sign this often is distrust. 1 = the 11-17 GATED mistake, the negative scenario holds it off
        float repeatSec = 1.5f;        // the same sign of the same body in the same region within this is not marked twice
        float eventSec = 1.5f;         // lived marks this near in time are one event
        float aheadU = 32.0f;          // what stopped him is this far ahead of where he stood: the region that gets the mark
        float clearU = 40.0f;          // a walk across a mark passes this near its line (a body width and some: the way round a thin end is another way)
        float clearAheadU = 64.0f;     // ... this far beyond where he stood
        float clearCos = 0.9f;         // ... and this much along it (26 degrees)
        float routeU = 128.0f;         // ... a planned route, whose corners are that much coarser
        float levelU = 96.0f;          // ... and on this level
        float trailU = 96.0f;          // a place this near to where the player stood is proven
        float trailSec = 60.0f, trailStepU = 96.0f;
        float lengthFloorU = 250.0f;   // LengthFar needs this much more walked, whatever the ratio
        float refusedSec = 10.0f;      // a spot a leg was refused at is not offered to that member again for this long
        float doubtMult = 1.5f, distrustMult = 6.0f;   // a route's cost through such a region (FindPath avoid)
        int   marks = 96, trail = 48, refused = 32;    // memory bounds, the oldest goes
    };
    inline constexpr Rules kTrustRules{};

    struct Mark { Region region = 0; Sign sign = Sign::kCount; FormID who = 0; double t = 0.0; Env::Vec3 at; float dx = 0.0f, dy = 0.0f; float a = 0.0f, b = 0.0f; std::uint32_t leg = 0; };   // a, b: the evidence (planned / walked length, a measured value). leg: whose leg it was, 0 = not a leg
    struct Refusal { FormID who = 0; std::uint64_t spot = 0; double t = 0.0; };
    struct Trail { Env::Vec3 p; double t = 0.0; };

    // How one leg of a spot claim ended, as its holder saw it.
    enum class End : std::uint8_t { Arrived = 0, Stuck, Blocked, Refused, Walking /* not an end: the length is checked on the way */ };
    template <class Route>
    struct LegEventT {   // Route: std::span<const Vec3> (LegEvent) or KSpan<const Vec3>
        FormID who = 0; std::uint64_t spot = 0; End end = End::Arrived; double t = 0.0;
        std::uint32_t leg = 0;           // the holder's number of this leg (of any member), 0 = it does not count them
        bool laneClear = true;           // no door and no body in the lane (an end they explain is no sign)
        Env::Vec3 at, toward;            // where he stands, where he was going next
        float planned = 0.0f, walked = 0.0f;                        // FindPath's length, his own
        Route route; std::uint32_t passed = 0; // the planned route's points (PathFact::via) and which of them he came by (bits)
    };

    // Table's kernel twin (iaus/EnvTrust.h).
    struct TableK {
        Rules rules;
        Kern::SpanVec<Mark> marks;
        Kern::SpanVec<Refusal> refused;
        Kern::SpanVec<Trail> trail;
        std::uint32_t gen = 0;
        Kern::SpanVec<const Mark*> headRoom;   // Of's working memory, the marks' capacity
        [[nodiscard]] MFO_HD bool Clean() const { return marks.empty(); }
        [[nodiscard]] MFO_HD Kern::SpanVec<const Mark*> Heads() const { return { headRoom.items, headRoom.cap }; }
        MFO_HD void Say(Region, const Mark&) {}
        [[nodiscard]] MFO_HD bool Overflowed() const { return marks.overflow || refused.overflow || trail.overflow || headRoom.cap < marks.cap; }   // headRoom: the block ran out there (MFO-B1027)
    };
    struct TrustCaps { int marks = 0, refused = 0, trail = 0; };
    [[nodiscard]] MFO_HD constexpr TrustCaps TrustCapsFor(const Rules& a_r) { return { (std::max)(1, a_r.marks), (std::max)(1, a_r.refused), (std::max)(1, a_r.trail) }; }
    [[nodiscard]] MFO_HD inline TableK CarveTable(Kern::Carver& a_c, const TrustCaps& a_caps) {
        TableK t;
        t.marks = a_c.Take<Mark>(a_caps.marks); t.refused = a_c.Take<Refusal>(a_caps.refused); t.trail = a_c.Take<Trail>(a_caps.trail);
        t.headRoom = a_c.Take<const Mark*>(a_caps.marks);
        return t;
    }

    // Table / TableK. A reader takes it const, a writer not.
    template <class T>
    concept TrustContract = requires(T& t, const T& c, Region r, const Mark& m) {
        requires std::same_as<std::remove_cvref_t<decltype(t.rules)>, Rules> && std::same_as<std::remove_cvref_t<decltype(t.gen)>, std::uint32_t>;
        requires Env::EnvGrowsBy<decltype(t.marks), Mark> && Env::EnvGrowsBy<decltype(t.refused), Refusal> && Env::EnvGrowsBy<decltype(t.trail), Trail>;
        c.Heads(); t.Say(r, m);
    };
    static_assert(TrustContract<TableK>, "TableK breaks the trust contract");

}

namespace MFO::Iaus::Trust::q {

    [[nodiscard]] MFO_HD inline float Dist(const Env::Vec3& a, const Env::Vec3& b) { const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z; return K::Sqrt(x * x + y * y + z * z); }
    [[nodiscard]] MFO_HD inline bool Finite(const Env::Vec3& p) { return K::IsFinite(p.x) && K::IsFinite(p.y) && K::IsFinite(p.z); }
    [[nodiscard]] MFO_HD inline const SignRow& RowOf(Sign s) { return kTrustSigns[static_cast<std::size_t>(s)]; }
    // Does a -> b cross the line a_ahead past the place the mark was seen at, the way it was going, within a_u of it, and (a_cos > 0) along it?
    [[nodiscard]] MFO_HD inline bool Crosses(const Mark& m, const Env::Vec3& a, const Env::Vec3& b, float ahead, float u, float cosMin, const Rules& r) {
        if (m.dx == 0.0f && m.dy == 0.0f) return Dist(a, m.at) <= u || Dist(b, m.at) <= u;   // it was going nowhere: being there is enough
        const float gx = m.at.x + m.dx * ahead, gy = m.at.y + m.dy * ahead;
        const float sa = (a.x - gx) * m.dx + (a.y - gy) * m.dy, sb = (b.x - gx) * m.dx + (b.y - gy) * m.dy;
        if (!(sa < 0.0f && sb >= 0.0f)) return false;
        if (cosMin > 0.0f) { const float lx = b.x - a.x, ly = b.y - a.y, f = sb - sa; if (!(f > 0.0f && f * f >= cosMin * cosMin * (lx * lx + ly * ly))) return false; }
        const float k = sa / (sa - sb), x = a.x + (b.x - a.x) * k, y = a.y + (b.y - a.y) * k, z = a.z + (b.z - a.z) * k;
        return (x - gx) * (x - gx) + (y - gy) * (y - gy) <= u * u && K::Abs(z - m.at.z) <= r.levelU;
    }
    [[nodiscard]] MFO_HD constexpr double AbsD(double a_v) { return a_v < 0.0 ? -a_v : a_v; }

    [[nodiscard]] MFO_HD inline Region RegionOf(const Env::Vec3& p, const Rules& r) {
        if (!Finite(p)) return 0;
        const auto c = [](float v, float u) { return static_cast<std::int64_t>(K::Floor(Prune::ClampStd(v, -4.0e7f, 4.0e7f) / u)) + (std::int64_t{ 1 } << 20); };
        return (c(p.x, r.regionU) << 42) | (c(p.y, r.regionU) << 21) | c(p.z, r.regionZ);
    }

    template <TrustContract T>
    [[nodiscard]] MFO_HD inline Level Of(const T& t, Region region) {
        auto heads = t.Heads();   // the first mark of each lived event: an event is as long as its head says, never a chain
        std::array<int, kSigns> n{}; int kinds = 0; Level out = Level::Trusted;
        for (std::size_t i = 0; i < Kern::Count(t.marks); ++i) {
            const Mark& m = t.marks[i];
            if (m.region != region || m.sign >= Sign::kCount) continue;
            const SignRow& row = RowOf(m.sign); int& c = n[static_cast<std::size_t>(m.sign)];
            if (row.lived) {
                bool told = false;   // the same event as an older one of this region
                for (const Mark* o : heads) if ((m.leg != 0 && o->leg == m.leg && o->who == m.who) || AbsD(m.t - o->t) < static_cast<double>(t.rules.eventSec)) { told = true; break; }
                if (told) continue;
                heads.push_back(&m);
            }
            if (c++ == 0) ++kinds;
            out = (std::max)(out, row.alone);
            if ((row.lived && c >= t.rules.repeat) || kinds >= 2) out = Level::Distrusted;
        }
        return out;
    }
    template <TrustContract T>
    [[nodiscard]] MFO_HD inline Level Of(const T& t, const Env::Vec3& p) {
        if (t.marks.empty()) return Level::Trusted;
        for (const Trail& q : t.trail) if (Dist(q.p, p) <= t.rules.trailU) return Level::Trusted;
        return q::Of(t, q::RegionOf(p, t.rules));
    }
    template <TrustContract T, class Via>
    [[nodiscard]] MFO_HD inline Level RouteLevel(const T& t, const Env::Vec3& from, const Via& via) {
        if (t.marks.empty()) return Level::Trusted;
        const Region own = q::RegionOf(from, t.rules);
        Level worst = Level::Trusted; bool out = false; Env::Vec3 prev = from;
        for (const Env::Vec3& p : via) {
            const Region r = q::RegionOf(p, t.rules);
            out = out || r != own;
            if (out) worst = (std::max)(worst, q::Of(t, r));
            if (worst == Level::Distrusted) return worst;
            for (const Mark& m : t.marks) if (Crosses(m, prev, p, 0.5f * t.rules.aheadU, t.rules.routeU, 0.0f, t.rules)) worst = (std::max)(worst, q::Of(t, m.region));
            prev = p;
        }
        return worst;
    }
    template <TrustContract T>
    [[nodiscard]] MFO_HD inline bool Refused(const T& t, FormID who, std::uint64_t spot) {
        for (const Refusal& r : t.refused) if (r.who == who && r.spot == spot) return true;
        return false;
    }

    template <TrustContract T>
    MFO_HD inline bool Note(T& t, Sign s, FormID who, const Env::Vec3& at, const Env::Vec3& toward, double now, float a, float b, std::uint32_t leg) {
        if (s >= Sign::kCount || !Finite(at)) return false;
        Mark m; m.sign = s; m.who = who; m.t = now; m.at = at; m.a = a; m.b = b; m.leg = leg;
        if (Finite(toward)) {
            const float x = toward.x - at.x, y = toward.y - at.y, l = K::Sqrt(x * x + y * y);
            if (l > 1.0f) { m.dx = x / l; m.dy = y / l; }
        }
        m.region = q::RegionOf({ at.x + m.dx * t.rules.aheadU, at.y + m.dy * t.rules.aheadU, at.z }, t.rules);
        for (const Mark& o : t.marks) if (o.region == m.region && o.sign == s && o.who == who && now - o.t >= 0.0 && now - o.t < static_cast<double>(t.rules.repeatSec)) return false;
        if (Kern::Count(t.marks) >= static_cast<std::size_t>((std::max)(1, t.rules.marks))) Kern::EraseAt(t.marks, 0);
        t.marks.push_back(m); ++t.gen;
        t.Say(m.region, m);
        return true;
    }

    template <TrustContract T, class Route>
    MFO_HD inline int Leg(T& t, const LegEventT<Route>& e) {
        int made = 0;
        if (e.end == End::Blocked || e.end == End::Refused) {   // a blocked leg remembers its spot (S2 review F6): else the next window files the same one
            (void)Kern::EraseIf(t.refused, [&](const Refusal& r) { return r.who == e.who && r.spot == e.spot; });
            if (Kern::Count(t.refused) >= static_cast<std::size_t>((std::max)(1, t.rules.refused))) Kern::EraseAt(t.refused, 0);
            t.refused.push_back({ e.who, e.spot, e.t });
        }
        if (e.laneClear && e.end == End::Stuck && q::Note(t, Sign::NoGround, e.who, e.at, e.toward, e.t, e.planned, e.walked, e.leg)) ++made;
        if (e.laneClear && e.end == End::Refused && q::Note(t, Sign::EngineRefused, e.who, e.at, e.toward, e.t, e.planned, e.walked, e.leg)) ++made;
        if ((e.end == End::Arrived || e.end == End::Walking) && e.planned > 0.0f && Seen(Sign::LengthFar, e.walked / e.planned) && e.walked - e.planned >= t.rules.lengthFloorU) {
            // he got there another way: every part of our route he did not come by is in question, one mark a region
            Kern::CapVec<Region, 32> done;   // at most the 32 parts read
            for (std::size_t i = 0; i < Kern::Count(e.route) && i < 32; ++i) {
                if (e.passed & (1u << i)) continue;
                const Env::Vec3& to = e.route[i]; const Env::Vec3 from = i ? e.route[i - 1] : e.at;
                const Region r = q::RegionOf(to, t.rules);
                bool had = false; for (const Region o : done) had = had || o == r;
                if (had) continue;
                done.push_back(r);
                if (q::Note(t, Sign::LengthFar, e.who, { to.x, to.y, to.z }, i + 1 < Kern::Count(e.route) ? e.route[i + 1] : Env::Vec3{ 2.0f * to.x - from.x, 2.0f * to.y - from.y, to.z }, e.t, e.planned, e.walked, e.leg)) ++made;
            }
        }
        return made;
    }

    template <TrustContract T>
    MFO_HD inline void Walked(T& t, bool player, const Env::Vec3& a, const Env::Vec3& b, double now) {
        if (!Finite(a) || !Finite(b)) return;
        if (player) {
            if (t.trail.empty() || Dist(t.trail.back().p, b) >= t.rules.trailStepU) {
                if (Kern::Count(t.trail) >= static_cast<std::size_t>((std::max)(1, t.rules.trail))) Kern::EraseAt(t.trail, 0);
                t.trail.push_back({ b, now });
            } else t.trail.back().t = now;
        }
        if (t.marks.empty()) return;
        if (Kern::EraseIf(t.marks, [&](const Mark& m) { return Crosses(m, a, b, t.rules.clearAheadU, t.rules.clearU, t.rules.clearCos, t.rules); })) ++t.gen;   // the marks it crosses, no other
    }

    // The rules, the rows and the generation. What a host's table has to say (log, said) stays with the one it was said by.
    template <TrustContract T>
    MFO_HD inline void CopyTable(T& to, const T& from) {
        to.rules = from.rules; to.gen = from.gen;
        (void)Kern::Copy(to.marks, from.marks); (void)Kern::Copy(to.refused, from.refused); (void)Kern::Copy(to.trail, from.trail);   // refused: the target's flag says so
        if constexpr (requires { to.log.clear(); to.said.clear(); }) { to.log.clear(); to.said.clear(); }
    }
    template <TrustContract T>
    MFO_HD inline void Forget(T& t) {
        if (!t.marks.empty()) ++t.gen;
        t.marks.clear(); t.refused.clear();
    }
    template <TrustContract T>
    MFO_HD inline void Decay(T& t, double now) {
        const auto n = Kern::Count(t.marks);
        (void)Kern::EraseIf(t.marks, [&](const Mark& m) { return m.sign >= Sign::kCount || !(now - m.t >= 0.0 && now - m.t < static_cast<double>(RowOf(m.sign).decaySec)); });
        if (Kern::Count(t.marks) != n) ++t.gen;
        (void)Kern::EraseIf(t.refused, [&](const Refusal& r) { return !(now - r.t >= 0.0 && now - r.t < static_cast<double>(t.rules.refusedSec)); });
        (void)Kern::EraseIf(t.trail, [&](const Trail& q) { return !(now - q.t >= 0.0 && now - q.t < static_cast<double>(t.rules.trailSec)); });
    }
}
