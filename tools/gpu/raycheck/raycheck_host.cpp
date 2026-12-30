// tools/gpu/raycheck/raycheck_host.cpp -- GPU slice G5a's ray check, the host side (g++, the sim's compiler). For every place given, the same queries
// three ways, compared bit for bit: (1) the host's Env::View through the out-of-line Env:: functions, (2) Env::ViewK on the host, (3) Env::ViewK on
// gfx1101. Rays, point location, straight walks, routes. Two passes a place: the truth mesh with the file's doors, and the plan mesh (the truth where
// a place has none) with every door's state redrawn.
//   raycheck <out> [--rays N] [--points N] [--segs N] [--paths N] [--gpu on|off] [--std <file>] [--std-write <file>] [--expect-diff] <place.mfoenv>...
//     --std-write  the MFO_K_STD build of this program (no device): side 1's rows to <file> and nothing else. --std compares side 1 with that file and
//                  PRINTS the count (portable K:: against the sim's std:: math: G7's input, not a gate)
//     --expect-diff   the device side was built with contraction on: the run passes only if the GPU's answers differ
// Writes "key value" lines to <out>; the last is `verdict PASS|FAIL|SKIPPED ...`. Exit 0 PASS, 1 FAIL, 3 SKIPPED (--gpu off), 2 a HIP error.
// A launch at or over its limit (kLaunchMs; kSoloMs for ONE long route) is run three times more and judged by the middle time (the desktop's work can
// land inside a launch: measured, when the two events still stood around it, one launch 87 ms and then 11.8 / 12.1 / 11.7). The repeats' answers must be the first launch's, more than
// kMaxRepeated repeated launches fail the run, and raw_max_ms / repeated (what was seen first) are in the verdict line.
// A place file with solid sections (RC-S3) is asked the same rays against its real shapes too: CastRay with SightTuning::solids, the nearest row, any row, and the card's own
// looks over its flat rows (B3::RayFlat, W0::SeesFlat). gpu_ns of CastRay and of CastRay_solids are of the same rays. solidcheck.cpp holds the shapes against the file.
// The generator uses no K:: function (both math builds must ask the same questions): a point is a random spot of a random triangle.
#include "RayCheck.h"
#include "SolidPlace.h"
#include "iaus/EnvQuery.h"
#include "iaus_sim/Env.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <thread>
#include <vector>

using namespace RayCheck;
namespace {
    using Clock = std::chrono::steady_clock;
    double Sec(Clock::time_point a) { return std::chrono::duration<double>(Clock::now() - a).count(); }
    constexpr int kThreads = 8; constexpr double kLaunchMs = 20.0, kSoloMs = 60.0;   // kSoloMs: a launch of ONE route (decided 2026-12-21, MFO-B1018: not a number to tune)
    constexpr std::uint32_t kSoloExpand = 1000;   // a route that closes this many triangles runs alone (measured alone: 4 to 7 ms; many of them in one launch came to 19.5)
    constexpr int kMaxRepeated = 3;               // more launches than this over their limit at first sight: FAIL, whatever their middle times (MFO-B1017)
    struct Rng { std::uint64_t s; std::uint64_t Next() { s += 0x9E3779B97F4A7C15ull; std::uint64_t z = s; z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull; z = (z ^ (z >> 27)) * 0x94D049BB133111EBull; return z ^ (z >> 31); }
                 int I(int n) { return static_cast<int>(Next() % static_cast<std::uint64_t>(n)); } float U() { return static_cast<float>(Next() >> 40) * (1.0f / 16777216.0f); } };

