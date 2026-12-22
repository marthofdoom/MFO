#pragma once
// tools/gpu/w1/SnapWorld.h -- the recorded boards laid out as worlds (HOST ONLY): board b = world b, its bodies in a turned order (so the stage must find them),
// the world's columns as the batch world keeps them, and what the stage must give back (the boards as Prep.h read them).
#include "gpu/w1/Prep.h"
#include "gpu/w1/Snap.h"
namespace W1 {
    struct SnapWorld {
        std::vector<float> x, y, z, hp, hpMax, level, dps, armor, loss, maxHit, light, res, radius, height, occl; std::vector<u32> bits, id, sight2; std::vector<i8> tgt; std::vector<u8> role, alive, own;
        std::vector<CtlS> ctl; std::vector<BoardD> head; std::vector<WillS> will; std::vector<RowS> rows; std::vector<std::array<int, kSlots>> perm; i32 nMask = 0; long fixedLost = 0;
        void Build(const Dense& D) {
            const u32 nb = static_cast<u32>(D.boards.size()), R = nb * kSlots; for (auto* v : { &x, &y, &z, &hp, &hpMax, &level, &dps, &armor, &loss, &maxHit, &light, &radius, &height, &occl }) v->assign(R, 0.0f); res.assign(6ull * R, 0.0f);
            bits.assign(R, 0); id.assign(R, 0); sight2.assign(R, 0); tgt.assign(R, -1); role.assign(R, 0); alive.assign(R, 0); own.assign(R, 0); perm.resize(nb);
            constexpr u32 rel = aOnMe | aOnPlayer | aOnAlly | (15u << 20);
            for (u32 b = 0; b < nb; ++b) { const BoardD& d = D.boards[b]; const int n = 1 + d.nAlly + d.nFoe; const ActorD* A = &D.actors[static_cast<std::size_t>(d.actor0)]; auto& pm = perm[b]; pm.fill(-1);
                // output slot i lives in body slot pm[i]: the party and the foes each keep their order (the stage orders by body slot, as the sim walks F.b), the foes'
                // block first on odd boards, himself somewhere among the allies
                { std::vector<int> party; for (int i = 1; i <= d.nAlly; ++i) party.push_back(i); party.insert(party.begin() + static_cast<long>(b % static_cast<u32>(d.nAlly + 1)), 0); std::vector<int> order;
                  if (b & 1u) for (int i = 1 + d.nAlly; i < n; ++i) order.push_back(i); order.insert(order.end(), party.begin(), party.end()); if (!(b & 1u)) for (int i = 1 + d.nAlly; i < n; ++i) order.push_back(i);
                  for (int k = 0; k < n; ++k) pm[order[static_cast<std::size_t>(k)]] = k; }
                for (int i = 0; i < n; ++i) { const u32 r = b * kSlots + static_cast<u32>(pm[i]); const ActorD& a = A[i]; x[r] = a.x; y[r] = a.y; z[r] = a.z; hp[r] = a.hp; hpMax[r] = a.hpMax; level[r] = a.level; dps[r] = a.dps; armor[r] = a.armor; loss[r] = a.loss; maxHit[r] = a.maxHit; light[r] = a.light; for (int e = 0; e < 6; ++e) res[e * static_cast<std::size_t>(R) + r] = a.res[e];
                    radius[r] = a.radius; height[r] = a.height; id[r] = a.id; bits[r] = a.bits & ~rel; own[r] = static_cast<u8>(a.bits >> 20 & 3u); alive[r] = 1; role[r] = i > d.nAlly ? rFoe : (a.bits & aPlayer) ? rPlayer : rFollower; if (i == 0) role[r] = rFollower; tgt[r] = a.tgt >= 0 ? static_cast<i8>(pm[a.tgt]) : -1; occl[b * kSlots + static_cast<u32>(pm[i])] = a.occl;
                    sight2[b * kSlots + static_cast<u32>(pm[0])] |= (a.bits >> 20 & 3u) << (2 * pm[i]); }
                // a foe on a party member the snapshot does not list (a summon): that member is a body of the world
                for (int i = 1 + d.nAlly; i < n; ++i) if ((A[i].bits & aOnAlly) && A[i].tgt < 0) { const u32 r = b * kSlots + static_cast<u32>(pm[i]); int fr = n; while (fr < kSlots && alive[b * kSlots + static_cast<u32>(fr)]) ++fr; if (fr >= kSlots) { ++fixedLost; continue; } const u32 q = b * kSlots + static_cast<u32>(fr); alive[q] = 1; role[q] = rSummon; hpMax[q] = 1; tgt[r] = static_cast<i8>(fr); }
                // the player's target: the recorded playerTgt (an output slot) as his body's target
                for (int i = 1; i <= d.nAlly; ++i) if (A[i].bits & aPlayer) tgt[b * kSlots + static_cast<u32>(pm[i])] = d.playerTgt >= 0 ? static_cast<i8>(pm[d.playerTgt]) : -1;
                CtlS c{}; c.world = static_cast<i32>(b); c.slot = pm[0]; c.chaseCap = d.chaseCap; c.now = 100.0f; c.curTgt = d.curTgt >= 0 ? pm[d.curTgt] : -1; c.playerTgt = -1; c.soft0 = d.soft0; c.nSoft = d.nSoft; const Kit& K = D.kits[static_cast<std::size_t>(d.kit)]; c.nRows = K.at[6]; c.mask0 = nMask; nMask += c.nRows; c.will0 = static_cast<i32>(will.size());
                for (int i = 0; i < c.nRows; ++i) { const u32 m = d.rowMask < 0 ? 0u : D.rowMask[static_cast<std::size_t>(d.rowMask + i)]; RowS q{}; for (int j = 0; j < 4; ++j) q.until[j] = (m >> (mActive + j) & 1u) ? 101.0f : 99.0f; q.until[4] = (m >> mSummon & 1u) ? 101.0f : 99.0f; q.fixed = m & (0xFu << mRoad | 0xFu << mStream); rows.push_back(q);
                    for (int f = 0; f < 8; ++f) if (m >> (mNo + f) & 1u) will.push_back({ i, pm[1 + d.nAlly + f] }); }
                c.nWill = static_cast<i32>(will.size()) - c.will0; ctl.push_back(c); BoardD h = d; h.nAlly = h.nFoe = -1; h.actor0 = h.curTgt = h.playerTgt = h.rowMask = -9; head.push_back(h); }
            if (rows.empty()) rows.push_back({});
        }
        SnapIn In(BoardD* oB, ActorD* oA, u32* oM) const {
            const i32 R = static_cast<i32>(x.size()); return { { x.data(), y.data(), z.data(), hp.data(), hpMax.data(), level.data(), dps.data(), armor.data(), loss.data(), maxHit.data(), light.data(), res.data(), radius.data(), height.data(), bits.data(), id.data(), tgt.data(), role.data(), alive.data(), own.data(), sight2.data(), R },
                     ctl.data(), head.data(), occl.data(), will.data(), rows.data(), oB, oA, oM }; }
        // the snapshot's rows against Prep's: every field but where they live; dist to 1e-5 relative (one sqrt against the sim's)
        static long Compare(const Dense& D, const BoardD* oB, const ActorD* oA, const u32* oM, const std::vector<CtlS>& ctl, u32 n, const u32* list, double& worstDist, int show) {
            long bad = 0; worstDist = 0;
            for (u32 j = 0; j < n; ++j) { const u32 b = list ? list[j] : j; const BoardD &g = oB[j], &w = D.boards[b]; BoardD g2 = g; g2.actor0 = w.actor0; g2.rowMask = w.rowMask; g2.soft0 = w.soft0; bool ok = std::memcmp(&g2, &w, sizeof w) == 0;
                for (int i = 0; ok && i < 1 + w.nAlly + w.nFoe; ++i) { ActorD a = oA[j * kSlots + static_cast<u32>(i)]; const ActorD& e = D.actors[static_cast<std::size_t>(w.actor0 + i)]; const double rd = e.dist > 0 ? std::fabs(a.dist - e.dist) / e.dist : std::fabs(a.dist); worstDist = std::max(worstDist, rd); if (rd < 1e-5) a.dist = e.dist; ok = std::memcmp(&a, &e, sizeof a) == 0; if (!ok && show-- > 0) std::printf("  actor: board %u slot %d bits %08x/%08x tgt %d/%d\n", b, i, a.bits, e.bits, a.tgt, e.tgt); }
                const int nr = D.kits[static_cast<std::size_t>(w.kit)].at[6]; for (int i = 0; ok && i < nr; ++i) ok = oM[ctl[b].mask0 + i] == (w.rowMask < 0 ? 0u : D.rowMask[static_cast<std::size_t>(w.rowMask + i)]);
                if (!ok) { ++bad; if (show-- > 0) std::printf("  board %u: nAlly %d/%d nFoe %d/%d cur %d/%d pl %d/%d\n", b, g.nAlly, w.nAlly, g.nFoe, w.nFoe, g.curTgt, w.curTgt, g.playerTgt, w.playerTgt); } }
            return bad; }
    };
}
