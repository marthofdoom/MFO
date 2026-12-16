// tools/gpu/dllequiv/fuzz.cpp -- GPU slice G3's DLL equivalence check (tools/gpu/accept/g3.sh step dllequiv). The SAME source is built with the
// DLL's compiler (MSVC cl, msvc-wine, the DLL's Release flags, static CRT so the libm is Microsoft's, not Wine's) against the base tree and
// against the branch, run on the same seeded random inputs, and the two outputs must be identical: every bit of Decide's Decision, of
// ScoreOne's score / veto / focus / explain terms, of DecidePosture, of both TopRanked forms, of Eval on random curves and of SharpPick / Unit;
// G4 adds detail::SetFor over every (family, scrollOf), Prune::TopFoes / FoeRelevance / SafeRatio / Finite, and draws every ScoreTuning member.
// It uses only the public iaus/Core.h API (+ Iaus_internal.h's SetFor and Prune.h, G4), whose signatures G3 / G4 left unchanged, so one
// source compiles against both trees (g4.sh: G4 and its base). tools/gpu/dllequiv/plant.sh proves the fuzz sees a defect in every moved
// function. fill.inc (gen_fill.py) is the random fill of Facts, generated from each tree's own declaration (the signature line proves the two fills are the same).
//   fuzz <cases> <seed>   prints one line per 1000 cases (the running FNV-1a hash) and a last "total" line
#include "iaus/Core.h"
#include "iaus/Iaus_internal.h"   // detail::SetFor (G4)
#include "iaus/Prune.h"           // Prune::TopFoes, FoeRelevance, SafeRatio, Finite (G4)

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

using namespace MFO::Iaus;

