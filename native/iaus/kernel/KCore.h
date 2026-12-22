// native/iaus/kernel/KCore.h -- the KERNEL SUBSET's foundation (Docs/research/2026-12/gpu-sim-plan.md section 4, slice G2).
// One text compiled by MSVC (the DLL), g++ (the CPU sim) and hipcc (the GPU sim, gfx1101). NOTHING CALLS IT YET (G3 onward move code in).
//
// The subset's rules (tools/gpu/klint.py refuses the rest inside native/iaus/kernel/ and in every MFO_HD function):
//   no heap (new / delete / malloc), no standard containers or strings, no std::function, no virtual, no exceptions, no RTTI, no mutable
//   static or thread_local, no std:: random engine or distribution (Philox below instead), no libm call (K:: below instead), no long double.
//   Inputs are KSpan views, outputs InlineVec (fixed capacity, LOUD overflow flag) or a caller's span. Element types are trivially copyable.
// Build rules every side shares (plan 5; tools/gpu/kcheck.sh builds with them): -ffp-contract=off, no -ffast-math, device denormals kept
//   (-fno-gpu-flush-denormals-to-zero), correctly rounded f32 divide and sqrt (hipcc's default -fhip-fp32-correctly-rounded-divide-sqrt).
//   Under them +, -, *, / and sqrt are IEEE correctly rounded on the host and on the device, so K::Port (built only from those and integer bit
//   work) gives the same bits on both. tools/gpu/probe kmath proves it on 1e8 inputs a function (tools/gpu/accept/g2.sh).
// K:: under MSVC (MFO_K_STD) forwards to std::, so a DLL caller's numbers do not move when code moves into the subset. The CPU sim, the
//   harness and the native/iaus tool builds pass -DMFO_K_STD=1 too until G7 (the sim keeps glibc: E1 bitwise vs main, slice G3); hipcc
//   (and kcheck's g++ unit) use K::Port. DLL vs sim differ at the last bit as they always have (MSVC's libm is not glibc's): not a drift of logic.
#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>

#if defined(__HIPCC__)
#define MFO_HD __host__ __device__
#else
#define MFO_HD
#endif

#if !defined(MFO_K_STD) && defined(_MSC_VER) && !defined(__HIPCC__) && !defined(__clang__)
#define MFO_K_STD 1
#endif
#if defined(MFO_K_STD) && defined(__HIPCC__)
#error "MFO_K_STD forwards K:: to the host's libm: never in a hipcc build"
#endif
#if defined(MFO_K_STD)
#include <cmath>  // klint-allow(include): the DLL's K:: forwards to std:: (plan 4)
#endif

namespace MFO::Kern {

    // ── views ──────────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
    // A read (or write) view over someone else's array: the DLL's std::vector data(), the sim's slot arrays. Never owns.
    template <class T>
    struct KSpan {
        T* data = nullptr;
        int count = 0;
        constexpr KSpan() = default;
        MFO_HD constexpr KSpan(T* d, int n) : data(d), count(n) {}
        template <class U, class = std::enable_if_t<std::is_same_v<const U, T>>>
        MFO_HD constexpr KSpan(KSpan<U> s) : data(s.data), count(s.count) {}   // KSpan<T> -> KSpan<const T>
        MFO_HD constexpr int size() const { return count; }
        MFO_HD constexpr bool empty() const { return count == 0; }
        MFO_HD constexpr T& operator[](int i) const { return data[i]; }
        template <class I>
            requires std::is_same_v<I, std::size_t>
        MFO_HD constexpr T& operator[](I i) const { return data[i]; }   // G5a: a text that also indexes a std::span
        MFO_HD constexpr T* begin() const { return data; }
        MFO_HD constexpr T* end() const { return data + count; }
    };

