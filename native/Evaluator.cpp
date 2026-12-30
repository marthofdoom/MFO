#include "PCH.h"
#include <chrono>          // brawl-gate log throttle (#34)
#include <unordered_map>   // brawl-gate log throttle (#34)
#include <algorithm>       // std::find over the not-engaged give-ups (PickFoe)
#include <vector>
#include "Evaluator.h"
#include "iaus/Snapshot.h"   // ChaseWaived -- the one reader of the chase cap waiver rule
#include "Vocabulary.h"
#include "logistics/Logistics.h"   // supply-condition reads (counts of potions / arrows)
#include "Followers.h"   // g_active -- the maintained teammate list (ally selector)
#include "Config.h"      // g_sharedRadius -- "ally" locality
#include "Confidence.h"  // ChaseRadius -- the combat chase cap (#22)
#include "Sightline.h"   // LoS preference in PickFoe (worker-safe cached read)
#include "CombatSense.h" // OutOfMeleeReach -- the melee-only reach gate (fix/mfo-unreachable-flyer)
#include "apmf/APMFBridge.h"   // GetHealCastSpell/Target -- the incumbent heal recipient (PickAlly)
#include "cast/Actuation.h" // MeleeOnly -- has MFO declared him melee, with nothing ranged in hand
#include "Taunt.h"        // IsPartyMember -- cond.foe_attacking_ally's party test
#include "SelfStatus.h"   // Poisoned / HasSummon / CommandedLive -- the main-thread mirror (cond.self_poisoned, G5, G6)
#include "Scheduler.h"   // ReachHoldSlack -- the reach hold's hysteresis line (review U3)
#ifdef MFO_DEV_SELFTEST
#include "selftest/SelfTest.h"   // dev builds only: ExclusiveActive / IsRunRow
#endif

namespace MFO::Eval {

    namespace {

        // Is this opcode a FOE SELECTOR -- i.e. does it choose a target as well
        // as answer true/false?
        bool IsFoeSelector(const std::string& a_op) {
            return a_op == Vocab::kCondFoeAny        || a_op == Vocab::kCondFoeHpBelow  ||
                   a_op == Vocab::kCondFoeLowestHp   || a_op == Vocab::kCondFoeHighestHp ||
                   a_op == Vocab::kCondFoeHighestLevel ||
                   a_op == Vocab::kCondFoeWithinRange|| a_op == Vocab::kCondFoeBeyondRange ||
                   a_op == Vocab::kCondFoeAttackingPlayer || a_op == Vocab::kCondFoeAttackingMe ||
                   a_op == Vocab::kCondFoeAttackingMeMelee || a_op == Vocab::kCondFoeAttackingMeRanged ||
                   a_op == Vocab::kCondFoeIsUndead   || a_op == Vocab::kCondFoeIsDragon ||
                   a_op == Vocab::kCondFoeIsCaster   || a_op == Vocab::kCondFoeIsRanged ||
                   a_op == Vocab::kCondFoeWeakerThanMe || a_op == Vocab::kCondFoeStrongerThanMe ||
                   a_op == Vocab::kCondFoeBlocking ||
                   a_op == Vocab::kCondFoeFleeing    ||
                   a_op == Vocab::kCondFoeWeakFire   || a_op == Vocab::kCondFoeWeakFrost ||
                   a_op == Vocab::kCondFoeWeakShock  || a_op == Vocab::kCondFoeIsMechanical ||
                   a_op == Vocab::kCondFoeMultipleWithin || a_op == Vocab::kCondFoeIsUnholy ||
                   a_op == Vocab::kCondFoeAttackingAlly ||
                   a_op == Vocab::kCondFoeIsDragonFlying || a_op == Vocab::kCondFoeIsDragonLanded ||
                   a_op == Vocab::kCondFoeIsDaedra || a_op == Vocab::kCondFoeIsSummoned ||
                   a_op == Vocab::kCondFoeAttackingMySummon;
        }

        // Weak to an element = its resist actor-value is negative (a race trait
        // or an active -resist effect). Reads the foe's own AV, never a name.
        bool IsWeakTo(RE::Actor* a_foe, RE::ActorValue a_resist) {
            auto* avo = a_foe ? a_foe->AsActorValueOwner() : nullptr;
            return avo && avo->GetActorValue(a_resist) < 0.0f;
        }
        // The ALLY selector chooses a teammate target the same way.
        bool IsAllySelector(const std::string& a_op) {
            return a_op == Vocab::kCondAllyHpBelow || a_op == Vocab::kCondAllyDowned ||
                   a_op == Vocab::kCondAllyParalysed || a_op == Vocab::kCondAllyPoisoned ||
                   a_op == Vocab::kCondAllyUnderwater;
        }

        // Does this foe's current combat target resolve to a_who?
        bool FoeTargets(RE::Actor* a_foe, RE::Actor* a_who) {
            if (!a_foe || !a_who) return false;
            auto p = a_foe->GetActorRuntimeData().currentCombatTarget.get();
            return p.get() == a_who;
        }
        // Does the foe's RACE carry this keyword (ActorTypeUndead / ...Dragon)?
        bool RaceHasKeyword(RE::Actor* a_foe, const char* a_kw) {
            auto* race = a_foe ? a_foe->GetRace() : nullptr;
            return race && race->HasKeywordString(a_kw);
        }
        // Is the foe a spellcaster RIGHT NOW -- a SpellItem equipped in either
        // hand? Reads what they are actually fighting with, not their spell
        // list (a warrior who happens to know Flames is not "a caster").
        bool FoeIsCaster(RE::Actor* a_foe) {
            if (!a_foe) return false;
            auto* r = a_foe->GetEquippedObject(false);
            auto* l = a_foe->GetEquippedObject(true);
            return (r && r->As<RE::SpellItem>()) || (l && l->As<RE::SpellItem>());
        }
        // Does the foe fight FROM RANGE right now? (field 0928c, marth: "ranged is a
        // concept, spellcaster is specific. They both stay, and there's no need for
        // another descriptor.") What is in his hands, not his distance:
        //   * a bow or crossbow (the right hand: a two-hander), or
        //   * a staff in either hand, or
        //   * a spell in either hand whose delivery is not Self or Touch (Aimed,
        //     Target Actor, Target Location -- a touch spell is a melee reach).
        // "Foe: Spellcaster" (FoeIsCaster) is unchanged: any spell in hand.
        bool FoeIsRanged(RE::Actor* a_foe) {
            if (!a_foe) return false;
            for (const bool left : { false, true }) {
                auto* obj = a_foe->GetEquippedObject(left);
                if (!obj) continue;
                if (auto* weap = obj->As<RE::TESObjectWEAP>()) {
                    const auto wt = weap->GetWeaponType();
                    if (wt == RE::WEAPON_TYPE::kStaff) return true;
                    if (!left && (wt == RE::WEAPON_TYPE::kBow || wt == RE::WEAPON_TYPE::kCrossbow)) return true;
                } else if (auto* sp = obj->As<RE::SpellItem>()) {
                    const auto d = sp->GetDelivery();
                    if (d != RE::MagicSystem::Delivery::kSelf && d != RE::MagicSystem::Delivery::kTouch) return true;
                }
            }
            return false;
        }
        // Is the foe a Dwemer CONSTRUCT? (field 0928c; marth: "Only if they count as
        // mechanical.") Race keyword ActorTypeDwarven, EXCLUDING what is not actually
        // a construct: ActorTypeUndead (Dwarfsphere's Dwemer skeletons carry Undead +
        // Dwarven), ActorTypeGhost, and DLC2AshSpawnKeyword (vanilla Dragonborn.esm's
        // DLC2AshSpawnRace carries ActorTypeDwarven; USSEP swaps it for Undead). Read by
        // keyword EditorID, the RaceHasKeyword road the undead / dragon selectors use.
        bool FoeIsMechanical(RE::Actor* a_foe) {
            return RaceHasKeyword(a_foe, "ActorTypeDwarven") && !RaceHasKeyword(a_foe, "ActorTypeUndead") &&
                   !RaceHasKeyword(a_foe, "ActorTypeGhost") && !RaceHasKeyword(a_foe, "DLC2AshSpawnKeyword");
        }
        // Is the foe SUMMONED? The engine's own summoned-creature mark (AIProcess middleHigh, Actor::IsSummoned: a
        // conjured creature) OR the commanded-actor bool flag (Actor::IsCommandedActor: conjured and REANIMATED
        // actors, the set Banish / Dispel Undead act on). Plain member reads, no engine call.
        bool FoeIsSummoned(RE::Actor* a_foe) {
            return a_foe && (a_foe->IsSummoned() || a_foe->IsCommandedActor());
        }
        // cond.self_underwater / cond.ally_underwater: the water surface is above the actor's HEAD. The engine's own
        // water read (TESObjectREFR::GetWaterHeight: the loaded ref's relevantWaterHeight, else the cell's exterior
        // water; member reads only, -infinity when there is no water) against his origin plus his body height
        // (CombatSense::BodyHeight: field reads only, worker-safe). Swimming with the head out is NOT underwater.
        bool ActorUnderwater(RE::Actor* a_actor) {
            if (!a_actor) return false;
            return a_actor->GetWaterHeight() > a_actor->GetPositionZ() + CombatSense::BodyHeight(a_actor);
        }
        // cond.ally_downed: bleedout or essential-down (ActorState::IsBleedingOut, the read the can-act fix uses).
        bool ActorDowned(RE::Actor* a_actor) {
            const auto* st = a_actor ? a_actor->AsActorState() : nullptr;
            return st && st->IsBleedingOut();
        }
        // cond.ally_paralysed: the Paralysis actor value is up. Every vanilla Paralysis-archetype magic effect
        // (19 in Skyrim.esm) writes actor value 53 (kParalysis), measured with tools/esp_inspect.py, 2026-10-27.
        bool ActorParalysed(RE::Actor* a_actor) {
            auto* avo = a_actor ? a_actor->AsActorValueOwner() : nullptr;
            return avo && avo->GetActorValue(RE::ActorValue::kParalysis) > 0.0f;
        }
        // Is the foe's combat AI in its flee state? Reads the foe's OWN
        // CombatState (guarded -- the header's IsFleeing() dereferences state
        // unchecked, so spell out the null chain here).
        bool FoeIsFleeing(RE::Actor* a_foe) {
            auto* cc = a_foe ? a_foe->GetActorRuntimeData().combatController : nullptr;
            return cc && cc->state && cc->state->isFleeing;
        }
        // Count live, engaged foes in the follower's own combat group. The
        // traversal now lives in CombatSense.h so Confidence (#23) and the
        // cond.foe_count_at_least gambit read the exact same tally.
        int FoeCount(RE::Actor* a_self) { return CombatSense::FoeCount(a_self); }

