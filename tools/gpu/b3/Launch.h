#pragma once
// tools/gpu/b3/Launch.h -- device halves only (win_dev.hip, step_dev.hip): the card's memory, and items in timed launches that grow from a small one. A launch over
// 20 ms is refused, and the refusal says for every launch how long the HOST took to hand it over: a gap there is a host that lost its core, not a slow kernel.
#include <hip/hip_runtime.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
namespace B3 {
#define CK(x) do { const hipError_t e_ = (x); if (e_ != hipSuccess) { std::fprintf(stderr, "%s: %s\n", #x, hipGetErrorString(e_)); return false; } } while (0)
    void* CardAlloc(std::size_t n) { void* p = nullptr; return hipMalloc(&p, std::max<std::size_t>(n, 16)) == hipSuccess ? p : nullptr; }
    bool CardPut(void* d, const void* h, std::size_t n) { CK(hipMemcpy(d, h, n, hipMemcpyHostToDevice)); return true; }
    bool CardGet(void* h, const void* d, std::size_t n) { CK(hipMemcpy(h, d, n, hipMemcpyDeviceToHost)); return true; }
    void* HostPinned(std::size_t n) { void* p = nullptr; return hipHostMalloc(&p, std::max<std::size_t>(n, 16), 0) == hipSuccess ? p : nullptr; }
    void CardFree(void* p) { (void)hipFree(p); }
    double CardFreeGB() { std::size_t a = 0, b = 0; (void)hipMemGetInfo(&a, &b); return static_cast<double>(a) / 1e9; }
    template <class T, class F> inline bool Launched(const char* who, int n, std::uint32_t cap, std::uint32_t& piece, T& t, F&& go) {
        constexpr int kEv = 65; static hipEvent_t ev[kEv]; static bool have = false; if (!have) { have = true; for (auto& e : ev) CK(hipEventCreate(&e)); }
        static double sent[kEv]; const auto now = [] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
        for (std::uint32_t at = 0; at < static_cast<std::uint32_t>(n);) { int k = 0; const int most = piece < cap && t.longest < 4.0 ? 1 : kEv - 1; CK(hipEventRecord(ev[0])); sent[0] = now();   // while it grows: one launch, looked at, before a larger one
            while (at < static_cast<std::uint32_t>(n) && k < most) { const std::uint32_t c = std::min(piece, static_cast<std::uint32_t>(n) - at); go(at, c); CK(hipGetLastError()); at += c; CK(hipEventRecord(ev[++k])); sent[k] = now(); }
            CK(hipEventSynchronize(ev[k])); float worst = 0; for (int i = 0; i < k; ++i) { float ms = 0; CK(hipEventElapsedTime(&ms, ev[i], ev[i + 1])); t.ms += ms; ++t.n; worst = std::max(worst, ms); } t.longest = std::max(t.longest, static_cast<double>(worst));
            if (worst > 20.0f) { for (int i = 0; i < k; ++i) { float ms = 0; CK(hipEventElapsedTime(&ms, ev[i], ev[i + 1])); std::fprintf(stderr, "  launch %d of %d: %.3f ms between its events, the host took %.3f ms to submit it\n", i, k, ms, sent[i + 1] - sent[i]); } std::fprintf(stderr, "%s: a launch of %u took %.1f ms: refused\n", who, piece, worst); return false; }
            if (worst > 12.0f && piece > 64) piece /= 2; else if (worst < 4.0f && piece < cap) piece = std::min(cap, piece * 2); }
        return true; }
}
