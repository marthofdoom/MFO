#pragma once
// tools/gpu/dense/Dense.h -- THE DENSE DECISION: Generate + score + pick + posture + what the movement pass and the ask list read, in one pass over the tables of
// Tables.h, one text for the card and the host. WHAT is computed is iaus/kernel's (KGenerate.h, KScore.h, KDecide.h, KPick.h, KAreaCensus.h); HOW is a second form:
//   * a cast's score is split: the SPELL's part once a row, the FOE's part once a foe, only range, damage and area a pair
//   * no candidate is ever written: a pair is a score and a 32-bit id
//   * one BOARD is one WAVE on the card: its rows lie across the 32 lanes, its working memory (Work) is shared memory, no array of a lane's own
// The text is phases over a policy P: Each(n, f) = f(0..n-1) over the lanes, One(f) = one lane. The host's P is a plain loop.
// PROVED against the sim's own text by check.cpp (host) and decide.cpp (card) on the recorded and the generated boards; cover.cpp says which rule has boards.
// REFUSED, loudly (Out::bad): what README.md "What it refuses" lists.
#include "gpu/dense/Tables.h"

namespace Dn {
    template <class P, class Wk = Work> struct Decider {
        P& p; const DTab& T; const BoardD& B; const ActorD* A; const ProfT& R; const Kit& K; const Tune& U; Wk& w; int row0;
        DN_FN Decider(P& a_p, const DTab& t, u32 b, Wk& a_w) : p(a_p), T(t), B(t.boards[b]), A(t.actors + B.actor0), R(t.prof[B.prof]), K(t.kits[B.kit]), U(*t.tune), w(a_w), row0(K.row0) {}
        [[nodiscard]] DN_FN bool Is(u32 b) const { return (B.bits & b) != 0; }
        [[nodiscard]] DN_FN bool Has(u32 b) const { return (B.bits2 & b) != 0; }
        [[nodiscard]] DN_FN PostureKind Drawn() const { return static_cast<PostureKind>(B.bits >> 26 & 7u); }
        [[nodiscard]] DN_FN bool Blade() const { const PostureKind d = Drawn(); return d == PostureKind::Melee || d == PostureKind::Silver; }
        [[nodiscard]] DN_FN bool RangedDrawn() const { const PostureKind d = Drawn(); return d == PostureKind::Bow || d == PostureKind::Staff; }
        [[nodiscard]] DN_FN int Foe0() const { return 1 + B.nAlly; }
        [[nodiscard]] DN_FN int Group(int row) const { int g = 0; while (g + 1 < gN && row >= K.at[g + 1]) ++g; return g; }
        [[nodiscard]] DN_FN float Strike2() const { return 2.0f * Mx(150.0f, B.meleeReach); }
        [[nodiscard]] DN_FN const Sharpness& Sharp() const { return U.sharp[Kernel::RankRow(static_cast<u8>(B.rank))]; }
        [[nodiscard]] DN_FN int Keep() const { return K::Min(16, IMax(IMax(1, Sharp().k), U.maxTries)); }   // KDecide.h: the K of its K-th best
        template <F f, C c, F of = F::kCount> [[nodiscard]] DN_FN const Term& Tm() const { constexpr int i = At(f, c, of); static_assert(i >= 0); return R.t[i]; }
        // a scored candidate. same: it is the running / the spot action's key although its id is another (two potions of one form)
        [[nodiscard]] DN_FN u32 Stick(u32 id, u32 same = 0) const { if (id == B.runId) same |= kRun; if (id == B.spotId) same |= kSpot; return (same & kRun) ? kRun : same; }
        [[nodiscard]] DN_FN float Mom(u32 same) const { return (same & kRun) ? U.momentum : (same & kSpot) ? Mx(1.0f, U.spotMom) : 1.0f; }
        DN_FN float Push(float s, u32 id, bool light = false, u32 same = 0) {   // light: its score has the bonus already (LightX)
            same = Stick(id, same); if (!light) s *= Mom(same);
            if (!(light ? s > 0.0f : s >= U.floor)) return s; const int i = p.Take(&w.n); if (i < Wk::kL) { w.score[i] = s; w.id[i] = id | same; } if (same & kRun) p.Take(&w.nRun); return s;
        }
        // ClassFit (ruling Q34): < 0 = off
        [[nodiscard]] DN_FN float ClassS(const Term& c, bool on, bool mast) const { if (on) return U.strict && !mast && w.emergency >= U.strictAt ? c.s0 : -1.0f; return !mast ? c.s0 : S(c, Mn(U.offCap, U.offBase + U.offLift * C01(w.emergency))); }
        // one family's own (a class row may part two families of one set): a blow is always on class, a scroll always but of a mastered class or not
        template <F f, F of = F::kCount> [[nodiscard]] DN_FN float Fit() const { constexpr bool cast = f >= F::CastOffense && f <= F::CastWard, scroll = f == F::Scroll; return ClassS(Tm<f, C::ClassFit, of>(), !cast || Is(bOnClass), (cast || scroll) && Is(bMastered)); }
        // ── A SCORE TO THE BIT (Tables.h E) ── for the two kinds of row the kernel orders by an exact compare, LightX and FarX. The considerations come one by one out of a switch, in the set's order: the
        // kernel's pow is large, and one copy of it a consideration cost the card more registers than it has. fac(k) = the k-th one's curve and input, no curve = it is off
        struct Fac { const Term* t; float x; };
        [[nodiscard]] DN_FN static Fac If(bool on, const Term& t, float x) { return Fac{ on ? &t : nullptr, x }; }
        template <class Fn> [[nodiscard]] DN_FN static float ProdX(int n, Fn&& fac) { int on = 0; for (int k = 0; k < n; ++k) on += fac(k).t != nullptr; const float mod = on > 0 ? 1.0f - 1.0f / static_cast<float>(on) : 0.0f; float q = 1.0f; for (int k = 0; k < n; ++k) { const Fac a = fac(k); if (!a.t) continue; const float s = S<true>(*a.t, a.x); q *= s + (1.0f - s) * mod * s; } return q; }
        [[nodiscard]] DN_FN Fac FitX(const Term& c, bool scroll) const { const bool on = scroll || Is(bOnClass), mast = Is(bMastered); return on ? If(U.strict && !mast && w.emergency >= U.strictAt, c, 0.0f) : If(true, c, mast ? Mn(U.offCap, U.offBase + U.offLift * C01(w.emergency)) : 0.0f); }   // Fit's, of a cast
        [[nodiscard]] DN_FN float Danger(float ranged, float nearHas) const { const float hp = C01(w.selfHp), byHp = hp <= 0.30f ? 1.0f - hp * hp * hp : 0.0f, byTtl = w.selfTtl < kInf ? C01(1.0f - w.selfTtl / 8.0f) : 0.0f; float kite = 0.0f;
            if (U.kite > 0.0f && ranged > 0.0f && nearHas < kInf && w.threatTtl < kInf) kite = C01(1.0f - nearHas / U.kite) * C01((20.0f - w.threatTtl) / 12.0f); return Mx(Mx(byHp, byTtl), kite); }

        // ── 1. what the whole board reads ──
        DN_FN void Facts() {
            p.One([&] { w.n = 0; w.bad = (B.bits & bRefuse) ? static_cast<int>(xRefused) : 0; w.lights = 0; w.cut = w.ask = U.floor; w.bestHeal = 0.0f; w.bestOff = -1.0f; w.under = kInf; w.made = 0; w.total = 0; w.limBook = 0x7FFFFFFF; w.limLeft = 0; w.nOC = 0; w.capped = 0; w.nFar = 0; w.nRun = 0; w.flags = 0; for (i32& t : w.top) t = -1; for (int i = 0; i < kMem; ++i) { w.farS[i] = 0.0f; w.farId[i] = kNone; w.m[i].reached = 0; } });
            const int f0 = Foe0(), nf = B.nFoe;
            p.Each(nf, [&](int i) { const ActorD& f = A[f0 + i]; float s = 1.0f - Mn(Mx(f.dist, 0.0f), 4096.0f) / 4096.0f; if (f0 + i == B.curTgt) s += 3.0f; if (f.bits & aOnPlayer) s += 2.5f; if (f0 + i == B.playerTgt) s += 2.0f; if (f.bits & aOnMe) s += 2.0f; if (f.bits & aOnAlly) s += 1.5f;
                w.rel[i] = s + 0.5f * (1.0f - C01(f.hp / f.hpMax)) - ((f.bits & aNoAppr) ? 100.0f : 0.0f); });   // past the chase cap: after every other foe
            p.Each(nf, [&](int i) { int k = 0; const float r = w.rel[i]; const u32 id = A[f0 + i].id; for (int j = 0; j < nf; ++j) if (j != i && (w.rel[j] > r || (w.rel[j] == r && A[f0 + j].id < id))) ++k; if (k < kTop) w.top[k] = f0 + i; w.rnk[i] = static_cast<u8>(k); });
            p.One([&] {
                const ActorD& me = A[0]; w.nTop = K::Min(nf, kTop); w.selfHp = C01(me.hp / me.hpMax); const float strike = Strike2();
                float worst = w.selfHp, in = 0.0f, thr = 0.0f, minA = 1.0e9f, nearHas = kInf, by = 1.0e9f; u32 yes = 0, unk = 0;
                for (int i = 1; i <= B.nAlly; ++i) { worst = Mn(worst, C01(A[i].hp / A[i].hpMax)); minA = Mn(minA, Dist(A[i], me)); }
                for (int i = 0; i < B.nArea; ++i) { const AreaRow& a = T.area[B.area0 + i]; by = Mn(by, Far3(a, me) - Mx(Estimate::kFireBodyPad, a.r)); } w.bySelf = by;
                w.minAllySelf = minA; w.party = static_cast<u32>(1 + B.nAlly); const float span = U.emHigh - U.emLow; w.emergency = span > 0.0f ? C01((U.emHigh - worst) / span) : (worst <= U.emLow ? 1.0f : 0.0f);
                for (int i = 0; i < nf; ++i) { const ActorD& f = A[f0 + i]; const u32 dt = f.bits >> 24 & 3u; yes |= dt == 1u; unk |= dt == 0u; if (!(f.bits & aOnMe) || (f.bits & (aPar | aFlee))) continue; const float d = DpsOn(f, me); thr += d; if (!(Close(f) && Dist(f, me) > strike)) in += d; if (!(f.bits & (aCaster | aRanged))) nearHas = Mn(nearHas, Mx(f.dist, 0.0f)); }
                w.nearHas = nearHas; w.selfTtl = Ttl(me.hp, Mx(in, me.loss)); w.threatTtl = Ttl(me.hp, thr); w.threatOnMe = Mx(in, me.loss);
                float share = 0.0f, hpSum = 0.0f; for (int k = 0; k < w.nTop; ++k) { const ActorD& f = A[w.top[k]]; share += FoePressureShare(f.level / me.level, U.worth); hpSum += Mx(f.hp, 0.0f); }
                w.pressure = Pressure(share, U.worth); w.castsWanted = -1.0f;
                if (K.bestDmg > 0.0f) w.castsWanted = hpSum / K.bestDmg; else if (K.bestHeal > 0.0f) { float miss = Mx(me.hpMax - me.hp, 0.0f); for (int i = 1; i <= B.nAlly; ++i) miss += Mx(A[i].hpMax - A[i].hp, 0.0f); w.castsWanted = miss / K.bestHeal; }
                const PostureKind dr = Drawn(); const bool blade = Blade();
                w.hold = nf && !yes && !unk && Is(bSneak) && Is(bHide) && (blade || dr == PostureKind::Bow); w.strike = 0; if (w.hold) for (int i = 0; i < nf; ++i) if (Strike(A[f0 + i])) { w.strike = 1; break; }
                w.quiet = w.hold && !w.strike; w.closeRef = 0;
                if (Is(bCasterLine) && DeathWinFloor(w.threatTtl, U.worth) > 0.0f) w.closeRef = CanCast(1.0f, true, false);
                w.anyReach = 0; if (blade) for (int k = 0; k < w.nTop; ++k) { const ActorD& f = A[w.top[k]]; if (!(f.bits & aNoAppr) && !Unreach(f)) w.anyReach = 1; }
                w.handLost = -1.0f; if (B.leftShare > 0.0f && w.nTop) { const ActorD& f = A[w.top[0]]; const float d = DpsOn(me, f), hp = Mx(f.hp, 0.0f); if (d > 0.0f && hp > 0.0f) w.handLost = C01(B.leftShare * d * (Mx(U.chanSec, 0.0f) + Mx(U.redraw, 0.0f)) / hp); }
            });
        }
        [[nodiscard]] DN_FN static float Far3(const AreaRow& a, const ActorD& c) { const float x = a.x - c.x, y = a.y - c.y, z = a.z - c.z; return Root(x * x + y * y + z * z); }
        [[nodiscard]] DN_FN bool Strike(const ActorD& f) const {   // Reposition::StrikeReady
            if ((f.bits >> 24 & 3u) != 2u) return false; const PostureKind dr = Drawn();
            if (dr == PostureKind::Bow) return Sight3(f, true) == 1u && f.dist <= Mx(B.chaseCap, 0.0f);
            return !(f.bits & aNoMelee) && f.dist <= Mx(0.0f, ReachBook::CentreReach(B.weaponEdge, B.comboEdge, ReachBook::Use::Blow, f.radius, B.meleeReach)); }
        [[nodiscard]] DN_FN bool Unreach(const ActorD& f) const {   // MeleeUnreachableNow, a blade is drawn
            if (f.bits & aNoMelee) return true; const float dz = f.z - A[0].z, h = dz >= 0.0f ? (A[0].height > 0.0f ? A[0].height : 120.0f) : (f.height > 0.0f ? f.height : 120.0f);
            return K::Abs(dz) > h + ReachBook::CentreReach(B.weaponEdge, B.comboEdge, ReachBook::Use::Blow, 0.0f, B.meleeReach); }
        [[nodiscard]] DN_FN float Combo(const ActorD& f) const { return ReachBook::CentreReach(B.weaponEdge, B.comboEdge, ReachBook::Use::Combo, f.radius, B.meleeReach); }
        [[nodiscard]] DN_FN float SwingReach(const ActorD& f) const { return B.comboEdge > 0.0f ? Mx(0.0f, Combo(f) * Reach::kGate) : Mx(0.0f, B.meleeReach); }
        [[nodiscard]] DN_FN bool CloseRow(u32 bits, float reach, float foeU, float strike) const { if (bits & kTouch) return true; const float r = (bits & kSelf) ? foeU : reach; return r > 0.0f && r < strike; }
        [[nodiscard]] DN_FN bool HandOk(u32 bits) const { const bool l = Is(bHandL), r = Is(bHandR); return !((bits & kTwo) ? (l || r) : (l && r)); }
        // CanCastOffense: his rows cheapest first, so the first that cannot be paid ends it
        [[nodiscard]] DN_FN u32 CanCast(float scale, bool nonClose, bool costOnly) const {
            const float strike = Strike2(); bool any = false, undead = false; if (!costOnly) { if (Is(bFlee) || Is(bGuard)) return 0; for (int k = 0; k < w.nTop; ++k) { const u32 fb = A[w.top[k]].bits; if (fb & aNoAppr) continue; any = true; undead |= (fb & aUndead) != 0; } if (!any) return 0; }
            for (int i = 0; i < K.nCost; ++i) { const int at = T.r.byCost[row0 + i], r = row0 + at; const float c = T.r.cost[r]; if (c > 0.0f && (!(B.mpMax > 0.0f) || Mn(c * scale, B.mpMax) > B.mp)) return 0; const u32 b = T.r.bits[r]; if (!HandOk(b)) continue; if (costOnly) return 1;
                if ((w.quiet && !(b & kSilent)) || ((b & kSelf) && !(T.r.area[r] > 0.0f)) || ((b & kUndead) && !undead) || ((nonClose || w.closeRef) && CloseRow(b, T.r.reach[r], T.r.foeU[r], strike))) continue;
                const u32 fx = Fx(at); if (!fx) return 1; for (int k = 0; k < w.nTop; ++k) { const u32 fb = A[w.top[k]].bits; if (!(fb & aNoAppr) && !((b & kUndead) && !(fb & aUndead)) && !(fx >> (w.top[k] - Foe0()) & 1u)) return 1; } }
            return 0; }

        // ── 2. one row a kept foe, one a party member ── `casts`: the parts only spells read
        DN_FN void Targets(bool casts) {
            const float foc = U.focus[Kernel::RankRow(static_cast<u8>(B.rank))]; const bool scr = casts && Has(cScroll);
            p.Each(w.nTop, [&](int k) { const ActorD& f = A[w.top[k]]; TgtW& t = w.t[k]; const int slot = w.top[k]; t.slot = slot; t.bits = f.bits & 0x7FFFFFFFu; t.dist = Mx(f.dist, 0.0f); t.hp = Mx(f.hp, 0.0f); t.hpPct = C01(f.hp / f.hpMax);
                t.focus = (f.bits & aOnPlayer) || slot == B.playerTgt ? foc : 1.0f; const float thr = Mn(Mx(f.level / A[0].level, 0.0f), 2.0f) * 0.5f; t.best = t.bestRaw = 0.0f; if (!casts) return;
                const u32 s = Sight3(f, true); const float lx = s == 1u ? 1.0f : s == 2u ? 0.5f : 0.0f; const bool ca = (f.bits & aCaster) != 0;
                t.losO = s ? S(Tm<F::CastOffense, C::Los>(), lx) : -1.0f; t.losC = s ? S(Tm<F::CastControl, C::Los>(), lx) : -1.0f;
                t.thrO = S(Tm<F::CastOffense, C::FoeThreat>(), thr); t.thrC = S(Tm<F::CastControl, C::FoeThreat>(), thr); t.onPl = Sb(Tm<F::CastOffense, C::FoeOnPlayer>(), f.bits & aOnPlayer);
                t.plT = Sb(Tm<F::CastOffense, C::PlayerTarget>(), slot == B.playerTgt); t.cur = Sb(Tm<F::CastOffense, C::CurrentTarget>(), slot == B.curTgt); t.bCast = Eb(Tm<F::CastOffense, C::BoostCaster>(), ca); t.bCastC = Eb(Tm<F::CastControl, C::BoostCaster>(), ca);
                if (scr) { constexpr F q = F::Scroll; t.losS = s ? S(Tm<q, C::Los>(), lx) : -1.0f; t.thrS = S(Tm<q, C::FoeThreat>(), thr); t.onPlS = Sb(Tm<q, C::FoeOnPlayer>(), f.bits & aOnPlayer); t.plTS = Sb(Tm<q, C::PlayerTarget>(), slot == B.playerTgt); t.curS = Sb(Tm<q, C::CurrentTarget>(), slot == B.curTgt); t.bCastS = Eb(Tm<q, C::BoostCaster>(), ca); }
                t.fe[0] = 1.0f; t.re[0] = 0.0f; for (int e = 0; e < 6; ++e) { const float v = f.res[e]; t.re[e + 1] = v; t.fe[e + 1] = v >= 100.0f ? 0.0f : 1.0f - v / 100.0f; } t.fPoi = t.fe[1]; t.fMag = f.mres >= 100.0f ? 0.0f : 1.0f - f.mres / 100.0f;
                float minA = 1.0e9f; bool line = false; for (int i = 1; i <= B.nAlly; ++i) { minA = Mn(minA, Dist(A[i], f)); line |= LineDist(A[i], A[0], f) <= Estimate::kFireLinePad; } t.minAlly = minA; if (line) t.bits |= 1u << 31;
                float by = 1.0e9f, bl = 1.0e9f, br = 1.0e9f; for (int i = 0; i < B.nArea; ++i) { const AreaRow& a = T.area[B.area0 + i]; by = Mn(by, Far3(a, f) - Mx(Estimate::kFireBodyPad, a.r)); ActorD q{}; q.x = a.x; q.y = a.y; q.z = a.z; const float d = LineDist(q, A[0], f); bl = Mn(bl, d); br = Mn(br, d - a.r); } t.by = by; t.byLine = bl; t.byLineR = br; });
        }
        DN_FN void Areas() { if (K.anyArea) p.Each(B.nFoe, [&](int i) { for (int k = 0; k < w.nTop; ++k) w.d[k][i] = Dist(A[Foe0() + i], A[w.top[k]]); }); }   // after the cap: it stands where the counts stood
        DN_FN void Members() {
            const int f0 = Foe0(), nf = B.nFoe; const float foc = U.focus[Kernel::RankRow(static_cast<u8>(B.rank))], strike = Strike2(); const bool scr = Has(cScroll);
            p.Each(static_cast<int>(w.party), [&](int i) { const ActorD& a = A[i]; MemW& m = w.m[i]; const bool self = i == 0; const float hp = C01(a.hp / a.hpMax); m.bits = a.bits; m.dist = a.dist; m.missing = Mx(a.hpMax - a.hp, 0.0f); m.best = m.bestAny = 0.0f; m.fast = m.fastAny = 0; m.reached = 0;
                float in = 0.0f, thr = 0.0f; bool hurt = false, melee = false;
                for (int j = 0; j < nf; ++j) { const ActorD& f = A[f0 + j]; const bool on = f.tgt == i, out = (f.bits & (aPar | aFlee)) != 0; const float d = Dist(f, a); melee |= d <= B.meleeReach; if (out) continue; const bool c = Close(f); if (c ? d <= strike : on) hurt = true; if (!on) continue; const float q = DpsOn(f, a); thr += q; if (!(c && d > strike)) in += q; }
                const float ttl = self ? w.selfTtl : Ttl(a.hp, Mx(in, a.loss)), hits = a.maxHit > 0.0f ? a.hp / a.maxHit : kInf;
                m.hold = hurt && DeathWinFloor(Ttl(a.hp, thr), U.worth) > 0.0f; const bool need = hp < Prune::kHealFull; m.need = need ? S(Tm<F::CastHeal, C::HealNeed>(), hp) : -2.0f;   // -2 = not hurt: no heal
                float x = kInf; if (ttl < kInf) x = ttl / 10.0f; if (hits < kInf && U.hitsDiv > 0.0f) x = Mn(x, hits / U.hitsDiv); m.hp = hp; m.urgX = x < kInf ? C01(x) : -1.0f; m.urg = x < kInf ? S(Tm<F::CastHeal, C::HealUrgency>(), C01(x)) : -1.0f;
                m.claim = (a.bits & aHealed) ? Tm<F::CastHeal, C::HealClaimed>().s1 : -1.0f; const u32 s = self ? 0u : Sight3(a, true); const float lx = s == 1u ? 1.0f : s == 2u ? 0.5f : 0.0f; m.los = s ? S(Tm<F::CastHeal, C::Los>(), lx) : -1.0f;
                const bool dying = ttl < 5.0f || hp < (self ? U.dySelf : U.dyAlly) || hits <= U.dyHits; m.dying = dying; m.focus = (a.bits & aPlayer) ? foc : 1.0f;
                m.boost = Eb(Tm<F::CastHeal, C::BoostDowned>(), a.bits & aDowned) * Eb(Tm<F::CastHeal, C::BoostFleeHeal>(), self && Is(bFlee)) * Eb(Tm<F::CastHeal, C::BoostRecipientDying>(), dying); m.inMelee = melee ? 1.0f : 0.0f;
                m.tier = (a.light >= 0.0f ? 0 : 2) + ((a.bits >> 26 & 3u) ? 1 : 0);
                if (scr) { constexpr F q = F::Scroll, h = F::CastHeal; m.needS = need ? S(Tm<q, C::HealNeed, h>(), hp) : -2.0f; m.losS = s ? S(Tm<q, C::Los, h>(), lx) : -1.0f; m.boostS = Eb(Tm<q, C::BoostDowned, h>(), a.bits & aDowned) * Eb(Tm<q, C::BoostFleeHeal, h>(), self && Is(bFlee)); } });
            p.One([&] { if (w.m[0].hold) for (u32 i = 1; i < w.party; ++i) w.m[i].hold = 1; });   // the healer himself exposed holds every heal but his own
        }

        // ── 3. everything but the casts ──
        DN_FN void Swings() {
            if (Is(bFlee) || Is(bGuard)) return; const PostureKind dr = Drawn(); const bool ranged = RangedDrawn(), blade = Blade(); const float fitA = Fit<F::Attack>(), fitP = Fit<F::PowerAttack>(), fitT = Fit<F::Taunt>();
            p.Each(w.nTop, [&](int k) { const TgtW& t = w.t[k]; const ActorD& f = A[t.slot]; if (blade && w.anyReach && Unreach(f)) return; if ((f.bits & aNoAppr) && !(dr == PostureKind::Bow && f.dist <= Mx(0.0f, U.bowRange))) return;
                const bool off = w.hold && (f.bits >> 24 & 3u) == 2u && !Strike(f), cur = t.slot == B.curTgt, onP = (f.bits & aOnPlayer) != 0; const float thr = Mn(Mx(f.level / A[0].level, 0.0f), 2.0f) * 0.5f, reach = Combo(f);
                const float eng = onP ? 1.0f : (f.bits & aOnMe) ? 2.0f / 3.0f : (f.bits & aOnAlly) ? 1.0f / 3.0f : 0.0f; const bool strikeB = Is(bSneak) && (f.bits >> 24 & 3u) == 2u; const u32 fs = 1u << (t.slot - Foe0());
                if (!off && !(Is(bMeleeOnly) && (f.bits & aNoMelee))) {
                    constexpr F A_ = F::Attack; p.Take(&w.made); float chase = -1.0f, rng = -1.0f; const bool wv = (f.bits & (aWaived | aNoAppr)) != 0; const auto cap = [&](float x, float edge) { return wv ? Mn(x, edge) : x; };
                    if (!ranged) { const float cc = Mx(B.chaseCap, 0.0f), r = Mx(reach, 0.0f); if (cc > 0.0f) chase = S(Tm<A_, C::RangeChase>(), cap(t.dist / cc, 1.0f)); else if (r > 0.0f) chase = S(Tm<A_, C::RangeChase>(), cap(t.dist / (r * 20.0f), 1.0f)); }
                    else if (B.chaseCap > 0.0f) rng = S(Tm<A_, C::RangeSpell>(), cap(t.dist / B.chaseCap, U.waivedX));
                    const float s = Prod(chase, rng, Los1(Tm<A_, C::Los>(), f, ranged, cur), S(Tm<A_, C::FoeThreat>(), thr), S(Tm<A_, C::FoeEngaged>(), eng), Sb(Tm<A_, C::PlayerTarget>(), t.slot == B.playerTgt), Sb(Tm<A_, C::CurrentTarget>(), cur), S(Tm<A_, C::FoeFinish>(), t.hpPct), fitA);
                    Push(s * R.fam[0] * R.role[static_cast<int>(ranged ? RoleTag::Ranged : RoleTag::Melee)] * t.focus * Eb(Tm<A_, C::BoostCaster>(), f.bits & aCaster) * Eb(Tm<A_, C::BoostControlled>(), f.bits & aPar) * Eb(Tm<A_, C::BoostStrike>(), strikeB), Id(A_, t.slot, 0));
                }
                if (!off && Is(bPower) && blade && !(f.bits & aNoMelee)) {
                    constexpr F A_ = F::PowerAttack; p.Take(&w.made); const float r = SwingReach(f);
                    if (!(B.hardPower & fs)) { const float s = Prod(r > 0.0f ? S(Tm<A_, C::RangeMelee>(), t.dist / r) : -1.0f, Los1(Tm<A_, C::Los>(), f, false, cur), S(Tm<A_, C::FoeThreat>(), thr), S(Tm<A_, C::FoeEngaged>(), eng), Sb(Tm<A_, C::PlayerTarget>(), t.slot == B.playerTgt), Sb(Tm<A_, C::CurrentTarget>(), cur),
                                         S(Tm<A_, C::FoeFinish>(), t.hpPct), fitP, Sb(Tm<A_, C::FoeBlocking>(), f.bits & aBlocking), S(Tm<A_, C::SelfStamina>(), Pool(1)), Sb(Tm<A_, C::FoeStronger>(), f.level > A[0].level));
                    Push(s * R.fam[1] * R.role[static_cast<int>(RoleTag::Melee)] * t.focus * Eb(Tm<A_, C::BoostCaster>(), f.bits & aCaster) * Eb(Tm<A_, C::BoostControlled>(), f.bits & aPar) * Eb(Tm<A_, C::BoostStrike>(), strikeB), Id(A_, t.slot, 0)); }
                }
                if (Is(bTauntOk) && (f.bits & (aOnAlly | aOnPlayer)) && !w.quiet) {
                    constexpr F A_ = F::Taunt; p.Take(&w.made); if ((f.bits & aTaunted) || (B.hardTaunt & fs)) return; const float r = Mx(B.tauntReach, 0.0f), ttl = Ttl(A[0].hp, w.threatOnMe + ((f.bits & aOnMe) ? 0.0f : DpsOn(f, A[0]))); const bool fin = ttl < kInf;
                    const float s = Prod(r > 0.0f ? S(Tm<A_, C::RangeTaunt>(), t.dist / r) : -1.0f, Los1(Tm<A_, C::Los>(), f, false, false), Sb(Tm<A_, C::FoeOnAlly>(), f.bits & aOnAlly), Sb(Tm<A_, C::FoeOnPlayer>(), onP), fin ? -1.0f : S(Tm<A_, C::TauntSelfHp>(), w.selfHp), fitT,
                                         fin ? S(Tm<A_, C::TauntSurvive>(), C01(ttl / 12.0f)) : -1.0f, S(Tm<A_, C::TauntChance>(), Mn(Mx(0.5f + 0.05f * (A[0].level - f.level), 0.1f), 0.9f)));
                    Push(s * R.fam[2] * R.role[0] * t.focus * Eb(Tm<A_, C::BoostPlayerDying>(), PlayerTtl() < 5.0f) * (Is(bMortal) && fin ? E(Tm<A_, C::MortalTaunt>(), C01(ttl / 12.0f)) : 1.0f), Id(A_, t.slot, 0));
                } });
        }
        // a blow's line of sight, from his own eye or the engine's. hold: the last target stays a target while he is hidden for a moment
        [[nodiscard]] DN_FN float Los1(const Term& c, const ActorD& f, bool own, bool hold) const { const u32 s = Sight3(f, own); if (!s) return -1.0f; const float oc = own ? f.occl : f.occlE; return S(c, s == 1u || (hold && s == 3u && U.occlHold > 0.0f && oc > 0.0f && oc < U.occlHold) ? 1.0f : s == 2u ? 0.5f : 0.0f); }
        [[nodiscard]] DN_FN float TtlOf(int i) const { const int f0 = Foe0(); const float strike = Strike2(); float in = 0.0f;   // Ttl under IncomingOn, of an ally
            for (int j = 0; j < B.nFoe; ++j) { const ActorD& f = A[f0 + j]; if (f.tgt != i || (f.bits & (aPar | aFlee)) || (Close(f) && Dist(f, A[i]) > strike)) continue; in += DpsOn(f, A[i]); } return Ttl(A[i].hp, Mx(in, A[i].loss)); }
        [[nodiscard]] DN_FN float PlayerTtl() const { for (int i = 1; i <= B.nAlly; ++i) if (A[i].bits & aPlayer) return TtlOf(i); return kInf; }
        // the single rows: hold, step, regroup, give ground, disengage, back off, block, bash, decast
        DN_FN void Singles() {
            p.One([&] {
                const PostureKind dr = Drawn(); (void)dr; const bool ranged = RangedDrawn(), blade = Blade(); const int f0 = Foe0(), nf = B.nFoe; const float strike = Strike2(), rl = R.role[0];
                if (w.hold) {
                    const float l = A[0].light; ++w.made; if (!w.strike) Push(Prod(Fit<F::Sneak>(), l >= 0.0f ? S(Tm<F::Sneak, C::SelfLight>(), l) : -1.0f) * R.fam[static_cast<int>(F::Sneak)] * rl, Id(F::Sneak, 0, 0));
                    if (Is(bStep) && !w.strike) { int best = -1; for (int i = 0; i < nf; ++i) { const ActorD& f = A[f0 + i]; if (f.bits & (aPar | aFlee)) continue; if (best < 0 || f.dist < A[best].dist) best = f0 + i; } if (best >= 0) { ++w.made; if (!Has(cHardStep)) Push(Prod(Fit<F::Step>()) * R.fam[static_cast<int>(F::Step)] * rl, Id(F::Step, best, 0)); } }
                }
                for (int i = 0; i < B.nLight; ++i) { const LightRow& l = T.lights[B.light0 + i]; ++w.made; const u32 id = Id(F::Decast, l.slot, i); Push(Prod(Sb(Tm<F::Decast, C::LightOnStealth>(), true)) * R.fam[static_cast<int>(F::Decast)] * rl, id, false, Same(id, l.form)); }
                if (!nf || Is(bFlee)) return;
                if (Has(cRegroup)) for (int i = 1; i <= B.nAlly; ++i) { const ActorD& a = A[i]; if ((a.bits & aDowned) || !(a.bits & (aPlayer | aHealer))) continue; ++w.made; if (B.hardRegroup >> i & 1u) continue;
                    bool any = false, safer = true; for (int j = 0; j < nf && safer; ++j) { const ActorD& f = A[f0 + j]; if (!(f.bits & aOnMe) || (f.bits & (aPar | aFlee))) continue; const float d = Dist(f, A[0]); if (Close(f) && d > strike) continue; any = true; if (Dist(f, a) < d + 150.0f) safer = false; }
                    float need = 0.0f; const float ttl = TtlOf(i); if ((a.bits & aPlayer) && ttl < kInf) need = C01(1.0f - ttl / 10.0f); if (any && safer && w.selfTtl < kInf) need = Mx(need, C01(1.0f - w.selfTtl / 8.0f)); if (a.bits & aHealer) need = Mx(need, C01((0.6f - w.selfHp) / 0.6f));
                    Push(Prod(S(Tm<F::Regroup, C::RegroupNeed>(), need), S(Tm<F::Regroup, C::RegroupFar>(), Mx(a.dist, 0.0f) / 1000.0f)) * R.fam[static_cast<int>(F::Regroup)] * rl, Id(F::Regroup, i, 0)); }
                int swing = -1, line = -1, close = -1; u32 taunted = 0, found = 0, counted = 0; bool threat = false; int press = 0;
                for (int i = 0; i < nf; ++i) { const ActorD& f = A[f0 + i]; if (f.bits & (aPar | aFlee)) continue; ++counted; found += (f.bits >> 24 & 3u) == 1u; if (!(f.bits & aOnMe)) continue; threat = true; if (f.dist <= strike) ++press; if (Close(f) && (close < 0 || f.dist < A[close].dist)) close = f0 + i;
                    if ((f.bits & aSwing) && f.dist <= strike && (swing < 0 || f.dist < A[swing].dist)) swing = f0 + i; if (f.bits & aTauntMe) { ++taunted; if (f.dist <= strike && (line < 0 || f.dist < A[line].dist)) line = f0 + i; } }
                if (Has(cGround) && close >= 0) { ++w.made; const float d = Mx(A[close].dist, 0.0f); float need = w.selfTtl < kInf ? C01(1.0f - w.selfTtl / 6.0f) : 0.0f; if (ranged && w.threatTtl < kInf) need = Mx(need, C01(1.0f - d / 450.0f) * C01((20.0f - w.threatTtl) / 12.0f));
                    if (!Has(cHardGround)) Push(S(Tm<F::GiveGround, C::GroundNeed>(), need) * R.fam[static_cast<int>(F::GiveGround)] * rl, Id(F::GiveGround, close, 0)); }
                if (Is(bConceal)) { const bool hide = Is(bSneakCls) && Is(bDiseng) && found, flee = !Is(bSneakCls) && Is(bDiseng) && w.selfHp <= Disengage::kFleeHealthLine && threat;
                    if (hide || flee) { ++w.made; if (!Has(cHardDis)) Push(S(Tm<F::Disengage, C::DisengageNeed>(), !hide ? Danger(ranged, w.nearHas) : static_cast<float>(found) / static_cast<float>(counted ? counted : 1u)) * R.fam[static_cast<int>(F::Disengage)] * rl, Id(F::Disengage, 0, 0)); } }
                if (Is(bBackOff) && !Is(bGuard)) { float need = MageNeed(strike); if (Is(bPressed) && press >= 2) need = Mx(need, Mn(1.0f, 0.6f + 0.2f * static_cast<float>(press - 2))); if (need > 0.0f) { ++w.made; if (!Has(cHardBack)) Push(S(Tm<F::BackOff, C::BackOffNeed>(), C01(need)) * R.fam[static_cast<int>(F::BackOff)] * rl, Id(F::BackOff, 0, 0)); } }
                if (w.selfHp < B.drinkLine && B.potion[0] > 0) taunted = 0; const bool guardLine = taunted >= kGuardLineFoes && line >= 0;
                if (Is(bBlockRoad) && Is(bBlock) && blade && (swing >= 0 || guardLine)) { ++w.made; const float x = taunted >= kGuardLineFoes ? 1.0f : swing < 0 ? 0.0f : U.blockBase + (1.0f - U.blockBase) * (w.selfTtl < kInf ? C01(1.0f - w.selfTtl / 8.0f) : 0.0f);
                    if (Is(bGuard) || !Has(cHardBlock)) Push(S(Tm<F::Block, C::BlockNeed>(), x) * Eb(Tm<F::Block, C::BoostGuardLine>(), taunted >= kGuardLineFoes) * R.fam[static_cast<int>(F::Block)] * rl, Id(F::Block, swing >= 0 ? swing : line, 0)); }
                if (Has(cBash) && blade && !Is(bGuard)) for (int k = 0; k < w.nTop; ++k) { const TgtW& t = w.t[k]; const ActorD& f = A[t.slot]; if (f.bits & aNoMelee) continue; ++w.made; if (B.hardBash >> (t.slot - f0) & 1u) continue; const float r = SwingReach(f);
                    Push(Prod(r > 0.0f ? S(Tm<F::Bash, C::RangeMelee>(), t.dist / r) : -1.0f, Los1(Tm<F::Bash, C::Los>(), f, false, false), S(Tm<F::Bash, C::BashNeed>(), (f.bits & aCasting) ? 1.0f : (f.bits & aOnMe) ? 0.4f : 0.15f), S(Tm<F::Bash, C::SelfStamina>(), Pool(1)), S(Tm<F::Bash, C::FoeThreat>(), Mn(Mx(f.level / A[0].level, 0.0f), 2.0f) * 0.5f))
                         * R.fam[static_cast<int>(F::Bash)] * R.role[static_cast<int>(RoleTag::Melee)] * t.focus, Id(F::Bash, t.slot, 0)); }
            });
        }
        // the running / the spot action's key, where a key is a form and several rows can have it
        [[nodiscard]] DN_FN u32 Same(u32 id, u32 form) const { const u32 m = 0xFFFF0000u; return ((id & m) == (B.runId & m) && form == B.runForm ? kRun : 0u) | ((id & m) == (B.spotId & m) && form == B.spotForm ? kSpot : 0u); }
        // MageBackOffNeed: the spells in his hands
        [[nodiscard]] DN_FN float MageNeed(float strike) const {
            const PostureKind dr = Drawn(); if (!(dr == PostureKind::None || dr == PostureKind::Staff) || Is(bNoSpells)) return 0.0f;
            const auto range = [&](int r, float& des, float& mn) { const u32 b = T.r.bits[r]; mn = 0.0f; if (b & kTouch) { des = 0.8f * Mx(B.meleeReach, 0.0f); return; } if (b & kSelf) { des = 0.8f * Mx(T.r.foeU[r], 0.0f); return; } const float re = Mx(T.r.reach[r], 0.0f); des = ((b & kConc) ? 0.8f : 0.9f) * re; if (re > 0.0f && (!(b & kConc) || re >= strike)) mn = Reposition::kMinimumFrac * des; };
            const auto close = [&](int r) { return CloseRow(T.r.bits[r], T.r.reach[r], T.r.foeU[r], strike); };
            const bool closeOk = !w.closeRef || K.farRow < 0 || close(row0 + K.farRow); float tDes = 0, tMin = 0, dDes = 0, dMin = 0; int tr = -1, dr2 = -1;
            for (int h = 0; h < 2; ++h) { const int e = h ? B.eq1 : B.eq0; if (e < 0 || (h && e == B.eq0)) continue; const int r = row0 + e; if (!closeOk && close(r)) continue; float de, mi; range(r, de, mi); if (!(de > 0.0f)) continue; if (T.r.bits[r] & kTouch) { if (tr < 0 || de < tDes) { tDes = de; tMin = mi; tr = e; } } else if (dr2 < 0 || de < dDes) { dDes = de; dMin = mi; dr2 = e; } }
            if (!closeOk && tr < 0 && dr2 < 0) { range(row0 + K.farRow, dDes, dMin); dr2 = K.farRow; }
            const bool mixed = tr >= 0 && dr2 >= 0, chosen = mixed && !Is(bTouchSpent) && B.chosen == tr; const float mn = mixed ? (chosen ? tMin : dMin) : tr >= 0 ? tMin : dMin; if (!(mn > 0.0f)) return 0.0f; const bool back = mixed && Is(bTouchSpent); float need = 0.0f; const int f0 = Foe0();
            for (int i = 0; i < B.nFoe; ++i) { const ActorD& f = A[f0 + i]; if ((f.bits & (aPar | aFlee)) || (!((f.bits & aOnMe) && Close(f)) && !back)) continue; if (f.dist < mn) need = Mx(need, C01(1.0f - f.dist / mn)); }
            return need; }

        // ── potions and food ──
        [[nodiscard]] DN_FN float Pool(int i) const { return i == 0 ? w.selfHp : i == 1 ? (B.spMax > 0.0f ? C01(B.sp / B.spMax) : 1.0f) : B.mpMax > 0.0f ? C01(B.mp / B.mpMax) : 1.0f; }
        [[nodiscard]] DN_FN float RestoreNeed(int i) const { const float pct = Pool(i); float win = 0.0f; if (w.nTop) win = i == 0 ? DeathWinFloor(w.selfTtl, U.worth) : i == 1 ? (Is(bPower) && Has(cKitMelee) ? PoolWinFloor(pct, U.worth.staminaWinLine, U.worth) : 0.0f) : (w.castsWanted > 0.0f && !Has(cOtherOff) ? PoolWinFloor(pct, U.worth.magickaWinLine, U.worth) : 0.0f);
            return Mx((1.0f - WorthUnit(pct)) * U.worth.restoreUseWeight, ResourceNeed(pct, w.pressure, B.drinkLine, i == 0, U.worth, win)); }
        [[nodiscard]] DN_FN float ItemNeed(u32 kinds, u32 restores) const { float n = -1.0f; for (int f = 0; f < 3; ++f) if (restores >> f & 1u) n = Mx(n, RestoreNeed(f));
            constexpr u32 rg = static_cast<u32>(BuffKind::RegenHealth); if (kinds & ((1u << rg) - 1u)) n = Mx(n, w.pressure); for (int f = 0; f < 3; ++f) if (kinds >> (rg + static_cast<u32>(f)) & 1u) n = Mx(n, ResourceNeed(Pool(f), w.pressure, B.drinkLine, false, U.worth)); return n; }
        [[nodiscard]] DN_FN float WorthOf(float need, float value, int count, bool restore) const { return !(need >= 0.0f) ? -1.0f : Worth(need, CostShare(value, B.gold, U.worth, count, restore)); }
        [[nodiscard]] DN_FN bool Passes(const Term& c, float worth) const { return worth < 0.0f || E(c, C01(worth)) > 0.0f; }
        [[nodiscard]] DN_FN bool FoodOk(int i) const { if (B.food < 0 || B.potion[i] > 0) return false; const FoodD& q = T.foods[B.food]; if (q.count[i] <= 0 || !q.form[i]) return false; const float m = i == 0 ? A[0].hpMax : i == 1 ? B.spMax : B.mpMax; return !(m > 0.0f && q.mag[i] < U.worth.foodMinGain * m); }
        DN_FN void Potions() {
            if (!Is(bBook) || Is(bFlee) || !B.nPot) return;
            p.One([&] { constexpr F f = F::DrinkBuff; const PostureKind dr = Drawn(); const bool blade = Blade(); const float rl = R.role[0], start = S(Tm<f, C::FightStart>(), Mx(0.0f, B.combatSec) / 6.0f);
                for (int i = 0; i < B.nPot; ++i) { const PotRow& q = T.pots[B.pot0 + i]; const BuffKind k = static_cast<BuffKind>(q.bits & 31u); const u32 use = q.bits >> 5 & 7u, rs = q.bits >> 10 & 7u;
                    if (use == uWeapon ? !(blade || dr == PostureKind::Bow) : use == uBlade ? !blade : use == uBow ? dr != PostureKind::Bow : use == uSneak ? !Is(bSneak) : false) continue;
                    float need = ItemNeed(q.kinds | 1u << (q.bits & 31u), rs); if ((q.bits & pOpen) && need >= 0.0f) need = 1.0f; const float worth = WorthOf(need, q.value, q.count, rs != 0); if (IsFortify(k) && worth < U.worth.floor) continue;
                    ++w.made; if ((q.bits & pActive) || !Passes(Tm<f, C::ConsumableWorth>(), worth)) continue; float s = 1.0f;
                    if (IsResist(k)) { const int av = ResistAvOf(k); float num = 0.0f, den = 0.0f; for (int j = 0; j < w.nTop; ++j) { const ActorD& a = A[w.top[j]]; const float g = (a.bits & aOnMe) ? 1.0f : 0.5f; den += g; if (k == BuffKind::ResistMagic ? (a.bits & aCaster) || a.inAv >= 0 : a.inAv == av) num += g; } s = S(Tm<f, C::BuffThreat>(), C01(den > 0.0f ? num / den : 0.0f)); }
                    else if (IsFortify(k)) s = start; else if (IsRegen(k)) s = S(Tm<f, C::DrinkNeed>(), Pool(static_cast<int>(k) - static_cast<int>(BuffKind::RegenHealth)));
                    const u32 id = Id(f, 0, i); Push(s * R.fam[static_cast<int>(f)] * rl, id, false, Same(id, q.form)); } });
        }
        // after the heals: retreat and the drinks (both read how good his best heal is)
        DN_FN void AfterHeals() {
            p.One([&] {
                const bool ranged = RangedDrawn(), mortal = Is(bMortal); const float rl = R.role[0];
                if (!Is(bFlee) && Is(bDiseng) && B.nFoe > 0 && !(w.bestHeal > U.noHealRetreat)) Push(S(Tm<F::Retreat, C::RetreatDanger>(), Danger(ranged, w.nearHas)) * Eb(Tm<F::Retreat, C::BoostMortalDanger>(), mortal) * R.fam[static_cast<int>(F::Retreat)] * rl, Id(F::Retreat, 0, 0));
                if (!Is(bBook)) return;
                for (int i = 0; i < 3; ++i) { const bool pot = B.potion[i] > 0; if (!pot && !FoodOk(i)) continue; float worth; if (pot) worth = WorthOf(RestoreNeed(i), B.potionValue[i], B.potion[i], true); else { const FoodD& q = T.foods[B.food]; worth = WorthOf(ItemNeed(q.kinds[i], q.restores[i]), q.value[i], q.count[i], true); }
                    const int row = pot ? 0 : 1;
                    if (i == 0) { constexpr F f = F::DrinkHealth; if (w.bestHeal > U.noHealDrink || !Passes(Tm<f, C::ConsumableWorth>(), worth)) continue; Push(S(Tm<f, C::DrinkNeed>(), w.selfHp) * Eb(Tm<f, C::BoostMortalDanger>(), mortal) * Eb(Tm<f, C::BoostFleeHeal>(), Is(bFlee)) * R.fam[static_cast<int>(f)] * rl, Id(f, 0, row)); }
                    else if (i == 1) { constexpr F f = F::DrinkStamina; if (Passes(Tm<f, C::ConsumableWorth>(), worth)) Push(S(Tm<f, C::DrinkNeed>(), Pool(1)) * R.fam[static_cast<int>(f)] * rl, Id(f, 0, row)); }
                    else { constexpr F f = F::DrinkMagicka; if (Passes(Tm<f, C::ConsumableWorth>(), worth)) Push(Prod(S(Tm<f, C::DrinkNeed>(), Pool(2)), w.castsWanted < 0.0f ? -1.0f : S(Tm<f, C::MagickaBuys>(), C01(w.castsWanted / 3.0f))) * R.fam[static_cast<int>(f)] * rl, Id(f, 0, row)); } }
            });
        }

        // ── 4. the casts ── what is MADE (counts against the cap and queues questions) is apart from what is SCORED
        [[nodiscard]] DN_FN u32 Dyn(int i) const { return B.rowMask < 0 ? 0u : T.rowMask[B.rowMask + i]; }
        // the foes WillWork refused his row i for, those whose live effects replace the spell's, those WillWork said yes for: a bit a foe
        [[nodiscard]] DN_FN u32 No(int i) const { return B.rowNo < 0 ? 0u : T.rowNo[B.rowNo + i]; }
        [[nodiscard]] DN_FN u32 Fx(int i) const { return B.rowFx < 0 ? 0u : T.rowFx[B.rowFx + i]; }
        [[nodiscard]] DN_FN u32 Yes(int i) const { return B.rowYes < 0 ? 0u : T.rowYes[B.rowYes + i]; }
        [[nodiscard]] DN_FN bool Pays(float cost) const { return !(cost > 0.0f) || (B.mpMax > 0.0f && cost <= B.mp); }
        [[nodiscard]] DN_FN float Rate(u32 bits, float v) const { return !(v > 0.0f) || !(bits & kMeas) ? 0.0f : (bits & kConc) || !(U.castSec > 0.0f) ? v : v / U.castSec; }
        [[nodiscard]] DN_FN float RawOn(u32 bits, float dmg, const TgtW& t) const { const u32 e = bits >> 12 & 7u, prim = (bits & kPoison) ? 1u : 5u; return dmg * (e == prim ? 1.0f : t.fe[e]) * ((bits & kPoison) ? t.fPoi : t.fMag); }
        struct Self { float aff, res; };   // the spell's own part of a cast's considerations
        template <F f> [[nodiscard]] DN_FN Self Own(float cost) const { Self s{ -1.0f, -1.0f }; if (cost > 0.0f && B.mpMax > 0.0f) { const float x = (B.mp - cost) / B.mpMax; s.aff = S(Tm<f, C::Affordable>(), x); s.res = S(Tm<f, C::MpReserve>(), x); } return s; }
        template <F f> [[nodiscard]] DN_FN float Cool(int row, int slot) const { const Term& c = Tm<f, C::CooldownSoft>(); if (!(U.softSec > 0.0f)) return -1.0f; for (int i = 0; i < B.nSoft; ++i) { const SoftRow& q = T.soft[B.soft0 + i]; if (q.row == row && q.slot == slot) return S(c, Mn(1.0f, Mx(0.0f, q.since) / U.softSec)); } return c.s1; }
        // the scroll rows' own two considerations, and their stock (0 = he has none, or no road: the row is not made)
        [[nodiscard]] DN_FN int Stock(int i) const { return static_cast<int>(Dyn(i) >> mStock); }
        // a row's own gates, before any target
        [[nodiscard]] DN_FN bool RowOk(int i, u32 b, bool scroll) const { if (w.quiet && !(b & kSilent)) return false; if (scroll ? !Has(cScroll) || Stock(i) <= 0 : !(Is(bOnClass) || Is(bMastered))) return false; return HandOk(b) && Pays(T.r.cost[row0 + i]); }
        [[nodiscard]] DN_FN bool FoeRowOk(int i, u32 b, bool scroll) const { const int r = row0 + i; return !Is(bFlee) && RowOk(i, b, scroll) && !((b & kSelf) && !(T.r.area[r] > 0.0f)) && !(!scroll && w.closeRef && CloseRow(b, T.r.reach[r], T.r.foeU[r], Strike2())); }
        [[nodiscard]] DN_FN bool PastCap(int i, const TgtW& t) const { const float c = T.r.cap[row0 + i]; return c > 0.0f && A[t.slot].level > c; }
        [[nodiscard]] DN_FN bool MadeFoe0(int i, u32 b, const TgtW& t) const { return !(t.bits & aNoAppr) && !((b & kUndead) && !(t.bits & aUndead)) && !((b & kSelf) && !(t.dist <= T.r.foeU[row0 + i])) && !(Fx(i) >> (t.slot - Foe0()) & 1u); }
        [[nodiscard]] DN_FN bool MadeFoe(int i, u32 b, bool off, const TgtW& t) const { if (!MadeFoe0(i, b, t)) return false; if (K.anyCap && PastCap(i, t) && (No(i) >> (t.slot - Foe0()) & 1u)) return false; const float d = T.r.dmg[row0 + i]; return !(off && (b & kMeas) && d > 0.0f && !(RawOn(b, d, t) > 0.0f)); }
        [[nodiscard]] DN_FN bool Road(int i, u32 b, int m) const { return m == 0 || !(b & kSelf) || (b & kRoad) || (Dyn(i) >> (mRoad + m) & 1u); }
        [[nodiscard]] DN_FN bool Far(const MemW& m, bool self, float reach) const { return !self && ((reach > 0.0f && m.dist > reach) || (m.bits >> 20 & 3u) == 3u); }
        [[nodiscard]] DN_FN bool MadeHeal(int i, u32 b, int m, bool scroll) const { const MemW& q = w.m[m]; return q.need >= -1.0f && Road(i, b, m) && !Far(q, m == 0, T.r.reach[row0 + i]) && !(!scroll && (b & (kConc | kTouch)) && q.hold && q.fast); }
        [[nodiscard]] DN_FN bool MadeBuff(int i, u32 b, int m) const { return Road(i, b, m) && !(Dyn(i) >> (mActive + m) & 1u) && !Far(w.m[m], m == 0, T.r.reach[row0 + i]); }
        [[nodiscard]] DN_FN int MadeOf(int i, int upTo) const {   // how many of a row's first `upTo` targets are made
            const int g = Group(i); const u32 b = T.r.bits[row0 + i]; const bool sc = g >= gScOff; int c = 0;
            if (g == gOff || g == gCtl || g == gScOff || g == gScCtl) { if (FoeRowOk(i, b, sc)) for (int k = 0; k < K::Min(upTo, w.nTop); ++k) c += MadeFoe(i, b, g == gOff || g == gScOff, w.t[k]); }
            else if (!RowOk(i, b, sc)) return 0;
            else if (g == gHeal || g == gScHeal) { for (int m = 0; m < K::Min(upTo, static_cast<int>(w.party)); ++m) c += MadeHeal(i, b, m, sc); }
            else if (g == gBuff || g == gScBuff) { for (int m = 0; m < K::Min(upTo, static_cast<int>(w.party)); ++m) c += MadeBuff(i, b, m); }
            else c = upTo > 0 && !(g == gSum && (Dyn(i) >> mSummon & 1u));
            return c; }
        // THE CAP: the decision reads the first maxCand candidates in the order they are made. Most boards cannot have so many: that is seen by a bound, no row is counted
        DN_FN void CapLimit() {
            p.One([&] { if (!Is(bFlee) && Is(bDiseng) && B.nFoe > 0) ++w.made; if (Is(bBook)) for (int i = 0; i < 3; ++i) w.made += B.potion[i] > 0 || FoodOk(i);
                const int foes = K.at[gHeal] + K.at[gScHeal] - K.at[gScOff], own = K.at[gBuff] - K.at[gHeal] + K.at[gSum] - K.at[gBuff] + K.at[gN] - K.at[gScHeal]; w.total = w.made + (Is(bGuard) || !Is(bBook) ? 0 : foes * w.nTop + own * static_cast<int>(w.party) + K.at[gScOff] - K.at[gSum]); if (w.made > U.maxCand) w.bad |= xNonCast; });
            const int n = K.at[gN]; if (w.total <= U.maxCand) return; if (n > kCapRows) { p.One([&] { w.bad |= xRows; }); return; }
            p.Each(n, [&](int i) { w.cnt[T.r.book[row0 + i]] = static_cast<u8>(MadeOf(i, 8)); });
            p.One([&] { int sum = w.made; w.limBook = 0x7FFFFFFF; for (int i = 0; i < n; ++i) { if (sum + w.cnt[i] > U.maxCand && w.limBook == 0x7FFFFFFF) { w.limBook = i; w.limLeft = U.maxCand - sum; } sum += w.cnt[i]; } w.total = sum; if (sum > U.maxCand) w.flags |= oOverCap; });
        }
        [[nodiscard]] DN_FN bool InCap(int i, int k) const { const int at = T.r.book[row0 + i]; return at < w.limBook || (at == w.limBook && MadeOf(i, k) < w.limLeft); }   // the row's k-th target, itself made
        // what the board says about pairs beside the pick: a friend in the line of fire, a level cap nobody has answered for
        DN_FN void Pairs() {
            bool any = K.anyCap || (K.anyArea && B.nAlly > 0); for (int k = 0; k < w.nTop; ++k) any |= (w.t[k].bits >> 31) != 0; if (!any || Is(bFlee) || !w.nTop) return;
            const int n0 = K.at[gHeal], n = n0 + K.at[gScHeal] - K.at[gScOff];
            p.Each(n, [&](int i0) { const int i = i0 < n0 ? i0 : i0 - n0 + K.at[gScOff], r = row0 + i; const bool sc = i0 >= n0; const u32 b = T.r.bits[r]; u32 out = 0; if (FoeRowOk(i, b, sc)) { const bool off = sc ? i < K.at[gScCtl] : i < K.at[gCtl]; const float area = T.r.area[r];
                    for (int k = 0; k < w.nTop; ++k) { const TgtW& t = w.t[k]; const int fs = t.slot - Foe0(); if (K.anyCap && MadeFoe0(i, b, t) && PastCap(i, t) && !(No(i) >> fs & 1u) && !(Yes(i) >> fs & 1u)) out |= 256u << k;
                        if (!(b & (kSelf | kTouch)) && ((t.bits >> 31) || (area > 0.0f && t.minAlly <= area + Estimate::kFireBodyPad)) && MadeFoe(i, b, off, t)) out |= 1u << k; } }
                T.pairs[B.pair0 + i] = static_cast<u16>(out); if (out) p.Or(&w.flags, ((out & 0xFFu) ? static_cast<u32>(oFire) : 0u) | ((out >> 8) ? static_cast<u32>(oCap) : 0u)); });
            p.One([&] { w.flags |= 1u << 31; });   // the pair words were written
        }
        DN_FN void Yard() {   // his best castable damage on each foe
            p.Each(K.at[gCtl], [&](int i) { const int r = row0 + i; const u32 b = T.r.bits[r]; const float dmg = T.r.dmg[r]; if (!(b & kMeas) || !(dmg > 0.0f) || !HandOk(b) || !Pays(T.r.cost[r]) || !(Is(bOnClass) || Is(bMastered))) return; const bool self = b & kSelf; const float area = T.r.area[r]; if (self && (!(area > 0.0f) || w.minAllySelf <= area + 448.0f || !ByOk(b, area, w.bySelf))) return;
                const float foeU = T.r.foeU[r], reach = Mx(0.0f, (b & kTouch) ? B.meleeReach : self ? foeU : T.r.reach[r]); const u32 dyn = No(i);
                for (int k = 0; k < w.nTop; ++k) { TgtW& t = w.t[k]; if (((b & kUndead) && !(t.bits & aUndead)) || (dyn >> (t.slot - Foe0()) & 1u) || (reach > 0.0f && t.dist > reach * 1.15f) || (self && !(t.dist <= reach))) continue;
                    const float raw = RawOn(b, dmg, t), rate = Rate(b, raw); p.Max(&t.best, rate); if (K.anyUnmeas) p.Max(&t.bestRaw, raw); } });
        }
        // KAreaCensus.h: nobody who is not in the fight stands in the area (or in a wall's line); a picture that is not ready closes the area
        [[nodiscard]] DN_FN bool ByOk(u32 b, float area, float by) const { return !Has(cBlind) && by > area + ((b & kWide) ? kAreaGuard.wallMargin : kAreaGuard.safetyMargin); }
        [[nodiscard]] DN_FN bool AreaOk(u32 b, float area, const TgtW& t, bool off) const {
            const bool self = b & kSelf; if (area > 0.0f && (off || (b & kHostile)) && !ByOk(b, area, self ? w.bySelf : t.by)) return false;
            return !(b & kWall) || self || (!Has(cBlind) && t.byLine > Estimate::kFireLinePad + kAreaGuard.wallMargin && t.byLineR > area + kAreaGuard.wallMargin); }
        [[nodiscard]] DN_FN int InArea(int k, bool self, float foeU) const { int c = 0; for (int j = 0; j < B.nFoe; ++j) c += (self ? Dist(A[Foe0() + j], A[0]) : w.d[k][j]) <= foeU; return c; }
        [[nodiscard]] DN_FN int Recent(u32 form) const { return (B.recent[0] == form) + (B.recent[1] == form) + (B.recent[2] == form) + (B.recent[3] == form); }
        template <int g> DN_FN void Foes() {   // the offense and the control rows
            constexpr bool off = g == gOff; constexpr F f = off ? F::CastOffense : F::CastControl; const int from = K.at[g], n = K.at[g + 1] - from; const float fit = Fit<f>();
            p.Each(n, [&](int i0) { const int i = from + i0, r = row0 + i; const u32 b = T.r.bits[r]; const float base = T.r.base[r]; if (!(base > 0.0f) || !FoeRowOk(i, b, false)) return; const float area = T.r.area[r], foeU = T.r.foeU[r], rr = T.r.reach[r]; const bool self = b & kSelf;
                const float dmg = off ? T.r.dmg[r] : 0.0f; const u32 dyn = No(i), el = b >> 12 & 7u; const Self o = Own<f>(T.r.cost[r]); const float reach = Mx(0.0f, (b & kTouch) ? B.meleeReach : self ? foeU : rr);
                float var = -1.0f; if constexpr (off) { const int same = Recent(T.r.form[r]); const Term& c = Tm<f, C::Variety>(); var = same ? S(c, static_cast<float>(same) * 0.25f) : c.s0; }
                const float ctl = off ? 0.0f : ((b & kMeas) ? T.r.ctl[r] : 0.0f);
                for (int k = 0; k < w.nTop; ++k) { const TgtW& t = w.t[k]; const float los = off ? t.losO : t.losC;
                    if (los == 0.0f || (dyn >> (t.slot - Foe0()) & 1u) || !MadeFoe0(i, b, t) || !AreaOk(b, area, t, off)) continue;
                    const float ally = self ? w.minAllySelf : t.minAlly; float areaS = -1.0f;
                    if constexpr (off) { if (!self && !(b & kTouch) && (t.bits >> 31)) continue; if (area > 0.0f && ally <= area + (self ? 448.0f : 64.0f)) continue; }
                    else { if ((t.bits & (aPar | aFlee)) || (area > 0.0f && (b & kHostile) && ally <= area + (self ? 448.0f : 64.0f))) continue; }
                    const float rng = reach > 0.0f ? S(Tm<f, C::RangeSpell>(), t.dist / reach) : -1.0f; if (rng == 0.0f) continue; const float cool = Cool<f>(i, t.slot); float s;
                    if constexpr (off) {
                        const bool meas = b & kMeas; const float raw = meas ? RawOn(b, dmg, t) : 0.0f; if (meas && dmg > 0.0f && !(raw > 0.0f)) continue;
                        const float ed = meas ? raw : Estimate::UnmeasuredWorth(t.bestRaw, U.unmeas), er = meas ? Rate(b, raw) : Estimate::UnmeasuredWorth(t.best, U.unmeas); const Term& ex = Tm<f, C::Exploit>(); float exS = ex.s0;
                        if (el && !(meas && dmg > 0.0f)) { float x = t.re[el]; if (!meas && er >= 0.0f) x = Mx(x, 0.0f); exS = S(ex, x); }
                        const float dv = t.best > 0.0f && er >= 0.0f ? S(Tm<f, C::DamageValue>(), C01(er / t.best)) : -1.0f, ok = ed > 0.0f && t.hp > 0.0f ? S(Tm<f, C::Overkill>(), C01(t.hp / ed)) : -1.0f;
                        if (area > 0.0f) areaS = S(Tm<f, C::AreaValue>(), static_cast<float>(InArea(k, self, foeU)) / 3.0f);
                        s = Prod(rng, los, cool, t.thrO, t.onPl, t.plT, t.cur, exS, o.aff, o.res, areaS, var, fit, dv, ok) * t.bCast;
                    } else s = Prod(rng, los, cool, t.thrC, Sb(Tm<f, C::FoeCountControl>(), B.nFoe >= 2), o.aff, o.res, fit, ctl > 0.0f ? S(Tm<f, C::ControlWorth>(), C01(ctl / 10.0f) * (0.4f + 0.6f * t.hpPct)) : -1.0f) * t.bCastC;
                    if ((w.flags & oOverCap) && !InCap(i, k)) continue;
                    s = Push(s * base * t.focus, Id(f, t.slot, i)); if (s >= U.floor) { p.Take(&w.nOC); if constexpr (off) if (Is(bDamage) && Sight3(A[t.slot], true) != 3u) p.Max(&w.bestOff, s); } } });
        }
        DN_FN void FoeScrolls() {   // offense and control scrolls: one family, one set of considerations
            const int from = K.at[gScOff], n = K.at[gScHeal] - from; if (n <= 0) return; constexpr F f = F::Scroll; const float fit = Fit<f>(), low = S(Tm<f, C::ScrollMpLow>(), Pool(2));
            p.Each(n, [&](int i0) { const int i = from + i0, r = row0 + i; const u32 b = T.r.bits[r]; const float base = T.r.base[r]; if (!(base > 0.0f) || !FoeRowOk(i, b, true)) return; const bool off = i < K.at[gScCtl], self = b & kSelf; const float area = T.r.area[r], foeU = T.r.foeU[r], dmg = off ? T.r.dmg[r] : 0.0f, reach = Mx(0.0f, (b & kTouch) ? B.meleeReach : self ? foeU : T.r.reach[r]); const u32 el = b >> 12 & 7u, dyn = No(i);
                const int same = Recent(T.r.form[r]); const float var = S(Tm<f, C::Variety>(), static_cast<float>(same) * 0.25f), st = S(Tm<f, C::ScrollStock>(), static_cast<float>(Stock(i)) / 5.0f), pad = !self ? 64.0f : off || (b & kHostile) ? 448.0f : 0.0f;
                for (int k = 0; k < w.nTop; ++k) { const TgtW& t = w.t[k]; if ((dyn >> (t.slot - Foe0()) & 1u) || !MadeFoe(i, b, off, t) || !AreaOk(b, area, t, off) || (!self && !(b & kTouch) && (t.bits >> 31)) || (area > 0.0f && (self ? w.minAllySelf : t.minAlly) <= area + pad)) continue; if ((w.flags & oOverCap) && !InCap(i, k)) continue;
                    const bool meas = b & kMeas; float x = 0.0f; if (el && !(off && meas && dmg > 0.0f)) { x = t.re[el]; if (off && !meas && Estimate::UnmeasuredWorth(t.best, U.unmeas) >= 0.0f) x = Mx(x, 0.0f); }
                    Push(Prod(reach > 0.0f ? S(Tm<f, C::RangeSpell>(), t.dist / reach) : -1.0f, t.losS, Cool<f>(i, t.slot), t.thrS, t.onPlS, t.plTS, t.curS, S(Tm<f, C::Exploit>(), x), area > 0.0f ? S(Tm<f, C::AreaValue>(), static_cast<float>(InArea(k, self, foeU)) / 3.0f) : -1.0f, var, fit, st, low) * t.bCastS * base * t.focus, Id(f, t.slot, i)); } });
        }
        // a heal on a member he would have to walk to, as he would cast it there: to the bit (Tables.h E), for the kernel keeps the best of each member by an exact compare
        [[nodiscard]] DN_FN float FarX(int i, u32 b, int m, bool scroll) const {
            constexpr F f = F::CastHeal, z = F::Scroll; const int r = row0 + i; const MemW& q = w.m[m]; if (Dyn(i) >> (mStream + m) & 1u) return 0.0f;
            const float c = T.r.cost[r], x = (B.mp - c) / B.mpMax, heal = (b & kMeas) ? T.r.heal[r] : 0.0f, rate = Rate(b, T.r.heal[r]); const bool pay = !scroll && c > 0.0f && B.mpMax > 0.0f, down = q.bits & aDowned;
            const float p = ProdX(11, [&](int k) DN_LAMBDA -> Fac { switch (k) {
                case 0: return If(true, scroll ? Tm<z, C::Los, f>() : Tm<f, C::Los>(), 1.0f); case 1: return If(true, scroll ? Tm<z, C::HealNeed, f>() : Tm<f, C::HealNeed>(), q.hp); case 2: return If(pay, Tm<f, C::Affordable>(), x); case 3: return If(pay, Tm<f, C::MpReserve>(), x);
                case 4: return FitX(scroll ? Tm<z, C::ClassFit, f>() : Tm<f, C::ClassFit>(), scroll); case 5: return If(!scroll && heal > 0.0f, Tm<f, C::HealSize>(), C01(q.missing / heal)); case 6: return If(!scroll && (q.bits & aHealed), Tm<f, C::HealClaimed>(), 1.0f); case 7: return If(!scroll && q.urgX >= 0.0f, Tm<f, C::HealUrgency>(), q.urgX);
                case 8: return If(!scroll && rate > 0.0f && q.bestAny > 0.0f, Tm<f, C::HealRate>(), C01(rate / q.bestAny)); case 9: return If(scroll, Tm<z, C::ScrollStock, f>(), static_cast<float>(Stock(i)) / 5.0f); default: return If(scroll, Tm<z, C::ScrollMpLow, f>(), Pool(2)); } });
            if (scroll) return T.r.fw[r] * q.focus * (Eb(Tm<z, C::BoostDowned, f>(), down) * Eb(Tm<z, C::BoostFleeHeal, f>(), false)) * p;
            return T.r.fw[r] * q.focus * (Eb(Tm<f, C::BoostDowned>(), down) * Eb(Tm<f, C::BoostFleeHeal>(), false) * Eb(Tm<f, C::BoostRecipientDying>(), q.dying) * T.r.perk[r]) * T.r.school[r] * p; }
        // one heal on one member he reaches from here, without the running decision's bonus
        [[nodiscard]] DN_FN float HealS(int i, u32 b, int m, bool scroll, float los, float best) const {
            const int r = row0 + i; const MemW& q = w.m[m]; if (Dyn(i) >> (mStream + m) & 1u) return 0.0f;
            if (scroll) { constexpr F f = F::Scroll, h = F::CastHeal; return Prod(los, q.needS, Fit<f, h>(), S(Tm<f, C::ScrollStock, h>(), static_cast<float>(Stock(i)) / 5.0f), S(Tm<f, C::ScrollMpLow, h>(), Pool(2))) * q.boostS * q.focus * T.r.base[r]; }
            const Self o = Own<F::CastHeal>(T.r.cost[r]); const float heal = (b & kMeas) ? T.r.heal[r] : 0.0f, rate = Rate(b, T.r.heal[r]);
            return Prod(los, q.need, o.aff, o.res, Fit<F::CastHeal>(), heal > 0.0f ? S(Tm<F::CastHeal, C::HealSize>(), C01(q.missing / heal)) : -1.0f, q.claim, q.urg, rate > 0.0f && best > 0.0f ? S(Tm<F::CastHeal, C::HealRate>(), C01(rate / best)) : -1.0f) * q.boost * q.focus * T.r.base[r]; }
        DN_FN void HealYard() {   // his best castable heal on each member, and whether one is quick (HealRefused): what is made reads it
            const int n0 = K.at[gHeal], nh = K.at[gBuff] - n0, np = static_cast<int>(w.party); if (nh <= 0) return;
            p.Each(nh, [&](int i0) { const int i = n0 + i0, r = row0 + i; const u32 b = T.r.bits[r]; if (!Pays(T.r.cost[r]) || !HandOk(b)) return; const float rate = Rate(b, T.r.heal[r]); const bool fast = !(b & (kConc | kTouch));
                for (int m = 0; m < np; ++m) { MemW& q = w.m[m]; if (!Road(i, b, m)) continue; if (Is(bMoveAsk)) { p.Max(&q.bestAny, rate); if (fast) q.fastAny = 1; } if (Far(q, m == 0, T.r.reach[r])) continue; p.Max(&q.best, rate); if (fast) q.fast = 1; } });
        }
        DN_FN void Heals() {
            const int n0 = K.at[gHeal], nh = K.at[gBuff] - n0, n = nh + K.at[gScBuff] - K.at[gScHeal], np = static_cast<int>(w.party); if (n <= 0) return;
            p.Each(n, [&](int i0) { const bool sc = i0 >= nh; const int i = sc ? i0 - nh + K.at[gScHeal] : n0 + i0, r = row0 + i; const u32 b = T.r.bits[r]; if (!RowOk(i, b, sc)) return; const F f = sc ? F::Scroll : F::CastHeal;
                for (int m = 0; m < np; ++m) { MemW& q = w.m[m]; if (!MadeHeal(i, b, m, sc)) continue; q.reached = 1; const float s0 = HealS(i, b, m, sc, sc ? q.losS : q.los, q.best); if (!(s0 > 0.0f) || ((w.flags & oOverCap) && !InCap(i, m))) continue;
                    p.Max(&w.bestHeal, s0 / T.r.ctl[r]);   // ctl of a heal row = the family's action weight: the best heal is read without it
                    const float s = Push(s0, Id(f, m, i)); if (s >= U.floor) p.Min(&w.under, s); } });
        }
        // a light on one member, to the bit (Tables.h E): the kernel ranks its lights by an exact compare. `same`: Stick's
        [[nodiscard]] DN_FN float LightX(int i, u32 b, int m, bool scroll, u32 same) const {
            constexpr F f = F::CastBuff, z = F::Scroll; const int r = row0 + i; const MemW& q = w.m[m]; const float l = A[m].light, c = T.r.cost[r], x = (B.mp - c) / B.mpMax; const bool dark = A[m].bits & aDark, pay = !scroll && c > 0.0f && B.mpMax > 0.0f; if (!(Eb(scroll ? Tm<z, C::LightVeto, f>() : Tm<f, C::LightVeto>(), dark) > 0.0f)) return 0.0f;
            const float p = ProdX(10, [&](int k) DN_LAMBDA -> Fac { switch (k) {
                case 0: return If(true, scroll ? Tm<z, C::BuffEarly, f>() : Tm<f, C::BuffEarly>(), Mx(0.0f, B.combatSec) / 20.0f); case 1: return If(b & kMeleeB, scroll ? Tm<z, C::BuffMelee, f>() : Tm<f, C::BuffMelee>(), q.inMelee);
                case 2: return If(pay, Tm<f, C::Affordable>(), x); case 3: return If(pay, Tm<f, C::MpReserve>(), x); case 4: return FitX(scroll ? Tm<z, C::ClassFit, f>() : Tm<f, C::ClassFit>(), scroll); case 5: return If(!scroll && (b & kConc) && w.handLost >= 0.0f, Tm<f, C::HandLost>(), w.handLost);
                case 6: return If(l >= 0.0f, scroll ? Tm<z, C::LightNeed, f>() : Tm<f, C::LightNeed>(), l); case 7: return If(true, scroll ? Tm<z, C::LightRank, f>() : Tm<f, C::LightRank>(), static_cast<float>(A[m].bits >> 26 & 3u));
                case 8: return If(scroll, Tm<z, C::ScrollStock, f>(), static_cast<float>(Stock(i)) / 5.0f); default: return If(scroll, Tm<z, C::ScrollMpLow, f>(), Pool(2)); } });
            if (scroll) return T.r.fw[r] * q.focus * Mom(same) * p;
            return T.r.fw[r] * q.focus * (E<true>(Tm<f, C::BoostBuffThreat>(), static_cast<float>(K::Min(B.nFoe, 4)) / 4.0f) * T.r.perk[r]) * Mom(same) * T.r.school[r] * p; }
        DN_FN void Buffs() {
            const int n0 = K.at[gBuff], nb = K.at[gSum] - n0, n = nb + K.at[gN] - K.at[gScBuff]; if (n <= 0) return; const int np = static_cast<int>(w.party); constexpr F f = F::CastBuff, q_ = F::Scroll;
            const float fit = Fit<f>(), fitS = Fit<q_, f>(), early = S(Tm<f, C::BuffEarly>(), Mx(0.0f, B.combatSec) / 20.0f), thr = E(Tm<f, C::BoostBuffThreat>(), static_cast<float>(K::Min(B.nFoe, 4)) / 4.0f), hand = w.handLost >= 0.0f ? S(Tm<f, C::HandLost>(), w.handLost) : -1.0f;
            const float earlyS = S(Tm<q_, C::BuffEarly, f>(), Mx(0.0f, B.combatSec) / 20.0f), low = S(Tm<q_, C::ScrollMpLow, f>(), Pool(2));
            p.Each(n, [&](int i0) { const bool sc = i0 >= nb; const int i = sc ? i0 - nb + K.at[gScBuff] : n0 + i0, r = row0 + i; const u32 b = T.r.bits[r]; if (!RowOk(i, b, sc)) return; const Self o = Own<f>(T.r.cost[r]); const bool li = b & kLight;
                for (int m = 0; m < np; ++m) { const MemW& q = w.m[m]; if (!MadeBuff(i, b, m) || ((w.flags & oOverCap) && !InCap(i, m))) continue; if (li) w.lights = 1; const bool in = q.inMelee > 0.0f;   // KDecide.h anyLight: one was MADE, whether or not it scored
                    const u32 id = Id(sc ? q_ : f, m, i); if (li) { const float v = Push(LightX(i, b, m, sc, Stick(id)), id, true); if (Is(bDamage) && w.bestOff >= 0.0f && v > w.bestOff) w.capped = 1; continue; }
                    const float s = sc ? Prod(earlyS, (b & kMeleeB) ? Sb(Tm<q_, C::BuffMelee, f>(), in) : -1.0f, fitS, S(Tm<q_, C::ScrollStock, f>(), static_cast<float>(Stock(i)) / 5.0f), low)
                                       : Prod(early, (b & kMeleeB) ? Sb(Tm<f, C::BuffMelee>(), in) : -1.0f, o.aff, o.res, fit, (b & kConc) ? hand : -1.0f) * thr;
                    const float v = Push(s * q.focus * T.r.base[r], id); if (Is(bDamage) && w.bestOff >= 0.0f && v > w.bestOff) w.capped = 1; } });
        }
        DN_FN void Others() {   // summons and wards
            const int from = K.at[gSum], n = K.at[gScOff] - from; if (n <= 0) return; bool on = false; for (int k = 0; k < B.nFoe; ++k) { const u32 fb = A[Foe0() + k].bits; on |= (fb & aCaster) && (fb & aOnMe); }
            const float fit = Fit<F::CastSummon>(), fitW = Fit<F::CastWard>(), foes = S(Tm<F::CastSummon, C::SummonFoes>(), static_cast<float>(K::Min(B.nFoe, 4)) / 4.0f), out = Eb(Tm<F::CastSummon, C::BoostOutnumbered>(), B.nFoe > static_cast<int>(w.party)), wc = Sb(Tm<F::CastWard, C::WardCaster>(), on), wh = S(Tm<F::CastWard, C::WardHp>(), w.selfHp), hand = w.handLost >= 0.0f ? S(Tm<F::CastWard, C::HandLost>(), w.handLost) : -1.0f;
            p.Each(n, [&](int i0) { const int i = from + i0, r = row0 + i; const u32 b = T.r.bits[r]; if (!RowOk(i, b, false) || ((w.flags & oOverCap) && !InCap(i, 0))) return; const u32 dyn = Dyn(i); const float base = T.r.base[r];
                if (i < K.at[gWard]) { if (dyn >> mSummon & 1u) return; const Self o = Own<F::CastSummon>(T.r.cost[r]); Push(Prod(Cool<F::CastSummon>(i, 0), foes, o.aff, o.res, fit) * out * base, Id(F::CastSummon, 0, i)); }
                else { if (dyn >> mActive & 1u) return; const Self o = Own<F::CastWard>(T.r.cost[r]); const float s = Push(Prod(wc, wh, o.aff, o.res, fitW, (b & kConc) ? hand : -1.0f) * base, Id(F::CastWard, 0, i)); if (s >= U.floor) p.Min(&w.under, s); } });
        }

        // ── 5. the heals he would have to WALK for (KDecide.h TopRankedFarInto): only the movement pass reads them ──
        DN_FN void Fars() {
            const int n0 = K.at[gHeal], nh = K.at[gBuff] - n0, n = nh + K.at[gScBuff] - K.at[gScHeal], np = static_cast<int>(w.party); if (n <= 0 || np < 2) return;
            p.Each(n, [&](int i0) { const bool sc = i0 >= nh; const int i = sc ? i0 - nh + K.at[gScHeal] : n0 + i0, r = row0 + i; const u32 b = T.r.bits[r]; if (!RowOk(i, b, sc)) return;
                for (int m = 1; m < np; ++m) { const MemW& q = w.m[m]; if (q.reached || q.need < -1.0f || !Road(i, b, m) || !Far(q, false, T.r.reach[r]) || (!sc && (b & (kConc | kTouch)) && q.hold && q.fastAny)) continue;
                    const float o = FarX(i, b, m, sc); if (!(o > 0.0f)) continue; float s = o;
                    for (int j = 0, n1 = K::Min(w.n, Wk::kL); j < n1; ++j) { const u32 id = w.id[j] & kIdMask; if ((id >> 16 & 0xFFu) == 0u || !HealId(id)) continue; if (w.score[j] >= U.yield * o) s = Mn(s, w.score[j] - 2.0f * U.tieEps); }   // a heal he can cast now keeps its place
                    if (!(s >= U.floor)) continue; const int at = p.Take(&w.nFar); if (at < kFarMax) { w.fs[at] = s; w.fid[at] = Id(sc ? F::Scroll : F::CastHeal, m, i); } } });
            p.One([&] { if (w.nFar > kFarMax) { w.bad |= xFar; w.nFar = kFarMax; } for (int j = 0; j < w.nFar; ++j) { const u32 id = w.fid[j]; const int m = static_cast<int>(id >> 16 & 0xFFu); const float s = w.fs[j]; if (w.farId[m] == kNone || s > w.farS[m] || (s == w.farS[m] && FormKey(id) < FormKey(w.farId[m]))) { w.farS[m] = s; w.farId[m] = id; } } });
        }
        [[nodiscard]] DN_FN std::uint64_t FormKey(u32 id) const { return static_cast<std::uint64_t>(id >> 24 & 31u) << 32 | T.r.form[row0 + static_cast<int>(id & 0xFFFFu)]; }
        [[nodiscard]] DN_FN bool HealId(u32 id) const { const F f = static_cast<F>(id >> 24 & 31u); if (f == F::CastHeal) return true; if (f != F::Scroll) return false; const int row = static_cast<int>(id & 0xFFFFu); return row >= K.at[gScHeal] && row < K.at[gScBuff]; }

        // ── 6. the first few ──
        [[nodiscard]] DN_FN bool BuffId(u32 id) const { const F f = static_cast<F>(id >> 24 & 31u); return f == F::CastBuff || (f == F::Scroll && static_cast<int>(id & 0xFFFFu) >= K.at[gScBuff]); }
        [[nodiscard]] DN_FN bool LightId(u32 id) const { return w.lights && BuffId(id) && (T.r.bits[row0 + static_cast<int>(id & 0xFFFFu)] & kLight); }
        [[nodiscard]] DN_FN static bool OcId(u32 id) { const F f = static_cast<F>(id >> 24 & 31u); return f == F::CastOffense || f == F::CastControl; }
        // a row's score as it is ranked: under a class of damage a buff is never above the best offense
        [[nodiscard]] DN_FN float V(int i) const { const float s = w.score[i]; return w.capped && s > w.bestOff && BuffId(w.id[i]) ? w.bestOff : s; }
        // KDecide.h drops a row that is under the K-th best of the rows scored BEFORE it: what is left of the tail (the ask list reads it) depends on the order
        // Order: a row's place among the scored ones, KGenerate.h GenerateInto's (swings a foe, hold, step, regroup, ground, disengage, back off, block, bash, decast, drinks, potions, the book), the two that read the best heal last (KDecide.h pass 2)
        [[nodiscard]] DN_FN i32 Order(u32 id) const { const F f = static_cast<F>(id >> 24 & 31u); const int slot = static_cast<int>(id >> 16 & 0xFFu), row = static_cast<int>(id & 0xFFFFu), k = slot >= Foe0() ? static_cast<int>(w.rnk[slot - Foe0()]) : slot;
            if ((f >= F::CastOffense && f <= F::CastWard) || f == F::Scroll) return 8 + 8 * T.r.book[row0 + row] + k;
            switch (f) { case F::Attack: return -9000 + 4 * k; case F::PowerAttack: return -8999 + 4 * k; case F::Taunt: return -8998 + 4 * k; case F::Sneak: return -8000; case F::Step: return -7999; case F::Regroup: return -7900 + slot; case F::GiveGround: return -7800; case F::Disengage: return -7799; case F::BackOff: return -7798; case F::Block: return -7797;
            case F::Bash: return -7700 + k; case F::Decast: return -7600 + row; case F::DrinkStamina: return -7000; case F::DrinkMagicka: return -6999; case F::DrinkBuff: return -6900 + row; case F::Retreat: return 0x7FFFFFFE; default: return 0x7FFFFFFF; } }
        // KScore.h compares with the K-th best inside its walk over the SHAPE terms: a row none of whose shapes is on is never pruned. Three can be so: a potion that is no resist, no fortify
        // and no regen (invisibility), the hold on his class with his light unread, the step on his class
        [[nodiscard]] DN_FN bool Shapeless(u32 id) const { const F f = static_cast<F>(id >> 24 & 31u); if (f == F::DrinkBuff) { const BuffKind k = static_cast<BuffKind>(T.pots[B.pot0 + static_cast<int>(id & 0xFFFFu)].bits & 31u); return !IsResist(k) && !IsFortify(k) && !IsRegen(k); }
            return f == F::Sneak ? Fit<F::Sneak>() < 0.0f && !(A[0].light >= 0.0f) : f == F::Step && Fit<F::Step>() < 0.0f; }
        [[nodiscard]] DN_FN bool Kept(int i) const {
            const u32 id = w.id[i]; if (id & (kRun | kSpot)) return true; const F f = static_cast<F>(id >> 24 & 31u); if (HealId(id) || LightId(id) || (Is(bDamage) && f == F::CastOffense) || (f == F::CastWard && w.lights) || Shapeless(id)) return true; const float s = w.score[i]; const i32 at = Order(id); int c = 0; const int cap = Keep();
            for (int j = 0; j < w.n; ++j) if (w.score[j] - U.tieEps > s && !LightId(w.id[j]) && Order(w.id[j]) < at && ++c >= cap) return false; return true; }
        // the k-th best score: k rounds of "the best below the last one", equal scores counted. oc: of the offense and control rows only
        DN_FN float Kth(int k, bool oc, int& have) {
            p.One([&] { for (float& v : w.top6) v = 0.0f; for (i32& v : w.have) v = 0; }); float last = kInf, low = 0.0f; have = 0; const auto in = [&](int i) { const u32 id = w.id[i]; return !(id & kGone) && (oc ? OcId(id) : !LightId(id)); };
            for (int round = 0; round < k && have < k && round < 6; ++round) {
                p.Each(w.n, [&](int i) { const float s = V(i); if (s < last && s > w.top6[round] && in(i)) p.Max(&w.top6[round], s); });
                last = w.top6[round]; if (!(last > 0.0f)) break; low = last; p.Each(w.n, [&](int i) { if (V(i) == last && in(i)) p.Take(&w.have[round]); }); have += w.have[round]; }
            return low; }
        DN_FN void Cuts() {
            p.One([&] { if (w.n > Wk::kL) { w.bad |= xNonCast; w.n = Wk::kL; } });
            if (w.capped) p.Each(w.n, [&](int i) { if (!Kept(i)) w.id[i] |= kGone; });   // a capped buff fell under rows it had already put out
            int have = 0; const float at = Kth(K::Min(6, IMax(3, Keep())), false, have); if (have >= K::Min(6, IMax(3, Keep()))) p.One([&] { w.cut = w.ask = Mx(U.floor, at - U.tieEps); });
            if (w.nRun > 1 && w.cut > U.floor) { p.One([&] { w.ask = U.floor; }); return; }   // one potion of several kinds has the running key on several rows: the first K hold them all, the movement pass reads one of them and goes on below
            if (!w.nOC || !(w.cut > U.floor)) return;
            // the ask list wants six offense or control rows: where the first few do not hold them, the rows down to the sixth that KDecide.h keeps
            p.One([&] { int c = 0; for (int i = 0; i < w.n; ++i) c += OcId(w.id[i]) && w.score[i] >= w.cut + U.tieEps && !(w.id[i] & kGone); w.have[5] = c; }); if (w.have[5] >= 6 || w.have[5] >= w.nOC) return;
            p.Each(w.n, [&](int i) { if (OcId(w.id[i]) && w.score[i] < w.cut + U.tieEps && !(w.id[i] & kGone) && !Kept(i)) w.id[i] |= kGone; });
            const float low = Kth(6, true, have); if (low > 0.0f) p.One([&] { w.ask = Mn(w.cut, Mx(U.floor, have >= 6 ? low - U.tieEps : low)); });
        }
        DN_FN void Short() {   // the rows at or above the cuts, with what the order between them reads
            p.One([&] { w.ns = 0; });
            p.Each(w.n, [&](int i) { const u32 all = w.id[i], id = all & kIdMask; if (all & kGone) return; const float s = V(i); const bool li = LightId(id); if (!li && !(s >= w.cut) && !(all & kRun) && !(s >= w.ask && Kept(i))) return; const int at = p.Take(&w.ns); if (at >= Wk::kS) { w.bad |= xShort; return; }
                const F f = static_cast<F>(id >> 24); const int slot = static_cast<int>(id >> 16 & 0xFFu), row = static_cast<int>(id & 0xFFFFu); float eff = 0.0f, cost = 0.0f; u32 form = 0, fl = (li ? 1u : 0u) | ((all & kRun) ? 2u : 0u);
                if ((f >= F::CastOffense && f <= F::CastWard) || f == F::Scroll) { const int r = row0 + row, g = Group(row); const u32 b = T.r.bits[r]; form = T.r.form[r]; const float c = T.r.cost[r]; const bool of = g == gOff || g == gScOff, hl = g == gHeal || g == gScHeal, ct = g == gCtl || g == gScCtl; if (c > 0.0f) cost = c * ((b & kConc) && (of || hl || ct) ? Mx(0.0f, U.chanSec) : 1.0f);
                    if (hl) eff = Rate(b, T.r.heal[r]); else if (of) for (int k = 0; k < w.nTop; ++k) if (w.t[k].slot == slot) { eff = (b & kMeas) ? Rate(b, RawOn(b, T.r.dmg[r], w.t[k])) : 0.0f; break; }
                    if (li) fl |= static_cast<u32>(w.m[slot].tier) << 4; }
                else form = FormOf(f, row);
                if (slot >= Foe0() && slot == B.curTgt && (f <= F::Taunt || f == F::Bash || f == F::CastOffense || f == F::CastControl || f == F::Scroll)) fl |= 4u;
                w.rs[at] = s; w.eff[at] = eff; w.cost[at] = cost; w.rid[at] = id; w.form[at] = form; w.tid[at] = slot || f == F::Decast ? A[slot].id : 0u; w.fl[at] = fl; });
            p.One([&] { if (w.ns > Wk::kS) w.ns = Wk::kS; });
        }
        [[nodiscard]] DN_FN u32 FormOf(F f, int row) const { switch (f) { case F::BackOff: return Reposition::kBackOffForm; case F::Step: return Reposition::kStepForm; case F::DrinkBuff: return T.pots[B.pot0 + row].form; case F::Decast: return T.lights[B.light0 + row].form;
            case F::DrinkHealth: return row ? T.foods[B.food].form[0] : 0u; case F::DrinkStamina: return row ? T.foods[B.food].form[1] : 0u; case F::DrinkMagicka: return row ? T.foods[B.food].form[2] : 0u; default: return 0u; } }
        [[nodiscard]] DN_FN bool KeyLess(int a, int b) const { const u32 fa = w.rid[a] >> 24, fb = w.rid[b] >> 24; if (fa != fb) return fa < fb; if (w.form[a] != w.form[b]) return w.form[a] < w.form[b]; if (w.tid[a] != w.tid[b]) return w.tid[a] < w.tid[b]; return w.rid[a] < w.rid[b]; }
        [[nodiscard]] DN_FN bool SameKey(int a, int b) const { return ((w.rid[a] ^ w.rid[b]) >> 24) == 0u && w.form[a] == w.form[b] && w.tid[a] == w.tid[b]; }   // two potions of one form: the sort is stable, the better one stays first
        DN_FN void Pick(Out& out) {
            const Sharpness& sh = Sharp(); const bool heal = w.under < kInf;
            if (w.lights) p.One([&] { Lights(heal); });
            const int n = w.ns;
            p.Each(n, [&](int i) { const float s = w.rs[i]; int k = 0; for (int j = 0; j < n; ++j) if (j != i && (w.rs[j] > s || (w.rs[j] == s && KeyLess(j, i)))) ++k; w.ord[k] = i; });
            p.One([&] { int head = 0; for (int k = 0; k < n; ++k) { if (!(w.rs[w.ord[head]] - w.rs[w.ord[k]] < U.tieEps)) head = k; w.cl[w.ord[k]] = head; } });
            p.Each(n, [&](int i) { int k = w.cl[i]; const u32 fi = w.fl[i];   // inside a tie cluster: KPick.h ClusterBefore
                for (int j = 0; j < n; ++j) { if (j == i || w.cl[j] != w.cl[i]) continue; const u32 fj = w.fl[j]; bool before;
                    if (heal && ((fi ^ fj) & 1u)) before = fi & 1u; else if ((fi ^ fj) & 2u) before = fj & 2u; else if ((fi ^ fj) & 4u) before = fj & 4u; else if (w.eff[i] != w.eff[j]) before = w.eff[j] > w.eff[i]; else if (w.cost[i] != w.cost[j]) before = w.cost[j] < w.cost[i]; else before = SameKey(i, j) && w.rs[i] != w.rs[j] ? w.rs[j] > w.rs[i] : KeyLess(j, i); k += before; } w.pos[k] = i; });
            p.One([&] {
                if (w.lights) OrderLights(); out.bad = static_cast<u32>(w.bad); out.n = static_cast<u32>(n); out.id = kNone; out.score = 0.0f; out.verdict = static_cast<u32>(Verdict::Idle); out.made = static_cast<u32>(w.total); out.flags = (w.flags & ~(1u << 31)); out.bestHeal = w.bestHeal; for (u32& o : out.order) o = kNone; for (u32& o : out.ask) o = kNone; for (MoveOut& o : out.move) o = MoveOut{ 0u, 0.0f }; out.nMove = 0; for (int k = 0; k < 8; ++k) out.top[k] = static_cast<u8>(k < w.nTop ? w.top[k] : 0xFF);
                Rows(out, n); if (!n) return;
                int first = 4; if (w.lights) for (int i = 0; i < n; ++i) if (w.fl[i] & 1u) first = K::Min(first, static_cast<int>(w.fl[i] >> 4)); const auto yields = [&](int k) { const u32 fl = w.fl[w.pos[k]]; return (fl & 1u) && (heal || static_cast<int>(fl >> 4) > first); };
                int run = -1; for (int k = 0; k < n; ++k) if (w.fl[w.pos[k]] & 2u) { run = k; break; }
                const float best = w.rs[w.pos[0]]; int pool = 0, places = 0; for (int k = 0; k < n && places < K::Min(IMax(1, sh.k), 16); ++k) { if (!(w.rs[w.pos[k]] >= sh.floor * best - 1e-6f)) break; if (yields(k)) continue; pool = k + 1; ++places; }
                const bool in = run >= 0 && !yields(run) && Has(cWindow); const float bar = in ? w.rs[w.pos[run]] * (1.0f + U.preempt) : -1.0f; int ne = 0;
                for (int k = 0; k < pool; ++k) { if (yields(k) || (in && (k == run || !(w.rs[w.pos[k]] > bar)))) continue; w.ord[ne++] = k; }   // ord: the eligible places
                int pick = -1;
                if (!ne) pick = run == 0 ? 0 : -1;
                else { int q = 0; const float b0 = w.rs[w.pos[w.ord[0]]]; int pl = 0; for (int k = 0; k < ne && pl < IMax(1, sh.k); ++k) { if (w.rs[w.pos[w.ord[k]]] >= sh.floor * b0 - 1e-6f) pl = k + 1; else break; }
                    if (pl > 1 && sh.tau > 0.0f) { float sum = 0.0f; for (int k = 0; k < pl; ++k) sum += Exp2((w.rs[w.pos[w.ord[k]]] - b0) / sh.tau * 1.44269504f); const float at = Kernel::Unit(B.seed, B.epoch + 1u) * sum; float acc = 0.0f; q = pl - 1; for (int k = 0; k < pl; ++k) { acc += Exp2((w.rs[w.pos[w.ord[k]]] - b0) / sh.tau * 1.44269504f); if (at < acc) { q = k; break; } } }
                    pick = w.ord[q]; }
                if (pick < 0) { if (run < 0) return; out.verdict = static_cast<u32>(Verdict::Hold); out.id = out.order[0] = w.rid[w.pos[run]]; out.score = w.rs[w.pos[run]]; return; }
                if (ne > 0 && !(w.fl[w.pos[pick]] & 2u)) out.flags |= oNew;
                out.verdict = static_cast<u32>(Verdict::Act); out.id = out.order[0] = w.rid[w.pos[pick]]; out.score = w.rs[w.pos[pick]]; int o = 1; for (int k = 0; k < n && o < K::Min(6, IMax(1, U.maxTries)); ++k) if (k != pick) out.order[o++] = w.rid[w.pos[k]];
            });
        }
        // the ask list's first six pairs (TopSpellPairs), and the three rows the movement pass pairs with spots (TopRankedFarInto)
        DN_FN void Rows(Out& out, int n) const {
            int a = 0; for (int k = 0; k < n && a < 6; ++k) { const u32 id = w.rid[w.pos[k]]; if (OcId(id)) out.ask[a++] = id; }
            auto& far = w.farRow; auto& fs = w.farOut; int nf = 0; for (int m = 1; m < kMem; ++m) if (w.farId[m] != kNone) { int j = nf++; const u32 id = w.farId[m]; const float s = w.farS[m]; const auto before = [&](int q) { if (s != fs[q]) return s > fs[q]; const std::uint64_t ka = FormKey(id), kb = FormKey(far[q]); return ka != kb ? ka < kb : A[m].id < A[far[q] >> 16 & 0xFFu].id; }; while (j > 0 && before(j - 1)) { far[j] = far[j - 1]; fs[j] = fs[j - 1]; --j; } far[j] = id; fs[j] = s; }
            int c = 0; const auto put = [&](int at, u32 id, float s) { for (int q = K::Min(c, 2); q > at; --q) out.move[q] = out.move[q - 1]; out.move[at] = MoveOut{ id, s }; if (c < 3) ++c; };
            int held = 0; for (int k = 0; k < n; ++k) if (w.fl[w.pos[k]] & 2u) { if (!nf || !(w.fl[w.pos[k]] & 1u)) { put(0, w.rid[w.pos[k]], w.rs[w.pos[k]]); held = 1; } break; }
            for (int k = 0; k < n && c < 3; ++k) { const u32 fl = w.fl[w.pos[k]]; if ((fl & 2u) && (held || !nf)) continue; if (nf && (fl & 1u)) continue; put(c, w.rid[w.pos[k]], w.rs[w.pos[k]]); }
            if (nf) { const auto under = [&](int at, u32 id, float s) { while (at < c && !(out.move[at].score < s)) ++at; if (at < 3) put(at, id, s); return at + 1; };
                int at = held; for (int j = 0; j < nf; ++j) at = under(at, far[j] | kGone, fs[j]); at = held; for (int k = 0; k < n; ++k) { const int i = w.pos[k]; if (w.fl[i] & 1u) at = under(at, w.rid[i], Mx(0.0f, Mn(w.rs[i], fs[0] - 2.0f * U.tieEps))); } }
            out.nMove = static_cast<u32>(c);
        }
        // S4, KDecide.h "LIGHTS": whom, then under what. Over the short list, which holds every light
        DN_FN void Lights(bool heal) {
            const int n = w.ns; float known = kInf; const auto li = [&](int i) { return (w.fl[i] & 1u) != 0; }; const auto tier = [&](int i) { return static_cast<int>(w.fl[i] >> 4); };
            for (int i = 0; i < n; ++i) { if (!li(i) || tier(i) >= 2) continue; float own = 0.0f; for (int j = 0; j < n; ++j) if (li(j) && w.tid[j] == w.tid[i] && tier(j) < 2) own = Mx(own, w.rs[j]); if (own >= U.floor) known = Mn(known, own); }
            float* b = w.top6; for (int k = 0; k < 4; ++k) b[k] = 0.0f;
            for (int i = 0; i < n; ++i) if (li(i)) { if (tier(i) >= 2 && w.rs[i] > known) w.rs[i] = known; b[tier(i)] = Mx(b[tier(i)], w.rs[i]); }
            for (int q = 0; q <= 2; q += 2) if (b[q] > 0.0f && b[q] < b[q + 1]) { int at = -1; for (int i = 0; i < n; ++i) if (li(i) && tier(i) == q && w.rs[i] == b[q] && (at < 0 || Order(w.rid[i]) < Order(w.rid[at]))) at = i; if (at >= 0) w.rs[at] = b[q + 1]; }
            int m = 0; for (int i = 0; i < n; ++i) { if (li(i) && w.rs[i] < U.floor) continue; if (m != i) { w.rs[m] = w.rs[i]; w.eff[m] = w.eff[i]; w.cost[m] = w.cost[i]; w.rid[m] = w.rid[i]; w.form[m] = w.form[i]; w.tid[m] = w.tid[i]; w.fl[m] = w.fl[i]; } ++m; } w.ns = m;
            const float cap = heal ? Mx(0.0f, w.under - 2.0f * U.tieEps) : kInf; for (int i = 0; i < m; ++i) if (li(i)) { w.key[i] = w.rs[i]; if (w.rs[i] > cap) w.rs[i] = cap; }
        }
        DN_FN void OrderLights() {   // the places the lights hold, by tier, then by the key; the scores of the places stay with the places
            const int n = w.ns; int c = 0; for (int k = 0; k < n; ++k) if (w.fl[w.pos[k]] & 1u) { w.ord[c] = k; w.score[c] = w.rs[w.pos[k]]; w.cl[c] = w.pos[k]; ++c; } if (c < 2) return;
            const auto before = [&](int a, int b) { const u32 ta = w.fl[a] >> 4, tb = w.fl[b] >> 4; return ta != tb ? ta < tb : w.key[a] > w.key[b]; };
            for (int i = 1; i < c; ++i) { const float v = w.score[i]; const int e = w.cl[i]; int j = i; while (j > 0 && w.score[j - 1] < v) { w.score[j] = w.score[j - 1]; --j; } w.score[j] = v; j = i; while (j > 0 && before(e, w.cl[j - 1])) { w.cl[j] = w.cl[j - 1]; --j; } w.cl[j] = e; }
            for (int i = 0; i < c; ++i) { w.rs[w.cl[i]] = w.score[i]; w.pos[w.ord[i]] = w.cl[i]; }
        }

        // ── 7. the posture layer ── KGenerate.h Postures, KDecide.h DecidePostureOf
        DN_FN void Posture(Out& out) {
            p.One([&] { out.posture = 0; out.postureScore = 0.0f; bool holds = Is(bBook) && Has(cHoldPrev); const int f0 = Foe0(); int t = B.curTgt >= f0 ? B.curTgt : -1; if (t < 0) for (int i = 0; i < B.nFoe; ++i) if (t < 0 || A[f0 + i].dist < A[t].dist) t = f0 + i;
                if (Is(bBook) && !Is(bGuard) && t >= 0) { constexpr F f = F::Posture; const ActorD& a = A[t]; holds = Is(bCasterLine) && (Has(cHoldPrev) ? CanCast(1.0f, false, true) : CanCast(1.25f, false, false)); const float x = Mx(a.dist, 0.0f) / U.postDist; int best = 0; float bs = 0.0f; bool br = false; const int prev = static_cast<int>(B.bits2 >> 24 & 7u);
                    constexpr PostureKind kinds[4] = { PostureKind::Melee, PostureKind::Bow, PostureKind::Staff, PostureKind::Silver }; constexpr RoleTag roles[4] = { RoleTag::Melee, RoleTag::Ranged, RoleTag::Staff, RoleTag::Silver };
                    for (int q = 0; q < 4; ++q) { if (!(B.bits2 >> (16 + q) & 1u)) continue; const bool melee = q == 0 || q == 3; if (!Eb(Tm<f, C::ClassWeapon>(), (B.bits2 >> (20 + q) & 1u) && !(holds && melee))) continue; if (q == 1 && !(Eb(Tm<f, C::Ammo>(), Has(cAmmo)) > 0.0f)) continue; if (q == 2 && !(Eb(Tm<f, C::StaffCharge>(), Has(cStaffOk)) > 0.0f)) continue; if (melee && !(Eb(Tm<f, C::MeleeReach>(), !(a.bits & aNoMelee)) > 0.0f)) continue;
                        float s = Prod(melee ? S(Tm<f, C::PostureMelee>(), x) : S(Tm<f, C::PostureRanged>(), x), q == 3 ? Sb(Tm<f, C::Unholy>(), a.bits & aUnholy) : -1.0f, q == 0 ? Sb(Tm<f, C::MundaneVsUnholy>(), a.bits & aUnholy) : -1.0f, melee && w.selfTtl < kInf ? S(Tm<f, C::PostureTrade>(), C01(w.selfTtl / 10.0f)) : -1.0f);
                        const float perk = q == 2 ? -1.0f : q == 1 ? B.perkBow : B.perkMelee; if (perk >= 0.0f) s *= E(Tm<f, C::BoostPosturePerks>(), perk); const bool run = Drawn() == kinds[q] || prev == static_cast<int>(kinds[q]); s *= R.fam[static_cast<int>(f)] * R.role[static_cast<int>(roles[q])] * (run ? U.postMom : 1.0f); if (!(s > 0.0f)) continue;
                        if (!best || s > bs + U.tieEps || (K::Abs(s - bs) < U.tieEps && run && !br)) { best = static_cast<int>(kinds[q]); bs = s; br = run; } }
                    if (best && !(bs < U.floor)) { out.posture = best; out.postureScore = bs; } }
                if (holds) out.flags |= oHold; });
        }

        DN_FN void Scores() {
            const bool casts = K.at[gN] > 0 && Is(bBook); Facts(); Targets(casts); Swings(); Singles(); Potions();
            if (casts && !Is(bGuard)) { Members(); HealYard(); CapLimit(); Heals(); if (w.nTop) { Pairs(); if (!Is(bFlee) && (K.at[gHeal] > 0 || Has(cScroll))) { Areas(); Yard(); Foes<gOff>(); Foes<gCtl>(); if (Has(cScroll)) FoeScrolls(); } } Buffs(); Others(); }
            else CapLimit();
            AfterHeals(); if (Is(bMoveAsk) && casts && !Is(bGuard)) Fars();
        }
        DN_FN void Run(Out& out) { Scores(); Cuts(); Short(); Pick(out); Posture(out); }

        // a ranked row as the movement pass reads it (Core.h RankedAction): its reach, whether it is a blow's, and the sight it needs
        struct MoveRow { float reach; bool melee; u32 sight; };
        [[nodiscard]] DN_FN MoveRow Move(u32 id) const {
            const bool far = id & kGone; id &= kIdMask; const F f = static_cast<F>(id >> 24); const int slot = static_cast<int>(id >> 16 & 0xFFu), row = static_cast<int>(id & 0xFFFFu); const ActorD& a = A[slot]; const bool ranged = RangedDrawn(); MoveRow m{ 0.0f, false, 0u };
            if (f == F::Attack) { m.melee = !ranged; m.reach = Mx(0.0f, ranged ? B.chaseCap : Combo(a)); m.sight = Sight3(a, ranged); } else if (f == F::PowerAttack || f == F::Bash) { m.melee = true; m.reach = SwingReach(a); m.sight = Sight3(a, false); } else if (f == F::Taunt) { m.reach = Mx(0.0f, B.tauntReach); m.sight = Sight3(a, false); }
            else if ((f >= F::CastOffense && f <= F::CastBuff) || f == F::Scroll) { const int r = row0 + row; const u32 b = T.r.bits[r]; if (slot >= Foe0()) { m.reach = Mx(0.0f, (b & kTouch) ? B.meleeReach : (b & kSelf) ? T.r.foeU[r] : T.r.reach[r]); m.sight = Sight3(a, true); } else if (slot) { m.sight = Sight3(a, true); if (Is(bMoveAsk) && !BuffId(id)) m.reach = Mx(0.0f, T.r.reach[r]); } }
            (void)far; return m; }
    };

    struct HostP {
        template <class Fn> void Each(int n, Fn&& f) { for (int i = 0; i < n; ++i) f(i); }
        template <class Fn> void One(Fn&& f) { f(); }
        static void Or(u32* a, u32 v) { *a |= v; } static void Max(float* a, float v) { if (v > *a) *a = v; } static void Min(float* a, float v) { if (v < *a) *a = v; } static int Take(i32* a) { return (*a)++; }
    };
}