        // cond.dark (#65 sibling): is it DARK where a_self stands? The engine
        // exposes no clean per-actor light meter, so this is a HEURISTIC --
        // interior OR night -- the same two reads kCondIsInterior/kCondIsNight
        // already use individually, just OR'd so "cast Magelight when it's
        // dark" covers both the dungeon case and the outdoor-night case in one
        // rule. Fails toward NOT dark on a missing API (Calendar unavailable),
        // matching every other condition's "fail closed, never fabricate" rule.
        // Shared dusk-to-dawn read (20:00-06:00). kCondIsNight and IsDark both
        // key off this one window so it lives in a single place. Fails toward
        // NOT-night when the clock is unavailable, matching every condition's
        // fail-closed rule.
        bool IsNightNow() {
            auto* cal = RE::Calendar::GetSingleton();
            if (!cal) return false;            // no clock -> can't call it night
            const float h = cal->GetHour();    // [0,24)
            return h >= 20.0f || h < 6.0f;     // dusk to dawn
        }
        bool IsDark(RE::Actor* a_self) {
            auto* cell = a_self ? a_self->GetParentCell() : nullptr;
            if (cell && cell->IsInteriorCell()) return true;
            return IsNightNow();               // outdoor-night half of the heuristic
        }

        // Surface the ALL-OCCLUDED fallback (throttled, outside the lock): every
        // qualified foe failed the LoS preference, so the selector fell back to
        // the old distance/HP pick rather than going passive. One line per ~5 s
        // per follower -- enough for the deck log to show the gate deciding,
        // quiet enough not to drown it.
        // "chase cap waived: engaged both ways" -- once per (follower, foe) transition; cleared when no waiver applies.
        void LogChaseCapWaiver(RE::FormID a_self, RE::FormID a_foe) {
            static std::unordered_map<RE::FormID, RE::FormID> s_last;
            if (!a_foe) { s_last.erase(a_self); return; }
            auto& last = s_last[a_self];
            if (last == a_foe) return;
            last = a_foe;
            spdlog::info("[sense] {:08X}: chase cap waived: engaged both ways (Harbinger holds the engagement on {:08X} and it targets him or the player)",
                         a_self, a_foe);
        }

        void LogOccludedFallback(RE::Actor* a_self, int a_count) {
            static std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> s_next;
            const auto now = std::chrono::steady_clock::now();
            auto& nxt = s_next[a_self->GetFormID()];
            if (nxt.time_since_epoch().count() != 0 && now < nxt) return;
            nxt = now + std::chrono::seconds(5);
            spdlog::info("[los] {:08X}: all {} candidate foe(s) occluded -- falling back to "
                         "the unsighted pick (he still engages; the FORCED cast stays held)",
                         a_self->GetFormID(), a_count);
        }

        // Surface the brawl gate ONLY when it suppressed the entire candidate
        // set (a fist-fight opponent was the follower's only "foe"), so a field
        // test can tell "gambit did nothing" from "correctly held fire." Throttled
        // per follower, and called OUTSIDE the combat-group lock.
        void LogBrawlSkip(RE::Actor* a_self, RE::FormID a_foe, int a_count) {
            static std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> s_next;
            const auto now = std::chrono::steady_clock::now();
            auto& nxt = s_next[a_self->GetFormID()];
            if (nxt.time_since_epoch().count() != 0 && now < nxt) return;
            nxt = now + std::chrono::seconds(5);
            spdlog::info("[brawl] {:08X}: held fire -- {} non-hostile foe(s) in group "
                         "(e.g. {:08X}), no real target. Brawl / proving fight?",
                         a_self->GetFormID(), a_count, a_foe);
        }

        // [cluster] the cluster centre cond.foe_multiple_within chose: which foe and how many
        // foes stand within the rule's distance of it (itself excluded). Throttled per
        // follower (5 s, the other selector lines' cadence), OUTSIDE the group lock.
        void LogCluster(RE::Actor* a_self, RE::Actor* a_centre, int a_others, float a_units) {
            static std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> s_next;
            const auto now = std::chrono::steady_clock::now();
            auto& nxt = s_next[a_self->GetFormID()];
            if (nxt.time_since_epoch().count() != 0 && now < nxt) return;
            nxt = now + std::chrono::seconds(5);
            spdlog::debug("[cluster] {:08X}: centre '{}' ({:08X}) has {} other foe(s) within {:.0f}u",
                          a_self->GetFormID(), a_centre->GetName() ? a_centre->GetName() : "?",
                          a_centre->GetFormID(), a_others, a_units);
        }

        // [reach] THE MELEE-ONLY SKIP (fix/mfo-unreachable-flyer): a foe the reach gate
        // took out of this rule's candidates. Throttled per follower (5 s, the brawl /
        // LoS lines' cadence), called OUTSIDE the combat-group lock. a_picked = the foe
        // the rule chose instead (empty = none in reach for this rule).
        void LogReachSkip(RE::Actor* a_self, RE::ActorHandle a_foe, const CombatSense::ReachRead& a_rr,
                          RE::ActorHandle a_picked) {
            static std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> s_next;
            const auto now = std::chrono::steady_clock::now();
            auto& nxt = s_next[a_self->GetFormID()];
            if (nxt.time_since_epoch().count() != 0 && now < nxt) return;
            nxt = now + std::chrono::seconds(5);
            auto fp = a_foe.get();
            auto pp = a_picked.get();
            const char* fn = (fp && fp->GetName()) ? fp->GetName() : "?";
            if (pp) {
                spdlog::info("[reach] {:08X}: '{}' unreachable (flying, {}) -- skipped, attacking '{}' instead",
                             a_self->GetFormID(), fn, CombatSense::ReachText(a_rr),
                             pp->GetName() ? pp->GetName() : "?");
            } else {
                spdlog::info("[reach] {:08X}: '{}' unreachable (flying, {}) -- skipped, no foe in reach "
                             "for this rule", a_self->GetFormID(), fn, CombatSense::ReachText(a_rr));
            }
        }

