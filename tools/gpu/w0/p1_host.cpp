// tools/gpu/w0/p1_host.cpp -- P1: the recorded decisions on the host and on the card, by value. p1 <boards.bin> [--sizes 1024,...] [--reps N]
#include "gpu/w0/P1.h"
#include "gpu/w0/Sensors.h"
#include "iaus/Iaus_internal.h"
#include "gpu/dllequiv/ViewOf.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <numeric>
#include <random>
#include <string>
#include <thread>
using namespace P1;
static double CpuNs() { timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return 1e9 * static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_nsec); }
struct Block { std::vector<unsigned char> raw; unsigned char* p = nullptr; void Size(std::size_t n) { raw.assign(n + 64, 0); p = raw.data() + (64 - reinterpret_cast<std::uintptr_t>(raw.data()) % 64); } };
int main(int argc, char** argv) {
    std::vector<std::uint32_t> sizes{ 1024, 4096, 16384, 65536 }; int reps = 7, maxEntries = 1 << 20; bool mega = false; for (int i = 2; i + 1 < argc; i += 2) { if (!std::strcmp(argv[i], "--sizes")) { sizes.clear(); for (char* s = argv[i + 1]; *s;) { sizes.push_back(static_cast<std::uint32_t>(std::strtol(s, &s, 10))); if (*s) ++s; } } else if (!std::strcmp(argv[i], "--max-entries")) maxEntries = std::atoi(argv[i + 1]); else if (!std::strcmp(argv[i], "--mega")) mega = std::atoi(argv[i + 1]) != 0; else if (!std::strcmp(argv[i], "--reps")) reps = std::atoi(argv[i + 1]); }
    std::FILE* f = argc > 1 ? std::fopen(argv[1], "rb") : nullptr; W0::FileHead h; if (!f || std::fread(&h, sizeof h, 1, f) != 1 || h.boardSize != sizeof(BoardK) || h.tuningSize != sizeof(Tuning)) { std::fprintf(stderr, "p1: no boards, or another build's rows\n"); return 2; }
    std::vector<unsigned char> tb(sizeof(Tuning)); std::vector<BoardK> rec(h.boards); Block arena; arena.Size(h.arena); if (std::fread(tb.data(), 1, tb.size(), f) != tb.size() || std::fread(rec.data(), sizeof(BoardK), rec.size(), f) != rec.size() || std::fread(arena.p, 1, h.arena, f) != h.arena) return 2; std::fclose(f);
    if (maxEntries < (1 << 20)) { std::vector<BoardK> k; for (const BoardK& b : rec) if (b.sn.book.entries.count <= maxEntries) k.push_back(b); rec.swap(k); }
    static Tuning T; std::memcpy(&T, tb.data(), sizeof T);
    // a card arena at its own address: relocate a copy for each side (the walk reads the outer rows' offsets, so each copy is walked once)
    Block hostArena, devCopy; hostArena.Size(h.arena); devCopy.Size(h.arena); std::memcpy(hostArena.p, arena.p, h.arena); std::memcpy(devCopy.p, arena.p, h.arena); unsigned char* dev = static_cast<unsigned char*>(DevAlloc(h.arena + 64)); if (!dev) return 2; dev += (64 - reinterpret_cast<std::uintptr_t>(dev) % 64) % 64;
    std::vector<BoardK> host = rec, up = rec; for (std::size_t i = 0; i < rec.size(); ++i) { W0::Relocate(host[i], hostArena.p, hostArena.p); W0::Relocate(up[i], devCopy.p, dev); }
    if (DevPut(dev, devCopy.p, h.arena)) return 2;
    Tab t; t.tu = DllEquiv::ViewStore::Of(T); t.dt = DllEquiv::DecideTuningOf(T); t.tv = detail::TuneView(T); t.sets = Kernel::kSetView; t.boards = host.data();
    const std::size_t nb = rec.size(); std::vector<Kernel::GenCaps> caps(nb); std::vector<std::uint64_t> need(nb); std::size_t most = 0, mostC = 0; double entries = 0, foes = 0;
    for (std::size_t i = 0; i < nb; ++i) { caps[i] = Kernel::CapsFor(Kernel::GenShapeOf(host[i].sn)); Carver c; CarveLane(c, caps[i], Kernel::CapsFor(caps[i].actions, t.dt)); need[i] = (c.used + 63) / 64 * 64 + 64; most = std::max(most, static_cast<std::size_t>(need[i])); mostC = std::max(mostC, static_cast<std::size_t>(caps[i].actions)); entries += host[i].sn.book.entries.count; foes += host[i].sn.foes.count; }
    // the cooldown rows, from the sim's own answer per action; and the host's text against the sim's recorded decision
    std::vector<CoolRow> cool; std::vector<std::uint32_t> coolAt{ 0 }; std::vector<CandidateCore> acts(mostC + 1); Block one; one.Size(most); std::uint64_t at2[2] = { 0, most }; long cands = 0; int genOff = 0;
    for (std::size_t i = 0; i < nb; ++i) { Carver c; c.base = one.p; c.room = most; LaneMem m = CarveLane(c, caps[i], Kernel::CapsFor(caps[i].actions, t.dt)); m.g.actions = SpanVec<CandidateCore>(acts.data(), caps[i].actions);
        const bool ok = GenK::TryGenerate(host[i].sn, host[i].gate, t.tu, m.g); cands += m.g.actions.count; if (!ok || static_cast<std::uint32_t>(m.g.actions.count) != host[i].gen) { ++genOff; coolAt.push_back(static_cast<std::uint32_t>(cool.size())); continue; }
        for (int k = 0; k < m.g.actions.count; ++k) { const float hard = host[i].cool[2 * k], since = host[i].cool[2 * k + 1]; if (hard != 0.0f || since != kInf) cool.push_back({ Kernel::KeyOf(acts[static_cast<std::size_t>(k)]), hard, since }); } coolAt.push_back(static_cast<std::uint32_t>(cool.size())); }
    t.cool = cool.data(); t.coolAt = coolAt.data();
    { std::vector<int> e; for (const BoardK& b : rec) e.push_back(b.sn.book.entries.count); std::sort(e.begin(), e.end()); std::printf("book entries p10 %d p50 %d p90 %d max %d  a spell entry %zu B, a combatant %zu B\n", e[nb / 10], e[nb / 2], e[nb * 9 / 10], e[nb - 1], sizeof(Kernel::SpellEntryView), sizeof(Kernel::CombatantView)); }
    std::printf("boards %zu  entries %.1f  foes %.1f  candidates %.1f  cooldown rows %.2f  generated count unlike the sim's %d  Candidate %zu B  Ctx %zu B  lane lists %zu B at most\n", nb, entries / nb, foes / nb, static_cast<double>(cands) / nb, static_cast<double>(cool.size()) / nb, genOff, sizeof(CandidateCore), sizeof(Ctx), most);
    std::vector<std::uint32_t> perm(nb); std::iota(perm.begin(), perm.end(), 0u); std::mt19937 rng(7); std::shuffle(perm.begin(), perm.end(), rng);
    // the host: one thread, every board once, the megakernel's text (the sim's own Generate + Decide on views)
    std::vector<Ans> want(nb); std::vector<std::uint16_t> nOf(1); double hostNs = 1e30, genNs = 0; int simOff = 0;
    const auto hostPass = [&](std::vector<Ans>& out, std::size_t from, std::size_t to, double& gen) { std::vector<CandidateCore> ac(mostC + 1); Block sc; sc.Size(most); std::uint16_t n1[1]; const double t0 = CpuNs(); gen = 0;
        for (std::size_t i = from; i < to; ++i) { const std::uint32_t b = perm[i], s0[2] = { 0, static_cast<std::uint32_t>(caps[b].actions) }; Job j; j.tab = &t; j.boardOf = &b; j.caps = &caps[b]; j.slot0 = s0; j.scratch = sc.p; j.scratchAt = at2; j.cands = ac.data(); j.nOf = n1; j.ans = &out[b]; Mega(j, 0); } return CpuNs() - t0; };
    for (int r = 0; r < 5; ++r) hostNs = std::min(hostNs, hostPass(want, 0, nb, genNs) / static_cast<double>(nb));
    { std::vector<CandidateCore> ac(mostC + 1); Block sc; sc.Size(most); std::uint16_t n1[1]; Ans a; double best = 1e30; for (int r = 0; r < 3; ++r) { const double t0 = CpuNs(); for (std::uint32_t b : perm) { const std::uint32_t s0[2] = { 0, static_cast<std::uint32_t>(caps[b].actions) }; Job j; j.tab = &t; j.boardOf = &b; j.caps = &caps[b]; j.slot0 = s0; j.scratch = sc.p; j.scratchAt = at2; j.cands = ac.data(); j.nOf = n1; j.ans = &a; LaneMem m = MemOf(j, 0); MegaGen(j, 0, m, a); } best = std::min(best, (CpuNs() - t0) / static_cast<double>(nb)); } genNs = best; }
    double bestScoreOff = 0; for (std::size_t i = 0; i < nb; ++i) { const Ans& a = want[i]; const BoardK& b = host[i]; const bool same = a.verdict == b.verdict && a.pick == b.pick && std::fabs(a.score - b.pickScore) <= 1e-5f * std::max(1.0f, std::fabs(b.pickScore)); simOff += !same || a.bad; if (same) bestScoreOff = std::max(bestScoreOff, static_cast<double>(std::fabs(a.score - b.pickScore))); }
    std::printf("host one thread %.0f ns a decision (generate + cooldowns %.0f, score + pick %.0f)  unlike the sim's recorded answer %d of %zu\n", hostNs, genNs, hostNs - genNs, simOff, nb);
    { std::vector<Ans> o16(nb); double wall = 1e30; for (int r = 0; r < 5; ++r) { const auto t0 = std::chrono::steady_clock::now(); std::vector<std::thread> th; for (int k = 0; k < 16; ++k) th.emplace_back([&, k] { double g; hostPass(o16, nb * k / 16, nb * (k + 1) / 16, g); }); for (auto& x : th) x.join(); wall = std::min(wall, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / static_cast<double>(nb)); } std::printf("host 16 threads %.0f ns a decision (wall, on the machine as loaded)\n", wall); }
    if (DevInit(nullptr, 0, up.data(), nb, cool.data(), cool.size(), coolAt.data(), t, T, nullptr)) return 2;
    Guard guard; if (!guard.Ok()) { std::fprintf(stderr, "p1: sensors\n"); return 85; }
    for (const std::uint32_t n : sizes) {
        std::vector<std::uint32_t> of(n), s0(n + 1); std::vector<std::uint64_t> sa(n + 1); for (std::uint32_t i = 0; i < n; ++i) { of[i] = perm[i % nb]; s0[i + 1] = s0[i] + static_cast<std::uint32_t>(caps[of[i]].actions); sa[i + 1] = sa[i] + need[of[i]]; }
        const std::uint32_t slots = s0[n]; Job j; j.slots = slots; std::vector<void*> mem; const auto al = [&](auto*& p, std::size_t k) { p = static_cast<std::remove_reference_t<decltype(p)>>(DevAlloc(k * sizeof(*p))); mem.push_back(const_cast<void*>(static_cast<const void*>(p))); return p != nullptr; };
        std::vector<Kernel::GenCaps> cp(n); for (std::uint32_t i = 0; i < n; ++i) cp[i] = caps[of[i]]; Kernel::GenCaps* dcp; std::uint32_t *dof, *ds0; std::uint64_t* dsa; bool ok = al(dof, n) && al(ds0, n + 1) && al(dsa, n + 1) && al(j.scratch, sa[n]) && al(j.cands, slots) && al(j.items, 2 * std::size_t{ slots }) && al(dcp, n) && al(j.yardQ, slots) && al(j.yardN, 1) && al(j.rows, slots) && al(j.nOf, n) && al(j.ctx, n) && al(j.kindQ, std::size_t{ slots } * kKinds) && al(j.kindN, kKinds) && al(j.famQ, std::size_t{ slots } * kFam) && al(j.famN, kFam) && al(j.laneOfSlot, slots) && al(j.ans, n);
        if (!ok) { std::printf("boards %u: no memory\n", n); for (void* p : mem) if (p) DevFree(p); continue; }
        DevPut(dof, of.data(), 4 * std::size_t{ n }); DevPut(ds0, s0.data(), 4 * std::size_t{ n + 1 }); DevPut(dsa, sa.data(), 8 * std::size_t{ n + 1 }); DevPut(dcp, cp.data(), sizeof(cp[0]) * n); j.caps = dcp; j.yards = j.items; j.boardOf = dof; j.slot0 = ds0; j.scratchAt = dsa; std::vector<Ans> got(n);
        for (const Form form : { kMegaForm, kStages, kFused, kYards, kYardsTop }) { if (form == kMegaForm && (n != 1024 || !mega)) continue; Times best; best.ms = 1e30; double wall = 1e30; int off = 0, offPick = 0, bad = 0; double scoreOff = 0;
            for (int r = 0; r < reps; ++r) { if (!guard.Ok()) { std::fprintf(stderr, "p1: stopped by the guard\n"); return 85; } Times tm; const auto t0 = std::chrono::steady_clock::now(); if (DevRun(j, n, form, tm)) return 2; const double w = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); wall = std::min(wall, w); if (tm.ms < best.ms) best = tm; }
            DevGet(got.data(), j.ans, sizeof(Ans) * n); for (std::uint32_t i = 0; i < n; ++i) { const Ans &g = got[i], &w = want[of[i]]; const bool pick = g.verdict == w.verdict && (g.pick < 0) == (w.pick < 0) && (g.pick < 0 || (g.form == w.form && g.target == w.target && g.family == w.family)); offPick += !pick; if (!pick && offPick < 4 && form == kYardsTop) std::printf("  unlike: board %u verdict %u/%u pick %d/%d family %d/%d score %.9g/%.9g cands %d/%d ranked %u/%u roll %d\n", of[i], g.verdict, w.verdict, g.pick, w.pick, g.family, w.family, g.score, w.score, g.cands, w.cands, g.ranked, w.ranked, static_cast<int>(host[of[i]].in.rapportRank)); const double d = std::fabs(g.score - w.score); if (pick) scoreOff = std::max(scoreOff, d); off += !pick || g.ranked != w.ranked; bad += g.bad != 0; }
            std::printf("boards %6u  %-7s %7.0f ns a decision  x%.1f one thread  stages", n, form == kMegaForm ? "mega" : form == kStages ? "stages" : form == kFused ? "fused" : form == kYards ? "yards" : "topk", best.ms * 1e6 / n, hostNs * n / (best.ms * 1e6)); for (int s = 0; s < 5; ++s) std::printf(" %.0f", best.stage[s] * 1e6 / n);
            std::printf("  items %.1f yard %.1f scored %.1f", 1.0 * best.items / n, 1.0 * best.yards / n, 1.0 * best.scored / n); std::printf("  launches %d longest %.2f ms  with driver %.0f ns  picks unlike %d  ranked/pick unlike %d  refused %d  score off %.2g\n", best.launches, best.longest, wall * 1e6 / n, offPick, off, bad, scoreOff); std::fflush(stdout); }
        for (void* p : mem) DevFree(p); }
    guard.Say("p1"); return 0;
}
