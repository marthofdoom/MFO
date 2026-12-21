// tools/gpu/probe/Probe.h -- G0 / G2 probe: what the host program (probe_host.cpp, g++) and the device side (probe_dev.hip, hipcc gfx1101) share.
// The K:: inputs are drawn from the index on both sides (no 400 MB of inputs crosses the bus), so a chunk is compared bit for bit.
// Since G2 the K:: under test is the kernel subset's own (native/iaus/kernel/KCore.h, K::Port in this build). G0's probe copies KMath.h and
// RayK.h are gone (plan 8, G2 row): G0's ray numbers stay recorded in the plan's section 9; the rays come back as the real CastRay in G5.
#pragma once
#include "iaus/kernel/KCore.h"
#include <cstddef>

namespace Probe {

    enum Fn : int { kSqrt = 0, kHypot, kExp, kLog, kPow, kSin, kCos, kAtan2, kAtan, kDiv, kFloor, kCeil, kTrunc, kAcos, kFnN };   // new ones at the end: a function's number seeds its inputs
    inline constexpr const char* kFnNames[kFnN] = { "Sqrt", "Hypot", "Exp", "Log", "Pow", "Sin", "Cos", "Atan2", "Atan", "Div", "Floor", "Ceil", "Trunc", "Acos" };

    MFO_HD inline std::uint64_t Mix64(std::uint64_t z) { z += 0x9E3779B97F4A7C15ULL; z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL; z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL; return z ^ (z >> 31); }
    MFO_HD inline float U(std::uint64_t h, float lo, float hi) { return lo + (hi - lo) * (static_cast<float>(h >> 40) * (1.0f / 16777216.0f)); }

    // G2 fix round: Pow's specials grid, every ordered pair of these 47 floats (x, y), at the head of Pow's input stream (inputs 0 .. 47^2 - 1,
    // dom = false): +-0, +-subnormal (min, mid, max), +-1, +-0.5, +-2, +-1.5, +-3, +-4, +-2.5, +-inf, +-qNaN, +-sNaN, +-(2^24 - 1) (odd),
    // +-2^24 (even), +-1e30, +-FLT_MAX, 1 -+ 1 ulp, -(1 -+ 1 ulp), 0.25, +-1e-30, +-127, +-150, 0.5 + 1 ulp. The kmath step compares K::Pow on
    // them with glibc powf (probe_host.cpp, check_specials_Pow) and the device with the host (check_bitwise_Pow).
    inline constexpr int kPowSpecialsN = 47;
    MFO_HD inline std::uint32_t PowSpecial(int k) {
        static constexpr std::uint32_t kV[kPowSpecialsN] = { 0x00000000u, 0x80000000u, 0x00000001u, 0x80000001u, 0x00400000u, 0x80400000u, 0x007fffffu, 0x3f800000u,
            0xbf800000u, 0x3f000000u, 0xbf000000u, 0x40000000u, 0xc0000000u, 0x3fc00000u, 0xbfc00000u, 0x40400000u, 0xc0400000u, 0x40800000u, 0xc0800000u, 0x40200000u,
            0xc0200000u, 0x7f800000u, 0xff800000u, 0x7fc00000u, 0xffc00000u, 0x7fa00000u, 0xffa00000u, 0x4b7fffffu, 0xcb7fffffu, 0x4b800000u, 0xcb800000u, 0x7149f2cau,
            0xf149f2cau, 0x7f7fffffu, 0xff7fffffu, 0x3f7fffffu, 0x3f800001u, 0xbf7fffffu, 0xbf800001u, 0x3e800000u, 0x0da24260u, 0x8da24260u, 0x42fe0000u, 0xc2fe0000u,
            0x43160000u, 0xc3160000u, 0x3f000001u };
        return kV[k];
    }

