#pragma once
// tools/gpu/w0/P1.h -- question P1: a decision (Generate + score + pick) as a megakernel and as items. The bodies, one text for the card and the host.
// Built against the slice G6n tree (KGenerate.h, KDecide.h) with patch_gen.py's two substituted texts in front of it.
#include "gpu/w0/BoardFile.h"
#include "iaus/kernel/KGenerate.h"
#include "iaus/kernel/KDecide.h"
#include "iaus/kernel/KTuning.h"
#include <new>

namespace P1 {
    using namespace MFO::Iaus;
    using MFO::Kern::KSpan; using MFO::Kern::SpanVec; using MFO::Kern::Carver;
    using W0::BoardK; using Kernel::ItemK; using Kernel::GeneratedK;
    using Ctx = GenK::Ctx<Kernel::SnapView, Kernel::TuningView, GeneratedK>;

    struct CoolRow { Key key; float hard = 0, since = 0; };                                  // the cooldowns that stand (the sim keeps a hash map; a board has a few)
    struct Ans { std::uint32_t verdict = 0, ranked = 0; std::int32_t pick = -1; float score = 0; std::uint32_t form = 0, target = 0; std::uint8_t family = 0, bad = 0; std::uint16_t cands = 0; };
    struct Row { detail::ScoreOut o; };
    inline constexpr int kKinds = 5, kYard = 5, kFam = static_cast<int>(kFamilies) + 1;
    struct Tab {                                                                             // the uploaded tables of the whole job
        const BoardK* boards = nullptr; const CoolRow* cool = nullptr; const std::uint32_t* coolAt = nullptr;
        Kernel::TuningView tu; Kernel::DecideTuningView dt; Kernel::ScoreTuning tv; Kernel::SetTable sets;
    };
    struct Job {                                                                             // one batch of lanes
        const Tab* tab = nullptr; const std::uint32_t* boardOf = nullptr;                    // lane -> board
        const Kernel::GenCaps* caps = nullptr; const std::uint32_t* slot0 = nullptr;                                                // lane -> its first candidate slot (slot0[lanes] = all)
        unsigned char* scratch = nullptr; const std::uint64_t* scratchAt = nullptr;          // lane -> its scratch block
        CandidateCore* cands = nullptr; ItemK* items = nullptr; Row* rows = nullptr; std::uint16_t* nOf = nullptr; Ctx** ctx = nullptr;
        std::uint32_t *kindQ = nullptr, *kindN = nullptr;                                    // items by kind: kindQ[kind * slots + i] = item slot
        std::uint32_t *yardQ = nullptr, *yardN = nullptr; ItemK* yards = nullptr; std::uint32_t *famQ = nullptr, *famN = nullptr;                                      // candidates by family
        std::uint32_t* laneOfSlot = nullptr; std::uint32_t slots = 0;
        Ans* ans = nullptr;
    };
    // The lane's lists beside the candidates, and the stash of its Ctx. The same shape for both forms.
    struct LaneMem { GeneratedK g; Kernel::DecisionK d; Kernel::DecideWorkK w; void* keep = nullptr; };
    MFO_HD inline LaneMem CarveLane(Carver& c, const Kernel::GenCaps& caps, const Kernel::DecideCaps& dc) {
        LaneMem m; Kernel::GenCaps noAct = caps; noAct.actions = 0; m.g = Kernel::CarveGenerated(c, noAct); m.d = Kernel::CarveDecision(c, dc); m.w = Kernel::CarveDecide(c, dc);
        m.keep = c.Take<Ctx>(1).items; return m;
    }
    MFO_HD inline void Cooldown(const Tab& t, std::uint32_t b, CandidateCore& c) {           // Policy.h FillCooldowns over the standing rows
        const Key k = Kernel::KeyOf(c); c.f.hardCooldownLeft = 0.0f; c.f.sinceFired = kInf;
        for (std::uint32_t i = t.coolAt[b]; i < t.coolAt[b + 1]; ++i) if (t.cool[i].key == k) { c.f.hardCooldownLeft = t.cool[i].hard; c.f.sinceFired = t.cool[i].since; return; }
    }
    template <class L> MFO_HD inline void Tell(const Kernel::DecisionK& d, const L& cands, int n, Ans& a) {
        a.verdict = static_cast<std::uint32_t>(d.verdict); a.ranked = static_cast<std::uint32_t>(d.ranked.count); a.cands = static_cast<std::uint16_t>(n); a.pick = -1; a.score = 0;
        if (d.order.count) { const int i = d.order.items[0].idx; const CandidateCore& c = cands[static_cast<std::size_t>(i)]; a.pick = i; a.form = c.form; a.target = c.target; a.family = static_cast<std::uint8_t>(c.family);
            for (const Scored& s : d.ranked) if (s.idx == i) { a.score = s.score; break; } }
    }
    MFO_HD inline Carver CarverOf(const Job& j, std::uint32_t lane) { Carver c; c.base = j.scratch + j.scratchAt[lane]; c.room = j.scratchAt[lane + 1] - j.scratchAt[lane]; return c; }
    MFO_HD inline LaneMem MemOf(const Job& j, std::uint32_t lane) {
        Carver c = CarverOf(j, lane); const Kernel::GenCaps& caps = j.caps[lane];
        LaneMem m = CarveLane(c, caps, Kernel::CapsFor(caps.actions, j.tab->dt)); m.g.actions = SpanVec<CandidateCore>(j.cands + j.slot0[lane], static_cast<int>(j.slot0[lane + 1] - j.slot0[lane])); return m;
    }

