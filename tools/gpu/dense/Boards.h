#pragma once
// tools/gpu/dense/Boards.h -- the recorded decision boards (tools/gpu/w0/BoardFile.h, recorded by rec.py) and THE REFERENCE: what the sim's own text (KGenerate.h,
// KDecide.h) answers on each of them, everything the served tick reads of it (iaus_sim/Policy.h ServeWith). HOST ONLY. Built with -DMFO_K_STD=1, as the sim is.
#include "gpu/dllequiv/ViewOf.h"
#include "gpu/w0/BoardFile.h"
#include "iaus/Iaus_internal.h"
#include "iaus/kernel/KDecide.h"
#include "iaus/kernel/KGenerate.h"
#include "iaus/kernel/KTuning.h"
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>
namespace Dn {
    using namespace MFO::Iaus; using MFO::Kern::KSpan; using MFO::Kern::Carver; using W0::BoardK;
    inline double CpuNs() { timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return 1e9 * static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_nsec); }
    struct Block { std::vector<unsigned char> raw; unsigned char* p = nullptr; void Size(std::size_t n) { if (raw.size() >= n + 64) return; raw.assign(n + 64, 0); p = raw.data() + (64 - reinterpret_cast<std::uintptr_t>(raw.data()) % 64) % 64; } };
    struct MoveRow { Family family = Family::kCount, scrollOf = Family::kCount; std::uint32_t form = 0, target = 0; float score = 0, reach = 0; bool meleeRange = false; Sight sight = Sight::None; bool moveOnly = false; };   // iaus/Core.h RankedAction
    // the reference's answer on one board
    struct Answer {
        bool whole = false; std::vector<CandidateCore> acts, post, far; Verdict verdict = Verdict::Idle; std::vector<int> order; std::vector<Scored> ranked; MoveRow top[3]; int nTop = 0; int posture = -1; float postureScore = 0; bool spellsHold = false;
        std::vector<SpellTarget> ask, cap; std::vector<GenFirePair> fire; std::size_t generated = 0; bool overCap = false, newDecision = false, rolled = false; float bestHeal = 0; bool closeRefused = false, closeRefusing = false, healRefused = false, scrollGen = false; double genNs = 0, decNs = 0;
    };
    struct Views { Kernel::TuningView tu; Kernel::DecideTuningView dt; Kernel::ScoreTuning tv; Kernel::SetTable sets; };
    struct Boards {
        W0::FileHead h; std::vector<BoardK> host; Block arena; Tuning T; Views t; std::string name;
        std::vector<CandidateCore> acts; Block one;
        bool Load(const std::string& path, std::size_t max = ~std::size_t{ 0 }) {
            name = path.substr(path.rfind('/') + 1); std::FILE* f = std::fopen(path.c_str(), "rb"); if (!f) { std::fprintf(stderr, "%s: cannot be read\n", path.c_str()); return false; }
            bool ok = std::fread(&h, sizeof h, 1, f) == 1 && h.boardSize == sizeof(BoardK) && h.tuningSize == sizeof(Tuning);
            if (ok) { std::vector<unsigned char> tb(sizeof(Tuning)); host.resize(h.boards); arena.Size(h.arena); ok = std::fread(tb.data(), 1, tb.size(), f) == tb.size() && std::fread(host.data(), sizeof(BoardK), host.size(), f) == host.size() && std::fread(arena.p, 1, h.arena, f) == h.arena; std::memcpy(static_cast<void*>(&T), tb.data(), sizeof T); }
            std::fclose(f); if (!ok) { std::fprintf(stderr, "%s: not a board file of this build\n", path.c_str()); return false; } if (host.size() > max) host.resize(max); for (BoardK& b : host) W0::Relocate(b, arena.p, arena.p); Retune(); return true;
        }
        void Retune() { t.tu = DllEquiv::ViewStore::Of(T); t.dt = DllEquiv::DecideTuningOf(T); t.tv = detail::TuneView(T); t.sets = Kernel::kSetView; }   // after a change of T
        // `times`: how often Generate + Decide run (the reference's own time, CPU ns of the last run)
        // roleOf, role: that candidate reads another role's weight (Compare.h eLight)
        void Ask(std::size_t i, Answer& a, int times = 1, int roleOf = -1, RoleTag role = RoleTag::None) {
            const BoardK& b = host[i]; const Kernel::GenCaps caps = Kernel::CapsFor(Kernel::GenShapeOf(b.sn)); const Kernel::DecideCaps dc = Kernel::CapsFor(caps.actions, t.dt); Kernel::GeneratedK g; Kernel::DecisionK d; Kernel::DecideWorkK w; Kernel::FarWorkK<MoveRow> fw;
            const auto carve = [&](Carver& c) { g = Kernel::CarveGenerated(c, caps); d = Kernel::CarveDecision(c, dc); w = Kernel::CarveDecide(c, dc); fw = Kernel::CarveFar<MoveRow>(c, dc.ranked, caps.moveOnly); }; Carver size; carve(size); one.Size(size.used + 64); Carver c; c.base = one.p; c.room = size.used; carve(c);
            a = Answer{}; bool ok = true; KSpan<const CandidateCore> cs;
            for (int k = 0; k < times; ++k) { const double t0 = CpuNs(); ok = GenK::TryGenerate(b.sn, b.gate, t.tu, g); for (int j = 0; j < g.actions.count && 2 * j + 1 < b.cool.count; ++j) { g.actions.items[j].f.hardCooldownLeft = b.cool[2 * j]; g.actions.items[j].f.sinceFired = b.cool[2 * j + 1]; }
                if (roleOf >= 0 && roleOf < g.actions.count) g.actions.items[roleOf].role = role;
                const double t1 = CpuNs(); cs = KSpan<const CandidateCore>(g.actions.items, g.actions.count); ok = ok && Kernel::TryDecide(b.mind, cs, b.prof, t.tv, t.sets, t.dt, b.in, d, w); a.genNs = t1 - t0; a.decNs = CpuNs() - t1; }
            std::size_t nTop = 0; ok = ok && Kernel::TryTopRanked(d, cs, KSpan<const CandidateCore>(g.moveOnly.items, g.moveOnly.count), KSpan<const Sight>(g.moveOnlySight.items, g.moveOnlySight.count), b.mind, b.prof, t.tv, t.sets, t.dt, a.top, 3, nTop, fw); a.nTop = static_cast<int>(nTop); a.whole = ok;
            a.acts.assign(g.actions.items, g.actions.items + g.actions.count); a.post.clear(); for (const CandidateCore& p : g.postures) a.post.push_back(p); a.far.assign(g.moveOnly.items, g.moveOnly.items + g.moveOnly.count);
            a.verdict = d.verdict; for (const Step& s : d.order) a.order.push_back(s.idx); a.ranked.assign(d.ranked.items, d.ranked.items + d.ranked.count); a.generated = d.generated; a.overCap = d.overCap; a.newDecision = d.newDecision; a.rolled = d.rolled; a.bestHeal = d.bestHeal;
            a.posture = Kernel::DecidePostureOf(b.mind, a.post, b.prof, t.tv, t.sets, t.dt, b.in.rapportRank, &a.postureScore); a.spellsHold = g.spellsHold; a.closeRefused = g.closeRefused; a.closeRefusing = g.closeRefusing; a.healRefused = g.healRefused;
            for (const Scored& r : a.ranked) { if (a.ask.size() >= 6) break; const CandidateCore& k = a.acts[r.idx]; if ((k.family != Family::CastOffense && k.family != Family::CastControl) || !k.form || !k.target) continue; const SpellTarget st{ k.form, k.target }; bool have = false; for (const auto& q : a.ask) have |= q == st; if (!have) a.ask.push_back(st); }   // Generate.cpp TopSpellPairs, n = 6
            for (const auto& q : g.capQueued) a.cap.push_back(q); for (const auto& q : g.fireBlocked) a.fire.push_back(q);
        }
    };
}
