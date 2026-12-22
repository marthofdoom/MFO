#pragma once
// tools/gpu/dense/Compare.h -- THE ONE COMPARISON of a dense answer (host or card) with the sim's own text's (Boards::Ask). HOST ONLY.
// Every field the served tick reads is compared in full, on every board. Nothing is skipped: the kernel's sorts are stable and their keys end in the form and the target,
// so its text leaves no order open. A board may be excused only by OnEdge below. TO ADD A FIELD OF Out: a member of Diff, its line in Compare.
#include "gpu/dense/Prep.h"
namespace Dn {
    inline constexpr float kScoreOff = 2e-6f;   // the registered limit of a score (gpu-ground-up-plan.md 4.1, level D), relative, never finer than of a score of 0.01
    inline bool Near(float a, float b) { return std::fabs(a - b) <= kScoreOff * std::max(1e-2f, std::fabs(b)); }
    // THE BEST HEAL is no score: nothing ranks by it, it is only asked "over noHealRetreat?" and "over noHealDrink?". So those two answers must be the reference's EXACTLY
    // (healSide), and the number itself has the scores' own limit, kScoreOff, taken as ABSOLUTE under the smaller of the two thresholds: a best heal of the threshold's size may
    // be off by kScoreOff * threshold (5e-7 as shipped), and a smaller one, which no threshold can see, by no more than that. A relative limit all the way down would judge a
    // best heal of 0.003, the foot of a steep curve, a hundred times harder than the one that decides (review F4).
    inline float HealLimit(const Tuning& t, float a_ref) { return kScoreOff * std::max(std::min(t.noHealRetreat, t.noHealDrink), a_ref); }
    inline bool HealSide(const Tuning& t, float a, float b) { return (a > t.noHealRetreat) != (b > t.noHealRetreat) || (a > t.noHealDrink) != (b > t.noHealDrink); }
    struct Diff { bool pick = false, score = false, tries = false, move = false, post = false, ask = false, caps = false, fire = false, cut = false, heal = false, healSide = false; double scoreOff = 0, healOff = 0, healPart = 0;   // healPart: healOff as a part of its limit
       
