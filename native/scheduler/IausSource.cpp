// scheduler/IausSource.cpp -- the IAUS ChoiceSource and its lifecycle (contract in scheduler/IausSource.h).
// IAUS card I6. Runs on the AddTask job worker inside Scheduler::Tick (#4). LandingCrew's idea (iaus/Core.h).
#include "PCH.h"
#include "scheduler/IausSource.h"
#include "scheduler/Scheduler_internal.h"   // g_recent, g_proposedTarget, g_retreatHealLog (the scan's own maps)

#include "CasterConsent.h"
#include "ComposedCast.h"
#include "Config.h"
#include "Followers.h"
#include "Loadout.h"
#include "Targeting.h"
#include "Vocabulary.h"
#include "selftest/SelfTest.h"   // dev builds only: IausFamilyMask / RunNote (the run.* tests)
#include "apmf/APMFBridge.h"
#include "Concealment.h"   // card G3: the hide run is released with the running decision
#include "classes/Classes.h"   // batch I item 2: the Thief's free entry is spent by his first blow
#include "iaus/ClassCurves.h"   // per-class curve rows (Q-class-curves)
#include "iaus/Reposition.h"   // batch I H4: the spell range
#include "cast/Actuation.h"
#include "iaus/AreaCensus.h"   // AreaOpenFor
#include "iaus/SpellBook.h"
#include "logistics/PotionFx.h"   // feat/consumables: ConfirmDrinks

#include <algorithm>
#include <format>
#include <unordered_map>

namespace MFO::Scheduler {

    namespace {

        using Iaus::Family;
        using Iaus::PostureKind;
        namespace MC = APMFBridge::MoveClaim;   // the ch.24 precedence table (apmf/MoveClaim.h)

        // The class profile: his class's row of iaus/ClassCurves.h (ruling Q-class-curves), cached per class, never built per tick.
        // The shipped rows override nothing, so every follower still scores with the uncustomised catalogue until the sim fills a row.
        // (Card I8's weight derivation, BumpRow, is not wired: it changes scores; see MAP.md.)
        const Iaus::Profile& ProfileOf(const Iaus::ClassGate& a_gate) {
            return Iaus::ClassCurves::ProfileFor(a_gate.curveClass);
        }

        // Log channels for Engine::Paced.
        constexpr std::uint8_t kChanDescribe = 0;   // [iaus-gen]: what was generated
        constexpr std::uint8_t kChanNoBook   = 1;   // [iaus] no fresh spell book
        constexpr std::uint8_t kChanStaff    = 2;   // [iaus] staff posture has no equip road
        constexpr std::uint8_t kChanBuffPotion = 3;   // [iaus] buff-potion: one line per pick, paced
        constexpr double       kDescribeSec  = 10.0;
        constexpr double       kBuffLogSec   = 5.0;   // at most one buff-potion line per follower per 5 s (a refused drink repeats every lap)

        // PASSIVE LOG (feat/buff-potions): the pick of a buff potion, the effect it is for and WHY (the facts its considerations read), and
        // how the drink went. Reads the candidate and the snapshot's kit only; nothing is mutated.
        void LogBuffPick(RE::FormID a_actor, const Iaus::Kit& a_kit, const Iaus::Candidate& a_c, const Actuation::Outcome& a_out) {
            const std::size_t ki = a_c.f.buffKind;
            if (ki >= Iaus::kBuffKinds) return;
            const auto kind = static_cast<Iaus::BuffKind>(ki);
            const Iaus::PotionBuff& p = Iaus::KitBuffOf(a_kit, ki, a_c.form);   // a FortifySkill candidate is one skill line's (review N2)
            std::string why;
            if (Iaus::IsResist(kind)) why = std::format("{:.0f}% of the foes (a foe on him counts double) hit with the element it resists", a_c.f.buffThreat * 100.0f);
            else if (Iaus::IsRegen(kind)) why = std::format("the resource is at {:.0f}%", a_c.f.buffRegenPct * 100.0f);
            else if (Iaus::IsFortify(kind)) why = std::format("fight opener, {:.1f} s into the fight", a_c.f.combatSec);
            else if (kind == Iaus::BuffKind::Invisibility) why = "stealth intent (he sneaks or his class sneaks)";
            spdlog::info("[iaus] buff-potion {:08X} drinks '{}' ({:08X}) for {}: magnitude {:.0f} for {:.0f} s, {} carried ({} potions of that type), why: {} -> {}{}{}",
                         a_actor, p.name.empty() ? "?" : p.name, a_c.form, Iaus::BuffName(kind), p.magnitude, p.duration, p.count, a_kit.buffTypes.Of(kind, p.av), why,
                         a_out.result == Actuation::Result::Fired ? "drink issued" : "not drunk", a_out.reason.empty() ? "" : ": ", a_out.reason);
        }

        [[nodiscard]] bool IsCastFamily(Family a_f) {
            // The families that hold a hand and a claim. A summon holds them only on the claim road (AmendScan asks Actuation::SummonHoldsCastChannel).
            return a_f == Family::CastOffense || a_f == Family::CastControl || a_f == Family::CastHeal ||
                   a_f == Family::CastBuff || a_f == Family::CastWard || a_f == Family::CastSummon;
        }

        [[nodiscard]] RE::ActorHandle HandleOf(RE::FormID a_actor) {
            auto* a = a_actor ? RE::TESForm::LookupByID<RE::Actor>(a_actor) : nullptr;
            return a ? a->GetHandle() : RE::ActorHandle{};
        }

        // PASSIVE PROBE (design fact 8, principle 5): the player's currentCombatTarget has never been shown to be
        // POPULATED in a fight. IAUS reads it (companion_target and the focus relevance, the player's part), so count what the
        // gather saw and say so every 10 s while any IAUS follower is being served. Worker-only counters; a
        // count that straddles a load is one mixed line, nothing else reads them.
        struct PlayerTargetProbe {
            std::uint32_t set = 0, unset = 0;
            double        lastLog = -1.0e300;
            RE::FormID    lastTarget = 0;
            RE::FormID    lastNonFoe = 0;   // a non-zero player target that was not a foe (an ally), for the line
        } g_ptProbe;

