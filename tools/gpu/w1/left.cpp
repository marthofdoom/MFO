// tools/gpu/w1/left.cpp -- step 4: the tallies and SampleBursts, host one thread and card, over the snapshot bench's worlds. left <boards.bin>
// Each pass is run once from the same start on both sides and the outputs compared; then timed (the card: one launch group a pass, all worlds).
#include "gpu/w0/Sensors.h"
#include "gpu/w1/LeftDev.h"
#include "gpu/w1/SnapWorld.h"
#include <cstring>
#include <random>
#include <cmath>
using namespace W1; using BS = MFO::Iaus::Estimate::BurstSample;
int main(int argc, char** argv) {
    Boards B; if (argc < 2 || !B.Load(argv[1])) return 2; Dense D; D.Build(B); SnapWorld S; S.Build(D); const u32 nw = static_cast<u32>(S.ctl.size()), R = nw * kSlots;
    // the rings: a body holds Poisson(6) samples spread over the last 8 s, a lap lost Exp(mean 20) health on a third of the laps
    std::mt19937 rng(11); std::poisson_distribution<int> pn(6.0); std::uniform_real_distribution<double> ut(0.0, 8.0); std::exponential_distribution<float> ex(1.0f / 20.0f); std::uniform_real_distribution<float> u01(0.0f, 1.0f);
    std::vector<BS> ring(static_cast<std::size_t>(R) * kRing); std::vector<i32> ringN(R); std::vector<float> burstHp(R, 100.0f), gross(R), maxHit(R), lost(R); const double now = 100.0;
    for (u32 r = 0; r < R; ++r) { if (!S.alive[r]) continue; const int n = std::min(pn(rng), kRing); std::vector<double> ts; for (int i = 0; i < n; ++i) ts.push_back(now - ut(rng)); std::sort(ts.begin(), ts.end()); for (int i = 0; i < n; ++i) ring[static_cast<std::size_t>(r) * kRing + static_cast<u32>(i)] = { ts[static_cast<std::size_t>(i)], 5.0f + ex(rng) }; ringN[r] = n; lost[r] = u01(rng) < 0.33f ? ex(rng) : 0.0f; }
    std::vector<TallyS> tally(nw); for (auto& t : tally) { t = {}; t.minTgt = 1e9f; t.minHp = 1.0f; }
    const auto in0 = [&](TallyS* t, BS* rg, i32* rn, float* bh, float* gr, float* mh, const float* lo) { LeftIn L{}; L.W = S.In(nullptr, nullptr, nullptr).W; L.ctl = S.ctl.data(); L.tally = t; L.ring = rg; L.ringN = rn; L.burstHp = bh; L.gross = gr; L.maxHit = mh; L.lapLost = lo; L.now = now; L.worlds = static_cast<i32>(nw); return L; };
    // the card's copy of the start, before the host changes it
    const auto up = [](const auto& v) { return Up(v.data(), v.size()); };
    LeftIn di{}; di.W = { up(S.x), up(S.y), up(S.z), up(S.hp), up(S.hpMax), up(S.level), up(S.dps), up(S.armor), up(S.loss), up(S.maxHit), up(S.light), up(S.res), up(S.radius), up(S.height), up(S.bits), up(S.id), up(S.tgt), up(S.role), up(S.alive), up(S.own), up(S.sight2), static_cast<i32>(R) };
    di.ctl = up(S.ctl); di.tally = up(tally); di.ring = up(ring); di.ringN = up(ringN); di.burstHp = up(burstHp); di.gross = up(gross); di.maxHit = up(maxHit); di.lapLost = up(lost); di.now = now; di.worlds = static_cast<i32>(nw); const LeftIn* dIn = Up(&di, 1);
    LeftIn h = in0(tally.data(), ring.data(), ringN.data(), burstHp.data(), gross.data(), maxHit.data(), lost.data());
    for (u32 w = 0; w < nw; ++w) Tally(h, static_cast<int>(w)); for (u32 r = 0; r < R; ++r) Bursts(h, static_cast<int>(r), 4.0, 8.0, 0.5);
    const bool plant = argc > 2 && !std::strcmp(argv[2], "--plant"); if (plant) { g_bw = 0.4; std::printf("PLANT: the card reads a 0.4 s burst window\n"); }
    Guard g; u32 p1 = 1u << 20, p2 = 1u << 20; Launches a, b; if (!g.Ok()) return 85; if (!RunTally(dIn, nw, p1, a) || !RunBursts(dIn, R, p2, b)) return 1;
    std::vector<TallyS> dt(nw); std::vector<float> dg(R), dm(R); CardDown(dt.data(), di.tally, sizeof(TallyS) * nw); CardDown(dg.data(), di.gross, 4ull * R); CardDown(dm.data(), di.maxHit, 4ull * R);
    long offBits = 0; long offT = 0, offB = 0, samples = 0; for (u32 w = 0; w < nw; ++w) { const float* a = &dt[w].posN; const float* e = &tally[w].posN; bool same = true, bits = std::memcmp(&dt[w], &tally[w], sizeof(TallyS)) == 0; for (std::size_t k = 0; k < sizeof(TallyS) / 4; ++k) same &= std::fabs(a[k] - e[k]) <= 1e-6f * std::fabs(e[k]) + 1e-30f; offT += !same; offBits += !bits; } for (u32 r = 0; r < R; ++r) { offB += dg[r] != gross[r] || dm[r] != maxHit[r]; samples += ringN[r]; }
    std::printf("worlds %u, bodies %ld, samples a living body %.1f after the prune; card against host: tallies unlike %ld past 1e-6 relative (%ld not bit-alike: the card's square root), burst reads unlike %ld\n", nw, static_cast<long>(std::count(S.alive.begin(), S.alive.end(), 1)), static_cast<double>(samples) / static_cast<double>(std::count(S.alive.begin(), S.alive.end(), 1)), offT, offBits, offB);
    // timing: host one thread, then the card (the passes again over the state they left: the same work)
    double ht = 1e30, hb = 1e30; for (int r = 0; r < 5; ++r) { double t0 = CpuNs(); for (u32 w = 0; w < nw; ++w) Tally(h, static_cast<int>(w)); ht = std::min(ht, (CpuNs() - t0) / nw); t0 = CpuNs(); for (u32 x = 0; x < R; ++x) Bursts(h, static_cast<int>(x), 4.0, 8.0, 0.5); hb = std::min(hb, (CpuNs() - t0) / nw); }
    double ct = 1e30, cb = 1e30; for (int r = 0; r < 7; ++r) { if (!g.Ok()) return 85; Launches x, y; if (!RunTally(dIn, nw, p1, x) || !RunBursts(dIn, R, p2, y)) return 1; ct = std::min(ct, x.ms * 1e6 / nw); cb = std::min(cb, y.ms * 1e6 / nw); }
    std::printf("tally: host %.0f ns a world-tick one thread, card %.1f ns; bursts (every pump, so a fourth of the ticks): host %.0f ns a world-pump, card %.1f ns\n", ht, ct, hb, cb);
    g.Say("left"); return 0;
}