        [[nodiscard]] bool Any() const { return pick || score || tries || move || post || ask || caps || fire || cut || heal || healSide; } };
    struct PairLists { std::vector<std::uint64_t> fireRef, fireOut, capRef, capOut; };
    // pairs: the whole pair table of the tables D, as the answer's maker wrote it (D.pairs, or the card's copy)
    inline Diff Compare(const Boards& B, const Dense& D, std::size_t i, const Answer& a, const Out& o, const std::vector<u16>& pairs, Work& w, PairLists* lists = nullptr) {
        Diff d; const auto key = [&](u32 id) { return id == kNone ? Key{} : D.KeyOfId(i, id); }; const auto act = [&](int at) { return Kernel::KeyOf(a.acts[static_cast<std::size_t>(at)]); };
        float ps = 0; if (!a.order.empty()) for (const Scored& s : a.ranked) if (s.idx == a.order[0]) ps = s.score;
        d.pick = static_cast<u32>(a.verdict) != o.verdict || (a.order.empty() ? o.id != kNone : o.id == kNone || !(key(o.id) == act(a.order[0]))); d.score = !d.pick && !a.order.empty() && !Near(o.score, ps); if (!d.pick && ps > 0) d.scoreOff = std::fabs(static_cast<double>(o.score) - ps) / ps;
        d.tries = ((o.flags & oNew) != 0) != a.newDecision; for (std::size_t k = 1; k < 6; ++k) d.tries |= k < a.order.size() ? o.order[k] == kNone || !(key(o.order[k]) == act(a.order[k])) : o.order[k] != kNone;
        HostP hp; const Decider<HostP> dd(hp, D.T, static_cast<u32>(i), w); d.move = static_cast<int>(o.nMove) != a.nTop;
        for (int k = 0; !d.move && k < a.nTop; ++k) { const MoveRow& m = a.top[k]; const auto q = key(o.move[k].id & ~kGone); const auto mr = dd.Move(o.move[k].id); d.move = q.family != m.family || q.form != m.form || q.target != m.target || ((o.move[k].id & kGone) != 0) != m.moveOnly || !Near(o.move[k].score, m.score) || !Near(mr.reach, m.reach) || mr.melee != m.meleeRange || mr.sight != static_cast<u32>(m.sight); }
        const PostureKind pk = a.posture < 0 ? PostureKind::None : a.post[static_cast<std::size_t>(a.posture)].f.posture; d.post = static_cast<i32>(pk) != o.posture || !Near(o.postureScore, a.posture < 0 ? 0.0f : a.postureScore) || ((o.flags & oHold) != 0) != a.spellsHold;
        for (std::size_t k = 0; k < 6; ++k) { const Key q = key(o.ask[k]); d.ask |= k < a.ask.size() ? q.form != a.ask[k].spell || q.target != a.ask[k].target : o.ask[k] != kNone; }
        PairLists own; PairLists& l = lists ? *lists : own; l = {}; const BoardD& bd = D.boards[i]; const auto& kt = D.kits[static_cast<std::size_t>(bd.kit)];
        if (o.flags & (oFire | oCap)) for (int r = 0; r < kt.at[gN]; ++r) { if ((r >= kt.at[gHeal] && r < kt.at[gScOff]) || r >= kt.at[gScHeal]) continue; const u32 v = pairs[static_cast<std::size_t>(bd.pair0 + r)];
            for (int k = 0; k < 8; ++k) { const std::uint64_t p = static_cast<std::uint64_t>(D.form[static_cast<std::size_t>(kt.row0 + r)]) << 32 | (o.top[k] <= bd.nAlly + bd.nFoe ? D.actors[static_cast<std::size_t>(bd.actor0 + o.top[k])].id : 0u); if (v >> k & 1u) l.fireOut.push_back(p); if (v >> (8 + k) & 1u) l.capOut.push_back(p); } }
        for (const auto& p : a.fire) l.fireRef.push_back(static_cast<std::uint64_t>(p.first) << 32 | p.second); for (const auto& p : a.cap) l.capRef.push_back(static_cast<std::uint64_t>(p.spell) << 32 | p.target);
        for (auto* v : { &l.fireRef, &l.fireOut, &l.capRef, &l.capOut }) { std::sort(v->begin(), v->end()); v->erase(std::unique(v->begin(), v->end()), v->end()); }
        d.fire = l.fireRef != l.fireOut; d.caps = l.capRef != l.capOut; d.cut = a.overCap != ((o.flags & oOverCap) != 0) || (a.overCap && a.generated != o.made);
        d.healOff = std::fabs(static_cast<double>(o.bestHeal) - a.bestHeal); d.healPart = d.healOff / HealLimit(B.T, a.bestHeal); d.heal = !(d.healOff <= HealLimit(B.T, a.bestHeal)); d.healSide = HealSide(B.T, o.bestHeal, a.bestHeal); return d;
    }
    // ── ON AN EDGE ── the board hangs on a rounding of the REFERENCE itself. Three forms, each its own proof; a board none of them proves is unlike. That the reference moves is
    // not enough (review F2): the dense answer must be, in full (Compare finds nothing), the one the reference gives
    //   eLimit  once one of its four limits (tieEps, actFloor, preemptMargin, a rank's floor) moves by a few parts in a million, AND the dense text gives the reference's own answer once ITS copy of that
    //           limit moves so: both scores lie on that limit. (The reference alone proves half: a score of exactly 0.2 on a floor of 0.2 excused 101 boards of a planted error.)
    //   eLight  once the score of ONE LIGHT moves by one unit of its last place. The kernel orders lights by an exact compare of their scores (KDecide.h, a_key and the raised light),
    //           and a score is a product of rounded factors: its last unit is not determined. Lights only: no other row is ordered by less than tieEps. TWO-SIDED as eLimit (re-review F2): the dense text
    //           gives the reference's own answer once one of ITS lights moves by a unit, AND the two texts order that light and another one unlike (LightsPart): two lights that are equal in both
    //           are no rounding, and which of them comes first is a rule;
    //   eExact  with its scores put at the value its own formula has WITHOUT rounding (long double, from the reference's inputs, curves and weights): the reference is off by its own
    //           rounding, the dense form is within kScoreOff of the true value. (1 - u^2 at u = 0.985 loses two parts in a million to the last unit of u^2.)
    // kEdgeFree, kEdgeMost: more boards than that on edges is no rounding, the run fails. Seen as shipped: README.md.
    enum EdgeKind : int { eNone = 0, eLimit, eLight, eExact, eKinds };
    inline constexpr const char* kEdge[eKinds] = { "", "a limit", "a light's last unit", "the reference's own rounding" };
    inline constexpr long kEdgeFree = 3; inline constexpr double kEdgeMost = 1e-5;
    // KScore.h Eval without rounding
    inline long double EvalExact(const Curve& c, long double x) {
        if (x > c.zeroAbove || x < c.zeroBelow) return 0.0L; const long double u = x < 0.0L ? 0.0L : x > 1.0L ? 1.0L : x, a = c.a, b = c.b; long double y = 0.0L;
        switch (c.kind) { case CurveKind::Lin: y = a * x + b; break; case CurveKind::Pow: y = std::pow(u, a); break; case CurveKind::Logi: y = 1.0L / (1.0L + std::exp(-a * (x - b))); break; case CurveKind::Inv: y = 1.0L - std::pow(u, a); break; case CurveKind::Bin: y = x >= 0.5L ? b : a; break;
        case CurveKind::Piece: { const int last = static_cast<int>(c.np) - 1; if (last < 0) break; if (x <= c.px[0]) { y = c.py[0]; break; } if (x >= c.px[last]) { y = c.py[last]; break; } int i = 1; while (x > c.px[i]) ++i; const long double sp = static_cast<long double>(c.px[i]) - c.px[i - 1]; y = c.py[i - 1] + (sp > 0.0L ? (x - c.px[i - 1]) / sp : 1.0L) * (static_cast<long double>(c.py[i]) - c.py[i - 1]); break; } }
        return std::max(y, static_cast<long double>(c.floor)); }
    // the score of a candidate without rounding, or `ref` where the reference's own number is not this formula's (a capped, a raised, a yielding row)
    inline float ScoreExact(const Boards& B, std::size_t i, const CandidateCore& c, float bestHeal, float mom, float ref) {
        const BoardK& b = B.host[i]; const auto& tv = B.t.tv; const auto set = Kernel::SetOf(B.t.sets, c.family, c.scrollOf); Kernel::TermList tl{}; const auto o = Kernel::Score(c, Kernel::RecentOf(b.mind), b.prof, tv, set, b.in.rapportRank, bestHeal, mom, 0.0f, &tl); if (o.vetoed || o.score != ref) return ref;
        int n = 0; for (int k = 0; k < tl.count; ++k) n += Kernel::RoleOf(tl.items[k].cons) == MFO::Iaus::Role::Shape; const long double mod = n > 0 ? 1.0L - 1.0L / n : 0.0L; long double p = static_cast<long double>(tv.actionWeight[static_cast<std::size_t>(c.family)]) * b.prof.family[static_cast<std::size_t>(c.family)] * b.prof.role[static_cast<std::size_t>(c.role)] * o.focus * mom * Kernel::SchoolFactor(c, b.prof);
        for (int k = 0; k < tl.count; ++k) { const auto& t = tl.items[k]; const auto r = Kernel::RoleOf(t.cons); if (r == MFO::Iaus::Role::Gate) continue; const long double y = EvalExact(Kernel::CurveFor(c.family, t.cons, b.prof, tv.curve), t.x); if (r == MFO::Iaus::Role::Boost) { p *= y; continue; } const long double s = std::pow(std::min(y, 1.0L), static_cast<long double>(t.w)); p *= s + (1.0L - s) * mod * s; }
        return static_cast<float>(p); }
    // the reference's answer with its scores at their true values. Its order is not touched
    inline void Unrounded(const Boards& B, std::size_t i, Answer& a) {
        const BoardK& b = B.host[i]; const float M = B.T.momentum, S = std::max(1.0f, B.T.spotActionMomentum); const auto mom = [&](const Key& k) { return b.mind.hasRunning && k == b.mind.running ? M : b.in.hasSpotAction && k == b.in.spotAction ? S : 1.0f; };
        // the best heal: over every heal that was scored, those under the floor too (KDecide.h scoreOne). Put at its true value only where the rows found here give the reference's own number
        float ref = 0.0f, tru = 0.0f; for (const CandidateCore& c : a.acts) if (MFO::Iaus::detail::IsHeal(c)) { const float aw = B.t.tv.actionWeight[static_cast<std::size_t>(c.family)], m = mom(Kernel::KeyOf(c)); if (!(aw > 0.0f)) continue;
            const auto o = Kernel::Score(c, Kernel::RecentOf(b.mind), b.prof, B.t.tv, Kernel::SetOf(B.t.sets, c.family, c.scrollOf), b.in.rapportRank, 0.0f, m, 0.0f, nullptr); if (o.vetoed) continue; ref = std::max(ref, o.score / m / aw); tru = std::max(tru, ScoreExact(B, i, c, 0.0f, m, o.score) / m / aw); }
        const float heal = a.bestHeal; if (ref == a.bestHeal) a.bestHeal = tru;
        for (int k = 0; k < a.nTop; ++k) { MoveRow& m = a.top[k]; const Key q{ m.family, PostureKind::None, m.form, m.target }; for (const CandidateCore& c : m.moveOnly ? a.far : a.acts) if (Kernel::KeyOf(c) == q) { const float v = ScoreExact(B, i, c, m.moveOnly ? 0.0f : heal, m.moveOnly ? 1.0f : mom(q), m.score); if (v != m.score) { m.score = v; break; } } }
        for (Scored& s : a.ranked) { const CandidateCore& c = a.acts[s.idx]; s.score = ScoreExact(B, i, c, heal, mom(Kernel::KeyOf(c)), s.score); }
        if (a.posture >= 0) { const CandidateCore& c = a.post[static_cast<std::size_t>(a.posture)]; const bool run = c.f.postureCurrent || (b.mind.hasPosture && Kernel::KeyOf(c) == b.mind.posture); a.postureScore = ScoreExact(B, i, c, 0.0f, run ? B.T.postureMomentum : 1.0f, a.postureScore); } }
    // limit k (0 tieEps, 1 actFloor, 2 preemptMargin, 3 the ranks' floors) moved by s hairs (kHairs: a whole one, a third, a tenth, for two rows may stand within one), inside its own range: a floor is never pushed past 1, where the best row would leave
    // its own pool, which is another rule and no nudge
    inline constexpr float kHairs[6] = { -1.0f, 1.0f, -0.3f, 0.3f, -0.1f, 0.1f };
    inline void Nudge(int k, float s, float& eps, float& floor, float& pre, Sharpness (&sharp)[5]) {
        if (k == 0) eps = std::max(0.0f, eps + s * 3e-6f); else if (k == 1) floor = std::max(0.0f, floor + s * 3e-6f); else if (k == 2) pre = std::max(0.0f, pre + s * 1e-5f); else for (auto& q : sharp) q.floor = std::clamp(q.floor + s * 1e-5f, 0.0f, std::max(1.0f, q.floor)); }
    // the dense text gives `plain` once its own limit k moves. di: the board's place in D
    inline bool DenseAtLimit(const Boards& B, Dense& D, std::size_t di, const Answer& plain, int k, Work& w) {
        const Tune was = D.tune; const std::vector<u16> pairs = D.pairs; bool like = false; for (const float s : kHairs) { Nudge(k, s, D.tune.tieEps, D.tune.floor, D.tune.preempt, D.tune.sharp); Out o; std::fill(D.pairs.begin(), D.pairs.end(), u16{ 0 }); Decide(D.T, static_cast<u32>(di), w, o); like = !Compare(B, D, di, plain, o, D.pairs, w).Any(); D.tune = was; if (like) break; }
        D.pairs = pairs; return like; }
    // the lights of board i as the reference scores them and as the dense text does, before either orders them: a pair a light, in the reference's order; at = its place in Answer::acts
    struct LightPair { std::size_t at; float ref, den; };
    inline std::vector<LightPair> LightPairs(const Boards& B, Dense& D, std::size_t i, std::size_t di, const Answer& plain, Work& w) {
        const BoardK& b = B.host[i]; const std::vector<u16> pairs = D.pairs; HostP hp; Decider<HostP> d(hp, D.T, static_cast<u32>(di), w); d.Scores(); D.pairs = pairs; std::vector<LightPair> out;
        for (std::size_t k = 0; k < plain.acts.size(); ++k) { const CandidateCore& c = plain.acts[k]; if (!c.f.lightBuff) continue; const Key q = Kernel::KeyOf(c); const float mom = b.mind.hasRunning && q == b.mind.running ? B.T.momentum : b.in.hasSpotAction && q == b.in.spotAction ? std::max(1.0f, B.T.spotActionMomentum) : 1.0f;
            const auto o = Kernel::Score(c, Kernel::RecentOf(b.mind), b.prof, B.t.tv, Kernel::SetOf(B.t.sets, c.family, c.scrollOf), b.in.rapportRank, plain.bestHeal, mom, 0.0f, nullptr); if (o.vetoed) continue;
            for (int j = 0; j < K::Min(w.n, kList); ++j) if (d.LightId(w.id[j]) && D.KeyOfId(di, w.id[j] & kIdMask) == q) { out.push_back({ k, o.score, w.score[j] }); break; } }
        return out; }
    // light a and another one stand in another order there than here. card: the answer under test is not this text's own, its last units are unknown: two that are a rounding apart, and not equal in both, may part there
    inline bool LightsPart(const std::vector<LightPair>& l, std::size_t at, bool card) { for (const LightPair& a : l) if (a.at == at) for (const LightPair& x : l) { if (x.at == at) continue; const auto sgn = [](float p, float q) { return (p > q) - (p < q); };
            if (sgn(a.ref, x.ref) != sgn(a.den, x.den) || (card && Near(a.den, x.den) && a.den != x.den)) return true; } return false; }
    // the dense text gives `plain` once one of its lights moves by one unit
    inline bool DenseAtLight(const Boards& B, Dense& D, std::size_t di, const Answer& plain, Work& w) {
        const std::vector<u16> pairs = D.pairs; bool like = false; HostP hp; Decider<HostP> d(hp, D.T, static_cast<u32>(di), w); d.Scores(); std::vector<int> li; for (int j = 0; j < K::Min(w.n, kList); ++j) if (d.LightId(w.id[j])) li.push_back(j);
        for (std::size_t k = 0; k < 2 * li.size() && !like; ++k) { Out o{}; std::fill(D.pairs.begin(), D.pairs.end(), u16{ 0 }); d.Scores(); float& s = w.score[li[k / 2]]; s = std::nextafter(s, k % 2 ? 1e30f : 0.0f); d.Cuts(); d.Short(); d.Pick(o); d.Posture(o); like = !Compare(B, D, di, plain, o, D.pairs, w).Any(); }
        D.pairs = pairs; return like; }
    // i, di: the board's place in B and in D. unlike(an answer of the reference): is the dense answer under test unlike it? card: that answer is the card's
    template <class Unlike> EdgeKind OnEdge(Boards& B, Dense& D, std::size_t i, std::size_t di, Work& w, Unlike&& unlike, bool card = false) {
        bool like = false; Answer c; B.Ask(i, c); const Answer plain = c;
        Unrounded(B, i, c); if (!unlike(c)) return eExact;
        for (int k = 0; k < 24 && !like; ++k) { auto& T = B.T; const float eps = T.tieEps, fl = T.actFloor, pre = T.preemptMargin; const auto sh = T.sharp; Sharpness q[5]; std::copy_n(T.sharp.begin(), 5, q);
            Nudge(k / 6, kHairs[k % 6], T.tieEps, T.actFloor, T.preemptMargin, q); std::copy_n(q, 5, T.sharp.begin()); B.Retune(); B.Ask(i, c); like = !unlike(c); T.tieEps = eps; T.actFloor = fl; T.preemptMargin = pre; T.sharp = sh; B.Retune(); like = like && DenseAtLimit(B, D, di, plain, k / 6, w); }
        if (like) return eLimit;
        // one light: it gets a role of its own (one no row of the board has), whose weight is the next number above or below its own role's
        std::array<float, kRoleTags> role; std::copy_n(B.host[i].prof.role, kRoleTags, role.begin()); std::array<bool, kRoleTags> used{}; for (const auto* l : { &plain.acts, &plain.post, &plain.far }) for (const CandidateCore& q : *l) used[static_cast<std::size_t>(q.role)] = true; std::size_t own = 0; while (own < kRoleTags && used[own]) ++own; if (own == kRoleTags) return eNone;
        const std::vector<LightPair> pairs = LightPairs(B, D, i, di, plain, w); const float* const was = B.host[i].prof.role; B.host[i].prof.role = role.data();
        for (std::size_t k = 0; k < plain.acts.size() && !like; ++k) { const CandidateCore& q = plain.acts[k]; if (!q.f.lightBuff || !LightsPart(pairs, k, card)) continue; for (const float to : { 0.0f, 1e30f }) { role[own] = std::nextafter(role[static_cast<std::size_t>(q.role)], to); B.Ask(i, c, 1, static_cast<int>(k), static_cast<RoleTag>(own)); if (!unlike(c)) { like = true; break; } } }
        B.host[i].prof.role = was; return like && DenseAtLight(B, D, di, plain, w) ? eLight : eNone; }
}
