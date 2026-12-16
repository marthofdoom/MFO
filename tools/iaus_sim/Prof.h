#pragma once
// iaus_sim/Prof.h -- THE PROFILE SWITCH (sim-plan-1130 S0 / S1b.1). HOST-ONLY, never in the DLL.
//
// OFF BY DEFAULT AND FREE WHEN OFF: without -DSIM_PROF every macro below expands to nothing, so the default binary is the same
// code as before this file existed (the proof battery holds it byte for byte).
//
// ON (run.sh: SIM_PROF=1): scoped counters, calls counted exactly, CPU time (CLOCK_THREAD_CPUTIME_ID) sampled 1 call in 64 per
// counter and scaled up, printed as `PROF <name> <calls> <est_ns> <ns_per_call>` lines at exit (stderr). The native geometry
// functions (EnvQuery.cpp, PathSearch.cpp, Decide.cpp, Generate.cpp) are timed WITHOUT touching native/: run.sh links with
// `-Wl,--wrap=<symbol>` and the __wrap_ functions below time the real call (only calls from another translation unit pass
// the wrap, which is every caller of these today).
//
// THE TWO DRY RUNS (the plan asks for them before cuts 4 and 5 are built):
//   ray memo    every CastRay's full input (from, to, end margin, the sight table's bits, the geometry's identity and every door's
//               state) is looked up in two per-thread direct-mapped tables: 4096 slots (what a small real memo would hold) and
//               2^20 slots (the ceiling of an exact memo). `PROFX raymemo.*` = calls, exact repeats found in each.
//   goal        EnvGoal (EnvWorld.h) counts how a seek's goal was found: the body's point, TriAt hit, TriAt hit on another storey,
//               TriAt miss, and of the NearestTri answers how many are the mover's own triangle or an edge neighbour of it.
//
// TO ADD A COUNTER: a row in Id and kNames (same order), then SIM_PROF_SCOPE(Name) where it is to be timed, or SIM_PROF_ADD(Name, n)
// for a plain tally. Nothing else.
#ifdef SIM_PROF
#include "iaus/EnvQuery.h"
#include "iaus/Generate.h"
#include "iaus/Core.h"
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <algorithm>
#include <memory>

