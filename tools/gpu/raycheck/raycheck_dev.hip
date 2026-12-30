// tools/gpu/raycheck/raycheck_dev.hip -- GPU slice G5a, the device side of the ray check (hipcc --offload-arch=gfx1101). See RayCheck.h.
// One lane one query. A path lane keeps its search memory (EnvCapsFor(T) rows) in global memory; every launch gives a lane fresh list headers.
#include <hip/hip_runtime.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <type_traits>
#include "RayCheck.h"

namespace RayCheck {

    static hipError_t g_err = hipSuccess;
    const char* DevError() { return hipGetErrorString(g_err); }
#define CK(x) do { hipError_t e_ = (x); if (e_ != hipSuccess) { g_err = e_; return static_cast<int>(e_); } } while (0)

    // Timed, KWarm and DevWarm are movecheck_dev.hip's, word for word
    // One launch, timed by its OWN start and stop: hipEventRecord before and after it also counts the time this thread was off the CPU between the calls (a kernel of
    // 0.016 ms read as up to 102 ms on a loaded machine, GPU slice D1).
    template <class... P> static int Timed(void (*fn)(P...), int blocks, int width, float* ms, std::type_identity_t<P>... a) {
        void* args[] = { static_cast<void*>(&a)... }; hipEvent_t e0, e1; CK(hipEventCreate(&e0)); CK(hipEventCreate(&e1));
        CK(hipExtLaunchKernel(reinterpret_cast<const void*>(fn), dim3(static_cast<std::uint32_t>(blocks)), dim3(static_cast<std::uint32_t>(width)), args, 0, 0, e0, e1, 0));
        CK(hipEventSynchronize(e1)); CK(hipEventElapsedTime(ms, e0, e1)); CK(hipEventDestroy(e0)); CK(hipEventDestroy(e1)); return 0;
    }
    // An idle card stands at a small part of its clock and needs some 30 ms of work to leave it (tools/gpu/dense/decide_dev.hip): short launches, 60 ms at least and until
    // five in a row take under 2 ms, for 5 s at most. Not warm by then = an error: no time taken after it would mean anything.
    __global__ void KWarm(std::uint32_t* o, std::uint32_t seed) { std::uint32_t x = seed + threadIdx.x; for (int i = 0; i < 100000; ++i) x = x * 1664525u + (x >> 13); if (x == 1u && blockIdx.x == 0) *o = x; }
    int DevWarm() {
        static std::uint32_t* o = nullptr; if (!o) CK(hipMalloc(&o, 16)); const auto t0 = std::chrono::steady_clock::now(); const auto past = [&](int ms) { return std::chrono::steady_clock::now() - t0 > std::chrono::milliseconds(ms); };
        for (int good = 0; !past(5000);) { float ms = 0.0f; if (const int e = Timed(&KWarm, 128, 32, &ms, o, static_cast<std::uint32_t>(good))) return e; good = ms < 2.0f ? good + 1 : 0; if (good >= 5 && past(60)) return 0; }
        g_err = hipErrorNotReady; return static_cast<int>(g_err);
    }

    static Env::ViewK g_view; static unsigned char* g_place = nullptr; static float* g_avoid = nullptr;
    static unsigned char* g_mem = nullptr; static std::size_t g_lane = 0, g_memSize = 0; static int g_lanes = 0;
    static Query* g_q = nullptr; static Row* g_r = nullptr; static int g_qCap = 0;

    __global__ void KAnswer(Env::ViewK v, int kind, const Query* q, int n, const float* avoid, unsigned char* mem, std::size_t lane, Row* out) {
        const int i = static_cast<int>(blockIdx.x * blockDim.x + threadIdx.x); if (i >= n) return;
        Env::EnvCaps caps = Env::EnvCapsFor(kind == kPath ? MFO::Kern::Len(v.tris) : 0, v.crossCap);
        MFO::Kern::Carver c{ mem + lane * static_cast<std::size_t>(i), lane };
        Env::ScratchK s = Env::CarveScratch(c, caps); Env::PathK p = Env::CarvePath(c, caps);
        out[i] = Answer(v, kind, q[i], avoid, s, p); if (c.overflow) out[i].w[13] = 1;
    }

    __global__ void KShapes(Env::ViewK v, int kind, const Query* q, int n, const float*, unsigned char* mem, std::size_t lane, Row* out) {   // kSolid, kFlat (RayCheck.h AnswerShapes)
        const int i = static_cast<int>(blockIdx.x * blockDim.x + threadIdx.x); if (i >= n) return;
        MFO::Kern::Carver c{ mem + lane * static_cast<std::size_t>(i), lane }; Env::ScratchK s = Env::CarveScratch(c, Env::EnvCapsFor(0, v.crossCap));
        out[i] = AnswerShapes(v, kind, q[i], s); if (c.overflow) out[i].w[13] = 1;
    }

