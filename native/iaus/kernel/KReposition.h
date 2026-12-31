#pragma once
// native/iaus/kernel/KReposition.h -- the PURE questions behind IAUS's short moves (the spell range, the close-spell rule, the back-off need, the
// hidden step, the blade reach readers) in the KERNEL SUBSET (GPU slice G4c1, Docs/research/2026-12/gpu-sim-plan.md 4 and 8; marth 2026-12-16,
// option A: one text, templated over the snapshot type).
// MOVED, NOT REWRITTEN from iaus/Reposition.h (whose header still says what each move is for). The namespace stays Iaus::Reposition and every
// name is kept, so every caller (Generate.cpp, IausSource.cpp, RangeApproach.cpp, the harness, the sim) is unchanged; iaus/Reposition.h includes
// this file. What reads a Snapshot / Book / SpellEntry / Combatant is a TEMPLATE over that type, constrained by its contract (kernel/KSnap.h): the
// DLL, the harness and the CPU sim instantiate it with their real structs (no copy: the very text that ran before), a GPU build with the views.
// The only spelling changes: MFO_HD; std::isfinite -> K::IsFinite (G3), std::fabs -> K::Abs (G4a: fabsf's bits), std::clamp -> Prune::ClampStd
// (G4a; lo <= hi at every call here); a loop's `const Combatant&` / `const SpellEntry&` -> `const auto&`; a returned or local `const SpellEntry*`
// / `const Combatant*` -> the snapshot type's own element (Kernel::EntryOf / ActorOf).
// TO CHANGE a move's rule: here (the one text). TO READ another member: kernel/KSnap.h's contract first.
// The knobs kPressCount, kCloseSlack and kMinimumFrac live here now (tools/iaus_sim/const_probe.sh maps them to this file).
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KEstimate.h"
#include "iaus/kernel/KPrune.h"
#include "iaus/kernel/KReach.h"   // ReachBook::CentreReach: the one reach formula (marth 2026-11-17)
#include "iaus/kernel/KSnap.h"
#include "iaus/kernel/KWorth.h"   // DeathWinFloor: the survival signal the close-spell rule reuses

#include <algorithm>   // std::max: constexpr, so host and device
#include <cstdint>

namespace MFO::Iaus::Reposition {

    // Candidate::form of the two families, so the engine side knows which H3 run to start (scheduler/IausSource.cpp passes it as the
    // act.disengage parameter; cast/Fire.cpp -> Concealment::Begin). 0 stays the hide run / flee of Family::Disengage. NOT FormIDs. 3 is KSidestep.h's.
    inline constexpr std::uint32_t kBackOffForm = 1;
    inline constexpr std::uint32_t kStepForm = 2;

