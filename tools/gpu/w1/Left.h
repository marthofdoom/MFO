#pragma once
// tools/gpu/w1/Left.h -- two parts of StepWorld that W0's slice left out, the largest by host share once lookups are counted as the slice's kind (step 4):
//   TALLY   the tallies that integrate over time and PlaystyleTally (World.h StepWorld end, PlaystyleTally): one lane a world, its bodies in a loop
//   BURSTS  SampleBursts (World.h): a body's lap of gross damage, the window prune, BurstReads (kernel/KEstimate.h BurstReadsSpan, the native text itself)
// One text for card and host. Their inputs here are the snapshot bench's worlds (SnapWorld.h) and, for the bursts, sample rings of a fixed size drawn by a
// stated rule (the recorded boards carry no rings): the cost is real, the inputs are a stand-in.
#include "gpu/w1/Snap.h"
#include "iaus/kernel/KEstimate.h"
namespace W1 {
    inline constexpr int kRing = 32;
    struct TallyS { float posN, playerDist, contactSec, tgtDist, tgtN, minTgt, near[3], pressureSec, minHp, upSec, hpSum, mpSum, spSum, resN; };   // a world's, as Fight::t
    struct BurstS { float hpAt[1]; };
    struct LeftIn { WorldS W; const CtlS* ctl; TallyS* tally; MFO::Iaus::Estimate::BurstSample* ring; i32* ringN; float* burstHp; float* gross; float* maxHit; const float* lapLost; double now; i32 worlds; };
    // TALLY: world w's follower 0 is ctl[w]
    MFO_HD inline void Tally(const LeftIn& in, int w) {
        const WorldS& W = in.W; const CtlS& c = in.ctl[w]; const int r0 = w * kSlots, me = r0 + c.slot; TallyS& t = in.tally[w]; constexpr float dt = 1.0f / 30.0f;
        int player = -1; for (int k = 0; k < kSlots; ++k) if (W.alive[r0 + k] && W.role[r0 + k] == rPlayer) player = r0 + k;
        const auto dist = [&](int a, int b) { const float x = W.x[a] - W.x[b], y = W.y[a] - W.y[b], z = W.z[a] - W.z[b]; return Root(x * x + y * y + z * z); };
        bool pressed = false, contact = false; float nd = 1e9f;
        for (int k = 0; k < kSlots; ++k) { const int r = r0 + k; if (!W.alive[r] || (W.bits[r] & aDowned) || W.role[r] != rFoe) continue; const float d = dist(r, me);
            if (player >= 0 && W.tgt[r] == player - r0 && dist(r, player) < 1500.0f) pressed = true; contact |= d < 260.0f; if (W.tgt[r] == c.slot) nd = Mn(nd, d); }
        t.posN += 1; if (player >= 0) t.playerDist += dist(me, player); if (contact) t.contactSec += dt; if (pressed) t.pressureSec += dt;
        if (c.curTgt >= 0) { const float td = dist(me, r0 + c.curTgt); t.tgtDist += td; t.tgtN += 1; t.minTgt = Mn(t.minTgt, td); }
        t.near[nd < 256.0f ? 0 : nd < 540.0f ? 1 : 2] += dt; if (player >= 0) t.minHp = Mn(t.minHp, W.hp[player] / Mx(1.0f, W.hpMax[player]));
        t.upSec += dt; t.hpSum += W.hp[me] / Mx(1.0f, W.hpMax[me]); t.mpSum += 1; t.spSum += 1; t.resN += 1;
    }
    // BURSTS: body row r (every pump)
    MFO_HD inline void Bursts(const LeftIn& in, int r, double gw, double mw, double bw) {
        if (!in.W.alive[r]) return; auto* s = in.ring + static_cast<std::size_t>(r) * kRing; int n = in.ringN[r];
        if (in.burstHp[r] >= 0.0f) { const float g = MFO::Iaus::Estimate::LapGross(in.lapLost[r], 1u, 0.0f); if (g == g && g < 3.0e38f && g > 0.0f) { if (n == kRing) { for (int i = 1; i < n; ++i) s[i - 1] = s[i]; --n; } s[n++] = { in.now, g }; } }
        in.burstHp[r] = in.W.hp[r]; if (!n) { in.gross[r] = in.maxHit[r] = 0.0f; in.ringN[r] = 0; return; }
        int m = 0; const double keep = gw > mw ? gw : mw; for (int i = 0; i < n; ++i) if (!(in.now - s[i].t > keep)) s[m++] = s[i]; in.ringN[r] = m;
        MFO::Iaus::Estimate::BurstReadsSpan(MFO::Kern::KSpan<const MFO::Iaus::Estimate::BurstSample>(s, m), in.now, gw, mw, bw, in.gross[r], in.maxHit[r]);
    }
}
