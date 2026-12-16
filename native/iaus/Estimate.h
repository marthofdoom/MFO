#pragma once
// iaus/Estimate.h -- WHAT A FIGHT IS WORTH IN NUMBERS (the damage-estimate part of card I8; sim v2 phase 2).
// LandingCrew's idea for MFO, as the rest of iaus/.
//
// PURE (standard headers + Snapshot.h, never an RE:: type): the same code runs in the game, the harness and the
// combat simulator. It turns the measured inputs of a Snapshot into the few numbers a skilled player weighs before
// he acts: how hard a foe hits whom, how long someone lives at the present rate, what a spell will actually do to
// THIS target.
//
// INPUTS (Snapshot.h; 0 = not measured, and every function then answers "unknown", never a guess):
//   Combatant::hit          physical damage of ONE of its weapon hits before the target's armor
//   Combatant::hitsPerSec   the engine's own rate model (weapon speed x fCombatDPS*SpeedMult)
//   Combatant::hitIsMagic   the hit is a spell (armor does not apply)
//   Combatant::armor        its physical mitigation, 0..1
//   Combatant::magicResist  kResistMagic, points
//   Combatant::lossPerSec   health it has been LOSING per second, net of heals (observed: Fills.cpp)
//   Combatant::grossPerSec  health it has been HIT for per second, heals not subtracted (Fills.cpp, from the hit sink)
//   Combatant::maxHit       the largest burst (one lap's gross damage) it took lately (Fills.cpp)
//   SpellEntry::damage/heal expected health damage / healing of one cast on an unresisting target, after perks
// The formulas are the engine's (Docs/research/2026-11/iaus-i8-damage-research.md 2.1 - 2.4).
//
// UNKNOWN IS NEUTRAL. A time-to-live is +inf when nothing is known to be hitting (the considerations that read it are
// then not applicable). Nothing here divides by a value it has not checked.
#include "iaus/Snapshot.h"
#include "iaus/kernel/KEstimate.h"   // GPU G4b: every body below lives there, templated over the snapshot type (one text: DLL, sim, GPU)

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace MFO::Iaus::Estimate {

    // The estimates (Dps, StrikeDistance, MustClose, Apart, ThreatOn, IncomingOn, LapGross, BurstSample, HitsToDown, Ttl, the line of fire,
    // TauntChance, PrimaryResistAv, SpellOn, DamageUnmeasurable, ResistCarriedByDamage, UnmeasuredWorth, LevelCapBars): kernel/KEstimate.h
    // (GPU slice G4b), the same namespace and names, templates over the snapshot type (kernel/KSnap.h contract), so every caller is unchanged.

    // The host form of BurstReads (Fills.cpp, the sim, the harness): the samples are a std::vector; the maths is BurstReadsSpan.
    inline void BurstReads(const std::vector<BurstSample>& a_s, double a_now, double a_grossWinSec, double a_maxWinSec, double a_burstWinSec,
                           float& a_gross, float& a_maxHit) {
        BurstReadsSpan(Kern::KSpan<const BurstSample>(a_s.data(), static_cast<int>(a_s.size())), a_now, a_grossWinSec, a_maxWinSec, a_burstWinSec, a_gross, a_maxHit);
    }

}
