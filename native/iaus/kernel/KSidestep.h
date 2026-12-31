#pragma once
// native/iaus/kernel/KSidestep.h -- THE SIDESTEP (slice K1, Docs/research/2026-12/movement-plan.md 3.2 and 5): one step across the line of a foe that is on
// him, while he goes on shooting. Who may take one, from which foe, and what the scorer reads, in the KERNEL SUBSET: one text, templated over the snapshot
// type (kernel/KSnap.h) like KReposition.h. kernel/KGenerate.h (Guards) makes the candidate with it.
//
// For every actor alike: nothing here asks who he is, what class he has or whether he has one. What he HOLDS decides (a bow, a crossbow, a staff, a ranged
// spell). A class tints it through its family weight and curves, and a weight of 0 refuses it.
//
// SWITCHED OFF: Snapshot::sidestepRoad and sidestepPoint default to false and no host sets them (the simulator's K2, the game's M3 will).
//
// NOT READ. Every fact but the distance may be missing, and a missing one is never taken for a measured 0: its number here is below 0 (Tri: Unknown), the
// consideration then does not apply (kernel/KScore.h Input: Off) and the score is the one he would have without that consideration. No bonus, no veto.
//
// TO ADD a fact: Combatant / Snapshot with its X row (kernel/KSnap.h), Facts (KTypes.h), a line in Fill, a Cons (KTypes.h, KScore.h RoleOf + Input + FactsFinite,
// KCatalogue.h kSidestep, Catalogue.cpp name + curve). TO CHANGE who may: Open and FoeOnHim. Every number that is searched is a t.sidestep* scalar (KTuning.h)
// or a curve; the caps below only keep a fact finite and lie past the last point of its curve.
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KEstimate.h"
#include "iaus/kernel/KReposition.h"
#include "iaus/kernel/KSnap.h"
#include "iaus/kernel/KTuning.h"

namespace MFO::Iaus::Sidestep {

    inline constexpr std::uint32_t kForm = 3;       // Candidate::form: which run the host starts (KReposition.h: 1 back-off, 2 step). NOT a FormID
    inline constexpr float kStrikeFarSec = 10.0f;   // "not soon": a foe that does not come nearer, or needs longer than this
    inline constexpr float kShotsMany = 100.0f;

    // He holds something that shoots: a bow, a crossbow or a staff, or in either hand a spell that is cast from afar (Reposition::SpellRange gives a minimum
    // to those alone: a touch spell, a cone inside melee and a blast around himself want the foe near).
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline bool HoldsRanged(const S& a_s) {
        if (a_s.drawn == PostureKind::Bow || a_s.drawn == PostureKind::Staff) return true;
        const std::uint32_t hands[] = { a_s.equippedSpell, a_s.equippedSpellOther };
        for (const std::uint32_t form : hands)
            if (const auto* e = Reposition::ScoreableEntry(a_s.book, form); e && Reposition::SpellRange(*e, a_s.meleeReach).minimum > 0.0f) return true;
        return false;
    }

    // May he step now? a_runWanted: a hide run or a flee is offered this lap. While a flee runs Guards makes nothing at all, so that is not asked here.
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline bool Open(const S& a_s, bool a_runWanted) {
        return a_s.sidestepRoad && a_s.sidestepPoint && !a_s.guardHeld && !a_s.self.hideRun && !a_runWanted && HoldsRanged(a_s);
    }

    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool OnHim(const C& a_foe, const C& a_self) {
        return a_foe.targetId != 0 && a_foe.targetId == a_self.id && !a_foe.paralysed && !a_foe.fleeing && !a_foe.downed &&
               K::IsFinite(a_foe.hpMax) && a_foe.hpMax > 0.0f && K::IsFinite(a_foe.dist);
    }

    // The foe he steps away from: the nearest one on him that has to close to hurt, else the nearest one on him. nullptr = nobody is on him.
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline const Kernel::ActorOf<S>* FoeOnHim(const S& a_s) {
        const Kernel::ActorOf<S>* best = nullptr;
        bool bestCloses = false;
        for (const auto& f : a_s.foes) {
            if (!OnHim(f, a_s.self)) continue;
            const bool closes = Estimate::MustClose(f);
            if (!best || (closes && !bestCloses) || (closes == bestCloses && f.dist < best->dist)) { best = &f; bestCloses = closes; }
        }
        return best;
    }

