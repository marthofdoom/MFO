// tools/gpu/dense/decide_dev.hip -- the dense decision on the card: one wave of 32 lanes a board, its working memory shared (LDS), in two sizes. decide.cpp drives it.
#include "gpu/w1/DevCore.hip.h"
#include "gpu/dense/Dense.h"
#include "gpu/dense/Decide.h"
#include <chrono>
#include <cstdlib>
#ifndef DN_WAVES
#define DN_WAVES 1
#endif
namespace Dn {
    // board list[i] into out[i], for i = from.. or, in the second run, for i = again[from..]
    template <class Wk> __global__ __launch_bounds__(32) __attribute__((amdgpu_waves_per_eu(DN_WAVES))) void kDense(const DTab* t, const u32* list, const u32* again, u32 from, u32 n, Out* out) { __shared__ Wk w; if (blockIdx.x >= n) return; const u32 at = from + blockIdx.x, i = again ? again[at] : at; W1::WaveP p{ static_cast<int>(threadIdx.x) }; Decider<W1::WaveP, Wk> d(p, *t, list[i], w); d.Run(out[i]); }
    // the boards whose small lists were too short: count[0] of them, their places into again
    __global__ void kAgain(const Out* out, u32 n, u32* again, u32* count) { const u32 i = blockIdx.x * 32u + threadIdx.x; if (i < n && (out[i].bad & kRoomBits)) again[atomicAdd(count, 1u)] = i; }
    // One launch between two events of its OWN: its time on the card. (W1::Pieces reads from one record to the next: on an empty queue that counts how long the processor took to send the
    // launch. Measured with a kernel of 0.02 ms on loaded cores: up to 102 ms so, 0.09 ms in 999 of 1000 by its own events.)
    struct Own { hipEvent_t a, b; }; static constexpr int kOwn = 128;
    static Own* Events() { static Own ev[kOwn]; static bool have = false; if (!have) { for (auto& e : ev) if (hipEventCreate(&e.a) != hipSuccess || hipEventCreate(&e.b) != hipSuccess) return nullptr; have = true; } return ev; }
    static std::chrono::steady_clock::time_point g_warm;   // when the last warm-up ended
    // a slow launch says where it stood: DN_SLOW=<ms> prints every one from there on, the refusal always does
    static void Slow(const char* what, int i, int k, const float* ms, u32 boards, double sent) { std::fprintf(stderr, "%s: launch %d of %d in its group, %u boards, %.2f ms (the one before %.2f, the next %.2f, the group's last %.2f); the group was sent %.1f ms after the warm-up\n", what, i, k, boards, ms[i], i ? ms[i - 1] : 0.0f, i + 1 < k ? ms[i + 1] : 0.0f, ms[k - 1], sent); }
    static bool Send(const void* k, u32 groups, void** args, const Own& e) { return hipExtLaunchKernel(k, dim3(groups), dim3(32), args, 0, nullptr, e.a, e.b, 0) == hipSuccess; }
    // one run: n boards in launches of `piece`, queued together. The piece is halved for the next group when a launch passed 12 ms; false = one over 20 ms (refused: the card draws the desktop) or an error
    static bool Run(const void* kernel, const DTab* t, const u32* list, const u32* again, u32 n, Out* out, u32& piece, W1::Launches& l) { Own* ev = Events(); if (!ev) return false; static const float slow = std::getenv("DN_SLOW") ? std::strtof(std::getenv("DN_SLOW"), nullptr) : 1e30f;
        for (u32 at = 0; at < n;) { int k = 0; u32 c[kOwn]; const double sent = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g_warm).count(); for (; at < n && k < kOwn; at += c[k++]) { c[k] = std::min(piece, n - at); void* args[] = { &t, &list, &again, &at, &c[k], &out }; if (!Send(kernel, c[k], args, ev[k])) return false; }
            if (hipDeviceSynchronize() != hipSuccess) return false; bool halve = false;
            float all[kOwn]; for (int i = 0; i < k; ++i) if (hipEventElapsedTime(&all[i], ev[i].a, ev[i].b) != hipSuccess) return false;
            for (int i = 0; i < k; ++i) { const float ms = all[i]; if (ms >= slow) Slow("slow", i, k, all, c[i], sent); l.ms += ms; l.longest = std::max(l.longest, static_cast<double>(ms)); ++l.n; halve |= ms > 12.0f; if (ms > 20.0f) { Slow("REFUSED, a launch over 20 ms", i, k, all, c[i], sent); return false; } }
            if (halve && piece > 64) piece /= 2; }
        return true; }
    // the small lists first, then the boards that overflowed them with the full ones (Tables.h kListS). second: how many those were
    bool RunDecide(const DTab* t, const u32* list, u32 n, Out* out, u32& piece, W1::Launches& l, u32* second) {
        static u32 *again = nullptr, *count = nullptr; static u32 room = 0, large = 256; if (room < n) { W1::CardFree(again); W1::CardFree(count); again = static_cast<u32*>(W1::CardAlloc(sizeof(u32) * n)); count = static_cast<u32*>(W1::CardAlloc(sizeof(u32))); room = again && count ? n : 0; if (!room) return false; }
        if (!Run(reinterpret_cast<const void*>(kDense<WorkS>), t, list, nullptr, n, out, piece, l)) return false; Own* ev = Events(); u32 c = 0; if (hipMemsetAsync(count, 0, sizeof(u32)) != hipSuccess) return false; void* args[] = { &out, &n, &again, &count }; float ms = 0;
        if (!Send(reinterpret_cast<const void*>(kAgain), (n + 31u) / 32u, args, ev[0]) || hipDeviceSynchronize() != hipSuccess || hipEventElapsedTime(&ms, ev[0].a, ev[0].b) != hipSuccess || ms > 20.0f || !W1::CardDown(&c, count, sizeof c)) return false; l.ms += ms; l.longest = std::max(l.longest, static_cast<double>(ms)); ++l.n; if (second) *second = c;
        return !c || Run(reinterpret_cast<const void*>(kDense<Work>), t, list, again, c, out, large, l); }
    // An idle card stands at 0 to 80 MHz of 2226, where one board, 0.4 ms at work, takes over 20 ms. This kernel is about 16,000 clocks and nothing else (0.016 ms at the working clock), no
    // load at any clock. 128 of them at a time, for 60 ms at least (the clock takes 30 to climb) and until the last of a group takes 0.04 ms, for 5 s at most
    __global__ void kWarm(u32* o, u32 seed) { u32 x = seed + threadIdx.x; for (int i = 0; i < 2000; ++i) x = x * 1664525u + (x >> 13); if (x == 1u && blockIdx.x == 0) *o = x; }
    bool WarmUp() { static u32* o = static_cast<u32*>(W1::CardAlloc(sizeof(u32))); Own* ev = Events(); if (!o || !ev) return false; const auto now = [] { return std::chrono::steady_clock::now(); }; const auto t0 = now();
        while (now() - t0 < std::chrono::seconds(5)) { for (u32 k = 0; k < kOwn; ++k) { void* args[] = { &o, &k }; if (!Send(reinterpret_cast<const void*>(kWarm), 128, args, ev[k])) return false; }
            float ms = 0; if (hipDeviceSynchronize() != hipSuccess || hipEventElapsedTime(&ms, ev[kOwn - 1].a, ev[kOwn - 1].b) != hipSuccess) return false; if (ms < 0.04f && now() - t0 > std::chrono::milliseconds(60)) { g_warm = now(); return true; } }
        return false; }
    int WorkBytes(bool small) { return static_cast<int>(small ? sizeof(WorkS) : sizeof(Work)); }
}
