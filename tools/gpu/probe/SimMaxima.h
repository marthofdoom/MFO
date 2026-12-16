// tools/gpu/probe/SimMaxima.h -- G0 probe (e), gpu-sim-plan.md 3.2 / 3.3: the maxima a fixed-capacity rollout slot must hold (bodies, effects,
// spells, candidates, spots ...) and the bytes one rollout's copy of a fight allocates, counted inside the sim.
//
// OFF unless the sim is built with -DMFO_SIM_MAXIMA (tools/gpu/accept/g0.sh passes it with SIM_CXXFLAGS, plus sim_maxima_new.cpp). Without it
// every hook below expands to nothing, and the hooks in World.h and Oracle.h sit on lines that already existed, so no __LINE__ moves: the
// ordinary sim binary is byte for byte main's (g0.sh's step `identity` proves it). With it the counters only READ the fight: no behaviour change.
// Output: MFO_SIM_MAXIMA_OUT=<prefix> -> <prefix>.<pid>, "key value" lines, rewritten whenever a maximum grows (a timeout kill loses nothing).
#pragma once

#if defined(MFO_SIM_MAXIMA)
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <unistd.h>

extern thread_local std::size_t g_g0NewBytes;   // sim_maxima_new.cpp: bytes this thread asked of operator new

namespace G0Max {
    enum Key : int { kBodies, kCtl, kFx, kFxSum, kSpellReady, kBurst, kLit, kPairLvl, kShots, kHazards, kHazardHits, kAreas, kCommanded, kLate, kOcc, kDoors, kXs,
                     kCandActions, kCandPostures, kCandMoveOnly, kSpots, kMembers, kAsks, kCopyBytes, kCopyBytesMin, kSizeofFight, kSizeofBody, kSizeofCtl, kSteps, kCopies, kN };
    inline constexpr const char* kNames[kN] = { "bodies", "ctl", "fx_per_body", "fx_all_bodies", "spellReady_per_body", "burst_per_body", "lit_per_body", "pairLvl_per_body",
        "shots", "hazards", "hazardHits", "areas", "commanded", "late", "occluders", "doors", "xs_streams", "cand_actions", "cand_postures", "cand_moveOnly", "spots_pool",
        "move_members", "ray_asks_window", "copy_bytes_max", "copy_bytes_min", "sizeof_Fight", "sizeof_Body", "sizeof_Ctl", "steps_seen", "copies_seen" };
    inline std::atomic<long long> g_v[kN] = {};
    inline std::mutex g_m;
    inline void Write() {
        const char* p = std::getenv("MFO_SIM_MAXIMA_OUT"); if (!p || !*p) return;
        std::lock_guard<std::mutex> lk(g_m);
        const std::string f = std::string(p) + "." + std::to_string(static_cast<long>(getpid())), tmp = f + ".tmp";
        if (std::FILE* o = std::fopen(tmp.c_str(), "w")) { for (int i = 0; i < kN; ++i) std::fprintf(o, "%s %lld\n", kNames[i], g_v[i].load()); std::fclose(o); std::rename(tmp.c_str(), f.c_str()); }
    }
    inline bool Max(Key k, long long v) { long long c = g_v[k].load(std::memory_order_relaxed); while (v > c) { if (g_v[k].compare_exchange_weak(c, v)) return true; } return false; }
    inline bool Min(Key k, long long v) { long long c = g_v[k].load(std::memory_order_relaxed); while (c == 0 || v < c) { if (g_v[k].compare_exchange_weak(c, v)) return true; } return false; }
    inline void Done(bool grew) { if (grew) Write(); }

    template <class F> void Step(const F& f) {
        bool g = false; long long fxSum = 0;
        g |= Max(kBodies, static_cast<long long>(f.b.size())); g |= Max(kCtl, static_cast<long long>(f.ctl.size()));
        for (const auto& x : f.b) { g |= Max(kFx, static_cast<long long>(x.fx.size())); fxSum += static_cast<long long>(x.fx.size());
            g |= Max(kSpellReady, static_cast<long long>(x.spellReady.size())); g |= Max(kBurst, static_cast<long long>(x.burst.size()));
            g |= Max(kLit, static_cast<long long>(x.lit.size())); g |= Max(kPairLvl, static_cast<long long>(x.pairLvl.size())); }
        g |= Max(kFxSum, fxSum); g |= Max(kShots, static_cast<long long>(f.shots.size())); g |= Max(kHazards, static_cast<long long>(f.hazards.size()));
        g |= Max(kHazardHits, static_cast<long long>(f.hazardHits.size())); g |= Max(kAreas, static_cast<long long>(f.areas.size())); g |= Max(kCommanded, static_cast<long long>(f.commanded.size()));
        g |= Max(kLate, static_cast<long long>(f.late.size())); g |= Max(kOcc, static_cast<long long>(f.occ.size())); g |= Max(kDoors, static_cast<long long>(f.doors.size()));
        g |= Max(kXs, static_cast<long long>(f.xs.size()));
        g |= Max(kSizeofFight, static_cast<long long>(sizeof(F))); g |= Max(kSizeofBody, static_cast<long long>(sizeof(f.b[0]))); g |= Max(kSizeofCtl, static_cast<long long>(sizeof(typename decltype(f.ctl)::value_type)));
        if ((g_v[kSteps].fetch_add(1, std::memory_order_relaxed) & 0xFFFFF) == 0) g = true;   // the step count, about once a million steps
        Done(g);
    }
    template <class G> void Cands(const G& g) {
        bool w = false; w |= Max(kCandActions, static_cast<long long>(g.actions.size())); w |= Max(kCandPostures, static_cast<long long>(g.postures.size())); w |= Max(kCandMoveOnly, static_cast<long long>(g.moveOnly.size())); Done(w);
    }
    inline void Spots(std::size_t pool, std::size_t members, std::size_t asks) {
        bool w = false; w |= Max(kSpots, static_cast<long long>(pool)); w |= Max(kMembers, static_cast<long long>(members)); w |= Max(kAsks, static_cast<long long>(asks)); Done(w);
    }
    inline void Copy(std::size_t bytes) {
        bool w = false; w |= Max(kCopyBytes, static_cast<long long>(bytes)); w |= Min(kCopyBytesMin, static_cast<long long>(bytes));
        if ((g_v[kCopies].fetch_add(1, std::memory_order_relaxed) & 0xFFFF) == 0) w = true; Done(w);
    }
}
#define MFO_G0_STEP(f) ::G0Max::Step(f);
#define MFO_G0_CANDS(g) ::G0Max::Cands(g);
#define MFO_G0_SPOTS(pool, members, asks) ::G0Max::Spots(pool, members, asks);
#define MFO_G0_COPY0 const std::size_t g0CopyAt = g_g0NewBytes;
#define MFO_G0_COPY1 ::G0Max::Copy(g_g0NewBytes - g0CopyAt);
#else
#define MFO_G0_STEP(f)
#define MFO_G0_CANDS(g)
#define MFO_G0_SPOTS(pool, members, asks)
#define MFO_G0_COPY0
#define MFO_G0_COPY1
#endif
