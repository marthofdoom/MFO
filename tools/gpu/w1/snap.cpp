// tools/gpu/w1/snap.cpp -- the dense snapshot: host and card against the boards Prep.h read, then snapshot + decision on the card against the host's picks.
// snap <boards.bin> [--plant]
#include "gpu/w0/Sensors.h"
#include "gpu/w1/SnapDev.h"
#include "gpu/w1/SnapWorld.h"
#include <cstring>
using namespace W1;
int main(int argc, char** argv) {
    Boards B; if (argc < 2 || !B.Load(argv[1])) return 2; const bool plant = argc > 2 && !std::strcmp(argv[2], "--plant"); Dense D; D.Build(B); SnapWorld S; S.Build(D); const u32 nb = static_cast<u32>(D.boards.size());
    std::vector<BoardD> oB(nb); std::vector<ActorD> oA(static_cast<std::size_t>(nb) * kSlots); std::vector<u32> oM(std::max(1, S.nMask)); SnapIn in = S.In(oB.data(), oA.data(), oM.data()); HostP hp; SnapW sw;
    for (u32 d = 0; d < nb; ++d) Snap(hp, in, d, sw); double wd = 0; long bad = SnapWorld::Compare(D, oB.data(), oA.data(), oM.data(), S.ctl, nb, nullptr, wd, 6);
    std::printf("host dense snapshot: boards unlike Prep's %ld of %u (worst dist %.1e); summons with no free slot %ld\n", bad, nb, wd, S.fixedLost);
    double best = 1e30; for (int r = 0; r < 7; ++r) { const double t0 = CpuNs(); for (u32 d = 0; d < nb; ++d) Snap(hp, in, d, sw); best = std::min(best, (CpuNs() - t0) / nb); } std::printf("host dense snapshot, one thread: %.0f ns a decision\n", best);
    // the decision on the snapshot's rows (host): its picks against the decision on Prep's
    std::vector<Out> want(nb), got(nb); auto w = std::make_unique<Work>(); { Decider<HostP> dd(hp, D.T, 0, *w); (void)dd; } for (u32 i = 0; i < nb; ++i) { Decider<HostP> d(hp, D.T, i, *w); d.Run(want[i]); }
    // the card
    if (plant) for (auto& v : S.sight2) v = (v & 0x55555555u) | ((v & 0xAAAAAAAAu) ? 0u : 0u);   // the planted defect: "partly" sight (2) reads as nothing in the card's copy
    const auto up = [](const auto& v) { return Up(v.data(), v.size()); };
    const std::size_t R = S.x.size(); SnapIn di{}; di.W = { up(S.x), up(S.y), up(S.z), up(S.hp), up(S.hpMax), up(S.level), up(S.dps), up(S.armor), up(S.loss), up(S.maxHit), up(S.light), up(S.res), up(S.radius), up(S.height), up(S.bits), up(S.id), up(S.tgt), up(S.role), up(S.alive), up(S.own), up(S.sight2), static_cast<i32>(R) };
    di.ctl = up(S.ctl); di.head = up(S.head); di.occl = up(S.occl); di.will = up(S.will); di.rows = up(S.rows); di.outB = static_cast<BoardD*>(CardAlloc(sizeof(BoardD) * nb)); di.outA = static_cast<ActorD*>(CardAlloc(sizeof(ActorD) * oA.size())); di.outM = static_cast<u32*>(CardAlloc(4 * oM.size())); const SnapIn* dIn = Up(&di, 1);
    const std::size_t nr = D.form.size(); DTab T = D.T; T.r = { up(D.form), up(D.bits), up(D.base), up(D.reach), up(D.area), up(D.foeU), up(D.cost), up(D.dmg), up(D.heal), up(D.ctl), up(D.byCost) }; (void)nr;
    T.kits = up(D.kits); T.prof = up(D.prof); T.boards = di.outB; T.actors = di.outA; T.rowMask = di.outM; T.soft = up(D.soft); T.tune = Up(&D.tune, 1); const DTab* dt = Up(&T, 1); Out* dOut = static_cast<Out*>(CardAlloc(sizeof(Out) * nb));
    Guard g; u32 pS = 8192, pD = 8192; Launches warm; if (!g.Ok()) { std::printf("stopped by the guard\n"); return 85; } if (!RunSnap(dIn, nb, pS, warm)) return 1;
    CardDown(oB.data(), di.outB, sizeof(BoardD) * nb); CardDown(oA.data(), di.outA, sizeof(ActorD) * oA.size()); CardDown(oM.data(), di.outM, 4 * oM.size()); bad = SnapWorld::Compare(D, oB.data(), oA.data(), oM.data(), S.ctl, nb, nullptr, wd, 4);
    std::printf("card dense snapshot: boards unlike Prep's %ld of %u (worst dist %.1e)\n", bad, nb, wd);
    Launches sb, db; sb.ms = db.ms = 1e30; for (int r = 0; r < 7; ++r) { if (!g.Ok()) { std::printf("stopped by the guard\n"); return 85; } Launches a, c; if (!RunSnap(dIn, nb, pS, a) || !RunDecideAll(dt, nb, dOut, pD, c)) return 1; if (a.ms < sb.ms) sb = a; if (c.ms < db.ms) db = c; }
    CardDown(got.data(), dOut, sizeof(Out) * nb); long pick = 0, order = 0; for (u32 i = 0; i < nb; ++i) { if (got[i].verdict != want[i].verdict || got[i].id != want[i].id) ++pick; else order += std::memcmp(got[i].order, want[i].order, sizeof got[i].order) != 0; }
    std::printf("card: snapshot %.1f ns a decision (%d launches, longest %.2f ms), then the decision on its rows %.0f ns; picks unlike the host's %ld, tries unlike %ld (of %u)\n", sb.ms * 1e6 / nb, sb.n, sb.longest, db.ms * 1e6 / nb, pick, order, nb);
    g.Say("snap"); return 0;
}
