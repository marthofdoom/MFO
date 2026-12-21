// tools/gpu/dense/decide_dev.hip -- the dense decision on the card: one wave of 32 lanes a board, its working memory shared (LDS). decide.cpp drives it.
#include "gpu/w1/DevCore.hip.h"
#include "gpu/dense/Dense.h"
#include "gpu/dense/Decide.h"
#ifndef DN_WAVES
#define DN_WAVES 1
#endif
namespace Dn {
    __global__ __launch_bounds__(32) __attribute__((amdgpu_waves_per_eu(DN_WAVES))) void kDense(const DTab* t, const u32* list, u32 from, u32 n, Out* out) { __shared__ Work w; if (blockIdx.x >= n) return; const u32 i = from + blockIdx.x; W1::WaveP p{ static_cast<int>(threadIdx.x) }; Decider<W1::WaveP> d(p, *t, list[i], w); d.Run(out[i]); }
    bool RunDecide(const DTab* t, const u32* list, u32 n, Out* out, u32& piece, W1::Launches& l) { return W1::Pieces(n, piece, l, [&](u32 at, u32 c) { kDense<<<c, 32>>>(t, list, at, c, out); }); }
    int WorkBytes() { return static_cast<int>(sizeof(Work)); }
}
