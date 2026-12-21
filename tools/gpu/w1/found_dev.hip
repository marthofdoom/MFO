// tools/gpu/w1/found_dev.hip -- the movement window's points stage on the card, both forms. found.cpp drives it.
#include <hip/hip_runtime.h>
#include "gpu/w1/FoundDev.h"
namespace W1M {
    static hipError_t g_err = hipSuccess; const char* FdError() { return hipGetErrorString(g_err); }
#define FK(x) do { hipError_t e_ = (x); if (e_ != hipSuccess) { g_err = e_; return static_cast<int>(e_); } } while (0)
    static unsigned char *g_arena = nullptr, *g_mem = nullptr; static Window* g_win = nullptr; static int* g_of = nullptr; static std::size_t *g_off = nullptr, *g_bytes = nullptr; static LaneOut* g_out = nullptr; static Res* g_res = nullptr; static UnitRef* g_units = nullptr; static int g_lanes = 0, g_cap = 0;
    struct WaveP { int lane; template <class Fn> __device__ void Each(int n, Fn&& f) { for (int i = lane; i < n; i += 32) f(i); __syncthreads(); } template <class Fn> __device__ void One(Fn&& f) { if (lane == 0) f(); __syncthreads(); } __device__ static int Take(i32* a) { return atomicAdd(a, 1); } };
    __global__ void KState(int what, const Window* ws, const int* of, const std::size_t* off, const std::size_t* bytes, unsigned char* mem, int from, int n, LaneOut* out) {
        const int i = static_cast<int>(blockIdx.x * blockDim.x + threadIdx.x); if (i >= n) return; const int l = from + i; const Window& w = ws[of[l]]; LaneOut& o = out[l];
        if (what == 0) { Open(w, mem + off[l], bytes[l], o); return; } if (o.refused || o.done || o.stage != static_cast<std::int32_t>(MV::WorkStage::Flood)) return; Units(w, mem + off[l], 1, o); }
    __global__ void KSerial(const Window* ws, const int* of, const std::size_t* off, unsigned char* mem, int n, Res* res, int units) {
        const int l = static_cast<int>(blockIdx.x * blockDim.x + threadIdx.x); if (l >= n) return; const Window& w = ws[of[l]]; pass::JobK& j = *reinterpret_cast<pass::JobK*>(mem + off[l]);
        for (int u = 0; u < Kern::Len(j.pic.work.gen) && u < units; ++u) { j.lists.DropFlags(); const u32 total = Serial(j.pic, w.v, w.t, pass::KernelSide{ j.e, j.lists, nullptr }, static_cast<std::size_t>(u)); Res r = Kept(j.lists.found, total); if (!pass::Sound(j.pic, j.lists)) r.flag = 1; res[l * units + u] = r; } }
    __global__ __launch_bounds__(32) void KDense(const Window* ws, const int* of, const std::size_t* off, const unsigned char* mem, const UnitRef* units, int n, Res* res) {
        __shared__ DenseW s; if (static_cast<int>(blockIdx.x) >= n) return; const UnitRef r = units[blockIdx.x]; WaveP p{ static_cast<int>(threadIdx.x) }; const pass::JobK& j = *reinterpret_cast<const pass::JobK*>(mem + off[r.lane]); Res o; Dense(p, ws[of[r.lane]], j, static_cast<std::size_t>(r.unit), s, o); if (threadIdx.x == 0) res[blockIdx.x] = o; }
    int FdSetup(const unsigned char* arena, std::size_t bytes, const Window* windows, int nw, const int* of, const std::size_t* offset, const std::size_t* lbytes, int lanes) {
        FK(hipMemcpy(g_arena, arena, bytes, hipMemcpyHostToDevice)); FK(hipMalloc(&g_win, sizeof(Window) * static_cast<std::size_t>(nw))); FK(hipMemcpy(g_win, windows, sizeof(Window) * static_cast<std::size_t>(nw), hipMemcpyHostToDevice));
        const std::size_t n = static_cast<std::size_t>(lanes), size = offset[n - 1] + lbytes[n - 1]; g_lanes = lanes; FK(hipMalloc(&g_mem, size)); FK(hipMemset(g_mem, 0xC5, size));
        FK(hipMalloc(&g_of, n * sizeof(int))); FK(hipMalloc(&g_off, n * sizeof(std::size_t))); FK(hipMalloc(&g_bytes, n * sizeof(std::size_t))); FK(hipMalloc(&g_out, n * sizeof(LaneOut)));
        FK(hipMemcpy(g_of, of, n * sizeof(int), hipMemcpyHostToDevice)); FK(hipMemcpy(g_off, offset, n * sizeof(std::size_t), hipMemcpyHostToDevice)); FK(hipMemcpy(g_bytes, lbytes, n * sizeof(std::size_t), hipMemcpyHostToDevice)); return 0; }
    int FdArena(std::size_t bytes, std::ptrdiff_t* at);
    static int Timed(float* ms, auto&& go) { hipEvent_t a, b; FK(hipEventCreate(&a)); FK(hipEventCreate(&b)); FK(hipEventRecord(a)); go(); FK(hipGetLastError()); FK(hipEventRecord(b)); FK(hipEventSynchronize(b)); FK(hipEventElapsedTime(ms, a, b)); FK(hipEventDestroy(a)); FK(hipEventDestroy(b)); return 0; }
    int FdState(int what, int from, int n, LaneOut* out, float* ms) { if (Timed(ms, [&] { KState<<<n, 1>>>(what, g_win, g_of, g_off, g_bytes, g_mem, from, n, g_out); })) return 1; FK(hipMemcpy(out, g_out, sizeof(LaneOut) * static_cast<std::size_t>(g_lanes), hipMemcpyDeviceToHost)); return 0; }
    static int Room(int n) { if (n > g_cap) { if (g_res) (void)hipFree(g_res); if (g_units) (void)hipFree(g_units); g_cap = n; FK(hipMalloc(&g_res, sizeof(Res) * static_cast<std::size_t>(n))); FK(hipMalloc(&g_units, sizeof(UnitRef) * static_cast<std::size_t>(n))); } return 0; }
    int FdSerial(int n, Res* out, int units, float* ms) { if (Room(n * units)) return 1; FK(hipMemset(g_res, 0, sizeof(Res) * static_cast<std::size_t>(n * units))); if (Timed(ms, [&] { KSerial<<<(n + 31) / 32, 32>>>(g_win, g_of, g_off, g_mem, n, g_res, units); })) return 1; FK(hipMemcpy(out, g_res, sizeof(Res) * static_cast<std::size_t>(n * units), hipMemcpyDeviceToHost)); return 0; }
    int FdDense(const UnitRef* u, int n, Res* out, float* ms, float* longest) { if (Room(n)) return 1; FK(hipMemcpy(g_units, u, sizeof(UnitRef) * static_cast<std::size_t>(n), hipMemcpyHostToDevice)); *ms = 0; *longest = 0;
        for (int at = 0; at < n; at += 8192) { const int c = std::min(8192, n - at); float m = 0; if (Timed(&m, [&] { KDense<<<c, 32>>>(g_win, g_of, g_off, g_mem, g_units + at, c, g_res + at); })) return 1; *ms += m; *longest = std::max(*longest, m); if (m > 20.0f) return 99; }
        FK(hipMemcpy(out, g_res, sizeof(Res) * static_cast<std::size_t>(n), hipMemcpyDeviceToHost)); return 0; }
    int FdArena(std::size_t bytes, std::ptrdiff_t* at) { FK(hipMalloc(&g_arena, bytes + 16)); *at = reinterpret_cast<std::ptrdiff_t>(g_arena); return 0; }
    void FdFree() { for (void* p : { static_cast<void*>(g_arena), static_cast<void*>(g_mem), static_cast<void*>(g_win), static_cast<void*>(g_of), static_cast<void*>(g_off), static_cast<void*>(g_bytes), static_cast<void*>(g_out), static_cast<void*>(g_res), static_cast<void*>(g_units) }) if (p) (void)hipFree(p); }
}
