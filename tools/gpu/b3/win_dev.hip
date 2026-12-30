// tools/gpu/b3/win_dev.hip -- the window's stages as kernels: a wave a window, member or unit, or a lane an item. win.cpp drives it.
#include "gpu/b3/Launch.h"   // first: the HIP runtime
#include "gpu/b3/WinDev.h"
namespace B3 {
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
    KERNEL(KReach, const ReachIn* in, ReachO* out, unsigned char* lanes, MV::PathFact* facts) { ITEM; const ReachIn q = in[id]; const WinK& w = W[q.w]; Reach(w, PL[w.place], q, *reinterpret_cast<LaneK*>(lanes + static_cast<std::size_t>(b) * LaneRoom()), facts[b], out[id], plant && id % 97 == 0); }
    KERNEL(KGen, const GenIn* in, GenO* out) { __shared__ GenS s; UNIT; const GenIn q = in[id]; const WinK& w = W[q.w]; Gen(p, w, PL[w.place], q, s, out[id], plant && id % 97 == 0); }
    KERNEL(KPool, PoolO* out) { __shared__ PoolS s; UNIT; const WinK& w = W[id]; Pool(p, w, PL[w.place], s, out[id], plant && id % 97 == 0); }
    KERNEL(KOffer, const OfferIn* in, u32* out) { __shared__ float ct[32][kRayMem]; ITEM; const OfferIn q = in[id]; const WinK& w = W[q.w]; out[id] = Offer(w, PL[w.place], q, ct[threadIdx.x], plant && id % 97 == 0); }
    KERNEL(KRoute, const RouteIn* in, RouteO* out, unsigned char* lanes) { __shared__ float ct[32][kRayMem]; ITEM; const RouteIn q = in[id]; const WinK& w = W[q.w]; Route(w, PL[w.place], q, *reinterpret_cast<LaneK*>(lanes + static_cast<std::size_t>(b) * LaneRoom()), ct[threadIdx.x], out[id], plant && id % 97 == 0); }
    __global__ __launch_bounds__(32) void KLanes(unsigned char* lanes, u32 n) { const u32 b = blockIdx.x * 32u + threadIdx.x; if (b < n) LaneInit(lanes + static_cast<std::size_t>(b) * LaneRoom()); }
    static unsigned char* g_lanes; static MV::PathFact* g_facts;
    bool CardLanes() { g_lanes = static_cast<unsigned char*>(CardAlloc(static_cast<std::size_t>(kLanes) * LaneRoom())); g_facts = static_cast<MV::PathFact*>(CardAlloc(static_cast<std::size_t>(kLanes) * sizeof(MV::PathFact))); if (!g_lanes || !g_facts) return false; CK(hipMemset(g_lanes, 0, static_cast<std::size_t>(kLanes) * LaneRoom())); KLanes<<<(kLanes + 31) / 32, 32>>>(g_lanes, kLanes); CK(hipGetLastError()); CK(hipDeviceSynchronize()); return true; }
    KERNEL(KAsks, AskO* out) { __shared__ AskS s; UNIT; Asks(p, W[id], s, out[id], plant && id % 97 == 0); }
    KERNEL(KLook, const LookIn* in, u8* out) { __shared__ float ct[32][kRayMem]; ITEM; const LookIn q = in[id]; const WinK& w = W[q.w]; const u8 r = Look(PL[w.place], w.asks[q.a], ct[threadIdx.x]); out[id] = plant && id % 97 == 0 ? static_cast<u8>(r ^ 1u) : r; }
    KERNEL(KAnswer, AnswerO* out) { __shared__ AnswerS s; UNIT; Answer(p, W[id], s, out[id], plant && id % 97 == 0); }
    KERNEL(KClose, Trip* room, CloseO* out) { __shared__ CloseS s; UNIT; Close(p, W[id], s, room + static_cast<std::size_t>(b) * kTrip, out[id], plant && id % 97 == 0); }

