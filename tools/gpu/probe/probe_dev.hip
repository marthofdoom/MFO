// tools/gpu/probe/probe_dev.hip -- G0 probe, the device side (hipcc --offload-arch=gfx1101). Kernels stay short and bounded: no launch is
// meant to run past about 20 ms (gpu-sim-plan.md trap 8: this GPU drives the desktop). The host side is probe_host.cpp.
#include <hip/hip_runtime.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>
#include "Probe.h"

namespace Probe {

    static hipError_t g_err = hipSuccess;
    const char* DevError() { return hipGetErrorString(g_err); }
#define CK(x) do { hipError_t e_ = (x); if (e_ != hipSuccess) { g_err = e_; return static_cast<int>(e_); } } while (0)

    int DevInfoGet(DevInfo* o) {
        hipDeviceProp_t p; CK(hipGetDeviceProperties(&p, 0));
        std::memset(o, 0, sizeof *o); std::strncpy(o->name, p.name, sizeof o->name - 1); std::strncpy(o->arch, p.gcnArchName, sizeof o->arch - 1);
        o->cus = p.multiProcessorCount; o->mem = p.totalGlobalMem; o->clockKHz = p.clockRate;
        CK(hipRuntimeGetVersion(&o->runtime)); CK(hipDriverGetVersion(&o->driver)); return 0;
    }

    __global__ void KHello(int* o) { o[threadIdx.x] = static_cast<int>(threadIdx.x) * 3 + 1; }
    int DevHello(int* ok) {
        int* d = nullptr; CK(hipMalloc(&d, 64 * sizeof(int))); KHello<<<1, 64>>>(d); CK(hipGetLastError()); CK(hipDeviceSynchronize());
        int h[64]; CK(hipMemcpy(h, d, sizeof h, hipMemcpyDeviceToHost)); CK(hipFree(d));
        *ok = 1; for (int i = 0; i < 64; ++i) if (h[i] != i * 3 + 1) *ok = 0; return 0;
    }

    __device__ inline float Native(int fn, float a, float b) {
        switch (fn) {
            case kSqrt: return sqrtf(a); case kHypot: return hypotf(a, b); case kExp: return expf(a); case kLog: return logf(a); case kPow: return powf(a, b);
            case kSin: return sinf(a); case kCos: return cosf(a); case kAtan2: return atan2f(a, b); case kAtan: return atanf(a); default: return a / b;
        }
    }
    __global__ void KKmath(int fn, std::uint64_t base, std::uint32_t n, std::uint32_t* outK, std::uint32_t* outN) {
        const std::uint32_t i = blockIdx.x * blockDim.x + threadIdx.x; if (i >= n) return;
        float a, b; bool dom; Input(fn, base + i, a, b, dom);
        outK[i] = K::Bits(Eval(fn, a, b)); outN[i] = K::Bits(Native(fn, a, b));
    }
    __global__ void KKrate(int fn, std::uint32_t n, std::uint32_t* sink) {
        const std::uint32_t i = blockIdx.x * blockDim.x + threadIdx.x; if (i >= n) return;
        float a, b; bool dom; Input(fn, i, a, b, dom);
        const std::uint32_t r = K::Bits(Eval(fn, a, b)); if (r == 0x12345678u) sink[0] = r;   // keeps the work alive, never true in practice
    }
    static std::uint32_t *g_k = nullptr, *g_n = nullptr; static std::uint32_t g_cap = 0;
    int DevKmath(int fn, std::uint64_t base, std::uint32_t n, std::uint32_t* outK, std::uint32_t* outNative, float* ms) {
        if (n > g_cap) { if (g_k) { CK(hipFree(g_k)); CK(hipFree(g_n)); } CK(hipMalloc(&g_k, n * 4ull)); CK(hipMalloc(&g_n, n * 4ull)); g_cap = n; }
        hipEvent_t e0, e1; CK(hipEventCreate(&e0)); CK(hipEventCreate(&e1));
        CK(hipEventRecord(e0)); KKmath<<<(n + 255) / 256, 256>>>(fn, base, n, g_k, g_n); CK(hipGetLastError()); CK(hipEventRecord(e1)); CK(hipEventSynchronize(e1));
        CK(hipEventElapsedTime(ms, e0, e1)); CK(hipEventDestroy(e0)); CK(hipEventDestroy(e1));
        CK(hipMemcpy(outK, g_k, n * 4ull, hipMemcpyDeviceToHost)); CK(hipMemcpy(outNative, g_n, n * 4ull, hipMemcpyDeviceToHost)); return 0;
    }
    int DevKmathRate(int fn, std::uint32_t n, int reps, float* ms) {
        std::uint32_t* s = nullptr; CK(hipMalloc(&s, 4));
        hipEvent_t e0, e1; CK(hipEventCreate(&e0)); CK(hipEventCreate(&e1)); float tot = 0;
        for (int r = 0; r < reps; ++r) { float m = 0; CK(hipEventRecord(e0)); KKrate<<<(n + 255) / 256, 256>>>(fn, n, s); CK(hipGetLastError()); CK(hipEventRecord(e1)); CK(hipEventSynchronize(e1)); CK(hipEventElapsedTime(&m, e0, e1)); tot += m; }
        *ms = tot; CK(hipEventDestroy(e0)); CK(hipEventDestroy(e1)); CK(hipFree(s)); return 0;
    }

