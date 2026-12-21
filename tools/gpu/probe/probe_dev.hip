// tools/gpu/probe/probe_dev.hip -- G0 / G2 probe, the device side (hipcc --offload-arch=gfx1101). Kernels stay short and bounded: no launch is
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
            case kSin: return sinf(a); case kCos: return cosf(a); case kAtan2: return atan2f(a, b); case kAtan: return atanf(a);
            case kFloor: return floorf(a); case kCeil: return ceilf(a); case kTrunc: return truncf(a); case kAcos: return acosf(a); default: return a / b;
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

    // G2: Philox and InlineVec on the device
    __global__ void KPhilox(std::uint64_t seed, std::uint64_t base, std::uint32_t n, std::uint32_t* out) {
        const std::uint32_t i = blockIdx.x * blockDim.x + threadIdx.x; if (i >= n) return;
        const std::uint64_t c = base + i;
        const K::Philox4 r = K::Draw(seed, static_cast<std::uint32_t>(c & 15u), static_cast<std::uint32_t>((c >> 4) & 7u), c);
        for (int k = 0; k < 4; ++k) out[4ull * i + k] = r.v[k];
    }
    int DevPhilox(std::uint64_t seed, std::uint64_t base, std::uint32_t n, std::uint32_t* out, float* ms) {
        std::uint32_t* d = nullptr; CK(hipMalloc(&d, 16ull * n));
        hipEvent_t e0, e1; CK(hipEventCreate(&e0)); CK(hipEventCreate(&e1));
        CK(hipEventRecord(e0)); KPhilox<<<(n + 255) / 256, 256>>>(seed, base, n, d); CK(hipGetLastError()); CK(hipEventRecord(e1)); CK(hipEventSynchronize(e1));
        CK(hipEventElapsedTime(ms, e0, e1)); CK(hipEventDestroy(e0)); CK(hipEventDestroy(e1));
        CK(hipMemcpy(out, d, 16ull * n, hipMemcpyDeviceToHost)); CK(hipFree(d)); return 0;
    }
    struct KatIn { K::PhiloxKat t[3]; };
    __global__ void KKcoreMisc(KatIn kat, std::uint32_t* katOut, int* vec) {
        if (threadIdx.x != 0) return;
        for (int j = 0; j < 3; ++j) { const K::Philox4 g = K::Philox4x32_10(kat.t[j].ctr, kat.t[j].k0, kat.t[j].k1); for (int k = 0; k < 4; ++k) katOut[4 * j + k] = g.v[k]; }
        MFO::Kern::InlineVec<int, 4> v; int pushed = 0;
        for (int k = 0; k < 5; ++k) pushed |= (v.Push(10 + k) ? 1 : 0) << k;
        int sum = 0; for (int x : v) sum += x;
        vec[0] = v.size(); vec[1] = v.overflow ? 1 : 0; vec[2] = sum; vec[3] = pushed;
        v.Clear(); vec[4] = v.size(); vec[5] = v.overflow ? 1 : 0;
    }
    int DevKcoreMisc(const K::PhiloxKat* kat, std::uint32_t* katOut, int* vec) {
        KatIn in{}; for (int j = 0; j < 3; ++j) in.t[j] = kat[j];
        std::uint32_t* dk = nullptr; int* dv = nullptr; CK(hipMalloc(&dk, 12 * 4)); CK(hipMalloc(&dv, 6 * 4));
        KKcoreMisc<<<1, 64>>>(in, dk, dv); CK(hipGetLastError()); CK(hipDeviceSynchronize());
        CK(hipMemcpy(katOut, dk, 12 * 4, hipMemcpyDeviceToHost)); CK(hipMemcpy(vec, dv, 6 * 4, hipMemcpyDeviceToHost)); CK(hipFree(dk)); CK(hipFree(dv)); return 0;
    }

}
