// tools/gpu/dllequiv/LearnProbe.inc -- GPU slice G6n, included once by fuzz.cpp inside its anonymous namespace.
// LearnCase: a fight's outcomes into ReachBook::Book (several followers and weapons, chains of 0 to 20 swings, distances and seeds that are none), every answer
// and every learner's state in the hash (base vs new); now and then enough weapons to start the book over (kBookBound).
// In a tree with kernel/KReachBook.h the same outcomes go into BookK as well: equal bit for bit at CapsFor's capacities, half way through carried on in a COPY
// of its block (the bytes, then the two lists' pointers: the rollout slot's Recarve), and with one list too small: refused, or whole and still equal.
// SHUFFLE (the ruling's condition for ComboEdgeOf's loop over an unordered map): one weapon's sequences put in in other orders, straight into the maps and as
// outcomes through Observe, give the same ComboEdge bits in both books. `moved` counts the maps whose own iteration order really was another one.
// Stderr: view6l, overflow6l, shuffle6l.
struct LearnCounts {
    long cases = 0, outcomes = 0, seqs = 0, most = 0, restarts = 0, combo = 0;
    long viewed = 0, mismatch = 0, refused = 0, copies = 0, tight = 0, tightHit[2] = {}, tightWrong = 0, shuffles = 0, moved = 0, shuffleWrong = 0;
} g_learn;

struct Outcome { std::uint32_t follower, weapon; float seed; unsigned steps; float dist; bool hit, ensure; };
void RecLearner(const Reach::Learner& l, std::vector<std::uint32_t>& out) {
    const auto F = [&](float v) { std::uint32_t u; std::memcpy(&u, &v, 4); out.push_back(u); };
    F(l.start); F(l.r); F(l.Gate()); for (const float d : l.dist) F(d); for (const bool h : l.hit) out.push_back(h);
    out.push_back(l.n); out.push_back(l.head); out.push_back(l.hits); out.push_back(l.misses);
}
std::uint32_t BitsOf(float v) { std::uint32_t u; std::memcpy(&u, &v, 4); return u; }

