// tools/gpu/b3/count.cpp -- B3 part 1, step 0: what a recorded movement window costs on ONE host thread, stage by stage (the pass's own text, kernel/KMovePass.h),
// and how often the cases come that a batch form would rather not have (avoid sets, doors, large walkers, foe floods). No card.
//   count every tape...    every `every`th window of each tape
#include "gpu/movecheck/MoveCheck.h"
#include <chrono>
#include <cstdlib>
#include <set>
#include <time.h>
#include <x86intrin.h>
using namespace MoveCheck;
namespace { double g_hz = 0; double Cpu() { timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec + 1e-9 * t.tv_nsec; }
    struct Acc { double c = 0; long n = 0, max = 0; void V(long v) { c += v; ++n; max = std::max(max, v); } };
    const char* kStage[] = { "Flood", "Generate", "Merge", "Place", "Select", "Offer", "Queue", "Paths", "Asks", "Done" }; }
int main(int ac, char** av) {
    if (ac < 3) return 2; const int every = std::atoi(av[1]);
    { const double t0 = Cpu(); const auto c0 = __rdtsc(); while (Cpu() - t0 < 0.3) {} g_hz = (__rdtsc() - c0) / (Cpu() - t0) / 1e9; }
    std::map<std::string, Acc> cyc, num; std::vector<unsigned char> mem; long windows = 0; std::set<std::uint64_t> places; std::map<std::uint64_t, int> tris; double fights = 0;
    for (int a = 2; a < ac; ++a) {
        Tape T; if (!T.Read(av[a])) { std::fprintf(stderr, "cannot read %s\n", av[a]); return 1; } T.Rebase(reinterpret_cast<std::ptrdiff_t>(T.arena.data()));
        for (std::size_t wi = a % every; wi < T.windows.size(); wi += every) {
            const Window& w = T.windows[wi]; const std::size_t need = LaneBytes(w); if (mem.size() < need) mem.resize(need * 2); pass::JobK& j = *reinterpret_cast<pass::JobK*>(mem.data()); j = pass::JobK{};
            Kern::Carver c{ mem.data() + HeadBytes(), mem.size() - HeadBytes() }; if (!pass::TryCarveJob(c, w.caps, j) || !Unpack(j.pic, w)) { ++num["refused"].n; continue; }
            const auto on = [&](const char* k, auto&& fn) { const auto t = __rdtsc(); fn(); Acc& x = cyc[k]; x.c += __rdtsc() - t; ++x.n; };
            bool ok = true; ++windows;
            on("Freeze", [&] { ok = pass::TryFreeze(j.pic, w.v, w.t, j.e, j.lists); }); if (!ok) { ++num["refused"].n; continue; }
            auto& p = j.pic; auto& k = p.work;
            num["party"].V(p.party.count); num["foes"].V(p.foes.count); num["tris"].V(w.v.tris.count); num["doors in the view"].V(w.v.doors.count); num["avoid set not empty"].V(p.avoid.count != 0); num["trust marks"].V(p.trustNow.marks.count);
            num["light samples"].V(p.lightField.samples.count); num["areas"].V(p.areas.count); num["portalsOpen"].V(w.v.portalsOpen); num["foe floods"].V(k.foeFlood.count); num["gen units"].V(k.gen.count); num["facts kept"].V(p.facts.rows.count); num["paths kept"].V(p.paths.rows.count); num["late"].V(p.late.count);
            int deciding = 0; for (const auto& m : p.party) { num["member large"].V(m.who.large); num["member opens doors"].V(m.who.opensDoors); num["member unlocks"].V(m.who.unlocks); num["member scores"].V(pass::Scores(m)); num["member fixed"].V(m.fixed); num["member wants dark"].V(m.wantsDark); num["member commit on"].V(m.commit.on); num["member threats"].V((m.threats[0] >= 0) + (m.threats[1] >= 0)); num["member actions"].V(m.nTop); deciding += pass::Scores(m); } num["members scoring a window"].V(deciding);
            places.insert(reinterpret_cast<std::uint64_t>(w.v.tris.data) ^ (std::uint64_t(a) << 48)); num["pool after Freeze"].V(p.pool.count);
            for (;;) {
                const int s = static_cast<int>(k.stage); if (s >= static_cast<int>(MV::WorkStage::Done)) break; const int before = static_cast<int>(p.counts.paths);
                if (s == static_cast<int>(MV::WorkStage::Place) && k.cursor == 0) num["merged hits"].V(k.hits.count); if (s == static_cast<int>(MV::WorkStage::Paths) && k.cursor == 0) { num["pool"].V(p.pool.count); num["offers"].V(k.offers.count); num["walks queued"].V(k.pathUnits.count); }
                if (s == static_cast<int>(MV::WorkStage::Asks)) num["pairs"].V(k.pairs.count);
                bool done = false; on(kStage[s], [&] { ok = pass::TryPhase1(p, w.v, w.profiles, w.t, j.asks, 1, j.e, j.lists, done); }); if (!ok) break;
                if (s == static_cast<int>(MV::WorkStage::Flood)) num["searches a flood unit"].V(static_cast<int>(p.counts.paths) - before); if (s == static_cast<int>(MV::WorkStage::Paths)) num["searches a path unit"].V(static_cast<int>(p.counts.paths) - before);
                if (done) break;
            }
            if (!ok) { ++num["refused"].n; continue; } num["asks"].V(j.asks.count); num["searches a window"].V(p.counts.paths);
            j.pic.light.clear(); for (const MV::LightAt& l : w.light) j.pic.light.push_back(l);
            on("Answer", [&] { ok = pass::TryAnswer(p, w.answers, w.t); }); on("Phase3", [&] { ok = ok && pass::TryPhase3(p, w.profiles, w.t, j.as, j.e, j.lists); }); num["triples"].V(j.lists.table.count);
            const auto as = Kern::KSpan<const MV::Assignment>(j.as.items, j.as.count); on("Adopt+Orders", [&] { ok = ok && pass::TryAdopt(p, as) && pass::TryOrders(p, as, w.t); }); if (!ok) ++num["refused"].n;
            int picks = 0; for (const auto& x : j.as) picks += !x.kept; num["assignments not kept"].V(picks);
        }
    }
    std::printf("windows %ld, views (tape by tape) %zu\n", windows, places.size()); double all = 0;
    for (auto& [k, x] : cyc) { const double ns = x.c / g_hz / windows; all += ns; std::printf("  %-14s %9.0f ns a window  %7.2f units a window  %9.0f ns a unit\n", k.c_str(), ns, double(x.n) / windows, x.c / g_hz / x.n); }
    std::printf("  %-14s %9.0f ns a window\n", "ALL", all); for (auto& [k, x] : num) std::printf("  %-26s mean %8.3f  max %6ld  (n %ld)\n", k.c_str(), x.n ? x.c / x.n : 0.0, x.max, x.n);
}
