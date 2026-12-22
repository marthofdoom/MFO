#pragma once
// iaus_sim/DigestTest.h -- `--digest-test`: Digest.h covers everything that decides the future. The generator's scenarios (ModeGen.h), four classes, road off and strict.
//   1  a copy with an equal digest plays on to the same end, digest for digest at every step (the policy's pending option too)
//   2  A PLANTED DIFFERENCE IN EVERY LEAF the walker reaches (one bit) moves the digest, and a REPORT leaf moves only the report's number. Listed by group
//   3  what the digest leaves out decides nothing: another fight's tally and report fields, and the movement caches thrown away, end the fight the same
//   4  the walker's own rules: a stream not started, a map's order
#include "iaus_sim/OracleBench.h"
#include "iaus_sim/ModeGen.h"

#include <set>

namespace Sim {

    inline int RunDigestTest(const Data& D, const std::vector<SimClass>& classes, const std::vector<SimClass>& t1, int threads) {
        int n = 0, bad = 0; const auto row = [&](const std::string& what, bool ok) { ++n; if (!ok) ++bad; std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str()); };
        const Road road0 = g_road; const StrictCaps caps0 = g_moveCaps; g_moveCaps = StrictCaps{};
        const auto play = [](Fight& F, double until) { IausPolicy P; P.T = ActiveTuning(); while (!F.over && (until < 0 || F.now < until)) { if (F.now >= F.nextPump) { F.nextPump += TM::pump; P.Serve(F, F.rr); F.rr = (F.rr + 1) % static_cast<int>(F.ctl.size()); } F.StepWorld(); } };
        const auto build = [&](int k, const char* cls, int luck) { const GenScen s = GenDraw(GenOpts{}, k); const FightSpec fs = GenSpec(D, classes, cls, s, 1.2f, nullptr); Fight F = GenBuild(D, fs, s, t1); GenLuck(F, fs.seed, luck, 0xD16E57ULL); if (g_road != Road::Off) { F.move.s = std::make_unique<MoveState>(); F.move->claim.resize(F.ctl.size()); }
            F.split = true; F.splitSeed = Fight::Mix64(static_cast<std::uint64_t>(k * 100 + luck)); F.lean = k % 2 != 0; return F; };   // as OraclePolicy::Stream makes a rollout: a stream per actor and draw site (xs)
        // the report's fields of G become O's (the same field list Digest.h marks REPORT): valid values, another fight's
        const auto otherReport = [](Fight& G, const Fight& O) { const Tally k = G.t; G.t = O.t; G.t.downs = k.downs; G.t.partyDowns = k.partyDowns; G.t.allyDowns = k.allyDowns; G.t.selfDeaths = k.selfDeaths; G.t.allyDeaths = k.allyDeaths;
            G.posHist = O.posHist; G.posHistBodies = O.posHistBodies; G.posHistAt = O.posHistAt; G.posHistN = O.posHistN; G.posHistLast = O.posHistLast; std::memcpy(&G.decCrossAt, &O.decCrossAt, sizeof G.decCrossAt); G.decDowned = !G.decDowned; G.lastTauntBy0 = G.now - 1.0;
            for (Ctl& c : G.ctl) { c.lowSince = c.lowSince < 0 ? G.now - 1.0 : -1.0; c.lowHealed = !c.lowHealed; c.lowHadCand = !c.lowHadCand; c.pressureSince = c.pressureSince < 0 ? G.now - 1.0 : -1.0; c.buffUses.fill(7); c.foodUses.fill(7); c.runSafeAt = 3.0; c.runMeasured = !c.runMeasured; c.runFromOracle = !c.runFromOracle; }
            for (Body& x : G.b) x.dmgDealt += 11.0f; if (G.move) { G.move->trustLog.clear(); G.move->forceUsed += 3; } Digest::PlantV v; v.want = Digest::PlantV::kReport; Digest::WalkState(v, G); };   // ... and one bit of every report leaf there is
        const char* const cls[] = { "archer", "knight", "evoker", "warrior" };
        for (const Road r : { Road::Off, Road::Strict }) { g_road = r; const std::string on = r == Road::Off ? "road off: " : "strict road: ";
            long copies = 0, steps = 0, parted = 0, ends = 0, reports = 0, caches = 0, leaves = 0, blind = 0, leak = 0, noisy = 0; std::map<std::string, long> group; std::set<std::string> paths, blindAt; std::mutex mx;
            GenParallel(6 * std::size(cls), threads, [&](std::size_t job) { const int k = static_cast<int>(job / std::size(cls)); const std::size_t c = job % std::size(cls); const Fight A0 = build(k, cls[c], 1); Fight O = build(k, cls[c], 2); play(O, 9.0);
                for (const double at : { 0.0, 4.0, 11.0 }) { Fight A = A0; play(A, at); if (A.over) continue; long steps_ = 0, parted_ = 0;
                    { Fight X = A, Y = A; IausPolicy P; P.T = ActiveTuning(); while (!X.over && !Y.over) { for (Fight* F : { &X, &Y }) { if (F->now >= F->nextPump) { F->nextPump += TM::pump; P.Serve(*F, F->rr); F->rr = (F->rr + 1) % static_cast<int>(F->ctl.size()); } F->StepWorld(); } if (++steps_ % 5 == 0) parted_ += !Digest::Of(X).Same(Digest::Of(Y)); } std::scoped_lock lk(mx); ++copies; steps += steps_; parted += parted_; ends += X.over && Y.over && Utility(X) == Utility(Y); }
                    Fight Z = A; play(Z, -1); const Digest::Mark mz = Digest::Of(Z);
                    { Fight G = A; otherReport(G, O); const bool same = Digest::Of(G).Same(Digest::Of(A)); play(G, -1); std::scoped_lock lk(mx); reports += same && Digest::Of(G).Same(mz) && Utility(G) == Utility(Z); }
                    { Fight G = A; if (G.move) { auto& p = G.move->pic; p.still.clear(); p.exitMemo.reset(); p.exitFlood.reset(); } play(G, -1); std::scoped_lock lk(mx); caches += Digest::Of(G).Same(mz); }
                    if (at < 4.0 || (k + static_cast<int>(c)) % 3) continue;   // every leaf of 8 fights a road, at 4 and 11 s
                    Fight G = A; const Digest::Mark m0 = Digest::Of(G); Digest::PlantV cnt; cnt.want = -1; Digest::WalkState(cnt, G); Digest::WalkLuck(cnt, G);
                     long total = cnt.n; const long step = std::max(1L, total / 6000);
                    for (long i = 0; i < total; i += 1 + (i > 3000 ? step - 1 : 0)) { const auto plant = [&] { Digest::PlantV p; p.want = i; Digest::WalkState(p, G); Digest::WalkLuck(p, G); return p.hit; };
                        const std::string hit = plant(); const Digest::Mark m = Digest::Of(G); (void)plant(); std::scoped_lock lk(mx); ++leaves; paths.insert(hit); if (hit[0] == '~') { leak += !m.Same(m0); noisy += m.report == m0.report; } else { if (m.Same(m0)) { ++blind; blindAt.insert(hit); } ++group[hit.substr(0, hit.find('.', hit.rfind("ctl.", 0) == 0 || hit.rfind("move.", 0) == 0 || hit.rfind("b.", 0) == 0 ? hit.find('.') + 1 : 0))]; } }
                    std::scoped_lock lk(mx); if (!Digest::Of(G).Same(m0)) { ++blind; blindAt.insert("(the plant was not taken back)"); } } });
            for (const std::string& q : blindAt) std::printf("      blind: %s\n", q.c_str());
            row(on + std::to_string(copies) + " copies with an equal digest: the same digest every 5th of " + std::to_string(steps) + " steps and the same end", copies > 40 && !parted && ends == copies);
            row(on + "one bit planted in " + std::to_string(leaves) + " leaves of " + std::to_string(paths.size()) + " fields: every one moves the digest", leaves > 10000 && !blind);
            row(on + "a report field moves the report's number and nothing else", !leak && !noisy);
            row(on + "another fight's tally and report fields: the same digest, the same end", reports == copies);
            row(on + "the movement pass's caches thrown away: the same end", caches == copies);
            const auto has = [&](const char* what, std::initializer_list<const char*> g) { bool ok = true; std::string l; for (const char* q : g) { const auto it = group.find(q); ok = ok && it != group.end(); l += std::string(" ") + q + "=" + std::to_string(it == group.end() ? 0 : it->second); } row(on + "planted, " + what + ":" + l, ok); };
            has("the random state", { "R", "V", "split", "splitSeed", "xs", "avSeed" }); has("the minds", { "ctl.mind", "ctl.commitUntil", "ctl.steer" }); has("the clock and the pump", { "now", "nextPump", "rr" }); has("the bodies' pending actions", { "b.act", "b.actEnd", "b.hitAt", "b.c" });
            if (r == Road::Strict) has("the claims and the movement pass", { "move.claim", "move.pic", "move.asks" });
            std::string gl; for (const auto& g : group) gl += (gl.empty() ? "" : " ") + g.first; std::printf("      groups: %s\n", gl.c_str()); }
        g_road = Road::Off;
        // pending things a scenario may not show at the moments above: planted by hand on a bare fight
        { Fight F = build(0, "archer", 1); const Digest::Mark m = Digest::Of(F); const auto moves = [&](const char* what, auto&& f) { Fight G = F; f(G); row(std::string("a bare fight moves its digest with ") + what, !Digest::Of(G).Same(m)); };
          moves("a shot in the air", [](Fight& G) { G.shots.emplace_back(); }); moves("a hazard", [](Fight& G) { G.hazards.emplace_back(); }); moves("a late group", [](Fight& G) { G.late.emplace_back(); }); moves("an area", [](Fight& G) { G.areas.emplace_back(); }); moves("a pillar", [](Fight& G) { G.occ.emplace_back(); }); moves("one draw of the engine's random state", [](Fight& G) { (void)G.R.g(); }); moves("one draw of the bodies' random state", [](Fight& G) { (void)G.V.g(); });
          row("a held option of the policy moves the digest, an empty one is 0", !Digest::Of(F, 5).Same(m) && Digest::Of(F, 0).Same(m));
          Fight G = F; G.xs.resize(G.xs.size() + 9, 0); row("a stream not started and one not in the list are the same, one draw is not", Digest::Of(G).Same(m) && [&] { G.xs.back() = 1; return !Digest::Of(G).Same(m); }());
          std::unordered_map<int, int> a, b; for (int i = 0; i < 50; ++i) a[i] = i * i; b.reserve(4096); for (int i = 49; i >= 0; --i) b[i] = i * i; Digest::HashV x, y; Digest::Walk(x, a); Digest::Walk(y, b); b[7] = 8; Digest::HashV z; Digest::Walk(z, b); row("a map's order does not count, its content does", x.s == y.s && !(x.s == z.s)); }
        g_road = road0; g_moveCaps = caps0; std::printf("DIGEST-TEST %d rows, failed %d\n", n, bad); return bad != 0; }

}
