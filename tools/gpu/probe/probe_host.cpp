// tools/gpu/probe/probe_host.cpp -- G0 probe, the host side (g++, the sim's compiler). Subcommands, each writes "key value" lines to <out>
// and exits 0 when its own checks pass, 1 when one fails, 2 on a HIP error:
//   info  <out>                         (a) the device, the runtime, a hello kernel read back
//   kmath <out> <N>                     (b) K:: on the GPU vs K:: on the host, bit for bit, N inputs a function; accuracy against glibc; rates
//   fp    <out>                         (c) fp32 / fp64 multiply-add rates, launch latency
//   desk  <out> <seconds> <targetMs>    desktop: back-to-back bounded kernels of about targetMs each, the launch time distribution
//   rays  <out> <rays> <file.mfoenv>... (d) CastRay + NearestTri: the original (EnvQuery.cpp) on 1 and 4 host threads, the RayK.h copy on the host
//                                        and on the GPU; the copy's GPU answers must equal its host answers bit for bit
// Run under `taskset -c 0-3 nice -n 19` (tools/gpu/accept/g0.sh): a tuning round may own cores 4-15.
#include "Probe.h"
#include "iaus/EnvQuery.h"
#include "iaus_sim/Env.h"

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
            case kSin: return std::sin(a); case kCos: return std::cos(a); case kAtan2: return std::atan2(a, b); case kAtan: return std::atan(a); default: return a / b;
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
    int Kmath(const char* out, std::uint64_t N) {
        Out o(out); o.Kd("inputs_per_function", static_cast<double>(N));
        const std::uint32_t chunk = 1u << 22;
        std::vector<std::uint32_t> gk(chunk), gn(chunk);
        const long long kUlpGate[Probe::kFnN] = { 0, 2, 2, 2, 1, 1, 1, 2, 2, 0 };   // the accuracy gate against glibc, in-domain inputs (Sqrt, Div: correctly rounded)
        for (int fn = 0; fn < Probe::kFnN; ++fn) {
            const std::string F = Probe::kFnNames[fn];
            std::atomic<long long> diffK{ 0 }, nanPayload{ 0 }, natDiff{ 0 }, domN{ 0 }; std::atomic<long long> maxUlp{ 0 }, maxUlpNat{ 0 };
            std::uint32_t worstA = 0, worstB = 0; std::atomic<std::uint64_t> worstAt{ ~0ull };
            double gpuMs = 0;
            for (std::uint64_t base = 0; base < N; base += chunk) {
                const std::uint32_t n = static_cast<std::uint32_t>(std::min<std::uint64_t>(chunk, N - base)); float ms = 0;
                if (Probe::DevKmath(fn, base, n, gk.data(), gn.data(), &ms)) HipFail(o, "kmath kernel");
                gpuMs += ms;
                Par(kThreads, n, [&](std::size_t b, std::size_t e) {
                    long long dk = 0, np = 0, nd = 0, dn = 0, mu = 0, mun = 0;
                    for (std::size_t j = b; j < e; ++j) { float a, bb; bool dom; Probe::Input(fn, base + j, a, bb, dom);
                        const std::uint32_t hk = K::Bits(Probe::Eval(fn, a, bb)), hg = K::Bits(Glibc(fn, a, bb));
                        if (hk != gk[j]) { if (IsNanBits(hk) && IsNanBits(gk[j])) ++np; else { ++dk; std::uint64_t w = worstAt.load(); while (base + j < w && !worstAt.compare_exchange_weak(w, base + j)) {} } }
                        if (gn[j] != hg && !(IsNanBits(gn[j]) && IsNanBits(hg))) ++nd;
                        if (dom && !IsNanBits(hk) && !IsNanBits(hg) && (hk & 0x7fffffffu) < 0x7f800000u && (hg & 0x7fffffffu) < 0x7f800000u) { ++dn; mu = std::max(mu, Ulp(hk, hg)); mun = std::max(mun, Ulp(gn[j], hg)); }
                        else if (dom && (IsNanBits(hk) != IsNanBits(hg))) { ++dn; mu = std::max(mu, 1LL << 40); } }
                    diffK += dk; nanPayload += np; natDiff += nd; domN += dn;
                    long long c = maxUlp.load(); while (mu > c && !maxUlp.compare_exchange_weak(c, mu)) {}
                    c = maxUlpNat.load(); while (mun > c && !maxUlpNat.compare_exchange_weak(c, mun)) {} });
            }
            if (worstAt.load() != ~0ull) { bool dom; float a, b; Probe::Input(fn, worstAt.load(), a, b, dom); worstA = K::Bits(a); worstB = K::Bits(b); }
            // rates: GPU K:: evals per second, host K:: and glibc ns a call (one thread)
            float rms = 0; const std::uint32_t rn = 1u << 22; const int reps = 8;
            if (Probe::DevKmathRate(fn, rn, reps, &rms)) HipFail(o, "kmath rate kernel");
            const std::size_t hn = 1u << 21; std::vector<float> A(hn), B(hn); for (std::size_t j = 0; j < hn; ++j) { bool dom; Probe::Input(fn, j, A[j], B[j], dom); }
            std::uint32_t sink = 0; auto t0 = Clock::now(); for (std::size_t j = 0; j < hn; ++j) sink += K::Bits(Probe::Eval(fn, A[j], B[j])); const double kNs = Sec(t0) * 1e9 / hn;
            t0 = Clock::now(); for (std::size_t j = 0; j < hn; ++j) sink += K::Bits(Glibc(fn, A[j], B[j])); const double gNs = Sec(t0) * 1e9 / hn;
            char line[512];
            std::snprintf(line, sizeof line, "gpu_vs_host_diffs=%lld nan_payload_diffs=%lld domain_inputs=%lld maxulp_vs_glibc=%lld device_libm_vs_glibc_diffs=%lld device_libm_maxulp=%lld gpu_Geval_s=%.3f host_K_ns=%.2f host_glibc_ns=%.2f gpu_ms_total=%.1f sink=%u",
                diffK.load(), nanPayload.load(), domN.load(), maxUlp.load(), natDiff.load(), maxUlpNat.load(), double(rn) * reps / (rms * 1e-3) / 1e9, kNs, gNs, gpuMs, sink & 1u);
            o.Kv(("kmath_" + F).c_str(), line);
            char why[160]; std::snprintf(why, sizeof why, "%lld differences, first at input 0x%08x 0x%08x", diffK.load(), worstA, worstB);
            o.Check(("bitwise_" + F).c_str(), diffK.load() == 0, why);
            std::snprintf(why, sizeof why, "max %lld ulp > %lld", maxUlp.load(), kUlpGate[fn]);
            o.Check(("accuracy_" + F).c_str(), maxUlp.load() <= kUlpGate[fn], why);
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

    // ── (d) ──
    struct Place { std::shared_ptr<Sim::SimEnv> E; std::vector<RK::V3> verts; std::vector<RK::Tri> tris; std::vector<RK::Door> doors; std::vector<RK::Wall> walls; };
    Probe::HostView ToRK(Place& P) {
        const Sim::SimEnv& E = *P.E;
        P.verts.clear(); for (const auto& v : E.verts) P.verts.push_back({ v.x, v.y, v.z });
        P.tris.clear(); for (const auto& t : E.tris) P.tris.push_back({ { t.v[0], t.v[1], t.v[2] } });
        P.doors.clear(); for (const auto& d : E.doors0) P.doors.push_back({ d.tri, d.state == MFO::Iaus::Env::DoorState::Open ? 1u : 0u, d.leaf ? 1u : 0u, d.ax, d.ay, d.bx, d.by, d.z0, d.z1 });
        P.walls.clear(); for (const auto& w : E.walls) P.walls.push_back({ w.ax, w.ay, w.az, w.bx, w.by, w.bz, w.lo, w.hi, w.kind == MFO::Iaus::Env::WallKind::Face ? 1u : 0u });
        const auto& g = E.grid;
        Probe::HostView h{ P.verts.data(), int(P.verts.size()), P.tris.data(), int(P.tris.size()), P.doors.data(), int(P.doors.size()), P.walls.data(), int(P.walls.size()),
                           g.x0, g.y0, g.cell, g.nx, g.ny, g.triStart.data(), g.triItems.data(), g.wallStart.data(), g.wallItems.data(), int(g.triItems.size()), int(g.wallItems.size()), E.interior ? 1 : 0 };
        return h;
    }
    RK::View HostRK(const Probe::HostView& h) {
        RK::View v{}; v.verts = h.verts; v.tris = h.tris; v.doors = h.doors; v.nDoors = h.nDoors; v.walls = h.walls; v.nWalls = h.nWalls;
        v.g = { h.x0, h.y0, h.cell, h.nx, h.ny, h.triStart, h.triItems, h.wallStart, h.wallItems }; v.interior = h.interior; return v;
    }
    RK::V3 OnTri(const Sim::SimEnv& E, std::uint64_t h) {
        const auto& t = E.tris[static_cast<std::size_t>(h % E.tris.size())]; float r1 = Probe::U(Probe::Mix64(h), 0, 1), r2 = Probe::U(Probe::Mix64(h ^ 77), 0, 1);
        if (r1 + r2 > 1.0f) { r1 = 1.0f - r1; r2 = 1.0f - r2; }
        const auto& a = E.verts[t.v[0]]; const auto& b = E.verts[t.v[1]]; const auto& c = E.verts[t.v[2]];
        return { a.x + r1 * (b.x - a.x) + r2 * (c.x - a.x), a.y + r1 * (b.y - a.y) + r2 * (c.y - a.y), a.z + r1 * (b.z - a.z) + r2 * (c.z - a.z) };
    }

    int Rays(const char* out, int nRays, const std::vector<std::string>& files) {
        Out o(out);
        const auto& st = MFO::Iaus::Env::kSightTuning;
        const RK::Tuning T{ st.gapU, st.gapExteriorU, st.wallH, st.wallBelow, st.terrain ? 1 : 0, st.walls ? 1 : 0 };
        o.Kv("ray_shape", "eye +120 to a random mesh point within 3000 (2D) at +24/+72/+120, end margin 0 or 48; one lane a ray, random order");
        double sum1 = 0, sum4 = 0, sumC = 0, sumG = 0; long long totR = 0, mismatchG = 0, overflow = 0, origBy = 0, origT = 0;
        double nsum4 = 0, nsumG = 0; long long totN = 0, mismatchNG = 0, origNTri = 0, origNOn = 0;
        for (const std::string& path : files) {
            Place P; std::string err; P.E = Sim::LoadEnv(path, &err);
            const std::string base = path.substr(path.find_last_of('/') + 1);
            if (!P.E) { o.Kv(("skip_" + base).c_str(), err); continue; }
            if (const char* why = Sim::EnvUnusable(*P.E)) { o.Kv(("skip_" + base).c_str(), why); continue; }
            const Sim::SimEnv& E = *P.E;
            const Probe::HostView hv = ToRK(P); const RK::View hrk = HostRK(hv);
            if (Probe::DevRaysLoad(hv)) HipFail(o, "upload place");
            const int n = nRays;
            std::vector<RK::V3> from(n), to(n); std::vector<float> margin(n);
            const std::uint64_t seed = Probe::Mix64(E.hash);
            for (int i = 0; i < n; ++i) { const std::uint64_t h = Probe::Mix64(seed + static_cast<std::uint64_t>(i)); RK::V3 a = OnTri(E, h), b{};
                for (int k = 0; k < 16; ++k) { b = OnTri(E, Probe::Mix64(h + 1000003ull * (k + 1))); if (std::hypot(b.x - a.x, b.y - a.y) <= 3000.0f) break; }
                a.z += 120.0f; b.z += (i % 3 == 0 ? 24.0f : i % 3 == 1 ? 72.0f : 120.0f); from[i] = a; to[i] = b; margin[i] = (i & 1) ? 48.0f : 0.0f; }
            const MFO::Iaus::Env::View ev = E.View(E.doors0, 0);
            std::vector<MFO::Iaus::Env::Sight> orig(n); std::vector<RK::Sight> cpu(n), gpu(n);
            auto origRun = [&](std::size_t b, std::size_t e) { MFO::Iaus::Env::Scratch s;
                for (std::size_t i = b; i < e; ++i) orig[i] = MFO::Iaus::Env::CastRay(ev, { from[i].x, from[i].y, from[i].z }, { to[i].x, to[i].y, to[i].z }, s, MFO::Iaus::Env::kSightTuning, margin[i]); };
            auto t0 = Clock::now(); origRun(0, n); const double s1 = Sec(t0);
            t0 = Clock::now(); Par(kThreads, n, origRun); const double s4 = Sec(t0);
            t0 = Clock::now(); Par(kThreads, n, [&](std::size_t b, std::size_t e) { for (std::size_t i = b; i < e; ++i) cpu[i] = RK::CastRay(hrk, from[i], to[i], T, margin[i]); }); const double sc = Sec(t0);
            float gms = 0; if (Probe::DevRays(from.data(), to.data(), margin.data(), n, T, gpu.data(), &gms)) HipFail(o, "ray kernel");
            long long mg = 0, of = 0, ob = 0, ot = 0, blocked = 0;
            for (int i = 0; i < n; ++i) {
                if (cpu[i].clear != gpu[i].clear || cpu[i].by != gpu[i].by || K::Bits(cpu[i].t) != K::Bits(gpu[i].t) || cpu[i].overflow != gpu[i].overflow) ++mg;
                of += cpu[i].overflow;
                if ((orig[i].clear ? 1u : 0u) != cpu[i].clear || static_cast<std::uint32_t>(orig[i].by) != cpu[i].by) ++ob;
                else if (K::Bits(orig[i].t) != K::Bits(cpu[i].t)) ++ot;
                blocked += orig[i].clear ? 0 : 1; }
            // NearestTri: points around the mesh, the three radii the sim asks with
            std::vector<RK::V3> q(n), onC(n), onG(n); std::vector<float> md(n); std::vector<std::int32_t> trC(n), trG(n), trO(n); std::vector<MFO::Iaus::Env::Vec3> onO(n);
            for (int i = 0; i < n; ++i) { const std::uint64_t h = Probe::Mix64(seed ^ (0xC0FFEEull + static_cast<std::uint64_t>(i))); RK::V3 a = OnTri(E, h);
                a.x += Probe::U(Probe::Mix64(h + 1), -150, 150); a.y += Probe::U(Probe::Mix64(h + 2), -150, 150); a.z += Probe::U(Probe::Mix64(h + 3), -100, 100); q[i] = a; md[i] = i % 3 == 0 ? 200.0f : i % 3 == 1 ? 300.0f : 600.0f; }
            t0 = Clock::now(); Par(kThreads, n, [&](std::size_t b, std::size_t e) { for (std::size_t i = b; i < e; ++i) trO[i] = MFO::Iaus::Env::NearestTri(ev, { q[i].x, q[i].y, q[i].z }, md[i], onO[i]); }); const double ns4 = Sec(t0);
            Par(kThreads, n, [&](std::size_t b, std::size_t e) { for (std::size_t i = b; i < e; ++i) trC[i] = RK::NearestTri(hrk, q[i], md[i], onC[i]); });
            float nms = 0; if (Probe::DevNearest(q.data(), md.data(), n, trG.data(), onG.data(), &nms)) HipFail(o, "nearest kernel");
            long long mng = 0, ont = 0, onn = 0;
            for (int i = 0; i < n; ++i) { if (trC[i] != trG[i] || K::Bits(onC[i].x) != K::Bits(onG[i].x) || K::Bits(onC[i].y) != K::Bits(onG[i].y) || K::Bits(onC[i].z) != K::Bits(onG[i].z)) ++mng;
                if (trO[i] != trC[i]) ++ont; else if (trO[i] >= 0 && (K::Bits(onO[i].x) != K::Bits(onC[i].x) || K::Bits(onO[i].y) != K::Bits(onC[i].y) || K::Bits(onO[i].z) != K::Bits(onC[i].z))) ++onn; }
            Probe::DevRaysFree();
            char line[768];
            std::snprintf(line, sizeof line, "tris=%zu walls=%zu doors=%zu cell=%.0f grid=%dx%d rays=%d blocked=%.3f | cast/s: host1=%.3g host4=%.3g copy_host4=%.3g gpu=%.3g gpu/host4=%.1f | gpu_vs_copy_mismatch=%lld overflow=%lld copy_vs_orig: by_differs=%lld t_bits_differ=%lld | nearest/s: host4=%.3g gpu=%.3g gpu_vs_copy_mismatch=%lld copy_vs_orig: tri_differs=%lld on_bits_differ=%lld",
                E.tris.size(), E.walls.size(), E.doors0.size(), E.grid.cell, E.grid.nx, E.grid.ny, n, double(blocked) / n, n / s1, n / s4, n / sc, n / (gms * 1e-3), (n / (gms * 1e-3)) / (n / s4),
                mg, of, ob, ot, n / ns4, n / (nms * 1e-3), mng, ont, onn);
            o.Kv(("place_" + base).c_str(), line);
            sum1 += s1; sum4 += s4; sumC += sc; sumG += gms * 1e-3; totR += n; mismatchG += mg; overflow += of; origBy += ob; origT += ot;
            nsum4 += ns4; nsumG += nms * 1e-3; totN += n; mismatchNG += mng; origNTri += ont; origNOn += onn;
        }
        if (totR == 0) { o.Check("any_place", false, "no place loaded"); return 1; }
        o.Kd("rays_total", double(totR)); o.Kd("cast_per_s_host1", totR / sum1); o.Kd("cast_per_s_host4", totR / sum4); o.Kd("cast_per_s_copy_host4", totR / sumC); o.Kd("cast_per_s_gpu", totR / sumG);
        o.Kd("cast_per_s_host16_estimate", 2.5 * totR / sum4); o.Kd("cast_gpu_over_host16_estimate", (totR / sumG) / (2.5 * totR / sum4));
        o.Kd("nearest_per_s_host4", totN / nsum4); o.Kd("nearest_per_s_gpu", totN / nsumG); o.Kd("nearest_gpu_over_host16_estimate", (totN / nsumG) / (2.5 * totN / nsum4));
        o.Kd("copy_vs_orig_cast_by_differs", double(origBy)); o.Kd("copy_vs_orig_cast_t_differs", double(origT)); o.Kd("copy_vs_orig_nearest_tri_differs", double(origNTri)); o.Kd("copy_vs_orig_nearest_on_differs", double(origNOn));
        o.Check("cast_gpu_equals_host_copy", mismatchG == 0, std::to_string(mismatchG) + " rays differ");
        o.Check("nearest_gpu_equals_host_copy", mismatchNG == 0, std::to_string(mismatchNG) + " queries differ");
        o.Check("cast_no_overflow", overflow == 0, std::to_string(overflow) + " rays overflowed the crossing list");
        o.Check("copy_matches_original_cast_exactly", origBy == 0 && origT == 0, std::to_string(origBy) + " of " + std::to_string(totR) + " ray verdicts and " + std::to_string(origT) + " hit distances differ (gate 0; NearestTri points are reported, not gated: " + std::to_string(origNOn) + " differ, K::Hypot vs glibc hypotf)");
        return o.ok ? 0 : 1;
    }

}

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: probe info|kmath|fp|desk|rays <out> ...\n"); return 2; }
    const std::string cmd = argv[1];
    if (cmd == "info") return Info(argv[2]);
    if (cmd == "kmath") return Kmath(argv[2], argc > 3 ? std::strtoull(argv[3], nullptr, 10) : 100000000ull);
    if (cmd == "fp") return Fp(argv[2]);
    if (cmd == "desk") return Desk(argv[2], argc > 3 ? std::atof(argv[3]) : 15.0, argc > 4 ? std::atof(argv[4]) : 15.0);
    if (cmd == "rays") { std::vector<std::string> f; for (int i = 4; i < argc; ++i) f.push_back(argv[i]); return Rays(argv[2], argc > 3 ? std::atoi(argv[3]) : 1 << 18, f); }
    std::fprintf(stderr, "unknown subcommand %s\n", cmd.c_str()); return 2;
}
