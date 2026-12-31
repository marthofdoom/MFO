#pragma once
// native/iaus/kernel/KDecide.h -- ONE TICK'S DECISION IN THE KERNEL SUBSET (GPU slice G6n, Docs/research/2026-12/gpu-g6-plan.md 7).
// MOVED, NOT REWRITTEN from iaus/Decide.cpp (Decide, OrderLights, both TopRanked forms, DecidePosture, OnFired, OnPostureFired, EndDecision, RankOf),
// iaus/Generate.cpp (NextAskList) and iaus/Catalogue.cpp (KeyOf): same operations, same order. One text for the DLL, the CPU sim and the GPU sim. The host
// functions keep their signatures and call these with their own types: std::span<const Candidate>, Decision, Tuning, std::vector work lists (Decide.cpp
// HostWork). A kernel caller hands a list of CandidateCore, a DecisionK, a DecideTuningView and work lists cut from one block (CarveDecide, CarveFar).
//
// THE SPELLING CHANGES: std::vector work lists -> members of the work type W; std::min -> K::Min (MFO-B1016); std::max({a, b, c}) -> two calls; find_if /
// any_of -> loops; std::erase_if -> Kern::EraseIf; vector::insert -> InsertAt; std::isfinite(double) -> K::IsFiniteD; the two std::stable_sort -> Kern::StableSort (a
// stable sort has one answer); the std::sort calls -> W::Sort.
// W::Sort: the host's is std::sort, so the DLL gives its old bits even where the comparator ties two rows, whose order std::sort leaves open past 16 rows
// (libstdc++) / 32 (MSVC). BOTH sorts of DecideInto can tie two rows of ONE key (family, posture, form, target): the rank sort when their scores are equal,
// and the cluster sort, which does not read the score, when their running, currentTarget, effectRate and cost a cast are equal, so also two rows of one
// cluster whose scores DIFFER. (Such rows exist: one potion that is the best of two kinds, one light of ours with two casters.) The kernel's is Kern::StableSort:
// the same array wherever no such pair exists, and in libstdc++'s order for up to 16 rows even then. A host against kernel comparison leaves a board with more
// ranked rows and such a pair OPEN (tools/gpu/dllequiv/DecideProbe.inc OpenBoard). MFO-B1031: a total order would close it, and changes DLL output there.
//
// BOUNDS (CapsFor, FarCapsFor): from the candidate count and the tuning, never a guess. A list that refuses sets its sticky flag, the entry returns false and
// the caller refuses the whole result (gpu-sim-plan.md trap 4). A kernel caller enters through TryDecide / TryTopRanked / TryNextAskList only.
// THREADING: none. Every function is reentrant over its arguments; a Mind belongs to its caller, as before.
// TO ADD a Tuning scalar the decision reads: one row of MFO_K_DECIDE_SCALARS (type, name, Tuning's default). TO ADD a Decision scalar: Core.h Decision and one
// row of MFO_K_DECISION_SCALARS.
#include "iaus/kernel/KCatalogue.h"   // SetTable, SetOf
#include "iaus/kernel/KList.h"
#include "iaus/kernel/KPick.h"
#include "iaus/kernel/KScore.h"
#include "iaus/kernel/KTypes.h"

#include <algorithm>   // std::max: constexpr, so host and device
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>

// The Tuning scalars the decision reads, X(type, name, Tuning's default), in Tuning's order (iaus/Core.h documents each one).
#define MFO_K_DECIDE_SCALARS(X) \
    X(float, momentum, 1.25f) \
    X(float, postureMomentum, 1.5f) \
    X(float, preemptMargin, 0.25f) \
    X(float, actFloor, 0.20f) \
    X(float, tieEps, 0.005f) \
    X(int, maxTries, 6) \
    X(int, maxCandidates, kMaxCandidates) \
    X(float, concChannelSec, 11.5f) \
    X(float, moveHealYield, 0.0f) \
    X(float, spotActionMomentum, 1.0f) \
    /* end */

// iaus/Core.h Decision's scalars, X(type, name, default), in its order.
#define MFO_K_DECISION_SCALARS(X) \
    X(Verdict, verdict, Verdict::Idle) \
    X(bool, newDecision, false) \
    X(bool, rolled, false) \
    X(float, roll, -1.0f) \
    X(std::uint32_t, proposedEpoch, 0) \
    X(std::size_t, generated, 0) \
    X(std::size_t, evaluated, 0) \
    X(std::size_t, vetoed, 0) \
    X(std::size_t, pruned, 0) \
    X(bool, overCap, false) \
    X(std::size_t, buffCapped, 0) \
    X(std::size_t, badFacts, 0) \
    X(int, firstBadFact, -1) \
    X(float, bestHeal, 0.0f) \
    X(std::uint8_t, rapportRank, 1) \
    /* end */

namespace MFO::Iaus::Kernel {

    // ── 1. the contracts and their kernel types ──
#define MFO_K_REQ(T, n, d) requires std::same_as<decltype(c.n), T>;
#define MFO_K_DECL(T, n, d) T n = d;
    template <class T>
    concept DecideTuningContract = requires(const T& c) {
        MFO_K_DECIDE_SCALARS(MFO_K_REQ)
        requires std::same_as<std::remove_cvref_t<decltype(c.sharp[0])>, Sharpness>;   // rank I..V
    };
    struct DecideTuningView {
        MFO_K_DECIDE_SCALARS(MFO_K_DECL)
        Sharpness sharp[5] = { { 5, 0.60f, 0.12f }, { 4, 0.70f, 0.08f }, { 3, 0.80f, 0.05f }, { 2, 0.90f, 0.02f }, { 1, 1.00f, 0.0f } };   // DefaultTuning's rows (ViewOf.h DefaultMismatches compares them)
    };
    static_assert(DecideTuningContract<DecideTuningView>, "DecideTuningView breaks the decision's tuning contract");
    static_assert(std::is_trivially_copyable_v<DecideTuningView>, "a kernel view is trivially copyable");

