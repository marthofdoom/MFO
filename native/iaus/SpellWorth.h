#pragma once
// iaus/SpellWorth.h -- WHAT ONE CAST OF A SPELL IS WORTH, IN ONE UNIT FOR EVERY CAST FAMILY (sim v4 batch C, slice S11b; design
// Docs/research/2026-11/iaus-sim-v4.md 7.4, 7.5 and 14).
//
// *** FILLED (S11b), SHIPPED INERT. *** The bodies below are real; the call sites (iaus/Generate.cpp Casts) read them through
// Tuning::spellWorth.live, which ships 0: with it every Facts::expDamage / expRate / bestDamage / effectRate / healRate / controlSec / expHeal is today's
// estimate, bit for bit, and this reader is never called. Raising `live` (the tuning round) blends the reader in where it KNOWS the cast.
//
// WHY (marth 2026-11-23, Deck on 2.11.9: "the spells being chosen were still pretty ineffective"). Today a spell is ranked by its magnitude per
// cast, with one cast time for every fire-and-forget spell, a stream counted for one second, an area spell counted on one foe, a DoT counted for
// its whole duration whatever the foe's life, and the families compared by one constant each (the action weights). The inputs below do not exist.
//
// THE UNIT: FOE HEALTH POINTS REMOVED OR PARTY HEALTH POINTS KEPT, PER CAST.
//   offense   the health the cast removes from the foes it reaches
//   heal      the health it restores (never more than is missing)
//   control   the damage the controlled foe would have dealt in the seconds it is held: seconds x that foe's damage rate
//   buff      the damage the buff prevents (armor, resist) or adds (a weapon buff) over the time it lasts in this fight
//   ward      the incoming magic damage it absorbs while it is up
//   summon    the damage the summoned body deals plus the damage it draws, over its life in this fight
// and beside it the SECONDS the cast costs (claim to fire, charge or channel, recover) and the MAGICKA, so a caller can read effect per second,
// effect per magicka, and whether the pool lasts the fight. ONE reader for every cast family: Estimate::SpellWorthOn. "To add a term to spell
// worth, add a field to SpellWorth and read it in SpellWorthOn" (CLAUDE.md principle 12). Two readers of what a spell is worth is how the next
// 11-13 loot bug is born.
//
// PURE: standard headers and iaus/Snapshot.h only (no RE::, no SKSE), so tools/iaus_harness and tools/iaus_sim build it with the host compiler.
// EVERY NUMBER in the table is a labelled PLACEHOLDER. The sim's `spells` stage searches them (tools/iaus_sim/tune_driver.py SW_KNOBS) once the
// bodies exist and a consideration reads the result.
//
// WHERE EACH INPUT COMES FROM (S11b as built; Docs/research/2026-11/iaus-sim-v4.md 15.6):
//   the table                  iaus/SpellWorthTable.h, Tuning::spellWorth, `sw.<field>` through Catalogue.cpp SetTuningScalar
//   SpellEntry::chargeSec, buff*, wardPower, summonHit    iaus/Fills.cpp ReadSpellForm, every kept spell of any nature (SpellBook.cpp), form data only
//   SpellEntry::dotPerSec, dotSec, directDamage           iaus/Fills.cpp MeasureSpell (offense, control, heal: the one effect reader)
//   The Buff / Ward / Summon branches of SpellWorthOn have NO Generate.cpp caller yet (offense, control seconds and heal do).
//   Combatant life, fightSec   Estimate::FoeLifeSec / FightSec below (pure, from the party's weapon damage on the foe: no new engine read, no new thread)
//   SpellIn                    Estimate::MakeSpellIn (ONE builder: the generator and the harness call it)
//   NOT READ (left < 0, the term does not apply): the summoned body's hit RATE and health, failShare, a weapon buff's added damage, `redundant`,
//   the magicka regen rate (counted 0). See iaus-sim-v4.md 15.6 "as built".
#include "iaus/Snapshot.h"
#include "iaus/SpellWorthTable.h"
#include "iaus/kernel/KSpellWorth.h"

#include <string_view>

namespace MFO::Iaus {

    namespace Estimate {
        // SpellIn (what the reader needs beside the entry and the snapshot), Worth (its answer), THE ONE READER SpellWorthOn, every term (CastSeconds,
        // ChannelSeconds, HeldSeconds, OffenseOnTarget, AreaFactor, DotOverLife, ControlHeldSec, ControlEffect, BuffEffect, WardEffect, SummonEffect,
        // MagickaShare) and the snapshot inputs (FoeLifeSec, FightSec, THE ONE BUILDER MakeSpellIn): iaus/kernel/KSpellWorth.h (GPU slice G4c1, moved;
        // the readers are templates over the snapshot type, so the DLL, the harness, the sim and a GPU build run one text). The unit, every input and
        // every term are documented above.
    }

}
