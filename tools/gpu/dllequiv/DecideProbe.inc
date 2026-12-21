// tools/gpu/dllequiv/DecideProbe.inc -- GPU slice G6n, included once by fuzz.cpp inside its anonymous namespace.
// DecideCase: a board drawn for the DECISION (up to 150 candidates, lights, heals, wards, a running and a spot action, a mind that fires), through Decide, both
// TopRanked forms, DecidePosture, OnFired / OnPostureFired / EndDecision, RankOf and NextAskList. The host's answers go into the hash (base vs new).
// In a G6n tree (kernel/KDecide.h) CheckDecide runs every board, this file's and main's, through the kernel's entries as well: a list of CandidateCore, a
// DecideTuningView, a DecisionK and work lists carved at CapsFor (never refused, equal to the host's bit for bit, twice into the same objects), then with ONE
// list too small: refused, or whole and still equal. Stderr: view6n, overflow6n, ask6n.
// Two rows a sort of DecideInto ties, on a board of more than 16 ranked rows, have the order std::sort happens to give (kernel/KDecide.h W::Sort says which
// rows): such a board is not compared with the kernel's, and counted (`open`, and `cluster` when only the second sort ties them). It is still in the hash: the
// DLL keeps its own order.
struct DecideCounts {
    long boards = 0, rows = 0, most = 0, act = 0, hold = 0, idle = 0, emptyPool = 0, lights = 0, underHeal = 0, far = 0, asks = 0;
    long viewed = 0, mismatch = 0, refused = 0, open = 0, cluster = 0, tight = 0, tightHit[12] = {}, tightWrong = 0, ask = 0, askRefused = 0, askWrong = 0;
} g_dec;

template <class D>
void RecDecision(const D& d, std::vector<std::uint32_t>& out) {
    const auto F = [&](float v) { std::uint32_t u; std::memcpy(&u, &v, 4); out.push_back(u); };
    const auto V = [&](std::size_t v) { out.push_back(static_cast<std::uint32_t>(v)); };
    V(static_cast<std::size_t>(d.verdict)); V(d.newDecision); V(d.rolled); F(d.roll); V(d.proposedEpoch); V(d.generated); V(d.evaluated); V(d.vetoed); V(d.pruned); V(d.overCap);
    V(d.buffCapped); for (std::size_t i = 0; i < kCons; ++i) V(d.vetoByCons[i]);
    V(d.badFacts); V(static_cast<std::size_t>(d.firstBadFact)); F(d.bestHeal); V(d.rapportRank);
    V(static_cast<std::size_t>(d.ranked.size())); for (const Scored& s : d.ranked) { V(s.idx); F(s.score); F(s.base); F(s.focus); V(s.running); }
    V(static_cast<std::size_t>(d.order.size())); for (const Step& s : d.order) { V(s.idx); V(static_cast<std::size_t>(s.rank)); V(s.epoch); V(s.running); }
}
void RecRows(const RankedAction* a_v, std::size_t a_n, std::vector<std::uint32_t>& out) {
    const auto F = [&](float v) { std::uint32_t u; std::memcpy(&u, &v, 4); out.push_back(u); };
    out.push_back(static_cast<std::uint32_t>(a_n));
    for (std::size_t i = 0; i < a_n; ++i) {
        const RankedAction& r = a_v[i];
        out.push_back(static_cast<std::uint32_t>(r.family)); out.push_back(static_cast<std::uint32_t>(r.scrollOf)); out.push_back(r.form); out.push_back(r.target);
        F(r.score); F(r.reach); out.push_back(r.melee); out.push_back(static_cast<std::uint32_t>(r.sight)); out.push_back(r.moveOnly);
    }
}

