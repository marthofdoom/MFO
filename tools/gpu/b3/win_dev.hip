// tools/gpu/b3/win_dev.hip -- the window's stages as kernels: a wave a window, member or unit, or a lane an item. win.cpp drives it.
#include <hip/hip_runtime.h>
#include "gpu/b3/WinDev.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
namespace B3 {
#define CK(x) do { const hipError_t e_ = (x); if (e_ != hipSuccess) { std::fprintf(stderr, "%s: %s\n", #x, hipGetErrorString(e_)); return false; } } while (0)
    void* CardAlloc(std::size_t n) { void* p = nullptr; return hipMalloc(&p, std::max<std::size_t>(n, 16)) == hipSuccess ? p : nullptr; }
    bool CardPut(void* d, const void* h, std::size_t n) { CK(hipMemcpy(d, h, n, hipMemcpyHostToDevice)); return true; }
    bool CardGet(void* h, const void* d, std::size_t n) { CK(hipMemcpy(h, d, n, hipMemcpyDeviceToHost)); return true; }
    void CardFree(void* p) { (void)hipFree(p); }
    double CardFreeGB() { std::size_t a = 0, b = 0; (void)hipMemGetInfo(&a, &b); return static_cast<double>(a) / 1e9; }
    struct WaveP { int lane;
        template <class Fn> __device__ void Each(int n, Fn&& f) { for (int i = lane; i < n; i += 32) f(i); __syncthreads(); }
        template <class Fn> __device__ void While(int n, Fn&& f) { for (int i = lane; i < n; i += 32) if (!f(i)) break; __syncthreads(); }
        template <class Fn> __device__ void One(Fn&& f) { if (lane == 0) f(); __syncthreads(); }
        __device__ static int Slot(int j) { return j & 31; }
        __device__ static int Take(i32* a) { return atomicAdd(a, 1); } __device__ static u32 TakeU(u32* a) { return atomicAdd(a, 1u); }
        __device__ static void Or(u32* a, u32 v) { atomicOr(a, v); } __device__ static void Or64(u64* a, u64 v) { atomicOr(reinterpret_cast<unsigned long long*>(a), static_cast<unsigned long long>(v)); }
        __device__ static void Max(float* a, float v) { atomicMax(reinterpret_cast<int*>(a), __float_as_int(v)); }   // at least 0, or a start of -1: the bits sort as the numbers do
        __device__ static void Max(i32* a, i32 v) { atomicMax(a, v); } __device__ static void Min(i32* a, i32 v) { atomicMin(a, v); } __device__ static void MinU(u32* a, u32 v) { atomicMin(a, v); }
    };
#define KERNEL(name, ...) __global__ __launch_bounds__(32) void name(const WinK* W, const PlaceD* PL, __VA_ARGS__, u32 from, u32 n, bool plant)
#define UNIT const u32 b = blockIdx.x; if (b >= n) return; const u32 id = from + b; WaveP p{ static_cast<int>(threadIdx.x) }
#define ITEM const u32 b = blockIdx.x * 32u + threadIdx.x; if (b >= n) return; const u32 id = from + b
    KERNEL(KFreeze, FreezeO* out) { __shared__ FreezeO s; UNIT; const WinK& w = W[id]; Freeze(p, w, PL[w.place], s, out[id], plant && id % 97 == 0); }
    KERNEL(KExits, const ExitIn* in, ExitO* out) { __shared__ ExitS s; UNIT; const ExitIn q = in[id]; const WinK& w = W[q.w]; Exits(p, w, PL[w.place], q.m, s, out[id], plant && id % 97 == 0); }
    KERNEL(KReach, const ReachIn* in, ReachO* out) { ITEM; const ReachIn q = in[id]; const WinK& w = W[q.w]; ReachO o; Reach(w, PL[w.place], q, o); if (plant && id % 97 == 0) o.narrow = 1.0f; out[id] = o; }
    KERNEL(KGen, const GenIn* in, GenO* out) { __shared__ GenS s; UNIT; const GenIn q = in[id]; const WinK& w = W[q.w]; Gen(p, w, PL[w.place], q, s, out[id], plant && id % 97 == 0); }
    KERNEL(KPool, PoolO* out) { __shared__ PoolS s; UNIT; const WinK& w = W[id]; Pool(p, w, PL[w.place], s, out[id], plant && id % 97 == 0); }
    KERNEL(KOffer, const OfferIn* in, u32* out) { __shared__ float ct[32][kC]; ITEM; const OfferIn q = in[id]; const WinK& w = W[q.w]; out[id] = Offer(w, PL[w.place], q, ct[threadIdx.x], plant && id % 97 == 0); }
    KERNEL(KRoute, const RouteIn* in, RouteO* out) { __shared__ RouteS s[32]; ITEM; const RouteIn q = in[id]; const WinK& w = W[q.w]; RouteO& o = out[id]; Route(w, PL[w.place], q, s[threadIdx.x], o, plant && id % 97 == 0); }
    KERNEL(KAsks, AskO* out) { __shared__ AskS s; UNIT; Asks(p, W[id], s, out[id], plant && id % 97 == 0); }
    KERNEL(KLook, const LookIn* in, u8* out) { __shared__ float ct[32][kC]; ITEM; const LookIn q = in[id]; const WinK& w = W[q.w]; const u8 r = Look(PL[w.place], w.asks[q.a], ct[threadIdx.x]); out[id] = plant && id % 97 == 0 ? static_cast<u8>(r ^ 1u) : r; }
    KERNEL(KAnswer, AnswerO* out) { __shared__ AnswerS s; UNIT; Answer(p, W[id], s, out[id], plant && id % 97 == 0); }
    KERNEL(KClose, Trip* room, CloseO* out) { __shared__ CloseS s; UNIT; Close(p, W[id], s, room + static_cast<std::size_t>(b) * kTrip, out[id], plant && id % 97 == 0); }