        void ProbePlayerTarget(const Iaus::Snapshot& a_snap, double a_now) {
            // Count only a target that is one of the snapshot's foes: the field showed the player's target set to an
            // ALLY (a teammate), which is not input to player_target.
            std::uint32_t target = 0;
            for (const auto& a : a_snap.allies) if (a.isPlayer) { target = a.targetId; break; }
            bool isFoe = false;
            if (target != 0)
                for (const auto& f : a_snap.foes) if (f.id == target) { isFoe = true; break; }
            if (isFoe) { ++g_ptProbe.set; g_ptProbe.lastTarget = target; }
            else {
                ++g_ptProbe.unset;
                if (target != 0) g_ptProbe.lastNonFoe = target;
            }
            if (a_now - g_ptProbe.lastLog < 10.0) return;
            g_ptProbe.lastLog = a_now;
            auto* pc = RE::PlayerCharacter::GetSingleton();
            std::string who = "none";
            if (g_ptProbe.lastTarget != 0) {
                auto* t = RE::TESForm::LookupByID<RE::Actor>(g_ptProbe.lastTarget);
                who = std::format("{} ({:08X})", t && t->GetName() ? t->GetName() : "?", g_ptProbe.lastTarget);
            } else if (g_ptProbe.lastNonFoe != 0) {
                auto* t = RE::TESForm::LookupByID<RE::Actor>(g_ptProbe.lastNonFoe);
                who = std::format("{} ({:08X}) not a foe{}", t && t->GetName() ? t->GetName() : "?", g_ptProbe.lastNonFoe,
                                  t && (t->IsPlayerTeammate() || t->IsPlayerRef()) ? " (ally)" : "");
            }
            spdlog::info("[iaus-probe] player currentCombatTarget: set on {} of {} IAUS laps since the last line (last "
                         "seen: {}); player IsInCombat={}. If it stays 0 in a real fight the companion_target "
                         "consideration and the focus have no input from the player.",
                         g_ptProbe.set, g_ptProbe.set + g_ptProbe.unset, who, pc && pc->IsInCombat() ? 1 : 0);
            g_ptProbe.set = g_ptProbe.unset = 0;
            g_ptProbe.lastTarget = 0;
            g_ptProbe.lastNonFoe = 0;
        }

        const char* PostureOpcode(PostureKind a_k) {
            switch (a_k) {
            case PostureKind::Melee:  return Vocab::kActEquipMelee;
            case PostureKind::Bow:    return Vocab::kActEquipRanged;
            case PostureKind::Silver: return Vocab::kActEquipSilver;
            case PostureKind::Staff:  // no act.equip_staff exists (Actuation::EquipWeapon's ranged category is bow / crossbow)
            case PostureKind::None:   break;
            }
            return nullptr;
        }

        // H4 (batch I item 1, marth: "use spell appropriate range automatically. Near the furthest range an equipped spell will work, but will
        // move to range for touch or cone spells automatically"): the CLOSING half. A caster in the spell phase, with a ranged spell in his
        // hand, gets a ch.24 approach to the foe he casts at bounded by the range MFO derives from the spell (iaus/Reposition.h SpellRange);
        // a new one is filed only when the foe stands beyond that range, a standing one is refreshed every lap. Keeping BACK is the BackOff
        // family (H3). [Debug] bIausSpellRange (default ON: ch.24 on a foe is field-proven for healers). The claim is MFO's own and is not
        // a pick of the IAUS: it never costs a lap and names no action.
        void ServiceSpellRange(RE::FormID a_id, const Iaus::Snapshot& a_snap, const Iaus::ClassGate& a_gate, bool a_closeOk) {
            if (!Config::g_iausSpellRange.load(std::memory_order_relaxed) || !APMFBridge::RangeCloseSupported()) return;
            if (!Iaus::Reposition::SpellPhase(a_snap)) { APMFBridge::ReleaseRangeClose(a_id, "his hands hold a weapon, not a spell"); return; }
            Iaus::Reposition::Close c;
            if (!Iaus::Reposition::RangeToHold(a_snap, a_gate, c, a_closeOk)) return;   // the stale timer ends a claim nobody refreshes
            APMFBridge::ServiceRangeClose(a_id, c.foe, c.radius, c.far);
        }

        // The foe the occluded approach would pin, or null when it files nothing: not a melee-only follower, every listed foe reads Occluded,
        // and a foe resolves (the current combat target if it is a listed foe, else the target of the attack / offense candidate).
        // A pure read of the snapshot, so the lap's ordering (SIGHT WINS) and the filing itself decide on the same state.
        // 11-17 A3 / field: a foe kept past the chase cap (noApproach) is walked to for SIGHT only when it is inside his bow's range (the shot he
        // cannot take for want of a line); a foe kept only because it targets him is a threat read, never a destination.
        [[nodiscard]] bool ApproachEligible(const Iaus::Snapshot& a_s, const Iaus::Combatant& a_f) {
            return Iaus::Reposition::ApproachEligible(a_s, a_f, Iaus::DefaultTuning().bowWeaponRange);
        }

        // A blade (Melee / Silver drawn) with at least one approach-eligible foe, every one of which he cannot strike from where he stands
        // (Reposition::MeleeUnreachableNow: above / below the vertical reach line, visible or not, or occluded on another level). The
        // sight verdict does not matter then: the engine swings at the air instead of pathing, so the approach is the road to him.
        [[nodiscard]] bool BladeAllUnreachable(const Iaus::Snapshot& a_s) {
            if (!(a_s.drawn == Iaus::PostureKind::Melee || a_s.drawn == Iaus::PostureKind::Silver)) return false;
            bool any = false;
            for (const auto& f : a_s.foes) {
                if (!ApproachEligible(a_s, f)) continue;
                if (!Iaus::Reposition::MeleeUnreachableNow(a_s, f)) return false;
                any = true;
            }
            return any;
        }

        // 11-17b (field Adelinda: 128 of 155 rays Occluded, attacks 0 in every window, the approach filed only 3 times): sight is held by the foe he is ON, or with no
        // listed target by a Visible foe he could shoot (the ONE reader, iaus/Reposition.h SightHeld / PinnedFoe; the old rule read ANY Visible foe as sight).
        [[nodiscard]] const Iaus::Combatant* PinnedFoe(const Iaus::Snapshot& a_s) { return Iaus::Reposition::PinnedFoe(a_s, Iaus::DefaultTuning().bowWeaponRange); }
        [[nodiscard]] bool SightHeld(const Iaus::Snapshot& a_s) { return Iaus::Reposition::SightHeld(a_s, Iaus::DefaultTuning().bowWeaponRange); }

