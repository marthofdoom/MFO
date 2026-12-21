#pragma once
// native/iaus/kernel/KReachBook.h -- THE LEARNED MELEE REACH IN THE KERNEL SUBSET (GPU slice G6n, Docs/research/2026-12/gpu-g6-plan.md 7; MFO-B1022).
// MOVED, NOT REWRITTEN: Reach::Learner and its numbers from iaus/Reach.h (what the estimator does and why: there), and the bodies of ReachBook::Book's Observe,
// Ensure, BlowEdge and ComboEdge from iaus/ReachBook.h (what is keyed and who reads it: there). One text for the DLL, the CPU sim and the GPU sim.
// THE SPELLING CHANGES: std::isfinite -> K::IsFinite, std::fabs -> K::Abs, std::min -> K::Min, std::clamp -> Prune::ClampStd.
//
// TWO BOOKS over the one text: the host's ReachBook::Book (std::unordered_map, unbounded, as it was) and BookK here (two Kern::KMap over caller storage).
// BookK is FLAT: a weapon row, and a (weapon, steps) row for each sequence, instead of a map inside each weapon's row. So no row holds a pointer, and a copied
// block needs only its two lists' pointers set again (the slot's Recarve). KMap moves its rows on an insert: a WeaponRef lives inside one call, no row is added
// to `weapons` while it lives, and it finds a sequence's row anew each time.
//
// ORDER. ComboEdgeOf is the one loop over a map: the host's order is the library's, BookK's is the key order. It takes a max, and every value is finite and above 0
// (a start is; Solve clamps to kFloor..kCap of it), so no order can show. KEEP IT A MAX: anything else in that loop (a sum, a last one, a first one)
// differs between the DLL and the kernel. The ruling of 2026-12-21 lets this one loop stand on that; the fuzz shuffles the insertions (LearnProbe.inc).
//
// BOUNDS (CapsFor): the rows for the weapons the caller names (one a (follower, weapon) pair it will ever ask about) and kMaxSteps sequences for each, the most
// SeqKey can name. A caller whose chains have fewer lengths may ask for less: a book that is too small REFUSES (sticky flag), TryObserve / TryEnsure answer
// false from then on, and the caller refuses the whole result (gpu-sim-plan.md trap 4).
// THREADING: none. A book belongs to its caller.
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KList.h"
#include "iaus/kernel/KPrune.h"   // Prune::ClampStd
#include "iaus/kernel/KReach.h"   // Reach::kGate

#include <algorithm>   // std::max: constexpr, so host and device
#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace MFO::Iaus::Reach {

    inline constexpr std::size_t kWindow = 12;        // outcomes kept: about 15 s of melee at the measured 1.2 s hit cadence
    inline constexpr float kMissWeight = 1.5f;        // a miss inside the reach against a hit beyond it
    inline constexpr float kFloor = 0.5f;             // of the start value
    inline constexpr float kCap = 2.0f;               // of the start value
    // kGate (the gate's reach as a share of the learned value, see Gate()): kernel/KReach.h
    inline constexpr float kStep = 0.10f;             // the most one outcome moves the value, as a share of it
    inline constexpr float kUnderMiss = 0.95f;        // with no supporting hit: this far under the shortest miss

    struct Learner {
        float start = 0.0f;                           // the value it began with (0 = never set: Value() answers 0, "unknown")
        float r = 0.0f;                               // the learned reach
        std::array<float, kWindow> dist{};
        std::array<bool, kWindow>  hit{};
        std::uint8_t n = 0, head = 0;
        std::uint32_t hits = 0, misses = 0;           // lifetime counts (log / board)

        MFO_HD void Reset(float a_start) { *this = Learner{}; if (K::IsFinite(a_start) && a_start > 0.0f) { start = a_start; r = a_start; } }
        [[nodiscard]] MFO_HD bool  Known() const { return start > 0.0f; }
        [[nodiscard]] MFO_HD float Value() const { return r; }
        // What the swing gate reads as its reach. The range curve (Cons::RangeMelee) is flat to 1.0 x its reach and vetoes
        // above 1.15 x, so the gate's reach is the learned value x kGate: he still tries a little past what he knows
        // (1.15 x kGate = 1.05, which is how the value can grow from his own swings), not 15 percent past it.
        [[nodiscard]] MFO_HD float Gate() const { return r * kGate; }

        // One committed swing: its distance at the swing's start and whether it hit. A non-finite or negative distance
        // is ignored (a reader bug must not move the value).
        MFO_HD void Observe(float a_dist, bool a_hit) {
            if (!Known() || !K::IsFinite(a_dist) || a_dist < 0.0f) return;
            dist[head] = a_dist; hit[head] = a_hit; head = static_cast<std::uint8_t>((head + 1) % kWindow); if (n < kWindow) ++n;
            ++(a_hit ? hits : misses);
            r = Solve();
        }

    private:
        // The lowest-cost split over the window plus the present value as one hit. Candidate splits: just above each
        // hit (the reach is that hit), and "under every hit". O(kWindow^2), 12 x 13 comparisons.
        [[nodiscard]] MFO_HD float Solve() const {
            const float lo = start * kFloor, hi = start * kCap;
            auto cost = [&](float a_split) {   // misses at or inside the split, hits beyond it
                float c = r > a_split ? 1.0f : 0.0f;
                for (std::uint8_t i = 0; i < n; ++i) {
                    if (hit[i]) { if (dist[i] > a_split) c += 1.0f; }
                    else if (dist[i] <= a_split) c += kMissWeight;
                }
                return c;
            };
            // Candidates: the present value, every hit in the window, and "under every hit" = just under the shortest miss.
            // A tie goes to the candidate nearest the present value (stability: equal evidence does not move him).
            float best = r, bestCost = cost(r);
            auto consider = [&](float a_split) {
                const float c = cost(a_split);
                if (c < bestCost || (c == bestCost && K::Abs(a_split - r) < K::Abs(best - r))) { best = a_split; bestCost = c; }
            };
            bool  anyMiss = false;
            float shortestMiss = 0.0f;
            for (std::uint8_t i = 0; i < n; ++i) {
                if (hit[i]) consider(dist[i]);
                else { shortestMiss = anyMiss ? K::Min(shortestMiss, dist[i]) : dist[i]; anyMiss = true; }
            }
            if (anyMiss && shortestMiss * kUnderMiss < r) consider(shortestMiss * kUnderMiss);   // only ever a way DOWN: a miss never raises the value
            // One outcome moves the value by at most kStep of itself: a window that happens to hold three unlucky misses
            // has to keep saying so for several swings before he believes it.
            best = Prune::ClampStd(best, r * (1.0f - kStep), r * (1.0f + kStep));
            return Prune::ClampStd(best, lo, hi);
        }
    };

}