    // ── H4: the spell's range (marth: "Near the furthest range an equipped spell will work, but will move to range for touch or
    // cone spells automatically"; Docs/research/2026-11/class-build-plan.md H4) ──────────────────────────────────────────────
    //   touch                      the melee reach x0.8 (a touch spell is a swing's length)
    //   concentration (a cone)     the spell's range x0.8 (a stream that falls off, so inside the range, not at its edge); a stream that
//                              out-ranges melee (reach >= StrikeDistance) also has the aimed spell's minimum (0.4 of desired)
    //   Self-delivered blast       its own area x0.8 (he stands in it: the foe must be inside)
    //   aimed / target actor       the furthest range at which it works x0.9
    //   target location            its range (runes and bursts are no IAUS candidate: Prune::IsPlacement; a summon is, and takes no range)
    // `desired` = the distance to fight at (0 = the record gives none: no range is kept). `minimum` = the distance under which a foe
    // that has to close is too near for him to keep casting at it: only a spell that is cast from AFAR has one (an aimed or
    // target-actor spell, or a concentration spell that out-ranges melee); a touch / cone / self-area spell WANTS the foe near. CHOSEN: 0.4 of the
    // desired distance (the sim tunes it).
    inline constexpr float kCloseSlack = 1.15f;      // the range veto's own slack (Catalogue.cpp RangeSpell): beyond desired x this he closes
    inline constexpr float kMinimumFrac = 0.4f;
    struct Range {
        float desired = 0.0f;
        float minimum = 0.0f;
        [[nodiscard]] MFO_HD bool Known() const { return desired > 0.0f; }
    };
    template <Kernel::SpellEntryContract E>
    [[nodiscard]] MFO_HD inline Range SpellRange(const E& a_e, float a_meleeReach) {
        Range r;
        const auto fin = [](float v) { return K::IsFinite(v) && v > 0.0f ? v : 0.0f; };
        if (a_e.touch) { r.desired = 0.8f * fin(a_meleeReach); return r; }
        if (a_e.selfDelivery) { r.desired = 0.8f * fin(a_e.FoeUnits()); return r; }   // no area = no range to keep
        const float reach = fin(a_e.reach);
        if (!(reach > 0.0f)) return r;
        // A concentration stream whose range is beyond a foe's strike distance (Frostbite: marth 2026-11-13, "Frostbite range is out of melee")
        // is a RANGED spell like any aimed one: it keeps 0.8 x reach and gets the same minimum fraction of that distance. One whose
        // reach is inside the strike distance is a close spell (CloseSpell below) and keeps no minimum.
        if (a_e.concentration) {
            r.desired = 0.8f * reach;
            if (reach >= Estimate::StrikeDistance(a_meleeReach)) r.minimum = kMinimumFrac * r.desired;
            return r;
        }
        r.desired = 0.9f * reach;
        r.minimum = kMinimumFrac * r.desired;
        return r;
    }

    // ── THE CLOSE-SPELL RULE (marth 2026-11-13: "He shouldn't pick a close spell until he knows he can survive getting close") ───────────
    // A CLOSE spell is one he must stand within a foe's strike distance to use: a touch spell, or any spell (a concentration stream
    // included: Flames is close, Frostbite is not, marth 2026-11-13 "Frostbite range is out of melee") whose real range is under Estimate::StrikeDistance (two swing reaches: the same "a foe can hurt him here" distance IncomingOn
    // and the Mercenary's press count use; the ONE threshold, derived from the data, no new constant). A casting class does not pick one
    // (Generate::Casts) unless he SURVIVES closing: the time to live under EVERY foe that targets him (the Retreat family's threat TTL,
    // Estimate::ThreatOn) leaves the cannot-win floor of the worth rule at zero (ConsumableWorth.h DeathWinFloor: the very line the
    // potions use for "he cannot win by the numbers"). Nothing targets him = it passes (the TTL is unknown, the floor 0).
    template <Kernel::SpellEntryContract E>
    [[nodiscard]] MFO_HD inline bool CloseSpell(const E& a_e, float a_meleeReach) {
        if (a_e.touch) return true;
        const float reach = a_e.selfDelivery ? a_e.FoeUnits() : a_e.reach;
        return K::IsFinite(reach) && reach > 0.0f && reach < Estimate::StrikeDistance(a_meleeReach);
    }
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline bool SurvivesClosing(const S& a_s, const WorthTable& a_w) {
        return DeathWinFloor(Estimate::Ttl(a_s.self.hp, Estimate::ThreatOn(a_s, a_s.self)), a_w) <= 0.0f;
    }

    // 11-17b: the same survival test for ANY party member (a heal's recipient), under every foe that targets HIM (Estimate::ThreatOn), and "a foe can hurt
    // him here": a foe that has to close stands within the strike distance, or any other foe has him as its target.
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool SurvivesNear(const S& a_s, const C& a_who, const WorthTable& a_w) {
        return DeathWinFloor(Estimate::Ttl(a_who.hp, Estimate::ThreatOn(a_s, a_who)), a_w) <= 0.0f;
    }
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool FoeCanHurtHere(const S& a_s, const C& a_who) {
        const float strike = Estimate::StrikeDistance(a_s);
        for (const auto& f : a_s.foes) {
            if (f.paralysed || f.fleeing) continue;
            if (Estimate::MustClose(f) ? Estimate::Apart(f, a_who) <= strike : (f.targetId != 0 && f.targetId == a_who.id)) return true;
        }
        return false;
    }