        const Iaus::Combatant* OccludedFoe(const Iaus::Candidates::Set& a_set) {
            const Iaus::Snapshot& s = a_set.snap;
            if (s.meleeOnly || s.foes.empty()) return nullptr;
            // 11-17 A1(a): the standoff comes from THIS lap's attack road. A melee swing (his hands hold a blade) is closed by the engine's own
            // pursuit: the 1024 ranged standoff parked a sword fighter who merely carries spells 1000 u from the foe. No approach is filed for it.
            // EXCEPT when every foe is unreachable for the blade (Reposition::MeleeUnreachableNow: a storey up behind a wall): the engine then
            // swings at a foe it counts as in reach instead of pathing, so the approach is filed at the touch standoff (128) and the engine paths
            // to the foe (up the stairs). A reachable foe anywhere in the list = no approach.
            const bool blade = s.drawn == Iaus::PostureKind::Melee || s.drawn == Iaus::PostureKind::Silver;
            const bool bladeAll = BladeAllUnreachable(s);
            if (blade && !bladeAll) return nullptr;
            // A foe kept past the chase cap (noApproach, 11-17 A3) counts here only when ApproachEligible (inside his bow's range).
            // 11-17b: keyed on the foe he is ON (PinnedFoe): its own sight decides; with no listed target, no foe he could shoot (SightHeld) may stand visible.
            const Iaus::Combatant* pin = PinnedFoe(s);
            if (!bladeAll) {   // a blade with every foe out of reach needs no occlusion
                if (pin ? pin->sight != Iaus::Sight::Occluded : SightHeld(s)) return nullptr;
                if (!pin) {
                    // no pinned foe: an eligible foe must be left to walk to, and one that is Unknown keeps the old reading (not Occluded = no approach)
                    for (const auto& f : s.foes)
                        if (ApproachEligible(s, f) && f.sight != Iaus::Sight::Occluded && !(s.drawn == Iaus::PostureKind::Bow &&
                            !Iaus::Reposition::InWeaponRange(s, f.dist, Iaus::DefaultTuning().bowWeaponRange))) return nullptr;
                }
            }
            bool any = false;
            for (const auto& f : s.foes)
                if (ApproachEligible(s, f)) { any = true; break; }
            if (!any) return nullptr;
            auto listed = [&](std::uint32_t a_fid) -> const Iaus::Combatant* {
                if (a_fid == 0) return nullptr;
                for (const auto& f : s.foes) if (f.id == a_fid && ApproachEligible(s, f)) return &f;
                return nullptr;
            };
            if (const auto* foe = listed(s.currentTargetId)) return foe;
            for (const auto& c : a_set.gen.actions) {
                if (c.family != Family::Attack && c.family != Family::PowerAttack && c.family != Family::CastOffense) continue;
                if (const auto* foe = listed(c.target)) return foe;
            }
            return nullptr;
        }

        // THE OCCLUDED APPROACH (fix/iaus-occluded-approach, field 11-12): the gambit selector (Evaluator.cpp PickFoe) files the ch.24 offense
        // approach when every candidate foe reads Occluded on the follower's own ray, and ends it on a Visible read; IAUS never ran that selector,
        // so a follower who sensed a foe she could not see (an archer with only buffs and summons to pick) never walked toward it. Same shape as
        // ServiceSpellRange: a lap-level claim of MFO's own that is not a pick and names no action. The same Sightline verdicts (Basis::Own, which
        // the snapshot carries as Combatant::sight), the same calls with the same arguments; the sight dwell, the standoff, the radius and the
        // blocked / regular-movement bookkeeping all live in apmf/OffenseApproach.cpp, so this adds no constant. A melee-only follower reads the
        // engine's ray in the gambit path (a_ownRay false) and files nothing there, so he files nothing here.
        // The foe: the current combat target if it is a listed foe, else the target of the attack / offense candidate, else none.
        void ServiceOccludedApproach(RE::FormID a_id, const Iaus::Candidates::Set& a_set) {
            const Iaus::Snapshot& s = a_set.snap;
            if (s.meleeOnly || s.foes.empty()) return;
            // Mirror of Evaluator.cpp PickFoe, keyed on the foe he is ON (11-17b, SightHeld): a Visible read from it is sight (NoteOffenseSight); the approach is
            // filed only when it reads Occluded (with no listed target: when no foe he could shoot is visible).
            if (SightHeld(s) && !BladeAllUnreachable(s)) { APMFBridge::NoteOffenseSight(a_id); return; }   // 11-17b: keyed on the foe he is on (SightHeld)
            const Iaus::Combatant* foe = OccludedFoe(a_set);
            if (!foe) {
                // 11-17 A1(a): his attack road is a melee swing this lap: a standing approach (filed under a spell lap) is released, not walked.
                if (s.drawn == Iaus::PostureKind::Melee || s.drawn == Iaus::PostureKind::Silver)
                    APMFBridge::ReleaseOffenseApproach(a_id, "his attack road is a melee swing: the engine's own pursuit closes");
                return;
            }
            // ONE ch.24 claim per follower (apmf/RangeApproach.cpp banner): the H3 disengage drive holds the channel while it stands, so the
            // offense approach yields to it and is released, never filed over it. (The H4 close is NOT a yield: SIGHT WINS, the lap releases it
            // before this runs, see the constructor.)
            if (const auto v = MC::Ask(MC::Client::Offense, MC::When::Lap, a_id)) {   // the table: apmf/MoveClaim.h
                if (v.drop) APMFBridge::ReleaseOffenseApproach(a_id, "a disengage drive holds the ch.24 channel");
                return;
            }
            // A touch spell closes to touch range (Evaluator's a_touchSpell): the spell of his hands that IAUS would cast at him.
            bool touch = s.drawn == Iaus::PostureKind::Melee || s.drawn == Iaus::PostureKind::Silver;   // a blade: path to the foe (see OccludedFoe)
            if (Iaus::Reposition::SpellPhase(s)) {
                const auto h = Iaus::Reposition::HandsRange(s);
                touch = h.touchForm != 0 && (!h.mixed || h.touchChosen);
            }
            APMFBridge::ServiceOffenseApproach(a_id, foe->id, touch);
        }

        // 11-17 field (Cicero's pin on a foe a storey up behind a wall, filed by MFO's own rule while it was Occluded): a blade whose pinned foe reads
        // MeleeUnreachableNow while another listed foe is reachable gives the pin up, so the engine's target choice is free to take the reachable one.
        void ReleaseUnreachablePin(RE::FormID a_id, const Iaus::Snapshot& a_s) {
            if (!(a_s.drawn == Iaus::PostureKind::Melee || a_s.drawn == Iaus::PostureKind::Silver)) return;
            const auto pinned = Targeting::Current(a_id).get();
            if (!pinned) return;
            const RE::FormID pid = pinned->GetFormID();
            const Iaus::Combatant* pf = nullptr;
            bool otherReachable = false;
            for (const auto& f : a_s.foes) {
                if (f.id == pid) pf = &f;
                else if (ApproachEligible(a_s, f) && !Iaus::Reposition::MeleeUnreachableNow(a_s, f)) otherReachable = true;
            }
            if (!pf || !otherReachable || !Iaus::Reposition::MeleeUnreachableNow(a_s, *pf)) return;
            spdlog::info("[iaus] {:08X}: the pin on {:08X} is released: the foe is out of his blade's reach (another level / airborne, behind a wall) and a reachable foe stands", a_id, pid);
            Targeting::Clear(a_id);
        }

