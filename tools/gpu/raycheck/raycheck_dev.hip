// tools/gpu/raycheck/raycheck_dev.hip -- GPU slice G5a, the device side of the ray check (hipcc --offload-arch=gfx1101). See RayCheck.h.
// One lane one query. A path lane keeps its search memory (EnvCapsFor(T) rows) in global memory; every launch gives a lane fresh list headers.
#include <hip/hip_runtime.h>
#include <algorithm>
#include <cstring>
#include "RayCheck.h"

namespace RayCheck {

    static hipError_t g_err = hipSuccess;
    const char* DevError() { return hipGetErrorString(g_err); }
#define CK(x) do { hipError_t e_ = (x); if (e_ != hipSuccess) { g_err = e_; return static_cast<int>(e_); } } while (0)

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

    int DevInfo(char* name, int cap) { hipDeviceProp_t p; CK(hipGetDeviceProperties(&p, 0)); std::strncpy(name, p.name, static_cast<std::size_t>(cap) - 1); name[cap - 1] = 0; return 0; }
    int DevLanes() { return g_lanes; }

    int DevPlace(const Env::ViewK& h, const float* avoid) {
        if (g_place) { CK(hipFree(g_place)); CK(hipFree(g_avoid)); CK(hipFree(g_mem)); g_place = nullptr; }
        g_view = h; std::size_t size = 0;
        const auto walk = [&](auto&& each) { each(g_view.verts); each(g_view.tris); each(g_view.doors); each(g_view.walls); each(g_view.weak); each(g_view.walk);
                                             each(g_view.grid.triStart); each(g_view.grid.triItems); each(g_view.grid.wallStart); each(g_view.grid.wallItems); };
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
        hipEvent_t e0, e1; CK(hipEventCreate(&e0)); CK(hipEventCreate(&e1)); CK(hipEventRecord(e0));
        const int block = 64; KAnswer<<<(n + block - 1) / block, block>>>(g_view, kind, g_q, n, g_avoid, g_mem, lane, g_r); CK(hipGetLastError());
        CK(hipEventRecord(e1)); CK(hipEventSynchronize(e1)); CK(hipEventElapsedTime(ms, e0, e1)); CK(hipEventDestroy(e0)); CK(hipEventDestroy(e1));
        CK(hipMemcpy(out, g_r, static_cast<std::size_t>(n) * sizeof(Row), hipMemcpyDeviceToHost)); return 0;
    }
}