    // Does the book keep an offense / control spell that is NOT close (the fallback the close-spell rule needs)?
    template <Kernel::BookContract B>
    [[nodiscard]] MFO_HD inline bool HasFarOffense(const B& a_book, float a_meleeReach) {
        for (const auto& e : a_book.entries) {
            if (e.source != SpellSource::Spell || e.drop != Prune::Drop::Keep) continue;
            if (e.nature != Prune::Nature::Offense && e.nature != Prune::Nature::Control) continue;
            if (!CloseSpell(e, a_meleeReach)) return true;
        }
        return false;
    }

    // The entry of a spell in his hand (a form of the book), an offense / control spell that is kept; nullptr when none.
    template <Kernel::BookContract B>
    [[nodiscard]] MFO_HD inline const Kernel::EntryOf<B>* ScoreableEntry(const B& a_book, std::uint32_t a_form) {
        if (a_form == 0) return nullptr;
        for (const auto& e : a_book.entries)
            if (e.source == SpellSource::Spell && e.form == a_form &&
                (e.nature == Prune::Nature::Offense || e.nature == Prune::Nature::Control) && e.drop == Prune::Drop::Keep)
                return &e;
        return nullptr;
    }
    // The entry of the spell in his hand (Snapshot::equippedSpell); nullptr when none.
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline const Kernel::EntryOf<Kernel::BookOf<S>>* EquippedEntry(const S& a_s) { return ScoreableEntry(a_s.book, a_s.equippedSpell); }

    // ── Q-I-2 (marth 2026-11-12): "shortest range of equipped distance type. If mismatched types (touch, and one distance), it
    // shouldnt happen unless a touch spell is really one of the best choices, then have him get in and out quick" ───────────────
    // The range he fights at comes from BOTH hands (equippedSpell = right else left, equippedSpellOther = the other hand when it holds a
    // different spell): among the IAUS-scoreable spells with a known range, the SHORTEST of the same delivery type (touch, or distance =
    // aimed / target actor / concentration / self-blast). With both types in his hands (`mixed`) the range follows the DISTANCE spell,
    // unless the touch spell is the cast IAUS chose on its last decision (Snapshot::chosenCast, marth: touch range only when the touch
    // spell is the CHOSEN cast) and was not cast within kTouchSpentSec (Snapshot::touchSpent): then he closes for the touch cast; right after it the range is the distance spell's again and the back-off
    // (MageBackOffNeed, the H3 run) takes him out to it.
    inline constexpr float kTouchSpentSec = 3.0f;    // CHOSEN (the sim tunes it): how long after a touch cast he is "backing out"
    struct HandRange {
        Range range;                                // the range to keep (touch range = the melee reach x0.8, no minimum)
        bool  mixed = false;                        // touch and distance spells in his hands together
        bool  touchChosen = false;                  // mixed, and the range is the touch spell's
        std::uint32_t touchForm = 0;                // the touch spell of his hands (the shortest), 0 = none
    };
    // a_closeOk (the close-spell rule): false = a CLOSE spell is one he may not pick now, so it sets no range and no minimum; the range then
    // comes from his other hand's spell, else the longest-ranged kept offense / control spell of the book (the mage back-off minimum is
    // taken from his ranged spells, never zeroed by a stream he may not use). The default keeps every existing caller's answer.
    template <Kernel::BookContract B>
    [[nodiscard]] MFO_HD inline HandRange HandsRange(const B& a_book, std::uint32_t a_right, std::uint32_t a_other, float a_meleeReach,
                                              bool a_touchSpent, std::uint32_t a_chosenCast, bool a_closeOk = true) {
        HandRange h;
        // marth 2026-11-13 ("refuse the dagger, not frostbite"): the rule only bites when he has a non-close offense / control spell to
        // fall back to; a book of close spells alone keeps them (a_closeOk is then ignored).
        if (!a_closeOk && !HasFarOffense(a_book, a_meleeReach)) a_closeOk = true;
        Range touch, dist;
        const Kernel::EntryOf<B>* tEntry = nullptr;
        const Kernel::EntryOf<B>* dEntry = nullptr;
        const std::uint32_t forms[2] = { a_right, a_other == a_right ? 0u : a_other };   // the same spell in both hands counts once
        for (const std::uint32_t form : forms) {
            if (form == 0) continue;
            const auto* e = ScoreableEntry(a_book, form);
            if (!e) continue;
            if (!a_closeOk && CloseSpell(*e, a_meleeReach)) continue;
            const Range r = SpellRange(*e, a_meleeReach);
            if (!r.Known()) continue;
            if (e->touch) { if (!tEntry || r.desired < touch.desired) { touch = r; tEntry = e; } }
            else          { if (!dEntry || r.desired < dist.desired)  { dist = r;  dEntry = e; } }
        }
        if (!a_closeOk && !tEntry && !dEntry) {   // nothing usable in his hands: the book's longest ranged spell sets the range to keep
            for (const auto& e : a_book.entries) {
                if (e.source != SpellSource::Spell || e.drop != Prune::Drop::Keep) continue;
                if (e.nature != Prune::Nature::Offense && e.nature != Prune::Nature::Control) continue;
                if (CloseSpell(e, a_meleeReach)) continue;
                const Range r = SpellRange(e, a_meleeReach);
                if (r.Known() && r.desired > dist.desired) { dist = r; dEntry = &e; }
            }
        }
        h.touchForm = tEntry ? tEntry->form : 0u;
        h.mixed = tEntry && dEntry;
        if (!h.mixed) { h.range = tEntry ? touch : dist; return h; }
        h.touchChosen = !a_touchSpent && a_chosenCast != 0 && a_chosenCast == tEntry->form;
        h.range = h.touchChosen ? touch : dist;
        return h;
    }
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline HandRange HandsRange(const S& a_s) {
        return HandsRange(a_s.book, a_s.equippedSpell, a_s.equippedSpellOther, a_s.meleeReach, a_s.touchSpent, a_s.chosenCast);
    }
    // The game's answer with the close-spell rule applied (a_closeOk = SurvivesClosing for a casting class; the caller says which class).
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline HandRange HandsRange(const S& a_s, bool a_closeOk) {
        return HandsRange(a_s.book, a_s.equippedSpell, a_s.equippedSpellOther, a_s.meleeReach, a_s.touchSpent, a_s.chosenCast, a_closeOk);
    }