#if defined(DLLEQ_DECIDE6N)
struct KBlock {   // one 16-byte aligned block, never zeroed
    std::vector<double> mem;
    MFO::Kern::Carver Of(std::size_t a_bytes) {
        mem.assign(a_bytes / sizeof(double) + 4, -7.5);
        return MFO::Kern::Carver{ reinterpret_cast<unsigned char*>((reinterpret_cast<std::uintptr_t>(mem.data()) + 15) / 16 * 16), a_bytes };
    }
};
// 0 = both sorts had one answer. 1: two rows of one key and one score. 2: two of one key that the cluster sort ties, their scores within tieEps. A light's score
// here is not the one it was sorted by (OrderLights hands the places' scores round), so for lights the distance is not asked, and with no cluster sort (tieEps 0)
// two lights of one key are open whatever they score: the cap may have made them equal (seed 4 found one).
int OpenBoard(const Decision& d, const std::vector<Candidate>& cands, const Tuning& t) {
    int open = 0; const std::size_t n = d.ranked.size();
    if (n <= 16) return 0;
    for (std::size_t i = 0; i < n; ++i) for (std::size_t j = i + 1; j < n; ++j) {
        const Scored &a = d.ranked[i], &b = d.ranked[j]; const Candidate &ca = cands[a.idx], &cb = cands[b.idx];
        if (!(KeyOf(ca) == KeyOf(cb))) continue;
        const bool light = ca.f.lightBuff || cb.f.lightBuff;
        if (a.score == b.score || (light && !(t.tieEps > 0.0f))) return 1;
        if ((light || !(std::fabs(a.score - b.score) > t.tieEps)) && !MFO::Iaus::Kernel::ClusterBefore(ca, a.running, cb, b.running, false, t.concChannelSec)
            && !MFO::Iaus::Kernel::ClusterBefore(cb, b.running, ca, a.running, false, t.concChannelSec)) open = 2;
    }
    return open;
}
void CheckDecide(const Mind& m, const std::vector<Candidate>& cands, const Profile& p, const Tuning& t, const TickIn& in, std::span<const Candidate> a_move,
                 const std::vector<Sight>& a_sight) {
    namespace KN = MFO::Iaus::Kernel;
    const Decision host = Decide(m, cands, p, t, in);
    std::array<RankedAction, 3> top{}, far{};
    const std::size_t nTop = TopRanked(host, cands, top), nFar = TopRanked(host, cands, far, MoveAsk{ a_move, a_sight, m, p, t });
    float ps = -1.0f; const int pi = DecidePosture(m, cands, p, t, in.rapportRank, &ps);
    if (const int open = OpenBoard(host, cands, t); open != 0) { ++g_dec.open; g_dec.cluster += open == 2; return; }
    std::vector<std::uint32_t> want;
    RecDecision(host, want); RecRows(top.data(), nTop, want); RecRows(far.data(), nFar, want); want.push_back(static_cast<std::uint32_t>(pi)); { std::uint32_t u; std::memcpy(&u, &ps, 4); want.push_back(u); }

    const std::vector<CandidateCore> cores(cands.begin(), cands.end()), moves(a_move.begin(), a_move.end());
    const MFO::Kern::KSpan<const CandidateCore> cs(cores.data(), static_cast<int>(cores.size())), ms(moves.data(), static_cast<int>(moves.size()));
    const MFO::Kern::KSpan<const Sight> ss(a_sight.data(), static_cast<int>(a_sight.size()));
    const KN::ScoreProfile pv = detail::ProfileView(p); const KN::ScoreTuning tv = detail::TuneView(t); const KN::DecideTuningView dt = DllEquiv::DecideTuningOf(t);
    static KBlock mem;
    // one run: both entries into d / w / f; false = refused
    const auto run = [&](KN::DecisionK& d, KN::DecideWorkK& w, KN::FarWorkK<RankedAction>& f, std::vector<std::uint32_t>& rec) {
        RankedAction a[3] = {}, b[3] = {}; std::size_t nb = 0; float s = -1.0f;
        if (!KN::TryDecide(m, cs, pv, tv, KN::kSetView, dt, in, d, w)) return false;
        const std::size_t na = KN::TopRankedInto(d, cs, a, 3);
        if (!KN::TryTopRanked(d, cs, ms, ss, m, pv, tv, KN::kSetView, dt, b, 3, nb, f)) return false;
        const int i = KN::DecidePostureOf(m, cs, pv, tv, KN::kSetView, dt, in.rapportRank, &s);
        RecDecision(d, rec); RecRows(a, na, rec); RecRows(b, nb, rec); rec.push_back(static_cast<std::uint32_t>(i)); std::uint32_t u; std::memcpy(&u, &s, 4); rec.push_back(u);
        return true;
    };
    const KN::DecideCaps caps = KN::CapsFor(cs.size(), dt);
    MFO::Kern::Carver need{}; (void)KN::CarveDecision(need, caps); (void)KN::CarveDecide(need, caps); (void)KN::CarveFar<RankedAction>(need, caps.ranked, ms.size());
    const auto carve = [&](KN::DecisionK& d, KN::DecideWorkK& w, KN::FarWorkK<RankedAction>& f) {
        MFO::Kern::Carver c = mem.Of(need.used);
        d = KN::CarveDecision(c, caps); w = KN::CarveDecide(c, caps); f = KN::CarveFar<RankedAction>(c, caps.ranked, ms.size());
        return !c.overflow;
    };
    KN::DecisionK d; KN::DecideWorkK w; KN::FarWorkK<RankedAction> f;
    {
        std::vector<std::uint32_t> one, two; ++g_dec.viewed;
        if (!carve(d, w, f) || !run(d, w, f, one) || !run(d, w, f, two)) ++g_dec.refused;
        else if (one != want || two != want) ++g_dec.mismatch;
    }
    {   // one list cut to a random smaller room. A list that needed more is always refused; a whole answer is the host's
        const bool room = carve(d, w, f); const int which = Ri(12); bool must = false;
        const auto cut = [&](auto& l, std::size_t a_needs) { l.cap = Ri(l.cap + 1); must = a_needs > static_cast<std::size_t>(l.cap); };
        switch (which) {
        case 0: cut(d.ranked, host.ranked.size()); break;
        case 1: cut(d.order, host.order.size()); break;
        case 2: cut(w.lightKey, 0); break;
        case 3: cut(w.lightPos, 0); break;
        case 4: cut(w.lightRows, 0); break;
        case 5: cut(w.lightSlot, 0); break;
        case 6: cut(w.eligible, 0); break;
        case 7: cut(w.scores, 0); break;
        case 8: cut(f.far, 0); break;
        case 9: cut(f.rows, 0); break;
        case 10: cut(f.lights, 0); break;
        default: cut(f.farRows, 0); break;
        }
        std::vector<std::uint32_t> rec; const bool ok = run(d, w, f, rec); ++g_dec.tight;
        if (!ok) ++g_dec.tightHit[which];
        if (!room || (ok && (must || rec != want))) ++g_dec.tightWrong;
    }
}
#endif