    // ── the megakernel: one board a lane ──
    MFO_HD inline void MegaGen(const Job& j, std::uint32_t lane, LaneMem& m, Ans& a) {
        const Tab& t = *j.tab; const std::uint32_t bi = j.boardOf[lane]; const BoardK& b = t.boards[bi]; a = Ans{};
        if (!GenK::TryGenerate(b.sn, b.gate, t.tu, m.g)) a.bad = 1;
        for (CandidateCore& c : m.g.actions) Cooldown(t, bi, c);
        j.nOf[lane] = static_cast<std::uint16_t>(m.g.actions.count);
    }
    MFO_HD inline void MegaDecide(const Job& j, std::uint32_t lane, LaneMem& m, Ans& a) {
        const Tab& t = *j.tab; const BoardK& b = t.boards[j.boardOf[lane]]; const KSpan<const CandidateCore> cs(m.g.actions.items, j.nOf[lane]);
        if (!Kernel::TryDecide(b.mind, cs, b.prof, t.tv, t.sets, t.dt, b.in, m.d, m.w)) a.bad |= 2;
        Tell(m.d, cs, cs.count, a);
    }
    MFO_HD inline void Mega(const Job& j, std::uint32_t lane) { LaneMem m = MemOf(j, lane); MegaGen(j, lane, m, j.ans[lane]); MegaDecide(j, lane, m, j.ans[lane]); }

