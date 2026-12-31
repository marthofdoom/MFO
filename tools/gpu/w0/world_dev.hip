// tools/gpu/w0/world_dev.hip -- W0 on the card: one kernel a stage. See World.h.
#include <hip/hip_runtime.h>
#include "gpu/w0/W0Dev.h"
#include "iaus/kernel/KPath.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
namespace W0 {
    struct Dev { State s; Tables T; u32 *list, *nList, *rayQ, *nRay, *planQ, *nPlan, *awayQ, *nAway; Stat* sum; i32* seq; u32* work; u32 spread; };
#define CK(x) do { const hipError_t e_ = (x); if (e_ != hipSuccess) { std::fprintf(stderr, "%s: %s\n", #x, hipGetErrorString(e_)); return 1; } } while (0)
    __device__ inline u32 Lane() { return blockIdx.x * blockDim.x + threadIdx.x; }
    // the row this lane serves: through the list of the living, or the row itself
    __device__ inline bool Row(const Dev& d, u32 i, int& w, int& k) { const u32 rows = static_cast<u32>(d.s.worlds) * kB; if (OptOf(d.T) & oFreeList) { if (i >= *d.nList) return false; i = d.list[i]; } else if (i >= rows) return false; w = static_cast<int>(i % static_cast<u32>(d.s.worlds)); k = static_cast<int>(i / static_cast<u32>(d.s.worlds)); return true; }
    __device__ inline void Put(u32* q, u32* n, u32 v) { q[atomicAdd(n, 1u)] = v; }
    __global__ void kList(const Dev* p) { const Dev& d = *p; const u32 i = Lane(); if (i < static_cast<u32>(d.s.worlds) * kB && ((d.s.flags[i] & bAlive) || InFlight(d.s, static_cast<int>(i)))) Put(d.list, d.nList, i); }
    __global__ void kClear(const Dev* p, int what) { const Dev& d = *p; if (Lane()) return; if (what) *d.nList = 0; else { *d.nRay = 0; *d.nPlan = 0; *d.nAway = 0; } }
#define ROW(name, body) __global__ void name(const Dev* p, int t, bool count) { const Dev& d = *p; int w, k; if (!Row(d, Lane(), w, k)) return; const Ctx c = At(d.s, d.T, w, k, t); body }
    ROW(kUpkeep, Upkeep(c);)
    ROW(kResolve, if (ResolveDue(c)) { if (count) atomicAdd(&d.work[gResolve], 1u); Resolve(c); } if (LandDue(c)) { if (count) atomicAdd(&d.work[gLand], 1u); Land(c); })
    ROW(kGather, if (count && d.s.evMask[w]) atomicAdd(&d.work[gGather], 1u); Gather(c);)
    ROW(kSense, Sense(c); if (d.s.want[c.i] && count) atomicAdd(&d.work[gSense], 1u); if (SightAsk(c)) { if (count) atomicAdd(&d.work[gRay], 1u); if (OptOf(d.T) & oFreeList) Put(d.rayQ, d.nRay, static_cast<u32>(k) * d.s.worlds + w); else SightRay(c); })
    ROW(kBrain, if (count && d.s.want[c.i] == 1) atomicAdd(&d.work[gBrain], 1u); Brain(c); if (d.s.want[c.i] >= 2 && count) atomicAdd(&d.work[gStep], 1u); const int due = PlanDue(c); if (due) { if (count) atomicAdd(&d.work[due == 1 ? gPlan : gAway], 1u); if (OptOf(d.T) & oFreeList) Put(due == 1 ? d.planQ : d.awayQ, due == 1 ? d.nPlan : d.nAway, static_cast<u32>(k) * d.s.worlds + w); })
    ROW(kStep, Step(c);)
    ROW(kCommit, Commit(c);)
    __device__ inline bool Queued(const Dev& d, const u32* q, const u32* n, int& w, int& k) { const u32 sp = d.spread; u32 i = Lane(); if (sp > 1) { if (i % sp) return false; i /= sp; } if (i >= *n) return false; const u32 r = q[i]; w = static_cast<int>(r % static_cast<u32>(d.s.worlds)); k = static_cast<int>(r / static_cast<u32>(d.s.worlds)); return true; }
    __global__ void kRay(const Dev* p, int t) { const Dev& d = *p; int w, k; if (Queued(d, d.rayQ, d.nRay, w, k)) SightRay(At(d.s, d.T, w, k, t)); }
    __global__ void kPlan(const Dev* p, int t) { const Dev& d = *p; int w, k; if (OptOf(d.T) & oFreeList) { if (!Queued(d, d.planQ, d.nPlan, w, k)) return; } else { if (!Row(d, Lane(), w, k)) return; } const Ctx c = At(d.s, d.T, w, k, t); if (PlanDue(c) == 1) PlanWalk(c); }
    __global__ void kAway(const Dev* p, int t) { const Dev& d = *p; int w, k; if (OptOf(d.T) & oFreeList) { if (!Queued(d, d.awayQ, d.nAway, w, k)) return; } else { if (!Row(d, Lane(), w, k)) return; } const Ctx c = At(d.s, d.T, w, k, t); if (PlanDue(c) == 2) PlanAway(c); }
    __global__ void kEnd(const Dev* p, int t) { const Dev& d = *p; const u32 w = Lane(); if (w < static_cast<u32>(d.s.worlds)) End(d.s, d.T, static_cast<int>(w), t, d.sum, d.seq); }
    __global__ void kBegin(const Dev* p) { const Dev& d = *p; const u32 w = Lane(); if (w >= static_cast<u32>(d.s.worlds)) return; d.sum[w] = Stat{}; d.seq[w] = static_cast<int>(w) + d.s.worlds; for (int k = 0; k < kB; ++k) d.s.stat[d.s.Id(static_cast<int>(w), k)] = Stat{}; Begin(d.s, d.T, static_cast<int>(w), static_cast<int>(w), 0); }
    __global__ void kEmpty(const Dev* p) { if (!p) return; }
    // the sight table: rows of (a, b), four points of a against four of b
    __global__ void kSight(const PlaceK* pl, u32* out, i32 a0, i32 rows) {
        const u32 i = Lane(); const PlaceK& p = *pl; const u32 words = (static_cast<u32>(p.n) + 15u) / 16u; if (i >= static_cast<u32>(rows) * static_cast<u32>(p.n)) return; const int a = a0 + static_cast<int>(i / static_cast<u32>(p.n)), b = static_cast<int>(i % static_cast<u32>(p.n)); (void)words;
        const auto pt = [&](int t, int q) { const EQ::Tri& T = p.v.tris[t]; const float* c = p.cen + 3 * t; if (!q) return EQ::Vec3{ c[0], c[1], c[2] }; const EQ::Vec3& v = p.v.verts[T.v[q - 1]]; return EQ::Vec3{ c[0] + 0.8f * (v.x - c[0]), c[1] + 0.8f * (v.y - c[1]), c[2] + 0.8f * (v.z - c[2]) }; };
        int yes = 0, no = 0; for (int q = 0; q < 4 && !(yes && no); ++q) for (int r = 0; r < 4 && !(yes && no); ++r) { const EQ::Vec3 e = pt(a, q), o = pt(b, r); if (SeesFlat(p, { e.x, e.y, e.z + kEye }, o.x, o.y, o.z)) ++yes; else ++no; }
        const u32 v = yes && no ? 2u : yes ? 1u : 0u; const u64 at = static_cast<u64>(a) * static_cast<u64>(p.n) + static_cast<u64>(b); atomicOr(&out[at >> 4], v << ((at & 15u) * 2u)); }
    __global__ void kPairs(const Tables* T, const Pair* q, int n, int what, float* out, unsigned char* scratch, u64 lane) {
        const u32 i = Lane(); if (i >= static_cast<u32>(n)) return; const Pair& Q = q[i]; const PlaceK& p = T->places[Q.place]; float r = -1.0f;
        if (what == 0) { float x, y; int t; r = Corner(p, Q.a, Q.x, Q.y, Q.b, Q.X, Q.Y, 30.0f, x, y, t) ? K::Hypot(x - Q.x, y - Q.y) : -1.0f; }
        else if (what == 4) r = RouteLen(p, Q.a, Q.x, Q.y, Q.b, Q.X, Q.Y, 30.0f);
        else if (what == 1) { MFO::Kern::Carver c; c.base = scratch + lane * i; c.room = lane; const EQ::EnvCaps caps = EQ::EnvCapsFor(p.n, 0); EQ::ScratchK s = EQ::CarveScratch(c, caps); EQ::PathK path = EQ::CarvePath(c, caps); for (int k = 0; k < p.n; ++k) s.mark.items[k] = 0; EQ::PathQueryK pq; pq.from = { Q.x, Q.y, Q.z }; pq.to = { Q.X, Q.Y, Q.Z }; pq.fromTri = Q.a; pq.toTri = Q.b; bool found = false; if (EQ::path::TryFindPath(p.v, pq, s, path, found, EQ::PathTuning{}) && found && path.reachable) r = path.length; }
        else if (what == 2) r = SeesPoint(p.v, { Q.x, Q.y, Q.z + kEye }, Q.X, Q.Y, Q.Z, p.solid != 0) ? 1.0f : 0.0f;
        else if (what == 3 || what == 6) { const EQ::Vec3 a{ Q.x, Q.y, Q.z }, b{ Q.X, Q.Y, Q.Z }; const EQ::Walk w = what == 3 ? EQ::q::WalkLine(p.v, Q.a, a, b, EQ::Walker{}) : WalkFlat(p, Q.a, a, b, EQ::Walker{}); r = w.end.x; }
        else if (what == 5) r = SeesFlat(p, { Q.x, Q.y, Q.z + kEye }, Q.X, Q.Y, Q.Z) ? 1.0f : 0.0f;
        else if (what == 7) { float x, y; int t; r = Corner(p, Q.a, Q.x, Q.y, Q.b, Q.X, Q.Y, 30.0f, x, y, t, true) ? K::Hypot(x - Q.x, y - Q.y) : -1.0f; }
        else if (what == 8) r = SpotScan(p, Q.a, Q.b, 1200.0f);
        out[i] = r; }

