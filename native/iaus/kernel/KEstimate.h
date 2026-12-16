#pragma once
// native/iaus/kernel/KEstimate.h -- WHAT A FIGHT IS WORTH IN NUMBERS, in the KERNEL SUBSET (GPU slice G4b, Docs/research/2026-12/gpu-sim-plan.md 4
// and 8; marth 2026-12-16, option A: one text, templated over the snapshot type).
// MOVED, NOT REWRITTEN from iaus/Estimate.h (whose header still documents the inputs and what "unknown" means). The namespace stays
// Iaus::Estimate and every name is kept, so every caller is unchanged; iaus/Estimate.h includes this file and keeps the host-only overload of
// BurstReads over a std::vector. What reads a Combatant / SpellEntry / Snapshot is a TEMPLATE over that type, constrained by its contract
// (kernel/KSnap.h): the DLL, the harness and the CPU sim instantiate it with their real structs (no copy: the very text that ran before), a GPU
// build with the views (CombatantView, SpellEntryView, SnapView). The only spelling changes: std::isfinite -> K::IsFinite (the same answer on every
// float, G3), std::sqrt -> K::Sqrt (std::sqrt itself under MFO_K_STD: the DLL, and the sim until G7), std::clamp -> Prune::ClampStd (G4a: the
// same float for lo <= hi; hipcc refuses libstdc++'s std::clamp on the device), a foe loop's `const Combatant&` -> `const auto&`, and
// BurstReads' samples a KSpan (BurstReadsSpan).
// TO CHANGE an estimate: here (the one text). TO READ another member of an actor or a spell: kernel/KSnap.h's contract first (the template does
// not compile against the view without it).
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KPrune.h"   // Prune::ClampStd
#include "iaus/kernel/KSnap.h"

#include <algorithm>   // std::max: constexpr, so host and device
#include <limits>

namespace MFO::Iaus::Estimate {

    inline constexpr float kUnknown = std::numeric_limits<float>::infinity();

    [[nodiscard]] MFO_HD inline float Pos(float a_v) { return (K::IsFinite(a_v) && a_v > 0.0f) ? a_v : 0.0f; }

    // Health per second a_from deals to a_to with its weapon (0 = not measured).
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float Dps(const C& a_from, const C& a_to) {
        const float hit = Pos(a_from.hit), rate = Pos(a_from.hitsPerSec);
        if (!(hit > 0.0f) || !(rate > 0.0f)) return 0.0f;
        const float armor = a_from.hitIsMagic ? 0.0f : Prune::ClampStd(K::IsFinite(a_to.armor) ? a_to.armor : 0.0f, 0.0f, 1.0f);
        return hit * rate * (1.0f - armor);
    }

    // A foe that has to close to hurt (no bow, no spell in hand) counts as hitting a_who only inside this distance of
    // him: two swing reaches, about one second of closing. A brute that targets him from 15 m away is a THREAT (ThreatOn),
    // not damage coming in.
    [[nodiscard]] MFO_HD inline float StrikeDistance(float a_meleeReach) {
        return 2.0f * (std::max)(150.0f, K::IsFinite(a_meleeReach) ? a_meleeReach : 200.0f);
    }
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline float StrikeDistance(const S& a_s) { return StrikeDistance(a_s.meleeReach); }
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool MustClose(const C& a_f) { return !a_f.rangedWeapon && !a_f.caster && !a_f.hitIsMagic; }
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float Apart(const C& a_a, const C& a_b) {
        const float dx = a_a.x - a_b.x, dy = a_a.y - a_b.y, dz = a_a.z - a_b.z;
        const float d = K::Sqrt(dx * dx + dy * dy + dz * dz);
        return K::IsFinite(d) ? d : 1.0e9f;
    }

    // Health per second a_who would be losing with every foe that targets him ON him (whatever the distance).
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float ThreatOn(const S& a_s, const C& a_who) {
        float sum = 0.0f;
        for (const auto& f : a_s.foes)
            if (f.targetId != 0 && f.targetId == a_who.id && !f.paralysed && !f.fleeing) sum += Dps(f, a_who);
        return sum;
    }