        // RELEASE WHAT A RUNNING DECISION HOLDS (the toggle edge). Every call is the existing, idempotent release
        // the combat-end teardown and the `!castSeen` lap already make; nothing here is a new engine road.
        void StandDown(RE::FormID a_id, const char* a_why) {
            // The cast: the spell in hand, the offense claim, the heal claim and its hold records, the [cfc] watch,
            // the hand locks (they carry the old source's RANK), the cast-control latch.
            Loadout::ReleaseSpell(a_id, /*a_includeRight=*/true);
            APMFBridge::ReleaseOffenseCast(a_id);
            Actuation::HealHandsCombatEnded(a_id);   // closes every heal-hold record (its line reads "combat-ended")
            ComposedCast::End(a_id);
            ComposedCast::ClearWatch(a_id);
            Actuation::ClearCastLock(a_id);
            CasterConsent::Clear(a_id);
            APMFBridge::ReleaseHealApproach(a_id, a_why);
            APMFBridge::ReleaseOffenseApproach(a_id, a_why);
            APMFBridge::ReleaseGroundStep(a_id, a_why);
            APMFBridge::ReleaseRangeClose(a_id, a_why);   // H4: the spell-range close
            APMFBridge::MoveOrderClear(a_id, a_why);      // M-1: a strict order
            Concealment::Release(a_id, a_why);   // card G3: a hide run and its drive
            // The WEAPON stays in his hand, but its hold's RANK is the old source's (review F1): a table row index
            // would outrank every IAUS heal on the left hand. Unranked until the new source's equip stamps its own.
            Actuation::UnrankForcedHold(a_id);
            // The attack: the commanded target and its pending proposal. The new source names its own.
            Targeting::Clear(a_id);
            g_proposedTarget.erase(a_id);
            // The table's positional window / the fail dedupe: an anchor from the old source means nothing now.
            g_recent.erase(a_id);
            // The IAUS memory: the running decision, the G10 want list, the fight clock.
            Iaus::Engine::Forget(a_id);
            Iaus::Candidates::Forget(a_id);
            APMFBridge::ReleaseHideHold(a_id, a_why);   // G2 hold row: ch.1 + ch.7 belong to the old source's decision
        }

    }

#ifdef MFO_DEV_SELFTEST
    namespace {
        // The name a run test knows a movement candidate by (SelfTest.h RunNote); nullptr = not a movement run.
        const char* DevRunRoad(const Iaus::Candidate& a_c) {
            switch (a_c.family) {
            case Family::Disengage:  return a_c.f.disengageFlee ? "flee" : "hide";
            case Family::BackOff:    return "back-off";
            case Family::Step:       return "step";
            case Family::GiveGround: return "ground";
            case Family::Bash:       return "bash";
            default:                 return nullptr;
            }
        }
    }
#endif

    // ── The source ───────────────────────────────────────────────────────────────────────────────────────────

    IausSource::IausSource(RE::Actor* a_self, RE::FormID a_id, std::uint8_t a_rapportRank)
        : m_self(a_self), m_id(a_id), m_tick(Iaus::Engine::MakeTick(a_id, a_rapportRank)) {
        const Iaus::Tuning& T = Iaus::DefaultTuning();
        // THE CANDIDATE CYCLE, in this order: Build, FillCooldowns, Decide, DecidePosture, NoteDecision. m_set is a
        // member and is never moved while the candidates (string_views into its snapshot) are in use.
        Logistics::ConfirmDrinks(a_self);   // feat/consumables: prove (or warn about) the drink issued on an earlier pass
        m_built = Iaus::Candidates::Build(a_self, m_set, T);
        // M4 F1: a self blast's claim stands only while its census is open THIS lap (somebody stepped in, or no candidate of it at all = released, never waited out).
        if (const RE::FormID blast = Actuation::StandingSelfBlast(a_id))
            Actuation::ServiceStandingBlast(a_self, blast, m_built && Iaus::AreaOpenFor(m_set.gen.actions, blast));
        if (!m_built) return;   // dead, disabled or unloaded: no candidates, Next reports "no more"
        // SIGHT WINS (marth 11-12: "for sure, and not having a bow doesn't matter if you don't have line of sight"): while EVERY listed foe
        // reads Occluded and the offense approach would file, it outranks the H4 spell-range close, for casters and archers alike. The close is
        // released and not asked for; the approach files. The decision is the all-Occluded state alone (no churn), and any Visible / Unknown
        // read gives the channel back to H4 as before. A standing disengage drive still outranks both (it is checked in each service).
        // H4 is released only when the approach could actually file at that foe (not blocked this fight, seat not refused); otherwise H4
        // works as on main. While an offense approach stands H4 is not filed at all: the approach's own 1.5 s sight dwell is the hysteresis,
        // so a flicker of sight does not swap the two claims every lap.
        ReleaseUnreachablePin(a_id, m_set.snap);
        const Iaus::Combatant* occFoe = OccludedFoe(m_set);
        if (occFoe && !MC::Ask(MC::Client::Offense, MC::When::Lap, a_id) && !APMFBridge::OffenseApproachCannotFile(a_id, occFoe->id))
            MC::Take(MC::Client::Offense, MC::When::Lap, a_id, "sight wins: every foe reads Occluded, the offense approach takes the ch.24 channel");
        else if (!MC::Ask(MC::Client::Range, MC::When::Lap, a_id))
            ServiceSpellRange(a_id, m_set.snap, m_set.gate, !m_set.gen.closeRefusing);   // the same tick's Generate answer
        ServiceOccludedApproach(a_id, m_set);
        auto& acts = m_set.gen.actions;
#ifdef MFO_DEV_SELFTEST
        // A run test: the families it does not serve leave BEFORE the decision. Decide keeps only maxTries rows, so heals, drinks and attacks
        // would fill them and the tested move would never be reached (Next keeps the same check as a guard).
        if (const std::uint64_t mask = SelfTest::IausFamilyMask(a_id))
            std::erase_if(acts, [mask](const Iaus::Candidate& c) { return c.family != Family::Posture && !((mask >> static_cast<int>(c.family)) & 1u); });
#endif
        Iaus::Engine::FillCooldowns(a_id, acts, m_tick, T);
        m_d = Iaus::Engine::Decide(a_id, acts, ProfileOf(m_set.gate), T, m_tick, &m_ms);
#ifdef MFO_DEV_SELFTEST
        if (SelfTest::IausFamilyMask(a_id))
            for (const auto& c : acts)
                if (const char* road = DevRunRoad(c)) SelfTest::RunNote(a_id, SelfTest::RunEv::Offered, road);
#endif
        // The posture layer needs a fresh book (what he carries) and a readable foe to measure against. Without
        // either it has NO ANSWER, which the reconciliation reads as unknown, never as "no equip order wanted".
        m_postureKnown = m_set.snap.hasBook && !m_set.gen.selfUnreadable && m_set.gen.foesSeen > 0;
        if (m_postureKnown)
            m_posture = Iaus::DecidePosture(Iaus::Engine::MindFor(a_id), m_set.gen.postures, ProfileOf(m_set.gate), T,
                                            a_rapportRank);
        Iaus::Candidates::NoteDecision(a_id, m_d, acts, m_set.gen.capQueued);
        // Log the spells-stay-on-spells posture gate once per change (per follower; the tick is serial on the one worker).
        if (m_postureKnown) {
            static std::unordered_map<RE::FormID, bool> s_spellsHold;
            const bool now = m_set.gen.spellsHold;
            const auto it = s_spellsHold.find(a_id);
            if (it == s_spellsHold.end() ? now : it->second != now) {
                spdlog::info("[iaus] {:08X}: posture layer {} (a Mage-line class with an affordable offense / control spell keeps to "
                             "spells; melee and silver postures are {} until the pool or the book changes)", a_id,
                             now ? "STAYS ON SPELLS" : "may use a weapon again", now ? "gated off" : "scored");
            }
            s_spellsHold[a_id] = now;
            // The close-spell rule (Reposition::SurvivesClosing), once per change: a touch / short-range spell (a stream that out-ranges melee is not one) is refused while
            // the threat on him says he does not survive closing; the mage back-off minimum then comes from his ranged spells.
            static std::unordered_map<RE::FormID, bool> s_closeRefused;
            const bool refused = m_set.gen.closeRefused;
            const auto ci = s_closeRefused.find(a_id);
            if (ci == s_closeRefused.end() ? refused : ci->second != refused)
                spdlog::info("[iaus] {:08X}: close spells {} (touch / range under the strike distance; he {} closing "
                             "under the threat on him)", a_id, refused ? "REFUSED" : "allowed again", refused ? "does not survive" : "survives");
            s_closeRefused[a_id] = refused;
        }

        // The walk: the posture winner first, then the action order.
        if (m_posture >= 0 && static_cast<std::size_t>(m_posture) < m_set.gen.postures.size()) {
            const PostureKind k = m_set.gen.postures[static_cast<std::size_t>(m_posture)].f.posture;
            if (PostureOpcode(k)) {
                m_walk.push_back({ true, static_cast<std::size_t>(m_posture) });
            } else if (k == PostureKind::Staff && !m_set.gen.postures[static_cast<std::size_t>(m_posture)].f.postureCurrent &&
                       Iaus::Engine::Paced(a_id, kChanStaff, 30.0, m_tick)) {
                // NOT MASKED: the posture layer wants the staff and MFO has no staff equip road. No equip order is
                // issued, so the reconciliation releases any melee / bow hold and his own AI may draw it.
                spdlog::info("[iaus] {:08X}: posture wants the STAFF, and no act.equip_staff road exists yet -- no equip "
                             "order this lap (his own AI may draw it)", a_id);
            }
        }
        for (std::size_t i = 0; i < m_d.order.size(); ++i) m_walk.push_back({ false, i });

        ProbePlayerTarget(m_set.snap, m_tick.in.now);
        if (!m_set.snap.hasBook && Iaus::Engine::Paced(a_id, kChanNoBook, 10.0, m_tick))
            spdlog::info("[iaus] {:08X}: no fresh spell book this lap -- attack candidates only (no cast, drink or "
                         "posture; the first lap of a fight, a load, or VR)", a_id);
    }