    __global__ __launch_bounds__(32) void KMove(const Slot* S, const unsigned char* from, unsigned char* to, const WinK* H, WinK* HT, u32 n) { const u32 b = blockIdx.x; if (b >= n) return; const Slot s = S[b]; const u32* a = reinterpret_cast<const u32*>(from + s.from); u32* o = reinterpret_cast<u32*>(to + s.to); for (u32 i = threadIdx.x; i < s.bytes / 4; i += 32) o[i] = a[i];
        if (H) { const u32* h = reinterpret_cast<const u32*>(H + b); u32* t = reinterpret_cast<u32*>(HT + b); for (u32 i = threadIdx.x; i < sizeof(WinK) / 4; i += 32) t[i] = h[i]; } }
    bool CardMove(const Slot* s, const unsigned char* from, unsigned char* to, const WinK* heads, WinK* headsTo, int n) { KMove<<<n, 32>>>(s, from, to, heads, headsTo, static_cast<u32>(n)); CK(hipGetLastError()); CK(hipDeviceSynchronize()); return true; }

    std::size_t InBytes(int s) { switch (s) { case sExits: return sizeof(ExitIn); case sReach: return sizeof(ReachIn); case sGen: return sizeof(GenIn); case sOffer: return sizeof(OfferIn); case sRoute: return sizeof(RouteIn); case sLook: return sizeof(LookIn); default: return 0; } }
    std::size_t OutBytes(int s) { switch (s) { case sFreeze: return sizeof(FreezeO); case sExits: return sizeof(ExitO); case sReach: return sizeof(ReachO); case sGen: return sizeof(GenO); case sPool: return sizeof(PoolO); case sOffer: return 4; case sRoute: return sizeof(RouteO); case sAsks: return sizeof(AskO); case sLook: return 1; case sAnswer: return sizeof(AnswerO); default: return sizeof(CloseO); } }
    static void Go(int s, const WinK* W, const PlaceD* PL, const void* in, void* out, Trip* room, u32 at, u32 c, bool plant) {
        const u32 g = (c + 31) / 32; switch (s) {
        case sFreeze: KFreeze<<<c, 32>>>(W, PL, static_cast<FreezeO*>(out), at, c, plant); break; case sExits: KExits<<<c, 32>>>(W, PL, static_cast<const ExitIn*>(in), static_cast<ExitO*>(out), at, c, plant); break;
        case sReach: KReach<<<g, 32>>>(W, PL, static_cast<const ReachIn*>(in), static_cast<ReachO*>(out), g_lanes, g_facts, at, c, plant); break; case sGen: KGen<<<c, 32>>>(W, PL, static_cast<const GenIn*>(in), static_cast<GenO*>(out), at, c, plant); break;
        case sPool: KPool<<<c, 32>>>(W, PL, static_cast<PoolO*>(out), at, c, plant); break; case sOffer: KOffer<<<g, 32>>>(W, PL, static_cast<const OfferIn*>(in), static_cast<u32*>(out), at, c, plant); break;
        case sRoute: KRoute<<<g, 32>>>(W, PL, static_cast<const RouteIn*>(in), static_cast<RouteO*>(out), g_lanes, at, c, plant); break; case sAsks: KAsks<<<c, 32>>>(W, PL, static_cast<AskO*>(out), at, c, plant); break;
        case sLook: KLook<<<g, 32>>>(W, PL, static_cast<const LookIn*>(in), static_cast<u8*>(out), at, c, plant); break; case sAnswer: KAnswer<<<c, 32>>>(W, PL, static_cast<AnswerO*>(out), at, c, plant); break;
        case sClose: KClose<<<c, 32>>>(W, PL, room, static_cast<CloseO*>(out), at, c, plant); break; default: break; } }
    bool CardRun(int stage, const WinK* w, const PlaceD* places, const void* in, int n, void* out, Trip* room, bool plant, u32& piece, Launches& t) {
        return Launched(kStageOf[stage], n, stage == sClose ? 4096u : stage == sReach || stage == sRoute ? kLanes : 1u << 18, piece, t, [&](u32 at, u32 c) { Go(stage, w, places, in, out, room, at, c, plant); }); }   // Close, Reach, Route: the rooms hold so many at once
}