    // A fixed-capacity output list. Push past N refuses the element and sets `overflow` (sticky until Clear): a caller that sees it must
    // refuse the whole result LOUDLY (plan trap 4: a silent truncation is a behaviour change no gate sees on common fights).
    template <class T, int N>
    struct InlineVec {
        static_assert(N > 0, "InlineVec needs a capacity");
        static_assert(std::is_trivially_copyable_v<T>, "kernel element types are trivially copyable (POD rule)");
        T items[N];
        int count = 0;
        bool overflow = false;
        static constexpr int kCapacity = N;
        MFO_HD constexpr bool Push(const T& v) {
            if (count >= N) { overflow = true; return false; }
            items[count++] = v;
            return true;
        }
        MFO_HD constexpr void Clear() { count = 0; overflow = false; }
        MFO_HD constexpr int size() const { return count; }
        MFO_HD constexpr bool empty() const { return count == 0; }
        MFO_HD constexpr T& operator[](int i) { return items[i]; }
        MFO_HD constexpr const T& operator[](int i) const { return items[i]; }
        MFO_HD constexpr T* begin() { return items; }
        MFO_HD constexpr T* end() { return items + count; }
        MFO_HD constexpr const T* begin() const { return items; }
        MFO_HD constexpr const T* end() const { return items + count; }
        MFO_HD constexpr KSpan<T> Span() { return KSpan<T>(items, count); }
        MFO_HD constexpr KSpan<const T> Span() const { return KSpan<const T>(items, count); }
    };

}

namespace K {

    // ── bits ───────────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
    MFO_HD constexpr std::uint32_t Bits(float x) { return __builtin_bit_cast(std::uint32_t, x); }
    MFO_HD constexpr float FromBits(std::uint32_t u) { return __builtin_bit_cast(float, u); }
    MFO_HD constexpr std::uint64_t BitsD(double x) { return __builtin_bit_cast(std::uint64_t, x); }
    MFO_HD constexpr double FromBitsD(std::uint64_t u) { return __builtin_bit_cast(double, u); }
    MFO_HD constexpr bool IsNan(float x) { return (Bits(x) & 0x7fffffffu) > 0x7f800000u; }
    MFO_HD constexpr bool IsFinite(float x) { return (Bits(x) & 0x7fffffffu) < 0x7f800000u; }   // std::isfinite's answer on every float (G3)
    MFO_HD constexpr bool IsFiniteD(double x) { return (BitsD(x) & 0x7fffffffffffffffull) < 0x7ff0000000000000ull; }   // std::isfinite of a double (G5b)
    MFO_HD constexpr bool IsSnan(float x) { return IsNan(x) && (Bits(x) & 0x00400000u) == 0; }   // a signalling NaN: the quiet bit clear
    MFO_HD constexpr float Abs(float x) { return FromBits(Bits(x) & 0x7fffffffu); }
    MFO_HD constexpr float Pow2i(int e) { return FromBits(static_cast<std::uint32_t>(e + 127) << 23); }          // e in [-126, 127]
    MFO_HD constexpr double Pow2iD(int e) { return FromBitsD(static_cast<std::uint64_t>(e + 1023) << 52); }     // e in [-1022, 1023]
    // static_cast<int>(x), and x86's answer (INT_MIN) where C++ has none: a NaN, or a value no int holds. The device's own conversion saturates.
    MFO_HD constexpr int ToInt(float x) { return x >= -2147483648.0f && x < 2147483648.0f ? static_cast<int>(x) : -2147483647 - 1; }
    // The same for a double -> std::int64_t (cvttsd2si), and std::floor of a double: exact, so one text for every compiler (G5c, MovePass's Quant).
    MFO_HD constexpr std::int64_t ToInt64(double x) { return x >= -9223372036854775808.0 && x < 9223372036854775808.0 ? static_cast<std::int64_t>(x) : -9223372036854775807ll - 1; }
    MFO_HD constexpr double FloorD(double x) {
        if (!(x > -4503599627370496.0 && x < 4503599627370496.0) || x == 0.0) return x;   // from 2^52 every double is whole. NaN, infinity, -0: themselves
        const double whole = static_cast<double>(static_cast<std::int64_t>(x));
        return whole > x ? whole - 1.0 : whole;
    }
    // std::min as libstdc++ and MSVC write it (b < a ? b : a: the FIRST on a tie or a NaN). hipcc's clang 17 puts its own std::min in front of theirs on the
    // device, and that one returns the SECOND there (cuda_wrappers/algorithm; its std::max agrees): min(+0, -0) and min(1, NaN) differ (raycheck, G5a).
    template <class T>
    MFO_HD constexpr T Min(const T& a, const T& b) { return b < a ? b : a; }
    // round to nearest even, |x| < 2^22 / 2^51 (the magic-number add, exact under the shared flags)
    MFO_HD inline float RintSmall(float x) { const float m = 12582912.0f; return (x + m) - m; }
    MFO_HD inline double RintSmallD(double x) { const double m = 6755399441055744.0; return (x + m) - m; }