    template <class D>
    concept DecisionContract = requires(const D& c) {
        MFO_K_DECISION_SCALARS(MFO_K_REQ)
        requires std::same_as<std::remove_cvref_t<decltype(c.vetoByCons[0])>, std::uint16_t>;
        requires std::same_as<std::remove_cvref_t<decltype(c.ranked[0])>, Scored>;
        requires std::same_as<std::remove_cvref_t<decltype(c.order[0])>, Step>;
    };
    struct DecisionScalars {
        MFO_K_DECISION_SCALARS(MFO_K_DECL)
        std::uint16_t vetoByCons[kCons] = {};
    };
    struct DecisionK : DecisionScalars {
        Kern::SpanVec<Scored> ranked;
        Kern::SpanVec<Step>   order;
        [[nodiscard]] MFO_HD bool Overflowed() const { return ranked.overflow || order.overflow; }
        MFO_HD void Reset() { static_cast<DecisionScalars&>(*this) = DecisionScalars{}; ranked.Reset(); order.Reset(); }   // storage and capacities kept
    };
    static_assert(DecisionContract<DecisionK>, "DecisionK breaks the Decision contract");
#undef MFO_K_REQ
#undef MFO_K_DECL

    // The decision's working lists, one set a call.
    struct DecideWorkK {
        Kern::SpanVec<float>       lightKey;   // a light's score before the cap under heals and wards, by candidate
        Kern::SpanVec<std::size_t> lightPos;   // OrderLights: the lights' places on the ranked board ...
        Kern::SpanVec<Scored>      lightRows;  // ... their rows ...
        Kern::SpanVec<float>       lightSlot;  // ... and the scores those places hold
        Kern::SpanVec<int>         eligible;
        Kern::SpanVec<float>       scores;
        template <class T, class Less>
        MFO_HD static void Sort(T* a_v, std::size_t a_n, Less a_less) { Kern::StableSort(a_v, a_n, a_less); }
        [[nodiscard]] MFO_HD bool Overflowed() const { return lightKey.overflow || lightPos.overflow || lightRows.overflow || lightSlot.overflow || eligible.overflow || scores.overflow; }
        MFO_HD void Reset() { lightKey.Reset(); lightPos.Reset(); lightRows.Reset(); lightSlot.Reset(); eligible.Reset(); scores.Reset(); }
    };
    // Every ranked row, light row and eligible row is one of the first `ranked` candidates; the walk holds each ranked row once at most.
    struct DecideCaps { int cands = 0, ranked = 0, order = 0; };
    template <DecideTuningContract T>
    [[nodiscard]] MFO_HD inline DecideCaps CapsFor(int a_cands, const T& t) {
        DecideCaps c;
        c.cands = a_cands;
        c.ranked = K::Min(a_cands, (std::max)(0, t.maxCandidates));
        c.order = K::Min(c.ranked, (std::max)(1, t.maxTries));
        return c;
    }
    // The lists cut from one block (a Carver with no block: only the size it needs).
    [[nodiscard]] MFO_HD inline DecisionK CarveDecision(Kern::Carver& a_c, const DecideCaps& a_caps) {
        DecisionK d;
        d.ranked = a_c.Take<Scored>(a_caps.ranked); d.order = a_c.Take<Step>(a_caps.order);
        return d;
    }
    [[nodiscard]] MFO_HD inline DecideWorkK CarveDecide(Kern::Carver& a_c, const DecideCaps& a_caps) {
        DecideWorkK w;
        w.lightKey = a_c.Take<float>(a_caps.cands); w.lightPos = a_c.Take<std::size_t>(a_caps.ranked); w.lightRows = a_c.Take<Scored>(a_caps.ranked);
        w.lightSlot = a_c.Take<float>(a_caps.ranked); w.eligible = a_c.Take<int>(a_caps.ranked); w.scores = a_c.Take<float>(a_caps.ranked);
        return w;
    }

    // ── 2. small readers ──
    [[nodiscard]] MFO_HD inline Key KeyOf(const CandidateCore& c) { return Key{ c.family, c.f.posture, c.form, c.target }; }
    [[nodiscard]] MFO_HD inline int RankOf(std::uint32_t e) {
        constexpr std::uint32_t kMaxEpoch = static_cast<std::uint32_t>(kRankBase) - 1000u;   // stays far above 64 rows
        return kRankBase - static_cast<int>(K::Min(e, kMaxEpoch));
    }
    [[nodiscard]] MFO_HD inline Kern::KSpan<const std::uint32_t> RecentOf(const Mind& a_m) {
        return Kern::KSpan<const std::uint32_t>(a_m.recent.data(), static_cast<int>(a_m.recentN));
    }
    // Families whose score depends on the tick's best heal (Retreat, DrinkHealth): scored in a second pass.
    [[nodiscard]] MFO_HD inline bool DependsOnHeal(Family f) { return f == Family::Retreat || f == Family::DrinkHealth; }
    // S4: what a light never comes before (marth: "never above heal or ward"). The one reader of that.
    [[nodiscard]] MFO_HD inline bool HealOrWard(const CandidateCore& c) {
        return detail::IsHeal(c) || c.family == Family::CastWard || (c.family == Family::Scroll && c.scrollOf == Family::CastWard);
    }
    // A light cast's TIER, a lower one is always first: 0 the player whose light is known, 1 a member whose light is known, 2 and 3 the same where nobody
    // knows how lit he stands. Inside a tier the score says (view and need). Facts::lightRank 0 = the player (Light::RecipientRank). (From iaus/Light.h.)
    inline constexpr int kCastTiers = 4;
    [[nodiscard]] MFO_HD inline int CastTier(const Facts& a_f) { return (a_f.recipientLight >= 0.0f ? 0 : 2) + (a_f.lightRank == 0.0f ? 0 : 1); }

