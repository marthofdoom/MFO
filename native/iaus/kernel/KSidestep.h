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
// time was read, or was not and it stands in striking distance) or when a shot of its is READ as coming (Combatant::shotHitSec, else Combatant::casting) and nothing is
// known to stand between them, unless it was read that he does not notice it in time (Combatant::noticed). Without one there is no candidate. That is a rule and not a
// curve on purpose: a shooter whose aim nobody read would otherwise score like one that shoots now, for the whole fight and from any distance (MFO-B1284), and a curve's
// veto can be searched away.
//
// WHEN IT IS TOO LATE. A shot has a time at which it hits and a blow in the air one at which it lands, so their curves (sidestep_aim, sidestep_swing) run from "too late" to
// "in time". A blade that reaches him where he stands and has not begun its blow is neither: its 0 (sidestep_strike) is the moment to go. What the blow can still do about
// his step is Combatant::followDeg. No rule here refuses a step as too late, the curves say what it is worth: only the choice among several harms looks past one that is (Order).
//
// NOT READ. Every other fact but the distance may be missing, and a missing one is never taken for a measured 0: its number here is below 0 (Tri: Unknown), the
// consideration then does not apply (kernel/KScore.h Input: Off) and the score is the one he would have without that consideration. One fact missing INSIDE a
// consideration that applies counts for him: a blow in the air is taken as one at him while its foe's facing was not read (BlowAtHim).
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
    // The next two are for the choice among harms ALONE (Order), never a fact
    inline constexpr float kUnreadSec = 1.0f;       // a time nobody read: until a cast or a blow in the air lands, and until a blade in striking distance can strike (Estimate::StrikeDistance: "about one second of closing")
    inline constexpr float kLateSec = 9.0f;         // a shot or a blow past stepping from (t.sidestepLateSec): behind every harm that lands soon, before those that are far
    inline constexpr float kShotsMany = 100.0f;
    inline constexpr float kFollowMany = 4.0f;
    inline constexpr float kDegPerRad = 57.295780f;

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

    // A blow of its is in the air. Combatant::blowHitSec, once read, goes before `swinging`, which says only that there is one (as shotHitSec goes before `casting`).
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool BlowInAir(const C& a_foe) { return K::IsFinite(a_foe.blowHitSec) ? a_foe.blowHitSec >= 0.0f : a_foe.swinging; }

    // It can hit him by hand: a blade, claws, fists. A caster with a weapon beside its spell too, once its hit or a blow in the air says that it has one.
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool ByHand(const C& a_foe) {
        return !a_foe.rangedWeapon && !a_foe.hitIsMagic && (!a_foe.caster || BlowInAir(a_foe) || Estimate::Pos(a_foe.hit) > 0.0f);
    }

    [[nodiscard]] MFO_HD inline bool ReachRead(float a_reach) { return K::IsFinite(a_reach) && a_reach >= 0.0f; }

    // He is in front of it. A facing nobody read rules nothing out.
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool Faces(const S& a_s, const C& a_foe) {
        const float ahead = a_foe.faceX * (a_s.self.x - a_foe.x) + a_foe.faceY * (a_s.self.y - a_foe.y);
        return !(ahead < 0.0f);
    }

    // From how far off a foe counts as striking at him: his own strike distance, or the one its reach makes when that is the larger (a giant's or a dragon's reach alone is
    // past his: MFO-B1305).
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float StrikeBand(const S& a_s, const C& a_foe) {
        const float his = Estimate::StrikeDistance(a_s);
        return ReachRead(a_foe.handReach) ? (std::max)(his, Estimate::StrikeDistance(a_foe.handReach)) : his;
    }

    // Its blow is in the air and can land where he stands: in front of it, inside the band. From past its reach the blow has to carry it to him (a lunge), so not while it is
    // read as going away (MFO-B1308). A blow that cannot land is no harm, however soon it is over (MFO-B1303).
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool BlowAtHim(const S& a_s, const C& a_foe) {
        const bool leaves = ReachRead(a_foe.handReach) && a_foe.dist > a_foe.handReach && a_foe.closeSpeed < 0.0f;
        return BlowInAir(a_foe) && a_foe.dist <= StrikeBand(a_s, a_foe) && !leaves && Faces(a_s, a_foe);
    }

    // Seconds until its blow can reach him, 0 = it can where he stands. < 0 = not known: its reach or its pace was not read, or it does not strike by hand at all (its
    // hand reach says nothing about its arrow: ShotHitSec), or a blow at him is in the air from just past its reach: the blow itself carries it now, and the pace of
    // this moment, often none, says nothing about where it lands (MFO-B1295).
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float StrikeSec(const S& a_s, const C& a_foe) {
        if (!ByHand(a_foe) || !ReachRead(a_foe.handReach)) return -1.0f;
        const float gap = a_foe.dist - a_foe.handReach;
        if (gap <= 0.0f) return 0.0f;                            // it reaches him where he stands, whatever its pace
        if (BlowAtHim(a_s, a_foe)) return -1.0f;
        if (!K::IsFinite(a_foe.closeSpeed)) return -1.0f;
        return gap < kStrikeFarSec * a_foe.closeSpeed ? gap / a_foe.closeSpeed : kStrikeFarSec;   // (a speed of 0 or less: never)
    }

    // Seconds until its blow in the air lands on him (Combatant::blowHitSec). < 0 = none that can is in the air, or nobody read when it lands.
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float BlowHitSec(const S& a_s, const C& a_foe) {
        return ByHand(a_foe) && BlowAtHim(a_s, a_foe) && K::IsFinite(a_foe.blowHitSec) ? K::Min(a_foe.blowHitSec, kStrikeFarSec) : -1.0f;
    }

    // Nothing known stands between its shot and him.
    // The line: `sight` is HIS ray to it (his eye to its feet, body and head), the only one on the board; nobody casts the foe's ray to him. A wall blocks both alike.
    // They part where something low or hanging hides it from his eye and leaves his legs open to it: such a shot is not seen coming here.
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool LineOpen(const C& a_foe) { return a_foe.sight != Sight::Occluded; }

    // Seconds until its shot hits him (Combatant::shotHitSec). < 0 = none is read as coming, or nobody read when (ShotUnread).
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float ShotHitSec(const C& a_foe) {
        return LineOpen(a_foe) && K::IsFinite(a_foe.shotHitSec) && a_foe.shotHitSec >= 0.0f ? K::Min(a_foe.shotHitSec, kStrikeFarSec) : -1.0f;
    }

    // Its shot was not read, and it casts: a shot is taken to be coming, at a time nobody knows. (`casting` does not say what the spell does, so shotHitSec, once read, goes
    // before it: a heal or a ward is read as "none".)
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool ShotUnread(const C& a_foe) { return LineOpen(a_foe) && !K::IsFinite(a_foe.shotHitSec) && a_foe.casting; }

    // What this foe is about to do to him: the blow or the shot, whichever lands first (Order; a tie: the blow). The facts of the one that decided are what the scorer reads
    // (the blade's are strikeSec and blowSec, the shooter's shotHitSec), the other's stay "not read", so each case is weighed by its own considerations. sec = when it can
    // strike him, else when its blow in the air or its shot lands: is it a reason (< 0 = none) and is it on its way (Coming). begun = its blow at him is in the air, its time read or not.
    struct Harm { float sec = -1.0f, strikeSec = -1.0f, blowSec = -1.0f, shotHitSec = -1.0f; bool byShot = false, begun = false; };

    // What the harms are ordered by, ONE quantity for all of them: the seconds until it is expected to LAND, the soonest first (MFO-B1311).
    //   its landing was read (a shot, a blow in the air)   that time; sooner than t.sidestepLateSec it is past stepping from and goes behind the rest: an arrow a hand's
    //                                                      breadth away, or a blow about to land, must not hide the blade he can still step from (MFO-B1294, MFO-B1303)
    //   it is on its way and nobody read when it lands     kUnreadSec: less than the shipped t.sidestepBlowSec, so a blow in the air goes before a foe in reach that has not begun one (MFO-B1312)
    //   no blow begun                                      until it can strike, + what one blow takes (t.sidestepBlowSec). A blade in striking distance whose time to strike
    //                                                      was not read: kUnreadSec for that part, because it stands for the same thing there, the way it still has to come
    template <class T>
    [[nodiscard]] MFO_HD inline float Order(const Harm& a_h, const T& a_t) {
        const float lands = a_h.byShot ? a_h.shotHitSec : a_h.blowSec;
        if (lands >= 0.0f) return lands < a_t.sidestepLateSec ? kLateSec : lands;
        if (a_h.byShot || a_h.begun) return kUnreadSec;
        return (a_h.strikeSec >= 0.0f ? a_h.strikeSec : kUnreadSec) + a_t.sidestepBlowSec;
    }

    template <Kernel::SnapContract S, Kernel::CombatantContract C, class T>
    [[nodiscard]] MFO_HD inline Harm HarmOf(const S& a_s, const C& a_foe, const T& a_t) {
        if (a_foe.noticed == Tri::No) return {};                 // he does not notice it in time: to him nothing comes from there (MFO-B1319)
        const float strike = StrikeSec(a_s, a_foe), blow = BlowHitSec(a_s, a_foe), hit = ShotHitSec(a_foe);
        Harm hand{ strike, strike, blow, -1.0f, false, BlowAtHim(a_s, a_foe) };
        if (strike < 0.0f && blow >= 0.0f) hand.sec = blow;
        else if (strike < 0.0f && ByHand(a_foe) && a_foe.dist <= StrikeBand(a_s, a_foe)) hand.sec = kUnreadSec;
        const Harm shot{ ShotUnread(a_foe) ? kUnreadSec : hit, -1.0f, -1.0f, hit, true };
        return shot.sec >= 0.0f && (hand.sec < 0.0f || Order(shot, a_t) < Order(hand, a_t)) ? shot : hand;
    }

    // It is one of those a step may be a step into: its harm is coming, and soon enough to be one at all (MFO-B1296: an idle archer far off is no second foe).
    [[nodiscard]] MFO_HD inline bool Coming(const Harm& a_h) { return a_h.sec >= 0.0f && a_h.sec < kStrikeFarSec; }

    // The foe he steps away from: the one on him whose harm lands soonest (Order), at a tie the nearest. nullptr = nothing is coming at him.
    template <Kernel::SnapContract S, class T>
    [[nodiscard]] MFO_HD inline const Kernel::ActorOf<S>* FoeOnHim(const S& a_s, const T& a_t) {
        const Kernel::ActorOf<S>* best = nullptr;
        float bestAt = 0.0f;
        for (const auto& f : a_s.foes) {
            if (!OnHim(f, a_s.self)) continue;
            const Harm harm = HarmOf(a_s, f, a_t);
            if (harm.sec < 0.0f) continue;
            const float at = Order(harm, a_t);
            if (!best || at < bestAt || (at == bestAt && f.dist < best->dist)) { best = &f; bestAt = at; }
        }
        return best;
    }

    // How far round it its blow can still follow him, against how far one step takes him round it: under 1 the step takes him out of the blow, over 1 it does not.
    // Seen from where the blow falls: its own reach, or where it stands when that is nearer. < 0 = not read.
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float FollowShare(const C& a_foe, float a_step) {
        if (!K::IsFinite(a_foe.followDeg) || a_foe.followDeg < 0.0f) return -1.0f;
        const float from = ReachRead(a_foe.handReach) ? K::Min(a_foe.dist, a_foe.handReach) : a_foe.dist;
        const float turns = K::Atan2(a_step, (std::max)(0.0f, from)) * kDegPerRad;
        return a_foe.followDeg < kFollowMany * turns ? a_foe.followDeg / turns : kFollowMany;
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
        const Harm harm = HarmOf(a_s, a_foe, a_t);
        a_f.sidestepStrikeSec = harm.strikeSec;
        a_f.sidestepBlowSec = harm.blowSec;
        a_f.sidestepShotHitSec = harm.shotHitSec;
        if (!harm.byShot) a_f.sidestepFollow = FollowShare(a_foe, a_t.sidestepStep);
        a_f.sidestepRoom = RoomShare(a_s.sidestepRoom, a_t.sidestepStep);
        a_f.sidestepShots = ShotsToDown(a_s.self, a_foe);
        for (const auto& f : a_s.foes) if (OnHim(f, a_s.self) && Coming(HarmOf(a_s, f, a_t))) ++a_f.sidestepFoes;
        a_f.sidestepFriend = FriendNear(a_s, a_foe);
        a_f.sidestepMissed = a_foe.sidestepMissed;
        a_f.hardCooldownSec = (std::max)(0.0f, Prune::Finite(a_t.sidestepCooldownSec, 0.0f));
    }
}