    // His hands hold spells or nothing (no weapon drawn, or a staff): the SPELL PHASE of a mage or a hybrid.
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline bool SpellPhase(const S& a_s) {
        return a_s.drawn == PostureKind::None || a_s.drawn == PostureKind::Staff;
    }

    // 11-17 A3: THE ONE READER of "this foe is inside the weapon in his hands' range" for a foe past the chase cap. Only a bow / crossbow has a range
    // that outruns the cap (a melee swing or a spell never does: those keep the cap / their own reach). a_bowRange = Tuning::bowWeaponRange.
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline bool InWeaponRange(const S& a_s, float a_dist, float a_bowRange) {
        return a_s.drawn == PostureKind::Bow && K::IsFinite(a_dist) && a_dist <= (std::max)(0.0f, Prune::Finite(a_bowRange, 0.0f));
    }

    // 11-17b (field Adelinda): THE ONE READER of "sight is held" for the occluded approach (scheduler/IausSource.cpp files it, the harness checks it). A foe is
    // ELIGIBLE for the approach unless it is kept past the chase cap outside his weapon's range (noApproach). Keyed on the foe he is ON (Snapshot::currentTargetId, when it
    // is a listed eligible foe): its own sight verdict decides. With no listed target, sight is held by a Visible foe he could SHOOT: inside his bow's reach when a bow is
    // drawn, any Visible foe otherwise. (The old rule: ANY Visible foe held it, so a visible foe past her bow while the pinned one sat behind a wall kept her standing.)
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool ApproachEligible(const S& a_s, const C& a_f, float a_bowRange) {
        return !a_f.noApproach || InWeaponRange(a_s, a_f.dist, a_bowRange);
    }
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline const Kernel::ActorOf<S>* PinnedFoe(const S& a_s, float a_bowRange) {
        if (a_s.currentTargetId == 0) return nullptr;
        for (const auto& f : a_s.foes)
            if (f.id == a_s.currentTargetId && ApproachEligible(a_s, f, a_bowRange)) return &f;
        return nullptr;
    }
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline bool SightHeld(const S& a_s, float a_bowRange) {
        if (const auto* pin = PinnedFoe(a_s, a_bowRange)) return pin->sight == Sight::Visible;
        for (const auto& f : a_s.foes) {
            if (f.sight != Sight::Visible || !ApproachEligible(a_s, f, a_bowRange)) continue;
            if (a_s.drawn != PostureKind::Bow || InWeaponRange(a_s, f.dist, a_bowRange)) return true;
        }
        return false;
    }