    // a_x in front of the row at a_at (a_at == its size: at the end). A full kernel list refuses it and stays as it was.
    template <class V, class X>
    MFO_HD inline void InsertAt(V& a_v, std::size_t a_at, const X& a_x) {
        const std::size_t n = Kern::Count(a_v);
        a_v.push_back(a_x);
        if (Kern::Count(a_v) == n) return;
        for (std::size_t j = n; j > a_at; --j) a_v[j] = a_v[j - 1];
        a_v[a_at] = a_x;
    }

    // A small descending list of the best scores seen so far (the P5 cutoff reads its last entry).
    struct TopK {
        float v[16] = {};
        std::size_t cap = 1, n = 0;
        MFO_HD void Add(float s) {
            std::size_t i = n < cap ? n++ : cap;
            if (i == cap) { if (s <= v[cap - 1]) return; i = cap - 1; }
            while (i > 0 && v[i - 1] < s) { v[i] = v[i - 1]; --i; }
            v[i] = s;
        }
        MFO_HD float Kth() const { return n == cap ? v[cap - 1] : 0.0f; }
    };

    // S4: the lights of a ranked board, put in the order of their tiers (CastTier), in a tier by a_key (the score before any cap), on the places and the
    // scores the lights hold on it. Everything else stays where it is.
    template <class R, class L, class Keys, class W>
    MFO_HD inline void OrderLights(R& r, const L& cands, const Keys& a_key, W& w) {
        auto& pos = w.lightPos;
        for (std::size_t i = 0; i < Kern::Count(r); ++i) if (cands[r[i].idx].f.lightBuff) pos.push_back(i);
        if (Kern::Count(pos) < 2) return;
        auto& e = w.lightRows;
        auto& slot = w.lightSlot;
        for (const std::size_t i : pos) { e.push_back(r[i]); slot.push_back(r[i].score); }
        if (Kern::Count(e) != Kern::Count(pos) || Kern::Count(slot) != Kern::Count(pos)) return;   // a kernel list refused: its flag refuses the result
        w.Sort(slot.data(), Kern::Count(slot), [](float a, float b) { return a > b; });
        Kern::StableSort(e.data(), Kern::Count(e), [&](const Scored& a, const Scored& b) {
            const int ta = CastTier(cands[a.idx].f), tb = CastTier(cands[b.idx].f);
            return ta != tb ? ta < tb : a_key[a.idx] > a_key[b.idx];
        });
        for (std::size_t i = 0; i < Kern::Count(pos); ++i) {
            if (e[i].score > 0.0f) e[i].base *= slot[i] / e[i].score;
            e[i].score = slot[i];
            r[pos[i]] = e[i];
        }
    }