    // (c) peak multiply-add rate: 8 independent chains a lane, fma written explicitly (the contract flag is off)
    template <class T> __global__ void KFlops(T* out, int iters, T m) {
        T a0 = threadIdx.x, a1 = a0 + 1, a2 = a0 + 2, a3 = a0 + 3, a4 = a0 + 4, a5 = a0 + 5, a6 = a0 + 6, a7 = a0 + 7; const T c = 0.5;
        for (int i = 0; i < iters; ++i) { a0 = fma(a0, m, c); a1 = fma(a1, m, c); a2 = fma(a2, m, c); a3 = fma(a3, m, c); a4 = fma(a4, m, c); a5 = fma(a5, m, c); a6 = fma(a6, m, c); a7 = fma(a7, m, c); }
        const T s = a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7; if (s == static_cast<T>(-1.2345)) out[0] = s;
    }
    int DevFlops(int dbl, double* gflops, float* ms) {
        const int blocks = 4096, threads = 256; const int iters = dbl ? 256 : 4096;   // each launch well under 20 ms
        void* out = nullptr; CK(hipMalloc(&out, 16));
        hipEvent_t e0, e1; CK(hipEventCreate(&e0)); CK(hipEventCreate(&e1)); float best = 1e30f;
        for (int r = 0; r < 6; ++r) { float m = 0; CK(hipEventRecord(e0));
            if (dbl) KFlops<double><<<blocks, threads>>>(static_cast<double*>(out), iters, 0.999999); else KFlops<float><<<blocks, threads>>>(static_cast<float*>(out), iters, 0.999999f);
            CK(hipGetLastError()); CK(hipEventRecord(e1)); CK(hipEventSynchronize(e1)); CK(hipEventElapsedTime(&m, e0, e1)); if (r > 0) best = std::min(best, m); }
        *ms = best; *gflops = 2.0 * 8.0 * double(blocks) * threads * iters / (best * 1e-3) / 1e9;
        CK(hipEventDestroy(e0)); CK(hipEventDestroy(e1)); CK(hipFree(out)); return 0;
    }
    __global__ void KEmpty() {}
    int DevLaunchLatency(int n, double* meanUs, double* p99Us, double* maxUs) {
        std::vector<double> us; us.reserve(n);
        KEmpty<<<1, 64>>>(); CK(hipDeviceSynchronize());
        for (int i = 0; i < n; ++i) { const auto t0 = std::chrono::steady_clock::now(); KEmpty<<<1, 64>>>(); CK(hipGetLastError()); CK(hipDeviceSynchronize());
            us.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count()); }
        double s = 0; for (double v : us) s += v; *meanUs = s / n; std::sort(us.begin(), us.end()); *p99Us = us[static_cast<std::size_t>(n * 0.99)]; *maxUs = us.back(); return 0;
    }
    __global__ void KSpin(std::uint32_t loops, float* out) {
        float x = threadIdx.x * 1e-3f; for (std::uint32_t i = 0; i < loops; ++i) x = x * 0.9999f + 1e-4f;
        if (x == -1.0f) out[0] = x;
    }
    int DevSpin(std::uint32_t loops, float* ms) {
        static float* o = nullptr; if (!o) CK(hipMalloc(&o, 4));
        hipEvent_t e0, e1; CK(hipEventCreate(&e0)); CK(hipEventCreate(&e1));
        CK(hipEventRecord(e0)); KSpin<<<2048, 256>>>(loops, o); CK(hipGetLastError()); CK(hipEventRecord(e1)); CK(hipEventSynchronize(e1)); CK(hipEventElapsedTime(ms, e0, e1));
        CK(hipEventDestroy(e0)); CK(hipEventDestroy(e1)); return 0;
    }

    // (d) one place on the device
    static RK::View g_view{}; static std::vector<void*> g_bufs;
    template <class T> static int Up(const T* h, std::size_t n, const T** d) {
        if (!n) { *d = nullptr; return 0; } void* p = nullptr; CK(hipMalloc(&p, n * sizeof(T))); CK(hipMemcpy(p, h, n * sizeof(T), hipMemcpyHostToDevice)); g_bufs.push_back(p); *d = static_cast<const T*>(p); return 0;
    }
    void DevRaysFree() { for (void* p : g_bufs) (void)hipFree(p); g_bufs.clear(); g_view = RK::View{}; }
    int DevRaysLoad(const HostView& v) {
        DevRaysFree(); RK::View d{}; int r;
        const std::size_t cells = static_cast<std::size_t>(v.nx) * static_cast<std::size_t>(v.ny);
        if ((r = Up(v.verts, v.nVerts, &d.verts)) || (r = Up(v.tris, v.nTris, &d.tris)) || (r = Up(v.doors, v.nDoors, &d.doors)) || (r = Up(v.walls, v.nWalls, &d.walls))) return r;
        if ((r = Up(v.triStart, cells + 1, &d.g.triStart)) || (r = Up(v.triItems, v.nTriItems, &d.g.triItems)) || (r = Up(v.wallStart, cells + 1, &d.g.wallStart)) || (r = Up(v.wallItems, v.nWallItems, &d.g.wallItems))) return r;
        d.nDoors = v.nDoors; d.nWalls = v.nWalls; d.g.x0 = v.x0; d.g.y0 = v.y0; d.g.cell = v.cell; d.g.nx = v.nx; d.g.ny = v.ny; d.interior = v.interior; g_view = d; return 0;
    }
    __global__ void KRays(RK::View v, const RK::V3* from, const RK::V3* to, const float* margin, int n, RK::Tuning t, RK::Sight* out) {
        const int i = blockIdx.x * blockDim.x + threadIdx.x; if (i >= n) return;
        out[i] = RK::CastRay(v, from[i], to[i], t, margin[i]);
    }
    __global__ void KNearest(RK::View v, const RK::V3* p, const float* maxD, int n, std::int32_t* tri, RK::V3* on) {
        const int i = blockIdx.x * blockDim.x + threadIdx.x; if (i >= n) return;
        RK::V3 o{ 0, 0, 0 }; tri[i] = RK::NearestTri(v, p[i], maxD[i], o); on[i] = o;
    }
    // Chunks of at most kChunk rays a launch, each timed by events (the kernel time is summed into *ms; the copies are not in it).
    static constexpr int kChunk = 1 << 17;
    int DevRays(const RK::V3* from, const RK::V3* to, const float* margin, int n, const RK::Tuning& t, RK::Sight* out, float* ms) {
        RK::V3 *df, *dt; float* dm; RK::Sight* ds;
        CK(hipMalloc(&df, n * sizeof(RK::V3))); CK(hipMalloc(&dt, n * sizeof(RK::V3))); CK(hipMalloc(&dm, n * sizeof(float))); CK(hipMalloc(&ds, n * sizeof(RK::Sight)));
        CK(hipMemcpy(df, from, n * sizeof(RK::V3), hipMemcpyHostToDevice)); CK(hipMemcpy(dt, to, n * sizeof(RK::V3), hipMemcpyHostToDevice)); CK(hipMemcpy(dm, margin, n * sizeof(float), hipMemcpyHostToDevice));
        hipEvent_t e0, e1; CK(hipEventCreate(&e0)); CK(hipEventCreate(&e1)); float tot = 0;
        for (int at = 0; at < n; at += kChunk) { const int m = std::min(kChunk, n - at); float k = 0;
            CK(hipEventRecord(e0)); KRays<<<(m + 127) / 128, 128>>>(g_view, df + at, dt + at, dm + at, m, t, ds + at); CK(hipGetLastError()); CK(hipEventRecord(e1)); CK(hipEventSynchronize(e1)); CK(hipEventElapsedTime(&k, e0, e1)); tot += k; }
        *ms = tot; CK(hipMemcpy(out, ds, n * sizeof(RK::Sight), hipMemcpyDeviceToHost));
        CK(hipEventDestroy(e0)); CK(hipEventDestroy(e1)); CK(hipFree(df)); CK(hipFree(dt)); CK(hipFree(dm)); CK(hipFree(ds)); return 0;
    }
    int DevNearest(const RK::V3* p, const float* maxD, int n, std::int32_t* tri, RK::V3* on, float* ms) {
        RK::V3 *dp, *don; float* dm; std::int32_t* dtri;
        CK(hipMalloc(&dp, n * sizeof(RK::V3))); CK(hipMalloc(&don, n * sizeof(RK::V3))); CK(hipMalloc(&dm, n * sizeof(float))); CK(hipMalloc(&dtri, n * sizeof(std::int32_t)));
        CK(hipMemcpy(dp, p, n * sizeof(RK::V3), hipMemcpyHostToDevice)); CK(hipMemcpy(dm, maxD, n * sizeof(float), hipMemcpyHostToDevice));
        hipEvent_t e0, e1; CK(hipEventCreate(&e0)); CK(hipEventCreate(&e1)); float tot = 0;
        for (int at = 0; at < n; at += kChunk) { const int m = std::min(kChunk, n - at); float k = 0;
            CK(hipEventRecord(e0)); KNearest<<<(m + 127) / 128, 128>>>(g_view, dp + at, dm + at, m, dtri + at, don + at); CK(hipGetLastError()); CK(hipEventRecord(e1)); CK(hipEventSynchronize(e1)); CK(hipEventElapsedTime(&k, e0, e1)); tot += k; }
        *ms = tot; CK(hipMemcpy(tri, dtri, n * sizeof(std::int32_t), hipMemcpyDeviceToHost)); CK(hipMemcpy(on, don, n * sizeof(RK::V3), hipMemcpyDeviceToHost));
        CK(hipEventDestroy(e0)); CK(hipEventDestroy(e1)); CK(hipFree(dp)); CK(hipFree(don)); CK(hipFree(dm)); CK(hipFree(dtri)); return 0;
    }

}
