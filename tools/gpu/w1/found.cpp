// tools/gpu/w1/found.cpp -- the movement window's points stage (step 3): serial on the host, serial on the card, dense on the card, over recorded windows
// (slice G5c's tape, native-plan/windows.bin). found <windows.bin> [windows] [--plant]
#include "gpu/w0/Sensors.h"
#include "gpu/w1/FoundDev.h"
#include <chrono>
#include <cstring>
#include <ctime>
using namespace W1M;
static unsigned char* Al(std::vector<unsigned char>& v) { return v.data() + (16 - reinterpret_cast<std::uintptr_t>(v.data()) % 16) % 16; }
static double Cpu() { timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return static_cast<double>(t.tv_sec) * 1e9 + static_cast<double>(t.tv_nsec); }
static void Die(const char* w) { std::printf("found: %s (%s)\n", w, FdError()); std::exit(1); }
int main(int argc, char** argv) {
    Tape tape; if (argc < 2 || !tape.Read(argv[1])) { std::printf("tape not read\n"); return 2; } const int nw = static_cast<int>(tape.windows.size()); const int N = std::min(nw, argc > 2 ? std::atoi(argv[2]) : 1024); const bool plant = argc > 3 && !std::strcmp(argv[3], "--plant");
    std::vector<int> of; for (int i = 0; i < N; ++i) of.push_back(static_cast<int>(static_cast<long>(i) * nw / N));
    std::vector<std::size_t> bytes, at; std::size_t sum = 0; for (int i : of) { bytes.push_back(LaneBytes(tape.windows[static_cast<std::size_t>(i)])); at.push_back(sum); sum += (bytes.back() + 15) / 16 * 16; }
    std::printf("windows %d of %d, lane memory %.1f MB\n", N, nw, sum / 1e6);
    std::ptrdiff_t dev = 0; if (FdArena(tape.arena.size(), &dev)) Die("arena"); tape.Rebase(dev); if (FdSetup(tape.arena.data(), tape.arena.size(), tape.windows.data(), nw, of.data(), at.data(), bytes.data(), N)) Die("setup"); tape.Rebase(reinterpret_cast<std::ptrdiff_t>(tape.arena.data()));
    // host: every window to its Generate stage, then each unit's points (the serial form), timed
    std::vector<std::vector<unsigned char>> blocks(static_cast<std::size_t>(N)); std::vector<LaneOut> ho(static_cast<std::size_t>(N)), dout(static_cast<std::size_t>(N)); std::vector<UnitRef> units; std::vector<Res> want; int most = 0;
    for (int i = 0; i < N; ++i) { const Window& w = tape.windows[static_cast<std::size_t>(of[static_cast<std::size_t>(i)])]; auto& b = blocks[static_cast<std::size_t>(i)]; b.resize(bytes[static_cast<std::size_t>(i)] + 16); unsigned char* m = Al(b); LaneOut& o = ho[static_cast<std::size_t>(i)];
        Open(w, m, bytes[static_cast<std::size_t>(i)], o); while (!o.refused && !o.done && o.stage == 0) Units(w, m, 1, o); if (o.refused) Die("host state refused");
        pass::JobK& j = *reinterpret_cast<pass::JobK*>(m); const int nu = Kern::Len(j.pic.work.gen); most = std::max(most, nu); for (int u = 0; u < nu; ++u) units.push_back({ i, u }); }
    double hostNs = 1e30; long rows = 0;
    for (int r = 0; r < 3; ++r) { want.clear(); double t = 0; for (int i = 0; i < N; ++i) { const Window& w = tape.windows[static_cast<std::size_t>(of[static_cast<std::size_t>(i)])]; pass::JobK& j = *reinterpret_cast<pass::JobK*>(Al(blocks[static_cast<std::size_t>(i)]));
            for (int u = 0; u < Kern::Len(j.pic.work.gen); ++u) { if (u == 0) MV::DropPoints(j.pic.work); j.lists.DropFlags(); const double t0 = Cpu(); const u32 total = Serial(j.pic, w.v, w.t, pass::KernelSide{ j.e, j.lists, nullptr }, static_cast<std::size_t>(u)); t += Cpu() - t0; Res q = Kept(j.lists.found, total); if (!pass::Sound(j.pic, j.lists)) q.flag = 1; want.push_back(q); if (!r) rows += Kern::Len(pass::MakeGen(j.pic, w.v, w.t, j.pic.work.gen[static_cast<std::size_t>(u)].member, j.pic.work.gen[static_cast<std::size_t>(u)].action).own.d); } }
        hostNs = std::min(hostNs, t); }
    long found = 0, sampled = 0; for (const Res& q : want) found += q.n;
    std::printf("units %zu (%.1f a window), gather rows %.1f a unit, points kept by their kind %.1f a unit; host serial, one thread: %.0f ns a unit, %.0f ns a window\n", units.size(), static_cast<double>(units.size()) / N, static_cast<double>(rows) / static_cast<double>(units.size()), static_cast<double>(found) / static_cast<double>(units.size()), hostNs / static_cast<double>(units.size()), hostNs / N);
    // the card: the same windows brought to the same stage by the same text
    Guard g; float ms = 0; if (!g.Ok()) return 85; for (int f = 0; f < N; f += 128) if (FdState(0, f, std::min(128, N - f), dout.data(), &ms)) Die("open");
    for (;;) { bool any = false; for (int f = 0; f < N; f += 128) { bool live = false; for (int i = f; i < std::min(N, f + 128); ++i) { const LaneOut& o = dout[static_cast<std::size_t>(i)]; if (o.refused) Die("device refused"); live |= !o.done && o.stage == 0; } if (!live) continue; any = true; if (!g.Ok()) return 85; if (FdState(1, f, std::min(128, N - f), dout.data(), &ms)) Die("units"); } if (!any) break; }
    int sdiff = 0; for (int i = 0; i < N; ++i) for (int k = 0; k < kSectionCount; ++k) sdiff += ho[static_cast<std::size_t>(i)].at[0][k] != dout[static_cast<std::size_t>(i)].at[0][k]; std::printf("card states at Generate unlike the host's: %d\n", sdiff);
    if (plant) { std::printf("PLANT: the card's copy of every unit's first gather row is skipped\n"); }
    std::vector<Res> got(units.size()); float best = 1e30f, longest = 0; for (int r = 0; r < 5; ++r) { if (!g.Ok()) return 85; float m = 0, l = 0; std::vector<UnitRef> us = units; if (plant) for (auto& q : us) q.unit = -1 - q.unit; const int rc = FdDense(us.data(), static_cast<int>(us.size()), got.data(), &m, &l); if (rc == 99) { std::printf("a launch over 20 ms: refused\n"); return 1; } if (rc) Die("dense"); best = std::min(best, m); longest = std::max(longest, l); }
    long off = 0, over = 0; for (std::size_t i = 0; i < units.size(); ++i) { if (got[i].flag == 2) { ++over; continue; } off += got[i].h != want[i].h || got[i].n != want[i].n; }
    std::printf("card dense, one wave a unit: %.0f ns a unit, %.0f ns a window (longest launch %.2f ms); units unlike the host %ld, too many points for the shared list %ld\n", best * 1e6 / static_cast<double>(units.size()), best * 1e6 / N, longest, off, over);
    std::vector<Res> sr(static_cast<std::size_t>(N) * static_cast<std::size_t>(most)); if (!g.Ok()) return 85; if (N <= 1024 && FdSerial(N, sr.data(), most, &ms) == 0) { long soff = 0; std::size_t k = 0; for (int i = 0; i < N; ++i) for (int u = 0; u < most && k < units.size() && units[k].lane == i; ++u, ++k) soff += sr[static_cast<std::size_t>(i * most + u)].h != want[k].h; std::printf("card serial, one lane a window: %.0f ns a window (%.2f ms one launch); units unlike the host %ld\n", ms * 1e6 / N, ms, soff); }
    g.Say("found"); FdFree(); return 0;
}