namespace Sim::Prof {
    enum Id : int { EnvMove, EnvTryStep, EnvPlan, NearestTri, TriAt, CastRay, WalkLine, FindPath, MakeSnapshot, Generate, Decide, StepWorld, SampleBursts,
                    PlaystyleTally, RolloutCopy, Rollout, OracleDecide,
                    // plain tallies
                    GoalBody, GoalPoint, GoalTriAtHit, GoalTriAtStorey, GoalTriAtMiss, GoalNearOwn, GoalNearNb, GoalNearOther, GoalNearNone,
                    RayMemoSmallHit, RayMemoBigHit, RayDoorsSum, NearMemoSmallHit, NearMemoBigHit, WalkMemoSmallHit, WalkMemoBigHit, TriAtMemoSmallHit, TriAtMemoBigHit, kN };
    inline constexpr const char* kNames[kN] = { "EnvMove", "EnvTryStep", "EnvPlan", "NearestTri", "TriAt", "CastRay", "WalkLine", "FindPath", "MakeSnapshot", "Generate",
                    "Decide", "StepWorld", "SampleBursts", "PlaystyleTally", "RolloutCopy", "Rollout", "OracleDecide",
                    "goal.body", "goal.point", "goal.triat_hit", "goal.triat_other_storey", "goal.triat_miss", "goal.near_own", "goal.near_neighbour", "goal.near_other", "goal.near_none",
                    "raymemo.hit_4096", "raymemo.hit_1M", "ray.doors_scanned", "nearmemo.hit_4096", "nearmemo.hit_1M", "walkmemo.hit_4096", "walkmemo.hit_1M", "triatmemo.hit_4096", "triatmemo.hit_1M" };
    struct Ctr { std::atomic<std::uint64_t> calls{ 0 }, sampled{ 0 }, ns{ 0 }; };
    inline Ctr g[kN];
    inline thread_local std::uint32_t tl_tick[kN];
    [[nodiscard]] inline std::uint64_t Now() { timespec ts; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts); return static_cast<std::uint64_t>(ts.tv_sec) * 1000000000ULL + static_cast<std::uint64_t>(ts.tv_nsec); }
    struct Scope {
        int id; std::uint64_t t0 = 0; bool on;
        explicit Scope(int i) : id(i) { g[i].calls.fetch_add(1, std::memory_order_relaxed); on = (tl_tick[i]++ & 63u) == 0; if (on) t0 = Now(); }
        ~Scope() { if (on) { g[id].ns.fetch_add(Now() - t0, std::memory_order_relaxed); g[id].sampled.fetch_add(1, std::memory_order_relaxed); } }
        Scope(const Scope&) = delete; Scope& operator=(const Scope&) = delete;
    };
    inline void Add(int id, std::uint64_t n) { g[id].calls.fetch_add(n, std::memory_order_relaxed); }
    // The clock's own cost (a sampled scope pays one Now() pair) is measured once at exit and taken off every sample.
    [[nodiscard]] inline double ClockCost() { double best = 1e30; for (int r = 0; r < 5; ++r) { const std::uint64_t a = Now(); std::uint64_t b = a; for (int i = 0; i < 1000; ++i) b = Now(); best = std::min(best, static_cast<double>(b - a) / 1000.0); } return best; }
    struct Dumper { ~Dumper() {
        const double cc = ClockCost(); std::fprintf(stderr, "PROFX clock_ns_per_read %24.0f\n", cc);
        for (int i = 0; i < kN; ++i) { const std::uint64_t c = g[i].calls.load(), s = g[i].sampled.load(), ns = g[i].ns.load(); if (!c) continue;
            if (s) { const double est = std::max(0.0, static_cast<double>(ns) - cc * static_cast<double>(s)) * static_cast<double>(c) / static_cast<double>(s); std::fprintf(stderr, "PROF %-16s %12llu %16.0f %10.1f\n", kNames[i], static_cast<unsigned long long>(c), est, est / static_cast<double>(c)); }
            else std::fprintf(stderr, "PROFX %-24s %12llu\n", kNames[i], static_cast<unsigned long long>(c)); } } };
    inline Dumper g_dumper;

    // ── the memo dry runs: only with SIM_PROF_DRY=1 in the environment (they cost time, so a timing run leaves them off) ──
    inline const bool g_dry = [] { const char* e = std::getenv("SIM_PROF_DRY"); return e && *e && *e != '0'; }();
    struct RayKey { std::uint32_t w[16]; };
    template <int Tag, class Key> inline void MemoProbe(const Key& k, std::uint64_t kh, int smallHit, int bigHit) {   // one pair of tables per Tag
        struct Tab { std::unique_ptr<Key[]> s; std::unique_ptr<bool[]> used; std::size_t n; };
        static thread_local Tab small{ std::make_unique<Key[]>(4096), std::make_unique<bool[]>(4096), 4096 }, big{ std::make_unique<Key[]>(1u << 20), std::make_unique<bool[]>(1u << 20), 1u << 20 };
        for (Tab* tb : { &small, &big }) { const std::size_t i = kh & (tb->n - 1);
            if (tb->used[i] && std::memcmp(&tb->s[i], &k, sizeof k) == 0) Add(tb == &small ? smallHit : bigHit, 1);
            else { tb->s[i] = k; tb->used[i] = true; } }
    }
    [[nodiscard]] inline std::uint64_t Mix(std::uint64_t z) { z += 0x9E3779B97F4A7C15ULL; z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL; z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL; return z ^ (z >> 31); }
    inline void RayProbe(const MFO::Iaus::Env::View& v, MFO::Iaus::Env::Vec3 a, MFO::Iaus::Env::Vec3 b, const MFO::Iaus::Env::SightTuning& t, float m) {
        RayKey k{}; auto put = [&](int i, float f) { std::memcpy(&k.w[i], &f, 4); };
        put(0, a.x); put(1, a.y); put(2, a.z); put(3, b.x); put(4, b.y); put(5, b.z); put(6, m);
        std::uint64_t h = Mix(reinterpret_cast<std::uintptr_t>(v.grid)) ^ Mix(reinterpret_cast<std::uintptr_t>(v.tris.data()) + 1) ^ Mix(reinterpret_cast<std::uintptr_t>(v.walls.data()) + 2) ^ (v.interior ? 7u : 0u);
        { const unsigned char* p = reinterpret_cast<const unsigned char*>(&t); for (std::size_t i = 0; i < sizeof(t); ++i) h = Mix(h ^ p[i]); }
        for (const auto& d : v.doors) h = Mix(h ^ static_cast<std::uint64_t>(d.state));
        Add(RayDoorsSum, v.doors.size());
        k.w[7] = static_cast<std::uint32_t>(h); k.w[8] = static_cast<std::uint32_t>(h >> 32);
        std::uint64_t kh = h; for (int i = 0; i < 7; ++i) kh = Mix(kh ^ k.w[i]);
        MemoProbe<0>(k, kh, RayMemoSmallHit, RayMemoBigHit);
    }
    // NearestTri reads the grid, the triangles and the vertices only (never a door): its whole input is the geometry's identity, the point and the reach.
    inline void NearProbe(const MFO::Iaus::Env::View& v, MFO::Iaus::Env::Vec3 p, float d) {
        RayKey k{}; std::memcpy(&k.w[0], &p, 12); std::memcpy(&k.w[3], &d, 4);
        const std::uint64_t h = Mix(reinterpret_cast<std::uintptr_t>(v.grid)) ^ Mix(reinterpret_cast<std::uintptr_t>(v.tris.data()) + 1) ^ Mix(reinterpret_cast<std::uintptr_t>(v.verts.data()) + 2);
        k.w[4] = static_cast<std::uint32_t>(h); k.w[5] = static_cast<std::uint32_t>(h >> 32);
        std::uint64_t kh = h; for (int i = 0; i < 4; ++i) kh = Mix(kh ^ k.w[i]);
        MemoProbe<1>(k, kh, NearMemoSmallHit, NearMemoBigHit);
    }
    // WalkLine reads the triangles, vertices, every door's open bit and leaf (a place's doors0), the walker's `large`; TriAt the grid, triangles, vertices.
    inline void WalkProbe(const MFO::Iaus::Env::View& v, std::int32_t t, MFO::Iaus::Env::Vec3 a, MFO::Iaus::Env::Vec3 b, const MFO::Iaus::Env::Walker& w) {
        RayKey k{}; std::memcpy(&k.w[0], &a, 12); std::memcpy(&k.w[3], &b, 12); k.w[6] = static_cast<std::uint32_t>(t); k.w[7] = w.large ? 1u : 0u;
        std::uint64_t h = Mix(reinterpret_cast<std::uintptr_t>(v.tris.data())) ^ Mix(reinterpret_cast<std::uintptr_t>(v.verts.data()) + 2);
        for (const auto& d : v.doors) h = Mix(h ^ static_cast<std::uint64_t>(d.state == MFO::Iaus::Env::DoorState::Open));
        k.w[8] = static_cast<std::uint32_t>(h); k.w[9] = static_cast<std::uint32_t>(h >> 32);
        std::uint64_t kh = h; for (int i = 0; i < 8; ++i) kh = Mix(kh ^ k.w[i]);
        MemoProbe<2>(k, kh, WalkMemoSmallHit, WalkMemoBigHit);
    }
    inline void TriAtProbe(const MFO::Iaus::Env::View& v, MFO::Iaus::Env::Vec3 p) {
        RayKey k{}; std::memcpy(&k.w[0], &p, 12);
        const std::uint64_t h = Mix(reinterpret_cast<std::uintptr_t>(v.grid)) ^ Mix(reinterpret_cast<std::uintptr_t>(v.tris.data()) + 1);
        k.w[4] = static_cast<std::uint32_t>(h); k.w[5] = static_cast<std::uint32_t>(h >> 32);
        std::uint64_t kh = h; for (int i = 0; i < 3; ++i) kh = Mix(kh ^ k.w[i]);
        MemoProbe<3>(k, kh, TriAtMemoSmallHit, TriAtMemoBigHit);
    }
}
#define SIM_PROF_CAT2(a, b) a##b
#define SIM_PROF_CAT(a, b) SIM_PROF_CAT2(a, b)
#define SIM_PROF_SCOPE(name) const ::Sim::Prof::Scope SIM_PROF_CAT(simprof_, __LINE__)(::Sim::Prof::name)
#define SIM_PROF_ADD(name, n) ::Sim::Prof::Add(::Sim::Prof::name, static_cast<std::uint64_t>(n))

