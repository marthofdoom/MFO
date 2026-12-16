// iaus/Score.cpp -- the combination's HOST entry points (design section 4.1-4.3). The body (per-consideration curve and weight, the
// compensation factor, gates, boosts, class and action weights, player focus, the P5 early-out) is kernel/KScore.h Kernel::Score (GPU slice
// G3): these adapters build its views of the Profile / Tuning / Mind and copy the explain terms into the caller's vector. PURE (iaus/Core.h).
#include "iaus/Iaus_internal.h"

namespace MFO::Iaus {

    namespace detail {

        ScoreOut Score(const Candidate& c, Kern::KSpan<const std::uint32_t> recent, const Kernel::ScoreProfile& p, const Kernel::ScoreTuning& t,
                       std::uint8_t rank, float bestHeal, float momentum, float cutoff, std::vector<Term>* terms) {
            const Kern::KSpan<const Use> set = SetView(c.family, c.scrollOf);
            if (!terms) return Kernel::Score(c, recent, p, t, set, rank, bestHeal, momentum, cutoff, nullptr);
            // The explain path: every consideration read, in order (at most one a consideration, so the TermList never overflows; checked anyway).
            Kernel::TermList list;
            const ScoreOut o = Kernel::Score(c, recent, p, t, set, rank, bestHeal, momentum, cutoff, &list);
            for (const Term& x : list) terms->push_back(x);
            if (list.overflow) { ScoreOut bad; bad.vetoed = true; bad.badFact = true; return bad; }   // never silent (plan trap 4)
            return o;
        }

        ScoreOut Score(const Candidate& c, const Mind& m, const Profile& p, const Tuning& t, std::uint8_t rank,
                       float bestHeal, float momentum, float cutoff, std::vector<Term>* terms) {
            return Score(c, RecentView(m), ProfileView(p), TuneView(t), rank, bestHeal, momentum, cutoff, terms);
        }

    }

    float ScoreOne(const Candidate& c, const Mind& m, const Profile& p, const Tuning& t, std::uint8_t rank,
                   float bestHeal, std::vector<Term>* terms, Cons* vetoBy, float* focus) {
        const auto o = detail::Score(c, m, p, t, rank, bestHeal, 1.0f, 0.0f, terms);
        if (vetoBy) *vetoBy = o.vetoBy;
        if (focus) *focus = o.focus;
        return o.vetoed ? 0.0f : o.score;
    }

}