    namespace Port {

        // IEEE sqrt, correctly rounded on both sides. MEASURED (G0, hipcc 5.7.1 / clang 17, gfx1101): __builtin_sqrtf on the DEVICE is NOT
        // correctly rounded (llvm.sqrt.f32 lowers to the fast v_sqrt_f32; 13% of inputs differed), HIP's ::sqrtf is. Never the builtin there.
#if defined(__HIP_DEVICE_COMPILE__)
        MFO_HD inline float Sqrt(float x) { return ::sqrtf(x); }   // klint-allow(libm): the device's correctly rounded sqrt (G0 trap)
        MFO_HD inline double SqrtD(double x) { return ::sqrt(x); }  // klint-allow(libm): ocml f64 sqrt, correctly rounded (kmath proves Hypot)
#elif defined(_MSC_VER) && !defined(__clang__)
        MFO_HD inline float Sqrt(float x) { return std::sqrt(x); }   // klint-allow(libm): MSVC has no __builtin_sqrtf; IEEE sqrtss either way
        MFO_HD inline double SqrtD(double x) { return std::sqrt(x); }  // klint-allow(libm): sqrtsd
#else
        MFO_HD inline float Sqrt(float x) { return __builtin_sqrtf(x); }   // klint-allow(builtin-math): host only (sqrtss)
        MFO_HD inline double SqrtD(double x) { return __builtin_sqrt(x); }  // klint-allow(builtin-math): host only (sqrtsd)
#endif

        // IEEE floor and ceil, every float (G5a): exact, the zero's sign kept (floor(-0) = -0, ceil(-0.5) = -0). Past 2^23 a float is whole.
        MFO_HD constexpr float Floor(float x) {
            if (!((Bits(x) & 0x7fffffffu) < 0x4b000000u)) return x;
            const float t = static_cast<float>(static_cast<int>(x));
            return FromBits(Bits(t > x ? t - 1.0f : t) | (Bits(x) & 0x80000000u));
        }
        MFO_HD constexpr float Ceil(float x) {
            if (!((Bits(x) & 0x7fffffffu) < 0x4b000000u)) return x;
            const float t = static_cast<float>(static_cast<int>(x));
            return FromBits(Bits(t < x ? t + 1.0f : t) | (Bits(x) & 0x80000000u));
        }

        // IEEE trunc, every float (G5b): exact, the zero's sign kept.
        MFO_HD constexpr float Trunc(float x) {
            if (!((Bits(x) & 0x7fffffffu) < 0x4b000000u)) return x;
            return FromBits(Bits(static_cast<float>(static_cast<int>(x))) | (Bits(x) & 0x80000000u));
        }

        // glibc 2.35+'s hypotf: the float squares are exact in double, one rounded sum, one correctly rounded double sqrt, then to float.
        // G2 rewrite for host speed (G0's float version cost 13 ns against glibc's 6.7). Same bits as glibc 2.41's hypotf on finite input.
        MFO_HD inline float Hypot(float x, float y) {
            const std::uint32_t ax = Bits(x) & 0x7fffffffu, ay = Bits(y) & 0x7fffffffu;
            if (ax >= 0x7f800000u || ay >= 0x7f800000u) {
                if (ax == 0x7f800000u || ay == 0x7f800000u) return FromBits(0x7f800000u);   // an infinity wins over a NaN (C99 F.9.4.3)
                return x + y;
            }
            const double dx = x, dy = y;
            return static_cast<float>(SqrtD(dx * dx + dy * dy));
        }

        // musl's expf shape (float internals)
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

        // musl's logf shape (float internals)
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

        // musl's atanf shape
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

        // musl's acosf shape (G5b). Outside [-1, 1]: NaN
        MFO_HD inline float AcosR(float z) { return z * (1.6666586697e-01f + z * (-4.2743422091e-02f + z * -8.6563630030e-03f)) / (1.0f + z * -7.0662963390e-01f); }
        MFO_HD inline float Acos(float x) {
            const float hi = 1.5707962513e+00f, lo = 7.5497894159e-08f;
            const std::uint32_t hx = Bits(x), ix = hx & 0x7fffffffu;
            if (ix >= 0x3f800000u) {
                if (ix == 0x3f800000u) return (hx >> 31) ? 2.0f * hi + 7.5231638453e-37f : 0.0f;
                return FromBits(0x7fc00000u);
            }
            if (ix < 0x3f000000u) { if (ix <= 0x32800000u) return hi + 7.5231638453e-37f; return hi - (x - (lo - x * AcosR(x * x))); }
            if (hx >> 31) { const float z = (1.0f + x) * 0.5f, s = Sqrt(z), w = AcosR(z) * s - lo; return 2.0f * (hi - (s + w)); }
            const float z = (1.0f - x) * 0.5f, s = Sqrt(z), df = FromBits(Bits(s) & 0xfffff000u), c = (z - df * df) / (s + df), w = AcosR(z) * s + c;
            return 2.0f * (df + w);
        }