void DecideCase(const Tuning& a_base) {
    Tuning t = a_base; const bool twins = Ri(8) == 0;
    for (auto& sh : t.sharp) if (Ri(2) == 0) { sh.k = Ri(8); sh.floor = 0.5f + U01() * 0.5f; sh.tau = Ri(3) == 0 ? 0.0f : U01() * 0.2f; }
    for (std::size_t i = 0; i < kFamilies; ++i) if (Ri(3) == 0) t.actionWeight[i] = Ri(12) == 0 ? 0.0f : U01() * 2.5f;
    if (Ri(2) == 0) t.tieEps = Ri(5) == 0 ? 0.0f : U01() * 0.05f;   // 0: no cluster, the rank order's own key decides
    if (Ri(2) == 0) t.actFloor = U01() * 0.3f;
    if (Ri(2) == 0) t.momentum = 1.0f + U01();
    if (Ri(2) == 0) t.postureMomentum = 1.0f + U01();
    if (Ri(2) == 0) t.preemptMargin = U01() * 0.5f;
    if (Ri(2) == 0) t.maxTries = Ri(30);
    if (Ri(2) == 0) t.concChannelSec = U01() * 15.0f;
    if (Ri(2) == 0) t.moveHealYield = U01() * 1.5f;
    if (Ri(2) == 0) t.spotActionMomentum = 0.5f + U01() * 1.5f;
    if (Ri(6) == 0) t.maxCandidates = Ri(60) - 5;
    Profile p;
    for (auto& v : p.family) if (Ri(3) == 0) v = 0.5f + U01();
    if (Ri(2) == 0) p.weights.push_back({ static_cast<Family>(Ri(static_cast<int>(kFamilies))), static_cast<Cons>(Ri(static_cast<int>(kCons))), U01() * 3.0f });
    const int n = Ri(6) == 0 ? Ri(4) : 1 + Ri(Ri(6) == 0 ? 150 : 50);
    const bool lit = Ri(2) == 0, plain = Ri(3) != 0, wild = Ri(8) == 0;   // lights on the board; facts that mostly pass; a light that may be a heal or a ward (MFO-B993)
    std::vector<Candidate> cands(static_cast<std::size_t>(n));
    int at = 0;
    for (Candidate& c : cands) {
        c.family = static_cast<Family>(Ri(static_cast<int>(kFamilies)));
        const Family so[] = { Family::CastOffense, Family::CastHeal, Family::CastBuff, Family::CastWard };
        c.scrollOf = so[Ri(4)];
        c.school = static_cast<std::int8_t>(Ri(7) - 1);
        c.form = Ri(5) == 0 ? static_cast<std::uint32_t>(Ri(6)) : static_cast<std::uint32_t>(100 + at);
        c.target = static_cast<std::uint32_t>(Ri(5));
        if (!plain) FillFacts(c.f);
        else { c.f.cost = U01() * 80.0f; c.f.magicka = 100.0f; c.f.magickaMax = 200.0f; c.f.selfHp = U01(); c.f.recipientHp = U01(); c.f.foeHpPct = U01(); c.f.dist = U01() * 600.0f; c.f.reach = 1000.0f;
               c.f.effectRate = Ri(2) ? U01() * 20.0f : 0.0f; c.f.concentration = Ri(3) == 0; c.f.currentTarget = Ri(3) == 0; c.f.sight = static_cast<Sight>(Ri(4)); c.f.damageClass = Ri(3) == 0;
               c.f.hardCooldownSec = Ri(3) == 0 ? 5.0f : 0.0f; c.f.hardCooldownLeft = c.f.hardCooldownSec > 0.0f && Ri(2) ? 2.0f : 0.0f; c.f.recipientSelf = Ri(4) == 0; c.f.posture = static_cast<PostureKind>(Ri(4)); }
        if (at > 0 && Ri(4) == 0) c.f = cands[static_cast<std::size_t>(Ri(at))].f;   // equal facts: ties
        const bool buff = c.family == Family::CastBuff || (c.family == Family::Scroll && c.scrollOf == Family::CastBuff);
        if (lit && !wild && Ri(3) == 0) { c.family = Family::CastBuff; c.f.lightBuff = true; }
        else c.f.lightBuff = lit && (wild ? Ri(2) == 0 : buff);
        if (c.f.lightBuff) { c.f.recipientLight = Ri(2) ? U01() * 60.0f : -1.0f; c.f.lightRank = static_cast<float>(Ri(4)); }
        if (Ri(3) == 0) c.f.postureCurrent = true;
        if (at > 0 && twins && Ri(12) == 0) { c = cands[static_cast<std::size_t>(Ri(at))]; c.f.dist += U01() * 6.0f; }   // a twin: one key, all the cluster sort reads, a score a hair away
        ++at;
    }
    if (wild && n > 0) { for (Candidate& c : cands) if (Ri(2) == 0) { c.family = Ri(2) ? Family::CastWard : Family::CastHeal; c.f.lightBuff = true; } }
    Mind m;
    m.epoch = Ri(50) == 0 ? 999999900u + static_cast<std::uint32_t>(Ri(200)) : static_cast<std::uint32_t>(Ri(100));
    TickIn in;
    in.now = U01() * 12.0; in.rapportRank = static_cast<std::uint8_t>(Ri(7)); in.commitWindowSec = U01() * 3.0; in.seed = Next();
    const auto keyOf = [&] { return KeyOf(cands[static_cast<std::size_t>(Ri(n))]); };
    if (n > 0 && Ri(2) == 0) { m.hasRunning = true; m.running = keyOf(); m.firedAt = in.now - U01() * 3.0; }
    if (n > 0 && Ri(2) == 0) { m.hasPosture = true; m.posture = keyOf(); }
    if (n > 0 && Ri(3) == 0) { in.hasSpotAction = true; in.spotAction = keyOf(); }

    const int turns = Ri(5) == 0 ? 4 : 1;   // a fight's few ticks: what fired is remembered
    for (int turn = 0; turn < turns; ++turn) {
        const Decision d = Decide(m, cands, p, t, in);
        std::vector<std::uint32_t> rec; RecDecision(d, rec);
        const std::size_t nm = static_cast<std::size_t>(Ri(n + 1));
        std::vector<Candidate> move(cands.begin(), cands.begin() + static_cast<std::ptrdiff_t>(nm));
        for (Candidate& c : move) if (Ri(3) != 0) { c.family = Family::CastHeal; c.target = static_cast<std::uint32_t>(10 + Ri(6)); c.f.lightBuff = false; }
        std::vector<Sight> sight(static_cast<std::size_t>(Ri(3) == 0 ? Ri(n + 1) : n)); for (Sight& s : sight) s = static_cast<Sight>(Ri(4));
        std::array<RankedAction, 3> top{}, far{};
        const std::size_t nt = TopRanked(d, cands, top), nf = TopRanked(d, cands, far, MoveAsk{ move, sight, m, p, t });
        RecRows(top.data(), nt, rec); RecRows(far.data(), nf, rec);
        const std::span<const Candidate> some(cands.data(), static_cast<std::size_t>(Ri(n + 1)));   // rows past the list are skipped
        const std::size_t ns = TopRanked(d, some, top); RecRows(top.data(), ns, rec);
        HV(rec.size()); for (const std::uint32_t u : rec) HV(u);
        float ps = -1.0f; const int pi = DecidePosture(m, cands, p, t, in.rapportRank, &ps); HV(pi); HF(ps);
        ++g_dec.boards; g_dec.rows += static_cast<long>(d.ranked.size()); g_dec.most = std::max(g_dec.most, static_cast<long>(d.ranked.size()));
        g_dec.act += d.verdict == Verdict::Act; g_dec.hold += d.verdict == Verdict::Hold; g_dec.idle += d.verdict == Verdict::Idle; g_dec.emptyPool += d.verdict == Verdict::Idle && !d.ranked.empty();
        bool light = false, heal = false; for (const Scored& s : d.ranked) { const Candidate& c = cands[s.idx]; light |= c.f.lightBuff; heal |= detail::IsHeal(c) || c.family == Family::CastWard; }
        g_dec.lights += light; g_dec.underHeal += light && heal; for (std::size_t i = 0; i < nf; ++i) if (far[i].moveOnly) { ++g_dec.far; break; }
#if defined(DLLEQ_DECIDE6N)
        std::uint64_t own = g_s; CheckDecide(m, cands, p, t, in, move, sight); g_s = own;   // its draws are not the base tree's
#endif
        if (!d.order.empty()) { const Step& s = d.order[static_cast<std::size_t>(Ri(static_cast<int>(d.order.size())))]; if (Ri(4) != 0) OnFired(m, cands[s.idx], s, in.now); }
        if (pi >= 0 && Ri(2) == 0) OnPostureFired(m, cands[static_cast<std::size_t>(pi)]);
        if (Ri(8) == 0) EndDecision(m);
        HV(m.hasRunning); HV(m.running.family); HV(m.running.posture); HV(m.running.form); HV(m.running.target); HV(m.epoch); HV(m.firedAt); HV(m.decidedAt); HV(m.recent); HV(m.recentN); HV(m.recentHead);
        HV(m.hasPosture); HV(m.posture.family); HV(m.posture.posture); HV(m.posture.form); HV(m.posture.target); HV(RankOf(m.epoch));
        in.now += U01() * 1.0;
    }
    {   // the ask list: refusals of many ages, repeats, stamps in the future, a NaN one, equal stamps
        const auto pair = [] { return SpellTarget{ static_cast<std::uint32_t>(1 + Ri(6)), static_cast<std::uint32_t>(1 + Ri(4)) }; };
        std::vector<AskedPair> prev(static_cast<std::size_t>(Ri(30))); std::vector<SpellTarget> ask(static_cast<std::size_t>(Ri(9)));
        for (AskedPair& a : prev) { a.pair = pair(); a.refused = Ri(4) != 0; a.lastNo = Ri(20) == 0 ? std::numeric_limits<double>::quiet_NaN() : Ri(20) == 0 ? std::numeric_limits<double>::infinity() : 0.5 * Ri(28); }
        for (SpellTarget& a : ask) a = pair();
        const double keep = Ri(4) == 0 ? 0.0 : U01() * 8.0; const std::size_t cap = Ri(3) == 0 ? 24 : static_cast<std::size_t>(Ri(12));
        const std::vector<AskedPair> out = NextAskList(prev, ask, 12.0, keep, cap);
        HV(out.size()); for (const AskedPair& a : out) { HV(a.pair.spell); HV(a.pair.target); HV(a.refused); HV(a.lastNo); }
        ++g_dec.asks;
#if defined(DLLEQ_DECIDE6N)
        const std::uint64_t own = g_s;
        const MFO::Kern::KSpan<const AskedPair> ps(prev.data(), static_cast<int>(prev.size())); const MFO::Kern::KSpan<const SpellTarget> as(ask.data(), static_cast<int>(ask.size()));
        const auto same = [&](const MFO::Kern::SpanVec<AskedPair>& l) { if (l.size() != out.size()) return false; for (std::size_t i = 0; i < out.size(); ++i) if (!(l[i] == out[i])) return false; return true; };
        const int roomOut = static_cast<int>(std::min(cap, prev.size() + ask.size())), roomKept = static_cast<int>(prev.size());
        std::vector<AskedPair> a(static_cast<std::size_t>(roomOut) + 1), b(static_cast<std::size_t>(roomKept) + 1);
        MFO::Kern::SpanVec<AskedPair> lo(a.data(), roomOut), lk(b.data(), roomKept);
        ++g_dec.ask; if (!MFO::Iaus::Kernel::TryNextAskList(ps, as, 12.0, keep, cap, lo, lk) || !same(lo)) ++g_dec.askWrong;
        lo.cap = Ri(roomOut + 1); lk.cap = Ri(roomKept + 1); const bool ok = MFO::Iaus::Kernel::TryNextAskList(ps, as, 12.0, keep, cap, lo, lk);
        if (!ok) ++g_dec.askRefused; if (ok ? !same(lo) : false) ++g_dec.askWrong; if (ok && out.size() > static_cast<std::size_t>(lo.cap)) ++g_dec.askWrong;
        g_s = own;
#endif
    }
}
