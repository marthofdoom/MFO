// tools/gpu/w1/snap_dev.hip -- the dense snapshot on the card (one wave a decider), and the snapshot and the decision back to back. snap.cpp drives it.
#include "gpu/w1/DevCore.hip.h"
#include "gpu/w1/Snap.h"
#include "gpu/w1/SnapDev.h"
namespace W1 {
    __global__ __launch_bounds__(32) void kSnap(const SnapIn* in, u32 from, u32 n) { __shared__ SnapW s; if (blockIdx.x >= n) return; WaveP p{ static_cast<int>(threadIdx.x) }; Snap(p, *in, from + blockIdx.x, s); }
    __global__ __launch_bounds__(32) void kDecide(const DTab* t, u32 from, u32 n, Out* out) { __shared__ Work w; if (blockIdx.x >= n) return; const u32 i = from + blockIdx.x; WaveP p{ static_cast<int>(threadIdx.x) }; Decider<WaveP> d(p, *t, i, w); d.Run(out[i]); }
    bool RunSnap(const SnapIn* in, u32 n, u32& piece, Launches& l) { return Pieces(n, piece, l, [&](u32 at, u32 c) { kSnap<<<c, 32>>>(in, at, c); }); }
    bool RunDecideAll(const DTab* t, u32 n, Out* out, u32& piece, Launches& l) { return Pieces(n, piece, l, [&](u32 at, u32 c) { kDecide<<<c, 32>>>(t, at, c, out); }); }
}