    // ── 3. the decision ──
    // `d` and `w` are fresh (a new Decision and new vectors on the host, Reset ones in a kernel). False: a kernel list refused, the result is not whole.
    template <DecideTuningContract T, class L, DecisionContract D, class W>
    [[nodiscard]] MFO_HD inline bool DecideInto(const Mind& m, const L& cands, const ScoreProfile& pv, const ScoreTuning& tv, const SetTable& a_sets, const T& t,
                                                const TickIn& in, D& d, W& w) {
        const std::size_t nCands = Kern::Count(cands);
        d.generated = nCands;
        d.rapportRank = in.rapportRank;
        const std::size_t lim = K::Min(nCands, static_cast<std::size_t>((std::max)(0, t.maxCandidates)));
        d.overCap = nCands > lim;
        const Sharpness& sh = t.sharp[RankRow(in.rapportRank)];

        TopK top;
        top.cap = K::Min(std::size_t{ 16 }, static_cast<std::size_t>((std::max)((std::max)(1, sh.k), t.maxTries)));
        const Kern::KSpan<const std::uint32_t> recent = RecentOf(m);

        const auto scoreOne = [&](std::size_t i, float bestHeal, bool allowPrune) {
            const auto& c = cands[i];
            const bool running = m.hasRunning && Kernel::KeyOf(c) == m.running;
            const bool spotAct = in.hasSpotAction && !running && Kernel::KeyOf(c) == in.spotAction;   // 8.1: the action his place was chosen for (a bonus, never an order)
            const float mom = running ? t.momentum : spotAct ? (std::max)(1.0f, t.spotActionMomentum) : 1.0f;
            // P5 cutoff: the act floor, or the keep-th best so far minus tieEps (keep = max(k, maxTries): the walk
            // needs the top maxTries for its transparent fall-backs, not just the rapport pool; the tieEps slack
            // because a tie cluster can promote a candidate just under the k-th by current target or cost). The
            // RUNNING candidate is never pruned: the commitment window and momentum need its exact score, and a
            // pruned running decision made the verdict depend on candidate order (review round 1, finding 1).
            const bool prune = allowPrune && !running && !spotAct && !c.f.lightBuff;   // S4: a light is never pruned, the tiers below read every one
            // AN ATTACK ON A FOE HE ONLY CANNOT SEE clears the floor by what it is worth in sight (MFO-B1200): it stays last in the order at its own low
            // score, so the movement pass has the shot to find a place for and he does not go idle on the one foe there is.
            const bool blind = c.family == Family::Attack && c.f.sight == Sight::Occluded;
            const float cutoff = prune && !blind ? (std::max)(t.actFloor, top.Kth() - t.tieEps) : 0.0f;
            const detail::ScoreOut o = Kernel::Score(c, recent, pv, tv, SetOf(a_sets, c.family, c.scrollOf), in.rapportRank, bestHeal, mom, cutoff, nullptr);
            if (o.vetoed) {
                ++d.vetoed;
                if (o.vetoBy != Cons::kCount) {
                    auto& n = d.vetoByCons[static_cast<std::size_t>(o.vetoBy)];
                    if (n < std::uint16_t{ 0xFFFF }) ++n;
                }
                if (o.badFact) { ++d.badFacts; if (d.firstBadFact < 0) d.firstBadFact = static_cast<int>(i); }
                return;
            }
            if (o.pruned) { ++d.pruned; return; }
            ++d.evaluated;
            // The best heal is read WITHOUT the heal's action weight: Retreat and the health drink ask "is a good heal
            // at hand", and a weight that only ranks heals against other actions must not move those two gates
            // (review of 303c14d, F5: heal weight 2.4 had halved what noHealDrink / noHealRetreat meant).
            if (detail::IsHeal(c)) {
                const auto fi = static_cast<std::size_t>(c.family);
                const float aw = fi < kFamilies ? tv.actionWeight[fi] : 0.0f;
                if (aw > 0.0f) d.bestHeal = (std::max)(d.bestHeal, o.score / mom / aw);
            }
            float worth = o.score;
            if (blind && worth < t.actFloor) {
                CandidateCore seen = c;
                seen.f.sight = Sight::Visible;
                worth = Kernel::Score(seen, recent, pv, tv, SetOf(a_sets, c.family, c.scrollOf), in.rapportRank, bestHeal, mom, 0.0f, nullptr).score;
            }
            if (worth < t.actFloor && !(c.f.lightBuff && o.score > 0.0f)) return;   // S4: a light under the floor is dropped after the tiers are read
            if (!c.f.lightBuff) top.Add(o.score);   // S4: a light may be capped below, so it never prunes another
            d.ranked.push_back(Scored{ static_cast<std::uint16_t>(i), o.score, o.score / mom, o.focus, running });
        };

        bool anyLight = false;   // S4: a light buff is on the board (never in the DLL until G6)
        for (std::size_t i = 0; i < lim && !anyLight; ++i) anyLight = cands[i].f.lightBuff;
        // Pass 1: everything but the heal-dependent families. Heals (spells and heal scrolls) are never pruned:
        // Retreat and the health drink read the best heal score, so it must be exact.
        for (std::size_t i = 0; i < lim; ++i) {
            const Family f = cands[i].family;
            if (f == Family::Posture) { ++d.vetoed; continue; }   // posture is DecidePosture's layer
            if (DependsOnHeal(f)) continue;
            // A damage-class offense is never P5-pruned: the buff cap below reads the best offense score, and a pruned (below-cutoff because
            // of uncapped buffs) offense would leave it at -1 (Opus review 2026-11-13, finding 3).
            const bool exactOffense = f == Family::CastOffense && cands[i].f.damageClass;
            const bool exactWard = anyLight && HealOrWard(cands[i]);   // S4: the light cap below reads the best ward
            scoreOne(i, 0.0f, !detail::IsHeal(cands[i]) && !exactOffense && !exactWard);
        }
        // Pass 2: Retreat, DrinkHealth.
        for (std::size_t i = 0; i < lim; ++i)
            if (DependsOnHeal(cands[i].family)) scoreOne(i, d.bestHeal, true);

        // BUFF BELOW OFFENSE (marth 2026-11-13: a destruction caster's attacks rank at or above his buffs). For a Candidate::f.damageClass buff
        // (a CastBuff, or a Scroll reading one) the score is capped at the best viable offense score on the board: viable = a CastOffense that
        // cleared the floor (so castable and affordable, the generator dropped the rest) and whose foe is not Occluded (LoS > 0). An occluded foe
        // leaves no viable offense, so the buffs stay as scored. The cap only lowers a score, never raises one, so the P5 prune cutoffs
        // above stay sound; a tie falls to the usual tie-break (the cap makes it a tie).
        {
            float bestOffense = -1.0f;
            for (const Scored& sc : d.ranked) {
                const auto& c = cands[sc.idx];
                if (c.family == Family::CastOffense && c.f.sight != Sight::Occluded) bestOffense = (std::max)(bestOffense, sc.score);
            }
            if (bestOffense >= 0.0f)
                for (Scored& sc : d.ranked) {
                    const auto& c = cands[sc.idx];
                    const bool buff = c.family == Family::CastBuff || (c.family == Family::Scroll && c.scrollOf == Family::CastBuff);
                    if (c.f.damageClass && buff && sc.score > bestOffense) {
                        sc.base = sc.base * (bestOffense / sc.score);
                        sc.score = bestOffense;
                        ++d.buffCapped;
                    }
                }
        }

        // S4: LIGHTS. Whom, then under what. Tiers (CastTier): the player whose light is known, members whose light is known, then whose light nobody
        // knows, the player before members there too. A tier is no weight: no score, no search and no rapport roll gets past it.
        bool healOrWard = false;   // one is ranked: no light is picked on this tick
        int firstTier = kCastTiers;
        auto& lightKey = w.lightKey;   // a light's score before the cap under heals and wards, by candidate
        if (anyLight) {
            float best[static_cast<std::size_t>(kCastTiers)] = {};
            float known = kInf;
            const auto tierOf = [&](const Scored& sc) { return static_cast<std::size_t>(CastTier(cands[sc.idx].f)); };
            const auto rescore = [](Scored& sc, float v) { sc.base *= v / sc.score; sc.score = v; };
            // each known recipient's best light, when it clears the floor: one who stands nearly lit, or a dear second light, says nothing about the others
            for (const Scored& sc : d.ranked) {
                if (!cands[sc.idx].f.lightBuff || tierOf(sc) >= 2) continue;
                float own = 0.0f;
                for (const Scored& o : d.ranked)
                    if (cands[o.idx].f.lightBuff && cands[o.idx].target == cands[sc.idx].target && tierOf(o) < 2) own = (std::max)(own, o.score);
                if (own >= t.actFloor) known = K::Min(known, own);
            }
            for (Scored& sc : d.ranked) {
                if (!cands[sc.idx].f.lightBuff) continue;
                if (tierOf(sc) >= 2 && sc.score > known) rescore(sc, known);   // UNKNOWN IS NOT DARK: no more wanted than the least wanted known one
                auto& b = best[tierOf(sc)];
                b = (std::max)(b, sc.score);
            }
            // The player first: his best light is worth what a member's is, so a light that would go out goes to him, however much less he needs it.
            for (std::size_t pl = 0; pl <= 2; pl += 2)
                if (best[pl] > 0.0f && best[pl] < best[pl + 1])
                    for (Scored& sc : d.ranked)
                        if (cands[sc.idx].f.lightBuff && tierOf(sc) == pl && sc.score == best[pl]) { rescore(sc, best[pl + 1]); break; }
            (void)Kern::EraseIf(d.ranked, [&](const Scored& sc) { return cands[sc.idx].f.lightBuff && sc.score < t.actFloor; });
            if (!Kern::Assign(lightKey, nCands, 0.0f)) return false;   // indexed below by candidate
            float under = kInf;
            for (const Scored& sc : d.ranked) {
                const auto& c = cands[sc.idx];
                if (c.f.lightBuff) { lightKey[sc.idx] = sc.score; firstTier = K::Min(firstTier, CastTier(c.f)); }
                if (HealOrWard(c)) { healOrWard = true; under = K::Min(under, sc.score); }
            }
            // Never above a heal or a ward: under EVERY one that cleared the floor, by more than a tie (the best may yet be declined by its road).
            if (healOrWard) {
                const float cap = (std::max)(0.0f, under - 2.0f * t.tieEps);
                for (Scored& sc : d.ranked)
                    if (cands[sc.idx].f.lightBuff && sc.score > cap) { rescore(sc, cap); ++d.buffCapped; }
            }
        }
        // A light that is not this tick's: it is only an order fall-back, it is never rolled, and running it holds no window.
        const auto lightYields = [&](const Scored& sc) {
            const auto& c = cands[sc.idx];
            return c.f.lightBuff && (healOrWard || CastTier(c.f) > firstTier);
        };

        // Rank, then break ties (4.8): within |dS| < tieEps of a cluster head, the running decision, then the
        // current target, then the higher effect per second, then the lower magicka cost per cast, then the lower (family, posture, form, target) key.
        auto& r = d.ranked;
        const std::size_t nr = Kern::Count(r);
        const auto rows = Kern::KSpan<const Scored>(r.data(), static_cast<int>(nr));
        w.Sort(r.data(), nr, [&](const Scored& a, const Scored& b) { return RankBefore(a.score, cands[a.idx], b.score, cands[b.idx]); });
        for (std::size_t i = 0; i < nr;) {
            const std::size_t j = static_cast<std::size_t>(ClusterEnd(rows, static_cast<int>(i), t.tieEps));
            if (j - i > 1) {
                w.Sort(r.data() + i, j - i, [&](const Scored& a, const Scored& b) {
                    return ClusterBefore(cands[a.idx], a.running, cands[b.idx], b.running, healOrWard, t.concChannelSec);
                });
            }
            i = j;
        }
        if (anyLight) OrderLights(r, cands, lightKey, w);

        if (r.empty()) { d.verdict = Verdict::Idle; return true; }   // (4.6) nothing above the floor

        d.proposedEpoch = m.epoch + 1u;
        int runPos = -1;
        for (std::size_t i = 0; i < nr; ++i)
            if (r[i].running) { runPos = static_cast<int>(i); break; }

        const auto yieldsAt = [&](int i) { return lightYields(r[static_cast<std::size_t>(i)]); };
        const std::size_t pool = static_cast<std::size_t>(PoolEnd(rows, sh, yieldsAt));

        const auto stepFor = [&](std::size_t pos) {
            const bool running = r[pos].running;
            const std::uint32_t e = running ? m.epoch : d.proposedEpoch;
            return Step{ r[pos].idx, Kernel::RankOf(e), e, running };
        };

        // Stickiness (design 4.4/4.5, review round 1 finding 3): momentum ALWAYS (it is inside S), plus the
        // preempt margin INSIDE the commitment window only. Outside the window every tick is a normal 5.1 rapport
        // pick over the pool; the roll is a pure function of (seed, proposed epoch), so it repeats until a new
        // decision fires (no dither), and landing on the running candidate simply continues it.
        // The window, the eligible rows and the pick: KPick.h (InWindow, Eligible, PickRow; GPU slice G4).
        const bool inWindow = InWindow(runPos, yieldsAt, in.now, m.firedAt, in.commitWindowSec);
        auto& eligible = w.eligible;
        auto& scores = w.scores;
        if (!Kern::Resize(eligible, pool) || !Kern::Resize(scores, pool)) return false;   // written below by index
        const int nEligible = Eligible(rows, static_cast<int>(pool), inWindow, runPos, t.preemptMargin, yieldsAt,
                                       Kern::KSpan<int>(eligible.data(), static_cast<int>(pool)), Kern::KSpan<float>(scores.data(), static_cast<int>(pool)));
        const int pickRow = PickRow(Kern::KSpan<const int>(eligible.data(), nEligible), Kern::KSpan<const float>(scores.data(), nEligible), runPos, sh,
                                    in.seed, d.proposedEpoch, d.rolled, d.roll);
        if (pickRow < 0) {
            if (runPos < 0) { d.verdict = Verdict::Idle; return true; }   // MFO-B993: the pool is empty and nothing runs: there is no step to hold
            // Inside the window: nothing clears the bar and the running decision is not the best: the scan holds.
            d.verdict = Verdict::Hold;
            d.order.push_back(stepFor(static_cast<std::size_t>(runPos)));
            return true;
        }
        const std::size_t pick = static_cast<std::size_t>(pickRow);
        if (nEligible > 0) d.newDecision = !r[pick].running;

        d.verdict = Verdict::Act;
        d.order.push_back(stepFor(pick));
        for (std::size_t i = 0; i < nr && Kern::Count(d.order) < static_cast<std::size_t>((std::max)(1, t.maxTries)); ++i)
            if (i != pick) d.order.push_back(stepFor(i));
        return true;
    }