    IausSource::~IausSource() {
        if (!m_built) return;
        const Iaus::Tuning& T = Iaus::DefaultTuning();
        const char* name = m_self && m_self->GetName() ? m_self->GetName() : "?";
        // The [iaus] line (on change, plus every logRepeatSec; a NEW fall-past chain always). bIausExplain
        // (INI-only, card I7) adds the [iaus-why] per-candidate lines.
        Iaus::Engine::Log(m_id, name, m_d, m_set.gen.actions, ProfileOf(m_set.gate), T, m_tick, m_pickedStep, m_notes, m_ms,
                          /*a_explain=*/Config::g_iausExplain.load());
        // fix/spell-worth: the class and the school weights this follower fights with, ONCE per fight (his first logged lap after the last one ended).
        if (Iaus::Engine::NoteFightProfile(m_id)) {
            const Iaus::Profile& prof = ProfileOf(m_set.gate);
            constexpr const char* kSchoolName[Iaus::kSchools] = { "destruction", "alteration", "restoration", "illusion", "conjuration" };   // the School identity order (Core.h)
            std::string sw;
            for (std::size_t i = 0; i < Iaus::kSchools; ++i)
                sw += std::format("{}{} {:.2f}{}", i ? ", " : "", kSchoolName[i], prof.school[i],
                                  m_set.gate.schoolBump[i] > 0.0f ? std::format(" (+{:.2f} mastered)", m_set.gate.schoolBump[i]) : std::string{});
            spdlog::info("[iaus-gen] {} ({:08X}) fight weights: curve class {} resolved={} | school weights {} | spells onClass={} fromMastered={}",
                         name, m_id, m_set.gate.curveClass, m_set.gate.resolved ? 1 : 0, sw, m_set.gate.spellsOnClass ? 1 : 0,
                         m_set.gate.spellsFromMastered ? 1 : 0);
        }
        // What was generated: the only view of the candidate set, rate-limited.
        if (Iaus::Engine::Paced(m_id, kChanDescribe, kDescribeSec, m_tick)) {
            std::string posture = "none wanted";
            if (!m_postureKnown) posture = "unknown (no book or no readable foe)";
            else if (m_posture >= 0)
                posture = std::format("{}{}", Iaus::Name(m_set.gen.postures[static_cast<std::size_t>(m_posture)].f.posture),
                                      m_postureNote.empty() ? "" : std::format(" ({})", m_postureNote));
            spdlog::info("[iaus-gen] {} ({:08X}) {} | posture {} | gate tree={} strict={} spells={} power={} taunt={} "
                         "retreat={} | taunt busy={} | precision len {:.0f} reach {:.0f}",
                         name, m_id, Iaus::Candidates::Describe(m_set), posture, m_set.gate.treeOn ? 1 : 0,
                         m_set.gate.strict ? 1 : 0, m_set.gate.spellsOnClass ? 1 : (m_set.gate.spellsFromMastered ? 2 : 0),
                         m_set.gate.powerAttack ? 1 : 0, m_set.gate.taunt ? 1 : 0, m_set.gate.disengage ? 1 : 0,
                         m_set.snap.tauntBusy ? 1 : 0, m_set.snap.book.kit.precisionWeaponLength, m_set.snap.meleeReach);
        }
        // The board's "Thinking" panel data (card I7 renders it).
        Iaus::Engine::Publish(m_id, Iaus::MakeReadout(m_d, m_set.gen.actions, Iaus::Engine::MindFor(m_id), T, m_tick.in.now, &ProfileOf(m_set.gate)));
    }

