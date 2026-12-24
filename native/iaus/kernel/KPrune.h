#pragma once
// native/iaus/kernel/KPrune.h -- the P3 foe cut and the guarded ratios in the KERNEL SUBSET (GPU slice G4, Docs/research/2026-12/gpu-sim-plan.md 4
// and 8: "Prune::TopFoes").
// MOVED, NOT REWRITTEN from iaus/Prune.h (same operations, same order; the namespace stays Iaus::Prune, so every caller is unchanged):
// SafeRatio, Finite, FoeIn, FoeRelevance, kTopFoes, and the cut itself as TopFoesInto (a caller span instead of a returned vector). The only
// spelling changes: std::isfinite -> K::IsFinite (the same answer on every float, G3), std::clamp -> ClampStd (its own expression: hipcc
// refuses libstdc++'s std::clamp on the device, its assert is host-only), and the stable sort + resize -> an insertion into the caller's span
// that keeps the same order (see TopFoesInto). Prune::TopFoes (iaus/Prune.h) is the host signature over it.
// G4c2: FamilyOf, Affordable, kHealFull and Hurt moved here too (section at the end; Generate's P1 / P2, kernel/KGenerate.h).
// TO CHANGE who is relevant: FoeRelevance (the one reader; Generate's P3 cut and the harness call it through TopFoes).
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KTypes.h"   // Family (FamilyOf, G4c2)

#include <cstddef>
#include <cstdint>

namespace MFO::Iaus::Prune {

    // ── MOVED VERBATIM from iaus/Prune.h (GPU slice G4b: SpellEntry's view, kernel/KSnap.h, carries both) ──
    // Which family a spell is a candidate for. Unknown = the record does not say who the spell is for (marth:
    // IAUS understands spells LIVE from their records, no Synthesis data): no candidate, logged once per spell.
    enum class Nature : std::uint8_t { Unknown = 0, Offense, Control, Heal, Buff, Summon, Ward };
    // Unweighted (batch I item 6, marth 11-12 on Q91: "MFO should hide spells we can't weight if we don't know what they do"):
    // the nature is stated but NO effect of the spell is one IAUS can value. APPENDED; the value is only logged, never saved.
    enum class Drop : std::uint8_t { Keep = 0, NotCastable, Unanimated, Placement, UnknownNature, Unweighted, SelfBlast };   // SelfBlast: a self hazard (IsSelfHazardBlock), and in the LAB every self blast (IsSelfBlastPlacement)

    // a / b when both are finite and b > 0, else a_fallback. Every pct fact goes through this: an unloaded
    // actor reads a 0 maximum, and a NaN / inf fact vetoes the whole candidate (FactsFinite).
    [[nodiscard]] MFO_HD inline float SafeRatio(float a_num, float a_den, float a_fallback) {
        if (!K::IsFinite(a_num) || !K::IsFinite(a_den) || !(a_den > 0.0f)) return a_fallback;
        const float r = a_num / a_den;
        return K::IsFinite(r) ? r : a_fallback;
    }
    // A float fact that must be finite: a_fallback (the Facts default) when it is not.
    [[nodiscard]] MFO_HD inline float Finite(float a_v, float a_fallback) { return K::IsFinite(a_v) ? a_v : a_fallback; }

    // std::clamp(v, lo, hi) for lo <= hi: (v < lo) ? lo : (hi < v) ? hi : v, libstdc++'s expression (MSVC's tests hi first; for lo <= hi and a
    // non-NaN v, the only inputs here, both return the same float, -0.0 included).
    [[nodiscard]] MFO_HD inline float ClampStd(float a_v, float a_lo, float a_hi) { return (a_v < a_lo) ? a_lo : (a_hi < a_v) ? a_hi : a_v; }

