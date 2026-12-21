#pragma once
// tools/gpu/w1/Dense.h -- THE DECISION FOR THE CARD (GPU slice W1): Generate + score + pick in one pass over dense tables, one text for the card and the host.
// WHAT is computed is iaus/kernel's (KGenerate.h Casts / Swings / Drinks ..., KScore.h, KDecide.h, KPick.h); HOW is new:
//   * what stands for a whole fight is a table built once: a KIT = the follower's castable book as columns, with every weight that does not change (family, role,
//     school, perks) multiplied into one `base`, the curves of his profile resolved a consideration (Term), a binary consideration as two numbers
//   * a cast's score is split: the SPELL's part (cost against the pool, variety) once a row, the FOE's part (level, sight, whose target he is, resists, who
//     stands in the line of fire) once a foe, and only range, damage and area a pair
//   * a foe whose line is blocked, or who cannot be seen, takes all its pairs out at once
//   * no candidate is ever written: a pair is a score and a 32-bit id, and only those that can still be among the first few are kept
//   * one BOARD is one WAVE: its rows lie across the 32 lanes, its working memory is 4 KB of shared memory, no array of a lane's own (that is the slow memory)
// The text is phases over a policy P: Each(n, f) = f(0..n-1) over the lanes, One(f) = one lane. The host's P is a plain loop.
// NOT COVERED (the recorded sim has none of them; such a board is refused, bad != 0): scrolls, food and buff potions, Tuning::spellWorth.live > 0, the roads
// give-ground / bash / regroup / decast, a bystander picture, foes with live effects. The posture layer and the move-only list are not here either (as in W0's P1).
#include "iaus/kernel/KCatalogue.h"
#include "iaus/kernel/KDecide.h"
#include "iaus/kernel/KDisengage.h"
#include "iaus/kernel/KReach.h"
#include "iaus/kernel/KReposition.h"
#include "iaus/kernel/KTuning.h"
#include "iaus/kernel/KWorth.h"
#include <bit>
#include <cmath>

namespace W1 {
    using namespace MFO::Iaus;
    using u32 = std::uint32_t; using u16 = std::uint16_t; using u8 = std::uint8_t; using i8 = std::int8_t; using i32 = std::int32_t; using F = Family; using C = Cons;
#if defined(W1_PORT)   // a test: the bit-exact double-precision pow and exp of KCore.h, as W0's P1 had them
    MFO_HD inline float Exp2(float x) { return ::K::Exp(x * 0.693147180559945f); }
    MFO_HD inline float Log2(float x) { return __builtin_amdgcn_logf(x); }
    MFO_HD inline float Root(float x) { return __builtin_amdgcn_sqrtf(x); }
#elif defined(__HIP_DEVICE_COMPILE__)
    MFO_HD inline float Exp2(float x) { return __builtin_amdgcn_exp2f(x); }
    MFO_HD inline float Log2(float x) { return __builtin_amdgcn_logf(x); }
    MFO_HD inline float Root(float x) { return __builtin_amdgcn_sqrtf(x); }
#elif defined(__HIPCC__)
    MFO_HD inline float Exp2(float x) { return __builtin_exp2f(x); }
    MFO_HD inline float Log2(float x) { return __builtin_log2f(x); }
    MFO_HD inline float Root(float x) { return __builtin_sqrtf(x); }
#else
    // the host's: a bit trick and a short polynomial, about 1e-7 relative (glibc's calls cost four times as much and stop the compiler from vectorising)
    inline float Exp2(float x) {
        x = x < -126.0f ? -126.0f : x; const float f = x + 12582912.0f; const i32 n = std::bit_cast<i32>(f) - 0x4B400000; const float r = x - static_cast<float>(n);   // r in [-0.5, 0.5]
        const float p = 1.0f + r * (0.693147180f + r * (0.240226507f + r * (0.0555041087f + r * (0.00961812911f + r * (0.00133335581f + r * 0.000154353139f))))); return std::bit_cast<float>(std::bit_cast<i32>(p) + (n << 23)); }
    inline float Log2(float x) {
        const i32 i = std::bit_cast<i32>(x) - 0x3F3504F3, e = i >> 23; const float m = std::bit_cast<float>((i & 0x7FFFFF) + 0x3F3504F3), t = (m - 1.0f) / (m + 1.0f), q = t * t;
        return static_cast<float>(e) + t * (2.88539008f + q * (0.961800545f + q * (0.576584342f + q * 0.434259751f))); }
    inline float Root(float x) { return std::sqrt(x); }
#endif
    MFO_HD inline float Mx(float a, float b) { return a > b ? a : b; }
    MFO_HD inline float Mn(float a, float b) { return a < b ? a : b; }
    MFO_HD inline int IMax(int a, int b) { return a > b ? a : b; }
    MFO_HD inline float C01(float x) { return Mn(Mx(x, 0.0f), 1.0f); }

    // ── the tables of a fight ──
    // a consideration of one family under one profile: its curve and its weight. e0 / e1 = the curve at 0 and 1, s0 / s1 = the same to the power of the weight
    struct Term { float a, b, floor, zA, zB, w; i32 kind; float e0, e1, s0, s1; i32 np; float px[6], py[6]; };
    struct ProfT { float fam[kFamilies]; float role[kRoleTags]; Term t[Kernel::kSetUses]; };   // fam = action weight x class weight
    consteval int At(F f, C c) { const Kernel::SetRange r = Kernel::kSetTable.rows[static_cast<int>(f)]; for (int i = 0; i < r.count; ++i) if (Kernel::kSetTable.uses[r.first + i].cons == c) return r.first + i; return -1; }

    enum RowBit : u32 { kConc = 1, kTouch = 2, kSelf = 4, kTwo = 8, kUndead = 16, kSilent = 32, kMeas = 64, kHostile = 128, kMeleeB = 256, kLight = 512, kRoad = 1024, kPoison = 2048 };   // bits 12-14: the element (0 none, 1..6 = av 40..45)
    // the castable rows of every kit, one column a field; within a kit by nature (at[n] .. at[n + 1])
    struct RowsV { const u32 *form, *bits; const float *base, *reach, *area, *foeU, *cost, *dmg, *heal, *ctl; const u16* byCost; };   // byCost: the kit's offense and control rows, cheapest first
    struct Kit { i32 row0, at[8]; i32 nCost; float bestDmg, bestHeal; i32 farRow; u32 anyLight, anyArea, anyUnmeas, pad; };   // at[k]: Offense 0, Control 1, Heal 2, Buff 3, Summon 4, Ward 5; at[6] = the end
    enum ActorBit : u32 { aPlayer = 1, aDowned = 2, aPar = 4, aFlee = 8, aBlocking = 16, aCaster = 32, aRanged = 64, aMagic = 128, aUndead = 256, aTaunted = 512, aTauntMe = 1024, aNoMelee = 2048, aWaived = 4096, aNoAppr = 8192,
                          aHealed = 1 << 14, aSwing = 1 << 15, aOnMe = 1 << 16, aOnPlayer = 1 << 17, aOnAlly = 1 << 18, aDark = 1 << 19 };   // bits 20-21 sight, 22-23 the engine's sight, 24-25 detects me, 26-27 the light rank
    struct ActorD { float x, y, z, dist, hp, hpMax, level, dps, armor, loss, maxHit, light, res[6], occl, occlE, radius, height; u32 bits, id; i32 tgt; u32 pad[3]; };   // res: av 40..45, [4] = the primary magic resist. tgt: the slot he targets, -1 none of the party. 112 bytes
    enum BoardBit : u32 { bSneak = 1, bHide = 2, bHandL = 4, bHandR = 8, bStep = 16, bBackOff = 32, bConceal = 64, bBlockRoad = 128, bMeleeOnly = 256, bTauntOk = 512, bGuard = 1024, bFlee = 2048, bPower = 4096, bDiseng = 8192, bBlock = 1 << 14, bSneakCls = 1 << 15,
                          bCasterLine = 1 << 16, bOnClass = 1 << 17, bMastered = 1 << 18, bDamage = 1 << 19, bPressed = 1 << 20, bMortal = 1 << 21, bTouchSpent = 1 << 22, bNoSpells = 1 << 23, bResolved = 1 << 24, bRunning = 1 << 25, bRefuse = 1u << 31 };   // bits 26-28: drawn
    struct BoardD {
        u32 bits; i32 kit, prof, actor0; i32 nAlly, nFoe, rank, rowMask;   // rowMask: this board's dynamic row words (a kit's length), -1 = all zero
        float mp, mpMax, sp, spMax, meleeReach, weaponEdge, comboEdge, chaseCap; float combatSec, sinceFired, window, tauntReach, drinkLine, gold, leftShare, pad0;
        i32 potion[3]; float potionValue[3]; i32 curTgt, playerTgt; u32 recent[4]; u32 runId, epoch; std::uint64_t seed; i32 soft0, nSoft; u32 hardPower, hardTaunt, hardOther; i32 eq0, eq1, chosen; u32 pad1[2];   // hardOther: bit 0 block, 1 disengage, 2 back off, 3 step
    };
    struct SoftRow { i32 row; i32 slot; float since; };   // a cast fired lately on somebody
    enum MaskBit : u32 { mNo = 0, mActive = 8, mRoad = 12, mStream = 16, mSummon = 20 };   // the dynamic row word: 8 bits of foes WillWork refused, 4 bits of members a field, the live summon
    struct Tune {   // every scalar the decision reads
        WorthTable worth; Sharpness sharp[5]; float focus[5]; float emHigh, emLow, castSec, chanSec, redraw, unmeas, waivedX, occlHold, softSec, bowRange, offBase, offLift, offCap, noHealRetreat, noHealDrink, hitsDiv, blockBase, dySelf, dyAlly, dyHits, kite, momentum, preempt, floor, tieEps, strictAt; i32 strict, maxTries;
    };
    struct DTab { RowsV r; const Kit* kits; const ProfT* prof; const BoardD* boards; const ActorD* actors; const u32* rowMask; const SoftRow* soft; const Tune* tune; };
    struct Out { u32 verdict; u32 id; float score; u32 bad; u32 n; u32 order[6]; };   // id: family << 24 | slot << 16 | the kit's row (0xFFFFFFFF none); order: the tries, the pick first

