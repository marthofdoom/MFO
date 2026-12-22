// tools/gpu/dense/decide_dev.hip -- the dense decision on the card: one wave of 32 lanes a board, its working memory shared (LDS). decide.cpp drives it.
#include "gpu/w1/DevCore.hip.h"
#include "gpu/dense/Dense.h"
#include "gpu/dense/Decide.h"
#include <chrono>
#ifndef DN_WAVES
#define DN_WAVES 1
#endif
namespace Dn {
    __global__ __launch_bounds__(32) __attribute__((amdgpu_waves_per_eu(DN_WAVES))) void kDense(const DTab* t, const u32* list, u32 from, u32 n, Out* out) { __shared__ Work w; if (blockIdx.x >= n) return; const u32 i = from + blockIdx.x; W1::WaveP p{ static_cast<int>(threadIdx.x) }; Decider<W1::WaveP> d(p, *t, list[i], w); d.Run(out[i]); }
    bool RunDecide(const DTab* t, const u32* list, u32 n, Out* out, u32& piece, W1::Launches& l) { return W1::Pieces(n, piece, l, [&](u32 at, u32 c) { kDense<<<c, 32>>>(t, list, at, c, out); }); }
    // An idle card stands at 0 to 80 MHz of 2226, or another program (a game that starts) has it: one board, 0.4 ms at work, took 32 and 108 ms there. This kernel is about 16,000 clocks and
    // nothing else, no load at any clock. 128 of them at a time, 1.8 ms at the working clock, which it reaches in some 30 ms: 60 ms at least and until five in a row pass in 2.5 ms, for 5 s at most: a stall is waited out HERE, so that the limit of 20 ms judges our own launches
    __global__ void kWarm(u32* o, u32 seed) { u32 x = seed + threadIdx.x; for (int i = 0; i < 2000; ++i) x = x * 1664525u + (x >> 13); if (x == 1u && blockIdx.x == 0) *o = x; }
    bool WarmUp() { static u32* o = static_cast<u32*>(W1::CardAlloc(sizeof(u32))); if (!o) return false; const auto now = [] { return std::chrono::steady_clock::now(); }; const auto t0 = now();
        for (int good = 0; now() - t0 < std::chrono::seconds(5);) { const auto t = now(); for (u32 k = 0; k < 128; ++k) kWarm<<<128, 32>>>(o, k); if (hipDeviceSynchronize() != hipSuccess) return false;
            good = now() - t < std::chrono::microseconds(2500) ? good + 1 : 0; if (good >= 5 && now() - t0 > std::chrono::milliseconds(60)) return true; }
        return false; }
    int WorkBytes() { return static_cast<int>(sizeof(Work)); }
}
