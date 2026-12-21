// tools/gpu/w1/left_dev.hip -- step 4's two parts on the card: one lane a world (tally), one lane a body (bursts)
#include "gpu/w1/DevCore.hip.h"
#include "gpu/w1/Left.h"
#include "gpu/w1/LeftDev.h"
namespace W1 {
    __global__ void kTally(const LeftIn* in, int n) { const int w = static_cast<int>(blockIdx.x * blockDim.x + threadIdx.x); if (w < n) Tally(*in, w); }
    __global__ void kBursts(const LeftIn* in, int n, double bw) { const int r = static_cast<int>(blockIdx.x * blockDim.x + threadIdx.x); if (r < n) Bursts(*in, r, 4.0, 8.0, bw); }
    bool RunTally(const LeftIn* in, u32 worlds, u32& piece, Launches& l) { return Pieces(worlds, piece, l, [&](u32 at, u32 c) { (void)at; kTally<<<(c + 63) / 64, 64>>>(in, static_cast<int>(c)); }); }
    double g_bw = 0.5; bool RunBursts(const LeftIn* in, u32 rows, u32& piece, Launches& l) { return Pieces(rows, piece, l, [&](u32 at, u32 c) { (void)at; kBursts<<<(c + 63) / 64, 64>>>(in, static_cast<int>(c), g_bw); }); }
}
