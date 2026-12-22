#pragma once
// tools/gpu/dense/Knobs.h -- ONE TUNING OF THE DRIVER on a file of boards ("knobs:<file>:<spec>", Gen.h LoadAny): the lines a tune's candidate would carry (knobs.py writes
// them from tune_driver.py's own knob tables), set through native's OWN editors (Catalogue.cpp SetTuningScalar, ConsumableWorth.h SetWorthKnob, ClassCurves.cpp SetCurveParam ...).
// A line that names nothing is an error, never skipped. HOST ONLY. The lines:
//   t.<name>=v  sw.<name>=v  worth.<name>=v  aw.<family>=v  c.<cons>.a|b=v  w.<family>.<cons>=v         shared (the driver's --set)
//   *:<family>.<cons>.<param>=v  *:family.<family>=v  *:equip.crossover=v  *:scalar.drinkHealthLine=v     every class's row (the driver's --curve; one file of boards is one class)
//   x.<name>=v  a field of Tuning no knob of the driver names (kXKnobs)
#include "gpu/dense/Boards.h"
#include "iaus/ClassCurves.h"
#include "iaus/ConsumableWorth.h"
#include <deque>
#include <fstream>
#include <map>
namespace Dn {
    struct KnobStore { std::deque<std::vector<ProfileWeight>> w; std::deque<std::vector<ProfileCurve>> c; std::deque<std::array<float, kFamilies>> f; };
    // fields the text reads and no knob of the driver names: x.<name>=v, for the tunings of knobs/ alone. TO ADD ONE: a row
    struct XKnob { const char* name; void (*f)(Tuning&, float); };
    inline constexpr XKnob kXKnobs[] = { { "x.emergencyOnlyMastered", [](Tuning& t, float v) { t.emergencyOnlyMastered = v != 0.0f; } }, { "x.emergencyStrictAt", [](Tuning& t, float v) { t.emergencyStrictAt = v; } }, { "x.maxCandidates", [](Tuning& t, float v) { t.maxCandidates = static_cast<int>(v); } } };
    inline bool ApplyKnobs(Boards& B, const std::string& path, KnobStore& keep) {
        namespace CC = MFO::Iaus::ClassCurves; struct Line { std::string key; float v; }; std::vector<Line> cls; std::vector<ProfileWeight> shared; std::ifstream in(path); if (!in) { std::fprintf(stderr, "%s: cannot be read\n", path.c_str()); return false; }
        const auto no = [&](const std::string& l, const std::string& why) { std::fprintf(stderr, "%s: '%s': %s\n", path.c_str(), l.c_str(), why.c_str()); return false; };
        const auto two = [](const std::string& s, std::size_t at, std::size_t& f, std::size_t& c, std::string& rest) { char* e = nullptr; const char* p = s.c_str() + at; f = std::strtoul(p, &e, 10); if (e == p || *e != '.') return false; p = e + 1; c = std::strtoul(p, &e, 10); if (e == p) return false; rest = *e == '.' ? e + 1 : e; return f < kFamilies && c < kCons; };
        for (std::string l; std::getline(in, l);) { if (l.empty() || l[0] == '#') continue; const auto eq = l.find('='); if (eq == std::string::npos) return no(l, "no value"); const std::string k = l.substr(0, eq); const float v = std::strtof(l.c_str() + eq + 1, nullptr); std::string why; std::size_t f = 0, c = 0; std::string rest;
            if (k.rfind("*:", 0) == 0) { cls.push_back({ k.substr(2), v }); continue; }
            if (k.rfind("x.", 0) == 0) { bool is = false; for (const XKnob& x : kXKnobs) if (k == x.name) { x.f(B.T, v); is = true; } if (!is) return no(l, "no such field"); continue; }
            if (k.rfind("t.", 0) == 0 || k.rfind("sw.", 0) == 0) { if (!SetTuningScalar(B.T, k, v, &why)) return no(l, why); continue; }
            if (k.rfind("worth.", 0) == 0) { if (!SetWorthKnob(B.T.worth, k.substr(6), v, &why)) return no(l, why); if (k == "worth.floor") B.T.curve[static_cast<std::size_t>(Cons::ConsumableWorth)].zeroBelow = v; /* Tune.h SetParam does the same */ continue; }
            if (k.rfind("aw.", 0) == 0) { f = std::strtoul(k.c_str() + 3, nullptr, 10); if (f >= kFamilies) return no(l, "no such family"); B.T.actionWeight[f] = v; continue; }
            if (k.rfind("c.", 0) == 0) { char* e = nullptr; c = std::strtoul(k.c_str() + 2, &e, 10); const std::string p = e; if (c >= kCons || (p != ".a" && p != ".b")) return no(l, "no such curve"); (p == ".a" ? B.T.curve[c].a : B.T.curve[c].b) = v; continue; }
            if (k.rfind("w.", 0) == 0) { if (!two(k, 2, f, c, rest) || !rest.empty()) return no(l, "no such weight"); shared.push_back({ static_cast<Family>(f), static_cast<Cons>(c), v }); continue; }
            return no(l, "no such knob"); }
        std::map<std::string, Kernel::ScoreProfile> seen;   // one new profile a profile of the file
        for (BoardK& b : B.host) { std::string id; const auto put = [&](const void* p, std::size_t n) { id.append(static_cast<const char*>(p), n); }; put(b.prof.family, sizeof(float) * kFamilies); put(b.prof.role, sizeof(float) * kRoleTags); put(b.prof.school, sizeof(float) * kSchools); put(b.prof.weights.data, sizeof(ProfileWeight) * static_cast<std::size_t>(b.prof.weights.count)); put("|", 1); put(b.prof.curves.data, sizeof(ProfileCurve) * static_cast<std::size_t>(b.prof.curves.count));
            for (const Line& l : cls) if (l.key == "scalar.drinkHealthLine") b.gate.drinkHealthLine = l.v;
            const auto [it, fresh] = seen.try_emplace(id, b.prof); if (fresh) { CC::Row row; for (const auto& q : b.prof.curves) row.curves.push_back({ q.family, q.cons, q.curve }); for (const auto& q : b.prof.weights) row.weights.push_back({ q.family, q.cons, q.w }); std::array<float, kFamilies> fam{}; std::copy_n(b.prof.family, kFamilies, fam.begin());
                for (const Line& l : cls) { std::size_t f = 0, c = 0; std::string rest; if (l.key == "scalar.drinkHealthLine") continue;
                    if (l.key.rfind("family.", 0) == 0) { f = std::strtoul(l.key.c_str() + 7, nullptr, 10); if (f >= kFamilies || !(l.v > 0.0f)) return no(l.key, "no such family"); fam[f] = l.v; continue; }
                    if (l.key == "equip.crossover") { for (const Cons k : { Cons::PostureRanged, Cons::PostureMelee }) if (!CC::SetCurveParam(row, Family::Posture, k, B.T.curve[static_cast<std::size_t>(k)], "b", l.v)) return no(l.key, "refused"); continue; }
                    if (!two(l.key, 0, f, c, rest) || !(rest == "w" ? CC::SetWeight(row, static_cast<Family>(f), static_cast<Cons>(c), l.v) : CC::SetCurveParam(row, static_cast<Family>(f), static_cast<Cons>(c), B.T.curve[c], rest, l.v))) return no(l.key, "refused by native's own editor"); }
                for (const ProfileWeight& q : shared) if (!CC::SetWeight(row, q.family, q.cons, q.w)) return no("w.", "refused");   // the shared weights after the class's own, as ClassCurves.h SetSharedWeights says
                std::vector<ProfileWeight> w; for (const auto& q : row.weights) w.push_back({ q.family, q.cons, q.w }); std::vector<ProfileCurve> c; for (const auto& q : row.curves) c.push_back({ q.family, q.cons, q.curve }); keep.w.push_back(std::move(w)); keep.c.push_back(std::move(c)); keep.f.push_back(fam);
                it->second.weights = KSpan<const ProfileWeight>(keep.w.back().data(), static_cast<int>(keep.w.back().size())); it->second.curves = KSpan<const ProfileCurve>(keep.c.back().data(), static_cast<int>(keep.c.back().size())); it->second.family = keep.f.back().data(); }
            b.prof = it->second; keep.f.emplace_back(); std::copy_n(it->second.family, kFamilies, keep.f.back().begin()); b.prof.family = keep.f.back().data(); }   // his own family weights: Gen.h's Mutate multiplies them in place
        B.Retune(); return true; }
}
