#pragma once
// native/iaus/kernel/KSidestep.h -- THE SIDESTEP (slice K1, Docs/research/2026-12/movement-plan.md 3.2 and 5): one step across the line of a foe that is on
// him or aims at him, while he goes on shooting. Who may take one, from which foe, and what the scorer reads, in the KERNEL SUBSET: one text, templated over the snapshot
// type (kernel/KSnap.h) like KReposition.h. kernel/KGenerate.h (Guards) makes the candidate with it.
//
// For every actor alike: nothing here asks who he is, what class he has or whether he has one. What he HOLDS decides (a bow, a crossbow, a staff, a ranged
// spell). A class tints it through its family weight and curves, and a weight of 0 refuses it.
//
// SWITCHED OFF: Snapshot::sidestepRoad and sidestepPoint default to false and no host sets them (the simulator's K2, the game's M3 will).
//
// THE REASON. He steps because a blow or a shot is coming, never because somebody has him as its target. A foe is a reason (HarmOf) when it can reach him by hand (the
// time was read, or was not and it stands in striking distance) or when a shot of its is READ as coming (Combatant::aimSec, else Combatant::casting) and nothing is
// known to stand between them. Without one there is no candidate. That is a rule and not a curve on purpose: a shooter whose aim nobody read would otherwise score
// like one that shoots now, for the whole fight and from any distance (MFO-B1284), and a curve's veto can be searched away.
//
// NOT READ. Every other fact but the distance may be missing, and a missing one is never taken for a measured 0: its number here is below 0 (Tri: Unknown), the
// consideration then does not apply (kernel/KScore.h Input: Off) and the score is the one he would have without that consideration. One fact missing INSIDE a
// consideration that applies counts for him: a swing in reach is taken as one at him while its facing was not read (SwingAtHim).
//
// TO ADD a fact: Combatant / Snapshot with its X row (kernel/KSnap.h), Facts (KTypes.h), a line in Fill, a Cons (KTypes.h, KScore.h RoleOf + Input + FactsFinite,
// KCatalogue.h kSidestep, Catalogue.cpp name + curve). TO CHANGE who may: Open; from which foe: HarmOf and FoeOnHim. Every number that is searched is a t.sidestep* scalar (KTuning.h)
// or a curve; the caps below only keep a fact finite and lie past the last point of its curve.
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KEstimate.h"
#include "iaus/kernel/KReposition.h"
#include "iaus/kernel/KSnap.h"
#include "iaus/kernel/KTuning.h"

namespace MFO::Iaus::Sidestep {

    inline constexpr std::uint32_t kForm = 3;       // Candidate::form: which run the host starts (KReposition.h: 1 back-off, 2 step). NOT a FormID
    inline constexpr float kStrikeFarSec = 10.0f;   // "not soon": a foe that does not come nearer, or needs longer than this
    inline constexpr float kUnreadSec = 1.0f;       // for the choice among foes ALONE, never a fact: a blade in striking distance whose time was not read (Estimate::StrikeDistance: "about one second of closing")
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

    // May he step now? a_runNow: a hide run or a flee is offered this lap AND may start (Snapshot::concealReady): a man who cannot run steps aside (MFO-B1286).
    // While a flee runs Guards makes nothing at all, so that is not asked here.
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline bool Open(const S& a_s, bool a_runNow) {
        return a_s.sidestepRoad && a_s.sidestepPoint && !a_s.guardHeld && !a_s.self.hideRun && !a_runNow && HoldsRanged(a_s);
    }

    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool OnHim(const C& a_foe, const C& a_self) {
        return a_foe.targetId != 0 && a_foe.targetId == a_self.id && !a_foe.paralysed && !a_foe.fleeing && !a_foe.downed &&
               K::IsFinite(a_foe.hpMax) && a_foe.hpMax > 0.0f && K::IsFinite(a_foe.dist);
    }

    // It can hit him by hand: a blade, claws, fists. A caster with a weapon beside its spell too, once its hit or its swing says that it has one.
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool ByHand(const C& a_foe) {
        return !a_foe.rangedWeapon && !a_foe.hitIsMagic && (!a_foe.caster || a_foe.swinging || Estimate::Pos(a_foe.hit) > 0.0f);
    }

    [[nodiscard]] MFO_HD inline bool ReachRead(float a_reach) { return K::IsFinite(a_reach) && a_reach >= 0.0f; }