    // Health per second a_who is losing NOW: the foes that target him and can reach him, and never less than what was
    // observed.
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float IncomingOn(const S& a_s, const C& a_who) {
        float sum = 0.0f;
        const float strike = StrikeDistance(a_s);
        for (const auto& f : a_s.foes) {
            if (f.targetId == 0 || f.targetId != a_who.id || f.paralysed || f.fleeing) continue;
            if (MustClose(f) && Apart(f, a_who) > strike) continue;
            sum += Dps(f, a_who);
        }
        // 11-17g (field heal-timing): GROSS, not net. A stream of heals cancels lossPerSec (a drop of 30 after a heal of 30 reads 0), so the time-to-live of
        // a recipient that was still being hit read "unknown" or far too long. grossPerSec is what the hits did before the heals.
        return (std::max)(sum, (std::max)(Pos(a_who.lossPerSec), Pos(a_who.grossPerSec)));
    }

    // 11-17g, review F2: one sampled lap's GROSS damage and the window reads over those laps. PURE, so the harness runs the very code the game does (Fills.cpp calls these).
    //   a_lost       the net health drop since the previous sample (heals already subtracted)
    //   a_events     hit events the sink recorded on him since then;  a_floor the least they did (their attackers' own estimates, summed)
    // A lap with hit events did at least what the attackers' estimates say (a heal landing in the same lap cannot cancel it below that); a lap with none (a
    // poison tick, or an event that landed in the neighbouring lap: the sink runs off the worker) is its net drop.
    [[nodiscard]] MFO_HD inline float LapGross(float a_lost, unsigned a_events, float a_floor) {
        const float lost = Pos(a_lost);
        return a_events > 0 ? (std::max)(lost, Pos(a_floor)) : lost;
    }
    struct BurstSample { double t = 0.0; float gross = 0.0f; };   // one lap's gross damage
    // grossPerSec = the gross of the samples inside a_grossWinSec / that window; maxHit = the LARGEST BURST inside a_maxWinSec: the biggest SUM of samples that
    // start within a_burstWinSec of each other (a sample is one sampling interval, 100-133 ms, so a volley spread over 0.2-0.4 s lands in 2-3 of them and one
    // sample would read half of it). Two bursts further apart than the burst window read as the LARGER, never their sum. The event count is never used (Jesper:
    // 166 health in 5 events, a per-event split read 33).
    // GPU G4b: the samples are a KSpan here (BurstReadsSpan); iaus/Estimate.h keeps BurstReads over a std::vector (Fills.cpp, the sim, the harness) and forwards.
    MFO_HD inline void BurstReadsSpan(Kern::KSpan<const BurstSample> a_s, double a_now, double a_grossWinSec, double a_maxWinSec, double a_burstWinSec,
                                      float& a_gross, float& a_maxHit) {
        float sum = 0.0f, mx = 0.0f;
        for (const BurstSample& s : a_s) {
            if (a_now - s.t <= a_grossWinSec) sum += s.gross;
            if (a_now - s.t > a_maxWinSec) continue;
            float burst = 0.0f;
            for (const BurstSample& o : a_s)
                if (o.t >= s.t && o.t - s.t < a_burstWinSec + 1.0e-9 && a_now - o.t <= a_maxWinSec) burst += o.gross;
            mx = (std::max)(mx, (std::max)(burst, s.gross));
        }
        a_gross = a_grossWinSec > 0.0 ? sum / static_cast<float>(a_grossWinSec) : 0.0f;
        a_maxHit = mx;
    }

    // 11-17g (field Jesper: 172 -> 5.6 health in 0.13 s, the per-hit estimate 6x under): how many of the largest recent BURST (one lap's gross damage) the recipient has health
    // for. 1 = the next such hit downs him. kUnknown when no hit has been seen (the time-to-live is then the only fact). ONE reader: the dying boost and
    // the heal urgency (Catalogue.cpp) both read it through Facts::recipientHitsToDown.
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float HitsToDown(float a_health, const C& a_who) {
        const float h = Pos(a_health), m = Pos(a_who.maxHit);
        if (!(m > 0.0f)) return kUnknown;
        return h / m;
    }

