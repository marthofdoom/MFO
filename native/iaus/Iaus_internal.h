#pragma once
// iaus/Iaus_internal.h -- state shared by the iaus/ core files only (Catalogue, Score, Decide, Explain, Generate).
// PURE like Core.h: standard headers only. Nothing outside native/iaus/ (and the harness) includes this.
// GPU slice G3: Use, In and ScoreOut are in kernel/KTypes.h, the scorer's bodies (Kernel::Input, Score, ClassWeight, SchoolFactor, WeightFor, CurveFor,
// PlayerRelevant, RankRow) in kernel/KScore.h. The functions here are the HOST signatures the DLL and the sim call: thin adapters that build
// the kernel's views (ProfileView, TuneView) and forward, so there is one body of each.
#include "iaus/Core.h"
#include "iaus/kernel/KCatalogue.h"

#include <cmath>

namespace MFO::Iaus::detail {

    // The consideration set of a candidate's family (Scroll resolves through scrollOf): the table in kernel/KCatalogue.h (GPU slice G4).
    // SetFor is the std::span signature (Catalogue.cpp; the sim's --list-uses), SetView the kernel's view of the same rows.
    [[nodiscard]] std::span<const Use> SetFor(Family a_family, Family a_scrollOf);
    [[nodiscard]] inline Kern::KSpan<const Use> SetView(Family a_family, Family a_scrollOf) {
        return Kernel::SetOf(Kernel::kSetView, a_family, a_scrollOf);
    }

    // The kernel's read views of a Profile and a Tuning (kernel/KScore.h ScoreProfile / ScoreTuning). Pointers into the caller's arrays and
    // vectors: valid while the Profile / Tuning lives and is not resized. TuneView is in Catalogue.cpp (it carries kPostureDist, which lives
    // there: the sim's run.sh rewrites that one initializer into a runtime knob).
    [[nodiscard]] inline Kernel::ScoreProfile ProfileView(const Profile& a_p) {
        Kernel::ScoreProfile v;
        v.family = a_p.family.data();
        v.role = a_p.role.data();
        v.school = a_p.school.data();
        v.weights = Kern::KSpan<const ProfileWeight>(a_p.weights.data(), static_cast<int>(a_p.weights.size()));
        v.curves = Kern::KSpan<const ProfileCurve>(a_p.curves.data(), static_cast<int>(a_p.curves.size()));
        return v;
    }
    [[nodiscard]] Kernel::ScoreTuning TuneView(const Tuning& a_t);
    [[nodiscard]] inline Kern::KSpan<const std::uint32_t> RecentView(const Mind& a_m) {
        return Kern::KSpan<const std::uint32_t>(a_m.recent.data(), static_cast<int>(a_m.recentN));
    }

    // A heal candidate for the best-heal read (CastHeal, or a Scroll whose spell is a heal).
    [[nodiscard]] inline bool IsHeal(const Candidate& c) {
        return c.family == Family::CastHeal || (c.family == Family::Scroll && c.scrollOf == Family::CastHeal);
    }

    // Families whose score depends on the tick's best heal (Retreat, DrinkHealth): scored in a second pass.
    [[nodiscard]] inline bool DependsOnHeal(Family f) {
        return f == Family::Retreat || f == Family::DrinkHealth;
    }

    // Player focus relevance (section 5.2): heals or buffs the player, protects the player, or attacks the
    // player's target. Capped at one application. kernel/KScore.h.
    using Kernel::PlayerRelevant;
    using Kernel::RankRow;

    // classWeight(candidate) = Profile::family[f] x Profile::role[tag] (section 4.9).
    [[nodiscard]] inline float ClassWeight(const Candidate& a_c, const Profile& a_p) { return Kernel::ClassWeight(a_c, ProfileView(a_p)); }
    // School affinity factor: min(1, Profile::school[s] + Candidate::schoolBump); 1.0 with no school. A multiplier, never a veto.
    [[nodiscard]] inline float SchoolFactor(const Candidate& a_c, const Profile& a_p) { return Kernel::SchoolFactor(a_c, ProfileView(a_p)); }
    // A consideration's weight for this family: the Profile override, else the set's default.
    [[nodiscard]] inline float WeightFor(Family a_f, const Use& a_u, const Profile& a_p) { return Kernel::WeightFor(a_f, a_u, ProfileView(a_p)); }
    // A consideration's curve for this family: the Profile's per-class override, else the shared Tuning curve.
    [[nodiscard]] inline const Curve& CurveFor(Family a_f, Cons a_c, const Profile& a_p, const Tuning& a_t) {
        return Kernel::CurveFor(a_f, a_c, ProfileView(a_p), a_t.curve.data());
    }

    // The section 4 combination for one candidate. a_cutoff > 0 enables the P5 early-out (never with a_terms).
    // The body: kernel/KScore.h Kernel::Score. Decide builds the views once a tick (the second overload); this one builds them per call.
    [[nodiscard]] ScoreOut Score(const Candidate& a_c, const Mind& a_m, const Profile& a_p, const Tuning& a_t,
                                 std::uint8_t a_rank, float a_bestHeal, float a_momentum, float a_cutoff,
                                 std::vector<Term>* a_terms);
    [[nodiscard]] ScoreOut Score(const Candidate& a_c, Kern::KSpan<const std::uint32_t> a_recent, const Kernel::ScoreProfile& a_p,
                                 const Kernel::ScoreTuning& a_t, std::uint8_t a_rank, float a_bestHeal, float a_momentum, float a_cutoff,
                                 std::vector<Term>* a_terms);

}
