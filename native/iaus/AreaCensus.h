#pragma once
// iaus/AreaCensus.h -- WHO DOES THIS AREA HIT (package M2 of Docs/research/2026-11/placed-spells-plan.md).
//
// PURE (standard headers + Snapshot.h, never an RE:: type). ONE READER for every area consumer: the aimed blast and the self blast (Generate.cpp,
// the splash_safe gate, Cast Offense / Exploit / Scroll / Staff and the hostile area of Cast Control) and S11b's friends-in-area count; the wall,
// location burst and rune packages (M3, M5, M6) call it with their own point. The LINE OF FIRE keeps its own reader (Estimate::InLineOfFire).
//
// BYSTANDER = any living, enabled actor that is not hostile to the caster and not one of the party members the snapshot lists: townsfolk, guards,
// other mods' followers, anybody's commanded summon that is not hostile to him, mounts (the player's horse). The rows come from the main-built
// table (iaus/AreaActors.h); Gather leaves out the caster, his foes and his allies by id. A bystander in the area, or a picture that cannot be
// trusted, closes the gate: the spell stays a candidate, this situation scores 0.
//
// To add an area consumer: call AreaCensus at its point. To change who is a bystander: AreaActors.cpp BuildPass (what is listed) and Candidates.cpp
// Gather (what is left out). To change a number: kAreaGuard (iaus/kernel/KAreaCensus.h since GPU slice G4c1).
#include "iaus/Estimate.h"
#include "iaus/Snapshot.h"
#include "iaus/kernel/KAreaCensus.h"   // GPU G4c1: the guard table, the pads, AreaHits and the census itself (the one text: DLL, sim, GPU)

namespace MFO::Iaus {

    // AreaGuardTuning / kAreaGuard (THE ONE TABLE of the guard's numbers), AreaAllyPad, AreaBystanderMargin, CountsAsBystander and AreaHits:
    // iaus/kernel/KAreaCensus.h (GPU slice G4c1, moved; the readers are templates over the snapshot type). What stays here is host-only: AreaOpenFor
    // (over the candidate vector) and AreaKindName (the log).

    // Is there a cast candidate of this spell whose area the census left OPEN (Cons::SplashSafe's own reading: Catalogue.cpp)? A standing blast claim is kept only then.
    [[nodiscard]] inline bool AreaOpenFor(const std::vector<Candidate>& a_actions, std::uint32_t a_form) {
        for (const Candidate& c : a_actions)
            if (c.form == a_form && (c.family == Family::CastOffense || c.family == Family::CastControl) && c.f.areaGuardOk &&
                (c.family == Family::CastControl || c.f.splashSafe)) return true;
        return false;
    }

    namespace Estimate {

        // AreaDist, AreaCensus (a point or an actor as the centre) and AreaCensusLine: iaus/kernel/KAreaCensus.h (GPU slice G4c1).

        [[nodiscard]] inline const char* AreaKindName(AreaKind a_k) {
            switch (a_k) {
            case AreaKind::Guard:     return "guard";
            case AreaKind::Teammate:  return "teammate";
            case AreaKind::Commanded: return "summon";
            case AreaKind::Mount:     return "mount";
            case AreaKind::PartySummon: return "party summon";
            case AreaKind::PlayerHorse: return "player's horse";
            case AreaKind::Person:    break;
            }
            return "bystander";
        }

    }

}
