// tools/gpu/w1/decide.cpp -- the dense decision on the card against the host. decide <boards.bin> [--plant] [--parts] [--sizes a,b]
#include "gpu/w0/Sensors.h"
#include "gpu/w1/Decide.h"
#include "gpu/w1/Prep.h"
#include <cstring>
#include <thread>
using namespace W1;
int main(int argc, char** argv) {
    Boards B; if (argc < 2 || !B.Load(argv[1])) return 2; double duty = 0; bool plant = false, parts = false; std::vector<u32> sizes{ 1024, 4096, 16384, 65536 };
    for (int i = 2; i < argc; ++i) { if (!std::strcmp(argv[i], "--plant")) plant = true; if (!std::strcmp(argv[i], "--parts")) parts = true; if (!std::strcmp(argv[i], "--wall") && i + 1 < argc) duty = std::atof(argv[++i]); if (!std::strcmp(argv[i], "--sizes") && i + 1 < argc) { sizes.clear(); for (char* p = std::strtok(argv[++i], ","); p; p = std::strtok(nullptr, ",")) sizes.push_back(static_cast<u32>(std::atoi(p))); } }
    Dense D; D.Build(B); const u32 nb = static_cast<u32>(D.boards.size()); std::vector<Out> want(nb); auto w = std::make_unique<Work>(); HostP hp; for (u32 i = 0; i < nb; ++i) { Decider<HostP> d(hp, D.T, i, *w); d.Run(want[i]); }
    if (plant) for (std::size_t i = 0; i < D.area.size(); ++i) if (D.area[i] > 0 && D.area[i] < 200) D.area[i] = 0;   // the planted defect: small bursts lose their area in the card's copy only
    const std::size_t nr = D.form.size(); DTab T = D.T; T.r = { Up(D.form.data(), nr), Up(D.bits.data(), nr), Up(D.base.data(), nr), Up(D.reach.data(), nr), Up(D.area.data(), nr), Up(D.foeU.data(), nr), Up(D.cost.data(), nr), Up(D.dmg.data(), nr), Up(D.heal.data(), nr), Up(D.ctl.data(), nr), Up(D.byCost.data(), nr) };
    T.kits = Up(D.kits.data(), D.kits.size()); T.prof = Up(D.prof.data(), D.prof.size()); T.boards = Up(D.boards.data(), nb); T.actors = Up(D.actors.data(), D.actors.size()); T.rowMask = Up(D.rowMask.data(), D.rowMask.size()); T.soft = Up(D.soft.data(), D.soft.size()); T.tune = Up(&D.tune, 1); const DTab* dt = Up(&T, 1);
    std::printf("bytes a board: head %zu, actors %.0f, masks %.0f, soft %.1f; tables of all kits %.1f MB\n", sizeof(BoardD), 112.0 * static_cast<double>(D.actors.size()) / nb, 4.0 * static_cast<double>(D.rowMask.size()) / nb, 12.0 * static_cast<double>(D.soft.size()) / nb, static_cast<double>(nr) * 42 / 1e6);
    Guard g; int rc = 0;
    for (int which = 0; which < 3; ++which) { std::vector<u32> of; for (u32 i = 0; i < nb; ++i) { const int n = D.kits[static_cast<std::size_t>(D.boards[i].kit)].at[6]; if (which == 0 || (which == 1 ? n >= 16 : n < 16)) of.push_back(i); }
        for (const u32 n : sizes) { std::vector<u32> list(n); for (u32 i = 0; i < n; ++i) list[i] = of[i * 7919ull % of.size()]; u32* dl = Up(list.data(), n); Out* out = static_cast<Out*>(CardAlloc(sizeof(Out) * n)); u32 piece = 8192;
            for (int part = parts && n == sizes.back() ? 0 : -1; part < (parts && n == sizes.back() ? 6 : 0); ++part) { Launches warm, best; best.ms = 1e30; if (!g.Ok()) { std::printf("stopped by the guard\n"); return 85; } if (!RunDecide(dt, dl, std::min(n, 2048u), out, part, piece, warm)) return 1; for (int r = 0; r < 5; ++r) { if (!g.Ok()) { std::printf("stopped by the guard\n"); return 85; } Launches l; if (!RunDecide(dt, dl, n, out, part, piece, l)) return 1; if (l.ms < best.ms) best = l; }
                if (part >= 0) { std::printf("  up to phase %d: %.0f ns\n", part, best.ms * 1e6 / n); continue; }
                std::vector<Out> got(n); CardDown(got.data(), out, sizeof(Out) * n); long pick = 0, order = 0, bad = 0; double off = 0; for (u32 i = 0; i < n; ++i) { const Out &a = got[i], &b = want[list[i]]; bad += a.bad != 0; if (a.verdict != b.verdict || a.id != b.id) { ++pick; continue; } order += std::memcmp(a.order, b.order, sizeof a.order) != 0; if (b.score > 0) off = std::max(off, std::fabs(static_cast<double>(a.score) - b.score) / b.score); }
                std::printf("%-12s boards %6u  %6.0f ns a decision  launches %d longest %.2f ms  picks unlike %ld  tries unlike %ld  refused %ld  score off %.1e\n", which == 0 ? "all" : which == 1 ? "16+ spells" : "under 16", n, best.ms * 1e6 / n, best.n, best.longest, pick, order, bad, off); if (pick * 1000 > n) rc = 3; }
            if (duty > 0 && n == sizes.back()) { using Ck = std::chrono::steady_clock; const auto t0 = Ck::now(); double busy = 0; long done = 0; while (std::chrono::duration<double>(Ck::now() - t0).count() < 4.0) { if (!g.Ok()) { std::printf("stopped by the guard\n"); return 85; } const auto a = Ck::now(); Launches l; if (!RunDecide(dt, dl, n, out, -1, piece, l)) return 1; busy += l.ms; done += n; const double took = std::chrono::duration<double>(Ck::now() - a).count(); if (duty < 1) std::this_thread::sleep_for(std::chrono::duration<double>(took * (1 / duty - 1))); }
                const double wall = std::chrono::duration<double>(Ck::now() - t0).count(); std::printf("  4 s on end at duty %.2f: %.0f ns a decision by the wall clock, card busy %.0f%%, %.0f W now, hotspot %.0f C\n", duty, wall * 1e9 / static_cast<double>(done), busy / 10 / wall, g.watt, g.hot); }
            CardFree(dl); CardFree(out); } }
    g.Say("decide"); return rc;
}