    // The kernel's entry. False = a list refused an element: the decision is not whole and must not be used.
    template <DecideTuningContract T, class L>
    [[nodiscard]] MFO_HD inline bool TryDecide(const Mind& m, const L& cands, const ScoreProfile& pv, const ScoreTuning& tv, const SetTable& a_sets, const T& t,
                                               const TickIn& in, DecisionK& d, DecideWorkK& w) {
        d.Reset(); w.Reset();
        const bool whole = DecideInto(m, cands, pv, tv, a_sets, t, in, d, w);
        return whole && !d.Overflowed() && !w.Overflowed();
    }

    // ── 4. the export for the movement pass ──
    // Row is iaus RankedAction (a template, so this file does not say where that type lives). The running decision when it is ranked, then the best of the
    // rest, at most a_cap. Returns the count.
    // K1: THE ONE PLACE that keeps an action from the pass. A sidestep is a man's reaction of a second, from wherever he stands: it goes with no place, and a row of it would
    // free the place or the hold he has (MFO-B1285). Both forms skip it as if it were not ranked, so it takes no other action's row either.
    MFO_HD inline bool ForPass(const CandidateCore& a_c) { return a_c.family != Family::Sidestep; }
    template <DecisionContract D, class L, class Row>
    MFO_HD inline std::size_t TopRankedInto(const D& d, const L& cands, Row* a_out, std::size_t a_cap) {
        std::size_t n = 0;
        const auto put = [&](const Scored& s) {
            if (n >= a_cap || s.idx >= Kern::Count(cands)) return;
            const auto& c = cands[s.idx];
            if (!ForPass(c)) return;
            a_out[n++] = Row{ c.family, c.scrollOf, c.form, c.target, s.score, c.f.reach, c.f.meleeRange, c.f.sight };
        };
        for (const Scored& s : d.ranked) if (s.running) { put(s); break; }
        for (const Scored& s : d.ranked) if (!s.running) put(s);
        return n;
    }