        // Sightline basis for a SWING rule (marth 2026-09-30: spells and BOWS only). True when
        // the right hand holds a bow or crossbow (a ranged shot), or either hand holds a staff
        // (a staff "swing" casts its spell, so it is a spell measurement). A melee swing,
        // declared melee-only or not, stays on the engine basis.
    }   // namespace -- HoldsBowOrStaff is public (Evaluator.h): the ch.20 pin asks it too
    bool HoldsBowOrStaff(RE::Actor* a_actor) {
            if (!a_actor) return false;
            if (auto* r = a_actor->GetEquippedObject(false))
                if (auto* w = r->As<RE::TESObjectWEAP>()) {
                    const auto t = w->GetWeaponType();
                    if (t == RE::WEAPON_TYPE::kBow || t == RE::WEAPON_TYPE::kCrossbow) return true;
                }
            for (const bool left : { false, true })
                if (auto* o = a_actor->GetEquippedObject(left))
                    if (auto* w = o->As<RE::TESObjectWEAP>(); w && w->GetWeaponType() == RE::WEAPON_TYPE::kStaff)
                        return true;
            return false;
    }
    RE::NiPointer<RE::Actor> CurrentTargetIfTrackable(RE::Actor* a_self) {
        if (!a_self) return nullptr;
        auto tgt = a_self->GetActorRuntimeData().currentCombatTarget.get();
        if (!tgt || tgt->IsDead() || tgt->IsDisabled()) return nullptr;
        if (APMFBridge::IsSubstrateAnchor(tgt->GetFormID())) return nullptr;   // Harbinger's anchor is never a foe (v26)
        // The SAME trackability gates the group scan applies (3D loaded, present in the group's
        // targets and not kTargetLost): what ends a Harbinger ch.20 pin must also stop this path
        // choosing the foe, or an ended pin re-pins onto a foe Harbinger cannot track, at gambit
        // cadence (apmf/Excursion.cpp PinTarget's no-loop rule). ONE group read lock, nothing else
        // inside it (#23).
        if (!tgt->Is3DLoaded()) return nullptr;
        {
            auto* cc = a_self->GetActorRuntimeData().combatController;
            if (!cc || !cc->combatGroup) return nullptr;
            bool trackable = false;
            RE::BSReadLockGuard lk(cc->combatGroup->lock);
            for (const auto& t : cc->combatGroup->targets) {
                if (t.targetHandle.native_handle() != tgt->GetHandle().native_handle()) continue;
                trackable = !t.flags.any(RE::CombatTarget::Flags::kTargetLost);
                break;
            }
            if (!trackable) return nullptr;
        }
        if (!tgt->IsHostileToActor(a_self)) return nullptr;   // don't act in a brawl
        return tgt;
    }

    namespace {

