#pragma once
// tools/gpu/w1/DevCore.hip.h -- the device half's common part: Dev.h's functions, the timed launch, the card's policy (one wave a work item).
#include "gpu/w1/Dev.h"
#include <hip/hip_runtime.h>
#include <algorithm>
#include <cstdio>
namespace W1 {
#define CK(x) do { const hipError_t e_ = (x); if (e_ != hipSuccess) { std::fprintf(stderr, "%s: %s\n", #x, hipGetErrorString(e_)); return false; } } while (0)
    void* CardAlloc(std::size_t n) { void* p = nullptr; return hipMalloc(&p, std::max<std::size_t>(n, 16)) == hipSuccess ? p : nullptr; }
    bool CardPut(void* d, const void* h, std::size_t n) { CK(hipMemcpy(d, h, n, hipMemcpyHostToDevice)); return true; }
    void* CardUp(const void* p, std::size_t n) { void* d = CardAlloc(n); if (d && n && !CardPut(d, p, n)) return nullptr; return d; }
    bool CardDown(void* h, const void* d, std::size_t n) { CK(hipMemcpy(h, d, n, hipMemcpyDeviceToHost)); return true; }
    void CardFree(void* p) { (void)hipFree(p); }
    // work of n items in launches of `piece`, queued together and timed one by one on the card's clock (the host waits once, at the end, as a real
    // pipeline would). The piece is halved for the next group when a launch passed 12 ms; false = a launch over 20 ms (refused: the card draws the desktop) or an error
    template <class Go> static bool Pieces(std::uint32_t n, std::uint32_t& piece, Launches& t, Go&& go) {
        constexpr int kEv = 129; static hipEvent_t ev[kEv]; static bool have = false; if (!have) { have = true; for (auto& e : ev) CK(hipEventCreate(&e)); }
        for (std::uint32_t at = 0; at < n;) { int k = 0; CK(hipEventRecord(ev[0])); std::uint32_t c[kEv];
            while (at < n && k < kEv - 1) { c[k] = std::min(piece, n - at); go(at, c[k]); CK(hipGetLastError()); at += c[k]; CK(hipEventRecord(ev[++k])); }
            CK(hipEventSynchronize(ev[k])); bool halve = false;
            for (int i = 0; i < k; ++i) { float ms = 0; CK(hipEventElapsedTime(&ms, ev[i], ev[i + 1])); t.ms += ms; t.longest = std::max(t.longest, static_cast<double>(ms)); ++t.n; halve |= ms > 12.0f; if (ms > 20.0f) { std::fprintf(stderr, "a launch of %u items took %.1f ms: refused\n", c[i], ms); return false; } }
            if (halve && piece > 64) piece /= 2; }
        return true; }
    // one wave = one work group of 32: Each spreads over the lanes, a barrier is only an order (the lanes go together)
    struct WaveP { int lane;
        template <class Fn> __device__ void Each(int n, Fn&& f) { for (int i = lane; i < n; i += 32) f(i); __syncthreads(); }
        template <class Fn> __device__ void One(Fn&& f) { if (lane == 0) f(); __syncthreads(); }
        __device__ static void Max(float* a, float v) { atomicMax(reinterpret_cast<int*>(a), __float_as_int(v)); }   // the values are >= 0 (or a start of -1): their bits sort as they do
        __device__ static void Min(float* a, float v) { atomicMin(reinterpret_cast<int*>(a), __float_as_int(v)); }
        __device__ static void Or(std::uint32_t* a, std::uint32_t v) { atomicOr(a, v); }
        __device__ static int Take(std::int32_t* a) { return atomicAdd(a, 1); }
    };
}