namespace {
    std::uint64_t g_s = 0;
    std::uint64_t Next() {
        std::uint64_t z = (g_s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    int Ri(int n) { return static_cast<int>(Next() % static_cast<std::uint64_t>(n)); }
    float U01() { return static_cast<float>(Next() >> 40) * (1.0f / 16777216.0f); }
    // a fact: mostly 0..1.5, plus the sentinels and the edges the scorer branches on
    float RF() {
        switch (Ri(20)) {
        case 0: return -1.0f;
        case 1: return 0.0f;
        case 2: return 1.0f;
        case 3: return Ri(100) == 0 ? std::numeric_limits<float>::infinity() : 0.5f;
        case 4: return U01() * 3000.0f;
        case 5: return -U01();
        case 6: return U01() * 20.0f;
        default: return U01() * 1.5f;
        }
    }
    float RFT() { return Ri(3) == 0 ? std::numeric_limits<float>::infinity() : U01() * 15.0f; }   // a time to live, a distance
    void FillFacts(Facts& f) {
#include "fill.inc"
    }
    Curve RandomCurve() {
        Curve c;
        c.kind = static_cast<CurveKind>(Ri(6));
        c.a = (U01() - 0.3f) * 12.0f;
        c.b = U01() * 1.5f;
        if (c.kind == CurveKind::Bin) { c.a = U01(); c.b = 1.0f + U01(); }
        if (c.kind == CurveKind::Pow || c.kind == CurveKind::Inv) c.a = 0.2f + U01() * 3.0f;
        c.floor = Ri(3) == 0 ? U01() * 0.3f : 0.0f;
        if (Ri(4) == 0) c.zeroAbove = 0.5f + U01() * 2.0f;
        if (Ri(4) == 0) c.zeroBelow = -0.5f + U01();
        c.np = static_cast<std::uint8_t>(c.kind == CurveKind::Piece ? Ri(7) : 0);
        float x = -0.2f;
        for (int i = 0; i < c.np; ++i) { x += (Ri(8) == 0 ? 0.0f : 0.05f + U01() * 0.4f); c.px[i] = x; c.py[i] = U01() * 1.2f; }
        return c;
    }
    std::uint64_t g_h = 1469598103934665603ull;
    void H(const void* p, std::size_t n) { const auto* b = static_cast<const unsigned char*>(p); for (std::size_t i = 0; i < n; ++i) { g_h ^= b[i]; g_h *= 1099511628211ull; } }
    template <class T> void HV(const T& v) { H(&v, sizeof v); }
    void HF(float v) { std::uint32_t u; std::memcpy(&u, &v, 4); HV(u); }
    void HR(const RankedAction& r) {
        HV(r.family); HV(r.scrollOf); HV(r.form); HV(r.target); HF(r.score); HF(r.reach); HV(r.melee); HV(r.sight); HV(r.moveOnly);
    }
}

int main(int argc, char** argv) {
    const long cases = argc > 1 ? std::atol(argv[1]) : 20000;
    g_s = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 1;
    const Tuning& base = DefaultTuning();
    long nCand = 0, nEval = 0, nAct = 0, nHold = 0, nRolled = 0, nPruned = 0, nBad = 0, nTerms = 0, nCapped = 0;
    for (long k = 0; k < cases; ++k) {
        Tuning t = base;
        for (std::size_t i = 0; i < kCons; ++i) if (Ri(4) == 0) t.curve[i] = RandomCurve();
        for (std::size_t i = 0; i < kFamilies; ++i) if (Ri(3) == 0) t.actionWeight[i] = Ri(10) == 0 ? 0.0f : U01() * 2.5f;
        for (auto& f : t.focus) if (Ri(3) == 0) f = 1.0f + U01();
        // floor <= 1 (a pool that admits nothing at floor > 1 sends Decide's Hold to stepFor(-1): an out-of-range read the tuning never allows)
        for (auto& sh : t.sharp) if (Ri(2) == 0) { sh.k = Ri(6); sh.floor = 0.5f + U01() * 0.5f; sh.tau = Ri(3) == 0 ? 0.0f : U01() * 0.2f; }
        if (Ri(2) == 0) t.tieEps = U01() * 0.05f;
        if (Ri(2) == 0) t.actFloor = U01() * 0.4f;
        if (Ri(2) == 0) t.momentum = 1.0f + U01();
        if (Ri(2) == 0) t.preemptMargin = U01() * 0.5f;
        if (Ri(2) == 0) t.maxTries = Ri(8);
        if (Ri(3) == 0) t.emergencyOnlyMastered = true;
        if (Ri(2) == 0) t.kiteDistance = U01() * 800.0f;
        if (Ri(2) == 0) t.blockBase = U01();
        if (Ri(2) == 0) t.concChannelSec = U01() * 15.0f;
        if (Ri(2) == 0) t.occlusionHoldSec = U01() * 6.0f;
        if (Ri(2) == 0) t.urgencyHitsDiv = Ri(4) == 0 ? 0.0f : U01() * 5.0f;
        // MFO-B994 (G3 review F3): EVERY ScoreTuning member (kernel/KScore.h; TuneView in Catalogue.cpp) is drawn on its own, so a swapped field in
        // TuneView cannot hide behind two equal defaults (noHealRetreat, dyingSelfHp and dyingAllyHp all ship 0.25). postureDist is kPostureDist,
        // a constant, not a Tuning member. TO ADD a ScoreTuning member: one line here.
        if (Ri(2) == 0) t.waivedRangeX = 0.3f + U01();
        if (Ri(2) == 0) t.softCooldownSec = U01() * 8.0f;
        if (Ri(2) == 0) t.emergencyStrictAt = U01();
        if (Ri(2) == 0) t.offClassBase = U01() * 0.6f;
        if (Ri(2) == 0) t.offClassEmergencyLift = U01() * 0.8f;
        if (Ri(2) == 0) t.offClassCap = 0.2f + U01() * 0.9f;
        if (Ri(2) == 0) t.noHealRetreat = U01() * 0.9f;
        if (Ri(2) == 0) t.noHealDrink = U01() * 0.9f;
        if (Ri(2) == 0) t.dyingSelfHp = U01() * 0.6f;
        if (Ri(2) == 0) t.dyingAllyHp = U01() * 0.6f;
        if (Ri(2) == 0) t.dyingHitsToDown = U01() * 3.0f;
        Profile p;
        for (auto& v : p.family) if (Ri(3) == 0) v = U01() * 2.0f;
        for (auto& v : p.role) if (Ri(3) == 0) v = U01() * 2.0f;
        for (auto& v : p.school) if (Ri(3) == 0) v = U01();
        for (int i = Ri(4); i > 0; --i) p.weights.push_back({ static_cast<Family>(Ri(static_cast<int>(kFamilies))), static_cast<Cons>(Ri(static_cast<int>(kCons))), U01() * 3.0f });
        for (int i = Ri(3); i > 0; --i) p.curves.push_back({ static_cast<Family>(Ri(static_cast<int>(kFamilies))), static_cast<Cons>(Ri(static_cast<int>(kCons))), RandomCurve() });
        const int n = 1 + Ri(40);
        std::vector<Candidate> cands(static_cast<std::size_t>(n));
        for (Candidate& c : cands) {
            c.family = static_cast<Family>(Ri(static_cast<int>(kFamilies)));
            const Family so[] = { Family::CastOffense, Family::CastHeal, Family::CastBuff, Family::CastWard };
            c.scrollOf = so[Ri(4)];
            c.role = static_cast<RoleTag>(Ri(static_cast<int>(kRoleTags)));
            c.school = static_cast<std::int8_t>(Ri(7) - 1);
            c.schoolBump = Ri(3) == 0 ? U01() * 0.3f : 0.0f;
            c.form = static_cast<std::uint32_t>(Ri(6));
            c.target = static_cast<std::uint32_t>(Ri(5));
            FillFacts(c.f);
            if (Ri(3) == 0) c.f = cands[0].f;   // equal facts: ties
            // the generator's invariant (Generate.cpp: a light is a buff cast or a buff scroll). A light that is itself a heal or a ward yields to
            // itself, leaves Decide's pool empty and sends its Hold to stepFor(-1), an out-of-range read no real board reaches.
            if (!(c.family == Family::CastBuff || (c.family == Family::Scroll && c.scrollOf == Family::CastBuff))) c.f.lightBuff = false;
        }
        Mind m;
        m.epoch = static_cast<std::uint32_t>(Ri(100));
        m.recentN = static_cast<std::uint8_t>(Ri(5));
        for (auto& r : m.recent) r = static_cast<std::uint32_t>(Ri(6));
        if (Ri(2) == 0) { const Candidate& c = cands[static_cast<std::size_t>(Ri(n))]; m.hasRunning = true; m.running = Key{ c.family, c.f.posture, c.form, c.target }; m.firedAt = U01() * 10.0; }
        if (Ri(2) == 0) { const Candidate& c = cands[static_cast<std::size_t>(Ri(n))]; m.hasPosture = true; m.posture = Key{ c.family, c.f.posture, c.form, c.target }; }
        TickIn in;
        in.now = U01() * 12.0;
        in.rapportRank = static_cast<std::uint8_t>(Ri(7));
        in.commitWindowSec = U01() * 3.0;
        in.seed = Next();
        if (Ri(3) == 0) { const Candidate& c = cands[static_cast<std::size_t>(Ri(n))]; in.hasSpotAction = true; in.spotAction = Key{ c.family, c.f.posture, c.form, c.target }; }

        const Decision d = Decide(m, cands, p, t, in);
        HV(d.verdict); HV(d.newDecision); HV(d.rolled); HF(d.roll); HV(d.proposedEpoch); HV(d.generated); HV(d.evaluated); HV(d.vetoed);
        HV(d.pruned); HV(d.overCap); HV(d.buffCapped); HV(d.vetoByCons); HV(d.badFacts); HV(d.firstBadFact); HF(d.bestHeal); HV(d.rapportRank);
        for (const Scored& s : d.ranked) { HV(s.idx); HF(s.score); HF(s.base); HF(s.focus); HV(s.running); }
        for (const Step& s : d.order) { HV(s.idx); HV(s.rank); HV(s.epoch); HV(s.running); }
        nCand += n; nEval += static_cast<long>(d.evaluated); nAct += d.verdict == Verdict::Act; nHold += d.verdict == Verdict::Hold; nRolled += d.rolled;
        nPruned += static_cast<long>(d.pruned); nBad += static_cast<long>(d.badFacts); nCapped += static_cast<long>(d.buffCapped);
        std::vector<Term> terms;
        for (const Candidate& c : cands) {
            Cons vetoBy = Cons::kCount; float focus = -1.0f; terms.clear();
            HF(ScoreOne(c, m, p, t, in.rapportRank, U01(), &terms, &vetoBy, &focus)); HV(vetoBy); HF(focus);
            nTerms += static_cast<long>(terms.size());
            for (const Term& x : terms) { HV(x.cons); HF(x.x); HF(x.raw); HF(x.w); HF(x.s); HF(x.comp); }
        }
        float ps = -1.0f;
        HV(DecidePosture(m, cands, p, t, in.rapportRank, &ps)); HF(ps);
        std::array<RankedAction, 3> top{};
        const std::size_t nt = TopRanked(d, cands, top);
        HV(nt); for (std::size_t i = 0; i < nt; ++i) HR(top[i]);
        std::vector<Sight> sight(cands.size());
        for (Sight& s : sight) s = static_cast<Sight>(Ri(4));
        const MoveAsk ask{ std::span<const Candidate>(cands).subspan(0, static_cast<std::size_t>(Ri(n + 1))), sight, m, p, t };
        std::array<RankedAction, 3> top2{};
        const std::size_t nt2 = TopRanked(d, cands, top2, ask);
        HV(nt2); for (std::size_t i = 0; i < nt2; ++i) HR(top2[i]);
        for (int i = 0; i < 8; ++i) { const Curve c = RandomCurve(); HF(Eval(c, Ri(10) == 0 ? std::numeric_limits<float>::quiet_NaN() : (U01() - 0.2f) * 2.0f)); }
        std::vector<float> sc(static_cast<std::size_t>(Ri(20)));
        float v = 1.0f;
        for (float& s : sc) { v -= Ri(3) == 0 ? 0.0f : U01() * 0.1f; s = v; }
        Sharpness sh; sh.k = Ri(20); sh.floor = U01(); sh.tau = Ri(4) == 0 ? 0.0f : U01() * 0.3f;
        HV(SharpPick(sc, sh, U01()));
        const std::uint64_t us = Next(); const std::uint32_t ue = static_cast<std::uint32_t>(Next());
        HF(Unit(us, ue));
        // G4: the consideration sets as data (kernel/KCatalogue.h behind detail::SetFor), every (family, scrollOf) incl. kCount and an out-of-range one
        if (k == 0)
            for (int f = 0; f <= static_cast<int>(kFamilies) + 1; ++f)
                for (int so = 0; so <= static_cast<int>(kFamilies); ++so) {
                    const auto set = detail::SetFor(static_cast<Family>(f), static_cast<Family>(so));
                    HV(set.size()); for (const detail::Use& u : set) { HV(u.cons); HF(u.w); }
                }
        // G4: the P3 cut (kernel/KPrune.h TopFoesInto behind Prune::TopFoes): random foes with equal relevances, equal ids, NaN / inf reads
        {
            std::vector<Prune::FoeIn> fs(static_cast<std::size_t>(Ri(12)));
            for (Prune::FoeIn& f : fs) {
                f.id = static_cast<std::uint32_t>(Ri(6));
                const int dk = Ri(8);
                f.dist = dk == 0 ? std::numeric_limits<float>::quiet_NaN() : dk == 1 ? std::numeric_limits<float>::infinity() : dk == 2 ? -U01() * 100.0f
                       : dk == 3 ? 5000.0f : dk == 4 ? 512.0f : U01() * 4096.0f;
                f.hpPct = Ri(6) == 0 ? std::numeric_limits<float>::quiet_NaN() : Ri(4) == 0 ? 1.0f : U01() * 1.2f;
                f.onMe = Ri(3) == 0; f.onPlayer = Ri(3) == 0; f.onAlly = Ri(3) == 0; f.current = Ri(4) == 0; f.playerTarget = Ri(4) == 0;
                if (Ri(3) == 0 && &f != fs.data()) f = fs[0];   // a full tie
                HF(Prune::FoeRelevance(f));
            }
            const std::size_t keep = static_cast<std::size_t>(Ri(8));
            const auto top = Prune::TopFoes(fs, keep);
            HV(top.size()); for (const std::size_t i : top) HV(i);
            const float a = RF(), b = RF();
            HF(Prune::SafeRatio(a, b, 0.5f)); HF(Prune::Finite(a, -2.0f));
        }
        if ((k + 1) % 1000 == 0) std::printf("cases %ld hash %016llx\n", k + 1, static_cast<unsigned long long>(g_h));
    }
    std::printf("coverage candidates %ld evaluated %ld pruned %ld bad_facts %ld capped %ld verdict_act %ld verdict_hold %ld rolled %ld terms %ld\n",
                nCand, nEval, nPruned, nBad, nCapped, nAct, nHold, nRolled, nTerms);
    std::printf("total cases %ld hash %016llx\n", cases, static_cast<unsigned long long>(g_h));
    return 0;
}