        // Pick a foe from the follower's OWN COMBAT GROUP.
        //
        // Not a world sweep. The engine already tracks who is in this fight, so
        // this is both cheaper than walking highActorHandles and more correct --
        // a swept list could name someone the follower is not engaged with, and
        // the targeting hook only redirects among actors the engine considers
        // valid anyway (#59).
        //
        // Returns an empty handle when there is no candidate, which reads as
        // "condition false" and the rule falls through.
        //
        // a_reachGate (fix/mfo-unreachable-flyer): the rule's action is a SWING (Attack /
        // Power attack) and the follower is MELEE-ONLY (Actuation::MeleeOnly), so a foe
        // that is airborne out of his melee reach (CombatSense::OutOfMeleeReach) is not a
        // candidate: he picks a reachable foe if there is one, and the target pin follows
        // that choice. Other actions (casts, equips, drinks) are never gated.
        // a_reachSlack = Scheduler::ReachHoldSlack (-64 u while the reach hold holds him),
        // so the picker reads the SAME line as the ch.23 hold and Fire (review U3).
        // a_ownRay: the rule casts a spell or swings as a non-melee-only (ranged) follower, so
        // the LoS preference uses Sightline::Basis::Own (MFO's ray), else the engine basis.
        // a_touchSpell: the rule's spell has Touch delivery (the ch.24 offense approach then closes to touch range
        // instead of holding the mage standoff).
        RE::ActorHandle PickFoe(RE::Actor* a_self, RE::Actor* a_player,
                                const std::string& a_op, float a_param, bool a_reachGate,
                                float a_reachSlack, bool a_ownRay, bool a_touchSpell = false) {
            RE::ActorHandle best;
            if (!a_self) return best;

            // TARGET-RELATIVE RANGE (marth): "foe targeted within/beyond range"
            // reads the distance to the follower's CURRENT combat target -- the foe
            // they are actually engaged with -- NOT the nearest foe of that range.
            // This is what makes an equip-melee "targeted within" / equip-ranged
            // "targeted beyond" PAIR key off the SAME foe. The old any-foe scan let
            // a DISTANT foe satisfy "beyond" while the follower was toe-to-toe with
            // a close one, so a bow gambit fought his own AI for the melee he was
            // already in -- the observed equip thrash (D5/H6). No current target ->
            // the condition is false and the rule falls through. Reads only the
            // handle (no combat-group lock); brawl gate still applies.
            //
            // "Foe targeted: Unholy" (marth 2026-10-12) rides the SAME current-target path: it
            // holds only when the foe the follower is fighting is Unholy; it never scans the
            // group for some other Unholy foe and never switches the target to it. No distance test.
            if (a_op == Vocab::kCondFoeWithinRange || a_op == Vocab::kCondFoeBeyondRange ||
                a_op == Vocab::kCondFoeIsUnholy) {
                // The trackability gates (dead/disabled, 3D loaded, in the group's targets and not
                // kTargetLost, hostile) live in CurrentTargetIfTrackable, shared with the Scheduler's
                // silver-hold demotion so both read ONE definition of "usable current target".
                // ONE group read lock inside, nothing nested (#23); this branch returns before the
                // chase-cap computation.
                auto tgt = CurrentTargetIfTrackable(a_self);
                if (!tgt) return best;
                if (a_reachGate) {
                    CombatSense::ReachRead rr;
                    if (CombatSense::OutOfMeleeReach(a_self, tgt.get(), a_reachSlack, &rr)) {
                        LogReachSkip(a_self, tgt->GetHandle(), rr, {});
                        return best;
                    }
                }
                if (a_op == Vocab::kCondFoeIsUnholy) {
                    // What the load order's silver bonuses hit (ClickUp 86e3p2gp9): the live
                    // SilverPerk / silver-enchantment conditions, pre-read once. Outside the group lock.
                    if (Logistics::IsUnholy(tgt.get())) best = tgt->GetHandle();
                    return best;
                }
                const float d  = a_self->GetPosition().GetDistance(tgt->GetPosition());
                const bool  ok = (a_op == Vocab::kCondFoeWithinRange) ? (d <= a_param)
                                                                      : (d > a_param);
                if (ok) best = tgt->GetHandle();
                return best;
            }

            auto& rt = a_self->GetActorRuntimeData();
            auto* cc = rt.combatController;
            if (!cc || !cc->combatGroup) return best;

            // Lowest `score` wins. Distance for the nearest-style selectors, HP
            // for the HP ones (negated for "highest"). A gate `continue`s a foe
            // that does not qualify at all.
            //
            // LoS PREFERENCE (soft, fail-open): two parallel bests -- the best
            // SIGHTED candidate (verdict Visible or Unknown) and the best
            // overall. The sighted one wins when it exists; when EVERY
            // candidate is measured Occluded, fall back to the old pick so the
            // follower still engages (repositioning is the AI's job; only the
            // FORCED cast requires sight, in Actuation). Unknown counts as
            // sighted on purpose: a cold cache or a runtime that cannot
            // raycast must behave exactly like today, not go passive.
            float bestScore    = std::numeric_limits<float>::max();
            float bestVisScore = std::numeric_limits<float>::max();
            RE::ActorHandle bestVis;
            int   qualified    = 0;       // candidates that passed every gate
            bool  realVisible  = false;   // a candidate measured Visible (Unknown passes the pick but is NEUTRAL for the ch.24 dwell)
            std::vector<RE::FormID> wantLoS;   // measured NEXT tick, on main
            // a_ownRay (the CALLER's class): this rule's action is a SPELL cast or a
            // ranged swing, so its LoS preference reads MFO's own ray verdict; any
            // other rule (a melee-only swing, Wait, ...) keeps the engine basis.
            const Sightline::Basis losBasis = a_ownRay ? Sightline::Basis::Own : Sightline::Basis::Engine;
            const auto selfID  = a_self->GetFormID();
            const auto selfPos = a_self->GetPosition();
            int         nonHostile = 0;   // brawl gate: foes skipped as non-hostile
            RE::FormID  lastNH     = 0;

            // Compute the chase cap ONCE, and BEFORE taking the combat-group lock.
            // ChaseRadius -> Confidence::Of -> CombatSense::FoeLoad ALSO reads
            // cc->combatGroup under that same lock (#23). Calling it inside the
            // loop below (as this used to) would nest a read-lock inside the read
            // lock we hold here -- benign only until the main thread's combat AI
            // takes the WRITE lock between the two acquisitions, at which point
            // both threads spin forever (worker holds read#1, waits on read#2;
            // main holds the write bit, waits for readers to drain). Hoisting it
            // out removes the nesting entirely -- and the cap is per-follower, not
            // per-candidate, so this is also strictly less work.
            const float chaseCap = Confidence::ChaseRadius(a_self);
            // CHASE CAP WAIVER (marth 2026-10-19: "Keep it if the foe is also engaged with the follower"): a foe past the
            // cap stays a candidate while Harbinger holds the engagement on it (the ch.20 pin or the ch.21 held entry)
            // AND the foe's own combat target is this follower. Both reads take APMFBridge's g_mx, so they are made here,
            // BEFORE the combat-group lock, never inside it.
            RE::FormID heldFoeID = 0, entryFoeID = 0;
            {
                const auto pinH = APMFBridge::PinnedTarget(a_self->GetFormID());
                if (auto pp = pinH.get(); pp) heldFoeID = pp->GetFormID();
                RE::FormID et = 0;
                if (APMFBridge::CombatEntryStateOf(a_self->GetFormID(), &et) == APMFBridge::EntryState::Standing) entryFoeID = et;
            }
            // NOT-ENGAGED GIVE-UPS (Harbinger ABI v31, marth 2026-10-27): a foe Harbinger dropped as not engaged
            // (past the engage range, or no path progress) is given up for this follower until its state changes
            // (apmf/CombatEntry.cpp). It is not a candidate here, so no rule chooses it and gets a Suppressed pin
            // (an opaque NoOp that would block every lower rule each pass). Read ONCE, BEFORE the group lock:
            // EngageGiveUpsOf runs the lift check (actor reads) and takes the bridge's leaf mutex. Empty below ABI 31.
            const std::vector<RE::FormID> givenUp = APMFBridge::EngageGiveUpsOf(a_self->GetFormID());
            const auto isGivenUp = [&givenUp](RE::FormID a_fid) {
                return std::find(givenUp.begin(), givenUp.end(), a_fid) != givenUp.end();
            };
            RE::FormID waivedFoe = 0;   // the foe the waiver kept this pass (logged once per transition, after the lock)
            // CARD G6 (cond.foe_attacking_my_summon): the live actors this follower commands, from the card G5 mirror.
            // Read ONCE, BEFORE the group lock (it takes SelfStatus's leaf mutex and may post a refresh). Empty (no
            // summon, or no fresh measurement) = no foe can qualify, so the rule falls through.
            std::vector<RE::FormID> mySummons;
            if (a_op == Vocab::kCondFoeAttackingMySummon) {
                mySummons = SelfStatus::CommandedLive(a_self);
                if (mySummons.empty()) return best;
            }
            // The reach gate's own height read, once and before the lock (pure reads).
            const float selfHeight = a_reachGate ? CombatSense::BodyHeight(a_self) : 0.0f;
            RE::ActorHandle          reachSkipped;   // the first foe the reach gate skipped
            CombatSense::ReachRead   reachSkippedRead;

            // CLUSTER PRE-PASS (cond.foe_multiple_within). A foe's cluster count needs EVERY
            // engaged foe's position, not just the ones the scan below lets through, so it
            // is measured first: ONE read-lock pass that only copies (handle, position) of
            // the live, not-lost foes (the CombatSense::FoeCount filters, #23: reads only,
            // nothing else inside), released before anything else runs. Inside the lock
            // this pre-pass reads only handle, flags and position, like CombatSense::FoeCount.
            // The engine calls (Is3DLoaded, the brawl gate) are made after the lock. The main
            // scan below makes its own gate calls inside the group lock, as before. clusterOthers maps a foe's handle to the number
            // of OTHER members within a_param units, for foes with at least 2 (a cluster of
            // 3+); an absent foe does not qualify. The chase cap does not limit members:
            // the cluster is measured foe to foe, the cap only limits who may be CHOSEN.
            std::unordered_map<std::uint32_t, int> clusterOthers;
            if (a_op == Vocab::kCondFoeMultipleWithin && a_param > 0.0f) {
                struct Member { RE::ActorHandle h; RE::NiPoint3 pos; };
                std::vector<Member> raw;
                {
                    RE::BSReadLockGuard lk(cc->combatGroup->lock);
                    for (const auto& t : cc->combatGroup->targets) {
                        auto ptr  = t.targetHandle.get();   // HOLD the NiPointer
                        auto* foe = ptr.get();
                        if (!foe || foe == a_self) continue;
                        if (APMFBridge::IsSubstrateAnchor(foe->GetFormID())) continue;   // never a foe (v26)
                        if (isGivenUp(foe->GetFormID())) continue;   // given up (ABI v31): not a cluster member either
                        if (foe->IsDead() || foe->IsDisabled()) continue;
                        if (t.flags.any(RE::CombatTarget::Flags::kTargetLost)) continue;
                        raw.push_back({ t.targetHandle, foe->GetPosition() });
                    }
                }
                std::vector<Member> mem;
                for (const auto& m : raw) {
                    auto ptr  = m.h.get();
                    auto* foe = ptr.get();
                    if (!foe || !foe->Is3DLoaded() || !foe->IsHostileToActor(a_self)) continue;   // brawl partners do not count
                    mem.push_back(m);
                }
                for (std::size_t i = 0; i < mem.size(); ++i) {
                    int others = 0;
                    for (std::size_t j = 0; j < mem.size(); ++j)
                        if (i != j && mem[i].pos.GetDistance(mem[j].pos) <= a_param) ++others;
                    if (others >= 2) clusterOthers[mem[i].h.native_handle()] = others;
                }
            }
            // The group is shared mutable engine state; read it under its own
            // lock, and do NOTHING but read inside.
            {
                RE::BSReadLockGuard lk(cc->combatGroup->lock);
                for (const auto& t : cc->combatGroup->targets) {
                    auto ptr = t.targetHandle.get();
                    auto* foe = ptr.get();
                    if (!foe || foe == a_self) continue;
                    if (APMFBridge::IsSubstrateAnchor(foe->GetFormID())) continue;   // Harbinger's anchor is never a foe (v26)
                    if (isGivenUp(foe->GetFormID())) continue;   // given up after a not-engaged end (ABI v31, above)
                    if (foe->IsDead() || foe->IsDisabled()) continue;

                    // The engine has lost track of this one -- fled, hidden,
                    // undetected. Latching onto it would point the follower at
                    // something they cannot perceive, which is the same failure
                    // #59 guards against, one layer up.
                    if (t.flags.any(RE::CombatTarget::Flags::kTargetLost)) continue;

                    // 3D not loaded: a foe Harbinger's ch.20 pin cannot track (it ends a
                    // pin on an unloaded target). Skipping it here keeps "the gambit chose
                    // this foe" meaning "MFO sees it trackable", which is what licenses
                    // re-pinning a foe whose pin ended (apmf/Excursion.cpp PinTarget).
                    if (!foe->Is3DLoaded()) continue;

                    // BRAWL / PROVING-FIGHT GATE (#34): the engine keeps a
                    // NON-HOSTILE sparring partner in the combat group -- a tavern
                    // brawl, or the Companions' proving fight vs Vilkas. Latching a
                    // real attack or offensive spell onto them turns a fist-fight
                    // into an assault (a bounty, a broken quest, a friend made an
                    // enemy). A foe the follower is not actually hostile to is never
                    // a valid gambit target. IsHostileToActor is the engine's own
                    // relationship+combat read (proven available in Probe). Skips
                    // are counted and surfaced after the lock (see LogBrawlSkip).
                    //
                    // TRADE-OFF (kept deliberately): a real foe attacking only the
                    // PLAYER can read non-hostile-to-follower for the brief window
                    // before aggro propagates, so the follower may not pre-empt it.
                    // That window self-corrects, and the alternative -- exempting
                    // the "attacking player" selector from this gate -- would let a
                    // follower join the player's BRAWL (the opponent is swinging at
                    // the player too), which is the exact bug this closes. The
                    // [brawl] log surfaces real passivity if the soak shows any.
                    if (!foe->IsHostileToActor(a_self)) {
                        ++nonHostile; lastNH = foe->GetFormID();
                        continue;
                    }

                    const float dist = selfPos.GetDistance(foe->GetPosition());

                    // CONFIDENCE CHASE CAP (#22): never auto-select a foe beyond
                    // the follower's confidence-scaled chase radius, so a distance-
                    // blind selector ("attack the weakest / nearest / undead ...")
                    // can't march him across a pack to a far target (Erik's Falmer
                    // charge). Hurt/mobbed shrinks it; healthy widens it. (The
                    // target-relative range conditions returned above, so they
                    // never reach this scan.)
                    if (dist > chaseCap) {
                        const auto fid = foe->GetFormID();
                        // marth 2026-11-13: fighting HIM OR the PLAYER is enough. The rule is Iaus::ChaseWaived, the one reader.
                        if (!Iaus::ChaseWaived(fid, heldFoeID, entryFoeID,
                                               FoeTargets(foe, a_self) || FoeTargets(foe, RE::PlayerCharacter::GetSingleton()))) continue;
                        if (!waivedFoe) waivedFoe = fid;
                    }

                    float score = dist;   // default for the gate-style selectors

                    if (a_op == Vocab::kCondFoeAny) {
                        score = dist;
                    } else if (a_op == Vocab::kCondFoeLowestHp || a_op == Vocab::kCondFoeHpBelow) {
                        const float hp = Vocab::HealthPct(foe);
                        if (a_op == Vocab::kCondFoeHpBelow && hp >= a_param) continue;
                        score = hp;
                    } else if (a_op == Vocab::kCondFoeHighestHp) {
                        score = -Vocab::HealthPct(foe);
                    } else if (a_op == Vocab::kCondFoeHighestLevel) {
                        score = -static_cast<float>(foe->GetLevel());
                    } else if (a_op == Vocab::kCondFoeAttackingPlayer) {
                        if (!FoeTargets(foe, a_player)) continue;
                    } else if (a_op == Vocab::kCondFoeAttackingMe) {
                        if (!FoeTargets(foe, a_self)) continue;
                    } else if (a_op == Vocab::kCondFoeAttackingAlly) {
                        // Taunt S2 (Docs/TAUNT-DESIGN.md 4.1): the foe's combat target is a PARTY member other than
                        // this follower. The target is HELD for the test; nearest foe wins (score = dist).
                        auto tp = foe->GetActorRuntimeData().currentCombatTarget.get();
                        if (!tp.get() || tp.get() == a_self || !Taunt::IsPartyMember(tp.get())) continue;
                    } else if (a_op == Vocab::kCondFoeAttackingMySummon) {
                        // Card G6: the foe's combat target is one of this follower's live commanded actors (read
                        // before the lock, above). The target is HELD for the test. Nearest foe wins (score = dist).
                        auto tp = foe->GetActorRuntimeData().currentCombatTarget.get();
                        if (!tp.get() ||
                            std::find(mySummons.begin(), mySummons.end(), tp->GetFormID()) == mySummons.end()) continue;
                    } else if (a_op == Vocab::kCondFoeAttackingMeMelee) {
                        // Targeting the follower AND swinging steel (not a bow, not a
                        // spell) -- the "peel this one off me" rule for a mixed pack.
                        if (!FoeTargets(foe, a_self) || FoeIsRanged(foe) || FoeIsCaster(foe)) continue;
                        // A staff is a ranged caster tool, not melee (Fable).
                        if (auto* rw = foe->GetEquippedObject(false); rw)
                            if (auto* w = rw->As<RE::TESObjectWEAP>();
                                w && w->GetWeaponType() == RE::WEAPON_TYPE::kStaff) continue;
                    } else if (a_op == Vocab::kCondFoeAttackingMeRanged) {
                        if (!FoeTargets(foe, a_self) || !FoeIsRanged(foe)) continue;
                    } else if (a_op == Vocab::kCondFoeIsUndead) {
                        if (!RaceHasKeyword(foe, "ActorTypeUndead")) continue;
                    } else if (a_op == Vocab::kCondFoeIsDragon) {
                        if (!RaceHasKeyword(foe, "ActorTypeDragon")) continue;
                    } else if (a_op == Vocab::kCondFoeIsDragonFlying) {
                        if (!RaceHasKeyword(foe, "ActorTypeDragon") || !CombatSense::IsAirborne(foe)) continue;
                    } else if (a_op == Vocab::kCondFoeIsDragonLanded) {
                        if (!RaceHasKeyword(foe, "ActorTypeDragon") || CombatSense::IsAirborne(foe)) continue;
                    } else if (a_op == Vocab::kCondFoeIsDaedra) {
                        if (!RaceHasKeyword(foe, "ActorTypeDaedra")) continue;
                    } else if (a_op == Vocab::kCondFoeIsSummoned) {
                        if (!FoeIsSummoned(foe)) continue;
                    } else if (a_op == Vocab::kCondFoeIsMechanical) {
                        if (!FoeIsMechanical(foe)) continue;
                    } else if (a_op == Vocab::kCondFoeMultipleWithin) {
                        // CENTRE of a cluster: most other foes within the distance wins;
                        // ties go to the one nearest the follower (the + dist term, always
                        // far below one foe's worth of the 100000 weight).
                        auto it = clusterOthers.find(t.targetHandle.native_handle());
                        if (it == clusterOthers.end()) continue;
                        score = -static_cast<float>(it->second) * 100000.0f + dist;
                    } else if (a_op == Vocab::kCondFoeIsCaster) {
                        if (!FoeIsCaster(foe)) continue;
                    } else if (a_op == Vocab::kCondFoeIsRanged) {
                        if (!FoeIsRanged(foe)) continue;
                    } else if (a_op == Vocab::kCondFoeWeakerThanMe) {
                        if (foe->GetLevel() >= a_self->GetLevel()) continue;
                    } else if (a_op == Vocab::kCondFoeStrongerThanMe) {
                        if (foe->GetLevel() <= a_self->GetLevel()) continue;
                    } else if (a_op == Vocab::kCondFoeBlocking) {
                        if (!foe->IsBlocking()) continue;
                    } else if (a_op == Vocab::kCondFoeFleeing) {
                        if (!FoeIsFleeing(foe)) continue;
                    } else if (a_op == Vocab::kCondFoeWeakFire) {
                        if (!IsWeakTo(foe, RE::ActorValue::kResistFire)) continue;
                    } else if (a_op == Vocab::kCondFoeWeakFrost) {
                        if (!IsWeakTo(foe, RE::ActorValue::kResistFrost)) continue;
                    } else if (a_op == Vocab::kCondFoeWeakShock) {
                        if (!IsWeakTo(foe, RE::ActorValue::kResistShock)) continue;
                    }

                    // MELEE-ONLY REACH GATE (a_reachGate): a swing rule of a melee-only
                    // follower never names a foe airborne out of his reach. Checked after
                    // the selector's own gates, so the [reach] line only names a foe this
                    // rule would otherwise have chosen.
                    if (a_reachGate) {
                        CombatSense::ReachRead rr;
                        if (CombatSense::OutOfMeleeReach(a_self, foe, a_reachSlack, &rr, selfHeight)) {
                            if (!reachSkipped) { reachSkipped = t.targetHandle; reachSkippedRead = rr; }
                            continue;
                        }
                    }

                    // Every gate passed -- a real candidate. Queue its LoS
                    // measurement (runs on the MAIN thread next frame, #72:
                    // collect ids here, act after the lock) and read the
                    // CACHED verdict for this tick's preference.
                    ++qualified;
                    wantLoS.push_back(foe->GetFormID());
                    const auto losV = Sightline::Check(selfID, foe->GetFormID(), losBasis);
                    if (losV == Sightline::Verdict::Visible) realVisible = true;
                    if (losV != Sightline::Verdict::Occluded) {
                        if (score < bestVisScore) { bestVisScore = score; bestVis = t.targetHandle; }
                    }

                    if (score < bestScore) { bestScore = score; best = t.targetHandle; }
                }
            }
            // OUTSIDE the group lock: ask the main thread to (re)measure LoS
            // for this tick's candidates so the next tick reads warm verdicts.
            if (!wantLoS.empty()) Sightline::Want(selfID, std::move(wantLoS), losBasis);

            // The sighted best wins; the unsighted overall best is the
            // fallback so an all-occluded pack never reads as "no foe".
            if (bestVis) {
                best = bestVis;
                // Sight is back (a fresh Sightline verdict, never a reused one): the ch.24 offense approach ends once it has held.
                if (a_ownRay && realVisible) APMFBridge::NoteOffenseSight(selfID);
            } else if (best && qualified > 0) {
                LogOccludedFallback(a_self, qualified);
                // Every candidate is occluded: walk toward the pinned foe to regain sight (ClickUp 86e3m5ff8).
                if (a_ownRay) {
                    if (auto bp = best.get())
                        APMFBridge::ServiceOffenseApproach(selfID, bp->GetFormID(), a_touchSpell);
                }
            }
            LogChaseCapWaiver(selfID, waivedFoe);
            // Held fire in a brawl: the only "foes" were non-hostile and nothing
            // real was selected. Log outside the group lock (throttled).
            if (nonHostile > 0 && !best) LogBrawlSkip(a_self, lastNH, nonHostile);
            if (reachSkipped) LogReachSkip(a_self, reachSkipped, reachSkippedRead, best);
            if (a_op == Vocab::kCondFoeMultipleWithin && best) {
                if (auto it = clusterOthers.find(best.native_handle()); it != clusterOthers.end()) {
                    auto cp = best.get();
                    if (cp) LogCluster(a_self, cp.get(), it->second, a_param);
                }
            }
            return best;
        }

