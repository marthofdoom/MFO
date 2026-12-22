#pragma once
// tools/gpu/w1/Boards.h -- loads the recorded decision boards (tools/gpu/w0/BoardFile.h) for the W1 benches: a copy at host addresses, the cooldown rows, and the
// host's own answer with every candidate and its score (the reference every dense form is compared with). HOST ONLY.
#include "gpu/w0/P1.h"
#include "iaus/Iaus_internal.h"
#include "gpu/dllequiv/ViewOf.h"
#include <cstdio>
#include <ctime>
#include <memory>
namespace W1 {
    using namespace P1;
    inline double CpuNs() { timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return 1e9 * static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_nsec); }
    struct Block { std::vector<unsigned char> raw; unsigned char* p = nullptr; void Size(std::size_t n) { raw.assign(n + 64, 0); p = raw.data() + (64 - reinterpret_cast<std::uintptr_t>(raw.data()) % 64); } };
    struct Boards {
        W0::FileHead h; std::vector<BoardK> rec, host; Block file, arena; Tuning T; Tab t; std::vector<CoolRow> cool; std::vector<std::uint32_t> coolAt{ 0 }; std::vector<Kernel::GenCaps> caps; std::size_t most = 0, mostC = 0;
        bool Load(const char* path, std::size_t max = ~std::size_t{ 0 }) {
            std::FILE* f = std::fopen(path, "rb"); if (!f) return false; bool ok = std::fread(&h, sizeof h, 1, f) == 1 && h.boardSize == sizeof(BoardK) && h.tuningSize == sizeof(Tuning);
            if (ok) { std::vector<unsigned char> tb(sizeof(Tuning)); rec.resize(h.boards); file.Size(h.arena); arena.Size(h.arena); ok = std::fread(tb.data(), 1, tb.size(), f) == tb.size() && std::fread(rec.data(), sizeof(BoardK), rec.size(), f) == rec.size() && std::fread(file.p, 1, h.arena, f) == h.arena; std::memcpy(static_cast<void*>(&T), tb.data(), sizeof T); }
            std::fclose(f); if (!ok) return false; std::memcpy(arena.p, file.p, h.arena); if (rec.size() > max) rec.resize(max); host = rec; for (BoardK& b : host) W0::Relocate(b, arena.p, arena.p);
            t.tu = DllEquiv::ViewStore::Of(T); t.dt = DllEquiv::DecideTuningOf(T); t.tv = detail::TuneView(T); t.sets = Kernel::kSetView; t.boards = host.data();
            caps.resize(rec.size()); for (std::size_t i = 0; i < rec.size(); ++i) { caps[i] = Kernel::CapsFor(Kernel::GenShapeOf(host[i].sn)); Carver c; CarveLane(c, caps[i], Kernel::CapsFor(caps[i].actions, t.dt)); most = std::max<std::size_t>(most, (c.used + 63) / 64 * 64 + 64); mostC = std::max<std::size_t>(mostC, static_cast<std::size_t>(caps[i].actions)); }
            std::vector<CandidateCore> acts(mostC + 1); Block one; one.Size(most);
            for (std::size_t i = 0; i < rec.size(); ++i) { LaneMem m = Lane(i, one, acts); if (GenK::TryGenerate(host[i].sn, host[i].gate, t.tu, m.g)) for (int k = 0; k < m.g.actions.count; ++k) { const float hard = host[i].cool[2 * k], since = host[i].cool[2 * k + 1]; if (hard != 0.0f || since != kInf) cool.push_back({ Kernel::KeyOf(acts[static_cast<std::size_t>(k)]), hard, since }); } coolAt.push_back(static_cast<std::uint32_t>(cool.size())); }
            t.cool = cool.data(); t.coolAt = coolAt.data(); return true;
        }
        LaneMem Lane(std::size_t i, Block& one, std::vector<CandidateCore>& acts) const { Carver c; c.base = one.p; c.room = most; LaneMem m = CarveLane(c, caps[i], Kernel::CapsFor(caps[i].actions, t.dt)); m.g.actions = SpanVec<CandidateCore>(acts.data(), caps[i].actions); return m; }
        // the sim's own text on board i: every candidate (cooldowns filled) and its score as Decide takes it, without momentum and without the best heal
        int Full(std::size_t i, Block& one, std::vector<CandidateCore>& acts, std::vector<detail::ScoreOut>& sc, Ans& a) const {
            LaneMem m = Lane(i, one, acts); a = Ans{}; if (!GenK::TryGenerate(host[i].sn, host[i].gate, t.tu, m.g)) a.bad = 1; const int n = m.g.actions.count; for (int k = 0; k < n; ++k) Cooldown(t, static_cast<std::uint32_t>(i), acts[static_cast<std::size_t>(k)]);
            sc.resize(static_cast<std::size_t>(n)); const BoardK& b = host[i]; for (int k = 0; k < n; ++k) { const CandidateCore& c = acts[static_cast<std::size_t>(k)]; sc[static_cast<std::size_t>(k)] = Kernel::Score(c, Kernel::RecentOf(b.mind), b.prof, t.tv, Kernel::SetOf(t.sets, c.family, c.scrollOf), b.in.rapportRank, 0.0f, 1.0f, 0.0f, nullptr); }
            const KSpan<const CandidateCore> cs(acts.data(), n); if (!Kernel::TryDecide(b.mind, cs, b.prof, t.tv, t.sets, t.dt, b.in, m.d, m.w)) a.bad |= 2; Tell(m.d, cs, n, a); return n;
        }
    };
}