    // 11-17 field (Cicero swung at a foe above him through a wall while a reachable one stood by): a melee blade cannot hurt this foe NOW. The
    // engine's airborne test (outOfMeleeReach, CombatSense::OutOfMeleeReach) OR a foe beyond the vertical reach line (OutOfVerticalReach, the same
    // line CombatSense uses: the lower body's height + the melee reach), whether or not his own ray sees it (a tower top is visible from below). ONE reader; the generator uses it to prefer a reachable foe. Melee / silver drawn only.
    // THE vertical reach line, shared with CombatSense::OutOfMeleeReach (which calls it): the taller of the two bodies is not used, the LOWER
    // one's height: his own when the foe is above him, the foe's when below, plus the melee reach (+ a_slack). a_dz = foe z - self z.
    [[nodiscard]] MFO_HD inline bool OutOfVerticalReach(float a_dz, float a_selfH, float a_foeH, float a_reach, float a_slack = 0.0f) {
        const float h = a_dz >= 0.0f ? a_selfH : a_foeH;
        return K::Abs(a_dz) > h + a_reach + a_slack;
    }
    // THE blade reach readers (marth 2026-11-17 "Edge reach + split uses"), centre to centre for THIS foe: the learned edge reach + his
    // radius, else fMeleeReach (iaus/ReachBook.h CentreReach, the one formula). BladeReach = one blow, no lunge (the height line,
    // StrikeReady); ComboReach = the sequence he would start (the attack's range test, the swing gate).
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float BladeReach(const S& a_s, const C& a_foe) {
        return ReachBook::CentreReach(Prune::Finite(a_s.weaponEdge, 0.0f), Prune::Finite(a_s.comboEdge, 0.0f), ReachBook::Use::Blow,
                                      Prune::Finite(a_foe.bodyRadius, 0.0f), Prune::Finite(a_s.meleeReach, 0.0f));
    }
    // The HEIGHT line's reach: the one-blow edge value + a humanoid radius (kRefRadius), NOT the foe's: how high a blade reaches does
    // not grow with the width of what is up there, so a dragon 450 up stays out of reach (marth 2026-11-17).
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline float HeightReach(const S& a_s) {
        return ReachBook::CentreReach(Prune::Finite(a_s.weaponEdge, 0.0f), Prune::Finite(a_s.comboEdge, 0.0f), ReachBook::Use::Blow,
                                      0.0f, Prune::Finite(a_s.meleeReach, 0.0f));
    }
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float ComboReach(const S& a_s, const C& a_foe) {
        return ReachBook::CentreReach(Prune::Finite(a_s.weaponEdge, 0.0f), Prune::Finite(a_s.comboEdge, 0.0f), ReachBook::Use::Combo,
                                      Prune::Finite(a_foe.bodyRadius, 0.0f), Prune::Finite(a_s.meleeReach, 0.0f));
    }
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool MeleeUnreachableNow(const S& a_s, const C& a_foe) {
        if (!(a_s.drawn == PostureKind::Melee || a_s.drawn == PostureKind::Silver)) return false;
        if (a_foe.outOfMeleeReach) return true;
        constexpr float kNominalH = 120.0f;   // CombatSense::kNominalBodyHeight
        const float dz = Prune::Finite(a_foe.z, 0.0f) - Prune::Finite(a_s.self.z, 0.0f);
        const float sh = a_s.self.bodyHeight > 0.0f ? a_s.self.bodyHeight : kNominalH;
        const float fh = a_foe.bodyHeight > 0.0f ? a_foe.bodyHeight : kNominalH;
        return OutOfVerticalReach(dz, sh, fh, HeightReach(a_s));   // visible or not: the engine swings at the air either way
        // (the occluded-on-another-level case is a subset of the vertical line, so it needs no clause of its own)
    }