    // ── the working memory of one board ──
    #ifndef W1_LIST
#define W1_LIST 256
#endif
    inline constexpr int kList = W1_LIST, kShort = 40;
    struct TgtW { float dist, hp, hpPct, thrO, thrC, losO, losC, onPl, plT, cur, bCast, bCastC, focus, fMag, fPoi, minAlly; float fe[7], re[7]; u32 bits; i32 slot; float best, bestRaw; };   // s-values: < 0 = the consideration is off
    struct MemW { float need, urg, claim, los, boost, focus, dist, missing, inMelee, light, lRank, best; u32 bits, hold, fast; i32 tier; };
    struct Work {
        TgtW t[5]; MemW m[4]; float d[5][8]; float score[kList]; u32 id[kList];
        float rel[8]; i32 top[8];
        i32 n, nTop, bad, lights; float cut, bestHeal, bestOff, under;
        float selfHp, selfTtl, threatTtl, threatOnMe, playerTtl, pressure, emergency, castsWanted, sClassB, sClassC, minAllySelf, handLost, nearHas; u32 closeRef, hold, strike, quiet, anyReach, party;
        // the short list
        i32 ns; float rs[kShort], eff[kShort], cost[kShort], key[kShort]; u32 rid[kShort], form[kShort], tid[kShort], fl[kShort]; i32 pos[kShort], ord[kShort], cl[kShort];
        float top6[6];
    };

    // ── curves ──
    template <class T> MFO_HD inline float E(const T& c, float x) {   // KScore.h Eval
        if (!(x <= c.zA) || !(x >= c.zB)) return 0.0f;
        float y = 0.0f;
        switch (c.kind) {
        case 0: y = c.a * x + c.b; break;
        case 1: { const float u = C01(x); y = u > 0.0f ? Exp2(c.a * Log2(u)) : (c.a == 0.0f ? 1.0f : 0.0f); break; }
        case 2: y = 1.0f / (1.0f + Exp2(-c.a * 1.44269504f * (x - c.b))); break;
        case 3: { const float u = C01(x); y = 1.0f - (u > 0.0f ? Exp2(c.a * Log2(u)) : (c.a == 0.0f ? 1.0f : 0.0f)); break; }
        case 4: y = x >= 0.5f ? c.b : c.a; break;
        case 5: { const int last = c.np - 1; if (last < 0) break; if (x <= c.px[0]) { y = c.py[0]; break; } if (x >= c.px[last]) { y = c.py[last]; break; }
            int i = 1; while (i < last && x > c.px[i]) ++i; const float x0 = c.px[i - 1], sp = c.px[i] - x0, y0 = c.py[i - 1]; y = y0 + (sp > 0.0f ? (x - x0) / sp : 1.0f) * (c.py[i] - y0); break; }
        }
        return Mx(y, c.floor);
    }
    MFO_HD inline float PowW(float y, float w) { y = Mn(y, 1.0f); return !(y > 0.0f) ? 0.0f : w == 1.0f ? y : Exp2(w * Log2(y)); }
    MFO_HD inline float S(const Term& c, float x) { return PowW(E(c, x), c.w); }   // a shape consideration's s, 0 = veto
    MFO_HD inline float Sb(const Term& c, bool v) { return v ? c.s1 : c.s0; }
    MFO_HD inline float Eb(const Term& c, bool v) { return v ? c.e1 : c.e0; }
    // section 4.2 over the considerations that are on (s >= 0): the count first, then the product
    template <class... A> MFO_HD inline float Prod(A... s) { const float n = (... + (s >= 0.0f ? 1.0f : 0.0f)), mod = n > 0.0f ? 1.0f - 1.0f / n : 0.0f; return (... * (s >= 0.0f ? s * (1.0f + mod * (1.0f - s)) : 1.0f)); }

    MFO_HD inline float Dist(const ActorD& a, const ActorD& b) { const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z; return Root(x * x + y * y + z * z); }
    MFO_HD inline float DpsOn(const ActorD& f, const ActorD& a) { return f.dps * ((f.bits & aMagic) ? 1.0f : 1.0f - C01(a.armor)); }
    MFO_HD inline u32 Sight3(const ActorD& a, bool own) { return (a.bits >> (own ? 20 : 22)) & 3u; }
    MFO_HD inline bool Close(const ActorD& f) { return !(f.bits & (aRanged | aCaster | aMagic)); }
    MFO_HD inline float LineDist(const ActorD& p, const ActorD& a, const ActorD& b) {   // Estimate::SegmentDist
        const float bx = b.x - a.x, by = b.y - a.y, bz = b.z - a.z, px = p.x - a.x, py = p.y - a.y, pz = p.z - a.z, l2 = bx * bx + by * by + bz * bz; if (l2 <= 1.0f) return Root(px * px + py * py + pz * pz);
        const float t = (px * bx + py * by + pz * bz) / l2; if (!(t >= 0.0f && t <= 1.0f)) return 1.0e30f; const float x = px - bx * t, y = py - by * t, z = pz - bz * t; return Root(x * x + y * y + z * z); }
    MFO_HD inline u32 Id(F f, int slot, int row) { return static_cast<u32>(f) << 24 | static_cast<u32>(slot) << 16 | static_cast<u32>(row); }
    MFO_HD inline float Ttl(float hp, float in) { return in > 0.0f ? hp / in : kInf; }