    // Seconds until its blow can reach him. < 0 = not known: its reach or its pace was not read, or it does not strike by hand at all (its hand reach says
    // nothing about its arrow: AimSec).
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float StrikeSec(const C& a_foe) {
        if (!ByHand(a_foe) || !ReachRead(a_foe.handReach)) return -1.0f;
        const float gap = a_foe.dist - a_foe.handReach;
        if (gap <= 0.0f) return 0.0f;                            // it reaches him where he stands, whatever its pace
        if (!K::IsFinite(a_foe.closeSpeed)) return -1.0f;
        return gap < kStrikeFarSec * a_foe.closeSpeed ? gap / a_foe.closeSpeed : kStrikeFarSec;   // (a speed of 0 or less: never)
    }

    // Seconds until its shot at him leaves (an arrow, a bolt, a staff's or a hand's spell), 0 = it may leave now or is in the air. < 0 = none is read as coming.
    // Its aim not read: the spell it is casting counts as a shot now (that fact says nothing of what the spell does, so aimSec, once read, goes before it).
    // The line: `sight` is HIS ray to it (his eye to its feet, body and head), the only one on the board; nobody casts the foe's ray to him. A wall blocks both alike.
    // They part where something low or hanging hides it from his eye and leaves his legs open to it: such a shot is not seen coming here.
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float AimSec(const C& a_foe) {
        if (a_foe.sight == Sight::Occluded) return -1.0f;
        if (K::IsFinite(a_foe.aimSec)) return a_foe.aimSec < 0.0f ? -1.0f : K::Min(a_foe.aimSec, kStrikeFarSec);
        return a_foe.casting ? 0.0f : -1.0f;
    }

    // Its swing is in the air and he is where it lands: inside its own reach (not read: the strike distance) and not behind its back. A facing nobody read rules
    // nothing out.
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool SwingAtHim(const S& a_s, const C& a_foe) {
        if (!a_foe.swinging || !(a_foe.dist <= (ReachRead(a_foe.handReach) ? a_foe.handReach : Estimate::StrikeDistance(a_s)))) return false;
        const float ahead = a_foe.faceX * (a_s.self.x - a_foe.x) + a_foe.faceY * (a_s.self.y - a_foe.y);
        return !(ahead < 0.0f);
    }

    // What this foe is about to do to him: the blow or the shot, whichever comes first (a tie: the blow). One of strikeSec and aimSec is the fact the scorer reads,
    // the other stays "not read", so the blade's case and the shooter's are weighed by their own considerations. sec orders the foes; < 0 = no reason to step.
    struct Harm { float sec = -1.0f, strikeSec = -1.0f, aimSec = -1.0f; };
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline Harm HarmOf(const S& a_s, const C& a_foe) {
        const float strike = StrikeSec(a_foe), aim = AimSec(a_foe);
        float hand = strike;
        if (hand < 0.0f && ByHand(a_foe) && a_foe.dist <= Estimate::StrikeDistance(a_s)) hand = SwingAtHim(a_s, a_foe) ? 0.0f : kUnreadSec;
        if (aim >= 0.0f && (hand < 0.0f || aim < hand)) return Harm{ aim, -1.0f, aim };
        return Harm{ hand, strike, -1.0f };
    }

    // The foe he steps away from: the one on him that can hurt him soonest, at a tie the nearest. nullptr = nothing is coming at him.
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline const Kernel::ActorOf<S>* FoeOnHim(const S& a_s) {
        const Kernel::ActorOf<S>* best = nullptr;
        float bestSec = 0.0f;
        for (const auto& f : a_s.foes) {
            if (!OnHim(f, a_s.self)) continue;
            const float sec = HarmOf(a_s, f).sec;
            if (sec < 0.0f) continue;
            if (!best || sec < bestSec || (sec == bestSec && f.dist < best->dist)) { best = &f; bestSec = sec; }
        }
        return best;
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
        const Harm harm = HarmOf(a_s, a_foe);
        a_f.sidestepStrikeSec = harm.strikeSec;
        a_f.sidestepAimSec = harm.aimSec;
        a_f.sidestepRoom = RoomShare(a_s.sidestepRoom, a_t.sidestepStep);
        a_f.sidestepShots = ShotsToDown(a_s.self, a_foe);
        for (const auto& f : a_s.foes) if (OnHim(f, a_s.self)) ++a_f.sidestepFoes;
        a_f.sidestepFriend = FriendNear(a_s, a_foe);
        a_f.sidestepMissed = a_foe.sidestepMissed;
        a_f.hardCooldownSec = (std::max)(0.0f, Prune::Finite(a_t.sidestepCooldownSec, 0.0f));
    }
}
