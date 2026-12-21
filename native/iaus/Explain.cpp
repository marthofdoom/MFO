// iaus/Explain.cpp -- the explain record (design section 6): the [iaus] decision line, the [iaus-why] per-candidate
// breakdown, the log pacing, and the board readout. PURE (iaus/Core.h): it builds strings, Engine.cpp logs them.
#include "iaus/Iaus_internal.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>
#include <vector>

namespace MFO::Iaus {

    namespace {
        constexpr std::string_view kRoman[] = { "I", "II", "III", "IV", "V" };

        std::string FormRef(std::string_view name, std::uint32_t id) {
            if (name.empty()) return std::format("{:08X}", id);
            return std::format("{}({:08X})", name, id);
        }

        std::string Num(float v) {
            if (std::isinf(v)) return v > 0 ? "inf" : "-inf";
            if (std::abs(v) >= 10.0f) return std::format("{:.0f}", v);
            return std::format("{:.2f}", v);
        }
    }

    std::string Label(const Candidate& c) {
        std::string s;
        if (c.family == Family::Posture) {
            s = std::format("equip {}", Name(c.f.posture));
            if (c.f.postureCurrent) s += " (keep)";
            return s;
        }
        s = std::string(Name(c.family));
        if (c.form != 0) { s += ' '; s += FormRef(c.formName, c.form); }
        if (c.target != 0) { s += " -> "; s += FormRef(c.targetName, c.target); }
        return s;
    }

