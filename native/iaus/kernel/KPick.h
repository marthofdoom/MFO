#pragma once
// native/iaus/kernel/KPick.h -- Decide's pick and tie rule in the KERNEL SUBSET (GPU slice G3, Docs/research/2026-12/gpu-sim-plan.md 4 and 8).
// MOVED, NOT REWRITTEN from iaus/Decide.cpp (same operations, same order): the rapport roll (Unit), the section 5.1 pick (SharpPick), the
// rank order and its tie rule (TieKeyLess, RankBefore, ClusterEnd, ClusterBefore) and the pick's pool (PoolEnd). Decide keeps its containers
// and calls these through std::sort / its own loops; a GPU lane calls them over its slot arrays. A parallel argmax must reproduce the tie by
// index through these, never by which lane finished first (plan trap 3).
// TO CHANGE the tie order: ClusterBefore (the in-cluster order, design 4.8) or TieKeyLess (the last resort key); both readers (Decide's two
// sorts, TopRanked's far rows) call them.
#include "iaus/kernel/KTypes.h"

#include <algorithm>   // std::min / std::max: constexpr, so host and device

namespace MFO::Iaus::Kernel {

    // splitmix64 of (seed, epoch): a pure function, so a decision re-rolled on the next tick (the pick was transparent, nothing fired, the
    // epoch did not advance) lands on the SAME pick -- no dither. [0, 1) from 24 bits.
    MFO_HD inline float Unit(std::uint64_t seed, std::uint32_t epoch) {
        std::uint64_t z = seed ^ (static_cast<std::uint64_t>(epoch) * 0x9E3779B97F4A7C15ull) ^ 0xD1B54A32D192ED03ull;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        return static_cast<float>(z >> 40) / 16777216.0f;   // 24 bits -> [0,1)
    }

    // The section 5.1 pick over scores sorted best first: the pool is the first sh.k within sh.floor of the best, a softmax at sh.tau over at
    // most 16 of them, rolled with a_u in [0, 1). Returns the index into a_s (0 = the best; also with an empty list).
    MFO_HD inline int SharpPick(Kern::KSpan<const float> s, const Sharpness& sh, float u) {
        if (s.empty()) return 0;
        const float best = s[0];
        const int k = (std::max)(1, sh.k);
        int pool = 0;
        for (int i = 0; i < s.size() && pool < k; ++i) {
            if (s[i] >= sh.floor * best - 1e-6f) pool = i + 1;
            else break;
        }
        if (pool <= 1 || !(sh.tau > 0.0f)) return 0;
        float w[16] = {};
        pool = (std::min)(pool, 16);
        float sum = 0.0f;
        for (int i = 0; i < pool; ++i) { w[i] = K::Exp((s[i] - best) / sh.tau); sum += w[i]; }
        float acc = 0.0f;
        const float target = u * sum;
        for (int i = 0; i < pool; ++i) {
            acc += w[i];
            if (target < acc) return i;
        }
        return pool - 1;
    }

    // The last resort of every tie: the lower (family, posture, form, target), compared in that order.
    MFO_HD inline bool TieKeyLess(const CandidateCore& a, const CandidateCore& b) {
        const int fa = static_cast<int>(a.family), fb = static_cast<int>(b.family);
        if (fa != fb) return fa < fb;
        const int pa = static_cast<int>(a.f.posture), pb = static_cast<int>(b.f.posture);
        if (pa != pb) return pa < pb;
        if (a.form != b.form) return a.form < b.form;
        return a.target < b.target;
    }

    // The rank order (design 4.8, first pass): the higher score, then the lower key.
    MFO_HD inline bool RankBefore(float sa, const CandidateCore& ca, float sb, const CandidateCore& cb) {
        if (sa != sb) return sa > sb;
        return TieKeyLess(ca, cb);
    }

    // The tie cluster that starts at a_i: every row after it within tieEps of its head. Returns one past its last row.
    MFO_HD inline int ClusterEnd(Kern::KSpan<const Scored> r, int i, float tieEps) {
        int j = i + 1;
        while (j < r.size() && r[i].score - r[j].score < tieEps) ++j;
        return j;
    }

    // Inside a tie cluster (design 4.8): a light goes under the rest while a heal or a ward is on the board (S4: the light cap can reach 0),
    // then the running decision, then the current target, then the higher effect per second of cast (Facts::effectRate; 0 when unmeasured,
    // which sorts last and changes nothing between two unmeasured), then the lower magicka cost per CAST (a concentration cost is per second:
    // counted over its channel, Tuning::concChannelSec), then the key. (11-17b, field Jesper: every spell of a family tied and the CHEAPEST
    // won, which is a concentration stream's per-second cost, so the weakest spell was cast.)
    MFO_HD inline bool ClusterBefore(const CandidateCore& ca, bool ra, const CandidateCore& cb, bool rb, bool healOrWard, float concChannelSec) {
        if (healOrWard && ca.f.lightBuff != cb.f.lightBuff) return cb.f.lightBuff;   // S4: the cap above can reach 0
        if (ra != rb) return ra;
        if (ca.f.currentTarget != cb.f.currentTarget) return ca.f.currentTarget;
        if (ca.f.effectRate != cb.f.effectRate) return ca.f.effectRate > cb.f.effectRate;
        const float costA = ca.f.cost * (ca.f.concentration ? (std::max)(0.0f, concChannelSec) : 1.0f);
        const float costB = cb.f.cost * (cb.f.concentration ? (std::max)(0.0f, concChannelSec) : 1.0f);
        if (costA != costB) return costA < costB;
        return TieKeyLess(ca, cb);
    }

    // The pick's pool over the ranked rows (best first, NOT empty): rows within sh.floor of the best, at most max(1, sh.k) places; a row for
    // which a_yields(i) is true (S4: a light that is not this tick's) takes no place and is not counted in. Returns one past the pool's last row.
    template <class Yields>
    MFO_HD inline int PoolEnd(Kern::KSpan<const Scored> r, const Sharpness& sh, Yields a_yields) {
        const float best = r[0].score;
        int pool = 0, places = 0;
        for (int i = 0; i < r.size() && places < (std::max)(1, sh.k); ++i) {
            if (!(r[i].score >= sh.floor * best - 1e-6f)) break;
            if (a_yields(i)) continue;   // S4: it takes no place of the pool
            pool = i + 1;
            ++places;
        }
        return pool;
    }

}