    // The foe he fights the spell at: his current target if it is a listed foe, else the nearest one that is not fleeing or paralysed.
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline const Kernel::ActorOf<S>* RangeFoe(const S& a_s) {
        const Kernel::ActorOf<S>* near = nullptr;
        for (const auto& f : a_s.foes) {
            if (f.noApproach) continue;   // past the chase cap: the spell range close never walks to it
            if (f.paralysed || f.fleeing || !K::IsFinite(f.dist) || !(f.hpMax > 0.0f)) continue;
            if (a_s.currentTargetId != 0 && f.id == a_s.currentTargetId) return &f;
            if (!near || f.dist < near->dist) near = &f;
        }
        return near;
    }

    // The CLOSING half. RangeToHold: the foe the spell in his hand is cast at and R = the distance to hold it inside (his hands hold spells, a
    // casting class, a spell with a range, a foe). `far` = the foe stands beyond desired x kCloseSlack, which is when a NEW close is filed; a
    // standing close is refreshed on every lap RangeToHold answers true (the claim is a bound, "stay inside R", so inside it costs nothing).
    // Pure: the engine side (apmf/RangeApproach.cpp) files ch.24 with it.
    struct Close {
        std::uint32_t foe = 0;
        float         radius = 0.0f;
        bool          far = false;
    };
    // a_closeOk: Generated::closeRefusing's answer inverted (the ONE source of truth for "a close spell is refused now": Generate.cpp
    // CanCastOffense-based, affordable / castable aware). Default true = no spell is refused (the sim, the harness, a non-casting class).
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline bool RangeToHold(const S& a_s, const ClassGate& a_g, Close& a_out, bool a_closeOk = true) {
        if (!SpellPhase(a_s) || (a_g.resolved && !a_g.spellsOnClass)) return false;
        const Kernel::ActorOf<S>* foe = RangeFoe(a_s);
        if (!foe) return false;
        const Range r = HandsRange(a_s, a_closeOk).range;   // Q-I-2: the shortest range of the equipped spells of one delivery type; a close spell he may not pick sets none
        if (!r.Known()) return false;
        a_out.foe = foe->id;
        a_out.radius = r.desired;
        a_out.far = foe->dist > r.desired * kCloseSlack;
        return true;
    }

    // ── The back-off need (Cons::BackOffNeed's input, 0..1; 0 = no reason) ───────────────────────────────────────────────────
    // A MAGE (spell phase, a casting class, a spell with a minimum in hand): a foe that has to close and has him as its target stands
    // inside the minimum. The need is how far inside (at the foe's feet = 1).
    // Q-I-2: with a touch spell and a distance spell in his hands and the distance spell's range kept, a foe inside the minimum is a reason
    // to back out whether or not it has him as its target when he has just cast the touch spell (Snapshot::touchSpent): "in and out quick".
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline float MageBackOffNeed(const S& a_s, const ClassGate& a_g, bool a_closeOk = true) {
        if (!SpellPhase(a_s) || (a_g.resolved && !a_g.spellsOnClass)) return 0.0f;
        const HandRange hr = HandsRange(a_s, a_closeOk);   // the minimum comes from his RANGED spells (close-spell rule)
        const Range& r = hr.range;
        if (!(r.minimum > 0.0f)) return 0.0f;
        const bool backingOut = hr.mixed && a_s.touchSpent;
        float need = 0.0f;
        for (const auto& f : a_s.foes) {
            if (f.paralysed || f.fleeing) continue;
            const bool presses = f.targetId != 0 && f.targetId == a_s.self.id && Estimate::MustClose(f);
            if (!presses && !backingOut) continue;
            if (!K::IsFinite(f.dist) || !(f.dist < r.minimum)) continue;
            need = (std::max)(need, Prune::ClampStd(1.0f - f.dist / r.minimum, 0.0f, 1.0f));
        }
        return need;
    }