#if defined(DLLEQ_LEARN6N)
using LearnBlock = KBlock;
// All of one weapon of a kernel book, as RecBook records the host's.
void RecBookK(const ReachBook::BookK& b, std::uint32_t f, std::uint32_t w, std::vector<std::uint32_t>& out) {
    out.push_back(BitsOf(ReachBook::BlowEdge(b, f, w))); out.push_back(BitsOf(ReachBook::ComboEdge(b, f, w)));
    const auto it = b.weapons.find(ReachBook::BookKey(f, w)); out.push_back(it != b.weapons.end());
    if (it == b.weapons.end()) return;
    RecLearner(it->second, out);
    for (unsigned k = 0; k <= ReachBook::kMaxSteps; ++k) {
        const auto s = b.seqs.find(ReachBook::SeqId{ it->first, static_cast<std::uint8_t>(k) });
        out.push_back(s != b.seqs.end()); if (s != b.seqs.end()) RecLearner(s->second, out);
    }
}
bool FeedK(ReachBook::BookK& b, const Outcome& o) {
    return o.ensure ? ReachBook::TryEnsure(b, o.follower, o.weapon, o.seed) : ReachBook::TryObserve(b, o.follower, o.weapon, o.seed, o.steps, o.dist, o.hit);
}
void CheckLearn(const std::vector<Outcome>& a_in, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& a_keys, const std::vector<std::uint32_t>& a_want,
                std::size_t a_weapons, std::size_t a_seqs, bool a_restarted) {
    static LearnBlock mem, other;
    const ReachBook::BookCaps caps = ReachBook::CapsFor(static_cast<int>(a_keys.size()));
    MFO::Kern::Carver need{}; (void)ReachBook::CarveBook(need, caps);
    const auto rec = [&](const ReachBook::BookK& b) { std::vector<std::uint32_t> r{ static_cast<std::uint32_t>(b.Size()) }; for (const auto& [f, w] : a_keys) RecBookK(b, f, w, r); return r; };
    {   // half the outcomes, a copy of the block, the rest into the copy
        MFO::Kern::Carver c = mem.Of(need.used), d = other.Of(need.used); const unsigned char* const from = c.base; unsigned char* const to = d.base;
        ReachBook::BookK b = ReachBook::CarveBook(c, caps); bool ok = !c.overflow; ++g_learn.viewed;
        for (std::size_t i = 0; i < a_in.size(); ++i) {
            if (i == a_in.size() / 2) {
                ReachBook::BookK e = b; const ReachBook::BookK at = ReachBook::CarveBook(d, caps); std::memcpy(to, from, need.used);
                e.weapons.rows.items = at.weapons.rows.items; e.seqs.rows.items = at.seqs.rows.items;
                std::memset(const_cast<unsigned char*>(from), 0xA5, need.used); b = e; ++g_learn.copies;
            }
            ok &= FeedK(b, a_in[i]);
        }
        if (!ok) ++g_learn.refused; else if (rec(b) != a_want) ++g_learn.mismatch;
    }
    if (a_restarted) return;   // the counts below are the final book's, a restarted one held more
    {   // one list too small
        MFO::Kern::Carver c = mem.Of(need.used); ReachBook::BookK b = ReachBook::CarveBook(c, caps); const int which = Ri(2);
        int& cap = which == 0 ? b.weapons.rows.cap : b.seqs.rows.cap; const std::size_t needs = which == 0 ? a_weapons : a_seqs;
        cap = Ri(static_cast<int>(needs) + 2); const bool must = needs > static_cast<std::size_t>(cap);
        bool ok = true; for (const Outcome& o : a_in) ok = FeedK(b, o);   // the flag is sticky: the last answer says it
        ++g_learn.tight; if (!ok) ++g_learn.tightHit[which];
        if (ok == must || (ok && rec(b) != a_want)) ++g_learn.tightWrong;
    }
}
template <class T> void Shuffle(std::vector<T>& v) { for (std::size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[static_cast<std::size_t>(Ri(static_cast<int>(i)))]); }
void CheckShuffle(const ReachBook::WeaponReach& a_w) {
    std::vector<std::pair<std::uint8_t, Reach::Learner>> rows(a_w.seq.begin(), a_w.seq.end());
    if (rows.size() < 2) return;
    const std::uint32_t want = BitsOf(ReachBook::ComboEdgeOf(a_w.weapon, a_w.seq));
    std::vector<std::uint8_t> was; for (const auto& [k, l] : a_w.seq) was.push_back(k);
    static LearnBlock mem;
    for (int t = 0; t < 4; ++t) {
        Shuffle(rows); ++g_learn.shuffles;
        std::unordered_map<std::uint8_t, Reach::Learner> m; if (Ri(2) == 0) m.reserve(static_cast<std::size_t>(Ri(200)));
        for (const auto& [k, l] : rows) m.emplace(k, l);
        std::vector<std::uint8_t> now; for (const auto& [k, l] : m) now.push_back(k);
        g_learn.moved += now != was;
        if (BitsOf(ReachBook::ComboEdgeOf(a_w.weapon, m)) != want) ++g_learn.shuffleWrong;
        const ReachBook::BookCaps caps = ReachBook::CapsFor(1); MFO::Kern::Carver need{}; (void)ReachBook::CarveBook(need, caps); MFO::Kern::Carver c = mem.Of(need.used);
        ReachBook::BookK b = ReachBook::CarveBook(c, caps); b.weapons[7u] = a_w.weapon; for (const auto& [k, l] : rows) b.seqs[ReachBook::SeqId{ 7u, k }] = l;
        if (b.Overflowed() || BitsOf(ReachBook::ComboEdge(b, 0u, 7u)) != want) ++g_learn.shuffleWrong;
    }
    // the same outcomes, each sequence's in its own order, the sequences in another: the single swings first, they move the weapon and so the seeds
    std::vector<std::vector<Outcome>> by; const float seed = 60.0f + U01() * 200.0f;
    const int n = 2 + Ri(5); for (int i = 0; i < n; ++i) { by.emplace_back(); const int m = 1 + Ri(9); for (int j = 0; j < m; ++j) by.back().push_back({ 1u, 2u, seed, static_cast<unsigned>(2 + i * 2), U01() * 2.0f * seed, Ri(2) == 0, false }); }
    std::vector<Outcome> first(static_cast<std::size_t>(Ri(6)), Outcome{ 1u, 2u, seed, 1u, U01() * 1.5f * seed, Ri(2) == 0, false });
    std::uint32_t bits[2] = {};
    for (std::uint32_t& b : bits) {
        ReachBook::Book h; for (const Outcome& o : first) h.Observe(o.follower, o.weapon, o.seed, o.steps, o.dist, o.hit);
        for (const auto& s : by) for (const Outcome& o : s) h.Observe(o.follower, o.weapon, o.seed, o.steps, o.dist, o.hit);
        b = BitsOf(h.ComboEdge(1u, 2u)); Shuffle(by);
    }
    ++g_learn.shuffles; if (bits[0] != bits[1]) ++g_learn.shuffleWrong;
}
#endif

