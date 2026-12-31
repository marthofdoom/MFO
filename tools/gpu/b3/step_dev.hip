// tools/gpu/b3/step_dev.hip -- StepWorld's remaining parts as kernels, a lane an item, Hide a wave (Step.h, StepGeo.h). step.cpp drives it.
#include "gpu/b3/Launch.h"   // first: the HIP runtime
#include "gpu/b3/StepDev.h"
namespace B3S {
#define STEP(name, IN, OUT) __global__ __launch_bounds__(32) void name(const StepSide S, const IN* in, OUT* out, u32 from, u32 n, bool plant)
#define LANE const u32 b = blockIdx.x * 32u + threadIdx.x; if (b >= n) return; const u32 id = from + b; const bool bad = plant && id % 97 == 0
    STEP(KBody, BodyIn, BodyOut) { LANE; Body(in[id], S.rows, S.par, out[id], bad); }
    STEP(KChoose, ChooseIn, ChooseOut) { LANE; Choose(in[id], S.rows, S.spells, S.par, out[id], bad); }
    STEP(KTally, TallyIn, TallyOut) { LANE; Tally(in[id], S.rows, S.ring + static_cast<std::size_t>(id) * 2 * kRows, out[id], bad); }
    STEP(KBurst, BurstIn, BurstOut) { LANE; Burst(in[id], S.samples, S.par, S.scratch + static_cast<std::size_t>(b) * kBurstMax, out[id], bad); }
    STEP(KAway, AwayIn, AwayOut) { __shared__ float ct[32][B3::kRayMem]; LANE; Away(in[id], S.places[in[id].place], ct[threadIdx.x], out[id], bad); }
    // a wave an item, a candidate a lane
    __global__ __launch_bounds__(32) void KHide(const StepSide S, const HideIn* in, HideOut* out, u32 from, u32 n, bool plant) { __shared__ float ct[32][B3::kRayMem]; __shared__ alignas(8) unsigned char mem[sizeof(HideS)]; HideS& s = *reinterpret_cast<HideS*>(mem); const u32 b = blockIdx.x; if (b >= n) return; const u32 id = from + b; const int i = static_cast<int>(threadIdx.x); const HideIn& q = in[id]; if (i == 0) HideBegin(q, S.rows, s.c); __syncthreads();
        if (s.c.off) { if (i == 0) out[id].have = 0; return; } const int m = HideN(q); if (i < m) { float x = 0, y = 0; const float v = plant && id % 97 == 0 && i < 6 ? 1e30f : HideCand(q, S.rows, S.places[q.place], s.c, i, ct[i], x, y); s.v[i] = v; s.x[i] = x; s.y[i] = y; } __syncthreads(); if (i == 0) HideEnd(m, s, out[id]); }
    bool StepRun(int stage, const StepSide& s, const void* in, int n, void* out, bool plant, u32& piece, B3::Launches& t) {
        return B3::Launched(kStepOf[stage], n, 65536u, piece, t, [&](u32 at, u32 c) { const u32 g = (c + 31) / 32; switch (stage) {
            case pBody: KBody<<<g, 32>>>(s, static_cast<const BodyIn*>(in), static_cast<BodyOut*>(out), at, c, plant); break; case pChoose: KChoose<<<g, 32>>>(s, static_cast<const ChooseIn*>(in), static_cast<ChooseOut*>(out), at, c, plant); break;
            case pTally: KTally<<<g, 32>>>(s, static_cast<const TallyIn*>(in), static_cast<TallyOut*>(out), at, c, plant); break; case pBurst: KBurst<<<g, 32>>>(s, static_cast<const BurstIn*>(in), static_cast<BurstOut*>(out), at, c, plant); break;
            case pAway: KAway<<<g, 32>>>(s, static_cast<const AwayIn*>(in), static_cast<AwayOut*>(out), at, c, plant); break; default: KHide<<<c, 32>>>(s, static_cast<const HideIn*>(in), static_cast<HideOut*>(out), at, c, plant); break; } }); }
}