        // musl's atan2f shape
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

        // ── Sin / Cos: musl __sindf / __cosdf polynomials in double, |r| <= pi/4 (fp64 is 1/24 rate on gfx1101: G0 measured the cost) ──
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
        // x = j * pi/2 + r (one Cody-Waite step in double: pio2_1 has 33 bits, so j * pio2_1 is exact for |j| < 2^20). Accurate for |x| <= 1e5.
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

        // ── Pow (G2 rewrite for host speed; G0's division + Taylor-11 version cost 31 ns against glibc's 13) ──
        // log2|x| through a 64-row table (ARM optimized-routines' powf layout with 64 rows: OFF = 0x3f330000, z in [0.699, 1.398), c the middle
        // of each row's z range, |r| = |z/c - 1| <= 0.0077) and a degree-5 series of log2(1 + r); then 2^(e32/32) through a 32-row table and a
        // degree-5 series. All in double, no division, no float-to-int conversion. log2 is good to about 1e-11 relative, but its ABSOLUTE
        // error is multiplied by |y|, so near x = 1 with a large |y| the result before the one rounding to float is worse (review F4 measured
        // up to 0.714 ulp against the true value there; glibc 0.518). Not correctly rounded (150^4 on a float midpoint rounds the other way).
        // Against glibc: <= 1 ulp MEASURED, not proven: kmath gates it on 1e8 inputs over the strata (x in [0, 1) and [1e-3, 1e4], x within
        // 2000 ulp of 1 with |y| up to 3e5, the overflow / underflow edges) plus a specials grid (tools/gpu/probe, check_specials_Pow).
        // Tables: invc = 1/c, logc = log2(c), T[j] = 2^(j/32), Python doubles (float.hex()):
        //   c = (f(OFF + (i << 17)) + f(OFF + ((i + 1) << 17))) / 2, invc = 1.0 / c, logc = -math.log2(invc); T[j] = 2 ** (j / 32)
        MFO_HD inline double Log2Row(int i, double& invc) {
            static constexpr double kInvc[64] = { 0x1.6c16c16c16c17p+0, 0x1.6816816816817p+0, 0x1.642c8590b2164p+0, 0x1.6058160581606p+0, 0x1.5c9882b931057p+0, 0x1.58ed2308158edp+0,
                0x1.5555555555555p+0, 0x1.51d07eae2f815p+0, 0x1.4e5e0a72f0539p+0, 0x1.4afd6a052bf5bp+0, 0x1.47ae147ae147bp+0, 0x1.446f86562d9fbp+0, 0x1.4141414141414p+0,
                0x1.3e22cbce4a902p+0, 0x1.3b13b13b13b14p+0, 0x1.3813813813814p+0, 0x1.3521cfb2b78c1p+0, 0x1.323e34a2b10bfp+0, 0x1.2f684bda12f68p+0, 0x1.2c9fb4d812ca0p+0,
                0x1.29e4129e4129ep+0, 0x1.27350b8812735p+0, 0x1.2492492492492p+0, 0x1.21fb78121fb78p+0, 0x1.1f7047dc11f70p+0, 0x1.1cf06ada2811dp+0, 0x1.1a7b9611a7b96p+0,
                0x1.1811811811812p+0, 0x1.15b1e5f75270dp+0, 0x1.135c81135c811p+0, 0x1.1111111111111p+0, 0x1.0ecf56be69c90p+0, 0x1.0c9714fbcda3bp+0, 0x1.0a6810a6810a7p+0,
                0x1.0842108421084p+0, 0x1.0624dd2f1a9fcp+0, 0x1.0410410410410p+0, 0x1.0204081020408p+0, 0x1.ff007fc01ff00p-1, 0x1.f81f81f81f820p-1, 0x1.f07c1f07c1f08p-1,
                0x1.e9131abf0b767p-1, 0x1.e1e1e1e1e1e1ep-1, 0x1.dae6076b981dbp-1, 0x1.d41d41d41d41dp-1, 0x1.cd85689039b0bp-1, 0x1.c71c71c71c71cp-1, 0x1.c0e070381c0e0p-1,
                0x1.bacf914c1bad0p-1, 0x1.b4e81b4e81b4fp-1, 0x1.af286bca1af28p-1, 0x1.a98ef606a63bep-1, 0x1.a41a41a41a41ap-1, 0x1.9ec8e951033d9p-1, 0x1.999999999999ap-1,
                0x1.948b0fcd6e9e0p-1, 0x1.8f9c18f9c18fap-1, 0x1.8acb90f6bf3aap-1, 0x1.8618618618618p-1, 0x1.8181818181818p-1, 0x1.7d05f417d05f4p-1, 0x1.78a4c8178a4c8p-1,
                0x1.745d1745d1746p-1, 0x1.702e05c0b8170p-1 };
            static constexpr double kLogc[64] = { -0x1.042bd4b9a7c99p-1, -0x1.f804ae8d0cd04p-2, -0x1.e7df5fe538ab3p-2, -0x1.d7e6c0abc357bp-2, -0x1.c819dc2d45fe4p-2,
                -0x1.b877c57b1b06fp-2, -0x1.a8ff971810a5dp-2, -0x1.99b072a96c6b2p-2, -0x1.8a8980abfbd30p-2, -0x1.7b89f02cf2aafp-2, -0x1.6cb0f6865c8ebp-2, -0x1.5dfdcf1eeae0fp-2,
                -0x1.4f6fbb2cec598p-2, -0x1.4106017c3eca0p-2, -0x1.32bfee370ee6ap-2, -0x1.249cd2b13cd6fp-2, -0x1.169c05363f157p-2, -0x1.08bce0d95fa36p-2, -0x1.f5fd8a9063e32p-3,
                -0x1.dac22d3e441d6p-3, -0x1.bfc67a7fff4cap-3, -0x1.a5094b54d2828p-3, -0x1.8a8980abfbd30p-3, -0x1.7046031c79f84p-3, -0x1.563dc29ffacafp-3, -0x1.3c6fb650cde51p-3,
                -0x1.22dadc2ab3496p-3, -0x1.097e38ce6064ep-3, -0x1.e0b1ae8f2fd56p-4, -0x1.aed391ab6674ap-4, -0x1.7d60496cfbb4bp-4, -0x1.4c560fe68af8bp-4, -0x1.1bb32a60054a2p-4,
                -0x1.d6ebd1f1fec14p-5, -0x1.77394c9d958d0p-5, -0x1.184b8e4c56afcp-5, -0x1.743ee861f353fp-6, -0x1.72c7ba20f731cp-7, 0x1.70f83ff0a761dp-9, 0x1.6e79685c2d212p-6,
                0x1.6bad3758efd81p-5, 0x1.0eb389fa29f9dp-4, 0x1.663f6fac91318p-4, 0x1.bc84240adabb9p-4, 0x1.08c588cda79e5p-3, 0x1.32ae9e278ae19p-3, 0x1.5c01a39fbd68bp-3,
                0x1.84c2bd02f03b6p-3, 0x1.acf5e2db4ec91p-3, 0x1.d49ee4c32596cp-3, 0x1.fbc16b902680dp-3, 0x1.11307dad30b74p-2, 0x1.24407ab0e073ap-2, 0x1.37124cea4cdedp-2,
                0x1.49a784bcd1b8ap-2, 0x1.5c01a39fbd689p-2, 0x1.6e221cd9d0cddp-2, 0x1.800a563161c53p-2, 0x1.91bba891f170ap-2, 0x1.a33760a7f6051p-2, 0x1.b47ebf73882a1p-2,
                0x1.c592fad295b57p-2, 0x1.d6753e032ea0ep-2, 0x1.e726aa1e754d3p-2 };
            invc = kInvc[i & 63];
            return kLogc[i & 63];
        }
        MFO_HD inline double Exp2Row(int j) {
            static constexpr double kT[32] = { 0x1.0000000000000p+0, 0x1.059b0d3158574p+0, 0x1.0b5586cf9890fp+0, 0x1.11301d0125b51p+0, 0x1.172b83c7d517bp+0, 0x1.1d4873168b9aap+0,
                0x1.2387a6e756238p+0, 0x1.29e9df51fdee1p+0, 0x1.306fe0a31b715p+0, 0x1.371a7373aa9cbp+0, 0x1.3dea64c123422p+0, 0x1.44e086061892dp+0, 0x1.4bfdad5362a27p+0,
                0x1.5342b569d4f82p+0, 0x1.5ab07dd485429p+0, 0x1.6247eb03a5585p+0, 0x1.6a09e667f3bcdp+0, 0x1.71f75e8ec5f74p+0, 0x1.7a11473eb0187p+0, 0x1.82589994cce13p+0,
                0x1.8ace5422aa0dbp+0, 0x1.93737b0cdc5e5p+0, 0x1.9c49182a3f090p+0, 0x1.a5503b23e255dp+0, 0x1.ae89f995ad3adp+0, 0x1.b7f76f2fb5e47p+0, 0x1.c199bdd85529cp+0,
                0x1.cb720dcef9069p+0, 0x1.d5818dcfba487p+0, 0x1.dfc97337b9b5fp+0, 0x1.ea4afa2a490dap+0, 0x1.f50765b6e4540p+0 };
            return kT[j & 31];
        }
        // log2 of a positive finite float given by its bits (subnormals pre-scaled by the caller)
        MFO_HD inline double Log2Bits(std::uint32_t ix) {
            const std::uint32_t tmp = ix - 0x3f330000u;
            const int i = static_cast<int>((tmp >> 17) & 63u);
            const std::uint32_t top = tmp & 0xff800000u;
            const int k = static_cast<std::int32_t>(top) >> 23;   // arithmetic shift (C++20)
            double invc; const double logc = Log2Row(i, invc);
            const double r = static_cast<double>(FromBits(ix - top)) * invc - 1.0;
            // log2(1 + r) = sum (-1)^(n+1) r^n / (n ln 2), n = 1..5, in Estrin's scheme (short dependency chains: the host's speed), one fixed
            // order of operations on every side
            const double r2 = r * r, r4 = r2 * r2;
            const double a = 0x1.71547652b82fep+0 + r * -0x1.71547652b82fep-1, b = 0x1.ec709dc3a03fep-2 + r * -0x1.71547652b82fep-2;
            const double p = r * ((a + r2 * b) + r4 * 0x1.2776c50ef9bfep-2);
            return (logc + static_cast<double>(k)) + p;
        }
        // 2^(e32 / 32) for e32 in (-4832, 4096) (the float result's whole range). k = rint(e32) is read from the bits of e32 + 1.5 * 2^52 (no
        // float-to-int conversion), r = e32 - k is exact, |r| <= 1/2; the row's scale 2^(k >> 5) is added to the table entry's exponent field.
        MFO_HD inline double Exp2Scaled(double e32) {
            const double shift = 0x1.8p52, kd0 = e32 + shift;
            const int k = static_cast<std::int32_t>(static_cast<std::uint32_t>(BitsD(kd0)));   // the low 32 bits hold k (two's complement)
            const double r = e32 - (kd0 - shift);
            const double r2 = r * r;
            const double p = (1.0 + r * 0x1.62e42fefa39efp-6) + r2 * ((0x1.ebfbdff82c58ep-13 + r * 0x1.c6b08d704a0bfp-20) + r2 * (0x1.3b2ab6fba4e77p-27 + r * 0x1.5d87fe78a6730p-35));
            const std::uint64_t t = BitsD(Exp2Row(k)) + (static_cast<std::uint64_t>(static_cast<std::int64_t>(k >> 5)) << 52);   // k >> 5 = floor(k / 32)
            return FromBitsD(t) * p;
        }
        // x > 0 normal or pre-scaled subnormal bits, x != 1, y finite and not 0
        MFO_HD inline float PowPositive(std::uint32_t ix, float y) {
            const double e32 = (static_cast<double>(y) * 32.0) * Log2Bits(ix);   // y * 32 is exact
            if (e32 >= 4096.0) return FromBits(0x7f800000u);
            if (e32 <= -4832.0) return 0.0f;
            return static_cast<float>(Exp2Scaled(e32));
        }
        // The special cases follow C99 Annex F.9.4.4 and match glibc's powf (the kmath probe's specials grid gates it: every zero and infinity
        // bit for bit, sign included; a NaN by NaN-ness, not payload): y = +-0 or x = +1 give 1 (even with a NaN), a signalling NaN there gives NaN as glibc
        // does; then NaN in, NaN out; y = +-inf; then x = +-0 and x = +-inf, which never give NaN (their sign survives only for an odd integer
        // y); only then a negative finite x with a non-integer y is NaN.
        MFO_HD inline float Pow(float x, float y) {
            const std::uint32_t ux = Bits(x), uy = Bits(y);
            if (ux == 0x3f800000u) return IsSnan(y) ? x + y : 1.0f;
            if (ux - 0x00800000u < 0x7f000000u && (uy & 0x7fffffffu) - 1u < 0x7f7fffffu) return PowPositive(ux, y);   // x > 0 normal finite, y finite != 0
            if ((uy & 0x7fffffffu) == 0) return IsSnan(x) ? x + y : 1.0f;
            if (IsNan(x) || IsNan(y)) return x + y;
            const float ax = Abs(x);
            if ((uy & 0x7fffffffu) == 0x7f800000u) { if (ax == 1.0f) return 1.0f; const bool big = (ax > 1.0f) != ((uy >> 31) != 0); return big ? FromBits(0x7f800000u) : 0.0f; }
            // y finite, not 0: 0 = not an integer, 1 = odd integer, 2 = even integer
            int yint = 2;
            const float ay = Abs(y);
            if (ay < 16777216.0f) { const long long iy = static_cast<long long>(ay); yint = static_cast<float>(iy) != ay ? 0 : ((iy & 1) ? 1 : 2); }   // every float >= 2^24 is even
            const bool neg = (ux >> 31) != 0 && yint == 1;   // the result takes x's sign only for an odd integer y
            if (ax == 0.0f) { const float r = (uy >> 31) ? FromBits(0x7f800000u) : 0.0f; return neg ? -r : r; }
            if (Bits(ax) == 0x7f800000u) { const float r = (uy >> 31) ? 0.0f : FromBits(0x7f800000u); return neg ? -r : r; }
            if ((ux >> 31) != 0 && yint == 0) return FromBits(0x7fc00000u);   // negative finite x, non-integer y
            std::uint32_t ix = Bits(ax);
            if (ax == 1.0f) return neg ? -1.0f : 1.0f;
            if (ix < 0x00800000u) { ix = Bits(ax * 8388608.0f); ix -= 23u << 23; }   // subnormal: scale by 2^23 (exact), take 23 off the exponent
            const float r = PowPositive(ix, y);
            return neg ? -r : r;
        }

    }