    // The MERCENARY (Q-T2-3: "backs off when two foes press, then darts in again"): foes that have him as their target and stand inside
    // striking distance. Two press him = 0.6, three 0.8, four or more 1.0 (CHOSEN, tuned in the sim). One foe is a duel: no back-off.
    inline constexpr int   kPressCount = 2;
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline int PressingFoes(const S& a_s) {
        const float strike = Estimate::StrikeDistance(a_s);
        int n = 0;
        for (const auto& f : a_s.foes) {
            if (f.paralysed || f.fleeing || f.targetId == 0 || f.targetId != a_s.self.id) continue;
            if (K::IsFinite(f.dist) && f.dist <= strike) ++n;
        }
        return n;
    }
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline float PressedBackOffNeed(const S& a_s, const ClassGate& a_g) {
        if (!a_g.backOffPressed) return 0.0f;
        const int n = PressingFoes(a_s);
        if (n < kPressCount) return 0.0f;
        return K::Min(1.0f, 0.6f + 0.2f * static_cast<float>(n - kPressCount));
    }
    // The larger of the two reasons (a Mercenary is never in the spell phase, a mage is never a Mercenary; the max is for a class
    // that is both one day).
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline float BackOffNeed(const S& a_s, const ClassGate& a_g, bool a_closeOk = true) {
        return (std::max)(MageBackOffNeed(a_s, a_g, a_closeOk), PressedBackOffNeed(a_s, a_g));
    }

    // ── G18: the hidden step ─────────────────────────────────────────────────────────────────────────────────────────────────
    // An unaware foe he could strike NOW: melee, inside the swing reach and not airborne beyond it; bow, in his own ray and inside the
    // chase cap. A caster's posture (None / Staff) never strikes. (Moved here from Generate.cpp so the gather and the generator ask the
    // same question; Generate's Ctx::StrikeReady calls it.)
    template <Kernel::SnapContract S, Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool StrikeReady(const S& a_s, const C& a_foe) {
        if (a_foe.detectsMe != Tri::No || !K::IsFinite(a_foe.dist)) return false;
        if (a_s.drawn == PostureKind::Melee || a_s.drawn == PostureKind::Silver)
            return !a_foe.outOfMeleeReach && a_foe.dist <= (std::max)(0.0f, BladeReach(a_s, a_foe));
        if (a_s.drawn == PostureKind::Bow)
            return a_foe.sight == Sight::Visible && a_foe.dist <= (std::max)(0.0f, Prune::Finite(a_s.chaseCap, 0.0f));
        return false;
    }
    // The foe the step is for: the nearest foe the engine says does not detect him, while every listed foe is unaware and none of them
    // can be struck now (the hold row's own condition), with a weapon drawn that strikes (melee / silver / bow). nullptr = no step wanted.
    // The caller has already established that he SNEAKS and that the hold road exists (Snapshot::hideRoad, selfSneaking).
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline const Kernel::ActorOf<S>* StepTarget(const S& a_s) {
        if (!(a_s.drawn == PostureKind::Melee || a_s.drawn == PostureKind::Silver || a_s.drawn == PostureKind::Bow)) return nullptr;
        if (!a_s.selfSneaking || !a_s.hideRoad) return nullptr;
        const Kernel::ActorOf<S>* best = nullptr;
        for (const auto& f : a_s.foes) {
            if (!(f.hpMax > 0.0f)) continue;
            if (f.detectsMe != Tri::No) return nullptr;      // a foe has him, or the engine has no verdict: not hidden from every foe
            if (StrikeReady(a_s, f)) return nullptr;         // a blow is ready: the blow, not a step
            if (f.paralysed || f.fleeing || !K::IsFinite(f.dist)) continue;
            if (!best || f.dist < best->dist) best = &f;
        }
        return best;
    }
}