    // Seconds until its blow can reach him. < 0 = not known: its reach or its pace was not read, or it does not strike by hand at all (its hand reach says
    // nothing about its arrow).
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float StrikeSec(const C& a_foe) {
        if (!Estimate::MustClose(a_foe) || !K::IsFinite(a_foe.handReach) || a_foe.handReach < 0.0f) return -1.0f;
        const float gap = a_foe.dist - a_foe.handReach;
        if (gap <= 0.0f) return 0.0f;                            // it reaches him where he stands, whatever its pace
        if (!K::IsFinite(a_foe.closeSpeed)) return -1.0f;
        return gap < kStrikeFarSec * a_foe.closeSpeed ? gap / a_foe.closeSpeed : kStrikeFarSec;   // (a speed of 0 or less: never)
    }

    // Its swing is in the air and he is where it lands: inside the strike distance and not behind its back. A facing nobody read rules nothing out.
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool SwingAtHim(const S& a_s, const C& a_foe) {
        if (!a_foe.swinging || !(a_foe.dist <= Estimate::StrikeDistance(a_s))) return false;
        const float ahead = a_foe.faceX * (a_s.self.x - a_foe.x) + a_foe.faceY * (a_s.self.y - a_foe.y);
        return !(ahead < 0.0f);
    }

    // His shots until it is down, by the damage of one (Combatant::hit). < 0 = not known.
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float ShotsToDown(const C& a_self, const C& a_foe) {
        const float armor = a_self.hitIsMagic ? 0.0f : Prune::ClampStd(K::IsFinite(a_foe.armor) ? a_foe.armor : 0.0f, 0.0f, 1.0f);   // as Estimate::Dps
        const float shot = Estimate::Pos(a_self.hit) * (1.0f - armor), hp = Estimate::Pos(a_foe.hp);
        if (!(shot > 0.0f) || !(hp > 0.0f)) return -1.0f;
        return hp < kShotsMany * shot ? hp / shot : kShotsMany;
    }

    // A friend on his feet with a blade in reach of that foe: it has somebody else to turn to.
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool FriendNear(const S& a_s, const C& a_foe) {
        for (const auto& a : a_s.allies)
            if (K::IsFinite(a.hpMax) && a.hpMax > 0.0f && !a.downed && !a.paralysed && Estimate::MustClose(a) && Estimate::Apart(a, a_foe) <= Estimate::StrikeDistance(a_s)) return true;
        return false;
    }

    // The clear share of the step, 0..1. < 0 = not read.
    [[nodiscard]] MFO_HD inline float RoomShare(float a_room, float a_step) {
        if (!K::IsFinite(a_room) || a_room < 0.0f) return -1.0f;
        return a_room < a_step ? a_room / a_step : 1.0f;
    }

    // THE FACTS of the candidate against a_foe (kernel/KTypes.h Facts). Health, dying and the like are Ctx::Common's.
    template <Kernel::SnapContract S, Kernel::CombatantContract C, class T>
    MFO_HD inline void Fill(Facts& a_f, const S& a_s, const C& a_foe, const T& a_t) {
        a_f.dist = (std::max)(0.0f, a_foe.dist);
        a_f.foeSwinging = SwingAtHim(a_s, a_foe);
        a_f.sidestepStrikeSec = StrikeSec(a_foe);
        a_f.sidestepRoom = RoomShare(a_s.sidestepRoom, a_t.sidestepStep);
        a_f.sidestepShots = ShotsToDown(a_s.self, a_foe);
        for (const auto& f : a_s.foes) if (OnHim(f, a_s.self)) ++a_f.sidestepFoes;
        a_f.sidestepFriend = FriendNear(a_s, a_foe);
        a_f.sidestepMissed = a_foe.sidestepMissed;
        a_f.hardCooldownSec = (std::max)(0.0f, Prune::Finite(a_t.sidestepCooldownSec, 0.0f));
    }
}