    template <class P> struct Decider {
        P& p; bool all = false; const DTab& T; const BoardD& B; const ActorD* A; const ProfT& R; const Kit& K; const Tune& U; Work& w; int row0;
        MFO_HD Decider(P& a_p, const DTab& t, u32 b, Work& a_w) : p(a_p), T(t), B(t.boards[b]), A(t.actors + B.actor0), R(t.prof[B.prof]), K(t.kits[B.kit]), U(*t.tune), w(a_w), row0(K.row0) {}
        [[nodiscard]] MFO_HD bool Is(u32 b) const { return (B.bits & b) != 0; }
        [[nodiscard]] MFO_HD PostureKind Drawn() const { return static_cast<PostureKind>(B.bits >> 26 & 7u); }
        [[nodiscard]] MFO_HD int Foe0() const { return 1 + B.nAlly; }
        template <F f, C c> [[nodiscard]] MFO_HD const Term& Tm() const { constexpr int i = At(f, c); static_assert(i >= 0); return R.t[i]; }
        MFO_HD void Push(float s, u32 id, bool light = false) {
            const bool run = id == B.runId; if (run) s *= U.momentum;   // the running decision is never cut: the window and its hold read its place
            if (!(light ? s > 0.0f : s >= (run ? U.floor : w.cut))) return;
            const int i = p.Take(&w.n); if (i >= kList) { w.bad = 1; return; } w.score[i] = s; w.id[i] = id; if (light) w.lights = 1;
        }
        // ClassFit (ruling Q34): < 0 = off
        [[nodiscard]] MFO_HD float ClassS(const Term& c, bool on, bool mast) const { if (on) return U.strict && !mast && w.emergency >= U.strictAt ? c.s0 : -1.0f; return !mast ? c.s0 : S(c, Mn(U.offCap, U.offBase + U.offLift * C01(w.emergency))); }
        [[nodiscard]] MFO_HD float Danger(float ranged, float nearHas) const { const float hp = C01(w.selfHp), byHp = hp <= 0.30f ? 1.0f - hp * hp * hp : 0.0f, byTtl = w.selfTtl < kInf ? C01(1.0f - w.selfTtl / 8.0f) : 0.0f; float kite = 0.0f;
            if (U.kite > 0.0f && ranged > 0.0f && nearHas < kInf && w.threatTtl < kInf) kite = C01(1.0f - nearHas / U.kite) * C01((20.0f - w.threatTtl) / 12.0f); return Mx(Mx(byHp, byTtl), kite); }

        // ── 1. what the whole board reads ──
        MFO_HD void Facts() {
            p.One([&] { w.n = 0; w.bad = (B.bits & bRefuse) ? 4 : 0; w.lights = 0; w.cut = U.floor; w.bestHeal = 0.0f; w.bestOff = -1.0f; w.under = kInf; for (int i = 0; i < 8; ++i) w.top[i] = -1; });
            const int f0 = Foe0(), nf = B.nFoe;
            p.Each(nf, [&](int i) { const ActorD& f = A[f0 + i]; float s = 1.0f - Mn(Mx(f.dist, 0.0f), 4096.0f) / 4096.0f; if (f0 + i == B.curTgt) s += 3.0f; if (f.bits & aOnPlayer) s += 2.5f; if (f0 + i == B.playerTgt) s += 2.0f; if (f.bits & aOnMe) s += 2.0f; if (f.bits & aOnAlly) s += 1.5f;
                w.rel[i] = s + 0.5f * (1.0f - C01(f.hp / f.hpMax)) - ((f.bits & aNoAppr) ? 100.0f : 0.0f); });   // past the chase cap: after every other foe
            p.Each(nf, [&](int i) { int k = 0; const float r = w.rel[i]; const u32 id = A[f0 + i].id; for (int j = 0; j < nf; ++j) if (j != i && (w.rel[j] > r || (w.rel[j] == r && A[f0 + j].id < id))) ++k; w.top[k] = f0 + i; });
            p.One([&] {
                const ActorD& me = A[0]; w.nTop = K::Min(nf, 5); w.selfHp = C01(me.hp / me.hpMax); const float strike = 2.0f * Mx(150.0f, B.meleeReach);
                float worst = w.selfHp, in = 0.0f, thr = 0.0f, minA = 1.0e9f, nearHas = kInf; u32 yes = 0, unk = 0;
                for (int i = 1; i <= B.nAlly; ++i) { worst = Mn(worst, C01(A[i].hp / A[i].hpMax)); minA = Mn(minA, Dist(A[i], me)); }
                w.minAllySelf = minA; w.party = static_cast<u32>(1 + B.nAlly); const float span = U.emHigh - U.emLow; w.emergency = span > 0.0f ? C01((U.emHigh - worst) / span) : (worst <= U.emLow ? 1.0f : 0.0f);
                for (int i = 0; i < nf; ++i) { const ActorD& f = A[f0 + i]; const u32 dt = f.bits >> 24 & 3u; yes |= dt == 1u; unk |= dt == 0u; if (!(f.bits & aOnMe) || (f.bits & (aPar | aFlee))) continue; const float d = DpsOn(f, me); thr += d; if (!(Close(f) && Dist(f, me) > strike)) in += d; if (!(f.bits & (aCaster | aRanged))) nearHas = Mn(nearHas, Mx(f.dist, 0.0f)); }
                w.nearHas = nearHas; w.selfTtl = Ttl(me.hp, Mx(in, me.loss)); w.threatTtl = Ttl(me.hp, thr); w.threatOnMe = Mx(in, me.loss);
                float share = 0.0f, hpSum = 0.0f; for (int k = 0; k < w.nTop; ++k) { const ActorD& f = A[w.top[k]]; share += FoePressureShare(f.level / me.level, U.worth); hpSum += Mx(f.hp, 0.0f); }
                w.pressure = Pressure(share, U.worth); w.castsWanted = -1.0f;
                if (K.bestDmg > 0.0f) w.castsWanted = hpSum / K.bestDmg; else if (K.bestHeal > 0.0f) { float miss = Mx(me.hpMax - me.hp, 0.0f); for (int i = 1; i <= B.nAlly; ++i) miss += Mx(A[i].hpMax - A[i].hp, 0.0f); w.castsWanted = miss / K.bestHeal; }
                const PostureKind dr = Drawn(); const bool blade = dr == PostureKind::Melee || dr == PostureKind::Silver;
                w.hold = nf && !yes && !unk && Is(bSneak) && Is(bHide) && (blade || dr == PostureKind::Bow); w.strike = 0; if (w.hold) for (int i = 0; i < nf; ++i) if (Strike(A[f0 + i])) { w.strike = 1; break; }
                w.quiet = w.hold && !w.strike; w.closeRef = 0;
                if (Is(bCasterLine) && DeathWinFloor(w.threatTtl, U.worth) > 0.0f) w.closeRef = FarOffense(strike);
                w.anyReach = 0; if (blade) for (int k = 0; k < w.nTop; ++k) { const ActorD& f = A[w.top[k]]; if (!(f.bits & aNoAppr) && !Unreach(f)) w.anyReach = 1; }
                w.sClassB = ClassS(Tm<F::Attack, C::ClassFit>(), true, false); w.sClassC = ClassS(Tm<F::CastOffense, C::ClassFit>(), Is(bOnClass), Is(bMastered));
                w.handLost = -1.0f; if (B.leftShare > 0.0f && w.nTop) { const ActorD& f = A[w.top[0]]; const float d = DpsOn(me, f), hp = Mx(f.hp, 0.0f); if (d > 0.0f && hp > 0.0f) w.handLost = C01(B.leftShare * d * (Mx(U.chanSec, 0.0f) + Mx(U.redraw, 0.0f)) / hp); }
            });
        }
        [[nodiscard]] MFO_HD bool Strike(const ActorD& f) const {   // Reposition::StrikeReady
            if ((f.bits >> 24 & 3u) != 2u) return false; const PostureKind dr = Drawn();
            if (dr == PostureKind::Bow) return Sight3(f, true) == 1u && f.dist <= Mx(B.chaseCap, 0.0f);
            return !(f.bits & aNoMelee) && f.dist <= Mx(0.0f, ReachBook::CentreReach(B.weaponEdge, B.comboEdge, ReachBook::Use::Blow, f.radius, B.meleeReach)); }
        [[nodiscard]] MFO_HD bool Unreach(const ActorD& f) const {   // MeleeUnreachableNow, a blade is drawn
            if (f.bits & aNoMelee) return true; const float dz = f.z - A[0].z, h = dz >= 0.0f ? (A[0].height > 0.0f ? A[0].height : 120.0f) : (f.height > 0.0f ? f.height : 120.0f);
            return K::Abs(dz) > h + ReachBook::CentreReach(B.weaponEdge, B.comboEdge, ReachBook::Use::Blow, 0.0f, B.meleeReach); }
        [[nodiscard]] MFO_HD bool CloseRow(u32 bits, float reach, float foeU, float strike) const { if (bits & kTouch) return true; const float r = (bits & kSelf) ? foeU : reach; return r > 0.0f && r < strike; }
        [[nodiscard]] MFO_HD bool HandOk(u32 bits) const { const bool l = Is(bHandL), r = Is(bHandR); return !((bits & kTwo) ? (l || r) : (l && r)); }
        // CanCastOffense, non-close only: his rows cheapest first, so the first that passes answers it
        [[nodiscard]] MFO_HD u32 FarOffense(float strike) const {
            if (Is(bFlee) || Is(bGuard)) return 0; bool any = false, undead = false; for (int k = 0; k < w.nTop; ++k) { const u32 fb = A[w.top[k]].bits; if (fb & aNoAppr) continue; any = true; undead |= (fb & aUndead) != 0; } if (!any) return 0;
            for (int i = 0; i < K.nCost; ++i) { const int r = row0 + T.r.byCost[row0 + i]; const float c = T.r.cost[r]; if (c > 0.0f && (!(B.mpMax > 0.0f) || c > B.mp)) return 0; const u32 b = T.r.bits[r];
                if (!HandOk(b) || (w.quiet && !(b & kSilent)) || ((b & kSelf) && !(T.r.area[r] > 0.0f)) || ((b & kUndead) && !undead) || CloseRow(b, T.r.reach[r], T.r.foeU[r], strike)) continue; return 1; }
            return 0; }

        // ── 2. one row a kept foe, one a party member ── `casts`: the parts only spells read
        MFO_HD void Targets(bool casts) {
            const int f0 = Foe0(), nf = B.nFoe; const float foc = U.focus[Kernel::RankRow(static_cast<u8>(B.rank))]; const bool area = casts && K.anyArea;
            p.Each(w.nTop, [&](int k) { const ActorD& f = A[w.top[k]]; TgtW& t = w.t[k]; const int slot = w.top[k]; t.slot = slot; t.bits = f.bits; t.dist = Mx(f.dist, 0.0f); t.hp = Mx(f.hp, 0.0f); t.hpPct = C01(f.hp / f.hpMax);
                t.focus = (f.bits & aOnPlayer) || slot == B.playerTgt ? foc : 1.0f; const float thr = Mn(Mx(f.level / A[0].level, 0.0f), 2.0f) * 0.5f; t.best = t.bestRaw = 0.0f; if (!casts) return;
                const u32 s = Sight3(f, true); const float lx = s == 1u ? 1.0f : s == 2u ? 0.5f : 0.0f; const bool ca = (f.bits & aCaster) != 0;
                t.losO = s ? S(Tm<F::CastOffense, C::Los>(), lx) : -1.0f; t.losC = s ? S(Tm<F::CastControl, C::Los>(), lx) : -1.0f;
                t.thrO = S(Tm<F::CastOffense, C::FoeThreat>(), thr); t.thrC = S(Tm<F::CastControl, C::FoeThreat>(), thr); t.onPl = Sb(Tm<F::CastOffense, C::FoeOnPlayer>(), f.bits & aOnPlayer);
                t.plT = Sb(Tm<F::CastOffense, C::PlayerTarget>(), slot == B.playerTgt); t.cur = Sb(Tm<F::CastOffense, C::CurrentTarget>(), slot == B.curTgt); t.bCast = Eb(Tm<F::CastOffense, C::BoostCaster>(), ca); t.bCastC = Eb(Tm<F::CastControl, C::BoostCaster>(), ca);
                t.fe[0] = 1.0f; t.re[0] = 0.0f; for (int e = 0; e < 6; ++e) { const float v = f.res[e]; t.re[e + 1] = v; t.fe[e + 1] = v >= 100.0f ? 0.0f : 1.0f - v / 100.0f; } t.fPoi = t.fe[1]; t.fMag = t.fe[5];
                float minA = 1.0e9f; bool line = false; for (int i = 1; i <= B.nAlly; ++i) { minA = Mn(minA, Dist(A[i], f)); line |= LineDist(A[i], A[0], f) <= Estimate::kFireLinePad; } t.minAlly = minA; if (line) t.bits |= 1u << 31;
                if (area) for (int i = 0; i < nf; ++i) w.d[k][i] = Dist(A[f0 + i], f); });
        }
        MFO_HD void Members() {
            const int f0 = Foe0(), nf = B.nFoe; const float foc = U.focus[Kernel::RankRow(static_cast<u8>(B.rank))], strike = 2.0f * Mx(150.0f, B.meleeReach);
            p.Each(static_cast<int>(w.party), [&](int i) { const ActorD& a = A[i]; MemW& m = w.m[i]; const bool self = i == 0; const float hp = C01(a.hp / a.hpMax); m.bits = a.bits; m.dist = a.dist; m.missing = Mx(a.hpMax - a.hp, 0.0f); m.best = 0.0f; m.fast = 0;
                float in = 0.0f, thr = 0.0f; bool hurt = false, melee = false;
                for (int j = 0; j < nf; ++j) { const ActorD& f = A[f0 + j]; const bool on = f.tgt == i, out = (f.bits & (aPar | aFlee)) != 0; const float d = Dist(f, a); melee |= d <= B.meleeReach; if (out) continue; const bool c = Close(f); if (c ? d <= strike : on) hurt = true; if (!on) continue; const float q = DpsOn(f, a); thr += q; if (!(c && d > strike)) in += q; }
                const float ttl = self ? w.selfTtl : Ttl(a.hp, Mx(in, a.loss)), hits = a.maxHit > 0.0f ? a.hp / a.maxHit : kInf;
                m.hold = hurt && DeathWinFloor(Ttl(a.hp, thr), U.worth) > 0.0f; m.need = hp < Prune::kHealFull ? S(Tm<F::CastHeal, C::HealNeed>(), hp) : -2.0f;   // -2 = not hurt: no heal
                float x = kInf; if (ttl < kInf) x = ttl / 10.0f; if (hits < kInf && U.hitsDiv > 0.0f) x = Mn(x, hits / U.hitsDiv); m.urg = x < kInf ? S(Tm<F::CastHeal, C::HealUrgency>(), C01(x)) : -1.0f;
                m.claim = (a.bits & aHealed) ? Tm<F::CastHeal, C::HealClaimed>().s1 : -1.0f; const u32 s = self ? 0u : Sight3(a, true); m.los = s ? S(Tm<F::CastHeal, C::Los>(), s == 1u ? 1.0f : s == 2u ? 0.5f : 0.0f) : -1.0f;
                const bool dying = ttl < 5.0f || hp < (self ? U.dySelf : U.dyAlly) || hits <= U.dyHits; m.focus = (a.bits & aPlayer) ? foc : 1.0f;
                m.boost = Eb(Tm<F::CastHeal, C::BoostDowned>(), a.bits & aDowned) * Eb(Tm<F::CastHeal, C::BoostFleeHeal>(), self && Is(bFlee)) * Eb(Tm<F::CastHeal, C::BoostRecipientDying>(), dying); m.inMelee = melee ? 1.0f : 0.0f;
                const float rk = static_cast<float>(a.bits >> 26 & 3u); m.light = a.light >= 0.0f ? S(Tm<F::CastBuff, C::LightNeed>(), a.light) : -1.0f; m.lRank = S(Tm<F::CastBuff, C::LightRank>(), rk); if (E(Tm<F::CastBuff, C::LightVeto>(), (a.bits & aDark) ? 1.0f : 0.0f) <= 0.0f) m.lRank = 0.0f;
                m.tier = (a.light >= 0.0f ? 0 : 2) + (rk == 0.0f ? 0 : 1); });
            p.One([&] { if (w.m[0].hold) for (u32 i = 1; i < w.party; ++i) w.m[i].hold = 1; });   // the healer himself exposed holds every heal but his own
        }

        // ── 3. everything but the casts ──
        MFO_HD void Swings() {
            if (Is(bFlee)) return; const PostureKind dr = Drawn(); const bool ranged = dr == PostureKind::Bow || dr == PostureKind::Staff, blade = dr == PostureKind::Melee || dr == PostureKind::Silver;
            if (Is(bGuard)) return;
            p.Each(w.nTop, [&](int k) { const TgtW& t = w.t[k]; const ActorD& f = A[t.slot]; if (blade && w.anyReach && Unreach(f)) return; if ((f.bits & aNoAppr) && !(dr == PostureKind::Bow && f.dist <= Mx(0.0f, U.bowRange))) return;
                const bool off = w.hold && (f.bits >> 24 & 3u) == 2u && !Strike(f), cur = t.slot == B.curTgt, onP = (f.bits & aOnPlayer) != 0; const float thr = Mn(Mx(f.level / A[0].level, 0.0f), 2.0f) * 0.5f, reach = ReachBook::CentreReach(B.weaponEdge, B.comboEdge, ReachBook::Use::Combo, f.radius, B.meleeReach);
                const auto los = [&](const Term& c, bool own, bool keep) { const u32 s = Sight3(f, own); if (!s) return -1.0f; const float oc = own ? f.occl : f.occlE; return S(c, s == 1u || (keep && s == 3u && cur && U.occlHold > 0.0f && oc > 0.0f && oc < U.occlHold) ? 1.0f : s == 2u ? 0.5f : 0.0f); };
                const float eng = onP ? 1.0f : (f.bits & aOnMe) ? 2.0f / 3.0f : (f.bits & aOnAlly) ? 1.0f / 3.0f : 0.0f; const bool strikeB = Is(bSneak) && (f.bits >> 24 & 3u) == 2u;
                if (!off && !(Is(bMeleeOnly) && (f.bits & aNoMelee))) {
                    constexpr F A_ = F::Attack; float chase = -1.0f, rng = -1.0f; const bool wv = (f.bits & (aWaived | aNoAppr)) != 0; const auto cap = [&](float x, float edge) { return wv ? Mn(x, edge) : x; };
                    if (!ranged) { const float cc = Mx(B.chaseCap, 0.0f), r = Mx(reach, 0.0f); if (cc > 0.0f) chase = S(Tm<A_, C::RangeChase>(), cap(t.dist / cc, 1.0f)); else if (r > 0.0f) chase = S(Tm<A_, C::RangeChase>(), cap(t.dist / (r * 20.0f), 1.0f)); }
                    else if (B.chaseCap > 0.0f) rng = S(Tm<A_, C::RangeSpell>(), cap(t.dist / B.chaseCap, U.waivedX));
                    const float s = Prod(chase, rng, los(Tm<A_, C::Los>(), ranged, true), S(Tm<A_, C::FoeThreat>(), thr), S(Tm<A_, C::FoeEngaged>(), eng), Sb(Tm<A_, C::PlayerTarget>(), t.slot == B.playerTgt), Sb(Tm<A_, C::CurrentTarget>(), cur), S(Tm<A_, C::FoeFinish>(), t.hpPct), w.sClassB);
                    Push(s * R.fam[0] * R.role[static_cast<int>(ranged ? RoleTag::Ranged : RoleTag::Melee)] * t.focus * Eb(Tm<A_, C::BoostCaster>(), f.bits & aCaster) * Eb(Tm<A_, C::BoostControlled>(), f.bits & aPar) * Eb(Tm<A_, C::BoostStrike>(), strikeB), Id(A_, t.slot, 0));
                }
                if (!off && Is(bPower) && blade && !(f.bits & aNoMelee) && !(B.hardPower >> (t.slot - Foe0()) & 1u)) {
                    constexpr F A_ = F::PowerAttack; const float r = B.comboEdge > 0.0f ? Mx(0.0f, reach * Reach::kGate) : Mx(0.0f, B.meleeReach);
                    const float s = Prod(r > 0.0f ? S(Tm<A_, C::RangeMelee>(), t.dist / r) : -1.0f, los(Tm<A_, C::Los>(), false, true), S(Tm<A_, C::FoeThreat>(), thr), S(Tm<A_, C::FoeEngaged>(), eng), Sb(Tm<A_, C::PlayerTarget>(), t.slot == B.playerTgt), Sb(Tm<A_, C::CurrentTarget>(), cur),
                                         S(Tm<A_, C::FoeFinish>(), t.hpPct), w.sClassB, Sb(Tm<A_, C::FoeBlocking>(), f.bits & aBlocking), S(Tm<A_, C::SelfStamina>(), C01(B.sp / B.spMax)), Sb(Tm<A_, C::FoeStronger>(), f.level > A[0].level));
                    Push(s * R.fam[1] * R.role[static_cast<int>(RoleTag::Melee)] * t.focus * Eb(Tm<A_, C::BoostCaster>(), f.bits & aCaster) * Eb(Tm<A_, C::BoostControlled>(), f.bits & aPar) * Eb(Tm<A_, C::BoostStrike>(), strikeB), Id(A_, t.slot, 0));
                }
                if (Is(bTauntOk) && (f.bits & (aOnAlly | aOnPlayer)) && !w.quiet && !(f.bits & aTaunted) && !(B.hardTaunt >> (t.slot - Foe0()) & 1u)) {
                    constexpr F A_ = F::Taunt; const float r = Mx(B.tauntReach, 0.0f), ttl = Ttl(A[0].hp, w.threatOnMe + ((f.bits & aOnMe) ? 0.0f : DpsOn(f, A[0]))); const bool fin = ttl < kInf;
                    const float s = Prod(r > 0.0f ? S(Tm<A_, C::RangeTaunt>(), t.dist / r) : -1.0f, los(Tm<A_, C::Los>(), false, false), Sb(Tm<A_, C::FoeOnAlly>(), f.bits & aOnAlly), Sb(Tm<A_, C::FoeOnPlayer>(), onP), fin ? -1.0f : S(Tm<A_, C::TauntSelfHp>(), w.selfHp), w.sClassB,
                                         fin ? S(Tm<A_, C::TauntSurvive>(), C01(ttl / 12.0f)) : -1.0f, S(Tm<A_, C::TauntChance>(), Mn(Mx(0.5f + 0.05f * (A[0].level - f.level), 0.1f), 0.9f)));
                    Push(s * R.fam[2] * R.role[0] * t.focus * Eb(Tm<A_, C::BoostPlayerDying>(), PlayerTtl() < 5.0f) * (Is(bMortal) && fin ? E(Tm<A_, C::MortalTaunt>(), C01(ttl / 12.0f)) : 1.0f), Id(A_, t.slot, 0));
                } });
        }
        [[nodiscard]] MFO_HD float PlayerTtl() const { for (int i = 1; i <= B.nAlly; ++i) if (A[i].bits & aPlayer) { const int f0 = Foe0(); const float strike = 2.0f * Mx(150.0f, B.meleeReach); float in = 0.0f;
            for (int j = 0; j < B.nFoe; ++j) { const ActorD& f = A[f0 + j]; if (f.tgt != i || (f.bits & (aPar | aFlee)) || (Close(f) && Dist(f, A[i]) > strike)) continue; in += DpsOn(f, A[i]); } return Ttl(A[i].hp, Mx(in, A[i].loss)); } return kInf; }
        // the single rows: hold, step, block, disengage, back off
        MFO_HD void Singles() {
            p.One([&] {
                const PostureKind dr = Drawn(); const bool ranged = dr == PostureKind::Bow || dr == PostureKind::Staff, blade = dr == PostureKind::Melee || dr == PostureKind::Silver; const int f0 = Foe0(), nf = B.nFoe; const float strike = 2.0f * Mx(150.0f, B.meleeReach), rl = R.role[0];
                if (w.hold && !w.strike) {
                    const float l = A[0].light; Push(Prod(w.sClassB, l >= 0.0f ? S(Tm<F::Sneak, C::SelfLight>(), l) : -1.0f) * R.fam[static_cast<int>(F::Sneak)] * rl, Id(F::Sneak, 0, 0));
                    if (Is(bStep) && !(B.hardOther & 8u)) { int best = -1; for (int i = 0; i < nf; ++i) { const ActorD& f = A[f0 + i]; if (f.bits & (aPar | aFlee)) continue; if (best < 0 || f.dist < A[best].dist) best = f0 + i; } if (best >= 0) Push(Prod(w.sClassB) * R.fam[static_cast<int>(F::Step)] * rl, Id(F::Step, best, 0)); }
                }
                if (!nf || Is(bFlee)) return;
                int swing = -1, line = -1; u32 taunted = 0, found = 0, counted = 0; bool threat = false; int press = 0;
                for (int i = 0; i < nf; ++i) { const ActorD& f = A[f0 + i]; if (f.bits & (aPar | aFlee)) continue; ++counted; found += (f.bits >> 24 & 3u) == 1u; if (!(f.bits & aOnMe)) continue; threat = true; if (f.dist <= strike) ++press;
                    if ((f.bits & aSwing) && f.dist <= strike && (swing < 0 || f.dist < A[swing].dist)) swing = f0 + i; if (f.bits & aTauntMe) { ++taunted; if (f.dist <= strike && (line < 0 || f.dist < A[line].dist)) line = f0 + i; } }
                if (Is(bConceal) && !(B.hardOther & 2u)) { const bool hide = Is(bSneakCls) && Is(bDiseng) && found, flee = !Is(bSneakCls) && Is(bDiseng) && w.selfHp <= Disengage::kFleeHealthLine && threat;
                    if (hide || flee) Push(S(Tm<F::Disengage, C::DisengageNeed>(), !hide ? Danger(ranged, w.nearHas) : static_cast<float>(found) / static_cast<float>(counted ? counted : 1u)) * R.fam[static_cast<int>(F::Disengage)] * rl, Id(F::Disengage, 0, 0)); }
                if (Is(bBackOff) && !Is(bGuard) && !(B.hardOther & 4u)) { float need = MageNeed(strike); if (Is(bPressed) && press >= 2) need = Mx(need, Mn(1.0f, 0.6f + 0.2f * static_cast<float>(press - 2))); if (need > 0.0f) Push(S(Tm<F::BackOff, C::BackOffNeed>(), C01(need)) * R.fam[static_cast<int>(F::BackOff)] * rl, Id(F::BackOff, 0, 0)); }
                if (w.selfHp < B.drinkLine && B.potion[0] > 0) taunted = 0; const bool guardLine = taunted >= kGuardLineFoes && line >= 0;
                if (Is(bBlockRoad) && Is(bBlock) && blade && (swing >= 0 || guardLine) && !(B.hardOther & 1u)) { const float x = taunted >= kGuardLineFoes ? 1.0f : swing < 0 ? 0.0f : U.blockBase + (1.0f - U.blockBase) * (w.selfTtl < kInf ? C01(1.0f - w.selfTtl / 8.0f) : 0.0f);
                    Push(S(Tm<F::Block, C::BlockNeed>(), x) * Eb(Tm<F::Block, C::BoostGuardLine>(), taunted >= kGuardLineFoes) * R.fam[static_cast<int>(F::Block)] * rl, Id(F::Block, swing >= 0 ? swing : line, 0)); }
            });
        }
        // MageBackOffNeed: the spells in his hands
        [[nodiscard]] MFO_HD float MageNeed(float strike) const {
            const PostureKind dr = Drawn(); if (!(dr == PostureKind::None || dr == PostureKind::Staff) || Is(bNoSpells)) return 0.0f;
            const auto range = [&](int r, float& des, float& mn) { const u32 b = T.r.bits[r]; mn = 0.0f; if (b & kTouch) { des = 0.8f * Mx(B.meleeReach, 0.0f); return; } if (b & kSelf) { des = 0.8f * Mx(T.r.foeU[r], 0.0f); return; } const float re = Mx(T.r.reach[r], 0.0f); des = ((b & kConc) ? 0.8f : 0.9f) * re; if (re > 0.0f && (!(b & kConc) || re >= strike)) mn = Reposition::kMinimumFrac * des; };
            const auto close = [&](int r) { return CloseRow(T.r.bits[r], T.r.reach[r], T.r.foeU[r], strike); };
            const bool closeOk = !w.closeRef || K.farRow < 0 || close(row0 + K.farRow); float tDes = 0, tMin = 0, dDes = 0, dMin = 0; int tr = -1, dr2 = -1;
            for (int h = 0; h < 2; ++h) { const int e = h ? B.eq1 : B.eq0; if (e < 0 || (h && e == B.eq0)) continue; const int r = row0 + e; if (!closeOk && close(r)) continue; float de, mi; range(r, de, mi); if (!(de > 0.0f)) continue; if (T.r.bits[r] & kTouch) { if (tr < 0 || de < tDes) { tDes = de; tMin = mi; tr = e; } } else if (dr2 < 0 || de < dDes) { dDes = de; dMin = mi; dr2 = e; } }
            if (!closeOk && tr < 0 && dr2 < 0) { range(row0 + K.farRow, dDes, dMin); dr2 = K.farRow; }
            const bool mixed = tr >= 0 && dr2 >= 0, chosen = mixed && !Is(bTouchSpent) && B.chosen == tr; const float mn = mixed ? (chosen ? tMin : dMin) : tr >= 0 ? tMin : dMin; if (!(mn > 0.0f)) return 0.0f; const bool back = mixed && Is(bTouchSpent); float need = 0.0f; const int f0 = Foe0();
            for (int i = 0; i < B.nFoe; ++i) { const ActorD& f = A[f0 + i]; if ((f.bits & (aPar | aFlee)) || (!((f.bits & aOnMe) && Close(f)) && !back)) continue; if (f.dist < mn) need = Mx(need, C01(1.0f - f.dist / mn)); }
            return need; }
        // after the heals: retreat and the drinks
        MFO_HD void AfterHeals() {
            p.One([&] {
                const PostureKind dr = Drawn(); const bool ranged = dr == PostureKind::Bow || dr == PostureKind::Staff, blade = dr == PostureKind::Melee || dr == PostureKind::Silver, mortal = Is(bMortal); const float rl = R.role[0];
                if (!Is(bFlee) && Is(bDiseng) && B.nFoe > 0 && !(w.bestHeal > U.noHealRetreat)) Push(S(Tm<F::Retreat, C::RetreatDanger>(), Danger(ranged, w.nearHas)) * Eb(Tm<F::Retreat, C::BoostMortalDanger>(), mortal) * R.fam[static_cast<int>(F::Retreat)] * rl, Id(F::Retreat, 0, 0));
                const auto cost = [&](int i) { return CostShare(B.potionValue[i], B.gold, U.worth, B.potion[i], true); };
                const auto need = [&](float pct, int i, float win) { return Mx((1.0f - WorthUnit(pct)) * U.worth.restoreUseWeight, ResourceNeed(pct, w.pressure, B.drinkLine, i == 0, U.worth, w.nTop ? win : 0.0f)); };
                const auto worth = [&](const Term& c, float n, int i) { return !(n >= 0.0f) || E(c, C01(Worth(n, cost(i)))) > 0.0f; };
                if (B.potion[0] > 0 && !(w.bestHeal > U.noHealDrink) && worth(Tm<F::DrinkHealth, C::ConsumableWorth>(), need(w.selfHp, 0, DeathWinFloor(w.selfTtl, U.worth)), 0))
                    Push(S(Tm<F::DrinkHealth, C::DrinkNeed>(), w.selfHp) * Eb(Tm<F::DrinkHealth, C::BoostMortalDanger>(), mortal) * Eb(Tm<F::DrinkHealth, C::BoostFleeHeal>(), Is(bFlee)) * R.fam[static_cast<int>(F::DrinkHealth)] * rl, Id(F::DrinkHealth, 0, 0));
                if (B.potion[1] > 0) { const float sp = C01(B.sp / B.spMax); if (worth(Tm<F::DrinkStamina, C::ConsumableWorth>(), need(sp, 1, Is(bPower) && (B.hardOther & 256u) ? PoolWinFloor(sp, U.worth.staminaWinLine, U.worth) : 0.0f), 1)) Push(S(Tm<F::DrinkStamina, C::DrinkNeed>(), sp) * R.fam[static_cast<int>(F::DrinkStamina)] * rl, Id(F::DrinkStamina, 0, 0)); }
                if (B.potion[2] > 0) { const float mp = B.mpMax > 0.0f ? C01(B.mp / B.mpMax) : 1.0f; if (worth(Tm<F::DrinkMagicka, C::ConsumableWorth>(), need(mp, 2, w.castsWanted > 0.0f && !(B.hardOther & 512u) ? PoolWinFloor(mp, U.worth.magickaWinLine, U.worth) : 0.0f), 2))
                    Push(Prod(S(Tm<F::DrinkMagicka, C::DrinkNeed>(), mp), w.castsWanted < 0.0f ? -1.0f : S(Tm<F::DrinkMagicka, C::MagickaBuys>(), C01(w.castsWanted / 3.0f))) * R.fam[static_cast<int>(F::DrinkMagicka)] * rl, Id(F::DrinkMagicka, 0, 0)); }
                (void)blade;
            });
        }

        // ── 4. the casts ──
        [[nodiscard]] MFO_HD u32 Dyn(int i) const { return B.rowMask < 0 ? 0u : T.rowMask[B.rowMask + i]; }
        [[nodiscard]] MFO_HD bool Pays(float cost) const { return !(cost > 0.0f) || (B.mpMax > 0.0f && cost <= B.mp); }
        [[nodiscard]] MFO_HD float Rate(u32 bits, float v) const { return !(v > 0.0f) || !(bits & kMeas) ? 0.0f : (bits & kConc) || !(U.castSec > 0.0f) ? v : v / U.castSec; }
        [[nodiscard]] MFO_HD float RawOn(u32 bits, float dmg, const TgtW& t) const { const u32 e = bits >> 12 & 7u, prim = (bits & kPoison) ? 1u : 5u; return dmg * (e == prim ? 1.0f : t.fe[e]) * ((bits & kPoison) ? t.fPoi : t.fMag); }
        struct Self { float aff, res, var, cool; };   // the spell's own part of a cast's considerations
        template <F f> [[nodiscard]] MFO_HD Self Own(float cost) const { Self s{ -1.0f, -1.0f, -1.0f, -1.0f }; if (cost > 0.0f && B.mpMax > 0.0f) { const float x = (B.mp - cost) / B.mpMax; s.aff = S(Tm<f, C::Affordable>(), x); s.res = S(Tm<f, C::MpReserve>(), x); } return s; }
        template <F f> [[nodiscard]] MFO_HD float Cool(int row, int slot) const { const Term& c = Tm<f, C::CooldownSoft>(); if (!(U.softSec > 0.0f)) return -1.0f; for (int i = 0; i < B.nSoft; ++i) { const SoftRow& q = T.soft[B.soft0 + i]; if (q.row == row && q.slot == slot) return S(c, Mn(1.0f, Mx(0.0f, q.since) / U.softSec)); } return c.s1; }
        [[nodiscard]] MFO_HD bool CastOk(int r, u32 bits) const { return Pays(T.r.cost[r]) && HandOk(bits) && (Is(bOnClass) || Is(bMastered)); }

        MFO_HD void Yard() {   // his best castable damage on each foe
            p.Each(K.at[1], [&](int i) { const int r = row0 + i; const u32 b = T.r.bits[r]; const float dmg = T.r.dmg[r]; if (!(b & kMeas) || !(dmg > 0.0f) || !CastOk(r, b)) return; const bool self = b & kSelf; const float area = T.r.area[r]; if (self && (!(area > 0.0f) || w.minAllySelf <= area + 448.0f)) return;
                const float foeU = T.r.foeU[r], reach = Mx(0.0f, (b & kTouch) ? B.meleeReach : self ? foeU : T.r.reach[r]); const u32 dyn = Dyn(i);
                for (int k = 0; k < w.nTop; ++k) { TgtW& t = w.t[k]; if (((b & kUndead) && !(t.bits & aUndead)) || (dyn >> (t.slot - Foe0()) & 1u) || (reach > 0.0f && t.dist > reach * 1.15f) || (self && !(t.dist <= reach))) continue;
                    const float raw = RawOn(b, dmg, t), rate = Rate(b, raw); p.Max(&t.best, rate); if (K.anyUnmeas) p.Max(&t.bestRaw, raw); } });
        }
        template <F f> MFO_HD void Foes(int from, int n) {   // the offense and the control rows
            constexpr bool off = f == F::CastOffense; const float strike = 2.0f * Mx(150.0f, B.meleeReach);
            p.Each(n, [&](int i0) { const int i = from + i0, r = row0 + i; const u32 b = T.r.bits[r]; if (!CastOk(r, b) || (w.quiet && !(b & kSilent))) return; const float area = T.r.area[r], foeU = T.r.foeU[r], rr = T.r.reach[r]; const bool self = b & kSelf; if (self && !(area > 0.0f)) return; if (w.closeRef && CloseRow(b, rr, foeU, strike)) return;
                const float base = T.r.base[r]; if (!(base > 0.0f)) return; const float cost = T.r.cost[r], dmg = off ? T.r.dmg[r] : 0.0f; const u32 form = T.r.form[r], dyn = Dyn(i), el = b >> 12 & 7u; const Self o = Own<f>(cost); const float reach = Mx(0.0f, (b & kTouch) ? B.meleeReach : self ? foeU : rr);
                float var = -1.0f; if constexpr (off) { const int same = (B.recent[0] == form) + (B.recent[1] == form) + (B.recent[2] == form) + (B.recent[3] == form); const Term& c = Tm<f, C::Variety>(); var = same ? S(c, static_cast<float>(same) * 0.25f) : c.s0; }
                const float ctl = off ? 0.0f : ((b & kMeas) ? T.r.ctl[r] : 0.0f);
                for (int k = 0; k < w.nTop; ++k) { const TgtW& t = w.t[k]; const float los = off ? t.losO : t.losC;
                    if (los == 0.0f || (t.bits & aNoAppr) || (dyn >> (t.slot - Foe0()) & 1u) || ((b & kUndead) && !(t.bits & aUndead)) || (self && !(t.dist <= foeU))) continue;
                    const float ally = self ? w.minAllySelf : t.minAlly; float areaS = -1.0f;
                    if constexpr (off) { if (!self && !(b & kTouch) && (t.bits >> 31)) continue; if (area > 0.0f && ally <= area + (self ? 448.0f : 64.0f)) continue; }
                    else { if ((t.bits & (aPar | aFlee)) || (area > 0.0f && (b & kHostile) && ally <= area + (self ? 448.0f : 64.0f))) continue; }
                    const float rng = reach > 0.0f ? S(Tm<f, C::RangeSpell>(), t.dist / reach) : -1.0f; if (rng == 0.0f) continue; const float cool = Cool<f>(i, t.slot); float s;
                    if constexpr (off) {
                        const bool meas = b & kMeas; const float raw = meas ? RawOn(b, dmg, t) : 0.0f; if (meas && dmg > 0.0f && !(raw > 0.0f)) continue;
                        const float ed = meas ? raw : Estimate::UnmeasuredWorth(t.bestRaw, U.unmeas), er = meas ? Rate(b, raw) : Estimate::UnmeasuredWorth(t.best, U.unmeas); const Term& ex = Tm<f, C::Exploit>(); float exS = ex.s0;
                        if (el && !(meas && dmg > 0.0f)) { float x = t.re[el]; if (!meas && er >= 0.0f) x = Mx(x, 0.0f); exS = S(ex, x); }
                        const float dv = t.best > 0.0f && er >= 0.0f ? S(Tm<f, C::DamageValue>(), C01(er / t.best)) : -1.0f, ok = ed > 0.0f && t.hp > 0.0f ? S(Tm<f, C::Overkill>(), C01(t.hp / ed)) : -1.0f;
                        if (area > 0.0f) { int c = 0; for (int j = 0; j < B.nFoe; ++j) c += (self ? Dist(A[Foe0() + j], A[0]) : w.d[k][j]) <= foeU; areaS = S(Tm<f, C::AreaValue>(), static_cast<float>(c) / 3.0f); }
                        s = Prod(rng, los, cool, t.thrO, t.onPl, t.plT, t.cur, exS, o.aff, o.res, areaS, var, w.sClassC, dv, ok) * t.bCast;
                    } else s = Prod(rng, los, cool, t.thrC, Sb(Tm<f, C::FoeCountControl>(), B.nFoe >= 2), o.aff, o.res, w.sClassC, ctl > 0.0f ? S(Tm<f, C::ControlWorth>(), C01(ctl / 10.0f) * (0.4f + 0.6f * t.hpPct)) : -1.0f) * t.bCastC;
                    s *= base * t.focus; const u32 id = Id(f, t.slot, i); Push(s, id); if constexpr (off) if (Is(bDamage) && s >= U.floor) p.Max(&w.bestOff, id == B.runId ? s * U.momentum : s); } });
        }
        [[nodiscard]] MFO_HD bool Far(const MemW& m, bool self, float reach) const { return !self && ((reach > 0.0f && m.dist > reach) || (m.bits >> 20 & 3u) == 3u); }
        MFO_HD void Heals() {
            const int from = K.at[2], n = K.at[3] - from; if (n <= 0) return; const int np = static_cast<int>(w.party);
            const auto can = [&](int i, u32 b, int m) { return m == 0 || !(b & kSelf) || (b & kRoad) || (Dyn(i) >> (mRoad + m) & 1u); };
            p.Each(n, [&](int i0) { const int i = from + i0, r = row0 + i; const u32 b = T.r.bits[r]; if (!Pays(T.r.cost[r]) || !HandOk(b)) return; const float rate = Rate(b, T.r.heal[r]);
                for (int m = 0; m < np; ++m) { MemW& q = w.m[m]; if (!can(i, b, m) || Far(q, m == 0, T.r.reach[r])) continue; p.Max(&q.best, rate); if (!(b & (kConc | kTouch))) q.fast = 1; } });
            p.Each(n, [&](int i0) { const int i = from + i0, r = row0 + i; const u32 b = T.r.bits[r]; if (!CastOk(r, b) || (w.quiet && !(b & kSilent))) return; const Self o = Own<F::CastHeal>(T.r.cost[r]); const float heal = (b & kMeas) ? T.r.heal[r] : 0.0f, rate = Rate(b, T.r.heal[r]), base = T.r.base[r]; const u32 dyn = Dyn(i);
                for (int m = 0; m < np; ++m) { const MemW& q = w.m[m]; if (q.need < -1.0f || !can(i, b, m) || Far(q, m == 0, T.r.reach[r])) continue; if ((b & (kConc | kTouch)) && q.hold && q.fast) continue; if (dyn >> (mStream + m) & 1u) continue;
                    const float s0 = Prod(q.los, q.need, o.aff, o.res, w.sClassC, heal > 0.0f ? S(Tm<F::CastHeal, C::HealSize>(), C01(q.missing / heal)) : -1.0f, q.claim, q.urg, rate > 0.0f && q.best > 0.0f ? S(Tm<F::CastHeal, C::HealRate>(), C01(rate / q.best)) : -1.0f) * q.boost * q.focus * base; if (!(s0 > 0.0f)) continue;
                    p.Max(&w.bestHeal, s0 / T.r.ctl[r]);   // ctl of a heal row = the family's action weight: the best heal is read without it
                    const u32 id = Id(F::CastHeal, m, i); const float s = id == B.runId ? s0 * U.momentum : s0; if (s >= U.floor) p.Min(&w.under, s); Push(s0, id); } });
        }
        MFO_HD void Buffs() {
            const int from = K.at[3], n = K.at[4] - from; if (n <= 0) return; const int np = static_cast<int>(w.party); constexpr F f = F::CastBuff;
            const float early = S(Tm<f, C::BuffEarly>(), Mx(0.0f, B.combatSec) / 20.0f), thr = E(Tm<f, C::BoostBuffThreat>(), static_cast<float>(K::Min(B.nFoe, 4)) / 4.0f), hand = w.handLost >= 0.0f ? S(Tm<f, C::HandLost>(), w.handLost) : -1.0f;
            p.Each(n, [&](int i0) { const int i = from + i0, r = row0 + i; const u32 b = T.r.bits[r]; if (!CastOk(r, b) || (w.quiet && !(b & kSilent))) return; const Self o = Own<f>(T.r.cost[r]); const u32 dyn = Dyn(i); const bool li = b & kLight;
                for (int m = 0; m < np; ++m) { const MemW& q = w.m[m]; if ((m && (b & kSelf) && !(b & kRoad) && !(dyn >> (mRoad + m) & 1u)) || (dyn >> (mActive + m) & 1u) || Far(q, m == 0, T.r.reach[r])) continue;
                    float s = Prod(early, (b & kMeleeB) ? Sb(Tm<f, C::BuffMelee>(), q.inMelee > 0.0f) : -1.0f, o.aff, o.res, w.sClassC, (b & kConc) ? hand : -1.0f, li ? q.light : -1.0f, li ? q.lRank : -1.0f) * thr * q.focus * T.r.base[r];
                    if (Is(bDamage) && w.bestOff >= 0.0f) s = Mn(s, w.bestOff); Push(s, Id(f, m, i), li); } });
        }
        MFO_HD void Others() {   // summons and wards
            const int from = K.at[4], n = K.at[6] - from; if (n <= 0) return; bool on = false; for (int k = 0; k < B.nFoe; ++k) { const u32 fb = A[Foe0() + k].bits; on |= (fb & aCaster) && (fb & aOnMe); }
            const float foes = S(Tm<F::CastSummon, C::SummonFoes>(), static_cast<float>(K::Min(B.nFoe, 4)) / 4.0f), out = Eb(Tm<F::CastSummon, C::BoostOutnumbered>(), B.nFoe > static_cast<int>(w.party)), wc = Sb(Tm<F::CastWard, C::WardCaster>(), on), wh = S(Tm<F::CastWard, C::WardHp>(), w.selfHp), hand = w.handLost >= 0.0f ? S(Tm<F::CastWard, C::HandLost>(), w.handLost) : -1.0f;
            p.Each(n, [&](int i0) { const int i = from + i0, r = row0 + i; const u32 b = T.r.bits[r]; if (!CastOk(r, b) || (w.quiet && !(b & kSilent))) return; const u32 dyn = Dyn(i); const float base = T.r.base[r];
                if (i < K.at[5]) { if (dyn >> mSummon & 1u) return; const Self o = Own<F::CastSummon>(T.r.cost[r]); Push(Prod(Cool<F::CastSummon>(i, 0), foes, o.aff, o.res, w.sClassC) * out * base, Id(F::CastSummon, 0, i)); }
                else { if (dyn >> mActive & 1u) return; const Self o = Own<F::CastWard>(T.r.cost[r]); const float s = Prod(wc, wh, o.aff, o.res, w.sClassC, (b & kConc) ? hand : -1.0f) * base; const u32 id = Id(F::CastWard, 0, i); const float sm = id == B.runId ? s * U.momentum : s; if (sm >= U.floor) p.Min(&w.under, sm); Push(s, id); } });
        }

        // ── 5. the first few ── the K-th best score: k rounds of "the best below the last one", equal scores counted
        [[nodiscard]] MFO_HD bool LightId(u32 id) const { return w.lights && (id >> 24) == static_cast<u32>(F::CastBuff) && (T.r.bits[row0 + static_cast<int>(id & 0xFFFFu)] & kLight); }
        MFO_HD void Cut(int k) {
            p.One([&] { for (float& v : w.top6) v = 0.0f; w.ns = 0; });
            float last = kInf; int have = 0;
            for (int round = 0; round < k && have < k; ++round) {
                p.Each(w.n, [&](int i) { const float s = w.score[i]; if (s < last && s > w.top6[round] && !LightId(w.id[i])) p.Max(&w.top6[round], s); });
                last = w.top6[round]; if (!(last > 0.0f)) break; p.One([&] { w.pos[round] = 0; }); p.Each(w.n, [&](int i) { if (w.score[i] == last && !LightId(w.id[i])) p.Take(&w.pos[round]); }); have += w.pos[round];
            }
            if (have >= k) { const float c = last - U.tieEps; p.One([&] { w.cut = Mx(w.cut, c); }); }
        }
        // a wave of rows can bring 160: before it, a list past its first 96 is cut to what can still be among the first few
        MFO_HD void Room() {
            if (w.n <= kList - 160 || all) return; Cut(IMax(U.sharp[Kernel::RankRow(static_cast<u8>(B.rank))].k, U.maxTries));
            p.One([&] { int m = 0; for (int i = 0; i < w.n; ++i) if (w.score[i] >= w.cut || w.id[i] == B.runId || LightId(w.id[i])) { w.score[m] = w.score[i]; w.id[m] = w.id[i]; ++m; } w.n = m; });
        }
        MFO_HD void Short() {   // the rows at or above the cut, with what the order between them reads
            p.One([&] { w.ns = 0; });
            p.Each(w.n, [&](int i) { const u32 id = w.id[i]; const float s = w.score[i]; const bool li = LightId(id); if (!li && !(s >= w.cut) && id != B.runId) return; const int at = p.Take(&w.ns); if (at >= kShort) { w.bad = 2; return; }
                const F f = static_cast<F>(id >> 24); const int slot = static_cast<int>(id >> 16 & 0xFFu), row = static_cast<int>(id & 0xFFFFu); float eff = 0.0f, cost = 0.0f; u32 form = 0, fl = (li ? 1u : 0u) | (id == B.runId ? 2u : 0u);
                if (f >= F::CastOffense && f <= F::CastWard) { const int r = row0 + row; const u32 b = T.r.bits[r]; form = T.r.form[r]; const float c = T.r.cost[r]; if (c > 0.0f) cost = c * ((b & kConc) && (f == F::CastOffense || f == F::CastControl || f == F::CastHeal) ? Mx(0.0f, U.chanSec) : 1.0f);
                    if (f == F::CastHeal) eff = Rate(b, T.r.heal[r]); else if (f == F::CastOffense) for (int k = 0; k < w.nTop; ++k) if (w.t[k].slot == slot) { eff = Rate(b, RawOn(b, T.r.dmg[r], w.t[k])); break; }
                    if (li) fl |= static_cast<u32>(w.m[slot].tier) << 4; }
                else if (f == F::BackOff) form = Reposition::kBackOffForm; else if (f == F::Step) form = Reposition::kStepForm;
                if (slot >= Foe0() && slot == B.curTgt && (f <= F::Taunt || f == F::CastOffense || f == F::CastControl)) fl |= 4u;
                w.rs[at] = s; w.eff[at] = eff; w.cost[at] = cost; w.rid[at] = id; w.form[at] = form; w.tid[at] = slot ? A[slot].id : 0u; w.fl[at] = fl; });
            p.One([&] { if (w.ns > kShort) w.ns = kShort; });
        }
        [[nodiscard]] MFO_HD bool KeyLess(int a, int b) const { const u32 fa = w.rid[a] >> 24, fb = w.rid[b] >> 24; if (fa != fb) return fa < fb; if (w.form[a] != w.form[b]) return w.form[a] < w.form[b]; if (w.tid[a] != w.tid[b]) return w.tid[a] < w.tid[b]; return a < b; }
        MFO_HD void Pick(Out& out) {
            const Sharpness& sh = U.sharp[Kernel::RankRow(static_cast<u8>(B.rank))]; const bool heal = w.under < kInf;
            if (w.lights) p.One([&] { Lights(heal); });
            const int n = w.ns;
            p.Each(n, [&](int i) { const float s = w.rs[i]; int k = 0; for (int j = 0; j < n; ++j) if (j != i && (w.rs[j] > s || (w.rs[j] == s && KeyLess(j, i)))) ++k; w.ord[k] = i; });
            p.One([&] { int head = 0; for (int k = 0; k < n; ++k) { if (!(w.rs[w.ord[head]] - w.rs[w.ord[k]] < U.tieEps)) head = k; w.cl[w.ord[k]] = head; } });
            p.Each(n, [&](int i) { int k = w.cl[i]; const u32 fi = w.fl[i];   // inside a tie cluster: KPick.h ClusterBefore
                for (int j = 0; j < n; ++j) { if (j == i || w.cl[j] != w.cl[i]) continue; const u32 fj = w.fl[j]; bool before;
                    if (heal && ((fi ^ fj) & 1u)) before = fi & 1u; else if ((fi ^ fj) & 2u) before = fj & 2u; else if ((fi ^ fj) & 4u) before = fj & 4u; else if (w.eff[i] != w.eff[j]) before = w.eff[j] > w.eff[i]; else if (w.cost[i] != w.cost[j]) before = w.cost[j] < w.cost[i]; else before = KeyLess(j, i); k += before; } w.pos[k] = i; });
            p.One([&] {
                if (w.lights) OrderLights(); out.bad = static_cast<u32>(w.bad); out.n = static_cast<u32>(n); out.id = 0xFFFFFFFFu; out.score = 0.0f; out.verdict = static_cast<u32>(Verdict::Idle); for (u32& o : out.order) o = 0xFFFFFFFFu; if (!n) return;
                int first = 4; if (w.lights) for (int i = 0; i < n; ++i) if (w.fl[i] & 1u) first = K::Min(first, static_cast<int>(w.fl[i] >> 4)); const auto yields = [&](int k) { const u32 fl = w.fl[w.pos[k]]; return (fl & 1u) && (heal || static_cast<int>(fl >> 4) > first); };
                int run = -1; for (int k = 0; k < n; ++k) if (w.fl[w.pos[k]] & 2u) { run = k; break; }
                const float best = w.rs[w.pos[0]]; int pool = 0, places = 0; for (int k = 0; k < n && places < K::Min(IMax(1, sh.k), 16); ++k) { if (!(w.rs[w.pos[k]] >= sh.floor * best - 1e-6f)) break; if (yields(k)) continue; pool = k + 1; ++places; }
                const bool in = run >= 0 && !yields(run) && B.sinceFired < B.window; const float bar = in ? w.rs[w.pos[run]] * (1.0f + U.preempt) : -1.0f; int ne = 0;
                for (int k = 0; k < pool; ++k) { if (yields(k) || (in && (k == run || !(w.rs[w.pos[k]] > bar)))) continue; w.ord[ne++] = k; }   // ord: the eligible places
                int pick = -1;
                if (!ne) pick = run == 0 ? 0 : -1;
                else { int q = 0; const float b0 = w.rs[w.pos[w.ord[0]]]; int pl = 0; for (int k = 0; k < ne && pl < IMax(1, sh.k); ++k) { if (w.rs[w.pos[w.ord[k]]] >= sh.floor * b0 - 1e-6f) pl = k + 1; else break; }
                    if (pl > 1 && sh.tau > 0.0f) { float sum = 0.0f; for (int k = 0; k < pl; ++k) sum += Exp2((w.rs[w.pos[w.ord[k]]] - b0) / sh.tau * 1.44269504f); const float at = Kernel::Unit(B.seed, B.epoch + 1u) * sum; float acc = 0.0f; q = pl - 1; for (int k = 0; k < pl; ++k) { acc += Exp2((w.rs[w.pos[w.ord[k]]] - b0) / sh.tau * 1.44269504f); if (at < acc) { q = k; break; } } }
                    pick = w.ord[q]; }
                if (pick < 0) { if (run < 0) return; out.verdict = static_cast<u32>(Verdict::Hold); out.id = out.order[0] = w.rid[w.pos[run]]; out.score = w.rs[w.pos[run]]; return; }
                out.verdict = static_cast<u32>(Verdict::Act); out.id = out.order[0] = w.rid[w.pos[pick]]; out.score = w.rs[w.pos[pick]]; int o = 1; for (int k = 0; k < n && o < K::Min(6, IMax(1, U.maxTries)); ++k) if (k != pick) out.order[o++] = w.rid[w.pos[k]];
            });
        }
        // S4, KDecide.h "LIGHTS": whom, then under what. Over the short list, which holds every light
        MFO_HD void Lights(bool heal) {
            const int n = w.ns; float known = kInf; const auto li = [&](int i) { return (w.fl[i] & 1u) != 0; }; const auto tier = [&](int i) { return static_cast<int>(w.fl[i] >> 4); };
            for (int i = 0; i < n; ++i) { if (!li(i) || tier(i) >= 2) continue; float own = 0.0f; for (int j = 0; j < n; ++j) if (li(j) && w.tid[j] == w.tid[i] && tier(j) < 2) own = Mx(own, w.rs[j]); if (own >= U.floor) known = Mn(known, own); }
            float* b = w.top6; for (int k = 0; k < 4; ++k) b[k] = 0.0f;
            for (int i = 0; i < n; ++i) if (li(i)) { if (tier(i) >= 2 && w.rs[i] > known) w.rs[i] = known; b[tier(i)] = Mx(b[tier(i)], w.rs[i]); }
            for (int q = 0; q <= 2; q += 2) if (b[q] > 0.0f && b[q] < b[q + 1]) { int at = -1; for (int i = 0; i < n; ++i) if (li(i) && tier(i) == q && w.rs[i] == b[q] && (at < 0 || w.rid[i] < w.rid[at])) at = i; if (at >= 0) w.rs[at] = b[q + 1]; }
            int m = 0; for (int i = 0; i < n; ++i) { if (li(i) && w.rs[i] < U.floor) continue; if (m != i) { w.rs[m] = w.rs[i]; w.eff[m] = w.eff[i]; w.cost[m] = w.cost[i]; w.rid[m] = w.rid[i]; w.form[m] = w.form[i]; w.tid[m] = w.tid[i]; w.fl[m] = w.fl[i]; } ++m; } w.ns = m;
            const float cap = heal ? Mx(0.0f, w.under - 2.0f * U.tieEps) : kInf; for (int i = 0; i < m; ++i) if (li(i)) { w.key[i] = w.rs[i]; if (w.rs[i] > cap) w.rs[i] = cap; }
        }
        MFO_HD void OrderLights() {   // the places the lights hold, by tier, then by the key; the scores of the places stay with the places
            const int n = w.ns; int c = 0; for (int k = 0; k < n; ++k) if (w.fl[w.pos[k]] & 1u) { w.ord[c] = k; w.score[c] = w.rs[w.pos[k]]; w.cl[c] = w.pos[k]; ++c; } if (c < 2) return;
            const auto before = [&](int a, int b) { const u32 ta = w.fl[a] >> 4, tb = w.fl[b] >> 4; return ta != tb ? ta < tb : w.key[a] > w.key[b]; };
            for (int i = 1; i < c; ++i) { const float v = w.score[i]; const int e = w.cl[i]; int j = i; while (j > 0 && w.score[j - 1] < v) { w.score[j] = w.score[j - 1]; --j; } w.score[j] = v; j = i; while (j > 0 && before(e, w.cl[j - 1])) { w.cl[j] = w.cl[j - 1]; --j; } w.cl[j] = e; }
            for (int i = 0; i < c; ++i) { w.rs[w.cl[i]] = w.score[i]; w.pos[w.ord[i]] = w.cl[i]; }
        }

        MFO_HD void Scores() {
            const bool casts = K.at[6] > 0; Facts(); Targets(casts); Swings(); Singles();
            if (casts && !Is(bGuard)) {
                Members(); Heals();
                if (!Is(bFlee) && w.nTop && K.at[2] > 0) { Yard(); for (int i = 0; i < K.at[1]; i += 32) { Room(); Foes<F::CastOffense>(i, K::Min(32, K.at[1] - i)); } for (int i = K.at[1]; i < K.at[2]; i += 32) { Room(); Foes<F::CastControl>(i, K::Min(32, K.at[2] - i)); } Room(); }
                Buffs(); Others();
            }
            AfterHeals();
        }
        MFO_HD void Run(Out& out) { Scores(); Cut(IMax(U.sharp[Kernel::RankRow(static_cast<u8>(B.rank))].k, U.maxTries)); Short(); Pick(out); }
    };

    struct HostP {
        template <class Fn> void Each(int n, Fn&& f) { for (int i = 0; i < n; ++i) f(i); }
        template <class Fn> void One(Fn&& f) { f(); }
        static void Or(u32* a, u32 v) { *a |= v; } static void Max(float* a, float v) { if (v > *a) *a = v; } static void Min(float* a, float v) { if (v < *a) *a = v; } static int Take(i32* a) { return (*a)++; }
    };
}
