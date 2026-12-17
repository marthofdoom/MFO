// iaus/Generate.cpp -- the PURE candidate generator (contract in iaus/Generate.h). Card I4.
// Standard headers only: tools/iaus_harness/run.sh builds this file with the host compiler.
// GPU slice G4c2: the generator's body (this file's anonymous namespace and Generate's body before) is kernel/KGenerate.h, one text templated
// over the snapshot type; Generate below instantiates it with the DLL's own Snapshot, Tuning and Generated (no copy, the same text as before).
#include "iaus/Generate.h"
#include "iaus/kernel/KGenerate.h"

#include <algorithm>
#include <cmath>

namespace MFO::Iaus {

    Generated Generate(const Snapshot& a_s, const ClassGate& a_gate, const Tuning& a_t) {
        Generated out;
        GenK::GenerateInto(a_s, a_gate, a_t, out);
        return out;
    }

    std::vector<SpellTarget> TopSpellPairs(const Decision& a_d, std::span<const Candidate> a_cands, std::size_t a_n) {
        std::vector<SpellTarget> out;
        for (const auto& r : a_d.ranked) {
            if (out.size() >= a_n) break;
            if (r.idx >= a_cands.size()) continue;
            const Candidate& c = a_cands[r.idx];
            if (c.family != Family::CastOffense && c.family != Family::CastControl) continue;
            if (c.form == 0 || c.target == 0) continue;
            const SpellTarget st{ c.form, c.target };
            if (std::find(out.begin(), out.end(), st) == out.end()) out.push_back(st);
        }
        return out;
    }

    std::vector<AskedPair> NextAskList(std::span<const AskedPair> a_prev, std::span<const SpellTarget> a_top,
                                       double a_now, double a_keepNoSec, std::size_t a_cap) {
        const auto live = [&](const AskedPair& p) {
            const double age = a_now - p.lastNo;
            return p.refused && std::isfinite(age) && age >= 0.0 && age <= a_keepNoSec;
        };
        std::vector<AskedPair> out;
        out.reserve((std::min)(a_cap, a_top.size() + a_prev.size()));
        for (const SpellTarget& t : a_top) {
            if (out.size() >= a_cap) break;
            AskedPair e{ t, false, 0.0 };
            for (const AskedPair& p : a_prev)
                if (p.pair == t && live(p)) { e = p; break; }
            if (std::find_if(out.begin(), out.end(), [&](const AskedPair& o) { return o.pair == t; }) == out.end())
                out.push_back(e);
        }
        std::vector<AskedPair> kept;
        for (const AskedPair& p : a_prev)
            if (live(p) && std::find_if(out.begin(), out.end(), [&](const AskedPair& o) { return o.pair == p.pair; }) == out.end() &&
                std::find_if(kept.begin(), kept.end(), [&](const AskedPair& o) { return o.pair == p.pair; }) == kept.end())
                kept.push_back(p);
        std::stable_sort(kept.begin(), kept.end(), [](const AskedPair& a, const AskedPair& b) { return a.lastNo > b.lastNo; });
        for (const AskedPair& p : kept) {
            if (out.size() >= a_cap) break;
            out.push_back(p);
        }
        return out;
    }

}