    std::string FormatDecision(const Decision& d, std::span<const Candidate> cands, const Tuning& t, int pickedStep,
                               std::span<const WalkNote> walk, double ms) {
        std::string s;
        const std::string_view rank = kRoman[detail::RankRow(d.rapportRank)];
        auto scoreOf = [&](std::uint16_t idx) {
            for (const auto& r : d.ranked)
                if (r.idx == idx) return r;
            return Scored{ idx, 0.0f, 0.0f, 1.0f, false };
        };

        if (d.verdict == Verdict::Idle) {
            if (d.ranked.empty()) s = std::format("idle: nothing above the floor {:.2f}", t.actFloor);
            else s = std::format("idle: {} above the floor {:.2f} but none in the pick pool, and nothing runs", d.ranked.size(), t.actFloor);   // MFO-B993
        } else {
            const bool fired = pickedStep >= 0 && static_cast<std::size_t>(pickedStep) < d.order.size();
            const Step& head = fired ? d.order[static_cast<std::size_t>(pickedStep)] : d.order.front();
            const Scored hs = scoreOf(head.idx);
            if (d.verdict == Verdict::Hold) s = "hold=";
            else if (fired) s = "pick=";
            else s = "none fired, first=";
            s += std::format("{} {:.3f}", Label(cands[head.idx]), hs.score);
            int shown = 1;
            for (const auto& r : d.ranked) {
                if (shown >= 3) break;
                if (r.idx == head.idx) continue;
                ++shown;
                s += std::format(" | {} {} {:.3f}", shown, Label(cands[r.idx]), r.score);
            }
            s += std::format(" | n={}/{} r={}", d.evaluated, d.generated, rank);
            s += d.rolled ? std::format(" roll={:.2f}", d.roll) : std::string(" roll=-");
            s += hs.running ? std::format(" mom=+{:.0f}%", (t.momentum - 1.0f) * 100.0f) : std::string(" mom=0");
            if (hs.focus > 1.0f) s += std::format(" pf=x{:.2f}", hs.focus);
            s += std::format(" walk={}", fired ? pickedStep + 1 : 0);
            if (!walk.empty()) {
                s += " (";
                bool first = true;
                int n = 0;
                for (const auto& w : walk) {
                    ++n;
                    if (!first) s += ", ";
                    first = false;
                    const Candidate& c = cands[w.idx];
                    const std::string_view what = c.formName.empty() ? Name(c.family) : c.formName;
                    s += std::format("{}: {} '{}'", n, what, w.reason);
                }
                s += ")";
            }
        }
        if (d.vetoed || d.pruned) s += std::format(" veto={} pruned={}", d.vetoed, d.pruned);
        {   // fix/spell-worth: which consideration did the vetoing (the per-name counts of this decision), the most numerous first
            std::vector<std::pair<std::uint16_t, std::size_t>> by;
            for (std::size_t i = 0; i < d.vetoByCons.size(); ++i)
                if (d.vetoByCons[i] > 0) by.emplace_back(d.vetoByCons[i], i);
            std::sort(by.begin(), by.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
            if (!by.empty()) {
                s += " vetoBy[";
                for (std::size_t i = 0; i < by.size() && i < 6; ++i)
                    s += std::format("{}{}={}", i ? " " : "", Name(static_cast<Cons>(by[i].second)), by[i].first);
                s += "]";
            }
        }
        {   // fix/spell-worth: the best offense spell by RAW expected damage on its foe (Facts::expDamage: measured, the foe's resists applied), where it stands
            const Candidate* bestC = nullptr;
            for (const Candidate& c : cands)
                if (c.family == Family::CastOffense && c.f.expDamage > 0.0f && (!bestC || c.f.expDamage > bestC->f.expDamage)) bestC = &c;
            if (bestC) {
                const auto idx = static_cast<std::uint16_t>(bestC - cands.data());
                std::size_t pos = 0;
                bool found = false;
                for (std::size_t i = 0; i < d.ranked.size(); ++i)
                    if (d.ranked[i].idx == idx) { pos = i + 1; found = true; break; }
                s += std::format(" bestDmg[{} dmg {:.1f} ({})", Label(*bestC), bestC->f.expDamage, bestC->f.effectRate > 0.0f ? "measured" : "placeholder");   // effectRate is 0 for an unmeasured spell
                if (found) s += std::format(" score {:.3f} rank {}/{}]", d.ranked[pos - 1].score, pos, d.ranked.size());
                else s += " not ranked (vetoed, pruned or under the floor)]";
            }
        }
        if (d.overCap) s += std::format(" OVER-CAP({} offered)", d.generated);
        if (d.badFacts) s += std::format(" BAD-FACTS={}", d.badFacts);
        s += std::format(" {:.3f}ms", ms);
        return s;
    }

    std::string FormatWhy(const Candidate& c, const Mind& m, const Profile& p, const Tuning& t, std::uint8_t rank,
                          float bestHeal) {
        std::vector<Term> terms;
        Cons vetoBy = Cons::kCount;
        float focus = 1.0f;
        const float score = ScoreOne(c, m, p, t, rank, bestHeal, &terms, &vetoBy, &focus);
        std::string s = std::format("{} = {:.3f}", Label(c), score);
        if (score <= 0.0f) {
            const bool bad = !FactsFinite(c.f);
            s += std::format(" VETO {}", bad ? std::string_view("BAD-FACT (NaN/inf)")
                                             : (vetoBy == Cons::kCount ? std::string_view("weight") : Name(vetoBy)));
        }
        for (const auto& tm : terms) {
            const Role role = RoleOf(tm.cons);
            if (role == Role::Gate) { if (tm.raw <= 0.0f) s += std::format(" | {} FAIL", Name(tm.cons)); continue; }
            s += std::format(" | {} x={} {}", Name(tm.cons), Num(tm.x), Num(role == Role::Boost ? tm.raw : tm.comp));
            if (role == Role::Shape && tm.w != 1.0f) s += std::format(" w{:.1f}", tm.w);
        }
        const auto fi = static_cast<std::size_t>(c.family);
        s += std::format(" | aw {:.2f} cw {:.2f}", fi < kFamilies ? t.actionWeight[fi] : 0.0f,
                         detail::ClassWeight(c, p));
        if (focus > 1.0f) s += std::format(" pf {:.2f}", focus);
        if (const float sw = detail::SchoolFactor(c, p); sw != 1.0f) s += std::format(" sw {:.2f}", sw);
        return s;
    }

    bool ShouldLog(Mind& m, const Key& pick, Verdict verdict, bool fired, double now, const Tuning& t) {
        // The verdict and the fired flag are part of the identity (review round 1, finding 5): Act -> Hold on the
        // same key, a pick -> "none fired", and Idle (whose key is the default Key{}) all log at once.
        const auto v = static_cast<std::uint8_t>(verdict);
        if (m.hasLogged && m.logged == pick && m.loggedVerdict == v && m.loggedFired == fired &&
            now - m.loggedAt < t.logRepeatSec)
            return false;
        m.hasLogged = true;
        m.logged = pick;
        m.loggedVerdict = v;
        m.loggedFired = fired;
        m.loggedAt = now;
        return true;
    }

    Readout MakeReadout(const Decision& d, std::span<const Candidate> cands, const Mind& m, const Tuning& t,
                        double now, const Profile* p) {
        Readout r;
        static const Profile kDefault;   // uncustomised catalogue: what the scan scores with until card I8
        const Profile& prof = p ? *p : kDefault;
        r.rapportRank = d.rapportRank;
        r.actFloor = t.actFloor;
        r.verdict = d.verdict;
        for (const auto& s : d.ranked) {
            if (r.topN >= r.top.size()) break;
            r.top[r.topN].label = Label(cands[s.idx]);
            r.top[r.topN].score = s.score;
            r.top[r.topN].why = FormatWhy(cands[s.idx], m, prof, t, d.rapportRank, d.bestHeal);
            ++r.topN;
        }
        if (!d.order.empty()) r.pick = Label(cands[d.order.front().idx]);
        r.runningSec = m.hasRunning ? (std::max)(0.0, now - m.decidedAt) : 0.0;
        return r;
    }

}
