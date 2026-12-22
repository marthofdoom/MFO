// tools/gpu/movecheck/movecheck_dev.hip -- GPU slice G5c, the device side of the pass's replay (hipcc --offload-arch=gfx1101). See MoveCheck.h.
// One lane one window. Its job (lists and all) stays in its own piece of the block from Open to Close; what a launch leaves is the next one's input.
#include <hip/hip_runtime.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <type_traits>
#include "gpu/movecheck/MoveCheck.h"

namespace MoveCheck {

    static hipError_t g_err = hipSuccess;
    const char* DevError() { return hipGetErrorString(g_err); }
#define CK(x) do { hipError_t e_ = (x); if (e_ != hipSuccess) { g_err = e_; return static_cast<int>(e_); } } while (0)

    bool DevNoMemory() { return g_err == hipErrorOutOfMemory; }

    // One launch, timed by its OWN start and stop: hipEventRecord before and after it also counts the time this thread was off the CPU between the calls (a kernel of
    // 0.016 ms read as up to 102 ms on a loaded machine, GPU slice D1).
    template <class... P> static int Timed(void (*fn)(P...), int blocks, int width, float* ms, std::type_identity_t<P>... a) {
        void* args[] = { static_cast<void*>(&a)... }; hipEvent_t e0, e1; CK(hipEventCreate(&e0)); CK(hipEventCreate(&e1));
        CK(hipExtLaunchKernel(reinterpret_cast<const void*>(fn), dim3(static_cast<std::uint32_t>(blocks)), dim3(static_cast<std::uint32_t>(width)), args, 0, 0, e0, e1, 0));
        CK(hipEventSynchronize(e1)); CK(hipEventElapsedTime(ms, e0, e1)); CK(hipEventDestroy(e0)); CK(hipEventDestroy(e1)); return 0;
    }
    // An idle card stands at a small part of its clock and needs some 30 ms of work to leave it (tools/gpu/dense/decide_dev.hip): short launches, 60 ms at least and until
    // five in a row take under 2 ms, for 5 s at most. Not warm by then = an error: no time taken after it would mean anything.
    __global__ void KWarm(std::uint32_t* o, std::uint32_t seed) { std::uint32_t x = seed + threadIdx.x; for (int i = 0; i < 100000; ++i) x = x * 1664525u + (x >> 13); if (x == 1u && blockIdx.x == 0) *o = x; }
    int DevWarm() {
        static std::uint32_t* o = nullptr; if (!o) CK(hipMalloc(&o, 16)); const auto t0 = std::chrono::steady_clock::now(); const auto past = [&](int ms) { return std::chrono::steady_clock::now() - t0 > std::chrono::milliseconds(ms); };
        for (int good = 0; !past(5000);) { float ms = 0.0f; if (const int e = Timed(&KWarm, 128, 32, &ms, o, static_cast<std::uint32_t>(good))) return e; good = ms < 2.0f ? good + 1 : 0; if (good >= 5 && past(60)) return 0; }
        g_err = hipErrorNotReady; return static_cast<int>(g_err);
    }

    static unsigned char* g_arena = nullptr; static Window* g_windows = nullptr;
    static unsigned char* g_mem = nullptr; static std::size_t g_memSize = 0; static int* g_of = nullptr; static std::size_t* g_offset = nullptr; static std::size_t* g_bytes = nullptr; static int* g_list = nullptr; static LaneOut* g_out = nullptr;

    __global__ void KRun(int what, const Window* windows, const int* of, const std::size_t* offset, const std::size_t* bytes, unsigned char* mem, const int* lanes, int n, int units, int checks, bool digest, LaneOut* out) {
        const int i = static_cast<int>(blockIdx.x * blockDim.x + threadIdx.x); if (i >= n) return;
        const int lane = lanes[i]; const Window& w = windows[of[lane]]; unsigned char* at = mem + offset[lane];
        if (what == kOpen) Open(w, at, bytes[lane], out[lane], digest); else if (what == kUnits) Units(w, at, units, out[lane], checks, digest); else Close(w, at, out[lane], digest);
    }
    __global__ void KItems(const Window* windows, const std::size_t* offset, unsigned char* mem, const CheckItem* items, int n, unsigned char* scratch, std::size_t per, std::uint8_t* out) {
        const int i = static_cast<int>(blockIdx.x * blockDim.x + threadIdx.x); if (i >= n) return;
        const CheckItem& x = items[i]; const Window& w = windows[x.window]; Kern::Carver c{ scratch + static_cast<std::size_t>(i) * per, per }; MV::SpotScrK s = MV::CarveSpotScr(c, w.caps);
        out[i] = c.overflow ? 2 : CheckOne(w, *reinterpret_cast<const pass::JobK*>(mem + offset[x.window]), x, s);
    }

