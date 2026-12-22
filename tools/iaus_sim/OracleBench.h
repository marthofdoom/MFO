#pragma once
// iaus_sim/OracleBench.h -- the two processor benches of the ground-up GPU plan (Docs/research/2026-12/gpu-ground-up-plan.md 5; the identity checked, the results: iaus-sim-v4.md 32). HOST-ONLY,
// both OFF by default. Neither changes a pick, a draw or a line of the ordinary output: they play extra rollouts on streams nobody else reads, or only look.
//
// B1, `--oracle-label N`: THE ORACLE'S GAIN READ FROM ITS DECISIONS. Two sums a fight, printed as one ORCLABEL line, each with its error:
//   held   the plan's estimator: where the played option is not IAUS's pick, N fresh streams of both, rolled as the race rolls them (the option HELD for its
//          commitment, then IAUS). heldAct + heldOrd
//   call   the exact one. U(oracle's fight) - U(IAUS's fight) is, in the mean, the sum over EVERY call of the oracle's policy of V(the fight as the call left it) -
//          V(the same fight as IAUS's own call would have left it), V = IAUS for everybody to the end. So the CALL is labelled, not the option: at every lap that serves
//          a follower the oracle drives and at every movement window it orders at. Split by what the call was: same (he played IAUS's pick), other, busy (his body was
//          not free: the oracle leaves him be, IAUS decides), order. A call that leaves the very state IAUS's does (Digest.h) is worth 0 and plays nothing.
//   Why held is not exact: iaus-sim-v4.md 32.1.
// B2, `--oracle-digest <file>` [`--oracle-digest-every N`]: SIBLING MERGES. The rollouts of the subject's races are digested every kEvery ticks and at the end (MergeWatch),
// one JSON line a race: how many ticks lie after the point where a rollout is the same fight as an earlier option's on the same stream.
#include "iaus_sim/Digest.h"

#include <mutex>

namespace Sim {

    inline thread_local long tl_rollTicks = 0;   // world steps played inside rollouts (OraclePolicy::RunFor), the cost unit of both benches

    struct LabelSum {
        long n = 0, miss = 0; double sum = 0, var = 0;   // labelled calls, calls that could not be labelled, the sum of their mean leads, the sum of the squared errors of those means
        void Add(const std::vector<double>& d) { if (d.empty()) { ++miss; return; } const double m = double(d.size()); double s = 0, q = 0; for (double x : d) s += x; s /= m; for (double x : d) q += (x - s) * (x - s); ++n; sum += s; var += d.size() > 1 ? q / (m - 1) / m : 0.0; }
    };
    enum LabelKind : int { kLabHeldAct = 0, kLabHeldOrd, kLabSame, kLabOther, kLabBusy, kLabOrder, kLabKinds };
    struct LabelBook {
        std::array<LabelSum, kLabKinds> sum{}; long alike = 0;   // alike: calls that left the same state as IAUS's
        long ticks0 = tl_rollTicks, held = 0, call = 0, mode = 0;   // world steps of the held labels, the call labels, the mode leads (--mode-accept's own)
        [[nodiscard]] std::string Line(int N, double uI, double uO) const {
            const auto two = [&](int a, int b) { double s = 0, v = 0; for (int i = a; i <= b; ++i) { s += sum[static_cast<std::size_t>(i)].sum; v += sum[static_cast<std::size_t>(i)].var; } char c[64]; std::snprintf(c, sizeof c, "%.4f/%.4f", s, std::sqrt(v)); return std::string(c); };
            const auto one = [&](int i) { const LabelSum& q = sum[static_cast<std::size_t>(i)]; char c[96]; std::snprintf(c, sizeof c, "%.4f/%.4f/%ld/%ld", q.sum, std::sqrt(q.var), q.n, q.miss); return std::string(c); };
            char b[256]; std::snprintf(b, sizeof b, "n=%d dU=%.4f", N, uO - uI); std::string o = std::string(b) + " held=" + two(kLabHeldAct, kLabHeldOrd) + " call=" + two(kLabSame, kLabOrder);
            const char* nm[] = { "heldAct", "heldOrd", "same", "other", "busy", "order" }; for (int i = 0; i < kLabKinds; ++i) o += std::string(" ") + nm[i] + "=" + one(i);
            std::snprintf(b, sizeof b, " alike=%ld ticks race=%ld mode=%ld held=%ld call=%ld", alike, tl_rollTicks - ticks0 - mode - held - call, mode, held, call); return o + b; }
    };

