// tools/gpu/probe/KMath.h -- G0 probe (gpu-sim-plan.md 4, 8): CANDIDATE portable K:: math, the same operations in the same order on the
// host (g++) and on the device (hipcc gfx1101). Not called by the sim or the DLL. G2 moves what G0 proves into native/iaus/kernel/KCore.h.
//
// Build rules both sides MUST share (plan 5): -ffp-contract=off, no -ffast-math, device denormals kept (-fno-gpu-flush-denormals-to-zero),
// correctly rounded f32 divide and sqrt (hipcc's default). Under those rules +, -, *, / and sqrt are IEEE correctly rounded on both, so a
// function built only from them (and integer bit work) gives the same bits everywhere. That is what the probe checks on 1e8 inputs each.
//
// Shapes: Exp, Log, Atan, Atan2 are musl's float routines (float internals). Sin, Cos and Pow use double internals as glibc's float
// routines do (fp64 is 1/32 rate on RDNA3: the probe measures what that costs). Hypot is float with a scaled slow path.
// Domains the accuracy check covers: Sin / Cos |x| <= 1e5 (the reduction is one double Cody-Waite step; past that, accuracy falls).
#pragma once
#include <cstdint>

#if defined(__HIPCC__)
#define MFO_HD __host__ __device__
#else
#define MFO_HD
#endif

namespace K {

    MFO_HD inline std::uint32_t Bits(float x) { return __builtin_bit_cast(std::uint32_t, x); }
    MFO_HD inline float FromBits(std::uint32_t u) { return __builtin_bit_cast(float, u); }
    MFO_HD inline std::uint64_t BitsD(double x) { return __builtin_bit_cast(std::uint64_t, x); }
    MFO_HD inline double FromBitsD(std::uint64_t u) { return __builtin_bit_cast(double, u); }
    MFO_HD inline bool IsNan(float x) { return (Bits(x) & 0x7fffffffu) > 0x7f800000u; }
    MFO_HD inline float Abs(float x) { return FromBits(Bits(x) & 0x7fffffffu); }
    MFO_HD inline float Pow2i(int e) { return FromBits(static_cast<std::uint32_t>(e + 127) << 23); }                       // e in [-126, 127]
    MFO_HD inline double Pow2iD(int e) { return FromBitsD(static_cast<std::uint64_t>(e + 1023) << 52); }                  // e in [-1022, 1023]
    // round to nearest even, |x| < 2^22 / 2^51 (the magic-number add, exact under the shared flags)
    MFO_HD inline float RintSmall(float x) { const float m = 12582912.0f; return (x + m) - m; }
    MFO_HD inline double RintSmallD(double x) { const double m = 6755399441055744.0; return (x + m) - m; }

    // IEEE sqrt, correctly rounded on both. MEASURED (G0, hipcc 5.7.1 / clang 17, gfx1101): __builtin_sqrtf on the DEVICE is NOT correctly rounded
    // (llvm.sqrt.f32 -> the fast v_sqrt_f32; 13% of 4M inputs differed from the host), while HIP's ::sqrtf (ocml, under the default
    // -fhip-fp32-correctly-rounded-divide-sqrt) matched glibc on every input. So the device side calls ::sqrtf, never the builtin.
#if defined(__HIP_DEVICE_COMPILE__)
    MFO_HD inline float Sqrt(float x) { return ::sqrtf(x); }
    MFO_HD inline double SqrtD(double x) { return ::sqrt(x); }
#else
    MFO_HD inline float Sqrt(float x) { return __builtin_sqrtf(x); }
    MFO_HD inline double SqrtD(double x) { return __builtin_sqrt(x); }
#endif

    MFO_HD inline float Hypot(float x, float y) {
        float a = Abs(x), b = Abs(y);
        if (Bits(a) == 0x7f800000u || Bits(b) == 0x7f800000u) return FromBits(0x7f800000u);
        if (IsNan(a) || IsNan(b)) return a + b;
        if (b > a) { const float t = a; a = b; b = t; }
        if (a == 0.0f) return 0.0f;
        if (a < 1e18f && b > 1e-18f) return Sqrt(a * a + b * b);
        const float r = b / a; return a * Sqrt(1.0f + r * r);
    }