        // Pick the lowest-HP TEAMMATE under a_param pct, within the shared-kill
        // radius. Walks the maintained g_active list (not a world sweep), which
        // is updated on the same serial SKSE task this evaluator runs on, so it
        // is stable here. Yields both the truth value and the ally target.
        //
        // The PLAYER counts as an ally too (marth): an ally-targeted support/heal
        // gambit should be able to name the player, so a low-health player is a
        // valid pick alongside the follower's teammates. The follower themselves
        // is still excluded here (ally != self) -- self is a separate subject.
        //
        // a_healSpell (fix/mfo-can-act, review C2): when the rule's action is a HEAL
        // cast, only allies inside that spell's normal reach with line of sight
        // (Actuation::HealInReach, the same test CastAuto's picker makes) are
        // candidates, so the rule names the most-hurt ally it can actually heal
        // instead of an out-of-reach one it would decline every lap. nullptr = no
        // reach filter (every other action). The candidates are Want()ed so the LoS
        // cache is warm next lap (Unknown passes, as everywhere).
        // How long PickAlly's heal pick trusts a measured Occluded (see its use).
        // Sized from the cadence (principle 9): above the per-follower service
        // period (133 ms x party, ~1.3 s for ten) plus the frame the measurement
        // waits for, so the re-measure always lands inside it.
        constexpr float kHealLosTrustS = 3.0f;