    Vec3 OnTri(const Env::View& v, std::int32_t t, Rng& g) { float a = g.U(), b = g.U(); if (a + b > 1.0f) { a = 1.0f - a; b = 1.0f - b; } const Env::Tri& T = v.tris[static_cast<std::size_t>(t)];
        const Vec3 &p = v.verts[T.v[0]], &q = v.verts[T.v[1]], &r = v.verts[T.v[2]]; return { p.x + a * (q.x - p.x) + b * (r.x - p.x), p.y + a * (q.y - p.y) + b * (r.y - p.y), p.z + a * (q.z - p.z) + b * (r.z - p.z) }; }
    Vec3 Wild(Rng& g) { const float inf = std::numeric_limits<float>::infinity(); switch (g.I(4)) { case 0: return { inf - inf, 0, 0 }; case 1: return { 1e30f, -1e12f, 5 }; case 2: return { inf, 3, 3 }; default: return { -7e9f, 0, 0 }; } }
    std::vector<Query> Make(const Env::View& v, int kind, int n, Rng g) {
        std::vector<Query> o; const int T = static_cast<int>(v.tris.size());
        while (static_cast<int>(o.size()) < n) { Query q; const std::int32_t t = g.I(T); q.a = OnTri(v, t, g); q.tri = t;
            std::int32_t u = g.I(T); q.b = OnTri(v, u, g);
            for (int k = 0; k < 20 && kind != kPoint && (q.b.x - q.a.x) * (q.b.x - q.a.x) + (q.b.y - q.a.y) * (q.b.y - q.a.y) > 9.0e6f; ++k) { u = g.I(T); q.b = OnTri(v, u, g); }   // within 3000, if 20 draws find one
            q.who.radius = g.I(4) == 0 ? 0.0f : 20.0f + g.U() * 60.0f; q.who.opensDoors = g.I(2); q.who.unlocks = g.I(2); q.who.large = g.I(2); q.who.drops = g.I(2); q.who.maxDrop = g.I(2) ? 300.0f : 1500.0f;
            if (kind == kRay) { q.a.z += 120.0f; q.b.z += g.I(2) ? 0.0f : 90.0f; q.value = g.I(2) ? 48.0f : 0.0f; if (g.I(256) == 0) q.a = Wild(g); if (g.I(256) == 0) q.b = Wild(g); }
            if (kind == kPoint) { q.a.x += (g.U() - 0.5f) * 800.0f; q.a.y += (g.U() - 0.5f) * 800.0f; q.a.z += (g.U() - 0.3f) * 300.0f; q.value = 50.0f + g.U() * 900.0f; if (g.I(128) == 0) q.a = Wild(g); }
            if (kind == kPath) { q.toTri = u; if (g.I(4) == 0) q.avoid = g.I(kAvoidLists); }
            o.push_back(q); }
        return o;
    }
    template <class Fn> double Par(std::size_t n, Fn fn) {   // fn(begin, end); the threads' summed seconds
        std::vector<std::thread> ts; std::vector<double> s(kThreads); const std::size_t per = (n + kThreads - 1) / kThreads;
        for (int t = 0; t < kThreads; ++t) { const std::size_t b = std::min(n, per * static_cast<std::size_t>(t)), e = std::min(n, b + per); ts.emplace_back([&s, fn, t, b, e] { const auto t0 = Clock::now(); fn(b, e); s[static_cast<std::size_t>(t)] = Sec(t0); }); }
        double sum = 0; for (auto& t : ts) t.join(); for (double d : s) sum += d; return sum;
    }
    Row HostAnswer(const Env::View& v, int kind, const Query& q, const float* avoid, Env::Scratch& s, Env::Path& path) {   // side 1
        Row r;
        if (kind == kRay) PutSight(r, Env::CastRay(v, q.a, q.b, s, Env::kSightTuning, q.value));
        else if (kind == kSolid) { PutSight(r, Env::CastRay(v, q.a, q.b, s, Solids(), q.value)); Env::SolidStack st; Env::SolidHit h; const bool hit = Env::NearestSolid(*v.solids, q.a, q.b, 1.0f, st, h); PutHit(r, hit, h); r.w[6] = hit; }
        else if (kind == kFlat) {   // what the two looks must give, by CastRay: one ray with the margin, and the three rays to a man's feet, middle and head
            r.w[0] = Env::CastRay(v, q.a, q.b, s, Solids(), 48.0f).clear; for (const float h : { 16.0f, 66.0f, 108.0f }) { const Vec3 to{ q.b.x, q.b.y, q.b.z + h }; const float dx = to.x - q.a.x, dy = to.y - q.a.y, dz = to.z - q.a.z; r.w[1] |= K::Sqrt(dx * dx + dy * dy + dz * dz) <= 48.0f || Env::CastRay(v, q.a, to, s, Solids(), 48.0f).clear; } }
        else if (kind == kPoint) { Vec3 on; const std::int32_t at = Env::TriAt(v, q.a), near = Env::NearestTri(v, q.a, q.value, on); PutPoint(r, at, near, on); }
        else if (kind == kSeg) PutWalk(r, Env::WalkLine(v, q.tri, q.a, q.b, q.who));
        else { Env::PathQuery p; p.from = q.a; p.to = q.b; p.fromTri = q.tri; p.toTri = q.toTri; p.who = q.who; if (q.avoid >= 0) p.avoid = { avoid + static_cast<std::size_t>(q.avoid) * v.tris.size(), v.tris.size() };
            const bool found = Env::FindPath(v, p, s, path); PutPath(r, found, path); }
        return r;
    }
    struct Tally { long long n = 0, view = 0, gpu = 0, std = 0, refused = 0; double hostS = 0, viewS = 0, gpuMs = 0, maxMs = 0, rawMs = 0, soloMs = 0, soloRawMs = 0; int spikes = 0, repeatDiffs = 0; long long solo = 0; long long interesting = 0; std::string first; };
}