    template <class Row>
    struct FarWorkK {
        Kern::SpanVec<Scored> far;   // the best of each target
        Kern::SpanVec<Row>    rows, lights, farRows;
        template <class T, class Less>
        MFO_HD static void Sort(T* a_v, std::size_t a_n, Less a_less) { Kern::StableSort(a_v, a_n, a_less); }
        [[nodiscard]] MFO_HD bool Overflowed() const { return far.overflow || rows.overflow || lights.overflow || farRows.overflow; }
        MFO_HD void Reset() { far.Reset(); rows.Reset(); lights.Reset(); farRows.Reset(); }
    };
    // a_ranked: DecideCaps::ranked, a_far: the move-only rows. Each ranked row is one row (or one light, inserted later) and each far row one more.
    template <class Row>
    [[nodiscard]] MFO_HD inline FarWorkK<Row> CarveFar(Kern::Carver& a_c, int a_ranked, int a_far) {
        FarWorkK<Row> w;
        w.far = a_c.Take<Scored>(a_far); w.farRows = a_c.Take<Row>(a_far); w.lights = a_c.Take<Row>(a_ranked); w.rows = a_c.Take<Row>(a_ranked + a_far);
        return w;
    }

    // The same with the actions he could do from another place (iaus/Core.h MoveAsk: a_move the candidates, a_sight his rays to them now).
    template <DecideTuningContract T, DecisionContract D, class L, class M, class S, class Row, class W>
    [[nodiscard]] MFO_HD inline std::size_t TopRankedFarInto(const D& d, const L& cands, const M& a_move, const S& a_sight, const Mind& m, const ScoreProfile& pv,
                                                             const ScoreTuning& tv, const SetTable& a_sets, const T& t, Row* a_out, std::size_t a_cap, W& w) {
        const Kern::KSpan<const std::uint32_t> recent = RecentOf(m);
        auto& far = w.far;   // the best of each target
        for (std::size_t i = 0; i < Kern::Count(a_move) && i < Kern::Count(a_sight); ++i) {
            const auto& c = a_move[i];
            // He reaches that patient with a heal of some kind from here: nobody walks for another one. One on its hard cooldown reaches nobody (review F5).
            bool reached = false;
            for (const auto& a : cands)
                if (detail::IsHeal(a) && a.target == c.target && !(a.f.hardCooldownSec > 0.0f && a.f.hardCooldownLeft > 0.0f)) { reached = true; break; }
            if (reached) continue;
            const detail::ScoreOut o = Kernel::Score(c, recent, pv, tv, SetOf(a_sets, c.family, c.scrollOf), d.rapportRank, 0.0f, 1.0f, 0.0f, nullptr);
            if (o.vetoed) continue;
            float s = o.score;
            for (const Scored& r : d.ranked) {   // never over a patient he reaches from here (his own heal goes with him)
                const auto& h = cands[r.idx];
                if (detail::IsHeal(h) && !h.f.recipientSelf && r.score >= t.moveHealYield * o.score) s = K::Min(s, r.score - 2.0f * t.tieEps);
            }
            if (!(s >= t.actFloor)) continue;
            std::size_t same = 0;
            while (same < Kern::Count(far) && a_move[far[same].idx].target != c.target) ++same;
            const Scored mine{ static_cast<std::uint16_t>(i), s, s, o.focus, false };
            if (same == Kern::Count(far)) far.push_back(mine);
            else if (s > far[same].score || (s == far[same].score && TieKeyLess(c, a_move[far[same].idx]))) far[same] = mine;
        }
        if (far.empty()) return TopRankedInto(d, cands, a_out, a_cap);
        w.Sort(far.data(), Kern::Count(far), [&](const Scored& a, const Scored& b) { return RankBefore(a.score, a_move[a.idx], b.score, a_move[b.idx]); });
        // Decide's own order stands (current target, effect rate, cost, the light tiers: review F1). A far row is INSERTED before the first row it beats, behind the
        // held action; the lights keep their order among themselves and go under every heal.
        auto& rows = w.rows;
        auto& lights = w.lights;
        auto& farRows = w.farRows;
        const auto row = [&](const Scored& s, float score) { const auto& c = cands[s.idx]; return Row{ c.family, c.scrollOf, c.form, c.target, score, c.f.reach, c.f.meleeRange, c.f.sight }; };
        std::size_t held = 0;
        for (const Scored& s : d.ranked) if (s.idx < Kern::Count(cands) && s.running && !cands[s.idx].f.lightBuff && ForPass(cands[s.idx])) { rows.push_back(row(s, s.score)); held = 1; break; }
        for (const Scored& s : d.ranked) {
            if (s.idx >= Kern::Count(cands) || !ForPass(cands[s.idx])) continue;
            if (cands[s.idx].f.lightBuff) lights.push_back(row(s, (std::max)(0.0f, K::Min(s.score, far[0].score - 2.0f * t.tieEps))));
            else if (!s.running) rows.push_back(row(s, s.score));
        }
        for (const Scored& s : far) {
            const auto& c = a_move[s.idx];
            farRows.push_back(Row{ c.family, c.scrollOf, c.form, c.target, s.score, c.f.reach, c.f.meleeRange, a_sight[s.idx], true });
        }
        const auto under = [](auto& into, const auto& add, std::size_t at) {   // both keep their own order; at equal score the one that is there stays first
            for (const Row& a : add) { while (at < Kern::Count(into) && !(into[at].score < a.score)) ++at; InsertAt(into, at, a); ++at; }
        };
        under(rows, farRows, held);
        under(rows, lights, held);
        const std::size_t n = K::Min(Kern::Count(rows), a_cap);
        for (std::size_t i = 0; i < n; ++i) a_out[i] = rows[i];
        return n;
    }
    // The kernel's entry. False = a list refused: a_n and a_out are not to be used.
    template <DecideTuningContract T, class L, class M, class S, class Row>
    [[nodiscard]] MFO_HD inline bool TryTopRanked(const DecisionK& d, const L& cands, const M& a_move, const S& a_sight, const Mind& m, const ScoreProfile& pv,
                                                  const ScoreTuning& tv, const SetTable& a_sets, const T& t, Row* a_out, std::size_t a_cap, std::size_t& a_n, FarWorkK<Row>& w) {
        w.Reset();
        a_n = TopRankedFarInto(d, cands, a_move, a_sight, m, pv, tv, a_sets, t, a_out, a_cap, w);
        return !w.Overflowed();
    }