    // Seconds until a_health is gone at a_incoming per second. kUnknown when nothing is coming in.
    [[nodiscard]] MFO_HD inline float Ttl(float a_health, float a_incoming) {
        const float h = Pos(a_health), in = Pos(a_incoming);
        if (!(in > 0.0f)) return kUnknown;
        return h / in;
    }

    // THE LINE OF FIRE (field 11-17b, Jesper: claims for Frostbite / Creeping Cold / Hailstone held 3-8.5 s and never fired because Harbinger's ch.25 cast guard
    // refused them with a party member in the way, and the IAUS could not see it). ONE reader of the rule the guard enforces, so the pick and the refusal agree:
    //   * the CORRIDOR: a party member within kFireLinePad of the segment caster -> target, where he projects BETWEEN the two ends (one behind the caster
    //     or past the target is not in the line of fire) -- the rule of Sightline::TeammateInFireLine / CasterConsent::WouldHitTeammate;
    //   * the BLAST: a spell with an area also catches a party member within area + kFireBodyPad of the TARGET.
    // The two RE-side readers (Sightline.cpp, CasterConsent.cpp: segment math private to each) keep their copies; the constants below are the same numbers.
    inline constexpr float kFireLinePad = 80.0f;   // ~a body off the line (Sightline.cpp / CasterConsent.cpp kLinePad)
    inline constexpr float kFireBodyPad = 64.0f;   // a blast reaches a body this far past its area (CasterConsent.cpp: area + 64)

    // Distance from a_p to the segment [a_a, a_b] when it projects between them, else +inf (the same math as Sightline.cpp SegDist).
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float SegmentDist(const C& a_p, const C& a_a, const C& a_b) {
        const float abx = a_b.x - a_a.x, aby = a_b.y - a_a.y, abz = a_b.z - a_a.z;
        const float apx = a_p.x - a_a.x, apy = a_p.y - a_a.y, apz = a_p.z - a_a.z;
        const float len2 = abx * abx + aby * aby + abz * abz;
        if (!K::IsFinite(len2)) return std::numeric_limits<float>::max();
        if (len2 <= 1.0f) return K::Sqrt(apx * apx + apy * apy + apz * apz);
        const float t = (apx * abx + apy * aby + apz * abz) / len2;
        if (!(t >= 0.0f && t <= 1.0f)) return std::numeric_limits<float>::max();
        const float dx = apx - abx * t, dy = apy - aby * t, dz = apz - abz * t;
        const float d = K::Sqrt(dx * dx + dy * dy + dz * dz);
        return K::IsFinite(d) ? d : std::numeric_limits<float>::max();
    }

    // Would a cast from a_caster at a_target catch a_who? a_area = the spell's largest area (0 = none).
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool InLineOfFire(const C& a_caster, const C& a_target, const C& a_who, float a_area) {
        if (a_area > 0.0f && Apart(a_who, a_target) <= a_area + kFireBodyPad) return true;
        return SegmentDist(a_who, a_caster, a_target) <= kFireLinePad;
    }

    // The chance one taunt attempt pins a foe (ruling Q69: stat-based and readable BEFORE he chooses). It is the taunt
    // executor's own rule (Taunt.cpp, the roll): 0.5 + 0.05 per level the taunter has over the foe, kept in [0.1, 0.9].
    // ONE formula for both, so the fact can never drift from the roll: the roll in Taunt.cpp (Resolve) calls this;
    // marth Q72 keeps the level rule.
    [[nodiscard]] MFO_HD inline float TauntChance(int a_taunterLevel, int a_foeLevel) {
        return Prune::ClampStd(0.5f + 0.05f * static_cast<float>(a_taunterLevel - a_foeLevel), 0.1f, 0.9f);
    }

