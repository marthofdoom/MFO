// tools/gpu/w1/decide_dev.hip -- the dense decision on the card: one wave a board, its working memory shared (LDS). decide.cpp drives it.
#include "gpu/w1/DevCore.hip.h"
#include "gpu/w1/Dense.h"
#include "gpu/w1/Decide.h"
#ifndef W1_WAVES
#define W1_WAVES 1
#endif
namespace W1 {
    __global__ __launch_bounds__(32) __attribute__((amdgpu_waves_per_eu(W1_WAVES))) void kDense(const DTab* t, const u32* list, u32 from, u32 n, Out* out) { __shared__ Work w; if (blockIdx.x >= n) return; const u32 i = from + blockIdx.x; WaveP p{ static_cast<int>(threadIdx.x) }; Decider<WaveP> d(p, *t, list[i], w); d.Run(out[i]); }
    __global__ __launch_bounds__(32) void kPart(const DTab* t, const u32* list, u32 from, u32 n, Out* out, int part) { __shared__ Work w; if (blockIdx.x >= n) return; const u32 i = from + blockIdx.x; WaveP p{ static_cast<int>(threadIdx.x) }; Decider<WaveP> d(p, *t, list[i], w);
        const Kit& K = d.K; const bool casts = K.at[6] > 0; d.Facts(); if (part >= 1) d.Targets(casts); if (part >= 2) { d.Swings(); d.Singles(); } if (part >= 3 && casts) { d.Members(); d.Heals(); } if (part >= 4 && casts) d.Yard(); if (part >= 5 && casts) for (int k = 0; k < K.at[1]; k += 32) { d.Room(); d.template Foes<F::CastOffense>(k, K::Min(32, K.at[1] - k)); }
        if (threadIdx.x == 0) { out[i].n = w.n; out[i].score = w.cut + w.t[0].best + w.t[0].losO + w.m[0].best; } }
    bool RunDecide(const DTab* t, const u32* list, u32 n, Out* out, int part, u32& piece, Launches& l) { return Pieces(n, piece, l, [&](u32 at, u32 c) { if (part < 0) kDense<<<c, 32>>>(t, list, at, c, out); else kPart<<<c, 32>>>(t, list, at, c, out, part); }); }
}