namespace MFO::Iaus::ReachBook {

    inline constexpr std::uint8_t kMaxSteps = 15;   // a chain longer than this counts as this many
    inline constexpr std::size_t kBookBound = 512;  // weapons; a bound, never reached by a real party: the next outcome starts the book over

    [[nodiscard]] MFO_HD inline std::uint8_t SeqKey(unsigned a_steps) { return static_cast<std::uint8_t>(K::Min(a_steps, static_cast<unsigned>(kMaxSteps))); }
    [[nodiscard]] MFO_HD inline std::uint64_t BookKey(std::uint32_t a_follower, std::uint32_t a_weapon) { return (static_cast<std::uint64_t>(a_follower) << 32) | a_weapon; }

    // ── the bodies ──
    MFO_HD inline void SeedWeapon(Reach::Learner& a_w, float a_seedEdge) { if (!a_w.Known()) a_w.Reset(a_seedEdge); }

    // B: Size(), Clear(), Entry(follower, weapon, seed) -> something with `weapon` (a Learner) and `seq` (find / end / try_emplace by SeqKey).
    template <class B>
    MFO_HD inline void ObserveInto(B& a_book, std::uint32_t a_follower, std::uint32_t a_weapon, float a_seedEdge, unsigned a_steps, float a_edgeDist, bool a_hit) {
        if (a_book.Size() > kBookBound) a_book.Clear();   // a bound, never reached by a real party
        auto&& w = a_book.Entry(a_follower, a_weapon, a_seedEdge);
        if (a_steps > 0) {
            const std::uint8_t k = SeqKey(a_steps);
            auto it = w.seq.find(k);
            if (it == w.seq.end()) {   // the per-weapon value is the seed
                Reach::Learner s; s.Reset(w.weapon.Known() ? w.weapon.Value() : a_seedEdge);
                it = w.seq.try_emplace(k, s).first;
            }
            it->second.Observe(a_edgeDist, a_hit);
        }
        if (a_steps <= 1) w.weapon.Observe(a_edgeDist, a_hit);   // a single swing: the closest thing to "one blow, no lunge"
    }
    // Use::Blow: the plain per-weapon edge value. 0 = nothing learned.
    [[nodiscard]] MFO_HD inline float BlowEdgeOf(const Reach::Learner& a_w) { return a_w.Known() ? a_w.Value() : 0.0f; }
    // Use::Combo: the max over the weapon's sequences and the weapon itself. 0 = nothing learned. ORDER: see the head.
    template <class S>
    [[nodiscard]] MFO_HD inline float ComboEdgeOf(const Reach::Learner& a_w, const S& a_seq) {
        if (!a_w.Known()) return 0.0f;
        float r = a_w.Value();
        for (const auto& [k, l] : a_seq) if (l.Known()) r = (std::max)(r, l.Value());
        return r;
    }

