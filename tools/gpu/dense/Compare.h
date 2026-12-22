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
            for (int k = 0; k < 8; ++k) { const std::uint64_t p = static_cast<std::uint64_t>(D.form[static_cast<std::size_t>(kt.row0 + r)]) << 32 | (k < bd.nFoe ? D.actors[static_cast<std::size_t>(bd.actor0 + 1 + bd.nAlly + k)].id : 0u); if (v >> k & 1u) l.fireOut.push_back(p); if (v >> (8 + k) & 1u) l.capOut.push_back(p); } }
        for (const auto& p : a.fire) l.fireRef.push_back(static_cast<std::uint64_t>(p.first) << 32 | p.second); for (const auto& p : a.cap) l.capRef.push_back(static_cast<std::uint64_t>(p.spell) << 32 | p.target);
        for (auto* v : { &l.fireRef, &l.fireOut, &l.capRef, &l.capOut }) { std::sort(v->begin(), v->end()); v->erase(std::unique(v->begin(), v->end()), v->end()); }
        d.fire = l.fireRef != l.fireOut; d.caps = l.capRef != l.capOut; d.cut = a.overCap != ((o.flags & oOverCap) != 0) || (a.overCap && a.generated != o.made);
        d.healOff = std::fabs(static_cast<double>(o.bestHeal) - a.bestHeal); d.healPart = d.healOff / HealLimit(B.T, a.bestHeal); d.heal = !(d.healOff <= HealLimit(B.T, a.bestHeal)); d.healSide = HealSide(B.T, o.bestHeal, a.bestHeal); return d;
    }
    // ON AN EDGE: the board hangs on a rounding of the reference itself, and the dense answer is one the REFERENCE gives, in full (Compare finds nothing), once one of its
    // four limits moves by a few parts in a million. That the reference moves is not enough (review F2): the answer must be where it moves TO.
    template <class Unlike> bool OnEdge(Boards& B, std::size_t i, Unlike&& unlike) {
        const float eps = B.T.tieEps, fl = B.T.actFloor, pre = B.T.preemptMargin; const auto sh = B.T.sharp; bool like = false; Answer c;
        for (int k = 0; k < 8 && !like; ++k) { const float s = (k & 1) ? 1.0f : -1.0f; if (k < 2) B.T.tieEps = eps + s * 3e-6f; else if (k < 4) B.T.actFloor = fl + s * 3e-6f; else if (k < 6) B.T.preemptMargin = pre + s * 1e-5f; else for (auto& q : B.T.sharp) q.floor += s * 1e-5f;
            B.Retune(); B.Ask(i, c); like = !unlike(c); B.T.tieEps = eps; B.T.actFloor = fl; B.T.preemptMargin = pre; B.T.sharp = sh; }
        B.Retune(); return like; }
}