    MFO_HD inline float Exp(float x) {
        if (IsNan(x)) return x;
        if (x > 88.72283935546875f) return FromBits(0x7f800000u);
        if (x < -103.97208404541015625f) return 0.0f;
        const float kf = RintSmall(x * 1.44269502162933349609f);
        const int k = static_cast<int>(kf);
        const float r = (x - kf * 0.693145751953125f) - kf * 1.428606765330187045e-06f;
        const float p = 1.0f + r * (1.0f + r * (0.5f + r * (1.66666671633720397949e-01f + r * (4.16666679084300994873e-02f + r * (8.33333376795053482056e-03f + r * (1.38888892251998186111e-03f + r * 1.98412701138295233250e-04f))))));
        const int h = k / 2;
        return (p * Pow2i(h)) * Pow2i(k - h);
    }

    MFO_HD inline float Log(float x) {
        std::uint32_t ix = Bits(x);
        if (IsNan(x)) return x;
        if (ix >> 31) return (ix & 0x7fffffffu) ? FromBits(0x7fc00000u) : FromBits(0xff800000u);   // < 0 NaN, -0 -inf
        if (ix == 0) return FromBits(0xff800000u);
        if (ix == 0x7f800000u) return x;
        int k = 0;
        if (ix < 0x00800000u) { k -= 25; x *= 33554432.0f; ix = Bits(x); }
        ix += 0x3f800000u - 0x3f3504f3u;
        k += static_cast<int>(ix >> 23) - 0x7f;
        ix = (ix & 0x007fffffu) + 0x3f3504f3u;
        const float f = FromBits(ix) - 1.0f;
        const float s = f / (2.0f + f), z = s * s, w = z * z;
        const float t1 = z * (0.66666662693f + w * 0.28498786688f), t2 = w * (0.40000972152f + w * 0.24279078841f);
        const float R = t2 + t1, hfsq = 0.5f * f * f, dk = static_cast<float>(k);
        return s * (hfsq + R) + dk * 9.0580006145e-06f - hfsq + f + dk * 6.9313812256e-01f;
    }

    MFO_HD inline float Atan(float x) {
        const float atanhi[4] = { 4.6364760399e-01f, 7.8539812565e-01f, 9.8279368877e-01f, 1.5707962513e+00f };
        const float atanlo[4] = { 5.0121582440e-09f, 3.7748947079e-08f, 3.4473217170e-08f, 7.5497894159e-08f };
        std::uint32_t ix = Bits(x); const bool sign = (ix >> 31) != 0; ix &= 0x7fffffffu; int id;
        if (ix >= 0x4c800000u) { if (IsNan(x)) return x; const float z = atanhi[3] + 7.5231638453e-37f; return sign ? -z : z; }
        if (ix < 0x3ee00000u) { if (ix < 0x39800000u) return x; id = -1; }
        else { x = Abs(x);
            if (ix < 0x3f980000u) { if (ix < 0x3f300000u) { id = 0; x = (2.0f * x - 1.0f) / (2.0f + x); } else { id = 1; x = (x - 1.0f) / (x + 1.0f); } }
            else { if (ix < 0x401c0000u) { id = 2; x = (x - 1.5f) / (1.0f + 1.5f * x); } else { id = 3; x = -1.0f / x; } } }
        const float z = x * x, w = z * z;
        const float s1 = z * (3.3333328366e-01f + w * (1.4253635705e-01f + w * 6.1687607318e-02f)), s2 = w * (-1.9999158382e-01f + w * -1.0648017377e-01f);
        if (id < 0) return x - x * (s1 + s2);
        const float r = atanhi[id] - ((x * (s1 + s2) - atanlo[id]) - x);
        return sign ? -r : r;
    }