        RE::ActorHandle PickAlly(RE::Actor* a_self, RE::Actor* a_player, float a_param,
                                 RE::SpellItem* a_healSpell = nullptr) {
            RE::ActorHandle best;
            if (!a_self) return best;
            const auto selfPos = a_self->GetPosition();
            const float radius = Config::g_sharedRadius.load();
            // HEAL boundary fix: clamp the TOP so a "heal ally below 100%" pick does
            // not chase a topped-off ally forever (see Vocab::kHealFull).
            float lowest = std::min(a_param, Vocab::kHealFull);   // strictly under this
            std::vector<RE::FormID> sightWant;
            auto consider = [&](RE::Actor* ally) {
                if (!ally || ally == a_self) return;
                if (ally->IsDead() || ally->IsDisabled()) return;
                if (selfPos.GetDistance(ally->GetPosition()) > radius) return;
                const float hp = Vocab::HealthPct(ally);
                if (hp >= lowest) return;
                if (a_healSpell) {
                    sightWant.push_back(ally->GetFormID());
                    // THE STANDING CLAIM'S RECIPIENT IS NEVER DROPPED FOR LINE OF SIGHT
                    // (field 2026-09-30b; marth: "Shouldnt it charge and hold the heal and
                    // then fire as soon as los is clear."). A downed ally flickers
                    // Occluded / Visible under the own-ray basis; dropping him skipped the
                    // heal rule for that lap, its claim's refresh went stale and the sweep
                    // released it (Herd, 28 s to the first landing). The incumbent is
                    // tested for REACH only; the rule keeps running, keeps refreshing the
                    // claim, and the engine fires when sight clears. Sightline still
                    // decides the INITIAL pick: every other candidate keeps HealInReach
                    // plus the trusted-Occluded skip below.
                    // EITHER hand's standing claim (feat/mfo-perhand-heal: one recipient per hand).
                    bool incumbent = false;
                    for (const std::int32_t h : { APMFBridge::kApmfHandLeft, APMFBridge::kApmfHandRight })
                        incumbent = incumbent ||
                                    (APMFBridge::GetHealCastSpell(a_self->GetFormID(), h) == a_healSpell->GetFormID() &&
                                     APMFBridge::GetHealCastTarget(a_self->GetFormID(), h) == ally->GetFormID());
                    if (incumbent) {
                        if (Actuation::HealRecipientUnreachable(a_self, ally, a_healSpell)) return;
                    } else {
                        if (!Actuation::HealInReach(a_self, ally, a_healSpell)) {
                            // Once per fight per follower: say when REACH alone dropped the ally.
                            const char* src = nullptr;
                            const float reach = Actuation::HealReach(a_healSpell, &src);
                            const float dist  = selfPos.GetDistance(ally->GetPosition());
                            if (dist > reach) {
                                static std::unordered_map<RE::FormID, bool> s_loggedFight;
                                if (!APMFBridge::InCombat(a_self)) s_loggedFight.erase(a_self->GetFormID());
                                else if (!s_loggedFight[a_self->GetFormID()]) {
                                    s_loggedFight[a_self->GetFormID()] = true;
                                    spdlog::info("[heal] {:08X} dropped ally {:08X} for reach: dist {:.0f} > reach {:.0f} (source: {}, spell {:08X})",
                                                 a_self->GetFormID(), ally->GetFormID(), dist, reach,
                                                 src ? src : "?", a_healSpell->GetFormID());
                                }
                            }
                            return;
                        }
                        // A RECENT OCCLUDED STILL COUNTS (field 2026-09-29). HealInReach
                        // reads the 1 s cache, and past it an Occluded ages into Unknown,
                        // which passes. The re-measure this lap's Want asks for lands a
                        // service period later, so the last verdict is trusted for
                        // kHealLosTrustS here: an ally who steps into view is re-measured
                        // Visible on the next lap, one never re-measured falls back to
                        // Unknown after it. Self never reaches this (excluded above).
                        if (Sightline::CheckWithin(a_self->GetFormID(), ally->GetFormID(), kHealLosTrustS,
                                                   Sightline::Basis::Own) ==
                            Sightline::Verdict::Occluded)
                            return;
                    }
                }
                lowest = hp; best = ally->GetHandle();
            };
            for (const auto& h : Followers::g_active) {
                auto ptr = h.get();   // HOLD the NiPointer (Targeting rule)
                consider(ptr.get());
            }
            consider(a_player);   // the player is an ally candidate too
            if (!sightWant.empty()) Sightline::Want(a_self->GetFormID(), std::move(sightWant), Sightline::Basis::Own);
            return best;
        }