    // ── the stages ── `add` = an atomic add that answers the old value
    template <class Add> MFO_HD inline void ToFam(const Job& j, std::uint32_t slot, Family f, Add&& add) {
        const int k = static_cast<int>(f); if (f == Family::Posture || Kernel::DependsOnHeal(f)) return;   // the pick scores the heal-dependent two
        j.famQ[static_cast<std::size_t>(k) * j.slots + add(&j.famN[k], 1u)] = slot;
    }
    // 1. the board's part: everything but the casts, and one item a (spell, target) pair
    template <class Add> MFO_HD inline void Prep(const Job& j, std::uint32_t lane, bool yards, Add&& add) {
        const Tab& t = *j.tab; const std::uint32_t bi = j.boardOf[lane], s0 = j.slot0[lane]; const BoardK& b = t.boards[bi]; LaneMem m = MemOf(j, lane); Ans& a = j.ans[lane]; a = Ans{};
        m.g.part = 1; m.g.keep = m.keep; m.g.items = j.items + 2 * std::size_t{ s0 }; m.g.yards = yards; j.ctx[lane] = nullptr;   // the items grow from the front of the lane's own item slots
        if (!GenK::TryGenerate(b.sn, b.gate, t.tu, m.g)) a.bad = 1;
        const std::uint32_t direct = static_cast<std::uint32_t>(m.g.actions.count); std::uint32_t n = direct;
        for (std::uint32_t i = 0; i < direct; ++i) { CandidateCore& c = m.g.actions.items[i]; Cooldown(t, bi, c); j.laneOfSlot[s0 + i] = lane; ToFam(j, s0 + i, c.family, add); }
        for (int i = 0; i < m.g.nItems; ++i) { ItemK& it = m.g.items[i]; it.lane = lane; const std::uint32_t at = 2 * s0 + static_cast<std::uint32_t>(i);   // a lane has twice its candidate slots of items: the yardstick's and the pairs'
            if (it.kind == kYard) { j.yardQ[add(j.yardN, 1u)] = at; continue; }
            it.slot = s0 + n++; j.laneOfSlot[it.slot] = lane; j.kindQ[static_cast<std::size_t>(it.kind) * j.slots + add(&j.kindN[it.kind], 1u)] = at; }
        j.nOf[lane] = static_cast<std::uint16_t>(n); if (!m.g.selfUnreadable) j.ctx[lane] = static_cast<Ctx*>(m.keep);
    }
    MFO_HD inline Ctx Again(const Ctx& from, const BoardK& b, const Tab& t, GeneratedK& g) {   // the board's Ctx with this lane's own output
        Ctx x{ b.sn, b.gate, t.tu, g };
        x.selfHp = from.selfHp; x.selfSp = from.selfSp; x.selfMp = from.selfMp; x.foeCount = from.foeCount; x.partyCount = from.partyCount; x.top = from.top; x.pressure = from.pressure; x.castsWanted = from.castsWanted;
        x.selfIncoming = from.selfIncoming; x.closeRefusing = from.closeRefusing; x.casterLine = from.casterLine; x.selfTtl = from.selfTtl; x.playerTtl = from.playerTtl; x.unseen = from.unseen; x.hold = from.hold; x.strikeReady = from.strikeReady;
        x.holdQuiet = from.holdQuiet; x.guard = from.guard; x.fleeRun = from.fleeRun; x.savedFoes = from.savedFoes; x.savedParty = from.savedParty; x.savedCaster = from.savedCaster;
        for (std::size_t i = 0; i < Prune::kTopFoes; ++i) { x.savedOn[i] = from.savedOn[i]; x.savedRaw[i] = from.savedRaw[i]; }
        g.emergency = from.out.emergency;   // Common reads it off the output
        return x;
    }
    // 1b. one (offense spell, foe) of the yardstick. `top` = an atomic maximum
    template <class Top> MFO_HD inline void Yard(const Job& j, const ItemK& it, Top&& top) {
        const Tab& t = *j.tab; const BoardK& b = t.boards[j.boardOf[it.lane]]; GeneratedK g; g.part = 3; g.item = &it; Ctx& to = *j.ctx[it.lane]; Ctx x = Again(to, b, t, g); x.savedOn[it.to] = 0.0f; x.savedRaw[it.to] = 0.0f;
        GenK::Casts(x, x.savedFoes); if (x.savedOn[it.to] > 0.0f) top(&to.savedOn[it.to], x.savedOn[it.to]); if (x.savedRaw[it.to] > 0.0f) top(&to.savedRaw[it.to], x.savedRaw[it.to]);
    }
    // 2. one item: one candidate
    MFO_HD inline bool Gen(const Job& j, const ItemK& it) {
        const Tab& t = *j.tab; const std::uint32_t bi = j.boardOf[it.lane]; const BoardK& b = t.boards[bi]; CandidateCore& c = j.cands[it.slot];
        GeneratedK g; g.part = 2; g.item = &it; g.actions = SpanVec<CandidateCore>(&c, 1);   // the logs and the far heals have no room here: a lane's private lists cost more than its work
       
        Ctx x = Again(*j.ctx[it.lane], b, t, g);
        GenK::Casts(x, x.savedFoes);
        if (g.actions.count) { Cooldown(t, bi, c); return true; }
        c.family = Family::Posture; c.f.lightBuff = false; return false;   // no candidate: the pick passes a posture row over
    }
    // 3. one candidate: its score, no momentum and no best heal
    MFO_HD inline void ScoreOne(const Job& j, std::uint32_t slot) {
        const Tab& t = *j.tab; const BoardK& b = t.boards[j.boardOf[j.laneOfSlot[slot]]]; const CandidateCore& c = j.cands[slot];
        j.rows[slot].o = Kernel::Score(c, Kernel::RecentOf(b.mind), b.prof, t.tv, Kernel::SetOf(t.sets, c.family, c.scrollOf), b.in.rapportRank, 0.0f, 1.0f, 0.0f, nullptr);
    }
    // 4. the pick: DecideInto over rows already scored
    struct PreRows { const Row* r; float cut = 0.0f; MFO_HD const detail::ScoreOut& operator[](std::size_t i) const { return r[i].o; } };
    struct PreList { const CandidateCore* items; int count; PreRows pre; MFO_HD std::size_t size() const { return static_cast<std::size_t>(count); } MFO_HD const CandidateCore& operator[](std::size_t i) const { return items[i]; } };
    MFO_HD inline void Pick(const Job& j, std::uint32_t lane, bool topk) {
        const Tab& t = *j.tab; const BoardK& b = t.boards[j.boardOf[lane]]; LaneMem m = MemOf(j, lane); Ans& a = j.ans[lane]; const Row* rows = j.rows + j.slot0[lane];
        // the K-th best row first, so the text below ranks and sorts only the rows that can still matter (its own P5 rule, with every score known)
        float cut = 0.0f; if (topk) { Kernel::TopK top; const Sharpness& sh = t.dt.sharp[Kernel::RankRow(b.in.rapportRank)]; top.cap = K::Min(std::size_t{ 16 }, static_cast<std::size_t>((std::max)((std::max)(1, sh.k), t.dt.maxTries)));
            for (int i = 0; i < K::Min(static_cast<int>(j.nOf[lane]), t.dt.maxCandidates); ++i) { const CandidateCore& c = m.g.actions.items[i]; if (c.family == Family::Posture || c.f.lightBuff || Kernel::DependsOnHeal(c.family) || rows[i].o.vetoed) continue; if (rows[i].o.score >= t.dt.actFloor) top.Add(rows[i].o.score); }
            cut = (std::max)(t.dt.actFloor, top.Kth() - t.dt.tieEps); }
        const PreList cs{ m.g.actions.items, j.nOf[lane], { rows, cut } };
        if (!Kernel::TryDecide(b.mind, cs, b.prof, t.tv, t.sets, t.dt, b.in, m.d, m.w)) a.bad |= 2;
        Tell(m.d, cs, cs.count, a);
    }

    // ── the device half ──
    struct Times { std::uint32_t items = 0, yards = 0, scored = 0; double ms = 0, stage[8] = {}, longest = 0; int launches = 0; };
    enum Form { kMegaForm = 0, kStages = 1, kFused = 2, kYards = 3, kYardsTop = 4 };
    int  DevInit(const void* arena, std::size_t arenaBytes, const BoardK* boards, std::size_t n, const CoolRow* cool, std::size_t nCool, const std::uint32_t* coolAt, const Tab& hostTab, const Tuning& T, unsigned char** devArena);
    void* DevAlloc(std::size_t bytes); void DevFree(void* p); int DevPut(void* to, const void* from, std::size_t n); int DevGet(void* to, const void* from, std::size_t n);
    int  DevRun(Job j, std::uint32_t lanes, Form form, Times& t);
}