    inline std::FILE* g_oracleDigest = nullptr;
    inline int g_oracleDigestEvery = 1;   // every N-th race of the subject, actions and orders counted apart
    inline std::unique_ptr<Digest::Loose> g_oracleLoose;   // --oracle-digest-loose <file>: a second, UNSOUND digest without the fields the file names (Digest.h LooseV)
    struct MergeWatch;
    inline thread_local MergeWatch* tl_watch = nullptr;   // the rollout being played is watched (RunFor)
    // One race. An "earlier" sibling = an option the race rolled before this one on the same stream. merge: the first checkpoint at which this rollout's digest is an earlier
    // sibling's at the same tick. From there on the two are compared at every checkpoint and at the end: `broken` counts a pair that parted again, which would be a hole in the
    // digest (it must be 0).
    // ceiling: the ticks of the rollouts that end with an earlier sibling's score, which is more than any digest could save.
    struct MergeWatch {
        static constexpr int kEvery = 15; static constexpr std::array<long, 6> kPlan{ 0, 15, 30, 60, 150, 300 };   // kPlan: the ticks the plan names (5, B2)
        struct Roll { std::size_t opt = 0; int k = 0; long ticks = 0; std::vector<Digest::Mark> at; Digest::Mark end; double u = 0; long merge = -1, plan = -1, noLuck = -1, loose = -1; int with = -1, looseWith = -1; std::vector<std::pair<int, std::uint64_t>> field; };
        std::vector<Roll> rolls; std::map<std::tuple<long, int, Digest::Sum, Digest::Sum>, int> seen; std::map<std::tuple<long, int, Digest::Sum>, int> seenNoLuck, seenLoose; long broken = 0; Roll* cur = nullptr;
        std::map<std::string, int> ids; std::vector<std::string> names;
        void Begin(std::size_t opt, int k) { rolls.emplace_back(); cur = &rolls.back(); cur->opt = opt; cur->k = k; tl_watch = this; }
        void Drop() { rolls.pop_back(); cur = nullptr; tl_watch = nullptr; }
        void Tick(const Fight& G, const Policy& P) {
            const long n = cur->ticks++; if (n % kEvery) return; const Digest::Mark m = Digest::Of(G, P.Pending()); cur->at.push_back(m); const int me = static_cast<int>(rolls.size()) - 1;
            const int is = seen.try_emplace({ n, cur->k, m.state, m.luck }, me).first->second; const bool plan = std::find(kPlan.begin(), kPlan.end(), n) != kPlan.end();
            if (cur->merge >= 0) { const Roll& w = rolls[static_cast<std::size_t>(cur->with)]; const std::size_t i = cur->at.size() - 1; broken += i >= w.at.size() || !w.at[i].Same(m); if (plan && cur->plan < 0) cur->plan = n; }
            else if (is != me) { cur->merge = n; cur->with = is; if (plan) cur->plan = n; }
            if (cur->noLuck < 0 && seenNoLuck.try_emplace({ n, cur->k, m.state }, me).first->second != me) cur->noLuck = n;
            if (g_oracleLoose && cur->loose < 0) if (const int w = seenLoose.try_emplace({ n, cur->k, Digest::OfLoose(G, P.Pending(), *g_oracleLoose) }, me).first->second; w != me) { cur->loose = n; cur->looseWith = w; } }
        void End(const Fight& G, double u) { tl_watch = nullptr; cur->u = u; cur->end = Digest::Of(G);
            if (cur->merge >= 0) { const Roll& w = rolls[static_cast<std::size_t>(cur->with)]; broken += w.ticks != cur->ticks || w.u != u || !w.end.Same(cur->end); }
            for (const auto& kv : Digest::Fields(G)) { const auto [it, fresh] = ids.try_emplace(kv.first, static_cast<int>(names.size())); if (fresh) names.push_back(kv.first); cur->field.push_back({ it->second, kv.second }); }
            std::sort(cur->field.begin(), cur->field.end()); cur = nullptr; }
        [[nodiscard]] std::string Json(double t, bool order, std::size_t options, int streams) const {
            long ticks = 0, saved = 0, savedPlan = 0, savedNoLuck = 0, merged = 0, at0 = 0, sameU = 0, endOnly = 0, open = 0, ceiling = 0, savedLoose = 0, loose = 0, looseWrong = 0, looseRight = 0; std::map<std::string, long> diff, sets; std::map<long, long> when;
            for (std::size_t i = 0; i < rolls.size(); ++i) { const Roll& r = rolls[i]; ticks += r.ticks; if (r.merge >= 0) { ++merged; ++when[r.merge]; saved += r.ticks - r.merge; at0 += r.merge == 0; } if (r.plan >= 0) savedPlan += r.ticks - r.plan; if (r.noLuck >= 0) savedNoLuck += r.ticks - r.noLuck;
                const Roll* z = nullptr; for (std::size_t j = 0; j < i && !z; ++j) if (rolls[j].k == r.k && rolls[j].u == r.u) z = &rolls[j]; if (r.loose >= 0) { ++loose; savedLoose += r.ticks - r.loose; const bool right = rolls[static_cast<std::size_t>(r.looseWith)].u == r.u; looseWrong += !right; if (right) looseRight += r.ticks - r.loose; } if (!z) continue; ++sameU; ceiling += r.ticks; if (r.merge >= 0) continue;
                if (z->end.Same(r.end)) { ++endOnly; continue; } ++open;   // the same end score, never the same state: what differs at the end
                std::vector<int> d; std::size_t a = 0, b = 0; while (a < z->field.size() || b < r.field.size()) { if (b == r.field.size() || (a < z->field.size() && z->field[a].first < r.field[b].first)) d.push_back(z->field[a++].first); else if (a == z->field.size() || r.field[b].first < z->field[a].first) d.push_back(r.field[b++].first); else { if (z->field[a].second != r.field[b].second) d.push_back(r.field[b].first); ++a; ++b; } }
                std::string s; int real = 0; std::vector<std::string> nm; for (int q : d) if (names[static_cast<std::size_t>(q)][0] != '~') { ++real; nm.push_back(names[static_cast<std::size_t>(q)]); ++diff[nm.back()]; } std::sort(nm.begin(), nm.end()); if (real <= 8) for (const auto& q : nm) s += (s.empty() ? "" : "+") + q; else s = "(more than 8)"; ++sets[s]; }
            const auto obj = [](const auto& m) { std::string o = "{"; for (const auto& kv : m) { if constexpr (std::is_same_v<std::remove_cvref_t<decltype(kv.first)>, std::string>) o += "\"" + kv.first + "\":"; else o += "\"" + std::to_string(kv.first) + "\":"; o += std::to_string(kv.second) + ","; } if (o.size() > 1) o.pop_back(); return o + "}"; };
            char b[512]; std::snprintf(b, sizeof b, "{\"t\":%.3f,\"order\":%d,\"options\":%zu,\"streams\":%d,\"rolls\":%zu,\"ticks\":%ld,\"saved\":%ld,\"savedPlan\":%ld,\"savedNoLuck\":%ld,\"merged\":%ld,\"at0\":%ld,\"sameU\":%ld,\"endOnly\":%ld,\"open\":%ld,\"broken\":%ld,\"ceiling\":%ld,\"loose\":%ld,\"savedLoose\":%ld,\"looseWrong\":%ld,\"looseRight\":%ld,", t, int(order), options, streams, rolls.size(), ticks, saved, savedPlan, savedNoLuck, merged, at0, sameU, endOnly, open, broken, ceiling, loose, savedLoose, looseWrong, looseRight);
            return std::string(b) + "\"when\":" + obj(when) + ",\"diff\":" + obj(diff) + ",\"sets\":" + obj(sets) + "}\n"; }
    };

}
