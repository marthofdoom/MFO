// iaus/Decide.cpp -- one tick's decision (design 4.4-4.8 and 5.1), the HOST side. PURE (iaus/Core.h).
// THE BODIES are kernel/KDecide.h (GPU slice G6n: ranking with ties, momentum, the commitment window, the act floor, the walk order, the lights, the export for
// the movement pass, the posture layer, the Mind bookkeeping), kernel/KPick.h (the pick, the pool, the tie rule) and kernel/KScore.h (the scorer): one text for
// the DLL, the CPU sim and the GPU sim. Here: the public signatures, the std::vector work lists and std::sort. The host's lists are unbounded, so the bool a
// body answers (a list refused) is always true here (asserted).
#include "iaus/Iaus_internal.h"
#include "iaus/kernel/KDecide.h"

#include <algorithm>
#include <cassert>
#include <cstddef>

namespace MFO::Iaus {

    static_assert(Kernel::DecideTuningContract<Tuning>, "Tuning breaks the decision's tuning contract (kernel/KDecide.h MFO_K_DECIDE_SCALARS)");
    static_assert(Kernel::DecisionContract<Decision>, "Decision breaks the decision contract (kernel/KDecide.h MFO_K_DECISION_SCALARS)");

    namespace {
        // std::sort, not the kernel's: where the comparator ties two rows (kernel/KDecide.h W::Sort) the order is the library's, and the DLL keeps the one it had.
        struct HostSort {
            template <class T, class Less>
            static void Sort(T* a_v, std::size_t a_n, Less a_less) { std::sort(a_v, a_v + a_n, a_less); }
        };
        struct HostWork : HostSort {
            std::vector<float>       lightKey;
            std::vector<std::size_t> lightPos;
            std::vector<Scored>      lightRows;
            std::vector<float>       lightSlot;
            std::vector<int>         eligible;
            std::vector<float>       scores;
        };
        struct HostFarWork : HostSort {
            std::vector<Scored>       far;
            std::vector<RankedAction> rows, lights, farRows;
        };
    }

    int RankOf(std::uint32_t e) { return Kernel::RankOf(e); }

    std::size_t SharpPick(std::span<const float> s, const Sharpness& sh, float u) {
        return static_cast<std::size_t>(Kernel::SharpPick(Kern::KSpan<const float>(s.data(), static_cast<int>(s.size())), sh, u));
    }

    Decision Decide(const Mind& m, std::span<const Candidate> cands, const Profile& p, const Tuning& t,
                    const TickIn& in) {
        Decision d;
        d.ranked.reserve(32);
        HostWork w;
        [[maybe_unused]] const bool whole = Kernel::DecideInto(m, cands, detail::ProfileView(p), detail::TuneView(t), Kernel::kSetView, t, in, d, w);
        assert(whole && "a std::vector refused a row");
        return d;
    }

    std::size_t TopRanked(const Decision& d, std::span<const Candidate> cands, std::array<RankedAction, 3>& out) {
        return Kernel::TopRankedInto(d, cands, out.data(), out.size());
    }

    std::size_t TopRanked(const Decision& d, std::span<const Candidate> cands, std::array<RankedAction, 3>& out, const MoveAsk& ask) {
        HostFarWork w;
        return Kernel::TopRankedFarInto(d, cands, ask.cands, ask.sight, ask.mind, detail::ProfileView(ask.profile), detail::TuneView(ask.tuning), Kernel::kSetView,
                                        ask.tuning, out.data(), out.size(), w);
    }

    int DecidePosture(const Mind& m, std::span<const Candidate> cands, const Profile& p, const Tuning& t,
                      std::uint8_t rank, float* outScore) {
        return Kernel::DecidePostureOf(m, cands, detail::ProfileView(p), detail::TuneView(t), Kernel::kSetView, t, rank, outScore);
    }

    void OnFired(Mind& m, const Candidate& c, const Step& s, double now) { Kernel::OnFired(m, c, s, now); }
    void OnPostureFired(Mind& m, const Candidate& c) { Kernel::OnPostureFired(m, c); }
    void EndDecision(Mind& m) { Kernel::EndDecision(m); }

}