    int DevInfo(char* name, int cap) { hipDeviceProp_t p; CK(hipGetDeviceProperties(&p, 0)); std::strncpy(name, p.name, static_cast<std::size_t>(cap) - 1); name[cap - 1] = 0; return 0; }
    int DevLanes() { return g_lanes; }

    int DevPlace(const Env::ViewK& h, const float* avoid) {
        if (g_place) { CK(hipFree(g_place)); CK(hipFree(g_avoid)); CK(hipFree(g_mem)); g_place = nullptr; }
        g_view = h; std::size_t size = 0;
        const auto walk = [&](auto&& each) { each(g_view.verts); each(g_view.tris); each(g_view.doors); each(g_view.walls); each(g_view.weak); each(g_view.walk);
                                             each(g_view.grid.triStart); each(g_view.grid.triItems); each(g_view.grid.wallStart); each(g_view.grid.wallItems); each(g_view.solids.nodes); each(g_view.solids.rows); };
        walk([&](auto& s) { size += (static_cast<std::size_t>(s.count) * sizeof(*s.data) + 15) / 16 * 16; });
        CK(hipMalloc(&g_place, size + 16)); std::size_t at = 0; hipError_t bad = hipSuccess;
        walk([&](auto& s) { const std::size_t n = static_cast<std::size_t>(s.count) * sizeof(*s.data); if (n) { const hipError_t e = hipMemcpy(g_place + at, s.data, n, hipMemcpyHostToDevice); if (e != hipSuccess) bad = e; }
                            s.data = reinterpret_cast<decltype(s.data)>(g_place + at); at += (n + 15) / 16 * 16; });
        CK(bad);
        const int t = h.tris.count; const std::size_t an = static_cast<std::size_t>(t) * kAvoidLists * sizeof(float);
        CK(hipMalloc(&g_avoid, an + 16)); CK(hipMemcpy(g_avoid, avoid, an, hipMemcpyHostToDevice));
        MFO::Kern::Carver need{}; const Env::EnvCaps caps = Env::EnvCapsFor(t, h.crossCap); (void)Env::CarveScratch(need, caps); (void)Env::CarvePath(need, caps);
        g_lane = (need.used + 15) / 16 * 16; g_lanes = static_cast<int>(std::min<std::size_t>(8192, (std::size_t{ 3 } << 30) / g_lane));
        // rays need crossings only: their lanes are cut finer from the same block (DevRun)
        g_memSize = g_lane * static_cast<std::size_t>(g_lanes); CK(hipMalloc(&g_mem, g_memSize)); return 0;
    }

    int DevRun(int kind, const Query* q, int n, Row* out, float* ms) {
        std::size_t lane = g_lane;
        if (kind != kPath) { MFO::Kern::Carver need{}; const Env::EnvCaps caps = Env::EnvCapsFor(0, g_view.crossCap); (void)Env::CarveScratch(need, caps); (void)Env::CarvePath(need, caps); lane = (need.used + 15) / 16 * 16; }
        if (lane * static_cast<std::size_t>(n) > g_memSize) { CK(hipFree(g_mem)); g_memSize = lane * static_cast<std::size_t>(n); CK(hipMalloc(&g_mem, g_memSize)); g_lanes = static_cast<int>(std::min<std::size_t>(8192, g_memSize / g_lane)); }
        if (n > g_qCap) { if (g_q) { CK(hipFree(g_q)); CK(hipFree(g_r)); } CK(hipMalloc(&g_q, static_cast<std::size_t>(n) * sizeof(Query))); CK(hipMalloc(&g_r, static_cast<std::size_t>(n) * sizeof(Row))); g_qCap = n; }
        CK(hipMemcpy(g_q, q, static_cast<std::size_t>(n) * sizeof(Query), hipMemcpyHostToDevice));
        const int block = 64; if (const int e = Timed(kind == kSolid || kind == kFlat ? &KShapes : &KAnswer, (n + block - 1) / block, block, ms, g_view, kind, g_q, n, g_avoid, g_mem, lane, g_r)) return e;
        CK(hipMemcpy(out, g_r, static_cast<std::size_t>(n) * sizeof(Row), hipMemcpyDeviceToHost)); return 0;
    }
}
