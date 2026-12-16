#pragma once
// native/iaus/kernel/KDisengage.h -- card G3's questions to the snapshot (HAS A FOE FOUND HIM; IS HE HURT UNDER THREAT), in the KERNEL SUBSET (GPU
// slice G4b, Docs/research/2026-12/gpu-sim-plan.md 4 and 8; marth 2026-12-16, option A: one text, templated over the snapshot type).
// MOVED, NOT REWRITTEN from iaus/Disengage.h (which includes this file; the namespace stays Iaus::Disengage, every caller is unchanged). Each
// question that reads a Combatant / Snapshot is a template constrained by its contract (kernel/KSnap.h): the DLL, the harness and the CPU sim
// instantiate it with their real structs, a GPU build with the views. The class gate is plain data (ClassGate, kernel/KSnap.h). The only spelling
// changes: the signatures, and a foe loop's `const Combatant&` -> `const auto&`.
// kFleeHealthLine is a knob of tools/iaus_sim/const_probe.sh (it rewrites the line here). TO CHANGE the flee rule: FleeWanted (THE one predicate).
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KSnap.h"

namespace MFO::Iaus::Disengage {

    // marth 2026-11-11 (the "healed past" line of the non-sneak flee): the retreat's own health threshold, the one
    // Cons::RetreatHp (VetoAbove 0.30) and RetreatDanger's health term (iaus/Catalogue.cpp) already use. Not a new number.
    inline constexpr float kFleeHealthLine = 0.30f;

    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool FoeHasFound(const C& a_foe) {
        return a_foe.detectsMe == Tri::Yes;
    }

    // A foe has found him: the hide run has a reason. Fleeing and paralysed foes do not count (they are not hunting).
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline bool Found(const S& a_s) {
        for (const auto& f : a_s.foes)
            if (!f.paralysed && !f.fleeing && FoeHasFound(f)) return true;
        return false;
    }

    // The share of the counted foes (not fleeing, not paralysed) that have found him: the hide run's need. 0 with no foe.
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline float DetectShare(const S& a_s) {
        int counted = 0, found = 0;
        for (const auto& f : a_s.foes) {
            if (f.paralysed || f.fleeing) continue;
            ++counted;
            if (FoeHasFound(f)) ++found;
        }
        return counted > 0 ? static_cast<float>(found) / static_cast<float>(counted) : 0.0f;
    }

    // Some foe that hunts him now targets him (the "threat" half of the non-sneak flee: low health AND a foe on him).
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline bool Threatened(const S& a_s) {
        for (const auto& f : a_s.foes)
            if (!f.paralysed && !f.fleeing && f.targetId != 0 && f.targetId == a_s.self.id) return true;
        return false;
    }

    // THE ONE FLEE PREDICATE (Candidates.cpp's pick request, Generate.cpp's candidate, the simulator's Policy.h all call it): a class
    // with Flag::kDisengage that is no sneak class flees when hurt at or under the retreat's health line with a foe on him. It does
    // NOT read gate.treeOn: tree OFF restricts nothing (marth Q63), GateFor opens `disengage` there, and a follower without the
    // classes add-on is as outmatched as any (principle 13: a real person runs when hurt and outmatched).
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline bool FleeWanted(const ClassGate& a_g, float a_hpPct, const S& a_s) {
        return !a_g.sneakClass && a_g.disengage && a_hpPct <= kFleeHealthLine && Threatened(a_s);
    }
}