    std::size_t InBytes(int s) { switch (s) { case sExits: return sizeof(ExitIn); case sReach: return sizeof(ReachIn); case sGen: return sizeof(GenIn); case sOffer: return sizeof(OfferIn); case sRoute: return sizeof(RouteIn); case sLook: return sizeof(LookIn); default: return 0; } }
    std::size_t OutBytes(int s) { switch (s) { case sFreeze: return sizeof(FreezeO); case sExits: return sizeof(ExitO); case sReach: return sizeof(ReachO); case sGen: return sizeof(GenO); case sPool: return sizeof(PoolO); case sOffer: return 4; case sRoute: return sizeof(RouteO); case sAsks: return sizeof(AskO); case sLook: return 1; case sAnswer: return sizeof(AnswerO); default: return sizeof(CloseO); } }
    static void Go(int s, const WinK* W, const PlaceD* PL, const void* in, void* out, Trip* room, u32 at, u32 c, bool plant) {
        const u32 g = (c + 31) / 32; switch (s) {
        case sFreeze: KFreeze<<<c, 32>>>(W, PL, static_cast<FreezeO*>(out), at, c, plant); break; case sExits: KExits<<<c, 32>>>(W, PL, static_cast<const ExitIn*>(in), static_cast<ExitO*>(out), at, c, plant); break;
        case sReach: KReach<<<g, 32>>>(W, PL, static_cast<const ReachIn*>(in), static_cast<ReachO*>(out), at, c, plant); break; case sGen: KGen<<<c, 32>>>(W, PL, static_cast<const GenIn*>(in), static_cast<GenO*>(out), at, c, plant); break;
        case sPool: KPool<<<c, 32>>>(W, PL, static_cast<PoolO*>(out), at, c, plant); break; case sOffer: KOffer<<<g, 32>>>(W, PL, static_cast<const OfferIn*>(in), static_cast<u32*>(out), at, c, plant); break;
        case sRoute: KRoute<<<g, 32>>>(W, PL, static_cast<const RouteIn*>(in), static_cast<RouteO*>(out), at, c, plant); break; case sAsks: KAsks<<<c, 32>>>(W, PL, static_cast<AskO*>(out), at, c, plant); break;
        case sLook: KLook<<<g, 32>>>(W, PL, static_cast<const LookIn*>(in), static_cast<u8*>(out), at, c, plant); break; case sAnswer: KAnswer<<<c, 32>>>(W, PL, static_cast<AnswerO*>(out), at, c, plant); break;
        case sClose: KClose<<<c, 32>>>(W, PL, room, static_cast<CloseO*>(out), at, c, plant); break; default: break; } }
    bool CardRun(int stage, const WinK* w, const PlaceD* places, const void* in, int n, void* out, Trip* room, bool plant, u32& piece, Launches& t) {
        constexpr int kEv = 65; static hipEvent_t ev[kEv]; static bool have = false; if (!have) { have = true; for (auto& e : ev) CK(hipEventCreate(&e)); } const u32 cap = stage == sClose ? 4096u : 1u << 18;   // Close: the room holds so many windows at once
        static double sent[kEv]; const auto now = [] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
        for (u32 at = 0; at < static_cast<u32>(n);) { int k = 0; const int most = piece < cap && t.longest < 4.0 ? 1 : kEv - 1; CK(hipEventRecord(ev[0])); sent[0] = now();   // while it grows: one launch, looked at, before a larger one
            while (at < static_cast<u32>(n) && k < most) { const u32 c = std::min(piece, static_cast<u32>(n) - at); Go(stage, w, places, in, out, room, at, c, plant); CK(hipGetLastError()); at += c; CK(hipEventRecord(ev[++k])); sent[k] = now(); }
            CK(hipEventSynchronize(ev[k])); float worst = 0; for (int i = 0; i < k; ++i) { float ms = 0; CK(hipEventElapsedTime(&ms, ev[i], ev[i + 1])); t.ms += ms; ++t.n; worst = std::max(worst, ms); } t.longest = std::max(t.longest, static_cast<double>(worst));
            if (worst > 20.0f) { for (int i = 0; i < k; ++i) { float ms = 0; CK(hipEventElapsedTime(&ms, ev[i], ev[i + 1])); std::fprintf(stderr, "  launch %d of %d: %.3f ms between its events, the host took %.3f ms to submit it\n", i, k, ms, sent[i + 1] - sent[i]); } std::fprintf(stderr, "%s: a launch of %u took %.1f ms: refused\n", kStageOf[stage], piece, worst); return false; } if (worst > 12.0f && piece > 64) piece /= 2; else if (worst < 4.0f && piece < cap) piece = std::min(cap, piece * 2); }
        return true; }
}