    // ── P3: the top foes by a cheap relevance score ──────────────────────────────────────────────────────
    struct FoeIn {
        std::uint32_t id = 0;
        float dist = 0.0f;
        float hpPct = 1.0f;
        bool  onMe = false;
        bool  onCompanion = false;       // its target is a companion, the player one of them (Kernel::FoeOnCompanion)
        bool  current = false;        // Targeting::Current (or the engine's current combat target)
        bool  companionTarget = false;   // some companion fights it (Kernel::IsCompanionTarget)
        bool  onDyingPlayer = false;     // its target is the player and he has under kDyingSec to live (his death ends the game)
    };
    // Higher is more relevant. Distance is the base (0..1 over 4096 units, near = high); who the foe is on, the
    // follower's own target and a companion's target each add more than the whole distance span, so an engaged
    // foe always outranks a merely near one; a nearly dead foe gets a small finish bonus. A companion's duel (the foe
    // on a companion, that companion fighting it) counts ONCE, with the larger of the two, never the sum. A foe on the dying
    // player adds more than a duel or the follower's own attacker: only his current target can still rank above it.
    [[nodiscard]] MFO_HD inline float FoeRelevance(const FoeIn& a_f) {
        const float d = ClampStd(Finite(a_f.dist, 4096.0f), 0.0f, 4096.0f);
        float s = 1.0f - d / 4096.0f;
        if (a_f.current) s += 3.0f;
        if (a_f.companionTarget) s += 2.0f;
        if (a_f.onMe) s += 2.0f;
        if (a_f.onCompanion && !a_f.companionTarget) s += 1.5f;
        if (a_f.onDyingPlayer) s += 4.0f;
        s += 0.5f * (1.0f - ClampStd(Finite(a_f.hpPct, 1.0f), 0.0f, 1.0f));
        return s;
    }
    inline constexpr std::size_t kTopFoes = 5;
    // Indices into a_foes of the a_out.size() most relevant, most relevant first, into a_out; returns how many (min(a_foes.size(),
    // a_out.size())). Ties go to the lower FormID, so the order never depends on the combat group's iteration order; a full tie (the same
    // relevance and FormID) keeps the earlier index, as the old std::stable_sort did. Each foe, in index order, is inserted after every kept
    // row it does not beat (the rows it beats are a suffix of the sorted list), and the row pushed past a_out.size() is dropped: the first
    // a_out.size() rows of the stable sort, exactly.
    MFO_HD inline int TopFoesInto(Kern::KSpan<const FoeIn> a_foes, Kern::KSpan<int> a_out) {
        const auto before = [&](int a, int b) {
            const float ra = FoeRelevance(a_foes[a]);
            const float rb = FoeRelevance(a_foes[b]);
            if (ra != rb) return ra > rb;
            return a_foes[a].id < a_foes[b].id;
        };
        const int cap = a_out.size();
        int n = 0;
        for (int i = 0; i < a_foes.size(); ++i) {
            int at = n;
            while (at > 0 && before(i, a_out[at - 1])) --at;
            if (at >= cap) continue;
            for (int j = (n < cap ? n : cap - 1); j > at; --j) a_out[j] = a_out[j - 1];
            a_out[at] = i;
            if (n < cap) ++n;
        }
        // A foe on the follower himself keeps a place: a companion's duel counts what his own attacker counts, so distance alone would crowd
        // that foe out with five duels around him. The best one takes the row of the least relevant duel that is not his own target.
        // WHILE A FOE IS ON THE DYING PLAYER three places are owed instead, in this order: the most relevant foe on the dying player (never
        // given away), the follower's current target, the most relevant foe on the follower. Each one missing takes the row of the least
        // relevant foe that holds none of those places (with more foes on the dying player than places, one of the others on him); the rest
        // of the places go by relevance.
        bool dying = false;
        for (int i = 0; i < a_foes.size(); ++i) dying = dying || a_foes[i].onDyingPlayer;
        bool mine = false;
        for (int j = 0; j < n; ++j) mine = mine || a_foes[a_out[j]].onMe;
        if (dying && n == cap) {
            const auto held = [&](int j) {
                const FoeIn& f = a_foes[a_out[j]];
                bool killer = f.onDyingPlayer, onMine = f.onMe;
                for (int k = 0; k < j; ++k) {
                    killer = killer && !a_foes[a_out[k]].onDyingPlayer;
                    onMine = onMine && !a_foes[a_out[k]].onMe;
                }
                return killer || f.current || onMine;
            };
            const auto owe = [&](bool FoeIn::* a_is, bool a_holds) {   // a_holds: the places above it stay held
                for (int j = 0; j < n; ++j)
                    if (a_foes[a_out[j]].*a_is) return;
                int best = -1;
                for (int i = 0; i < a_foes.size(); ++i)
                    if (a_foes[i].*a_is && (best < 0 || before(i, best))) best = i;
                if (best < 0) return;
                int gone = n - 1;
                while (a_holds && gone >= 0 && held(gone)) --gone;
                if (gone < 0) return;
                for (int k = gone; k + 1 < n; ++k) a_out[k] = a_out[k + 1];
                int at = n - 1;
                for (; at > 0 && before(best, a_out[at - 1]); --at) a_out[at] = a_out[at - 1];
                a_out[at] = best;
            };
            owe(&FoeIn::onDyingPlayer, false);
            owe(&FoeIn::current, true);
            owe(&FoeIn::onMe, true);
        } else if (!mine && n == cap) {
            int best = -1;
            for (int i = 0; i < a_foes.size(); ++i)
                if (a_foes[i].onMe && (best < 0 || before(i, best))) best = i;
            for (int j = best < 0 ? -1 : n - 1; j >= 0; --j) {
                if (!a_foes[a_out[j]].companionTarget || a_foes[a_out[j]].current) continue;
                for (int k = j; k + 1 < n; ++k) a_out[k] = a_out[k + 1];
                a_out[n - 1] = best;
                break;
            }
        }
        return n;
    }


    // ── G4c2: the generator's own P1 / P2 readers, MOVED from iaus/Prune.h (only Generate calls them; FamilyOf, Affordable, kHealFull, Hurt) ──
    // The only spelling changes: MFO_HD; std::isfinite -> K::IsFinite (the same answer on every float, G3).
    [[nodiscard]] MFO_HD inline Family FamilyOf(Nature a_n) {
        switch (a_n) {
        case Nature::Offense: return Family::CastOffense;
        case Nature::Control: return Family::CastControl;
        case Nature::Heal:    return Family::CastHeal;
        case Nature::Buff:    return Family::CastBuff;
        case Nature::Summon:  return Family::CastSummon;
        case Nature::Ward:    return Family::CastWard;
        case Nature::Unknown: break;
        }
        return Family::kCount;   // no family: never a candidate
    }

    // ── P2: resource ─────────────────────────────────────────────────────────────────────────────────────
    // "cost > current magicka drops every pair of that spell". A free spell (cost <= 0) always passes. A
    // non-finite cost or pool drops it (a broken read is not an affordable spell).
    [[nodiscard]] MFO_HD inline bool Affordable(float a_cost, float a_magicka) {
        if (!K::IsFinite(a_cost) || !K::IsFinite(a_magicka)) return false;
        return !(a_cost > 0.0f) || a_cost <= a_magicka;
    }

    // ── Heal / buff recipients ───────────────────────────────────────────────────────────────────────────
    // "hurt targets only": below Vocab::kHealFull (0.9995), the same mark the heal road stops at.
    inline constexpr float kHealFull = 0.9995f;
    [[nodiscard]] MFO_HD inline bool Hurt(float a_hpPct) { return K::IsFinite(a_hpPct) && a_hpPct < kHealFull; }

}