    static Tables g_t; static Tables* g_dt; static Dev g_d; static Dev* g_dd; static std::vector<void*> g_mem, g_tab; static hipEvent_t g_ev[2]; static int g_tick; static std::vector<PlaceK> g_pl; static PlaceK* g_dpl;
    template <class T> static T* Up1(const std::vector<T>& v, std::vector<void*>& keep) { void* p = nullptr; if (hipMalloc(&p, sizeof(T) * (std::max<std::size_t>(v.size(), 1))) != hipSuccess) return nullptr; if (!v.empty() && hipMemcpy(p, v.data(), sizeof(T) * v.size(), hipMemcpyHostToDevice) != hipSuccess) return nullptr; keep.push_back(p); return static_cast<T*>(p); }
    static PlaceK UpPlace(const HostPlace& h) { PlaceK k = h.View(); const auto sp = [&](const auto& v) { using T = typename std::remove_cvref_t<decltype(v)>::value_type; return MFO::Kern::KSpan<const T>(Up1(v, g_tab), static_cast<int>(v.size())); };
        k.v.verts = sp(h.verts); k.v.tris = sp(h.tris); k.v.doors = sp(h.doors); k.v.walls = sp(h.walls); k.v.weak = sp(h.weak); k.v.walk = sp(h.walk); k.v.grid.triStart = sp(h.triStart); k.v.grid.triItems = sp(h.triItems); k.v.grid.wallStart = sp(h.wallStart); k.v.grid.wallItems = sp(h.wallItems); k.v.solids.nodes = sp(h.solidNodes); k.v.solids.rows = sp(h.solidRows);
        k.dist = Up1(h.dist, g_tab); k.cen = Up1(h.cen, g_tab); k.nb = Up1(h.nb, g_tab); k.step = Up1(h.step, g_tab); k.wf = Up1(h.wf, g_tab); k.tf = Up1(h.tf, g_tab); k.mf = Up1(h.mf, g_tab); k.hop = Up1(h.hop, g_tab); k.exit = Up1(h.exit, g_tab); k.sight = nullptr; return k; }
    int DevTables(const Tables& t, int a, int b, int c, const std::vector<HostPlace>& places) {
        CK(hipDeviceSetLimit(hipLimitStackSize, 8192)); CK(hipEventCreate(&g_ev[0])); CK(hipEventCreate(&g_ev[1])); g_t = t; g_t.specs = Up1(std::vector<SpecR>(t.specs, t.specs + a), g_tab); g_t.spells = Up1(std::vector<SpellR>(t.spells, t.spells + b), g_tab); g_t.bodies = Up1(std::vector<BodyR>(t.bodies, t.bodies + c), g_tab); g_t.fights = Up1(std::vector<FightR>(t.fights, t.fights + t.nFights), g_tab);
        for (const HostPlace& h : places) g_pl.push_back(UpPlace(h)); g_dpl = Up1(g_pl, g_tab); g_t.places = g_dpl; g_dt = Up1(std::vector<Tables>{ g_t }, g_tab); return 0; }
    static int Timed(double& ms, auto&& go) { CK(hipEventRecord(g_ev[0])); go(); CK(hipEventRecord(g_ev[1])); CK(hipEventSynchronize(g_ev[1])); float f = 0; CK(hipEventElapsedTime(&f, g_ev[0], g_ev[1])); ms = f; return 0; }
    int DevSight(std::vector<HostPlace>& places, double* total, long* launches, bool (*ok)()) {
        for (std::size_t i = 0; i < places.size(); ++i) { HostPlace& h = places[i]; const int n = static_cast<int>(h.tris.size()); const std::size_t words = (static_cast<std::size_t>(n) * n + 15) / 16; void* p = nullptr; CK(hipMalloc(&p, 4 * words)); g_tab.push_back(p); if (h.sight.size() == words) { CK(hipMemcpy(p, h.sight.data(), 4 * words, hipMemcpyHostToDevice)); }
            else { CK(hipMemset(p, 0, 4 * words)); int rows = std::max(1, 65536 / n); for (int a = 0; a < n;) { if (!ok()) { std::fprintf(stderr, "sight tables: stopped by the guard\n"); return 85; } const int r = std::min(rows, n - a); double ms = 0; if (Timed(ms, [&] { kSight<<<(static_cast<u32>(r) * n + 127) / 128, 128>>>(g_dpl + i, static_cast<u32*>(p), a, r); })) return 1; *total += ms; ++*launches; a += r; if (ms > 9.0) rows = std::max(1, rows / 2); else if (ms < 3.0) rows *= 2; } h.sight.resize(words); CK(hipMemcpy(h.sight.data(), p, 4 * words, hipMemcpyDeviceToHost)); }
            g_pl[i].sight = static_cast<u32*>(p); }
        CK(hipMemcpy(g_dpl, g_pl.data(), sizeof(PlaceK) * g_pl.size(), hipMemcpyHostToDevice)); return 0; }
    int DevOpen(int worlds, u32 opt, int maxTicks, u32 salt, std::size_t* bytes, int spread) {
        g_d = Dev{}; g_d.s.worlds = worlds; g_d.s.sa = 1; g_d.s.sb = worlds; *bytes = 0; bool ok = true; const auto take = [&](auto*& p, std::size_t n) { void* q = nullptr; ok = ok && hipMalloc(&q, sizeof(*p) * n) == hipSuccess; if (q) g_mem.push_back(q); p = static_cast<std::remove_reference_t<decltype(p)>>(q); *bytes += sizeof(*p) * n; };
        Columns(g_d.s, take); const std::size_t n = static_cast<std::size_t>(worlds) * kB; take(g_d.list, n); take(g_d.nList, 1); take(g_d.rayQ, n); take(g_d.nRay, 1); take(g_d.planQ, n); take(g_d.nPlan, 1); take(g_d.awayQ, n); take(g_d.nAway, 1); take(g_d.sum, worlds); take(g_d.seq, worlds); take(g_d.work, gCount); if (!ok) { std::fprintf(stderr, "no memory\n"); return 1; }
        g_d.spread = static_cast<u32>(spread); 
#ifdef W0_FIX
        if (opt != W0_FIX) { std::fprintf(stderr, "this build is fixed at --opt %d\n", W0_FIX); return 1; }
#endif
        g_t.opt = opt; g_t.maxTicks = maxTicks; g_t.salt = salt; g_d.T = g_t; if (!g_dd) { void* q = nullptr; CK(hipMalloc(&q, sizeof(Dev))); g_dd = static_cast<Dev*>(q); } CK(hipMemcpy(g_dd, &g_d, sizeof(Dev), hipMemcpyHostToDevice)); CK(hipMemset(g_d.work, 0, 4 * gCount)); g_tick = 0;
        kBegin<<<(worlds + 127) / 128, 128>>>(g_dd); CK(hipDeviceSynchronize()); return 0; }
    int DevTicks(int ticks, bool timed, RunTimes& r) {
        const u32 rows = static_cast<u32>(g_d.s.worlds) * kB, g = (rows + 127) / 128, gw = (static_cast<u32>(g_d.s.worlds) + 127) / 128; const u32 opt = g_t.opt; const bool q = opt & oFreeList; const u32 gq = q ? (rows / 2 + 127) / 128 * std::max(1u, g_d.spread) : g; const auto t0 = std::chrono::steady_clock::now();
        const auto run = [&](int st, auto&& go) { ++r.launches; if (!timed) { go(); return 0; } double ms = 0; if (Timed(ms, go)) return 1; r.stage[st] += ms; r.ms += ms; r.longest = std::max(r.longest, ms); return 0; };
        for (int n = 0; n < ticks; ++n, ++g_tick) { const int t = g_tick;
            if (q && t % 8 == 0) { if (run(gUpkeep, [&] { kClear<<<1, 32>>>(g_dd, 1); }) || run(gUpkeep, [&] { kList<<<g, 128>>>(g_dd); })) return 1; }
            if (q && run(gAsk, [&] { kClear<<<1, 32>>>(g_dd, 0); })) return 1;
            if (run(gUpkeep, [&] { kUpkeep<<<g, 128>>>(g_dd, t, timed); }) || run(gResolve, [&] { kResolve<<<g, 128>>>(g_dd, t, timed); }) || run(gGather, [&] { kGather<<<g, 128>>>(g_dd, t, timed); }) || run(gSense, [&] { kSense<<<g, 128>>>(g_dd, t, timed); })) return 1;
            if (q && run(gRay, [&] { kRay<<<gq, 128>>>(g_dd, t); })) return 1;
            if (run(gBrain, [&] { kBrain<<<g, 128>>>(g_dd, t, timed); }) || run(gPlan, [&] { kPlan<<<gq, 128>>>(g_dd, t); }) || run(gAway, [&] { kAway<<<gq, 128>>>(g_dd, t); }) || run(gStep, [&] { kStep<<<g, 128>>>(g_dd, t, timed); }) || run(gCommit, [&] { kCommit<<<g, 128>>>(g_dd, t, timed); }) || run(gEnd, [&] { kEnd<<<gw, 128>>>(g_dd, t); })) return 1;
            if (n % 32 == 31) CK(hipDeviceSynchronize()); }
        CK(hipDeviceSynchronize()); r.wall += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (timed) { u32 wk[gCount]; CK(hipMemcpy(wk, g_d.work, sizeof wk, hipMemcpyDeviceToHost)); for (int i = 0; i < gCount; ++i) r.seen[i] = static_cast<double>(wk[i]); }
        return 0; }
    int DevStats(std::vector<Stat>& out) { out.resize(static_cast<std::size_t>(g_d.s.worlds)); CK(hipMemcpy(out.data(), g_d.sum, sizeof(Stat) * out.size(), hipMemcpyDeviceToHost)); return 0; }
    int DevPeek(Peek& p) { const std::size_t n = static_cast<std::size_t>(g_d.s.worlds) * kB; const State& s = g_d.s; const auto g = [&](auto& v, const auto* q) { v.resize(n); return hipMemcpy(v.data(), q, sizeof(v[0]) * n, hipMemcpyDeviceToHost); };
        CK(g(p.x, s.x)); CK(g(p.y, s.y)); CK(g(p.hp, s.hp)); CK(g(p.poise, s.poise)); CK(g(p.mp, s.mp)); CK(g(p.hitAt, s.hitAt)); CK(g(p.stag, s.stagUntil)); CK(g(p.think, s.think)); CK(g(p.act, s.act)); CK(g(p.flags, s.flags)); CK(g(p.want, s.want)); return 0; }
    void DevClose() { for (void* p : g_mem) hipFree(p); g_mem.clear(); }
    int DevPairs(const std::vector<Pair>& q, int what, std::vector<float>& out, double* ms) {
        std::vector<void*> keep; Pair* dq = Up1(q, keep); out.assign(q.size(), 0.0f); float* o = Up1(out, keep); u64 lane = 0; void* scr = nullptr; int most = 0; for (const PlaceK& p : g_pl) most = std::max(most, p.n);
        std::size_t piece = q.size(); if (what == 1) { MFO::Kern::Carver c; const EQ::EnvCaps caps = EQ::EnvCapsFor(most, 0); (void)EQ::CarveScratch(c, caps); (void)EQ::CarvePath(c, caps); lane = (c.used + 63) / 64 * 64; piece = std::min<std::size_t>(piece, 1024); CK(hipMalloc(&scr, lane * piece)); }
        CK(hipMemcpy(g_dt, &g_t, sizeof(Tables), hipMemcpyHostToDevice)); double best = 1e30; for (int r = 0; r < 12; ++r) { double sum = 0; for (std::size_t at = 0; at < q.size(); at += piece) { double m = 0; const int n = static_cast<int>(std::min(piece, q.size() - at)); if (Timed(m, [&] { kPairs<<<(n + 127) / 128, 128>>>(g_dt, dq + at, n, what, o + at, static_cast<unsigned char*>(scr), lane); })) return 1; sum += m; } best = std::min(best, sum); }
        *ms = best; CK(hipMemcpy(out.data(), o, 4 * out.size(), hipMemcpyDeviceToHost)); for (void* p : keep) hipFree(p); if (scr) hipFree(scr); return 0; }
    int DevInfo(double* empty, double* up, double* down, double* freeGb) {
        std::size_t f = 0, t = 0; CK(hipMemGetInfo(&f, &t)); *freeGb = static_cast<double>(f) / 1e9; const auto now = [] { return std::chrono::steady_clock::now(); }; const auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
        kEmpty<<<1, 32>>>(nullptr); CK(hipDeviceSynchronize()); auto a = now(); for (int i = 0; i < 512; ++i) kEmpty<<<1, 32>>>(nullptr); CK(hipDeviceSynchronize()); empty[0] = ms(a, now()) / 512; double best = 1e30; for (int i = 0; i < 50; ++i) { a = now(); kEmpty<<<1, 32>>>(nullptr); CK(hipDeviceSynchronize()); best = std::min(best, ms(a, now())); } empty[1] = best;
        const std::size_t n = std::size_t{ 256 } << 20; void* d = nullptr; void* h = nullptr; CK(hipMalloc(&d, n)); CK(hipHostMalloc(&h, n)); std::fill_n(static_cast<char*>(h), n, 1); up[0] = down[0] = up[1] = down[1] = 1e30; std::vector<char> pg(n, 1);
        for (int i = 0; i < 3; ++i) { a = now(); CK(hipMemcpy(d, h, n, hipMemcpyHostToDevice)); up[0] = std::min(up[0], ms(a, now())); a = now(); CK(hipMemcpy(h, d, n, hipMemcpyDeviceToHost)); down[0] = std::min(down[0], ms(a, now())); a = now(); CK(hipMemcpy(d, pg.data(), n, hipMemcpyHostToDevice)); up[1] = std::min(up[1], ms(a, now())); a = now(); CK(hipMemcpy(pg.data(), d, n, hipMemcpyDeviceToHost)); down[1] = std::min(down[1], ms(a, now())); }
        for (const std::size_t b : { std::size_t{ 4096 }, std::size_t{ 65536 }, std::size_t{ 1 } << 20, std::size_t{ 16 } << 20, std::size_t{ 64 } << 20 }) { double u = 1e30, w = 1e30, r = 1e30; for (int i = 0; i < 20; ++i) { a = now(); CK(hipMemcpy(d, h, b, hipMemcpyHostToDevice)); u = std::min(u, ms(a, now())); a = now(); CK(hipMemcpy(h, d, b, hipMemcpyDeviceToHost)); w = std::min(w, ms(a, now())); a = now(); CK(hipMemcpy(d, h, b, hipMemcpyHostToDevice)); kEmpty<<<1, 32>>>(nullptr); CK(hipMemcpy(h, d, b, hipMemcpyDeviceToHost)); r = std::min(r, ms(a, now())); } std::printf("copy %9zu bytes: up %.3f ms  down %.3f ms  up + launch + down %.3f ms\n", b, u, w, r); }
        hipFree(d); hipHostFree(h); return 0; }
}