    // ── what kernel code calls ─────────────────────────────────────────────────────────────────────────────────────────────────────────
#if defined(MFO_K_STD)
    inline float Sqrt(float x) { return std::sqrt(x); }                  // klint-allow(libm): the DLL keeps its numbers (plan 4)
    inline float Hypot(float x, float y) { return std::hypot(x, y); }    // klint-allow(libm): MSVC forward
    inline float Exp(float x) { return std::exp(x); }                    // klint-allow(libm): MSVC forward
    inline float Log(float x) { return std::log(x); }                    // klint-allow(libm): MSVC forward
    inline float Pow(float x, float y) { return std::pow(x, y); }        // klint-allow(libm): MSVC forward
    inline float Sin(float x) { return std::sin(x); }                    // klint-allow(libm): MSVC forward
    inline float Cos(float x) { return std::cos(x); }                    // klint-allow(libm): MSVC forward
    inline float Atan(float x) { return std::atan(x); }                  // klint-allow(libm): MSVC forward
    inline float Atan2(float y, float x) { return std::atan2(y, x); }    // klint-allow(libm): MSVC forward
    inline float Floor(float x) { return std::floor(x); }                // MSVC forward (G5a)
    inline float Ceil(float x) { return std::ceil(x); }                  // MSVC forward (G5a)
    inline float Trunc(float x) { return std::trunc(x); }                // MSVC forward (G5b)
    inline float Acos(float x) { return std::acos(x); }                  // klint-allow(libm): MSVC forward (G5b)
#else
    MFO_HD inline float Sqrt(float x) { return Port::Sqrt(x); }
    MFO_HD inline float Hypot(float x, float y) { return Port::Hypot(x, y); }
    MFO_HD inline float Exp(float x) { return Port::Exp(x); }
    MFO_HD inline float Log(float x) { return Port::Log(x); }
    MFO_HD inline float Pow(float x, float y) { return Port::Pow(x, y); }
    MFO_HD inline float Sin(float x) { return Port::Sin(x); }
    MFO_HD inline float Cos(float x) { return Port::Cos(x); }
    MFO_HD inline float Atan(float x) { return Port::Atan(x); }
    MFO_HD inline float Atan2(float y, float x) { return Port::Atan2(y, x); }
    MFO_HD inline float Floor(float x) { return Port::Floor(x); }
    MFO_HD inline float Ceil(float x) { return Port::Ceil(x); }
    MFO_HD inline float Trunc(float x) { return Port::Trunc(x); }
    MFO_HD inline float Acos(float x) { return Port::Acos(x); }
#endif

