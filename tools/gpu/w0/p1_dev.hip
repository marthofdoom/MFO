// tools/gpu/w0/p1_dev.hip -- P1's device half. See P1.h.
#include <hip/hip_runtime.h>
#include "gpu/w0/P1.h"
#include "iaus/kernel/KCatalogue.h"
namespace P1 {
    struct AAdd { __device__ std::uint32_t operator()(std::uint32_t* p, std::uint32_t v) const { return atomicAdd(p, v); } };
    __global__ void kMega(const Job* j, std::uint32_t from, std::uint32_t n) { const std::uint32_t i = blockIdx.x * blockDim.x + threadIdx.x; if (i < n) Mega(*j, from + i); }
    __global__ void kPrep(const Job* j, std::uint32_t from, std::uint32_t n, bool yards) { const std::uint32_t i = blockIdx.x * blockDim.x + threadIdx.x; if (i < n) Prep(*j, from + i, yards, AAdd{}); }
    // queues are walked end to end: lane i of the launch is row i of the queues laid one after another (a kind starts on a multiple of 32: a wave holds one kind)
    __device__ inline bool At(const std::uint32_t* q, const std::uint32_t* n, int kinds, std::uint32_t cap, std::uint32_t i, std::uint32_t& slot) {
        for (int k = 0; k < kinds; ++k) { const std::uint32_t r = (n[k] + 31u) / 32u * 32u; if (i < r) { if (i >= n[k]) return false; slot = q[static_cast<std::size_t>(k) * cap + i]; return true; } i -= r; } return false; }
    struct AMax { __device__ void operator()(float* p, float v) const { atomicMax(reinterpret_cast<int*>(p), __float_as_int(v)); } };   // both positive: the order of the bits is the order of the values
    __global__ void kYard1(const Job* j, std::uint32_t from) { const std::uint32_t i = from + blockIdx.x * blockDim.x + threadIdx.x; if (i < *j->yardN) Yard(*j, j->yards[j->yardQ[i]], AMax{}); }
    __global__ void kGen(const Job* j, std::uint32_t from, bool fused) { const std::uint32_t i = from + blockIdx.x * blockDim.x + threadIdx.x; std::uint32_t s; if (!At(j->kindQ, j->kindN, kKinds, j->slots, i, s)) return;
        const ItemK it = j->items[s]; const bool ok = Gen(*j, it); if (ok) { if (fused) ScoreOne(*j, it.slot); else ToFam(*j, it.slot, j->cands[it.slot].family, AAdd{}); } }
    __global__ void kScore(const Job* j, std::uint32_t from) { const std::uint32_t i = from + blockIdx.x * blockDim.x + threadIdx.x; std::uint32_t s; if (At(j->famQ, j->famN, kFam, j->slots, i, s)) ScoreOne(*j, s); }
    __global__ void kPick(const Job* j, std::uint32_t from, std::uint32_t n, bool topk) { const std::uint32_t i = blockIdx.x * blockDim.x + threadIdx.x; if (i < n) Pick(*j, from + i, topk); }
    static Tab* g_tab; static Job* g_job;
#define CK(x) do { const hipError_t e_ = (x); if (e_ != hipSuccess) { std::fprintf(stderr, "%s: %s\n", #x, hipGetErrorString(e_)); return 1; } } while (0)
    void* DevAlloc(std::size_t n) { void* p = nullptr; return hipMalloc(&p, n) == hipSuccess ? p : nullptr; } void DevFree(void* p) { hipFree(p); }
    int DevPut(void* a, const void* b, std::size_t n) { CK(hipMemcpy(a, b, n, hipMemcpyHostToDevice)); return 0; } int DevGet(void* a, const void* b, std::size_t n) { CK(hipMemcpy(a, b, n, hipMemcpyDeviceToHost)); return 0; }
    template <class T> static T* Up(const T* p, std::size_t n) { T* d = static_cast<T*>(DevAlloc(sizeof(T) * std::max<std::size_t>(n, 1))); if (d && n) DevPut(d, p, sizeof(T) * n); return d; }
    int DevInit(const void* arena, std::size_t bytes, const BoardK* boards, std::size_t n, const CoolRow* cool, std::size_t nCool, const std::uint32_t* coolAt, const Tab& h, const Tuning& T, unsigned char** devArena) {
        CK(hipDeviceSetLimit(hipLimitStackSize, 32768)); (void)bytes; (void)arena; Tab t = h; t.boards = Up(boards, n); t.cool = Up(cool, nCool); t.coolAt = Up(coolAt, n + 1);
        t.tv.curve = Up(T.curve.data(), T.curve.size()); t.tv.actionWeight = Up(T.actionWeight.data(), T.actionWeight.size()); t.tv.focus = Up(T.focus.data(), T.focus.size());
        t.sets.uses = Up(Kernel::kSetTable.uses, Kernel::kSetUses); t.sets.rows = Up(Kernel::kSetTable.rows, Kernel::kSetRows); g_tab = Up(&t, 1); g_job = static_cast<Job*>(DevAlloc(sizeof(Job))); (void)devArena; return 0; }
    int DevRun(Job j, std::uint32_t lanes, Form form, Times& t) {
        j.tab = g_tab; CK(hipMemcpy(g_job, &j, sizeof j, hipMemcpyHostToDevice)); static hipEvent_t ev[2]; static bool have = false; if (!have) { have = true; CK(hipEventCreate(&ev[0])); CK(hipEventCreate(&ev[1])); }
        t = Times{}; std::uint32_t q[kFam + kKinds] = {}; const auto up = [](std::uint32_t n) { return std::max(1u, (n + 127u) / 128u); };
        const auto timed = [&](int s, auto&& go) { CK(hipEventRecord(ev[0])); go(); CK(hipEventRecord(ev[1])); CK(hipEventSynchronize(ev[1])); float ms = 0; CK(hipEventElapsedTime(&ms, ev[0], ev[1])); t.stage[s] += ms; t.ms += ms; t.longest = std::max(t.longest, static_cast<double>(ms)); ++t.launches; CK(hipGetLastError()); return 0; };
        if (form == kMegaForm) { static std::uint32_t step = 512; for (std::uint32_t at = 0; at < lanes;) { const std::uint32_t n = std::min(step, lanes - at); const double b4 = t.ms; if (timed(0, [&] { kMega<<<up(n), 128>>>(g_job, at, n); })) return 1; at += n; if (t.ms - b4 > 12.0 && step > 512) step /= 2; } return 0; }
        CK(hipMemset(j.kindN, 0, sizeof(std::uint32_t) * kKinds)); CK(hipMemset(j.yardN, 0, sizeof(std::uint32_t))); CK(hipMemset(j.famN, 0, sizeof(std::uint32_t) * kFam));
        const auto sum = [&](const std::uint32_t* from, int kinds) { hipMemcpy(q, from, sizeof(std::uint32_t) * kinds, hipMemcpyDeviceToHost); std::uint32_t n = 0; for (int k = 0; k < kinds; ++k) n += (q[k] + 31u) / 32u * 32u; return n; };
        // a launch stays under about 10 ms: the card draws the desktop
        const auto pieces = [&](int st, std::uint32_t n, std::uint32_t piece, auto&& go) { for (std::uint32_t at = 0; at < n; at += piece) if (timed(st, [&] { go(at, std::min(piece, n - at)); })) return 1; return 0; };
        if (pieces(0, lanes, 16384, [&](std::uint32_t at, std::uint32_t n) { kPrep<<<up(n), 128>>>(g_job, at, n, form >= kYards); })) return 1;
        if (form >= kYards && pieces(4, t.yards = sum(j.yardN, 1), 262144, [&](std::uint32_t at, std::uint32_t n) { kYard1<<<up(n), 128>>>(g_job, at); })) return 1;
        if (pieces(1, t.items = sum(j.kindN, kKinds), 262144, [&](std::uint32_t at, std::uint32_t n) { kGen<<<up(n), 128>>>(g_job, at, form == kFused); })) return 1;
        if (pieces(2, t.scored = sum(j.famN, kFam), 524288, [&](std::uint32_t at, std::uint32_t n) { kScore<<<up(n), 128>>>(g_job, at); })) return 1;
        return pieces(3, lanes, 16384, [&](std::uint32_t at, std::uint32_t n) { kPick<<<up(n), 128>>>(g_job, at, n, form == kYardsTop); });
    }
}