    bool IausSource::MakeChoice(const Item& a_item, Eval::Choice& a_out, std::string& a_whyNot) const {
        Eval::Choice c;
        c.source = Eval::Source::Iaus;
        if (a_item.posture) {
            const Iaus::Candidate& p = m_set.gen.postures[a_item.idx];
            c.actionOpcode = PostureOpcode(p.f.posture);
            // A stable identity that outranks NO action decision (every fired decision has epoch >= 1, so its rank
            // is below kRankBase): the equip never takes a hand from a standing heal or a cast in flight.
            c.rank = Iaus::kRankBase;
            a_out = std::move(c);
            return true;
        }
        const Iaus::Step& step = m_d.order[a_item.idx];
        const Iaus::Candidate& cand = m_set.gen.actions[step.idx];
        c.rank = step.rank;
        // An explicit target is ALWAYS a live handle (design 1.4). A target that no longer resolves is passed over
        // here, never handed to Fire: a cast-target choice without its handle would fall down Fire's ladder.
        if (cand.target != 0) {
            c.target = HandleOf(cand.target);
            if (!c.target.get()) { a_whyNot = "target no longer resolves"; return false; }
        }
        switch (cand.family) {
        case Family::Attack:       c.actionOpcode = Vocab::kActAttack; break;
        case Family::PowerAttack:  c.actionOpcode = Vocab::kActPowerAttack; break;
        case Family::Taunt:        c.actionOpcode = Vocab::kActTaunt; break;
        case Family::Bash:         c.actionOpcode = Vocab::kActBash; break;    // Harbinger ch.31 (generated only behind Snapshot::bashRoad)
        case Family::GiveGround:   c.actionOpcode = Vocab::kActGiveGround; break;   // Harbinger ch.24 on a point (Snapshot::groundRoad)
        case Family::Disengage:    c.actionOpcode = Vocab::kActDisengage; break;    // card G3 (Concealment.cpp; Snapshot::concealRoad)
        // batch I: the other two short H3 runs ride act.disengage with a KIND in the action parameter (Reposition::kBackOffForm / kStepForm),
        // so no new frozen opcode exists. Concealment::Begin starts the run the fresh pick is for.
        case Family::BackOff:      c.actionOpcode = Vocab::kActDisengage; c.actionParam = cand.form; break;
        case Family::Step:         c.actionOpcode = Vocab::kActDisengage; c.actionParam = cand.form; break;
        case Family::Block:        c.actionOpcode = Vocab::kActBlock; break;        // batch I item 4: Harbinger ch.31 held guard (Snapshot::blockRoad + the class's Block row)
        case Family::Retreat:      c.actionOpcode = Vocab::kActFlee; break;
        // feat/consumables: a restore FOOD or drink carries its own form (a restore potion is form 0: DrinkBest picks the strongest): it is eaten
        // through the named-form road, the same act.drink_buff_potion (Logistics::DrinkPotionForm re-judges the form with the shared reader).
        case Family::DrinkHealth:  if (cand.form) { c.actionOpcode = Vocab::kActDrinkBuffPotion; c.actionParam = cand.form; } else c.actionOpcode = Vocab::kActDrinkHealthPotion; break;
        case Family::DrinkStamina: if (cand.form) { c.actionOpcode = Vocab::kActDrinkBuffPotion; c.actionParam = cand.form; } else c.actionOpcode = Vocab::kActDrinkStaminaPotion; break;
        case Family::DrinkMagicka: if (cand.form) { c.actionOpcode = Vocab::kActDrinkBuffPotion; c.actionParam = cand.form; } else c.actionOpcode = Vocab::kActDrinkMagickaPotion; break;
        case Family::DrinkBuff:    c.actionOpcode = Vocab::kActDrinkBuffPotion; c.actionParam = cand.form; break;   // the potion: Logistics::DrinkPotionForm
        case Family::CastOffense:
        case Family::CastControl:
        case Family::CastHeal:
        case Family::CastBuff:
        case Family::CastSummon:
        case Family::CastWard:
        case Family::Exploit: {   // the offense scorer's Exploit set (iaus/ExploitPick.h): a hostile cast
            c.actionParam = cand.form;
            bool selfDelivery = false;
            for (const auto& e : m_set.snap.book.entries)
                if (e.form == cand.form && e.source == Iaus::SpellSource::Spell) { selfDelivery = e.selfDelivery; break; }
            // fix/mage-buff-loop item 5: a Self-delivery BUFF that Generate offered at an ally (Snapshot allyRoad: a proxy road
            // serves it) is a cast AT that ally; so is a Self-delivery HEAL since 1dfcuabd309 (the heal claim's delivery-flip
            // proxy, or MFO's ConcProxy). Every other Self-delivery spell is himself.
            const bool buffAtOther = (cand.family == Family::CastBuff || cand.family == Family::CastHeal) && cand.target != 0;
            if (cand.target == 0 || (selfDelivery && !buffAtOther)) {
                // Himself (a self heal, buff, ward, summon) or a Self-delivered blast centred on him.
                c.actionOpcode = Vocab::kActCastSelf;
                c.target = {};
            } else {
                c.actionOpcode = Vocab::kActCastTarget;
                // The handle above IS the target (Fire's ladder takes a set handle first). The subject only says
                // where a handle that dies between here and the fire would fall: a HOSTILE spell falls to AUTO
                // (hostile nature -> enemies, never the player or an ally), a beneficial one to the player.
                const bool hostile = cand.family == Family::CastOffense || cand.family == Family::CastControl ||
                                     cand.family == Family::Exploit;
                c.subject = static_cast<std::uint8_t>(hostile ? Vocab::Subject::Self : Vocab::Subject::Player);
            }
            break;
        }
        // G2 Layer 1: the generated Sneak candidate is the HOLD row (iaus/Generate.cpp Holds): he already sneaks (G1's stance claim
        // holds that), the row names nothing so he neither attacks nor casts. Wait is the opaque do-nothing idiom (cast/Fire.cpp).
        case Family::Sneak:        c.actionOpcode = Vocab::kActWait; break;
        case Family::Posture:
        case Family::Scroll:
        case Family::Regroup:      // the road family with no executor yet: generated only behind Snapshot::regroupRoad,
                                   // which no engine code sets (a regroup client)
        case Family::Decast:       // S4: generated only behind Snapshot::decastRoad, which no engine code sets (G6)
        case Family::Sidestep:     // K1: the same behind Snapshot::sidestepRoad (M3)
        case Family::kCount:
            a_whyNot = "no action road for this family yet";
            return false;
        }
        a_out = std::move(c);
        return true;
    }