    // ── 5. the posture layer ──
    template <DecideTuningContract T, class L>
    [[nodiscard]] MFO_HD inline int DecidePostureOf(const Mind& m, const L& cands, const ScoreProfile& pv, const ScoreTuning& tv, const SetTable& a_sets, const T& t,
                                                    std::uint8_t rank, float* outScore) {
        PostureBest best;   // the fold and its tie rule: KPick.h (GPU slice G4)
        const Kern::KSpan<const std::uint32_t> recent = RecentOf(m);
        for (std::size_t i = 0; i < Kern::Count(cands); ++i) {
            const auto& c = cands[i];
            if (c.family != Family::Posture) continue;
            // The drawn category ("keep") carries the swap momentum; so does the category posture last fired.
            const bool running = c.f.postureCurrent || (m.hasPosture && Kernel::KeyOf(c) == m.posture);
            const float mom = running ? t.postureMomentum : 1.0f;
            const detail::ScoreOut o = Kernel::Score(c, recent, pv, tv, SetOf(a_sets, c.family, c.scrollOf), rank, 0.0f, mom, 0.0f, nullptr);
            if (o.vetoed) continue;
            // Best wins; within tieEps the running category wins; otherwise the earlier candidate stays.
            best.Offer(static_cast<int>(i), o.score, running, t.tieEps);
        }
        best.Close(t.actFloor);
        if (outScore) *outScore = best.idx >= 0 ? best.best : 0.0f;
        return best.idx;
    }