    MFO_HD inline float Atan2(float y, float x) {
        const float pi = 3.1415927410e+00f, pi_lo = -8.7422776573e-08f, pio2 = 1.5707963705e+00f, pio4 = 7.8539818525e-01f, tpio4 = 2.3561944962e+00f;
        if (IsNan(x) || IsNan(y)) return x + y;
        std::uint32_t ix = Bits(x), iy = Bits(y);
        if (ix == 0x3f800000u) return Atan(y);
        const std::uint32_t m = ((iy >> 31) & 1u) | ((ix >> 30) & 2u);
        ix &= 0x7fffffffu; iy &= 0x7fffffffu;
        if (iy == 0) { switch (m) { case 0: case 1: return y; case 2: return pi; default: return -pi; } }
        if (ix == 0) return (m & 1u) ? -pio2 : pio2;
        if (ix == 0x7f800000u) {
            if (iy == 0x7f800000u) { switch (m) { case 0: return pio4; case 1: return -pio4; case 2: return tpio4; default: return -tpio4; } }
            switch (m) { case 0: return 0.0f; case 1: return -0.0f; case 2: return pi; default: return -pi; } }
        if (ix + (26u << 23) < iy || iy == 0x7f800000u) return (m & 1u) ? -pio2 : pio2;
        float z;
        if ((m & 2u) && iy + (26u << 23) < ix) z = 0.0f; else z = Atan(Abs(y / x));
        switch (m) { case 0: return z; case 1: return -z; case 2: return pi - (z - pi_lo); default: return (z - pi_lo) - pi; }
    }

    // ── double-internal kernels (musl __sindf / __cosdf polynomials, |r| <= pi/4) ──
    MFO_HD inline double SinPoly(double x) {
        const double S1 = -0x15555554cbac77.0p-55, S2 = 0x111110896efbb2.0p-59, S3 = -0x1a00f9e2cae774.0p-65, S4 = 0x16cd878c3b46a7.0p-71;
        const double z = x * x, w = z * z, r = S3 + z * S4, s = z * x;
        return (x + s * (S1 + z * S2)) + s * w * r;
    }
    MFO_HD inline double CosPoly(double x) {
        const double C0 = -0x1ffffffd0c5e81.0p-54, C1 = 0x155553e1053a42.0p-57, C2 = -0x16c087e80f1e27.0p-62, C3 = 0x199342e0ee5069.0p-68;
        const double z = x * x, w = z * z, r = C2 + z * C3;
        return ((1.0 + z * C0) + w * C1) + (w * z) * r;
    }
    // x = j * pi/2 + r (one Cody-Waite step in double: pio2_1 has 33 bits, so j * pio2_1 is exact for |j| < 2^20)
    MFO_HD inline int Reduce(float x, double& r) {
        const double xd = x, j = RintSmallD(xd * 6.36619772367581382433e-01);
        r = (xd - j * 1.57079632673412561417e+00) - j * 6.07710050650619224932e-11;
        return static_cast<int>(static_cast<long long>(j) & 3);
    }
    MFO_HD inline float Sin(float x) {
        const std::uint32_t ix = Bits(x) & 0x7fffffffu;
        if (ix >= 0x7f800000u) return x - x;
        if (ix >= 0x4e6e6b28u) return FromBits(0x7fc00000u);   // |x| >= 1e9: out of the reduction's range, a NaN (never a silent wrong value)
        if (ix < 0x39800000u) return x;
        double r; switch (Reduce(x, r)) { case 0: return static_cast<float>(SinPoly(r)); case 1: return static_cast<float>(CosPoly(r)); case 2: return static_cast<float>(-SinPoly(r)); default: return static_cast<float>(-CosPoly(r)); }
    }
    MFO_HD inline float Cos(float x) {
        const std::uint32_t ix = Bits(x) & 0x7fffffffu;
        if (ix >= 0x7f800000u) return x - x;
        if (ix >= 0x4e6e6b28u) return FromBits(0x7fc00000u);
        if (ix < 0x39800000u) return 1.0f;
        double r; switch (Reduce(x, r)) { case 0: return static_cast<float>(CosPoly(r)); case 1: return static_cast<float>(-SinPoly(r)); case 2: return static_cast<float>(-CosPoly(r)); default: return static_cast<float>(SinPoly(r)); }
    }