    // ── Philox 4x32-10 (Salmon et al. 2011, Random123's constants): a counter-based generator, the same bits on every compiler and device ──
    // Plan 5: keyed by (stream seed, body, draw site, counter), it replaces std:: engines and distributions (library-defined, not
    // reproducible on the device). G7 maps the sim's per-site streams onto Draw(); G2 only provides and proves it (known answers below).
    struct Philox4 { std::uint32_t v[4]; };
    MFO_HD constexpr Philox4 Philox4x32_10(Philox4 c, std::uint32_t k0, std::uint32_t k1) {
        for (int round = 0; round < 10; ++round) {
            if (round) { k0 += 0x9E3779B9u; k1 += 0xBB67AE85u; }
            const std::uint64_t p0 = static_cast<std::uint64_t>(0xD2511F53u) * c.v[0], p1 = static_cast<std::uint64_t>(0xCD9E8D57u) * c.v[2];
            const std::uint32_t hi0 = static_cast<std::uint32_t>(p0 >> 32), lo0 = static_cast<std::uint32_t>(p0);
            const std::uint32_t hi1 = static_cast<std::uint32_t>(p1 >> 32), lo1 = static_cast<std::uint32_t>(p1);
            c = Philox4{ { hi1 ^ c.v[1] ^ k0, lo1, hi0 ^ c.v[3] ^ k1, lo0 } };
        }
        return c;
    }
    // One block of four 32-bit draws: key = the 64-bit stream seed, counter = (draw counter lo, hi, body, site).
    MFO_HD constexpr Philox4 Draw(std::uint64_t seed, std::uint32_t body, std::uint32_t site, std::uint64_t counter) {
        return Philox4x32_10(Philox4{ { static_cast<std::uint32_t>(counter), static_cast<std::uint32_t>(counter >> 32), body, site } },
                             static_cast<std::uint32_t>(seed), static_cast<std::uint32_t>(seed >> 32));
    }
    // [0, 1) from the top 24 / 53 bits: exact conversions, no rounding, the same on every side
    MFO_HD constexpr float U01f(std::uint32_t u) { return static_cast<float>(u >> 8) * 0x1.0p-24f; }
    MFO_HD constexpr double U01d(std::uint32_t hi, std::uint32_t lo) { return static_cast<double>(((static_cast<std::uint64_t>(hi) << 32) | lo) >> 11) * 0x1.0p-53; }