    // ── 6. the mind's bookkeeping ──
    MFO_HD inline void OnFired(Mind& m, const CandidateCore& c, const Step& s, double now) {
        const Key k = Kernel::KeyOf(c);
        if (!(m.hasRunning && m.running == k)) {
            m.hasRunning = true;
            m.running = k;
            m.decidedAt = now;
            m.epoch = s.epoch;
            // THE WINDOW IS ANCHORED ONCE, WHEN A NEW DECISION FIRES (marth Q67, closes MFO-B651). A repeat Fired of
            // the SAME decision does not re-anchor it: a decision that keeps firing (an attack re-latched, a
            // stream re-driven) used to keep the window open for good, so a waiting heal had to beat it by the
            // preempt margin on every tick (sim: 5-44% of hurt-with-a-heal ticks were Hold). After the window a
            // running decision is held by momentum alone. No emergency margin skip (same ruling).
            m.firedAt = now;
        }
        if (c.form != 0) {
            constexpr std::uint8_t kRecent = static_cast<std::uint8_t>(sizeof(m.recent) / sizeof(std::uint32_t));
            m.recent[m.recentHead] = c.form;
            m.recentHead = static_cast<std::uint8_t>((m.recentHead + 1u) % kRecent);
            if (m.recentN < kRecent) ++m.recentN;
        }
    }
    MFO_HD inline void OnPostureFired(Mind& m, const CandidateCore& c) {
        m.hasPosture = true;
        m.posture = Kernel::KeyOf(c);
    }
    MFO_HD inline void EndDecision(Mind& m) {
        m.hasRunning = false;
        m.firedAt = -1.0e300;
    }

    // ── 7. G10's ask list ──
    // Pair is iaus/Generate.h AskedPair { pair, refused, lastNo } (its contract is there: a_top first, then the live refusals, newest No first, a_cap at
    // most). a_out and a_kept are empty lists of it, neither the list a_prev reads. Bounds: a_out min(a_cap, top + prev), a_kept prev.
    template <class Prev, class Top, class Out>
    MFO_HD inline void NextAskListInto(const Prev& a_prev, const Top& a_top, double a_now, double a_keepNoSec, std::size_t a_cap, Out& a_out, Out& a_kept) {
        using Pair = std::remove_cvref_t<decltype(a_out[0])>;
        const auto live = [&](const Pair& p) {
            const double age = a_now - p.lastNo;
            return p.refused && K::IsFiniteD(age) && age >= 0.0 && age <= a_keepNoSec;
        };
        const auto has = [](const Out& l, const auto& pair) { for (const Pair& o : l) if (o.pair == pair) return true; return false; };
        for (const auto& t : a_top) {
            if (Kern::Count(a_out) >= a_cap) break;
            Pair e{ t, false, 0.0 };
            for (const Pair& p : a_prev)
                if (p.pair == t && live(p)) { e = p; break; }
            if (!has(a_out, t)) a_out.push_back(e);
        }
        for (const Pair& p : a_prev)
            if (live(p) && !has(a_out, p.pair) && !has(a_kept, p.pair)) a_kept.push_back(p);
        Kern::StableSort(a_kept.data(), Kern::Count(a_kept), [](const Pair& a, const Pair& b) { return a.lastNo > b.lastNo; });
        for (const Pair& p : a_kept) {
            if (Kern::Count(a_out) >= a_cap) break;
            a_out.push_back(p);
        }
    }
    // The kernel's entry. False = a list refused: a_out is not whole.
    template <class Prev, class Top, class Pair>
    [[nodiscard]] MFO_HD inline bool TryNextAskList(const Prev& a_prev, const Top& a_top, double a_now, double a_keepNoSec, std::size_t a_cap, Kern::SpanVec<Pair>& a_out,
                                                    Kern::SpanVec<Pair>& a_kept) {
        a_out.Reset(); a_kept.Reset();
        NextAskListInto(a_prev, a_top, a_now, a_keepNoSec, a_cap, a_out, a_kept);
        return !a_out.overflow && !a_kept.overflow;
    }

}