void LearnCase() {
    const bool big = Ri(1500) == 0;   // past kBookBound: the book starts over
    const int n = big ? 560 + Ri(60) : 1 + Ri(120), nk = 1 + Ri(5);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> keys; std::vector<float> seeds;
    const auto seedOf = [] { switch (Ri(40)) { case 0: return 0.0f; case 1: return -50.0f; case 2: return std::numeric_limits<float>::quiet_NaN(); case 3: return std::numeric_limits<float>::infinity(); default: return 1.0f + U01() * 300.0f; } };
    for (int i = 0; i < (big ? n : nk); ++i) { keys.emplace_back(static_cast<std::uint32_t>(0x14 + Ri(3)), static_cast<std::uint32_t>(big ? 1000 + i : 0x10000 + Ri(4))); seeds.push_back(seedOf()); }
    std::vector<Outcome> in; const int chain = 1 + Ri(20);
    for (int i = 0; i < n; ++i) {
        const std::size_t k = static_cast<std::size_t>(big ? (i < 530 ? i : i - 530) : Ri(nk));   // big: the first weapons come back after the restart, with nothing left of them
        const float seed = Ri(30) == 0 ? seedOf() : seeds[k], about = seed > 0.0f && seed < 1000.0f ? seed : 100.0f;
        const float dist = Ri(40) == 0 ? -1.0f : Ri(40) == 0 ? std::numeric_limits<float>::quiet_NaN() : Ri(12) == 0 ? 0.25f * about * static_cast<float>(Ri(9)) : about * U01() * 2.2f;
        in.push_back({ keys[k].first, keys[k].second, seed, static_cast<unsigned>(Ri(chain + 1)), dist, Ri(2) == 0, Ri(25) == 0 });
    }
    keys.resize(std::min(keys.size(), static_cast<std::size_t>(big ? 530 : nk))); std::sort(keys.begin(), keys.end()); keys.erase(std::unique(keys.begin(), keys.end()), keys.end()); keys.emplace_back(0x99u, 0x99u);   // the last one was never seen
    ReachBook::Book b; std::vector<std::uint32_t> rec; std::size_t was = 0; bool restarted = false;
    for (const Outcome& o : in) {
        if (o.ensure) b.Ensure(o.follower, o.weapon, o.seed); else b.Observe(o.follower, o.weapon, o.seed, o.steps, o.dist, o.hit);
        restarted |= b.Size() < was; was = b.Size();
        HF(b.BlowEdge(o.follower, o.weapon)); HF(b.ComboEdge(o.follower, o.weapon));
    }
    rec.push_back(static_cast<std::uint32_t>(b.Size())); std::size_t nSeqs = 0;
    for (const auto& [f, w] : keys) {
        const ReachBook::WeaponReach* r = b.Find(f, w); rec.push_back(BitsOf(b.BlowEdge(f, w))); rec.push_back(BitsOf(b.ComboEdge(f, w))); rec.push_back(r != nullptr);
        if (!r) continue;
        g_learn.combo += b.ComboEdge(f, w) > b.BlowEdge(f, w); nSeqs += r->seq.size(); g_learn.most = std::max(g_learn.most, static_cast<long>(r->seq.size()));
        RecLearner(r->weapon, rec);
        for (unsigned k = 0; k <= ReachBook::kMaxSteps; ++k) { const auto s = r->seq.find(static_cast<std::uint8_t>(k)); rec.push_back(s != r->seq.end()); if (s != r->seq.end()) RecLearner(s->second, rec); }
    }
    for (const std::uint32_t u : rec) HV(u);
    ++g_learn.cases; g_learn.outcomes += n; g_learn.seqs += static_cast<long>(nSeqs); g_learn.restarts += restarted;
#if defined(DLLEQ_LEARN6N)
    const std::uint64_t own = g_s;   // these draws are not the base tree's
    CheckLearn(in, keys, rec, b.Size(), nSeqs, restarted);
    for (const auto& [f, w] : keys) if (const ReachBook::WeaponReach* r = b.Find(f, w)) { CheckShuffle(*r); break; }
    g_s = own;
#endif
}