int main(int argc, char** argv) {
    int count[kKinds] = { 200000, 100000, 100000, 20000, 0, 0 }; bool gpu = true, expect = false; std::string out, stdIn, stdOut; std::vector<std::string> places;
    for (int i = 1; i < argc; ++i) { const std::string a = argv[i]; const auto next = [&] { return std::string(i + 1 < argc ? argv[++i] : ""); };
        if (a == "--rays") count[kRay] = std::atoi(next().c_str()); else if (a == "--points") count[kPoint] = std::atoi(next().c_str()); else if (a == "--segs") count[kSeg] = std::atoi(next().c_str());
        else if (a == "--paths") count[kPath] = std::atoi(next().c_str()); else if (a == "--gpu") gpu = next() != "off"; else if (a == "--std") stdIn = next(); else if (a == "--std-write") stdOut = next();
        else if (a == "--expect-diff") expect = true; else if (out.empty()) out = a; else places.push_back(a); }
    if (out.empty() || places.empty()) { std::fprintf(stderr, "usage: raycheck <out> [options] <place.mfoenv>...\n"); return 2; }
    if (out.ends_with(".mfoenv")) { std::fprintf(stderr, "raycheck: the first argument is the file to WRITE, and %s is a place\n", out.c_str()); return 2; }
    std::FILE* f = std::fopen(out.c_str(), "w"); if (!f) { std::fprintf(stderr, "cannot write %s\n", out.c_str()); return 2; }
#if defined(MFO_K_STD)
    if (stdOut.empty()) { std::fprintf(stderr, "this is the MFO_K_STD build: --std-write only\n"); return 2; }
    gpu = false;
#else
    if (!stdOut.empty()) { std::fprintf(stderr, "--std-write needs the MFO_K_STD build\n"); return 2; }
#endif
    std::FILE* sw = stdOut.empty() ? nullptr : std::fopen(stdOut.c_str(), "wb"); std::FILE* sr = stdIn.empty() ? nullptr : std::fopen(stdIn.c_str(), "rb");
    if ((!stdOut.empty() && !sw) || (!stdIn.empty() && !sr)) { std::fprintf(stderr, "cannot open the std rows file\n"); return 2; }
    const auto Hip = [&](const char* what) { std::fprintf(f, "hip_error %s: %s\nverdict FAIL a HIP error\n", what, DevError()); std::fclose(f); std::exit(2); };
    if (gpu) { char name[128]; if (DevInfo(name, 128)) Hip("device"); std::fprintf(f, "device %s\n", name); }
    Tally T[kKinds]; int loaded = 0, skipped = 0, withSolids = 0, maxTris = 0, maxCross = 0; std::size_t minLanes = ~std::size_t{};
    for (const std::string& path : places) {
        std::string err; const auto E = Sim::LoadEnv(path, &err); if (!E || Sim::EnvUnusable(*E)) { std::fprintf(f, "unusable %s: %s\n", path.c_str(), E ? Sim::EnvUnusable(*E) : err.c_str()); ++skipped; continue; }
        ++loaded; Env::Solids solids; { SolidPlace sp; std::string none; if (sp.Load(path, none) && !Env::BuildSolids(solids, sp.Scene())) { std::fprintf(f, "invalid %s: its solids\n", path.c_str()); ++skipped; continue; } } withSolids += !solids.nodes.empty();
        for (int pass = 0; pass < 2; ++pass) {
            Rng g{ 0x5A0Full + static_cast<std::uint64_t>(pass) }; for (const char c : path.substr(path.rfind('/') + 1)) g.s = g.s * 131 + static_cast<unsigned char>(c);
            std::vector<Env::Door> doors = E->doors0; if (pass == 1) for (Env::Door& d : doors) d.state = static_cast<Env::DoorState>(g.I(3));
            Env::View v0 = E->View(doors, 0, pass == 1); if (!solids.nodes.empty()) v0.solids = &solids; if (const char* why = Env::Invalid(v0)) { std::fprintf(f, "invalid %s: %s\n", path.c_str(), why); ++skipped; continue; }
            const Env::ViewK vk = Env::KernelViewOf(v0); const int nt = static_cast<int>(v0.tris.size()); maxTris = std::max(maxTris, nt); maxCross = std::max(maxCross, vk.crossCap);
            std::vector<float> avoid(static_cast<std::size_t>(nt) * kAvoidLists); for (float& a : avoid) a = g.I(3) == 0 ? 1.0f + g.U() * 6.0f : 1.0f;
            if (gpu) { if (DevPlace(vk, avoid.data())) Hip("place"); minLanes = std::min(minLanes, static_cast<std::size_t>(DevLanes())); }
            std::vector<Env::Door> open = doors; for (Env::Door& d : open) d.state = Env::DoorState::Open; std::vector<Query> rays;
            for (int kind = 0; kind < kKinds; ++kind) {
                if (kind >= kSolid && solids.nodes.empty()) continue;
                Env::View v = v0; if (kind == kFlat) v.doors = open;
                Tally& t = T[kind]; const std::vector<Query> q = kind >= kSolid ? rays : Make(v, kind, count[kind], Rng{ g.Next() }); if (kind == kRay) rays = q; const std::size_t n = q.size(); std::vector<Row> one(n), two(n), three(n); t.n += static_cast<long long>(n);
                t.hostS += Par(n, [&](std::size_t b, std::size_t e) { Env::Scratch s; Env::Path p; for (std::size_t i = b; i < e; ++i) one[i] = HostAnswer(v, kind, q[i], avoid.data(), s, p); });
                if (sw) { std::fwrite(one.data(), sizeof(Row), n, sw); continue; }
                if (sr) { std::vector<Row> st(n); if (std::fread(st.data(), sizeof(Row), n, sr) != n) { std::fprintf(f, "verdict FAIL the std rows file is short\n"); return 1; } for (std::size_t i = 0; i < n; ++i) t.std += std::memcmp(&one[i], &st[i], sizeof(Row)) != 0; }
                t.viewS += Par(n, [&](std::size_t b, std::size_t e) { MFO::Kern::Carver need{}; const Env::EnvCaps caps = Env::EnvCapsFor(nt, vk.crossCap); (void)Env::CarveScratch(need, caps); (void)Env::CarvePath(need, caps);
                    std::vector<double> mem((need.used + 32) / 8, -7.5); MFO::Kern::Carver c{ reinterpret_cast<unsigned char*>((reinterpret_cast<std::uintptr_t>(mem.data()) + 15) / 16 * 16), need.used }; Env::ScratchK s = Env::CarveScratch(c, caps); Env::PathK p = Env::CarvePath(c, caps);
                    for (std::size_t i = b; i < e; ++i) two[i] = kind == kSolid || kind == kFlat ? AnswerShapes(vk, kind, q[i], s) : Answer(vk, kind, q[i], avoid.data(), s, p); });
                if (gpu) {
                    // A long route cannot be split over launches. The host's own answer says how many triangles it closes, so the long ones are known BEFORE any
                    // launch: each runs alone (kSoloExpand), judged against kSoloMs. Every launch of more than one query is judged against kLaunchMs (MFO-B1018).
                    std::vector<Query> dq; std::vector<Row> dr(n); std::vector<std::size_t> at0; std::size_t solo = 0;
                    for (int alone = 0; alone < 2; ++alone) for (std::size_t i = 0; i < n; ++i) if ((kind == kPath && one[i].w[8] >= kSoloExpand) == (alone != 0)) { dq.push_back(q[i]); at0.push_back(i); solo += static_cast<std::size_t>(alone); }
                    if (DevWarm()) Hip("the card does not warm up");   // it idled while the host answered
                    int batch = 1024; const std::size_t many = n - solo;
                    for (std::size_t at = 0; at < n;) {   // the batch grows while a launch stays short (the desktop runs on this GPU)
                        const int room = kind == kPath ? DevLanes() : 1 << 17, m = at >= many ? 1 : static_cast<int>(std::min<std::size_t>({ many - at, static_cast<std::size_t>(batch), static_cast<std::size_t>(room) })); float ms = 0;
                        const double limit = m == 1 && kind == kPath ? kSoloMs : kLaunchMs;
                        if (DevRun(kind, dq.data() + at, m, dr.data() + at, &ms)) Hip("launch"); t.gpuMs += ms; (m == 1 && kind == kPath ? t.soloRawMs : t.rawMs) = std::max(m == 1 && kind == kPath ? t.soloRawMs : t.rawMs, static_cast<double>(ms));
                        if (ms >= limit) {   // ours, or the desktop's work in between? The same launch three times more: its middle time is the launch's own cost
                            std::vector<Row> tmp(static_cast<std::size_t>(m)); float again[3];
                            for (float& x : again) { if (DevRun(kind, dq.data() + at, m, tmp.data(), &x)) Hip("repeat"); t.repeatDiffs += std::memcmp(tmp.data(), dr.data() + at, sizeof(Row) * tmp.size()) != 0; }
                            std::sort(again, again + 3); ms = again[1]; ++t.spikes; }
                        if (m == 1 && kind == kPath) { t.soloMs = std::max(t.soloMs, static_cast<double>(ms)); ++t.solo; } else t.maxMs = std::max(t.maxMs, static_cast<double>(ms));
                        at += static_cast<std::size_t>(m);
                        if (m > 1) { if (ms < 3.0f) batch = std::min(batch * 2, 1 << 17); else if (ms > 8.0f) batch = std::max(batch / 2, 64); } }
                    for (std::size_t i = 0; i < n; ++i) three[at0[i]] = dr[i]; }
                for (std::size_t i = 0; i < n; ++i) { const bool a = std::memcmp(&one[i], &two[i], sizeof(Row)) != 0, b = gpu && std::memcmp(&two[i], &three[i], sizeof(Row)) != 0; t.view += a; t.gpu += b; t.refused += two[i].w[13] || (gpu && three[i].w[13]);
                    t.interesting += kind == kRay || kind >= kSolid ? !one[i].w[0] : kind == kPoint ? static_cast<std::int32_t>(one[i].w[1]) >= 0 : kind == kSeg ? !one[i].w[4] : one[i].w[2];
                    if ((a || b) && t.first.empty()) { char w[256]; int k = 0; while (k < kWords - 1 && one[i].w[k] == two[i].w[k] && (!gpu || two[i].w[k] == three[i].w[k])) ++k;
                        std::snprintf(w, sizeof w, "%s pass %d query %zu word %d: %08x %08x %08x", path.substr(path.rfind('/') + 1).c_str(), pass, i, k, one[i].w[k], two[i].w[k], three[i].w[k]); t.first = w; } }
            }
        }
    }
    if (sw) { std::fclose(sw); std::fprintf(f, "verdict PASS std rows written\n"); std::fclose(f); return 0; }
    std::fprintf(f, "places %d (with solids %d) unusable %d max_triangles %d max_crossCap %d min_path_lanes %zu\n", loaded, withSolids, skipped, maxTris, maxCross, gpu ? minLanes : std::size_t{ 0 });
    static const char* const what[kKinds] = { "blocked", "near", "stopped", "reached", "blocked", "blocked" }; long long view = 0, dev = 0, refused = 0, solo = 0; double worst = 0, raw = 0, alone = 0, aloneRaw = 0; int again = 0, againDiffs = 0;
    for (int k = 0; k < kKinds; ++k) { const Tally& t = T[k]; view += t.view; dev += t.gpu; refused += t.refused; worst = std::max(worst, t.maxMs); raw = std::max(raw, t.rawMs); alone = std::max(alone, t.soloMs); aloneRaw = std::max(aloneRaw, t.soloRawMs); solo += t.solo; again += t.spikes; againDiffs += t.repeatDiffs; const double n = static_cast<double>(std::max(1LL, t.n));
        std::fprintf(f, "%s queries %lld %s %lld host_vs_view_diffs %lld view_vs_gpu_diffs %lld refused %lld portable_vs_std_diffs %s host_ns %.0f view_ns %.0f gpu_ns %.0f gpu_max_launch_ms %.2f raw_max_ms %.2f repeated %d\n", kKindNames[k], t.n, what[k], t.interesting, t.view, t.gpu, t.refused,
                     sr ? std::to_string(t.std).c_str() : "not_read", t.hostS * 1e9 / n, t.viewS * 1e9 / n, t.gpuMs * 1e6 / n, t.maxMs, t.rawMs, t.spikes);
        if (!t.first.empty()) std::fprintf(f, "%s first difference (host, view, gpu): %s\n", kKindNames[k], t.first.c_str()); }
    if (gpu) std::fprintf(f, "one_route_launches %lld (a route of %u closed triangles or more) max_ms %.2f raw_max_ms %.2f limit %.0f\n", solo, kSoloExpand, alone, aloneRaw, kSoloMs);
    char time[256]; std::snprintf(time, sizeof time, "longest launch %.2f ms (raw_max_ms %.2f), longest one-route launch %.2f ms (raw_max_ms %.2f), repeated %d", worst, raw, alone, aloneRaw, again);
    int rc = 0;
    if (expect) { rc = dev > 0 ? 0 : 1; std::fprintf(f, "verdict %s contraction self-test: %lld GPU answers differ\n", rc ? "FAIL" : "PASS", dev); }
    else if (loaded == 0 || skipped || view || dev || refused) { rc = 1; std::fprintf(f, "verdict FAIL host_vs_view %lld view_vs_gpu %lld refused %lld unusable %d\n", view, dev, refused, skipped); }
    else if (againDiffs) { rc = 1; std::fprintf(f, "verdict FAIL %d repeated launches gave other answers than the first; %s\n", againDiffs, time); }
    else if (worst >= kLaunchMs || alone >= kSoloMs) { rc = 1; std::fprintf(f, "verdict FAIL a launch is over its limit (%.0f, one route %.0f); %s\n", kLaunchMs, kSoloMs, time); }
    else if (again > kMaxRepeated) { rc = 1; std::fprintf(f, "verdict FAIL more than %d launches had to be repeated; %s\n", kMaxRepeated, time); }
    else if (!gpu) { rc = 3; std::fprintf(f, "verdict SKIPPED the device side did not run (--gpu off)\n"); }
    else std::fprintf(f, "verdict PASS 0 differences on three sides, %s\n", time);
    std::fclose(f); return rc;
}
