#pragma once
// tools/gpu/w1/Snap.h -- THE SNAPSHOT FOR THE CARD (GPU slice W1, step 2): what Policy.h MakeSnapshot gives the decision, as dense (decider x body) pairs over the
// world's columns. One text for card and host (policy P as in Dense.h). It writes the decision's own rows: BoardD, ActorD (self, allies, foes) and the row masks.
// WHAT the sim's snapshot copies and the dense one does NOT: the spell book (40 entries of 208 bytes with their vectors, copied every decision) is the kit, built
// once a fight (Prep.h); the combatants' vectors (resists, lights) are columns. What stays per decision: a row a living body, the sight of the pair (the sense stage's
// 2 bits a pair, never a ray here), the chase cap, the relations (whom a foe targets), and the per-row masks (active / summon until, the refused pairs).
// NOT HERE: the hide / step / back-off point picks (PreparePick: a movement query, step 3) and the estimates' fill (FillEstimate: columns of the world step).
#include "gpu/w1/Dense.h"
namespace W1 {
    inline constexpr int kSlots = 12;
    enum Role : u8 { rFoe = 0, rPlayer = 1, rFollower = 2, rSummon = 3 };   // a summon is of the party but no ally of the snapshot (the sim lists the player and followers)
    // the world's columns, row = world * 12 + slot. bits: ActorD bits without the relations (on me / on the player / on an ally) and without the sight
    struct WorldS { const float *x, *y, *z, *hp, *hpMax, *level, *dps, *armor, *loss, *maxHit, *light, *res, *radius, *height; const u32 *bits, *id; const i8* tgt; const u8 *role, *alive, *own; const u32* sight2; i32 rows; };   // own: the sight his own record carries (copied with it, as the sim's self.c is); res: [6 * rows]; sight2[row of the viewer]: 2 bits a slot
    struct CtlS { i32 world, slot, nRows, will0, nWill, soft0, nSoft, mask0; float chaseCap, now; i32 curTgt, playerTgt; };   // curTgt / playerTgt: BODY slots (-1); mask0: where its words go
    struct WillS { i32 row, slot; };   // a (spell row, foe body slot) WillWork refused
    struct RowS { float until[5]; u32 fixed; };   // until: active on member 0..3 (party order), [4] the live summon; fixed: the bits no time decides (ally road, stream)
    struct SnapIn { WorldS W; const CtlS* ctl; const BoardD* head; const float* occl; const WillS* will; const RowS* rows; BoardD* outB; ActorD* outA; u32* outM; };   // head: the follower's own facts as the world keeps them; occl: [decider * 12 + slot]

    struct SnapW { i32 pos[kSlots]; u8 cls[kSlots]; i32 nb, nAlly, nFoe, player; };   // cls: 0 out, 1 self, 2 ally, 3 foe
    template <class P> MFO_HD inline void Snap(P& p, const SnapIn& in, u32 d, SnapW& s) {
        const CtlS& c = in.ctl[d]; const WorldS& W = in.W; const int r0 = c.world * kSlots, me = r0 + c.slot;
        p.Each(kSlots, [&](int k) { const int r = r0 + k; u8 cl = 0;
            if (W.alive[r]) { if (k == c.slot) cl = 1; else if (W.role[r] == rPlayer || W.role[r] == rFollower) cl = 2; else if (W.role[r] == rSummon) cl = 0;
                else if (!(W.bits[r] & aDowned)) { const float dx = W.x[r] - W.x[me], dy = W.y[r] - W.y[me], dz = W.z[r] - W.z[me], dist = Root(dx * dx + dy * dy + dz * dz); cl = !(dist > c.chaseCap) || (W.bits[r] & (aWaived | aNoAppr)) ? 3 : 0; } }
            s.cls[k] = cl; });
        p.One([&] { int n = 1, a = 0, f = 0; s.player = -1; for (int k = 0; k < kSlots; ++k) if (s.cls[k] == 2) { s.pos[k] = n++; ++a; if (W.role[r0 + k] == rPlayer) s.player = k; } for (int k = 0; k < kSlots; ++k) { if (s.cls[k] == 3) { s.pos[k] = n++; ++f; } else if (s.cls[k] == 1) s.pos[k] = 0; else if (!s.cls[k]) s.pos[k] = -1; }
            s.nb = n; s.nAlly = a; s.nFoe = f;
            BoardD b = in.head[d]; b.nAlly = a; b.nFoe = f; b.actor0 = static_cast<i32>(d) * kSlots; b.curTgt = c.curTgt >= 0 ? s.pos[c.curTgt] : -1; const int pt = s.player >= 0 ? W.tgt[r0 + s.player] : -1; b.playerTgt = pt >= 0 && W.alive[r0 + pt] ? s.pos[pt] : -1;
            b.rowMask = c.nRows ? c.mask0 : -1; b.soft0 = c.soft0; b.nSoft = c.nSoft; in.outB[d] = b; });
        const u32 sv = W.sight2[me];
        p.Each(kSlots, [&](int k) { const u8 cl = s.cls[k]; if (!cl) return; const int r = r0 + k; ActorD& a = in.outA[d * kSlots + static_cast<u32>(s.pos[k])];
            a.x = W.x[r]; a.y = W.y[r]; a.z = W.z[r]; const float dx = a.x - W.x[me], dy = a.y - W.y[me], dz = a.z - W.z[me]; a.dist = cl == 1 ? 0.0f : Root(dx * dx + dy * dy + dz * dz);
            a.hp = W.hp[r]; a.hpMax = W.hpMax[r]; a.level = W.level[r]; a.dps = W.dps[r]; a.armor = W.armor[r]; a.loss = W.loss[r]; a.maxHit = W.maxHit[r]; a.light = W.light[r]; for (int e = 0; e < 6; ++e) a.res[e] = W.res[e * W.rows + r];
            a.occl = a.occlE = in.occl[d * kSlots + static_cast<u32>(k)]; a.radius = W.radius[r]; a.height = W.height[r]; a.id = W.id[r];
            const u32 sg = cl == 1 ? W.own[r] : (sv >> (2 * k)) & 3u; u32 bits = W.bits[r] | sg << 20 | sg << 22; a.tgt = -1;
            if (cl == 3) { const int t = W.tgt[r]; if (t >= 0 && W.alive[r0 + t] && W.role[r0 + t] != rFoe) { a.tgt = s.pos[t]; bits |= t == c.slot ? aOnMe : W.role[r0 + t] == rPlayer ? aOnPlayer : aOnAlly; } }
            a.bits = bits; });
        // the row words: what time decides, then the refused pairs
        p.Each(c.nRows, [&](int i) { const RowS& q = in.rows[c.mask0 + i]; u32 m = q.fixed; for (int j = 0; j < 4; ++j) if (q.until[j] > c.now) m |= 1u << (mActive + j); if (q.until[4] > c.now) m |= 1u << mSummon; in.outM[c.mask0 + i] = m; });
        p.Each(c.nWill, [&](int i) { const WillS& q = in.will[c.will0 + i]; const int at = s.pos[q.slot]; if (at > s.nAlly) P::Or(&in.outM[c.mask0 + q.row], 1u << (mNo + at - 1 - s.nAlly)); });
    }
}
