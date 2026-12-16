// tools/gpu/probe/Probe.h -- G0 / G2 probe: what the host program (probe_host.cpp, g++) and the device side (probe_dev.hip, hipcc gfx1101) share.
// The K:: inputs are drawn from the index on both sides (no 400 MB of inputs crosses the bus), so a chunk is compared bit for bit.
// Since G2 the K:: under test is the kernel subset's own (native/iaus/kernel/KCore.h, K::Port in this build). G0's probe copies KMath.h and
// RayK.h are gone (plan 8, G2 row): G0's ray numbers stay recorded in the plan's section 9; the rays come back as the real CastRay in G5.
#pragma once
#include "iaus/kernel/KCore.h"
#include <cstddef>

namespace Probe {

    enum Fn : int { kSqrt = 0, kHypot, kExp, kLog, kPow, kSin, kCos, kAtan2, kAtan, kDiv, kFnN };
    inline constexpr const char* kFnNames[kFnN] = { "Sqrt", "Hypot", "Exp", "Log", "Pow", "Sin", "Cos", "Atan2", "Atan", "Div" };

    MFO_HD inline std::uint64_t Mix64(std::uint64_t z) { z += 0x9E3779B97F4A7C15ULL; z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL; z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL; return z ^ (z >> 31); }
    MFO_HD inline float U(std::uint64_t h, float lo, float hi) { return lo + (hi - lo) * (static_cast<float>(h >> 40) * (1.0f / 16777216.0f)); }

    // Input i of function fn. One in four is a raw 32-bit pattern (NaN, inf, denormals, huge: the bitwise check covers every float), the rest
    // lie in the function's working domain (dom = true: the accuracy check against glibc reads only those).
    MFO_HD inline void Input(int fn, std::uint64_t i, float& a, float& b, bool& dom) {
        const std::uint64_t h = Mix64(i * 0x100000001B3ULL ^ (static_cast<std::uint64_t>(fn) << 56)), h2 = Mix64(h ^ 0xA5A5A5A5DEADBEEFULL);
        if ((h & 3) == 0) { a = K::FromBits(static_cast<std::uint32_t>(h >> 32)); b = K::FromBits(static_cast<std::uint32_t>(h2 >> 32)); dom = false; return; }
        dom = true;
        switch (fn) {
            case kSqrt: case kLog: a = K::FromBits(static_cast<std::uint32_t>(h >> 32) & 0x7f7fffffu); b = 0.0f; break;
            case kHypot: case kAtan2: a = U(h, -1e4f, 1e4f); b = U(h2, -1e4f, 1e4f); break;
            case kExp: a = U(h, -103.0f, 88.7f); b = 0.0f; break;
            case kPow: if (h & 4) { a = U(h, 0.0f, 1.0f); b = U(h2, 0.1f, 8.0f); } else { a = U(h, 1e-3f, 1e4f); b = U(h2, -8.0f, 8.0f); } break;
            case kSin: case kCos: a = (h & 4) ? U(h, -10.0f, 10.0f) : U(h, -1e5f, 1e5f); b = 0.0f; break;
            case kAtan: a = U(h, -100.0f, 100.0f); b = 0.0f; break;
            default: a = K::FromBits(static_cast<std::uint32_t>(h >> 32)); b = K::FromBits(static_cast<std::uint32_t>(h2 >> 32)); dom = false; break;   // kDiv: every pattern
        }
    }
    MFO_HD inline float Eval(int fn, float a, float b) {
        switch (fn) {
            case kSqrt: return K::Sqrt(a); case kHypot: return K::Hypot(a, b); case kExp: return K::Exp(a); case kLog: return K::Log(a); case kPow: return K::Pow(a, b);
            case kSin: return K::Sin(a); case kCos: return K::Cos(a); case kAtan2: return K::Atan2(a, b); case kAtan: return K::Atan(a); default: return a / b;
        }
    }

    // ── the device side (probe_dev.hip). Every call returns 0 on success, else a HIP error code (DevError() names it) ──
    struct DevInfo { char name[256]; char arch[64]; int cus; std::size_t mem; int clockKHz; int runtime; int driver; };
    int DevInfoGet(DevInfo* o);
    const char* DevError();
    int DevHello(int* ok);                                                                               // (a) a kernel writes, the host reads it back
    int DevKmath(int fn, std::uint64_t base, std::uint32_t n, std::uint32_t* outK, std::uint32_t* outNative, float* ms);   // (b)
    int DevKmathRate(int fn, std::uint32_t n, int reps, float* ms);                                       // (b) K:: evals only, no copy back
    int DevFlops(int dbl, double* gflops, float* ms);                                                     // (c)
    int DevLaunchLatency(int n, double* meanUs, double* p99Us, double* maxUs);                            // (c)
    int DevSpin(std::uint32_t loops, float* ms);                                                          // desktop: one bounded kernel
    // G2: Philox 4x32-10 and InlineVec on the device. out gets 4 words a counter: K::Draw(seed, i & 15, (i >> 4) & 7, i) for i in [base, base + n).
    // kat: the three known-answer inputs in, the device's answers out (12 words). vec: InlineVec<int, 4> after 5 pushes {count, overflow,
    // sum of items, Push results as bits}, then after Clear {count, overflow}.
    int DevPhilox(std::uint64_t seed, std::uint64_t base, std::uint32_t n, std::uint32_t* out, float* ms);
    int DevKcoreMisc(const K::PhiloxKat* kat, std::uint32_t* katOut, int* vec);

}