        // The ALLY STATE selectors (cond.ally_downed / _paralysed / _poisoned / _underwater, marth 2026-10-27): the
        // NEAREST teammate in the state, within the shared radius, and that ally becomes the target. The candidate set
        // is PickAlly's exactly: the maintained g_active list (not the follower himself, not dead or disabled) PLUS the
        // PLAYER. No HP threshold, no heal-reach filter (a rule that needs reach is the action's job, as with every
        // non-heal ally cast). Poisoned reads the SelfStatus mirror (any actor, main-thread refresh); the other three
        // are plain member reads.
        RE::ActorHandle PickAllyState(RE::Actor* a_self, RE::Actor* a_player, const std::string& a_op) {
            RE::ActorHandle best;
            if (!a_self) return best;
            const auto selfPos = a_self->GetPosition();
            const float radius = Config::g_sharedRadius.load();
            float nearest = (std::numeric_limits<float>::max)();
            auto consider = [&](RE::Actor* ally) {
                if (!ally || ally == a_self) return;
                if (ally->IsDead() || ally->IsDisabled()) return;
                const float d = selfPos.GetDistance(ally->GetPosition());
                if (d > radius || d >= nearest) return;
                bool in = false;
                if      (a_op == Vocab::kCondAllyDowned)     in = ActorDowned(ally);
                else if (a_op == Vocab::kCondAllyParalysed)  in = ActorParalysed(ally);
                else if (a_op == Vocab::kCondAllyPoisoned)   in = SelfStatus::Poisoned(ally);
                else if (a_op == Vocab::kCondAllyUnderwater) in = ActorUnderwater(ally);
                if (!in) return;
                nearest = d; best = ally->GetHandle();
            };
            for (const auto& h : Followers::g_active) {
                auto ptr = h.get();   // HOLD the NiPointer (Targeting rule)
                consider(ptr.get());
            }
            consider(a_player);   // the player is an ally candidate too, as in PickAlly
            return best;
        }

        // Evaluate ONE condition. Pure read. a_self is the follower; a_player
        // is the player, passed in rather than fetched so this stays a pure
        // function of its inputs (and so the caller controls whose state is
        // read -- INVARIANTS #14/#15).
        bool ConditionTrue(const Gambit& a_g, RE::Actor* a_self, RE::Actor* a_player) {
            const auto& op = a_g.conditionOpcode;
            const float p  = a_g.conditionParam;   // a percentage in [0,1] for the *below thresholds

            // HEAL boundary fix: an HP-below threshold of 100% (p >= 1.0) otherwise
            // NEVER stops -- HealthPct asymptotes to but rarely equals 1.0, so a
            // topped-off target keeps satisfying "HP below 100%". Clamp the TOP to
            // Vocab::kHealFull (99.95%) so a full target stops triggering; thresholds
            // under 100% are unchanged (min keeps them). MP/SP-below are not heals.
            const float hpP = std::min(p, Vocab::kHealFull);
            if (op == Vocab::kCondAlways)        return true;
            if (op == Vocab::kCondSelfHpBelow)   return Vocab::HealthPct(a_self)  < hpP;
            if (op == Vocab::kCondSelfMpBelow)   return Vocab::MagickaPct(a_self) < p;
            if (op == Vocab::kCondSelfSpBelow)   return Vocab::StaminaPct(a_self) < p;
            if (op == Vocab::kCondPlayerHpBelow) return Vocab::HealthPct(a_player) < hpP;

            // Self ABOVE gates -- the mirror trio.
            if (op == Vocab::kCondSelfHpAbove)   return Vocab::HealthPct(a_self)  > p;
            if (op == Vocab::kCondSelfMpAbove)   return Vocab::MagickaPct(a_self) > p;
            if (op == Vocab::kCondSelfSpAbove)   return Vocab::StaminaPct(a_self) > p;

            // World gates.
            if (op == Vocab::kCondIsInterior) {
                auto* cell = a_self ? a_self->GetParentCell() : nullptr;
                return cell && cell->IsInteriorCell();
            }
            if (op == Vocab::kCondIsNight) return IsNightNow();
            if (op == Vocab::kCondDark) return IsDark(a_self);

            // SITUATIONAL STATE gates (ClickUp 86e3g81x0): reads of the follower (or the player), no target.
            if (op == Vocab::kCondSelfUnderwater) return ActorUnderwater(a_self);
            if (op == Vocab::kCondSelfPoisoned)   return SelfStatus::Poisoned(a_self);   // main-thread mirror (SelfStatus.h)
            if (op == Vocab::kCondSelfHasSummon)  return SelfStatus::HasSummon(a_self);  // card G5, same mirror, stale = false
            if (op == Vocab::kCondSelfNoSummon)   return SelfStatus::NoSummon(a_self);   // card G5, same mirror, stale = false
            if (op == Vocab::kCondPlayerSneaking) return a_player && a_player->IsSneaking();

            // Foe-COUNT gate -- reads the group, picks no target.
            if (op == Vocab::kCondFoeCountAtLeast)
                return FoeCount(a_self) >= static_cast<int>(p);

            // LOGISTICS SUPPLY CONDITIONS (§4.8.1). Pure reads of the NAMED
            // follower's own inventory/ammo (#14). p is a COUNT threshold, not a
            // percentage. These walk the inventory, so they belong only in the
            // logistics table's ~1 s tick (see Vocabulary.h) -- but ConditionTrue
            // does not know which table it is in, so it just answers the read;
            // #28 forbids second-guessing where the player put a rule.
            if (op == Vocab::kCondSelfLowHealthPotion)
                return Logistics::CountPotions(a_self, RE::ActorValue::kHealth)  < static_cast<int>(p);
            if (op == Vocab::kCondSelfLowStaminaPotion)
                return Logistics::CountPotions(a_self, RE::ActorValue::kStamina) < static_cast<int>(p);
            if (op == Vocab::kCondSelfLowMagickaPotion)
                return Logistics::CountPotions(a_self, RE::ActorValue::kMagicka) < static_cast<int>(p);
            // ARROWS / BOLTS carried below N. No bow gate (marth): whether a
            // follower should gather ammo is THIS rule's job to say, not a
            // hidden precondition. Separate opcodes -- arrows and bolts are
            // different gambits. p is a COUNT.
            if (op == Vocab::kCondSelfOutOfArrows)
                return Logistics::ArrowCount(a_self) < static_cast<int>(p);
            if (op == Vocab::kCondSelfOutOfBolts)
                return Logistics::BoltCount(a_self)  < static_cast<int>(p);
            // ENCUMBRANCE GATE. p is a FRACTION of the follower's carry cap
            // ([0,1], the Percent-param convention -- the board shows it as a
            // %). Fails toward FALSE (never over-encumbered) on an unreadable
            // actor, same fail-closed default as everything here.
            if (op == Vocab::kCondSelfCarryWeightAbove) {
                if (!a_self) return false;
                auto* avo = a_self->AsActorValueOwner();
                if (!avo) return false;
                const float cap = avo->GetActorValue(RE::ActorValue::kCarryWeight);
                if (cap <= 0.0f) return false;
                return (a_self->GetWeightInContainer() / cap) >= p;
            }

            // Selectors are resolved by the caller, which needs the chosen
            // handle. Reaching here means the caller did not ask -- say false
            // rather than silently claiming a target-less rule is true.
            if (IsFoeSelector(op) || IsAllySelector(op)) return false;

            // An unknown opcode is never true. It is likely a rule authored by
            // a newer vocabulary and loaded by this build; it must fail closed,
            // never fire something else.
            return false;
        }

    }