    bool IausSource::Next(Eval::Choice& a_out) {
        if (g_followers.find(m_id) == g_followers.end()) return false;   // the record is gone: the scan keeps its last choice
        while (const Item* it = Current()) {
#ifdef MFO_DEV_SELFTEST
            // A run test serves the IAUS with its tested families only (SelfTest.h IausFamilyMask): every other action is passed over.
            if (const std::uint64_t mask = SelfTest::IausFamilyMask(m_id);
                mask && !it->posture && !((mask >> static_cast<int>(m_set.gen.actions[m_d.order[it->idx].idx].family)) & 1u)) {
                ++m_pos;
                continue;
            }
#endif
            std::string whyNot;
            if (MakeChoice(*it, a_out, whyNot)) {
                // G2 hold row (apmf/HideClaims.cpp): the claim follows the item the scan is about to fire, BEFORE it fires. The hold
                // row files ch.1 + ch.7; every other pick releases both first, so the ch.7 deny never eats a blow from stealth,
                // a reveal or another family winning. A posture item leaves the claim as it is (it fires nothing the deny covers).
                if (!it->posture)
                    APMFBridge::ServiceHideHold(m_self, m_set.gen.actions[m_d.order[it->idx].idx].family == Family::Sneak);
                return true;
            }
            if (!it->posture) m_notes.push_back({ m_d.order[it->idx].idx, std::move(whyNot) });
            ++m_pos;
        }
        a_out = Eval::Choice{};   // rank -1: no more candidates
        a_out.source = Eval::Source::Iaus;
        APMFBridge::ServiceHideHold(m_self, false);   // nothing picked this lap: no hold
        return true;
    }

    void IausSource::Reject(const Eval::Choice&, std::string_view a_why) {
        if (const Item* it = Current()) {
            if (it->posture) m_postureNote = std::string(a_why);
            else             m_notes.push_back({ m_d.order[it->idx].idx, std::string(a_why) });
        }
        ++m_pos;
    }

    std::uint32_t IausSource::FiredIdentity(const Eval::Choice&) const {
        const Item* it = Current();
        return (it && !it->posture) ? m_d.order[it->idx].epoch : 0u;
    }

    bool IausSource::HesitationExempt(const Eval::Choice&) const {
        // Self-defence skips the retarget beat, as the table's foe_attacking_me* rows do.
        const Item* it = Current();
        return it && !it->posture && m_set.gen.actions[m_d.order[it->idx].idx].f.foeOnMe;
    }

    void IausSource::Record(const Eval::Choice& a_choice, const Actuation::Outcome& a_outcome,
                            std::chrono::steady_clock::time_point) {
        const Item* it = Current();   // the item the scan stopped on (it never rejected it)
        if (!it) return;
        const bool fired = a_outcome.result == Actuation::Result::Fired;
        if (it->posture) {
            if (fired) {
                Iaus::Engine::NotePostureFired(m_id, m_set.gen.postures[it->idx], m_tick);
                m_postureNote = "swapped";
                Iaus::SpellBook::Invalidate(m_id);   // the measured weapon length follows the hand
            }
            return;
        }
        const Iaus::Step& step = m_d.order[it->idx];
        const Iaus::Candidate& cand = m_set.gen.actions[step.idx];
#ifdef MFO_DEV_SELFTEST
        if (const char* road = DevRunRoad(cand))
            SelfTest::RunNote(m_id, fired ? SelfTest::RunEv::Fired : SelfTest::RunEv::Refused, road, a_outcome.reason);
#endif
        if (cand.family == Family::DrinkBuff && Iaus::Engine::Paced(m_id, kChanBuffPotion, kBuffLogSec, m_tick))
            LogBuffPick(m_id, m_set.snap.book.kit, cand, a_outcome);
        else if (cand.form != 0 && (cand.family == Family::DrinkHealth || cand.family == Family::DrinkStamina || cand.family == Family::DrinkMagicka) &&
                 Iaus::Engine::Paced(m_id, kChanBuffPotion, kBuffLogSec, m_tick))   // PASSIVE (feat/consumables, principle 5): the first food eaten in the field says so
            spdlog::info("[iaus] consumable {:08X} eats '{}' ({:08X}) as {}: worth {:.2f} (need x cost), {} carried -> {}{}{}", m_id,
                         std::string(cand.formName), cand.form, Iaus::Name(cand.family), cand.f.consumableWorth, cand.f.stock,
                         a_outcome.result == Actuation::Result::Fired ? "use issued (consume confirmed next pass)" : "not used", a_outcome.reason.empty() ? "" : ": ", a_outcome.reason);
        if (fired) {
            m_pickedStep = static_cast<int>(it->idx);
            // An approach leg (the power attack closing to melee) is the decision in effect, not the swing: it
            // must not start the hard cooldown of the swing it is closing for (the G9 rule, Outcome::approach).
            // The disengage's cooldown counts from the END of its run (Concealment calls NoteDisengageEnded), not from the fire.
            Iaus::Engine::NoteFired(m_id, cand, step, m_tick, /*a_startCooldown=*/!a_outcome.approach && cand.family != Family::Disengage);   // BackOff / Step stamp at the fire: their run is a few seconds
            if (cand.family == Family::Bash)   // a busy refusal gives it back (apmf/CombatMove.cpp)
                APMFBridge::NoteBashCooldown(m_id, Cooldowns::Kind::IausAction, Iaus::CooldownId(Iaus::KeyOf(cand)));
            // Card G3 (marth MB5): a blow ends the hide hold's stance. The pick that fired is the blow (the engine's own sneak
            // attack, G2 Layer 1): the blow is ARMED here and the stance claim is released when it RESOLVES (his hit, or the
            // swing's end: Concealment::Service), because the engine reads the stance when the hit lands, not at the pick.
            switch (cand.family) {
            case Family::Attack: case Family::PowerAttack: case Family::CastOffense: case Family::CastControl:
            case Family::Exploit: case Family::Bash:
                Concealment::NoteBlow(m_id);
                Classes::StealthEntrySpend(m_id, "his first blow");   // batch I item 2: the free entry is used up by the blow
                break;
            default: break;
            }
            // MFO-B658: the book's buff / ward "already on", the live summon and the potion stock are up to 5 s
            // old and no container event covers the first three. Re-measure at once after such a fire.
            switch (cand.family) {
            case Family::CastBuff: case Family::CastWard: case Family::CastSummon: case Family::Scroll:
            case Family::DrinkHealth: case Family::DrinkStamina: case Family::DrinkMagicka: case Family::DrinkBuff:
                Iaus::SpellBook::Invalidate(m_id);
                break;
            default: break;
            }
            return;
        }
        // AN ATTACK ALREADY IN EFFECT. Attack's "already on that target" is an opaque NoOp, not a Fired: the latch
        // persists and nothing new happened. For IAUS it still means THIS decision is the one in effect, so it
        // becomes the running decision (momentum, the window, the identity), once. Read from the latch itself, not
        // from the reason text. No cooldown is stamped and the variety ring is untouched (form 0).
        if (cand.family == Family::Attack && a_outcome.result == Actuation::Result::NoOp && a_choice.target &&
            Targeting::Current(m_id) == a_choice.target) {
            const Iaus::Mind& m = Iaus::Engine::MindFor(m_id);
            if (!(m.hasRunning && m.running == Iaus::KeyOf(cand)))
                Iaus::Engine::NoteFired(m_id, cand, step, m_tick, /*a_startCooldown=*/false);
            m_pickedStep = static_cast<int>(it->idx);   // the [iaus] line says "pick=", not "none fired": the attack IS in effect
        }
    }