    // ── the kernel's book ──
    using SeqId = Kern::KPair<std::uint64_t, std::uint8_t>;   // (BookKey, SeqKey)
    // One weapon's sequences: the rows of BookK::seqs that carry its key, with the map spelling the bodies use.
    template <class M>
    struct SeqsOf {
        M* map;
        std::uint64_t key;
        MFO_HD auto begin() const { return map->begin() + map->At(SeqId{ key, 0 }); }
        MFO_HD auto end() const { return map->begin() + map->At(SeqId{ key, 0xFF }); }   // a SeqKey is at most kMaxSteps
        MFO_HD auto find(std::uint8_t a_k) const { const auto it = map->find(SeqId{ key, a_k }); return it == map->end() ? end() : it; }
        MFO_HD auto try_emplace(std::uint8_t a_k, const Reach::Learner& a_l) const { return map->try_emplace(SeqId{ key, a_k }, a_l); }
    };
    struct BookK {
        using Weapons = Kern::KMap<std::uint64_t, Reach::Learner>;
        using Seqs = Kern::KMap<SeqId, Reach::Learner>;
        struct WeaponRef { Reach::Learner& weapon; SeqsOf<Seqs> seq; };
        Weapons weapons;
        Seqs seqs;
        [[nodiscard]] MFO_HD std::size_t Size() const { return weapons.size(); }
        MFO_HD void Clear() { weapons.clear(); seqs.clear(); }   // the flags stay
        [[nodiscard]] MFO_HD bool Overflowed() const { return weapons.Overflowed() || seqs.Overflowed(); }
        MFO_HD WeaponRef Entry(std::uint32_t a_follower, std::uint32_t a_weapon, float a_seedEdge) {
            const std::uint64_t key = BookKey(a_follower, a_weapon);
            Reach::Learner& w = weapons[key];
            SeedWeapon(w, a_seedEdge);
            return WeaponRef{ w, SeqsOf<Seqs>{ &seqs, key } };
        }
    };
    static_assert(std::is_trivially_copyable_v<BookK> && std::is_trivially_copyable_v<Reach::Learner>, "the kernel's book is trivially copyable (POD rule)");

    struct BookCaps { int weapons = 0, seqs = 0; };
    [[nodiscard]] MFO_HD inline BookCaps CapsFor(int a_weapons) { return BookCaps{ a_weapons, a_weapons * static_cast<int>(kMaxSteps) }; }
    // The lists cut from one block (a Carver with no block: only the size it needs).
    [[nodiscard]] MFO_HD inline BookK CarveBook(Kern::Carver& a_c, const BookCaps& a_caps) {
        BookK b;
        b.weapons = Kern::TakeMap<std::uint64_t, Reach::Learner>(a_c, a_caps.weapons);
        b.seqs = Kern::TakeMap<SeqId, Reach::Learner>(a_c, a_caps.seqs);
        return b;
    }

    // The kernel's entries. False = the book is or was too small: it is not whole and must not be used.
    [[nodiscard]] MFO_HD inline bool TryObserve(BookK& a_book, std::uint32_t a_follower, std::uint32_t a_weapon, float a_seedEdge, unsigned a_steps, float a_edgeDist, bool a_hit) {
        ObserveInto(a_book, a_follower, a_weapon, a_seedEdge, a_steps, a_edgeDist, a_hit);
        return !a_book.Overflowed();
    }
    [[nodiscard]] MFO_HD inline bool TryEnsure(BookK& a_book, std::uint32_t a_follower, std::uint32_t a_weapon, float a_seedEdge) {
        (void)a_book.Entry(a_follower, a_weapon, a_seedEdge);
        return !a_book.Overflowed();
    }
    [[nodiscard]] MFO_HD inline float BlowEdge(const BookK& a_book, std::uint32_t a_follower, std::uint32_t a_weapon) {
        const auto it = a_book.weapons.find(BookKey(a_follower, a_weapon));
        return it == a_book.weapons.end() ? 0.0f : BlowEdgeOf(it->second);
    }
    [[nodiscard]] MFO_HD inline float ComboEdge(const BookK& a_book, std::uint32_t a_follower, std::uint32_t a_weapon) {
        const auto it = a_book.weapons.find(BookKey(a_follower, a_weapon));
        return it == a_book.weapons.end() ? 0.0f : ComboEdgeOf(it->second, SeqsOf<const BookK::Seqs>{ &a_book.seqs, it->first });
    }

}
