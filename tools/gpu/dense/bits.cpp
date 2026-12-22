// tools/gpu/dense/bits.cpp -- THE TWO SCORES THAT ARE COMPARED EXACTLY: every light and every heal to walk for of the given boards (specs as check's), the reference's score == the dense one, to the bit
// (Dense.h LightX, FarX). The kernel orders both by an exact compare, so nothing less will do, and Compare.h has no edge form for them. Exit 3 = one is not equal. A board over the cap: its heals only.
#include "gpu/dense/Compare.h"
#include "gpu/dense/Gen.h"
#include <cstdio>
using namespace Dn;
int main(int c, char** v) { long nl = 0, bl = 0, nf = 0, bf = 0, shown = 0; std::vector<Work> w(1);
 for (int f = 1; f < c; ++f) { Boards B; Keep keep; if (!LoadAny(B, v[f], keep)) return 2;
  for (std::size_t i = 0; i < B.host.size(); ++i) { Answer a; B.Ask(i, a, 1); bool any = !a.far.empty(); for (auto& q : a.acts) any |= q.f.lightBuff; if (!any) continue; const BoardK& b = B.host[i]; std::vector<CoolRow> cool; CoolRows(b, a.acts, cool); Dense D; D.Begin(B); Stand st{}; if (D.Add(B, b, cool, &st)) continue; D.End(); HostP hp; Decider<HostP> d(hp, D.T, 0u, w[0]); d.Scores(); if (w[0].bad) continue;
   const auto ref = [&](const CandidateCore& q, float bh, float m) { return Kernel::Score(q, Kernel::RecentOf(b.mind), b.prof, B.t.tv, Kernel::SetOf(B.t.sets, q.family, q.scrollOf), b.in.rapportRank, bh, m, 0.0f, nullptr); };
   const auto say = [&](const char* t, const CandidateCore& q, float r, float s) { if (shown++ < 12) std::printf("%s %s %zu form %x to %x fam %d ref %.9g dense %.9g\n", t, v[f], i, q.form, q.target, (int)q.family, r, s); };
   for (auto& q : a.acts) if (q.f.lightBuff) { const Key k = Kernel::KeyOf(q); const bool run = b.mind.hasRunning && k == b.mind.running; const auto o = ref(q, a.bestHeal, run ? B.T.momentum : b.in.hasSpotAction && k == b.in.spotAction ? std::max(1.0f, B.T.spotActionMomentum) : 1.0f); if (a.overCap) break; float s = 0; for (int j = 0; j < w[0].n; ++j) if (d.LightId(w[0].id[j]) && D.KeyOfId(0, w[0].id[j] & kIdMask) == k) s = w[0].score[j]; ++nl; if (s != (o.vetoed ? 0.0f : o.score)) { ++bl; say("light", q, o.vetoed ? 0 : o.score, s); } }
   for (auto& q : a.far) { const auto o = ref(q, 0.0f, 1.0f); const bool sc = q.family == Family::Scroll; const auto& kt = D.kits[0]; int row = -1, m = -1; for (int r = 0; r < kt.at[gN]; ++r) if (D.form[r] == q.form && (r >= kt.at[gScOff]) == sc) row = r; for (int j = 1; j <= D.boards[0].nAlly; ++j) if (D.actors[j].id == q.target) m = j; if (row < 0 || m < 0) { say("far lost", q, 0, 0); ++bf; continue; } const float s = d.FarX(row, D.bits[row], m, sc); ++nf; if (s != (o.vetoed ? 0.0f : o.score)) { ++bf; say("far", q, o.vetoed ? 0 : o.score, s); } } } }
 std::printf("lights %ld, not equal %ld; heals to walk for %ld, not equal %ld\n", nl, bl, nf, bf); return bl || bf || !nl || !nf ? 3 : 0; }