    void IausSource::AmendScan(bool a_stopped, bool& a_suppressed, bool& a_castSeen, std::vector<int>& a_matchedCast) const {
        if (!m_built) return;
        if (!a_stopped && m_d.verdict == Iaus::Verdict::Hold) a_suppressed = true;
        // The running cast decision is still asked for while its candidate clears the floor (design 1.3). The Mind
        // is read AFTER the scan, so a decision this lap replaced (a new one fired, or an attack was adopted) no
        // longer counts and its loan is released crisply by the `!castSeen` lap.
        const Iaus::Mind& m = Iaus::Engine::MindFor(m_id);
        if (!m.hasRunning || !IsCastFamily(m.running.family)) return;
        for (const auto& r : m_d.ranked) {
            if (r.idx >= m_set.gen.actions.size()) continue;
            if (!(Iaus::KeyOf(m_set.gen.actions[r.idx]) == m.running)) continue;
            if (m.running.family == Family::CastSummon && !Actuation::SummonHoldsCastChannel(RE::TESForm::LookupByID<RE::Actor>(m_id), RE::TESForm::LookupByID<RE::SpellItem>(m_set.gen.actions[r.idx].form))) break;
            if (Actuation::BlastWithoutCastChannel(RE::TESForm::LookupByID<RE::Actor>(m_id), RE::TESForm::LookupByID<RE::SpellItem>(m_set.gen.actions[r.idx].form))) break;   // M4 F3
            const int rank = Iaus::RankOf(m.epoch);
            a_castSeen = true;
            // A RUNNING HEAL IS NOT "ASKED FOR" BY BEING RANKED (field 11-17f, review F4): the candidate appearing anywhere in the ranked list does not
            // mean the walk reached it this lap, and HealSustainLap reads a rank in matchedCast as "the owning rule is asking" and skips its replay --
            // so a heal the walk never reached was never refreshed and the FacetExpiry sweep ate it (h=182, h=165). castSeen still keeps the loan; the
            // rank is withheld so the sustain replay refreshes the claim (it skips by itself when CastOn's own lap asked: g_healAsked).
            if (m.running.family == Family::CastHeal) break;
            if (std::find(a_matchedCast.begin(), a_matchedCast.end(), rank) == a_matchedCast.end())
                a_matchedCast.push_back(rank);
            break;
        }
    }

    // ── Lifecycle ────────────────────────────────────────────────────────────────────────────────────────────

    bool IausToggleEdge(RE::Actor* a_self, RE::FormID a_id, bool a_iausNow) {
        if (!Iaus::Engine::NoteSource(a_id, a_iausNow)) return false;
        spdlog::info("[iaus] {} ({:08X}) combat source: {} -- the running decision is stood down (cast locks, heal "
                     "hold, cast claims, cast latch, target latch, window); the weapon hold is left to the new "
                     "source's reconciliation",
                     a_self && a_self->GetName() ? a_self->GetName() : "?", a_id,
                     a_iausNow ? "gambit table -> IAUS" : "IAUS -> gambit table");
        StandDown(a_id, "combat source changed");
        return true;
    }

    void IausCombatEnded(RE::FormID a_id) {
        Iaus::Engine::EndDecision(a_id);
        APMFBridge::ReleaseHideHold(a_id, "combat ended");
        Iaus::Candidates::CombatEnded(a_id);
    }

    void IausSweep() {
        static std::uint32_t s_pump = 0;   // worker only
        if ((++s_pump & 31u) != 0) return;   // every 32nd pump, about 4 s: a dismissed follower's Mind is small and inert
        for (const RE::FormID id : Iaus::Engine::Noted()) {
            const bool tracked = std::find(Followers::g_activeIds.begin(), Followers::g_activeIds.end(), id) !=
                                 Followers::g_activeIds.end();
            if (tracked && g_followers.find(id) != g_followers.end()) continue;
            // He left the party (the dismissal road already released every hold on this worker) or lost his record.
            Iaus::Engine::Dismiss(id);
            Iaus::Candidates::Forget(id);
        }
    }

    void IausRetreatSelfHeal(RE::Actor* a_self, RE::FormID a_id, std::uint8_t a_rapportRank,
                             std::chrono::steady_clock::time_point a_now) {
        // The table walk's three gates, unchanged: StopCombat has landed, he can act, bCastSelf is on.
        if (!a_self || APMFBridge::InCombat(a_self) || Actuation::CannotActReason(a_self) || !Config::g_castSelf.load()) return;
        const Iaus::Tuning& T = Iaus::DefaultTuning();
        Iaus::Candidates::Set set;
        if (!Iaus::Candidates::Build(a_self, set, T)) return;
        const Iaus::Mind& mind = Iaus::Engine::MindFor(a_id);
        const Iaus::Candidate* best = nullptr;
        float bestScore = T.actFloor;
        for (const auto& c : set.gen.actions) {
            if (c.family != Family::CastHeal || c.target != 0) continue;   // himself only
            const float s = Iaus::ScoreOne(c, mind, ProfileOf(set.gate), T, a_rapportRank, 0.0f, nullptr);
            if (s > bestScore) { bestScore = s; best = &c; }
        }
        if (!best) return;
        auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(best->form);
        if (!sp || !Actuation::HealsHealth(sp)) return;
        // Only a package-free direct road runs under a retreat (the table walk's test).
        if (ComposedCast::ChooseHealRoad(a_self, sp, a_self) == ComposedCast::HealRoad::Claim) return;
        Eval::Choice c;
        c.source       = Eval::Source::Iaus;
        c.rank         = Iaus::RankOf(mind.epoch);
        c.actionOpcode = Vocab::kActCastSelf;
        c.actionParam  = best->form;
        const Actuation::Outcome o = Actuation::Fire(a_self, c);
        if (o.transparent) return;
        auto& last = g_retreatHealLog[a_id];
        if (a_now - last > std::chrono::seconds(3)) {
            last = a_now;
            spdlog::info("[retreat-heal] {:08X}: IAUS self-heal {} ({:08X}, score {:.2f}) while retreating: {}",
                         a_id, sp->GetName() ? sp->GetName() : "?", best->form, bestScore, o.reason);
        }
    }

}