    // Input i of function fn. One in four is a raw 32-bit pattern (NaN, inf, denormals, huge: the bitwise check covers every float), the rest
    // lie in the function's working domain (dom = true: the accuracy check against glibc reads only those).
    MFO_HD inline void Input(int fn, std::uint64_t i, float& a, float& b, bool& dom) {
        const std::uint64_t h = Mix64(i * 0x100000001B3ULL ^ (static_cast<std::uint64_t>(fn) << 56)), h2 = Mix64(h ^ 0xA5A5A5A5DEADBEEFULL);
        if (fn == kPow && i < static_cast<std::uint64_t>(kPowSpecialsN) * kPowSpecialsN) {
            a = K::FromBits(PowSpecial(static_cast<int>(i / kPowSpecialsN))); b = K::FromBits(PowSpecial(static_cast<int>(i % kPowSpecialsN))); dom = false; return; }
        if ((h & 3) == 0) { a = K::FromBits(static_cast<std::uint32_t>(h >> 32)); b = K::FromBits(static_cast<std::uint32_t>(h2 >> 32)); dom = false; return; }
        dom = true;
        switch (fn) {
            case kSqrt: case kLog: a = K::FromBits(static_cast<std::uint32_t>(h >> 32) & 0x7f7fffffu); b = 0.0f; break;
            case kHypot: case kAtan2: a = U(h, -1e4f, 1e4f); b = U(h2, -1e4f, 1e4f); break;
            case kExp: a = U(h, -103.0f, 88.7f); b = 0.0f; break;
            case kPow:   // the strata (review F4): 3/8 x in [0, 1) y in [0.1, 8]; 3/8 x in [1e-3, 1e4] y in [-8, 8]; 1/8 x within 2000 ulp of 1 with
                         // |y| up to 3e5 (log2's error times |y|); 1/8 the overflow / underflow edges (y * log2 x within 2 of 128, -126 or -149)
                switch ((h >> 2) & 7) {
                    case 0: case 1: case 2: a = U(h, 0.0f, 1.0f); b = U(h2, 0.1f, 8.0f); break;
                    case 3: case 4: case 5: a = U(h, 1e-3f, 1e4f); b = U(h2, -8.0f, 8.0f); break;
                    case 6: a = K::FromBits(static_cast<std::uint32_t>(0x3f800000 + static_cast<int>((h >> 8) % 4001u) - 2000)); b = U(h2, -3e5f, 3e5f); break;
                    default: { a = (h & 32) ? U(h, 1.01f, 100.0f) : U(h, 0.01f, 0.99f); const int sel = static_cast<int>((h >> 6) & 3);
                        const float t = sel == 0 ? 128.0f : (sel == 1 ? -126.0f : -149.0f);   // sel 2 and 3: the -149 edge (subnormal results)
                        b = ((t + U(h2, -2.0f, 2.0f)) * 0.693147181f) / K::Log(a); } break;
                }
                break;
            case kSin: case kCos: a = (h & 4) ? U(h, -10.0f, 10.0f) : U(h, -1e5f, 1e5f); b = 0.0f; break;
            case kAtan: a = U(h, -100.0f, 100.0f); b = 0.0f; break;
            case kFloor: case kCeil: case kTrunc: a = (h & 4) ? U(h, -4.0f, 4.0f) : (h & 8) ? U(h, -1e4f, 1e4f) : U(h, -1.7e7f, 1.7e7f); b = 0.0f; break;   // G5a: past 2^23 too
            case kAcos: a = (h & 4) ? U(h, -1.0f, 1.0f) : (h & 8) ? U(h, -1e-3f, 1e-3f) : K::FromBits((0x3f800000u - static_cast<std::uint32_t>((h >> 8) % 100000u)) | (static_cast<std::uint32_t>(h >> 63) << 31)); b = 0.0f; break;   // G5b: near 0 and the 100,000 floats next to +-1
            default: a = K::FromBits(static_cast<std::uint32_t>(h >> 32)); b = K::FromBits(static_cast<std::uint32_t>(h2 >> 32)); dom = false; break;   // kDiv: every pattern
        }
    }
    MFO_HD inline float Eval(int fn, float a, float b) {
        switch (fn) {
            case kSqrt: return K::Sqrt(a); case kHypot: return K::Hypot(a, b); case kExp: return K::Exp(a); case kLog: return K::Log(a); case kPow: return K::Pow(a, b);
            case kSin: return K::Sin(a); case kCos: return K::Cos(a); case kAtan2: return K::Atan2(a, b); case kAtan: return K::Atan(a);
            case kFloor: return K::Floor(a); case kCeil: return K::Ceil(a); case kTrunc: return K::Trunc(a); case kAcos: return K::Acos(a); default: return a / b;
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
