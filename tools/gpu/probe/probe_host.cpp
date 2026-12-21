// tools/gpu/probe/probe_host.cpp -- G0 / G2 probe, the host side (g++, the sim's compiler). Subcommands, each writes "key value" lines to <out>
// and exits 0 when its own checks pass, 1 when one fails, 2 on a HIP error:
//   info  <out>                         (a) the device, the runtime, a hello kernel read back
//   kmath <out> <N>                     (b) K:: on the GPU vs K:: on the host, bit for bit, N inputs a function; accuracy against glibc; rates
//   fp    <out>                         (c) fp32 / fp64 multiply-add rates, launch latency
//   desk  <out> <seconds> <targetMs>    desktop: back-to-back bounded kernels of about targetMs each, the launch time distribution
//   kcore <out> <N>                     (G2) Philox 4x32-10: known answers on host and device, N counters device vs host bit for bit, the
//                                        [0, 1) conversions; InlineVec's overflow flag on host and device
// G0's (d) rays subcommand left with RayK.h in G2 (plan 8, G2 row); its numbers are in the plan's section 9.
// Run under `taskset -c 0-3 nice -n 19` (tools/gpu/accept/g0.sh): a tuning round may own cores 4-15.
#include "Probe.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace {

    using Clock = std::chrono::steady_clock;
    double Sec(Clock::time_point a) { return std::chrono::duration<double>(Clock::now() - a).count(); }
    constexpr int kThreads = 4;

    template <class Fn> void Par(int threads, std::size_t n, Fn fn) {   // fn(begin, end) over contiguous ranges
        std::vector<std::thread> ts; const std::size_t per = (n + threads - 1) / threads;
        for (int t = 0; t < threads; ++t) { const std::size_t b = std::min(n, per * t), e = std::min(n, b + per); ts.emplace_back([=] { fn(b, e); }); }
        for (auto& t : ts) t.join();
    }

    struct Out {
        std::FILE* f; bool ok = true;
        explicit Out(const char* p) : f(std::fopen(p, "w")) { if (!f) { std::perror(p); std::exit(2); } }
        ~Out() { std::fclose(f); }
        void Kv(const char* k, const std::string& v) { std::fprintf(f, "%s %s\n", k, v.c_str()); std::fflush(f); }
        void Kd(const char* k, double v) { char b[64]; std::snprintf(b, sizeof b, "%.6g", v); Kv(k, b); }
        void Check(const char* name, bool pass, const std::string& why) { Kv((std::string("check_") + name).c_str(), pass ? "PASS" : ("FAIL " + why)); ok = ok && pass; }
    };
    [[noreturn]] void HipFail(Out& o, const char* what) { o.Kv("hip_error", std::string(what) + ": " + Probe::DevError()); std::exit(2); }

    float Glibc(int fn, float a, float b) {
        using namespace Probe;
        switch (fn) {
            case kSqrt: return std::sqrt(a); case kHypot: return std::hypot(a, b); case kExp: return std::exp(a); case kLog: return std::log(a); case kPow: return std::pow(a, b);
            case kSin: return std::sin(a); case kCos: return std::cos(a); case kAtan2: return std::atan2(a, b); case kAtan: return std::atan(a);
            case kFloor: return std::floor(a); case kCeil: return std::ceil(a); case kTrunc: return std::trunc(a); case kAcos: return std::acos(a); default: return a / b;
        }
    }
    bool IsNanBits(std::uint32_t u) { return (u & 0x7fffffffu) > 0x7f800000u; }
    long long Ord(std::uint32_t u) { return (u >> 31) ? -static_cast<long long>(u & 0x7fffffffu) : static_cast<long long>(u); }
    long long Ulp(std::uint32_t a, std::uint32_t b) { const long long d = Ord(a) - Ord(b); return d < 0 ? -d : d; }

    // ── (a) ──
    int Info(const char* out) {
        Out o(out); Probe::DevInfo d{};
        if (Probe::DevInfoGet(&d)) HipFail(o, "hipGetDeviceProperties");
        int ok = 0; if (Probe::DevHello(&ok)) HipFail(o, "hello kernel");
        o.Kv("device", d.name); o.Kv("arch", d.arch); o.Kd("compute_units_reported", d.cus); o.Kd("vram_bytes", static_cast<double>(d.mem)); o.Kd("clock_khz", d.clockKHz);
        o.Kd("hip_runtime", d.runtime); o.Kd("hip_driver", d.driver);
        o.Check("arch_gfx1101", std::strncmp(d.arch, "gfx1101", 7) == 0, d.arch);
        o.Check("hello_readback", ok == 1, "a kernel's writes did not read back");
        return o.ok ? 0 : 1;
    }

    // ── (b) ──
    int Kmath(const char* out, std::uint64_t N, const std::vector<std::string>& only) {
        Out o(out); o.Kd("inputs_per_function", static_cast<double>(N));
        const std::uint32_t chunk = 1u << 22;
        std::vector<std::uint32_t> gk(chunk), gn(chunk);
        const double kHostSpeedGate = 1.5;   // K::Pow / K::Hypot at most this many times glibc's time on the host (G0: 2.4 and 1.9)
        const long long kUlpGate[Probe::kFnN] = { 0, 2, 2, 2, 1, 1, 1, 2, 2, 0, 0, 0, 0, 2 };   // the accuracy gate against glibc, in-domain inputs (Sqrt, Div: correctly rounded; Floor, Ceil, Trunc: exact)
        for (int fn = 0; fn < Probe::kFnN; ++fn) {
            const std::string F = Probe::kFnNames[fn];
            if (!only.empty() && std::find(only.begin(), only.end(), F) == only.end()) continue;
            std::atomic<long long> diffK{ 0 }, nanPayload{ 0 }, natDiff{ 0 }, domN{ 0 }, glibcDiff{ 0 }; std::atomic<long long> maxUlp{ 0 }, maxUlpNat{ 0 };
            std::uint32_t worstA = 0, worstB = 0; std::atomic<std::uint64_t> worstAt{ ~0ull };
            double gpuMs = 0;
            for (std::uint64_t base = 0; base < N; base += chunk) {
                const std::uint32_t n = static_cast<std::uint32_t>(std::min<std::uint64_t>(chunk, N - base)); float ms = 0;
                if (Probe::DevKmath(fn, base, n, gk.data(), gn.data(), &ms)) HipFail(o, "kmath kernel");
                gpuMs += ms;
                Par(kThreads, n, [&](std::size_t b, std::size_t e) {
                    long long gd = 0, dk = 0, np = 0, nd = 0, dn = 0, mu = 0, mun = 0;
                    for (std::size_t j = b; j < e; ++j) { float a, bb; bool dom; Probe::Input(fn, base + j, a, bb, dom);
                        const std::uint32_t hk = K::Bits(Probe::Eval(fn, a, bb)), hg = K::Bits(Glibc(fn, a, bb));
                        if (hk != hg && !(IsNanBits(hk) && IsNanBits(hg))) ++gd;
                        if (hk != gk[j]) { if (IsNanBits(hk) && IsNanBits(gk[j])) ++np; else { ++dk; std::uint64_t w = worstAt.load(); while (base + j < w && !worstAt.compare_exchange_weak(w, base + j)) {} } }
                        if (gn[j] != hg && !(IsNanBits(gn[j]) && IsNanBits(hg))) ++nd;
                        if (dom && !IsNanBits(hk) && !IsNanBits(hg) && (hk & 0x7fffffffu) < 0x7f800000u && (hg & 0x7fffffffu) < 0x7f800000u) { ++dn; mu = std::max(mu, Ulp(hk, hg)); mun = std::max(mun, Ulp(gn[j], hg)); }
                        else if (dom && (IsNanBits(hk) != IsNanBits(hg))) { ++dn; mu = std::max(mu, 1LL << 40); } }
                    diffK += dk; nanPayload += np; natDiff += nd; domN += dn; glibcDiff += gd;
                    long long c = maxUlp.load(); while (mu > c && !maxUlp.compare_exchange_weak(c, mu)) {}
                    c = maxUlpNat.load(); while (mun > c && !maxUlpNat.compare_exchange_weak(c, mun)) {} });
            }
            if (worstAt.load() != ~0ull) { bool dom; float a, b; Probe::Input(fn, worstAt.load(), a, b, dom); worstA = K::Bits(a); worstB = K::Bits(b); }
            // rates: GPU K:: evals per second, host K:: and glibc ns a call (one thread)
            float rms = 0; const std::uint32_t rn = 1u << 22; const int reps = 8;
            if (Probe::DevKmathRate(fn, rn, reps, &rms)) HipFail(o, "kmath rate kernel");
            const std::size_t hn = 1u << 21; std::vector<float> A(hn), B(hn); for (std::size_t j = 0; j < hn; ++j) { bool dom; Probe::Input(fn, j, A[j], B[j], dom); }
            std::uint32_t sink = 0; double kNs = 1e30, gNs = 1e30;   // best of 3 each, interleaved (a loaded host: the ratio is what is read)
            for (int rep = 0; rep < 3; ++rep) {
                auto t0 = Clock::now(); for (std::size_t j = 0; j < hn; ++j) sink += K::Bits(Probe::Eval(fn, A[j], B[j])); kNs = std::min(kNs, Sec(t0) * 1e9 / hn);
                t0 = Clock::now(); for (std::size_t j = 0; j < hn; ++j) sink += K::Bits(Glibc(fn, A[j], B[j])); gNs = std::min(gNs, Sec(t0) * 1e9 / hn); }
            char line[512];
            std::snprintf(line, sizeof line, "gpu_vs_host_diffs=%lld nan_payload_diffs=%lld domain_inputs=%lld maxulp_vs_glibc=%lld device_libm_vs_glibc_diffs=%lld device_libm_maxulp=%lld gpu_Geval_s=%.3f host_K_ns=%.2f host_glibc_ns=%.2f gpu_ms_total=%.1f sink=%u",
                diffK.load(), nanPayload.load(), domN.load(), maxUlp.load(), natDiff.load(), maxUlpNat.load(), double(rn) * reps / (rms * 1e-3) / 1e9, kNs, gNs, gpuMs, sink & 1u);
            o.Kv(("kmath_" + F).c_str(), line);
            char why[160]; std::snprintf(why, sizeof why, "%lld differences, first at input 0x%08x 0x%08x", diffK.load(), worstA, worstB);
            o.Check(("bitwise_" + F).c_str(), diffK.load() == 0, why);
            std::snprintf(why, sizeof why, "max %lld ulp > %lld", maxUlp.load(), kUlpGate[fn]);
            o.Check(("accuracy_" + F).c_str(), maxUlp.load() <= kUlpGate[fn], why);
            if (fn == Probe::kFloor || fn == Probe::kCeil || fn == Probe::kTrunc) o.Check(("exact_" + F).c_str(), glibcDiff.load() == 0, std::to_string(glibcDiff.load()) + " of all inputs differ from glibc");   // G5a: every float, the zero's sign too
            if (fn == Probe::kPow) {   // G2 fix round (review F1): the specials grid (Probe.h, inputs 0 .. 47^2 - 1) against glibc powf. Every result
                // whose operand is special (+-0, +-inf, NaN, |x| = 1) or whose result is 0, inf or NaN must match glibc bit for bit (a NaN: NaN-ness
                // only, x86's default NaN is negative, the GPU's positive); the rest (finite, nonzero, the regular path) must have glibc's sign and
                // lie within the accuracy gate (1 ulp: K::Pow is not correctly rounded, e.g. 150^4 sits exactly on a float midpoint).
                // The device equals the host on the same inputs through check_bitwise_Pow (they head the stream).
                long long exact = 0, near = 0, bad = 0; std::string first;
                const auto special = [](std::uint32_t u) { const std::uint32_t m = u & 0x7fffffffu; return m == 0 || m >= 0x7f800000u; };
                for (int i = 0; i < Probe::kPowSpecialsN * Probe::kPowSpecialsN; ++i) { float a, bb; bool dom; Probe::Input(fn, static_cast<std::uint64_t>(i), a, bb, dom);
                    const std::uint32_t hk = K::Bits(K::Pow(a, bb)), hg = K::Bits(Glibc(fn, a, bb));
                    bool ok;
                    if (IsNanBits(hk) || IsNanBits(hg)) ok = IsNanBits(hk) && IsNanBits(hg);
                    else if (hk == hg) ok = true;
                    else ok = !special(K::Bits(a)) && !special(K::Bits(bb)) && (K::Bits(a) & 0x7fffffffu) != 0x3f800000u && !special(hg) && !special(hk)
                              && (hk >> 31) == (hg >> 31) && Ulp(hk, hg) <= kUlpGate[fn];
                    if (!ok) { ++bad; if (first.empty()) { char w[96]; std::snprintf(w, sizeof w, "x=0x%08x y=0x%08x K=0x%08x glibc=0x%08x", K::Bits(a), K::Bits(bb), hk, hg); first = w; } }
                    else if (hk == hg || (IsNanBits(hk) && IsNanBits(hg))) ++exact; else ++near; }
                o.Kv("specials_Pow", "pairs=" + std::to_string(Probe::kPowSpecialsN * Probe::kPowSpecialsN) + " exact=" + std::to_string(exact) + " within_1ulp_regular=" + std::to_string(near) + " bad=" + std::to_string(bad));
                o.Check("specials_Pow", bad == 0, std::to_string(bad) + " pairs differ from glibc powf, first " + first);
            }
            if (fn == Probe::kPow || fn == Probe::kHypot) {   // G2: the two rewrites must be cheap on the host before the sim switches to them (plan 9)
                std::snprintf(why, sizeof why, "host K:: %.2f ns > %.2f x glibc %.2f ns", kNs, kHostSpeedGate, gNs);
                o.Check(("host_speed_" + F).c_str(), kNs <= kHostSpeedGate * gNs, why);
            }
        }
        return o.ok ? 0 : 1;
    }

    // ── (c) ──
    int Fp(const char* out) {
        Out o(out); double g32 = 0, g64 = 0; float m32 = 0, m64 = 0, ignore = 0;
        if (Probe::DevFlops(0, &g32, &m32) || Probe::DevFlops(1, &g64, &m64)) HipFail(o, "flops kernel");
        double mean = 0, p99 = 0, mx = 0; if (Probe::DevLaunchLatency(2000, &mean, &p99, &mx)) HipFail(o, "launch latency");
        (void)ignore;
        o.Kd("fp32_fma_gflops", g32); o.Kd("fp64_fma_gflops", g64); o.Kd("fp64_over_fp32", g64 / g32); o.Kd("fp32_kernel_ms", m32); o.Kd("fp64_kernel_ms", m64);
        o.Kd("launch_sync_mean_us", mean); o.Kd("launch_sync_p99_us", p99); o.Kd("launch_sync_max_us", mx);
        o.Check("flops_positive", g32 > 0 && g64 > 0, "no rate");
        return o.ok ? 0 : 1;
    }

    // ── desktop under compute load ──
    int Desk(const char* out, double seconds, double targetMs) {
        Out o(out); float ms = 0; std::uint32_t loops = 1u << 14;
        for (int i = 0; i < 12; ++i) { if (Probe::DevSpin(loops, &ms)) HipFail(o, "spin kernel"); if (ms > targetMs * 0.5) break; loops *= 2; }
        loops = static_cast<std::uint32_t>(std::max(1.0, double(loops) * targetMs / std::max(0.01f, ms)));
        std::vector<float> t; const auto t0 = Clock::now();
        while (Sec(t0) < seconds) { if (Probe::DevSpin(loops, &ms)) HipFail(o, "spin kernel under load"); t.push_back(ms); }
        std::vector<float> s = t; std::sort(s.begin(), s.end());
        const double busy = [&] { double a = 0; for (float v : t) a += v; return a / 1e3 / Sec(t0); }();
        o.Kd("launches", double(t.size())); o.Kd("loops", loops); o.Kd("kernel_ms_p50", s[s.size() / 2]); o.Kd("kernel_ms_p99", s[s.size() * 99 / 100]); o.Kd("kernel_ms_max", s.back());
        o.Kd("gpu_busy_share", busy);
        o.Check("launch_bounded", s.back() < 2.5 * targetMs, "a launch ran past 2.5x its target (the desktop preempted it, or the GPU stalled)");
        return o.ok ? 0 : 1;
    }

    // ── G2: Philox 4x32-10, the [0, 1) conversions, InlineVec ──
    int Kcore(const char* out, std::uint64_t N) {
        Out o(out);
        bool katHost = true;
        for (const K::PhiloxKat& t : K::kPhiloxKat) { const K::Philox4 g = K::Philox4x32_10(t.ctr, t.k0, t.k1); for (int k = 0; k < 4; ++k) katHost = katHost && g.v[k] == t.want.v[k]; }
        std::uint32_t kd[12]; int vec[6];
        if (Probe::DevKcoreMisc(K::kPhiloxKat, kd, vec)) HipFail(o, "kcore misc kernel");
        bool katDev = true; for (int j = 0; j < 3; ++j) for (int k = 0; k < 4; ++k) katDev = katDev && kd[4 * j + k] == K::kPhiloxKat[j].want.v[k];
        o.Check("philox_kat_host", katHost, "Random123's known answers differ on the host");
        o.Check("philox_kat_device", katDev, "Random123's known answers differ on the device");
        const std::uint64_t seed = 0x9E3779B97F4A7C15ull; const std::uint32_t chunk = 1u << 22; std::vector<std::uint32_t> dv(4ull * chunk);
        long long diff = 0; double ms = 0; std::uint64_t firstAt = ~0ull;
        for (std::uint64_t base = 0; base < N; base += chunk) {
            const std::uint32_t n = static_cast<std::uint32_t>(std::min<std::uint64_t>(chunk, N - base)); float m = 0;
            if (Probe::DevPhilox(seed, base, n, dv.data(), &m)) HipFail(o, "philox kernel");
            ms += m;
            std::atomic<long long> d{ 0 };
            Par(kThreads, n, [&](std::size_t b, std::size_t e) { long long dd = 0;
                for (std::size_t i = b; i < e; ++i) { const std::uint64_t c = base + i;
                    const K::Philox4 r = K::Draw(seed, static_cast<std::uint32_t>(c & 15u), static_cast<std::uint32_t>((c >> 4) & 7u), c);
                    for (int k = 0; k < 4; ++k) dd += r.v[k] != dv[4 * i + k]; }
                d += dd; });
            if (d.load() && firstAt == ~0ull) firstAt = base;
            diff += d.load();
        }
        // the conversions: the extremes are exact and below 1
        const bool u01 = K::U01f(0u) == 0.0f && K::U01f(0xffffffffu) == 1.0f - 0x1.0p-24f && K::U01d(0u, 0u) == 0.0 && K::U01d(0xffffffffu, 0xffffffffu) == 1.0 - 0x1.0p-53;
        MFO::Kern::InlineVec<int, 4> v; int pushed = 0; for (int k = 0; k < 5; ++k) pushed |= (v.Push(10 + k) ? 1 : 0) << k;
        int sum = 0; for (int x : v) sum += x;
        const int hv[4] = { v.size(), v.overflow ? 1 : 0, sum, pushed }; v.Clear();
        const bool vecHost = hv[0] == 4 && hv[1] == 1 && hv[2] == 46 && hv[3] == 0xF && v.size() == 0 && !v.overflow;
        const bool vecDev = vec[0] == 4 && vec[1] == 1 && vec[2] == 46 && vec[3] == 0xF && vec[4] == 0 && vec[5] == 0;
        o.Kd("philox_counters", static_cast<double>(N)); o.Kd("philox_device_vs_host_word_diffs", static_cast<double>(diff));
        o.Kd("philox_gpu_Gblocks_s", static_cast<double>(N) / (ms * 1e-3) / 1e9);
        o.Kv("inlinevec_device", std::to_string(vec[0]) + " " + std::to_string(vec[1]) + " " + std::to_string(vec[2]) + " " + std::to_string(vec[3]) + " " + std::to_string(vec[4]) + " " + std::to_string(vec[5]));
        o.Check("philox_device_equals_host", diff == 0, std::to_string(diff) + " words differ, first chunk at " + std::to_string(firstAt));
        o.Check("u01_extremes", u01, "U01f / U01d extremes are not 0 and 1 - ulp");
        o.Check("inlinevec_overflow_host", vecHost, "5 pushes into InlineVec<int, 4> must keep 4, set overflow, refuse the fifth; Clear resets");
        o.Check("inlinevec_overflow_device", vecDev, "the same on the device");
        return o.ok ? 0 : 1;
    }

}

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: probe info|kmath|fp|desk|kcore <out> ...\n"); return 2; }
    const std::string cmd = argv[1];
    if (cmd == "info") return Info(argv[2]);
    if (cmd == "kmath") return Kmath(argv[2], argc > 3 ? std::strtoull(argv[3], nullptr, 10) : 100000000ull, std::vector<std::string>(argv + std::min(argc, 4), argv + argc));
    if (cmd == "fp") return Fp(argv[2]);
    if (cmd == "desk") return Desk(argv[2], argc > 3 ? std::atof(argv[3]) : 15.0, argc > 4 ? std::atof(argv[4]) : 15.0);
    if (cmd == "kcore") return Kcore(argv[2], argc > 3 ? std::strtoull(argv[3], nullptr, 10) : (1ull << 26));
    std::fprintf(stderr, "unknown subcommand %s\n", cmd.c_str()); return 2;
}