    // The two resist actor values the engine's magic formula reads first (RE::ActorValue kPoisonResist 40 / kResistMagic 44, CommonLib ActorValues.h;
    // iaus-i8-damage-research.md 2.3: p = a poison-type spell ? kPoisonResist : kResistMagic, then s = the effect's own resistVariable, skipped when
    // it is the same AV as p). PURE code names the numbers, never the RE:: enum.
    inline constexpr int kAvPoisonResist = 40;
    inline constexpr int kAvResistMagic  = 44;
    template <Kernel::SpellEntryContract E>
    [[nodiscard]] MFO_HD inline int PrimaryResistAv(const E& a_e) { return a_e.poisonType ? kAvPoisonResist : kAvResistMagic; }

    // What one cast of a_e does to a_to's health: damage x (1 - primary resist) x (1 - the effect's own element resist); 0 at 100 points
    // of either (the engine's own rule). The element term is SKIPPED when it is the primary AV itself (a spell whose element IS magic resist, or a
    // poison-type spell keyed on poison resist): the engine reads that AV once (fix/spell-worth C3, the field "ResistMagic counted twice").
    // 0 = the spell's damage was not measured.
    template <Kernel::SpellEntryContract E, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float SpellOn(const E& a_e, const C& a_to) {
        const float dmg = a_e.measured ? Pos(a_e.damage) : 0.0f;
        if (!(dmg > 0.0f)) return 0.0f;
        const int   prim = PrimaryResistAv(a_e);
        const float pr   = prim == kAvResistMagic ? a_to.magicResist : a_to.Resist(prim);
        const float p    = K::IsFinite(pr) ? pr : 0.0f;
        const float el   = (a_e.resistAv >= 0 && a_e.resistAv != prim) ? a_to.Resist(a_e.resistAv) : 0.0f;
        if (!K::IsFinite(el) || el >= 100.0f || p >= 100.0f) return 0.0f;
        return dmg * (1.0f - el / 100.0f) * (1.0f - p / 100.0f);
    }

    // fix/spell-worth C1: is an OFFENSE spell's damage unmeasurable? Only when it has an effect whose damage lives elsewhere (a hazard it spawns, a
    // cloak's second spell, a script, an enchantment it puts on the weapon) AND its own effects carry NO direct damage: Wall of Flames stays unmeasured
    // (MFO-B684), while a bolt with a rider (Tuxborn puts one on nearly every Destruction spell) keeps its direct damage, a LOWER BOUND of what it does.
    [[nodiscard]] MFO_HD inline bool DamageUnmeasurable(bool a_offense, bool a_hasIndirectEffect, float a_directDamage) {
        return a_offense && a_hasIndirectEffect && !(Pos(a_directDamage) > 0.0f);
    }

    // fix/spell-worth C3: does the spell's DAMAGE already carry the foe's resist (SpellOn read it)? Then the exploit consideration must not read it
    // again. Exploit is for the resist the damage does NOT carry: a spell whose damage is unmeasured (the placeholder below is a share of ANOTHER spell's damage: it carries none of this spell's element), and a
    // control spell (no damage number at all).
    [[nodiscard]] MFO_HD inline bool ResistCarriedByDamage(bool a_offense, bool a_measured, float a_damage) {
        return a_offense && a_measured && Pos(a_damage) > 0.0f;
    }

    // fix/spell-worth C2: what an UNMEASURED offense spell is worth against a foe whose best measured castable option does a_bestOn: a_frac of it, held
    // strictly below it (an unknown spell never outranks a measured best). < 0 = nothing measured on this foe (no yardstick: the damage considerations
    // stay not applicable, MFO-B684's old answer).
    [[nodiscard]] MFO_HD inline float UnmeasuredWorth(float a_bestOn, float a_frac) {
        if (!(Pos(a_bestOn) > 0.0f)) return -1.0f;
        return a_bestOn * Prune::ClampStd(K::IsFinite(a_frac) ? a_frac : 0.0f, 0.0f, 0.99f);
    }

    // fix/spell-worth C5: does a spell's level cap rule a foe out? (cast/WillWork.cpp's own comparison: target level > cap.) a_cap 0 = no cap.
    [[nodiscard]] MFO_HD inline bool LevelCapBars(float a_cap, int a_foeLevel) {
        return K::IsFinite(a_cap) && a_cap > 0.0f && static_cast<float>(a_foeLevel) > a_cap;
    }

}
