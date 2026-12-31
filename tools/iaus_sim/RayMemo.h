#pragma once
// iaus_sim/RayMemo.h -- EXACT MEMOS OF THE TWO HOT GEOMETRY QUERIES (sim-plan-1130 S1b cuts 4 and 5). HOST-ONLY, never in the DLL.
//
// WHY: the S1b profile (Prof.h, SIM_PROF_DRY=1) found 61% of a J run's CastRay calls and 92% of an archer oracle's repeat an earlier
// call's exact input (rollouts replay the same sight checks), and 98% of the oracle's NearestTri answers (EnvGoal, a seek toward an
// off-mesh point) are asked again and again for the same point.
//
// WHAT "EXACT" MEANS HERE: a hit returns the value the query returned for the SAME BITS of EVERY input it reads, so a run with the memo
// is the run without it, at any thread count (the tables are per thread, and a miss computes the very answer a hit would return).
//   CastRay reads   with SightTuning::solids and a view that has them the place's shapes and the doors, else the vertices, triangles, walls, grid and interior flag of the geometry, every door's row (only `state == Open`
//                   changes inside a fight: a door's place and leaf are its place's doors0), from, to, the end margin, the sight table.
//   NearestTri reads the grid, the triangles and the vertices (never a door), the point and the reach.
// The geometry is named by SimEnv::memoId: a place loaded into g_envPool lives for the whole process and is never edited, so its id
// names one immutable geometry. A fight with a mesh edit (S3 trust, Fight::meshEdit) or a place outside the pool has id 0 and is
// never memoized: it calls the query as before. A view with more than 128 doors is not memoized either.
//
// SIM_VERIFY_GEOM (run.sh SIM_VERIFY_GEOM=1 -> -DSIM_VERIFY_GEOM): every hit is computed again and compared bit for bit; a difference
// aborts the run with both answers (never averaged, never masked).
//
// TO ADD A MEMO: a key struct of plain words (no padding: memcmp compares it), a table, and the call site's switch to it.
#include "iaus/EnvQuery.h"
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace Sim::GeomMemo {
    namespace EQ = MFO::Iaus::Env;

    [[nodiscard]] inline std::uint64_t Hash(const std::uint32_t* w, std::size_t n) {
        std::uint64_t h = 0x9E3779B97F4A7C15ULL;
        for (std::size_t i = 0; i < n; i += 2) { const std::uint64_t x = static_cast<std::uint64_t>(w[i]) | (i + 1 < n ? static_cast<std::uint64_t>(w[i + 1]) << 32 : 0); h = (h ^ x) * 0xBF58476D1CE4E5B9ULL; h ^= h >> 29; }
        return h ^ (h >> 32);
    }
    [[nodiscard]] inline std::uint32_t Bits(float f) { std::uint32_t u; std::memcpy(&u, &f, 4); return u; }

    // ── CastRay ──
    struct RayKey { std::uint32_t w[21]; };   // from 3, to 3, margin 1, geometry 1, door count 1, open bits 4, sight table 8
    struct RayRow { RayKey k; EQ::Sight s; bool used = false; };
    inline constexpr std::size_t kRaySlots = 16384;   // the dry run (2^12 and 2^20 slots): J 61% and 61%, archer oracle 91% and 94%, healer oracle 60% and 77% of calls repeat

    inline bool RayKeyOf(std::uint32_t geom, const EQ::View& v, EQ::Vec3 a, EQ::Vec3 b, const EQ::SightTuning& t, float m, RayKey& k) {
        if (!geom || v.doors.size() > 128) return false;
        k = RayKey{};
        k.w[0] = Bits(a.x); k.w[1] = Bits(a.y); k.w[2] = Bits(a.z); k.w[3] = Bits(b.x); k.w[4] = Bits(b.y); k.w[5] = Bits(b.z); k.w[6] = Bits(m);
        k.w[7] = geom; k.w[8] = static_cast<std::uint32_t>(v.doors.size());
        for (std::size_t i = 0; i < v.doors.size(); ++i) if (v.doors[i].state == EQ::DoorState::Open) k.w[9 + i / 32] |= 1u << (i % 32);
        k.w[13] = Bits(t.gapU); k.w[14] = Bits(t.gapExteriorU); k.w[15] = Bits(t.wallH); k.w[16] = Bits(t.wallBelow); k.w[17] = Bits(t.stepH); k.w[18] = Bits(t.probeU); k.w[19] = Bits(t.cliffMaxH);
        k.w[20] = (t.terrain ? 1u : 0u) | (t.walls ? 2u : 0u) | (v.interior ? 4u : 0u) | (t.solids ? t.anyHit ? 24u : 8u : 0u);
        return true;
    }

    [[noreturn]] inline void Mismatch(const char* what) { std::fprintf(stderr, "SIM_VERIFY_GEOM: the %s memo returned an answer the query does not give: abort\n", what); std::abort(); }

    // A look whose walk over the shapes was cut short (Env::Scratch::solidDeep, sticky) is no answer, and the fight that used it no fight. Every place's tree passed
    // Env::Invalid, so this cannot be: if it is, the program is wrong, and it ends here.
    inline void Sound(const EQ::Scratch& s) { if (s.solidDeep) { std::fprintf(stderr, "a look's walk over the real shapes was cut short (a tree deeper than kSolidStack that Env::Invalid let by): its answer is void, abort\n"); std::abort(); } }

    // CastRay through the memo. geom = the fight's geometry id (0 = no memo).
    [[nodiscard]] inline EQ::Sight CastRay(std::uint32_t geom, const EQ::View& v, EQ::Vec3 a, EQ::Vec3 b, EQ::Scratch& s, const EQ::SightTuning& t, float m) {
        RayKey k; if (!RayKeyOf(geom, v, a, b, t, m, k)) { const EQ::Sight o = EQ::CastRay(v, a, b, s, t, m); Sound(s); return o; }
        static thread_local std::unique_ptr<RayRow[]> tab = std::make_unique<RayRow[]>(kRaySlots);
        RayRow& r = tab[Hash(k.w, 21) & (kRaySlots - 1)];
        if (r.used && std::memcmp(&r.k, &k, sizeof k) == 0) {
#ifdef SIM_VERIFY_GEOM
            const EQ::Sight q = EQ::CastRay(v, a, b, s, t, m); if (q.clear != r.s.clear || q.by != r.s.by || Bits(q.t) != Bits(r.s.t)) Mismatch("CastRay");
#endif
            return r.s;
        }
        r.s = EQ::CastRay(v, a, b, s, t, m); Sound(s); r.k = k; r.used = true; return r.s;
    }

    // ── NearestTri ──
    struct NearKey { std::uint32_t w[6]; };   // point 3, reach 1, geometry 1, plan view 1
    struct NearRow { NearKey k; std::int32_t tri = -1; EQ::Vec3 on; bool used = false; };
    inline constexpr std::size_t kNearSlots = 16384;

    [[nodiscard]] inline std::int32_t NearestTri(std::uint32_t geom, bool plan, const EQ::View& v, EQ::Vec3 p, float d, EQ::Vec3& on) {
        if (!geom) return EQ::NearestTri(v, p, d, on);
        NearKey k{ { Bits(p.x), Bits(p.y), Bits(p.z), Bits(d), geom, plan ? 1u : 0u } };
        static thread_local std::unique_ptr<NearRow[]> tab = std::make_unique<NearRow[]>(kNearSlots);
        NearRow& r = tab[Hash(k.w, 6) & (kNearSlots - 1)];
        if (r.used && std::memcmp(&r.k, &k, sizeof k) == 0) {
#ifdef SIM_VERIFY_GEOM
            EQ::Vec3 q{}; const std::int32_t t = EQ::NearestTri(v, p, d, q);
            if (t != r.tri || (t >= 0 && (Bits(q.x) != Bits(r.on.x) || Bits(q.y) != Bits(r.on.y) || Bits(q.z) != Bits(r.on.z)))) Mismatch("NearestTri");
#endif
            if (r.tri >= 0) on = r.on;   // a miss (-1) leaves a_on as the query leaves it: untouched
            return r.tri;
        }
        EQ::Vec3 o = on; const std::int32_t t = EQ::NearestTri(v, p, d, o);
        r.k = k; r.tri = t; r.on = o; r.used = true; on = o; return t;
    }

    // ── WalkLine (S1b.2b: 72-91% of its calls repeat in an oracle run) ──
    // It reads the triangles (edges, kinds, neighbours, flags, door rows), the vertices, every door's open bit and its leaf (a place's doors0),
    // and of the walker ONLY `large`. The whole walker is in the key anyway (a field read tomorrow cannot be missed).
    struct WalkKey { std::uint32_t w[17]; };   // tri 1, from 3, to 3, geometry 1, door count 1, open bits 4, walker 4 (radius, maxDrop, flags, 0)
    struct WalkRow { WalkKey k; EQ::Walk r; bool used = false; };
    inline constexpr std::size_t kWalkSlots = 16384;
    [[nodiscard]] inline EQ::Walk WalkLine(std::uint32_t geom, const EQ::View& v, std::int32_t tri, EQ::Vec3 a, EQ::Vec3 b, const EQ::Walker& who) {
        if (!geom || v.doors.size() > 128) return EQ::WalkLine(v, tri, a, b, who);
        WalkKey k{};
        k.w[0] = static_cast<std::uint32_t>(tri); k.w[1] = Bits(a.x); k.w[2] = Bits(a.y); k.w[3] = Bits(a.z); k.w[4] = Bits(b.x); k.w[5] = Bits(b.y); k.w[6] = Bits(b.z);
        k.w[7] = geom; k.w[8] = static_cast<std::uint32_t>(v.doors.size());
        for (std::size_t i = 0; i < v.doors.size(); ++i) if (v.doors[i].state == EQ::DoorState::Open) k.w[9 + i / 32] |= 1u << (i % 32);
        k.w[13] = Bits(who.radius); k.w[14] = Bits(who.maxDrop); k.w[15] = (who.opensDoors ? 1u : 0u) | (who.unlocks ? 2u : 0u) | (who.large ? 4u : 0u) | (who.drops ? 8u : 0u);
        static thread_local std::unique_ptr<WalkRow[]> tab = std::make_unique<WalkRow[]>(kWalkSlots);
        WalkRow& r = tab[Hash(k.w, 17) & (kWalkSlots - 1)];
        if (r.used && std::memcmp(&r.k, &k, sizeof k) == 0) {
#ifdef SIM_VERIFY_GEOM
            const EQ::Walk q = EQ::WalkLine(v, tri, a, b, who);
            if (Bits(q.end.x) != Bits(r.r.end.x) || Bits(q.end.y) != Bits(r.r.end.y) || Bits(q.end.z) != Bits(r.r.end.z) || q.tri != r.r.tri || q.reached != r.r.reached || q.hit != r.r.hit
                || q.hitTri != r.r.hitTri || q.hitEdge != r.r.hitEdge || q.door != r.r.door || Bits(q.zMiss) != Bits(r.r.zMiss)) Mismatch("WalkLine");
#endif
            return r.r;
        }
        r.r = EQ::WalkLine(v, tri, a, b, who); r.k = k; r.used = true; return r.r;
    }

    // ── TriAt (44-96% repeats): reads the grid, the triangles and the vertices ──
    struct TriAtKey { std::uint32_t w[4]; };   // point 3, geometry 1
    struct TriAtRow { TriAtKey k; std::int32_t tri = -1; bool used = false; };
    inline constexpr std::size_t kTriAtSlots = 16384;
    [[nodiscard]] inline std::int32_t TriAt(std::uint32_t geom, const EQ::View& v, EQ::Vec3 p) {
        if (!geom) return EQ::TriAt(v, p);
        const TriAtKey k{ { Bits(p.x), Bits(p.y), Bits(p.z), geom } };
        static thread_local std::unique_ptr<TriAtRow[]> tab = std::make_unique<TriAtRow[]>(kTriAtSlots);
        TriAtRow& r = tab[Hash(k.w, 4) & (kTriAtSlots - 1)];
        if (r.used && std::memcmp(&r.k, &k, sizeof k) == 0) {
#ifdef SIM_VERIFY_GEOM
            if (EQ::TriAt(v, p) != r.tri) Mismatch("TriAt");
#endif
            return r.tri;
        }
        r.tri = EQ::TriAt(v, p); r.k = k; r.used = true; return r.tri;
    }
}