    Choice Evaluate(RE::Actor* a_follower, const FollowerState& a_state, Table a_table,
                    int a_startIndex) {
        Choice out;
        if (!a_follower) return out;

        auto* player = RE::PlayerCharacter::GetSingleton();
        // fix/mfo-unreachable-flyer: Actuation::MeleeOnly, read at most once per scan and
        // only when a swing rule with a foe selector is reached (-1 = not read yet).
        int meleeOnly = -1;

        const auto& list = a_table == Table::Combat ? a_state.combat()
                                                     : a_state.logistics();
#ifdef MFO_DEV_SELFTEST
        // EXCLUSIVE SELF-TEST (SelfTest.h ExclusiveActive): while a run with temp rows is active on him, only those rows are rows.
        // Indexes are the list's own, so a skipped row never shifts a rank.
        const bool exclusive = SelfTest::ExclusiveActive(a_follower->GetFormID());
        const std::vector<std::uint32_t> runUids = exclusive ? SelfTest::RunRowUids(a_follower->GetFormID()) : std::vector<std::uint32_t>{};
        bool gatedNoted = false;   // one NoteGated per call, not per row
#endif
        for (int i = std::max(0, a_startIndex); i < static_cast<int>(list.size()); ++i) {
            const auto& g = list[i];
            if (!g.enabled) continue;
#ifdef MFO_DEV_SELFTEST
            if (g.actionOpcode == Vocab::kActDevSelftest) continue;   // dev self-test marker: never a scan winner
            if (exclusive && std::find(runUids.begin(), runUids.end(), g.uid) == runUids.end()) {
                if (!gatedNoted) { gatedNoted = true; SelfTest::NoteGated(a_follower->GetFormID(), "his own gambit rows"); }
                continue;
            }
#endif

            RE::ActorHandle chosen;
            if (IsFoeSelector(g.conditionOpcode)) {
                // A foe selector is TRUE exactly when it finds someone. No
                // candidate means no target means the rule cannot run, so it
                // falls through to the next one -- which is the whole reason
                // "Foe: Lowest HP -> Attack" can sit above "Always -> Wait".
                const bool swing = g.actionOpcode == Vocab::kActAttack ||
                                   g.actionOpcode == Vocab::kActPowerAttack;
                if (swing && meleeOnly < 0) meleeOnly = Actuation::MeleeOnly(a_follower) ? 1 : 0;
                chosen = PickFoe(a_follower, player, g.conditionOpcode, g.conditionParam,
                                 swing && meleeOnly == 1,
                                 Scheduler::ReachHoldSlack(a_follower->GetFormID()),
                                 // Own ray: a spell-cast rule, or a swing while a bow/crossbow (right hand) or a
                                 // staff (either hand; a staff cast is a spell) is equipped. A melee swing stays Engine.
                                 g.actionOpcode == Vocab::kActCastTarget || g.actionOpcode == Vocab::kActCastSelf ||
                                     g.actionOpcode == Vocab::kActCastPlayer || g.actionOpcode == Vocab::kActExploit ||
                                     (swing && HoldsBowOrStaff(a_follower)),
                                 // Touch delivery (marth: the mage standoff does not apply to a touch spell).
                                 (g.actionOpcode == Vocab::kActCastTarget || g.actionOpcode == Vocab::kActCastSelf ||
                                  g.actionOpcode == Vocab::kActCastPlayer) &&
                                     [&] {
                                         auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(g.actionParamForm);
                                         return sp && sp->data.delivery == RE::MagicSystem::Delivery::kTouch;
                                     }());
                if (!chosen) continue;
            } else if (IsAllySelector(g.conditionOpcode)) {
                // Same shape, ally side: true iff a wounded teammate is found,
                // and that teammate becomes the target (Cast at ally / Heal Other).
                // fix/mfo-can-act (review C2): a HEAL cast picks only among allies
                // in the spell's reach (PickAlly's a_healSpell).
                RE::SpellItem* healSpell = nullptr;
                if (g.actionOpcode == Vocab::kActCastTarget) {   // the one action that casts AT the picked ally
                    if (auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(g.actionParamForm);
                        sp && Actuation::HealsHealth(sp))
                        healSpell = sp;
                }
                chosen = g.conditionOpcode == Vocab::kCondAllyHpBelow
                             ? PickAlly(a_follower, player, g.conditionParam, healSpell)
                             : PickAllyState(a_follower, player, g.conditionOpcode);
                if (!chosen) continue;
                // An ally selector names a wounded teammate/PLAYER as the target.
                // Attack/PowerAttack force-write the combat target with no
                // hostility check, so "Ally HP below -> Attack" would turn the
                // follower on the wounded ally -- the same friendly-fire hole the
                // kCondPlayerHpBelow gate below closes for CastTarget. Refuse it:
                // treat as no-match so the rule falls through to the next one.
                if (g.actionOpcode == Vocab::kActAttack ||
                    g.actionOpcode == Vocab::kActPowerAttack || g.actionOpcode == Vocab::kActExploit)
                    continue;
            } else if (g.conditionOpcode == Vocab::kCondCorpseWithin) {
                // CARD G7, the CORPSE SELECTOR (cast/Corpse.cpp PickCorpse): true exactly when a corpse is found.
                // Only "Cast at target" takes the corpse as its target (a Reanimate spell is cast AT it), and then
                // the pick already skipped a corpse the row's spell cannot raise. For every other action the
                // condition is a gate only: no action ever swings at, or aims anything else at, a corpse.
                const bool castAt = g.actionOpcode == Vocab::kActCastTarget;
                const RE::ActorHandle corpse =
                    Actuation::PickCorpse(a_follower, g.conditionParam, castAt ? g.actionParamForm : 0);
                if (!corpse) continue;
                if (castAt) chosen = corpse;
            } else if (!ConditionTrue(g, a_follower, player)) {
                continue;
            }

            // A PLAYER-targeting condition names the PLAYER as the target, so
            // "Player: HP below -> Cast on target" heals YOU, not the follower
            // (Fable RC#6: subjectSelector was never authored, so Subject::Player was
            // dead and the cast fell back to Self). Self/other conditions leave the
            // target empty and the action resolves its own subject as before.
            // Gated to Cast-on-target ONLY: Attack/PowerAttack also read the target,
            // and "Player HP% below -> Attack" must NOT turn the follower on you
            // (Opus RC-review: un-gated player targeting was friendly-fire).
            if (!chosen && g.conditionOpcode == Vocab::kCondPlayerHpBelow &&
                g.actionOpcode == Vocab::kActCastTarget && player)
                chosen = player->GetHandle();

            // First true condition wins; nothing below is evaluated (§4.3).
            out.rank         = i;   // Scheduler::Rank::OfTableRow(i); source stays Table
            out.actionOpcode = g.actionOpcode;
            out.actionParam  = g.actionParamForm;
            out.subject      = g.subjectSelector;
            out.subjectActorForm = g.subjectActorForm;   // #68
            out.target       = chosen;
            out.conditionOpcode = g.conditionOpcode;      // #2: for AUTO heal narrowing
            out.conditionParam  = g.conditionParam;
            out.summonWant      = g.summonCount;          // 86e3e89w7: the row's summon count (1 = today)
            return out;
        }
        return out;   // rank == -1 -> caller does nothing
    }

}