    // Random123's known-answer vectors (kat_vectors, philox4x32 10): kcheck static_asserts them on g++, hipcc and MSVC.
    struct PhiloxKat { Philox4 ctr; std::uint32_t k0, k1; Philox4 want; };
    inline constexpr PhiloxKat kPhiloxKat[3] = {
        { { { 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u } }, 0x00000000u, 0x00000000u, { { 0x6627e8d5u, 0xe169c58du, 0xbc57ac4cu, 0x9b00dbd8u } } },
        { { { 0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu } }, 0xffffffffu, 0xffffffffu, { { 0x408f276du, 0x41c83b0eu, 0xa20bc7c6u, 0x6d5451fdu } } },
        { { { 0x243f6a88u, 0x85a308d3u, 0x13198a2eu, 0x03707344u } }, 0xa4093822u, 0x299f31d0u, { { 0xd16cfe09u, 0x94fdccebu, 0x5001e420u, 0x24126ea1u } } },
    };
    MFO_HD constexpr bool PhiloxKatPasses() {
        for (const PhiloxKat& t : kPhiloxKat) {
            const Philox4 g = Philox4x32_10(t.ctr, t.k0, t.k1);
            for (int i = 0; i < 4; ++i) if (g.v[i] != t.want.v[i]) return false;
        }
        return true;
    }

}