    int DevInfo(char* name, int cap, std::size_t* free, std::size_t* total) { hipDeviceProp_t p; CK(hipGetDeviceProperties(&p, 0)); std::strncpy(name, p.name, static_cast<std::size_t>(cap) - 1); name[cap - 1] = 0; CK(hipMemGetInfo(free, total)); return 0; }
    int DevArena(std::size_t bytes, std::ptrdiff_t* at) { CK(hipMalloc(&g_arena, bytes + 16)); *at = reinterpret_cast<std::ptrdiff_t>(g_arena); return 0; }
    int DevTape(const unsigned char* arena, std::size_t bytes, const Window* windows, int n) {
        CK(hipMemcpy(g_arena, arena, bytes, hipMemcpyHostToDevice)); CK(hipMalloc(&g_windows, static_cast<std::size_t>(n) * sizeof(Window)));
        CK(hipMemcpy(g_windows, windows, static_cast<std::size_t>(n) * sizeof(Window), hipMemcpyHostToDevice)); return 0;
    }
    static void DropLanes() { for (void* p : { static_cast<void*>(g_mem), static_cast<void*>(g_of), static_cast<void*>(g_offset), static_cast<void*>(g_bytes), static_cast<void*>(g_list), static_cast<void*>(g_out) }) if (p) (void)hipFree(p); g_mem = nullptr; g_of = nullptr; g_offset = nullptr; g_bytes = nullptr; g_list = nullptr; g_out = nullptr; g_memSize = 0; }
    void DevFree() { DropLanes(); if (g_arena) (void)hipFree(g_arena); if (g_windows) (void)hipFree(g_windows); g_arena = nullptr; g_windows = nullptr; }
    int DevRoom(std::size_t* room) { DropLanes(); std::size_t total = 0; CK(hipMemGetInfo(room, &total)); *room = *room / 10 * 9; return 0; }   // what the lanes may take NOW
    int DevLanes(const int* window, const std::size_t* offset, const std::size_t* bytes, int lanes) {
        DropLanes(); const std::size_t n = static_cast<std::size_t>(lanes); g_memSize = offset[n - 1] + bytes[n - 1];
        CK(hipMalloc(&g_mem, g_memSize)); CK(hipMalloc(&g_of, n * sizeof(int))); CK(hipMalloc(&g_offset, n * sizeof(std::size_t))); CK(hipMalloc(&g_bytes, n * sizeof(std::size_t))); CK(hipMalloc(&g_list, n * sizeof(int))); CK(hipMalloc(&g_out, n * sizeof(LaneOut)));
        CK(hipMemcpy(g_of, window, n * sizeof(int), hipMemcpyHostToDevice)); CK(hipMemcpy(g_offset, offset, n * sizeof(std::size_t), hipMemcpyHostToDevice)); CK(hipMemcpy(g_bytes, bytes, n * sizeof(std::size_t), hipMemcpyHostToDevice));
        CK(hipMemset(g_mem, 0xC5, g_memSize)); return 0;   // nothing may read what was there
    }
    int DevRun(int what, const int* lanes, int n, int width, int units, float* ms, int checks, bool digest) {
        CK(hipMemcpy(g_list, lanes, static_cast<std::size_t>(n) * sizeof(int), hipMemcpyHostToDevice));
        return Timed(&KRun, (n + width - 1) / width, width, ms, what, g_windows, g_of, g_offset, g_bytes, g_mem, g_list, n, units, checks, digest, g_out);
    }
    int DevItems(const CheckItem* items, int n, std::size_t scratch, std::size_t room, int width, std::uint8_t* out, double* ms, float* longest) {
        const int some = std::min(n, std::min(1024 * width, static_cast<int>(room / scratch))); CheckItem* di = nullptr; unsigned char* ds = nullptr; std::uint8_t* dout = nullptr; *ms = 0.0;
        const int rc = [&]() -> int {
            CK(hipMalloc(&di, static_cast<std::size_t>(n) * sizeof(CheckItem))); CK(hipMalloc(&ds, static_cast<std::size_t>(some) * scratch)); CK(hipMalloc(&dout, static_cast<std::size_t>(n))); CK(hipMemcpy(di, items, static_cast<std::size_t>(n) * sizeof(CheckItem), hipMemcpyHostToDevice));
            for (int i = 0; i < n; i += some) {
                const int k = std::min(some, n - i); float t = 0.0f; if (const int e = Timed(&KItems, (k + width - 1) / width, width, &t, g_windows, g_offset, g_mem, di + i, k, ds, scratch, dout + i)) return e;
                *ms += static_cast<double>(t); *longest = std::max(*longest, t);
            }
            CK(hipMemcpy(out, dout, static_cast<std::size_t>(n), hipMemcpyDeviceToHost)); return 0; }();
        for (void* p : { static_cast<void*>(di), static_cast<void*>(ds), static_cast<void*>(dout) }) if (p) (void)hipFree(p);
        return rc;
    }
    int DevBlock(unsigned char* to, std::size_t bytes, std::ptrdiff_t* at) { *at = reinterpret_cast<std::ptrdiff_t>(g_mem); CK(hipMemcpy(to, g_mem, bytes, hipMemcpyDeviceToHost)); return 0; }
    int DevOut(LaneOut* out, int lanes) { CK(hipMemcpy(out, g_out, static_cast<std::size_t>(lanes) * sizeof(LaneOut), hipMemcpyDeviceToHost)); return 0; }
}