// The wraps (run.sh adds -Wl,--wrap=<symbol> for each under SIM_PROF). Weak: every sim TU that includes this may emit them.
#define SIM_PROF_WRAP(ret, sym, params, args, id, pre) \
    extern "C" ret __real_##sym params; \
    extern "C" __attribute__((weak)) ret __wrap_##sym params { pre; const ::Sim::Prof::Scope s_(::Sim::Prof::id); return __real_##sym args; }
SIM_PROF_WRAP(std::int32_t, _ZN3MFO4Iaus3Env10NearestTriERKNS1_4ViewENS1_4Vec3EfRS5_, (const MFO::Iaus::Env::View& v, MFO::Iaus::Env::Vec3 p, float d, MFO::Iaus::Env::Vec3& on), (v, p, d, on), NearestTri, if (::Sim::Prof::g_dry) ::Sim::Prof::NearProbe(v, p, d))
SIM_PROF_WRAP(std::int32_t, _ZN3MFO4Iaus3Env5TriAtERKNS1_4ViewENS1_4Vec3E, (const MFO::Iaus::Env::View& v, MFO::Iaus::Env::Vec3 p), (v, p), TriAt, if (::Sim::Prof::g_dry) ::Sim::Prof::TriAtProbe(v, p))
SIM_PROF_WRAP(MFO::Iaus::Env::Walk, _ZN3MFO4Iaus3Env8WalkLineERKNS1_4ViewEiNS1_4Vec3ES5_RKNS1_6WalkerE, (const MFO::Iaus::Env::View& v, std::int32_t t, MFO::Iaus::Env::Vec3 a, MFO::Iaus::Env::Vec3 b, const MFO::Iaus::Env::Walker& w), (v, t, a, b, w), WalkLine, if (::Sim::Prof::g_dry) ::Sim::Prof::WalkProbe(v, t, a, b, w))
SIM_PROF_WRAP(MFO::Iaus::Env::Sight, _ZN3MFO4Iaus3Env7CastRayERKNS1_4ViewENS1_4Vec3ES5_RNS1_7ScratchERKNS1_11SightTuningEf, (const MFO::Iaus::Env::View& v, MFO::Iaus::Env::Vec3 a, MFO::Iaus::Env::Vec3 b, MFO::Iaus::Env::Scratch& s, const MFO::Iaus::Env::SightTuning& t, float m), (v, a, b, s, t, m), CastRay, if (::Sim::Prof::g_dry) ::Sim::Prof::RayProbe(v, a, b, t, m))
SIM_PROF_WRAP(bool, _ZN3MFO4Iaus3Env8FindPathERKNS1_4ViewERKNS1_9PathQueryERNS1_7ScratchERNS1_4PathERKNS1_10PathTuningE, (const MFO::Iaus::Env::View& v, const MFO::Iaus::Env::PathQuery& q, MFO::Iaus::Env::Scratch& s, MFO::Iaus::Env::Path& o, const MFO::Iaus::Env::PathTuning& t), (v, q, s, o, t), FindPath, (void)0)
SIM_PROF_WRAP(MFO::Iaus::Generated, _ZN3MFO4Iaus8GenerateERKNS0_8SnapshotERKNS0_9ClassGateERKNS0_6TuningE, (const MFO::Iaus::Snapshot& sn, const MFO::Iaus::ClassGate& g, const MFO::Iaus::Tuning& t), (sn, g, t), Generate, (void)0)
SIM_PROF_WRAP(MFO::Iaus::Decision, _ZN3MFO4Iaus6DecideERKNS0_4MindESt4spanIKNS0_9CandidateELm18446744073709551615EERKNS0_7ProfileERKNS0_6TuningERKNS0_6TickInE, (const MFO::Iaus::Mind& m, std::span<const MFO::Iaus::Candidate> c, const MFO::Iaus::Profile& p, const MFO::Iaus::Tuning& t, const MFO::Iaus::TickIn& i), (m, c, p, t, i), Decide, (void)0)
#else
#define SIM_PROF_SCOPE(name) ((void)0)
#define SIM_PROF_ADD(name, n) ((void)0)
#endif