    // fdlibm's log polynomial in double, on a double from a positive finite float
    MFO_HD inline double LogD(double x) {
        std::uint64_t hx = BitsD(x); int k = static_cast<int>(hx >> 52) - 1023;   // a float's value is always a normal double
        hx &= 0x000fffffffffffffull;
        std::uint64_t mbits = hx | 0x3ff0000000000000ull; double m = FromBitsD(mbits);
        if (m > 1.41421356237309504880) { m *= 0.5; k += 1; }
        const double f = m - 1.0, s = f / (2.0 + f), z = s * s, w = z * z;
        const double t1 = w * (3.999999999940941908e-01 + w * (2.222219843214978396e-01 + w * 1.531383769920937332e-01));
        const double t2 = z * (6.666666666666735130e-01 + w * (2.857142874366239149e-01 + w * (1.818357216161805012e-01 + w * 1.479819860511658591e-01)));
        const double R = t2 + t1, hfsq = 0.5 * f * f, dk = static_cast<double>(k);
        return dk * 6.93147180369123816490e-01 - ((hfsq - (s * (hfsq + R) + dk * 1.90821492927058770002e-10)) - f);
    }
    // e^x in double for x in a float result's range (the caller clamps), Taylor to r^11 after an exact two-part ln2 reduction
    MFO_HD inline double ExpD(double x) {
        const double kd = RintSmallD(x * 1.44269504088896338700e+00);
        const int k = static_cast<int>(kd);
        const double r = (x - kd * 6.93147180369123816490e-01) - kd * 1.90821492927058770002e-10;
        double p = 2.505210838544172e-08;   // 1/11!
        p = 2.755731922398589e-07 + r * p; p = 2.7557319223985893e-06 + r * p; p = 2.48015873015873e-05 + r * p; p = 1.984126984126984e-04 + r * p;
        p = 1.388888888888889e-03 + r * p; p = 8.333333333333333e-03 + r * p; p = 4.1666666666666664e-02 + r * p; p = 1.6666666666666666e-01 + r * p;
        p = 0.5 + r * p; p = 1.0 + r * p; p = 1.0 + r * p;
        return p * Pow2iD(k);
    }

    MFO_HD inline float Pow(float x, float y) {
        const std::uint32_t ux = Bits(x), uy = Bits(y);
        if ((uy & 0x7fffffffu) == 0 || ux == 0x3f800000u) return 1.0f;
        if (IsNan(x) || IsNan(y)) return x + y;
        bool neg = false;
        if (ux >> 31) {   // x < 0: y must be an integer
            const float ay = Abs(y);
            if (ay >= 16777216.0f) neg = false;   // every float this large is an even integer
            else { const long long iy = static_cast<long long>(ay); if (static_cast<float>(iy) != ay) return FromBits(0x7fc00000u); neg = (iy & 1) != 0; }
        }
        const float ax = Abs(x);
        if (ax == 0.0f) { const float r = (uy >> 31) ? FromBits(0x7f800000u) : 0.0f; return neg ? -r : r; }
        if (Bits(ax) == 0x7f800000u) { const float r = (uy >> 31) ? 0.0f : FromBits(0x7f800000u); return neg ? -r : r; }
        if ((uy & 0x7fffffffu) == 0x7f800000u) { if (ax == 1.0f) return 1.0f; const bool big = (ax > 1.0f) != ((uy >> 31) != 0); return big ? FromBits(0x7f800000u) : 0.0f; }
        const double e = static_cast<double>(y) * LogD(static_cast<double>(ax));
        float r;
        if (e > 88.7228391116729996) r = FromBits(0x7f800000u);
        else if (e < -103.972077083991796) r = 0.0f;
        else r = static_cast<float>(ExpD(e));
        return neg ? -r : r;
    }

}
